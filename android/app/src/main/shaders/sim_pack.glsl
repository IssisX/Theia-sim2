// The eight particles of a leaf in three rows of `scratch`, for passes that look at all of them. Row 0: the
// leaf's lowest corner, then its extent along x, y, z and its largest smoothing length, 8 bits each, rounded
// up. Rows 1, 2: 32 bits a particle, 9 for each coordinate as a share of the extent, 5 for its smoothing
// length: the square root of the share it lacks of the largest, which is fine where they are alike and still
// tells a dense particle from a loose one. The rounding, a thousandth of the leaf, is far below what gravity
// between neighbors is softened over, and the search for neighbors allows for it.
const uvec4 PACK_LEAST = uvec4(uvec3(0x3C800000u), 0x3B800000u);  // 2^-6 and 2^-8, the smallest that 8 bits stand for
const float PACK_STEPS = 511.0;

// Extents and largest smoothing length of a leaf, from the last word of its row 0.
vec4 packedSize(uint bits) {
    return uintBitsToFloat(((uvec4(bits, bits >> 8, bits >> 16, bits >> 24) & 255u) << 19) + PACK_LEAST);
}

uint packSize(vec4 size) {
    uvec4 most = PACK_LEAST + (255u << 19);
    uvec4 q = (clamp(floatBitsToUint(size), PACK_LEAST, most) - PACK_LEAST + 0x7FFFFu) >> 19;
    return q.x | q.y << 8 | q.z << 16 | q.w << 24;
}

// How far off a packed place may be.
float packRounding(vec4 size) { return 0.6 * length(size.xyz) / PACK_STEPS; }

// Where four particles are as seen from `from`, which is given from the leaf's lowest corner.
void packedOffsets(uvec4 row, vec3 from, vec3 size, out vec4 dx, out vec4 dy, out vec4 dz) {
    vec3 grain = size / PACK_STEPS;
    dx = from.x - grain.x * vec4(row & 511u);
    dy = from.y - grain.y * vec4((row >> 9) & 511u);
    dz = from.z - grain.z * vec4((row >> 18) & 511u);
}
