// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "markdown.h"

#include "html.h"

#include <md4c.h>

#include <algorithm>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ord {
namespace {

std::string_view trimmed(std::string_view text) {
    const std::size_t begin = text.find_first_not_of(" \t\r");
    if (begin == std::string_view::npos) {
        return {};
    }
    return text.substr(begin, text.find_last_not_of(" \t\r") + 1 - begin);
}

std::string_view without_quotes(std::string_view text) {
    return text.size() > 1 && (text.front() == '"' || text.front() == '\'') &&
                   text.back() == text.front()
               ? text.substr(1, text.size() - 2)
               : text;
}

struct FrontMatter {
    std::vector<std::pair<std::string, std::string>> values;
    std::size_t end = 0; // the first byte after it
};

// Only the names at the first level. What is in them shows as the file has it.
std::optional<FrontMatter> read_front_matter(std::string_view text) {
    const bool toml = text.starts_with("+++");
    if (!toml && !text.starts_with("---")) {
        return {};
    }
    const std::string_view fence = text.substr(0, 3);
    FrontMatter result;
    std::size_t at = 0;
    bool first = true;
    std::string section;
    while (at < text.size()) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        const std::string_view line = text.substr(at, end - at);
        at = std::min(end + 1, text.size());
        const std::string_view words = trimmed(line);
        if (first) {
            if (words != fence) {
                return {};
            }
            first = false;
            continue;
        }
        if (line.starts_with(fence) && words == fence) {
            result.end = at;
            return result.values.empty() ? std::nullopt : std::optional(std::move(result));
        }
        if (words.empty() || words.starts_with('#')) {
            continue;
        }
        if (toml && words.starts_with('[') && words.ends_with(']')) {
            section = std::string(words.substr(1, words.size() - 2)) + ".";
            continue;
        }
        const std::size_t sign = words.find(toml ? '=' : ':');
        const bool inside = line.front() == ' ' || line.front() == '\t' || line.starts_with("- ");
        if (sign == std::string_view::npos || (inside && !toml)) {
            if (result.values.empty()) {
                return {};
            }
            std::string& value = result.values.back().second;
            const std::string_view more =
                without_quotes(words.starts_with("- ") ? trimmed(words.substr(2)) : words);
            const bool begins = value.empty() || value == "|" || value == ">";
            if (begins) {
                value.clear();
            } else {
                value += words.starts_with("- ") ? ", " : " ";
            }
            value += more;
            continue;
        }
        result.values.emplace_back(section +
                                       std::string(without_quotes(trimmed(words.substr(0, sign)))),
                                   std::string(without_quotes(trimmed(words.substr(sign + 1)))));
    }
    return {};
}

class Reader {
public:
    Reader(std::string_view text, std::size_t begin, const std::stop_token& stop)
        : text_(text.substr(begin)), stop_(stop) {
        line_starts_.push_back(0);
        for (std::size_t at = text_.find('\n'); at != std::string_view::npos;
             at = text_.find('\n', at + 1)) {
            line_starts_.push_back(at + 1);
        }
        first_line_ = static_cast<std::size_t>(std::ranges::count(text.substr(0, begin), '\n'));
    }

    Page read(const std::vector<std::pair<std::string, std::string>>& values) {
        if (!values.empty()) {
            page_.open("table", {{"data", ""}});
            for (const auto& [name, value] : values) {
                page_.open("tr");
                page_.open("th");
                page_.text(name);
                page_.close("th");
                page_.open("td");
                page_.text(value);
                page_.close("td");
                page_.close("tr");
            }
            page_.close("table");
        }
        MD_PARSER parser{};
        parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS |
                       MD_FLAG_PERMISSIVEAUTOLINKS;
        parser.enter_block = [](MD_BLOCKTYPE type, void* detail, void* self) {
            return static_cast<Reader*>(self)->enter(type, detail);
        };
        parser.leave_block = [](MD_BLOCKTYPE type, void* /*detail*/, void* self) {
            return static_cast<Reader*>(self)->leave(type);
        };
        parser.enter_span = [](MD_SPANTYPE type, void* detail, void* self) {
            return static_cast<Reader*>(self)->enter_span(type, detail);
        };
        parser.leave_span = [](MD_SPANTYPE type, void* /*detail*/, void* self) {
            return static_cast<Reader*>(self)->leave_span(type);
        };
        parser.text = [](MD_TEXTTYPE type, const MD_CHAR* text, MD_SIZE size, void* self) {
            return static_cast<Reader*>(self)->add(type, {text, size});
        };
        md_parse(text_.data(), static_cast<MD_SIZE>(text_.size()), &parser, this);
        flush();
        return page_.finish();
    }

private:
    static std::string value(const MD_ATTRIBUTE& attribute) {
        // The parts are text or entities.
        std::string all;
        for (int i = 0; attribute.text != nullptr && attribute.substr_offsets[i] < attribute.size;
             ++i) {
            const std::string_view part(attribute.text + attribute.substr_offsets[i],
                                        attribute.substr_offsets[i + 1] -
                                            attribute.substr_offsets[i]);
            all += attribute.substr_types[i] == MD_TEXT_ENTITY ? without_entities(part)
                                                               : std::string(part);
        }
        return all;
    }

    // Raw HTML comes in pieces.
    void flush() {
        if (!html_.empty()) {
            read_html(std::exchange(html_, {}), page_);
        }
    }

    // The parser gives no places, but its texts are usually parts of the source.
    void find_line(std::string_view text) {
        const auto* const begin = text_.data();
        if (std::less_equal<>()(begin, text.data()) &&
            std::less<>()(text.data(), begin + text_.size())) {
            const auto offset = static_cast<std::size_t>(text.data() - begin);
            const auto after = std::ranges::upper_bound(line_starts_, offset);
            line_ = static_cast<std::size_t>(after - line_starts_.begin()) - 1;
            page_.set_line(first_line_ + line_);
        }
    }

    int enter(MD_BLOCKTYPE type, void* detail) {
        flush();
        if (stop_.stop_requested()) {
            return 1;
        }
        switch (type) {
        case MD_BLOCK_QUOTE:
            page_.open("blockquote");
            break;
        case MD_BLOCK_UL:
            page_.open("ul");
            break;
        case MD_BLOCK_OL:
            page_.open(
                "ol",
                {{"start", std::to_string(static_cast<const MD_BLOCK_OL_DETAIL*>(detail)->start)}});
            break;
        case MD_BLOCK_LI: {
            const auto* item = static_cast<const MD_BLOCK_LI_DETAIL*>(detail);
            page_.open("li");
            if (item->is_task != 0) {
                PageBuilder::Attributes box{{"type", "checkbox"}};
                if (item->task_mark != ' ') {
                    box.emplace_back("checked", "");
                }
                page_.open("input", box);
            }
            break;
        }
        case MD_BLOCK_HR:
            page_.set_line(first_line_ + line_ + 1);
            page_.open("hr");
            break;
        case MD_BLOCK_H:
            page_.open("h" + std::to_string(static_cast<const MD_BLOCK_H_DETAIL*>(detail)->level));
            break;
        case MD_BLOCK_CODE:
            page_.open("pre",
                       {{"lang", value(static_cast<const MD_BLOCK_CODE_DETAIL*>(detail)->lang)}});
            break;
        case MD_BLOCK_P:
            page_.open("p");
            break;
        case MD_BLOCK_TABLE:
            page_.open("table", {{"data", ""}});
            break;
        case MD_BLOCK_TR:
            page_.open("tr");
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD: {
            const MD_ALIGN align = static_cast<const MD_BLOCK_TD_DETAIL*>(detail)->align;
            page_.open(type == MD_BLOCK_TH ? "th" : "td",
                       {{"align", align == MD_ALIGN_CENTER  ? "center"
                                  : align == MD_ALIGN_RIGHT ? "right"
                                                            : "left"}});
            break;
        }
        default:
            break;
        }
        return 0;
    }

    int leave(MD_BLOCKTYPE type) {
        flush();
        switch (type) {
        case MD_BLOCK_QUOTE:
            page_.close("blockquote");
            break;
        case MD_BLOCK_UL:
            page_.close("ul");
            break;
        case MD_BLOCK_OL:
            page_.close("ol");
            break;
        case MD_BLOCK_LI:
            page_.close("li");
            break;
        case MD_BLOCK_H:
            for (const char* tag : {"h1", "h2", "h3", "h4", "h5", "h6"}) {
                page_.close(tag);
            }
            break;
        case MD_BLOCK_CODE:
            page_.close("pre");
            break;
        case MD_BLOCK_P:
            page_.find_alert();
            page_.close("p");
            break;
        case MD_BLOCK_TABLE:
            page_.close("table");
            break;
        case MD_BLOCK_TR:
            page_.close("tr");
            break;
        case MD_BLOCK_TH:
            page_.close("th");
            break;
        case MD_BLOCK_TD:
            page_.close("td");
            break;
        default:
            break;
        }
        return 0;
    }

    int enter_span(MD_SPANTYPE type, void* detail) {
        flush();
        if (type == MD_SPAN_IMG) {
            if (images_++ == 0) {
                image_ = {.source = value(static_cast<const MD_SPAN_IMG_DETAIL*>(detail)->src)};
            }
            return 0;
        }
        if (images_ > 0) {
            return 0;
        }
        switch (type) {
        case MD_SPAN_EM:
            page_.open("em");
            break;
        case MD_SPAN_STRONG:
            page_.open("strong");
            break;
        case MD_SPAN_DEL:
            page_.open("del");
            break;
        case MD_SPAN_CODE:
            page_.open("code");
            break;
        case MD_SPAN_A: {
            const auto* link = static_cast<const MD_SPAN_A_DETAIL*>(detail);
            page_.open("a", {{"href", value(link->href)}, {"title", value(link->title)}});
            break;
        }
        default:
            break;
        }
        return 0;
    }

    int leave_span(MD_SPANTYPE type) {
        flush();
        if (type == MD_SPAN_IMG) {
            if (--images_ == 0) {
                page_.image(std::move(image_));
            }
            return 0;
        }
        if (images_ > 0) {
            return 0;
        }
        switch (type) {
        case MD_SPAN_EM:
            page_.close("em");
            break;
        case MD_SPAN_STRONG:
            page_.close("strong");
            break;
        case MD_SPAN_DEL:
            page_.close("del");
            break;
        case MD_SPAN_CODE:
            page_.close("code");
            break;
        case MD_SPAN_A:
            page_.close("a");
            break;
        default:
            break;
        }
        return 0;
    }

    int add(MD_TEXTTYPE type, std::string_view text) {
        if (type != MD_TEXT_HTML) {
            flush();
        }
        if (images_ > 0) {
            image_.alt += type == MD_TEXT_ENTITY                         ? without_entities(text)
                          : type == MD_TEXT_SOFTBR || type == MD_TEXT_BR ? " "
                                                                         : std::string(text);
            return 0;
        }
        if (html_.empty()) {
            find_line(text);
        }
        switch (type) {
        case MD_TEXT_NULLCHAR:
            page_.text("\uFFFD");
            break;
        case MD_TEXT_BR:
            page_.find_alert();
            page_.open("br");
            break;
        case MD_TEXT_SOFTBR:
            page_.find_alert();
            page_.text(" ");
            break;
        case MD_TEXT_ENTITY:
            page_.verbatim(without_entities(text));
            break;
        case MD_TEXT_CODE:
            page_.verbatim(text);
            break;
        case MD_TEXT_HTML:
            html_ += text;
            break;
        default:
            page_.text(text);
        }
        return 0;
    }

    std::string_view text_;
    std::stop_token stop_;
    std::vector<std::size_t> line_starts_;
    std::size_t first_line_ = 0;
    std::size_t line_ = 0;
    PageBuilder page_;
    std::string html_;
    int images_ = 0; // depth
    PageImage image_;
};

} // namespace

Page read_markdown(std::string_view text, const std::stop_token& stop) {
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.remove_prefix(3);
    }
    text = text.substr(0, std::numeric_limits<MD_SIZE>::max() / 2);
    const FrontMatter front = read_front_matter(text).value_or(FrontMatter{});
    Page page = Reader(text, front.end, stop).read(front.values);
    color_code(page, stop);
    return page;
}

} // namespace ord
