// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "page.h"

#include "language.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <map>
#include <ranges>

namespace ord {
namespace {

constexpr std::size_t deepest = 200;
constexpr std::size_t largest_code = 200'000;
constexpr std::string_view image_character = "\uFFFC";

constexpr bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && is_space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

std::string lower(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
    }
    return result;
}

bool one_of(std::string_view tag, std::string_view list) {
    // The list has a space at both ends.
    const std::size_t at = list.find(std::string(" ").append(tag).append(" "));
    return at != std::string_view::npos;
}

constexpr std::string_view block_tags =
    " address article aside blockquote body caption center dd details dialog div dl dt fieldset "
    "figcaption figure footer form h1 h2 h3 h4 h5 h6 header hr html li main nav ol p pre section "
    "summary table tbody td tfoot th thead tr ul ";
constexpr std::string_view hidden_tags =
    " applet audio canvas embed head iframe math noscript object script select style svg template "
    "textarea title video ";
constexpr std::string_view void_tags =
    " area base basefont bgsound br col frame hr img input link meta param source track wbr ";

// A number at the begin of a text
std::optional<float> number(std::string_view text, std::string_view* rest = nullptr) {
    text = trimmed(text);
    float value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc()) {
        return {};
    }
    if (rest != nullptr) {
        *rest = trimmed(text.substr(static_cast<std::size_t>(end - text.data())));
    }
    return value;
}

std::int32_t color_of(std::string_view text) {
    struct Name {
        std::string_view name;
        std::int32_t color;
    };
    static constexpr std::array names{
        Name{"black", 0x000000},  Name{"white", 0xFFFFFF},     Name{"red", 0xFF0000},
        Name{"green", 0x008000},  Name{"blue", 0x0000FF},      Name{"yellow", 0xFFFF00},
        Name{"gray", 0x808080},   Name{"grey", 0x808080},      Name{"silver", 0xC0C0C0},
        Name{"maroon", 0x800000}, Name{"purple", 0x800080},    Name{"fuchsia", 0xFF00FF},
        Name{"lime", 0x00FF00},   Name{"olive", 0x808000},     Name{"navy", 0x000080},
        Name{"teal", 0x008080},   Name{"aqua", 0x00FFFF},      Name{"orange", 0xFFA500},
        Name{"pink", 0xFFC0CB},   Name{"brown", 0xA52A2A},     Name{"darkgray", 0xA9A9A9},
        Name{"cyan", 0x00FFFF},   Name{"lightgray", 0xD3D3D3}, Name{"darkblue", 0x00008B},
        Name{"magenta", 0xFF00FF}};
    const std::string wanted = lower(trimmed(text));
    text = wanted;
    if (text.starts_with('#')) {
        text.remove_prefix(1);
        std::uint32_t value = 0;
        const auto [end, error] =
            std::from_chars(text.data(), text.data() + text.size(), value, 16);
        if (error != std::errc() || end != text.data() + text.size()) {
            return -1;
        }
        if (text.size() == 3) {
            const std::uint32_t r = value >> 8U;
            const std::uint32_t g = (value >> 4U) & 0xFU;
            const std::uint32_t b = value & 0xFU;
            return static_cast<std::int32_t>((r * 0x110000) + (g * 0x1100) + (b * 0x11));
        }
        return text.size() == 6 ? static_cast<std::int32_t>(value) : -1;
    }
    if (text.starts_with("rgb")) {
        std::uint32_t color = 0;
        const std::size_t open = text.find('(');
        if (open == std::string_view::npos) {
            return -1;
        }
        text.remove_prefix(open + 1);
        for (int i = 0; i < 3; ++i) {
            const auto part = number(text, &text);
            if (!part) {
                return -1;
            }
            color = (color << 8U) | static_cast<std::uint32_t>(std::clamp(*part, 0.F, 255.F));
            if (text.starts_with(',')) {
                text.remove_prefix(1);
            }
        }
        // A color that nobody can see, such as rgba(0, 0, 0, 0), is none.
        const auto alpha = number(text.starts_with('/') ? text.substr(1) : text);
        return alpha && *alpha == 0 ? -1 : static_cast<std::int32_t>(color);
    }
    const auto* const found = std::ranges::find(names, text, &Name::name);
    return found != names.end() ? found->color : -1;
}

// Of a font, as a part of 16 pixels
std::optional<float> scale_of(std::string_view text, float now) {
    static constexpr std::array<std::pair<std::string_view, float>, 9> names{{{"xx-small", 0.6F},
                                                                              {"x-small", 0.75F},
                                                                              {"small", 0.89F},
                                                                              {"medium", 1},
                                                                              {"large", 1.2F},
                                                                              {"x-large", 1.5F},
                                                                              {"xx-large", 2},
                                                                              {"smaller", 0.85F},
                                                                              {"larger", 1.2F}}};
    std::string_view unit;
    if (const auto value = number(text, &unit)) {
        const float scale = unit.starts_with("px")    ? *value / 16
                            : unit.starts_with("pt")  ? *value / 12
                            : unit.starts_with("rem") ? *value
                            : unit.starts_with("em")  ? *value * now
                            : unit.starts_with('%')   ? *value / 100 * now
                                                      : 0;
        return scale > 0 ? std::optional(std::clamp(scale, 0.5F, 4.F)) : std::nullopt;
    }
    const auto* const found =
        std::ranges::find(names, text, &std::pair<std::string_view, float>::first);
    return found != names.end() ? std::optional(found->second) : std::nullopt;
}

std::optional<PageAlign> align_of(std::string_view text) {
    const std::string value = lower(trimmed(text));
    return value == "center" || value == "middle" ? std::optional(PageAlign::Center)
           : value == "right" || value == "end"   ? std::optional(PageAlign::Right)
           : value == "left" || value == "start"  ? std::optional(PageAlign::Left)
           : value == "justify"                   ? std::optional(PageAlign::Justify)
                                                  : std::nullopt;
}

bool has(const PageBuilder::Attributes& attributes, std::string_view name) {
    return std::ranges::any_of(attributes,
                               [name](const auto& attribute) { return attribute.first == name; });
}

std::string_view bullet(std::size_t depth) {
    return depth % 3 == 0 ? "•" : depth % 3 == 1 ? "◦" : "▪";
}

// As GitHub makes them, but only ASCII letters become small ones. Links ignore case.
std::string anchor_of(std::string_view text) {
    std::string anchor;
    for (const char c : lower(trimmed(text))) {
        const bool letter = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
                            c == '_' || static_cast<unsigned char>(c) >= 0x80;
        if (letter) {
            anchor += c;
        } else if (c == ' ') {
            anchor += '-';
        }
    }
    return anchor;
}

const Language* language_named(std::string_view info) {
    const std::string name = lower(info.substr(0, info.find_first_of(" ,{:")));
    if (name.empty()) {
        return nullptr;
    }
    if (const Language* language = language_by_id(name)) {
        return language;
    }
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 8> others{
        {{"shell", "sh"},
         {"console", "sh"},
         {"c++", "cpp"},
         {"c#", "cs"},
         {"golang", "go"},
         {"node", "js"},
         {"docker", "dockerfile"},
         {"jsonc", "json"}}};
    const auto* const other =
        std::ranges::find(others, name, &std::pair<std::string_view, std::string_view>::first);
    const std::string ending(other != others.end() ? other->second : std::string_view(name));
    for (const Language& language : languages()) {
        if (one_of(ending, " " + std::string(language.extensions) + " ") ||
            lower(language.name) == name) {
            return &language;
        }
    }
    return nullptr;
}

} // namespace

// ---------------------------------------------------------------- text

void PageText::add(std::string_view more, const PageStyle& style) {
    if (more.empty()) {
        return;
    }
    if (runs.empty() || runs.back().style != style || style.image >= 0) {
        runs.push_back({.begin = text.size(), .end = text.size(), .style = style});
    }
    text += more;
    runs.back().end = text.size();
}

void PageText::cut(std::size_t size) {
    if (size < text.size()) {
        text.resize(size);
        while (!runs.empty() && runs.back().begin >= size) {
            runs.pop_back();
        }
        if (!runs.empty()) {
            runs.back().end = size;
        }
    }
}

void PageText::remove_prefix(std::size_t size) {
    size = std::min(size, text.size());
    text.erase(0, size);
    std::erase_if(runs, [size](const Run& run) { return run.end <= size; });
    for (Run& run : runs) {
        run.begin = std::max(run.begin, size) - size;
        run.end -= size;
    }
}

// ---------------------------------------------------------------- builder

std::string_view PageBuilder::find(const Attributes& attributes, std::string_view name) {
    const auto found =
        std::ranges::find(attributes, name, &std::pair<std::string, std::string>::first);
    return found != attributes.end() ? std::string_view(found->second) : std::string_view();
}

PageBuilder::PageBuilder(bool styled) : styled_(styled) {
    elements_.emplace_back();
}

void PageBuilder::set_card(bool card) {
    end_block();
    card_ = card;
}

std::vector<PageBlock>& PageBuilder::sink() {
    if (!tables_.empty() && tables_.back().in_cell) {
        return tables_.back().rows.back().back().blocks;
    }
    return page_.blocks;
}

PageBlock& PageBuilder::block() {
    if (block_) {
        return *block_;
    }
    PageBlock& made = block_.emplace();
    made.line = line_;
    made.card = card_;
    made.align = top().align;
    made.container = top().container;
    for (const Element& element : elements_ | std::views::reverse) {
        if (element.tag == "pre") {
            made.kind = PageBlock::Kind::Code;
            made.language = element.language;
            break;
        }
        if (element.tag.size() == 2 && element.tag[0] == 'h' && element.tag[1] >= '1' &&
            element.tag[1] <= '6') {
            made.kind = PageBlock::Kind::Heading;
            made.level = static_cast<std::uint8_t>(element.tag[1] - '0');
            break;
        }
        if (one_of(element.tag, block_tags)) {
            made.tight = element.tag == "li" || element.tag == "div" || element.tag == "dt" ||
                         element.tag == "dd";
            break;
        }
    }
    return made;
}

void PageBuilder::end_block() {
    if (!block_) {
        return;
    }
    PageBlock block = std::move(*block_);
    block_.reset();
    if (block.kind == PageBlock::Kind::Code) {
        if (block.text.text.ends_with('\n')) {
            block.text.cut(block.text.text.size() - 1);
        }
    } else {
        std::size_t size = block.text.text.size();
        while (size > 0 && is_space(block.text.text[size - 1])) {
            --size;
        }
        block.text.cut(size);
        if (block.text.empty()) {
            return;
        }
    }
    sink().push_back(std::move(block));
}

std::int32_t PageBuilder::new_container(PageContainer container) {
    container.parent = top().container;
    page_.containers.push_back(std::move(container));
    return static_cast<std::int32_t>(page_.containers.size()) - 1;
}

void PageBuilder::read_styles(Element& element, const Attributes& attributes) {
    if (const auto align = align_of(find(attributes, "align"))) {
        element.align = *align;
    }
    if (!styled_) {
        return;
    }
    if (const std::int32_t color = color_of(find(attributes, "color")); color >= 0) {
        element.style.color = color;
    }
    std::string_view styles = find(attributes, "style");
    while (!styles.empty()) {
        const std::size_t end = std::min(styles.find(';'), styles.size());
        const std::string_view rule = styles.substr(0, end);
        styles.remove_prefix(std::min(end + 1, styles.size()));
        const std::size_t colon = rule.find(':');
        if (colon == std::string_view::npos) {
            continue;
        }
        const std::string name = lower(trimmed(rule.substr(0, colon)));
        std::string value = lower(trimmed(rule.substr(colon + 1)));
        if (const std::size_t important = value.find("!important");
            important != std::string::npos) {
            value = trimmed(value.substr(0, important));
        }
        PageStyle& style = element.style;
        if (name == "color") {
            style.color = color_of(value);
        } else if (name == "background-color" || name == "background") {
            const std::int32_t color = color_of(value);
            // White is the color of the card.
            style.background = color == 0xFFFFFF ? -1 : color >= 0 ? color : style.background;
        } else if (name == "font-size") {
            const auto scale = scale_of(value, style.scale);
            element.hidden = element.hidden || number(value) == 0.F;
            style.scale = scale.value_or(style.scale);
        } else if (name == "font-weight") {
            style.bold = value == "bold" || value == "bolder" || number(value).value_or(0) >= 600;
        } else if (name == "font-style") {
            style.italic = value == "italic" || value == "oblique";
        } else if (name == "text-decoration" || name == "text-decoration-line") {
            style.underline = value.contains("underline");
            style.strike = value.contains("line-through");
        } else if (name == "text-align") {
            element.align = align_of(value).value_or(element.align);
        } else if (name == "display" || name == "visibility") {
            element.hidden = element.hidden || value == "none" || value == "hidden";
        }
    }
}

void PageBuilder::open(std::string_view tag, const Attributes& attributes) {
    if (tag == "br") {
        if (!top().hidden && !top().pre) {
            PageBlock& now = block();
            while (now.text.text.ends_with(' ')) {
                now.text.cut(now.text.text.size() - 1);
            }
            now.text.add("\n", top().style);
        } else if (!top().hidden) {
            verbatim("\n");
        }
        return;
    }
    if (tag == "img") {
        const auto size = [&](std::string_view name) {
            std::string_view unit;
            const float value = number(find(attributes, name), &unit).value_or(0);
            return unit.starts_with('%') ? -std::clamp(value, 0.F, 100.F) / 100
                                         : std::clamp(value, 0.F, 20'000.F);
        };
        image({.source = std::string(trimmed(find(attributes, "src"))),
               .alt = std::string(find(attributes, "alt")),
               .width = size("width"),
               .height = std::max(0.F, size("height"))});
        return;
    }
    if (tag == "input") {
        const std::int32_t container = top().container;
        if (lower(find(attributes, "type")) == "checkbox" && container >= 0 && !block_) {
            PageContainer& item = page_.containers[static_cast<std::size_t>(container)];
            const bool done = has(attributes, "checked");
            if (item.kind == PageContainer::Kind::Item) {
                item.task = done ? PageContainer::Task::Done : PageContainer::Task::Open;
            }
        }
        return;
    }
    const bool is_block = one_of(tag, block_tags);
    if (is_block) {
        end_block();
        // Some tags end the one before.
        const auto ends = [&](std::string_view ended, std::string_view barriers) {
            for (std::size_t i = elements_.size() - 1; i > 0; --i) {
                if (one_of(elements_[i].tag, ended)) {
                    pop_to(i);
                    return;
                }
                if (one_of(elements_[i].tag, barriers)) {
                    return;
                }
            }
        };
        if (tag == "li") {
            ends(" li ", " ul ol table ");
        } else if (tag == "td" || tag == "th") {
            ends(" td th ", " table ");
        } else if (tag == "tr") {
            ends(" td th ", " table "); // which can be without a row
            ends(" tr ", " table ");
        } else if (tag == "dt" || tag == "dd") {
            ends(" dt dd ", " dl table ");
        } else {
            ends(" p ", " td th table li blockquote ");
        }
    }
    if (tag == "hr") {
        if (!top().hidden) {
            PageBlock& rule = block();
            rule.kind = PageBlock::Kind::Rule;
            sink().push_back(std::move(rule));
            block_.reset();
        }
        return;
    }
    if (one_of(tag, void_tags) || elements_.size() >= deepest) {
        return;
    }

    Element element = top();
    element.tag = tag;
    element.number = -1;
    PageStyle& style = element.style;
    if (one_of(tag, hidden_tags)) {
        element.hidden = true;
    } else if (tag == "b" || tag == "strong" || tag == "dt" || tag == "summary") {
        style.bold = true;
    } else if (tag == "i" || tag == "em" || tag == "cite" || tag == "dfn" || tag == "var") {
        style.italic = true;
    } else if (tag == "s" || tag == "del" || tag == "strike") {
        style.strike = true;
    } else if (tag == "u" || tag == "ins") {
        style.underline = true;
    } else if (tag == "code" || tag == "samp" || tag == "tt") {
        if (element.pre) {
            const std::string_view names = find(attributes, "class");
            const std::size_t at = names.find("language-");
            if (at != std::string_view::npos && !block_) {
                const std::string_view name = names.substr(at + 9);
                for (Element& each : elements_ | std::views::reverse) {
                    if (each.tag == "pre") {
                        each.language = name.substr(0, name.find(' '));
                        break;
                    }
                }
            }
        } else {
            style.code = true;
        }
    } else if (tag == "kbd") {
        style.key = true;
    } else if (tag == "mark") {
        style.mark = true;
    } else if (tag == "sup") {
        style.script = PageStyle::Script::Above;
    } else if (tag == "sub") {
        style.script = PageStyle::Script::Below;
    } else if (tag == "small") {
        style.scale *= 0.85F;
    } else if (tag == "big") {
        style.scale = std::min(style.scale * 1.2F, 4.F);
    } else if (tag == "font" && styled_) {
        static constexpr std::array sizes{0.63F, 0.82F, 1.F, 1.13F, 1.5F, 2.F, 3.F};
        const float size = number(find(attributes, "size")).value_or(0);
        if (size >= 1 && size <= 7) {
            style.scale = sizes.at(static_cast<std::size_t>(size) - 1);
        }
    } else if (tag == "a") {
        const std::string_view target = trimmed(find(attributes, "href"));
        if (!target.empty()) {
            page_.links.push_back(
                {.target = std::string(target), .title = std::string(find(attributes, "title"))});
            style.link = static_cast<std::int32_t>(page_.links.size()) - 1;
        }
    } else if (tag == "center") {
        element.align = PageAlign::Center;
    } else if (tag == "pre") {
        element.pre = true;
        element.language = find(attributes, "lang");
    } else if (tag == "blockquote") {
        element.container = new_container({.kind = PageContainer::Kind::Quote});
    } else if (tag == "dd") {
        element.container = new_container({.kind = PageContainer::Kind::Indent});
    } else if (tag == "ol") {
        element.number =
            static_cast<int>(std::clamp(number(find(attributes, "start")).value_or(1), 0.F, 1e9F));
        ++element.depth;
    } else if (tag == "ul") {
        ++element.depth;
    } else if (tag == "li") {
        std::string marker(bullet(std::max<std::size_t>(element.depth, 1) - 1));
        for (Element& list : elements_ | std::views::reverse) {
            if (list.tag == "ol" || list.tag == "ul") {
                if (list.number >= 0) {
                    marker = std::to_string(list.number++) + ".";
                }
                break;
            }
        }
        element.container = new_container({.kind = PageContainer::Kind::Item,
                                           .marker = std::move(marker),
                                           .depth = element.depth});
    } else if (tag == "table") {
        if (!element.hidden) {
            tables_.push_back(
                {.plain = styled_ && number(find(attributes, "border")).value_or(0) <= 0,
                 .data = has(attributes, "data"),
                 .line = line_,
                 .element = elements_.size()});
            element.align = PageAlign::Left;
        }
    } else if (tag == "tr") {
        if (!tables_.empty()) {
            tables_.back().rows.emplace_back();
            tables_.back().in_cell = false;
        }
    } else if (tag == "td" || tag == "th") {
        style.bold = style.bold || tag == "th";
        if (!tables_.empty()) {
            Table& table = tables_.back();
            if (table.rows.empty()) {
                table.rows.emplace_back();
            }
            const auto span = static_cast<std::uint16_t>(
                std::clamp(number(find(attributes, "colspan")).value_or(1), 1.F, 100.F));
            const std::int32_t color =
                styled_ ? color_of(find(attributes, "bgcolor")) : std::int32_t{-1};
            table.rows.back().push_back(
                {.cell = {.text = {},
                          .align = align_of(find(attributes, "align"))
                                       .value_or(tag == "th" && !table.data ? PageAlign::Center
                                                                            : PageAlign::Left),
                          .header = tag == "th",
                          .span = span,
                          .background = color == 0xFFFFFF ? -1 : color},
                 .blocks = {}});
            table.in_cell = true;
            table.plain = table.plain && tag == "td";
            element.align = table.rows.back().back().cell.align;
        }
    }
    read_styles(element, attributes);
    if (has(attributes, "hidden")) {
        element.hidden = true;
    }
    if (is_block) {
        style.background = tag == "td" || tag == "th" ? -1 : style.background;
    }
    elements_.push_back(std::move(element));
}

void PageBuilder::close(std::string_view tag) {
    // The end of a cell or a table closes all that is open in it, but nothing inside of a cell
    // closes the cell.
    const bool strong = one_of(tag, " table tr td th tbody thead tfoot ");
    for (std::size_t i = elements_.size() - 1; i > 0; --i) {
        if (elements_[i].tag == tag) {
            pop_to(i);
            return;
        }
        if (elements_[i].tag == "table" ||
            (!strong && (elements_[i].tag == "td" || elements_[i].tag == "th"))) {
            return;
        }
    }
}

void PageBuilder::pop_to(std::size_t size) {
    while (elements_.size() > size) {
        pop();
    }
}

void PageBuilder::pop() {
    const std::string tag = top().tag;
    const std::int32_t container = top().container;
    if (one_of(tag, block_tags)) {
        end_block();
    }
    if (tag == "li" && !top().hidden &&
        (sink().empty() || sink().back().container < container)) { // an empty item
        PageBlock& empty = block();
        sink().push_back(std::move(empty));
        block_.reset();
    }
    if ((tag == "td" || tag == "th") && !tables_.empty()) {
        tables_.back().in_cell = false;
    }
    const bool table =
        tag == "table" && !tables_.empty() && tables_.back().element == elements_.size() - 1;
    elements_.pop_back();
    if (table) {
        end_table();
    }
}

void PageBuilder::end_table() {
    Table table = std::move(tables_.back());
    tables_.pop_back();
    std::erase_if(table.rows, [](const auto& row) { return row.empty(); });
    std::size_t columns = 0;
    bool simple = true;
    for (const auto& row : table.rows) {
        std::size_t count = 0;
        for (const Cell& cell : row) {
            count += cell.cell.span;
            simple = simple && std::ranges::all_of(cell.blocks, [](const PageBlock& block) {
                         return block.kind == PageBlock::Kind::Paragraph;
                     });
        }
        columns = std::max(columns, count);
    }
    if (table.rows.empty()) {
        return;
    }
    if (!table.data && (!simple || columns < 2)) { // only for the layout
        for (auto& row : table.rows) {
            for (Cell& cell : row) {
                std::ranges::move(cell.blocks, std::back_inserter(sink()));
            }
        }
        return;
    }
    PageBlock block;
    block.kind = PageBlock::Kind::Table;
    block.line = table.line;
    block.card = card_;
    block.lines = !table.plain;
    block.align = top().align;
    block.container = top().container;
    for (auto& row : table.rows) {
        std::vector<PageCell>& cells = block.rows.emplace_back();
        for (Cell& each : row) {
            PageCell cell = std::move(each.cell);
            for (PageBlock& part : each.blocks) {
                if (cell.text.empty()) {
                    cell.text = std::move(part.text);
                    cell.align = part.align;
                    continue;
                }
                cell.text.add("\n", {});
                for (const PageText::Run& run : part.text.runs) {
                    cell.text.add(
                        std::string_view(part.text.text).substr(run.begin, run.end - run.begin),
                        run.style);
                }
            }
            cells.push_back(std::move(cell));
        }
    }
    sink().push_back(std::move(block));
}

void PageBuilder::text(std::string_view text) {
    if (top().hidden) {
        return;
    }
    if (top().pre) {
        verbatim(text);
        return;
    }
    // Text between the cells of a table
    if (!tables_.empty() && !tables_.back().in_cell && trimmed(text).empty()) {
        return;
    }
    std::size_t at = 0;
    while (at < text.size()) {
        if (is_space(text[at])) {
            if (block_ && !block_->text.empty() && !is_space(block_->text.text.back())) {
                block_->text.add(" ", top().style);
            }
            ++at;
            continue;
        }
        std::size_t end = at;
        while (end < text.size() && !is_space(text[end])) {
            ++end;
        }
        block().text.add(text.substr(at, end - at), top().style);
        at = end;
    }
}

void PageBuilder::verbatim(std::string_view text) {
    if (top().hidden || text.empty()) {
        return;
    }
    if (top().pre && !block_ && text.starts_with('\n')) {
        text.remove_prefix(1);
    }
    PageBlock& now = block();
    while (!text.empty()) { // without \r
        const std::size_t end = std::min(text.find('\r'), text.size());
        now.text.add(text.substr(0, end), top().style);
        text.remove_prefix(std::min(end + 1, text.size()));
    }
}

void PageBuilder::image(PageImage image) {
    // Images of one pixel only tell a server that somebody reads the mail.
    const bool counts = image.width > 0 && image.width <= 2 && image.height <= 2;
    if (top().hidden || image.source.empty() || counts) {
        return;
    }
    page_.images.push_back(std::move(image));
    PageStyle style = top().style;
    style.image = static_cast<std::int32_t>(page_.images.size()) - 1;
    block().text.add(image_character, style);
}

void PageBuilder::find_alert() {
    using Alert = PageContainer::Alert;
    static constexpr std::array<std::pair<std::string_view, Alert>, 5> kinds{
        {{"[!note]", Alert::Note},
         {"[!tip]", Alert::Tip},
         {"[!important]", Alert::Important},
         {"[!warning]", Alert::Warning},
         {"[!caution]", Alert::Caution}}};
    if (!block_) {
        return;
    }
    PageBlock& block = *block_;
    if (block.container < 0 || block.kind != PageBlock::Kind::Paragraph ||
        (!sink().empty() && sink().back().container == block.container)) {
        return;
    }
    PageContainer& quote = page_.containers[static_cast<std::size_t>(block.container)];
    const std::string text = lower(trimmed(block.text.text));
    const auto* const found =
        std::ranges::find(kinds, text, &std::pair<std::string_view, Alert>::first);
    if (quote.kind == PageContainer::Kind::Quote && found != kinds.end()) {
        quote.kind = PageContainer::Kind::Alert;
        quote.alert = found->second;
        block_.reset();
    }
}

Page PageBuilder::finish() {
    pop_to(1);
    end_block();
    std::map<std::string, int> anchors;
    for (PageBlock& block : page_.blocks) {
        if (block.kind == PageBlock::Kind::Heading) {
            block.anchor = anchor_of(block.text.text);
            if (const int before = anchors[block.anchor]++; before > 0) {
                block.anchor += "-" + std::to_string(before);
            }
        }
    }
    return std::move(page_);
}

// ---------------------------------------------------------------- code

void color_code(Page& page, const std::stop_token& stop) {
    for (PageBlock& block : page.blocks) {
        if (stop.stop_requested()) {
            return;
        }
        if (block.kind != PageBlock::Kind::Code || block.language.empty() || block.text.empty() ||
            block.text.text.size() > largest_code || block.text.runs.size() != 1) {
            continue;
        }
        const Language* language = language_named(block.language);
        const auto grammar = language != nullptr ? Grammar::of(*language) : nullptr;
        if (grammar == nullptr) {
            continue;
        }
        const auto tree = SyntaxTree::parse(grammar, Text(block.text.text), stop);
        if (!tree) {
            continue;
        }
        PageText colored;
        const std::string_view text = block.text.text;
        const PageStyle plain = block.text.runs.front().style;
        std::size_t at = 0;
        for (const SyntaxSpan& span : tree->spans(0, text.size())) {
            colored.add(text.substr(at, span.begin - at), plain);
            PageStyle style = plain;
            style.syntax = span.kind;
            colored.add(text.substr(span.begin, span.end - span.begin), style);
            at = span.end;
        }
        colored.add(text.substr(at), plain);
        block.text = std::move(colored);
    }
}

} // namespace ord
