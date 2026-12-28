#include "core/rock.h"

#include <cstdio>
#include <cstdlib>

namespace theia {

const Vec4f* rockTable() {
    static const std::vector<Vec4f> table = [] {
        std::vector<Vec4f> t(kRockTableVec4s);
        const char* path = std::getenv("THEIA_ROCK");
        if (std::FILE* f = std::fopen(path ? path : "/tmp/proto/rock.bin", "rb")) {
            if (std::fread(t.data(), sizeof(Vec4f), t.size(), f) != t.size()) std::abort();
            std::fclose(f);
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
