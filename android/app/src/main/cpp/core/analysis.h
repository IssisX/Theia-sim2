// Clump finder, orbital bookkeeping and event detection. Runs on the CPU over recorded
// snapshots, so its results depend only on the simulation, never on frame timing.
#pragma once
#include <array>
#include <span>
#include <vector>

#include "core/materials.h"
#include "core/orbit.h"

namespace theia {

// Decoded particle data in particle-id order.
struct ParticleFrame {
    std::vector<Vec3f> pos, vel;
    std::vector<float> rho, u;
    void resize(size_t n) {
        pos.resize(n);
        vel.resize(n);
        rho.resize(n);
        u.resize(n);
    }
    size_t size() const { return pos.size(); }
};

// Earth to Escaping: in the crash of two planets. Planet to Hole: in scenes, see core/bodies.h. Galaxy: see core/galaxy_watch.h.
enum class ClumpKind : uint8_t { Earth, Impactor, Clump, MoonSeed, Escaping, Planet, Star, Hole, Galaxy };

struct Clump {
    uint32_t id = 0;        // persistent across snapshots; 1 = Earth
    ClumpKind kind = ClumpKind::Clump;
    uint32_t count = 0;
    double mass = 0;        // M_earth
    double radius = 0;      // radius of an equal-mass sphere at the clump's mean density
    double ironFraction = 0;
    double distance = 0;    // to Earth's center
    double meanTempK = 0;
    Vec3d pos, vel;         // absolute
    OrbitalElements orbit;  // about Earth
    bool incoming = false;  // Theia before it has met or missed Earth
};
constexpr size_t kMaxClumps = 16;

struct Outcome {
    double planetMass = 0, planetRadius = 0;
    double rocheLimit = 0;
    double diskMassLunar = 0, diskIronFraction = 0;
    double escapingPercent = 0;       // of the total mass
    double moonSeedMassLunar = 0;     // everything bound in moon-seeds
    double peakTempK = 0;             // hottest 0.1 % of the mass
    double escapeSpeed = 0;           // at the planet's surface
    double extent = 0;                // distance from Earth that holds almost all of the mass, not counting what has left
    // Of a scene. There the disk is all loose matter that does not get away, the Roche limit is where a black hole tears
    // the heaviest body, and the extent counts from the middle of the matter.
    double wholePercent = 0;          // of the total mass: still in stars and planets
    double swallowedPercent = 0;      // and gone in black holes
    Vec3d middle;
    Vec3d drift;                      // and how that moves. Files do not hold it: there the moments around tell it
};

struct Analysis {
    std::vector<Clump> clumps;        // Earth first, then by mass
    std::vector<uint8_t> membership;  // clump slot + 1 per particle, 0 = none
    Outcome outcome;
};

class ClumpFinder {
public:
    // `material` and `mass` describe the particles once per run, `small` the units they come in.
    void reset(std::span<const uint32_t> material, float particleMass, bool measuredRock = false, bool small = false);
    void analyze(const ParticleFrame& f, Analysis& out);
    // Continues from an earlier snapshot, so clump identities survive a branch.
    void restore(std::span<const uint8_t> membership, std::span<const Clump> clumps);

private:
    uint32_t find(uint32_t i);
    void link(const ParticleFrame& f, float linkLength);

    std::vector<uint32_t> material_;
    const MaterialSet* set_ = &materials();
    float mass_ = 0;
    bool measuredRock_ = false;
    bool separated_ = true;               // impactor has not touched the target yet
    bool incoming_ = true;                // and has not missed it either
    struct Cell {
        int32_t x, y, z;
        uint32_t first, count;  // items
        bool whole;             // its particles are all linked to each other
    };
    struct Item {
        Vec3f pos;
        uint32_t particle;
    };
    std::vector<Cell> cells_;
    std::vector<Item> items_;             // in cell order
    std::vector<uint32_t> table_;         // hash table of the cells
    std::vector<uint32_t> parent_, cellOf_;
    std::vector<uint8_t> prevMembership_;
    std::vector<uint32_t> prevIds_;
    std::vector<float> temps_;
};

struct ImpactEvent {
    enum class Type : uint8_t { PeakImpact, Recollision, Flyby } type = Type::PeakImpact;  // Flyby: past a black hole, or two galaxies
    double time = 0;
    double power = 0;       // dissipation rate, code units
    double massLunar = 0;   // of the merging body
    Vec3f position;
};

// Watches dissipation and clump mergers; reports each collision at its dissipation peak.
class EventDetector {
public:
    void reset();
    void restore(double time, double dissipated, const Analysis& analysis);
    // Feed snapshots in time order. Returns true and fills `event` when one is confirmed.
    bool feed(double time, double dissipated, const Vec3f& shockCenter, const Analysis& analysis, ImpactEvent& event);

private:
    struct Tracked {
        uint32_t id;
        double mass, gap;  // gap: surface-to-surface distance to Earth
        bool impactor;
    };
    void track(const Analysis& a);
    std::vector<Tracked> previous_;
    bool have_ = false, active_ = false, impactSeen_ = false;
    double lastTime_ = 0, lastDissipated_ = 0;
    ImpactEvent pending_;
};

float particleTempK(const MaterialSet& set, uint32_t material, float rho, float u, bool measuredRock = false);

}  // namespace theia
