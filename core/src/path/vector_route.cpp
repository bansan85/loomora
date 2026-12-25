// Vector route (spec 010): see vector_route.hpp.
//
// Every ordering below is a total order built from integers and indices (FR-015, research R-14): the parts by line
// and offset, the nodes by index, the candidate pairs by distance and then by index, the shortest paths by distance
// and then by edge index, and the nearest component by squared distance and then by node index. No hash container,
// clock or pointer value takes part in an ordering.
#include "path/vector_route.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>
#include <utility>
#include <vector>

#include <lemon/list_graph.h>
#include <lemon/matching.h>

#include "path/geometry.hpp"

namespace loomora {
namespace path {

namespace {

using placement::Graph;
using placement::GraphEdge;
using placement::Nail;

const std::size_t kNone = static_cast<std::size_t>(-1);
const std::int64_t kUnreached = std::numeric_limits<std::int64_t>::max() / 4;

// Straight distance of two nails, rounded half away from zero to whole micrometres (research R-13).
std::int64_t straight_um(const Nail &a, const Nail &b) {
    const double dx = static_cast<double>(a.x_um - b.x_um);
    const double dy = static_cast<double>(a.y_um - b.y_um);
    return round_half_away(std::sqrt(dx * dx + dy * dy));
}

// Squared distance of two nails, exact in integers, used to compare distances without rounding.
std::int64_t squared_um(const Nail &a, const Nail &b) {
    const std::int64_t dx = a.x_um - b.x_um;
    const std::int64_t dy = a.y_um - b.y_um;
    return dx * dx + dy * dy;
}

void add_string(Route &route, std::size_t from, std::size_t to, StringKind kind, std::int64_t length_um) {
    RouteString s = {from, to, kind, length_um};
    route.strings.push_back(s);
    if (kind == StringKind::kDuplicated) {
        ++route.duplicated_strings;
    } else if (kind == StringKind::kJoining) {
        ++route.joining_strings;
    }
}

// ---- zigzag ----

// Order of the parts: by line, then by position along the line. The sort is stable, so equal keys keep the order
// of the input.
bool part_before(const HatchingPart &a, const HatchingPart &b) {
    if (a.line != b.line) {
        return a.line < b.line;
    }
    return a.offset_um < b.offset_um;
}

// ---- graph route ----

// One entry of the adjacency list of a node: the edge and the node at its other end.
struct Adjacent {
    std::size_t edge;
    std::size_t other;
};

// A candidate pair of odd nodes (positions in the list of odd nodes of one component) and its distance.
struct Candidate {
    std::int64_t distance_um;
    std::size_t i;
    std::size_t j;
};

// Total order of the candidates: shorter first, ties by the first position, then by the second.
bool candidate_before(const Candidate &a, const Candidate &b) {
    if (a.distance_um != b.distance_um) {
        return a.distance_um < b.distance_um;
    }
    if (a.i != b.i) {
        return a.i < b.i;
    }
    return a.j < b.j;
}

typedef std::pair<std::size_t, std::size_t> PositionPair;

PositionPair ordered_pair(std::size_t a, std::size_t b) { return a < b ? PositionPair(a, b) : PositionPair(b, a); }

// Greedy pairing of k odd nodes: the shortest pair first, ties by index (research R-09). The result is sorted.
std::vector<PositionPair> greedy_pairs(const std::vector<std::int64_t> &matrix, std::size_t k) {
    std::vector<Candidate> candidates;
    candidates.reserve(k * (k - 1) / 2);
    for (std::size_t i = 0; i < k; ++i) {
        for (std::size_t j = i + 1; j < k; ++j) {
            const Candidate c = {matrix[i * k + j], i, j};
            candidates.push_back(c);
        }
    }
    std::sort(candidates.begin(), candidates.end(), candidate_before);
    std::vector<char> matched(k, 0);
    std::vector<PositionPair> pairs;
    for (std::size_t c = 0; c < candidates.size() && pairs.size() < k / 2; ++c) {
        const Candidate &cand = candidates[c];
        if (!matched[cand.i] && !matched[cand.j]) {
            matched[cand.i] = 1;
            matched[cand.j] = 1;
            pairs.push_back(PositionPair(cand.i, cand.j));
        }
    }
    std::sort(pairs.begin(), pairs.end());
    return pairs;
}

// 2-opt on pairs (research R-09, decision D1). For two pairs (a, b) and (c, d), the re-pairings (a, c) with (b, d)
// and (a, d) with (b, c) are tested, and the one that lowers the total length is kept, if any. The pairs are
// scanned in index order, and the scan repeats until no exchange lowers the total. Each exchange lowers an integer
// total, so the loop ends.
void improve_pairs(std::vector<PositionPair> &pairs, const std::vector<std::int64_t> &matrix, std::size_t k) {
    for (;;) {
        std::sort(pairs.begin(), pairs.end());
        bool changed = false;
        for (std::size_t x = 0; x < pairs.size(); ++x) {
            for (std::size_t y = x + 1; y < pairs.size(); ++y) {
                const std::size_t a = pairs[x].first;
                const std::size_t b = pairs[x].second;
                const std::size_t c = pairs[y].first;
                const std::size_t d = pairs[y].second;
                const std::int64_t current = matrix[a * k + b] + matrix[c * k + d];
                const std::int64_t first = matrix[a * k + c] + matrix[b * k + d];
                const std::int64_t second = matrix[a * k + d] + matrix[b * k + c];
                std::int64_t best = current;
                int choice = 0;
                if (first < best) {
                    best = first;
                    choice = 1;
                }
                if (second < best) {
                    best = second;
                    choice = 2;
                }
                if (choice == 1) {
                    pairs[x] = ordered_pair(a, c);
                    pairs[y] = ordered_pair(b, d);
                    changed = true;
                } else if (choice == 2) {
                    pairs[x] = ordered_pair(a, d);
                    pairs[y] = ordered_pair(b, c);
                    changed = true;
                }
            }
        }
        if (!changed) {
            break;
        }
    }
}

// The exact pairing of k odd nodes: the minimum-weight perfect matching of the complete graph on the odd nodes,
// whose edge costs are the shortest distances of `matrix` (research R-09, task T059). LEMON finds a maximum-weight
// perfect matching, so each cost is turned into the integer weight C - cost, with C = (largest cost) + 1. Every
// perfect matching has k / 2 edges, so its weight is C * k / 2 minus its cost, and the matching of maximum weight is
// the one of minimum cost. The graph and the edges are built in index order, so the result is deterministic
// (FR-015). The result is sorted. It is empty when the matching does not exist, which cannot happen for an even k
// and finite distances, and the caller then takes the greedy pairing.
std::vector<PositionPair> exact_pairs(const std::vector<std::int64_t> &matrix, std::size_t k) {
    std::vector<PositionPair> pairs;
    if (k < 2 || k % 2 != 0) {
        return pairs;
    }
    std::int64_t largest = 0;
    for (std::size_t i = 0; i < k; ++i) {
        for (std::size_t j = i + 1; j < k; ++j) {
            const std::int64_t cost = matrix[i * k + j];
            if (cost < 0 || cost >= kUnreached) {
                return pairs;
            }
            largest = std::max(largest, cost);
        }
    }
    const std::int64_t base = largest + 1;
    lemon::ListGraph graph;
    std::vector<lemon::ListGraph::Node> nodes;
    nodes.reserve(k);
    for (std::size_t i = 0; i < k; ++i) {
        nodes.push_back(graph.addNode());
    }
    lemon::ListGraph::EdgeMap<std::int64_t> weight(graph);
    for (std::size_t i = 0; i < k; ++i) {
        for (std::size_t j = i + 1; j < k; ++j) {
            const lemon::ListGraph::Edge e = graph.addEdge(nodes[i], nodes[j]);
            weight[e] = base - matrix[i * k + j];
        }
    }
    typedef lemon::ListGraph::EdgeMap<std::int64_t> WeightMap;
    lemon::MaxWeightedPerfectMatching<lemon::ListGraph, WeightMap> matching(graph, weight);
    if (!matching.run()) {
        return pairs;
    }
    for (std::size_t i = 0; i < k; ++i) {
        const lemon::ListGraph::Node mate = matching.mate(nodes[i]);
        const std::size_t j = static_cast<std::size_t>(graph.id(mate));
        if (j > i && j < k) {
            pairs.push_back(PositionPair(i, j));
        }
    }
    if (pairs.size() != k / 2) {
        pairs.clear();
    }
    return pairs;
}

// The pairing of the odd nodes of one component. `matrix` holds the shortest distances between the k odd nodes,
// row by row. `kExact` takes the minimum-weight perfect matching of LEMON (T059), and `kGreedyLocal` takes the
// greedy pairing followed by the 2-opt exchanges. `kExact` falls back to the greedy pairing when LEMON finds no
// perfect matching.
std::vector<PositionPair> pair_odd_nodes(const std::vector<std::int64_t> &matrix, std::size_t k, Pairing pairing) {
    if (pairing == Pairing::kExact) {
        const std::vector<PositionPair> exact = exact_pairs(matrix, k);
        if (!exact.empty()) {
            return exact;
        }
    }
    std::vector<PositionPair> pairs = greedy_pairs(matrix, k);
    improve_pairs(pairs, matrix, k);
    return pairs;
}

// The route of one graph. The adjacency lists are ordered by edge index, which makes every walk deterministic.
class GraphRouter {
public:
    explicit GraphRouter(const Graph &graph)
        : graph_(graph), adjacent_(graph.nodes.size()), component_of_(graph.nodes.size(), kNone),
          doubled_(graph.edges.size(), 0), drawn_(graph.edges.size(), 0), copy_adjacent_(graph.nodes.size()) {
        const std::size_t count = graph.nodes.size();
        for (std::size_t e = 0; e < graph.edges.size(); ++e) {
            const GraphEdge &edge = graph.edges[e];
            if (edge.from >= count || edge.to >= count || edge.from == edge.to) {
                continue;
            }
            const Adjacent at_from = {e, edge.to};
            const Adjacent at_to = {e, edge.from};
            adjacent_[edge.from].push_back(at_from);
            adjacent_[edge.to].push_back(at_to);
            valid_edges_.push_back(e);
        }
        find_components();
    }

    Route run(Pairing pairing, std::size_t start_node) {
        Route route;
        if (components_.empty()) {
            return route;
        }
        std::size_t entry = start_node;
        if (entry >= graph_.nodes.size() || component_of_[entry] == kNone) {
            entry = components_[0][0];
        }
        std::vector<char> visited(components_.size(), 0);
        std::size_t component = component_of_[entry];
        walk_component(route, component, entry, pairing);
        visited[component] = 1;
        std::size_t remaining = components_.size() - 1;
        while (remaining > 0) {
            // Nearest node of an unvisited component, ties by component and node index.
            std::size_t best_node = kNone;
            std::int64_t best_distance = kUnreached;
            for (std::size_t c = 0; c < components_.size(); ++c) {
                if (visited[c]) {
                    continue;
                }
                for (std::size_t m = 0; m < components_[c].size(); ++m) {
                    const std::size_t node = components_[c][m];
                    const std::int64_t distance = squared_um(graph_.nodes[entry], graph_.nodes[node]);
                    if (best_node == kNone || distance < best_distance) {
                        best_node = node;
                        best_distance = distance;
                    }
                }
            }
            add_string(route, entry, best_node, StringKind::kJoining,
                       straight_um(graph_.nodes[entry], graph_.nodes[best_node]));
            component = component_of_[best_node];
            entry = best_node;
            walk_component(route, component, entry, pairing);
            visited[component] = 1;
            --remaining;
        }
        return route;
    }

private:
    // Components in order of their lowest node index, each with its nodes in index order. A node with no edge
    // belongs to no component.
    void find_components() {
        const std::size_t count = graph_.nodes.size();
        for (std::size_t node = 0; node < count; ++node) {
            if (adjacent_[node].empty() || component_of_[node] != kNone) {
                continue;
            }
            const std::size_t id = components_.size();
            components_.push_back(std::vector<std::size_t>());
            std::vector<std::size_t> stack;
            stack.push_back(node);
            component_of_[node] = id;
            while (!stack.empty()) {
                const std::size_t v = stack.back();
                stack.pop_back();
                components_[id].push_back(v);
                for (std::size_t a = 0; a < adjacent_[v].size(); ++a) {
                    const std::size_t w = adjacent_[v][a].other;
                    if (component_of_[w] == kNone) {
                        component_of_[w] = id;
                        stack.push_back(w);
                    }
                }
            }
            std::sort(components_[id].begin(), components_[id].end());
        }
        component_edges_.assign(components_.size(), std::vector<std::size_t>());
        for (std::size_t i = 0; i < valid_edges_.size(); ++i) {
            const std::size_t e = valid_edges_[i];
            component_edges_[component_of_[graph_.edges[e].from]].push_back(e);
        }
    }

    // The node at the other end of edge `e` seen from `node`.
    std::size_t other_end(std::size_t e, std::size_t node) const {
        const GraphEdge &edge = graph_.edges[e];
        return edge.from == node ? edge.to : edge.from;
    }

    // Dijkstra from `source` over integer micrometres. The queue key is (distance, node index), and among equal
    // distances a node keeps the predecessor edge of the lowest edge index, so the tree is deterministic.
    void shortest_tree(std::size_t source, std::vector<std::int64_t> &dist, std::vector<std::size_t> &pred) const {
        const std::size_t count = graph_.nodes.size();
        dist.assign(count, kUnreached);
        pred.assign(count, kNone);
        std::vector<char> done(count, 0);
        typedef std::pair<std::int64_t, std::size_t> Key;
        std::priority_queue<Key, std::vector<Key>, std::greater<Key> > queue;
        dist[source] = 0;
        queue.push(Key(0, source));
        while (!queue.empty()) {
            const Key top = queue.top();
            queue.pop();
            const std::size_t v = top.second;
            if (done[v]) {
                continue;
            }
            done[v] = 1;
            for (std::size_t a = 0; a < adjacent_[v].size(); ++a) {
                const std::size_t w = adjacent_[v][a].other;
                if (done[w]) {
                    continue;
                }
                const std::size_t e = adjacent_[v][a].edge;
                const std::int64_t candidate = dist[v] + graph_.edges[e].length_um;
                if (candidate < dist[w]) {
                    dist[w] = candidate;
                    pred[w] = e;
                    queue.push(Key(candidate, w));
                } else if (candidate == dist[w] && e < pred[w]) {
                    pred[w] = e;
                }
            }
        }
    }

    // Pairs the odd nodes of one component and marks the edges to draw twice: the symmetric difference of the
    // shortest paths of the pairs. An edge on an even number of the paths is not doubled.
    void mark_doubled_edges(std::size_t component, Pairing pairing) {
        const std::vector<std::size_t> &nodes = components_[component];
        std::vector<std::size_t> odd;
        for (std::size_t m = 0; m < nodes.size(); ++m) {
            if (adjacent_[nodes[m]].size() % 2 == 1) {
                odd.push_back(nodes[m]);
            }
        }
        const std::size_t k = odd.size();
        if (k < 2) {
            return;
        }
        std::vector<std::int64_t> matrix(k * k, 0);
        std::vector<std::int64_t> dist;
        std::vector<std::size_t> pred;
        for (std::size_t i = 0; i < k; ++i) {
            shortest_tree(odd[i], dist, pred);
            for (std::size_t j = 0; j < k; ++j) {
                matrix[i * k + j] = dist[odd[j]];
            }
        }
        const std::vector<PositionPair> pairs = pair_odd_nodes(matrix, k, pairing);
        for (std::size_t p = 0; p < pairs.size(); ++p) {
            const std::size_t source = odd[pairs[p].first];
            shortest_tree(source, dist, pred);
            std::size_t v = odd[pairs[p].second];
            while (v != source && pred[v] != kNone) {
                const std::size_t e = pred[v];
                doubled_[e] = doubled_[e] ? 0 : 1;
                v = other_end(e, v);
            }
        }
    }

    // One closed circuit of a component from `entry` (Hierholzer). Each edge is one copy, and a doubled edge has a
    // second copy. The first copy of an edge drawn in the route is the pattern string and the second is the
    // duplicated string.
    void walk_component(Route &route, std::size_t component, std::size_t entry, Pairing pairing) {
        mark_doubled_edges(component, pairing);

        std::vector<std::size_t> copy_edge;
        const std::vector<std::size_t> &edges = component_edges_[component];
        for (std::size_t i = 0; i < edges.size(); ++i) {
            copy_edge.push_back(edges[i]);
            if (doubled_[edges[i]]) {
                copy_edge.push_back(edges[i]);
            }
        }
        const std::vector<std::size_t> &nodes = components_[component];
        for (std::size_t m = 0; m < nodes.size(); ++m) {
            copy_adjacent_[nodes[m]].clear();
        }
        for (std::size_t id = 0; id < copy_edge.size(); ++id) {
            const GraphEdge &edge = graph_.edges[copy_edge[id]];
            copy_adjacent_[edge.from].push_back(id);
            copy_adjacent_[edge.to].push_back(id);
        }

        struct Frame {
            std::size_t node;
            std::size_t from;
            std::size_t edge;
        };
        struct Arc {
            std::size_t from;
            std::size_t to;
            std::size_t edge;
        };
        std::vector<char> used(copy_edge.size(), 0);
        std::vector<std::size_t> next(graph_.nodes.size(), 0);
        std::vector<Frame> stack;
        std::vector<Arc> arcs;
        const Frame first = {entry, kNone, kNone};
        stack.push_back(first);
        while (!stack.empty()) {
            const std::size_t v = stack.back().node;
            std::size_t &cursor = next[v];
            while (cursor < copy_adjacent_[v].size() && used[copy_adjacent_[v][cursor]]) {
                ++cursor;
            }
            if (cursor < copy_adjacent_[v].size()) {
                const std::size_t id = copy_adjacent_[v][cursor];
                used[id] = 1;
                const Frame step = {other_end(copy_edge[id], v), v, copy_edge[id]};
                stack.push_back(step);
            } else {
                const Frame done = stack.back();
                stack.pop_back();
                if (done.edge != kNone) {
                    const Arc arc = {done.from, done.node, done.edge};
                    arcs.push_back(arc);
                }
            }
        }
        for (std::size_t i = arcs.size(); i > 0; --i) {
            const Arc &arc = arcs[i - 1];
            const StringKind kind = drawn_[arc.edge] ? StringKind::kDuplicated : StringKind::kPattern;
            drawn_[arc.edge] = 1;
            add_string(route, arc.from, arc.to, kind, graph_.edges[arc.edge].length_um);
        }
    }

    const Graph &graph_;
    std::vector<std::vector<Adjacent> > adjacent_;
    std::vector<std::size_t> valid_edges_;
    std::vector<std::size_t> component_of_;
    std::vector<std::vector<std::size_t> > components_;
    std::vector<std::vector<std::size_t> > component_edges_;
    std::vector<char> doubled_;
    std::vector<char> drawn_;
    std::vector<std::vector<std::size_t> > copy_adjacent_;
};

} // namespace

Route zigzag_route(const std::vector<HatchingPart> &parts, const Nail &start_nail) {
    std::vector<HatchingPart> ordered(parts);
    std::stable_sort(ordered.begin(), ordered.end(), part_before);

    Route route;
    Nail current = start_nail;
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        const HatchingPart &part = ordered[i];
        const std::int64_t to_first = squared_um(current, part.first);
        const std::int64_t to_second = squared_um(current, part.second);
        const bool first_is_entry =
            to_first < to_second || (to_first == to_second && part.first.index <= part.second.index);
        const Nail &entry = first_is_entry ? part.first : part.second;
        const Nail &leave = first_is_entry ? part.second : part.first;
        if (entry.index != current.index) {
            add_string(route, current.index, entry.index, StringKind::kJoining, straight_um(current, entry));
        }
        add_string(route, entry.index, leave.index, StringKind::kPattern, part.length_um);
        current = leave;
    }
    return route;
}

Route graph_route(const Graph &graph, Pairing pairing, std::size_t start_node) {
    GraphRouter router(graph);
    return router.run(pairing, start_node);
}

Route outline_chains_route(const std::vector<std::vector<Nail>> &chains) {
    Route route;
    bool have_previous = false;
    Nail previous_exit = {0, 0, 0};
    for (std::size_t c = 0; c < chains.size(); ++c) {
        const std::vector<Nail> &chain = chains[c];
        if (chain.size() < 2) {
            continue;
        }
        if (have_previous) {
            add_string(route, previous_exit.index, chain[0].index, StringKind::kJoining,
                       straight_um(previous_exit, chain[0]));
        }
        for (std::size_t i = 0; i + 1 < chain.size(); ++i) {
            add_string(route, chain[i].index, chain[i + 1].index, StringKind::kPattern,
                       straight_um(chain[i], chain[i + 1]));
        }
        previous_exit = chain.back();
        have_previous = true;
    }
    return route;
}

Route outline_route(const std::vector<std::vector<Nail>> &cycles) {
    // A closed cycle is a chain that ends on its first nail. A cycle with fewer than 3 nails is
    // not a cycle.
    std::vector<std::vector<Nail>> chains;
    for (std::size_t c = 0; c < cycles.size(); ++c) {
        if (cycles[c].size() < 3) {
            continue;
        }
        std::vector<Nail> chain = cycles[c];
        chain.push_back(cycles[c][0]);
        chains.push_back(chain);
    }
    return outline_chains_route(chains);
}

Route outline_then_zigzag_route(const std::vector<std::vector<Nail> > &cycles, const std::vector<HatchingPart> &parts,
                                const Nail &start_nail) {
    std::size_t first = cycles.size();
    std::size_t last = cycles.size();
    for (std::size_t c = 0; c < cycles.size(); ++c) {
        if (cycles[c].size() < 3) {
            continue;
        }
        if (first == cycles.size()) {
            first = c;
        }
        last = c;
    }
    if (first == cycles.size()) {
        return zigzag_route(parts, start_nail);
    }

    const Route outline = outline_route(cycles);
    const Route fill = zigzag_route(parts, cycles[last][0]);
    const Nail &entry = cycles[first][0];
    Route route;
    if (entry.index != start_nail.index) {
        add_string(route, start_nail.index, entry.index, StringKind::kJoining, straight_um(start_nail, entry));
    }
    std::vector<PositionPair> sides;
    for (std::size_t i = 0; i < outline.strings.size(); ++i) {
        const RouteString &s = outline.strings[i];
        add_string(route, s.from, s.to, s.kind, s.length_um);
        if (s.kind == StringKind::kPattern) {
            sides.push_back(ordered_pair(s.from, s.to));
        }
    }
    std::sort(sides.begin(), sides.end());
    // A fill string that is also a side of the outline is drawn a second time (FR-009).
    for (std::size_t i = 0; i < fill.strings.size(); ++i) {
        const RouteString &s = fill.strings[i];
        const bool again = s.kind == StringKind::kPattern &&
                           std::binary_search(sides.begin(), sides.end(), ordered_pair(s.from, s.to));
        add_string(route, s.from, s.to, again ? StringKind::kDuplicated : s.kind, s.length_um);
    }
    return route;
}

} // namespace path
} // namespace loomora
