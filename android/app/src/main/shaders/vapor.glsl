// Rock vapor as a cloud. Particles that are hot and thin are summed up in boxes of cells around Earth, each box twice as wide
// as the one inside it. vapor_gather.comp fills them, vapor_join.comp adds what a wide box holds to the finer one inside,
// vapor_light.comp lets the sun in, and vapor.frag looks through all of it. Needs particle.glsl.
const ivec3 VAPOR_BOX = ivec3(VAPOR_SIDE, VAPOR_SIDE, VAPOR_HIGH);
const uint VAPOR_CELLS = uint(VAPOR_SIDE * VAPOR_SIDE * VAPOR_HIGH);

float vaporCell(int k) { return VAPOR_CELL * float(1 << k); }
uint vaporIndex(int k, ivec3 at) { return uint(at.x + VAPOR_SIDE * (at.y + VAPOR_SIDE * (at.z + VAPOR_HIGH * k))); }
ivec3 vaporAt(uint c) { return ivec3(c % uint(VAPOR_SIDE), (c / uint(VAPOR_SIDE)) % uint(VAPOR_SIDE), c / uint(VAPOR_SIDE * VAPOR_SIDE)); }

// The larger cells for how the cloud moves.
const ivec3 FLOW_BOX = VAPOR_BOX / VAPOR_FLOW;
uint flowIndex(int k, ivec3 at) { return uint(at.x + FLOW_BOX.x * (at.y + FLOW_BOX.y * (at.z + FLOW_BOX.z * k))); }

// How a smooth spot is shared out among three cells in a row, `f` cells off the middle one.
void splineShares(vec3 f, out vec3 w[3]) { w = vec3[3](0.5 * (0.5 - f) * (0.5 - f), 0.75 - f * f, 0.5 * (0.5 + f) * (0.5 + f)); }

// The finest box that a point lies in, `margin` cells from its walls.
int vaporBox(vec3 d, float margin) {
    vec3 far = abs(d) / (VAPOR_CELL * (0.5 * vec3(VAPOR_BOX) - margin));
    return int(ceil(log2(max(max(far.x, max(far.y, far.z)), 1.0))));
}

// The cloud ends with the widest box: 1 inside, less near its walls, 0 from two cells before them. Out there every particle
// is a ball, however hot.
float vaporReach(vec3 d) {
    vec3 left = 0.5 * vec3(VAPOR_BOX) - abs(d) / vaporCell(VAPOR_BOXES - 1);
    return clamp(0.25 * (min(left.x, min(left.y, left.z)) - 2.0), 0.0, 1.0);
}

// How much of a particle is cloud rather than a drop or a part of a body: too hot for drops to last, and thin, or beyond
// the critical point of rock (6200 K), where nothing has a surface any more. A cut through the planet still shows its layers.
float vaporShare(float rho, float tempK) {
    float held = condensedShare(rho) * (cutOpen() ? 1.0 : 1.0 - smoothstep(5000.0, 6200.0, tempK));
    return (1.0 - held) * smoothstep(2100.0, 2900.0, tempK);
}

// Of hot gas one sees the tops of its clouds, where rock condenses. The denser it is, the deeper and hotter.
float vaporSeen(float rho, float tempK) { return min(tempK, 2300.0 * pow(max(rho * 23094.0, 1.0), 0.10)); }
