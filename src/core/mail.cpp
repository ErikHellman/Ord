// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/mail.h"

#include "core/charset.h"
#include "core/html.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <format>
#include <optional>
#include <utility>
#include <vector>

namespace ord {
namespace {

namespace chrono = std::chrono;

constexpr int deepest = 20;
constexpr std::size_t most_parts = 1000;

std::string lower(std::string_view text) {
    std::string result(text);
    std::ranges::transform(result, result.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    });
    return result;
}

std::string_view trim(std::string_view text) {
    const std::size_t begin = text.find_first_not_of(" \t\r\n");
    return begin == std::string_view::npos
               ? std::string_view()
               : text.substr(begin, text.find_last_not_of(" \t\r\n") + 1 - begin);
}

int hex(char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

// =C3=A4, or %C3%A4 with another mark
std::string from_hex(std::string_view text, char mark) {
    std::string result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == mark && i + 2 < text.size() && hex(text[i + 1]) >= 0 &&
            hex(text[i + 2]) >= 0) {
            result += static_cast<char>((hex(text[i + 1]) * 16) + hex(text[i + 2]));
            i += 2;
        } else {
            result += text[i];
        }
    }
    return result;
}

std::string from_quoted_printable(std::string_view text) {
    std::string joined; // A = at the end of a line joins it with the next one.
    joined.reserve(text.size());
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        const bool last = end == text.size();
        std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        line = line.substr(0, line.find_last_not_of(" \t\r") + 1);
        if (line.ends_with('=')) {
            joined += line.substr(0, line.size() - 1);
        } else {
            joined += line;
            joined += last ? "" : "\n";
        }
    }
    return from_hex(joined, '=');
}

// =?utf-8?Q?K=C3=A4se?= and =?iso-8859-1?B?…?=
std::string decoded_words(std::string_view text) {
    std::string result;
    std::string bytes; // Parts with the same charset can share a character.
    std::string charset;
    const auto flush = [&] {
        result += bytes.empty() ? "" : to_utf8(bytes, charset);
        bytes.clear();
    };
    bool after_word = false;
    while (!text.empty()) {
        const std::size_t begin = text.find("=?");
        const std::size_t a = begin == std::string_view::npos ? begin : text.find('?', begin + 2);
        const std::size_t b = a == std::string_view::npos ? a : text.find('?', a + 1);
        const std::size_t end = b == std::string_view::npos ? b : text.find("?=", b + 1);
        const bool good = end != std::string_view::npos && b == a + 2 &&
                          !text.substr(begin, end - begin).contains(' ');
        if (!good) {
            flush();
            const std::size_t size = begin == std::string_view::npos ? text.size() : begin + 2;
            result += text.substr(0, size);
            text.remove_prefix(size);
            after_word = false;
            continue;
        }
        const std::string_view between = text.substr(0, begin);
        if (!after_word || !trim(between).empty()) {
            flush();
            result += between;
        }
        std::string name(text.substr(begin + 2, a - begin - 2));
        name = name.substr(0, name.find('*')); // without the language
        if (lower(name) != lower(charset)) {
            flush();
            charset = name;
        }
        std::string body(text.substr(b + 1, end - b - 1));
        if (text[a + 1] == 'B' || text[a + 1] == 'b') {
            bytes += from_base64(body);
        } else {
            std::ranges::replace(body, '_', ' ');
            bytes += from_hex(body, '=');
        }
        text.remove_prefix(end + 2);
        after_word = true;
    }
    flush();
    return result;
}

struct Header {
    std::string name; // lower case
    std::string value;
};

struct Part {
    std::vector<Header> headers;
    std::string_view body;

    std::string_view header(std::string_view name) const {
        const auto found = std::ranges::find(headers, name, &Header::name);
        return found == headers.end() ? std::string_view() : std::string_view(found->value);
    }
};

Part read_part(std::string_view text) {
    Part part;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, end);
        if (line.ends_with('\r')) {
            line.remove_suffix(1);
        }
        const std::size_t colon = line.find(':');
        if (line.empty()) {
            text.remove_prefix(std::min(end + 1, text.size()));
            break;
        }
        if (line[0] == ' ' || line[0] == '\t') {
            if (!part.headers.empty()) {
                part.headers.back().value += " ";
                part.headers.back().value += trim(line);
            }
        } else if (colon != std::string_view::npos) {
            part.headers.push_back({.name = lower(trim(line.substr(0, colon))),
                                    .value = std::string(trim(line.substr(colon + 1)))});
        } else {
            break; // no header: the text begins without an empty line
        }
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    part.body = text;
    return part;
}

// The value before the first ; and one with a name, also in parts and with a charset
std::string first_value(std::string_view header) {
    return lower(trim(header.substr(0, header.find(';'))));
}

std::string parameter(std::string_view header, std::string_view wanted) {
    struct Piece {
        int number;
        bool coded;
        std::string value;
    };
    std::vector<Piece> pieces;
    std::size_t at = header.find(';');
    while (at < header.size()) {
        ++at;
        const std::size_t equal = header.find_first_of("=;", at);
        if (equal == std::string_view::npos) {
            break;
        }
        if (header[equal] == ';') {
            at = equal;
            continue;
        }
        std::string name = lower(trim(header.substr(at, equal - at)));
        std::string value;
        at = equal + 1;
        bool quoted = false;
        for (; at < header.size() && (quoted || header[at] != ';'); ++at) {
            if (header[at] == '"') {
                quoted = !quoted;
            } else if (quoted && header[at] == '\\' && at + 1 < header.size()) {
                value += header[++at];
            } else {
                value += header[at];
            }
        }
        const bool coded = name.ends_with('*');
        name.resize(name.size() - (coded ? 1 : 0));
        int number = 0;
        if (const std::size_t star = name.find('*'); star != std::string::npos) {
            std::from_chars(name.data() + star + 1, name.data() + name.size(), number);
            name.resize(star);
        }
        if (name == wanted && pieces.size() < 100) {
            pieces.push_back({.number = number, .coded = coded, .value = std::string(trim(value))});
        }
    }
    std::ranges::stable_sort(pieces, {}, &Piece::number);
    std::string all;
    std::string charset;
    bool coded = false;
    for (Piece& piece : pieces) {
        if (piece.coded) {
            if (!coded && piece.number == 0) { // utf-8'en'name
                const std::size_t a = piece.value.find('\'');
                const std::size_t b = a == std::string::npos ? a : piece.value.find('\'', a + 1);
                if (b != std::string::npos) {
                    charset = piece.value.substr(0, a);
                    piece.value.erase(0, b + 1);
                }
            }
            coded = true;
            all += from_hex(piece.value, '%');
        } else {
            all += piece.value;
        }
    }
    return coded ? to_utf8(all, charset.empty() ? "utf-8" : charset) : decoded_words(all);
}

// Mon, 5 Jan 2026 10:00:00 +0100
std::optional<chrono::sys_seconds> read_date(std::string_view text) {
    if (const std::size_t comma = text.find(','); comma != std::string_view::npos) {
        text.remove_prefix(comma + 1);
    }
    const auto word = [&text] {
        text = trim(text);
        const std::size_t end = std::min(text.find_first_of(" \t:"), text.size());
        const std::string_view result = text.substr(0, end);
        text.remove_prefix(end);
        if (text.starts_with(':')) {
            text.remove_prefix(1);
        }
        return result;
    };
    const auto number = [&word]() -> int {
        const std::string_view digits = word();
        int value = -1;
        const auto [end, error] =
            std::from_chars(digits.data(), digits.data() + digits.size(), value);
        return error == std::errc() && end == digits.data() + digits.size() ? value : -1;
    };
    static constexpr std::array<std::string_view, 12> months{
        "jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
    const int day = number();
    const auto* const month = std::ranges::find(months, lower(word().substr(0, 3)));
    int year = number();
    year += year >= 0 && year < 50 ? 2000 : year >= 50 && year < 100 ? 1900 : 0;
    const int hour = number();
    const std::string_view before_zone = text;
    const int minute = number();
    int second = 0;
    if (minute >= 0 && trim(before_zone).find(':') == 2) {
        second = number();
    }
    if (day < 1 || month == months.end() || year < 1900 || year > 9999 || hour < 0 || hour > 23 ||
        minute < 0 || minute > 59 || second < 0 || second > 60) {
        return {};
    }
    const chrono::year_month_day date{
        chrono::year(year), chrono::month(static_cast<unsigned>(month - months.begin() + 1)),
        chrono::day(static_cast<unsigned>(day))};
    if (!date.ok()) {
        return {};
    }
    const std::string_view zone = word();
    chrono::minutes offset{0};
    if (zone.size() == 5 && (zone[0] == '+' || zone[0] == '-')) {
        int value = 0;
        std::from_chars(zone.data() + 1, zone.data() + 5, value);
        offset = chrono::hours(value / 100) + chrono::minutes(value % 100);
        offset = zone[0] == '-' ? -offset : offset;
    }
    return chrono::sys_days(date) + chrono::hours(hour) + chrono::minutes(minute) +
           chrono::seconds(second) - offset;
}

std::string size_words(std::size_t size) {
    return size < 1000        ? std::format("{} bytes", size)
           : size < 1'000'000 ? std::format("{:.0f} KB", static_cast<double>(size) / 1e3)
                              : std::format("{:.1f} MB", static_cast<double>(size) / 1e6);
}

class Reader {
public:
    explicit Reader(const DayWords& words) : words_(words), page_(true) {}

    Mail read(std::string_view text) {
        if (text.starts_with("From ")) { // a file with several mails
            std::size_t shown = 0;
            while (!text.empty() && shown < 100) {
                text.remove_prefix(std::min(text.find('\n'), text.size() - 1) + 1);
                const std::size_t end = std::min(text.find("\nFrom "), text.size());
                if (shown++ > 0) {
                    page_.open("hr");
                }
                message(text.substr(0, end));
                text.remove_prefix(std::min(end + 1, text.size()));
            }
        } else {
            message(text);
        }
        return {.page = page_.finish(), .pictures = std::move(pictures_)};
    }

private:
    struct Shown { // a part of the message
        bool html;
        std::string text;
    };
    struct Attachment {
        std::string name;
        std::size_t size;
        std::string id; // of a picture that the text can show
    };

    void row(std::string_view name, std::string_view value) {
        if (value.empty()) {
            return;
        }
        page_.open("tr");
        page_.open("td");
        page_.open("b");
        page_.text(name);
        page_.close("b");
        page_.close("td");
        page_.open("td");
        page_.text(value);
        page_.close("td");
        page_.close("tr");
    }

    void message(std::string_view text) {
        const Part mail = read_part(text);
        shown_.clear();
        attachments_.clear();
        walk(mail, 0);

        const std::string subject = decoded_words(mail.header("subject"));
        page_.open("h1");
        page_.text(subject.empty() ? "Without a subject" : subject);
        page_.close("h1");
        page_.open("table", {{"data", ""}});
        static constexpr std::array<std::pair<std::string_view, std::string_view>, 5> people{
            {{"From", "from"},
             {"To", "to"},
             {"Copy to", "cc"},
             {"Hidden copy to", "bcc"},
             {"Answer to", "reply-to"}}};
        for (const auto& [name, header] : people) {
            row(name, decoded_words(mail.header(header)));
        }
        const std::string_view date = mail.header("date");
        const auto at = read_date(date);
        row("Date", at ? words_.moment(to_local(*at, words_.zone)) : std::string(date));
        page_.close("table");

        for (const Shown& part : shown_) {
            if (part.html) {
                page_.set_card(true);
                read_html(part.text, page_);
                page_.set_card(false);
            } else {
                add_plain_text(page_, part.text, true);
            }
        }
        // A picture that the message shows is not an attachment.
        std::erase_if(attachments_, [this](const Attachment& attachment) {
            return !attachment.id.empty() && std::ranges::any_of(shown_, [&](const Shown& part) {
                return part.html && part.text.contains(attachment.id);
            });
        });
        if (!attachments_.empty()) {
            page_.open("h3");
            page_.text(attachments_.size() == 1
                           ? "1 attachment"
                           : std::to_string(attachments_.size()) + " attachments");
            page_.close("h3");
            page_.open("ul");
            for (const Attachment& attachment : attachments_) {
                page_.open("li");
                page_.text(attachment.name + " (" + size_words(attachment.size) + ")");
                page_.close("li");
            }
            page_.close("ul");
        }
    }

    static std::string decoded(const Part& part) {
        const std::string encoding = lower(trim(part.header("content-transfer-encoding")));
        return encoding == "base64"             ? from_base64(part.body)
               : encoding == "quoted-printable" ? from_quoted_printable(part.body)
                                                : std::string(part.body);
    }

    static std::string text_of(const Part& part) {
        const std::string bytes = decoded(part);
        // The text of the file is UTF-8 already, whatever the mail says.
        const std::string encoding = lower(trim(part.header("content-transfer-encoding")));
        const bool coded = encoding == "base64" || encoding == "quoted-printable";
        const std::string charset = parameter(part.header("content-type"), "charset");
        std::string text = coded ? to_utf8(bytes, charset.empty() ? "utf-8" : charset) : bytes;
        if (lower(parameter(part.header("content-type"), "format")) == "flowed") {
            // A space at the end of a line joins it with the next one.
            std::string joined;
            std::string_view rest = text;
            while (!rest.empty()) {
                const std::size_t end = std::min(rest.find('\n'), rest.size());
                std::string_view line = rest.substr(0, end);
                rest.remove_prefix(std::min(end + 1, rest.size()));
                line = line.ends_with('\r') ? line.substr(0, line.size() - 1) : line;
                joined += line;
                const bool joins = line.ends_with(' ') && line != "-- " &&
                                   line.starts_with('>') == rest.starts_with('>') &&
                                   !line.starts_with('>');
                joined += joins ? "" : "\n";
            }
            return joined;
        }
        return text;
    }

    std::vector<Part> parts_of(const Part& part) {
        const std::string boundary = parameter(part.header("content-type"), "boundary");
        std::vector<Part> parts;
        if (boundary.empty()) {
            return parts;
        }
        const std::string mark = "--" + boundary;
        std::optional<std::size_t> begin;
        std::size_t at = 0;
        const std::string_view body = part.body;
        while (at < body.size() && count_ < most_parts) {
            const std::size_t end = std::min(body.find('\n', at), body.size());
            const std::string_view line = body.substr(at, end - at);
            if (line.starts_with(mark)) {
                const std::string_view rest = trim(line.substr(mark.size()));
                if (rest.empty() || rest == "--") {
                    if (begin) {
                        // The line break before the mark belongs to it.
                        std::string_view inside = body.substr(*begin, at - *begin);
                        inside =
                            inside.ends_with('\n') ? inside.substr(0, inside.size() - 1) : inside;
                        parts.push_back(read_part(inside));
                        ++count_;
                    }
                    begin = end + 1;
                    if (rest == "--") {
                        begin.reset();
                        break;
                    }
                }
            }
            at = end + 1;
        }
        if (begin && *begin < body.size()) { // The end of the mail is missing.
            parts.push_back(read_part(body.substr(*begin)));
            ++count_;
        }
        return parts;
    }

    void walk(const Part& part, int depth) {
        std::string type = first_value(part.header("content-type"));
        type = type.contains('/') ? type : "text/plain";
        if (type.starts_with("multipart/") && depth < deepest) {
            const std::vector<Part> parts = parts_of(part);
            if (type == "multipart/alternative") {
                alternative(parts, depth);
                return;
            }
            for (const Part& each : parts) {
                walk(each, depth + 1);
            }
            return;
        }
        const std::string_view disposition = part.header("content-disposition");
        std::string name = parameter(disposition, "filename");
        if (name.empty()) {
            name = parameter(part.header("content-type"), "name");
        }
        const bool attached = first_value(disposition) == "attachment";
        if (!attached && (type == "text/html" || (type == "text/plain" && name.empty()))) {
            shown_.push_back({.html = type == "text/html", .text = text_of(part)});
            return;
        }
        std::string id(trim(part.header("content-id")));
        if (id.starts_with('<') && id.ends_with('>')) {
            id = id.substr(1, id.size() - 2);
        }
        const std::string bytes = decoded(part);
        if (type.starts_with("image/") && !id.empty()) {
            pictures_[id] = bytes;
        }
        if (name.empty()) {
            name = type == "message/rfc822" ? "A mail" : type;
        }
        attachments_.push_back({.name = std::move(name),
                                .size = bytes.size(),
                                .id = type.starts_with("image/") ? std::move(id) : std::string()});
    }

    // The last one that Ord can show is the best one.
    void alternative(const std::vector<Part>& parts, int depth) {
        const Part* best = nullptr;
        for (const Part& part : parts) {
            const std::string type = first_value(part.header("content-type"));
            if (type.empty() || type == "text/plain" || type == "text/html" ||
                type.starts_with("multipart/")) {
                best = &part;
            } else {
                walk(part, depth + 1); // such as an invitation, which is an attachment here
            }
        }
        if (best != nullptr) {
            walk(*best, depth + 1);
        }
    }

    const DayWords& words_;
    PageBuilder page_;
    std::map<std::string, std::string> pictures_;
    std::vector<Shown> shown_;
    std::vector<Attachment> attachments_;
    std::size_t count_ = 0;
};

} // namespace

Mail read_mail(std::string_view text, const DayWords& words) {
    return Reader(words).read(text);
}

} // namespace ord
