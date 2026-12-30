// Code units: length = 1 R_earth, mass = 1 M_earth, G = 1.
#pragma once

namespace theia::units {

constexpr double kEarthRadiusM = 6.371e6;
constexpr double kEarthMassKg = 5.9722e24;
constexpr double kGravity = 6.6743e-11;
constexpr double kTimeS = 805.4551713590361;        // sqrt(R^3 / (G M))
constexpr double kVelocityMs = 7909.81326651647;    // R / T
constexpr double kEnergyJkg = 6.2565145911159955e7; // V^2
constexpr double kDensityKgM3 = 23094.657606020024; // M / R^3
constexpr double kPressurePa = 1.4449206227488929e12;
constexpr double kStefanBoltzmann = 5.670374e-8;
constexpr double kLunarMass = 0.0123;               // in M_earth
constexpr double kEarthMoonAngMom = 0.1162946847;   // 3.5e34 kg m^2/s in code units

// Small worlds are calculated in units of their own, so that they fill what is laid out for planets like Earth: the grid,
// the camera, the shadows and all limits. Lengths and speeds shrink alike. Density, time and G stay the same with that,
// and to the solver a small world is a planet of much stiffer matter.
constexpr double kMile = 1609.344 / kEarthRadiusM;  // in R_earth
constexpr double kSmallLength = 500 * kMile;
// Stars the same way: the Sun has a radius of one.
constexpr double kStarLength = 6.957e8 / kEarthRadiusM;
constexpr double kSunEarths = 1.98841e30 / kEarthMassKg;
constexpr double kSunMass = kSunEarths / (kStarLength * kStarLength * kStarLength);  // in the unit of stars
constexpr double kLightSpeed = 299792458.0 / kVelocityMs;  // in the usual unit, see Unit::light()
// Galaxies: ten thousand parsecs, and what takes an hour for planets takes 50 million years for them.
constexpr double kGalaxyLength = 3.0856775814913673e20 / kEarthRadiusM;
constexpr double kMillionYearsPerHour = 50;
constexpr double kGalaxySlow = kMillionYearsPerHour * 1e6 * 365.25 * 24;
constexpr double kLightYear = 9.4607304725808e15 / kEarthRadiusM;  // in R_earth
struct Unit {
    double length = 1;  // R_earth
    double slow = 1;    // code times of planets
    constexpr double speed() const { return length / slow; }     // times kVelocityMs
    constexpr double mass() const { return length * speed() * speed(); }  // M_earth
    constexpr double energy() const { return speed() * speed(); }  // per mass, times kEnergyJkg
    constexpr double spin() const { return mass() * speed() * length; }  // angular momentum
    constexpr double light() const { return kLightSpeed / speed(); }
    constexpr bool galaxies() const { return slow != 1; }
};
constexpr Unit kGalaxies{kGalaxyLength, kGalaxySlow};

constexpr double hours(double t) { return t * kTimeS / 3600.0; }
constexpr double fromHours(double h) { return h * 3600.0 / kTimeS; }
constexpr double kms(double v) { return v * kVelocityMs / 1000.0; }
constexpr double mph(double v) { return v * kVelocityMs * 2.236936; }
constexpr double fromMph(double v) { return v / (kVelocityMs * 2.236936); }

}  // namespace theia::units
