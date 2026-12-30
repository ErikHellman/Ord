// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/text.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <span>

namespace ord {
namespace detail {
namespace {

int height(const Tree& tree) {
    return tree ? tree->height : 0;
}
std::size_t bytes(const Tree& tree) {
    return tree ? tree->bytes : 0;
}
std::size_t newlines(const Tree& tree) {
    return tree ? tree->newlines : 0;
}

Tree make(Tree left, Piece piece, Tree right) {
    auto node = std::make_shared<Node>();
    node->bytes = bytes(left) + piece.size + bytes(right);
    node->newlines = newlines(left) + piece.newlines + newlines(right);
    node->height = std::max(height(left), height(right)) + 1;
    node->left = std::move(left);
    node->piece = std::move(piece);
    node->right = std::move(right);
    return node;
}

// Makes a node from subtrees whose heights differ by at most 3, and leaves a
// difference of at most 2 everywhere.
Tree balance(const Tree& left, const Piece& piece, const Tree& right) {
    if (height(left) > height(right) + 2) {
        if (height(left->left) >= height(left->right)) {
            return make(left->left, left->piece, make(left->right, piece, right));
        }
        const Tree& pivot = left->right;
        return make(make(left->left, left->piece, pivot->left), pivot->piece,
                    make(pivot->right, piece, right));
    }
    if (height(right) > height(left) + 2) {
        if (height(right->right) >= height(right->left)) {
            return make(make(left, piece, right->left), right->piece, right->right);
        }
        const Tree& pivot = right->left;
        return make(make(left, piece, pivot->left), pivot->piece,
                    make(pivot->right, right->piece, right->right));
    }
    return make(left, piece, right);
}

Tree build_range(std::span<const Piece> pieces) {
    if (pieces.empty()) {
        return nullptr;
    }
    const std::size_t middle = pieces.size() / 2;
    return make(build_range(pieces.first(middle)), pieces[middle],
                build_range(pieces.subspan(middle + 1)));
}

Tree pop_front(const Tree& tree, Piece& first) {
    if (!tree->left) {
        first = tree->piece;
        return tree->right;
    }
    return balance(pop_front(tree->left, first), tree->piece, tree->right);
}

bool valid(const Tree& tree) {
    if (!tree) {
        return true;
    }
    const Piece& piece = tree->piece;
    return piece.size > 0 && piece.size <= Text::max_piece &&
           piece.newlines == count_newlines(piece.view()) &&
           tree->bytes == bytes(tree->left) + piece.size + bytes(tree->right) &&
           tree->newlines == newlines(tree->left) + piece.newlines + newlines(tree->right) &&
           tree->height == std::max(height(tree->left), height(tree->right)) + 1 &&
           std::abs(height(tree->left) - height(tree->right)) <= 2 && valid(tree->left) &&
           valid(tree->right);
}

} // namespace

std::uint32_t count_newlines(std::string_view text) {
    return static_cast<std::uint32_t>(std::ranges::count(text, '\n'));
}

Tree build(const std::vector<Piece>& pieces) {
    return build_range(pieces);
}

Tree join(const Tree& left, const Piece& middle, const Tree& right) {
    if (height(left) > height(right) + 2) {
        return balance(left->left, left->piece, join(left->right, middle, right));
    }
    if (height(right) > height(left) + 2) {
        return balance(join(left, middle, right->left), right->piece, right->right);
    }
    return make(left, middle, right);
}

Tree concat(const Tree& left, const Tree& right) {
    if (!left) {
        return right;
    }
    if (!right) {
        return left;
    }
    Piece middle;
    const Tree rest = pop_front(right, middle);
    return join(left, middle, rest);
}

Tree pop_back(const Tree& tree, Piece& last) {
    if (!tree->right) {
        last = tree->piece;
        return tree->left;
    }
    return balance(tree->left, tree->piece, pop_back(tree->right, last));
}

Halves split(const Tree& tree, std::size_t offset) {
    if (!tree) {
        return {};
    }
    const std::size_t before = bytes(tree->left);
    const Piece& piece = tree->piece;
    if (offset <= before) {
        auto [left, right] = split(tree->left, offset);
        return {.left = std::move(left), .right = join(right, piece, tree->right)};
    }
    if (offset >= before + piece.size) {
        auto [left, right] = split(tree->right, offset - before - piece.size);
        return {.left = join(tree->left, piece, left), .right = std::move(right)};
    }
    const auto cut = static_cast<std::uint32_t>(offset - before);
    const std::uint32_t head_newlines = count_newlines(piece.view().substr(0, cut));
    const Piece head{.data = piece.data, .size = cut, .newlines = head_newlines};
    const Piece tail{.data = std::shared_ptr<const char>(piece.data, piece.data.get() + cut),
                     .size = piece.size - cut,
                     .newlines = piece.newlines - head_newlines};
    return {.left = join(tree->left, head, nullptr), .right = join(nullptr, tail, tree->right)};
}

} // namespace detail

Text::Text(std::string_view content) {
    if (content.empty()) {
        return;
    }
    const std::shared_ptr<char[]> copy = std::make_shared_for_overwrite<char[]>(content.size());
    std::memcpy(copy.get(), content.data(), content.size());
    *this = adopt(std::shared_ptr<const char>(copy, copy.get()), content.size());
}

Text Text::adopt(const std::shared_ptr<const char>& data, std::size_t size) {
    std::vector<detail::Piece> pieces;
    pieces.reserve((size / max_piece) + 1);
    for (std::size_t at = 0; at < size; at += max_piece) {
        const std::string_view run{data.get() + at, std::min(max_piece, size - at)};
        pieces.push_back({.data = std::shared_ptr<const char>(data, data.get() + at),
                          .size = static_cast<std::uint32_t>(run.size()),
                          .newlines = detail::count_newlines(run)});
    }
    return Text(detail::build(pieces));
}

std::size_t Text::size() const noexcept {
    return root_ ? root_->bytes : 0;
}

std::size_t Text::line_count() const noexcept {
    return (root_ ? root_->newlines : 0) + 1;
}

std::size_t Text::line_start(std::size_t line) const {
    assert(line < line_count());
    if (line == 0) {
        return 0;
    }
    // Find the byte after newline number `line`, counted from 1.
    std::size_t offset = 0;
    std::size_t wanted = line;
    for (const detail::Node* node = root_.get(); node != nullptr;) {
        const std::size_t left_newlines = node->left ? node->left->newlines : 0;
        if (wanted <= left_newlines) {
            node = node->left.get();
            continue;
        }
        wanted -= left_newlines;
        offset += node->left ? node->left->bytes : 0;
        if (wanted > node->piece.newlines) {
            wanted -= node->piece.newlines;
            offset += node->piece.size;
            node = node->right.get();
            continue;
        }
        const std::string_view run = node->piece.view();
        std::size_t at = 0;
        for (; wanted > 0; --wanted) {
            at = run.find('\n', at) + 1;
        }
        return offset + at;
    }
    return size();
}

std::size_t Text::line_end(std::size_t line) const {
    if (line + 1 >= line_count()) {
        return size();
    }
    const std::size_t end = line_start(line + 1) - 1;
    const bool carriage_return = end > line_start(line) && run_at(end - 1).front() == '\r';
    return carriage_return ? end - 1 : end;
}

std::size_t Text::line_of(std::size_t offset) const {
    assert(offset <= size());
    std::size_t line = 0;
    for (const detail::Node* node = root_.get(); node != nullptr;) {
        const std::size_t before = node->left ? node->left->bytes : 0;
        if (offset < before) {
            node = node->left.get();
            continue;
        }
        offset -= before;
        line += node->left ? node->left->newlines : 0;
        if (offset < node->piece.size) {
            return line + detail::count_newlines(node->piece.view().substr(0, offset));
        }
        offset -= node->piece.size;
        line += node->piece.newlines;
        node = node->right.get();
    }
    return line;
}

std::size_t Text::offset_at(std::size_t line, std::size_t column) const {
    line = std::min(std::max<std::size_t>(line, 1), line_count()) - 1;
    const std::size_t end = line_end(line);
    std::size_t at = line_start(line);
    for (std::size_t left = std::max<std::size_t>(column, 1) - 1; left > 0 && at < end;) {
        const std::string_view run = run_at(at).substr(0, end - at);
        std::size_t i = 0;
        while (i < run.size() && left > 0) {
            ++i;
            while (i < run.size() && (static_cast<unsigned char>(run[i]) & 0xC0U) == 0x80U) {
                ++i;
            }
            --left;
        }
        at += i;
    }
    return at;
}

std::string_view Text::run_at(std::size_t offset) const {
    for (const detail::Node* node = root_.get(); node != nullptr;) {
        const std::size_t before = node->left ? node->left->bytes : 0;
        if (offset < before) {
            node = node->left.get();
            continue;
        }
        offset -= before;
        if (offset < node->piece.size) {
            return node->piece.view().substr(offset);
        }
        offset -= node->piece.size;
        node = node->right.get();
    }
    return {};
}

std::string_view Text::run_before(std::size_t offset) const {
    for (const detail::Node* node = root_.get(); node != nullptr && offset > 0;) {
        const std::size_t before = node->left ? node->left->bytes : 0;
        if (offset <= before) {
            node = node->left.get();
            continue;
        }
        offset -= before;
        if (offset <= node->piece.size) {
            return node->piece.view().substr(0, offset);
        }
        offset -= node->piece.size;
        node = node->right.get();
    }
    return {};
}

std::string Text::substr(std::size_t offset, std::size_t count) const {
    offset = std::min(offset, size());
    count = std::min(count, size() - offset);
    std::string out;
    out.reserve(count);
    while (count > 0) {
        const std::string_view run = run_at(offset).substr(0, count);
        out += run;
        offset += run.size();
        count -= run.size();
    }
    return out;
}

CommonParts common_parts(const Text& a, const Text& b) {
    const std::size_t shorter = std::min(a.size(), b.size());
    const auto in_character = [](const Text& text, std::size_t offset) {
        const std::string_view run = text.run_at(offset);
        return !run.empty() && (static_cast<unsigned char>(run.front()) & 0xC0U) == 0x80U;
    };

    CommonParts same;
    while (same.prefix < shorter) {
        const std::string_view left = a.run_at(same.prefix);
        const std::string_view right = b.run_at(same.prefix);
        const std::size_t length = std::min(left.size(), right.size());
        const auto [end, other] = std::ranges::mismatch(left.substr(0, length), right);
        const auto equal = static_cast<std::size_t>(end - left.begin());
        same.prefix += equal;
        if (equal < length) {
            break;
        }
    }
    while (same.prefix > 0 && (in_character(a, same.prefix) || in_character(b, same.prefix))) {
        --same.prefix;
    }

    const std::size_t most = shorter - same.prefix;
    while (same.suffix < most) {
        const std::string_view left = a.run_before(a.size() - same.suffix);
        const std::string_view right = b.run_before(b.size() - same.suffix);
        const std::size_t length = std::min({left.size(), right.size(), most - same.suffix});
        std::size_t equal = 0;
        while (equal < length && left[left.size() - 1 - equal] == right[right.size() - 1 - equal]) {
            ++equal;
        }
        same.suffix += equal;
        if (equal < length) {
            break;
        }
    }
    while (same.suffix > 0 && in_character(a, a.size() - same.suffix)) {
        --same.suffix;
    }
    return same;
}

bool Text::valid() const {
    return detail::valid(root_);
}

} // namespace ord
