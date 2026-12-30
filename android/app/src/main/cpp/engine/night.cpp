#include "engine/night.h"

#include "core/snapshot.h"
#include "shared/gpu_types.h"

namespace theia {
namespace {

constexpr double kSlant = 50 * kPi / 180;  // so the band of the Milky Way rises aslant from behind the mountains

SunState seen(const Snapshot& s, uint32_t i) {
    const uint32_t* w = s.words.get() + size_t(i) * SNAPSHOT_WORDS;
    return {toDouble(decodePosition(w[0], w[1], 256)), Vec3d{halfToFloat(w[2] & 0xFFFFu), halfToFloat(w[2] >> 16), halfToFloat(w[3] & 0xFFFFu)}};
}

}  // namespace

SunState sunAt(const Staging& s, const Recorder& r, double time) {
    if (r.size() == 0) return {s.sun.pos + s.sun.vel * time, s.sun.vel};
    // Between two moments it goes as the picture has it, see galaxy_replay.comp, and past the last one as it went before that.
    size_t a = r.bracket(time).a;
    if (a + 1 == r.size() && a > 0) --a;
    const SunState p = seen(r[a], s.sun.particle);
    if (r.size() == 1) return {p.pos + p.vel * (time - r[0].time), p.vel};
    const SunState q = seen(r[a + 1], s.sun.particle);
    const double h = r[a + 1].time - r[a].time, t = (time - r[a].time) / h;
    const Vec3d way = q.pos - p.pos, bend = (way * 3.0 - (p.vel * 2.0 + q.vel) * h), twist = (p.vel + q.vel) * h - way * 2.0;
    return {p.pos + (p.vel * h + (bend + twist * t) * t) * t, p.vel + (bend * 2.0 + twist * (3 * t)) * (t / h)};
}

Stand standUnder(const Vec3d& way) {
    // Both galaxies come and go near one plane. Seen from there, its axis never lies near what one looks at.
    const Vec3d to = normalize(way), axis = std::abs(to.z) < 0.999 ? Vec3d{0, 0, 1} : Vec3d{1, 0, 0};
    const Vec3d side = normalize(axis - to * dot(axis, to)), along = cross(to, side);
    const Vec3d higher = along * std::cos(kSlant) + side * std::sin(kSlant);
    const Vec3d up = to * std::sin(kOtherAbove) + higher * std::cos(kOtherAbove);
    return {up, normalize(to - up * dot(to, up))};
}

float skylight(const Staging& s, const Scene& scene, const Vec3d& at) {
    // Each as if all of its light came from its middle, but from no nearer than where most of it is.
    const auto from = [&](double mass, const Vec3d& to) { return mass / (dot(to, to) + 0.09); };
    double all = 0;
    for (const SceneBody& b : scene.bodies) all += from(b.massLunar * units::kLunarMass, toDouble(b.pos) - at);
    return float(std::clamp(all / from(s.bodies[0].mass, s.sun.pos - s.bodies[0].pos), 0.35, 3.0));
}

}  // namespace theia
