// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/folding.h"

#include <algorithm>
#include <array>
#include <map>
#include <string>
#include <utility>

namespace ord {
namespace {

constexpr std::size_t most_lines = 10'000;
constexpr std::size_t most_bytes = 1'000'000;
constexpr std::size_t deepest = 100'000;

constexpr std::string_view spaces = " \t\r";

class Finder {
public:
    explicit Finder(std::string_view text) : text_(text) {}

    std::vector<Fold> result() {
        std::vector<Fold> folds;
        folds.reserve(found_.size());
        for (const auto& [first, fold] : found_) {
            folds.push_back(fold);
        }
        return folds;
    }

    void brackets(std::string_view language) {
        const bool hcl = language == "hcl";
        const bool toml = language == "toml";
        std::vector<std::size_t> open; // lines
        std::size_t section = none;
        std::size_t content = 0; // the last line with something in it
        bool line_begins = true;
        bool only_closed = true; // this line has only closing brackets until here
        while (at_ < text_.size()) {
            const char c = text_[at_];
            if (c == '\n') {
                advance(1);
                line_begins = true;
                only_closed = true;
                continue;
            }
            if (spaces.contains(c)) {
                advance(1);
                continue;
            }
            const bool first = std::exchange(line_begins, false);
            if (toml && first && open.empty() && c == '[') {
                closeSection(section, content);
                section = line_;
                content = line_;
                skipLine();
                continue;
            }
            content = line_;
            const bool closes = c == '}' || c == ']' || (hcl && c == ')');
            only_closed = only_closed && closes;
            if ((c == '#' && (hcl || toml)) || (!toml && rest().starts_with("//"))) {
                skipLine();
            } else if (!toml && rest().starts_with("/*")) {
                skipTo("*/", 2);
            } else if (toml && (rest().starts_with(R"(""")") || rest().starts_with("'''"))) {
                skipTo(text_.substr(at_, 3), 3);
            } else if (c == '"' || (c == '\'' && !hcl)) {
                skipString(c, !(toml && c == '\''));
            } else if (hcl && rest().starts_with("<<")) {
                skipHeredoc();
            } else if (c == '{' || c == '[' || (hcl && c == '(')) {
                if (open.size() < deepest) {
                    open.push_back(line_);
                }
                advance(1);
            } else if (closes) {
                if (!open.empty()) {
                    add(open.back(), line_, only_closed);
                    open.pop_back();
                }
                advance(1);
            } else {
                advance(1);
            }
            content = std::max(content, line_);
        }
        closeSection(section, content);
    }

    void sections() {
        std::size_t section = none;
        std::size_t content = 0;
        for (; at_ < text_.size(); skipLine(), advance(1)) {
            skipSpaces();
            if (at_ >= text_.size() || text_[at_] == '\n') {
                continue;
            }
            if (text_[at_] == '[') {
                closeSection(section, content);
                section = line_;
            }
            content = line_;
        }
        closeSection(section, content);
    }

    void indentation() {
        struct Open {
            std::size_t line;
            std::size_t indent;
            bool item;
        };
        std::vector<Open> open;
        std::size_t content = 0;
        std::size_t block = none; // the indentation of the key of a block text
        const auto close = [&](std::size_t indent, bool item) {
            while (!open.empty() &&
                   (open.back().indent > indent ||
                    (open.back().indent == indent && !(item && !open.back().item)))) {
                add(open.back().line, content, false);
                open.pop_back();
            }
        };
        for (; at_ < text_.size(); skipLine(), advance(1)) {
            const std::size_t start = at_;
            skipSpaces();
            if (at_ >= text_.size() || text_[at_] == '\n') {
                continue;
            }
            const std::size_t indent = at_ - start;
            if (block != none && indent > block) { // not a key, whatever it looks like
                content = line_;
                continue;
            }
            block = none;
            if (text_[at_] == '#') {
                continue;
            }
            if (indent == 0 && (rest().starts_with("---") || rest().starts_with("..."))) {
                close(0, false);
                content = line_;
                continue;
            }
            const bool item =
                text_[at_] == '-' && (at_ + 1 >= text_.size() || spaces.contains(text_[at_ + 1]) ||
                                      text_[at_ + 1] == '\n');
            close(indent, item);
            if (open.size() < deepest) {
                open.push_back({.line = line_, .indent = indent, .item = item});
            }
            content = line_;
            std::string_view line = rest().substr(0, rest().find('\n'));
            if (const std::size_t comment = line.find(" #"); comment != std::string_view::npos) {
                line = line.substr(0, comment);
            }
            while (!line.empty() &&
                   (spaces.contains(line.back()) || line.back() == '-' || line.back() == '+' ||
                    (line.back() >= '1' && line.back() <= '9'))) {
                line.remove_suffix(1);
            }
            if (line.ends_with(" |") || line.ends_with(" >") || line == "|" || line == ">") {
                block = indent;
            }
        }
        close(0, false);
    }

    void elements() {
        struct Open {
            std::string_view name;
            std::size_t line;
        };
        std::vector<Open> open;
        std::map<std::string_view, std::size_t> names; // how many are open
        while (at_ < text_.size()) {
            const std::size_t next = std::min(text_.find('<', at_), text_.size());
            advance(next - at_);
            const std::size_t line = line_;
            const bool first = startsLine();
            if (rest().starts_with("<!--")) {
                skipTo("-->", 4);
                add(line, line_, text_.substr(0, at_).ends_with("-->") && closesLine(3));
            } else if (rest().starts_with("<![CDATA[")) {
                skipTo("]]>", 9);
            } else if (rest().starts_with("<?")) {
                skipTo("?>", 2);
            } else if (rest().starts_with("<!")) {
                skipDeclaration();
            } else if (rest().starts_with("</")) {
                advance(2);
                const std::string_view name = readName();
                skipTo(">", 0);
                if (names[name] == 0) {
                    continue; // nothing to close
                }
                while (open.back().name != name) { // some were not closed
                    --names[open.back().name];
                    open.pop_back();
                }
                add(open.back().line, line, first);
                --names[name];
                open.pop_back();
            } else if (at_ < text_.size()) {
                advance(1);
                const std::string_view name = readName();
                if (name.empty()) {
                    continue;
                }
                if (skipTag()) {
                    add(line, line_, closesLine(2));
                } else if (open.size() < deepest) {
                    open.push_back({.name = name, .line = line});
                    ++names[name];
                }
            }
        }
    }

private:
    static constexpr std::size_t none = SIZE_MAX;

    std::string_view rest() const { return text_.substr(at_); }

    void advance(std::size_t count) {
        const std::size_t end = std::min(at_ + count, text_.size());
        line_ += static_cast<std::size_t>(std::ranges::count(text_.substr(at_, end - at_), '\n'));
        at_ = end;
    }
    void skipLine() { at_ = std::min(text_.find('\n', at_), text_.size()); }
    void skipSpaces() { at_ = std::min(text_.find_first_not_of(spaces, at_), text_.size()); }
    // Goes behind the next one of these, or to the end. Starts after `from` characters.
    void skipTo(std::string_view what, std::size_t from) {
        const std::size_t found = text_.find(what, std::min(at_ + from, text_.size()));
        advance(found == std::string_view::npos ? text_.size() - at_ : found + what.size() - at_);
    }
    void skipString(char quote, bool escapes) {
        for (std::size_t i = at_ + 1; i < text_.size(); ++i) {
            if (text_[i] == '\\' && escapes) {
                ++i;
                if (i < text_.size() && text_[i] == '\n') {
                    ++line_; // JSON5 permits this
                }
            } else if (text_[i] == quote || text_[i] == '\n') { // not closed
                at_ = i + (text_[i] == quote ? 1 : 0);
                return;
            }
        }
        at_ = text_.size();
    }
    void skipHeredoc() {
        advance(2);
        if (rest().starts_with('-')) {
            advance(1);
        }
        const std::string_view word = readName();
        while (!word.empty() && at_ < text_.size()) {
            skipLine();
            advance(1);
            skipSpaces();
            if (rest().starts_with(word)) {
                advance(word.size());
                return;
            }
        }
    }
    std::string_view readName() {
        const std::size_t begin = at_;
        at_ = std::min(text_.find_first_of(" \t\r\n/>=<{", at_), text_.size());
        return text_.substr(begin, at_ - begin);
    }
    // To the end of a tag. True if it has no content.
    bool skipTag() {
        while (at_ < text_.size()) {
            const char c = text_[at_];
            if (c == '"' || c == '\'') {
                skipTo(std::string_view(&c, 1), 1);
            } else if (c == '>') {
                const bool empty = text_[at_ - 1] == '/';
                advance(1);
                return empty;
            } else {
                advance(1);
            }
        }
        return true;
    }
    void skipDeclaration() {
        int depth = 0;
        while (at_ < text_.size()) {
            const char c = text_[at_];
            depth += c == '[' ? 1 : c == ']' ? -1 : 0;
            advance(1);
            if (c == '>' && depth <= 0) {
                return;
            }
        }
    }
    bool startsLine() const {
        const std::string_view before = text_.substr(0, at_);
        const std::size_t last = before.find_last_not_of(spaces);
        return last == std::string_view::npos || before[last] == '\n';
    }
    // The last characters before this place are the first ones of their line.
    bool closesLine(std::size_t count) const {
        Finder start(text_);
        start.at_ = at_ - std::min(at_, count);
        return start.startsLine();
    }

    void closeSection(std::size_t section, std::size_t content) {
        if (section != none) {
            add(section, content, false);
        }
    }
    void add(std::size_t first, std::size_t end, bool closes) {
        const Fold fold{.first = first, .last = closes ? end - (end > 0 ? 1 : 0) : end, .end = end};
        if (fold.last <= first) {
            return;
        }
        const auto [place, added] = found_.try_emplace(first, fold);
        if (!added && fold.end > place->second.end) {
            place->second = fold;
        }
    }

    std::string_view text_;
    std::size_t at_ = 0;
    std::size_t line_ = 0;
    std::map<std::size_t, Fold> found_;
};

} // namespace

bool can_fold(const Language& language) {
    constexpr std::array ids{"json", "jsonc", "yaml", "toml", "ini", "xml", "hcl"};
    return std::ranges::contains(ids, language.id);
}

bool can_fold(const Language& language, const Text& text) {
    return can_fold(language) && text.size() <= most_bytes && text.line_count() <= most_lines;
}

std::vector<Fold> find_folds(const Language& language, std::string_view text) {
    if (!can_fold(language)) {
        return {};
    }
    Finder finder(text);
    if (language.id == "yaml") {
        finder.indentation();
    } else if (language.id == "ini") {
        finder.sections();
    } else if (language.id == "xml") {
        finder.elements();
    } else {
        finder.brackets(language.id);
    }
    return finder.result();
}

// ---------------------------------------------------------------- folded

void Folded::update() {
    hidden_.clear();
    std::size_t before = 0;
    for (const Fold& fold : folds_) {
        if (!hidden_.empty() && fold.first + 1 <= hidden_.back().last + 1) {
            if (fold.last > hidden_.back().last) {
                before += fold.last - hidden_.back().last;
                hidden_.back().last = fold.last;
            }
            continue;
        }
        hidden_.push_back({.first = fold.first + 1, .last = fold.last, .before = before});
        before += fold.last - fold.first;
    }
}

void Folded::set(std::vector<Fold> folds) {
    folds_ = std::move(folds);
    update();
}

void Folded::fold(const Fold& fold) {
    const auto place = std::ranges::lower_bound(folds_, fold.first, {}, &Fold::first);
    if (place != folds_.end() && place->first == fold.first) {
        *place = fold;
    } else {
        folds_.insert(place, fold);
    }
    update();
}

bool Folded::reveal(std::size_t line) {
    const auto removed = std::erase_if(
        folds_, [line](const Fold& fold) { return line > fold.first && line <= fold.last; });
    update();
    return removed > 0;
}

bool Folded::open(std::size_t first) {
    const auto removed =
        std::erase_if(folds_, [first](const Fold& fold) { return fold.first == first; });
    update();
    return removed > 0;
}

const Fold* Folded::at(std::size_t first) const {
    const auto place = std::ranges::lower_bound(folds_, first, {}, &Fold::first);
    return place != folds_.end() && place->first == first ? &*place : nullptr;
}

void Folded::edited(std::size_t line, std::size_t old_last, std::ptrdiff_t added) {
    if (folds_.empty()) {
        return;
    }
    std::erase_if(folds_, [&](const Fold& fold) {
        const bool inside = old_last > fold.first && line <= fold.last;
        const bool on_first = line == fold.first && added != 0;
        return inside || on_first;
    });
    for (Fold& fold : folds_) {
        if (fold.first > old_last || (fold.first == old_last && line < old_last)) {
            for (std::size_t* place : {&fold.first, &fold.last, &fold.end}) {
                *place = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(*place) + added);
            }
        }
    }
    update();
}

const Folded::Lines* Folded::rangeOf(std::size_t line) const {
    const auto after = std::ranges::upper_bound(hidden_, line, {}, &Lines::first);
    if (after == hidden_.begin()) {
        return nullptr;
    }
    const Lines& range = *std::prev(after);
    return line <= range.last ? &range : nullptr;
}

std::size_t Folded::next(std::size_t line) const {
    const Lines* const range = rangeOf(line + 1);
    return range != nullptr ? range->last + 1 : line + 1;
}

std::size_t Folded::previous(std::size_t line) const {
    if (line == 0) {
        return 0;
    }
    const Lines* const range = rangeOf(line - 1);
    return range != nullptr ? range->first - 1 : line - 1;
}

std::size_t Folded::index_of(std::size_t line) const {
    const auto after = std::ranges::upper_bound(hidden_, line, {}, &Lines::first);
    if (after == hidden_.begin()) {
        return line;
    }
    const Lines& range = *std::prev(after);
    if (line <= range.last) {
        return range.first - 1 - range.before;
    }
    return line - range.before - (range.last - range.first + 1);
}

std::size_t Folded::line_at(std::size_t index) const {
    const auto after = std::ranges::upper_bound(
        hidden_, index, {}, [](const Lines& range) { return range.first - range.before; });
    if (after == hidden_.begin()) {
        return index;
    }
    const Lines& range = *std::prev(after);
    return index + range.before + (range.last - range.first + 1);
}

std::size_t Folded::count() const {
    return hidden_.empty() ? 0
                           : hidden_.back().before + hidden_.back().last - hidden_.back().first + 1;
}

} // namespace ord
