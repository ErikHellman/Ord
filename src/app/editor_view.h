// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/file.h"
#include "core/text_buffer.h"

#include <QColor>
#include <QFont>
#include <QQuickItem>
#include <QTextLayout>
#include <QTimer>
#include <QVariantAnimation>
#include <qqmlregistration.h>

#include <atomic>
#include <future>
#include <map>
#include <memory>
#include <thread>

namespace ord {

using LoadedFile = std::expected<Text, std::error_code>;

// Shows and edits one document. Only the visible lines are converted to UTF-16,
// laid out and given to the scene graph. Lines do not wrap.
class EditorView : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QFont font READ font WRITE setFont NOTIFY fontChanged FINAL)
    Q_PROPERTY(QColor textColor MEMBER text_color_ WRITE setTextColor NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor caretColor MEMBER caret_color_ WRITE setCaretColor NOTIFY colorsChanged FINAL)
    Q_PROPERTY(QColor selectionColor MEMBER selection_color_ WRITE setSelectionColor NOTIFY
                   colorsChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)

public:
    explicit EditorView(QQuickItem* parent = nullptr);

    // Shows the file when it is loaded. Waits a moment for it, so that a small file
    // is in the first frame.
    void open(std::future<LoadedFile> file);
    void setText(Text text);

    const TextBuffer& buffer() const { return buffer_; }
    std::size_t caret() const { return caret_; }
    std::size_t anchor() const { return anchor_; }
    void setCaret(std::size_t offset, bool select = false);
    double scrollY() const { return scroll_y_; }
    void scrollTo(double x, double y);
    double lineHeight() const { return line_height_; }

    // Number of the last edit, and of the last edit that is in the scene graph. The
    // second one is written by the render thread. 0 means no document yet.
    std::uint64_t revision() const { return revision_; }
    std::uint64_t drawnRevision() const { return drawn_revision_.load(); }

    QFont font() const { return font_; }
    void setFont(const QFont& font);
    void setTextColor(const QColor& color);
    void setCaretColor(const QColor& color);
    void setSelectionColor(const QColor& color);
    QString error() const { return error_; }

    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

Q_SIGNALS:
    void fontChanged();
    void colorsChanged();
    void errorChanged();

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void itemChange(ItemChange change, const ItemChangeData& data) override;
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData* data) override;

    void keyPressEvent(QKeyEvent* event) override;
    void inputMethodEvent(QInputMethodEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    struct Line {
        std::unique_ptr<QTextLayout> layout;
        std::uint64_t id = 0; // unique for each layout, to find its scene graph node
    };
    struct Selection {
        std::size_t begin;
        std::size_t end;
    };
    enum class Unit : std::uint8_t { Character, Word };

    void show(const LoadedFile& file);
    void updateMetrics();
    void dropLayouts();

    // Lines and positions. A column is a UTF-16 index in a line.
    std::string lineBytes(std::size_t line) const;
    const Line& layoutOf(std::size_t line) const;
    int columnOf(std::size_t line, std::size_t offset) const;
    std::size_t offsetOf(std::size_t line, int column) const;
    std::size_t offsetAt(QPointF point) const;
    std::size_t step(std::size_t from, bool forward, Unit unit) const;
    QRectF caretRect() const; // in item coordinates, without the glide
    std::pair<std::size_t, std::size_t> visibleLines() const;

    Selection selection() const;
    void selectWordAt(std::size_t offset);
    void moveCaret(std::size_t offset, bool select);
    void moveVertically(std::ptrdiff_t lines, bool select);
    void replaceSelection(std::string_view with);
    void erase(bool forward, Unit unit);
    // Updates caret and layouts after `change` was made to `old`.
    void edited(const Text& old, const Change& change, QPointF caret_before);
    void caretMoved(QPointF before);
    void restartBlink();
    void ensureCaretVisible();
    double maxScrollY() const;
    bool handleShortcut(QKeyEvent* event);
    bool handleMotion(QKeyEvent* event);

    TextBuffer buffer_;
    std::size_t caret_ = 0;
    std::size_t anchor_ = 0;
    double wanted_x_ = -1; // column kept by up and down, or -1
    std::uint64_t revision_ = 0;
    std::atomic<std::uint64_t> drawn_revision_ = 0;

    mutable std::map<std::size_t, Line> lines_; // layouts of lines near the view
    mutable std::uint64_t next_line_id_ = 1;

    QFont font_;
    QColor text_color_ = Qt::black;
    QColor caret_color_ = Qt::black;
    QColor selection_color_ = Qt::lightGray;
    double line_height_ = 20;
    double baseline_ = 15;
    double scroll_x_ = 0;
    double scroll_y_ = 0;

    QString preedit_;
    int preedit_caret_ = 0;
    QList<QTextLayout::FormatRange> preedit_formats_;

    QVariantAnimation caret_glide_; // from the old caret position (as an offset) to 0
    QVariantAnimation wheel_glide_;
    double wheel_target_ = 0;
    QTimer blink_;
    int blinks_left_ = 0;
    bool caret_on_ = true;

    QPointF last_double_click_;
    qulonglong last_double_click_time_ = 0;

    QString error_;
    std::future<LoadedFile> file_;
    std::jthread waiter_; // waits for a file that takes long to load
};

} // namespace ord
