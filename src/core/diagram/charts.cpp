// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "parts.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <format>
#include <map>
#include <memory>
#include <numbers>
#include <ranges>
#include <utility>

namespace ord::diagram {
namespace {

std::optional<double> number_of(std::string_view text) {
    double value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size() && std::isfinite(value)
               ? std::optional(value)
               : std::nullopt;
}

// ---------------------------------------------------------------- Gantt

using Seconds = std::chrono::sys_seconds;
using std::chrono::days;
using std::chrono::sys_days;

constexpr double day_seconds = 86'400;

// A date in the format of the chart: YYYY, MM, DD, HH, mm, ss, X and x
std::optional<Seconds> read_date(std::string_view text, std::string_view format) {
    int year = 1970;
    unsigned month = 1;
    unsigned day = 1;
    int hour = 0;
    int minute = 0;
    int second = 0;
    const auto take_number = [&text](std::size_t most, auto& value) {
        const std::string_view part = text.substr(0, most);
        const char* const begin = std::to_address(part.begin());
        const auto [end, error] = std::from_chars(begin, std::to_address(part.end()), value);
        text.remove_prefix(static_cast<std::size_t>(end - begin));
        return error == std::errc();
    };
    if (format == "X" || format == "x") {
        long long value = 0;
        if (!take_number(20, value) || !text.empty()) {
            return {};
        }
        value /= format == "x" ? 1000 : 1;
        constexpr long long most = 253'402'300'799; // the year 9999
        return std::abs(value) <= most ? std::optional(Seconds(std::chrono::seconds(value)))
                                       : std::nullopt;
    }
    while (!format.empty()) {
        bool good = true;
        if (take(format, "YYYY")) {
            good = take_number(4, year);
        } else if (take(format, "MM") || take(format, "M")) {
            good = take_number(2, month);
        } else if (take(format, "DD") || take(format, "D")) {
            good = take_number(2, day);
        } else if (take(format, "HH") || take(format, "H")) {
            good = take_number(2, hour);
        } else if (take(format, "mm")) {
            good = take_number(2, minute);
        } else if (take(format, "ss")) {
            good = take_number(2, second);
        } else {
            good = !text.empty() && text.front() == format.front();
            format.remove_prefix(1);
            if (good) {
                text.remove_prefix(1);
            }
        }
        if (!good) {
            return {};
        }
    }
    const std::chrono::year_month_day date{std::chrono::year(year), std::chrono::month(month),
                                           std::chrono::day(day)};
    if (!text.empty() || !date.ok() || year < 0 || hour < 0 || hour > 24 || minute < 0 ||
        minute > 59 || second < 0 || second > 59) {
        return {};
    }
    return sys_days(date) + std::chrono::hours(hour) + std::chrono::minutes(minute) +
           std::chrono::seconds(second);
}

// 3d, 2w, 4h …, in seconds
std::optional<double> read_duration(std::string_view text) {
    static constexpr std::array<std::pair<std::string_view, double>, 8> units{
        {{"ms", 0.001},
         {"s", 1},
         {"m", 60},
         {"h", 3600},
         {"d", day_seconds},
         {"w", 7 * day_seconds},
         {"M", 30 * day_seconds},
         {"y", 365 * day_seconds}}};
    for (const auto& [unit, seconds] : units) {
        if (text.ends_with(unit)) {
            const auto value = number_of(text.substr(0, text.size() - unit.size()));
            if (value && *value >= 0 && *value < 100'000) {
                return *value * seconds;
            }
            if (unit != "s") {
                return {};
            }
        }
    }
    return {};
}

struct Task {
    Label label;
    std::string id;
    std::size_t section = 0;
    double begin = 0; // in seconds since 1970
    double end = 0;
    bool done = false;
    bool active = false;
    bool critical = false;
    bool milestone = false;
};

class Gantt {
public:
    explicit Gantt(const MeasureText& measure) : measure_(measure), painter_(measure) {}

    Result read(const std::vector<Line>& lines) {
        for (const Line& line : lines | std::views::drop(1)) {
            if (!statement(line.text) || tasks_.size() > most_nodes) {
                return fail(line);
            }
        }
        if (tasks_.empty()) {
            return fail(lines.back());
        }
        return draw();
    }

private:
    bool statement(std::string_view text) {
        std::string_view rest = text;
        const std::string_view word = take_word(rest);
        if (word == "title") {
            title_ = read_label(rest, measure_, true, 600);
        } else if (word == "dateFormat") {
            format_ = rest;
        } else if (word == "excludes") {
            excludes_ = rest;
        } else if (word == "section") {
            sections_.push_back(read_label(rest, measure_, true, 150));
        } else if (word == "axisFormat" || word == "tickInterval" || word == "todayMarker" ||
                   word == "includes" || word == "inclusiveEndDates" || word == "topAxis" ||
                   word == "weekday" || word == "weekend" || word == "displayMode" ||
                   is_extra(text)) {
            return true;
        } else {
            return task(text);
        }
        return true;
    }

    bool is_free(double time) const {
        const sys_days day(days(static_cast<int>(std::floor(time / day_seconds))));
        const std::chrono::weekday weekday(day);
        static constexpr std::array names{"sunday",   "monday", "tuesday", "wednesday",
                                          "thursday", "friday", "saturday"};
        return (excludes_.contains("weekends") &&
                (weekday == std::chrono::Saturday || weekday == std::chrono::Sunday)) ||
               excludes_.contains(names.at(weekday.c_encoding())) ||
               excludes_.contains(std::format("{:%F}", day));
    }

    // Days that are left out make a task longer.
    double after(double begin, double duration) const {
        if (excludes_.empty() || duration > 3000 * day_seconds) {
            return begin + duration;
        }
        double end = begin;
        for (int i = 0; duration > 0 && i < 10'000; ++i) {
            const double part = std::min(duration, day_seconds);
            if (!is_free(end)) {
                duration -= part;
                end += part;
            } else {
                end += day_seconds;
            }
        }
        return end;
    }

    // Name :tags, id, begin, end
    bool task(std::string_view text) {
        const std::size_t colon = text.find(':');
        if (colon == std::string_view::npos) {
            return false;
        }
        if (sections_.empty()) {
            sections_.emplace_back();
        }
        Task made{.label = read_label(text.substr(0, colon), measure_, false, 400),
                  .section = sections_.size() - 1};
        std::vector<std::string_view> parts;
        for (const auto part : text.substr(colon + 1) | std::views::split(',')) {
            const std::string_view word = trim(std::string_view(part));
            if (word == "done") {
                made.done = true;
            } else if (word == "active") {
                made.active = true;
            } else if (word == "crit") {
                made.critical = true;
            } else if (word == "milestone") {
                made.milestone = true;
            } else if (word != "vert") {
                parts.push_back(word);
            }
        }
        if (parts.empty() || parts.size() > 3) {
            return false;
        }
        if (parts.size() == 3) {
            made.id = parts[0];
        }
        // Without a begin, a task comes after the one before.
        made.begin = tasks_.empty() ? 0 : tasks_.back().end;
        if (parts.size() > 1) {
            const std::string_view begin = parts[parts.size() - 2];
            if (const auto found = begin_of(begin)) {
                made.begin = *found;
            } else if (parts.size() == 2 && !tasks_.empty()) {
                made.id = begin;
            } else {
                return false;
            }
        } else if (tasks_.empty()) {
            return false;
        }
        std::string_view end = parts.back();
        if (const auto duration = read_duration(end)) {
            made.end = after(made.begin, *duration);
        } else if (const auto date = read_date(end, format_)) {
            made.end = static_cast<double>(date->time_since_epoch().count());
        } else if (take(end, "until ")) {
            const auto found = ids_.find(std::string(trim(end)));
            if (found == ids_.end()) {
                return false;
            }
            made.end = tasks_[found->second].begin;
        } else {
            return false;
        }
        made.end = std::max(made.end, made.begin);
        if (!made.id.empty()) {
            ids_[made.id] = tasks_.size();
        }
        tasks_.push_back(std::move(made));
        return true;
    }

    std::optional<double> begin_of(std::string_view text) const {
        if (take(text, "after ")) {
            std::optional<double> latest;
            while (!text.empty()) {
                const auto found = ids_.find(std::string(take_word(text)));
                if (found == ids_.end()) {
                    return {};
                }
                latest =
                    std::max(latest.value_or(tasks_[found->second].end), tasks_[found->second].end);
            }
            return latest;
        }
        const auto date = read_date(text, format_);
        return date ? std::optional(static_cast<double>(date->time_since_epoch().count()))
                    : std::nullopt;
    }

    Result draw() {
        constexpr double width = 640;
        constexpr double row = 28;
        double names = 0;
        for (const Label& section : sections_) {
            names = std::max(names, section.size.width);
        }
        const double left = names > 0 ? names + 24 : 0;
        const double top = title_.lines.empty() ? 0 : title_.size.height + 14;
        double begin = tasks_.front().begin;
        double end = tasks_.front().end;
        for (const Task& task : tasks_) {
            begin = std::min(begin, task.begin);
            end = std::max(end, task.end);
        }
        end = std::max(end, begin + 1);
        const auto x = [&](double time) { return left + ((time - begin) / (end - begin) * width); };
        const double bottom = top + (row * static_cast<double>(tasks_.size()));
        painter_.label(title_, {.x = (left + width) / 2, .y = title_.size.height / 2});
        // The areas of the sections
        for (std::size_t i = 0; i < tasks_.size();) {
            std::size_t next = i;
            while (next < tasks_.size() && tasks_[next].section == tasks_[i].section) {
                ++next;
            }
            const double from = top + (row * static_cast<double>(i));
            const double to = top + (row * static_cast<double>(next));
            if (tasks_[i].section % 2 == 0) {
                painter_.rectangle({.x = (left + width) / 2, .y = (from + to) / 2},
                                   {.width = left + width, .height = to - from}, 6,
                                   DiagramColor::Group, DiagramColor::None);
            }
            painter_.label(sections_[tasks_[i].section], {.x = 10, .y = (from + to) / 2},
                           DiagramColor::Text, Diagram::Align::Left);
            i = next;
        }
        draw_axis(begin, end, top, bottom, x);
        double right = left + width;
        for (std::size_t i = 0; i < tasks_.size(); ++i) {
            const Task& task = tasks_[i];
            const double y = top + (row * (static_cast<double>(i) + 0.5));
            const double a = x(task.begin);
            const double b = std::max(a + 3, x(task.end));
            const DiagramColor stroke = task.critical ? DiagramColor::Danger : DiagramColor::Border;
            double outside = b;
            if (task.milestone) {
                const double middle = (x(task.begin) + x(task.end)) / 2;
                painter_.shape({{middle, y - 9}, {middle + 9, y}, {middle, y + 9}, {middle - 9, y}},
                               DiagramColor::Accent, stroke);
                outside = middle + 9;
            } else {
                painter_.rectangle({.x = (a + b) / 2, .y = y}, {.width = b - a, .height = row - 8},
                                   6,
                                   task.active ? DiagramColor::Note
                                   : task.done ? DiagramColor::Paper
                                               : DiagramColor::Node,
                                   stroke);
            }
            const DiagramColor color = task.done ? DiagramColor::Muted : DiagramColor::Text;
            if (!task.milestone && task.label.size.width + 12 < b - a) {
                painter_.label(task.label, {.x = (a + b) / 2, .y = y}, color);
            } else {
                painter_.label(task.label, {.x = outside + 6, .y = y}, color, Diagram::Align::Left);
                right = std::max(right, outside + 6 + task.label.size.width);
            }
        }
        return painter_.finish({.width = right, .height = bottom + 26});
    }

    template <typename X>
    void draw_axis(double begin, double end, double top, double bottom, const X& x) {
        static constexpr std::array steps{60.0,
                                          300.0,
                                          900.0,
                                          3600.0,
                                          3 * 3600.0,
                                          6 * 3600.0,
                                          12 * 3600.0,
                                          day_seconds,
                                          2 * day_seconds,
                                          7 * day_seconds,
                                          14 * day_seconds,
                                          30 * day_seconds,
                                          91 * day_seconds,
                                          182 * day_seconds,
                                          365 * day_seconds};
        double step = steps.back();
        for (const double each : steps | std::views::reverse) {
            if ((end - begin) / each <= 8) {
                step = each;
            }
        }
        while ((end - begin) / step > 8) {
            step *= 2;
        }
        // Weeks begin on a Monday, and 1970 on a Thursday.
        const double first =
            step == 7 * day_seconds || step == 14 * day_seconds ? 4 * day_seconds : 0;
        const double from = first + (std::ceil((begin - first) / step) * step);
        for (int i = 0; from + (i * step) <= end; ++i) {
            const double time = from + (i * step);
            const Seconds at{std::chrono::seconds(static_cast<long long>(time))};
            const std::string text =
                step < day_seconds ? std::format("{:%H:%M}", at) : std::format("{:%F}", at);
            painter_.line({{x(time), top}, {x(time), bottom + 4}}, 1, false, DiagramColor::Border);
            painter_.label(read_label(text, measure_), {.x = x(time), .y = bottom + 15},
                           DiagramColor::Muted);
        }
    }

    const MeasureText& measure_;
    Painter painter_;
    Label title_;
    std::string format_ = "YYYY-MM-DD";
    std::string excludes_;
    std::vector<Label> sections_;
    std::vector<Task> tasks_;
    std::map<std::string, std::size_t> ids_;
};

} // namespace

Result read_gantt(const std::vector<Line>& lines, const MeasureText& measure) {
    return Gantt(measure).read(lines);
}

Result read_pie(const std::vector<Line>& lines, const MeasureText& measure) {
    struct Slice {
        std::string name;
        double value;
    };
    std::vector<Slice> slices;
    std::string title;
    bool shows_data = false;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        std::string_view text = lines[i].text;
        if (i == 0) {
            take_word(text);
        }
        if (starts_with_word(text, "showData")) {
            take_word(text);
            shows_data = true;
        }
        if (starts_with_word(text, "title")) {
            take_word(text);
            title = text;
            continue;
        }
        if (text.empty() || is_extra(text)) {
            continue;
        }
        const std::size_t colon = text.rfind(':');
        const auto value = colon == std::string_view::npos
                               ? std::nullopt
                               : number_of(trim(text.substr(colon + 1)));
        if (!value || *value < 0 || slices.size() > 100) {
            return fail(lines[i]);
        }
        slices.push_back({.name = plain_label(text.substr(0, colon)), .value = *value});
    }
    double sum = 0;
    for (const Slice& slice : slices) {
        sum += slice.value;
    }
    if (sum <= 0 || !std::isfinite(sum)) {
        return fail(lines.back());
    }
    constexpr double radius = 130;
    Painter painter(measure);
    const Label head = read_label(title, measure, true, 500);
    const double top = title.empty() ? 0 : head.size.height + 14;
    const DiagramPoint center{.x = radius, .y = top + radius};
    constexpr double turn = 2 * std::numbers::pi;
    const auto on_circle = [&](double part, double distance) {
        const double angle = (part * turn) - (turn / 4);
        return DiagramPoint{.x = center.x + (std::cos(angle) * distance),
                            .y = center.y + (std::sin(angle) * distance)};
    };
    double from = 0;
    std::vector<std::pair<Label, DiagramPoint>> parts;
    for (std::size_t i = 0; i < slices.size(); ++i) {
        const double part = slices[i].value / sum;
        std::vector<DiagramPoint> outline{center};
        const int steps = std::max(2, static_cast<int>(std::ceil(part * 96)));
        for (int step = 0; step <= steps; ++step) {
            outline.push_back(on_circle(from + (part * step / steps), radius));
        }
        painter.slice(std::move(outline), i);
        if (part >= 0.04) {
            parts.emplace_back(read_label(std::format("{:.0f}%", part * 100), measure, true),
                               on_circle(from + (part / 2), radius * 0.68));
        }
        from += part;
    }
    from = 0;
    for (const Slice& slice : slices) { // lines between the slices
        if (slice.value > 0 && slice.value < sum) {
            painter.line({center, on_circle(from / sum, radius)}, 2, false, DiagramColor::Paper);
        }
        from += slice.value;
    }
    for (const auto& [label, at] : parts) {
        painter.label(label, at, DiagramColor::Paper);
    }
    double width = 2 * radius;
    double y = std::max(top, center.y - (12.0 * static_cast<double>(slices.size())));
    for (std::size_t i = 0; i < slices.size(); ++i) {
        const std::string text =
            shows_data ? std::format("{} [{}]", slices[i].name, slices[i].value) : slices[i].name;
        const Label label = read_label(text, measure, false, 260);
        const double left = (2 * radius) + 32;
        const double height = std::max(24.0, label.size.height + 6);
        painter.slice(rounded_rectangle({.x = left + 7, .y = y + (height / 2)},
                                        {.width = 14, .height = 14}, 4),
                      i);
        painter.label(label, {.x = left + 24, .y = y + (height / 2)}, DiagramColor::Text,
                      Diagram::Align::Left);
        width = std::max(width, left + 24 + label.size.width);
        y += height;
    }
    painter.label(head, {.x = width / 2, .y = head.size.height / 2});
    return painter.finish({.width = width, .height = std::max(y, center.y + radius)});
}

} // namespace ord::diagram
