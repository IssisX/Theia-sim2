import { PlanetaryPhysicsEngine } from '../sim/physicsEngine';
import {
  MAT_IRON,
  MAX_PARTICLES,
  MAX_TRACERS,
  PHASE_SOLID,
  PHASE_VAPOR,
  VisualMode
} from '../sim/types';
import { SimCamera } from './camera';

// ---------------------------------------------------------------------------
// 1. Fullscreen Quad Vertex Shader (shared by Backdrop, Bloom Extract, Blur, Composite)
// ---------------------------------------------------------------------------
const FULLSCREEN_VERT = `#version 300 es
precision highp float;
out vec2 vUv;
void main() {
  vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);
  vUv = pos * 0.5 + 0.5;
  gl_Position = vec4(pos, 0.999, 1.0);
}
`;

// ---------------------------------------------------------------------------
// 2. Deep-Space Astronomical Backdrop (Obsidian Cosmos + Subtle Milky Way Dust + Crisp Stars)
// ---------------------------------------------------------------------------
const BACKDROP_FRAG = `#version 300 es
precision highp float;
in vec2 vUv;
uniform vec2 uViewport;
uniform vec2 uCamAngles; // yaw, pitch
uniform float uTime;
out vec4 outColor;

float hash21(vec2 p) {
  p = fract(p * vec2(123.34, 456.21));
  p += dot(p, p + 45.32);
  return fract(p.x * p.y);
}

float noise2(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  float a = hash21(i);
  float b = hash21(i + vec2(1.0, 0.0));
  float c = hash21(i + vec2(0.0, 1.0));
  float d = hash21(i + vec2(1.0, 1.0));
  return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float fbm(vec2 p) {
  float v = 0.0;
  float a = 0.5;
  mat2 rot = mat2(0.8, 0.6, -0.6, 0.8);
  for (int i = 0; i < 4; i++) {
    v += a * noise2(p);
    p = rot * p * 2.04 + vec2(1.7, 9.2);
    a *= 0.5;
  }
  return v;
}

void main() {
  vec2 aspect = vec2(uViewport.x / max(1.0, uViewport.y), 1.0);
  vec2 p = (vUv - 0.5) * aspect;
  vec2 shift = vec2(uCamAngles.x * 0.14, uCamAngles.y * 0.14);
  vec2 sp = p + shift;

  // Base obsidian cosmos gradient
  vec3 col = vec3(0.009, 0.014, 0.026);

  // Subtle diagonal Milky Way galactic plane & warm/cool cosmic dust
  float diag = (sp.x * 0.62 + sp.y * 0.78);
  float band = exp(-diag * diag * 7.5);
  float n1 = fbm(sp * 2.6 + vec2(0.4, -0.3));
  float n2 = fbm(sp * 5.2 - vec2(1.1, 0.8));
  float dustLane = smoothstep(0.38, 0.68, n2);
  vec3 galacticBlue = vec3(0.032, 0.058, 0.118) * band * (0.45 + 0.75 * n1) * (1.0 - 0.52 * dustLane);
  vec3 galacticWarm = vec3(0.060, 0.038, 0.028) * band * smoothstep(0.48, 0.82, n1) * 0.50;
  col += galacticBlue + galacticWarm;

  // Crisp multi-layer astronomical starfield
  vec2 grid1 = (sp + 3.0) * 72.0;
  vec2 id1 = floor(grid1);
  vec2 gv1 = fract(grid1) - 0.5;
  float h1 = hash21(id1);
  if (h1 > 0.915) {
    vec2 offs = vec2(hash21(id1 + 11.3), hash21(id1 + 27.9)) - 0.5;
    float d = length(gv1 - offs * 0.72);
    float bright = smoothstep(0.11, 0.01, d) * ((h1 - 0.915) / 0.085);
    float tint = hash21(id1 + 5.7);
    vec3 starCol = mix(vec3(0.68, 0.82, 1.0), vec3(1.0, 0.88, 0.72), tint);
    col += starCol * bright * 0.82;
  }

  vec2 grid2 = (sp + 7.5) * 145.0;
  vec2 id2 = floor(grid2);
  vec2 gv2 = fract(grid2) - 0.5;
  float h2 = hash21(id2);
  if (h2 > 0.945) {
    vec2 offs = vec2(hash21(id2 + 4.1), hash21(id2 + 19.2)) - 0.5;
    float d = length(gv2 - offs * 0.7);
    float bright = smoothstep(0.16, 0.015, d) * 0.38;
    col += vec3(0.75, 0.84, 0.96) * bright;
  }

  outColor = vec4(col, 1.0);
}
`;

// ---------------------------------------------------------------------------
// 3. Continuous 3D Volumetric Fluid, Tectonic Crust & Energy-Transfer Shader
// ---------------------------------------------------------------------------
const FLUID_VERT = `#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aPhys;   // x: tempK, y: rho, z: speed, w: mat (0=Fe,1=Si,2=Vol)
layout(location = 2) in vec4 aEnergy; // x: phase, y: shockHeat, z: compressWave, w: shearFlux
layout(location = 3) in float aBodyTag;

uniform float uIs3D;
uniform vec2 uViewport;
uniform vec3 uCam2D;
uniform vec3 uFocus3D;
uniform vec4 uTrig;       // cY, sY, cP, sP
uniform vec2 uPersp;      // dist, fovPx
uniform float uDpr;
uniform float uPass;      // 0.0 = opaque depth-sculpted fluid body, 1.0 = optically thin atmospheric/vapor corona
uniform float uVisMode;   // 0=thermal, 1=energy, 2=temperature, 3=density, 4=velocity, 5=phase
uniform float uCutaway;   // 1.0 = slice camera-facing front mantle wedge to reveal glowing Iron core
uniform float uIsStaged;  // 1.0 = pre-impact intact planets
uniform float uSoftware;
uniform vec4 uEarthBody;  // xyz, radius
uniform vec4 uTheiaBody;  // xyz, radius (w <= 0 when not staged)

out vec3 vWorldPos;
out vec4 vPhys;
out vec4 vEnergy;
out vec4 vBody;           // parent body center xyz & radius w
out float vWorldRadius;   // world-space radius of spherical metaball splat
out float vCutEdge;       // >0 near geological cutaway slice edge
out float vDepthStep;     // NDC Z radius of spherical splat for gl_FragDepth metaball fusion

void main() {
  vWorldPos = aPos;
  vPhys = aPhys;
  vEnergy = aEnergy;

  vec4 body = (aBodyTag > 0.5 && uTheiaBody.w > 0.05) ? uTheiaBody : uEarthBody;
  vBody = body;

  vec3 rel = aPos - body.xyz;
  float relLen = length(rel);

  // Rotate rel into view space for geological cutaway test
  float relRx, relPy, relPz;
  if (uIs3D < 0.5) {
    relRx = rel.x;
    relPy = -rel.y;
    relPz = -rel.z;
  } else {
    float rrX = rel.x * uTrig.x - rel.y * uTrig.y;
    float rrY = rel.x * uTrig.y + rel.y * uTrig.x;
    relRx = rrX;
    relPy = rrY * uTrig.w - rel.z * uTrig.z;
    relPz = rrY * uTrig.z + rel.z * uTrig.w;
  }

  // Hide buried interior Iron core while planets are intact & Cutaway is OFF
  if (uIsStaged > 0.5 && uCutaway < 0.5 && aPhys.w < 0.5) {
    gl_Position = vec4(2.5, 2.5, 2.5, 1.0);
    gl_PointSize = 0.0;
    vWorldRadius = 0.0;
    vCutEdge = 0.0;
    vDepthStep = 0.0;
    return;
  }

  // 3D Core Cutaway: carve a clean 90-degree front-right geological quadrant from mantle
  vCutEdge = 0.0;
  if (uCutaway > 0.5 && aPhys.w > 0.5 && relLen < body.w * 1.45) {
    bool inFront = relPz < 0.04;
    bool inWedge = (relRx > -0.04) && (-relPy > -0.18);
    if (inFront && inWedge) {
      gl_Position = vec4(2.5, 2.5, 2.5, 1.0);
      gl_PointSize = 0.0;
      vWorldRadius = 0.0;
      vDepthStep = 0.0;
      return;
    }
    float dFront = abs(relPz - 0.04);
    float dRight = abs(relRx + 0.04);
    float dUp = abs(-relPy + 0.18);
    if ((inWedge && dFront < 0.12) || (inFront && (dRight < 0.12 || dUp < 0.12))) {
      vCutEdge = 1.0;
    }
  }

  float sx = 0.0;
  float sy = 0.0;
  float sc = uCam2D.z;
  float ndcZ = 0.0;

  if (uIs3D < 0.5) {
    sx = uViewport.x * 0.5 + (aPos.x - uCam2D.x) * uCam2D.z;
    sy = uViewport.y * 0.5 - (aPos.y - uCam2D.y) * uCam2D.z;
    ndcZ = clamp(-aPos.z * 0.06, -0.92, 0.92);
  } else {
    vec3 d = aPos - uFocus3D;
    float rx = d.x * uTrig.x - d.y * uTrig.y;
    float ry = d.x * uTrig.y + d.y * uTrig.x;
    float py = ry * uTrig.w - d.z * uTrig.z;
    float pz = ry * uTrig.z + d.z * uTrig.w + uPersp.x;

    if (pz < 0.45) {
      gl_Position = vec4(2.5, 2.5, 2.5, 1.0);
      gl_PointSize = 0.0;
      vWorldRadius = 0.0;
      vDepthStep = 0.0;
      return;
    }

    sc = uPersp.y / pz;
    sx = uViewport.x * 0.5 + rx * sc;
    sy = uViewport.y * 0.5 + py * sc;
    ndcZ = clamp((pz - 0.45) / 135.0, 0.0, 0.994) * 2.0 - 1.0;
  }

  float ndcX = (sx / uViewport.x) * 2.0 - 1.0;
  float ndcY = 1.0 - (sy / uViewport.y) * 2.0;
  gl_Position = vec4(ndcX, ndcY, ndcZ, 1.0);

  float tempK = aPhys.x;
  float rho = aPhys.y;
  float isCore = aPhys.w < 0.5 ? 1.0 : 0.0;
  float isVapor = aEnergy.x > 1.5 ? 1.0 : 0.0;
  float shock = aEnergy.y;

  // Density-adaptive radius: continuous fused mantle inside planets (rho >= 0.16),
  // sharp fine molten droplets & rubble when blasted into space (rho < 0.08)!
  float densityFactor = clamp(rho / 0.18, 0.0, 1.0);
  float smoothDens = smoothstep(0.0, 1.0, densityFactor);

  if (uPass < 0.5) {
    float denseWorld = isCore > 0.5 ? 0.21 : 0.235;
    float debrisWorld = isCore > 0.5 ? 0.09 : (isVapor > 0.5 ? 0.085 : 0.082);
    float baseWorld = mix(debrisWorld, denseWorld, smoothDens);
    if (aBodyTag > 0.5 && uTheiaBody.w > 0.05) {
      baseWorld *= 0.80;
    }
    baseWorld *= (1.0 + shock * 0.08);
    vWorldRadius = baseWorld * 0.5;
    float px = sc * baseWorld;
    float maxPx = uSoftware > 0.5 ? 28.0 : 42.0;
    gl_PointSize = clamp(px * uDpr, 3.0 * uDpr, maxPx * uDpr);
    vDepthStep = (baseWorld * 0.46) / (uIs3D < 0.5 ? 16.0 : 67.5);
  } else {
    // Pass 1: Optically thin alpha-blended vapor plume ONLY for tenuous expanding vapor/shock wisps
    // (Never draws giant fuzzy cotton balls around solid debris or stacks additive white on RGBA16F!)
    if (isVapor < 0.5 && shock < 0.45) {
      gl_Position = vec4(2.5, 2.5, 2.5, 1.0);
      gl_PointSize = 0.0;
      vWorldRadius = 0.0;
      vDepthStep = 0.0;
      return;
    }
    float plumeWorld = mix(0.24, 0.18, smoothDens) + shock * 0.10;
    vWorldRadius = plumeWorld * 0.5;
    float px = sc * plumeWorld;
    float maxPx = uSoftware > 0.5 ? 22.0 : 34.0;
    gl_PointSize = clamp(px * uDpr, 4.0 * uDpr, maxPx * uDpr);
    vDepthStep = 0.0;
    gl_Position.z -= 0.0018;
  }
}
`;

const FLUID_FRAG = `#version 300 es
precision highp float;

in vec3 vWorldPos;
in vec4 vPhys;
in vec4 vEnergy;
in vec4 vBody;
in float vWorldRadius;
in float vCutEdge;
in float vDepthStep;

uniform float uIs3D;
uniform vec4 uTrig;       // cY, sY, cP, sP
uniform float uPass;
uniform float uVisMode;
uniform float uGlowEnabled;
uniform float uBloomIntensity;
uniform float uCutaway;

out vec4 outColor;

// Rotate view-space vector (right, up, towardCam) back into world space
vec3 viewToWorld(vec3 v) {
  if (uIs3D < 0.5) {
    return vec3(v.x, v.y, v.z);
  }
  // Forward mapping in VERT was:
  // rx = wx*cY - wy*sY
  // ry = wx*sY + wy*cY
  // py (down) = ry*sP - wz*cP   => up = -py = -ry*sP + wz*cP
  // pz (away) = ry*cP + wz*sP   => towardCam = -pz = -ry*cP - wz*sP
  float rx = v.x;
  float py = -v.y;
  float pz = -v.z;
  float ry = py * uTrig.w + pz * uTrig.z;
  float wz = -py * uTrig.z + pz * uTrig.w;
  float wx = rx * uTrig.x + ry * uTrig.y;
  float wy = -rx * uTrig.y + ry * uTrig.x;
  return vec3(wx, wy, wz);
}

// Rotate world-space direction into view space (right, up, towardCam)
vec3 worldToView(vec3 w) {
  if (uIs3D < 0.5) {
    return vec3(w.x, w.y, w.z);
  }
  float rx = w.x * uTrig.x - w.y * uTrig.y;
  float ry = w.x * uTrig.y + w.y * uTrig.x;
  float py = ry * uTrig.w - w.z * uTrig.z;
  float pz = ry * uTrig.z + w.z * uTrig.w;
  return vec3(rx, -py, -pz);
}

// Seamless multi-octave 3D tectonic basalt fissures evaluated at true fragment world coordinates
float crustFissure(vec3 p) {
  vec3 q = p * 7.6;
  float a = sin(q.x + cos(q.y * 1.35 + q.z * 0.85))
          + cos(q.y * 1.25 - sin(q.z * 1.45 + q.x * 0.75))
          + sin(q.z * 1.55 + cos(q.x * 1.15 - q.y * 1.25));
  float ridge1 = smoothstep(0.32, 0.025, abs(a * 0.33));

  vec3 q2 = p * 16.0 + vec3(2.3, -1.7, 4.1);
  float b = sin(q2.x * 1.2 + q2.z) + cos(q2.y * 1.3 - q2.x);
  float ridge2 = smoothstep(0.26, 0.02, abs(b * 0.5));
  return clamp(ridge1 * 0.88 + ridge2 * 0.42, 0.0, 1.0);
}

// Perceptually balanced chromatic blackbody ramp:
// Volcanic basalt (400 K) -> glowing crimson (1,600 K) -> rich lava orange (2,700 K) -> solar gold (5,500 K) -> luminous amber-white crest (16,000 K, NEVER flat #FFF whiteout!)
vec3 blackbodyHDR(float T) {
  vec3 c0 = vec3(0.055, 0.062, 0.090); // 400 K basalt
  vec3 c1 = vec3(0.68, 0.075, 0.020);  // 1,650 K deep magma crimson
  vec3 c2 = vec3(1.26, 0.38, 0.030);   // 2,750 K rich molten lava orange
  vec3 c3 = vec3(1.64, 0.96, 0.14);    // 5,200 K vivid molten gold
  vec3 c4 = vec3(1.90, 1.46, 0.48);    // 9,500 K brilliant solar amber
  vec3 c5 = vec3(2.06, 1.82, 1.24);    // 16,000+ K incandescent plasma crest

  if (T < 1650.0) return mix(c0, c1, clamp((T - 400.0) / 1250.0, 0.0, 1.0));
  if (T < 2750.0) return mix(c1, c2, (T - 1650.0) / 1100.0);
  if (T < 5200.0) return mix(c2, c3, (T - 2750.0) / 2450.0);
  if (T < 9500.0) return mix(c3, c4, (T - 5200.0) / 4300.0);
  return mix(c4, c5, clamp((T - 9500.0) / 7000.0, 0.0, 1.0));
}

// Scientific Energy-Transfer Palette:
// Illuminated deep indigo (quiescent) -> Electric Cyan (seismic compression wave) -> Vivid Amber (tangential shear) -> Magenta-Gold (Mach shock KE->Heat)
vec3 energyTransferColor(float tempK, float shock, float comp, float shear, float matId) {
  vec3 base = matId < 0.5 ? vec3(0.11, 0.19, 0.34) : vec3(0.08, 0.12, 0.23);

  // Deposited thermalized enthalpy glow (already-converted magma heat)
  float therm = clamp((tempK - 2100.0) / 6800.0, 0.0, 1.0);
  vec3 thermCol = mix(vec3(0.45, 0.10, 0.24), vec3(1.25, 0.44, 0.08), therm);
  vec3 col = mix(base, thermCol, therm * 0.78);

  // 1. Longitudinal Adiabatic Compression Wave (-div v seismic front): bright electric cyan
  float cMask = smoothstep(0.08, 0.72, comp);
  col = mix(col, vec3(0.08, 1.15, 1.65), cMask * 0.88);

  // 2. Oblique Tangential Shear Transfer (grazing mantle stripping): vivid emerald-amber
  float shMask = smoothstep(0.12, 0.80, shear);
  vec3 shearCol = mix(vec3(0.12, 1.15, 0.68), vec3(1.62, 0.88, 0.10), clamp(shear * 0.9, 0.0, 1.0));
  col = mix(col, shearCol, shMask * 0.82);

  // 3. Irreversible Mach Shock Dissipation (active KE -> Thermal front): blazing magenta -> solar gold
  float sMask = smoothstep(0.10, 0.85, shock);
  vec3 shockCol = mix(vec3(1.92, 0.24, 0.82), vec3(2.12, 1.68, 0.45), clamp((shock - 0.30) / 0.85, 0.0, 1.0));
  col = mix(col, shockCol, sMask * 0.95);

  return col;
}

vec3 densityRamp(float rho) {
  float t = clamp(rho / 0.52, 0.0, 1.0);
  vec3 c0 = vec3(0.05, 0.12, 0.38);
  vec3 c1 = vec3(0.05, 0.56, 0.78);
  vec3 c2 = vec3(0.18, 0.88, 0.58);
  vec3 c3 = vec3(1.32, 0.92, 0.18);
  vec3 c4 = vec3(1.95, 1.72, 1.15);
  if (t < 0.25) return mix(c0, c1, t / 0.25);
  if (t < 0.50) return mix(c1, c2, (t - 0.25) / 0.25);
  if (t < 0.78) return mix(c2, c3, (t - 0.50) / 0.28);
  return mix(c3, c4, (t - 0.78) / 0.22);
}

vec3 velocityRamp(float spd) {
  float t = clamp(spd / 1.85, 0.0, 1.0);
  vec3 c0 = vec3(0.12, 0.34, 0.86);
  vec3 c1 = vec3(0.04, 0.84, 1.08);
  vec3 c2 = vec3(0.24, 0.98, 0.48);
  vec3 c3 = vec3(1.42, 0.92, 0.14);
  vec3 c4 = vec3(1.88, 0.28, 0.28);
  if (t < 0.25) return mix(c0, c1, t / 0.25);
  if (t < 0.52) return mix(c1, c2, (t - 0.25) / 0.27);
  if (t < 0.76) return mix(c2, c3, (t - 0.52) / 0.24);
  return mix(c3, c4, (t - 0.76) / 0.24);
}

void main() {
  vec2 uv = gl_PointCoord * 2.0 - 1.0;
  float r2 = dot(uv, uv);
  if (r2 > 1.0) discard;

  float tempK = vPhys.x;
  float rho = vPhys.y;
  float spd = vPhys.z;
  float matId = vPhys.w;
  float phase = vEnergy.x;
  float shock = vEnergy.y;
  float comp = vEnergy.z;
  float shear = vEnergy.w;

  // PASS 1: Translucent Alpha-Blended Silicate Vapor Plumes (ZERO Additive White Stack-Up!)
  if (uPass > 0.5) {
    if (uGlowEnabled < 0.5 || uBloomIntensity < 0.02) discard;
    float falloff = exp(-r2 * 4.2) * (1.0 - r2);
    vec3 plumeCol;
    float alpha = 0.0;

    if (uVisMode < 0.5) {
      if (matId < 0.5) {
        plumeCol = vec3(0.10, 0.66, 1.05);
        alpha = 0.08;
      } else {
        // Chromatic ember/vapor wisp — alpha-blended so 100 stacked particles NEVER add up to white!
        plumeCol = mix(vec3(0.85, 0.24, 0.04), vec3(1.38, 0.78, 0.16), clamp((tempK - 3500.0) / 9000.0, 0.0, 1.0));
        if (comp > 0.3 && shock < 0.4) {
          plumeCol = mix(plumeCol, vec3(0.14, 0.78, 1.18), 0.45);
        }
        alpha = (phase > 1.5 ? 0.10 : 0.05) + shock * 0.06;
      }
    } else if (uVisMode < 1.5) {
      plumeCol = energyTransferColor(tempK, shock, comp, shear, matId);
      alpha = 0.06 + shock * 0.08 + comp * 0.05;
    } else {
      plumeCol = blackbodyHDR(min(tempK, 8500.0));
      alpha = 0.07;
    }

    alpha = clamp(alpha * falloff * (0.25 + uBloomIntensity * 0.85), 0.0, 0.26);
    outColor = vec4(plumeCol, alpha);
    return;
  }

  // PASS 0: Opaque Depth-Sculpted 3D Fluid Metaball Surface (Zero dark alpha-halo rings!)
  // Let tenuous low-density outer vapor stay purely in Pass 1 for airy plumes
  if (phase > 1.5 && rho < 0.035 && shock < 0.15) discard;

  float nz = sqrt(max(0.0, 1.0 - r2));
  gl_FragDepth = clamp(gl_FragCoord.z - nz * vDepthStep, 0.0005, 0.9995);

  vec3 localN = vec3(uv.x, -uv.y, nz);
  // True 3D world-space fragment coordinate on the spherical splat for 100% seamless fissures & lighting!
  vec3 fragWorldPos = vWorldPos + viewToWorld(localN) * vWorldRadius;
  vec3 relFrag = fragWorldPos - vBody.xyz;
  float relFragLen = length(relFrag);
  float radialFrac = clamp(relFragLen / max(0.25, vBody.w), 0.0, 2.5);
  vec3 macroWorldN = relFragLen > 0.001 ? (relFrag / relFragLen) : vec3(0.0, 0.0, 1.0);
  vec3 macroViewN = normalize(worldToView(macroWorldN));

  // Cohesive macro-planetary shading inside dense planets (rho >= 0.16),
  // full 3D spherical droplet curvature on sheared ejecta & rubble (rho < 0.12) — zero flat confetti dots!
  float denseMask = smoothstep(0.07, 0.18, rho);
  float bodyCoherence = mix(0.08, 0.94, denseMask) * clamp(1.30 - radialFrac * 0.22, 0.25, 1.0);
  vec3 N = normalize(mix(localN, macroViewN, bodyCoherence));

  // Crisp solar key light + subtle planetary limb Fresnel + molten droplet core gradient
  vec3 Lkey = normalize(vec3(-0.64, 0.48, 0.60));
  vec3 Lrim = normalize(vec3(0.70, -0.32, -0.45));
  float ndl = max(0.0, dot(N, Lkey));
  float terminator = smoothstep(-0.22, 0.68, dot(N, Lkey));
  float backRim = max(0.0, dot(N, Lrim));
  float fresnel = pow(1.0 - max(0.0, N.z), 3.0);
  // Subtle incandescent 3D sphere depth on free-flying ejecta droplets so they look sculptural, not flat circles
  float dropletDepth = mix(0.55 + 0.58 * nz, 1.0, denseMask);

  vec3 finalCol = vec3(0.0);

  if (uVisMode < 0.5) {
    // MODE 0: Physical Thermal + Core + Crisp Energy-Transfer Wavefronts
    if (matId < 0.5) {
      // Sculpted incandescent Iron-Nickel metallic core (deep cyan-steel -> glowing cobalt-ice)
      float ht = clamp((tempK - 3800.0) / 6800.0, 0.0, 1.0);
      vec3 coreBase = mix(vec3(0.05, 0.58, 0.94), vec3(0.45, 1.10, 1.42), ht);
      float spec = pow(max(0.0, dot(reflect(-Lkey, N), vec3(0.0, 0.0, 1.0))), 26.0);
      finalCol = coreBase * (0.44 + 0.72 * terminator) + vec3(0.65, 0.92, 1.0) * spec * 0.45;
      finalCol += vec3(0.20, 0.75, 1.15) * fresnel * 0.35;
    } else if (matId > 1.5) {
      float ht = clamp((tempK - 250.0) / 2600.0, 0.0, 1.0);
      vec3 iceCol = mix(vec3(0.12, 0.34, 0.64), vec3(0.65, 1.15, 1.55), ht);
      finalCol = iceCol * (0.18 + 0.92 * terminator) + vec3(0.28, 0.68, 1.20) * fresnel * 0.55;
    } else {
      // Seamless 3D world-space volcanic basalt crust + incandescent tectonic magma fissures
      float crack = crustFissure(fragWorldPos);
      float meltFrac = smoothstep(1550.0, 3200.0, tempK);

      vec3 rockDay = vec3(0.18, 0.135, 0.125);
      vec3 rockNight = vec3(0.022, 0.026, 0.038);
      vec3 basaltCrust = mix(rockNight, rockDay, terminator) + vec3(0.045, 0.058, 0.105) * backRim * 0.60;

      // Rich chromatic magma ocean & tectonic lava veins
      vec3 magmaFlow = blackbodyHDR(max(tempK + 320.0, 2250.0));
      float lavaMask = clamp(crack * (0.50 + 0.50 * meltFrac) + smoothstep(2350.0, 3900.0, tempK), 0.0, 1.0);
      vec3 litMagma = magmaFlow * (0.76 + 0.30 * ndl);
      finalCol = mix(basaltCrust, litMagma, lavaMask);

      // Subtle warm atmospheric limb scattering
      vec3 atmoCol = mix(vec3(0.32, 0.18, 0.14), vec3(1.15, 0.48, 0.12), clamp(meltFrac + 0.15, 0.0, 1.0));
      finalCol += atmoCol * fresnel * (0.36 + 0.34 * terminator);
    }

    // 1. Visible Longitudinal Compression / Seismic Wavefront rippling across the planet (electric amber-cyan edge!)
    float waveBand = smoothstep(0.22, 0.88, comp) * (1.0 - smoothstep(0.35, 0.95, shock));
    if (waveBand > 0.01) {
      vec3 compTint = matId < 0.5 ? vec3(0.32, 1.18, 1.55) : vec3(0.16, 0.82, 1.22);
      finalCol = mix(finalCol, compTint * (0.75 + 0.35 * ndl), waveBand * 0.58);
    }

    // 2. Oblique Grazing Shear Heating Highlight (vivid ember-orange transfer along torn mantle stream)
    float shearBand = smoothstep(0.24, 0.95, shear) * (1.0 - smoothstep(0.45, 1.05, shock));
    if (shearBand > 0.01) {
      finalCol += vec3(0.55, 0.22, 0.03) * shearBand * 0.72;
    }

    // 3. Razor-Sharp Mach Shock Front (incandescent gold-white crest, strictly controlled so detail NEVER clips!)
    float shockCrest = smoothstep(0.18, 1.15, shock);
    if (shockCrest > 0.01) {
      vec3 shockCol = mix(vec3(1.55, 0.62, 0.08), vec3(2.05, 1.65, 0.78), shockCrest);
      finalCol = mix(finalCol, shockCol, shockCrest * 0.82);
    }

    if (vCutEdge > 0.5) {
      vec3 innerMantle = blackbodyHDR(max(tempK + 850.0, 2900.0));
      finalCol = mix(finalCol, innerMantle, 0.62);
    }
  } else if (uVisMode < 1.5) {
    // MODE 1: Scientific Energy Transfer Channel (Compression Wave + Shear Flux + Mach Shock Dissipation)
    vec3 col = energyTransferColor(tempK, shock, comp, shear, matId);
    finalCol = col * (0.62 + 0.52 * terminator) + col * fresnel * 0.42;
    if (vCutEdge > 0.5) {
      finalCol = mix(finalCol, vec3(0.28, 0.78, 1.15), 0.35);
    }
  } else if (uVisMode < 2.5) {
    // MODE 2: Pure Blackbody Temperature
    vec3 col = blackbodyHDR(tempK);
    finalCol = col * (0.50 + 0.56 * terminator) + col * fresnel * 0.26;
  } else if (uVisMode < 3.5) {
    // MODE 3: Compression Density & Shock Fronts
    vec3 col = densityRamp(rho);
    finalCol = col * (0.38 + 0.74 * terminator) + vec3(1.55, 0.92, 0.22) * smoothstep(0.2, 1.0, shock) * 0.55;
  } else if (uVisMode < 4.5) {
    // MODE 4: Orbital Velocity
    vec3 col = velocityRamp(spd);
    finalCol = col * (0.38 + 0.74 * terminator) + col * fresnel * 0.22;
  } else {
    // MODE 5: Phase State
    vec3 col = phase < 0.5 ? vec3(0.22, 0.64, 1.02) : phase < 1.5 ? vec3(1.18, 0.44, 0.08) : vec3(1.68, 1.38, 0.28);
    finalCol = col * (0.40 + 0.72 * terminator) + col * fresnel * 0.24;
  }

  outColor = vec4(finalCol * dropletDepth, 1.0);
}
`;

// ---------------------------------------------------------------------------
// 4. Velocity-Stretched Micro-Spark & Vapor-Filament Streak Shader (gl.LINES)
// ---------------------------------------------------------------------------
const SPARK_VERT = `#version 300 es
precision highp float;

layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aData; // x: tempK, y: alpha

uniform float uIs3D;
uniform vec2 uViewport;
uniform vec3 uCam2D;
uniform vec3 uFocus3D;
uniform vec4 uTrig;
uniform vec2 uPersp;

out float vTemp;
out float vAlpha;

void main() {
  vTemp = aData.x;
  vAlpha = aData.y;

  float sx = 0.0;
  float sy = 0.0;
  float ndcZ = 0.0;

  if (uIs3D < 0.5) {
    sx = uViewport.x * 0.5 + (aPos.x - uCam2D.x) * uCam2D.z;
    sy = uViewport.y * 0.5 - (aPos.y - uCam2D.y) * uCam2D.z;
    ndcZ = clamp(-aPos.z * 0.06, -0.92, 0.92);
  } else {
    vec3 d = aPos - uFocus3D;
    float rx = d.x * uTrig.x - d.y * uTrig.y;
    float ry = d.x * uTrig.y + d.y * uTrig.x;
    float py = ry * uTrig.w - d.z * uTrig.z;
    float pz = ry * uTrig.z + d.z * uTrig.w + uPersp.x;
    if (pz < 0.45) {
      gl_Position = vec4(2.5, 2.5, 2.5, 1.0);
      vAlpha = 0.0;
      return;
    }
    float sc = uPersp.y / pz;
    sx = uViewport.x * 0.5 + rx * sc;
    sy = uViewport.y * 0.5 + py * sc;
    ndcZ = clamp((pz - 0.45) / 135.0, 0.0, 0.994) * 2.0 - 1.0;
  }

  gl_Position = vec4((sx / uViewport.x) * 2.0 - 1.0, 1.0 - (sy / uViewport.y) * 2.0, ndcZ, 1.0);
}
`;

const SPARK_FRAG = `#version 300 es
precision highp float;
in float vTemp;
in float vAlpha;
out vec4 outColor;

void main() {
  float t = clamp((vTemp - 1800.0) / 8200.0, 0.0, 1.0);
  // Crisp chromatic magma-gold ballistic streaks (never additive white smog)
  vec3 col = mix(vec3(1.15, 0.28, 0.04), vec3(1.75, 1.22, 0.38), t);
  outColor = vec4(col * vAlpha * 0.52, 1.0);
}
`;

// ---------------------------------------------------------------------------
// 5. Post-Processing: Soft-Knee Bloom Extract, Tight Gaussian Blur, Chromatic Filmic Composite
// ---------------------------------------------------------------------------
const BLOOM_EXTRACT_FRAG = `#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uScene;
out vec4 outColor;

void main() {
  vec3 c = texture(uScene, vUv).rgb;
  float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
  // Sweet-spot threshold + strict luminance cap: silky saturated rim glow on hot shock fronts & lava veins, ZERO whiteout!
  float knee = smoothstep(0.95, 1.85, lum);
  float clampedLum = min(lum, 2.00);
  vec3 safeCol = lum > 0.001 ? c * (clampedLum / lum) : vec3(0.0);
  vec3 satCol = mix(vec3(clampedLum), safeCol, 1.32);
  outColor = vec4(max(vec3(0.0), satCol) * knee * 0.62, 1.0);
}
`;

const BLUR_FRAG = `#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uDir; // (1/w, 0) or (0, 1/h)
out vec4 outColor;

void main() {
  // Tight, high-definition 9-tap separable Gaussian bloom kernel (crisp edge halo, no milky veil)
  vec3 sum = texture(uTex, vUv).rgb * 0.227027;
  vec2 off1 = uDir * 1.15;
  vec2 off2 = uDir * 2.45;
  vec2 off3 = uDir * 4.00;
  vec2 off4 = uDir * 5.80;
  sum += (texture(uTex, vUv + off1).rgb + texture(uTex, vUv - off1).rgb) * 0.1945946;
  sum += (texture(uTex, vUv + off2).rgb + texture(uTex, vUv - off2).rgb) * 0.1216216;
  sum += (texture(uTex, vUv + off3).rgb + texture(uTex, vUv - off3).rgb) * 0.054054;
  sum += (texture(uTex, vUv + off4).rgb + texture(uTex, vUv - off4).rgb) * 0.016216;
  outColor = vec4(sum, 1.0);
}
`;

const COMPOSITE_FRAG = `#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform float uBloomStrength;
out vec4 outColor;

// Chromatic-preserving filmic tone curve (prevents fiery orange/gold shock fronts from washing to flat white)
vec3 filmicToneMap(vec3 x) {
  float peak = max(max(x.r, x.g), x.b);
  if (peak <= 0.0001) return vec3(0.0);
  // Smooth AgX-inspired shoulder on peak channel while preserving hue ratios
  float mappedPeak = (peak * (2.25 * peak + 0.05)) / (peak * (2.20 * peak + 0.68) + 0.12);
  vec3 huePreserved = x * (mappedPeak / peak);
  // Gentle subtle highlight rolloff only at extreme peak (>2.2) so hottest Mach crest still gleams
  float desat = smoothstep(1.85, 4.2, peak) * 0.24;
  return clamp(mix(huePreserved, vec3(mappedPeak), desat), 0.0, 1.0);
}

void main() {
  vec3 hdr = texture(uScene, vUv).rgb;
  vec3 bloom = texture(uBloom, vUv).rgb;
  vec3 col = hdr + bloom * uBloomStrength;

  col = filmicToneMap(col * 0.96);

  // Subtle astronomical lens vignette
  vec2 q = vUv - 0.5;
  float vig = 1.0 - dot(q, q) * 0.36;
  col *= clamp(vig, 0.70, 1.0);

  col = pow(col, vec3(0.96));
  outColor = vec4(col, 1.0);
}
`;

const VIS_MODE_TO_INT: Record<VisualMode, number> = {
  thermal: 0,
  energy: 1,
  temperature: 2,
  density: 3,
  velocity: 4,
  phase: 5
};

function compileShader(gl: WebGL2RenderingContext, type: number, src: string, label: string): WebGLShader | null {
  const sh = gl.createShader(type);
  if (!sh) return null;
  gl.shaderSource(sh, src);
  gl.compileShader(sh);
  if (!gl.getShaderParameter(sh, gl.COMPILE_STATUS)) {
    console.error(`[WebGL2] Shader compile error (${label}):`, gl.getShaderInfoLog(sh));
    gl.deleteShader(sh);
    return null;
  }
  return sh;
}

function linkProgram(gl: WebGL2RenderingContext, vsSrc: string, fsSrc: string, label: string): WebGLProgram | null {
  const vs = compileShader(gl, gl.VERTEX_SHADER, vsSrc, `${label}:VS`);
  const fs = compileShader(gl, gl.FRAGMENT_SHADER, fsSrc, `${label}:FS`);
  if (!vs || !fs) return null;
  const prog = gl.createProgram();
  if (!prog) return null;
  gl.attachShader(prog, vs);
  gl.attachShader(prog, fs);
  gl.linkProgram(prog);
  gl.deleteShader(vs);
  gl.deleteShader(fs);
  if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) {
    console.error(`[WebGL2] Program link error (${label}):`, gl.getProgramInfoLog(prog));
    gl.deleteProgram(prog);
    return null;
  }
  return prog;
}

interface FboTarget {
  fbo: WebGLFramebuffer;
  tex: WebGLTexture;
  depth?: WebGLRenderbuffer;
  w: number;
  h: number;
}

const FLOATS_PER_PARTICLE = 12; // pos(3) + phys(4) + energy(4) + bodyTag(1)

/**
 * High-Clarity Multi-Pass HDR WebGL2 Volumetric Fluid & Energy-Transfer Renderer:
 * 1. Deep-space astronomical nebula & starfield backdrop
 * 2. Opaque depth-sculpted 3D molten fluid metaballs with fragment-space seamless tectonic crust,
 *    3D Core Cutaway, longitudinal compression waves, tangential shear flux, and Mach shock crests
 * 3. Optically thin atmospheric/vapor sheen + velocity-stretched incandescent micro-spark filaments
 * 4. Soft-knee capped half-res bloom extraction + tight Gaussian blur (zero whiteout!)
 * 5. Hue-preserving Filmic tone-mapping composite
 */
export class ParticleWebGLRenderer {
  private canvas: HTMLCanvasElement;
  private gl: WebGL2RenderingContext | null = null;
  private ctx2d: CanvasRenderingContext2D | null = null;

  private backdropProg: WebGLProgram | null = null;
  private fluidProg: WebGLProgram | null = null;
  private sparkProg: WebGLProgram | null = null;
  private extractProg: WebGLProgram | null = null;
  private blurProg: WebGLProgram | null = null;
  private compositeProg: WebGLProgram | null = null;

  private emptyVao: WebGLVertexArrayObject | null = null;
  private fluidVao: WebGLVertexArrayObject | null = null;
  private fluidVbo: WebGLBuffer | null = null;
  private sparkVao: WebGLVertexArrayObject | null = null;
  private sparkVbo: WebGLBuffer | null = null;

  private sceneTarget: FboTarget | null = null;
  private bloomA: FboTarget | null = null;
  private bloomB: FboTarget | null = null;
  private useFloatFbo = false;
  private fboReady = false;

  // 12 floats per SPH particle: x, y, z, temp, rho, speed, mat, phase, shockHeat, compressWave, shearFlux, bodyTag
  private readonly fluidData = new Float32Array(MAX_PARTICLES * FLOATS_PER_PARTICLE);
  // 2 vertices per spark line * 5 floats (x, y, z, temp, alpha)
  private readonly sparkData = new Float32Array(MAX_TRACERS * 2 * 5);

  private readonly sortOrder = new Int32Array(MAX_PARTICLES);
  private readonly sortDepth = new Float32Array(MAX_PARTICLES);

  private fluidU: Record<string, WebGLUniformLocation | null> = {};
  private sparkU: Record<string, WebGLUniformLocation | null> = {};
  private backdropU: Record<string, WebGLUniformLocation | null> = {};
  private extractU: Record<string, WebGLUniformLocation | null> = {};
  private blurU: Record<string, WebGLUniformLocation | null> = {};
  private compositeU: Record<string, WebGLUniformLocation | null> = {};

  isSoftwareGl = false;
  backendName: 'WebGL2 HDR' | 'WebGL2 SW' | 'Canvas2D' = 'WebGL2 HDR';
  private dpr = 1;
  private viewW = 640;
  private viewH = 480;
  private animTime = 0;

  constructor(canvas: HTMLCanvasElement) {
    this.canvas = canvas;
    this.initBackend();
  }

  private initBackend(): void {
    const gl = this.canvas.getContext('webgl2', {
      alpha: false,
      antialias: false,
      depth: true,
      powerPreference: 'high-performance',
      preserveDrawingBuffer: true
    });

    if (gl) {
      const dbg = gl.getExtension('WEBGL_debug_renderer_info');
      if (dbg) {
        const rendererStr = String(gl.getParameter(dbg.UNMASKED_RENDERER_WEBGL) || '');
        if (/swiftshader|llvmpipe|software|basic render/i.test(rendererStr)) {
          this.isSoftwareGl = true;
        }
      }

      const extColorFloat = gl.getExtension('EXT_color_buffer_float');
      const extFloatLinear = gl.getExtension('OES_texture_float_linear');
      this.useFloatFbo = Boolean(extColorFloat && extFloatLinear && !this.isSoftwareGl);

      const backdropProg = linkProgram(gl, FULLSCREEN_VERT, BACKDROP_FRAG, 'Backdrop');
      const fluidProg = linkProgram(gl, FLUID_VERT, FLUID_FRAG, 'Fluid');
      const sparkProg = linkProgram(gl, SPARK_VERT, SPARK_FRAG, 'Spark');
      const extractProg = linkProgram(gl, FULLSCREEN_VERT, BLOOM_EXTRACT_FRAG, 'BloomExtract');
      const blurProg = linkProgram(gl, FULLSCREEN_VERT, BLUR_FRAG, 'BloomBlur');
      const compositeProg = linkProgram(gl, FULLSCREEN_VERT, COMPOSITE_FRAG, 'Composite');

      if (backdropProg && fluidProg && sparkProg && extractProg && blurProg && compositeProg) {
        this.gl = gl;
        this.backdropProg = backdropProg;
        this.fluidProg = fluidProg;
        this.sparkProg = sparkProg;
        this.extractProg = extractProg;
        this.blurProg = blurProg;
        this.compositeProg = compositeProg;
        this.backendName = this.isSoftwareGl ? 'WebGL2 SW' : 'WebGL2 HDR';

        this.emptyVao = gl.createVertexArray();

        // Fluid particle VAO/VBO (12 floats / particle)
        this.fluidVao = gl.createVertexArray();
        this.fluidVbo = gl.createBuffer();
        gl.bindVertexArray(this.fluidVao);
        gl.bindBuffer(gl.ARRAY_BUFFER, this.fluidVbo);
        gl.bufferData(gl.ARRAY_BUFFER, this.fluidData.byteLength, gl.DYNAMIC_DRAW);
        const fStride = FLOATS_PER_PARTICLE * 4;
        gl.enableVertexAttribArray(0);
        gl.vertexAttribPointer(0, 3, gl.FLOAT, false, fStride, 0);
        gl.enableVertexAttribArray(1);
        gl.vertexAttribPointer(1, 4, gl.FLOAT, false, fStride, 3 * 4);
        gl.enableVertexAttribArray(2);
        gl.vertexAttribPointer(2, 4, gl.FLOAT, false, fStride, 7 * 4);
        gl.enableVertexAttribArray(3);
        gl.vertexAttribPointer(3, 1, gl.FLOAT, false, fStride, 11 * 4);
        gl.bindVertexArray(null);

        // Micro-spark line streak VAO/VBO (5 floats / vertex)
        this.sparkVao = gl.createVertexArray();
        this.sparkVbo = gl.createBuffer();
        gl.bindVertexArray(this.sparkVao);
        gl.bindBuffer(gl.ARRAY_BUFFER, this.sparkVbo);
        gl.bufferData(gl.ARRAY_BUFFER, this.sparkData.byteLength, gl.DYNAMIC_DRAW);
        const sStride = 5 * 4;
        gl.enableVertexAttribArray(0);
        gl.vertexAttribPointer(0, 3, gl.FLOAT, false, sStride, 0);
        gl.enableVertexAttribArray(1);
        gl.vertexAttribPointer(1, 2, gl.FLOAT, false, sStride, 3 * 4);
        gl.bindVertexArray(null);

        // Cache uniforms
        for (const n of [
          'uIs3D', 'uViewport', 'uCam2D', 'uFocus3D', 'uTrig', 'uPersp',
          'uDpr', 'uPass', 'uVisMode', 'uGlowEnabled', 'uBloomIntensity',
          'uCutaway', 'uIsStaged', 'uSoftware', 'uEarthBody', 'uTheiaBody'
        ]) {
          this.fluidU[n] = gl.getUniformLocation(fluidProg, n);
        }
        for (const n of ['uIs3D', 'uViewport', 'uCam2D', 'uFocus3D', 'uTrig', 'uPersp']) {
          this.sparkU[n] = gl.getUniformLocation(sparkProg, n);
        }
        for (const n of ['uViewport', 'uCamAngles', 'uTime']) {
          this.backdropU[n] = gl.getUniformLocation(backdropProg, n);
        }
        this.extractU.uScene = gl.getUniformLocation(extractProg, 'uScene');
        this.blurU.uTex = gl.getUniformLocation(blurProg, 'uTex');
        this.blurU.uDir = gl.getUniformLocation(blurProg, 'uDir');
        this.compositeU.uScene = gl.getUniformLocation(compositeProg, 'uScene');
        this.compositeU.uBloom = gl.getUniformLocation(compositeProg, 'uBloom');
        this.compositeU.uBloomStrength = gl.getUniformLocation(compositeProg, 'uBloomStrength');
        return;
      }
    }

    this.ctx2d = this.canvas.getContext('2d', { alpha: false });
    this.backendName = 'Canvas2D';
  }

  private createFbo(w: number, h: number, withDepth: boolean): FboTarget | null {
    const gl = this.gl;
    if (!gl) return null;

    const tex = gl.createTexture();
    const fbo = gl.createFramebuffer();
    if (!tex || !fbo) return null;

    gl.bindTexture(gl.TEXTURE_2D, tex);
    const internalFmt = this.useFloatFbo ? gl.RGBA16F : gl.RGBA8;
    const type = this.useFloatFbo ? gl.HALF_FLOAT : gl.UNSIGNED_BYTE;
    gl.texImage2D(gl.TEXTURE_2D, 0, internalFmt, w, h, 0, gl.RGBA, type, null);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);

    gl.bindFramebuffer(gl.FRAMEBUFFER, fbo);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, tex, 0);

    let depth: WebGLRenderbuffer | undefined;
    if (withDepth) {
      const rb = gl.createRenderbuffer();
      if (rb) {
        gl.bindRenderbuffer(gl.RENDERBUFFER, rb);
        gl.renderbufferStorage(gl.RENDERBUFFER, gl.DEPTH_COMPONENT24, w, h);
        gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, rb);
        depth = rb;
      }
    }

    const ok = gl.checkFramebufferStatus(gl.FRAMEBUFFER) === gl.FRAMEBUFFER_COMPLETE;
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    gl.bindTexture(gl.TEXTURE_2D, null);

    if (!ok) {
      gl.deleteFramebuffer(fbo);
      gl.deleteTexture(tex);
      if (depth) gl.deleteRenderbuffer(depth);
      return null;
    }
    return { fbo, tex, depth, w, h };
  }

  private destroyFbo(t: FboTarget | null): void {
    if (!this.gl || !t) return;
    this.gl.deleteFramebuffer(t.fbo);
    this.gl.deleteTexture(t.tex);
    if (t.depth) this.gl.deleteRenderbuffer(t.depth);
  }

  private rebuildFbos(pw: number, ph: number): void {
    this.destroyFbo(this.sceneTarget);
    this.destroyFbo(this.bloomA);
    this.destroyFbo(this.bloomB);
    this.sceneTarget = null;
    this.bloomA = null;
    this.bloomB = null;
    this.fboReady = false;

    const bw = Math.max(64, Math.floor(pw * (this.isSoftwareGl ? 0.35 : 0.5)));
    const bh = Math.max(64, Math.floor(ph * (this.isSoftwareGl ? 0.35 : 0.5)));

    let scene = this.createFbo(pw, ph, true);
    if (!scene && this.useFloatFbo) {
      this.useFloatFbo = false;
      scene = this.createFbo(pw, ph, true);
    }
    const bA = scene ? this.createFbo(bw, bh, false) : null;
    const bB = scene && bA ? this.createFbo(bw, bh, false) : null;

    if (scene && bA && bB) {
      this.sceneTarget = scene;
      this.bloomA = bA;
      this.bloomB = bB;
      this.fboReady = true;
    } else {
      this.destroyFbo(scene);
      this.destroyFbo(bA);
      this.destroyFbo(bB);
    }
  }

  resize(w: number, h: number): void {
    this.viewW = Math.max(100, Math.floor(w));
    this.viewH = Math.max(100, Math.floor(h));
    this.dpr = this.isSoftwareGl ? 1 : Math.min(window.devicePixelRatio || 1, 2);
    const pw = Math.floor(this.viewW * this.dpr);
    const ph = Math.floor(this.viewH * this.dpr);
    this.canvas.width = pw;
    this.canvas.height = ph;
    if (this.gl) {
      this.gl.viewport(0, 0, pw, ph);
      this.rebuildFbos(pw, ph);
    } else if (this.ctx2d) {
      this.ctx2d.setTransform(this.dpr, 0, 0, this.dpr, 0, 0);
    }
  }

  render(
    engine: PlanetaryPhysicsEngine,
    camera: SimCamera,
    visualMode: VisualMode,
    glowEnabled: boolean,
    cutawayEnabled = false,
    bloomIntensity = 0.35
  ): void {
    this.animTime += 0.016;
    if (this.gl && this.fluidProg && this.backdropProg) {
      this.renderWebGL(engine, camera, visualMode, glowEnabled, cutawayEnabled, bloomIntensity);
    } else if (this.ctx2d) {
      this.renderCanvas2DFallback(engine, camera, visualMode);
    }
  }

  private renderWebGL(
    engine: PlanetaryPhysicsEngine,
    camera: SimCamera,
    visualMode: VisualMode,
    glowEnabled: boolean,
    cutawayEnabled: boolean,
    bloomIntensity: number
  ): void {
    const gl = this.gl!;
    const N = engine.N;
    const tel = engine.telemetry;
    const p = camera.getShaderParams();

    // Pack SPH particle SoA -> interleaved VBO (12 floats / particle)
    const buf = this.fluidData;
    for (let i = 0; i < N; i++) {
      const off = i * FLOATS_PER_PARTICLE;
      buf[off] = engine.x[i];
      buf[off + 1] = engine.y[i];
      buf[off + 2] = engine.z[i];
      buf[off + 3] = engine.temp[i];
      buf[off + 4] = engine.rho[i];
      const dvx = engine.vx[i] - tel.earthVx;
      const dvy = engine.vy[i] - tel.earthVy;
      const dvz = engine.vz[i] - tel.earthVz;
      buf[off + 5] = Math.sqrt(dvx * dvx + dvy * dvy + dvz * dvz);
      buf[off + 6] = engine.mat[i];
      buf[off + 7] = engine.phase[i];
      buf[off + 8] = engine.shockHeat[i];
      buf[off + 9] = engine.compressWave[i];
      buf[off + 10] = engine.shearFlux[i];
      buf[off + 11] = engine.bodyTag[i];
    }

    // Pack active micro-spark streaks (2 vertices per tracer)
    let sparkVerts = 0;
    const sBuf = this.sparkData;
    const tCount = engine.tracerCount;
    for (let k = 0; k < tCount; k++) {
      const life = engine.tracerLife[k];
      if (life <= 0) continue;
      const frac = Math.max(0, Math.min(1, life / Math.max(0.1, engine.tracerMaxLife[k])));
      const x0 = engine.tracerX[k];
      const y0 = engine.tracerY[k];
      const z0 = engine.tracerZ[k];
      const streak = 0.08;
      const x1 = x0 - engine.tracerVx[k] * streak;
      const y1 = y0 - engine.tracerVy[k] * streak;
      const z1 = z0 - engine.tracerVz[k] * streak;
      const T = engine.tracerTemp[k];

      const off = sparkVerts * 5;
      sBuf[off] = x0;
      sBuf[off + 1] = y0;
      sBuf[off + 2] = z0;
      sBuf[off + 3] = T;
      sBuf[off + 4] = frac;

      sBuf[off + 5] = x1;
      sBuf[off + 6] = y1;
      sBuf[off + 7] = z1;
      sBuf[off + 8] = T * 0.65;
      sBuf[off + 9] = 0.0;
      sparkVerts += 2;
    }

    // Bind offscreen HDR scene FBO whenever FBOs are ready so Filmic tone-mapping ALWAYS protects highlights
    const usePost = this.fboReady && this.sceneTarget && this.bloomA && this.bloomB;
    const effBloom = glowEnabled ? Math.max(0, Math.min(1, bloomIntensity)) : 0;

    if (usePost) {
      gl.bindFramebuffer(gl.FRAMEBUFFER, this.sceneTarget!.fbo);
      gl.viewport(0, 0, this.sceneTarget!.w, this.sceneTarget!.h);
    } else {
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.viewport(0, 0, this.canvas.width, this.canvas.height);
    }

    gl.clearColor(0.009, 0.014, 0.026, 1.0);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);

    // -----------------------------------------------------------------------
    // PASS 1: Deep-Space Astronomical Backdrop
    // -----------------------------------------------------------------------
    gl.disable(gl.DEPTH_TEST);
    gl.depthMask(false);
    gl.disable(gl.BLEND);
    gl.useProgram(this.backdropProg);
    gl.bindVertexArray(this.emptyVao);
    gl.uniform2f(this.backdropU.uViewport, this.viewW, this.viewH);
    gl.uniform2f(this.backdropU.uCamAngles, p.yaw, p.pitch);
    gl.uniform1f(this.backdropU.uTime, this.animTime);
    gl.drawArrays(gl.TRIANGLES, 0, 3);

    if (N > 0) {
      gl.bindBuffer(gl.ARRAY_BUFFER, this.fluidVbo);
      gl.bufferSubData(gl.ARRAY_BUFFER, 0, buf.subarray(0, N * FLOATS_PER_PARTICLE));

      gl.useProgram(this.fluidProg);
      gl.bindVertexArray(this.fluidVao);

      gl.uniform1f(this.fluidU.uIs3D, p.is3D);
      gl.uniform2f(this.fluidU.uViewport, p.viewW, p.viewH);
      gl.uniform3f(this.fluidU.uCam2D, p.camX, p.camY, p.scale);
      gl.uniform3f(this.fluidU.uFocus3D, p.focusX, p.focusY, p.focusZ);
      gl.uniform4f(this.fluidU.uTrig, p.cY, p.sY, p.cP, p.sP);
      gl.uniform2f(this.fluidU.uPersp, p.dist, p.fovPx);
      gl.uniform1f(this.fluidU.uDpr, this.dpr);
      gl.uniform1f(this.fluidU.uVisMode, VIS_MODE_TO_INT[visualMode]);
      gl.uniform1f(this.fluidU.uGlowEnabled, glowEnabled ? 1.0 : 0.0);
      gl.uniform1f(this.fluidU.uBloomIntensity, effBloom);
      gl.uniform1f(this.fluidU.uCutaway, cutawayEnabled ? 1.0 : 0.0);
      gl.uniform1f(this.fluidU.uIsStaged, engine.simTime < 0.05 ? 1.0 : 0.0);
      gl.uniform1f(this.fluidU.uSoftware, this.isSoftwareGl ? 1.0 : 0.0);

      const stagedEarth = engine.simTime < 0.01 && engine.stagedBodies[0];
      const stagedTheia = engine.simTime < 0.01 && engine.stagedBodies[1];
      if (stagedEarth) {
        gl.uniform4f(this.fluidU.uEarthBody, stagedEarth.x, stagedEarth.y, stagedEarth.z, stagedEarth.radius);
      } else {
        gl.uniform4f(this.fluidU.uEarthBody, tel.earthX, tel.earthY, tel.earthZ, Math.max(0.8, tel.earthR));
      }
      if (stagedTheia) {
        gl.uniform4f(this.fluidU.uTheiaBody, stagedTheia.x, stagedTheia.y, stagedTheia.z, stagedTheia.radius);
      } else {
        gl.uniform4f(this.fluidU.uTheiaBody, 0, 0, 0, 0);
      }

      // ---------------------------------------------------------------------
      // PASS 2: Opaque Depth-Sculpted 3D Fluid Metaballs (Zero dark alpha-fringes!)
      // ---------------------------------------------------------------------
      gl.enable(gl.DEPTH_TEST);
      gl.depthFunc(gl.LEQUAL);
      gl.depthMask(true);
      gl.disable(gl.BLEND);
      gl.uniform1f(this.fluidU.uPass, 0.0);
      gl.drawArrays(gl.POINTS, 0, N);

      // ---------------------------------------------------------------------
      // PASS 3A: Translucent Alpha-Blended Silicate Vapor Plumes (Zero Additive Whiteout!)
      // ---------------------------------------------------------------------
      if (effBloom > 0.02) {
        gl.enable(gl.DEPTH_TEST);
        gl.depthFunc(gl.LEQUAL);
        gl.depthMask(false);
        gl.enable(gl.BLEND);
        gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);
        gl.uniform1f(this.fluidU.uPass, 1.0);
        gl.drawArrays(gl.POINTS, 0, N);
      }

      // ---------------------------------------------------------------------
      // PASS 3B: Velocity-Stretched Micro-Spark & Vapor-Filament Streaks
      // ---------------------------------------------------------------------
      if (sparkVerts > 0 && this.sparkProg) {
        gl.enable(gl.DEPTH_TEST);
        gl.depthMask(false);
        gl.enable(gl.BLEND);
        gl.blendFunc(gl.ONE, gl.ONE);
        gl.bindBuffer(gl.ARRAY_BUFFER, this.sparkVbo);
        gl.bufferSubData(gl.ARRAY_BUFFER, 0, sBuf.subarray(0, sparkVerts * 5));
        gl.useProgram(this.sparkProg);
        gl.bindVertexArray(this.sparkVao);
        gl.uniform1f(this.sparkU.uIs3D, p.is3D);
        gl.uniform2f(this.sparkU.uViewport, p.viewW, p.viewH);
        gl.uniform3f(this.sparkU.uCam2D, p.camX, p.camY, p.scale);
        gl.uniform3f(this.sparkU.uFocus3D, p.focusX, p.focusY, p.focusZ);
        gl.uniform4f(this.sparkU.uTrig, p.cY, p.sY, p.cP, p.sP);
        gl.uniform2f(this.sparkU.uPersp, p.dist, p.fovPx);
        gl.drawArrays(gl.LINES, 0, sparkVerts);
      }
    }

    // -----------------------------------------------------------------------
    // PASS 4 & 5: Soft-Knee Capped Bloom + Hue-Preserving Filmic Composite
    // -----------------------------------------------------------------------
    if (usePost) {
      gl.disable(gl.DEPTH_TEST);
      gl.depthMask(false);
      gl.disable(gl.BLEND);
      gl.bindVertexArray(this.emptyVao);

      const bA = this.bloomA!;
      const bB = this.bloomB!;

      if (effBloom > 0.01) {
        // 4A. Soft-knee capped bloom extract
        gl.bindFramebuffer(gl.FRAMEBUFFER, bA.fbo);
        gl.viewport(0, 0, bA.w, bA.h);
        gl.useProgram(this.extractProg);
        gl.activeTexture(gl.TEXTURE0);
        gl.bindTexture(gl.TEXTURE_2D, this.sceneTarget!.tex);
        gl.uniform1i(this.extractU.uScene, 0);
        gl.drawArrays(gl.TRIANGLES, 0, 3);

        // 4B. Tight separable Gaussian blur
        const blurIters = this.isSoftwareGl ? 1 : 2;
        gl.useProgram(this.blurProg);
        gl.uniform1i(this.blurU.uTex, 0);
        for (let it = 0; it < blurIters; it++) {
          gl.bindFramebuffer(gl.FRAMEBUFFER, bB.fbo);
          gl.bindTexture(gl.TEXTURE_2D, bA.tex);
          gl.uniform2f(this.blurU.uDir, 1.0 / bA.w, 0.0);
          gl.drawArrays(gl.TRIANGLES, 0, 3);

          gl.bindFramebuffer(gl.FRAMEBUFFER, bA.fbo);
          gl.bindTexture(gl.TEXTURE_2D, bB.tex);
          gl.uniform2f(this.blurU.uDir, 0.0, 1.0 / bA.h);
          gl.drawArrays(gl.TRIANGLES, 0, 3);
        }
      }

      // 5. Final Chromatic Filmic Composite to Screen
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.viewport(0, 0, this.canvas.width, this.canvas.height);
      gl.useProgram(this.compositeProg);
      gl.activeTexture(gl.TEXTURE0);
      gl.bindTexture(gl.TEXTURE_2D, this.sceneTarget!.tex);
      gl.uniform1i(this.compositeU.uScene, 0);
      gl.activeTexture(gl.TEXTURE1);
      gl.bindTexture(gl.TEXTURE_2D, bA.tex);
      gl.uniform1i(this.compositeU.uBloom, 1);
      // Crisp saturated rim halo (default 30% -> 0.15, max 100% -> 0.48), strictly bounded against whiteout
      gl.uniform1f(this.compositeU.uBloomStrength, effBloom * 0.48);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
    }

    gl.bindVertexArray(null);
    gl.depthMask(true);
  }

  private renderCanvas2DFallback(
    engine: PlanetaryPhysicsEngine,
    camera: SimCamera,
    visualMode: VisualMode
  ): void {
    const ctx = this.ctx2d!;
    ctx.fillStyle = '#040710';
    ctx.fillRect(0, 0, this.viewW, this.viewH);

    const N = engine.N;
    let vis = 0;
    for (let i = 0; i < N; i++) {
      const pr = camera.project(engine.x[i], engine.y[i], engine.z[i]);
      if (!pr.visible) continue;
      if (pr.sx < -24 || pr.sx > this.viewW + 24 || pr.sy < -24 || pr.sy > this.viewH + 24) continue;
      this.sortOrder[vis] = i;
      this.sortDepth[i] = pr.depth;
      vis++;
    }
    const slice = this.sortOrder.subarray(0, vis);
    slice.sort((a, b) => this.sortDepth[b] - this.sortDepth[a]);

    for (let k = 0; k < vis; k++) {
      const i = slice[k];
      const pr = camera.project(engine.x[i], engine.y[i], engine.z[i]);
      const r = Math.max(2.2, Math.min(14, pr.scale * 0.14));
      ctx.fillStyle = this.fallbackColor(engine, i, visualMode);
      ctx.beginPath();
      ctx.arc(pr.sx, pr.sy, r, 0, Math.PI * 2);
      ctx.fill();
    }
  }

  private fallbackColor(engine: PlanetaryPhysicsEngine, i: number, mode: VisualMode): string {
    const T = engine.temp[i];
    if (mode === 'energy') {
      if (engine.shockHeat[i] > 0.35) return '#f43f5e';
      if (engine.shearFlux[i] > 0.35) return '#f59e0b';
      if (engine.compressWave[i] > 0.3) return '#22d3ee';
      return '#1e293b';
    }
    if (mode === 'phase') {
      return engine.phase[i] === PHASE_SOLID
        ? '#38bdf8'
        : engine.phase[i] === PHASE_VAPOR
          ? '#fde047'
          : '#f97316';
    }
    if (mode === 'density') {
      const r = engine.rho[i];
      if (r > 0.42) return '#fef08a';
      if (r > 0.26) return '#34d399';
      if (r > 0.14) return '#06b6d4';
      return '#1d4ed8';
    }
    if (mode === 'velocity') {
      const spd = Math.hypot(
        engine.vx[i] - engine.telemetry.earthVx,
        engine.vy[i] - engine.telemetry.earthVy,
        engine.vz[i] - engine.telemetry.earthVz
      );
      if (spd > 1.45) return '#ef4444';
      if (spd > 1.1) return '#facc15';
      if (spd > 0.7) return '#4ade80';
      return '#06b6d4';
    }
    if (mode === 'thermal' && engine.mat[i] === MAT_IRON) {
      return T > 5500 ? '#7dd3fc' : '#06b6d4';
    }
    if (T > 6200) return '#fde047';
    if (T > 4200) return '#f59e0b';
    if (T > 2600) return '#ea580c';
    if (T > 1400) return '#b91c1c';
    return '#475569';
  }

  dispose(): void {
    if (this.gl) {
      this.destroyFbo(this.sceneTarget);
      this.destroyFbo(this.bloomA);
      this.destroyFbo(this.bloomB);
      if (this.fluidVbo) this.gl.deleteBuffer(this.fluidVbo);
      if (this.fluidVao) this.gl.deleteVertexArray(this.fluidVao);
      if (this.sparkVbo) this.gl.deleteBuffer(this.sparkVbo);
      if (this.sparkVao) this.gl.deleteVertexArray(this.sparkVao);
      if (this.emptyVao) this.gl.deleteVertexArray(this.emptyVao);
      if (this.backdropProg) this.gl.deleteProgram(this.backdropProg);
      if (this.fluidProg) this.gl.deleteProgram(this.fluidProg);
      if (this.sparkProg) this.gl.deleteProgram(this.sparkProg);
      if (this.extractProg) this.gl.deleteProgram(this.extractProg);
      if (this.blurProg) this.gl.deleteProgram(this.blurProg);
      if (this.compositeProg) this.gl.deleteProgram(this.compositeProg);
      this.gl = null;
    }
  }
}
