#version 460
#include "skin.glsl"
layout(set = 1, binding = 2) uniform sampler2D otherTex;  // depth of the other layer, iron or rock

// Rock and iron share the face of a cut. There each counts only where it is in front, so that the two
// shares say which of them a spot belongs to. Elsewhere the core is a body of its own inside the rock.
float ballAt(vec2 uv) {
    float d = textureLod(shapeTex, uv, 0.0).r;
    // The skin of a whole planet is closed already, and has no glow for this.
    if ((fr.mode.y & LOOK_WORLDS) != 0u && textureLod(glowTex, uv, 0.0).rgb == vec3(0.0)) return 0.0;
    return cutOpen() && d < textureLod(otherTex, uv, 0.0).r ? 0.0 : d;
}

void main() {
    // How far away the matter here is sets the size of the surroundings, so gaps can close too.
    float d0 = ballAt(vUv), base = skinBase(), z0, aspect = 1.0 / fr.camRight.w;
    if (d0 > 0.0) {
        z0 = fr.range.x / d0;
    } else {
        float most = skinReach(max(base - fr.planet.w, 2.0 * fr.range.x)) * aspect;
        Around a = Around(0.0, 0.0);
        for (int k = -LOOKS; k <= LOOKS; ++k) {
            float t = float(k) / (float(LOOKS) + 0.5), d = ballAt(vUv + vec2(t * most, 0.0));
            if (d > 0.0) look(a, tapWeight(t), fr.range.x / d - base);
        }
        if (a.weight <= 0.0) {
            outShape = outGlow = vec4(0.0);
            return;
        }
        z0 = base + a.depth / a.weight;
    }
    float reach = skinReach(z0) * aspect;
    Fit f = Fit(0.0, 0.0, 0.0, 0.0, 0.0);
    float all = 0.0;
    vec3 glow = vec3(0.0);
    for (int k = -TAPS; k <= TAPS; ++k) {
        float t = float(k) / float(TAPS + 1), w = tapWeight(t);
        vec2 uv = vUv + vec2(t * reach, 0.0);
        float d = ballAt(uv);
        all += w;
        if (d <= 0.0) continue;
        float z = fr.range.x / d;
        w *= depthWeight(z - z0);
        add(f, w, t, z - base);
        glow += w * textureLod(glowTex, uv, 0.0).rgb;
    }
    if (f.s0 <= 0.0) {
        outShape = outGlow = vec4(0.0);
        return;
    }
    vec2 plane = solve(f);
    float cover = f.s0 / all;
    outShape = vec4(plane, 0.0, 1.0) * cover;
    outGlow = vec4(glow / all, cover);
}
