// Blasts: where and how two bodies hit each other, see Engine::fillUniforms. Needs particle.glsl.
bool blastAt(int k) { return fr.shellColor[k].w < 0.0; }
vec3 blastAxis(int k) { return octDecodeN(fr.shellColor[k].yz); }  // from Earth's center to where it was hit

// How far a blast bends the picture behind it, in the plane of the picture and in radii.
vec2 blastBend(vec4 shell, vec3 ray) {
    vec3 oc = fr.camPos.xyz - shell.xyz, to = oc - ray * dot(oc, ray);
    float r = length(to) / shell.w;
    if (r >= 1.0 || r < 0.6) return vec2(0.0);
    return vec2(dot(to, fr.camRight.xyz), -dot(to, fr.camUp.xyz)) / shell.w * (exp(-(1.0 - r) / 0.06) * (1.0 - smoothstep(0.985, 1.0, r)));
}
