// Light on the ground view: the sun, with what stands in its way, and hot matter around. Needs particle.glsl.
layout(set = 0, binding = 6) uniform sampler2D shadowTex;

// Share of the sun that reaches a point.
float sunAt(vec3 p) {
    if (!grounded()) return 1.0;
    vec3 d = p - fr.planet.xyz;
    vec2 at = vec2(dot(d, fr.sunRight.xyz), dot(d, fr.sunUp.xyz)) / SHADOW_HALF * 0.5 + 0.5;
    if (any(lessThan(at, vec2(0.0))) || any(greaterThan(at, vec2(1.0)))) return 1.0;
    float r = ballRadius(1.0, false);  // neighbors in the same skin are not in each other's way
    float depth = 0.5 + 0.5 * (dot(d, fr.sun.xyz) + 3.6 * r) / SHADOW_DEPTH;
    float turn = 6.2832 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float open_ = 0.0;
    const int LOOKUPS = 6;
    for (int k = 0; k < LOOKUPS; ++k) {
        float a = turn + 2.39996 * float(k), s = sqrt((float(k) + 0.5) / float(LOOKUPS)) * 1.3 * r / SHADOW_HALF * 0.5;
        open_ += step(textureLod(shadowTex, at + s * vec2(cos(a), sin(a)), 0.0).r, depth);
    }
    return mix(1.0, open_ / float(LOOKUPS), fr.groundLook.y);
}
