// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "editor_view.h"

#include "core/utf8.h"
#include "startup_trace.h"

#include <QClipboard>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QSGRectangleNode>
#include <QSGTextNode>
#include <QStyleHints>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>

namespace ord {
namespace {

using namespace std::chrono_literals;

constexpr auto first_frame_wait = 40ms;
constexpr int caret_glide_ms = 90;
constexpr int wheel_glide_ms = 120;
constexpr double caret_width = 2;
constexpr int blink_count = 10; // then the caret stays on and the window is idle
constexpr double lines_per_wheel_step = 3;
constexpr int cached_lines = 32; // on each side of the visible ones

// A longer line shows only its first part. Phase 0 has no layout of partial lines.
constexpr std::size_t max_line_bytes = 16'384;

// Lines are placed relative to an origin near the view, because the scene graph
// uses 32-bit floats, which are not exact enough for a million lines.
constexpr std::size_t origin_step = 4096;

struct LineNode {
    QSGTransformNode* transform;
    bool visible;
};

class ViewNode : public QSGNode {
public:
    ViewNode() {
        appendChildNode(&selection);
        appendChildNode(&text);
        for (QSGNode* node : {static_cast<QSGNode*>(&selection), static_cast<QSGNode*>(&text)}) {
            node->setFlag(OwnedByParent, false);
        }
    }

    QSGNode selection;
    QSGTransformNode text; // holds the scroll position
    std::unordered_map<std::uint64_t, LineNode> lines;
    QSGRectangleNode* caret = nullptr;

    std::size_t origin = 0;
    QColor text_color;
};

QMatrix4x4 translation(double x, double y) {
    QMatrix4x4 matrix;
    matrix.translate(static_cast<float>(x), static_cast<float>(y));
    return matrix;
}

QString to_qstring(std::string_view bytes) {
    return QString::fromStdU16String(utf8::to_utf16(bytes));
}

bool is_printable(const QString& text) {
    return !text.isEmpty() && (text.at(0).isPrint() || text.at(0).isSurrogate());
}

} // namespace

EditorView::EditorView(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    setFlag(ItemAcceptsInputMethod);
    setFlag(ItemClipsChildrenToShape);
    setClip(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setCursor(Qt::IBeamCursor);
    font_.setFamily(QStringLiteral("monospace"));
    font_.setPixelSize(15);

    caret_glide_.setDuration(caret_glide_ms);
    caret_glide_.setEasingCurve(QEasingCurve::OutCubic);
    caret_glide_.setEndValue(QPointF());
    connect(&caret_glide_, &QVariantAnimation::valueChanged, this, &QQuickItem::update);

    wheel_glide_.setDuration(wheel_glide_ms);
    wheel_glide_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&wheel_glide_, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& value) { scrollTo(scroll_x_, value.toDouble()); });

    connect(&blink_, &QTimer::timeout, this, [this] {
        caret_on_ = !caret_on_;
        if (caret_on_ && --blinks_left_ <= 0) {
            blink_.stop();
        }
        update();
    });
}

// ---------------------------------------------------------------- document

void EditorView::open(std::future<LoadedFile> file) {
    if (file.wait_for(first_frame_wait) == std::future_status::ready) {
        show(file.get());
        return;
    }
    waiter_ = std::jthread([this, file = std::move(file)] mutable {
        // The destructor joins this thread, so `this` is valid here.
        LoadedFile loaded = file.get();
        QMetaObject::invokeMethod(
            this, [this, loaded = std::move(loaded)] { show(loaded); }, Qt::QueuedConnection);
    });
}

void EditorView::show(const LoadedFile& file) {
    trace::mark("file_shown");
    if (file) {
        setText(*file);
    } else {
        error_ = QString::fromLocal8Bit(file.error().message());
        Q_EMIT errorChanged();
        setText({});
    }
}

void EditorView::setText(Text text) {
    buffer_ = TextBuffer(std::move(text));
    caret_ = 0;
    anchor_ = 0;
    scroll_x_ = 0;
    scroll_y_ = 0;
    ++revision_;
    dropLayouts();
    restartBlink();
}

void EditorView::replaceSelection(std::string_view with) {
    const QPointF before = caretRect().topLeft();
    const auto [begin, end] = selection();
    const Text old = buffer_.snapshot();
    buffer_.replace(begin, end - begin, with);
    edited(old, {.offset = begin, .removed = end - begin, .inserted = with.size()}, before);
}

void EditorView::edited(const Text& old, const Change& change, QPointF caret_before) {
    caret_ = change.offset + change.inserted;
    anchor_ = caret_;
    wanted_x_ = -1;
    ++revision_;

    // Keep the layouts of all other lines, so that a key press lays out one line.
    const std::size_t first = old.line_of(change.offset);
    const std::size_t old_last = old.line_of(change.offset + change.removed);
    const std::size_t new_last = buffer_.text().line_of(caret_);
    std::map<std::size_t, Line> kept;
    for (auto& [number, line] : lines_) {
        if (number < first) {
            kept.emplace(number, std::move(line));
        } else if (number > old_last) {
            kept.emplace(number - old_last + new_last, std::move(line));
        }
    }
    lines_ = std::move(kept);
    ensureCaretVisible();
    caretMoved(caret_before);
}

void EditorView::erase(bool forward, Unit unit) {
    if (caret_ == anchor_) {
        anchor_ = step(caret_, forward, unit);
        if (anchor_ == caret_) {
            return;
        }
    }
    replaceSelection({});
}

// ---------------------------------------------------------------- lines and positions

void EditorView::updateMetrics() {
    const double ratio = window() != nullptr ? window()->effectiveDevicePixelRatio() : 1;
    const auto snap = [ratio](double value) { return std::round(value * ratio) / ratio; };
    const QFontMetricsF metrics(font_);
    line_height_ = snap((metrics.ascent() + metrics.descent()) * 1.3);
    baseline_ =
        snap(((line_height_ - metrics.ascent() - metrics.descent()) / 2) + metrics.ascent());
    dropLayouts();
}

void EditorView::dropLayouts() {
    lines_.clear();
    update();
}

std::string EditorView::lineBytes(std::size_t line) const {
    const Text& text = buffer_.text();
    const std::size_t start = text.line_start(line);
    return text.substr(start, std::min(text.line_end(line) - start, max_line_bytes));
}

const EditorView::Line& EditorView::layoutOf(std::size_t line) const {
    Line& entry = lines_[line];
    if (entry.layout) {
        return entry;
    }
    entry.id = next_line_id_++;
    entry.layout = std::make_unique<QTextLayout>(to_qstring(lineBytes(line)), font_);
    if (!preedit_.isEmpty() && line == buffer_.text().line_of(caret_)) {
        entry.layout->setPreeditArea(columnOf(line, caret_), preedit_);
        entry.layout->setFormats(preedit_formats_);
    }
    QTextOption option;
    option.setWrapMode(QTextOption::NoWrap);
    option.setTabStopDistance(QFontMetricsF(font_).horizontalAdvance(u' ') * 4);
    entry.layout->setTextOption(option);
    entry.layout->setCacheEnabled(true);
    entry.layout->beginLayout();
    QTextLine text_line = entry.layout->createLine();
    text_line.setLineWidth(1e7);
    text_line.setPosition(QPointF(0, baseline_ - text_line.ascent()));
    entry.layout->endLayout();
    return entry;
}

int EditorView::columnOf(std::size_t line, std::size_t offset) const {
    const std::size_t start = buffer_.text().line_start(line);
    const std::string bytes = lineBytes(line);
    const std::size_t length = std::min(offset - start, bytes.size());
    return static_cast<int>(utf8::utf16_length(std::string_view(bytes).substr(0, length)));
}

std::size_t EditorView::offsetOf(std::size_t line, int column) const {
    return buffer_.text().line_start(line) +
           utf8::byte_offset(lineBytes(line), static_cast<std::size_t>(std::max(column, 0)));
}

std::size_t EditorView::offsetAt(QPointF point) const {
    const double row = std::floor((point.y() + scroll_y_) / line_height_);
    if (row < 0) {
        return 0;
    }
    const std::size_t line = static_cast<std::size_t>(row);
    if (line >= buffer_.text().line_count()) {
        return buffer_.text().size();
    }
    return offsetOf(line, layoutOf(line).layout->lineAt(0).xToCursor(point.x() + scroll_x_));
}

std::size_t EditorView::step(std::size_t from, bool forward, Unit unit) const {
    const Text& text = buffer_.text();
    const std::size_t line = text.line_of(from);
    const int column = columnOf(line, from);
    const QTextLayout& layout = *layoutOf(line).layout;
    const auto mode = unit == Unit::Word ? QTextLayout::SkipWords : QTextLayout::SkipCharacters;
    if (forward) {
        if (from >= text.line_end(line) || column >= layout.text().size()) {
            return line + 1 < text.line_count() ? text.line_start(line + 1) : text.size();
        }
        return offsetOf(line, layout.nextCursorPosition(column, mode));
    }
    if (column == 0) {
        return line > 0 ? text.line_end(line - 1) : 0;
    }
    return offsetOf(line, layout.previousCursorPosition(column, mode));
}

QRectF EditorView::caretRect() const {
    const std::size_t line = buffer_.text().line_of(caret_);
    const int column = columnOf(line, caret_) + preedit_caret_;
    const double x = layoutOf(line).layout->lineAt(0).cursorToX(column);
    const double height = std::round(line_height_ * 0.84);
    return {x - scroll_x_,
            (static_cast<double>(line) * line_height_) + ((line_height_ - height) / 2) - scroll_y_,
            caret_width, height};
}

std::pair<std::size_t, std::size_t> EditorView::visibleLines() const {
    const std::size_t count = buffer_.text().line_count();
    const auto first = static_cast<std::size_t>(std::max(0.0, scroll_y_ / line_height_));
    const auto last =
        static_cast<std::size_t>(std::max(0.0, (scroll_y_ + height()) / line_height_));
    return {std::min(first, count - 1), std::min(last, count - 1)};
}

// ---------------------------------------------------------------- caret, selection, scroll

EditorView::Selection EditorView::selection() const {
    return {.begin = std::min(caret_, anchor_), .end = std::max(caret_, anchor_)};
}

void EditorView::setCaret(std::size_t offset, bool select) {
    wanted_x_ = -1;
    moveCaret(std::min(offset, buffer_.text().size()), select);
}

void EditorView::moveCaret(std::size_t offset, bool select) {
    const QPointF before = caretRect().topLeft();
    buffer_.seal_undo_step();
    caret_ = offset;
    if (!select) {
        anchor_ = offset;
    }
    ensureCaretVisible();
    caretMoved(before);
}

void EditorView::moveVertically(std::ptrdiff_t lines, bool select) {
    const std::size_t line = buffer_.text().line_of(caret_);
    const auto last = static_cast<std::ptrdiff_t>(buffer_.text().line_count() - 1);
    const std::ptrdiff_t target = static_cast<std::ptrdiff_t>(line) + lines;
    if (target < 0 || target > last) {
        setCaret(target < 0 ? 0 : buffer_.text().size(), select);
        return;
    }
    const double x = wanted_x_ >= 0 ? wanted_x_ : caretRect().x() + scroll_x_;
    const auto to = static_cast<std::size_t>(target);
    moveCaret(offsetOf(to, layoutOf(to).layout->lineAt(0).xToCursor(x)), select);
    wanted_x_ = x;
}

void EditorView::selectWordAt(std::size_t offset) {
    const std::size_t line = buffer_.text().line_of(offset);
    const QTextLayout& layout = *layoutOf(line).layout;
    const int column = columnOf(line, offset);
    const int begin = layout.previousCursorPosition(
        std::min(column + 1, static_cast<int>(layout.text().size())), QTextLayout::SkipWords);
    int end = layout.nextCursorPosition(begin, QTextLayout::SkipWords);
    while (end > begin + 1 && layout.text().at(end - 1).isSpace()) {
        --end;
    }
    setCaret(offsetOf(line, begin));
    setCaret(offsetOf(line, end), true);
}

void EditorView::caretMoved(QPointF before) {
    // The caret starts the glide where it is now drawn, also in the middle of a glide.
    const QPointF rest = caret_glide_.state() == QAbstractAnimation::Running
                             ? caret_glide_.currentValue().toPointF()
                             : QPointF();
    const QPointF distance = before + rest - caretRect().topLeft();
    caret_glide_.stop();
    if (!distance.isNull() && std::abs(distance.y()) < height()) {
        caret_glide_.setStartValue(distance);
        caret_glide_.start();
    }
    restartBlink();
    updateInputMethod();
    update();
}

void EditorView::restartBlink() {
    caret_on_ = true;
    blinks_left_ = blink_count;
    const int period = QGuiApplication::styleHints()->cursorFlashTime();
    if (hasActiveFocus() && period > 0) {
        blink_.start(period / 2);
    } else {
        blink_.stop();
    }
    update();
}

double EditorView::maxScrollY() const {
    const double content = static_cast<double>(buffer_.text().line_count()) * line_height_;
    return std::max(0.0, content + (2 * line_height_) - height());
}

void EditorView::scrollTo(double x, double y) {
    x = std::max(0.0, x);
    y = std::clamp(y, 0.0, maxScrollY());
    if (x != scroll_x_ || y != scroll_y_) {
        scroll_x_ = x;
        scroll_y_ = y;
        updateInputMethod(Qt::ImCursorRectangle);
        update();
    }
}

void EditorView::ensureCaretVisible() {
    if (width() <= 0 || height() <= 0) {
        return;
    }
    const QRectF rect = caretRect();
    double x = scroll_x_;
    double y = scroll_y_;
    const double margin_x = std::min(40.0, width() / 4);
    if (rect.left() < 0) {
        x += rect.left() - margin_x;
    } else if (rect.right() > width()) {
        x += rect.right() - width() + margin_x;
    }
    const double line_top = rect.center().y() - (line_height_ / 2);
    if (line_top < 0) {
        y += line_top;
    } else if (line_top + line_height_ > height()) {
        y += line_top + line_height_ - height();
    }
    if (x != scroll_x_ || y != scroll_y_) {
        wheel_glide_.stop();
        scrollTo(x, y);
    }
}

// ---------------------------------------------------------------- drawing

QSGNode* EditorView::updatePaintNode(QSGNode* old, UpdatePaintNodeData* /*data*/) {
    // Runs on the render thread while the GUI thread waits.
    auto* root = static_cast<ViewNode*>(old);
    if (root == nullptr) {
        root = new ViewNode;
        root->caret = window()->createRectangleNode();
        root->appendChildNode(root->caret);
    }
    if (revision_ == 0) { // no document yet
        root->caret->setRect({});
        return root;
    }

    const auto [first, last] = visibleLines();
    const std::size_t keep_from = first > cached_lines ? first - cached_lines : 0;
    std::erase_if(lines_, [&, last = last](const auto& entry) {
        return entry.first < keep_from || entry.first > last + cached_lines;
    });

    if (root->text_color != text_color_) {
        root->text_color = text_color_;
        for (const auto& [id, node] : root->lines) {
            delete node.transform;
        }
        root->lines.clear();
    }
    for (auto& [id, node] : root->lines) {
        node.visible = false;
    }

    root->origin = first / origin_step * origin_step;
    const double ratio = window()->effectiveDevicePixelRatio();
    const auto snap = [ratio](double value) { return std::round(value * ratio) / ratio; };
    const double origin_y = static_cast<double>(root->origin) * line_height_;
    const QMatrix4x4 scroll = translation(-snap(scroll_x_), -snap(scroll_y_ - origin_y));
    if (root->text.matrix() != scroll) {
        root->text.setMatrix(scroll);
    }

    while (QSGNode* child = root->selection.firstChild()) {
        delete child;
    }
    const auto [begin, end] = selection();

    for (std::size_t number = first; number <= last; ++number) {
        const Line& line = layoutOf(number);
        const double y = static_cast<double>(number - root->origin) * line_height_;

        LineNode& node = root->lines[line.id];
        if (node.transform == nullptr) {
            node.transform = new QSGTransformNode;
            QSGTextNode* text = window()->createTextNode();
            text->setColor(text_color_);
            text->setRenderType(
                static_cast<QSGTextNode::RenderType>(QQuickWindow::textRenderType()));
            text->addTextLayout({}, line.layout.get());
            node.transform->appendChildNode(text);
            root->text.appendChildNode(node.transform);
        }
        node.visible = true;
        if (const QMatrix4x4 place = translation(0, y); node.transform->matrix() != place) {
            node.transform->setMatrix(place);
        }

        if (begin == end) {
            continue;
        }
        const Text& text = buffer_.text();
        const std::size_t line_begin = text.line_start(number);
        const std::size_t line_end = text.line_end(number);
        if (end < line_begin || begin > line_end) {
            continue;
        }
        const QTextLine row = line.layout->lineAt(0);
        const double left = begin <= line_begin ? 0 : row.cursorToX(columnOf(number, begin));
        double right = row.cursorToX(columnOf(number, std::min(end, line_end)));
        if (end > line_end) {
            right += line_height_ * 0.3; // shows that the line break is selected
        }
        QSGRectangleNode* highlight = window()->createRectangleNode();
        highlight->setColor(selection_color_);
        highlight->setRect(QRectF(snap(left - scroll_x_), snap(y + origin_y - scroll_y_),
                                  right - left, line_height_));
        root->selection.appendChildNode(highlight);
    }

    std::erase_if(root->lines, [](const auto& entry) {
        if (!entry.second.visible) {
            delete entry.second.transform;
        }
        return !entry.second.visible;
    });

    QRectF caret;
    if (caret_on_ && hasActiveFocus()) {
        caret = caretRect();
        if (caret_glide_.state() == QAbstractAnimation::Running) {
            caret.translate(caret_glide_.currentValue().toPointF());
        }
    }
    root->caret->setRect(caret);
    root->caret->setColor(caret_color_);

    if (drawn_revision_.exchange(revision_) == 0) {
        trace::mark("text_in_scene");
    }
    return root;
}

void EditorView::componentComplete() {
    QQuickItem::componentComplete();
    updateMetrics();
}

void EditorView::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    scrollTo(scroll_x_, scroll_y_);
    update();
}

void EditorView::itemChange(ItemChange change, const ItemChangeData& data) {
    if (change == ItemDevicePixelRatioHasChanged && isComponentComplete()) {
        updateMetrics();
    }
    QQuickItem::itemChange(change, data);
}

void EditorView::setFont(const QFont& font) {
    if (font != font_) {
        font_ = font;
        if (isComponentComplete()) {
            updateMetrics();
        }
        Q_EMIT fontChanged();
    }
}

void EditorView::setTextColor(const QColor& color) {
    text_color_ = color;
    Q_EMIT colorsChanged();
    update();
}

void EditorView::setCaretColor(const QColor& color) {
    caret_color_ = color;
    Q_EMIT colorsChanged();
    update();
}

void EditorView::setSelectionColor(const QColor& color) {
    selection_color_ = color;
    Q_EMIT colorsChanged();
    update();
}

// ---------------------------------------------------------------- input

bool EditorView::handleMotion(QKeyEvent* event) {
    struct Motion {
        QKeySequence::StandardKey move;
        QKeySequence::StandardKey select;
        std::size_t (*target)(const EditorView&);
    };
    static constexpr auto line_edge = [](const EditorView& view, bool end) {
        const Text& text = view.buffer_.text();
        const std::size_t line = text.line_of(view.caret_);
        return end ? text.line_end(line) : text.line_start(line);
    };
    static constexpr std::array motions{
        Motion{QKeySequence::MoveToNextWord, QKeySequence::SelectNextWord,
               [](const EditorView& v) { return v.step(v.caret_, true, Unit::Word); }},
        Motion{QKeySequence::MoveToPreviousWord, QKeySequence::SelectPreviousWord,
               [](const EditorView& v) { return v.step(v.caret_, false, Unit::Word); }},
        Motion{QKeySequence::MoveToStartOfLine, QKeySequence::SelectStartOfLine,
               [](const EditorView& v) { return line_edge(v, false); }},
        Motion{QKeySequence::MoveToEndOfLine, QKeySequence::SelectEndOfLine,
               [](const EditorView& v) { return line_edge(v, true); }},
        Motion{QKeySequence::MoveToStartOfDocument, QKeySequence::SelectStartOfDocument,
               [](const EditorView&) { return std::size_t{0}; }},
        Motion{QKeySequence::MoveToEndOfDocument, QKeySequence::SelectEndOfDocument,
               [](const EditorView& v) { return v.buffer_.text().size(); }},
    };
    for (const Motion& motion : motions) {
        const bool select = event->matches(motion.select);
        if (select || event->matches(motion.move)) {
            setCaret(motion.target(*this), select);
            return true;
        }
    }

    const bool select = event->modifiers().testFlag(Qt::ShiftModifier);
    if ((event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) != 0) {
        return false;
    }
    const auto page =
        std::max<std::ptrdiff_t>(1, static_cast<std::ptrdiff_t>(height() / line_height_) - 1);
    switch (event->key()) {
    case Qt::Key_Left:
        // Without Shift, a selection collapses to its edge.
        setCaret(select || caret_ == anchor_ ? step(caret_, false, Unit::Character)
                                             : selection().begin,
                 select);
        return true;
    case Qt::Key_Right:
        setCaret(select || caret_ == anchor_ ? step(caret_, true, Unit::Character)
                                             : selection().end,
                 select);
        return true;
    case Qt::Key_Up:
        moveVertically(-1, select);
        return true;
    case Qt::Key_Down:
        moveVertically(1, select);
        return true;
    case Qt::Key_PageUp:
        moveVertically(-page, select);
        return true;
    case Qt::Key_PageDown:
        moveVertically(page, select);
        return true;
    default:
        return false;
    }
}

bool EditorView::handleShortcut(QKeyEvent* event) {
    const auto [begin, end] = selection();
    if (event->matches(QKeySequence::SelectAll)) {
        caret_ = 0;
        anchor_ = 0;
        setCaret(buffer_.text().size(), true);
    } else if (event->matches(QKeySequence::Copy) || event->matches(QKeySequence::Cut)) {
        if (begin != end) {
            QGuiApplication::clipboard()->setText(
                to_qstring(buffer_.text().substr(begin, end - begin)));
            if (event->matches(QKeySequence::Cut)) {
                buffer_.seal_undo_step();
                replaceSelection({});
            }
        }
    } else if (event->matches(QKeySequence::Paste)) {
        buffer_.seal_undo_step();
        replaceSelection(QGuiApplication::clipboard()->text().toStdString());
        buffer_.seal_undo_step();
    } else if (event->matches(QKeySequence::Undo) || event->matches(QKeySequence::Redo)) {
        const QPointF before = caretRect().topLeft();
        const Text old = buffer_.snapshot();
        const auto change = event->matches(QKeySequence::Undo) ? buffer_.undo() : buffer_.redo();
        if (change) {
            edited(old, *change, before);
        }
    } else if (event->matches(QKeySequence::DeleteStartOfWord)) {
        erase(false, Unit::Word);
    } else if (event->matches(QKeySequence::DeleteEndOfWord)) {
        erase(true, Unit::Word);
    } else {
        return false;
    }
    return true;
}

void EditorView::keyPressEvent(QKeyEvent* event) {
    if (revision_ == 0 || handleShortcut(event) || handleMotion(event)) {
        return;
    }
    switch (event->key()) {
    case Qt::Key_Backspace:
        erase(false, Unit::Character);
        return;
    case Qt::Key_Delete:
        erase(true, Unit::Character);
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        replaceSelection("\n");
        return;
    case Qt::Key_Tab:
        replaceSelection("\t");
        return;
    default:
        break;
    }
    // AltGr can arrive as Ctrl+Alt, so only one of them alone means a shortcut.
    const Qt::KeyboardModifiers modifiers =
        event->modifiers() & (Qt::ControlModifier | Qt::AltModifier);
    const bool shortcut = modifiers == Qt::ControlModifier || modifiers == Qt::AltModifier;
    if (!shortcut && is_printable(event->text())) {
        replaceSelection(event->text().toStdString());
        return;
    }
    event->ignore();
}

void EditorView::inputMethodEvent(QInputMethodEvent* event) {
    if (revision_ == 0) {
        event->ignore();
        return;
    }
    const QPointF before = caretRect().topLeft();
    const std::size_t line = buffer_.text().line_of(caret_);
    preedit_.clear();
    preedit_caret_ = 0;
    preedit_formats_.clear();
    lines_.erase(line);

    if (event->replacementLength() > 0) {
        // The range is relative to the caret, in UTF-16 units, within the line.
        const int column = columnOf(line, caret_) + event->replacementStart();
        anchor_ = offsetOf(line, column);
        caret_ = offsetOf(line, column + event->replacementLength());
    }
    if (!event->commitString().isEmpty() || event->replacementLength() > 0) {
        replaceSelection(event->commitString().toStdString());
    }

    if (!event->preeditString().isEmpty()) {
        if (caret_ != anchor_) {
            replaceSelection({});
        }
        preedit_ = event->preeditString();
        preedit_caret_ = static_cast<int>(preedit_.size());
        const std::size_t caret_line = buffer_.text().line_of(caret_);
        const int column = columnOf(caret_line, caret_);
        for (const QInputMethodEvent::Attribute& attribute : event->attributes()) {
            if (attribute.type == QInputMethodEvent::Cursor) {
                preedit_caret_ = attribute.start;
            } else if (attribute.type == QInputMethodEvent::TextFormat) {
                preedit_formats_.append(
                    {.start = column + attribute.start,
                     .length = attribute.length,
                     .format = attribute.value.value<QTextFormat>().toCharFormat()});
            }
        }
        lines_.erase(caret_line);
    }
    ++revision_;
    ensureCaretVisible();
    caretMoved(before);
}

QVariant EditorView::inputMethodQuery(Qt::InputMethodQuery query) const {
    if (query == Qt::ImEnabled) {
        return true;
    }
    if (query == Qt::ImFont) {
        return font_;
    }
    if (query == Qt::ImHints) {
        return static_cast<int>(Qt::ImhMultiLine);
    }
    if (revision_ == 0) {
        return QQuickItem::inputMethodQuery(query);
    }
    const std::size_t line = buffer_.text().line_of(caret_);
    const auto [begin, end] = selection();
    switch (query) {
    case Qt::ImCursorRectangle:
        return caretRect();
    case Qt::ImSurroundingText:
        return to_qstring(lineBytes(line));
    case Qt::ImCursorPosition:
        return columnOf(line, caret_);
    case Qt::ImAnchorPosition:
        return columnOf(line, std::clamp(anchor_, buffer_.text().line_start(line),
                                         buffer_.text().line_end(line)));
    case Qt::ImCurrentSelection:
        return to_qstring(buffer_.text().substr(begin, std::min(end - begin, max_line_bytes)));
    default:
        return QQuickItem::inputMethodQuery(query);
    }
}

void EditorView::mousePressEvent(QMouseEvent* event) {
    forceActiveFocus(Qt::MouseFocusReason);
    if (revision_ == 0) {
        return;
    }
    if (!preedit_.isEmpty()) {
        QGuiApplication::inputMethod()->commit();
    }
    const auto interval =
        static_cast<qulonglong>(QGuiApplication::styleHints()->mouseDoubleClickInterval());
    const bool triple = event->timestamp() - last_double_click_time_ < interval &&
                        (event->position() - last_double_click_).manhattanLength() < 6;
    if (triple) {
        const std::size_t line = buffer_.text().line_of(offsetAt(event->position()));
        setCaret(buffer_.text().line_start(line));
        setCaret(line + 1 < buffer_.text().line_count() ? buffer_.text().line_start(line + 1)
                                                        : buffer_.text().size(),
                 true);
        setKeepMouseGrab(false);
        return;
    }
    setKeepMouseGrab(true);
    setCaret(offsetAt(event->position()), event->modifiers().testFlag(Qt::ShiftModifier));
}

void EditorView::mouseMoveEvent(QMouseEvent* event) {
    if (keepMouseGrab()) {
        setCaret(offsetAt(event->position()), true);
    }
}

void EditorView::mouseReleaseEvent(QMouseEvent* /*event*/) {
    setKeepMouseGrab(false);
}

void EditorView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (revision_ == 0) {
        return;
    }
    last_double_click_ = event->position();
    last_double_click_time_ = event->timestamp();
    selectWordAt(offsetAt(event->position()));
}

void EditorView::wheelEvent(QWheelEvent* event) {
    if (!event->pixelDelta().isNull()) { // touchpad: follow the fingers
        wheel_glide_.stop();
        scrollTo(scroll_x_ - event->pixelDelta().x(), scroll_y_ - event->pixelDelta().y());
        return;
    }
    const QPointF steps = QPointF(event->angleDelta()) / 120.0;
    if (steps.x() != 0) {
        scrollTo(scroll_x_ - (steps.x() * lines_per_wheel_step * line_height_), scroll_y_);
    }
    if (steps.y() != 0) {
        const bool running = wheel_glide_.state() == QAbstractAnimation::Running;
        const double from = running ? wheel_target_ : scroll_y_;
        wheel_target_ =
            std::clamp(from - (steps.y() * lines_per_wheel_step * line_height_), 0.0, maxScrollY());
        wheel_glide_.stop();
        wheel_glide_.setStartValue(scroll_y_);
        wheel_glide_.setEndValue(wheel_target_);
        wheel_glide_.start();
    }
}

void EditorView::focusInEvent(QFocusEvent* event) {
    QQuickItem::focusInEvent(event);
    restartBlink();
}

void EditorView::focusOutEvent(QFocusEvent* event) {
    QQuickItem::focusOutEvent(event);
    restartBlink();
}

} // namespace ord
