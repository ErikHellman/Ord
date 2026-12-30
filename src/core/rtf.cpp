// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/rtf.h"

#include "core/charset.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace ord {
namespace {

constexpr std::size_t deepest = 500;
constexpr float usual_size = 24; // in half points
constexpr float twips_per_pixel = 15;
constexpr std::size_t largest_picture = 50'000'000;
constexpr std::size_t most_columns = 200;

enum class Place : std::uint8_t { Text, Skipped, Fonts, Colors, Picture, Field };

struct Paragraph {
    PageAlign align = PageAlign::Left;
    int left = 0; // in twips
    int first = 0;
    int after = 0;
    bool in_table = false;
};

struct State {
    PageStyle style;
    Paragraph paragraph;
    Place place = Place::Text;
    int font = -1;
    int after_unicode = 1; // characters for programs without Unicode
    bool hidden = false;
};

struct Font {
    std::string name;
    int charset = 0;
};

struct CellLook {
    std::int32_t background = -1;
    bool merged = false; // with the one before
};

// A letter for a word such as \bullet
struct Special {
    std::string_view word;
    std::string_view text;
};
constexpr std::array<Special, 14> specials{{{"bullet", "•"},
                                            {"emdash", "—"},
                                            {"endash", "–"},
                                            {"lquote", "‘"},
                                            {"rquote", "’"},
                                            {"ldblquote", "“"},
                                            {"rdblquote", "”"},
                                            {"emspace", "\u2003"},
                                            {"enspace", "\u2002"},
                                            {"qmspace", "\u2005"},
                                            {"zwj", "\u200D"},
                                            {"zwnj", "\u200C"},
                                            {"tab", "\t"},
                                            {"nestcell", "\t"}}};

// Parts that are not the text of the document
constexpr std::array<std::string_view, 24> skipped{
    "stylesheet", "info",    "header",  "headerl", "headerr",   "headerf",
    "footer",     "footerl", "footerr", "footerf", "footnote",  "annotation",
    "nonshppict", "objdata", "filetbl", "revtbl",  "listtable", "listoverridetable",
    "xe",         "tc",      "pntxta",  "pntxtb",  "themedata", "colorschememapping"};

int hex(char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

std::string codepage_of(int charset, int usual) {
    static constexpr std::array<std::pair<int, int>, 15> pages{{{128, 932},
                                                                {129, 949},
                                                                {134, 936},
                                                                {136, 950},
                                                                {161, 1253},
                                                                {162, 1254},
                                                                {163, 1258},
                                                                {177, 1255},
                                                                {178, 1256},
                                                                {186, 1257},
                                                                {204, 1251},
                                                                {222, 874},
                                                                {238, 1250},
                                                                {77, 10'000},
                                                                {255, 437}}};
    int page = usual;
    for (const auto& [set, number] : pages) {
        page = set == charset ? number : page;
    }
    return page == 10'000   ? "MACINTOSH"
           : page == 65'001 ? "UTF-8"
                            : "CP" + std::to_string(std::clamp(page, 0, 99'999));
}

void add_character(std::string& to, char32_t c) {
    const auto put = [&to](std::uint32_t byte) { to += static_cast<char>(byte); };
    if (c < 0x80) {
        put(c);
    } else if (c < 0x800) {
        put(0xC0U | (c >> 6U));
        put(0x80U | (c & 0x3FU));
    } else if (c < 0x10000) {
        put(0xE0U | (c >> 12U));
        put(0x80U | ((c >> 6U) & 0x3FU));
        put(0x80U | (c & 0x3FU));
    } else {
        put(0xF0U | (c >> 18U));
        put(0x80U | ((c >> 12U) & 0x3FU));
        put(0x80U | ((c >> 6U) & 0x3FU));
        put(0x80U | (c & 0x3FU));
    }
}

class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    Page read(const std::stop_token& stop) {
        std::size_t count = 0;
        std::size_t too_deep = 0;
        while (at_ < text_.size() && (++count % 4096 != 0 || !stop.stop_requested())) {
            const char c = text_[at_];
            if (c == '{') {
                ++at_;
                flush();
                if (stack_.size() < deepest) {
                    stack_.push_back(now_);
                    starts_ = true;
                } else {
                    ++too_deep;
                }
            } else if (c == '}') {
                ++at_;
                flush();
                if (too_deep > 0) {
                    --too_deep;
                } else {
                    end_group();
                }
            } else if (c == '\\') {
                ++at_;
                control();
            } else if (c == '\n' || c == '\r' || c == '\0') {
                ++at_;
            } else {
                const std::size_t end = std::min(
                    text_.find_first_of(std::string_view("{}\\\r\n\0", 6), at_), text_.size());
                plain(text_.substr(at_, end - at_));
                at_ = end;
                starts_ = false;
            }
        }
        flush();
        if (!paragraph_.text.empty()) {
            end_paragraph();
        }
        end_table();
        return std::move(page_);
    }

private:
    // ------------------------------------------------------------ groups and words

    void end_group() {
        const Place left = now_.place;
        if (stack_.empty()) {
            return;
        }
        now_ = stack_.back();
        stack_.pop_back();
        starts_ = false;
        if (left == Place::Picture && now_.place != Place::Picture) {
            add_picture();
        } else if (left == Place::Field && now_.place != Place::Field) {
            begin_link(); // for the rest of the group around it
        }
    }

    void control() {
        if (at_ >= text_.size()) {
            return;
        }
        const char c = text_[at_];
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (!letter) {
            ++at_;
            symbol(c);
            return;
        }
        std::size_t end = at_;
        while (end < text_.size() && end < at_ + 32 &&
               ((text_[end] >= 'a' && text_[end] <= 'z') ||
                (text_[end] >= 'A' && text_[end] <= 'Z'))) {
            ++end;
        }
        const std::string_view word = text_.substr(at_, end - at_);
        at_ = end;
        std::optional<int> number;
        std::size_t digits = end;
        if (digits < text_.size() && text_[digits] == '-') {
            ++digits;
        }
        while (digits < text_.size() && text_[digits] >= '0' && text_[digits] <= '9') {
            ++digits;
        }
        int value = 0;
        const auto [last, error] =
            std::from_chars(text_.data() + end, text_.data() + digits, value);
        if (digits > end && error == std::errc()) {
            number = std::clamp(value, -100'000'000, 100'000'000);
        }
        if (digits > end + 1 || (digits > end && text_[end] != '-')) {
            at_ = digits;
        }
        if (at_ < text_.size() && text_[at_] == ' ') {
            ++at_;
        }
        if (word != "u") {
            flush();
        }
        const bool first = std::exchange(starts_, false);
        const bool extra = std::exchange(extra_, false);
        this->word(word, number, first, extra);
    }

    void symbol(char c) {
        if (c == '\'') {
            const int high = at_ < text_.size() ? hex(text_[at_]) : -1;
            const int low = at_ + 1 < text_.size() ? hex(text_[at_ + 1]) : -1;
            if (high < 0 || low < 0) {
                return;
            }
            at_ += 2;
            starts_ = false;
            if (skip_ > 0) {
                --skip_;
            } else {
                bytes_ += static_cast<char>((high * 16) + low);
            }
            return;
        }
        if (c == '*') {
            extra_ = true;
            return;
        }
        flush();
        starts_ = false;
        if (c == '~') {
            add("\u00A0");
        } else if (c == '_') {
            add("\u2011");
        } else if (c == '\\' || c == '{' || c == '}') {
            if (skip_ > 0) {
                --skip_;
            } else {
                add(std::string_view(&c, 1));
            }
        } else if (c == '\n' || c == '\r') {
            end_text_paragraph();
        }
    }

    void word(std::string_view word, std::optional<int> number, bool first, bool extra) {
        if (first || extra) {
            if (word == "fonttbl") {
                now_.place = Place::Fonts;
                return;
            }
            if (word == "colortbl") {
                now_.place = Place::Colors;
                return;
            }
            if (word == "pict" && now_.place != Place::Skipped) {
                now_.place = Place::Picture;
                picture_ = {};
                return;
            }
            if (word == "fldinst" && now_.place != Place::Skipped) {
                now_.place = Place::Field;
                field_.clear();
                return;
            }
            if (word == "shppict") {
                return;
            }
            if (extra || std::ranges::contains(skipped, word)) {
                now_.place = Place::Skipped;
                return;
            }
        }
        const int value = number.value_or(0);
        if (word == "bin") {
            const std::size_t size =
                std::min(static_cast<std::size_t>(std::max(0, value)), text_.size() - at_);
            if (now_.place == Place::Picture && size <= largest_picture) {
                picture_.bytes += text_.substr(at_, size);
            }
            at_ += size;
            return;
        }
        if (word == "u") {
            unicode(value);
            return;
        }
        if (word == "uc") {
            now_.after_unicode = std::clamp(value, 0, 10);
            return;
        }
        switch (now_.place) {
        case Place::Skipped:
        case Place::Field:
            break;
        case Place::Fonts:
            font_word(word, value);
            break;
        case Place::Colors:
            color_.at(0) = word == "red" ? value : color_.at(0);
            color_.at(1) = word == "green" ? value : color_.at(1);
            color_.at(2) = word == "blue" ? value : color_.at(2);
            has_color_ = has_color_ || word == "red" || word == "green" || word == "blue";
            break;
        case Place::Picture:
            picture_word(word, value);
            break;
        case Place::Text:
            if (!table_word(word, value) && !paragraph_word(word, value)) {
                style_word(word, number);
            }
            break;
        }
    }

    void unicode(int value) {
        flush();
        skip_ = now_.after_unicode;
        const auto unit = static_cast<std::uint32_t>(value < 0 ? value + 65'536 : value);
        std::string text;
        if (unit >= 0xD800 && unit < 0xDC00) {
            surrogate_ = unit;
            return;
        }
        if (unit >= 0xDC00 && unit < 0xE000) {
            if (surrogate_ == 0) {
                return;
            }
            add_character(text, 0x10000 + ((surrogate_ - 0xD800) << 10U) + (unit - 0xDC00));
        } else if (unit > 0 && unit < 0x110000) {
            // Letters of a symbol font are in the private area.
            add_character(text, unit == 0xF0B7 ? 0x2022 : unit);
        }
        surrogate_ = 0;
        add(text);
    }

    // ------------------------------------------------------------ tables of fonts and colors

    void font_word(std::string_view word, int value) {
        if (word == "f") {
            font_ = value;
            fonts_.try_emplace(value);
        } else if (word == "fcharset" && fonts_.contains(font_)) {
            fonts_[font_].charset = value;
        }
    }

    void plain(std::string_view text) {
        const std::size_t left = std::min(text.size(), static_cast<std::size_t>(skip_));
        skip_ -= static_cast<int>(left);
        text.remove_prefix(left);
        if (text.empty()) {
            return;
        }
        switch (now_.place) {
        case Place::Skipped:
            break;
        case Place::Colors:
            for (const char c : text) {
                if (c == ';') {
                    const auto part = [this](std::size_t i) {
                        return static_cast<std::uint32_t>(std::clamp(color_.at(i), 0, 255));
                    };
                    colors_.push_back(has_color_ ? static_cast<std::int32_t>(
                                                       (part(0) << 16U) | (part(1) << 8U) | part(2))
                                                 : -1);
                    color_ = {};
                    has_color_ = false;
                }
            }
            break;
        case Place::Picture:
            for (const char c : text) {
                const int digit = hex(c);
                if (digit >= 0 && picture_.bytes.size() < largest_picture) {
                    if (picture_.half < 0) {
                        picture_.half = digit;
                    } else {
                        picture_.bytes += static_cast<char>((picture_.half * 16) + digit);
                        picture_.half = -1;
                    }
                }
            }
            break;
        default:
            if (bytes_.empty() && is_utf8(text)) {
                add(text);
            } else {
                bytes_ += text;
            }
        }
    }

    // Bytes in the encoding of the font
    void flush() {
        if (bytes_.empty()) {
            return;
        }
        const auto font = fonts_.find(now_.place == Place::Fonts ? font_ : now_.font);
        const int charset = font != fonts_.end() ? font->second.charset : 0;
        std::string text;
        if (charset == 2) { // symbols
            for (const char c : bytes_) {
                text += c == '\xB7' ? "•" : c == '\xA7' ? "▪" : c == 'o' ? "o" : "";
            }
        } else {
            text = to_utf8(bytes_, codepage_of(charset, codepage_));
        }
        bytes_.clear();
        add(text);
    }

    void add(std::string_view text) {
        if (text.empty()) {
            return;
        }
        switch (now_.place) {
        case Place::Text:
            if (!now_.hidden) {
                begin_paragraph();
                paragraph_.text.add(text, style());
            }
            break;
        case Place::Field:
            if (field_.size() < 10'000) {
                field_ += text;
            }
            break;
        case Place::Fonts:
            if (Font& font = fonts_[font_]; font.name.size() < 200) {
                font.name += text;
            }
            break;
        default:
            break;
        }
    }

    PageStyle style() {
        PageStyle style = now_.style;
        style.family = -1;
        const auto font = fonts_.find(now_.font);
        if (font == fonts_.end() || font->second.charset == 2) {
            return style;
        }
        std::string_view name = font->second.name;
        name = name.substr(0, name.find(';'));
        if (!name.empty()) {
            const auto found = std::ranges::find(page_.families, name);
            style.family = static_cast<std::int32_t>(found - page_.families.begin());
            if (found == page_.families.end()) {
                page_.families.emplace_back(name);
            }
        }
        return style;
    }

    std::int32_t color(int index) const {
        return index > 0 && static_cast<std::size_t>(index) < colors_.size()
                   ? colors_[static_cast<std::size_t>(index)]
                   : -1;
    }

    // ------------------------------------------------------------ styles

    void style_word(std::string_view word, std::optional<int> number) {
        PageStyle& style = now_.style;
        const int value = number.value_or(0);
        const bool on = number.value_or(1) != 0;
        if (word == "b") {
            style.bold = on;
        } else if (word == "i") {
            style.italic = on;
        } else if (word == "ulnone") {
            style.underline = false;
        } else if (word == "ul" || word == "uld" || word == "uldb" || word == "ulw" ||
                   word == "uldash" || word == "ulth" || word == "ulwave") {
            style.underline = on;
        } else if (word == "strike" || word == "striked") {
            style.strike = on;
        } else if (word == "super") {
            style.script = on ? PageStyle::Script::Above : PageStyle::Script::Normal;
        } else if (word == "sub") {
            style.script = on ? PageStyle::Script::Below : PageStyle::Script::Normal;
        } else if (word == "nosupersub") {
            style.script = PageStyle::Script::Normal;
        } else if (word == "fs") {
            style.scale =
                std::clamp(static_cast<float>(number.value_or(24)), 2.F, 400.F) / usual_size;
        } else if (word == "f") {
            now_.font = value;
        } else if (word == "cf") {
            style.color = color(value);
        } else if (word == "cb" || word == "highlight" || word == "chcbpat") {
            const std::int32_t back = color(value);
            style.background = back == 0xFFFFFF ? -1 : back;
        } else if (word == "v" || word == "deleted") {
            now_.hidden = on;
        } else if (word == "plain") {
            const std::int32_t link = style.link;
            style = {};
            style.link = link;
            now_.font = default_font_;
            now_.hidden = false;
        } else if (word == "deff") {
            default_font_ = value;
            now_.font = value;
        } else if (word == "ansicpg") {
            codepage_ = value;
        } else if (word == "mac") {
            codepage_ = 10'000;
        } else if (word == "pc") {
            codepage_ = 437;
        } else if (word == "line" || word == "lbr") {
            add("\n");
        } else if (const auto* const found = std::ranges::find(specials, word, &Special::word);
                   found != specials.end()) {
            add(found->text);
        }
    }

    bool paragraph_word(std::string_view word, int value) {
        Paragraph& look = now_.paragraph;
        if (word == "par" || word == "sect" || word == "page" || word == "nestrow") {
            end_text_paragraph();
        } else if (word == "pard") {
            look = {};
        } else if (word == "ql") {
            look.align = PageAlign::Left;
        } else if (word == "qc") {
            look.align = PageAlign::Center;
        } else if (word == "qr") {
            look.align = PageAlign::Right;
        } else if (word == "qj") {
            look.align = PageAlign::Justify;
        } else if (word == "li" || word == "lin") {
            look.left = value;
        } else if (word == "fi") {
            look.first = value;
        } else if (word == "sa") {
            look.after = value;
        } else if (word == "intbl") {
            look.in_table = true;
        } else {
            return false;
        }
        return true;
    }

    // ------------------------------------------------------------ paragraphs and tables

    void begin_paragraph() {
        if (!now_.paragraph.in_table) {
            end_table();
        }
    }

    void end_text_paragraph() {
        if (now_.paragraph.in_table) {
            paragraph_.text.add("\n", style());
        } else {
            end_paragraph();
        }
    }

    void end_paragraph() {
        end_table();
        const Paragraph& look = now_.paragraph;
        if (paragraph_.text.empty()) {
            paragraph_.text.add("\u00A0", style()); // an empty line
        }
        paragraph_.align = look.align;
        paragraph_.tight = !loose_;
        loose_ = look.after >= 100;
        paragraph_.indent =
            std::clamp(static_cast<float>(look.left + look.first) / twips_per_pixel, 0.F, 400.F);
        page_.blocks.push_back(std::exchange(paragraph_, {}));
    }

    bool table_word(std::string_view word, int value) {
        if (word == "trowd") {
            looks_.clear();
            look_ = {};
        } else if (word == "cellx") {
            if (looks_.size() < most_columns) {
                looks_.push_back(look_);
            }
            look_ = {};
        } else if (word == "clcbpat") {
            look_.background = color(value);
            look_.background = look_.background == 0xFFFFFF ? -1 : look_.background;
        } else if (word == "clmrg") {
            look_.merged = true;
        } else if (word == "brdrs" || word == "brdrth" || word == "brdrdb" || word == "brdrdot") {
            table_lines_ = true;
        } else if (word == "cell") {
            end_cell();
        } else if (word == "row") {
            end_row();
        } else {
            return false;
        }
        return true;
    }

    void end_cell() {
        if (row_.size() >= most_columns) {
            paragraph_ = {};
            return;
        }
        PageText& text = paragraph_.text;
        while (text.text.ends_with('\n')) {
            text.cut(text.text.size() - 1);
        }
        row_.push_back({.text = std::move(text), .align = now_.paragraph.align});
        paragraph_ = {};
    }

    void end_row() {
        std::vector<PageCell> cells;
        for (std::size_t i = 0; i < row_.size(); ++i) {
            const CellLook look = i < looks_.size() ? looks_[i] : CellLook{};
            if (look.merged && !cells.empty()) {
                ++cells.back().span;
                continue;
            }
            row_[i].background = look.background;
            cells.push_back(std::move(row_[i]));
        }
        row_.clear();
        if (!cells.empty()) {
            rows_.push_back(std::move(cells));
        }
    }

    void end_table() {
        if (!row_.empty()) {
            end_row();
        }
        if (rows_.empty()) {
            return;
        }
        PageBlock table{.kind = PageBlock::Kind::Table};
        table.lines = std::exchange(table_lines_, false);
        table.rows = std::exchange(rows_, {});
        page_.blocks.push_back(std::move(table));
    }

    // ------------------------------------------------------------ pictures and links

    struct Picture {
        std::string bytes;
        int half = -1; // of a byte
        std::string_view type;
        float width = 0;
        float height = 0;
        int scale_x = 100;
        int scale_y = 100;
    };

    void picture_word(std::string_view word, int value) {
        if (word == "pngblip") {
            picture_.type = "image/png";
        } else if (word == "jpegblip") {
            picture_.type = "image/jpeg";
        } else if (word == "picwgoal") {
            picture_.width = static_cast<float>(value) / twips_per_pixel;
        } else if (word == "pichgoal") {
            picture_.height = static_cast<float>(value) / twips_per_pixel;
        } else if (word == "picscalex") {
            picture_.scale_x = value;
        } else if (word == "picscaley") {
            picture_.scale_y = value;
        }
    }

    void add_picture() {
        const Picture picture = std::exchange(picture_, {});
        if (picture.type.empty() || picture.bytes.empty() || now_.place != Place::Text) {
            return;
        }
        begin_paragraph();
        PageStyle style = this->style();
        style.image = static_cast<std::int32_t>(page_.images.size());
        const auto size = [](float length, int scale) {
            return std::clamp(length * static_cast<float>(scale) / 100, 0.F, 20'000.F);
        };
        page_.images.push_back(
            {.source = "data:" + std::string(picture.type) + ";base64," + to_base64(picture.bytes),
             .alt = {},
             .width = size(picture.width, picture.scale_x),
             .height = size(picture.height, picture.scale_y)});
        paragraph_.text.add("\uFFFC", style);
    }

    void begin_link() {
        // HYPERLINK "https://…" or, for a place in the text, HYPERLINK \l "name"
        std::string_view text = field_;
        const std::size_t begin = text.find_first_not_of(' ');
        if (begin == std::string_view::npos || !text.substr(begin).starts_with("HYPERLINK")) {
            return;
        }
        text.remove_prefix(begin + 9);
        if (text.contains("\\l")) {
            return;
        }
        const std::size_t quote = text.find('"');
        const std::size_t end = quote == std::string_view::npos ? quote : text.find('"', quote + 1);
        std::string target;
        if (end != std::string_view::npos) {
            target = text.substr(quote + 1, end - quote - 1);
        } else if (const std::size_t word = text.find_first_not_of(' ');
                   word != std::string_view::npos) {
            target = text.substr(word, text.find(' ', word) - word);
        }
        if (!target.empty()) {
            now_.style.link = static_cast<std::int32_t>(page_.links.size());
            page_.links.push_back({.target = std::move(target), .title = {}});
        }
    }

    std::string_view text_;
    std::size_t at_ = 0;
    State now_;
    std::vector<State> stack_;
    bool starts_ = false; // The next word is the first one of its group.
    bool extra_ = false;  // after \*
    int skip_ = 0;        // characters after \u
    std::uint32_t surrogate_ = 0;
    std::string bytes_;
    int codepage_ = 1252;
    int default_font_ = -1;
    int font_ = 0; // in the table
    std::map<int, Font> fonts_;
    std::vector<std::int32_t> colors_;
    std::array<int, 3> color_{};
    bool has_color_ = false;
    Page page_;
    PageBlock paragraph_;
    bool loose_ = true;
    std::vector<CellLook> looks_;
    CellLook look_;
    bool table_lines_ = false;
    std::vector<PageCell> row_;
    std::vector<std::vector<PageCell>> rows_;
    Picture picture_;
    std::string field_;
};

} // namespace

Page read_rtf(std::string_view text, const std::stop_token& stop) {
    return Reader(text).read(stop);
}

} // namespace ord
