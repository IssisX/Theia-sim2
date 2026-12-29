// Lowest and highest ground of a planet, in its radii.
const float RELIEF_LOW = -0.044, RELIEF_HIGH = 0.040;
const float LAND_LOW = RELIEF_LOW - 0.02;     // nothing is below that, however deep a crack is
const float AMONG_PEAKS = RELIEF_HIGH + 0.02;  // for an eye below that land.vert draws the ground, not net.vert
