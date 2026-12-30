// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/lexer.h"

#include <algorithm>
#include <array>

namespace ord {
namespace {

constexpr std::size_t run_up = std::size_t{64} * 1024; // read before the wanted part

enum class Form : std::uint8_t {
    Code,
    Keys,    // key = value, and sections
    Headers, // Key: value, as in calendars and mails
    Markup,  // XML
    Table,
    Diff,
    Log,
    Prose, // only comments
    None,
};

struct Rules {
    std::string_view id;
    Form form = Form::Code;
    std::string_view keywords; // separated by spaces. Empty: the common ones
    std::string_view quotes = "\"'";
    bool any_case = false;
    bool long_quotes = false; // """ and '''
};

constexpr std::string_view common_keywords =
    "abstract and as async await begin bool break case catch char class const constexpr continue "
    "def default defer del delete do done double elif else elseif elsif end enum except export "
    "extends extern false final finally float fn for foreach from func function global go goto if "
    "impl implements import in include inline instanceof int interface is lambda let local long "
    "loop match mod module mut namespace new nil none not null of operator or override package "
    "pass private protected pub public raise readonly ref require return self short signed sizeof "
    "static string struct super switch template then this throw trait true try type typedef typeof "
    "undefined union unless unsigned until use using val var virtual void volatile when where "
    "while with yield False None True";

constexpr std::array all_rules{
    Rules{.id = "asciidoc", .form = Form::Prose},
    Rules{.id = "assembly",
          .keywords = "section global extern db dw dd dq equ byte word dword ptr",
          .any_case = true},
    Rules{.id = "batch",
          .keywords =
              "call cd cls copy del do echo else endlocal errorlevel exist exit for goto if "
              "in md mkdir move not off on pause popd pushd rd ren set setlocal shift start "
              "title type",
          .quotes = "\"",
          .any_case = true},
    Rules{.id = "calendar", .form = Form::Headers},
    Rules{.id = "clojure",
          .keywords = "def defn defmacro fn let loop recur if when cond do ns require import true "
                      "false nil",
          .quotes = "\""},
    Rules{.id = "cmake",
          .keywords =
              "if elseif else endif foreach endforeach while endwhile function endfunction "
              "macro endmacro return break continue include set unset option project and or "
              "not on off true false",
          .quotes = "\"",
          .any_case = true},
    Rules{.id = "csv", .form = Form::Table},
    Rules{.id = "diff", .form = Form::Diff},
    Rules{.id = "dockerfile",
          .keywords = "FROM AS RUN CMD LABEL MAINTAINER EXPOSE ENV ADD COPY ENTRYPOINT VOLUME USER "
                      "WORKDIR ARG ONBUILD STOPSIGNAL HEALTHCHECK SHELL"},
    Rules{.id = "erlang",
          .keywords = "after and andalso band begin bnot bor case catch div end fun if not of or "
                      "orelse receive rem try when xor true false",
          .quotes = "\""},
    Rules{.id = "fish",
          .keywords = "and begin break builtin case command continue else end exec for function if "
                      "in not or return set switch test while"},
    Rules{.id = "fortran",
          .keywords =
              "allocatable allocate call case character complex contains deallocate dimension "
              "do else elseif end enddo endif exit function if implicit in integer intent "
              "kind logical module none only out parameter print program real result return "
              "select stop subroutine then type use while write",
          .any_case = true},
    Rules{.id = "gitcommit", .form = Form::Prose},
    Rules{.id = "groovy", .long_quotes = true},
    Rules{.id = "haskell",
          .keywords = "case class data default deriving do else foreign if import in infix infixl "
                      "infixr instance let module newtype of qualified then type where",
          .quotes = "\""},
    Rules{.id = "ignore", .form = Form::Prose},
    Rules{.id = "ini", .form = Form::Keys},
    Rules{.id = "julia",
          .keywords =
              "abstract baremodule begin break catch const continue do else elseif end "
              "export false finally for function global if import in let local macro module "
              "mutable primitive quote return struct true try type using where while nothing",
          .quotes = "\"",
          .long_quotes = true},
    Rules{.id = "latex", .form = Form::Prose},
    Rules{.id = "lisp",
          .keywords =
              "defun defvar defparameter defmacro let let* lambda if when unless cond progn "
              "setq setf loop define begin set! quote nil t",
          .quotes = "\""},
    Rules{.id = "log", .form = Form::Log},
    Rules{.id = "lua",
          .keywords = "and break do else elseif end false for function goto if in local nil not or "
                      "repeat return then true until while"},
    Rules{.id = "mail", .form = Form::Headers},
    Rules{.id = "makefile",
          .keywords = "define else endef endif export ifdef ifeq ifndef ifneq include override "
                      "private undefine unexport vpath",
          .quotes = "\"'"},
    Rules{.id = "nix",
          .keywords = "assert else if in inherit let or rec then with import true false null",
          .quotes = "\""},
    Rules{.id = "objc",
          .keywords =
              "@interface @implementation @end @property @protocol @class @import @selector "
              "@synthesize @dynamic @autoreleasepool @try @catch @finally @throw @optional "
              "@required @public @private #import #include #define #if #ifdef #ifndef #else "
              "#elif #endif #pragma auto bool break case char const continue default do "
              "double else enum extern float for goto id if in inline instancetype int long "
              "nil Nil nonatomic NO return self short signed sizeof static strong struct "
              "super switch typedef union unsigned void volatile weak while YES BOOL NULL"},
    Rules{.id = "ocaml",
          .keywords = "and as assert begin class do done else end exception external false for fun "
                      "function functor if in include inherit let match method module mutable new "
                      "object of open or rec sig struct then to true try type val when while with",
          .quotes = "\""},
    Rules{.id = "pascal",
          .keywords =
              "and array begin case class const constructor destructor div do downto else end "
              "except finally for function if implementation in inherited interface mod nil "
              "not object of or private procedure program property public record repeat set "
              "string then to try type unit until uses var while with xor true false",
          .quotes = "'",
          .any_case = true},
    Rules{.id = "perl",
          .keywords =
              "and cmp die do each else elsif eq for foreach ge gt if last le local lt my ne "
              "next no not or our package print redo require return sub undef unless until "
              "use while xor"},
    Rules{.id = "powershell",
          .keywords =
              "begin break catch class continue data do dynamicparam else elseif end enum "
              "exit filter finally for foreach from function if in param process return "
              "switch throw trap try until using while -and -or -not -eq -ne -gt -ge -lt -le "
              "-like -match -in -contains $true $false $null",
          .any_case = true},
    Rules{.id = "protobuf",
          .keywords = "bool bytes double enum extend extensions fixed32 fixed64 float import int32 "
                      "int64 map message oneof option optional package repeated required reserved "
                      "returns rpc service stream string syntax to uint32 uint64 true false"},
    Rules{.id = "qml",
          .keywords =
              "alias as async await bool break case catch color component const continue "
              "default delete do double else enum false finally for function if import in "
              "instanceof int let list new null of on pragma property readonly real required "
              "return signal string switch this throw true try typeof undefined url var void "
              "while with",
          .quotes = "\"'`"},
    Rules{.id = "r",
          .keywords = "break else FALSE for function if in Inf NA NaN next NULL repeat return TRUE "
                      "while library require"},
    Rules{.id = "rst", .form = Form::Prose},
    Rules{.id = "rtf", .form = Form::None},
    Rules{.id = "ruby",
          .keywords =
              "alias and attr_accessor attr_reader attr_writer begin break case class def "
              "defined? do else elsif end ensure extend false for if in include lambda "
              "module next nil not or private proc protected public raise redo require "
              "require_relative rescue retry return self super then true undef unless until "
              "when while yield",
          .quotes = "\"'`"},
    Rules{.id = "scala", .long_quotes = true},
    Rules{.id = "sql",
          .keywords =
              "add all alter analyze and any as asc auto_increment begin between bigint blob "
              "boolean by cascade case cast char check collate column commit constraint "
              "create cross current_timestamp database date decimal default delete desc "
              "distinct drop else end except exists explain false float foreign from full "
              "function grant group having if in index inner insert int integer intersect "
              "interval into is join key language left like limit materialized natural not "
              "null numeric offset on or order outer over partition primary procedure real "
              "references replace returning returns revoke right rollback select serial set "
              "smallint table temporary text then time timestamp transaction trigger true "
              "truncate union unique update using uuid values varchar view when where window "
              "with",
          .quotes = "\"'`",
          .any_case = true},
    Rules{.id = "ssh", .form = Form::Prose},
    Rules{.id = "text", .form = Form::None},
    Rules{.id = "toml", .form = Form::Keys, .long_quotes = true},
    Rules{.id = "vim",
          .keywords =
              "augroup autocmd call command else elseif endfor endfunction endif endwhile "
              "execute for function if in let map nmap noremap nnoremap vmap imap return set "
              "setlocal silent source syntax unlet while",
          .quotes = "'"},
    Rules{.id = "vhdl",
          .keywords =
              "architecture begin case component constant downto else elsif end entity for "
              "function generate generic if in inout is library loop map not of on or others "
              "out package port process range record return signal subtype then to type use "
              "variable wait when while with",
          .quotes = "\"",
          .any_case = true},
    Rules{.id = "xml", .form = Form::Markup},
    // With a grammar, but here for large texts
    Rules{.id = "html", .form = Form::Markup},
    Rules{.id = "javascript", .quotes = "\"'`"},
    Rules{.id = "json", .keywords = "true false null", .quotes = "\""},
    Rules{.id = "jsonc", .keywords = "true false null", .quotes = "\""},
    Rules{.id = "markdown", .form = Form::None},
    Rules{.id = "python", .long_quotes = true},
    Rules{.id = "tsx", .quotes = "\"'`"},
    Rules{.id = "typescript", .quotes = "\"'`"},
    Rules{.id = "yaml", .form = Form::Headers},
};

bool is_digit(char c) {
    return c >= '0' && c <= '9';
}
bool is_letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           static_cast<unsigned char>(c) >= 0x80U;
}
bool is_word(char c) {
    return is_letter(c) || is_digit(c);
}
char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}
bool is_space(char c) {
    return c == ' ' || c == '\t';
}

bool same(std::string_view a, std::string_view b, bool any_case) {
    return std::ranges::equal(
        a, b, [any_case](char x, char y) { return x == y || (any_case && lower(x) == lower(y)); });
}

bool is_one_of(std::string_view word, std::string_view list, bool any_case) {
    while (!list.empty()) {
        const std::size_t end = std::min(list.find(' '), list.size());
        if (end == word.size() && same(word, list.substr(0, end), any_case)) {
            return true;
        }
        list.remove_prefix(std::min(end + 1, list.size()));
    }
    return false;
}

class Lexer {
public:
    Lexer(const Language& language, const Rules& rules, std::string_view text)
        : language_(language), rules_(rules), text_(text) {}

    SyntaxSpans run() {
        while (at_ < text_.size()) {
            const std::size_t before = at_;
            switch (rules_.form) {
            case Form::Code:
                code(text_.size());
                break;
            case Form::Markup:
                markup();
                break;
            default:
                line();
            }
            if (at_ == before) {
                ++at_;
            }
        }
        return std::move(spans_);
    }

private:
    std::string_view rest() const { return text_.substr(at_); }
    std::size_t line_end() const { return std::min(text_.find('\n', at_), text_.size()); }

    // Colors up to `end` and goes there.
    void add(std::size_t end, SyntaxKind kind) {
        end = std::min(end, text_.size());
        if (end > at_ && kind != SyntaxKind::Plain) {
            spans_.push_back({.begin = at_, .end = end, .kind = kind});
        }
        at_ = std::max(end, at_);
    }

    bool comment(bool line_start) {
        const std::string_view mark = language_.line_comment;
        // REM, and marks that also mean something else in the middle of a line
        const bool only_first = mark == "REM" || mark == ".." || rules_.form == Form::Prose ||
                                (mark == "\"" && !line_start);
        const bool blank_before = at_ == 0 || is_space(text_[at_ - 1]) || text_[at_ - 1] == '\n';
        const bool allowed =
            line_start || (!only_first && (mark != "#" || blank_before) && mark != ";;");
        const bool ini = language_.id == "ini" && line_start && rest().starts_with(';');
        const bool php = language_.id == "php" && blank_before && rest().starts_with('#');
        const bool here = !mark.empty() && same(rest().substr(0, mark.size()), mark, true) &&
                          (mark != "REM" || rest().size() == 3 || !is_word(rest()[3]));
        if ((allowed && here) || ini || php) {
            add(line_end(), SyntaxKind::Comment);
            return true;
        }
        std::string_view begin = language_.comment_begin;
        std::string_view end = language_.comment_end;
        if (begin.empty() && (mark == "//" || language_.id == "sql")) {
            begin = "/*";
            end = "*/";
        }
        if (!begin.empty() && rest().starts_with(begin)) {
            const std::size_t behind = text_.find(end, at_ + begin.size());
            add(behind == std::string_view::npos ? text_.size() : behind + end.size(),
                SyntaxKind::Comment);
            return true;
        }
        return false;
    }

    // A string from here, also as a key if a colon follows.
    bool quoted(std::size_t limit) {
        const char quote = text_[at_];
        if (!rules_.quotes.contains(quote)) {
            return false;
        }
        const std::string triple(3, quote);
        const bool long_quote = rules_.long_quotes && rest().starts_with(triple);
        const bool over_lines = long_quote || quote == '`';
        std::size_t end = at_ + (long_quote ? 3 : 1);
        while (end < limit) {
            const char c = text_[end];
            if (c == '\\') {
                end += 2;
            } else if (c == '\n' && !over_lines) {
                break;
            } else if (long_quote ? text_.substr(end).starts_with(triple) : c == quote) {
                end += long_quote ? 3 : 1;
                break;
            } else {
                ++end;
            }
        }
        end = std::min(end, limit);
        const std::size_t next = text_.find_first_not_of(" \t", end);
        const bool key = language_.id.starts_with("json") && next != std::string_view::npos &&
                         text_[next] == ':';
        add(end, key ? SyntaxKind::Property : SyntaxKind::String);
        return true;
    }

    void number(std::size_t limit) {
        std::size_t end = at_;
        while (end < limit && (is_word(text_[end]) || text_[end] == '.' ||
                               ((text_[end] == '+' || text_[end] == '-') &&
                                lower(text_[end - 1]) == 'e' && !rest().starts_with("0x")))) {
            ++end;
        }
        add(end, SyntaxKind::Number);
    }

    void word(std::size_t limit) {
        std::size_t end = at_ + 1;
        while (end < limit && is_word(text_[end])) {
            ++end;
        }
        const std::string_view word = text_.substr(at_, end - at_);
        const std::string_view keywords =
            rules_.keywords.empty() ? common_keywords : rules_.keywords;
        if (is_one_of(word, keywords, rules_.any_case)) {
            add(end, SyntaxKind::Keyword);
        } else if (end < limit && text_[end] == '(') {
            add(end, SyntaxKind::Function);
        } else if (word.size() > 1 && word[0] >= 'A' && word[0] <= 'Z' &&
                   std::ranges::any_of(word, [](char c) { return c >= 'a' && c <= 'z'; }) &&
                   !rules_.any_case) {
            add(end, SyntaxKind::Type);
        } else {
            at_ = end;
        }
    }

    void code(std::size_t limit) {
        bool line_start = at_ == 0 || text_[at_ - 1] == '\n';
        while (at_ < limit) {
            const char c = text_[at_];
            if (c == '\n' || is_space(c) || c == '\r') {
                line_start = line_start || c == '\n';
                ++at_;
                continue;
            }
            if (!comment(line_start) && !quoted(limit)) {
                if (is_digit(c)) {
                    number(limit);
                } else if (is_letter(c) || ((c == '@' || c == '#' || c == '$' || c == '-') &&
                                            at_ + 1 < limit && is_letter(text_[at_ + 1]))) {
                    const bool make = language_.id == "makefile" && line_start;
                    const std::size_t end = std::min(line_end(), limit);
                    const std::size_t colon = text_.substr(at_, end - at_).find_first_of(":=");
                    if (make && colon != std::string_view::npos) {
                        const bool target = text_[at_ + colon] == ':';
                        add(at_ + colon, target ? SyntaxKind::Function : SyntaxKind::Property);
                    } else {
                        word(limit);
                    }
                } else {
                    add(at_ + 1, SyntaxKind::Punctuation);
                }
            }
            line_start = false;
        }
        at_ = std::max(at_, limit);
    }

    // The value behind a key: strings, numbers and words such as true.
    void value(std::size_t end) {
        while (at_ < end) {
            const char c = text_[at_];
            if (comment(false) || quoted(rules_.long_quotes ? text_.size() : end)) {
                continue;
            }
            const bool word_start = at_ == 0 || !is_word(text_[at_ - 1]);
            if (is_digit(c) && word_start) {
                number(end);
            } else if (is_letter(c)) {
                std::size_t behind = at_;
                while (behind < end && is_word(text_[behind])) {
                    ++behind;
                }
                const bool constant = is_one_of(text_.substr(at_, behind - at_),
                                                "true false yes no on off null none", true);
                add(behind, constant ? SyntaxKind::Number : SyntaxKind::Plain);
            } else {
                add(at_ + 1, std::string_view("[]{},=").contains(c) ? SyntaxKind::Punctuation
                                                                    : SyntaxKind::Plain);
            }
        }
    }

    void line() {
        const std::size_t end = line_end();
        while (at_ < end && is_space(text_[at_]) && rules_.form != Form::Diff) {
            ++at_;
        }
        if (at_ >= end) {
            return;
        }
        switch (rules_.form) {
        case Form::Keys:
            if (comment(true)) {
                return;
            }
            if (text_[at_] == '[') {
                add(std::max(at_, text_.substr(0, end).rfind(']') + 1), SyntaxKind::Heading);
            } else if (const std::size_t mark = text_.substr(0, end).find_first_of("=:", at_);
                       mark != std::string_view::npos) {
                add(mark, SyntaxKind::Property);
                add(mark + 1, SyntaxKind::Punctuation);
            }
            value(end);
            break;
        case Form::Headers: {
            if (comment(true)) {
                return;
            }
            if (language_.id == "yaml" && rest().starts_with("- ")) {
                add(at_ + 1, SyntaxKind::Punctuation);
                return;
            }
            const std::size_t mark = text_.substr(0, end).find_first_of(" :", at_);
            if (mark != std::string_view::npos && text_[mark] == ':') {
                add(mark, SyntaxKind::Property);
                add(mark + 1, SyntaxKind::Punctuation);
                value(end);
            } else if (language_.id == "mail" && text_[at_] == '>') {
                add(end, SyntaxKind::Comment);
            } else {
                at_ = end;
            }
            break;
        }
        case Form::Table:
            while (at_ < end) {
                const char c = text_[at_];
                if (quoted(text_.size())) {
                    continue;
                }
                if (std::string_view(",;\t|").contains(c)) {
                    add(at_ + 1, SyntaxKind::Punctuation);
                } else {
                    const std::size_t cell =
                        std::min(text_.substr(0, end).find_first_of(",;\t|", at_), end);
                    const std::string_view content = text_.substr(at_, cell - at_);
                    const bool numeric =
                        std::ranges::any_of(content, is_digit) &&
                        content.find_first_not_of("0123456789.+-eE% \r") == std::string_view::npos;
                    add(cell, numeric ? SyntaxKind::Number : SyntaxKind::Plain);
                }
            }
            break;
        case Form::Diff: {
            const std::string_view all = rest().substr(0, end - at_);
            const bool head = all.starts_with("+++") || all.starts_with("---") ||
                              all.starts_with("diff ") || all.starts_with("index ") ||
                              all.starts_with("new file") || all.starts_with("deleted file") ||
                              all.starts_with("rename ") || all.starts_with("similarity ");
            add(end, head                    ? SyntaxKind::Keyword
                     : all.starts_with("@@") ? SyntaxKind::Function
                     : all[0] == '+'         ? SyntaxKind::String
                     : all[0] == '-'         ? SyntaxKind::Tag
                     : all[0] == '\\'        ? SyntaxKind::Comment
                                             : SyntaxKind::Plain);
            break;
        }
        case Form::Log:
            log(end);
            break;
        case Form::Prose:
            if (!comment(true)) {
                at_ = end;
            }
            break;
        default:
            at_ = end;
        }
    }

    void log(std::size_t end) {
        while (at_ < end) {
            const char c = text_[at_];
            if (is_digit(c)) {
                number(end);
            } else if (is_letter(c)) {
                std::size_t behind = at_;
                while (behind < end && is_word(text_[behind])) {
                    ++behind;
                }
                const std::string_view word = text_.substr(at_, behind - at_);
                using enum SyntaxKind;
                add(behind, is_one_of(word, "error fatal critical panic err failed", true) ? Tag
                            : is_one_of(word, "warn warning", true)        ? Attribute
                            : is_one_of(word, "info notice", true)         ? Function
                            : is_one_of(word, "debug trace verbose", true) ? Comment
                                                                           : Plain);
            } else if (c == '"') {
                const std::size_t close = text_.substr(0, end).find('"', at_ + 1);
                add(close == std::string_view::npos ? at_ + 1 : close + 1,
                    close == std::string_view::npos ? SyntaxKind::Plain : SyntaxKind::String);
            } else {
                ++at_;
            }
        }
    }

    void markup() {
        if (comment(true)) {
            return;
        }
        if (text_[at_] == '&') {
            const std::size_t end = text_.substr(at_, 12).find(';');
            add(end == std::string_view::npos ? at_ + 1 : at_ + end + 1,
                end == std::string_view::npos ? SyntaxKind::Plain : SyntaxKind::Escape);
            return;
        }
        if (text_[at_] != '<') {
            at_ = std::min(text_.find_first_of("<&", at_), text_.size());
            return;
        }
        if (constexpr std::string_view data = "<![CDATA["; rest().starts_with(data)) {
            const std::size_t close = text_.find("]]>", at_);
            add(close == std::string_view::npos ? text_.size() : close + 3, SyntaxKind::String);
            return;
        }
        const bool declaration = rest().starts_with("<!") || rest().starts_with("<?");
        add(at_ + (rest().starts_with("</") || declaration ? 2 : 1), SyntaxKind::Punctuation);
        const auto name_end = [&] {
            return std::min(text_.find_first_of(" \t\r\n=<>/?\"'", at_), text_.size());
        };
        add(name_end(), declaration ? SyntaxKind::Keyword : SyntaxKind::Tag);
        while (at_ < text_.size()) {
            const char c = text_[at_];
            if (c == '<') {
                return; // a tag that is not complete yet
            }
            if (c == '"' || c == '\'') {
                const std::size_t close = text_.find(c, at_ + 1);
                add(close == std::string_view::npos ? line_end() : close + 1, SyntaxKind::String);
            } else if (c == '>') {
                add(at_ + 1, SyntaxKind::Punctuation);
                return;
            } else if (std::string_view("=/?").contains(c)) {
                add(at_ + 1, SyntaxKind::Punctuation);
            } else if (is_space(c) || c == '\n' || c == '\r') {
                ++at_;
            } else {
                add(name_end(), SyntaxKind::Attribute);
            }
        }
    }

    const Language& language_;
    const Rules& rules_;
    std::string_view text_;
    std::size_t at_ = 0;
    SyntaxSpans spans_;
};

} // namespace

bool has_colors(const Language& language) {
    const auto* const found = std::ranges::find(all_rules, language.id, &Rules::id);
    return found == all_rules.end() || found->form != Form::None || language.id == "markdown";
}

SyntaxSpans simple_spans(const Language& language, const Text& text, std::size_t begin,
                         std::size_t end) {
    static constexpr Rules usual{};
    const auto* const found = std::ranges::find(all_rules, language.id, &Rules::id);
    const Rules& rules = found != all_rules.end() ? *found : usual;
    end = std::min(end, text.size());
    if (begin >= end || rules.form == Form::None) {
        return {};
    }
    std::size_t start = begin > run_up ? begin - run_up : 0;
    if (start > 0) {
        // At the start of a line, or in the middle of a very long one
        const std::size_t line = text.line_of(start) + 1;
        start = line < text.line_count() && text.line_start(line) <= begin ? text.line_start(line)
                                                                           : start;
    }
    const std::string part = text.substr(start, end - start);
    SyntaxSpans spans = Lexer(language, rules, part).run();
    SyntaxSpans wanted;
    for (const SyntaxSpan& span : spans) {
        const std::size_t from = std::max(span.begin + start, begin);
        const std::size_t to = span.end + start;
        if (from < to) {
            wanted.push_back({.begin = from, .end = to, .kind = span.kind});
        }
    }
    return wanted;
}

} // namespace ord
