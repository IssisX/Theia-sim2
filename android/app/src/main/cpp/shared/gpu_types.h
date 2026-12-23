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

// Implicit 8-ary bounding-volume tree over Hilbert-sorted particles: node k of level l covers
// nodes 8k..8k+7 of level l-1; level 0 covers particles 8k..8k+7.
#define TREE_ARITY 8u
#define MAX_LEVELS 8

#define RADIX_BITS 6u
#define RADIX_BINS 64u
#define SORT_BLOCK 256u

#define SNAPSHOT_WORDS 6u
#define SNAPSHOT_SLOTS 8u
#define POS_COMPAND_A 2.0f
#define POS_COMPAND_K 6.2383246f   // asinh(512 / 2) -> +-512 R_earth

#define MAX_CLUMPS 16

struct SimConfig {
    uint n;
    uint levels;          // number of tree levels
    uint nodeCount;
    uint seed;
    UVEC4 level[MAX_LEVELS];  // x: first node, y: node count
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
    float pad0;
    float pad1;
    Material mat[2];
};

// GPU-resident clock and diagnostics. Copied to host-visible memory after every submission.
struct SimState {
    float timeHi, timeLo; // compensated clock
    float dt;             // step size in use
    float dtPrev;
    uint step;
    uint dtCandidate;     // atomicMin target, bit pattern of a positive float
    float reserved;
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
    float dissipated, dissipatedLo, reserved0, reserved1;  // time integral of shockPower
};

// What the renderer consumes, whether it came from the live solver or from the recorder.
struct RenderParticle {
    VEC4 posH;      // xyz, smoothing length
    UVEC4 attr;     // x: half(T/1000), half(speed)  y: half(rho), half(heating)  z: material|phase|clump  w: normal
};

#ifdef __cplusplus
static_assert(sizeof(Material) == 64);
static_assert(sizeof(SimConfig) == 16 + 16 * MAX_LEVELS + 64 + 128);
static_assert(sizeof(SimState) == 160);
static_assert(sizeof(RenderParticle) == 32);
}  // namespace theia::gpu
#endif
#undef ALIGN16
#endif
