#version 460
// Balls and glow + bloom + analytic shells, ACES filmic tone mapping, sRGB encoding and dither.
#include "particle.glsl"
#include "balls.glsl"
#include "light.glsl"
#include "blast.glsl"
#include "world.glsl"
#include "air.glsl"
#include "tone.glsl"
#define NET_BINDING 9
#define KNOT_BINDING 10
#define CORNER_BINDING 11
#include "net.glsl"
#include "relief.glsl"
layout(set = 1, binding = 0) uniform sampler2D sceneTex;
layout(set = 1, binding = 1) uniform sampler2D depthTex;
layout(set = 1, binding = 2) uniform sampler2D bloomTex;
layout(set = 1, binding = 3) uniform sampler2D normalTex;
layout(set = 1, binding = 8) uniform sampler2D rockShapeTex;   // the liquid skin, see skin.glsl
layout(set = 1, binding = 9) uniform sampler2D rockGlowTex;
layout(set = 1, binding = 10) uniform sampler2D ironShapeTex;
layout(set = 1, binding = 11) uniform sampler2D ironGlowTex;
layout(set = 1, binding = 12) uniform sampler2D frontTex;
layout(set = 1, binding = 13) uniform sampler2D vaporTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

vec2 at;  // where the picture is read, a little off this pixel where a shock bends it

// The glowing volume with its surface lit: sunlit crust, a molten sheen, and limb darkening of the glow.
vec3 litVolume(vec4 scene, vec3 ray, float cosView) {
    vec3 color = scene.rgb;
    vec4 nb = textureLod(normalTex, at, 0.0);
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
        if (filmed()) {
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

struct Layer {
    vec3 color;    // times opacity
    float z, opacity, cover, skin;
};

// Skin where at least a third of the surroundings is matter, the single balls elsewhere:
// loose drops stay drops.
Layer skinLayer(sampler2D shapes, sampler2D glows, sampler2D colors, sampler2D depths, bool iron) {
    vec4 s = textureLod(shapes, at, 0.0);
    float edge = clamp(0.75 * fwidth(s.w), 0.01, 0.12), skin = smoothstep(0.30 - edge, 0.30 + edge, s.w);
    float d = textureLod(depths, at, 0.0).r;
    Layer l = Layer(vec3(0.0), 1e6, 0.0, s.w, 0.0);
    if (d > 0.0) l = Layer(textureLod(colors, at, 0.0).rgb, fr.range.x / d, 1.0, s.w, 0.0);
    if (skin <= 0.0) return l;
    float z = dot(fr.planet.xyz - fr.camPos.xyz, fr.camForward.xyz) + s.x / s.w;
    if ((fr.mode.y & LOOK_WORLDS) != 0u && d > 0.0) {  // behind a planet that is whole, or running up to it
        skin *= 1.0 - smoothstep(0.5, 1.5, (z - l.z) / ballRadius(0.0, false));
        if (skin <= 0.0) return l;
    }

    vec3 glow = textureLod(glows, at, 0.0).rgb / s.w;
    vec3 n = normalize(vec3(s.yz / s.w / (2.6 * ballRadius(0.0, false)), 1.0));
    vec3 sun = vec3(dot(fr.sun.xyz, fr.camRight.xyz), dot(fr.sun.xyz, fr.camUp.xyz), -dot(fr.sun.xyz, fr.camForward.xyz));
    float lit = max(dot(n, sun), 0.0), even = 0.18 * nightLight();
    if (skin > 0.5) l.z = z;
    if (grounded()) {
        vec3 ray = viewRay(vUv * 2.0 - 1.0);
        if (lit > 0.0) lit *= sunAt(fr.camPos.xyz + ray * (l.z / dot(ray, fr.camForward.xyz)));
        even *= fr.groundLook.z;
        lit *= 1.0 + 0.8 * fr.groundLook.y;  // the eye is used to the dark sky
    }
    vec3 c;
    if (filmed()) {
        vec3 crust = crustColor(iron) * CRUST_DARKEST;
        float nh = max(dot(n, normalize(sun + vec3(0.0, 0.0, 1.0))), 0.0);
        float sheen = pow(nh, 60.0) * 0.55 + pow(nh, 12.0) * 0.08;
        c = glow * (0.42 + 0.68 * n.z + 0.5 * pow(max(1.0 - n.z, 0.0), 4.0)) + crust * (even + 1.5 * lit) +
            sheen * lit * vec3(1.0, 0.95, 0.88);
    } else {
        c = glow * (0.34 + 0.72 * lit);
    }
    l.color = mix(l.color, c, skin);
    l.opacity = max(l.opacity, skin);
    l.skin = skin;
    return l;
}

// The liquid counterpart of ballLayers().
vec4 skinLayers() {
    Layer rock = skinLayer(rockShapeTex, rockGlowTex, rockTex, rockDepthTex, false);
    if (fr.quality.w > 0.0) {
        Layer iron = skinLayer(ironShapeTex, ironGlowTex, ironTex, ironDepthTex, true);
        float shows = iron.opacity;
        if (iron.z > rock.z) {
            shows *= fr.quality.w * exp(-0.35 * (iron.z - rock.z));
            if ((fr.mode.y & LOOK_WORLDS) != 0u) shows *= rock.skin;  // the rest already shows it, see ballLayers()
        }
        if (cutOpen()) {
            // Both lie in one face: the larger share decides, and a few balls of iron stay single balls.
            float front = step(textureLod(rockDepthTex, at, 0.0).r, textureLod(ironDepthTex, at, 0.0).r - 1e-9);
            shows = iron.opacity * mix(front, smoothstep(-0.06, 0.06, iron.cover - rock.cover),
                                       smoothstep(0.28, 0.40, iron.cover));
        }
        rock.color = mix(rock.color, iron.color / max(iron.opacity, 1e-3), shows);
        rock.opacity = max(rock.opacity, shows);
        if (shows > 0.5) rock.z = min(rock.z, iron.z);
    }
    return vec4(rock.color, rock.opacity > 0.0 ? fr.range.x / rock.z : 0.0);
}

// The cloud of vapor over the balls and their glow. Beside the edge of one only those of its dots count that end about as far away.
// Where the balls have dissolved it blurs as widely as their glow, and no edge is left.
vec3 vaporOver(vec3 color) {
    float wide = smoothstep(0.2, 1.0, fr.quality.y);
    vec4 blurred = textureLod(vaporTex, at, 0.0);
    if (wide > 0.0) {
        float z = max(dot(fr.planet.xyz - fr.camPos.xyz, fr.camForward.xyz), fr.range.x);
        vec2 reach = 3.0 * wide * ballRadius(0.0, false) * 0.5 * fr.camPos.w / z * vec2(1.0 / fr.camRight.w, 1.0);
        const int LOOKS = 20;
        for (int k = 0; k < LOOKS; ++k) {
            float a = 2.39996 * float(k), s = sqrt((float(k) + 0.5) / float(LOOKS));
            blurred += textureLod(vaporTex, at + s * vec2(cos(a), sin(a)) * reach, 0.0);
        }
        blurred /= float(LOOKS + 1);
    }
    if (blurred == vec4(0.0, 0.0, 0.0, 1.0)) return color;
    if (wide >= 1.0) return color * blurred.a + blurred.rgb;
    vec2 size = vec2(textureSize(vaporTex, 0)), p = at * size - 0.5, f = fract(p);
    vec4 sum = vec4(0.0);
    float all_ = 0.0, d = ballDepth(at);
    for (int k = 0; k < 4; ++k) {
        vec2 e = vec2(k & 1, k >> 1), q = (floor(p) + e + 0.5) / size, near = mix(1.0 - f, f, e);
        float other = ballDepth(q), w = (near.x * near.y + 1e-3) / (0.02 + abs(other - d) / max(max(other, d), 1e-6));
        sum += textureLod(vaporTex, q, 0.0) * w;
        all_ += w;
    }
    sum = mix(sum / all_, blurred, wide);
    return color * sum.a + sum.rgb;
}

// The hit that throws out crust takes the air over it along, while the planet as a whole may still have most of its own.
// Else haze would lie in the hollow. `way`: from the middle of the planet to that place, 1 long.
float airLeft(uint who, vec3 way) {
    uvec4 part_ = fr.net[2u * who];
    if (part_.w == 0u) return 1.0;
    vec2 x;
    uint c = cellOf(way, part_, x);
    uvec4 k = part_.x + uvec4(corner[c], corner[c + 2u], corner[c + 1u], corner[c + 5u]);
    return smoothstep(0.25, 0.9, mix(mix(knot[k.x].at.w, knot[k.y].at.w, x.x), mix(knot[k.z].at.w, knot[k.w].at.w, x.x), x.y));
}

// The air of a planet that is still whole, over what the picture shows so far. `far`: how far away that is.
vec3 airOver(vec3 color, uint who, vec3 ray, float far) {
    uint f = who * 2u * FIT_VECS;
    float size = fr.world[who].x, top = 1.0 + 7.0 * AIR_HEIGHT;
    vec3 to = fit[f].xyz - fr.camPos.xyz, beside = cross(to, ray);
    if (dot(beside, beside) > 4.0 * size * size) return color;  // most of the picture: far beside it, however much tides stretch it
    float much = airOf(who);
    if (much <= 0.0) return color;
    vec3 o = turnedBack(f, fr.camPos.xyz - fit[f].xyz) / size, way = turnedBack(f, ray) / size;
    float scale = 1.0 / length(way);
    way *= scale;
    far = min(far / scale, 1e3);
    float nearest = -dot(o, way), high = length(o);
    vec3 p = o + way * nearest;
    float past = length(p);
    if (nearest > 0.0 ? past > top : high > top) return color;
    // Glow alone is known only by its middle, which lies too deep. No way leads through a planet.
    if (fr.quality.y >= 1.0 && past < 1.0 && nearest > 0.0) far = min(far, nearest - sqrt(1.0 - past * past));
    vec3 end = o + way * far;
    float there = length(end);
    // Between the eye and that place the way only rises, only sinks, or does one after the other. Haze lies in the canyons
    // for somebody who stands among them; from afar it would take the glow from the lava down there.
    float deep = who == 0u ? 2.0 * fr.groundLook.y : 0.0;
    float mine = airAbove(high, dot(o, way) / high, deep), its = airAbove(there, dot(end, way) / there, deep), dense;
    vec3 most = o;  // where the air is densest
    if (nearest <= 0.0) {
        dense = mine - its;
    } else if (far <= nearest) {
        dense = its - mine;
        most = end;
    } else {
        dense = 2.0 * airAbove(past, 0.0, max(deep, 0.5)) - mine - its;
        most = p;
    }
    if (dense <= 0.0) return color;
    if (fr.quality.y < 1.0) {  // on the ground it goes by the crust under the eye
        float left = airLeft(who, dot(most, most) > 1e-6 ? normalize(most) : -way);
        if (who == 0u && grounded()) left = mix(left, airLeft(0u, normalize(turnedBack(0u, fr.camPos.xyz - fit[0].xyz))), fr.groundLook.y);
        much *= left;
    }
    vec3 entry = fr.camPos.xyz + ray * (dot(most - o, way) * scale), sun = normalize(turnedBack(f, fr.sun.xyz));
    float up = dot(most, sun) / max(length(most), 1e-3), toward = dot(ray, fr.sun.xyz);
    if (cutOpen())  // neither over the half that is gone nor over the face
        dense *= (1.0 - smoothstep(-0.02, 0.02, aboveCut(entry) / size)) * step(aboveCut(fr.camPos.xyz + ray * (far * scale)), -0.01);
    vec3 veil = 1.0 - exp(-airDepth(who) * much * dense);
    float glare = 0.30 * (1.0 + toward * toward) + 0.35 * pow(max(toward, 0.0), 6.0);
    float lit = otherShade(who, entry);
    return color * (1.0 - veil) + airColor(who) * veil * sunThrough(who, up) * (fr.light.x * glare * lit);
}

// How much rock lies over the eye on the ground, in Earth radii: so much more was found under it than a moment ago, or
// another planet has just come down on it.
float rockOver() {
    if (!grounded()) return -1.0;
    float most = fr.groundLook.w > 0.0 ? fr.groundLook.w : -1.0;
    if ((fr.mode.y & LOOK_WORLDS) != 0u)
        for (uint who = 1u; who < fr.worlds.x; ++who) {
            uint kind = 2u * who;
            if (distance(fr.camPos.xyz, fit[fitOf(kind)].xyz) >= 1.5 * fr.world[who].x) continue;
            float closed, over;
            vec3 h = homeAt(kind, fr.camPos.xyz);
            strayed(kind, fr.camPos.xyz, h, closed, over);
            // net.vert draws nothing for an eye below that, and closer than range.x there are holes in it.
            if (closed > 0.1) most = max(most, fr.world[who].x * (1.0 + RELIEF_HIGH) + 1.4 * fr.range.x - length(h));
        }
    return most;
}

void main() {
    vec2 ndc = vUv * 2.0 - 1.0;
    vec3 ray = viewRay(ndc);
    float cosView = dot(ray, fr.camForward.xyz);
    float soft = fr.quality.y;  // 0 = only balls, 1 = only glow
    at = vUv;
    vec3 front = vec3(0.0);
    float below = 0.0;  // light of fronts in a planet
    if (frontsDrawn()) {
        vec4 met = textureLod(frontTex, vUv, 0.0);
        front = frontShown(met.rgb);
        below = 400.0 * met.a;
        vec2 e = 4.0 * fr.target.zw;
        vec2 slope = vec2(textureLod(frontTex, vUv + vec2(e.x, 0.0), 0.0).a - textureLod(frontTex, vUv - vec2(e.x, 0.0), 0.0).a,
                          textureLod(frontTex, vUv + vec2(0.0, e.y), 0.0).a - textureLod(frontTex, vUv - vec2(0.0, e.y), 0.0).a);
        at -= slope * (fr.shock.z * inversesqrt(1.0 + dot(slope, slope))) * vec2(1.0 / fr.camRight.w, 1.0);
        for (int k = 0; k < MAX_SHELLS; ++k)
            if (fr.shellColor[k].w < 0.0) {
                float z = max(dot(fr.shell[k].xyz - fr.camPos.xyz, fr.camForward.xyz), 0.1);
                float size = 0.05 * fr.shell[k].w * fr.camPos.w / z;
                at -= blastBend(fr.shell[k], ray) * (min(fr.shellColor[k].r, 1.0) * size) * vec2(1.0 / fr.camRight.w, 1.0);
            }
    }

    vec3 color = vec3(0.0);
    float ballZ = 1e6, volumeZ = 1e6, hard = 1.0, veil = 0.0;  // how much there is to see of the balls and of the glow
    if (soft < 1.0) {
        vec4 balls = (fr.mode.y & LOOK_LIQUID) != 0u ? skinLayers() : ballLayers(at);
        color = balls.rgb;
        if (balls.a > 0.0) ballZ = fr.range.x / balls.a;
        // Rock is no glass: the light of a front below it gets out where the crust glows by itself, at seams and cracks, and
        // lies on the rest as any other light does. Laid over all of it, it would be fog before the planet.
        if (frontsBelow()) front += color * vec3(1.0, 0.80, 0.55) * (2.4 * below / (1.0 + below) * smoothstep(0.55, 0.95, fr.shock.w));
    }
    if (soft > 0.0) {
        vec4 scene = textureLod(sceneTex, at, 0.0);
        float opacity = scene.a;
        if (opacity > 1e-3) volumeZ = textureLod(depthTex, at, 0.0).r / opacity;
        // No glow comes through the ground of a planet, until the balls are nearly gone: a body is as sharp as the rocks around
        // it, and as they do it gets a soft edge first.
        bool worlds = (fr.mode.y & LOOK_WORLDS) != 0u;
        float through = (worlds || grounded()) && opacity > 1e-3 ? (worlds ? smoothstep(0.02, 0.10, volumeZ - ballZ) : smoothstep(0.1, 0.3, volumeZ - ballZ)) * (1.0 - smoothstep(worlds ? 0.42 : 0.7, 1.0, soft)) : 0.0;
        soft *= 1.0 - through;
        hard = hardShare(soft, opacity);
        veil = soft * opacity;
        color = color * hard + litVolume(scene, ray, cosView) * soft;
    }
    if (fr.vapor.x > 0.0) color = vaporOver(color);
    float buried = soft < 1.0 ? rockOver() : -1.0, rock = smoothstep(-0.005, 0.005, buried);
    if (rock > 0.0) {  // the eye has been run over, and there is nothing but rock, the hotter the deeper
        vec3 inside = vec3(0.0);
        if (filmed()) {  // from 1300 K below the crust to 3000 K far down, brighter toward the middle
            float hot = smoothstep(-0.05, 0.35, buried + 0.08 * dot(ray, fr.ground.xyz));
            inside = mix(vec3(0.07, 0.006, 0.001), vec3(1.7, 0.52, 0.10), hot * hot);
        }
        color = mix(color, inside, rock);
        ballZ = mix(ballZ, fr.range.x, rock);
    }
    if ((fr.mode.y & (LOOK_SUN | LOOK_WORLDS)) == (LOOK_SUN | LOOK_WORLDS) && filmed())
        for (uint who = 0u; who < fr.worlds.x; ++who) color = airOver(color, who, ray, min(ballZ, volumeZ) / cosView);
    color = color * fr.shock.w + front;
    if (fr.quality.z > 0.0 || frontsDrawn()) color += textureLod(bloomTex, vUv, 0.0).rgb * fr.output_.w;
    vec3 marks = vec3(0.0);  // no light, so film does not change them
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
            float hidden = (z > ballZ ? hard : 0.0) + (z > volumeZ ? veil : 0.0);
            marks += fr.shellColor[k].rgb * glow * (1.0 - 0.96 * hidden);
        }
    }

    if (color + marks == vec3(0.0)) {  // most of the picture is empty space
        outColor = vec4(0.0, 0.0, 0.0, soft < 1.0 ? 0.0 : 1.0);
        return;
    }
    vec3 display_ = shownAs(color, marks, !filmed(), gl_FragCoord.xy);
    outColor = vec4(display_, soft < 1.0 ? dot(display_, vec3(0.299, 0.587, 0.114)) : 1.0);  // see smooth.frag
}
