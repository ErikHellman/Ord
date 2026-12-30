// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "editor_view.h"

#include "git_file.h"
#include "highlighter.h"

#include <QGuiApplication>
#include <QLocale>
#include <QQuickWindow>
#include <QStyleHints>

#include <algorithm>
#include <cmath>

namespace ord {
namespace {

constexpr int caret_glide_ms = 90;
constexpr int line_glide_ms = 160;
constexpr int wheel_glide_ms = 120;
constexpr int color_fade_time = 120;
constexpr int bracket_pulse_ms = 500;
constexpr int line_pulse_ms = 700;
constexpr int caret_fade_ms = 140;
constexpr int blink_ms = 1100;
constexpr int blink_count = 10; // then the caret stays on and the window is idle
constexpr double weakest_caret = 0.25;
constexpr double caret_width = 2;
constexpr std::size_t most_animated_carets = 100;
constexpr int fewest_gutter_digits = 3;
constexpr double empty_rows_at_end = 2;
constexpr double jump_height = 20'000; // a longer way is not laid out line by line

constexpr int usual_tab_size = 4;
constexpr std::size_t most_counted_text = 4'000'000;

} // namespace

EditorView::EditorView(QQuickItem* parent)
    : QQuickItem(parent), own_document_(std::make_unique<Document>()) {
    setFlag(ItemHasContents);
    setFlag(ItemAcceptsInputMethod);
    setFlag(ItemClipsChildrenToShape);
    setClip(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton);
    setCursor(Qt::IBeamCursor);
    setAcceptHoverEvents(true);
    connect(this, &EditorView::selectionChanged, this, &EditorView::tellCaret);
    card_wait_.setSingleShot(true);
    connect(&card_wait_, &QTimer::timeout, this, [this] {
        setCardLine(hovered_line_);
        card_from_pointer_ = true;
    });
    font_.setFamily(QStringLiteral("monospace"));
    font_.setPixelSize(15);

    for (auto [glide, duration] :
         {std::pair(&caret_glide_, caret_glide_ms), std::pair(&line_glide_, line_glide_ms),
          std::pair(&new_caret_glide_, caret_glide_ms)}) {
        glide->setDuration(duration);
        glide->setEasingCurve(QEasingCurve::OutCubic);
        glide->setEndValue(QPointF());
        connect(glide, &QVariantAnimation::valueChanged, this, &QQuickItem::update);
    }
    wheel_glide_.setDuration(wheel_glide_ms);
    wheel_glide_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&wheel_glide_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        const double step = value.toDouble() - wheel_done_;
        wheel_done_ = value.toDouble();
        scrollBy(0, step);
    });

    for (auto [pulse, duration] :
         {std::pair(&bracket_pulse_, bracket_pulse_ms), std::pair(&line_pulse_, line_pulse_ms),
          std::pair(&caret_fade_, caret_fade_ms)}) {
        pulse->setDuration(duration);
        pulse->setStartValue(1.0);
        pulse->setEndValue(0.0);
        pulse->setEasingCurve(QEasingCurve::InQuad);
        connect(pulse, &QVariantAnimation::valueChanged, this, &QQuickItem::update);
    }

    blink_.setDuration(blink_ms);
    blink_.setLoopCount(blink_count);
    connect(&blink_, &QVariantAnimation::valueChanged, this, &QQuickItem::update);

    drag_scroll_.setInterval(16);
    connect(&drag_scroll_, &QTimer::timeout, this, [this] {
        const double above = std::min(0.0, drag_point_.y());
        const double below = std::max(0.0, drag_point_.y() - height());
        scrollBy(0, (above + below) / 4);
        dragTo(drag_point_);
    });
    connect(this, &EditorView::colorsChanged, this, &EditorView::updateColors);
    layouts_.setSyntax([this](std::size_t begin, std::size_t end) {
        return document_ != nullptr ? document_->highlighter().spans(this, begin, end)
                                    : SyntaxSpans();
    });
    color_fade_.setStartValue(0.0);
    color_fade_.setEndValue(1.0);
    connect(&color_fade_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        layouts_.setFade(value.toDouble());
        moveTop(0); // bold text can wrap in another way
        update();
    });
    connect(this, &EditorView::scrolled, this, &QQuickItem::polish);
    motion_ = 0;
    setMotion(2);
    setDocument(nullptr);
}

EditorView::~EditorView() {
    if (document_ != nullptr) {
        document_->disconnect(this);
        document_->highlighter().forget(this);
    }
}

// ---------------------------------------------------------------- document

void EditorView::setDocument(Document* document) {
    if (document == nullptr) {
        document = own_document_.get();
    }
    if (document == document_) {
        return;
    }
    if (document_ != nullptr) {
        if (document_->loaded() && revision_ != 0) {
            document_->view = viewState();
        }
        document_->disconnect(this);
        document_->highlighter().disconnect(this);
        document_->highlighter().forget(this);
    }
    commitComposition();
    document_ = document;
    connect(&document->highlighter(), &Highlighter::colored, this, &EditorView::updateSyntax);
    connect(document, &Document::loadedChanged, this, &EditorView::load);
    connect(document, &Document::edited, this, &EditorView::documentEdited);
    connect(document, &Document::languageChanged, this, [this] {
        if (started_ && revision_ != 0) {
            layouts_.setFolded({});
            updateColumns();
        }
    });
    connect(document, &Document::indentationChanged, this, &EditorView::updateTabs);
    connect(document, &Document::formatted, this, [this] {
        normalizeCarets();
        ensureCaretVisible();
        Q_EMIT selectionChanged();
    });
    connect(document, &Document::selectionsRestored, this, [this](const Selections& selections) {
        if (!selections.empty()) {
            carets_.clear();
            for (const Selection& selection : selections) {
                carets_.push_back(Caret{selection});
            }
            primary_ = carets_.size() - 1;
        }
    });
    connect(document, &QObject::destroyed, this, [this] { setDocument(nullptr); });
    load();
    Q_EMIT documentChanged();
}

void EditorView::setText(Text text) {
    auto document = std::make_unique<Document>();
    document->create(std::move(text));
    setDocument(document.get());
    own_document_ = std::move(document);
}

void EditorView::load() {
    if (!started_) {
        return;
    }
    caret_glide_.stop();
    line_glide_.stop();
    wheel_glide_.stop();
    bracket_pulse_.stop();
    line_pulse_.stop();
    drawn_carets_.clear();
    gone_carets_.clear();
    bracket_.reset();
    preedit_.clear();
    preedit_caret_ = 0;
    updateTabs();
    if (document_->loaded()) {
        layouts_.setText(document_->text());
        ++revision_;
    } else {
        layouts_.setText({});
        revision_ = 0;
    }
    updateWidths();
    restoreState();
    restartBlink();
    updateInputMethod();
    update();
    Q_EMIT selectionChanged();
    Q_EMIT scrolled();
}

ViewState EditorView::viewState() const {
    ViewState state;
    state.selections = selections();
    state.primary = primary_;
    const int row = std::max(0, static_cast<int>(top_hidden_ / lineHeight()));
    const QTextLayout& layout = *layouts_.at(top_).layout;
    state.top = layouts_.offsetOf(top_, layout.lineAt(row).textStart());
    state.top_hidden = top_hidden_ - (row * lineHeight());
    state.scroll_x = scroll_x_;
    state.folds = layouts_.folded().folds();
    return state;
}

void EditorView::showState(const ViewState& state) {
    document_->view = state;
    restoreState();
    restartBlink();
    Q_EMIT selectionChanged();
    Q_EMIT scrolled();
}

Picker::LineAnswer EditorView::goToLine(QStringView wanted) {
    const QLocale locale;
    const QString all = locale.toString(qulonglong{text().line_count()});
    if (wanted.isEmpty()) {
        return {.message = tr("Type one of %1 lines, or a line and a column like 42:7").arg(all)};
    }
    const qsizetype colon = wanted.indexOf(u':');
    const QStringView column_text = colon < 0 ? QStringView() : wanted.sliced(colon + 1);
    bool valid = false;
    const qulonglong line = wanted.first(colon < 0 ? wanted.size() : colon).toULongLong(&valid);
    bool valid_column = true;
    const qulonglong column = column_text.isEmpty() ? 1 : column_text.toULongLong(&valid_column);
    if (!valid || !valid_column || line == 0 || column == 0) {
        return {.message = tr("Not one of the %1 lines").arg(all), .failed = true};
    }
    goTo(line, column);
    return {.message = tr("Go to line %1 of %2")
                           .arg(locale.toString(qulonglong{text().line_of(caret()) + 1}), all)};
}

// Lines and columns start at 1. Those after the end mean the last one.
void EditorView::goTo(std::size_t line, std::size_t column) {
    const std::size_t at = text().offset_at(line, column);
    const std::size_t begin = text().line_start(text().line_of(at));
    const std::optional<double> top = topOf(layouts_.blockOf(at));
    const double lowest = height() - bottom_inset_ - lineHeight();
    setCaret(at);
    pulse_line_ = begin;
    if (motion_ > 0) {
        line_pulse_.start();
    }
    if (!top || *top < top_inset_ || *top > lowest) { // far away: show the lines around it too
        showTop(begin, 0);
        moveTop(-(height() - bottom_inset_ - top_inset_) / 3);
        scrollChanged();
        ensureCaretVisible();
    }
}

void EditorView::restoreState() {
    const ViewState& state = document_->view;
    if (document_->loaded()) {
        restoreFolds(state.folds);
    }
    carets_.clear();
    for (const Selection& selection : state.selections) {
        carets_.push_back(Caret{{.anchor = std::min(selection.anchor, text().size()),
                                 .caret = std::min(selection.caret, text().size())}});
    }
    if (carets_.empty()) {
        carets_.emplace_back();
    }
    primary_ = std::min(state.primary, carets_.size() - 1);
    normalizeCarets();
    scroll_x_ = state.scroll_x;
    showTop(state.top, state.top_hidden);
}

void EditorView::showTop(std::size_t offset, double hidden) {
    if (!started_) {
        return;
    }
    offset = std::min(offset, text().size());
    top_ = layouts_.visible(layouts_.blockOf(offset));
    const QTextLine row =
        layouts_.at(top_).layout->lineForTextPosition(layouts_.columnOf(top_, offset));
    top_hidden_ = (std::max(0, row.lineNumber()) * lineHeight()) + hidden;
    top_canvas_ = 0;
    moveTop(0);
}

void EditorView::documentEdited(const Text& old, const Change& change) {
    setCardLine(-1);
    setShownChange(-1);
    const std::size_t top = layouts_.at(top_).begin;
    layouts_.edited(document_->text(), change);
    tellEdit(old, change);
    if (!canFold()) { // it is too large now
        layouts_.setFolded({});
    }
    top_ = layouts_.visible(layouts_.blockOf(moved(top, change)));
    top_hidden_ = std::min(top_hidden_, layouts_.height(top_));
    for (Caret& caret : carets_) {
        caret = Caret{{.anchor = moved(caret.anchor, change), .caret = moved(caret.caret, change)}};
    }
    normalizeCarets();
    ++revision_;
    updateWidths();
    moveTop(0);
    update();
    Q_EMIT selectionChanged();
    Q_EMIT scrolled();
}

// ---------------------------------------------------------------- syntax colors

void EditorView::updatePolish() {
    if (!started_) {
        return;
    }
    if (revision_ == 0 || document_ == nullptr) {
        return;
    }
    BlockId last = top_;
    double y = layouts_.height(top_) - top_hidden_;
    for (auto id = layouts_.next(top_); id && y < height(); id = layouts_.next(*id)) {
        last = *id;
        y += layouts_.height(*id);
    }
    document_->highlighter().show(this, layouts_.at(top_).begin, layouts_.at(last).end);
}

void EditorView::updateSyntax() {
    if (!started_) {
        return;
    }
    if (color_fade_.state() == QAbstractAnimation::Running) {
        color_fade_.stop();
        layouts_.setFade(1);
    }
    if (layouts_.updateSyntax()) {
        color_fade_.start(); // without a duration, this is the end of the fade
    }
}

void EditorView::updateColors() {
    if (!started_) {
        return;
    }
    TextLayouts::SyntaxColors colors;
    colors.fill(text_color_);
    const auto known = std::min(static_cast<std::size_t>(syntax_colors_.size()), colors.size() - 1);
    std::ranges::copy(syntax_colors_.first(static_cast<qsizetype>(known)), colors.begin() + 1);
    if (layouts_.setSyntaxColors(colors)) {
        color_fade_.stop();
        layouts_.setFade(1);
    }
    update();
}

// ---------------------------------------------------------------- metrics

void EditorView::updateMetrics() {
    if (!started_) {
        return;
    }
    const std::size_t top = layouts_.at(top_).begin;
    layouts_.setFont(font_, window() != nullptr ? window()->effectiveDevicePixelRatio() : 1);
    gutter_digits_ = 0;
    measureBlame();
    updateWidths();
    showTop(top, 0);
    updateInputMethod(Qt::ImCursorRectangle);
    update();
}

void EditorView::updateTabs() {
    if (!started_) {
        return;
    }
    const Indentation indentation = document_->indentation();
    layouts_.setTabSize(indentation.tabs ? indentation.width : usual_tab_size);
    update();
}

void EditorView::updateWidths() {
    if (!started_) {
        return;
    }
    if (line_numbers_) {
        const auto digits = static_cast<int>(std::to_string(text().line_count()).size());
        gutter_digits_ = std::max(digits, fewest_gutter_digits);
    } else {
        gutter_digits_ = 0;
    }
    blame_width_ = wantedBlameWidth();
    gutter_width_ =
        blame_width_ + arrowRoom() +
        (line_numbers_ ? std::ceil((gutter_digits_ + 3) * layouts_.characterWidth()) : markRoom());
    layouts_.setWrap(width() - gutter_width_ - layouts_.characterWidth(), wrap_);
}

void EditorView::componentComplete() {
    QQuickItem::componentComplete();
    start();
}

void EditorView::start() {
    if (!std::exchange(started_, true)) {
        updateColors();
        updateMetrics();
        load();
    }
}

void EditorView::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (now.size() == before.size() || !started_) {
        return;
    }
    polish();
    // The first visible text stays, also when it wraps in another way.
    const int row = std::max(0, static_cast<int>(top_hidden_ / lineHeight()));
    const std::size_t top =
        layouts_.offsetOf(top_, layouts_.at(top_).layout->lineAt(row).textStart());
    const double hidden = top_hidden_ - (row * lineHeight());
    updateWidths();
    showTop(top, hidden);
    update();
    Q_EMIT scrolled();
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

void EditorView::setWrap(bool wrap) {
    if (wrap != wrap_) {
        const std::size_t top = started_ ? layouts_.at(top_).begin : 0;
        wrap_ = wrap;
        scroll_x_ = 0;
        updateWidths();
        showTop(top, 0);
        update();
        Q_EMIT wrapChanged();
        Q_EMIT scrolled();
    }
}

void EditorView::setLineNumbers(bool shown) {
    if (shown != line_numbers_) {
        const std::size_t top = started_ ? layouts_.at(top_).begin : 0;
        line_numbers_ = shown;
        updateWidths();
        showTop(top, 0);
        update();
        Q_EMIT lineNumbersChanged();
    }
}

void EditorView::setTopInset(double inset) {
    if (inset == top_inset_) {
        return;
    }
    const bool at_start = top_ == BlockId{} && top_hidden_ <= 0;
    top_inset_ = inset;
    if (at_start) {
        top_hidden_ = -inset;
    }
    moveTop(0);
    update();
    Q_EMIT topInsetChanged();
    Q_EMIT scrolled();
}

void EditorView::setSearch(Search* search) {
    if (search == search_) {
        return;
    }
    if (search_ != nullptr) {
        search_->disconnect(this);
    }
    search_ = search;
    if (search != nullptr) {
        connect(search, &Search::matchesChanged, this, &QQuickItem::update);
        connect(search, &Search::matchShown, this, &EditorView::showMatch);
    }
    update();
    Q_EMIT searchChanged();
}

void EditorView::showMatch(const Match& match, bool select) {
    if (select) {
        setSelections({{.anchor = match.begin, .caret = match.end}}, 0);
        return;
    }
    const Caret end{{.anchor = match.end, .caret = match.end}};
    ensureVisible(Caret{{.anchor = match.begin, .caret = match.begin}});
    if (layouts_.blockOf(match.begin) == layouts_.blockOf(match.end)) {
        ensureVisible(end);
    }
}

void EditorView::showSelection() {
    ensureCaretVisible();
    const RowId row = rowOf(carets_[primary_]);
    if (const auto top = topOf(row.block)) {
        scrollBy(0, *top + (row.row * lineHeight()) - ((height() - lineHeight()) / 2));
    }
}

void EditorView::setBottomInset(double inset) {
    if (inset != bottom_inset_) {
        bottom_inset_ = inset;
        moveTop(0);
        update();
        Q_EMIT bottomInsetChanged();
    }
}

// ---------------------------------------------------------------- places

EditorView::RowId EditorView::rowOf(const Caret& caret) const {
    const BlockId id = layouts_.blockOf(caret.caret);
    const QTextLayout& layout = *layouts_.at(id).layout;
    const bool primary = &caret == &carets_[primary_];
    const int column = layouts_.columnOf(id, caret.caret) + (primary ? preedit_caret_ : 0);
    const QTextLine line = layout.lineForTextPosition(column);
    const int row = line.isValid() ? line.lineNumber() : layout.lineCount() - 1;
    if (caret.row_end && layout.lineAt(row).textStart() == column) {
        if (row > 0) {
            return {.block = id, .row = row - 1};
        }
        if (id.part > 0) {
            const BlockId before{.line = id.line, .part = id.part - 1};
            return {.block = before, .row = layouts_.at(before).rows() - 1};
        }
    }
    return {.block = id, .row = row};
}

std::optional<EditorView::RowId> EditorView::rowFrom(RowId row, std::ptrdiff_t rows) const {
    std::ptrdiff_t target = row.row + rows;
    BlockId block = row.block;
    while (target < 0) {
        const auto before = layouts_.previous(block);
        if (!before) {
            return std::nullopt;
        }
        block = *before;
        target += layouts_.at(block).rows();
    }
    while (target >= layouts_.at(block).rows()) {
        target -= layouts_.at(block).rows();
        const auto after = layouts_.next(block);
        if (!after) {
            return std::nullopt;
        }
        block = *after;
    }
    return RowId{.block = block, .row = static_cast<int>(target)};
}

EditorView::Place EditorView::placeInRow(RowId row, double x) const {
    const TextLayouts::Block& block = layouts_.at(row.block);
    const QTextLine line = block.layout->lineAt(row.row);
    const int column = line.xToCursor(x);
    const std::size_t offset = layouts_.offsetOf(row.block, column);
    const bool last_row = row.row + 1 == block.rows();
    const bool end = column == line.textStart() + line.textLength();
    const bool goes_on =
        !last_row || (offset == block.end && layouts_.blockOf(offset) != row.block);
    return {.offset = offset, .row_end = end && goes_on};
}

EditorView::Place EditorView::placeAt(QPointF point) const {
    const int first = std::max(0, static_cast<int>(top_hidden_ / lineHeight()));
    const double y = point.y() + top_hidden_ - (first * lineHeight());
    const auto rows = static_cast<std::ptrdiff_t>(std::floor(y / lineHeight()));
    const auto row = rowFrom({.block = top_, .row = first}, rows);
    if (!row) {
        return {.offset = rows < 0 ? 0 : text().size()};
    }
    return placeInRow(*row, point.x() - gutter_width_ + scroll_x_);
}

double EditorView::xOf(const Caret& caret) const {
    const RowId row = rowOf(caret);
    const bool primary = &caret == &carets_[primary_];
    const int column = layouts_.columnOf(row.block, caret.caret) + (primary ? preedit_caret_ : 0);
    return layouts_.at(row.block).layout->lineAt(row.row).cursorToX(column);
}

std::optional<double> EditorView::topOf(BlockId id) const {
    double y = -top_hidden_;
    BlockId block = top_;
    if (id < block) {
        while (y > -height()) {
            const auto before = layouts_.previous(block);
            if (!before) {
                break;
            }
            block = *before;
            y -= layouts_.height(block);
            if (block == id) {
                return y;
            }
        }
        return std::nullopt;
    }
    while (block != id) {
        y += layouts_.height(block);
        const auto after = layouts_.next(block);
        if (!after || y > height()) {
            return std::nullopt;
        }
        block = *after;
    }
    return y;
}

std::optional<QRectF> EditorView::caretRect(const Caret& caret) const {
    const RowId row = rowOf(caret);
    const auto top = topOf(row.block);
    if (!top) {
        return std::nullopt;
    }
    const double caret_height = std::round(lineHeight() * 0.84);
    return QRectF(gutter_width_ + xOf(caret) - scroll_x_,
                  *top + (row.row * lineHeight()) + ((lineHeight() - caret_height) / 2),
                  caret_width, caret_height);
}

// Where the main caret is drawn. Far away if it is not near the view.
QPointF EditorView::caretPoint() const {
    const auto rect = caretRect(carets_[primary_]);
    return rect ? rect->topLeft() : QPointF(0, 1e6);
}

std::size_t EditorView::step(std::size_t from, bool forward, Unit unit) const {
    const BlockId id = layouts_.blockOf(from);
    const TextLayouts::Block& block = layouts_.at(id);
    const auto mode = unit == Unit::Word ? QTextLayout::SkipWords : QTextLayout::SkipCharacters;
    const int column = layouts_.columnOf(id, from);
    if (forward) {
        if (from >= block.end) {
            const auto after = layouts_.next(id);
            return after ? text().line_start(after->line) : text().size();
        }
        return layouts_.offsetOf(id, block.layout->nextCursorPosition(column, mode));
    }
    if (column > 0) {
        return layouts_.offsetOf(id, block.layout->previousCursorPosition(column, mode));
    }
    if (id.part > 0) {
        const BlockId before{.line = id.line, .part = id.part - 1};
        const QTextLayout& layout = *layouts_.at(before).layout;
        const auto end = static_cast<int>(layout.text().size());
        return layouts_.offsetOf(before, layout.previousCursorPosition(end, mode));
    }
    return id.line > 0 ? text().line_end(layouts_.folded().previous(id.line)) : 0;
}

EditorView::TextRange EditorView::unitAt(std::size_t offset, Unit unit) const {
    if (unit == Unit::Character) {
        return {.begin = offset, .end = offset};
    }
    if (unit == Unit::Line) {
        const std::size_t line = text().line_of(offset);
        return {.begin = text().line_start(line),
                .end =
                    line + 1 < text().line_count() ? text().line_start(line + 1) : text().size()};
    }
    const BlockId id = layouts_.blockOf(offset);
    const QTextLayout& layout = *layouts_.at(id).layout;
    const int column = layouts_.columnOf(id, offset);
    const int begin = layout.previousCursorPosition(
        std::min(column + 1, static_cast<int>(layout.text().size())), QTextLayout::SkipWords);
    int end = layout.nextCursorPosition(begin, QTextLayout::SkipWords);
    while (end > begin + 1 && layout.text().at(end - 1).isSpace()) {
        --end;
    }
    return {.begin = layouts_.offsetOf(id, begin), .end = layouts_.offsetOf(id, end)};
}

// ---------------------------------------------------------------- scroll

double EditorView::scrollY() const {
    return (static_cast<double>(layouts_.folded().index_of(top_.line)) * lineHeight()) +
           top_hidden_;
}

void EditorView::scrollTo(double x, double y) {
    scrollBy(x - scroll_x_, y - scrollY());
}

void EditorView::scrollBy(double dx, double dy) {
    const double x = wrap_ ? 0 : std::max(0.0, scroll_x_ + dx);
    const std::tuple before(scroll_x_, top_, top_hidden_);
    scroll_x_ = x;
    moveTop(dy);
    if (before != std::tuple(scroll_x_, top_, top_hidden_)) {
        scrollChanged();
    }
}

void EditorView::scrollChanged() {
    updateInputMethod(Qt::ImCursorRectangle);
    update();
    Q_EMIT scrolled();
}

void EditorView::moveTop(double dy) {
    if (!started_) {
        return;
    }
    double hidden = top_hidden_ + dy;
    if (std::abs(dy) > jump_height) {
        const auto lines = static_cast<std::ptrdiff_t>(dy / lineHeight());
        const auto target =
            static_cast<std::ptrdiff_t>(layouts_.folded().index_of(top_.line)) + lines;
        const auto last = static_cast<std::ptrdiff_t>(layouts_.shownLines() - 1);
        top_ = {.line = layouts_.folded().line_at(
                    static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(target, 0, last)))};
        top_canvas_ = 0;
        hidden = target < 0 ? -top_inset_ : hidden - (static_cast<double>(lines) * lineHeight());
    }
    const auto up = [&] {
        while (hidden < 0) {
            const auto before = layouts_.previous(top_);
            if (!before) { // the bar at the top covers no text at the start
                hidden = std::max(hidden, -top_inset_);
                return;
            }
            top_ = *before;
            hidden += layouts_.height(top_);
            top_canvas_ -= layouts_.height(top_);
        }
    };
    up();
    while (hidden >= layouts_.height(top_)) {
        const auto after = layouts_.next(top_);
        if (!after) {
            break;
        }
        hidden -= layouts_.height(top_);
        top_canvas_ += layouts_.height(top_);
        top_ = *after;
    }

    // The end of the text does not go up further than some rows above the lower edge.
    double bottom = -hidden;
    std::optional<BlockId> block = top_;
    while (block && bottom < height()) {
        bottom += layouts_.height(*block);
        block = layouts_.next(*block);
    }
    if (!block) {
        const double end = bottom + (empty_rows_at_end * lineHeight()) + bottom_inset_;
        if (end < height()) {
            hidden -= height() - end;
            up();
        }
    }
    top_hidden_ = hidden;
}

double EditorView::topLine() const {
    // The rows of the line above the part at the top are hidden too.
    double above = std::max(0.0, top_hidden_);
    double all = 0;
    for (std::optional<BlockId> id = BlockId{.line = top_.line}; id && id->line == top_.line;
         id = layouts_.next(*id)) {
        above += id->part < top_.part ? layouts_.height(*id) : 0;
        all += layouts_.height(*id);
        if (id->part > top_.part + 4) { // a very long line: about right
            break;
        }
    }
    return static_cast<double>(top_.line) + std::min(0.999, above / std::max(1.0, all));
}

void EditorView::showLine(double line) {
    line = std::clamp(line, 0.0, static_cast<double>(text().line_count()));
    const auto whole = std::min(static_cast<std::size_t>(line), text().line_count() - 1);
    top_ = {.line = whole};
    top_canvas_ = 0;
    top_hidden_ = (line - static_cast<double>(whole)) * layouts_.height(top_);
    if (line <= 0) {
        top_hidden_ = -top_inset_;
    }
    moveTop(0);
    scrollChanged();
}

double EditorView::scrollPosition() const {
    const double inside = std::max(0.0, top_hidden_) / layouts_.height(top_);
    return (static_cast<double>(layouts_.folded().index_of(top_.line)) +
            (top_.part == 0 ? inside : 0)) /
           static_cast<double>(layouts_.shownLines());
}

double EditorView::visiblePart() const {
    return height() / lineHeight() / static_cast<double>(layouts_.shownLines());
}

void EditorView::scrollToPart(double position) {
    Q_EMIT scrolledByUser();
    const double lines =
        std::clamp(position, 0.0, 1.0) * static_cast<double>(layouts_.shownLines());
    const auto line = std::min(static_cast<std::size_t>(lines), layouts_.shownLines() - 1);
    top_ = {.line = layouts_.folded().line_at(line)};
    top_canvas_ = 0;
    top_hidden_ = (lines - static_cast<double>(line)) * layouts_.height(top_);
    moveTop(0);
    scrollChanged();
}

void EditorView::ensureVisible(const Caret& caret) {
    if (width() <= 0 || height() <= 0) {
        return;
    }
    reveal(caret.caret);
    const RowId row = rowOf(caret);
    const auto top = topOf(row.block);
    const double lowest = std::max(lineHeight(), height() - bottom_inset_);
    if (!top) { // far away, so it comes to the middle
        top_ = row.block;
        top_hidden_ = row.row * lineHeight();
        top_canvas_ = 0;
        moveTop(-std::floor(height() / lineHeight() / 2) * lineHeight());
        wheel_glide_.stop();
        scrollChanged();
    } else {
        const double y = *top + (row.row * lineHeight());
        const double dy = y < top_inset_              ? y - top_inset_
                          : y + lineHeight() > lowest ? y + lineHeight() - lowest
                                                      : 0.0;
        if (dy != 0) {
            wheel_glide_.stop();
            scrollBy(0, dy);
        }
    }
    if (!wrap_) {
        const double x = xOf(caret) - scroll_x_;
        const double room = width() - gutter_width_;
        const double margin = std::min(40.0, room / 4);
        if (x < 0) {
            scrollBy(x - margin, 0);
        } else if (x + caret_width > room) {
            scrollBy(x + caret_width - room + margin, 0);
        }
    }
}

// ---------------------------------------------------------------- carets

Selections EditorView::selections() const {
    return {carets_.begin(), carets_.end()};
}

QString EditorView::placeText() const {
    const Caret& caret = carets_[primary_];
    const QLocale locale;
    const QString line = locale.toString(qulonglong{text().line_of(caret.caret) + 1});
    const std::size_t from =
        caret.empty() ? text().line_start(text().line_of(caret.caret)) : caret.begin();
    const std::size_t to = caret.empty() ? caret.caret : caret.end();
    if (to - from > most_counted_text) { // counting would make each key slow
        return caret.empty()
                   ? tr("Ln %1").arg(line)
                   : tr("Ln %1, Sel %2")
                         .arg(line, locale.formattedDataSize(static_cast<qint64>(to - from)));
    }
    std::size_t characters = 0;
    for (std::size_t at = from; at < to;) {
        const std::string_view run = text().run_at(at).substr(0, to - at);
        characters += static_cast<std::size_t>(std::ranges::count_if(
            run, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
        at += run.size();
    }
    return caret.empty()
               ? tr("Ln %1, Col %2").arg(line, locale.toString(qulonglong{characters + 1}))
               : tr("Ln %1, Sel %2").arg(line, locale.toString(qulonglong{characters}));
}

void EditorView::setCaret(std::size_t offset, bool select) {
    offset = std::min(offset, text().size());
    const QPointF before = caretPoint();
    const std::size_t anchor = select ? carets_[primary_].anchor : offset;
    carets_ = {Caret{{.anchor = anchor, .caret = offset}}};
    primary_ = 0;
    document_->sealUndoStep();
    caretsMoved(before);
}

void EditorView::setSelections(const Selections& selections, std::size_t primary) {
    if (selections.empty()) {
        return;
    }
    const QPointF before = caretPoint();
    carets_.clear();
    for (const Selection& selection : selections) {
        carets_.push_back(Caret{{.anchor = std::min(selection.anchor, text().size()),
                                 .caret = std::min(selection.caret, text().size())}});
    }
    primary_ = std::min(primary, carets_.size() - 1);
    normalizeCarets();
    document_->sealUndoStep();
    caretsMoved(before);
}

// Sorts the carets, and makes one of those that touch each other.
void EditorView::normalizeCarets() {
    if (carets_.size() < 2) {
        return;
    }
    const std::size_t place = carets_[primary_].caret;
    std::ranges::stable_sort(
        carets_, {}, [](const Caret& caret) { return std::pair(caret.begin(), caret.end()); });
    std::vector<Caret> merged;
    for (const Caret& caret : carets_) {
        if (merged.empty() || caret.begin() > merged.back().end() ||
            (caret.begin() == merged.back().end() && !caret.empty() && !merged.back().empty())) {
            merged.push_back(caret);
            continue;
        }
        Caret& last = merged.back();
        const bool forward = last.empty() ? caret.caret >= caret.anchor : last.caret > last.anchor;
        const std::size_t begin = last.begin();
        const std::size_t end = std::max(last.end(), caret.end());
        if (begin != last.begin() || end != last.end()) {
            last = Caret{{.anchor = forward ? begin : end, .caret = forward ? end : begin}};
        }
    }
    carets_ = std::move(merged);
    primary_ = 0;
    while (primary_ + 1 < carets_.size() && carets_[primary_].end() < place) {
        ++primary_;
    }
}

void EditorView::caretsMoved(QPointF before) {
    ensureCaretVisible();
    const bool moves = motion_ == 2;
    showChangedCarets();
    pulseBracket();
    // The caret starts the glide where it is now drawn, also in the middle of a glide.
    for (auto* glide : {&caret_glide_, &line_glide_}) {
        const QPointF rest = glide->state() == QAbstractAnimation::Running
                                 ? glide->currentValue().toPointF()
                                 : QPointF();
        const QPointF distance = before + rest - caretPoint();
        glide->stop();
        if (moves && !distance.isNull() && std::abs(distance.y()) < height()) {
            glide->setStartValue(distance);
            glide->start();
        }
    }
    document_->view.selections = selections();
    document_->view.primary = primary_;
    restartBlink();
    updateInputMethod();
    update();
    Q_EMIT selectionChanged();
}

// Carets that are gone fade, and a new one comes from the nearest one that was there.
void EditorView::showChangedCarets() {
    gone_carets_.clear();
    if (motion_ == 0 || drawn_carets_.size() == carets_.size() ||
        drawn_carets_.size() > most_animated_carets || carets_.size() > most_animated_carets) {
        return;
    }
    const auto same = [](const QRectF& a, const QRectF& b) {
        return (a.topLeft() - b.topLeft()).manhattanLength() < 1;
    };
    std::vector<QRectF> now;
    std::optional<std::size_t> added;
    for (const Caret& caret : carets_) {
        const auto rect = caretRect(caret);
        if (!rect) {
            continue;
        }
        now.push_back(*rect);
        if (std::ranges::none_of(drawn_carets_,
                                 [&](const QRectF& old) { return same(old, *rect); })) {
            added = caret.caret;
        }
    }
    if (carets_.size() < drawn_carets_.size()) {
        std::ranges::copy_if(drawn_carets_, std::back_inserter(gone_carets_),
                             [&](const QRectF& old) {
                                 return std::ranges::none_of(
                                     now, [&](const QRectF& rect) { return same(old, rect); });
                             });
        caret_fade_.start();
    } else if (motion_ == 2 && added && carets_.size() == drawn_carets_.size() + 1) {
        const QRectF place =
            caretRect(Caret{{.anchor = *added, .caret = *added}}).value_or(QRectF());
        const auto from = std::ranges::min_element(drawn_carets_, {}, [&](const QRectF& old) {
            return (old.topLeft() - place.topLeft()).manhattanLength();
        });
        if (from != drawn_carets_.end()) {
            new_caret_ = *added;
            new_caret_glide_.setStartValue(from->topLeft() - place.topLeft());
            new_caret_glide_.start();
        }
    }
}

void EditorView::pulseBracket() {
    const std::size_t caret = carets_[primary_].caret;
    std::optional<BracketPair> found;
    if (motion_ > 0 && carets_.size() == 1 && carets_[0].empty()) {
        const std::size_t begin = caret - std::min(caret, bracket_reach);
        found = matching_bracket(text(), caret,
                                 document_->highlighter().spans(
                                     this, begin, std::min(caret + bracket_reach, text().size())));
    }
    if (found && found != bracket_) {
        bracket_pulse_.start();
    } else if (!found) {
        bracket_pulse_.stop();
    }
    bracket_ = found;
}

double EditorView::pulseOf(const QVariantAnimation& pulse) const {
    return pulse.state() == QAbstractAnimation::Running ? pulse.currentValue().toDouble() : 0;
}

void EditorView::setMotion(int motion) {
    if (motion == motion_) {
        return;
    }
    motion_ = motion;
    if (motion < 2) {
        for (QVariantAnimation* glide :
             {&caret_glide_, &line_glide_, &wheel_glide_, &new_caret_glide_}) {
            glide->stop();
        }
    }
    color_fade_.setDuration(motion > 0 ? color_fade_time : 0);
    // Without motion, the caret is on or off, like in other programs.
    blink_.setKeyValues(motion > 0
                            ? QVariantAnimation::KeyValues{{0, 1.0},
                                                           {0.4, 1.0},
                                                           {0.55, weakest_caret},
                                                           {0.85, weakest_caret},
                                                           {1, 1.0}}
                            : QVariantAnimation::KeyValues{
                                  {0, 1.0}, {0.5, 1.0}, {0.501, 0.0}, {0.999, 0.0}, {1, 1.0}});
    update();
    Q_EMIT motionChanged();
}

void EditorView::restartBlink() {
    blink_.stop();
    if (hasActiveFocus() && QGuiApplication::styleHints()->cursorFlashTime() > 0) {
        blink_.start();
    }
    update();
}

} // namespace ord
