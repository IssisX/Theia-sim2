// Pressure and artificial-viscosity forces in pairwise-antisymmetric (grad-h) form, so linear
// and angular momentum are conserved to rounding. Also: du/dt, velocity divergence and curl, CFL step.
// The last step of a cycle (pc.b = 1) finds the surface normals too, which the picture and cooling go by.
//
// SHOCK_ENGINE: viscosity makes a shock by braking particles that approach each other. Taken as it is, it also brakes
// where the speed only changes gently from one to the next. Here each particle knows how the speed changes around it,
// from the step before, and of a pair only the jump is braked that those two gentle changes do not explain
// (Frontiere, Raskin & Owen 2017, arXiv:1605.00725). Fronts come out half as thick, for a second look at each neighbor.
//
// STRENGTH: solid rock also resists a change of shape. Its stress grows with that change and turns along with the rock,
// up to what rock can bear under the pressure around it. What goes beyond breaks it, and broken rock only holds by
// friction, see core/strength.h. Neighbors feel the stress of the step before. How broken it is also stands where other
// worlds note their last shock, and is recorded there. The stress is recorded too, see sim_snapstress.comp, so a run that
// goes on from a recording has neither healed nor lost its hold.
#define POS_ACCESS readonly
#include "sim_common.glsl"
#include "sim_mates.glsl"
#include "holes.glsl"
layout(local_size_x = 64) in;

#ifdef SHOCK_ENGINE
// The symmetric part of the velocity gradient: six shares of its largest entry in 16 bits each, and that entry.
layout(std430, set = 1, binding = 0) writeonly buffer StrainBlock { uvec4 strain[]; };    // for the next step
layout(std430, set = 1, binding = 1) readonly buffer StrainsBlock { uvec4 strainOf[]; };  // from the step before
#endif

#ifdef STRENGTH
// For the neighbors: stress over density squared, times the inverse of what the sums over neighbors make of a plain
// slope. Nine shares of its largest entry in 10 bits each, and that entry. Both sides of a pair go by these rounded
// numbers, so momentum, spin and energy stay exact. Behind all of them, from OWN on, two rows for each particle: its
// stress in full, xx yy zz yz | xz xy, then how broken it is.
layout(std430, set = 1, binding = 0) restrict buffer StressBlock { uvec4 stress[]; };               // for the next step
layout(std430, set = 1, binding = 1) restrict readonly buffer StressesBlock { uvec4 stressOf[]; };  // from the step before
#define OWN (cfg.n + 1u)
#define SHEAR_MODULUS pc.v0.x
#define STRONGEST pc.v0.y
#define FRICTION_WHOLE pc.v0.z
#define FRICTION_BROKEN pc.v0.w
#define SOFTENS pc.v1.x
#define BREAKS_LATER pc.v1.y
#define BREAKS_LATER_FROM pc.v1.z
#endif

vec3 xi, vi;
float pushI, rhoI, soundI, shearI, ironI, invHi, ni;
vec3 a = vec3(0.0), curl = vec3(0.0), normal = vec3(0.0), core = vec3(0.0);
float div = 0.0, heat = 0.0, paceMax;

#ifdef SHOCK_ENGINE
vec3 strainD, strainO;                          // of this particle: xx yy zz, and yz xz xy
vec3 nextD = vec3(0.0), nextO = vec3(0.0);
float around = 0.0;                             // 3 rho in the midst of others, less at a surface
#define CLOSE 0.55                              // of h: about the distance of the nearest neighbor

vec4 low(uvec4 v) { return vec4(ivec4(v << 16) >> 16); }
vec4 high(uvec4 v) { return vec4(ivec4(v) >> 16); }

// What is left of the approach vr of four pairs, both times their distance.
vec4 jump(vec4 vr, uvec4 j, vec4 dx, vec4 dy, vec4 dz, vec4 r, vec4 invH) {
    uvec4 a = strainOf[j.x], b = strainOf[j.y], c = strainOf[j.z], d = strainOf[j.w];
    uvec4 x = uvec4(a.x, b.x, c.x, d.x), y = uvec4(a.y, b.y, c.y, d.y), z = uvec4(a.z, b.z, c.z, d.z);
    vec4 xx = dx * dx, yy = dy * dy, zz = dz * dz, yz = 2.0 * dy * dz, xz = 2.0 * dx * dz, xy = 2.0 * dx * dy;
    vec4 mine = strainD.x * xx + strainD.y * yy + strainD.z * zz + strainO.x * yz + strainO.y * xz + strainO.z * xy;
    vec4 theirs = uintBitsToFloat(uvec4(a.w, b.w, c.w, d.w)) / 32767.0 *
                  (low(x) * xx + high(x) * yy + low(y) * zz + high(y) * yz + low(z) * xz + high(z) * xy);
    // All of the gentle change counts where both sides agree on it, none where they differ in sign (van Leer), and
    // less for the closest pairs, which have to stay apart.
    vec4 sum = mine + theirs, agree = clamp(4.0 * mine * theirs / max(sum * sum, 1e-24), 0.0, 1.0);
    vec4 near = max(CLOSE - r * max(vec4(invHi), invH), 0.0) / 0.2;
    return clamp(vr - 0.5 * agree * exp(-near * near) * sum, min(vr, 0.0), vec4(0.0));
}

void noteStrain(uint i, float volume) {
    // A few loose neighbors say little about how the speed changes.
    float whole = around * volume > 0.9 ? 3.0 / around : 0.0;
    nextD *= whole;
    nextO *= whole;
    vec3 most3 = max(abs(nextD), abs(nextO));
    float most = max(max(most3.x, most3.y), most3.z), to = 32767.0 / max(most, 1e-20);
    ivec3 d = ivec3(round(nextD * to)), o = ivec3(round(nextO * to));
    strain[i] = uvec4((uvec3(d.x, d.z, o.y) & 0xFFFFu) | uvec3(d.y, o.x, o.z) << 16, floatBitsToUint(most));
}
#endif

#ifdef STRENGTH
vec3 stressX, stressY, stressZ;                                    // rows of this particle's stress as others see it
vec3 slopes = vec3(0.0);                                           // sum of the kernel's slopes
vec3 changeX = vec3(0.0), changeY = vec3(0.0), changeZ = vec3(0.0);  // how vx, vy and vz change along x, y, z, as summed
vec3 plainD = vec3(0.0), plainO = vec3(0.0);                       // what the sums make of a plain slope: xx yy zz, yz xz xy
const float SHARES = 511.0;

vec4 low(uvec4 v) { return vec4(ivec4(v << 22) >> 22); }
vec4 middle(uvec4 v) { return vec4(ivec4(v << 12) >> 22); }
vec4 high(uvec4 v) { return vec4(ivec4(v << 2) >> 22); }
uint shares(vec3 v) {
    uvec3 q = uvec3(ivec3(round(v))) & 0x3FFu;
    return q.x | q.y << 10 | q.z << 20;
}

// The pull of four neighbors by their stress, and what this particle learns about how speed changes around it.
void pull(uvec4 j, vec4 dx, vec4 dy, vec4 dz, vec4 vx, vec4 vy, vec4 vz, vec4 gi, vec4 gj) {
    uvec4 s0 = stressOf[j.x], s1 = stressOf[j.y], s2 = stressOf[j.z], s3 = stressOf[j.w];
    uvec4 x = uvec4(s0.x, s1.x, s2.x, s3.x), y = uvec4(s0.y, s1.y, s2.y, s3.y), z = uvec4(s0.z, s1.z, s2.z, s3.z);
    vec4 most = uintBitsToFloat(uvec4(s0.w, s1.w, s2.w, s3.w)) / SHARES * gj;
    vec4 mx = most * dx, my = most * dy, mz = most * dz;
    a += vec3(dot(low(x), mx) + dot(middle(x), my) + dot(high(x), mz),
              dot(low(y), mx) + dot(middle(y), my) + dot(high(y), mz),
              dot(low(z), mx) + dot(middle(z), my) + dot(high(z), mz));
    vec4 gx = gi * dx, gy = gi * dy, gz = gi * dz;
    const vec4 ONE = vec4(1.0);
    slopes += vec3(dot(gx, ONE), dot(gy, ONE), dot(gz, ONE));
    changeX -= vec3(dot(vx, gx), dot(vx, gy), dot(vx, gz));
    changeY -= vec3(dot(vy, gx), dot(vy, gy), dot(vy, gz));
    changeZ -= vec3(dot(vz, gx), dot(vz, gy), dot(vz, gz));
    plainD -= vec3(dot(dx, gx), dot(dy, gy), dot(dz, gz));
    plainO -= vec3(dot(dy, gz), dot(dx, gz), dot(dx, gy));
}

// For the recording, once a cycle. Rounded down, so that it never says more than what the solver keeps itself.
void noteBroken(uint i, float broken) {
    if (pc.b == 1u) meta[i].y = (meta[i].y & 0xFFFFu) | uint(broken * 65535.0) << 16;
}

// The stress that the next step begins with. `volume`: of this particle.
void noteStress(uint i, float volume) {
    vec4 own = uintBitsToFloat(stress[OWN + 2u * i]), rest = uintBitsToFloat(stress[OWN + 2u * i + 1u]);
    // Not from thermo.y, which has the correction for an uneven neighborhood in it.
    float pressure = max(evalTillotson(cfg.mat[0], thermo[i].x, aux[i].x).pressure, 0.0), tempK = aux[i].y;
    float broken = max(rest.z, float(meta[i].y >> 16) / 65535.0);
    float melts = meltingK(cfg.mat[0], pressure);
    // On one side of a surface particle there are none. Undoing what that does to the sums, a body that turns as a whole
    // strains nothing.
    vec3 d = plainD * volume, o = plainO * volume;
    mat3 plain = mat3(d.x, o.z, o.y, o.z, d.y, o.x, o.y, o.x, d.z);
    bool solid = ironI == 0.0 && tempK < melts;
    if (!solid || determinant(plain) < 0.05 || d.x + d.y + d.z < 1.2 || st.velocityKeep < 1.0) {
        if (!solid) broken = 0.0;
        stress[i] = uvec4(0u);  // iron, melt, a few loose neighbors, or planets that still settle
        stress[OWN + 2u * i] = uvec4(0u);
        stress[OWN + 2u * i + 1u] = floatBitsToUint(vec4(0.0, 0.0, broken, 0.0));
        noteBroken(i, broken);
        return;
    }
    mat3 undo = inverse(plain);  // the same as its transpose
    vec3 lx = changeX * volume * undo, ly = changeY * volume * undo, lz = changeZ * volume * undo;
    vec3 stretchD = vec3(lx.x, ly.y, lz.z), stretchO = 0.5 * vec3(ly.z + lz.y, lx.z + lz.x, lx.y + ly.x);
    vec3 w = 0.5 * vec3(lz.y - ly.z, lx.z - lz.x, ly.x - lx.y);  // turning
    vec3 sD = own.xyz, sO = vec3(own.w, rest.xy);
    vec3 turnD = 2.0 * vec3(w.y * sO.y - w.z * sO.z, w.z * sO.z - w.x * sO.x, w.x * sO.x - w.y * sO.y);
    vec3 turnO = vec3(w.x * (sD.y - sD.z) + w.z * sO.y - w.y * sO.z, w.y * (sD.z - sD.x) + w.x * sO.z - w.z * sO.x,
                      w.z * (sD.x - sD.y) + w.y * sO.x - w.x * sO.y);
    vec3 growD = 2.0 * SHEAR_MODULUS * (stretchD - (stretchD.x + stretchD.y + stretchD.z) / 3.0) + turnD;
    vec3 growO = 2.0 * SHEAR_MODULUS * stretchO + turnO;

    float soft = tanh(min(SOFTENS * (melts / max(tempK, 1.0) - 1.0), 10.0));  // some GPUs know no tanh of a large number
    float whole = FRICTION_WHOLE * pressure / (1.0 + FRICTION_WHOLE * pressure / STRONGEST);
    float bears = mix(whole, min(FRICTION_BROKEN * pressure, whole), broken) * soft;
    // Once for now, then as far ahead as the next step is going to look back. That damps what would else ring.
    for (int k = 0; k < 2; ++k) {
        sD += st.dt * growD;
        sO += st.dt * growO;
        float size = sqrt(0.5 * dot(sD, sD) + dot(sO, sO)), kept = min(1.0, bears / max(size, 1e-20));
        sD *= kept;
        sO *= kept;
        if (k == 0) {
            float slid = (1.0 - kept) * size / (1.7320508 * SHEAR_MODULUS);
            broken = min(broken + slid / max(1e-4, BREAKS_LATER * (pressure - BREAKS_LATER_FROM)), 1.0);
            stress[OWN + 2u * i] = floatBitsToUint(vec4(sD, sO.x));
            stress[OWN + 2u * i + 1u] = floatBitsToUint(vec4(sO.yz, broken, 0.0));
        }
    }
    noteBroken(i, broken);
    mat3 seen = mat3(sD.x, sO.z, sO.y, sO.z, sD.y, sO.x, sO.y, sO.x, sD.z) * undo / (rhoI * rhoI);  // seen[column][row]
    vec3 most3 = max(max(abs(seen[0]), abs(seen[1])), abs(seen[2]));
    float most = max(max(most3.x, most3.y), max(most3.z, 1e-20)), to = SHARES / most;
    stress[i] = uvec4(shares(to * vec3(seen[0].x, seen[1].x, seen[2].x)), shares(to * vec3(seen[0].y, seen[1].y, seen[2].y)),
                      shares(to * vec3(seen[0].z, seen[1].z, seen[2].z)), floatBitsToUint(most));
}
#endif

// Four neighbors at once. Pairs out of reach, the particle itself and the void particle add nothing.
void force(uvec4 j) {
    vec3 p0 = pos[j.x].xyz, p1 = pos[j.y].xyz, p2 = pos[j.z].xyz, p3 = pos[j.w].xyz;
    Mates m = unpackMates(mate[j.x], mate[j.y], mate[j.z], mate[j.w]);
    vec4 dx = xi.x - vec4(p0.x, p1.x, p2.x, p3.x), dy = xi.y - vec4(p0.y, p1.y, p2.y, p3.y);
    vec4 dz = xi.z - vec4(p0.z, p1.z, p2.z, p3.z);
    vec4 vx = vi.x - m.vx, vy = vi.y - m.vy, vz = vi.z - m.vz;
    vec4 r = sqrt(dx * dx + dy * dy + dz * dz);
    vec4 vr = vx * dx + vy * dy + vz * dz;

    // gi, gj are (dW/dr) / r for each kernel.
    vec4 wi = max(1.0 - 0.5 * r * invHi, 0.0);
    vec4 wj = max(1.0 - 0.5 * r * m.invH, 0.0);
    vec4 invHj2 = m.invH * m.invH;
    vec4 gi = -5.0 * ni * wi * wi * wi;
    vec4 gj = -5.0 * WENDLAND * invHj2 * invHj2 * m.invH * wj * wj * wj;
    vec4 gm = 0.5 * (gi + gj);
#ifdef SHOCK_ENGINE
    vec4 closing = min(vr / max(r, 1e-6), 0.0);
    vec4 approach = jump(vr, j, dx, dy, dz, r, m.invH) / max(r, 1e-6), share = vec4(1.0);
#else
    vec4 approach = min(vr / max(r, 1e-6), 0.0), share = 0.5 * (shearI + m.shear);  // of the viscosity that this pair gets
#endif
    vec4 vsig = soundI + m.sound - cfg.betaVisc * approach;
    // What a step has to follow: sound, the approach itself, and viscosity as far as it acts. Else a few hundred
    // particles that only slide past each other where core and mantle meet would shorten everyone's step.
    vec4 pace = soundI + m.sound - approach * (1.0 + (cfg.betaVisc - 1.0) * share);
#ifdef SHOCK_ENGINE
    pace += approach - closing;  // the whole approach, also where it is too even for viscosity
#endif
    // Where a lonely particle far off reaches into a dense stream of gas, what they do to each other is as gentle as its
    // kernel is wide, however narrow theirs is.
    pace *= vec4(lessThan(gm, vec4(0.0))) * max(vec4(1.0 - cfg.wideSteps), min(m.invH / invHi, vec4(1.0)));
    paceMax = max(paceMax, max(max(pace.x, pace.y), max(pace.z, pace.w)));
    vec4 visc = -cfg.alphaVisc * share * vsig * approach / (rhoI + m.rho);
    vec4 viscous = visc * gm;
    vec4 s = pushI * gi + m.push * gj + viscous;
    a -= vec3(dot(s, dx), dot(s, dy), dot(s, dz));
    heat += 0.5 * dot(viscous, vr);
    div -= dot(gi, vr);
    curl += vec3(dot(gi, vy * dz - vz * dy), dot(gi, vz * dx - vx * dz), dot(gi, vx * dy - vy * dx));
#ifdef SHOCK_ENGINE
    nextD -= vec3(dot(gi, vx * dx), dot(gi, vy * dy), dot(gi, vz * dz));
    nextO -= 0.5 * vec3(dot(gi, vy * dz + vz * dy), dot(gi, vx * dz + vz * dx), dot(gi, vx * dy + vy * dx));
    around -= dot(gi, r * r);
#endif
#ifdef STRENGTH
    pull(j, dx, dy, dz, vx, vy, vz, gi, gj);
#endif
    if (pc.b == 1u) {
        vec4 g = gi / m.rho;
        normal -= vec3(dot(g, dx), dot(g, dy), dot(g, dz));
        g *= vec4(equal(m.iron, vec4(ironI)));
        core -= vec3(dot(g, dx), dot(g, dy), dot(g, dz));
    }
}

void main() {
    uint i;
    bool walk;
    if (!takeParticle(i, walk)) return;
    xi = pos[i].xyz;
    float m = pos[i].w;  // all particles weigh the same
    Mates own = unpackMates(mate[i], uvec4(0u), uvec4(0u), uvec4(0u));
    vi = vec3(own.vx.x, own.vy.x, own.vz.x);
    pushI = own.push.x;
    rhoI = own.rho.x;
    soundI = own.sound.x;
    shearI = own.shear.x;
    ironI = own.iron.x;
    invHi = own.invH.x;
    float hi = 1.0 / invHi;
    ni = WENDLAND * invHi * invHi * invHi * invHi * invHi;
    paceMax = 2.0 * soundI;
#ifdef SHOCK_ENGINE
    uvec4 e = strainOf[i];
    vec4 one = low(e), two = high(e);
    float most = uintBitsToFloat(e.w) / 32767.0;
    strainD = most * vec3(one.x, two.x, one.y);
    strainO = most * vec3(two.y, one.z, two.z);
#endif
#ifdef STRENGTH
    uvec4 seen = stressOf[i];
    vec4 first = low(seen), second = middle(seen), third = high(seen);
    float most = uintBitsToFloat(seen.w) / SHARES;
    stressX = most * vec3(first.x, second.x, third.x);
    stressY = most * vec3(first.y, second.y, third.y);
    stressZ = most * vec3(first.z, second.z, third.z);
#endif

    if (walk) {
        vec3 look = placeInTree(i, pc.b != 0u);
        int lvl = int(cfg.levels) - 1;
        uint idx = 0u;
        while (true) {
            uint k = cfg.level[lvl].x + idx;
            vec4 lo = boxMin(k);
            vec3 d = max(max(lo.xyz - look, look - boxMax(k).xyz), vec3(0.0));
            float reach = 2.0 * cfg.listReach * max(hi, lo.w);
            if (dot(d, d) < reach * reach) {
                if (lvl > 0) {
                    --lvl;
                    idx *= TREE_ARITY;
                    continue;
                }
                force(leafRow(idx, 0u));
                force(leafRow(idx, 1u));
            }
            if (!treeNextNear(lvl, idx)) break;
        }
    } else {
        uint rows = (listHead[i].x + 3u) >> 2;
        for (uint r = 0u; r < rows; ++r) force(list[listRow(i, r)]);
    }

    float work = heat - pushI * div;
#ifdef STRENGTH
    if (pc.b == 2u) {  // in a run that goes on, neighbors have to see the recorded stress before anything moves by it
        noteStress(i, m / rhoI);
        return;
    }
    a += vec3(dot(stressX, slopes), dot(stressY, slopes), dot(stressZ, slopes));
    work += dot(stressX, changeX) + dot(stressY, changeY) + dot(stressZ, changeZ);
#endif
    acc[i] = vec4(a, work) * m;
    div *= m / rhoI;
    float spin = length(curl) * m / rhoI;
    aux[i].zw = vec2(aux[i].z + div, heat * m);
#ifdef SHOCK_ENGINE
    noteStrain(i, m / rhoI);
#endif
#ifdef STRENGTH
    noteStress(i, m / rhoI);
#endif
    // How much of the viscosity the next step gets: all of it in a shock, little where matter only shears.
    thermo[i].w = abs(div) / (abs(div) + spin + 1e-4 * soundI * invHi);
    // Color-field gradient times h: ~0 inside a body, ~0.5 at a free surface, pointing outward.
    // Iron reports the core-mantle boundary instead; w keeps the true exposure for cooling.
    if (pc.b == 1u) surf[i] = vec4(ironI == 1.0 ? core : normal, length(normal)) * (m * hi);

    float dtCfl = cfg.cfl * 2.0 * hi / paceMax;
    float dtAcc = 0.3 * sqrt(hi / max(length(a * m + grav[i].xyz), 1e-12));
    // All particles share this one number. Most see that it is lower already and need not queue up for it.
    uint limit = floatBitsToUint(clamp(min(dtCfl, dtAcc), 1e-7, 1.0));
    if (limit < st.dtCandidate) atomicMin(st.dtCandidate, limit);
}
