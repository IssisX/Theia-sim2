#include "core/rock.h"

#include <vector>

#include "core/snapshot.h"

namespace theia {
namespace {

constexpr uint32_t kWords[] = {
#include "rock_table.inc"
};
static_assert(std::size(kWords) == 2 * 2 * ROCK_CELLS);

}  // namespace

std::span<const uint32_t> rockWords() { return kWords; }

const Vec4f* rockTable() {
    static const std::vector<Vec4f> table = [] {
        std::vector<Vec4f> t(std::size(kWords) / 2);
        for (size_t i = 0; i < t.size(); ++i) {
            const uint32_t a = kWords[2 * i], b = kWords[2 * i + 1];
            t[i] = {halfToFloat(a & 0xFFFFu), halfToFloat(a >> 16), halfToFloat(b & 0xFFFFu), halfToFloat(b >> 16)};
        }
        return t;
    }();
    return table.data();
}

RockState rockStateOf(int material, float rho, float u) {
    return rockState(uint(material), rockRow(uint(material), rho), rho, u);
}

float rockEnergyAt(int material, float rho, double tempK) {
    const RockRow r = rockRow(uint(material), rho);
    double lo = r.least, hi = r.least + 10.0;
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        (rockState(uint(material), r, rho, float(mid)).tempK < tempK ? lo : hi) = mid;
    }
    return float(hi);
}

}  // namespace theia
