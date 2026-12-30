// Reads the two layers of hard balls back: rock, and the iron core that shines through it.
layout(set = 1, binding = 4) uniform sampler2D rockTex;
layout(set = 1, binding = 5) uniform sampler2D rockDepthTex;
layout(set = 1, binding = 6) uniform sampler2D ironTex;
layout(set = 1, binding = 7) uniform sampler2D ironDepthTex;

// Radiance, and near / view depth of the front-most ball (0 = empty space).
vec4 ballLayers(vec2 uv) {
    vec4 rock = vec4(textureLod(rockTex, uv, 0.0).rgb, textureLod(rockDepthTex, uv, 0.0).r);
    if (fr.quality.w <= 0.0) return rock;
    float d = textureLod(ironDepthTex, uv, 0.0).r;
    // A piece of a planet knows how much of the core it lets through and already shows it.
    if (d <= 0.0 || (d < rock.a && (fr.mode.y & LOOK_WORLDS) != 0u)) return rock;
    vec3 iron = textureLod(ironTex, uv, 0.0).rgb;
    if (d >= rock.a) return vec4(iron, d);
    float cover = fr.range.x / d - fr.range.x / rock.a;  // rock in front, in Earth radii
    return vec4(mix(rock.rgb, iron, fr.quality.w * exp(-0.35 * cover)), rock.a);
}
// What the balls still add where a share `glow` of the picture is glow. That covers them only by its own opacity, so whole
// crust stays sharp. Towards the end they go altogether.
float hardShare(float glow, float opacity) { return mix(1.0 - glow * opacity, 1.0 - glow, smoothstep(0.5, 1.0, glow)); }
// A sheet of light in a planet adds up without end where it is seen flat on, and would whiten all that lies there. It gets as
// bright as glowing rock and no more, but in the moment of the blow, when all else is dimmed for it.
vec3 frontShown(vec3 light) {
    float most = 1.1 / max(fr.shock.w * fr.shock.w, 0.1);
    return light * (most / (most + max(light.r, max(light.g, light.b))));
}
float ballDepth(vec2 uv) {
    float d = textureLod(rockDepthTex, uv, 0.0).r;
    return fr.quality.w > 0.0 ? max(d, textureLod(ironDepthTex, uv, 0.0).r) : d;
}
