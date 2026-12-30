// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "parts.h"

#include <algorithm>
#include <map>
#include <ranges>
#include <utility>

namespace ord::diagram {
namespace {

enum class Form : std::uint8_t { State, Start, End, Choice, Bar, Note };

struct State {
    std::string text;
    Form form = Form::State;
};

class States {
public:
    explicit States(const MeasureText& measure) : painter_(measure) {}

    Result read(const std::vector<Line>& lines) {
        for (const Line& line : lines | std::views::drop(1)) {
            std::string_view text = line.text;
            if (text.ends_with(';')) {
                text = trim(text.substr(0, text.size() - 1));
            }
            if (!statement(text) || states_.size() > most_nodes || edges_.size() > most_edges) {
                return fail(line);
            }
        }
        if (!groups_.empty() || note_) {
            return fail(lines.back());
        }
        return draw();
    }

private:
    int add(std::string text, Form form) {
        states_.push_back({.text = std::move(text), .form = form});
        places_.push_back({.parent = groups_.empty() ? -1 : groups_.back()});
        return static_cast<int>(states_.size()) - 1;
    }

    int state(std::string_view id) {
        id = trim(id.substr(0, id.find(":::")));
        const auto [found, fresh] = ids_.try_emplace(std::string(id), 0);
        if (fresh) {
            found->second = add(std::string(id), Form::State);
        }
        return found->second;
    }

    // [*] is one start and one end in each group.
    int end_of_edge(std::string_view id, bool start) {
        id = trim(id);
        if (id.starts_with("[*]")) {
            const int group = groups_.empty() ? -1 : groups_.back();
            const auto [found, fresh] = ends_.try_emplace(std::pair(group, start), 0);
            if (fresh) {
                found->second = add("", start ? Form::Start : Form::End);
            }
            return found->second;
        }
        if (const std::size_t mark = id.find("<<"); mark != std::string_view::npos) {
            const int made = state(id.substr(0, mark));
            set_form(made, id.substr(mark));
            return made;
        }
        return state(id);
    }

    void set_form(int state, std::string_view mark) {
        State& at = states_[static_cast<std::size_t>(state)];
        if (mark.contains("choice")) {
            at.form = Form::Choice;
        } else if (mark.contains("fork") || mark.contains("join")) {
            at.form = Form::Bar;
        }
    }

    void link(int from, int to, std::string_view text, bool note = false) {
        edges_.push_back({.from = from, .to = to});
        texts_.push_back(read_label(text, painter_.measure()));
        if (!texts_.back().lines.empty()) {
            edges_.back().label = {.width = texts_.back().size.width + 12,
                                   .height = texts_.back().size.height + 4};
        }
        dashed_.push_back(note);
    }

    bool statement(std::string_view text) {
        if (note_) {
            if (text == "end note") {
                states_[static_cast<std::size_t>(*note_)].text = std::exchange(note_text_, {});
                note_.reset();
            } else {
                note_text_ += note_text_.empty() ? "" : "<br>";
                note_text_ += text;
            }
            return true;
        }
        if (text == "}") {
            if (groups_.empty()) {
                return false;
            }
            groups_.pop_back();
            return true;
        }
        if (text.empty() || text == "--" || is_extra(text) || text.starts_with("class ") ||
            text.starts_with("hide empty") || text.starts_with("scale ")) {
            return true;
        }
        std::string_view rest = text;
        const std::string_view word = take_word(rest);
        if (word == "direction") {
            const auto direction = direction_of(rest);
            if (direction) {
                (groups_.empty() ? direction_
                                 : places_[static_cast<std::size_t>(groups_.back())].direction) =
                    *direction;
            }
            return direction.has_value();
        }
        if (word == "note" || word == "Note") {
            return note(rest);
        }
        if (word == "state") {
            return declare(rest);
        }
        if (const std::size_t arrow = text.find("-->"); arrow != std::string_view::npos) {
            std::string_view to = text.substr(arrow + 3);
            std::string_view label;
            // The colon of ::: belongs to the name.
            std::size_t colon = to.find(':');
            if (colon != std::string_view::npos && to.substr(colon).starts_with(":::")) {
                colon = to.find(':', colon + 3);
            }
            if (colon != std::string_view::npos) {
                label = to.substr(colon + 1);
                to = to.substr(0, colon);
            }
            const std::string_view from = trim(text.substr(0, arrow));
            if (from.empty() || trim(to).empty()) {
                return false;
            }
            const int a = end_of_edge(from, true);
            link(a, end_of_edge(to, false), label);
            return true;
        }
        if (const std::size_t colon = text.find(':');
            colon != std::string_view::npos && !text.substr(colon).starts_with(":::")) {
            const std::size_t index = static_cast<std::size_t>(state(text.substr(0, colon)));
            std::string& now = states_[index].text;
            const std::string more(trim(text.substr(colon + 1)));
            now = described_.contains(index) ? now + "<br>" + more : more;
            described_[index] = true;
            return true;
        }
        if (text.contains(' ') || text.contains('{')) {
            return false;
        }
        end_of_edge(text, true);
        return true;
    }

    bool declare(std::string_view text) {
        const bool opens = text.ends_with('{');
        if (opens) {
            text = trim(text.substr(0, text.size() - 1));
        }
        std::string name;
        if (const std::size_t as = text.find(" as "); as != std::string_view::npos) {
            name = plain_label(text.substr(0, as));
            text = trim(text.substr(as + 4));
        }
        if (text.empty()) {
            return false;
        }
        const int made = end_of_edge(text, true);
        const auto index = static_cast<std::size_t>(made);
        if (!name.empty()) {
            states_[index].text = name;
        }
        if (opens) {
            if (groups_.size() > 30 || std::ranges::contains(groups_, made)) {
                return false;
            }
            if (!places_[index].group) {
                places_[index].group = true;
                places_[index].parent = groups_.empty() ? -1 : groups_.back();
                places_[index].direction = direction_;
            }
            groups_.push_back(made);
        }
        return true;
    }

    // right of S : text, or lines up to "end note"
    bool note(std::string_view text) {
        if (!take(text, "right of ") && !take(text, "left of ")) {
            return false;
        }
        const std::size_t colon = text.find(':');
        const int about = state(text.substr(0, colon));
        const int made = add("", Form::Note);
        places_.back().parent = places_[static_cast<std::size_t>(about)].parent;
        link(about, made, "", true);
        if (colon == std::string_view::npos) {
            note_ = made;
        } else {
            states_.back().text = trim(text.substr(colon + 1));
        }
        return true;
    }

    Result draw() {
        std::vector<bool> full(states_.size(), false);
        for (const Node& place : places_) {
            if (place.parent >= 0) {
                full[static_cast<std::size_t>(place.parent)] = true;
            }
        }
        std::vector<Label> labels;
        const bool sideways = direction_ == Direction::Left || direction_ == Direction::Right;
        for (std::size_t i = 0; i < states_.size(); ++i) {
            Node& place = places_[i];
            place.group = place.group && full[i];
            labels.push_back(read_label(states_[i].text, painter_.measure(), place.group));
            const DiagramSize text = labels[i].size;
            if (place.group) {
                place.header = text.height + 4;
                place.least = text.width + 30;
                continue;
            }
            switch (states_[i].form) {
            case Form::Start:
            case Form::End:
                place.size = {.width = 18, .height = 18};
                break;
            case Form::Choice:
                place.size = {.width = 30, .height = 30};
                break;
            case Form::Bar:
                place.size = sideways ? DiagramSize{.width = 8, .height = 70}
                                      : DiagramSize{.width = 70, .height = 8};
                break;
            default:
                place.size = {.width = std::max(50.0, text.width + 28), .height = text.height + 18};
            }
        }
        const DiagramSize size = lay_out(places_, edges_, direction_);
        std::vector<std::pair<int, std::size_t>> groups;
        for (std::size_t i = 0; i < places_.size(); ++i) {
            int depth = 0;
            for (int at = places_[i].parent; at >= 0;
                 at = places_[static_cast<std::size_t>(at)].parent) {
                ++depth;
            }
            if (places_[i].group) {
                groups.emplace_back(depth, i);
            }
        }
        std::ranges::sort(groups);
        for (const auto& [depth, i] : groups) {
            const Node& place = places_[i];
            painter_.rectangle(place.center, place.size, 12, DiagramColor::Group,
                               DiagramColor::Border);
            painter_.label(
                labels[i],
                {.x = place.center.x - (place.size.width / 2) + 14,
                 .y = place.center.y - (place.size.height / 2) + 8 + (labels[i].size.height / 2)},
                DiagramColor::Muted, Diagram::Align::Left);
        }
        for (std::size_t i = 0; i < edges_.size(); ++i) {
            painter_.edge(edges_[i].points, Head::None, dashed_[i] ? Head::None : Head::Arrow, 1.4,
                          dashed_[i]);
        }
        for (std::size_t i = 0; i < edges_.size(); ++i) {
            painter_.edge_label(texts_[i], edges_[i].label_center);
        }
        for (std::size_t i = 0; i < states_.size(); ++i) {
            if (!places_[i].group) {
                draw(states_[i].form, labels[i], places_[i]);
            }
        }
        return painter_.finish(size);
    }

    void draw(Form form, const Label& label, const Node& place) {
        const DiagramPoint c = place.center;
        const double half = place.size.width / 2;
        switch (form) {
        case Form::Start:
            painter_.rectangle(c, place.size, half, DiagramColor::Edge, DiagramColor::None);
            break;
        case Form::End:
            painter_.rectangle(c, place.size, half, DiagramColor::Paper, DiagramColor::Edge);
            painter_.rectangle(c, {.width = 9, .height = 9}, 5, DiagramColor::Edge,
                               DiagramColor::None);
            break;
        case Form::Choice:
            painter_.shape(
                {{c.x, c.y - half}, {c.x + half, c.y}, {c.x, c.y + half}, {c.x - half, c.y}},
                DiagramColor::Node, DiagramColor::Border);
            break;
        case Form::Bar:
            painter_.rectangle(c, place.size, 3, DiagramColor::Edge, DiagramColor::None);
            break;
        case Form::Note:
            painter_.rectangle(c, place.size, 4, DiagramColor::Note, DiagramColor::Border);
            painter_.label(label, c);
            break;
        case Form::State:
            painter_.rectangle(c, place.size, 10, DiagramColor::Node, DiagramColor::Border);
            painter_.label(label, c);
            break;
        }
    }

    Painter painter_;
    Direction direction_ = Direction::Down;
    std::map<std::string, int> ids_;
    std::map<std::pair<int, bool>, int> ends_;
    std::map<std::size_t, bool> described_;
    std::vector<State> states_;
    std::vector<Node> places_;
    std::vector<Edge> edges_;
    std::vector<Label> texts_; // of the edges
    std::vector<bool> dashed_;
    std::vector<int> groups_; // that are open
    std::optional<int> note_; // whose lines come now
    std::string note_text_;
};

} // namespace

Result read_states(const std::vector<Line>& lines, const MeasureText& measure) {
    return States(measure).read(lines);
}

} // namespace ord::diagram
