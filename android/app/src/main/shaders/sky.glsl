// The sky behind a scene with stars, always the same one. Needs noise.glsl.

// Each side of a box around the eye is cut into cells, and some cells have a star. `blur`: how wide a dot of the picture is
// there, as an angle.
vec3 starsAt(vec3 d, float cells, float share, float blur, float dots) {
    vec3 a = abs(d);
    float most = max(a.x, max(a.y, a.z));
    int axis = a.x == most ? 0 : a.y == most ? 1 : 2;
    vec2 uv = axis == 0 ? d.yz : axis == 1 ? d.xz : d.xy;
    vec2 g = (uv / most * 0.5 + 0.5) * cells, cell = floor(g);
    vec3 key = vec3(cell, float(axis) * 2.0 + (d[axis] > 0.0 ? 1.0 : 0.0)) + vec3(0.37, 0.61, cells * 0.013);
    if (hash(key) > share) return vec3(0.0);
    vec2 spot = (cell + 0.15 + 0.7 * vec2(hash(key + 7.13), hash(key + 13.71))) / cells * 2.0 - 1.0;
    vec3 at = axis == 0 ? vec3(d.x / most, spot) : axis == 1 ? vec3(spot.x, d.y / most, spot.y) : vec3(spot, d.z / most);
    float away = length(d - normalize(at)), size = 0.75 * max(blur, dots);
    float bright = hash(key + 21.7), hue = hash(key + 33.1);
    bright = 0.05 + 1.6 * pow(bright, 9.0);  // few bright ones, many faint ones
    vec3 tint = mix(vec3(1.0, 0.74, 0.50), vec3(0.66, 0.80, 1.0), smoothstep(0.15, 0.75, hue));
    return tint * (bright * (dots * dots) / (size * size / 0.5625) * exp(-away * away / (size * size)));
}

// `blur`: how much of the sky one dot of the picture takes in, as an angle, `dots`: how much it would without black holes.
vec3 skyAt(vec3 d, float blur, float dots) {
    blur = clamp(blur, dots, 40.0 * dots);
    vec3 c = starsAt(d, 21.0, 0.32, blur, dots) + 0.5 * starsAt(d, 83.0, 0.30, blur, dots);
    // The Milky Way: a band of light with clouds of dust before it.
    float off = dot(d, vec3(0.3131, 0.7828, 0.5378)), band = exp(-off * off * 22.0);
    if (band > 0.01) {
        float cloud = noise(d * 5.0 + 3.1) * 0.55 + noise(d * 12.0) * 0.30 + noise(d * 29.0) * 0.15;
        float dust = smoothstep(0.42, 0.72, noise(d * 7.0 + 11.0) * 0.6 + noise(d * 17.0 + 5.0) * 0.4) * exp(-off * off * 160.0);
        c += vec3(0.030, 0.027, 0.029) * (band * (0.25 + 1.1 * cloud * cloud) * (1.0 - 0.75 * dust));
    }
    return c;
}
