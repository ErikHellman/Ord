// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/text_buffer.h"

#include <algorithm>
#include <cstring>

namespace ord {

void TextBuffer::replace(std::size_t offset, std::size_t count, std::string_view with) {
    offset = std::min(offset, text_.size());
    count = std::min(count, text_.size() - offset);
    if (count == 0 && with.empty()) {
        return;
    }

    const Text before = text_;
    auto [left, rest] = detail::split(text_.root_, offset);
    const detail::Tree right = detail::split(rest, count).right;
    text_ = Text(detail::concat(append(std::move(left), with), right));

    const Change change{.offset = offset, .removed = count, .inserted = with.size()};
    steps_.resize(done_);
    if (!merge(change, with)) {
        steps_.push_back({.before = before, .after = text_, .change = change});
        done_ = steps_.size();
    }
    sealed_ = false;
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

bool TextBuffer::merge(const Change& change, std::string_view content) {
    if (sealed_ || done_ == 0) {
        return false;
    }
    Step& last = steps_.back();
    Change& total = last.change;
    const bool typing = change.removed == 0 && total.inserted > 0 &&
                        change.offset == total.offset + total.inserted && !content.contains('\n');
    const bool only_erased = change.inserted == 0 && total.inserted == 0;
    const bool backspace = only_erased && change.offset + change.removed == total.offset;
    const bool forward_delete = only_erased && change.offset == total.offset;
    if (!typing && !backspace && !forward_delete) {
        return false;
    }
    total.offset = std::min(total.offset, change.offset);
    total.removed += change.removed;
    total.inserted += change.inserted;
    last.after = text_;
    return true;
}

std::optional<Change> TextBuffer::undo() {
    if (!can_undo()) {
        return std::nullopt;
    }
    const Step& step = steps_[--done_];
    text_ = step.before;
    sealed_ = true;
    return Change{.offset = step.change.offset,
                  .removed = step.change.inserted,
                  .inserted = step.change.removed};
}

std::optional<Change> TextBuffer::redo() {
    if (!can_redo()) {
        return std::nullopt;
    }
    const Step& step = steps_[done_++];
    text_ = step.after;
    sealed_ = true;
    return step.change;
}

} // namespace ord
