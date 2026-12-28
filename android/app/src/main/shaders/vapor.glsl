// Rock vapor as a cloud. Particles that are hot and thin are summed up in boxes of cells around Earth, each box twice as wide
// as the one inside it. vapor_gather.comp fills them, vapor_join.comp adds what a wide box holds to the finer one inside,
// vapor_light.comp lets the sun in, and vapor.frag looks through all of it. Needs particle.glsl.
const ivec3 VAPOR_BOX = ivec3(VAPOR_SIDE, VAPOR_SIDE, VAPOR_HIGH);
const uint VAPOR_CELLS = uint(VAPOR_SIDE * VAPOR_SIDE * VAPOR_HIGH);

float vaporCell(int k) { return VAPOR_CELL * float(1 << k); }
uint vaporIndex(int k, ivec3 at) { return uint(at.x + VAPOR_SIDE * (at.y + VAPOR_SIDE * (at.z + VAPOR_HIGH * k))); }
ivec3 vaporAt(uint c) { return ivec3(c % uint(VAPOR_SIDE), (c / uint(VAPOR_SIDE)) % uint(VAPOR_SIDE), c / uint(VAPOR_SIDE * VAPOR_SIDE)); }

// The finest box that a point lies in, `margin` cells from its walls.
int vaporBox(vec3 d, float margin) {
    vec3 far = abs(d) / (VAPOR_CELL * (0.5 * vec3(VAPOR_BOX) - margin));
    return int(ceil(log2(max(max(far.x, max(far.y, far.z)), 1.0))));
}

// How much of a particle is cloud rather than a drop or a part of a body: thin, and too hot for drops to last.
float vaporShare(float rho, float tempK) { return (1.0 - condensedShare(rho)) * smoothstep(2100.0, 2900.0, tempK); }
