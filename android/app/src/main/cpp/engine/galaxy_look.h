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
};
void lookAtGalaxies(gpu::FrameUniforms& u, const GalaxyLook& look);

}  // namespace theia
