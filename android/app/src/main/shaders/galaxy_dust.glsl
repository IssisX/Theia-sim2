// The dust that hides the stars behind it. There is a grain of dust in all gas of a galaxy, for each hundred grains of gas. First
// galaxy_dust.frag adds up how much of it there is at every place of the picture, for each galaxy, and how far away. Then each star
// looks up how much of that lies before it.
// How much, that times how much farther than the middle of its galaxy, and that times the same once more.
layout(set = 1, binding = 0) uniform sampler2D dustOfFirst;
layout(set = 1, binding = 1) uniform sampler2D dustOfOther;
const float DUST_THIN = 0.02;                     // no layer of it is thinner
const vec3 DUST_COLOR = vec3(0.62, 1.00, 1.45);   // it takes more of the blue light

float middleAt(uint which) { return dot(fr.galaxy[which].xyz - fr.camPos.xyz, fr.camForward.xyz); }

vec3 throughDust(vec3 at, float z) {
    vec4 q = fr.viewProj * vec4(at, 1.0);
    vec2 uv = q.xy / max(q.w, 1e-6) * 0.5 + 0.5;
    float hides = 0.0;
    for (uint k = 0u; k < 2u; ++k) {
        vec3 d = k == 0u ? textureLod(dustOfFirst, uv, 0.0).xyz : textureLod(dustOfOther, uv, 0.0).xyz;
        if (d.x < 1e-3) continue;
        float middle = d.y / d.x, thick = sqrt(max(d.z / d.x - middle * middle, DUST_THIN * DUST_THIN));
        hides += d.x / (1.0 + exp(clamp(1.7 * (middle - (z - middleAt(k))) / thick, -20.0, 20.0)));
    }
    return exp(-hides * fr.starlight.z * DUST_COLOR);
}
