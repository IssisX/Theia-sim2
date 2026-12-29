#include "core/net.h"

#include <algorithm>
#include <bit>
#include <cmath>


namespace theia {
namespace {

constexpr uint32_t kFewestCells = 8, kMostCells = NET_CELLS;
constexpr uint32_t kNone = ~0u;

struct Near {
    float d2;
    uint32_t id;
};

// Particles on a ball of radius 1, sorted into boxes so that the ones around a place are found quickly.
class Boxes {
public:
    Boxes(std::span<const Vec3f> ways, float size) : ways_(ways), size_(size), n_(int(std::ceil(2.0f / size)) + 1), start_(size_t(n_) * n_ * n_ + 1), in_(ways.size()) {
        for (const Vec3f& w : ways) ++start_[boxOf(w) + 1];
        for (size_t i = 1; i < start_.size(); ++i) start_[i] += start_[i - 1];
        std::vector<uint32_t> next(start_.begin(), start_.end() - 1);
        for (uint32_t i = 0; i < ways.size(); ++i) in_[next[boxOf(ways[i])]++] = i;
    }
    // The nearest ones to `at`, nearest first. Returns how many there are, at most as many as `out` holds.
    size_t nearest(const Vec3f& at, std::span<Near> out) const {
        size_t found = 0;
        const int c[3] = {cell(at.x), cell(at.y), cell(at.z)};
        for (int z = std::max(c[2] - 1, 0); z <= std::min(c[2] + 1, n_ - 1); ++z)
            for (int y = std::max(c[1] - 1, 0); y <= std::min(c[1] + 1, n_ - 1); ++y) {
                const size_t row = size_t(z * n_ + y) * size_t(n_);
                const uint32_t from = start_[row + size_t(std::max(c[0] - 1, 0))], to = start_[row + size_t(std::min(c[0] + 1, n_ - 1)) + 1];
                for (uint32_t k = from; k < to; ++k) {
                    const Vec3f d = ways_[in_[k]] - at;
                    const Near one{dot(d, d), in_[k]};
                    if (found == out.size() && one.d2 >= out.back().d2) continue;
                    size_t place = found < out.size() ? found++ : found - 1;
                    for (; place > 0 && out[place - 1].d2 > one.d2; --place) out[place] = out[place - 1];
                    out[place] = one;
                }
            }
        return found;
    }

private:
    int cell(float x) const { return std::clamp(int((x + 1.0f) / size_), 0, n_ - 1); }
    size_t boxOf(const Vec3f& w) const { return size_t(cell(w.z) * n_ + cell(w.y)) * size_t(n_) + size_t(cell(w.x)); }
    std::span<const Vec3f> ways_;
    float size_;
    int n_;
    std::vector<uint32_t> start_, in_;
};

}  // namespace

void spanNet(Net& net, int part, std::span<const Vec3f> outer, uint32_t first) {
    Net::Part& p = net.of[part];
    p = {uint32_t(net.knots.size() / NET_WORDS), 0, uint32_t(net.corners.size()), 0};
    if (outer.size() < 32) return;
    std::vector<Vec3f> ways(outer.begin(), outer.end());
    for (Vec3f& w : ways) w = w * (1.0f / length(w));
    // Between two particles, and a little more between two knots.
    const float apart = std::sqrt(12.566f / float(ways.size()));
    const int n = int(std::clamp(uint32_t(std::lround(1.5708f / (1.3f * apart))), kFewestCells, kMostCells));
    if (p.firstKnot + 6 * n * n + 2 > NET_KNOTS || p.firstCorner + 36 * n * n > NET_CORNERS) return;
    p.cells = uint32_t(n);

    // The knots are the points of a lattice that lie on the sides of a box, blown up to a ball.
    std::vector<uint32_t> knotAt(size_t(n + 1) * (n + 1) * (n + 1), kNone);
    struct Place { int x, y, z; };
    std::vector<Place> places;
    const auto slot = [&](int x, int y, int z) -> uint32_t& { return knotAt[size_t(z * (n + 1) + y) * size_t(n + 1) + size_t(x)]; };
    const auto onSide = [&](int x, int y, int z) {
        if (std::min({x, y, z}) < 0 || std::max({x, y, z}) > n) return false;
        return x == 0 || y == 0 || z == 0 || x == n || y == n || z == n;
    };
    // As the sides of a cube map lie, see shaders/box.glsl. `i` goes right and `j` down.
    const auto placeOf = [&](int side, int i, int j) -> Place {
        switch (side) {
            case 0: return {n, n - j, n - i};
            case 1: return {0, n - j, i};
            case 2: return {i, n, j};
            case 3: return {i, 0, n - j};
            case 4: return {i, n - j, n};
            default: return {n - i, n - j, 0};
        }
    };
    for (int side = 0; side < 6; ++side)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i <= n; ++i) {
                const Place q = placeOf(side, i, j);
                uint32_t& k = slot(q.x, q.y, q.z);
                if (k == kNone) k = uint32_t(places.size()), places.push_back(q);
            }
    p.knots = uint32_t(places.size());

    std::vector<float> even(size_t(n) + 1);  // so that all cells come out about equally large
    for (int i = 0; i <= n; ++i) even[size_t(i)] = std::tan(0.785398f * (2.0f * float(i) / float(n) - 1.0f));
    const auto wayTo = [&](const Place& q) {
        const Vec3f v{even[size_t(q.x)], even[size_t(q.y)], even[size_t(q.z)]};
        return v * (1.0f / length(v));
    };

    const Boxes boxes(ways, 1.9f * apart);
    net.knots.reserve(net.knots.size() + places.size() * NET_WORDS);
    for (const Place& q : places) {
        const Vec3f way = wayTo(q);
        for (const float v : {way.x, way.y, way.z, 0.0f}) net.knots.push_back(std::bit_cast<uint32_t>(v));

        // Its neighbors, turning left around it. A corner of the box has only three.
        const Vec3f side = normalize(cross(std::abs(way.z) < 0.8f ? Vec3f{0, 0, 1} : Vec3f{1, 0, 0}, way)), up = cross(way, side);
        struct Around { float angle; uint32_t knot; } around[4];
        int found = 0;
        for (const Place& d : {Place{1, 0, 0}, Place{-1, 0, 0}, Place{0, 1, 0}, Place{0, -1, 0}, Place{0, 0, 1}, Place{0, 0, -1}}) {
            const Place o{q.x + d.x, q.y + d.y, q.z + d.z};
            if (found == 4 || !onSide(o.x, o.y, o.z)) continue;
            const Vec3f to = wayTo(o) - way;
            around[found++] = {std::atan2(dot(to, up), dot(to, side)), slot(o.x, o.y, o.z)};
        }
        for (int a = 1; a < found; ++a)
            for (int b = a; b > 0 && around[b].angle < around[b - 1].angle; --b) std::swap(around[b], around[b - 1]);
        for (int k = found; k < 4; ++k) around[k] = around[0];
        for (const Around& a : around) net.knots.push_back(a.knot);

        // The particles that hold it, each with how much it has to say.
        Near near[NET_NEAR];
        const size_t held = boxes.nearest(way, near);
        const float reach = held ? 1.35f * near[held - 1].d2 : 1.0f;
        for (size_t k = 0; k < NET_NEAR; ++k) {
            const float share = k < held ? 1.0f - near[k].d2 / reach : 0.0f;
            net.knots.push_back(k < held ? (first + near[k].id) | uint32_t(std::lround(255.0f * share * share)) << 24 : kNone);
        }
    }
    for (int side = 0; side < 6; ++side)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const auto knot = [&](int a, int b) { const Place q = placeOf(side, i + a, j + b); return slot(q.x, q.y, q.z); };
                const uint32_t a = knot(0, 0), b = knot(1, 0), c = knot(0, 1), d = knot(1, 1);
                for (const uint32_t k : {a, c, b, b, c, d}) net.corners.push_back(k);
            }
}

}  // namespace theia
