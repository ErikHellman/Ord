// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "graph.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <ranges>
#include <set>
#include <utility>

namespace ord::diagram {
namespace {

constexpr double rank_gap = 44;
constexpr double node_gap = 34;
constexpr double line_gap = 18; // around an edge that passes other nodes
constexpr double group_margin = 18;
constexpr int sweeps = 12;
constexpr int curve_steps = 12;
constexpr std::size_t most_items = 20'000; // After that, long edges go straight.

// In a level, the ranks go down. The other directions are turned at the end.
struct Item {
    double width = 0;
    double height = 0;
    int node = -1; // or -1 for a point of an edge
    int rank = 0;
    double x = 0;
    std::vector<int> above;
    std::vector<int> below;
};

struct Link { // an edge between nodes of the same level
    int edge = 0;
    int from = 0;
    int to = 0;
    bool turned = false;
    std::vector<int> chain; // items between
    int label = -1;         // the item for the label
};

class Level {
public:
    Level(std::vector<Item> items, std::vector<Link> links, const std::vector<Edge>& edges,
          bool sideways)
        : items_(std::move(items)), links_(std::move(links)), edges_(edges), sideways_(sideways) {}

    void run() {
        break_cycles();
        find_ranks();
        add_points();
        find_order();
        find_places();
    }

    const std::vector<Item>& items() const { return items_; }
    const std::vector<Link>& links() const { return links_; }
    double width() const { return width_; }
    double height() const { return ranks_.empty() ? 0 : tops_.back() - rank_gap; }
    double middle(int rank) const {
        const auto at = static_cast<std::size_t>(rank);
        return (tops_[at] + tops_[at + 1] - rank_gap) / 2;
    }

private:
    static std::size_t index(int value) { return static_cast<std::size_t>(value); }

    // Without recursion, because a chain can have hundreds of nodes
    void break_cycles() {
        std::vector<std::vector<int>> out(items_.size());
        for (std::size_t i = 0; i < links_.size(); ++i) {
            out[index(links_[i].from)].push_back(static_cast<int>(i));
        }
        std::vector<int> state(items_.size(), 0); // 1 while its edges are followed
        for (std::size_t root = 0; root < items_.size(); ++root) {
            if (state[root] != 0) {
                continue;
            }
            std::vector<std::pair<int, std::size_t>> stack{{static_cast<int>(root), 0}};
            state[root] = 1;
            while (!stack.empty()) {
                const int node = stack.back().first;
                if (stack.back().second == out[index(node)].size()) {
                    state[index(node)] = 2;
                    stack.pop_back();
                    continue;
                }
                Link& link = links_[index(out[index(node)][stack.back().second++])];
                int& next = state[index(link.to)];
                if (next == 1) {
                    link.turned = true;
                } else if (next == 0) {
                    next = 1;
                    stack.emplace_back(link.to, 0);
                }
            }
        }
        for (Link& link : links_) {
            if (link.turned) {
                std::swap(link.from, link.to);
            }
        }
    }

    int least_length(const Link& link) const {
        const Edge& edge = edges_[index(link.edge)];
        return std::max(edge.length, edge.label.width > 0 || link.label == -2 ? 2 : 1);
    }

    void find_ranks() {
        // A second edge between two nodes takes its own way.
        std::set<std::pair<int, int>> pairs;
        for (Link& link : links_) {
            if (!pairs.insert(std::minmax(link.from, link.to)).second) {
                link.label = -2;
            }
        }
        std::vector<int> open(items_.size(), 0);
        std::vector<std::vector<std::size_t>> out(items_.size());
        for (std::size_t i = 0; i < links_.size(); ++i) {
            ++open[index(links_[i].to)];
            out[index(links_[i].from)].push_back(i);
        }
        std::vector<int> order;
        for (std::size_t i = 0; i < items_.size(); ++i) {
            if (open[i] == 0) {
                order.push_back(static_cast<int>(i));
            }
        }
        for (std::size_t at = 0; at < order.size(); ++at) {
            const int node = order[at];
            for (const std::size_t i : out[index(node)]) {
                Item& to = items_[index(links_[i].to)];
                to.rank = std::max(to.rank, items_[index(node)].rank + least_length(links_[i]));
                if (--open[index(links_[i].to)] == 0) {
                    order.push_back(links_[i].to);
                }
            }
        }
        // A node goes down to those that it points to.
        for (const int node : order | std::views::reverse) {
            int lowest = std::numeric_limits<int>::max();
            for (const std::size_t i : out[index(node)]) {
                lowest =
                    std::min(lowest, items_[index(links_[i].to)].rank - least_length(links_[i]));
            }
            const bool first =
                std::ranges::none_of(links_, [node](const Link& link) { return link.to == node; });
            if (first && lowest != std::numeric_limits<int>::max()) {
                items_[index(node)].rank = std::max(items_[index(node)].rank, lowest);
            }
        }
    }

    void add_points() {
        for (Link& link : links_) {
            const int first = items_[index(link.from)].rank;
            const int last = items_[index(link.to)].rank;
            const DiagramSize label = edges_[index(link.edge)].label;
            link.label = -1;
            int before = link.from;
            for (int rank = first + 1; rank < last && items_.size() < most_items; ++rank) {
                Item point{.rank = rank, .above = {before}};
                const int now = static_cast<int>(items_.size());
                if (label.width > 0 && rank == (first + last) / 2) {
                    point.width = sideways_ ? label.height : label.width;
                    point.height = sideways_ ? label.width : label.height;
                    link.label = now;
                }
                items_[index(before)].below.push_back(now);
                items_.push_back(std::move(point));
                link.chain.push_back(now);
                before = now;
            }
            items_[index(before)].below.push_back(link.to);
            items_[index(link.to)].above.push_back(before);
        }
        for (const Item& item : items_) {
            if (index(item.rank) >= ranks_.size()) {
                ranks_.resize(index(item.rank) + 1);
            }
        }
        for (std::size_t i = 0; i < items_.size(); ++i) {
            ranks_[index(items_[i].rank)].push_back(static_cast<int>(i));
        }
    }

    std::size_t crossings(const std::vector<std::size_t>& place) const {
        std::size_t all = 0;
        for (const std::vector<int>& rank : ranks_) {
            std::vector<std::size_t> ends; // of the edges from the left to the right
            for (const int item : rank) {
                std::vector<std::size_t> mine;
                for (const int next : items_[index(item)].below) {
                    mine.push_back(place[index(next)]);
                }
                std::ranges::sort(mine);
                ends.insert(ends.end(), mine.begin(), mine.end());
            }
            std::vector<std::size_t> sorted;
            for (const std::size_t end : ends) {
                const auto after = std::ranges::upper_bound(sorted, end);
                all += static_cast<std::size_t>(sorted.end() - after);
                sorted.insert(after, end);
            }
        }
        return all;
    }

    void find_order() {
        std::vector<std::size_t> place(items_.size());
        const auto number = [&] {
            for (const std::vector<int>& rank : ranks_) {
                for (std::size_t i = 0; i < rank.size(); ++i) {
                    place[index(rank[i])] = i;
                }
            }
        };
        number();
        std::vector<std::vector<int>> best = ranks_;
        std::size_t fewest = crossings(place);
        for (int sweep = 0; sweep < sweeps && fewest > 0; ++sweep) {
            const bool down = sweep % 2 == 0;
            for (std::size_t i = 1; i < ranks_.size(); ++i) {
                std::vector<int>& rank = ranks_[down ? i : ranks_.size() - 1 - i];
                std::vector<std::pair<double, int>> wishes;
                for (const int item : rank) {
                    const std::vector<int>& others =
                        down ? items_[index(item)].above : items_[index(item)].below;
                    double sum = 0;
                    for (const int other : others) {
                        sum += static_cast<double>(place[index(other)]);
                    }
                    wishes.emplace_back(others.empty() ? static_cast<double>(place[index(item)])
                                                       : sum / static_cast<double>(others.size()),
                                        item);
                }
                std::ranges::stable_sort(wishes, {}, &std::pair<double, int>::first);
                std::ranges::transform(wishes, rank.begin(), &std::pair<double, int>::second);
                number();
            }
            if (const std::size_t now = crossings(place); now < fewest) {
                fewest = now;
                best = ranks_;
            }
        }
        ranks_ = std::move(best);
    }

    double distance(int left, int right) const {
        const Item& a = items_[index(left)];
        const Item& b = items_[index(right)];
        const double gap = a.node >= 0 && b.node >= 0 ? node_gap : line_gap;
        return ((a.width + b.width) / 2) + gap;
    }

    // The places closest to the wishes that keep the order and the distances
    void settle(const std::vector<int>& rank, const std::vector<double>& wishes,
                const std::vector<double>& weights) {
        struct Pool {
            double sum;
            double weight;
            std::size_t count;
            double value() const { return sum / weight; }
        };
        std::vector<Pool> pools;
        std::vector<double> offsets;
        double offset = 0;
        for (std::size_t i = 0; i < rank.size(); ++i) {
            offset += i > 0 ? distance(rank[i - 1], rank[i]) : 0;
            offsets.push_back(offset);
            pools.push_back(
                {.sum = (wishes[i] - offset) * weights[i], .weight = weights[i], .count = 1});
            while (pools.size() > 1 && pools[pools.size() - 2].value() > pools.back().value()) {
                const Pool last = pools.back();
                pools.pop_back();
                pools.back().sum += last.sum;
                pools.back().weight += last.weight;
                pools.back().count += last.count;
            }
        }
        std::size_t at = 0;
        for (const Pool& pool : pools) {
            for (std::size_t i = 0; i < pool.count; ++i, ++at) {
                items_[index(rank[at])].x = pool.value() + offsets[at];
            }
        }
    }

    void find_places() {
        for (const std::vector<int>& rank : ranks_) {
            settle(rank, std::vector<double>(rank.size(), 0), std::vector<double>(rank.size(), 1));
        }
        for (int pass = 0; pass < sweeps * 2; ++pass) {
            for (std::size_t i = 0; i < ranks_.size(); ++i) {
                const std::vector<int>& rank = ranks_[pass % 2 == 0 ? i : ranks_.size() - 1 - i];
                std::vector<double> wishes;
                std::vector<double> weights;
                for (const int item : rank) {
                    const Item& now = items_[index(item)];
                    double sum = 0;
                    double weight = 0;
                    for (const auto* others : {&now.above, &now.below}) {
                        for (const int other : *others) {
                            // A long edge is straight before anything else is.
                            const double part =
                                now.node < 0 && items_[index(other)].node < 0 ? 8 : 1;
                            sum += items_[index(other)].x * part;
                            weight += part;
                        }
                    }
                    wishes.push_back(weight > 0 ? sum / weight : now.x);
                    weights.push_back(weight > 0 ? weight : 0.1);
                }
                settle(rank, wishes, weights);
            }
        }
        double left = std::numeric_limits<double>::max();
        double right = std::numeric_limits<double>::lowest();
        for (const Item& item : items_) {
            left = std::min(left, item.x - (item.width / 2));
            right = std::max(right, item.x + (item.width / 2));
        }
        for (Item& item : items_) {
            item.x -= left;
        }
        width_ = items_.empty() ? 0 : right - left;
        double top = 0;
        for (const std::vector<int>& rank : ranks_) {
            tops_.push_back(top);
            double height = 0;
            for (const int item : rank) {
                height = std::max(height, items_[index(item)].height);
            }
            top += height + rank_gap;
        }
        tops_.push_back(top);
    }

    std::vector<Item> items_;
    std::vector<Link> links_;
    const std::vector<Edge>& edges_;
    bool sideways_;
    std::vector<std::vector<int>> ranks_;
    std::vector<double> tops_;
    double width_ = 0;
};

bool is_sideways(Direction direction) {
    return direction == Direction::Right || direction == Direction::Left;
}

// A point of a level, where ranks go down, as it is in the diagram
DiagramPoint turned(DiagramPoint point, Direction direction, double height) {
    switch (direction) {
    case Direction::Up:
        return {.x = point.x, .y = height - point.y};
    case Direction::Right:
        return {.x = point.y, .y = point.x};
    case Direction::Left:
        return {.x = height - point.y, .y = point.x};
    default:
        return point;
    }
}

class Layout {
public:
    Layout(std::vector<Node>& nodes, std::vector<Edge>& edges) : nodes_(nodes), edges_(edges) {
        children_.resize(nodes.size() + 1);
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            childrenOf(nodes[i].parent).push_back(static_cast<int>(i));
        }
        routes_.resize(edges.size());
        // Each edge belongs to the innermost group around both of its ends.
        for (std::size_t i = 0; i < edges.size(); ++i) {
            const std::vector<int> from = way(edges[i].from);
            const std::vector<int> to = way(edges[i].to);
            std::size_t same = 0;
            while (same < from.size() && same < to.size() && from[same] == to[same]) {
                ++same;
            }
            if (same < from.size() && same < to.size()) {
                const int group = same == 0 ? -1 : from[same - 1];
                level_edges_[group].push_back(
                    {.edge = static_cast<int>(i), .from = from[same], .to = to[same]});
            }
        }
    }

    DiagramSize run(Direction direction) {
        const DiagramSize size = level(-1, direction, 0);
        move(-1, {});
        for (std::size_t i = 0; i < edges_.size(); ++i) {
            finish(i);
        }
        return size;
    }

private:
    struct Route {
        int group = -2; // whose places the points have
        int from = -1;  // the nodes of that level
        int to = -1;
        Direction direction = Direction::Down;
        bool turned = false;
        std::vector<DiagramPoint> points; // between the nodes
        DiagramPoint label;
    };

    std::vector<int> way(int node) const { // from the outermost group to the node
        std::vector<int> all;
        for (; node >= 0; node = nodes_[static_cast<std::size_t>(node)].parent) {
            all.push_back(node);
        }
        std::ranges::reverse(all);
        return all;
    }

    // -1 for those without a group
    std::vector<int>& childrenOf(int group) {
        return children_[static_cast<std::size_t>(group) + 1];
    }

    DiagramSize level(int group, Direction direction, int depth) {
        const std::vector<int>& children = childrenOf(group);
        const bool sideways = is_sideways(direction);
        std::vector<Item> items;
        std::map<int, int> places;
        for (const int child : children) {
            Node& node = nodes_[static_cast<std::size_t>(child)];
            if (node.group) {
                const DiagramSize inside = level(child, node.direction, depth + 1);
                node.size = {.width = std::max(inside.width + (2 * group_margin), node.least),
                             .height = inside.height + (2 * group_margin) + node.header};
            }
            places[child] = static_cast<int>(items.size());
            items.push_back({.width = sideways ? node.size.height : node.size.width,
                             .height = sideways ? node.size.width : node.size.height,
                             .node = child});
        }
        std::vector<Link> links = level_edges_[group];
        for (Link& link : links) {
            Route& route = routes_[static_cast<std::size_t>(link.edge)];
            route = {.group = group, .from = link.from, .to = link.to, .direction = direction};
            link.from = places[link.from];
            link.to = places[link.to];
        }
        Level level(std::move(items), std::move(links), edges_, sideways);
        level.run();
        const double height = level.height();
        const auto place = [&](const Item& item) {
            return turned({.x = item.x, .y = level.middle(item.rank)}, direction, height);
        };
        for (const Item& item : level.items()) {
            if (item.node >= 0) {
                nodes_[static_cast<std::size_t>(item.node)].center = place(item);
            }
        }
        for (const Link& link : level.links()) {
            Route& route = routes_[static_cast<std::size_t>(link.edge)];
            route.turned = link.turned;
            for (const int point : link.chain) {
                route.points.push_back(place(level.items()[static_cast<std::size_t>(point)]));
            }
            if (link.label >= 0) {
                route.label = place(level.items()[static_cast<std::size_t>(link.label)]);
            }
            if (link.turned) {
                std::ranges::reverse(route.points);
            }
        }
        return sideways ? DiagramSize{.width = height, .height = level.width()}
                        : DiagramSize{.width = level.width(), .height = height};
    }

    // From places in a group to places in the diagram
    void move(int group, DiagramPoint by) {
        offsets_[group] = by;
        for (const int child : childrenOf(group)) {
            Node& node = nodes_[static_cast<std::size_t>(child)];
            node.center.x += by.x;
            node.center.y += by.y;
            if (node.group) {
                double inside = 0; // what is narrower than its title is in the middle
                for (const int each : childrenOf(child)) {
                    const Node& inner = nodes_[static_cast<std::size_t>(each)];
                    inside = std::max(inside, inner.center.x + (inner.size.width / 2));
                }
                const double left = std::max(group_margin, (node.size.width - inside) / 2);
                move(child,
                     {.x = node.center.x - (node.size.width / 2) + left,
                      .y = node.center.y - (node.size.height / 2) + node.header + group_margin});
            }
        }
    }

    // Where an edge leaves a node, in the direction of the ranks
    static DiagramPoint border(const Node& node, Direction direction, bool end) {
        const double sign =
            (direction == Direction::Down || direction == Direction::Right) == end ? 1 : -1;
        return is_sideways(direction)
                   ? DiagramPoint{.x = node.center.x + (sign * node.size.width / 2),
                                  .y = node.center.y}
                   : DiagramPoint{.x = node.center.x,
                                  .y = node.center.y + (sign * node.size.height / 2)};
    }

    static void curve(std::vector<DiagramPoint>& line, DiagramPoint to, bool sideways) {
        const DiagramPoint from = line.back();
        const DiagramPoint a = sideways ? DiagramPoint{.x = (from.x + to.x) / 2, .y = from.y}
                                        : DiagramPoint{.x = from.x, .y = (from.y + to.y) / 2};
        const DiagramPoint b = sideways ? DiagramPoint{.x = (from.x + to.x) / 2, .y = to.y}
                                        : DiagramPoint{.x = to.x, .y = (from.y + to.y) / 2};
        const bool straight =
            sideways ? std::abs(from.y - to.y) < 0.5 : std::abs(from.x - to.x) < 0.5;
        for (int i = straight ? curve_steps : 1; i <= curve_steps; ++i) {
            const double t = static_cast<double>(i) / curve_steps;
            const double u = 1 - t;
            const auto mix = [&](double p, double q, double r, double s) {
                return (u * u * u * p) + (3 * u * u * t * q) + (3 * u * t * t * r) +
                       (t * t * t * s);
            };
            line.push_back({.x = mix(from.x, a.x, b.x, to.x), .y = mix(from.y, a.y, b.y, to.y)});
        }
    }

    void finish(std::size_t at) {
        Edge& edge = edges_[at];
        const Route& route = routes_[at];
        const Node& from = nodes_[static_cast<std::size_t>(edge.from)];
        const Node& to = nodes_[static_cast<std::size_t>(edge.to)];
        if (route.group == -2) {
            loop(edge, from);
            return;
        }
        const DiagramPoint offset = offsets_[route.group];
        const auto here = [offset](DiagramPoint point) {
            return DiagramPoint{.x = point.x + offset.x, .y = point.y + offset.y};
        };
        const bool sideways = is_sideways(route.direction);
        // An end inside of a group goes on from the border of the group to the node.
        edge.points = {border(from, route.direction, !route.turned)};
        if (route.from != edge.from) {
            curve(edge.points,
                  border(nodes_[static_cast<std::size_t>(route.from)], route.direction,
                         !route.turned),
                  sideways);
        }
        for (const DiagramPoint point : route.points) {
            curve(edge.points, here(point), sideways);
        }
        if (route.to != edge.to) {
            curve(edge.points,
                  border(nodes_[static_cast<std::size_t>(route.to)], route.direction, route.turned),
                  sideways);
        }
        curve(edge.points, border(to, route.direction, route.turned), sideways);
        edge.label_center = here(route.label);
    }

    // An edge from a node to itself, or to a group around it
    static void loop(Edge& edge, const Node& node) {
        const double x = node.center.x + (node.size.width / 2);
        const double y = node.center.y;
        const double high = std::min(12.0, node.size.height / 3);
        edge.points = {{.x = x, .y = y - high}};
        for (int i = 1; i < curve_steps; ++i) {
            const double angle = std::numbers::pi * i / curve_steps;
            edge.points.push_back(
                {.x = x + (22 * std::sin(angle)), .y = y - (high * std::cos(angle))});
        }
        edge.points.push_back({.x = x, .y = y + high});
        edge.label_center = {.x = x + 26 + (edge.label.width / 2), .y = y};
    }

    std::vector<Node>& nodes_;
    std::vector<Edge>& edges_;
    std::vector<std::vector<int>> children_; // by the group, plus one
    std::map<int, std::vector<Link>> level_edges_;
    std::vector<Route> routes_;
    std::map<int, DiagramPoint> offsets_;
};

} // namespace

DiagramSize lay_out(std::vector<Node>& nodes, std::vector<Edge>& edges, Direction direction) {
    DiagramSize size = Layout(nodes, edges).run(direction);
    for (const Edge& edge : edges) { // loops and their labels can be wider
        for (const DiagramPoint point : edge.points) {
            size.width = std::max(size.width, point.x);
        }
        if (edge.label.width > 0) {
            size.width = std::max(size.width, edge.label_center.x + (edge.label.width / 2));
        }
    }
    return size;
}

} // namespace ord::diagram
