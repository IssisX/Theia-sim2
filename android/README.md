# Theia for Android

Native giant-impact simulator: Kotlin and Compose on top of C++20 and Vulkan 1.3.
Needs Android 13 or newer and a GPU with Vulkan 1.3. Made for the Galaxy Z Fold 6.

Steps marked **not tried** follow the tools' documentation but have not been run for this project.

## How it works

- **Engine:** Vulkan 1.3 directly, without a rendering library, because solver and renderer share the same GPU
  buffers and one queue. Kotlin and Compose only draw the controls.
- **Physics, all on the GPU:** self-gravity with an 8-way tree, smoothed-particle hydrodynamics with variable
  smoothing length, the Tillotson equation of state for iron and silicate, artificial viscosity, shock heating and
  radiative cooling. A leapfrog integrator picks its step from the current sound-crossing time and acceleration, so
  steps shrink during core impacts.
- **Nobody holds up the rest without need:** all particles share one step, so the most demanding one sets it. Two
  things made a few of them demand too much. Viscosity now counts only as far as it acts, not where core and mantle
  slide past each other. And rock at the point where its last liquid boils off no longer passes for something stiffer
  than solid rock: the Tillotson formula gave such a wisp a sound speed of 100 km/s and more.
- **Gravity in three stages:** groups of 64 neighboring particles walk the tree together and turn the pull of all that
  is far away into one Taylor series. Each leaf of eight particles takes that series over, adds what is far from it
  alone, and keeps a short list of the rest. A particle reads the series and adds up its leaf's list. A mass joins a
  series only where the error stays small against the pull that acts there anyway.
- **The search is shared too:** the same walk, once every four steps, finds the neighbors for pressure. Pressure acts
  on every step, gravity as one push per four steps.
- **Few memory reads,** which are probably what holds a phone GPU back: what neighbors ask about besides a position
  is packed into one 128-bit read, and eight positions into three.
- **Made for lockstep:** a phone GPU moves up to 128 particles in step, so one that takes a branch or runs long holds
  up the others. The searches therefore only set bits and turn them into lists afterward. And no particle reaches
  further than its list of 128 neighbors lasts. Without that limit a few loose ones, whose reach is wide because
  matter around them is thin, had up to 35,000, nearly all at the rim of their reach where nothing is felt.
- **Quick to open:** what the GPU driver makes of the app's shaders stays in the app's code cache, so only the first
  start after an update waits for it. Damaged data, or data of another driver, is not used.
- **Particles:** 10,000 to 250,000, all of equal mass. Position, velocity, mass, density, internal energy,
  temperature, material, phase and clump live in packed GPU buffers; Kotlin never touches them. A scene with a very light
  body beside giants takes more of them than chosen, so that this one gets 48 at least.
- **Cooling is 500 times faster than in nature** by default, so the disk condenses within hours of simulated time.
  The setup panel can set it to the real rate or turn it off.
- **Smoothness:** the physics is cut into slices that fit between display frames and stays four steps ahead of the
  picture. The picture runs on its own clock: exactly at the chosen pace while the GPU keeps up, otherwise at the even
  pace it can manage. Between two physics results every particle follows the curve that fits its positions and
  velocities at both ends, so slow motion has no jumps. Each picture goes to the GPU ahead of the physics and is meant
  for one refresh of the display: one that the GPU will have it ready for, and at an even distance from the one before.
  What it shows goes by the time between those two refreshes, so a slower picture makes a longer gap and never a jolt.
- **Setup:** changed planets are in the next picture at any particle count. Their density, temperature and surface follow
  from the layers they are built of, so the picture does not wait for the solver. That starts a quarter of a second
  after the last change.
- **Spin:** Earth and Theia can turn before they meet, with the orbit or against it, up to nine turns in 24 hours, which
  is a day of 2.7 hours. Much faster, planets would not hold together. A turning planet is staged flattened, and while it
  settles the solver pushes it outward as the turning would, so it has the right shape at the moment of START. On the
  setup page it turns in the picture as fast as it will in the run. Angular momentum counts the spins from the start.
- **Crust:** both planets begin with darker and lighter slabs of rock and glowing seams between them. That is paint on
  the particles, and the physics knows nothing of it. It shows how a planet turns and, in the crash, where its rock
  goes. What melts loses it. Saved runs get it too.
- **Small, cold worlds:** besides Earth and Theia, two worlds can meet that weigh as much as Pluto together. They start
  at -10 °F and hit at about 2,500 mph, an eighth of Theia's speed, so next to nothing melts and their rock is strong: it
  holds its shape until it is bent too far, then it breaks, and what is broken rubs. The model is that of Collins, Melosh
  and Ivanov (2004) with the numbers of Denton and others (2026). Such a world can come off in one piece, or stick to the
  other and turn with it. At Earth's size the same strength changed nothing that could be seen, because what flies there
  is molten. So only small worlds have it, and Earth and Theia crash as before, to the last bit. An hour of small worlds
  takes about four times as long to calculate, because the steps are that much shorter. So the solver begins only shortly
  before they touch: until then they fly as they are along the way their gravity and bulges give them, which costs next to
  nothing, and the picture slows down into the crash. Every recorded moment holds the
  stress in the rock and how broken it is, so a branch or a loaded run goes on under the same load. They have no air, no
  lava, no shock engine and no "Real rock".
- **Stars:** balls of hot gas that carry their own weight, from a tenth of a Sun to 60 Suns, on the same solver as the
  planets. Inside they are built as Eddington's models of stars are. What pushes back is the pressure of the gas and of the
  light caught in it: next to nothing in the Sun, but much of it in heavy stars and where streams of gas crash into each
  other. Such a scene counts in masses and radii of the Sun, where a planet is hardly more than a few particles: beside stars
  it is one heavy point, and the picture paints it (see below). A hole takes it in whole. The gas of a star stops
  it, gets its speed, its spin and the heat of the crash, and carries its mass along from then on. Nothing burns in there:
  stars do not age or explode, and none collapses into a black hole, however much gas comes together. Gas cools only by
  spreading out, because within hours stars lose next to nothing by shining.
- **Black holes:** one heavy point each, up to 20 million Suns, that pulls on everything and is pulled itself. Close to it
  Newton's law is wrong: orbits turn about it, and there is no way back from too near. A small formula puts that right within
  a hundredth for matter that falls in from far away (Wegg 2012, arXiv:1202.5336, his potential C). Three horizons out, where
  nothing circles any more, or where a turn would take less than a minute or two, matter is swallowed: the hole takes over its
  mass and momentum, and the sums of energy and spin still add up. Two holes are one as soon as they are three horizons of
  both apart; the waves in space that real ones send out are not calculated. Near planets a hole weighs ten Suns at most. The one that
  tears up Earth is as heavy as Jupiter and 18 feet across, so a ring marks its place, and it swallows what comes within
  1,250 miles.
- **Stars and holes, calculated or painted:** calculated are where the gas goes, how dense and hot it is, and the way of
  light: a hole bends the picture of all that is behind it, its own disc included, as Einstein's formula has it. So is how
  far a crash has got into a star: only a shock raises the entropy of its gas, and the far side stays a calm sun until it
  gets there. Painted are the sky, always the same Milky Way, and all that is finer than a particle: boiling cells, spots,
  arcs and corona of a star, threads in the gas, and the glowing disc around a hole. That disc grows from the inside out
  while the hole takes gas in, fades over hours like the light of real stars that a hole has torn, and lies the way that
  gas went around. The recording tells how much, so it is the same live and played back. Beside another hole it ends where
  the pull of that one wins. On a busy phone the picture of stars is drawn smaller, down to 68 %, or to 45 % where it
  would stutter, and brought to size.
- **Planets beside stars:** from afar a point of light with a ring around it, dark when it passes in front of a star. Track
  one, and the camera flies up to its day side: it is a ball, and it stays in the picture wherever it goes. Calculated are
  its size, what light falls on it from all stars and discs of holes, and how hot that makes its ground. Painted is what
  such a ground looks like: lava close to a star, then bare rock, desert, seas with clouds, and ice. Where a hole tears it
  apart is calculated too: there its pull is stronger than what holds the planet together. That it is drawn out and melts
  on the way there, and is a stream of fire from then on, is painted. Light from right behind a hole comes around it on
  all sides, so a planet there is seen as a ring. When the hole has taken it in, the camera flies back to the whole scene.
- **Pace:** the slider offers the paces the phone can hold with the particles in use and ends at full speed, which has
  no upper limit. Moving it always changes something.
- **Load and heat:** physics gets all GPU time that drawing leaves, and the window has a picture to spare, so neither
  waits for the screen. Pictures get every dot of the display, also while things move, and physics gives way to them. Only
  where fewer than about 30 pictures a second would come do they get coarser, planets and balls down to 84 % of the
  display's resolution, stars down to 45 %. With **Full sharpness** ticked on the Look page (off at first) they never do:
  then heavy moments show fewer pictures instead, down to 5 a second. A quarter of a second after the last
  movement the picture gets every pixel. Beside physics, pictures get three quarters
  of the GPU's time at most. Where physics lags behind the pace asked for, they get no more than half of it as long as
  they would move by less than two dots from one to the next: so there are fewer of them, down to 20 or 30 a second in
  most cases. A finger on the scene has all of them back until it lifts, even on a hot phone. When Android reports severe heat, the app goes down to half of the GPU's time for pictures and physics
  together, a quarter in critical heat, and the screen says so. Android's forecast of heat does not count:
  on the Fold 6 it spoke of heat while the phone was cool. With particles on "Auto", the app measures the phone's GPU
  after every update and picks the most particles that play at normal pace with room to spare.
- **Shock waves:** the solver smears a shock over a few particles, but it knows when each of them was squeezed hardest and
  how hard. Every particle notes that, also in the recording, and the picture draws a thin sheet of light where a front is
  at the shown moment. So fronts are sharp at any particle count and move evenly in slow motion, forward and backward.
  They light up what they reach: both planets' faces, and the drops that fly out with a glowing tail. The flash of the
  first touch and the hot vapor between the drops are thinner than a particle, so these two are drawn. Place, moment,
  direction and strength come from the power that the solver finds in the fronts. A long run thins out its recording, but
  not around a hit.
- **Debris rain:** rock that an impact threw up and that comes back burns on its way down, the brighter the faster it
  falls, and lands as a fireball that lights the ground around it and drives a ring of vapor over it. Which rock falls and
  how fast is the simulation's own, and a landing is a shock that the solver noted at the surface, later than eleven minutes
  after a strong hit: before that it is the hit's own. The thin vapor that rock burns in is not simulated, and the fireball
  is smaller than a particle, so these are drawn. Gas that falls as part of the vapor cloud has no flame. While rock rains
  the sun stands lower, so that the glow lights the scene.
- **Vapor cloud:** rock too hot and too thin for drops is a glowing cloud that one can look into, not a heap of balls. Its
  particles are summed up in three boxes of 64 x 64 x 40 cells around Earth, the finest cells 330 miles wide, and the
  picture looks through them at a quarter of its size. They end ten Earth radii out, six above and below: what flies on
  from there is balls again. Where the cloud is, how dense and how hot, and how it moves are the simulation's own. The wisps in it are finer than a cell, so these are drawn, but they drift and wind up at the speed that
  the gas has. Of hot gas one sees the tops of its clouds, where rock condenses, at 2300 K and more the denser it is. Above
  the critical point of rock, about 6200 K, nothing has a surface, so there it is cloud at any density, unless the planets
  are cut open. The sun shines into it, a planet throws its shadow through it, and its light falls on the rocks around.
- **Crust that cracks:** part of "Real planets". The other one's pull stretches a planet before they touch, Theia by up to a
  quarter, and cold crust cannot stretch: it breaks into plates, and lava glows in the gaps. Where they open, how wide and
  which way comes from the simulated shape: the plates keep their size, so the gaps take up all that the ground has gained,
  across the pull. Below 5 % nothing breaks, so Earth hardly does, and small worlds never. The bulge of a planet that turns
  fast is as old as its crust and breaks nothing. Plates and gaps are finer than a particle, so their pattern is drawn.
- **Magma ocean:** a box to tick on the Look page, on at first. After the hit, Earth is a closed sea of lava instead of a
  heap of balls. A net of up to 64 x 64 cells for each side of a cube around the planet lies on its uppermost rock, a cell
  about as wide as a particle, and takes height, heat and motion from the particles there. Hot, the sea turns over in
  cells with dark rims; as it cools, crust grows from their middles and drifts with the rock under it, and the cracks
  between glow the wider the hotter it is below and the faster the pieces part. Above rock that still boils no crust
  lasts. When it grows and where first is up to the simulation's own temperatures; the skin of the lava, its pieces and
  cracks are finer than a particle, so these are drawn, from how fast rock of a known age cools. Whole crust and small
  worlds stay as they are. Where hot rock rises in domes too steep for the net, balls show it, with the same lava on
  them. With "Cooling" at 650 Earth is still molten after two days, at 5,000 the crust closes at about hour 40.
- **Shock engine:** a box to tick, off at first. Artificial viscosity makes a shock by braking particles that approach each
  other, and it cannot tell a shock from matter that is gently squeezed. With the shock engine every particle also knows how
  the speed changes around it, and of a pair only the jump is braked that this does not explain (Frontiere, Raskin & Owen,
  arXiv:1605.00725). Fronts come out half as thick, for about a fifth more work per step. It counts from the next cycle of
  steps on, so it can be switched in the middle of a run. Every recorded moment notes which engines the run had until then,
  so a saved run and the comparison tell whether it was on, off or on for a part. The night lab always runs without it, so
  that one map compares like with like.
- **Real rock:** a box to tick on the start page, off at first. The usual rock and iron are formulas that know no latent heat:
  they warm up evenly, and whether something is molten or vapor is read off the temperature. Real rock comes from measured
  tables instead. Melting takes up 1.04 MJ/kg at 2155 K and boiling much more, both depend on the pressure, liquid and vapor
  mix in one particle, and vapor that cools condenses again, loses its pressure and falls back. The mantle is forsterite
  (Stewart et al. 2019, doi:10.5281/zenodo.3478631), the core an iron alloy as light as Earth's (Fe85Si15, Stewart 2020,
  doi:10.5281/zenodo.3866550), both equations of state of the ANEOS kind that were fitted to experiments. `tools/make_rock.py`
  samples them down to 199 densities by 136 energies, 0.4 MB, which every step reads instead of the formula. Planets are
  built from the same tables, so it counts from the start of a run and stays as it was then. Hot rock shines no brighter than
  the tops of its clouds, at 2300 K: without that all vapor would be gone within minutes. Angle and speed that leave a moon
  are not quite the same as with the simple rock, so the start page has other marks and other words for it, and the
  night lab a map of its own.
- **Shock inside:** lets the fronts shine through the rock on their way through mantles and cores and out at the far side.
  Best together with "Cut open". The Look page has a box to tick for each of these, for sound and for vibration.
- **Sound and vibration:** the app makes the sound itself from what the solver measures, nothing of it is recorded. A hit
  is a deep blow, the stronger the lower, and the shock fronts behind it roar for as long as they are strong. All of it
  keeps the pace of the picture, in a replay too, and stops when time does. Every hit is felt once, the stronger the
  longer, from a quarter of a second to a little over one.
- **Solid or soft:** every particle is an opaque, lit ball with its true depth, and the iron core shines through the
  rock in front of it. Balls so deep inside that nothing of them can show are left out. The Fuzziness setting blends
  that into a glowing volume: loose matter first, and a crust that is still whole only past the middle of the range. The
  vapor cloud gets softer along with it. At 0, the default, nothing is blurred, sorted or blended, which is also the cheapest way to draw.
- **The controls** are one column at the left of the open screen, ranked by what matters: before the start the ready-made
  crashes, then angle and speed, then a line for every other setting; in a run the clock far
  larger than all else, then time line and speed; and the button to press next at the foot. Whatever can be tapped lies on
  a lighter field, and what is only there to be read does not. A tap on a line opens its slider right there. Crash, Look,
  Data and Runs open in the same place, and nothing else covers the picture. While something plays and nobody touches
  them, the controls fold down to clock and pause.
  On the cover screen the same page lies below the picture. Dragging a slider sets it; in the setup a tap on its left or
  right half moves it one step. A page that goes on below what fits has a button "More" at its foot. Speeds are in miles
  per hour.
- **Pick what comes out:** the ready-made crashes are named after what they leave, with a small picture of it: one big
  moon, a swarm of small ones, just a ring, a Theia that survives, nothing. One tap sets angle, speed and Theia's mass;
  every slider stays there to change it. Under the list stands what tests of the picked one came to, and at which hour. As
  soon as a slider moves, "My own" holds what it was moved to, also after a restart, so trying another crash costs nothing.
  Two more crashes stand below, between small, cold worlds: "Stuck" and "Torn off". The line "Worlds" switches any crash
  between Earth's size and small.
- **Stars, black holes:** the second name at the top of the crash page leads to nine ready-made scenes: a black hole tears a
  star apart, takes its outer layers, pulls it into one long streak or swallows it whole, one as heavy as Jupiter draws
  Earth out like dough, two Suns merge head-on or after a dance, a star of ten Suns eats a small one, and two are blown to bits.
  Under each name stands what tests of it came to. How near and how fast, and the mass of both, are sliders. On two of them a
  mark shows where nothing of the star holds together (half the distance at which tides begin to tear it: Guillochon &
  Ramirez-Ruiz 2013, arXiv:1206.2350). In the picture a ring around the hole shows where the tearing starts. Runs of scenes
  are recorded, played back, branched, saved and compared like all others. The night lab knows planets only.
- **Sandbox:** the third name there. Any mix of up to eight planets, stars and black holes, four of them holes: start from one
  of eight ready-made scenes, from two giant holes that merge between three stars to six worlds that fall together, or from
  your own. "Planet", "Star" and "Black hole" put another body in. A tap on a body, in the picture or in the list, opens how
  heavy it is and what it does about the one it goes by: falls in, circles, flies past, let go. It keeps doing that, however
  you drag it or change what it goes by, and whatever circles it comes along. Dragged beside another one it does the same about
  that one. What the others do about each other stays as it is, whatever is added, dragged, taken away or made heavier or
  lighter: two stars that are about to crash still crash when a black hole is put beside them, and two that dance around each
  other still dance. A scene that you come back to still knows all that, after a look at another one, after the app was closed
  or out of a saved run. What gets heavier pushes away what it could tear or touch, and the slider brings all back the way it
  went. What you have just added comes nearer when you make it lighter, so a small
  black hole is there within hours too, not days. Its arrow throws a body. Dashed lines show the ways until the first two meet,
  at which speed that is, and the ring in which a hole tears. Who only circles is shown once around. Of two that meet far later
  the last time around is shown too.
  Bodies cannot be put into each other.
  Every planet wears a surface with mountains and cracks, air and, once it is hit, a sea of lava of its own. Each shows another
  side of the two surfaces that are made, in rock of another color.
- **Galaxies:** the name after that. The Milky Way meets Andromeda: a disc of stars, a disc of gas, a ball of old stars in the
  middle and dark matter around each of them, with the masses that are measured for ours (McMillan 2017) and for its neighbor.
  Nothing of what follows is drawn by hand. They pull tails out of each other, the gas runs into itself and lights new stars
  where it gets dense (Schmidt's law), they come back and sink into one. How near, how fast and how heavy they are, are
  sliders. An hour of the solver is 50 million years here, and the clock counts in these. A galaxy is built with exactly the
  soft pull that the solver has, or it would swell by itself. Every star in the picture is a point of its own: its color goes
  by how old it is and where it was born, and what is dark is dust in front of stars, worked out from the gas on the way to
  the eye, until so many stars were born in it that their light blows it away. Pink clouds are gas around stars just born.
  The camera button **Night sky** stands on Earth, which goes with one star of the Milky Way's disc: 27,000 light-years from
  its middle, as ours. Both galaxies there are those of the simulation. The mountains, the lake and the few thousand nearest
  stars are painted, and Earth picks the hour of the night at which Andromeda is high. They start 310,000 light-years apart. The real ones are 2.5 million
  light-years apart, and it is about even odds whether they meet within ten billion years (Sawala and others 2025).
- **Synestia:** one of the ready-made crashes, two halves that hit fast and nearly head-on while both turn as fast as they
  can. They part, meet again, and what is left is no planet any more but a spinning, glowing doughnut of rock vapor (Lock &
  Stewart 2017, doi:10.1002/2016JE005239). It takes real rock: with the simple one the vapor falls back within two hours. So
  it ticks that box for itself, and the next crash has it as it was before.
- **The Moon range** is an outline on the sliders for angle and speed: with both knobs in it, every crash tried left a
  Moon's mass or more in orbit. It moves with Theia's mass, reaches to grazing hits when Theia comes no faster than escape
  speed, and comes from 128 crashes of 10,000 particles over 14 hours. It is no forecast: other seeds and more particles
  can end differently, and outside of it some crashes leave a Moon's mass too.
- **Liquid skin:** closes the balls into one molten surface with a sheen. At every pixel a small plane is fitted to
  the balls around it; loose drops stay drops. It invents nothing: shape, color and holes come from the particles. The
  crust of a whole planet is closed already and stays as it is.
- **Cut open:** leaves out everything above the plane the planets move in, so cores, layers and mixing lie open. It
  works with balls, glow and liquid skin, live and in replay.
- **Camera:** Auto frames what matters and moves by itself. The first turn or pinch switches to Manual, and from then on
  nothing but your fingers moves the view: not the debris, not START, not the next crash, until another button is tapped.
  It stands still in space, whatever merges or flies apart there. Only if neither planet of a new crash can be seen from
  there, or the planet has drifted out of the picture while you were out of the app, it looks for them once. Around a body that you track one finger turns the view, and the camera goes on following it.
- **Ground:** a camera button that puts you on Earth, near the place Theia hits, looking up. One finger looks around, two
  fingers walk, a pinch narrows the view. The rock under you is the simulated one and carries you along: it turns with a
  spinning Earth, forward and backward, and is torn away with it. The sun stands still in space there, planets throw
  shadows, and hot rock lights what is around it. With "Real planets" you stand among the mountains of the crust, with
  finer rock near your feet, and with "Sunlight" under a blue sky that dies with the crust. Where rock comes over your
  head you see it glow until you are on top again. With "Real planets" off the balls of a body lie flat in its surface,
  so that the ground looks like ground. The view turns by itself with what there is to see: Theia, the impact, later the
  largest piece.
- **Nothing hidden:** glow only brightens what is there, apart from flash and vapor of an impact, see "Shock waves". Loose debris that is too thin to act as a fluid is drawn as
  the ball of rock or iron each particle stands for.
- **Replay:** the GPU writes 24 bytes per particle at regular simulated times, 32 in small worlds. The recording is a nameless file in the
  app's cache, at most 4 GB and a quarter of the free storage, so 24 simulated hours of 250,000 particles fit with a
  frame every 2.7 minutes. It ends with the app, but not without a copy, see "Nothing to lose". With little free
  storage it uses 384 MB of memory instead. "Branch from here" loads a frame back into the solver and drops the later ones.
  A replay stops the run only as long as you look at it: "Live" lets it go on, and so does leaving the app, unless you
  had paused it before.
- **Saved runs:** Save keeps the whole recording and all that the solver needs in one file per run, in the app's own
  storage. Load opens that file in place, so it takes no time to copy: the run is back as it was left, paused, ready to
  replay, branch or go on. A file takes at most half of the free storage; if that is not enough it keeps fewer frames,
  evenly spread. A save is always finished, also when the app is swiped away or the run is stopped meanwhile. Runs
  saved by the first versions of the app hold only settings and results. Those from before shock fronts were noted show
  the flash of an impact, but the fronts only as a glow.
- **Last in line:** the app asks the GPU driver to put it behind everything else that draws. Other apps, and the
  app's own controls, which Android draws, need not wait until a portion of physics is through.
- **Out of sight:** a run goes on when you leave the app or turn the screen off, as fast as the GPU can and without
  drawing. A silent notification shows how far it is and has a Stop button. **Swiping the app away from the recent apps
  stops the run and closes the app.** "Auto-pause" on the run page says where it pauses, so that a forgotten run ends
  somewhere: at every 24 or 48 simulated hours (48 at first) or never. The phone then alerts you, and Continue in that
  message goes on without opening the app. However long a run gets, the recording stays as large as it is: when full, it
  keeps every second moment. Heat protection stays on, and off the charger the run waits below 15 %
  battery until there is power again. It also survives Android closing the app's window.
- **Night lab:** crash after crash without you, 20,000 particles each, over 8 angles and 7 speeds, with the planets you
  have in Setup. In the morning a map shows how many Moon masses each crash left in orbit, or that Theia flew off or is
  still circling. Tap the squares you want: they stay marked, and Start runs only those. With nothing marked it runs all
  56, every second angle and speed first, so that a short night gives a coarse map of everything, and the next night goes
  on where this one stopped. It leaves the GPU idle 30 % of the time
  and runs only on the charger: pull the plug and it pauses until the phone charges again. A box you have to tick lets
  it run on battery, and even then it stops at 15 %, so that the alarm still rings.
- **Nothing to lose:** a run that was never saved is there again at the next start, paused, and the clock calls it "your
  last run". It is written to a file when
  the app is closed, when you leave it paused, when the phone restarts and when the GPU driver stops responding. While a
  run goes on, the app also makes a smaller copy, 256 MB at most: every minute at first, every ten minutes in the end.
  So a crash or a dead battery costs a tenth of the time the run has been going, and frames to look back on. Whatever
  would cost an unsaved run asks for a second tap: "New crash", "Branch from here", another particle count and opening another run.
- **Nothing starts by itself:** only a tap on START does. One that waits for the planets to settle is off as soon as
  anything about the crash changes, and START takes no tap in the moment it appears, where "New crash" was.

The interface uses [IBM Plex](https://github.com/IBM/plex) under the SIL Open Font License 1.1; its text is in
`app/src/main/assets/licenses`.

## What has been checked

Every push runs the solver tests, the Kotlin tests, lint, the APK build and an APK check on GitHub. The solver
and the renderer run there and on the development machine on Mesa's CPU Vulkan driver, not on a phone GPU.
With `[emulator]` in its message, a commit also starts the app in an emulator there, which takes about a quarter of an
hour. `[emulator crash restart]` runs only these parts of it; `tools/emulator_smoke.sh` lists them all.

| Checked | Result |
| --- | --- |
| 320 native tests: log, EOS, measured rock, planet builder, crust, orbits, the scene builder and its touch, GPU device, sort, solver, cooling, small worlds, snapshots, clump finder, recorder, saved run files, blasts, quality control, sharing out the GPU's time, display clock, framing, name tags and trails, view from the ground, debris rain, vapor cloud, magma ocean, scenes of stars and black holes, their discs, gas, light and sky, galaxies, engine | pass |
| 140 Kotlin tests: ready-made crashes and scenes, state decoding, gestures, hits, sound, vibration, formats, mappings, layouts, saved runs, settings, night lab | pass |
| Canonical impact with 10,000 / 20,000 / 50,000 / 100,000 particles, 6 simulated hours | energy drift 0.00 / 0.04 / 0.05 / 0.04 %, angular momentum drift 0.12 / 0.15 / 0.15 / 0.15 %, escaping 0.24 / 0.23 / 0.25 / 0.21 % |
| Same runs, what orbits at the end | disk 1.76 / 1.75 / 1.65 / 1.75 lunar masses |
| Canonical impact with 250,000 particles, 24 simulated hours | energy drift at most 0.08 %, angular momentum drift 0.20 % after 6 hours and 0.59 % at the end; disk 1.75 lunar masses, 1.48 of them in one moon seed; 0 validation errors |
| A planet alone at nine turns a day, 16,384 particles, 3 simulated hours | keeps its spin within 0.04 % and its radius at the equator within 6.4 %; energy drift 0.13 %. At 65 % of the speed at which the equator would lift off it still held its shape, at 70 % it did not; the sliders reach 63 % for Earth and 67.5 % for Theia |
| The canonical impact on an Earth that turns nine times a day, with the orbit, not at all, against it; 12,000 particles, 14 simulated hours, one run each | disk 2.63, 1.60, 0.35 lunar masses |
| The other presets, 10,000 particles, 5 simulated hours | energy drift at most 0.13 %, angular momentum drift at most 0.35 %; in "Theia survives" Theia survives and escapes |
| Crashes named after moons and rings, 40,000 particles, 13 to 21 simulated hours, one run each | "One big moon": one of 1.2 lunar masses from hour 9 on, 0.5 % heavier at hour 21; "Moon swarm": six lumps of 0.2 to 0.7 at hour 17; "Just a ring": 1.5 in orbit at hour 12, the largest lump 0.3 at hour 14; "Equal halves": 3.8 in orbit in lumps of at most 0.2 |
| Small worlds, "Torn off", 40,000 particles, 16 simulated hours, one run | the little world leaves in one piece, with 17 of its 20 % of the mass and its iron core open, and hits again 4.3 hours after the first time; most of it then joins the other, and from hour 8 on a lump of 6.5 % of both, a quarter of it iron, goes around once in 11 hours, still so at the end; energy drift at most 0.2 %, angular momentum drift 0.2 % |
| Small worlds, "Stuck", 40,000 particles, 6 simulated hours, one run | the two never part again, and from hour 3 on they turn as one body with a hump; energy drift 0.17 %, angular momentum drift 0.18 % |
| Both with 10,000 particles, 16 simulated hours, one run each | "Torn off": the little world hits again 3.6 hours after the first time and crumbles, most of it joins the other, and a lump of 3.8 % of both stays in orbit from hour 8 on; in four more crashes to hour 11, with other seeds, 4 to 5 %. "Stuck": a lump that is not round, nothing in orbit. Energy drift at most 0.5 %, angular momentum drift 0.3 % |
| Small worlds that fly to their crash as they are, against the solver all the way, 4,096 particles | 360 steps less; shortly before they touch places are off by 0.05 % and speeds by 0.7 %. "Torn off" with 10,000 particles: the hit at hour 0.99 in both, the second one at 5.0 and 5.1, the lump that stays in orbit the same |
| A world 1.4 times as long as wide left alone for an hour, 4,096 particles | small and cold it keeps its shape, 1.36 to 1.40; with the mass of Earth it swings between 1.40 and 0.75 |
| Small worlds that go on from a recorded moment a quarter of an hour after the hit, 4,096 particles, against the run that never stopped | ten minutes later speeds are off by 1.3 mph; without the recorded stress it would be 25 mph |
| Crash of Earth and Theia in the app with and without small worlds, 10,000 particles, 1.1 simulated hours, shock engine off and on | the recorded runs are equal byte for byte |
| Impacts at the ends of the sliders, 10,000 particles, 4 simulated hours | energy drift at most 0.07 %, during the hardest impacts up to 0.4 %; angular momentum drift at most 0.54 % |
| Memory reads per particle and round of four steps at 250,000 particles, counted | about 2,250, before the last rework about 8,000; time not measured on a phone GPU |
| Work of such a round for groups of 128 particles in step, counted from the real list lengths and Mesa's open compiler for the Adreno 750 | 2.8 times less than before the search was made for lockstep after an impact, 1.9 times less before it; time not measured on a phone GPU |
| Solver before and after that rework, six random arrangements of 16,384 particles, 6 simulated hours | disk 1.65 and 1.66 lunar masses, largest moon seed 1.01 and 1.08, energy drift at most 0.09 and 0.02 % |
| The step length in use against a fifth of it, 8,192 particles, an hour after contact | shock heat 2 and 4 % higher in the two hardest impacts, 7 % in the usual one, 38 % in a grazing one that hardly heats; molten share at most 1.4 points apart |
| Waiting for the GPU driver at the first start and at later ones, Mesa's open driver for the Adreno 750 on a computer | 530 ms, then 20 ms; not measured on a phone |
| A stand-in GPU driver that refuses one of the app's shaders, or crashes on it | the app goes around it by asking in two other ways, with the shader as it was before optimization and without the driver's own optimizer: at once, or after a crash from the next start on; if all fail, the screen names the shader |
| Solver, engine and camera tests with every shader in that second form | all pass |
| A run of 250,000 particles saved after 3 hours, opened by another process, continued | 229 MB, written in 1.1 s, opened in 0.1 s on a computer; same picture, same numbers |
| The app's own logic for saving, loading, deleting, leaving and closing, and its background service, with stand-ins for Android | every step as described above, also with a damaged file, a full phone, a GPU driver that gives up, the app ended by Android or by a restart of the phone or gone without a word in the middle of a run, and the app left, stopped, swiped away or opened again while a run is still being written |
| Random taps on every control, faster than fingers: about 75,000 on the engine, checked for wrong memory access, undefined behavior and threads in each other's way, and long rounds on the app's own logic | no crash, no hang, no invalid number any more; the five mistakes they found are fixed |
| The app's real buttons, sliders and pages pressed at random on top of the real logic, files and solver, folding, leaving and coming back in between: 6,900 steps | no crash, no hang, no invalid number, no button without effect |
| A stand-in for Android that keeps every image of the window while the app is left | the app lets go after a second at most and the run goes on; before, it hung for good |
| All native tests on an ARM processor, the kind in the phone, with every push | all pass, a run repeats bit for bit |
| What the CPU driver of all these tests hides and a phone may not: operations whose result Vulkan leaves open, missing waits between GPU jobs, GPU memory that starts out full of garbage; native tests and 16,000 random taps | the three mistakes this showed are fixed, nothing else found |
| All native tests, with every push, with each division, root, sine, exp, log and pow in the shaders off by an amount that Vulkan allows, once all of them too large and once all too small (`native-tests/loose_glslc.py`) | all pass; with the mistake put back that turned the picture black on the phone, one fails. It also showed that light beside a hole must not be turned with a GPU's own sine: stars could sit up to one and a half dots away from their names. Energy drift through an impact 0.035 instead of 0.029 % |
| A stand-in GPU that gives up at eight different moments of a run | the run is kept to its last recorded moment each time; before, the app crashed each time |
| The report, with a crash record made from Android's own description of the format | names the signal, the thread and its calls |
| The picture with and without the balls deep inside, 250,000 particles, 32 moments: from two sides, cut open, liquid skin, half soft | at most 60 of 4 million pixels differ |
| Picture against the bare particles at the same moment | everything the solver holds can be seen, including loose debris |
| Shock front through Earth, 16,384 particles | deep inside, the time noted grows with the way from the place of the impact (correlation 0.92), neighbors differ by 19 simulated seconds in the median. Before the impact 8 particles have noted something strong enough to show; nothing is drawn before the first blast. 27 minutes later all that it went through still note one |
| Shock engine, head-on hit of two equal planets, 60,000 particles: thickness of the four fronts in two moments before they reach the far side | 0.15, 0.18, 0.21 and 0.23 Earth radii without it, 0.08, 0.10, 0.12 and 0.11 with it; energy drift 0.03 % and 0.10 % through a 45 degree hit; "One big moon" with 40,000 particles leaves one of 1.2 Moon masses with either |
| Real rock against the simple one, the default crash four times with 8,000 particles | 74 to 77 % of the disk is from Theia instead of 69 to 70 %, all vapor 1.4 instead of 6 %, energy drift 0.04 instead of 0.10 %; the ready-made crashes with 40,000 particles: one moon of 0.74 Moon masses instead of 1.2, a swarm of 3 instead of 7, the others as before |
| Real rock off, against the version before it: three crashes, one with the shock engine | every recorded moment has the same bits |
| Real rock without the limit of 2300 K for its glow | 0.2 instead of 5 % of all matter is vapor 8 hours after two equal halves met: it freezes out at once |
| Cost of real rock, counted for the Adreno 750 with Mesa's compiler | 932 instead of 1,142 instructions for the pass that uses it most, half the reads there, 2 % more steps; not measured on the phone yet |
| "Synestia" with 40,000 particles, to hour 9 | the halves meet again at hour 3.8. At hour 6 the inside turns as one, at 0.4 to 0.5 of the speed of an orbit, from 1.6 Earth radii on it orbits, and 13 Moon masses lie further out than 1.2 Earth radii, up to 1 to 2 Earth radii above the middle. It still glows at hour 9. With the simple rock and 12,000 particles it is one molten body at hour 7 |
| Vapor cloud on and off, live and in the replay, thermal and data views, at full softness | on, there is 1.7 to 2.4 times as much fire in the picture while rock boils, and nothing changes before the impact and in data views; at full softness the cloud is as soft as the rest; off, the picture is what it was |
| Magma ocean, a 47 degree crash with 40,000 particles, Cooling at 5,000 from hour 15 | the surface cools from 5,500 K at hour 20 to 4,800 K at hour 28; crust closes from the poles, nearly everywhere at hour 40. A picture at hour 34 takes 351 ms on a computer without a GPU, 425 ms with the switch off; not measured on the phone yet |
| Fine detail in what a hit throws out, at 0.2, 0.4, 0.6, 0.8 and 1.0 of Fuzziness | falls at every step, to 0.39 of the first with the vapor cloud and to 0.24 without; before, the cloud gave way to dots, and half was left |
| The share of a second that physics gets, worked out from a Fold 6's own times with 250,000 particles of small worlds and 17 ms for a picture | 610 ms cool and 305 ms in severe heat, where nearly all of the picture stands still; before, 250 and about 80. Not measured on the phone yet |
| The order of the particles, 100,000 of them, a crash of 34 degrees at 1.25 times escape speed at hour 4.2, both worlds 4 Earth radii off the middle | gravity takes a twelfth of the time and a whole round of steps a third of it, on a computer; off by 0.15 % in the median instead of 0.21 %. 182 of 1,563 groups searched the tree alone, now 6. The Fold 6 fell from 37 to 5 steps a second in this crash before; the new one is not measured there yet |
| Two planets 5, 20 and 250 Earth radii off the middle, 60,000 particles | as much work as in the middle; with the order before, 575 of 937 groups searched alone at 20 |
| Hot debris beyond the cloud, 2.5 hours after the start of a crash at 2.5 times escape speed | with the cloud on it is as visible as with the cloud off |
| Cost of the vapor cloud, counted for the Adreno 750 with Mesa's compiler | 519 instructions and 31 atomic additions for each particle in it, 364 instructions for each step of the look into it, at most 64 steps for one of 16 pixels; not measured on the phone yet |
| Shock waves and shock inside, alone and together, at softness 0, 0.5 and 1, whole and cut open | each adds its own light; both switched off, the picture is the same as before, but for dots where two balls lie at exactly the same depth |
| Sound of a usual impact at normal pace, made on a computer | half a second at its loudest, 10 dB quieter after two seconds, over after six; never beyond full scale; a second of it takes 17 ms of work. Not heard on a phone yet |
| Going on from a moment in the middle of a hit | what came later is forgotten, the hit counts once and with its new strength |
| What they cost, 250,000 particles, 1856 x 2160, software GPU | 11 to 22 % more time per picture during the hit, 4 to 8 % hours later, not measured on the phone yet |
| Softness 0, 0.5 and 1, live and in replay, all views and overlays | 0 validation errors; softness 1 matches the earlier soft picture pixel for pixel at half resolution |
| Liquid skin and cut open, alone and together, at softness 0, 0.5 and 1 in all four views | 0 validation errors; switched off, the picture is the same as before, but for dots where two balls lie at exactly the same depth |
| Crust that cracks, against pictures without it, 60,000 and 250,000 particles | 0 of 60,000 dots differ at the start, 1 on an Earth that turns nine times a day, 0 on small worlds; close to the hit twice to five times as many dots of Theia glow |
| A whole crust with liquid skin on and off, thermal and material view | the same picture; before, the core was painted over the crust a second time, a big blue disc in every hit |
| Draw time of a moment in the crash, 32,768 particles, 1856 x 2160, on a CPU: balls, liquid skin, cut open, both | 172, 307, 122, 206 ms; not measured on a phone GPU |
| Draw time at softness 0 against the earlier soft picture, 65,536 particles, 1856 x 2160, on a CPU | 175 ms against 418 ms; not measured on a phone GPU |
| Same seed and settings twice, through the impact | all 27 recorded frames identical |
| Pass times of a Galaxy Z Fold 6 at 150,000 particles played back through the governor, the budget and the display clock, 8.4 to 26 ms a picture, with and without other apps on the GPU | the GPU is idle less than 2 % of the time and at most 0.2 % of the pictures miss their moment; before, 8 to 13 % idle |
| The same while pictures get up to 1.5 times as slow and fast again, every 3 seconds something holds the GPU up, or a finger is on the screen | what moves goes as far as the time from one picture to the next in 97.7 to 100 % of the pictures; with a finger 63 to 68 % before. Not measured on the phone yet |
| A stand-in for a phone's display and the way Android feeds it, 60 and 120 Hz, six settings, physics at full speed | 60 pictures per second, at most 2 % of them off the beat; before, 46 to 60 per second and 14 to 58 % off |
| Evenness at 60 frames per second at full speed, at 4 times and at a twentieth of normal pace, through an impact, with a GPU that is the limit | the shown time never jumps or stands still |
| Same run with and without a window, leaving twice, through the impact | all 27 recorded frames identical, 0 validation errors |
| Background run: heat, low battery, Stop, pause at the set hour, Continue | as described above, on a computer with stand-ins for Android |
| Android 16 emulator: app left for the home screen, screen off, window closed by Android, Stop in the notification | the run goes on in each case, its picture is back on return, Stop pauses it |
| Android 16 emulator: app closed from the home screen or taken out of the recent apps in the middle of a run | the run stops at once and the process ends |
| Android 16 emulator: after that, after Android ended the app out of sight, after a crash while the run stood paused, and after a restart of the phone in the middle of a run | at the next start the run that was never saved is there again, paused where it was |
| Recording of 24 simulated hours, 262,144 particles, on a computer's disk | 538 frames in 3.2 GB, 10 MB of them in memory |
| Night lab in the app's own logic with the real engine: next crash with the screen off, charger pulled in the middle of a crash and while its planets settle, and back, box ticked, battery low, Stop, taking a crash over, 33 fixed steps and four robots | all as described above |
| View from the ground on a computer's processor, 30,000 particles, 1160 by 1080 | balls: a picture takes about as long as from orbit, about five times as long while Theia fills the sky; mountains and sky: about four times as long as from orbit |
| A star like the Sun left alone, at rest and in flight, 4,096 particles, 1.6 simulated hours | keeps its radius within 1 %, 10 million K in its middle; energy drift at most 0.12 % |
| A star that passes a hole of 100,000 Suns, 4,096 particles, against what the setup page foretells | nearest at 14.1 radii of the Sun after 0.705 hours, foretold 14.0 and 0.706: torn, a quarter still holds together, 39 % leaves for good. At 74.8, outside of the ring, it stays whole |
| A star that a hole of 10 million Suns swallows, 4,096 particles | all of its mass and momentum are the hole's, energy off by 0.001 %; a branch from before brings it back |
| Two Suns that fall into each other, and two that hit head-on at 6.5 million mph, 4,096 particles | one star of 1.86 Suns, 6.8 % leaves; everything leaves, 164 million K at the hottest |
| Earth past a hole as heavy as Jupiter, with the simple and with real rock, 4,096 particles | 36 and 35 % still hold together after 45 minutes, 28 and 26 % leave; energy drift 0.01 % |
| Two Earths that crash into each other right before such a hole and fall in, 4,096 particles | energy off by 0.3 %, before it was 2.7 % |
| An Earth that falls into such a hole from one side, 4,000 particles | the hole goes on with the planet's momentum, 0.0004 % of it is missing; before 0.6 % |
| A star thrown at a hole of 1,000 Suns at more than half the speed of light, 4,096 particles | 94 % of it is swallowed, energy off by 0.005 %; before, it flew through the hole, and energy was off by 4 %. A hole that is lost in the width of one particle still goes right through |
| 24,856 random edits of the 17 ready-made scenes, 8 in a row: add, remove, weigh, drag, choose what it does | nobody else changes who it goes with or what it does; of the arrows thrown by hand that have nothing to do with an edit 2.0 % change, all where something so heavy pushes others apart, at most 1.6-fold. When every edit read that from places and speeds, one in eight changed who goes with whom. After such rows 48 of 12,743 bodies go over to another one when they are dragged by 2 % of their distance, most of them as they were told to circle where nothing can; before 2,001 |
| 13,600 such edits, and after each one the scene opened again from the numbers of its bodies, as when one comes back to it | all 51,472 bodies go by whom they did and do what they did; from places and speeds alone one scene in four told something else |
| 14,268 drags after such rows of edits, with 954 bodies thrown by hand that stay behind when the one they went by is dragged away | nine in ten are as fast about their neighbors as before, to within half; the others still go by the dragged one, or now by one that is faster itself |
| 112 bodies of the ready-made scenes or put beside them, their mass slid up to the most, down to the least and back in 8,000 steps | all is where it was and as fast, and nothing jumps: a mass 1.3 % bigger moves nothing by more than 0.8 % of its distance. Before, a slide up and back left others up to 14 times as far away |
| 48 random scenes of the Sandbox, 3,000 particles, 1 to 9 simulated hours | energy off by 0.8 % at most, 0.1 % on average |
| A scene that goes on from a branch or out of a file, against the run that never stopped | 35 moments, at most 0.0007 radii of the Sun apart |
| The ready-made scenes with 10,000 particles, one run each | what stands under their names |
| Where stars, gas and names near a hole are seen, 697 places and eyes from 2.5 to 49 horizons away, against the exact way of light | 0.04 horizons off on average, 0.13 at most; before 0.37 and 1.17. When two holes change places in depth, the picture changes no more than in any other step; before, 3.5 times as much |
| Names, their lines and the texts about the two rings after a crash, 2,304 views of two crashes from all around | a line goes through a text 30 times and across another line 51 times; before, 1,857 and 1,045 times. No text lies on a planet that leaves room for it |
| Whether a planet beside two to four black holes sits in the ring of its name, 384 places | in all of them, at most a third of a dot off its middle; before, 108 were outside of it |
| Pictures of scenes with GPU memory that starts out full of garbage and with every step that Vulkan leaves open, also saved, opened, played back and branched | a value nobody had set and an overflow are fixed, nothing else found |
| Vulkan validation including synchronization, every engine action | 0 errors; the same check reports 1,464 hazards when the barriers are removed |

**How far to trust the numbers:** a single run says little about the moon. What orbits in the end depends on how the
largest fragment falls back, and that changes with every detail. Random arrangements of 8,192 particles, same impact,
6 hours:

| | Disk, lunar masses | Largest moon seed |
| --- | --- | --- |
| This solver, 20 arrangements | 1.2 to 2.1, mean 1.6 | 0.2 to 1.3, mean 0.6 |
| The first, slower solver, 6 arrangements | 1.1 to 1.9, mean 1.5 | 0.3 to 1.3, mean 0.6 |

So the faster solver shows no loss.

**The night lab's first map,** computed on a computer with 10,000 particles, one crash each, Theia 13 % of the mass.
Moon masses in orbit after 12 hours; *gone*: Theia survived and flew off; *back*: it is still circling and will hit
again.

| Speed | 10° | 20° | 30° | 40° | 50° | 60° | 70° | 80° |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 2.00× | 0.0 | gone | gone | gone | gone | gone | gone | gone |
| 1.70× | 0.0 | 0.0 | gone | gone | gone | gone | gone | gone |
| 1.40× | 0.0 | 0.0 | 0.3 | gone | gone | gone | gone | gone |
| 1.20× | 0.0 | 0.0 | 0.1 | 0.5 | gone | gone | gone | gone |
| 1.10× | 0.0 | 0.0 | 0.1 | 1.0 | back | gone | gone | gone |
| 1.05× | 0.0 | 0.0 | 0.1 | 1.3 | back | back | back | back |
| 1.00× | 0.0 | 0.0 | 0.0 | 1.2 | 2.3 | back | back | back |

Moon material stays up in a narrow band only: slow, and off center by 40 to 50°. That is where the published runs find
it too. The phone plays each crash on for as long as Theia is coming back, up to 23.5 hours, so *back* gets rarer there.

[Published runs](https://www2.boulder.swri.edu/~robin/canup2004a.pdf) of this kind of impact with 20,000 to 120,000
particles put at most 1.5 to 2.1 lunar masses into the disk. Whether a moon seed survives in one piece is
[only settled above three million particles](https://ar5iv.labs.arxiv.org/html/2210.01814), more than a phone can run.

**On the real phone:** early builds ran on a Galaxy Z Fold 6 on 2026-12-23. What came back: at first far too slow and
blurry, with controls that covered the picture; then usable, but crawling at the highest particle count and slowed
down for heat on a cool phone; then saved runs that opened at the start, and a run that went on after the app was
swiped away. What is described above is the answer to those reports, and to the ones from later builds that ran there since.
**Stars and black holes** ran there on 2026-12-29 and were choppy: 5 to 20 pictures a second with 100,000 particles. A day
later, with 150,000 of them, a black hole beside a star and three planets came at 33 to 44 a second and was reported smooth,
eight planets at 12 to 48. Still open: how fast a run goes on with the screen off, whether other apps stay fluid meanwhile,
heat over a long run, the feel of the vibration, the sound from its speakers, folding on the real hinge, and the colors on
the OLED panel.

## Get the APK

Every push that touches `android/` builds the app:
[Android workflow runs](https://github.com/IssisX/Theia-sim2/actions/workflows/android.yml).

### As an update of the app on the phone

What the workflow leaves behind is **unsigned** (artifact `theia-apk-unsigned`), so it cannot be installed as it is.
Android takes a build as an update, and keeps saved runs and settings, only if it carries the same key as the app on the
phone and a higher version number. `tools/sign_apk.py` makes sure of both, or writes nothing:

```sh
export THEIA_KEYSTORE_PASSWORD=...
python3 android/tools/sign_apk.py app-release-unsigned.apk HANDED_OUT_LAST.apk KEYSTORE Theia-Impact-3D.apk
```

It compares the new build with the APK handed out last: same app, higher version (the number of the workflow run), and
the key with the fingerprint `cbdb95ac...`, which every APK handed out so far has. Only builds whose workflow run is
green are signed. The key is with the owner, outside of this repository, and no signing key belongs in here. Without
that key there is no update, only a new app: keep a copy of it.

The result installs over the app with a tap in **My Files**, or with `adb install -r`. If Samsung **Auto Blocker** stops
the install, turn it off under Settings > Security and privacy, install, and turn it on again.

A commit with `[emulator update]` in its message lets the workflow do that on Android 16: it installs the build that was
handed out before, changes a setting, saves a run, installs the new build over it, and looks for both. If that fails, the
workflow run is red. Other parts may follow `update` in the brackets, not come before it.

### Over ADB (not tried)

From a computer, with USB debugging on:

```sh
adb install -r Theia-Impact-3D.apk
```

From Termux on the phone itself, over wireless debugging:

1. `pkg install android-tools`
2. Settings > Developer options > Wireless debugging: turn it on.
3. Tap **Pair device with pairing code** and keep that dialog visible next to Termux (split screen).
4. `adb pair localhost:PAIRING_PORT`, then type the code. The port is the one in the dialog.
5. `adb connect localhost:PORT`. This port is the one on the main Wireless debugging page, not the pairing port.
6. `adb install -r ~/storage/downloads/Theia-Impact-3D.apk`

### How it does on the phone

The app keeps notes, at most 256 KB, on the phone: how long the GPU driver took, every run with its simulated hours,
steps and pictures per second, how many of those came off the beat, the GPU time of each pass, how far energy and spin
have drifted and what orbits, the temperature and current of the battery, how the app was left, how it ended and, after a
crash, where. Speed, and what each part of a picture costs, is noted every ten seconds at first and
every ten minutes in the end.
**Copy report** at the end of the Data page puts the latest 40 KB of that on the clipboard.

**Let Claude see this app**, below it, keeps one file up to date where you want it, for example in your Google Drive. You
pick the place once, on the phone's own save screen, and Android then lets the app write to that one file and nothing
else. In it are the report, the app's settings and up to five pictures of the screen: the planets before the hit, the hit
and what came later. The app looks every 15 seconds while it is open, writes at most every two minutes and when you leave
it, and only if there is something new. Switched off, it lets go of the file and leaves it where it is.

From a computer, the same lines can be read while they are written:

```sh
adb logcat -s theia
```

### "App not installed" or `INSTALL_FAILED_UPDATE_INCOMPATIBLE`

The app is called **Theia Impact 3D** and has the id `com.issisx.theiaimpact3d`, so it installs next to any other
Theia app. Only a copy of itself can be in the way, one with another key: a build of your own, or one from a workflow run
before number 72, which signed each APK with a throwaway key.

**Do not uninstall it to get around this: that deletes the saved runs and settings on the phone.** The key that is on the
phone decides, so find out which APK was installed first. `INSTALL_FAILED_VERSION_DOWNGRADE` means that the app on the
phone is the newer one.

## Build on a computer

Needs JDK 17 or newer (the workflow uses 21) and the Android SDK with these packages:

```sh
sdkmanager "platforms;android-36" "ndk;30.0.16248370" "cmake;3.31.5"
cd android
./gradlew assembleRelease -Psign=debug      # app/build/outputs/apk/release/app-release.apk
./gradlew testDebugUnitTest lintDebug
```

`ANDROID_HOME` must point to the SDK, or `local.properties` must contain `sdk.dir=/path/to/sdk`.
The workflow runs these Gradle tasks on Linux, without `-Psign=debug`: that signs with the key of the computer, so such
a build is no update for an app that was handed out (see above).

The physics, data code and GPU solver also run without Android, on any Vulkan 1.3 driver. On Ubuntu 24.04:

```sh
sudo apt install mesa-vulkan-drivers vulkan-validationlayers libvulkan-dev glslc cmake ninja-build g++
cmake -S android/native-tests -B build/native -G Ninja
cmake --build build/native
ctest --test-dir build/native --output-on-failure
```

## Build in Termux on the phone (not tried)

Google's NDK has no tools that run on an ARM phone. This uses the community rebuild
[lzhiyong/termux-ndk](https://github.com/lzhiyong/termux-ndk), which is the same NDK version, 30.0.16248370, with
ARM tools including `glslc`. It is not an official Google release. Use Termux from
[F-Droid](https://f-droid.org/packages/com.termux/), and plan for several GB of free space.

```sh
pkg update
pkg install git openjdk-21 aapt2 cmake ninja wget unzip xz-utils
export ANDROID_HOME=$HOME/Android/Sdk
export JAVA_HOME=$PREFIX/lib/jvm/java-21-openjdk
mkdir -p $ANDROID_HOME/cmdline-tools $ANDROID_HOME/ndk
```

SDK: download "Command line tools only" for Linux from
<https://developer.android.com/studio#command-line-tools-only>, then:

```sh
unzip ~/storage/downloads/commandlinetools-linux-*.zip -d $ANDROID_HOME/cmdline-tools
mv $ANDROID_HOME/cmdline-tools/cmdline-tools $ANDROID_HOME/cmdline-tools/latest
termux-fix-shebang $ANDROID_HOME/cmdline-tools/latest/bin/*
$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager "platforms;android-36" "build-tools;35.0.0"
```

NDK:

```sh
wget https://github.com/lzhiyong/termux-ndk/releases/download/android-ndk/android-ndk-r30-aarch64.tar.xz
echo "b72c72f94583c5b4e717c82b383fe9daae60fd9fa76f50cc4e51ccc1c2d4c336  android-ndk-r30-aarch64.tar.xz" | sha256sum -c
tar xf android-ndk-r30-aarch64.tar.xz
mv android-ndk-r30 $ANDROID_HOME/ndk/30.0.16248370
```

The checksum is of the file as downloaded on 2026-12-23. The project may replace that file later.

Build:

```sh
mkdir -p ~/.gradle
echo "android.aapt2FromMavenOverride=$PREFIX/bin/aapt2" >> ~/.gradle/gradle.properties
git clone https://github.com/IssisX/Theia-sim2 && cd Theia-sim2/android
printf 'sdk.dir=%s\ncmake.dir=%s\n' "$ANDROID_HOME" "$PREFIX" > local.properties
./gradlew assembleRelease -Psign=debug --no-daemon
termux-open app/build/outputs/apk/release/app-release.apk
```

If Android kills Termux with "signal 9", keep Termux in the foreground and retry with
`--no-parallel -Dorg.gradle.jvmargs=-Xmx2g`.
