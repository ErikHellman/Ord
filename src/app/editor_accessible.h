// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QtQuick/private/qaccessiblequickitem_p.h>

namespace ord {

class EditorView;

// The editor for screen readers: its text, carets and selections. Places are in UTF-16 units.
class EditorAccessible final : public QAccessibleQuickItem,
                               public QAccessibleEditableTextInterface {
public:
    explicit EditorAccessible(EditorView* view);
    // Makes Qt use this class. Call it once, before a screen reader can ask.
    static void install();

    QAccessible::Role role() const override { return QAccessible::EditableText; }
    QAccessible::State state() const override;
    void* interface_cast(QAccessible::InterfaceType type) override;

    int selectionCount() const override;
    void selection(int index, int* start, int* end) const override;
    void addSelection(int start, int end) override;
    void removeSelection(int index) override;
    void setSelection(int index, int start, int end) override;
    int cursorPosition() const override;
    void setCursorPosition(int position) override;

    using QAccessibleQuickItem::text;
    QString text(int start, int end) const override;
    QString textBeforeOffset(int offset, QAccessible::TextBoundaryType boundary, int* start,
                             int* end) const override;
    QString textAfterOffset(int offset, QAccessible::TextBoundaryType boundary, int* start,
                            int* end) const override;
    QString textAtOffset(int offset, QAccessible::TextBoundaryType boundary, int* start,
                         int* end) const override;
    int characterCount() const override;
    QRect characterRect(int offset) const override;
    int offsetAtPoint(const QPoint& point) const override;
    void scrollToSubstring(int start, int end) override;
    QString attributes(int offset, int* start, int* end) const override;

    void deleteText(int start, int end) override { replaceText(start, end, {}); }
    void insertText(int offset, const QString& text) override { replaceText(offset, offset, text); }
    void replaceText(int start, int end, const QString& text) override;

private:
    struct Range {
        std::size_t begin = 0;
        std::size_t end = 0;
    };
    EditorView& view() const;
    std::size_t byteAt(int unit) const;
    int unitAt(std::size_t byte) const;
    // The character, word, row or line at a place, in bytes
    Range rangeAt(std::size_t place, QAccessible::TextBoundaryType boundary) const;
    QString tell(Range range, int* start, int* end) const;
};

} // namespace ord
