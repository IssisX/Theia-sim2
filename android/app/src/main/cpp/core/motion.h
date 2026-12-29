// How the bodies of a scene go by each other, told by what each does instead of by speeds. So a moon still circles its
// planet after either has been put somewhere else or weighs more.
#pragma once
#include <vector>

#include "core/orbit.h"
#include "core/scenario.h"

namespace theia {

// What a body does at the start about the one it goes by. The order is shared with the Kotlin model.
enum class Way : uint8_t {
    ByHand,
    Falls,    // from far away, and hits it off center, or gets so near to a black hole that it is torn apart
    Circles,
    Passes,   // faster, and so far off that it is not harmed much
    Rests,    // let go: it falls straight in
};

constexpr double kFastest = 3.0;  // times the speed of a circle: as fast as a finger can throw a body

struct Motion {
    int host = -1;  // the body it goes by. -1: none, as it is the heaviest, and all others go by it
    Way way = Way::ByHand;
    // How fast, over the speed of a circle at its distance: away from the host, then counterclockwise around it as seen
    // from above, then up.
    Vec3d share;
    Vec3d alone;         // the same as seen from the host itself, not from the middle of all that goes by it already
    double circle = 0;   // the speed of that circle
    int order = 0;       // the later, the more goes by the host already
    double rival = 0;    // how many times as hard as the host another one holds it
    bool fresh = false;  // the share was just chosen, or the host has changed: what is told in `alone` does not count
    bool loose = false;  // it has come along and found a place by itself, and nobody has moved anything by hand since then
};

// What places and speeds tell. Those that hold together best go by each other first, then as one by the rest: a moon by its
// planet, both by the star. What is told of such a group stands with its heaviest body, and what goes by a group goes by the
// middle of its mass.
std::vector<Motion> motionsOf(const std::vector<Mover>& bodies);

// The way that a body is seen from the one it goes by, for whoever draws its speed or pulls at it.
struct Course {
    int host = -1;
    double distance = 0, circle = 0;  // and how fast it would circle there
    Vec3d out, along, up;             // the directions of Motion::share
    Vec3d told(const Vec3d& v) const { return {dot(v, out), dot(v, along), dot(v, up)}; }
    Vec3d real(const Vec3d& share) const { return out * share.x + along * share.y + up * share.z; }
};
Course courseOf(const std::vector<Mover>& bodies, const std::vector<Motion>& motions, size_t body);

// --- Edits of a scene, which leave the center of mass of its bodies at the origin and at rest ---------------------
// Each is given what the bodies did so far, and tells what they do now. Who goes by whom stays like that, whoever pulls harder:
// two stars that dance around each other still do after a black hole was put beside them and made lighter again, though places
// and speeds alone tell of the hole. Only what an edit is about goes by who holds it hardest where it is now: a body that comes
// along, one that is dragged to where another one holds it far harder than its own does, one that is left behind like that by
// the one it goes by, and one that is told to circle where nothing can.
// Those that move anything return how far everything else went with that, as the origin did not stay where it was.

// The bodies as they are staged, but for the radius of a planet, see planetRadius().
std::vector<Mover> moversOf(const ImpactParams& p);

// Puts a body somewhere else, and with it all that circle it.
Vec3d putBody(ImpactParams& p, size_t body, const Vec3d& to, std::vector<Motion>& motions);
// Throws it: `share` as in Motion.
void throwBody(ImpactParams& p, size_t body, const Vec3d& share, std::vector<Motion>& motions);
void setWay(ImpactParams& p, size_t body, Way way, std::vector<Motion>& motions);
// What gets heavier has a longer arm: what was out of its reach is still out of it. What gets lighter stays where it is, but for
// one that is `loose`: it comes nearer, so that it still takes about as long to fall in. Else a light hole would be days away.
Vec3d weighBody(ImpactParams& p, size_t body, float mass, std::vector<Motion>& motions);
// One more, falling in from a free place, as the last of the bodies. Where that is the first star, or was the last one,
// lengths count in another unit, and all find a new place around the heaviest. False if there is no room for it.
bool addBody(ImpactParams& p, BodyType type, std::vector<Motion>& motions);
// False for the last body that is made of particles: without it there is nothing to see.
bool removeBody(ImpactParams& p, size_t body, std::vector<Motion>& motions);

}  // namespace theia
