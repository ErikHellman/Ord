// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// What the editor tells screen readers.
#include "core/utf8.h"
#include "editor_view.h"

#include <QAccessible>
#include <QTextBoundaryFinder>

#include <algorithm>

namespace ord {

namespace {

// Longer changes only say that there is new text.
constexpr std::size_t most_told = 100'000;

QString piece(const Text& text, std::size_t offset, std::size_t count) {
    return QString::fromStdU16String(utf8::to_utf16(text.substr(offset, count)));
}

} // namespace

const Utf16Index& EditorView::utf16() const {
    utf16_.update(text());
    return utf16_;
}

std::pair<std::size_t, std::size_t> EditorView::textAround(std::size_t offset, Around part) const {
    const BlockId id = layouts_.blockOf(offset);
    const TextLayouts::Block& block = layouts_.at(id);
    // The line break belongs to the last row of a line.
    const std::size_t end = id.part + 1 < block.parts           ? block.end
                            : id.line + 1 < text().line_count() ? text().line_start(id.line + 1)
                                                                : text().size();
    if (part == Around::Line) {
        return {block.begin, end};
    }
    if (offset >= block.end && part != Around::Row) {
        return {block.end, end};
    }
    const int column = layouts_.columnOf(id, offset);
    if (part == Around::Row) {
        const QTextLine row = block.layout->lineForTextPosition(column);
        if (!row.isValid()) {
            return {block.begin, end};
        }
        const bool last = row.lineNumber() + 1 == block.layout->lineCount();
        return {layouts_.offsetOf(id, row.textStart()),
                last ? end : layouts_.offsetOf(id, row.textStart() + row.textLength())};
    }
    QTextBoundaryFinder finder(part == Around::Word       ? QTextBoundaryFinder::Word
                               : part == Around::Sentence ? QTextBoundaryFinder::Sentence
                                                          : QTextBoundaryFinder::Grapheme,
                               block.layout->text());
    finder.setPosition(column);
    if (!finder.isAtBoundary()) {
        finder.toPreviousBoundary();
    }
    auto first = static_cast<int>(std::max<qsizetype>(finder.position(), 0));
    auto next = static_cast<int>(finder.toNextBoundary());
    if (part == Around::Word) {
        // The spaces after a word belong to it. Screen readers expect this.
        const QString line = block.layout->text();
        const auto space = [&line](int at) { return at < line.size() && line[at].isSpace(); };
        if (first > 0 && space(first)) {
            finder.setPosition(first);
            first = static_cast<int>(std::max<qsizetype>(finder.toPreviousBoundary(), 0));
        }
        while (next > 0 && space(next)) {
            ++next;
        }
    }
    return {layouts_.offsetOf(id, first), next < 0 ? block.end : layouts_.offsetOf(id, next)};
}

void EditorView::replaceText(std::size_t begin, std::size_t end, const QString& with) {
    if (revision_ == 0) {
        return;
    }
    commitComposition();
    setSelections({{.anchor = begin, .caret = end}}, 0);
    replaceSelections(with.toStdString());
    document_->sealUndoStep();
}

std::optional<QRectF> EditorView::characterRect(std::size_t offset) const {
    const auto [begin, end] = textAround(offset, Around::Character);
    const auto left = caretRect(Caret{{.anchor = begin, .caret = begin}});
    const auto right = caretRect(Caret{{.anchor = end, .caret = end}, -1, true});
    if (!left) {
        return std::nullopt;
    }
    const bool same_row = right && right->top() == left->top() && right->left() > left->left();
    return QRectF(left->topLeft(),
                  QSizeF(same_row ? right->left() - left->left() : left->width(), left->height()));
}

void EditorView::showOffset(std::size_t offset) {
    ensureVisible(Caret{{.anchor = offset, .caret = offset}});
}

void EditorView::tellEdit(const Text& old, const Change& change) {
    if (!QAccessible::isActive()) {
        return;
    }
    utf16_.update(old);
    const auto at = static_cast<int>(utf16_.unit_at(change.offset));
    const QString removed = piece(old, change.offset, std::min(change.removed, most_told));
    const QString inserted = piece(text(), change.offset, std::min(change.inserted, most_told));
    if (!removed.isEmpty()) {
        QAccessibleTextRemoveEvent event(this, at, removed);
        QAccessible::updateAccessibility(&event);
    }
    if (!inserted.isEmpty()) {
        QAccessibleTextInsertEvent event(this, at, inserted);
        QAccessible::updateAccessibility(&event);
    }
}

// Once for all that happens in one key press
void EditorView::tellCaret() {
    if (telling_ || !QAccessible::isActive()) {
        return;
    }
    telling_ = true;
    QMetaObject::invokeMethod(
        this,
        [this] {
            telling_ = false;
            if (revision_ == 0) {
                return;
            }
            const Caret& caret = carets_[primary_];
            const std::pair now(static_cast<int>(utf16().unit_at(caret.anchor)),
                                static_cast<int>(utf16().unit_at(caret.caret)));
            if (now == told_selection_) {
                return;
            }
            const bool selected = now.first != now.second;
            const bool was_selected = told_selection_.first != told_selection_.second;
            told_selection_ = now;
            QAccessibleTextCursorEvent moved(this, now.second);
            QAccessible::updateAccessibility(&moved);
            if (selected || was_selected) {
                QAccessibleTextSelectionEvent event(this, std::min(now.first, now.second),
                                                    std::max(now.first, now.second));
                event.setCursorPosition(now.second);
                QAccessible::updateAccessibility(&event);
            }
        },
        Qt::QueuedConnection);
}

} // namespace ord
