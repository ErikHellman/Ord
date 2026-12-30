// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QtQuick/private/qaccessiblequickitem_p.h>

namespace ord {

// A view that draws a text itself, and says it to screen readers.
class Spoken {
public:
    virtual ~Spoken() = default;
    virtual QString spokenText() const = 0;
    // Where to begin, as an index in the text
    virtual qsizetype spokenPlace() const = 0;
};

// Such a view for screen readers. They can read the text, but not change it.
class SpokenAccessible final : public QAccessibleQuickItem {
public:
    SpokenAccessible(QQuickItem* item, const Spoken* spoken)
        : QAccessibleQuickItem(item), spoken_(spoken) {}
    // Makes Qt use this class. Call it once, before a screen reader can ask.
    static void install();

    QAccessible::State state() const override;
    void* interface_cast(QAccessible::InterfaceType type) override;

    int selectionCount() const override { return 0; }
    void selection(int /*index*/, int* start, int* end) const override { *start = *end = 0; }
    int cursorPosition() const override { return static_cast<int>(spoken_->spokenPlace()); }
    void setCursorPosition(int /*position*/) override {}
    using QAccessibleQuickItem::text;
    QString text(int start, int end) const override;
    // The text interface looks for the words in text(), as it does for all that have no own way.
    // NOLINTBEGIN(bugprone-parent-virtual-call)
    QString textBeforeOffset(int offset, QAccessible::TextBoundaryType boundary, int* start,
                             int* end) const override {
        return QAccessibleTextInterface::textBeforeOffset(offset, boundary, start, end);
    }
    QString textAfterOffset(int offset, QAccessible::TextBoundaryType boundary, int* start,
                            int* end) const override {
        return QAccessibleTextInterface::textAfterOffset(offset, boundary, start, end);
    }
    QString textAtOffset(int offset, QAccessible::TextBoundaryType boundary, int* start,
                         int* end) const override {
        return QAccessibleTextInterface::textAtOffset(offset, boundary, start, end);
    }
    // NOLINTEND(bugprone-parent-virtual-call)
    int characterCount() const override { return static_cast<int>(spoken_->spokenText().size()); }
    // Only the view as a whole has a place.
    QRect characterRect(int /*offset*/) const override { return rect(); }
    int offsetAtPoint(const QPoint& /*point*/) const override { return cursorPosition(); }

private:
    const Spoken* spoken_; // is the item, too
};

} // namespace ord
