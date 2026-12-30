// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// Hides lines of data files.
#include "editor_view.h"

#include <algorithm>

namespace ord {
namespace {

constexpr double arrow_room = 14;
constexpr double badge_width = 22;
constexpr double badge_gap = 8;

} // namespace

bool EditorView::canFold() const {
    return document_ != nullptr && document_->loaded() && can_fold(document_->language(), text());
}

const std::vector<Fold>& EditorView::foldable() const {
    if (!foldable_text_.same_as(text()) || foldable_language_ != &document_->language()) {
        foldable_text_ = text();
        foldable_language_ = &document_->language();
        foldable_ = canFold() ? find_folds(*foldable_language_, text().str()) : std::vector<Fold>();
    }
    return foldable_;
}

double EditorView::arrowRoom() const {
    return canFold() ? arrow_room : 0;
}

// The arrows of the lines that can fold are between the numbers and the marks.
double EditorView::arrowLeft() const {
    return gutter_width_ - arrow_room -
           (line_numbers_ ? 1.2 * layouts_.characterWidth() : markRoom());
}

QRectF EditorView::badgeRect(BlockId id, double top) const {
    const TextLayouts::Block& block = layouts_.at(id);
    const QTextLine row = block.layout->lineAt(block.rows() - 1);
    constexpr double badge_height = 12;
    return {gutter_width_ - scroll_x_ + row.naturalTextWidth() + badge_gap,
            top + (block.rows() * lineHeight()) - ((lineHeight() + badge_height) / 2), badge_width,
            badge_height};
}

// The first visible row stays where it is.
void EditorView::setFolded(Folded folded) {
    const std::size_t top_line = top_.line;
    layouts_.setFolded(std::move(folded));
    if (layouts_.folded().hides(top_line)) {
        top_ = layouts_.visible(top_);
        top_hidden_ = 0;
    }
    top_canvas_ = 0;
    // A caret in a line that hides goes to the end of the line that stays.
    for (Caret& caret : carets_) {
        const std::size_t line = text().line_of(caret.caret);
        if (caret.empty() && layouts_.folded().hides(line)) {
            const std::size_t end = text().line_end(layouts_.folded().previous(line + 1));
            caret = Caret{{.anchor = end, .caret = end}};
        }
    }
    normalizeCarets();
    moveTop(0);
    Q_EMIT this->folded();
    Q_EMIT selectionChanged();
    scrollChanged();
}

bool EditorView::reveal(std::size_t offset) {
    const std::size_t line = text().line_of(offset);
    if (!layouts_.folded().hides(line)) {
        return false;
    }
    Folded folded = layouts_.folded();
    folded.reveal(line);
    layouts_.setFolded(std::move(folded));
    moveTop(0);
    Q_EMIT this->folded();
    scrollChanged();
    return true;
}

void EditorView::toggleFold(std::size_t line) {
    Folded folded = layouts_.folded();
    if (!folded.open(line)) {
        const auto& all = foldable();
        const auto found = std::ranges::lower_bound(all, line, {}, &Fold::first);
        if (found == all.end() || found->first != line) {
            return;
        }
        folded.fold(*found);
    }
    setFolded(std::move(folded));
}

void EditorView::runFold(CommandId command) {
    if (revision_ == 0 || !canFold()) {
        return;
    }
    Folded folded = layouts_.folded();
    const std::size_t line = text().line_of(caret());
    const std::vector<Fold>& all = foldable();
    switch (command) {
    case CommandId::Fold: {
        const Fold* smallest = nullptr;
        for (const Fold& fold : all) {
            if (fold.first <= line && line <= fold.end && folded.at(fold.first) == nullptr) {
                smallest = &fold; // a later one is in the earlier ones
            }
        }
        if (smallest == nullptr) {
            return;
        }
        folded.fold(*smallest);
        break;
    }
    case CommandId::Unfold:
        if (!folded.open(line)) {
            return;
        }
        break;
    case CommandId::FoldAll: {
        std::vector<Fold> folds = all;
        if (folds.size() > 1 && std::ranges::all_of(folds, [&](const Fold& fold) {
                return fold.end <= folds.front().end;
            })) {
            folds.erase(folds.begin());
        }
        folded.set(std::move(folds));
        break;
    }
    default:
        folded.set({});
        break;
    }
    setFolded(std::move(folded));
    ensureCaretVisible();
}

// After a file changed while no view showed it, only the parts that are still there fold.
void EditorView::restoreFolds(const std::vector<Fold>& folds) {
    Folded folded;
    if (!folds.empty()) {
        std::vector<Fold> known;
        std::ranges::copy_if(folds, std::back_inserter(known), [this](const Fold& fold) {
            return std::ranges::contains(foldable(), fold);
        });
        folded.set(std::move(known));
    }
    layouts_.setFolded(std::move(folded));
}

bool EditorView::clickFold(QPointF point) {
    if (!canFold()) {
        return false;
    }
    const BlockId id = layouts_.blockOf(placeAt(point).offset);
    const bool on_arrow = point.x() >= arrowLeft() - 2 && point.x() < arrowLeft() + arrow_room;
    const auto top = topOf(id);
    const bool on_badge = layouts_.folded().at(id.line) != nullptr && top &&
                          badgeRect(id, *top).adjusted(-4, -4, 4, 4).contains(point);
    if (!on_badge && !on_arrow) {
        return false;
    }
    const std::size_t line = id.line;
    if (layouts_.folded().at(line) == nullptr &&
        !std::ranges::binary_search(foldable(), line, {}, &Fold::first)) {
        return false;
    }
    toggleFold(line);
    return true;
}

} // namespace ord
