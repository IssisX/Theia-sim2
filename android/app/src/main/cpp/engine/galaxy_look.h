// What the GPU has to know to draw a scene of galaxies, see shaders/galaxy_star.vert.
#pragma once
#include "engine/scene.h"
#include "shared/render_types.h"

namespace theia {

struct GalaxyLook {
    const Staging& staging;
    const Scene& scene;       // of the moment that is shown
    float pxPerDp;
    float pointMost;          // dots that the GPU can draw as one point
    uint32_t dustHeight;      // dots, of the picture that holds the dust
    double topSpeed;
    float softness;           // 0 to 1, how much of their light spreads
    float night;              // 0 = the eye is outside .. 1 = it stands on Earth
    Vec3f up, ahead;          // there
    float skylight;           // how brightly both galaxies shine on the land, 1 = as the night sky of today
    Vec3f earth;              // where that is
};
void lookAtGalaxies(gpu::FrameUniforms& u, const GalaxyLook& look);

}  // namespace theia
