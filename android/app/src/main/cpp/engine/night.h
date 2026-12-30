// The night sky on Earth in a scene of galaxies. Earth is no more than a point there: it goes with the star that stands for ours, one
// of the particles that the solver moves, see sunAmong(). What is seen from there is the galaxies themselves. Mountains, trees, the lake
// and the few thousand stars around us, each far smaller and nearer than a particle, are painted, see shaders/galaxy_night.frag.
#pragma once
#include "core/recorder.h"
#include "core/scenario.h"
#include "engine/scene.h"

namespace theia {

// Where the Sun is at a moment of the recording, or shortly after its end, and how fast it goes.
struct SunState { Vec3d pos, vel; };
SunState sunAt(const Staging& s, const Recorder& r, double time);

// How one stands on Earth at the hour of the night at which what lies that way is well above the horizon: what is up and what is ahead.
struct Stand { Vec3d up, ahead; };
constexpr double kOtherAbove = 35 * kPi / 180;  // the horizon
Stand standUnder(const Vec3d& way);
// How brightly the galaxies shine there, 1 = as the Milky Way of today.
float skylight(const Staging& s, const Scene& scene, const Vec3d& at);

}  // namespace theia
