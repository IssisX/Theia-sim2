// Buffer layouts shared by C++ and GLSL. Only vec4-aligned blocks of scalars are used, so
// std140, std430 and C++ agree without padding tricks.
#ifndef THEIA_SHARED_GPU_TYPES_H
#define THEIA_SHARED_GPU_TYPES_H

#include "eos.h"

#ifdef __cplusplus
#include "core/math.h"
#define ALIGN16 alignas(16)
#define VEC4 Vec4f
#define UVEC4 UVec4
#define MAT4 Mat4
namespace theia::gpu {
using theia::Mat4;
using theia::Material;
using theia::UVec4;
using theia::Vec4f;
using uint = std::uint32_t;
#else
#define ALIGN16
#define VEC4 vec4
#define UVEC4 uvec4
#define MAT4 mat4
#endif

// The order of the particles looks at this many parts of each axis, see sim_axes.glsl.
#define AXIS_BINS 4096
#define AXIS_ROWS (AXIS_BINS + AXIS_BINS / 64 + 1)

// Implicit 8-ary bounding-volume tree over Hilbert-sorted particles: node k of level l covers
// nodes 8k..8k+7 of level l-1; level 0 covers particles 8k..8k+7.
#define TREE_ARITY 8u
#define MAX_LEVELS 8

// Neighbor lists: rows of four particle indices, interleaved over the 64 particles of a workgroup.
// Particles with more neighbors than that queue up, and sim_fit.comp finds a reach for them that the list has room for.
// The few that still have too many are walkers: they search the tree in every pass, in workgroups of their own, because a
// GPU moves 64 or 128 particles in step and one that takes long holds up the others. There is room for one walker in
// WALKER_SHARE particles; who comes after that searches in place.
#define LIST_ROWS 32u
#define LIST_QUEUED 0xFFFFFFFFu
#define WALKER_SHARE 16u

// Gravity and the search for neighbors narrow down in three stages, so that work many particles have in
// common is done once.
//
// Every node of level 1 is a group of 64 neighboring particles that shares one tree walk. Its block holds a
// header row (rows in use: cells, leaves, near leaves), the pull of everything far away as a series (see
// sim_series.glsl), and three lists, four entries a row: cells that pull as a whole, from the front of a
// pool of rows, leaves whose particles pull one by one, from its back, and leaves that may hold neighbors.
// More particles make longer lists. These hold what 262,144 of them need, because a group that runs over
// sends its 64 particles to walk the tree one by one.
#define SERIES_ROWS 5u
#define GROUP_LEVEL 1u
#define GROUP_SHIFT 6u
#define GROUP_POOL_ROWS 704u
#define GROUP_NEAR_ROWS 191u
#define GROUP_POOL (1u + SERIES_ROWS)  // where the lists start
#define GROUP_NEAR (GROUP_POOL + GROUP_POOL_ROWS)
#define GROUP_ROWS (GROUP_NEAR + GROUP_NEAR_ROWS)

// Every leaf, eight particles, picks from its group's lists what concerns it. Its block holds a header row
// (rows in use: near leaves, cells, leaves; the first row of cells), its own series, and one pool of rows for
// the three lists, eight 16-bit entries a row: near leaves and then cells from the front, leaves from the back.
#define LEAF_SHIFT 3u
#define LEAF_POOL (1u + SERIES_ROWS)
#define LEAF_POOL_ROWS 192u
#define LEAF_ROWS (LEAF_POOL + LEAF_POOL_ROWS)
#define LISTS_NONE 0xFFFFFFFFu     // in a header: the list ran over or was never made
#define PACK_ROWS 3u               // a leaf's particles for whoever looks at all of them, see sim_pack.glsl

// What the picture knows of a particle. For the last three synchronized moments: position and time
// since the moment before, velocity. Then density, temperature, last shock (see front.glsl) and smoothing length
// at the latest one, and its surface normal and flags.
#define PATH_VEC4S 8u

#define FRONT_REACH 8.0f           // code time that a shock is remembered

#define RADIX_BITS 6u
#define RADIX_BINS 64u
#define SORT_BLOCK 256u

#define SNAPSHOT_WORDS 6u
#define STRESS_WORDS 2u  // behind them, in moments of small worlds
#define ENGINE_USUAL 1u
#define ENGINE_SHOCK 2u
#define SNAPSHOT_SLOTS 8u
#define POS_COMPAND_A 2.0f
// asinh(512 / 2) -> +-512 R_earth. What a black hole flings away goes much further: asinh(100000 / 2)
#define POS_COMPAND_K(rhoScale) ((rhoScale) > 1.0f ? 11.512925f : 6.2383246f)

#define MAX_CLUMPS 16

#define MAX_HOLES 4
#define MAX_POINTS 8       // heavy points: these, and planets beside stars
#define HOLE_ROWS 5u       // of sums for each, see sim_holes.comp
#define HOLE_NEAR 3.0f     // horizons: nothing circles a hole nearer than that, so it counts as swallowed
#define HOLE_PACE 0.25f    // steps are no longer than this share of the time in which a hole turns matter around, or fast matter is past it
#define HOLE_FINE 0.1f     // the same for the steps in which matter falls within those, and how many these can be
#define HOLE_FALLS 16.0f
#define HOLE_PAIR 0.02f    // the same for heavy points among themselves, which have no steps within the steps
#define HOLE_LATELY 0.5f   // code time that `feeding` looks back
#define BRAKE_WIDE 3.0f    // radii of a planet that falls into a star: so wide has the gas pressed it by then
#define BRAKE_MOST 0.3f    // how much of its speed against the gas it loses in a step at most, and the gas near it of the same
#define BRAKE_WAY 0.3f     // smoothing lengths of the gas that it may fly in a step

struct SimConfig {
    uint n;
    uint levels;          // number of tree levels
    uint nodeCount;
    uint seed;
    UVEC4 level[MAX_LEVELS];  // x: first node, y: node count, z: how many of them hold particles that have neighbors
    float eps2;
    float invTheta;
    float eta;            // h = eta (m / rho)^(1/3)
    float hMax;
    float alphaVisc;
    float betaVisc;       // signal-velocity form: v_sig = c_i + c_j - beta * w
    float cfl;
    float dtMax;
    float dtMin;
    float coolingK;       // du/dt = -coolingK * area/m * T^4 (kelvin), boost included
    float spaceK;         // radiative background
    float minK;           // floor temperature
    float particleMass;
    float hFloor;
    float listReach;      // neighbor lists cover this many times the kernel support
    float substeps;       // steps per gravity evaluation
    float groupOpen;      // scales a cell's squared opening radius for walks shared by a group
    uint walkerRoom;      // for so many walkers, see LIST_ROWS, whole workgroups
    float speedStep;      // of velocities as neighbors read them, see sim_mates.glsl
    uint pushDrop;        // digits that their pressure goes without, see there
    uint holes;           // heavy points: black holes, and planets beside stars
    float horizonPerMass; // of a black hole
    float wideSteps;      // 1: how far a step may go is up to the wider kernel of a pair, 0: to each one's own
    float rhoScale;       // recorded densities are this many times the true ones. Above 1 in scenes with stars, black holes or
                          // galaxies: there one of 0 is a swallowed particle, and places are recorded out to further away
    uint listed;          // particles that have neighbors, the first ones in the order of the tree: all of them, or a galaxy's gas
    uint starsEnd;        // of galaxies: stars come behind the gas, and dark matter from here on. 0 = no galaxies
    float totalMass;      // of all particles
    float darkEps2;       // dark matter is softer than the rest, for its particles are much heavier
    VEC4 sortMass;        // of galaxies: of one particle of gas, of the stars, of dark matter
    Material mat[2];
};

// A black hole: a heavy point that pulls and is pulled, and swallows what comes too near. Without a horizon it is a planet
// beside stars, which swallows nothing.
struct Hole {
    float x, y, z, mass;       // at the start of the run. What it has swallowed comes on top
    float vx, vy, vz, horizon; // its radius
    float ax, ay, az, reach;   // what comes nearer than that is gone. Half as near the pull of either kind fades
    float swallowed, heat;     // mass, and the energy that is lost with it
    float spinX, spinY, spinZ; // angular momentum about the hole that came with it
    float feeding;             // mass per time, over the last while. Of a planet: see brake() in sim_holes.comp
    float met;                 // of a planet: how much gas it has run into, in its own masses. Of a hole: see atPlay() there, the most so far
};

// Two bodies of a scene that are about to meet, or do so right now. Steps get shorter by and by until that moment, and stay
// so until the two are as deep in each other as they were apart when they were found.
struct Touch {
    float at, end, step;
    uint who;                  // the number of the one, and that of the other times 256
};
#define MAX_TOUCHES 4
#define APPROACH_SHARE 0.1f  // of the time until then, for a step

// GPU-resident clock and diagnostics. Copied to host-visible memory after every submission.
struct SimState {
    float timeHi, timeLo; // compensated clock
    float dt;             // step size in use
    float dtPrev;
    uint step;
    uint dtCandidate;     // atomicMin target, bit pattern of a positive float
    float openKick;       // time span of gravity already applied ahead, half of the planned cycle
    float velocityKeep;   // 1 = dynamics, < 1 = damped relaxation

    float snapNext, snapInterval;
    uint snapCount;       // snapshots written by the GPU
    uint snapAck;         // snapshots consumed by the CPU (host-written)

    uint dispatchX, dispatchY, dispatchZ;  // indirect arguments of the snapshot pass
    uint snapSlot;

    float kinetic, internal, potential, radiated;
    float angX, angY, angZ, shockPower;
    float momX, momY, momZ, peakTempK;
    float shockX, shockY, shockZ, peakDensity;
    float radiatedLo, maxSpeed, vaporMass, meltMass;
    float dissipated, dissipatedLo;  // time integral of shockPower
    float cycleTime;      // since the last gravity evaluation
    float lastCycle;      // time the last complete cycle covered
    float approachEnd;    // until this time steps are at most approachStep long
    float approachStep;
    Touch touch[MAX_TOUCHES];  // told by the host in every picture
    float frontPower;     // what shock fronts give to the matter
    float frontX, frontY, frontZ;  // where they do
    uint engines;         // what has calculated the run so far: ENGINE_USUAL, ENGINE_SHOCK or both
    uint living;          // particles that no hole has swallowed. The others come last in the order of the tree
    float holesAhead;     // how far beyond the clock the holes have moved already
    Hole hole[MAX_POINTS];
};

// What the renderer consumes, whether it came from the live solver or from the recorder.
struct RenderParticle {
    VEC4 posH;      // xyz, smoothing length
    // x: half(T/1000), half(speed)  y: half(rho), last shock  z: material|phase|clump|surface|crust  w: normal
    // Of the gas of stars, y: 1 = a black hole has swallowed it, and in z how much of it is calm instead of the crust.
    UVEC4 attr;
};

#ifdef __cplusplus
static_assert(sizeof(Material) == 64);
static_assert(sizeof(SimConfig) == 16 + 16 * MAX_LEVELS + 128 + 128);
static_assert(sizeof(Hole) == 76);
static_assert(sizeof(SimState) == 196 + 16 * MAX_TOUCHES + 76 * MAX_POINTS);
static_assert(sizeof(RenderParticle) == 32);
}  // namespace theia::gpu
#endif
#undef ALIGN16
#endif
