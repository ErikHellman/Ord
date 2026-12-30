// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ord {

namespace detail {

// A run of bytes in storage that never changes once a piece refers to it.
struct Piece {
    std::shared_ptr<const char> data;
    std::uint32_t size = 0;
    std::uint32_t newlines = 0;

    std::string_view view() const { return {data.get(), size}; }
};

struct Node;
using Tree = std::shared_ptr<const Node>;

} // namespace detail

// An immutable text: a balanced tree of pieces with byte and newline counts.
//
// A copy costs one reference count, and edits share all untouched nodes, so any
// Text is a snapshot that another thread can read while the document changes.
// Offsets are bytes. Lines are separated by '\n', so there is always at least one.
class Text {
public:
    // Pieces stay at or below this size, which bounds the scans inside one piece.
    static constexpr std::size_t max_piece = std::size_t{32} * 1024;

    Text() = default;
    explicit Text(std::string_view content);

    // Takes over storage of `size` bytes without a copy.
    static Text adopt(const std::shared_ptr<const char>& data, std::size_t size);

    std::size_t size() const noexcept;
    bool empty() const noexcept { return size() == 0; }
    std::size_t line_count() const noexcept;

    // True for a copy that was not edited since. Costs nothing, but texts that were made in
    // different ways are different, also with the same content.
    bool same_as(const Text& other) const noexcept { return root_ == other.root_; }

    // First byte of `line`, which must be less than line_count().
    std::size_t line_start(std::size_t line) const;
    // End of `line` without its line break ("\n" or "\r\n").
    std::size_t line_end(std::size_t line) const;
    // The line that contains `offset`, which may be equal to size().
    std::size_t line_of(std::size_t offset) const;

    // The place of a line and a column in characters, which start at 1. Too large numbers give
    // the end of the text or the line.
    std::size_t offset_at(std::size_t line, std::size_t column) const;

    // The longest contiguous run that starts at `offset`. Empty only at the end.
    std::string_view run_at(std::size_t offset) const;
    // The longest contiguous run that ends at `offset`. Empty only at the start.
    std::string_view run_before(std::size_t offset) const;
    std::string substr(std::size_t offset, std::size_t count) const;
    std::string str() const { return substr(0, size()); }

    // Checks every tree invariant. For tests.
    bool valid() const;

private:
    friend class TextBuffer;
    explicit Text(detail::Tree root) : root_(std::move(root)) {}

    detail::Tree root_;
};

// The same part at the start and at the end of two texts, in bytes. The parts do not overlap,
// and do not end inside a character.
struct CommonParts {
    std::size_t prefix = 0;
    std::size_t suffix = 0;
};
CommonParts common_parts(const Text& a, const Text& b);

namespace detail {

struct Node {
    Tree left;
    Tree right;
    Piece piece;
    std::size_t bytes = 0;    // in this subtree
    std::size_t newlines = 0; // in this subtree
    int height = 1;
};

struct Halves {
    Tree left;
    Tree right;
};

std::uint32_t count_newlines(std::string_view text);
Tree build(const std::vector<Piece>& pieces);
Tree join(const Tree& left, const Piece& middle, const Tree& right);
Tree concat(const Tree& left, const Tree& right);
Halves split(const Tree& tree, std::size_t offset);
// Removes the last piece of a tree that is not empty.
Tree pop_back(const Tree& tree, Piece& last);

} // namespace detail
} // namespace ord
