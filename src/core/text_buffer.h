// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/text.h"

#include <optional>
#include <vector>

namespace ord {

// Replacement of `removed` bytes at `offset` by `inserted` bytes.
struct Change {
    std::size_t offset = 0;
    std::size_t removed = 0;
    std::size_t inserted = 0;

    bool operator==(const Change&) const = default;
};

// The editable document. Use it from one thread; hand out snapshots to others.
class TextBuffer {
public:
    TextBuffer() = default;
    explicit TextBuffer(Text text) : text_(std::move(text)) {}

    const Text& text() const { return text_; }
    Text snapshot() const { return text_; }

    // Offsets past the end are clamped. Typing and repeated deletes at one place
    // become one undo step until seal_undo_step().
    void replace(std::size_t offset, std::size_t count, std::string_view with);
    void insert(std::size_t offset, std::string_view content) { replace(offset, 0, content); }
    void erase(std::size_t offset, std::size_t count) { replace(offset, count, {}); }

    // The next edit starts a new undo step.
    void seal_undo_step() { sealed_ = true; }
    bool can_undo() const { return done_ > 0; }
    bool can_redo() const { return done_ < steps_.size(); }
    // Return what happened to the text, or nothing if there is no step.
    std::optional<Change> undo();
    std::optional<Change> redo();

private:
    struct Step {
        Text before;
        Text after;
        Change change;
    };

    detail::Tree append(detail::Tree tree, std::string_view content);
    bool merge(const Change& change, std::string_view content);

    Text text_;
    std::vector<Step> steps_; // steps_[done_..] can be redone
    std::size_t done_ = 0;
    bool sealed_ = true;

    // Inserted bytes go to the end of this chunk. Written bytes never change, so
    // snapshots can read them without a lock.
    std::shared_ptr<char[]> chunk_;
    std::size_t chunk_used_ = 0;
};

} // namespace ord
