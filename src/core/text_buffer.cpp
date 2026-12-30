// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/text_buffer.h"

#include <algorithm>
#include <cstring>

namespace ord {

Change merged(const Change& first, const Change& second) {
    const std::size_t begin = std::min(first.offset, second.offset);
    // The end of both, in the text between the two changes
    const std::size_t end = std::max(first.offset + first.inserted, second.offset + second.removed);
    return {.offset = begin,
            .removed = end - first.inserted + first.removed - begin,
            .inserted = end - second.removed + second.inserted - begin};
}

std::size_t moved(std::size_t offset, const Change& change) {
    if (offset <= change.offset) {
        return offset;
    }
    if (offset < change.offset + change.removed) {
        return change.offset + change.inserted;
    }
    return offset - change.removed + change.inserted;
}

void TextBuffer::replace(std::size_t offset, std::size_t count, std::string_view with) {
    offset = std::min(offset, text_.size());
    count = std::min(count, text_.size() - offset);
    const Edit single{.offset = offset, .removed = count, .inserted = with};
    edit({&single, 1});
}

Change TextBuffer::edit(std::span<const Edit> edits, Selections before) {
    const bool nothing = std::ranges::all_of(
        edits, [](const Edit& edit) { return edit.removed == 0 && edit.inserted.empty(); });
    if (nothing) {
        return {};
    }
    const bool merge = continues_step(edits);

    const Text old = text_;
    detail::Tree done; // the new text before `rest`
    detail::Tree rest = text_.root_;
    std::size_t rest_offset = 0; // of `rest` in the old text
    Selections after;
    std::size_t inserted = 0;
    for (const Edit& edit : edits) {
        auto [unchanged, tail] = detail::split(rest, edit.offset - rest_offset);
        done = append(detail::concat(done, unchanged), edit.inserted);
        rest = detail::split(tail, edit.removed).right;
        rest_offset = edit.offset + edit.removed;
        inserted += edit.inserted.size();
        const std::size_t end = done ? done->bytes : 0;
        after.push_back({.anchor = end, .caret = end});
    }
    const std::size_t start = edits.front().offset;
    const Change change{.offset = start,
                        .removed = rest_offset - start,
                        .inserted = (done ? done->bytes : 0) - start};
    text_ = Text(detail::concat(done, rest));
    steps_.resize(done_);

    if (merge) {
        // The change that has the effect of the step so far, and then of this edit.
        Step& last = steps_.back();
        const Change first = last.change;
        const std::size_t offset = std::min(first.offset, change.offset);
        const std::size_t end =
            std::max(first.offset + first.inserted, change.offset + change.removed);
        last.change = {.offset = offset,
                       .removed = end - first.inserted + first.removed - offset,
                       .inserted = end - change.removed + change.inserted - offset};
        last.after = text_;
        last.selections_after = std::move(after);
    } else {
        steps_.push_back({.before = old,
                          .after = text_,
                          .change = change,
                          .selections_before = std::move(before),
                          .selections_after = std::move(after)});
        done_ = steps_.size();
    }
    sealed_ = false;
    inserting_ = inserted > 0;
    return change;
}

// Typing goes on where the last insertion ended. Deletes go on at the place of the last delete.
bool TextBuffer::continues_step(std::span<const Edit> edits) const {
    if (sealed_ || done_ == 0 || steps_[done_ - 1].selections_after.size() != edits.size()) {
        return false;
    }
    const Selections& places = steps_[done_ - 1].selections_after;
    const auto all = [&](auto condition) {
        for (std::size_t i = 0; i < edits.size(); ++i) {
            if (!condition(edits[i], places[i].caret)) {
                return false;
            }
        }
        return true;
    };
    if (inserting_) {
        return all([](const Edit& edit, std::size_t place) {
            return edit.removed == 0 && edit.offset == place && !edit.inserted.contains('\n');
        });
    }
    return all([](const Edit& edit, std::size_t place) {
               return edit.inserted.empty() && edit.offset + edit.removed == place;
           }) ||
           all([](const Edit& edit, std::size_t place) {
               return edit.inserted.empty() && edit.offset == place;
           });
}

void TextBuffer::set_selections_after(Selections after) {
    if (done_ > 0) {
        steps_[done_ - 1].selections_after = std::move(after);
        sealed_ = true;
    }
}

detail::Tree TextBuffer::append(detail::Tree tree, std::string_view content) {
    while (!content.empty()) {
        if (!chunk_ || chunk_used_ == Text::max_piece) {
            chunk_ = std::make_shared_for_overwrite<char[]>(Text::max_piece);
            chunk_used_ = 0;
        }
        char* target = chunk_.get() + chunk_used_;
        const std::string_view part = content.substr(0, Text::max_piece - chunk_used_);
        std::memcpy(target, part.data(), part.size());
        const auto size = static_cast<std::uint32_t>(part.size());
        const std::uint32_t newlines = detail::count_newlines(part);

        // Typing continues the piece before it, so a typed word is one piece.
        detail::Piece piece;
        detail::Tree rest = tree ? detail::pop_back(tree, piece) : nullptr;
        const bool same_chunk =
            tree && !piece.data.owner_before(chunk_) && !chunk_.owner_before(piece.data);
        if (same_chunk && piece.data.get() + piece.size == target) {
            piece.size += size;
            piece.newlines += newlines;
            tree = std::move(rest);
        } else {
            piece = {.data = std::shared_ptr<const char>(chunk_, target),
                     .size = size,
                     .newlines = newlines};
        }
        tree = detail::join(tree, piece, nullptr);

        chunk_used_ += part.size();
        content.remove_prefix(part.size());
    }
    return tree;
}

std::optional<TextBuffer::Restored> TextBuffer::undo() {
    if (!can_undo()) {
        return std::nullopt;
    }
    const Step& step = steps_[--done_];
    text_ = step.before;
    sealed_ = true;
    return Restored{.change = {.offset = step.change.offset,
                               .removed = step.change.inserted,
                               .inserted = step.change.removed},
                    .selections = step.selections_before};
}

std::optional<TextBuffer::Restored> TextBuffer::redo() {
    if (!can_redo()) {
        return std::nullopt;
    }
    const Step& step = steps_[done_++];
    text_ = step.after;
    sealed_ = true;
    return Restored{.change = step.change, .selections = step.selections_after};
}

} // namespace ord
