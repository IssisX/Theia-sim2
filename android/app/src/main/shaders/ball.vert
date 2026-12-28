#version 460
// Each listed particle becomes a camera-facing square around an opaque sphere. The square sits at
// the sphere's nearest point, so hidden balls fail the depth test before they are shaded.
#include "particle_color.glsl"
#include "front.glsl"
#include "shock.glsl"
layout(std430, set = 0, binding = 4) readonly buffer VisibleBlock { uint visible[]; };
layout(std430, set = 0, binding = 5) readonly buffer LampBlock { int lamp[]; };

layout(location = 0) out vec3 vAt;           // where on the square, in radii. On the ground: along the ray, in the view
layout(location = 1) flat out vec4 vGlow;     // light of its own (data views: paint), view depth of the center
layout(location = 2) flat out vec4 vCrust;    // sunlit color, radius
layout(location = 3) flat out vec4 vBody;     // view-space normal of the body it is part of, weight
layout(location = 4) flat out vec4 vCenter;   // on the ground, in the view (right, up, backward), and how flat it lies

// Light of the hot matter around. `share`: how much the ball is part of a body with the normal `n`.
vec3 lampsAt(vec3 p, vec3 n, float share) {
    vec3 sum = vec3(0.0);
    uint count = uint(lamp[0]);
    for (uint k = 0u; k < count; ++k) {
        uint q = LAMP_HEAD + k * LAMP_WORDS;
        vec3 to = intBitsToFloat(ivec3(lamp[q], lamp[q + 1u], lamp[q + 2u])) - p;
        float d2 = dot(to, to);
        float facing = mix(0.35, max(dot(n, to) * inversesqrt(max(d2, 1e-6)) - 0.08, 0.0), share);
        sum += intBitsToFloat(ivec3(lamp[q + 4u], lamp[q + 5u], lamp[q + 6u])) * (facing / (d2 + 0.25 * LAMP_CELL * LAMP_CELL));
    }
    return sum * fr.lamps.x;
}

void main() {
    RenderParticle p = part[visible[uint(gl_VertexIndex) >> 2]];
    vec2 corner = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    vAt = vec3(corner, 0.0);
    Look l = unpackLook(p);
    float z = dot(p.posH.xyz - fr.camPos.xyz, fr.camForward.xyz);

    // Balls below a pixel stay a pixel wide and dim instead of flickering.
    float pixel = z * 2.0 / (fr.camPos.w * fr.target.y);
    float real = ballRadius(l.rho, l.iron), r = max(real, 0.8 * pixel);
    float dim = real / r;

    vec3 glow, crust = vec3(0.0);
    if (fr.mode.x == VIEW_THERMAL) {
        vec2 light = crustLight(l);
        glow = thermalGlow(l).rgb * light.x;
        if (fr.shock.x > 0.0 || l.rain) glow += shockGlow(l);
        glow /= 1.0 + 0.25 * max(glow.r, max(glow.g, glow.b));  // white-hot balls keep their shape
        crust = crustColor(l.iron) * light.y;
    } else {
        glow = dataColor(p, l);
    }
    vec3 n = octDecodeN(unpackSnorm2x16(p.attr.w));
    float body = condensedShare(l.rho) * smoothstep(0.12, 0.32, l.surface);  // deeper down the normal is noise
    // Each triangle takes these from its first corner.
    if (fr.lamps.x > 0.0 && fr.mode.x == VIEW_THERMAL && (gl_VertexIndex & 1) == 0) glow += crust * lampsAt(p.posH.xyz, n, body);
    vGlow = vec4(markColor(glow, l) * dim, z);
    vCrust = vec4(crust * dim, r);

    vBody = vec4(dot(n, fr.camRight.xyz), dot(n, fr.camUp.xyz), -dot(n, fr.camForward.xyz), body);

    // The balls on a cut lie in a flat face, wherever the surface of their body is.
    if (cutOpen() && aboveCut(p.posH.xyz) > -1.6 * r)
        vBody = vec4(fr.camRight.z, fr.camUp.z, -fr.camForward.z, condensedShare(l.rho));

    vec3 world = p.posH.xyz + (fr.camRight.xyz * corner.x + fr.camUp.xyz * corner.y) * r;
    float front = r;
    vCenter = vec4(0.0);
    if (grounded()) {
        // From close by a ball in the ground is a plate, and many of them lie behind each other: the frame has to be
        // tight. Pulled along its normal the plate is a sphere, and every ray from the eye stays a ray. What the eye
        // sees of a sphere ends in a circle, and a square around that, pushed back, is the frame.
        vec3 c = p.posH.xyz - fr.camPos.xyz, axis = vBody.xyz;
        float flat_ = mix(1.0, 3.5, body * fr.groundLook.y), size = plateSize(r, flat_);
        vCenter = vec4(dot(c, fr.camRight.xyz), dot(c, fr.camUp.xyz), -z, flat_);
        vec3 far = vCenter.xyz + axis * (dot(vCenter.xyz, axis) * (flat_ - 1.0));
        float open_ = 1.0 - size * size / dot(far, far);
        if (open_ <= 0.0) {  // the eye is inside
            gl_Position = vec4(0.0, 0.0, 0.0, -1.0);
            return;
        }
        vec3 side = cross(far, axis);
        side = dot(side, side) > 1e-6 * dot(far, far) ? normalize(side) : normalize(cross(far, vec3(0.31, 0.95, 0.05)));
        vec3 up = cross(side, normalize(far));
        vAt = far * sqrt(open_) + (side * corner.x + up * corner.y) * (1.01 * size);
        vAt -= axis * (dot(vAt, axis) * (1.0 - 1.0 / flat_));
        world = fr.camPos.xyz + fr.camRight.xyz * vAt.x + fr.camUp.xyz * vAt.y - fr.camForward.xyz * vAt.z;
        front = size * sqrt(max(1.0 - axis.z * axis.z * (1.0 - 1.0 / (flat_ * flat_)), 0.0));
    }
    gl_Position = fr.viewProj * vec4(world, 1.0);
    gl_Position.z = gl_Position.w * min(fr.range.x / max(z - front, 1e-6), 1.0);
}
