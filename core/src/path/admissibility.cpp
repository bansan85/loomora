// Path computation, admissibility (spec 006): see admissibility.hpp.
//
// Inside the table every length is in half micrometres: the positions, the radii, the string diameter, the minimum
// step and the margin are doubled. The effective radius R + e/2 of research D5 is then the integer 2R + e, and the
// 1 um margin of research D6 is 2 (the tangent points are rounded to half micrometres, an error of 0.25 um at
// most, inside the margin). Each unordered pair of nails (i < j) is computed once for its four rotation pairs; the
// reverse direction is stored from the same computation (the relation admissible(i, r_i, j, r_j) ==
// admissible(j, !r_j, i, !r_i) of research D6). A nanoflann radius query around the midpoint of the tangent
// prefilters the nails that can block it, and the exact test is then run on them. The widened tangent is tested
// against the allowed region (outline minus exclusions) with the Clipper2 difference (research D16, D17).
//
// The level of _WIN32_WINNT is raised before the first standard header (<memory> already reads the win32
// thread model): see LOOMORA_WIN32_THREADS_VISTA_HEADERS in internal/config.hpp. It is 0 everywhere but
// the MinGW-w64 win32 builds of the Windows 2000 and XP x64 floors.
#include "internal/config.hpp"

#if LOOMORA_WIN32_THREADS_VISTA_HEADERS
#undef _WIN32_WINNT
#undef WINVER
#define _WIN32_WINNT 0x0600
#define WINVER 0x0600
#endif

#include "path/admissibility.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "clipper2/clipper.h"
#include "nanoflann.hpp"

#include "path/geometry.hpp"

namespace loomora {
namespace path {

namespace {

// A point in half micrometres: the double of the point in micrometres.
Point doubled(const Point &p) {
    Point q;
    q.x = 2 * p.x;
    q.y = 2 * p.y;
    return q;
}

// The input in half micrometres (see the comment at the top of the file).
RegionGeometry doubled_region(const RegionGeometry &region) {
    RegionGeometry out;
    for (std::size_t k = 0; k < region.outline.size(); ++k)
        out.outline.push_back(doubled(region.outline[k]));
    for (std::size_t h = 0; h < region.exclusions.size(); ++h) {
        std::vector<Point> hole;
        for (std::size_t k = 0; k < region.exclusions[h].size(); ++k)
            hole.push_back(doubled(region.exclusions[h][k]));
        out.exclusions.push_back(hole);
    }
    return out;
}

std::vector<NailGeometry> doubled_nails(const std::vector<NailGeometry> &nails) {
    std::vector<NailGeometry> out;
    for (std::size_t k = 0; k < nails.size(); ++k) {
        NailGeometry n;
        n.centre = doubled(nails[k].centre);
        n.radius = 2 * nails[k].radius;
        n.corner = nails[k].corner;
        out.push_back(n);
    }
    return out;
}

// The nail centres as the dataset of nanoflann: two doubles per nail. The tree is only a prefilter, so double is
// enough; the exact test does not use it.
class CentreCloud {
public:
    explicit CentreCloud(const std::vector<NailGeometry> &nails) : xy_(2 * nails.size()) {
        for (std::size_t k = 0; k < nails.size(); ++k) {
            xy_[2 * k] = static_cast<double>(nails[k].centre.x);
            xy_[2 * k + 1] = static_cast<double>(nails[k].centre.y);
        }
    }

    std::size_t kdtree_get_point_count() const { return xy_.size() / 2; }

    double kdtree_get_pt(std::size_t index, std::size_t dim) const { return xy_[2 * index + dim]; }

    template <class BoundingBox>
    bool kdtree_get_bbox(BoundingBox &) const {
        return false;
    }

private:
    std::vector<double> xy_;
};

typedef nanoflann::KDTreeSingleIndexAdaptor<nanoflann::L2_Simple_Adaptor<double, CentreCloud>, CentreCloud, 2,
                                            std::size_t>
    CentreTree;

// A polygon of the library: integer coordinates, not closed (the library closes it).
Clipper2Lib::Path64 to_clipper(const std::vector<Point> &poly) {
    Clipper2Lib::Path64 path;
    path.reserve(poly.size());
    for (std::size_t k = 0; k < poly.size(); ++k)
        path.push_back(Clipper2Lib::Point64(poly[k].x, poly[k].y));
    return path;
}

// The Clipper2 offset of the open path a-b by `offset` on both sides, with butt ends (research D6).
std::vector<Point> offset_segment(const Point &a, const Point &b, double offset) {
    Clipper2Lib::Path64 open;
    open.push_back(Clipper2Lib::Point64(a.x, a.y));
    open.push_back(Clipper2Lib::Point64(b.x, b.y));

    Clipper2Lib::ClipperOffset engine;
    engine.AddPath(open, Clipper2Lib::JoinType::Square, Clipper2Lib::EndType::Butt);
    Clipper2Lib::Paths64 solution;
    engine.Execute(offset, solution);

    // A single segment gives a single rectangle; an empty result (a == b) gives no vertices.
    std::vector<Point> polygon;
    if (!solution.empty()) {
        polygon.reserve(solution[0].size());
        for (std::size_t k = 0; k < solution[0].size(); ++k) {
            Point p;
            p.x = solution[0][k].x;
            p.y = solution[0][k].y;
            polygon.push_back(p);
        }
    }
    return polygon;
}

// The allowed region: the outline minus the exclusions (research D16). The nonzero rule of the library applies to
// the exclusions alone, so their union is right only when they all have the same orientation: each one is turned
// to a positive area first.
Clipper2Lib::Paths64 allowed_region(const RegionGeometry &region) {
    Clipper2Lib::Paths64 outline(1, to_clipper(region.outline));
    Clipper2Lib::Paths64 exclusions;
    for (std::size_t k = 0; k < region.exclusions.size(); ++k) {
        Clipper2Lib::Path64 hole = to_clipper(region.exclusions[k]);
        if (hole.size() < 3)
            continue;
        if (Clipper2Lib::Area(hole) < 0.0)
            std::reverse(hole.begin(), hole.end());
        exclusions.push_back(hole);
    }
    return Clipper2Lib::Difference(outline, exclusions, Clipper2Lib::FillRule::NonZero);
}

} // namespace

std::vector<Point> widened_tangent(const Point &a, const Point &b, double offset) {
    return offset_segment(a, b, offset);
}

struct AdmissibilityTable::Impl {
    std::vector<NailGeometry> nails;  // half micrometres
    std::int64_t string_diameter;     // 2 e
    std::int64_t min_step;            // 2 * min_step
    std::int64_t max_radius;          // the largest radius, half micrometres
    Clipper2Lib::Paths64 allowed;     // the allowed region, half micrometres
    CentreCloud cloud;
    std::unique_ptr<CentreTree> tree;  // null below two nails
    std::vector<bool> bits;            // index(i, r_i, j, r_j), N * N * 4 entries
    std::size_t next_i;
    std::size_t next_j;
    bool done;

    explicit Impl(const AdmissibilityInput &input)
        : nails(doubled_nails(input.nails)), string_diameter(2 * input.string_diameter),
          min_step(2 * input.min_step), max_radius(0), allowed(allowed_region(doubled_region(input.region))),
          cloud(nails), tree(), bits(4 * input.nails.size() * input.nails.size(), false), next_i(0), next_j(1),
          done(input.nails.size() < 2) {
        for (std::size_t k = 0; k < nails.size(); ++k)
            max_radius = std::max(max_radius, nails[k].radius);
        if (nails.size() >= 2)
            tree.reset(new CentreTree(2, cloud, nanoflann::KDTreeSingleIndexAdaptorParams()));
    }

    std::size_t index(std::size_t i, std::size_t ri, std::size_t j, std::size_t rj) const {
        const std::size_t n = nails.size();
        return ((i * n + j) * 2 + ri) * 2 + rj;
    }

    // The exact test of the tangent of the segment i -> j (research D6): the nails near it, then the region.
    bool tangent_admitted(std::size_t i, std::size_t j, const Tangent &t) const;

    // Computes the four rotation pairs of the unordered pair i < j, and their mirrored entries.
    void compute_pair(std::size_t i, std::size_t j);
};

bool AdmissibilityTable::Impl::tangent_admitted(std::size_t i, std::size_t j, const Tangent &t) const {
    // Half micrometres: e/2 is e, and the 1 um margin is 2.
    const double e_half = static_cast<double>(string_diameter) / 2.0;
    const double margin = 2.0 * static_cast<double>(kMarginUm);

    // Nails: the query disc is centred on the midpoint of the tangent. A nail that blocks the segment lies within
    // half the segment length plus its own reach (radius + e/2 + margin) of the midpoint; the slack of 2 covers the
    // rounding of the query.
    const double dx = static_cast<double>(t.arrive.x - t.leave.x);
    const double dy = static_cast<double>(t.arrive.y - t.leave.y);
    const double half_length = 0.5 * std::sqrt(dx * dx + dy * dy);
    const double query[2] = {0.5 * static_cast<double>(t.leave.x + t.arrive.x),
                             0.5 * static_cast<double>(t.leave.y + t.arrive.y)};
    const double reach = half_length + static_cast<double>(max_radius) + e_half + margin + 2.0;
    std::vector<nanoflann::ResultItem<std::size_t, double> > found;
    tree->radiusSearch(query, reach * reach, found, nanoflann::SearchParameters(0.0f, false));

    for (std::size_t m = 0; m < found.size(); ++m) {
        const std::size_t k = found[m].first;
        if (k == i || k == j)
            continue;
        // Conservative: a distance equal to the limit blocks.
        const double limit = static_cast<double>(nails[k].radius) + e_half + margin;
        if (point_segment_distance(nails[k].centre, t.leave, t.arrive) <= limit)
            return false;
    }

    // Region: the widened tangent (e/2 + 1 um on both sides) must not leave the allowed region. The difference is
    // empty when it lies inside.
    const std::vector<Point> band = offset_segment(t.leave, t.arrive, e_half + margin);
    if (band.size() < 3)
        return false;
    const Clipper2Lib::Paths64 subject(1, to_clipper(band));
    const Clipper2Lib::Paths64 outside = Clipper2Lib::Difference(subject, allowed, Clipper2Lib::FillRule::NonZero);
    return outside.empty();
}

void AdmissibilityTable::Impl::compute_pair(std::size_t i, std::size_t j) {
    const Point &ci = nails[i].centre;
    const Point &cj = nails[j].centre;
    const double dx = static_cast<double>(cj.x - ci.x);
    const double dy = static_cast<double>(cj.y - ci.y);
    const double step = static_cast<double>(min_step);
    if (dx * dx + dy * dy < step * step)
        return;  // too close: the four rotation pairs stay refused, in both directions

    // Effective radii R + e/2 in half micrometres: 2R + e, an integer (research D5).
    const Circle from = {ci, nails[i].radius + string_diameter / 2};
    const Circle to = {cj, nails[j].radius + string_diameter / 2};
    for (std::size_t ri = 0; ri < 2; ++ri) {
        for (std::size_t rj = 0; rj < 2; ++rj) {
            const Rotation wi = static_cast<Rotation>(ri);
            const Rotation wj = static_cast<Rotation>(rj);
            Tangent t;
            const bool ok = tangent(from, wi, to, wj, t) && tangent_admitted(i, j, t);
            bits[index(i, ri, j, rj)] = ok;
            // The reverse direction: the same segment read from j, with both windings reversed.
            bits[index(j, 1 - rj, i, 1 - ri)] = ok;
        }
    }
}

AdmissibilityTable::AdmissibilityTable(const AdmissibilityInput &input) : impl_(new Impl(input)) {}

AdmissibilityTable::~AdmissibilityTable() {}

bool AdmissibilityTable::build_step(std::size_t max_pairs) {
    Impl &s = *impl_;
    const std::size_t n = s.nails.size();
    std::size_t processed = 0;
    while (!s.done && processed < max_pairs) {
        s.compute_pair(s.next_i, s.next_j);
        ++processed;
        if (++s.next_j == n) {
            ++s.next_i;
            s.next_j = s.next_i + 1;
        }
        if (s.next_i + 1 >= n)
            s.done = true;
    }
    return s.done;
}

bool AdmissibilityTable::complete() const { return impl_->done; }

bool AdmissibilityTable::admissible(std::size_t i, Rotation ri, std::size_t j, Rotation rj) const {
    return impl_->bits[impl_->index(i, static_cast<std::size_t>(ri), j, static_cast<std::size_t>(rj))];
}

std::vector<std::uint32_t> AdmissibilityTable::export_bits() const {
    // Read through admissible: the order of Impl::index differs from the GPU layout (research D15).
    const std::size_t n = impl_->nails.size();
    std::vector<std::uint32_t> words((4 * n * n + 31) / 32, 0u);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t ri = 0; ri < 2; ++ri) {
            for (std::size_t j = 0; j < n; ++j) {
                for (std::size_t rj = 0; rj < 2; ++rj) {
                    if (!admissible(i, static_cast<Rotation>(ri), j, static_cast<Rotation>(rj)))
                        continue;
                    const std::size_t bit = ((i * 2 + ri) * n + j) * 2 + rj;
                    words[bit / 32] |= static_cast<std::uint32_t>(1) << (bit % 32);
                }
            }
        }
    }
    return words;
}

} // namespace path
} // namespace loomora
