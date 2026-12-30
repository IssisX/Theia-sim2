// ACES RRT + ODT fit by Stephen Hill (linear sRGB in, linear sRGB out).
vec3 aces(vec3 c) {
    const mat3 inM = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
    const mat3 outM = mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);
    c = inM * c;
    c = (c * (c + 0.0245786) - 0.000090537) / (c * (0.983729 * c + 0.4329510) + 0.238081);
    return clamp(outM * c, 0.0, 1.0);
}

// Radiance -> what the display gets. Data colors have to match the legend, so of them only what would clip is rolled off.
// `marks`: what is drawn over it, as it is.
vec3 shownAs(vec3 color, vec3 marks, bool data, vec2 pixel) {
    if (data) {
        color += marks;
        color = mix(color, 1.0 - 0.2 * exp(-(color - 0.8) / 0.2), step(0.8, color));
        color = max(color - 0.0016, 0.0);  // hides the rim where a faint splat is cut off
    } else {
        float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
        color = max(mix(vec3(luma), color, 1.18), 0.0);  // offset the desaturation of the filmic curve
        color = aces(color * fr.sun.w);
        color = max(color - 0.0012, 0.0) + max(marks - 0.0016, 0.0);  // the filmic toe never quite reaches zero; OLED black must
    }
    vec3 display_ = toDisplay(color);
    float noise = fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
    return display_ + (noise - 0.5) / 255.0 * step(1e-4, max(color.r, max(color.g, color.b)));
}
