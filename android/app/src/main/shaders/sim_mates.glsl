// What a particle's neighbors ask about besides its position, in 128 bits, so that it takes one load:
//   x: velocity x (21 bits), upper part of y (11)   y: rest of y (10), z (21), iron (1)
//   z: 1 / h (16), P / (Omega rho^2) (16)           w: density (12), sound speed (12), shear switch (8)
// Everyone works with these rounded numbers, for itself too. That keeps forces exactly opposite, and what
// pressure does to motion is what it takes from heat. Velocities come in steps of cfg.speedStep, 0.2 m/s in planets. The
// others are the upper bits of a float above its smallest value, so pressure is good to 1 in 4000 and h to 1 in 8000.
// Density and sound speed only steer viscosity: 1 in 250 will do. In star gas the pressure drops one digit more,
// cfg.pushDrop, for twice the range: thin hot gas around a black hole is a trillion times as stiff as a star's middle.
const uint LEAST_INV_H = 0x3D000000u;    // 2^-5
const uint LEAST_PUSH = 0x3B800000u;     // 2^-8, which stands for zero
const uint LEAST_DENSITY = 0x31800000u;  // 2^-28
const uint LEAST_SOUND = 0x37800000u;    // 2^-16

uint shortFloat(float x, uint least, int drop, uint most) {
    uint bits = max(floatBitsToUint(max(x, 0.0)), least) - least;
    return min((bits + (1u << (drop - 1))) >> drop, most);
}

uvec4 packMate(vec3 v, float invH, float push, float rho, float sound, float shear, bool iron) {
    uvec3 q = uvec3(ivec3(round(clamp(v / cfg.speedStep, -1048575.0, 1048575.0)))) & 0x1FFFFFu;
    return uvec4(q.x << 11 | q.y >> 10, q.y << 22 | q.z << 1 | uint(iron),
                 shortFloat(invH, LEAST_INV_H, 11, 0xFFFFu) << 16 | shortFloat(push + 0.00390625, LEAST_PUSH, int(cfg.pushDrop), 0xFFFFu),
                 shortFloat(rho, LEAST_DENSITY, 16, 0xFFFu) << 20 | shortFloat(sound, LEAST_SOUND, 16, 0xFFFu) << 8 |
                     uint(clamp(shear, 0.0, 1.0) * 255.0 + 0.5));
}

// Four of them side by side.
struct Mates { vec4 vx, vy, vz, invH, push, rho, sound, shear, iron; };

Mates unpackMates(uvec4 a, uvec4 b, uvec4 c, uvec4 d) {
    uvec4 x = uvec4(a.x, b.x, c.x, d.x), y = uvec4(a.y, b.y, c.y, d.y);
    uvec4 z = uvec4(a.z, b.z, c.z, d.z), w = uvec4(a.w, b.w, c.w, d.w);
    Mates m;
    m.vx = cfg.speedStep * vec4(ivec4(x) >> 11);
    m.vy = cfg.speedStep * vec4(ivec4(x << 21 | y >> 11) >> 11);
    m.vz = cfg.speedStep * vec4(ivec4(y << 10) >> 11);
    m.iron = vec4(y & 1u);
    m.invH = uintBitsToFloat((z >> 16 << 11) + LEAST_INV_H);
    m.push = uintBitsToFloat(((z & 0xFFFFu) << cfg.pushDrop) + LEAST_PUSH) - 0.00390625;
    m.rho = uintBitsToFloat((w >> 20 << 16) + LEAST_DENSITY);
    m.sound = uintBitsToFloat(((w >> 8 & 0xFFFu) << 16) + LEAST_SOUND);
    m.shear = vec4(w & 0xFFu) / 255.0;
    return m;
}
