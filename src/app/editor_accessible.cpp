// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "editor_accessible.h"

#include "core/utf8.h"
#include "editor_view.h"

#include <algorithm>

namespace ord {

namespace {

// More than this in one answer would stop the window for too long.
constexpr std::size_t most_text = 4'000'000;

QAccessibleInterface* make_accessible(const QString& name, QObject* object) {
    if (name == QLatin1String("ord::EditorView")) {
        if (auto* view = qobject_cast<EditorView*>(object)) {
            return new EditorAccessible(view); // Qt owns it
        }
    }
    return nullptr;
}

} // namespace

EditorAccessible::EditorAccessible(EditorView* view) : QAccessibleQuickItem(view) {}

void EditorAccessible::install() {
    QAccessible::installFactory(make_accessible);
}

EditorView& EditorAccessible::view() const {
    return *static_cast<EditorView*>(item());
}

QAccessible::State EditorAccessible::state() const {
    QAccessible::State state = QAccessibleQuickItem::state();
    state.focusable = true;
    state.focused = view().hasActiveFocus();
    state.editable = true;
    state.readOnly = false;
    state.multiLine = true;
    state.selectableText = true;
    return state;
}

void* EditorAccessible::interface_cast(QAccessible::InterfaceType type) {
    if (type == QAccessible::TextInterface) {
        return static_cast<QAccessibleTextInterface*>(this);
    }
    if (type == QAccessible::EditableTextInterface) {
        return static_cast<QAccessibleEditableTextInterface*>(this);
    }
    return QAccessibleQuickItem::interface_cast(type);
}

// ---------------------------------------------------------------- places

std::size_t EditorAccessible::byteAt(int unit) const {
    return view().utf16().byte_at(static_cast<std::size_t>(std::max(unit, 0)));
}

int EditorAccessible::unitAt(std::size_t byte) const {
    return static_cast<int>(view().utf16().unit_at(byte));
}

int EditorAccessible::characterCount() const {
    return static_cast<int>(view().utf16().units());
}

EditorAccessible::Range EditorAccessible::rangeAt(std::size_t place,
                                                  QAccessible::TextBoundaryType boundary) const {
    if (boundary == QAccessible::NoBoundary) {
        return {.begin = 0, .end = view().text().size()};
    }
    const auto [begin, end] = view().textAround(
        place, boundary == QAccessible::CharBoundary       ? EditorView::Around::Character
               : boundary == QAccessible::WordBoundary     ? EditorView::Around::Word
               : boundary == QAccessible::SentenceBoundary ? EditorView::Around::Sentence
               : boundary == QAccessible::LineBoundary     ? EditorView::Around::Row
                                                           : EditorView::Around::Line);
    return {.begin = begin, .end = end};
}

// ---------------------------------------------------------------- text

QString EditorAccessible::tell(Range range, int* start, int* end) const {
    *start = unitAt(range.begin);
    *end = unitAt(range.end);
    return text(*start, *end);
}

QString EditorAccessible::text(int start, int end) const {
    const std::size_t from = byteAt(start);
    const std::size_t to = end < 0 ? view().text().size() : byteAt(end);
    return to <= from ? QString()
                      : QString::fromStdU16String(utf8::to_utf16(
                            view().text().substr(from, std::min(to - from, most_text))));
}

QString EditorAccessible::textAtOffset(int offset, QAccessible::TextBoundaryType boundary,
                                       int* start, int* end) const {
    return tell(rangeAt(byteAt(offset), boundary), start, end);
}

QString EditorAccessible::textBeforeOffset(int offset, QAccessible::TextBoundaryType boundary,
                                           int* start, int* end) const {
    const Range here = rangeAt(byteAt(offset), boundary);
    if (here.begin == 0) {
        *start = *end = 0;
        return {};
    }
    return tell(rangeAt(view().text().empty() ? 0 : here.begin - 1, boundary), start, end);
}

QString EditorAccessible::textAfterOffset(int offset, QAccessible::TextBoundaryType boundary,
                                          int* start, int* end) const {
    const Range here = rangeAt(byteAt(offset), boundary);
    if (here.end >= view().text().size()) {
        *start = *end = characterCount();
        return {};
    }
    return tell(rangeAt(here.end, boundary), start, end);
}

QString EditorAccessible::attributes(int /*offset*/, int* start, int* end) const {
    *start = 0;
    *end = characterCount();
    return {};
}

void EditorAccessible::replaceText(int start, int end, const QString& text) {
    const std::size_t from = byteAt(start);
    view().replaceText(from, std::max(from, end < 0 ? view().text().size() : byteAt(end)), text);
}

// ---------------------------------------------------------------- carets

int EditorAccessible::cursorPosition() const {
    return unitAt(view().caret());
}

void EditorAccessible::setCursorPosition(int position) {
    view().setCaret(byteAt(position));
}

int EditorAccessible::selectionCount() const {
    return static_cast<int>(
        std::ranges::count_if(view().selections(), [](const Selection& s) { return !s.empty(); }));
}

void EditorAccessible::selection(int index, int* start, int* end) const {
    *start = *end = 0;
    for (const Selection& selection : view().selections()) {
        if (!selection.empty() && index-- == 0) {
            *start = unitAt(selection.begin());
            *end = unitAt(selection.end());
        }
    }
}

void EditorAccessible::addSelection(int start, int end) {
    Selections all = view().selections();
    std::erase_if(all, [](const Selection& selection) { return selection.empty(); });
    all.push_back({.anchor = byteAt(start), .caret = byteAt(end)});
    view().setSelections(all, all.size() - 1);
}

void EditorAccessible::removeSelection(int index) {
    Selections all = view().selections();
    for (Selection& selection : all) {
        if (!selection.empty() && index-- == 0) {
            selection.anchor = selection.caret;
        }
    }
    view().setSelections(all, 0);
}

void EditorAccessible::setSelection(int index, int start, int end) {
    if (selectionCount() == 0) {
        addSelection(start, end);
        return;
    }
    Selections all = view().selections();
    std::size_t primary = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (!all[i].empty() && index-- == 0) {
            all[i] = {.anchor = byteAt(start), .caret = byteAt(end)};
            primary = i;
        }
    }
    view().setSelections(all, primary);
}

// ---------------------------------------------------------------- screen

QRect EditorAccessible::characterRect(int offset) const {
    const auto rect = view().characterRect(byteAt(offset));
    return rect ? QRectF(view().mapToGlobal(rect->topLeft()), rect->size()).toAlignedRect()
                : QRect();
}

int EditorAccessible::offsetAtPoint(const QPoint& point) const {
    const QPointF at = view().mapFromGlobal(point);
    return view().contains(at) ? unitAt(view().offsetAt(at)) : -1;
}

void EditorAccessible::scrollToSubstring(int start, int /*end*/) {
    view().showOffset(byteAt(start));
}

} // namespace ord
