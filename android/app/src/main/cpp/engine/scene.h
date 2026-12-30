// The labeled bodies at one displayed instant, and everything drawn on top of the particles.
#pragma once
#include <array>
#include <string>
#include <vector>

#include "core/recorder.h"
#include "core/scenario.h"
#include "core/units.h"
#include "engine/bench.h"
#include "engine/discs.h"
#include "engine/draw_list.h"

namespace theia {

// The escape shell marks where this speed is just enough to get away from Earth, or from the bigger one of small worlds.
constexpr double escapeSpeed(const units::Unit& unit) { return units::fromMph(unit.length < 1 ? 1400 : 11000) / unit.speed(); }

struct SceneBody {
    uint32_t id = 0;
    ClumpKind kind = ClumpKind::Clump;
    uint32_t slot = 0;       // membership value of its particles, 0 when unknown
    uint32_t ordinal = 0;    // numbering within its kind, 1-based
    Vec3f pos, vel;
    float radius = 0;
    double massLunar = 0, distance = 0;
    OrbitalElements orbit;
    // In a scene of stars: a planet, or what a black hole has left of one. What is left of all stars has the first name.
    bool planetary() const { return kind == ClumpKind::Planet || (kind == ClumpKind::Clump && id > 1); }
};

struct SceneHole {
    uint32_t id = 0;
    Vec3f pos, vel;
    float horizon = 0;       // its radius
    float reach = 0;         // matter that comes nearer than that is gone
    double mass = 0;
    Disc disc;
};
constexpr float kShadow = 2.598f;  // horizons: light that passes nearer than that does not get by a black hole
constexpr float kRocheTube = 0.1f;  // half as thick as the ring around Earth is drawn

struct Scene {
    units::Unit unit;                // what all of it is in. Labels tell it in miles and shares for small worlds
    double time = 0;                 // code units
    std::vector<SceneBody> bodies;   // Earth first, or whatever a scene goes by
    double planetMass = 1;
    float planetRadius = 1, roche = 0;
    float extent = 0;                // around Earth, almost all of the mass; 0 before launch
    // Of a scene of planets, stars and black holes. There the extent goes around the middle of what is to be seen.
    bool mixed = false;
    std::vector<SceneHole> holes;
    Vec3f middle{}, drift{};         // where that is, and how it moves
    float gridStep = 0;              // from line to line of the grid, where all of it is too far apart for the usual one

    bool hasEarth() const { return !bodies.empty(); }
    const SceneBody& earth() const { return bodies.front(); }
    const SceneBody* find(uint32_t id) const;
};

Scene sceneFromStaging(const Staging& s);
// Moves the latest analyzed clumps ballistically to `time`.
Scene sceneFromAnalysis(const std::vector<Clump>& clumps, const Outcome& outcome, double analyzedAt, double time);
Scene sceneFromRecording(const Recorder& recorder, double time);
// The same for a scene of planets, stars and black holes. `live`: the latest the solver told. Without clumps the bodies go
// their way from where they were staged. As soon as the recording has got to `time`, it tells the same as in a replay.
Scene mixedFromStaging(const Staging& s, double time);
Scene mixedFromAnalysis(const Staging& s, const Recorder& recorder, const std::vector<Clump>& clumps, const Outcome& outcome,
                        double analyzedAt, const gpu::SimState& live, double time);
Scene mixedFromRecording(const Staging& s, const Recorder& recorder, double time);

// What the black holes of a scene do to a planet beside its stars. On its way in one is drawn out and kneaded until it melts, and
// torn where they pull on its two sides as differently as its own weight can just hold together.
struct Tides {
    float done = 0;         // 0 = nothing .. 1 = it has melted .. 2 = it is torn
    float longer = 1;       // than wide: how many times
    Vec3f along{0, 0, 1};   // which way that draws it out
};
Tides tidesOn(const Scene& s, const SceneBody& b);

// How large a planet beside stars is drawn. Most of them are too small to be seen from where one looks at a star. Those are
// points of light, the heavier the larger. `dp`: pixels.
float drawnRadius(const CameraMatrices& view, const Scene& s, const SceneBody& b, float dp);

// "EARTH", "THEIA", "CLUMP-1", "MOON-SEED", "STAR 2", ...
std::string bodyName(ClumpKind kind, uint32_t ordinal, bool small = false);
// Ordinals are assigned per kind in order of mass. Bodies of a scene keep theirs, and 0 is the only one of its kind.
std::vector<uint32_t> bodyOrdinals(const std::vector<Clump>& clumps, const Staging& s);

// Where the light comes from, and the plane that it shines at, which the shadows are drawn on.
struct Sunlight { Vec3f from, right, up; };

// `ground`: 0 = the eye is in orbit .. 1 = it stands on the ground. `night`: how far the sun has gone round to show what glows.
Sunlight sunlight(const CameraMatrices& m, const Vec3f& contact, float ground, float night, bool still);

// The name of a body glides to another place beside it, it does not jump there.
struct TagGlide {
    std::array<float, 8> at{}, off{};    // where its parts were drawn, from the body, and how far that is from where they belong
    float left = 0;                      // seconds until it is there
    bool drawn = false, before = false;  // in this picture, and in the one before
};

struct ScenePaint {
    const Scene& scene;
    uint32_t overlays = 0;             // OVERLAY_*
    float grid = 0, ring = 0;          // how much is seen of the grid and of the ring that tears, where they are drawn here
    const Staging* staging = nullptr;  // before launch: approach arc, impact parameter, speed
    bool building = false;             // a finger can move the bodies of the scene, and throw the chosen one
    int chosen = -1;
    std::optional<Bench::Arrow> arrow;
    bool aiming = false;               // slingshot active
    Vec3f sling{};                     // where the finger has pulled the sling to
    bool pulling = false;
    const Recorder* history = nullptr;
    uint32_t trackId = 0;
    float escapeRadius = 0;
    bool grounded = false;             // the eye stands on Earth, which hides half of the sky
    Vec3f up{};                        // there, in a scene of galaxies,
    uint32_t home = 0;                 // and the one around that Earth, which has no place in the sky
    std::array<uint8_t, 64>* labelMemory = nullptr;  // where each tag sat in the previous frame
    std::array<TagGlide, 64>* labelGlide = nullptr;
    float seconds = 0;                 // since then
    bool tidy = false;                 // nothing moves any more: names go where they fit best, however they came to be here
};
void paintScene(DrawList& d, const ScenePaint& p);

}  // namespace theia
