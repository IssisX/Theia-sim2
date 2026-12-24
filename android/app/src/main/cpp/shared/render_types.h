// Per-frame renderer data shared by C++ and GLSL.
#ifndef THEIA_SHARED_RENDER_TYPES_H
#define THEIA_SHARED_RENDER_TYPES_H

#include "gpu_types.h"

#ifdef __cplusplus
namespace theia::gpu {
#endif

#define VIEW_THERMAL 0u
#define VIEW_VELOCITY 1u
#define VIEW_MATERIAL 2u
#define VIEW_PHASE 3u

#define OVERLAY_GRID 1u
#define OVERLAY_ROCHE 2u
#define OVERLAY_ESCAPE 4u
#define OVERLAY_LABELS 8u
#define OVERLAY_TRAILS 16u
#define OVERLAY_SHOCKS 32u
#define LOOK_LIQUID 64u        // the balls are drawn as one closed liquid surface
#define LOOK_CUT 128u          // everything above the plane of the orbits is left out

#define RAMP_BLACKBODY 0       // chroma of a Planck radiator, w = display intensity
#define RAMP_IRON 1            // signature core palette, w = display intensity
#define RAMP_VELOCITY 2
#define RAMP_TEMPERATURE 3     // unused stops keep the table square
#define RAMP_COUNT 4
#define RAMP_SAMPLES 64
#define RAMP_MAX_KELVIN 16000.0f
#define RAMP_MAX_SPEED 1.6f    // code units, 12.7 km/s

#define MAX_SHELLS 5

struct FrameUniforms {
    MAT4 viewProj;
    MAT4 view;
    VEC4 camPos;        // w: projection scale (cot of half the vertical field of view)
    VEC4 camRight;      // w: aspect
    VEC4 camUp;         // w: principal point offset x (NDC)
    VEC4 camForward;    // w: principal point offset y (NDC)
    VEC4 target;        // HDR width, height, 1/width, 1/height
    VEC4 output_;       // display width, height, pixels per dp, bloom strength
    VEC4 sun;           // direction to the sun, w: exposure
    VEC4 surface;       // crust albedo in the thermal view, w: sunlight strength
    VEC4 planet;        // Earth center, radius
    VEC4 planetVel;     // Earth velocity, w: gravitational parameter
    VEC4 roche;         // x: limit radius, y: tube radius, z: opacity, w: grid opacity
    UVEC4 mode;         // view mode, overlay and look flags, particle count, highlighted clump slot
    VEC4 range;         // near, far, 1 / log(far / near), the moment shown live, 0 to 2
    VEC4 replay;        // x: segment fraction (live: share of new results to show), y: segment duration,
                        // z: particle mass, w: eta
    VEC4 quality;       // x: fraction of buried splats drawn (each then carries 1/x of the opacity)
                        // y: share of the soft glow in the picture, the rest is hard balls
                        // z: share of the bloom, w: how much of the iron core shines through rock
    VEC4 shell[MAX_SHELLS];       // center, radius
    VEC4 shellColor[MAX_SHELLS];  // rgb, rim exponent (0 = unused)
    VEC4 materialColor[4];
    VEC4 phaseColor[5];
};

// Screen-space-thick antialiased segment.
struct LineSegment {
    VEC4 a;       // xyz, half width in pixels
    VEC4 b;       // xyz, dash period in pixels (0 = solid)
    VEC4 colorA;
    VEC4 colorB;
    VEC4 extra;   // x: 1 = coordinates are already pixels, y: occlusion strength, z: dash phase
                  // w: 1 = starts where the segment before ended, 2 = the next one starts where this ends, 3 = both
};

struct Glyph {
    VEC4 rect;    // x, y, width, height in display pixels
    VEC4 uv;      // u0, v0, u1, v1
    VEC4 color;   // premultiplied by nothing; alpha is opacity
    VEC4 halo;    // x: halo opacity, y: distance-field pixel range
};

#ifdef __cplusplus
static_assert(sizeof(LineSegment) == 80);
static_assert(sizeof(Glyph) == 64);
}  // namespace theia::gpu
#endif
#endif
