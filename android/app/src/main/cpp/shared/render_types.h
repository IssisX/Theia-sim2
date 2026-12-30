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
// How the recorded moments before and after the shown one note shock fronts, one of FRONTS_*.
#define SHOWN_FRONTS_A 8
#define SHOWN_FRONTS_B 10
#define FRONTS_NONE 0u         // not at all, the word holds the heating instead
#define FRONTS_SHORT 1u        // build 94: eight bits each for time and energy
#define FRONTS_NOTED 2u        // see front.glsl
#define LOOK_WORLDS 4096u      // planets are drawn as closed worlds of rock until something breaks them, see world.glsl
#define LOOK_SUN 8192u         // one sun that stands still: day, night, shadows and air
#define LOOK_SPACE 16384u      // a scene with stars: glowing gas, black holes and the sky, see gas.vert and space.frag
#define LOOK_PLAIN 32768u      // all gas of stars is worked out at every dot, also what is hidden: tests compare with that
#define LOOK_GALAXIES 65536u   // a scene of galaxies: stars and dust, see galaxy_star.vert

#define RAMP_BLACKBODY 0       // chroma of a Planck radiator, w = display intensity
#define RAMP_IRON 1            // signature core palette, w = display intensity
#define RAMP_VELOCITY 2
#define RAMP_GAS 3             // gas of stars by the logarithm of its heat, w = display intensity
#define RAMP_COUNT 4
#define RAMP_SAMPLES 64
#define RAMP_MAX_KELVIN 16000.0f
#define RAMP_MAX_SPEED 1.6f    // code units, 12.7 km/s
#define GAS_DULL 1000.0f       // Kelvin where the ramp of gas begins
#define GAS_DECADES 3.0f       // how many times ten times as hot it goes on
#define MAX_STARS 8
#define STAR_SPOTS 14
#define STAR_ARCS 11
#define STAR_VECS 13u             // what star_fit.comp finds out about each, see fit.glsl
#define SPACE_SKY 1024           // dots along each side of a box around the eye that holds the light of the Milky Way
#define SPACE_GRAIN 128          // and of a block of patterns for the gas of stars, see space_grain.comp
#define SPACE_GRAIN_LEVELS 6     // that and coarser ones
#define GRAIN_LIFE 1.6f          // how long a pattern of boiling gas lasts, in code time
#define GRAIN_TURNS 8            // how many there are until the first one comes again

#define MAX_SHELLS 5
#define WORLDS 8                // planets of a scene, at most

// Standing on Earth: matter in a narrow column under the eye is counted by height, for the CPU to find the ground.
#define GROUND_BINS 128u
#define GROUND_WORDS 5u         // particles, the highest one's height, sum of their velocities
#define GROUND_HEIGHT 65536.0f  // units per Earth radius
#define GROUND_SPEED 4096.0f    // units per code speed
#define SKY_OFFSET (GROUND_BINS * GROUND_WORDS)  // then the matter in the sky: particles, sum of the ways to them
#define SKY_WORDS 4u
#define SKY_WAY 1024.0f         // units per 1

// Hot matter that lights up what is near: summed in a coarse grid around Earth, then listed.
#define LAMP_CELLS 12
#define LAMP_CELL 0.5f          // Earth radii
#define LAMP_CELL_WORDS 7u      // light in three colors, position weighted with it, weight
#define MAX_LAMPS 192u
#define LAMP_HEAD 4u            // words before the list; the first is how many there are
#define LAMP_WORDS 8u           // position, -, color, -
#define LAMP_UNIT 1.0e6f        // units per light of one Earth radius squared
#define LAMP_WEIGHT 1024.0f

// Hot and thin matter is drawn as a cloud: summed in boxes of cells around Earth, each box twice as wide as the one inside
// it, see vapor.glsl.
#define VAPOR_BOXES 3
#define VAPOR_SIDE 64            // cells in the plane of the orbits
#define VAPOR_HIGH 40            // and across it
#define VAPOR_CELL 0.083f        // of the finest box, in Earth radii
#define VAPOR_FLOW 4             // cells along each side of a larger one, for how the cloud moves there
#define VAPOR_FLOW_WORDS 4u      // how much of the cloud is in there, and that times its speed
#define VAPOR_FLOW_CELLS (VAPOR_BOXES * (VAPOR_SIDE / VAPOR_FLOW) * (VAPOR_SIDE / VAPOR_FLOW) * (VAPOR_HIGH / VAPOR_FLOW))
#define VAPOR_HEAD (6u + VAPOR_FLOW_CELLS * VAPOR_FLOW_WORDS)  // words before the cells: how far the cloud reaches, both
                                 // ways along each axis, then the larger cells
#define VAPOR_NOISE 64           // dots along each side of a block of swirls
#define VAPOR_NOISE_LEVELS 5     // that and coarser ones
#define VAPOR_UNIT 512.0f        // units per particle. In the lower half of a cell's word: how dense it is. In the upper: that
#define VAPOR_HOTTEST 6144.0f    // times how hot, as a share of this many Kelvin. Hotter gas hides behind its cloud tops
#define VAPOR_FULL 30000.0f      // units in a cell full of dense rock, about half of what fits
#define VAPOR_LIST 10u           // which of the lists in publish_common.glsl names its particles
#define VAPOR_ARGS 45u           // where the size of the work stands behind the draw commands, then how many there are

// What is left of Earth and Theia after they have hit is drawn as one closed sea of lava each: a net around the middle of
// its iron, as high as the matter reaches there, see sea.glsl.
#define SEA_BODIES WORLDS
#define SEA_CELLS 64u            // of that net, along a side of the box
#define SEA_KNOTS ((SEA_CELLS + 1u) * (SEA_CELLS + 1u) * 6u)
#define SEA_WORDS 11u            // for a cell: how much lies open there, sums over the uppermost: how much, height, Kelvin,
                                 // how much of it is no old crust, light or paint (3); height of what lies open, how
                                 // much gas hangs above, and how much there is down to a few particles below
#define SEA_REGIONS 16u          // along a side of the box, each with a list of the rafts of crust around
#define SEA_NEAR 18u             // words for a region: how many, then which
#define SEA_RAFTS 1024u          // at most
#define SEA_LIST 12u             // which of the lists in publish_common.glsl names its particles
#define SEA_ARGS 49u             // where the size of the work stands behind the draw commands, then how many there are

// The gas of stars, see gas_order.comp.
#define GAS_ARGS 53u             // where its draw commands stand: particles that need every dot, wide ones, all dots if there are
                                 // any of those, and all dots if a whole star is drawn like that
#define GAS_ARGS_WORDS 18u
#define SPLAT_WORDS 16u          // of what is known about each in the lists of publish_common.glsl
#define WIDE_DOTS 4              // how many times as large the dots for the wide ones are along each side
#define WIDE_PARTS 3             // of the picture with those, see gas_wide.frag
#define RIM_NEAR 256.0f          // see gas_where.frag

// Galaxies, see galaxy_stars.comp. No star gas is in such a scene, so its draw commands stand in the same place.
#define GALAXY_ARGS GAS_ARGS     // the stars, then how many there would be if the GPU had all the time
#define GALAXY_ARGS_WORDS 5u
#define GALAXY_CLOUDS 4u         // of dust in a particle of gas
#define GALAXY_DUST_DOTS 3       // how many times as large the dots for dust are along each side
#define GALAXY_FAR 1600u         // others far behind all of it
#define GALAXY_NEIGHBORS 6000u   // stars that the eye sees on Earth by themselves
#define LIGHT_OF_GIANTS 0        // colors of its stars: old ones that have grown, those like the Sun, hot ones, those born lately
#define LIGHT_OF_SUNS 1
#define LIGHT_OF_HOT 2
#define LIGHT_OF_NEW 3
#define LIGHT_OF_GAS 4           // and the gas around the youngest

#define SHADOW_SIZE 1024
#define SHADOW_HALF 1.7f        // Earth radii that the shadow map reaches to each side of Earth
#define SHADOW_DEPTH 14.0f      // and toward the sun and away from it

#define FALLS_BACK 0.8f          // code time after a blast until rock that it threw up is back

// Where a particle was when its planet was built, from the planet's center: 16 bits for each way, and 16 for how hot it
// was there.
#define HOME_REACH 2.0f          // Earth radii
#define HOME_ENTROPY 64.0f       // of the gas of a star it is the entropy instead, see gas.h: so far up from there
#define HOME_ENTROPY_FROM (-8.0f)
#define FITS (2 * WORLDS)        // rock and iron of the first planet, then of the next one
#define FIT_VECS 8u              // center and how much of it is whole, the way from home to here, the way back, -
#define FIT_SAMPLES 2048u

// The net over the outermost particles of each layer, see core/net.h.
#define MAP_LEVELS 11           // at most, of a planet's surface maps: 1024 dots along a side of the box down to 1
#define NET_NEAR 8u              // particles that hold a knot
#define NET_WORDS 16u            // for a knot: the way to its home (3), -, its neighbors (4), the particles, their say above
                                 // bit 24
#define NET_CELLS 48u            // at most, along a side of the box
#define NET_KNOTS (4u * (6u * NET_CELLS * NET_CELLS + 2u))  // at most, of all nets together: the more planets, the fewer
#define NET_CORNERS (4u * 36u * NET_CELLS * NET_CELLS)      // particles each has for its own

struct FrameUniforms {
    MAT4 viewProj;
    MAT4 view;
    VEC4 camPos;        // w: projection scale (cot of half the vertical field of view)
    VEC4 camRight;      // w: aspect
    VEC4 camUp;         // w: principal point offset x (NDC)
    VEC4 camForward;    // w: principal point offset y (NDC)
    VEC4 target;        // HDR width, height, 1/width, 1/height
    VEC4 soft;          // the same of the picture of all that is blurry, such as the gas of stars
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
    VEC4 ground;        // up from Earth's center to the eye, radius of the column looked at (0 = not on the ground). In a scene of
                        // galaxies: up on Earth, how much of the eye's way there is behind it, 0 to 1
    VEC4 groundLook;    // x: height of one bin, y: 1 = sun and hot matter light the scene as they would, not evenly
                        // z: what is left of the even light then, w: how much rock lies over the eye, in Earth radii
                        // In a scene of galaxies: what is ahead on Earth
    VEC4 sunRight;      // the plane that the sun shines at
    VEC4 sunUp;         // In a scene of galaxies: where Earth is as far as the CPU knows, and which particle that goes with
    VEC4 shock;         // x: 1 = what is in a shock shines and throws sparks
                        // y: how fast rock swallows the light of a front, per Earth radius (0 = fronts are not drawn)
                        // z: how far they bend the picture behind them, w: light left for all that is not in a shock
    VEC4 lamps;         // hot matter and shocks light what is near them: x: how much (0 = not at all), y: most lamps
                        // z: how far loose rocks have turned, 0 to 1, where each has made whole turns, see shard.vert
    VEC4 rain;          // rock that falls back: x: how much it burns (0 = not drawn), y: time since the last strong blast,
                        // z: how dark the night side is, w: time since the blast before that one (0 = there is none)
    VEC4 shell[MAX_SHELLS];       // center, radius
    VEC4 shellColor[MAX_SHELLS];  // rgb, rim exponent (0 = unused). Negative: a blast, strength and axis instead of rgb
    VEC4 flash[2];                // of each blast
    VEC4 materialColor[FITS];     // rock and iron of each body
    VEC4 phaseColor[5];           // of galaxies: the colors of their stars, by LIGHT_OF_*
    VEC4 turned[WORLDS];               // before the start: where each planet's axis stands, sine and cosine of its turn
    VEC4 light;                   // of the sun, that from everywhere, how much of its air a planet has kept, w: 1 = lava
                                  // lights up the canyons it runs in
    UVEC4 worlds;                 // x: how many planets there are, Earth first, then Theia or the others of a scene; y: whether so much rock is
                                  // loose that the picture first finds out which one is in front, see shard_find.frag
    VEC4 world[WORLDS];           // each as it was built: radius, that of the core, spacing of the particles, how far it has
                                  // turned since the run began
    VEC4 bulge[WORLDS];           // by how much its own turning makes each wider at its equator (x) and lower at its poles (y)
    UVEC4 fitFrom[WORLDS];             // particles near the surface: first of the core, how many, first of the rock, how many
    UVEC4 net[FITS];              // over rock and iron of each: first knot, how many, first corner, cells
    VEC4 homeHeat[FITS];          // Kelvin in the same as they were built: a + b r^2 + c r^4, r from 0 to 1
    VEC4 vapor;                   // x: 1 = hot and thin matter is drawn as a cloud, y: how opaque that is, z: and the dust in
                                  // what is cooler, w: -
    VEC4 swirl[2];                // two sets of swirls in the cloud: how long the gas has been drawing them out, how much
                                  // of each is seen, how fine they are, which part of the block they come from
    VEC4 gulp[MAX_HOLES];         // while it is played back: place of a black hole, how near to it matter is gone (0 = there
                                  // is none)
    VEC4 hole[MAX_HOLES];         // of a scene with stars: place, horizon (0 = there is none)
    VEC4 holeDisc[MAX_HOLES];     // axis that matter goes around it by, as long as that reaches out in horizons, how it glows, 0 to 1
    VEC4 gas;                     // x: how opaque it is to its own light, per density and length, y: how opaque it is drawn,
                                  // per mass and area, z: speed at the end of the ramp in any scene, 0 = the usual,
                                  // w: how many planets there are beside its stars
    VEC4 space;                   // x: how bright the sky is (0 = black), y: shown time, for what boils and goes around,
                                  // z: how many stars there are, w: 1 where that goes too fast to be seen
    VEC4 star[MAX_STARS];         // place of what is left of it, and radius when it was whole
    VEC4 starLook[MAX_STARS];     // x: how whole it can be, 0 to 1, y: which one it is, see ownWay(), z: where its
                                  // disc ends, in radii, w: how much light it gives, in Suns
    VEC4 starColor[MAX_STARS];    // of its light, w: how bright a point it is from afar
    UVEC4 starFrom[MAX_STARS];    // the particles that say how its outside lies: the first one and how many
    VEC4 globe[MAX_POINTS];       // planets beside stars, the nearest to the eye first: place, radius that they are drawn with
    VEC4 globeLook[MAX_POINTS];   // x: what share of that they have, y: Earth masses, z: which one it is, w: what a black hole
                                  // does to it, 0 = nothing .. 1 = it has melted .. 2 = it is torn
    VEC4 globeLong[MAX_POINTS];   // the way in which that draws it out, w: how many times longer than wide it is
    VEC4 spot[STAR_SPOTS];        // on each star, see markStars() in gpu/space.h
    VEC4 arc[STAR_ARCS];
    VEC4 arcWay[STAR_ARCS];
    VEC4 sea;                     // x: 1 = there is a sea of lava, y: share of its particles that carry a raft of crust,
                                  // z: how wide a raft is, w: -
    VEC4 galaxy[4];               // the middle of each
    VEC4 starlight;               // of galaxies: x: stars that the picture shows per mass where the unit is one dot long, y: how sharp
                                  // each is: dots from its middle to where it is 0.6 times as bright, z: how opaque dust is, w: dots
                                  // that the GPU draws as one point at most
    UVEC4 sorts;                  // of galaxies: the particles are gas up to x, stars up to y, z: how many stars the GPU can draw in
                                  // time, w: how many dots the picture of the dust is high
    VEC4 sortMass;                // of one particle of gas, of the stars, of dark matter, w: how bright a star is on average
};

// What a knot of a net has found out.
struct NetKnot {
    VEC4 at;     // place, and how much of the skin is whole around it
    VEC4 heat;   // Kelvin, that as a share of what it was at home, time since a shock and its energy, see shock.glsl
    VEC4 light;  // of hot matter around, or the paint of a data view; how much of the matter around has felt that shock
};

// What a knot of the net over a sea of lava has found out.
struct SeaKnot {
    VEC4 at;     // place, and how closed the sea is there
    VEC4 way;    // which way it looks, Kelvin
    VEC4 light;  // of hot matter around, or the paint of a data view, and how much gas hangs above
};
// A piece of crust drifts with the particle that carries it.
struct SeaRaft {
    VEC4 at;     // place, and how far it has sunk: a distance squared that is added to that of any point
    UVEC4 own;   // how it moves, a number of its own, which body, Kelvin
};

// Screen-space-thick antialiased segment.
struct LineSegment {
    VEC4 a;       // xyz, half width in pixels
    VEC4 b;       // xyz, dash period in pixels (0 = solid)
    VEC4 colorA;
    VEC4 colorB;
    VEC4 extra;   // x: 1 = coordinates are already pixels, 2 = and it has no dark edge, y: occlusion strength, z: dash phase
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
static_assert(sizeof(NetKnot) == 48);
static_assert(sizeof(SeaKnot) == 48);
static_assert(6 * SEA_REGIONS * SEA_REGIONS * SEA_NEAR >= 6 * SEA_CELLS * SEA_CELLS);  // sea_high.comp borrows the lists
static_assert(sizeof(SeaRaft) == 32);
}  // namespace theia::gpu
#endif
#endif
