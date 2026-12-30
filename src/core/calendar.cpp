// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/calendar.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace ord {
namespace {

namespace chrono = std::chrono;
using chrono::days;
using chrono::local_days;
using chrono::local_seconds;
using chrono::seconds;

constexpr std::size_t most_events = 2000;

struct Property {
    std::string name;
    std::vector<std::pair<std::string, std::string>> parameters;
    std::string value;

    std::string_view parameter(std::string_view wanted) const {
        const auto found =
            std::ranges::find(parameters, wanted, &std::pair<std::string, std::string>::first);
        return found == parameters.end() ? std::string_view() : std::string_view(found->second);
    }
};

std::string upper(std::string_view text) {
    std::string result(text);
    std::ranges::transform(result, result.begin(), [](char c) {
        return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
    });
    return result;
}

// NAME;PARAMETER="a value":the value
std::optional<Property> read_property(std::string_view line) {
    const std::size_t end = line.find_first_of(";:");
    if (end == std::string_view::npos || end == 0) {
        return {};
    }
    Property property{.name = upper(line.substr(0, end)), .parameters = {}, .value = {}};
    line.remove_prefix(end);
    while (line.starts_with(';')) {
        line.remove_prefix(1);
        const std::size_t equal = line.find_first_of("=:;");
        if (equal == std::string_view::npos) {
            return {};
        }
        std::string name = upper(line.substr(0, equal));
        line.remove_prefix(equal);
        std::string value;
        if (line.starts_with('=')) {
            line.remove_prefix(1);
            bool quoted = false;
            while (!line.empty() && (quoted || (line[0] != ';' && line[0] != ':'))) {
                if (line[0] == '"') {
                    quoted = !quoted;
                } else {
                    value += line[0];
                }
                line.remove_prefix(1);
            }
        }
        property.parameters.emplace_back(std::move(name), std::move(value));
    }
    if (!line.starts_with(':')) {
        return {};
    }
    property.value = line.substr(1);
    return property;
}

std::string plain(std::string_view value) { // without the escapes
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            ++i;
            result += value[i] == 'n' || value[i] == 'N' ? '\n' : value[i];
        } else {
            result += value[i];
        }
    }
    return result;
}

template <typename Number>
std::optional<Number> number(std::string_view text) {
    if (text.starts_with('+')) {
        text.remove_prefix(1);
    }
    Number value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size() && !text.empty()
               ? std::optional(value)
               : std::nullopt;
}

// A date, or a date with a time, as the text has it
struct Written {
    local_seconds at;
    bool whole_day = false;
    bool utc = false;
};

std::optional<Written> read_written(std::string_view text) {
    if (text.size() < 8) {
        return {};
    }
    const auto year = number<int>(text.substr(0, 4));
    const auto month = number<unsigned>(text.substr(4, 2));
    const auto day = number<unsigned>(text.substr(6, 2));
    if (!year || !month || !day || *year < 0) {
        return {};
    }
    const chrono::year_month_day date{chrono::year(*year), chrono::month(*month),
                                      chrono::day(*day)};
    if (!date.ok()) {
        return {};
    }
    Written result{.at = local_days(date), .whole_day = text.size() == 8};
    if (result.whole_day) {
        return result;
    }
    text.remove_prefix(8);
    const auto hour = number<unsigned>(text.substr(1, 2));
    const auto minute = text.size() >= 5 ? number<unsigned>(text.substr(3, 2)) : std::nullopt;
    const auto second = text.size() >= 7 ? number<unsigned>(text.substr(5, 2)) : std::nullopt;
    if (text[0] != 'T' || !hour || !minute || !second || *hour > 23 || *minute > 59 ||
        *second > 60) {
        return {};
    }
    result.at += chrono::hours(*hour) + chrono::minutes(*minute) + seconds(*second);
    result.utc = text.ends_with('Z');
    return result;
}

// P1DT2H30M or -PT15M
std::optional<seconds> read_duration(std::string_view text) {
    const bool negative = text.starts_with('-');
    if (negative || text.starts_with('+')) {
        text.remove_prefix(1);
    }
    if (!text.starts_with('P')) {
        return {};
    }
    text.remove_prefix(1);
    seconds all{0};
    while (!text.empty()) {
        if (text[0] == 'T') {
            text.remove_prefix(1);
            continue;
        }
        const std::size_t end = text.find_first_not_of("0123456789");
        if (end == 0 || end == std::string_view::npos || end > 7) {
            return {};
        }
        const int value = number<int>(text.substr(0, end)).value_or(0);
        switch (text[end]) {
        case 'W':
            all += days(7 * value);
            break;
        case 'D':
            all += days(value);
            break;
        case 'H':
            all += chrono::hours(value);
            break;
        case 'M':
            all += chrono::minutes(value);
            break;
        case 'S':
            all += seconds(value);
            break;
        default:
            return {};
        }
        text.remove_prefix(end + 1);
    }
    constexpr seconds most = days(400'000);
    all = std::min(all, most);
    return negative ? -all : all;
}

constexpr std::array<std::string_view, 7> day_codes{"SU", "MO", "TU", "WE", "TH", "FR", "SA"};
constexpr std::array<std::string_view, 7> day_names{"Sunday",   "Monday", "Tuesday", "Wednesday",
                                                    "Thursday", "Friday", "Saturday"};
constexpr std::array<std::string_view, 12> month_names{
    "January", "February", "March",     "April",   "May",      "June",
    "July",    "August",   "September", "October", "November", "December"};

struct RuleDay {
    int which = 0; // 1 is the first one in the month, and -1 the last one
    unsigned day = 0;
};

struct Rule {
    std::string unit;
    int interval = 1;
    int count = 0;
    std::string until;
    std::vector<RuleDay> days;
    std::vector<int> month_days;
    std::vector<int> months;
    int position = 0;
};

Rule read_rule(std::string_view text) {
    Rule rule;
    const auto numbers = [](std::string_view list) {
        std::vector<int> all;
        while (!list.empty() && all.size() < 31) {
            const std::size_t end = std::min(list.find(','), list.size());
            if (const auto value = number<int>(list.substr(0, end))) {
                all.push_back(std::clamp(*value, -366, 366));
            }
            list.remove_prefix(std::min(end + 1, list.size()));
        }
        return all;
    };
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(';'), text.size());
        const std::string part = upper(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
        const std::size_t equal = part.find('=');
        if (equal == std::string::npos) {
            continue;
        }
        const std::string_view name = std::string_view(part).substr(0, equal);
        std::string_view value = std::string_view(part).substr(equal + 1);
        if (name == "FREQ") {
            static constexpr std::array<std::pair<std::string_view, std::string_view>, 7> units{
                {{"SECONDLY", "second"},
                 {"MINUTELY", "minute"},
                 {"HOURLY", "hour"},
                 {"DAILY", "day"},
                 {"WEEKLY", "week"},
                 {"MONTHLY", "month"},
                 {"YEARLY", "year"}}};
            for (const auto& [code, unit] : units) {
                rule.unit = value == code ? unit : rule.unit;
            }
        } else if (name == "INTERVAL") {
            rule.interval = std::max(1, number<int>(value).value_or(1));
        } else if (name == "COUNT") {
            rule.count = std::max(0, number<int>(value).value_or(0));
        } else if (name == "UNTIL") {
            rule.until = value;
        } else if (name == "BYMONTHDAY") {
            rule.month_days = numbers(value);
        } else if (name == "BYMONTH") {
            rule.months = numbers(value);
        } else if (name == "BYSETPOS") {
            rule.position = numbers(value).empty() ? 0 : numbers(value).front();
        } else if (name == "BYDAY") {
            while (!value.empty() && rule.days.size() < 31) {
                const std::size_t comma = std::min(value.find(','), value.size());
                const std::string_view each = value.substr(0, comma);
                value.remove_prefix(std::min(comma + 1, value.size()));
                if (each.size() < 2) {
                    continue;
                }
                const auto* const code = std::ranges::find(day_codes, each.substr(each.size() - 2));
                if (code != day_codes.end()) {
                    rule.days.push_back(
                        {.which = std::clamp(
                             number<int>(each.substr(0, each.size() - 2)).value_or(0), -53, 53),
                         .day = static_cast<unsigned>(code - day_codes.begin())});
                }
            }
        }
    }
    return rule;
}

std::string list_of(const std::vector<std::string>& words) {
    std::string result;
    for (std::size_t i = 0; i < words.size(); ++i) {
        result += i == 0 ? "" : i + 1 == words.size() ? " and " : ", ";
        result += words[i];
    }
    return result;
}

std::string position_name(int position) {
    static constexpr std::array<std::string_view, 5> names{"first", "second", "third", "fourth",
                                                           "fifth"};
    if (position == -1) {
        return "last";
    }
    const int size = std::abs(position);
    std::string name = size >= 1 && size <= 5
                           ? std::string(names.at(static_cast<std::size_t>(size - 1)))
                           : std::to_string(size) + (size % 10 == 1 && size != 11   ? "st"
                                                     : size % 10 == 2 && size != 12 ? "nd"
                                                     : size % 10 == 3 && size != 13 ? "rd"
                                                                                    : "th");
    return position < 0 ? name + " to last" : name;
}

std::string amount(long long count, std::string_view unit) {
    return std::to_string(count) + " " + std::string(unit) + (count == 1 ? "" : "s");
}

std::string rule_words(const Rule& rule, const DayWords& words) {
    if (rule.unit.empty()) {
        return {};
    }
    std::set<unsigned> all_days;
    bool counted = false;
    for (const RuleDay& day : rule.days) {
        all_days.insert(day.day);
        counted = counted || day.which != 0;
    }
    const bool workdays = !counted && all_days == std::set<unsigned>{1, 2, 3, 4, 5};
    std::string text =
        rule.interval == 1 ? "Every " + rule.unit : "Every " + amount(rule.interval, rule.unit);
    if (rule.position != 0 && !rule.days.empty()) {
        std::vector<std::string> names;
        names.reserve(all_days.size());
        for (const unsigned day : all_days) {
            names.emplace_back(day_names.at(day));
        }
        text += " on the " + position_name(rule.position) + " " +
                (workdays               ? "weekday"
                 : all_days.size() == 7 ? "day"
                                        : list_of(names));
    } else if (workdays && rule.interval == 1 && (rule.unit == "week" || rule.unit == "day")) {
        text = "Every weekday";
    } else if (!rule.days.empty()) {
        std::vector<std::string> names;
        names.reserve(rule.days.size());
        for (const RuleDay& day : rule.days) {
            names.push_back((day.which == 0 ? "" : "the " + position_name(day.which) + " ") +
                            std::string(day_names.at(day.day)));
        }
        text += " on " + list_of(names);
    }
    if (!rule.month_days.empty()) {
        std::vector<std::string> names;
        names.reserve(rule.month_days.size());
        for (const int day : rule.month_days) {
            names.push_back(day > 0 ? "day " + std::to_string(day)
                                    : "the " + position_name(day) + " day");
        }
        text += " on " + list_of(names);
    }
    if (!rule.months.empty()) {
        std::vector<std::string> names;
        for (const int month : rule.months) {
            if (month >= 1 && month <= 12) {
                names.emplace_back(month_names.at(static_cast<std::size_t>(month - 1)));
            }
        }
        text += names.empty() ? "" : " in " + list_of(names);
    }
    if (rule.count > 0) {
        text += ", " + amount(rule.count, "time");
    }
    if (const auto until = read_written(rule.until)) {
        local_seconds last = until->at;
        if (until->utc) {
            last = to_local(chrono::sys_seconds(until->at.time_since_epoch()), words.zone);
        }
        text += ", until " + words.day(chrono::floor<days>(last));
    }
    return text;
}

// A time zone that the file itself explains
struct OwnZone {
    struct Part {
        local_seconds start;
        seconds offset{0};
        Rule rule;
    };
    std::vector<Part> parts;

    static std::optional<local_seconds> in_year(const Part& part, chrono::year year) {
        const auto first = chrono::floor<days>(part.start);
        const chrono::year_month_day date(first);
        if (part.rule.unit != "year") {
            return date.year() <= year ? std::optional(part.start) : std::nullopt;
        }
        if (year < date.year()) {
            return {};
        }
        const chrono::month month =
            part.rule.months.empty()
                ? date.month()
                : chrono::month(static_cast<unsigned>(std::clamp(part.rule.months[0], 1, 12)));
        local_days day = local_days(year / month / date.day());
        if (!part.rule.days.empty()) {
            const RuleDay& wanted = part.rule.days[0];
            const chrono::weekday weekday(wanted.day);
            day = wanted.which < 0 ? local_days(year / month / weekday[chrono::last]) -
                                         days(7 * (-wanted.which - 1))
                                   : local_days(year / month / weekday[1]) +
                                         days(7 * (std::max(1, wanted.which) - 1));
        }
        return day + (part.start - first);
    }

    seconds offset(local_seconds at) const {
        const chrono::year year = chrono::year_month_day(chrono::floor<days>(at)).year();
        std::optional<local_seconds> latest;
        seconds offset = parts.empty() ? seconds(0) : parts.front().offset;
        for (const Part& part : parts) {
            for (const chrono::year each : {year - chrono::years(1), year}) {
                const auto begin = in_year(part, each);
                if (begin && *begin <= at && (!latest || *begin >= *latest)) {
                    latest = begin;
                    offset = part.offset;
                }
            }
        }
        return offset;
    }
};

std::optional<seconds> read_offset(std::string_view text) { // +0100
    if (text.size() < 5) {
        return {};
    }
    const auto hour = number<int>(text.substr(1, 2));
    const auto minute = number<int>(text.substr(3, 2));
    if (!hour || !minute || (text[0] != '+' && text[0] != '-')) {
        return {};
    }
    const seconds all = chrono::hours(*hour) + chrono::minutes(*minute);
    return text[0] == '-' ? -all : all;
}

struct Moment {
    local_seconds at; // here
    bool whole_day = false;
};

struct Event {
    bool task = false;
    std::string title;
    std::string place;
    std::string text;
    std::string link;
    std::string status;
    std::optional<Moment> begin;
    std::optional<Moment> end;
    std::optional<seconds> duration;
    std::vector<std::string> people;
    std::vector<std::string> reminders;
    std::string rule;
    std::vector<std::string> except;
    std::size_t line = 0;
};

class Reader {
public:
    explicit Reader(const DayWords& words) : words_(words) {}

    Page read(std::string_view text, const std::stop_token& stop) {
        // A line that begins with a space goes on with the one before.
        std::string line;
        std::size_t number = 0;
        std::size_t begin = 0;
        // First the time zones, which can come after the events
        for (const bool zones : {true, false}) {
            std::string_view rest = text;
            number = 0;
            stack_.clear();
            line.clear();
            while (!rest.empty() && !stop.stop_requested()) {
                const std::size_t end = std::min(rest.find('\n'), rest.size());
                std::string_view part = rest.substr(0, end);
                rest.remove_prefix(std::min(end + 1, rest.size()));
                if (part.ends_with('\r')) {
                    part.remove_suffix(1);
                }
                if (part.starts_with(' ') || part.starts_with('\t')) {
                    line += part.substr(1);
                } else {
                    take(line, begin, zones);
                    line = part;
                    begin = number;
                }
                ++number;
            }
            take(line, begin, zones);
        }
        return show();
    }

private:
    void take(std::string_view line, std::size_t number, bool zones) {
        const auto property = read_property(line);
        if (!property) {
            return;
        }
        const std::string& name = property->name;
        if (name == "BEGIN") {
            if (stack_.size() < 50) {
                stack_.push_back(upper(property->value));
            }
            const std::string& kind = stack_.back();
            if (zones && kind == "VTIMEZONE") {
                zone_ = {};
                zone_name_.clear();
            } else if (zones && (kind == "STANDARD" || kind == "DAYLIGHT")) {
                zone_.parts.emplace_back();
            } else if (!zones && (kind == "VEVENT" || kind == "VTODO")) {
                ++count_;
                now_ = {.task = kind == "VTODO", .line = number};
            }
            return;
        }
        if (name == "END") {
            const std::string kind = upper(property->value);
            if (zones && kind == "VTIMEZONE" && !zone_name_.empty()) {
                std::erase_if(zone_.parts, [](const OwnZone::Part& part) {
                    return part.start == local_seconds();
                });
                zones_[zone_name_] = zone_;
            } else if (!zones && (kind == "VEVENT" || kind == "VTODO") &&
                       events_.size() < most_events) {
                events_.push_back(std::move(now_));
                now_ = {};
            }
            if (!stack_.empty()) {
                stack_.pop_back();
            }
            return;
        }
        const std::string_view inside = stack_.empty() ? std::string_view() : stack_.back();
        if (zones) {
            zone_property(inside, *property);
        } else if (inside == "VEVENT" || inside == "VTODO") {
            event_property(*property);
        } else if (inside == "VALARM" && name == "TRIGGER") {
            reminder(*property);
        } else if (inside == "VCALENDAR" && name == "X-WR-CALNAME") {
            name_ = plain(property->value);
        } else if (inside == "VCALENDAR" && name == "METHOD") {
            method_ = upper(property->value);
        }
    }

    void zone_property(std::string_view inside, const Property& property) {
        if (inside == "VTIMEZONE" && property.name == "TZID") {
            zone_name_ = property.value;
        }
        if ((inside != "STANDARD" && inside != "DAYLIGHT") || zone_.parts.empty()) {
            return;
        }
        OwnZone::Part& part = zone_.parts.back();
        if (property.name == "DTSTART") {
            if (const auto start = read_written(property.value)) {
                part.start = start->at;
            }
        } else if (property.name == "TZOFFSETTO") {
            part.offset = read_offset(property.value).value_or(seconds(0));
        } else if (property.name == "RRULE") {
            part.rule = read_rule(property.value);
        }
    }

    // As the time is here
    std::optional<Moment> moment(const Property& property) {
        const auto written = read_written(property.value);
        if (!written) {
            return {};
        }
        if (written->whole_day) {
            return Moment{.at = written->at, .whole_day = true};
        }
        if (written->utc) {
            return Moment{
                .at = to_local(chrono::sys_seconds(written->at.time_since_epoch()), words_.zone)};
        }
        const std::string_view name = property.parameter("TZID");
        if (name.empty()) {
            return Moment{.at = written->at}; // the same hour everywhere
        }
        const auto known = known_.try_emplace(std::string(name), nullptr);
        if (known.second) {
            // Some names have the name of a program before them.
            std::string_view rest = name;
            while (known.first->second == nullptr && !rest.empty()) {
                known.first->second = find_zone(rest);
                const std::size_t slash = rest.find('/');
                rest =
                    slash == std::string_view::npos ? std::string_view() : rest.substr(slash + 1);
            }
        }
        if (const chrono::time_zone* const zone = known.first->second) {
            return Moment{
                .at = to_local(zone->to_sys(written->at, chrono::choose::earliest), words_.zone)};
        }
        if (const auto own = zones_.find(name); own != zones_.end()) {
            const seconds utc = written->at.time_since_epoch() - own->second.offset(written->at);
            return Moment{.at = to_local(chrono::sys_seconds(utc), words_.zone)};
        }
        return Moment{.at = written->at};
    }

    static std::string person(const Property& property) {
        std::string_view address = property.value;
        if (upper(address.substr(0, 7)) == "MAILTO:") {
            address.remove_prefix(7);
        }
        const std::string_view name = property.parameter("CN");
        std::string text(name.empty() ? address : name);
        if (!name.empty() && name != address && address.contains('@')) {
            text += " <" + std::string(address) + ">";
        }
        return text;
    }

    void event_property(const Property& property) {
        const std::string& name = property.name;
        if (name == "SUMMARY") {
            now_.title = plain(property.value);
        } else if (name == "LOCATION") {
            now_.place = plain(property.value);
        } else if (name == "DESCRIPTION") {
            now_.text = plain(property.value);
        } else if (name == "URL") {
            now_.link = property.value;
        } else if (name == "STATUS") {
            now_.status = upper(property.value);
        } else if (name == "DTSTART") {
            now_.begin = moment(property);
        } else if (name == "DTEND" || name == "DUE") {
            now_.end = moment(property);
        } else if (name == "DURATION") {
            now_.duration = read_duration(property.value);
        } else if (name == "RRULE") {
            now_.rule = rule_words(read_rule(property.value), words_);
        } else if (name == "EXDATE" && now_.except.size() < 100) {
            Property one = property;
            std::string_view rest = property.value;
            while (!rest.empty() && now_.except.size() < 100) {
                const std::size_t end = std::min(rest.find(','), rest.size());
                one.value = rest.substr(0, end);
                rest.remove_prefix(std::min(end + 1, rest.size()));
                if (const auto day = moment(one)) {
                    now_.except.push_back(words_.day(chrono::floor<days>(day->at)));
                }
            }
        } else if (name == "ORGANIZER" && now_.people.size() < 1000) {
            now_.people.insert(now_.people.begin(), person(property) + " (organizer)");
        } else if (name == "ATTENDEE" && now_.people.size() < 1000) {
            static constexpr std::array<std::pair<std::string_view, std::string_view>, 4> answers{
                {{"ACCEPTED", " (accepted)"},
                 {"DECLINED", " (declined)"},
                 {"TENTATIVE", " (perhaps)"},
                 {"DELEGATED", " (sends somebody else)"}}};
            std::string text = person(property);
            for (const auto& [code, words] : answers) {
                text += upper(property.parameter("PARTSTAT")) == code ? words : "";
            }
            now_.people.push_back(std::move(text));
        }
    }

    void reminder(const Property& property) {
        if (now_.reminders.size() >= 100) {
            return;
        }
        if (const auto distance = read_duration(property.value)) {
            const bool end = upper(property.parameter("RELATED")) == "END";
            const auto size = std::abs(distance->count());
            const auto [unit, length] = size % 604'800 == 0  ? std::pair("week", 604'800)
                                        : size % 86'400 == 0 ? std::pair("day", 86'400)
                                        : size % 3600 == 0   ? std::pair("hour", 3600)
                                        : size % 60 == 0     ? std::pair("minute", 60)
                                                             : std::pair("second", 1);
            now_.reminders.push_back(size == 0
                                         ? (end ? "At the end" : "At the begin")
                                         : amount(size / length, unit) +
                                               (distance->count() < 0 ? " before" : " after") +
                                               (end                     ? " the end"
                                                : distance->count() > 0 ? " the begin"
                                                                        : ""));
        } else if (const auto at = moment(property)) {
            now_.reminders.push_back(words_.moment(at->at));
        }
    }

    std::string when(const Event& event) const {
        if (!event.begin) {
            return {};
        }
        const Moment begin = *event.begin;
        std::optional<local_seconds> end;
        if (event.end) {
            end = event.end->at;
        } else if (event.duration) {
            end = begin.at + *event.duration;
        }
        const auto first = chrono::floor<days>(begin.at);
        if (begin.whole_day) {
            // The day of the end is the one after.
            const auto last = end ? chrono::floor<days>(*end) - days(1) : first;
            return words_.day(first) + (last > first ? " – " + words_.day(last) : "");
        }
        std::string text = words_.moment(begin.at);
        if (end && *end > begin.at) {
            const auto last = chrono::floor<days>(*end);
            text +=
                " – " + (last == first ? words_.time(chrono::floor<chrono::minutes>(*end - last))
                                       : words_.moment(*end));
        }
        return text;
    }

    Page show() {
        std::ranges::stable_sort(events_, [](const Event& a, const Event& b) {
            const auto key = [](const Event& event) {
                return event.begin ? event.begin->at
                       : event.end ? event.end->at
                                   : local_seconds::max();
            };
            return key(a) < key(b);
        });
        PageBuilder page(true);
        const auto paragraph = [&page](std::string_view text) {
            page.open("p");
            page.text(text);
            page.close("p");
        };
        if (!name_.empty()) {
            page.open("h1");
            page.text(name_);
            page.close("h1");
        }
        if (events_.empty()) {
            paragraph("This calendar has no events.");
        }
        if (count_ > events_.size()) {
            paragraph("The first " + std::to_string(events_.size()) + " of " +
                      std::to_string(count_) + " events show here.");
        }
        for (const Event& event : events_) {
            page.set_line(event.line);
            const bool cancelled = event.status == "CANCELLED" || method_ == "CANCEL";
            page.open("h2");
            page.open(cancelled ? "s" : "span");
            page.text(event.title.empty() ? "Without a title" : event.title);
            page.close(cancelled ? "s" : "span");
            page.close("h2");
            page.open("table", {{"data", ""}});
            const auto row = [&page](std::string_view name,
                                     const std::vector<std::string>& values) {
                if (values.empty() || values.front().empty()) {
                    return;
                }
                page.open("tr");
                page.open("td");
                page.open("b");
                page.text(name);
                page.close("b");
                page.close("td");
                page.open("td");
                for (std::size_t i = 0; i < values.size(); ++i) {
                    if (i > 0) {
                        page.open("br");
                    }
                    if (values[i].starts_with("http://") || values[i].starts_with("https://")) {
                        page.open("a", {{"href", values[i]}});
                        page.text(values[i]);
                        page.close("a");
                    } else {
                        page.text(values[i]);
                    }
                }
                page.close("td");
                page.close("tr");
            };
            row("When", {when(event)});
            if (event.task && event.end) {
                row("Due", {event.end->whole_day ? words_.day(chrono::floor<days>(event.end->at))
                                                 : words_.moment(event.end->at)});
            }
            row("Repeats", {event.rule});
            row("Not on", event.except);
            row("Where", {event.place});
            row("People", event.people);
            row("Reminders", event.reminders);
            row("Link", {event.link});
            row("Status", {cancelled                        ? "Cancelled"
                           : event.status == "TENTATIVE"    ? "Not sure yet"
                           : event.status == "COMPLETED"    ? "Done"
                           : event.status == "IN-PROCESS"   ? "In progress"
                           : event.status == "NEEDS-ACTION" ? "Open"
                                                            : ""});
            page.close("table");
            add_plain_text(page, event.text);
        }
        return page.finish();
    }

    const DayWords& words_;
    std::vector<std::string> stack_;
    std::map<std::string, OwnZone, std::less<>> zones_;
    std::map<std::string, const chrono::time_zone*> known_;
    OwnZone zone_;
    std::string zone_name_;
    std::string name_;
    std::string method_;
    std::vector<Event> events_;
    Event now_;
    std::size_t count_ = 0;
};

} // namespace

Page read_calendar(std::string_view text, const DayWords& words, const std::stop_token& stop) {
    return Reader(words).read(text, stop);
}

} // namespace ord
