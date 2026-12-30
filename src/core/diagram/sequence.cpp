// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "parts.h"

#include <algorithm>
#include <array>
#include <map>
#include <ranges>
#include <utility>

namespace ord::diagram {
namespace {

constexpr double box_height = 20; // more than its text
constexpr double usual_gap = 150; // between the middles of two people
constexpr double step = 16;
constexpr double bar_width = 10;
constexpr double self_width = 36;

struct Person {
    std::string id;
    Label label;
    bool drawn = false; // as a person instead of a box
    double x = 0;
};

struct Message {
    std::size_t from;
    std::size_t to;
    Label label;
    bool dashed;
    Head begin;
    Head end;
    std::string number;
    double y = 0;
};

struct Note {
    std::size_t first;
    std::size_t last;
    int side; // -1 left, 0 over, 1 right
    Label label;
    double y = 0;
};

struct Frame {
    std::string kind;
    Label label;
    std::size_t first = std::string::npos; // the people in it
    std::size_t last = 0;
    std::size_t depth = 0;
    double top = 0;
    double bottom = 0;
    std::vector<std::pair<double, Label>> parts; // else, and, option
};

struct Bar { // a person is busy
    std::size_t person;
    std::size_t level;
    double top;
    double bottom;
};

struct Arrow {
    std::string_view text;
    bool dashed;
    Head begin;
    Head end;
};
constexpr std::array<Arrow, 10> arrows{{{"<<-->>", true, Head::Arrow, Head::Arrow},
                                        {"<<->>", false, Head::Arrow, Head::Arrow},
                                        {"-->>", true, Head::None, Head::Arrow},
                                        {"->>", false, Head::None, Head::Arrow},
                                        {"--x", true, Head::None, Head::Cross},
                                        {"-x", false, Head::None, Head::Cross},
                                        {"--)", true, Head::None, Head::OpenArrow},
                                        {"-)", false, Head::None, Head::OpenArrow},
                                        {"-->", true, Head::None, Head::None},
                                        {"->", false, Head::None, Head::None}}};

class Sequence {
public:
    explicit Sequence(const MeasureText& measure) : measure_(measure), painter_(measure) {}

    Result read(const std::vector<Line>& lines) {
        for (const Line& line : lines | std::views::drop(1)) {
            std::string_view text = line.text;
            if (text.ends_with(';')) {
                text.remove_suffix(1);
            }
            if (!statement(text) || people_.size() > 60 || messages_.size() > most_edges ||
                notes_.size() > most_edges || frames_.size() > most_edges) {
                return fail(line);
            }
        }
        if (!open_.empty()) {
            return fail(lines.back());
        }
        for (std::size_t i = 0; i < people_.size(); ++i) {
            while (!busy_[i].empty()) {
                end_bar(i, y_);
            }
        }
        return draw();
    }

private:
    std::size_t person(std::string_view id) {
        id = trim(id);
        const auto [found, fresh] = ids_.try_emplace(std::string(id), people_.size());
        if (fresh) {
            people_.push_back(
                {.id = std::string(id), .label = read_label(id, measure_, true, 160)});
            busy_.emplace_back();
        }
        return found->second;
    }

    // Frames reach around the people that are used in them.
    void use(std::size_t a, std::size_t b) {
        for (const std::size_t i : open_) {
            frames_[i].first = std::min({frames_[i].first, a, b});
            frames_[i].last = std::max({frames_[i].last, a, b});
        }
    }

    void end_bar(std::size_t person, double y) {
        if (!busy_[person].empty()) {
            const double top = busy_[person].back();
            busy_[person].pop_back();
            bars_.push_back(
                {.person = person, .level = busy_[person].size(), .top = top, .bottom = y});
        }
    }

    bool statement(std::string_view text) {
        std::string_view rest = text;
        std::string_view word = take_word(rest);
        if (word == "create") {
            word = take_word(rest);
        }
        if (word == "participant" || word == "actor") {
            return declare(rest, word == "actor");
        }
        if (word == "autonumber") {
            number_ = rest == "off" ? 0 : 1;
            return true;
        }
        if (word == "activate" || word == "deactivate") {
            const std::size_t who = person(rest);
            if (word == "activate") {
                busy_[who].push_back(y_);
            } else {
                end_bar(who, y_);
            }
            return true;
        }
        if (word == "Note" || word == "note") {
            return note(rest);
        }
        if (word == "box") {
            open_.push_back(frames_.size());
            frames_.push_back({.kind = "box"});
            return true;
        }
        static constexpr std::array kinds{"loop", "alt", "opt", "par", "critical", "break", "rect"};
        if (std::ranges::contains(kinds, word)) {
            begin_frame(word, rest);
            return open_.size() < 30;
        }
        if (word == "else" || word == "and" || word == "option") {
            if (open_.empty()) {
                return false;
            }
            Label label = read_label(rest.empty() ? "" : "[" + std::string(rest) + "]", measure_);
            y_ += step;
            const double height = label.size.height;
            frames_[open_.back()].parts.emplace_back(y_, std::move(label));
            y_ += height + 4;
            return true;
        }
        if (text == "end") {
            if (open_.empty()) {
                return false;
            }
            Frame& frame = frames_[open_.back()];
            if (frame.kind != "box") {
                y_ += step;
                frame.bottom = y_;
            }
            open_.pop_back();
            return true;
        }
        if (word == "title" || word == "title:") {
            title_ = read_label(rest, measure_, true, 600);
            return true;
        }
        if (word == "destroy" || word == "links" || is_extra(text) || word == "link") {
            return true;
        }
        return message(text);
    }

    bool declare(std::string_view text, bool drawn) {
        std::string_view id = text;
        std::string_view name;
        if (const std::size_t as = text.find(" as "); as != std::string_view::npos) {
            id = text.substr(0, as);
            name = text.substr(as + 4);
        }
        if (const std::size_t settings = id.find("@{"); settings != std::string_view::npos) {
            id = id.substr(0, settings);
        }
        if (trim(id).empty()) {
            return false;
        }
        const std::size_t who = person(id);
        people_[who].drawn = drawn;
        if (!name.empty()) {
            people_[who].label = read_label(name, measure_, true, 160);
        }
        return true;
    }

    bool note(std::string_view text) {
        const std::size_t colon = text.find(':');
        if (colon == std::string_view::npos) {
            return false;
        }
        std::string_view who = trim(text.substr(0, colon));
        int side = 0;
        if (take(who, "left of ")) {
            side = -1;
        } else if (take(who, "right of ")) {
            side = 1;
        } else if (!take(who, "over ")) {
            return false;
        }
        const std::size_t comma = who.find(',');
        const std::size_t a = person(who.substr(0, comma));
        const std::size_t b = comma == std::string_view::npos ? a : person(who.substr(comma + 1));
        use(a, b);
        y_ += step;
        notes_.push_back({.first = std::min(a, b),
                          .last = std::max(a, b),
                          .side = side,
                          .label = read_label(text.substr(colon + 1), measure_),
                          .y = y_});
        y_ += notes_.back().label.size.height + 14;
        return true;
    }

    void begin_frame(std::string_view kind, std::string_view text) {
        const bool plain = kind == "rect"; // Its text is a color.
        y_ += step;
        open_.push_back(frames_.size());
        frames_.push_back(
            {.kind = std::string(kind),
             .label =
                 read_label(plain || text.empty() ? "" : "[" + std::string(text) + "]", measure_),
             .depth = open_.size(),
             .top = y_});
        y_ += plain ? 0 : std::max(measure_(kind, true).height, frames_.back().label.size.height);
    }

    bool message(std::string_view text) {
        // The arrow that comes first, and the longest one there
        const Arrow* best = nullptr;
        std::size_t at = std::string_view::npos;
        const std::string_view names = text.substr(0, text.find(':'));
        for (const Arrow& arrow : arrows) {
            const std::size_t found = names.find(arrow.text, 1);
            if (found < at) {
                at = found;
                best = &arrow;
            }
        }
        if (best == nullptr) {
            return false;
        }
        std::string_view to = trim(names.substr(at + best->text.size()));
        const bool begins = take(to, "+");
        const bool ends = !begins && take(to, "-");
        const std::string_view from = trim(names.substr(0, at));
        if (trim(to).empty() || from.empty()) {
            return false;
        }
        const std::size_t a = person(from);
        const std::size_t b = person(to);
        use(a, b);
        Message made{.from = a,
                     .to = b,
                     .label = read_label(
                         names.size() < text.size() ? text.substr(names.size() + 1) : "", measure_),
                     .dashed = best->dashed,
                     .begin = best->begin,
                     .end = best->end,
                     .number = number_ > 0 ? std::to_string(number_++) : ""};
        y_ += step + std::max(made.label.size.height, 10.0) + 4;
        made.y = y_;
        messages_.push_back(std::move(made));
        if (a == b) {
            y_ += 22;
        }
        if (begins) {
            busy_[b].push_back(messages_.back().y);
        }
        if (ends) {
            end_bar(a, messages_.back().y);
        }
        return true;
    }

    void place_people() {
        if (people_.empty()) {
            return;
        }
        std::vector<double> gaps(people_.size(), 0); // before each one
        const auto need = [&](std::size_t from, std::size_t to, double width) {
            double now = 0;
            for (std::size_t i = from + 1; i <= to; ++i) {
                now += gaps[i];
            }
            if (now < width) {
                gaps[to] += width - now;
            }
        };
        for (std::size_t i = 1; i < people_.size(); ++i) {
            gaps[i] = std::max(
                usual_gap,
                ((people_[i - 1].label.size.width + people_[i].label.size.width) / 2) + 60);
        }
        for (const std::size_t distance : std::views::iota(0UZ, people_.size())) {
            for (const Message& message : messages_) {
                const auto [a, b] = std::minmax(message.from, message.to);
                if (b - a != distance) {
                    continue;
                }
                if (distance > 0) {
                    need(a, b, message.label.size.width + 40);
                } else if (a + 1 < people_.size()) {
                    need(a, a + 1, std::max(self_width, message.label.size.width) + 40);
                }
            }
        }
        for (const Note& note : notes_) {
            const double width = note.label.size.width + 50;
            if (note.side > 0 && note.last + 1 < people_.size()) {
                need(note.last, note.last + 1, width);
            } else if (note.side < 0 && note.first > 0) {
                need(note.first - 1, note.first, width);
            }
        }
        double x = people_.front().label.size.width / 2;
        for (std::size_t i = 0; i < people_.size(); ++i) {
            x += gaps[i];
            people_[i].x = x;
        }
    }

    void draw_person(const Person& person, double y, double height) {
        if (!person.drawn) {
            painter_.rectangle({.x = person.x, .y = y + (height / 2)},
                               {.width = person.label.size.width + 32, .height = height}, 8,
                               DiagramColor::Node, DiagramColor::Border);
            painter_.label(person.label, {.x = person.x, .y = y + (height / 2)});
            return;
        }
        const double foot = y + height - person.label.size.height - 4;
        const double head = foot - 34;
        painter_.rectangle({.x = person.x, .y = head}, {.width = 12, .height = 12}, 6,
                           DiagramColor::Node, DiagramColor::Edge);
        painter_.line({{person.x, head + 6}, {person.x, head + 20}});
        painter_.line({{person.x - 10, head + 11}, {person.x + 10, head + 11}});
        painter_.line({{person.x - 8, foot}, {person.x, head + 20}, {person.x + 8, foot}});
        painter_.label(person.label,
                       {.x = person.x, .y = y + height - (person.label.size.height / 2)});
    }

    void draw_frame(const Frame& frame, double head) {
        if (frame.kind == "box" || frame.first == std::string::npos) {
            return;
        }
        const double around = 46 - (4 * static_cast<double>(std::min<std::size_t>(frame.depth, 8)));
        const double left = people_[frame.first].x - around;
        const double right =
            std::max(people_[frame.last].x + around, left + frame.label.size.width + 80);
        const double top = head + frame.top;
        const double bottom = head + frame.bottom;
        const DiagramPoint center{.x = (left + right) / 2, .y = (top + bottom) / 2};
        const DiagramSize size{.width = right - left, .height = bottom - top};
        if (frame.kind == "rect") {
            painter_.rectangle(center, size, 8, DiagramColor::Group, DiagramColor::None);
            return;
        }
        painter_.rectangle(center, size, 8, DiagramColor::None, DiagramColor::Border);
        const Label kind = read_label(frame.kind, measure_, true);
        painter_.label(kind, {.x = left + 8, .y = top + 4 + (kind.size.height / 2)},
                       DiagramColor::Accent, Diagram::Align::Left);
        painter_.label(
            frame.label,
            {.x = left + kind.size.width + 16, .y = top + 4 + (frame.label.size.height / 2)},
            DiagramColor::Muted, Diagram::Align::Left);
        for (const auto& [y, label] : frame.parts) {
            painter_.line({{left, head + y}, {right, head + y}}, 1.2, true, DiagramColor::Border);
            painter_.label(label, {.x = left + 8, .y = head + y + 4 + (label.size.height / 2)},
                           DiagramColor::Muted, Diagram::Align::Left);
        }
    }

    void draw_message(const Message& message, double head) {
        const double y = head + message.y;
        const Person& from = people_[message.from];
        const Person& to = people_[message.to];
        const auto edge = [&](std::size_t person, int side) { // a busy person is wider
            const auto levels = std::ranges::count_if(bars_, [&](const Bar& bar) {
                return bar.person == person && bar.top <= message.y && bar.bottom >= message.y;
            });
            return levels == 0 ? 0.0 : side * bar_width / 2;
        };
        if (message.from == message.to) {
            const double x = from.x + edge(message.from, 1);
            painter_.edge({{x, y}, {x + self_width, y}, {x + self_width, y + 18}, {x, y + 18}},
                          message.begin, message.end, 1.4, message.dashed);
            painter_.label(message.label,
                           {.x = x + 6, .y = y - 4 - (message.label.size.height / 2)},
                           DiagramColor::Text, Diagram::Align::Left);
        } else {
            const int side = to.x > from.x ? 1 : -1;
            const double a = from.x + edge(message.from, side);
            const double b = to.x + edge(message.to, -side);
            painter_.edge({{a, y}, {b, y}}, message.begin, message.end, 1.4, message.dashed);
            painter_.label(message.label, {.x = (from.x + to.x) / 2,
                                           .y = y - 4 - (message.label.size.height / 2)});
        }
        if (!message.number.empty()) {
            const Label number = read_label(message.number, measure_, true);
            painter_.rectangle({.x = from.x, .y = y},
                               {.width = std::max(18.0, number.size.width + 8), .height = 18}, 9,
                               DiagramColor::Paper, DiagramColor::Edge);
            painter_.label(number, {.x = from.x, .y = y}, DiagramColor::Muted);
        }
    }

    Result draw() {
        place_people();
        double tallest = 0;
        for (const Person& person : people_) {
            tallest =
                std::max(tallest, person.label.size.height + (person.drawn ? 46 : box_height));
        }
        const double title = title_.lines.empty() ? 0 : title_.size.height + 14;
        const double head = title + tallest;
        const double foot = head + y_ + step;
        double right = 0;
        for (const Person& person : people_) {
            right = std::max(right, person.x + (person.label.size.width / 2) + 16);
        }
        painter_.label(title_, {.x = right / 2, .y = title_.size.height / 2});
        for (const Frame& frame : frames_) {
            if (frame.kind == "rect") {
                draw_frame(frame, head);
            }
        }
        for (const Person& person : people_) {
            painter_.line({{person.x, head}, {person.x, foot}}, 1, true, DiagramColor::Border);
        }
        for (const Bar& bar : bars_) {
            const double top = head + bar.top;
            const double bottom = std::max(top + 6, head + bar.bottom);
            painter_.rectangle({.x = people_[bar.person].x + (static_cast<double>(bar.level) * 4),
                                .y = (top + bottom) / 2},
                               {.width = bar_width, .height = bottom - top}, 2, DiagramColor::Node,
                               DiagramColor::Edge);
        }
        for (const Frame& frame : frames_) {
            if (frame.kind != "rect") {
                draw_frame(frame, head);
            }
        }
        for (const Message& message : messages_) {
            draw_message(message, head);
        }
        for (const Note& note : notes_) {
            double width = note.label.size.width + 20;
            double x = (people_[note.first].x + people_[note.last].x) / 2;
            if (note.side == 0) {
                width = std::max(width, people_[note.last].x - people_[note.first].x + 40);
            } else {
                x += note.side * ((width / 2) + 12);
            }
            const double height = note.label.size.height + 12;
            const DiagramPoint center{.x = x, .y = head + note.y + (height / 2)};
            painter_.rectangle(center, {.width = width, .height = height}, 4, DiagramColor::Note,
                               DiagramColor::Border);
            painter_.label(note.label, center);
        }
        for (const Person& person : people_) {
            draw_person(person, title, tallest);
            draw_person(person, foot, tallest);
        }
        return painter_.finish({.width = right, .height = foot + tallest});
    }

    const MeasureText& measure_;
    Painter painter_;
    Label title_;
    std::map<std::string, std::size_t> ids_;
    std::vector<Person> people_;
    std::vector<Message> messages_;
    std::vector<Note> notes_;
    std::vector<Frame> frames_;
    std::vector<std::size_t> open_;
    std::vector<std::vector<double>> busy_; // where the bars of each person begin
    std::vector<Bar> bars_;
    int number_ = 0;
    double y_ = 0; // from the feet of the boxes
};

} // namespace

Result read_sequence(const std::vector<Line>& lines, const MeasureText& measure) {
    return Sequence(measure).read(lines);
}

} // namespace ord::diagram
