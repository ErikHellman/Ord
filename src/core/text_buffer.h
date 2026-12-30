// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/text.h"

#include <algorithm>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ord {

// Replacement of `removed` bytes at `offset` by `inserted` bytes.
struct Change {
    std::size_t offset = 0;
    std::size_t removed = 0;
    std::size_t inserted = 0;

    bool operator==(const Change&) const = default;
};

// Where `offset` is after the change. Offsets in the replaced part go to its end.
std::size_t moved(std::size_t offset, const Change& change);
// One change that covers `first` and then `second`.
Change merged(const Change& first, const Change& second);

struct Edit {
    std::size_t offset = 0;
    std::size_t removed = 0;
    std::string_view inserted;
};

struct Selection {
    std::size_t anchor = 0;
    std::size_t caret = 0;

    std::size_t begin() const { return std::min(anchor, caret); }
    std::size_t end() const { return std::max(anchor, caret); }
    bool empty() const { return anchor == caret; }
    bool operator==(const Selection&) const = default;
};
using Selections = std::vector<Selection>;

// The editable document. Use it from one thread; hand out snapshots to others.
class TextBuffer {
public:
    TextBuffer() = default;
    explicit TextBuffer(Text text) : text_(std::move(text)) {}

    const Text& text() const { return text_; }
    Text snapshot() const { return text_; }

    // Makes several changes as one undo step. The offsets are those before the first change,
    // ascending, without overlap, and in the text. `before` comes back with undo(). Typing and
    // repeated deletes at the same places become one undo step until seal_undo_step().
    // Returns the smallest change that covers all edits.
    Change edit(std::span<const Edit> edits, Selections before = {});

    // One change. Offsets past the end are clamped.
    void replace(std::size_t offset, std::size_t count, std::string_view with);
    void insert(std::size_t offset, std::string_view content) { replace(offset, 0, content); }
    void erase(std::size_t offset, std::size_t count) { replace(offset, count, {}); }

    // The next edit starts a new undo step.
    void seal_undo_step() { sealed_ = true; }
    // The selections that redo() of the last step gives, if they are not only the end of each
    // inserted text.
    void set_selections_after(Selections after);
    bool can_undo() const { return done_ > 0; }
    bool can_redo() const { return done_ < steps_.size(); }

    struct Restored {
        Change change;
        Selections selections;
    };
    // Return what happened to the text, or nothing if there is no step.
    std::optional<Restored> undo();
    std::optional<Restored> redo();

private:
    struct Step {
        Text before;
        Text after;
        Change change;
        Selections selections_before;
        Selections selections_after;
    };

    detail::Tree append(detail::Tree tree, std::string_view content);
    bool continues_step(std::span<const Edit> edits) const;

    Text text_;
    std::vector<Step> steps_; // steps_[done_..] can be redone
    std::size_t done_ = 0;
    bool sealed_ = true;
    bool inserting_ = false; // the last edit inserted text

    // Inserted bytes go to the end of this chunk. Written bytes never change, so
    // snapshots can read them without a lock.
    std::shared_ptr<char[]> chunk_;
    std::size_t chunk_used_ = 0;
};

} // namespace ord
