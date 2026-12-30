// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/pdf_annotations.h"

#include "core/charset.h"
#include "core/utf8.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <limits>
#include <ranges>

namespace ord {
namespace {

using Kind = PdfAnnotation::Kind;

constexpr std::size_t most_on_a_page = 20'000;
constexpr std::size_t most_points = 100'000;

// Bits of /F
bool has(std::int64_t flags, std::uint64_t bits) {
    return (static_cast<std::uint64_t>(flags) & bits) != 0;
}
constexpr std::uint64_t hidden_flag = 2;
constexpr std::uint64_t print = 4;
constexpr std::uint64_t read_only = 64;
constexpr std::uint64_t locked = 128;
constexpr std::uint64_t locked_contents = 512;

constexpr std::array<PdfRgb, 5> fills{{{0xFF, 0xE0, 0x66},
                                       {0xB9, 0xEC, 0xA8},
                                       {0xAE, 0xDB, 0xFF},
                                       {0xFF, 0xC4, 0xDD},
                                       {0xDD, 0xCB, 0xFF}}};
constexpr std::array<PdfRgb, 5> inks{{{0xB9, 0x77, 0x00},
                                      {0x2F, 0x8A, 0x43},
                                      {0x1F, 0x6F, 0xC4},
                                      {0xD0, 0x33, 0x7A},
                                      {0x7B, 0x4F, 0xD0}}};
constexpr std::array<PdfRgb, 5> texts{{{0x8F, 0x57, 0x00},
                                       {0x23, 0x71, 0x3A},
                                       {0x1A, 0x5F, 0xAA},
                                       {0xB0, 0x25, 0x65},
                                       {0x6A, 0x3F, 0xC0}}};

double part(std::uint8_t value) {
    return std::round(value / 255.0 * 10'000) / 10'000;
}

PdfValue::Array values(const PdfRgb& color) {
    return {part(color[0]), part(color[1]), part(color[2])};
}

std::string operands(const PdfRgb& color) {
    return std::format("{} {} {}", part(color[0]), part(color[1]), part(color[2]));
}

// Numbers in a file, without more digits than anybody can see
double tidy(double value) {
    return std::round(value * 1000) / 1000;
}

std::string number(double value) {
    std::string text;
    PdfValue(tidy(value)).write(text);
    return text;
}

// ---------------------------------------------------------------- places

// From the page as it shows to the one in the file, and back
PdfPoint to_file(const PdfFile::Page& page, PdfPoint at) {
    const auto left = static_cast<float>(page.left);
    const auto bottom = static_cast<float>(page.bottom);
    const auto right = static_cast<float>(page.right);
    const auto top = static_cast<float>(page.top);
    switch (page.turned) {
    case 90:
        return {.x = left + at.y, .y = bottom + at.x};
    case 180:
        return {.x = right - at.x, .y = bottom + at.y};
    case 270:
        return {.x = right - at.y, .y = top - at.x};
    default:
        return {.x = left + at.x, .y = top - at.y};
    }
}

PdfPoint to_shown(const PdfFile::Page& page, PdfPoint at) {
    const auto left = static_cast<float>(page.left);
    const auto bottom = static_cast<float>(page.bottom);
    const auto right = static_cast<float>(page.right);
    const auto top = static_cast<float>(page.top);
    switch (page.turned) {
    case 90:
        return {.x = at.y - bottom, .y = at.x - left};
    case 180:
        return {.x = right - at.x, .y = at.y - bottom};
    case 270:
        return {.x = top - at.y, .y = right - at.x};
    default:
        return {.x = at.x - left, .y = top - at.y};
    }
}

// How the look of an annotation, with y downwards, stands on the page
PdfValue::Array upright(const PdfFile::Page& page) {
    switch (page.turned) {
    case 90:
        return {0, 1, 1, 0, 0, 0};
    case 180:
        return {-1, 0, 0, 1, 0, 0};
    case 270:
        return {0, -1, -1, 0, 0, 0};
    default:
        return {1, 0, 0, -1, 0, 0};
    }
}

PdfPoint size_of(const PdfFile::Page& page) {
    const auto wide = static_cast<float>(page.right - page.left);
    const auto high = static_cast<float>(page.top - page.bottom);
    return page.turned % 180 == 0 ? PdfPoint{.x = wide, .y = high} : PdfPoint{.x = high, .y = wide};
}

Pdf::Rect around(PdfPoint a, PdfPoint b) {
    return {.left = std::min(a.x, b.x),
            .top = std::min(a.y, b.y),
            .right = std::max(a.x, b.x),
            .bottom = std::max(a.y, b.y)};
}

Pdf::Rect around(const std::vector<Pdf::Rect>& all) {
    Pdf::Rect result = all.empty() ? Pdf::Rect() : all.front();
    for (const Pdf::Rect& each : all) {
        result = {.left = std::min(result.left, each.left),
                  .top = std::min(result.top, each.top),
                  .right = std::max(result.right, each.right),
                  .bottom = std::max(result.bottom, each.bottom)};
    }
    return result;
}

std::optional<std::vector<PdfPoint>> points_of(const PdfFile& file, const PdfValue& value) {
    const PdfValue::Array* const list = file.at(value).array();
    if (list == nullptr || list->size() < 2 || list->size() / 2 > most_points) {
        return std::nullopt;
    }
    std::vector<PdfPoint> points;
    points.reserve(list->size() / 2);
    for (std::size_t i = 0; i + 1 < list->size(); i += 2) {
        const auto x = file.at((*list)[i]).number();
        const auto y = file.at((*list)[i + 1]).number();
        if (!x || !y || std::abs(*x) > 1e6 || std::abs(*y) > 1e6) {
            return std::nullopt;
        }
        points.push_back({.x = static_cast<float>(*x), .y = static_cast<float>(*y)});
    }
    return points;
}

// ---------------------------------------------------------------- strings

std::string to_string_value(const std::string& text) {
    if (std::ranges::all_of(text, [](char c) { return (c >= ' ' && c <= '~') || c == '\n'; })) {
        std::string value = text;
        std::ranges::replace(value, '\n', '\r');
        return value;
    }
    std::string value = "\xFE\xFF";
    for (const char16_t unit : utf8::to_utf16(text)) {
        const auto code = static_cast<unsigned>(unit == u'\n' ? u'\r' : unit);
        value += static_cast<char>(code >> 8U);
        value += static_cast<char>(code & 0xFFU);
    }
    return value;
}

std::string from_string_value(const std::string& value) {
    std::u32string all;
    const auto byte = [&value](std::size_t at) {
        return static_cast<char32_t>(static_cast<unsigned char>(value[at]));
    };
    if (value.starts_with("\xFE\xFF") || value.starts_with("\xFF\xFE")) {
        const bool big = value.starts_with('\xFE');
        for (std::size_t i = 2; i + 1 < value.size(); i += 2) {
            const auto unit = [&](std::size_t at) {
                return big ? (byte(at) << 8U) | byte(at + 1) : (byte(at + 1) << 8U) | byte(at);
            };
            char32_t code = unit(i);
            if (code >= 0xD800 && code < 0xDC00 && i + 3 < value.size() && unit(i + 2) >= 0xDC00 &&
                unit(i + 2) < 0xE000) {
                code = 0x10000 + ((code - 0xD800) << 10U) + (unit(i + 2) - 0xDC00);
                i += 2;
            }
            all += code >= 0xD800 && code < 0xE000 ? U'\uFFFD' : code;
        }
    } else if (value.starts_with("\xEF\xBB\xBF") && is_utf8(value)) {
        std::string text = value.substr(3);
        std::erase(text, '\r');
        std::erase(text, '\0');
        return text;
    } else {
        // Where PDFDocEncoding is not Latin-1
        constexpr std::array<char32_t, 33> special{
            0x2022, 0x2020, 0x2021, 0x2026, 0x2014, 0x2013, 0x0192, 0x2044, 0x2039, 0x203A, 0x2212,
            0x2030, 0x201E, 0x201C, 0x201D, 0x2018, 0x2019, 0x201A, 0x2122, 0xFB01, 0xFB02, 0x0141,
            0x0152, 0x0160, 0x0178, 0x017D, 0x0131, 0x0142, 0x0153, 0x0161, 0x017E, 0xFFFD, 0x20AC};
        for (std::size_t i = 0; i < value.size(); ++i) {
            const char32_t code = byte(i);
            all += code >= 0x80 && code <= 0xA0 ? special.at(code - 0x80) : code;
        }
    }
    std::string text;
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (all[i] == '\r') {
            text += '\n';
            i += i + 1 < all.size() && all[i + 1] == '\n' ? 1U : 0U;
        } else if (all[i] >= ' ' || all[i] == '\n' || all[i] == '\t') {
            utf8::append(text, all[i]);
        }
    }
    return text;
}

std::string now() {
    return std::format("D:{:%Y%m%d%H%M%S}Z",
                       std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
}

// ---------------------------------------------------------------- looks

struct Operator {
    std::string name;
    std::vector<PdfValue> operands;
};

// Nothing if it has more than operators with their operands, for example a picture
std::optional<std::vector<Operator>> read_content(std::string_view text) {
    std::vector<Operator> all;
    std::vector<PdfValue> waiting;
    std::size_t at = 0;
    while (true) {
        while (at < text.size() && std::string_view(" \n\r\t\f\0", 6).contains(text[at])) {
            ++at;
        }
        if (at >= text.size()) {
            return waiting.empty() ? std::optional(std::move(all)) : std::nullopt;
        }
        const char c = text[at];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '\'' || c == '"') {
            std::size_t end = at;
            while (end < text.size() &&
                   !std::string_view(" \n\r\t\f\0/[(<%", 11).contains(text[end])) {
                ++end;
            }
            std::string name(text.substr(at, end - at));
            if (name == "BI" || name.size() > 5) {
                return std::nullopt;
            }
            at = end;
            all.push_back({.name = std::move(name), .operands = std::move(waiting)});
            waiting.clear();
            continue;
        }
        auto value = read_pdf_value(text, at);
        if (!value || waiting.size() > 100) {
            return std::nullopt;
        }
        waiting.push_back(std::move(*value));
    }
}

std::string write_content(const std::vector<Operator>& all) {
    std::string text;
    for (const Operator& each : all) {
        for (const PdfValue& operand : each.operands) {
            operand.write(text);
            text += ' ';
        }
        text += each.name + '\n';
    }
    return text;
}

bool is_color(std::string_view name) {
    return name == "RG" || name == "rg" || name == "G" || name == "g" || name == "K" || name == "k";
}

// A drawing in one color. `width` is the one of its lines, or nothing if there is more than one,
// as in a drawing with pressure.
struct SimpleLook {
    bool one_color = false;
    std::optional<double> width;
};

SimpleLook examine(const std::vector<Operator>& all) {
    constexpr std::array<std::string_view, 28> known{
        "q", "Q", "w", "J",  "j", "M", "d", "i", "ri", "gs", "cm", "m", "l", "c",
        "v", "y", "h", "re", "S", "s", "f", "F", "f*", "B",  "B*", "b", "n", "b*"};
    SimpleLook look{.one_color = true, .width = {}};
    std::optional<std::string> color;
    bool areas = false;
    bool strokes = false;
    bool widths = true;
    for (const Operator& each : all) {
        if (is_color(each.name)) {
            std::string value;
            for (const PdfValue& operand : each.operands) {
                operand.write(value);
                value += ' ';
            }
            look.one_color = look.one_color && (!color || *color == value);
            color = value;
        } else if (each.name == "w") {
            const auto width = each.operands.empty() ? std::nullopt : each.operands[0].number();
            widths = widths && width && (!look.width || *look.width == *width);
            look.width = width;
        } else if (!std::ranges::contains(known, each.name)) {
            return {};
        }
        areas = areas || std::string_view("fF").contains(each.name[0]) || each.name[0] == 'B' ||
                each.name[0] == 'b';
        strokes = strokes || each.name == "S" || each.name == "s";
    }
    if (!widths || areas || !strokes) {
        look.width.reset();
    }
    return look;
}

void recolor_content(std::vector<Operator>& all, const PdfRgb& color) {
    bool any = false;
    for (Operator& each : all) {
        if (is_color(each.name)) {
            each.name = each.name[0] >= 'a' ? "rg" : "RG";
            const PdfValue::Array list = values(color);
            each.operands = {list.begin(), list.end()};
            any = true;
        }
    }
    if (!any) {
        for (const char* name : {"RG", "rg"}) {
            const PdfValue::Array list = values(color);
            all.insert(all.begin(), {.name = name, .operands = {list.begin(), list.end()}});
        }
    }
}

// The icon of a note: a sheet with a folded corner and three lines
std::string note_look(float side, const PdfRgb& paper, const PdfRgb& line) {
    const float s = side / 24;
    const auto at = [s](double x, double y) { return number(x * s) + ' ' + number(y * s) + ' '; };
    std::string look =
        operands(paper) + " rg " + operands(line) + " RG " + number(1.2 * s) + " w 1 j 1 J\n";
    look += at(3, 2) + "m " + at(15, 2) + "l " + at(21, 8) + "l " + at(21, 22) + "l " + at(3, 22) +
            "l h B\n";
    look += at(15, 2) + "m " + at(15, 8) + "l " + at(21, 8) + "l S\n";
    for (const double y : {12.0, 15.5, 19.0}) {
        look += at(6.5, y) + "m " + at(y < 19 ? 17.5 : 13.5, y) + "l S\n";
    }
    return look;
}

std::string stroke_look(const std::vector<PdfPoint>& points, float width, const PdfRgb& color,
                        PdfPoint corner) {
    const auto at = [&corner](PdfPoint point) {
        return number(double{point.x} - corner.x) + ' ' + number(double{point.y} - corner.y) + ' ';
    };
    std::string look = operands(color) + " RG " + number(width) + " w 1 J 1 j\n";
    const auto curves = PdfPen::curves(points);
    look += at(points.front()) + "m\n";
    for (const PdfPen::Curve& each : curves) {
        // A curve with one bend, as one with two
        const auto third = [&](PdfPoint end) {
            return PdfPoint{.x = (end.x + (2 * each.bend.x)) / 3,
                            .y = (end.y + (2 * each.bend.y)) / 3};
        };
        look += each.bend == each.from
                    ? at(each.to) + "l\n"
                    : at(third(each.from)) + at(third(each.to)) + at(each.to) + "c\n";
    }
    return look + "S\n";
}

// If the formatted version of a text says no more than the text. Then Ord can change it.
bool is_plain(const std::string& rich) {
    constexpr std::array<std::string_view, 9> formats{"<b>",
                                                      "<i>",
                                                      "<u>",
                                                      "font-weight:bold",
                                                      "font-weight:7",
                                                      "font-style:italic",
                                                      "underline",
                                                      "line-through",
                                                      "<a "};
    std::string small;
    for (const char c : rich) {
        if (c != ' ' || (!small.empty() && small.back() == 'a')) {
            small += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        }
    }
    // More than one part with its own style
    std::size_t spans = 0;
    for (std::size_t at = small.find("<span"); at != std::string::npos;
         at = small.find("<span", at + 1)) {
        ++spans;
    }
    return spans <= 1 && std::ranges::none_of(formats, [&small](std::string_view each) {
               return small.contains(each);
           });
}

} // namespace

PdfRgb pdf_fill(PdfColor color) {
    return fills.at(static_cast<std::size_t>(color));
}
PdfRgb pdf_ink(PdfColor color) {
    return inks.at(static_cast<std::size_t>(color));
}
PdfRgb pdf_text(PdfColor color) {
    return texts.at(static_cast<std::size_t>(color));
}

std::optional<PdfColor> PdfAnnotation::color() const {
    if (!rgb) {
        return std::nullopt;
    }
    const auto& all = kind == Kind::Highlight || kind == Kind::Note ? fills
                      : kind == Kind::TextBox                       ? texts
                                                                    : inks;
    const auto near = [this](const PdfRgb& each) {
        return std::abs(each[0] - (*rgb)[0]) <= 1 && std::abs(each[1] - (*rgb)[1]) <= 1 &&
               std::abs(each[2] - (*rgb)[2]) <= 1;
    };
    const auto found = std::ranges::find_if(all, near);
    return found != all.end() ? std::optional(static_cast<PdfColor>(found - all.begin()))
                              : std::nullopt;
}

// ---------------------------------------------------------------- pen

bool PdfPen::add(PdfPoint point) {
    if (!points_.empty() &&
        std::hypot(point.x - points_.back().x, point.y - points_.back().y) < 0.35F) {
        return false;
    }
    if (points_.size() >= most_points) {
        return false;
    }
    points_.push_back(point);
    return true;
}

// The points pull the line, and it goes through the middle between each two.
std::vector<PdfPen::Curve> PdfPen::curves(const std::vector<PdfPoint>& points) {
    std::vector<Curve> result;
    if (points.empty()) {
        return result;
    }
    const auto middle = [](PdfPoint a, PdfPoint b) {
        return PdfPoint{.x = (a.x + b.x) / 2, .y = (a.y + b.y) / 2};
    };
    if (points.size() == 1) {
        return {{.from = points[0], .bend = points[0], .to = points[0]}};
    }
    PdfPoint from = points[0];
    for (std::size_t i = 1; i + 1 < points.size(); ++i) {
        const PdfPoint to = middle(points[i], points[i + 1]);
        result.push_back({.from = from, .bend = points[i], .to = to});
        from = to;
    }
    result.push_back({.from = from, .bend = from, .to = points.back()});
    return result;
}

// ---------------------------------------------------------------- reading

std::expected<PdfAnnotations, PdfLimit>
PdfAnnotations::open(std::shared_ptr<const std::string> bytes, bool only_to_read) {
    if (bytes->size() > most_bytes) {
        return std::unexpected(PdfLimit::TooLarge);
    }
    auto file = PdfFile::open(std::move(bytes));
    if (!file) {
        return std::unexpected(file.error() == PdfFile::Error::Encrypted ? PdfLimit::Encrypted
                                                                         : PdfLimit::Damaged);
    }
    const PdfValue& root = file->at(file->trailer()["Root"]);
    const PdfValue& form = file->at(root["AcroForm"]);
    const auto flags = file->at(form["SigFlags"]).integer().value_or(0);
    if (!only_to_read && (has(flags, 1) || !file->at(root["Perms"]).empty())) {
        // Only a field that has a signature counts.
        std::vector<PdfValue> fields{form["Fields"]};
        std::size_t seen = 0;
        while (!fields.empty() && ++seen < 100'000) {
            const PdfValue now = std::move(fields.back());
            fields.pop_back();
            const PdfValue& value = file->at(now);
            if (value.array() != nullptr) {
                fields.insert(fields.end(), value.array()->begin(), value.array()->end());
            } else if (value.dict() != nullptr) {
                if (file->at(value["FT"]).is("Sig") && !file->at(value["V"]).empty()) {
                    return std::unexpected(PdfLimit::Signed);
                }
                fields.push_back(value["Kids"]);
            }
        }
        if (!file->at(root["Perms"]).empty()) {
            return std::unexpected(PdfLimit::Signed);
        }
    }

    PdfAnnotations result(std::move(*file));
    result.next_ = result.file_.next_number();
    const auto& pages = result.file_.pages();
    result.lists_.resize(pages.size());
    for (std::size_t i = 0; i < pages.size(); ++i) {
        const PdfValue::Array* const list =
            result.file_.at(result.file_.load(pages[i].ref)["Annots"]).array();
        if (list == nullptr) {
            continue;
        }
        for (const PdfValue& each : *list) {
            if (result.lists_[i].size() >= most_on_a_page) {
                return std::unexpected(PdfLimit::Damaged);
            }
            if (each.ref() != nullptr) {
                result.lists_[i].push_back(each.ref()->number);
            } else {
                result.inner_[result.next_] = each;
                result.lists_[i].push_back(result.next_++);
            }
        }
    }
    result.first_lists_ = result.lists_;
    for (std::size_t i = 0; i < pages.size(); ++i) {
        if (!result.lists_[i].empty()) {
            result.read_page(static_cast<int>(i));
        }
    }
    return result;
}

std::optional<std::string> PdfAnnotations::unsigned_copy(std::shared_ptr<const std::string> bytes) {
    const auto file = PdfFile::open(std::move(bytes));
    if (!file) {
        return std::nullopt;
    }
    std::map<std::uint32_t, PdfFile::Object> objects;
    const PdfValue& root_ref = file->trailer()["Root"];
    if (root_ref.ref() == nullptr) {
        return std::nullopt;
    }
    PdfValue root = file->at(root_ref);
    root.set("Perms", {});
    PdfValue form = file->at(root["AcroForm"]);
    std::vector<PdfValue> fields{form["Fields"]};
    std::size_t seen = 0;
    while (!fields.empty() && ++seen < 100'000) {
        const PdfValue now = std::move(fields.back());
        fields.pop_back();
        const PdfValue& value = file->at(now);
        if (value.array() != nullptr) {
            fields.insert(fields.end(), value.array()->begin(), value.array()->end());
        } else if (value.dict() != nullptr) {
            if (file->at(value["FT"]).is("Sig") && now.ref() != nullptr) {
                PdfValue empty = value;
                empty.set("V", {});
                empty.set("Lock", {});
                objects[now.ref()->number] = {.value = std::move(empty), .stream = {}};
            }
            fields.push_back(value["Kids"]);
        }
    }
    if (form.dict() != nullptr) {
        form.set("SigFlags", {});
        root.set("AcroForm", std::move(form));
    }
    objects[root_ref.ref()->number] = {.value = std::move(root), .stream = {}};
    return file->bytes() + file->update(objects, {}).added;
}

const PdfValue& PdfAnnotations::value(std::uint32_t number) const {
    if (const auto changed = objects_.find(number); changed != objects_.end()) {
        return changed->second->value;
    }
    if (const auto inner = inner_.find(number); inner != inner_.end()) {
        return inner->second;
    }
    return file_.load({.number = number});
}

const PdfValue& PdfAnnotations::at(const PdfValue& value) const {
    if (value.ref() != nullptr && objects_.contains(value.ref()->number)) {
        return objects_.at(value.ref()->number)->value;
    }
    return file_.at(value);
}

// The number of its look, if that is one form
std::optional<std::uint32_t> PdfAnnotations::look_of(const PdfValue& annotation) const {
    const PdfValue& normal = at(annotation["AP"])["N"];
    if (normal.ref() == nullptr || !at(normal)["Subtype"].is("Form")) {
        return std::nullopt;
    }
    return normal.ref()->number;
}

std::optional<std::string> PdfAnnotations::stream_of(const PdfValue& form) const {
    if (form.ref() == nullptr) {
        return std::nullopt;
    }
    if (const auto changed = objects_.find(form.ref()->number); changed != objects_.end()) {
        return changed->second->stream;
    }
    return file_.stream(*form.ref());
}

Pdf::Rect PdfAnnotations::shown(int page, const PdfValue& rect) const {
    const auto points = points_of(file_, rect);
    if (!points || points->size() != 2) {
        return {};
    }
    const PdfFile::Page& on = file_.pages()[static_cast<std::size_t>(page)];
    return around(to_shown(on, (*points)[0]), to_shown(on, (*points)[1]));
}

PdfAnnotation PdfAnnotations::read(int page, std::uint32_t number) const {
    const PdfValue& from = value(number);
    const PdfFile::Page& on = file_.pages()[static_cast<std::size_t>(page)];
    PdfAnnotation result{.id = number, .page = page, .area = shown(page, from["Rect"])};
    const auto string = [this, &from](std::string_view key) {
        const std::string* const text = at(from[key]).string();
        return text != nullptr ? from_string_value(*text) : std::string();
    };
    result.text = string("Contents");
    result.author = string("T");
    const PdfValue& type = at(from["Subtype"]);
    if (const auto* color = at(from["C"]).array(); color != nullptr && !color->empty()) {
        std::array<double, 4> parts{};
        for (std::size_t i = 0; i < std::min<std::size_t>(color->size(), 4); ++i) {
            parts.at(i) = std::clamp(at((*color)[i]).number().value_or(0), 0.0, 1.0);
        }
        if (color->size() == 1) {
            parts = {parts[0], parts[0], parts[0], 0};
        } else if (color->size() == 4) {
            parts = {(1 - parts[0]) * (1 - parts[3]), (1 - parts[1]) * (1 - parts[3]),
                     (1 - parts[2]) * (1 - parts[3]), 0};
        }
        const auto byte = [](double each) {
            return static_cast<std::uint8_t>(std::lround(each * 255));
        };
        result.rgb = PdfRgb{byte(parts[0]), byte(parts[1]), byte(parts[2])};
    }
    const std::int64_t flags = at(from["F"]).integer().value_or(0);
    result.locked = has(flags, locked | read_only);
    const bool may_write = !result.locked && !has(flags, locked_contents);
    const PdfValue& rich = at(from["RC"]);
    const bool plain = rich.empty() || (rich.string() != nullptr && is_plain(*rich.string()));

    const auto look = look_of(from);
    const auto content =
        look ? stream_of(PdfValue::Ref{.number = *look}) : std::optional<std::string>();
    const auto parts = content ? read_content(*content) : std::nullopt;
    const SimpleLook simple = parts ? examine(*parts) : SimpleLook();
    const bool no_look = at(from["AP"]).empty();
    const PdfValue& border = at(from["BS"]);
    const double width = at(border["W"]).number().value_or(1);

    if (type.is("Highlight") || type.is("Underline") || type.is("StrikeOut")) {
        result.kind = type.is("Highlight")   ? Kind::Highlight
                      : type.is("Underline") ? Kind::Underline
                                             : Kind::Strikethrough;
        const auto points = points_of(file_, from["QuadPoints"]);
        for (std::size_t i = 0; points && i + 3 < points->size(); i += 4) {
            Pdf::Rect line = around(to_shown(on, (*points)[i]), to_shown(on, (*points)[i + 1]));
            const Pdf::Rect other =
                around(to_shown(on, (*points)[i + 2]), to_shown(on, (*points)[i + 3]));
            result.lines.push_back(around(std::vector{line, other}));
        }
        if (result.lines.empty()) {
            result.lines.push_back(result.area);
        }
        result.can_recolor = !result.locked;
        result.can_write = may_write && plain;
    } else if (type.is("Text")) {
        result.kind = Kind::Note;
        result.can_move = result.can_recolor = !result.locked;
        result.can_write = may_write && plain;
    } else if (type.is("FreeText")) {
        result.kind = Kind::TextBox;
        const std::string* const style = at(from["DA"]).string();
        const auto words = style != nullptr ? read_content(*style) : std::nullopt;
        for (const Operator& each : words.value_or(std::vector<Operator>())) {
            if (each.name == "Tf" && each.operands.size() == 2) {
                result.size = static_cast<float>(
                    std::clamp(each.operands[1].number().value_or(0), 0.0, 1000.0));
            } else if (each.name == "rg" && each.operands.size() == 3) {
                PdfRgb color{};
                for (std::size_t i = 0; i < 3; ++i) {
                    color.at(i) = static_cast<std::uint8_t>(std::lround(
                        std::clamp(each.operands[i].number().value_or(0), 0.0, 1.0) * 255));
                }
                result.rgb = color;
            } else if (each.name == "g" && each.operands.size() == 1) {
                const auto gray = static_cast<std::uint8_t>(
                    std::lround(std::clamp(each.operands[0].number().value_or(0), 0.0, 1.0) * 255));
                result.rgb = PdfRgb{gray, gray, gray};
            }
        }
        const PdfValue::Array* const old_border = at(from["Border"]).array();
        const bool bordered = !border.empty() ? width > 0
                              : old_border != nullptr && old_border->size() >= 3
                                  ? at((*old_border)[2]).number().value_or(1) > 0
                                  : false;
        const bool callout = !at(from["CL"]).empty();
        const bool paper = at(from["C"]).array() != nullptr && !at(from["C"]).array()->empty();
        result.can_move = !result.locked && !callout;
        result.can_write = may_write && plain && !bordered && !callout && !paper &&
                           at(from["Rotate"]).integer().value_or(0) == 0;
        result.can_recolor = result.can_resize = result.can_write;
    } else if (type.is("Ink")) {
        result.kind = Kind::Drawing;
        std::size_t points = 0;
        if (const PdfValue::Array* strokes = at(from["InkList"]).array()) {
            for (const PdfValue& each : *strokes) {
                auto stroke = points_of(file_, each);
                points += stroke ? stroke->size() : 0;
                if (stroke && points <= most_points) {
                    std::ranges::transform(*stroke, stroke->begin(),
                                           [&on](PdfPoint point) { return to_shown(on, point); });
                    result.strokes.push_back(std::move(*stroke));
                }
            }
        }
        result.size = static_cast<float>(std::clamp(simple.width.value_or(width), 0.0, 1000.0));
        result.can_move = !result.locked;
        result.can_recolor = !result.locked && (simple.one_color || no_look);
        result.can_resize = !result.locked && simple.one_color && simple.width.has_value();
    } else {
        const bool shape = type.is("Square") || type.is("Circle") || type.is("Line") ||
                           type.is("Polygon") || type.is("PolyLine");
        const bool filled = at(from["IC"]).array() != nullptr && !at(from["IC"]).array()->empty();
        result.can_move = !result.locked && (shape || type.is("Stamp"));
        result.can_recolor = !result.locked && shape && !filled && (simple.one_color || no_look);
        result.can_write = may_write && plain;
    }
    return result;
}

void PdfAnnotations::read_page(int page) {
    std::vector<PdfAnnotation> found;
    std::map<std::uint32_t, std::size_t> places;
    const auto& list = lists_[static_cast<std::size_t>(page)];
    for (const std::uint32_t number : list) {
        const PdfValue& from = value(number);
        const PdfValue& type = at(from["Subtype"]);
        page_of_[number] = page;
        if (from.dict() == nullptr || type.name() == nullptr || type.is("Link") ||
            type.is("Widget") || type.is("Popup") || type.is("PrinterMark") || type.is("TrapNet") ||
            type.is("Watermark") || !from["IRT"].empty() ||
            has(at(from["F"]).integer().value_or(0), hidden_flag) || places.contains(number)) {
            continue;
        }
        places[number] = found.size();
        found.push_back(read(page, number));
    }
    // The replies, also those to a reply
    for (const std::uint32_t number : list) {
        const PdfValue* now = &value(number);
        if (now->operator[]("IRT").empty() || at((*now)["RT"]).is("Group")) {
            continue;
        }
        const PdfAnnotation reply = read(page, number);
        std::optional<std::uint32_t> top;
        for (int i = 0; i < 50 && (*now)["IRT"].ref() != nullptr; ++i) {
            top = (*now)["IRT"].ref()->number;
            now = &value(*top);
        }
        if (top && places.contains(*top) && !reply.text.empty()) {
            found[places[*top]].replies.push_back({.author = reply.author, .text = reply.text});
        }
    }
    const auto old = std::ranges::equal_range(all_, page, {}, &PdfAnnotation::page);
    const auto at = all_.erase(old.begin(), old.end());
    all_.insert(at, std::make_move_iterator(found.begin()), std::make_move_iterator(found.end()));
}

const PdfAnnotation* PdfAnnotations::find(std::uint32_t id) const {
    const auto found = std::ranges::find(all_, id, &PdfAnnotation::id);
    return found != all_.end() ? &*found : nullptr;
}

// ---------------------------------------------------------------- steps

struct PdfAnnotations::Scope {
    explicit Scope(PdfAnnotations& of) : all(of) { all.begin_step(); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    ~Scope() { all.end_step(); }
    PdfAnnotations& all;
};

void PdfAnnotations::begin_step() {
    ++depth_;
}

void PdfAnnotations::end_step() {
    if (--depth_ > 0) {
        return;
    }
    std::set<std::uint32_t> used;
    for (const Change& each : step_.objects) {
        const auto page = page_of_.find(each.number);
        if (page != page_of_.end() &&
            std::ranges::contains(lists_[static_cast<std::size_t>(page->second)], each.number)) {
            used.insert(each.number);
            used.insert(look_of(value(each.number)).value_or(each.number));
        }
    }
    std::erase_if(step_.objects, [&](const Change& each) {
        // What came and went in one step, for example the looks while the user types
        const bool gone =
            each.before == nullptr && !file_has(each.number) && !used.contains(each.number);
        if (gone) {
            objects_.erase(each.number);
        }
        return gone || each.before == each.after;
    });
    std::erase_if(step_.lists, [](const ListChange& each) { return each.before == each.after; });
    if (step_.empty()) {
        step_ = {};
        return;
    }
    steps_.resize(done_);
    step_.state = ++last_state_;
    steps_.push_back(std::move(step_));
    step_ = {};
    ++done_;
}

std::uint64_t PdfAnnotations::state() const {
    // While a step grows, each look at it can be a new state.
    return !step_.empty() ? std::numeric_limits<std::uint64_t>::max()
           : done_ > 0    ? steps_[done_ - 1].state
                          : 0;
}

void PdfAnnotations::put(std::uint32_t number, std::optional<PdfFile::Object> object) {
    const auto old = objects_.find(number);
    const Object before = old != objects_.end() ? old->second : nullptr;
    const Object after =
        object ? std::make_shared<const PdfFile::Object>(std::move(*object)) : nullptr;
    const auto known = std::ranges::find(step_.objects, number, &Change::number);
    if (known != step_.objects.end()) {
        known->after = after;
    } else {
        step_.objects.push_back({.number = number, .before = before, .after = after});
    }
    if (after != nullptr) {
        objects_[number] = after;
    } else {
        objects_.erase(number);
    }
}

void PdfAnnotations::put_list(int page, std::vector<std::uint32_t> list) {
    auto& now = lists_[static_cast<std::size_t>(page)];
    const auto known = std::ranges::find(step_.lists, page, &ListChange::page);
    if (known != step_.lists.end()) {
        known->after = list;
    } else {
        step_.lists.push_back({.page = page, .before = now, .after = list});
    }
    now = std::move(list);
}

void PdfAnnotations::apply(const Step& step, bool forward) {
    for (const Change& each : step.objects) {
        const Object& to = forward ? each.after : each.before;
        if (to != nullptr) {
            objects_[each.number] = to;
        } else {
            objects_.erase(each.number);
        }
    }
    for (const ListChange& each : step.lists) {
        lists_[static_cast<std::size_t>(each.page)] = forward ? each.after : each.before;
    }
}

std::vector<int> PdfAnnotations::pages_of(const Step& step) const {
    std::vector<int> pages;
    pages.reserve(step.lists.size() + step.objects.size());
    for (const ListChange& each : step.lists) {
        pages.push_back(each.page);
    }
    for (const Change& each : step.objects) {
        if (const auto page = page_of_.find(each.number); page != page_of_.end()) {
            pages.push_back(page->second);
        }
    }
    std::ranges::sort(pages);
    const auto again = std::ranges::unique(pages);
    pages.erase(again.begin(), again.end());
    return pages;
}

void PdfAnnotations::refresh(const std::vector<int>& pages) {
    for (const int page : pages) {
        read_page(page);
    }
}

std::vector<int> PdfAnnotations::undo() {
    if (done_ == 0 || depth_ > 0) {
        return {};
    }
    const Step& step = steps_[--done_];
    apply(step, false);
    auto pages = pages_of(step);
    refresh(pages);
    return pages;
}

std::vector<int> PdfAnnotations::redo() {
    if (done_ == steps_.size() || depth_ > 0) {
        return {};
    }
    const Step& step = steps_[done_++];
    apply(step, true);
    auto pages = pages_of(step);
    refresh(pages);
    return pages;
}

// ---------------------------------------------------------------- changes

void PdfAnnotations::place(PdfValue& annotation, int page, Pdf::Rect area) const {
    const PdfFile::Page& on = file_.pages()[static_cast<std::size_t>(page)];
    const PdfPoint a = to_file(on, {.x = area.left, .y = area.top});
    const PdfPoint b = to_file(on, {.x = area.right, .y = area.bottom});
    const Pdf::Rect there = around(a, b);
    annotation.set("Rect", PdfValue::Array{tidy(there.left), tidy(there.top), tidy(there.right),
                                           tidy(there.bottom)});
}

std::uint32_t PdfAnnotations::put_look(std::uint32_t number, int page, Pdf::Rect area,
                                       const std::string& look, bool multiply) {
    PdfValue form;
    form.set("Type", PdfValue::Name{"XObject"});
    form.set("Subtype", PdfValue::Name{"Form"});
    form.set("BBox", PdfValue::Array{0, 0, tidy(double{area.right} - area.left),
                                     tidy(double{area.bottom} - area.top)});
    form.set("Matrix", upright(file_.pages()[static_cast<std::size_t>(page)]));
    PdfValue resources{PdfValue::Dict()};
    if (multiply) {
        const PdfValue blend(PdfValue::Dict{{"Type", PdfValue::Name{"ExtGState"}},
                                            {"BM", PdfValue::Name{"Multiply"}}});
        resources.set("ExtGState", PdfValue::Dict{{"M", blend}});
        form.set("Group", PdfValue::Dict{{"Type", PdfValue::Name{"Group"}},
                                         {"S", PdfValue::Name{"Transparency"}}});
    }
    form.set("Resources", std::move(resources));
    put(number,
        PdfFile::Object{.value = std::move(form), .stream = multiply ? "/M gs\n" + look : look});
    return number;
}

std::uint32_t PdfAnnotations::add(int page, PdfValue annotation, Pdf::Rect area,
                                  const std::string& look, bool multiply) {
    const std::uint32_t number = next_++;
    const std::uint32_t form = next_++;
    page_of_[number] = page_of_[form] = page;
    put_look(form, page, area, look, multiply);
    annotation.set("P", file_.pages()[static_cast<std::size_t>(page)].ref);
    annotation.set("F", std::int64_t{print});
    annotation.set("M", now());
    annotation.set("AP", PdfValue::Dict{{"N", PdfValue::Ref{.number = form}}});
    place(annotation, page, area);
    put(number, PdfFile::Object{.value = std::move(annotation), .stream = {}});
    std::vector<std::uint32_t> list = lists_[static_cast<std::size_t>(page)];
    list.push_back(number);
    put_list(page, std::move(list));
    read_page(page);
    return number;
}

namespace {

PdfValue annotation_of(const char* type, const PdfRgb& color) {
    PdfValue value;
    value.set("Type", PdfValue::Name{"Annot"});
    value.set("Subtype", PdfValue::Name{type});
    value.set("C", values(color));
    return value;
}

PdfRgb color_for(Kind kind, PdfColor color) {
    return kind == Kind::Highlight || kind == Kind::Note ? pdf_fill(color)
           : kind == Kind::TextBox                       ? pdf_text(color)
                                                         : pdf_ink(color);
}

} // namespace

std::string PdfAnnotations::look_of_mark(const PdfAnnotation& mark, const PdfRgb& color,
                                         Pdf::Rect area) const {
    std::string look = operands(color) + (mark.kind == Kind::Highlight ? " rg\n" : " RG\n");
    for (const Pdf::Rect& line : mark.lines) {
        const double left = double{line.left} - area.left;
        const double top = double{line.top} - area.top;
        const double wide = double{line.right} - line.left;
        const double high = double{line.bottom} - line.top;
        if (mark.kind == Kind::Highlight) {
            look += number(left) + ' ' + number(top) + ' ' + number(wide) + ' ' + number(high) +
                    " re f\n";
            continue;
        }
        const double thick = std::clamp(high / 14, 0.5, 4.0);
        const double y = top + (mark.kind == Kind::Underline ? high - (thick / 2) : high * 0.56);
        look += number(thick) + " w " + number(left) + ' ' + number(y) + " m " +
                number(left + wide) + ' ' + number(y) + " l S\n";
    }
    return look;
}

std::vector<std::uint32_t> PdfAnnotations::mark(Kind kind, PdfColor color,
                                                const std::vector<Mark>& marks) {
    const Scope step(*this);
    std::vector<std::uint32_t> ids;
    for (const Mark& each : marks) {
        if (each.lines.empty() || each.page < 0 ||
            std::cmp_greater_equal(each.page, lists_.size())) {
            continue;
        }
        const PdfFile::Page& on = file_.pages()[static_cast<std::size_t>(each.page)];
        const PdfRgb rgb = color_for(kind, color);
        PdfValue value = annotation_of(kind == Kind::Highlight   ? "Highlight"
                                       : kind == Kind::Underline ? "Underline"
                                                                 : "StrikeOut",
                                       rgb);
        PdfValue::Array corners;
        for (const Pdf::Rect& line : each.lines) {
            for (const PdfPoint corner :
                 {PdfPoint{.x = line.left, .y = line.top}, PdfPoint{.x = line.right, .y = line.top},
                  PdfPoint{.x = line.left, .y = line.bottom},
                  PdfPoint{.x = line.right, .y = line.bottom}}) {
                const PdfPoint there = to_file(on, corner);
                corners.emplace_back(tidy(there.x));
                corners.emplace_back(tidy(there.y));
            }
        }
        value.set("QuadPoints", std::move(corners));
        const Pdf::Rect area = around(each.lines);
        const PdfAnnotation shape{.kind = kind, .lines = each.lines};
        ids.push_back(add(each.page, std::move(value), area, look_of_mark(shape, rgb, area),
                          kind == Kind::Highlight));
    }
    return ids;
}

std::uint32_t PdfAnnotations::add_note(int page, PdfPoint corner, PdfColor color) {
    if (page < 0 || std::cmp_greater_equal(page, lists_.size())) {
        return 0;
    }
    const Scope step(*this);
    const PdfPoint size = size_of(file_.pages()[static_cast<std::size_t>(page)]);
    corner.x = std::clamp(corner.x, 0.0F, std::max(0.0F, size.x - note_side));
    corner.y = std::clamp(corner.y, 0.0F, std::max(0.0F, size.y - note_side));
    PdfValue value = annotation_of("Text", pdf_fill(color));
    value.set("Name", PdfValue::Name{"Note"});
    value.set("Contents", std::string());
    return add(page, std::move(value),
               {.left = corner.x,
                .top = corner.y,
                .right = corner.x + note_side,
                .bottom = corner.y + note_side},
               note_look(note_side, pdf_fill(color), pdf_text(color)), false);
}

namespace {

void set_text(PdfValue& value, const PdfRgb& color, const PdfAnnotations::TextLook& look) {
    value.set("Contents", to_string_value(look.text));
    value.set("RC", {});
    value.set("DS", {});
    value.set("DA", "/Helv " + number(look.size) + " Tf " + operands(color) + " rg");
}

} // namespace

std::uint32_t PdfAnnotations::add_text_box(int page, Pdf::Rect area, PdfColor color,
                                           const TextLook& look) {
    if (page < 0 || std::cmp_greater_equal(page, lists_.size())) {
        return 0;
    }
    const Scope step(*this);
    const PdfRgb rgb = pdf_text(color);
    PdfValue value = annotation_of("FreeText", rgb);
    value.set("C", {}); // this would be its paper
    value.set("Q", 0);
    value.set("BS", PdfValue::Dict{{"W", 0}});
    set_text(value, rgb, look);
    return add(page, std::move(value), area, operands(rgb) + " rg\n" + look.shapes, false);
}

std::uint32_t PdfAnnotations::add_drawing(int page, const std::vector<PdfPoint>& points,
                                          float width, PdfColor color) {
    if (points.empty() || page < 0 || std::cmp_greater_equal(page, lists_.size())) {
        return 0;
    }
    const Scope step(*this);
    const PdfFile::Page& on = file_.pages()[static_cast<std::size_t>(page)];
    PdfValue value = annotation_of("Ink", pdf_ink(color));
    PdfValue::Array list;
    Pdf::Rect area = around(points.front(), points.front());
    for (const PdfPoint point : points) {
        area = around(std::vector{area, around(point, point)});
        const PdfPoint there = to_file(on, point);
        list.emplace_back(tidy(there.x));
        list.emplace_back(tidy(there.y));
    }
    const float half = (width / 2) + 1;
    area = {.left = area.left - half,
            .top = area.top - half,
            .right = area.right + half,
            .bottom = area.bottom + half};
    value.set("InkList", PdfValue::Array{std::move(list)});
    value.set("BS", PdfValue::Dict{{"W", tidy(width)}});
    return add(page, std::move(value), area,
               stroke_look(points, width, pdf_ink(color), {.x = area.left, .y = area.top}), false);
}

void PdfAnnotations::remove(std::uint32_t id) {
    const PdfAnnotation* const old = find(id);
    if (old == nullptr || old->locked) {
        return;
    }
    const Scope step(*this);
    const int page = old->page;
    std::vector<std::uint32_t> list = lists_[static_cast<std::size_t>(page)];
    // Its card and the replies go with it.
    std::vector<std::uint32_t> gone{id};
    for (std::size_t i = 0; i < gone.size(); ++i) {
        for (const std::uint32_t each : list) {
            const PdfValue& other = value(each);
            const auto to = [&](const char* key) {
                return other[key].ref() != nullptr && other[key].ref()->number == gone[i];
            };
            if ((to("IRT") || (at(other["Subtype"]).is("Popup") && to("Parent"))) &&
                !std::ranges::contains(gone, each)) {
                gone.push_back(each);
            }
        }
    }
    std::erase_if(list, [&gone](std::uint32_t each) { return std::ranges::contains(gone, each); });
    put_list(page, std::move(list));
    read_page(page);
}

void PdfAnnotations::recolor(std::uint32_t id, PdfColor color) {
    const PdfAnnotation* const old = find(id);
    if (old == nullptr || !old->can_recolor || old->color() == color) {
        return;
    }
    const Scope step(*this);
    const PdfRgb rgb = color_for(old->kind, color);
    PdfValue changed = value(id);
    const int page = old->page;
    const auto new_look = [&](const std::string& look, bool multiply) {
        const std::uint32_t number = next_++;
        page_of_[number] = page;
        put_look(number, page, old->area, look, multiply);
        changed.set("AP", PdfValue::Dict{{"N", PdfValue::Ref{.number = number}}});
        changed.set("AS", {});
    };
    if (old->is_mark()) {
        const Pdf::Rect area = around(old->lines);
        const std::string look = look_of_mark(*old, rgb, area);
        const std::uint32_t number = next_++;
        page_of_[number] = page;
        put_look(number, page, area, look, old->kind == Kind::Highlight);
        changed.set("AP", PdfValue::Dict{{"N", PdfValue::Ref{.number = number}}});
        place(changed, page, area);
    } else if (old->kind == Kind::Note) {
        const float side =
            std::min(old->area.right - old->area.left, old->area.bottom - old->area.top);
        new_look(note_look(std::max(side, 1.0F), rgb, pdf_text(color)), false);
    } else if (const auto look = look_of(changed)) {
        const PdfValue::Ref ref{.number = *look};
        auto parts = read_content(stream_of(ref).value_or(std::string()));
        if (parts) {
            recolor_content(*parts, rgb);
            const std::uint32_t number = next_++;
            page_of_[number] = page;
            PdfValue form = at(ref);
            form.set("Filter", {});
            form.set("DecodeParms", {});
            put(number, PdfFile::Object{.value = std::move(form), .stream = write_content(*parts)});
            changed.set("AP", PdfValue::Dict{{"N", PdfValue::Ref{.number = number}}});
        }
    }
    if (old->kind == Kind::TextBox) {
        changed.set("DA", "/Helv " + number(old->size) + " Tf " + operands(rgb) + " rg");
        changed.set("DS", {});
        changed.set("RC", {});
    } else {
        changed.set("C", values(rgb));
    }
    changed.set("M", now());
    put(id, PdfFile::Object{.value = std::move(changed), .stream = {}});
    read_page(page);
}

void PdfAnnotations::move(std::uint32_t id, float dx, float dy) {
    const PdfAnnotation* const old = find(id);
    if (old == nullptr || !old->can_move) {
        return;
    }
    const PdfFile::Page& on = file_.pages()[static_cast<std::size_t>(old->page)];
    const PdfPoint size = size_of(on);
    const auto within = [](float by, float low, float high, float most) {
        // One that is already outside can only come back.
        return std::clamp(by, std::min(0.0F, -low), std::max(0.0F, most - high));
    };
    dx = within(dx, old->area.left, old->area.right, size.x);
    dy = within(dy, old->area.top, old->area.bottom, size.y);
    if (dx == 0 && dy == 0) {
        return;
    }
    const Scope step(*this);
    const PdfPoint from = to_file(on, {});
    const PdfPoint to = to_file(on, {.x = dx, .y = dy});
    const double x = double{to.x} - from.x;
    const double y = double{to.y} - from.y;
    const auto shifted = [&](const PdfValue& list) {
        PdfValue::Array result =
            at(list).array() != nullptr ? *at(list).array() : PdfValue::Array();
        for (std::size_t i = 0; i < result.size(); ++i) {
            result[i] = tidy(at(result[i]).number().value_or(0) + (i % 2 == 0 ? x : y));
        }
        return result;
    };
    PdfValue changed = value(id);
    for (const char* key : {"Rect", "QuadPoints", "Vertices", "L"}) {
        if (at(changed[key]).array() != nullptr) {
            changed.set(key, shifted(changed[key]));
        }
    }
    if (const PdfValue::Array* strokes = at(changed["InkList"]).array()) {
        PdfValue::Array moved;
        for (const PdfValue& each : *strokes) {
            moved.emplace_back(shifted(each));
        }
        changed.set("InkList", std::move(moved));
    }
    const int page = old->page;
    put(id, PdfFile::Object{.value = std::move(changed), .stream = {}});
    read_page(page);
}

void PdfAnnotations::set_width(std::uint32_t id, float width) {
    const PdfAnnotation* const old = find(id);
    if (old == nullptr || old->kind != Kind::Drawing || !old->can_resize || old->size == width) {
        return;
    }
    const Scope step(*this);
    PdfValue changed = value(id);
    const auto look = look_of(changed);
    if (!look) {
        return;
    }
    const PdfValue::Ref ref{.number = *look};
    auto parts = read_content(stream_of(ref).value_or(std::string()));
    if (!parts) {
        return;
    }
    for (Operator& each : *parts) {
        if (each.name == "w") {
            each.operands = {tidy(width)};
        }
    }
    // The room around the line grows with it, on all sides, so the look keeps its size.
    const int page = old->page;
    const double by = (double{width} - old->size) / 2;
    PdfValue form = at(ref);
    form.set("Filter", {});
    form.set("DecodeParms", {});
    if (const auto box = points_of(file_, form["BBox"]); box && box->size() == 2) {
        form.set("BBox", PdfValue::Array{tidy((*box)[0].x - by), tidy((*box)[0].y - by),
                                         tidy((*box)[1].x + by), tidy((*box)[1].y + by)});
        const auto grown = static_cast<float>(by);
        place(changed, page,
              {.left = old->area.left - grown,
               .top = old->area.top - grown,
               .right = old->area.right + grown,
               .bottom = old->area.bottom + grown});
    }
    const std::uint32_t number = next_++;
    page_of_[number] = page;
    put(number, PdfFile::Object{.value = std::move(form), .stream = write_content(*parts)});
    changed.set("AP", PdfValue::Dict{{"N", PdfValue::Ref{.number = number}}});
    PdfValue border = at(changed["BS"]);
    border.set("W", tidy(width));
    changed.set("BS", std::move(border));
    changed.set("M", now());
    put(id, PdfFile::Object{.value = std::move(changed), .stream = {}});
    read_page(page);
}

void PdfAnnotations::set_note(std::uint32_t id, const std::string& text) {
    const PdfAnnotation* const old = find(id);
    if (old == nullptr || !old->can_write || old->kind == Kind::TextBox || old->text == text) {
        return;
    }
    const Scope step(*this);
    PdfValue changed = value(id);
    changed.set("Contents", to_string_value(text));
    changed.set("RC", {});
    changed.set("M", now());
    const int page = old->page;
    put(id, PdfFile::Object{.value = std::move(changed), .stream = {}});
    read_page(page);
}

void PdfAnnotations::set_text_box(std::uint32_t id, Pdf::Rect area, const TextLook& look) {
    const PdfAnnotation* const old = find(id);
    if (old == nullptr || !old->can_write || old->kind != Kind::TextBox) {
        return;
    }
    const Scope step(*this);
    PdfValue changed = value(id);
    const PdfRgb rgb = old->rgb.value_or(PdfRgb());
    set_text(changed, rgb, look);
    const int page = old->page;
    const std::uint32_t number = next_++;
    page_of_[number] = page;
    put_look(number, page, area, operands(rgb) + " rg\n" + look.shapes, false);
    changed.set("AP", PdfValue::Dict{{"N", PdfValue::Ref{.number = number}}});
    changed.set("RD", {});
    changed.set("BS", PdfValue::Dict{{"W", 0}});
    changed.set("M", now());
    place(changed, page, area);
    put(id, PdfFile::Object{.value = std::move(changed), .stream = {}});
    read_page(page);
}

// ---------------------------------------------------------------- writing

PdfFile::Update PdfAnnotations::update(std::uint32_t hidden) const {
    std::map<std::uint32_t, PdfFile::Object> objects;
    std::set<std::uint32_t> erase;
    const auto& pages = file_.pages();
    // Only what a page uses. An object that came and went is not written.
    std::vector<std::uint32_t> used;
    const auto use = [&](std::uint32_t number) {
        const auto changed = objects_.find(number);
        if (changed == objects_.end() || objects.contains(number)) {
            return;
        }
        objects[number] = *changed->second;
        if (const auto look = look_of(changed->second->value); look && objects_.contains(*look)) {
            objects[*look] = *objects_.at(*look);
        }
    };
    for (std::size_t i = 0; i < pages.size(); ++i) {
        std::vector<std::uint32_t> list = lists_[i];
        std::erase(list, hidden);
        const auto& first = first_lists_[i];
        const bool changed = std::ranges::any_of(
            list, [this](std::uint32_t each) { return objects_.contains(each); });
        if (!changed && list == first) {
            continue;
        }
        std::ranges::for_each(list, use);
        const bool inner =
            std::ranges::any_of(list, [this](std::uint32_t each) { return inner_.contains(each); });
        for (const std::uint32_t each : first) {
            const bool gone = !std::ranges::contains(list, each);
            if (gone && !inner_.contains(each)) {
                erase.insert(each);
            }
        }
        for (const std::uint32_t each : list) {
            // The old version of a note can say what nobody should read any more.
            if (objects_.contains(each) && std::ranges::contains(first, each) &&
                !inner_.contains(each)) {
                erase.insert(each);
            }
        }
        if (list == first && !inner) {
            continue;
        }
        PdfValue::Array refs;
        for (const std::uint32_t each : list) {
            if (inner_.contains(each) && !objects.contains(each)) {
                objects[each] = {.value = inner_.at(each), .stream = {}};
            }
            refs.emplace_back(PdfValue::Ref{.number = each});
        }
        PdfValue page = file_.load(pages[i].ref);
        if (const PdfValue::Ref* own = page["Annots"].ref();
            own != nullptr && file_.load(*own).array() != nullptr) {
            objects[own->number] = {.value = std::move(refs), .stream = {}};
        } else {
            page.set("Annots", std::move(refs));
            objects[pages[i].ref.number] = {.value = std::move(page), .stream = {}};
        }
    }
    return file_.update(objects, erase);
}

std::string PdfAnnotations::bytes() const {
    return state() == 0 ? file_.bytes() : PdfFile::with(file_.bytes(), update());
}

bool PdfAnnotations::matches(const std::string& bytes) const {
    const auto other = open(std::make_shared<const std::string>(bytes));
    if (!other || other->file_.pages().size() != file_.pages().size() ||
        other->all_.size() != all_.size()) {
        return false;
    }
    const auto near = [](float a, float b) { return std::abs(a - b) < 0.01F; };
    return std::ranges::equal(all_, other->all_, [&](const PdfAnnotation& a, const auto& b) {
        return a.page == b.page && a.kind == b.kind && a.text == b.text && a.rgb == b.rgb &&
               a.replies == b.replies && near(a.area.left, b.area.left) &&
               near(a.area.top, b.area.top) && near(a.area.right, b.area.right) &&
               near(a.area.bottom, b.area.bottom) && near(a.size, b.size) &&
               a.lines.size() == b.lines.size() && a.strokes.size() == b.strokes.size();
    });
}

} // namespace ord
