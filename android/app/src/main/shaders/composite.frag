#version 460
// Balls and glow + bloom + analytic shells, ACES filmic tone mapping, sRGB encoding and dither.
#include "render_common.glsl"
#include "balls.glsl"
layout(set = 1, binding = 0) uniform sampler2D sceneTex;
layout(set = 1, binding = 1) uniform sampler2D depthTex;
layout(set = 1, binding = 2) uniform sampler2D bloomTex;
layout(set = 1, binding = 3) uniform sampler2D normalTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

// ACES RRT + ODT fit by Stephen Hill (linear sRGB in, linear sRGB out).
vec3 aces(vec3 c) {
    const mat3 inM = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
    const mat3 outM = mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);
    c = inM * c;
    c = (c * (c + 0.0245786) - 0.000090537) / (c * (0.983729 * c + 0.4329510) + 0.238081);
    return clamp(outM * c, 0.0, 1.0);
}

// The glowing volume with its surface lit: sunlit crust, a molten sheen, and limb darkening of the glow.
vec3 litVolume(vec4 scene, vec3 ray, float cosView) {
    vec3 color = scene.rgb;
    vec4 nb = textureLod(normalTex, vUv, 0.0);
    float solid = length(nb.xyz);
    vec3 n = nb.xyz / max(solid, 0.01);
    vec3 bend = fwidth(n);
    if (solid > 0.01) {
        vec3 v = vec3(-dot(ray, fr.camRight.xyz), -dot(ray, fr.camUp.xyz), cosView);
        vec3 l = vec3(dot(fr.sun.xyz, fr.camRight.xyz), dot(fr.sun.xyz, fr.camUp.xyz), -dot(fr.sun.xyz, fr.camForward.xyz));
        float nv = clamp(dot(n, v), 0.0, 1.0);
        float nl = max(dot(n, l), 0.0);
        float nh = max(dot(n, normalize(l + v)), 0.0);
        // Glints only survive where the surface is smooth at pixel scale; spray stays matte.
        float smooth_ = exp(-14.0 * max(bend.x, max(bend.y, bend.z))) * solid * solid;
        float sheen = (pow(nh, 70.0) * 0.40 + pow(nh, 14.0) * 0.06) * smooth_ * smoothstep(0.0, 0.2, nl);
        if (fr.mode.x == VIEW_THERMAL) {
            color *= mix(1.0, 0.42 + 0.70 * nv, solid);
            color += solid * (fr.surface.rgb * (nl * fr.surface.w) + sheen * vec3(1.0, 0.96, 0.9));
        } else {  // data colors are painted on: light may shade them but never tint them
            color *= mix(1.0, 0.60 + 0.46 * nl, solid);
            color += solid * sheen * 0.25;
        }
        float glowLum = dot(scene.rgb, vec3(0.2126, 0.7152, 0.0722));
        color += solid * pow(1.0 - nv, 4.0) * (0.02 + 0.5 * min(glowLum, 1.0)) * scene.rgb;
    }
    return color;
}

void main() {
    vec2 ndc = vUv * 2.0 - 1.0;
    vec3 ray = viewRay(ndc);
    float cosView = dot(ray, fr.camForward.xyz);
    float soft = fr.quality.y;  // 0 = only balls, 1 = only glow

    vec3 color = vec3(0.0);
    float ballZ = 1e6, volumeZ = 1e6, opacity = 0.0;
    if (soft < 1.0) {
        vec4 balls = ballLayers(vUv);
        color = balls.rgb;
        if (balls.a > 0.0) ballZ = fr.range.x / balls.a;
    }
    if (soft > 0.0) {
        vec4 scene = textureLod(sceneTex, vUv, 0.0);
        opacity = scene.a;
        if (opacity > 1e-3) volumeZ = textureLod(depthTex, vUv, 0.0).r / opacity;
        color = mix(color, litVolume(scene, ray, cosView), soft);
    }
    if (fr.quality.z > 0.0) color += textureLod(bloomTex, vUv, 0.0).rgb * (fr.output_.w * fr.quality.z);
    for (int k = 0; k < MAX_SHELLS; ++k) {
        float rim = fr.shellColor[k].w;
        if (rim <= 0.0) continue;
        vec3 oc = fr.camPos.xyz - fr.shell[k].xyz;
        float R = fr.shell[k].w;
        float b = dot(oc, ray);
        float disc = b * b - dot(oc, oc) + R * R;
        if (disc <= 0.0) continue;
        float s = sqrt(disc);
        for (int side = -1; side <= 1; side += 2) {
            float t = -b + float(side) * s;
            if (t <= 0.0) continue;
            float facing = s / R;  // |cos| between the ray and the shell normal at both crossings
            float glow = pow(max(1.0 - facing, 0.0), rim);
            float z = t * cosView;
            float hidden = mix(z > ballZ ? 1.0 : 0.0, z > volumeZ ? opacity : 0.0, soft);
            color += fr.shellColor[k].rgb * glow * (1.0 - 0.96 * hidden);
        }
    }

    if (color == vec3(0.0)) {  // most of the picture is empty space
        outColor = vec4(0.0, 0.0, 0.0, soft < 1.0 ? 0.0 : 1.0);
        return;
    }
    if (fr.mode.x == VIEW_THERMAL) {
        float luma = dot(color, vec3(0.2126, 0.7152, 0.0722));
        color = max(mix(vec3(luma), color, 1.18), 0.0);  // offset the desaturation of the filmic curve
        color = aces(color * fr.sun.w);
        color = max(color - 0.0012, 0.0);  // the filmic toe never quite reaches zero; OLED black must
    } else {
        // Data colors have to match the legend, so only what would clip is rolled off.
        color = mix(color, 1.0 - 0.2 * exp(-(color - 0.8) / 0.2), step(0.8, color));
        color = max(color - 0.0016, 0.0);  // hides the rim where a faint splat is cut off
    }
    vec3 display_ = toDisplay(color);
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    display_ += (noise - 0.5) / 255.0 * step(1e-4, max(color.r, max(color.g, color.b)));
    outColor = vec4(display_, soft < 1.0 ? dot(display_, vec3(0.299, 0.587, 0.114)) : 1.0);  // see smooth.frag
}
