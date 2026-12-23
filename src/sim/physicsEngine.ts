import { DeterministicRNG } from './prng';
import {
  ClumpInfo,
  EARTH_MOON_ANG_MOM,
  G_CONST,
  LUNAR_MASS_IN_ME,
  MAT_IRON,
  MAT_SILICATE,
  MAT_VOLATILE,
  MAX_PARTICLES,
  MAX_TRACERS,
  PHASE_MOLTEN,
  PHASE_SOLID,
  PHASE_VAPOR,
  ProbeReading,
  RHO_UNIT_G_CM3,
  ROCHE_LIMIT_RE,
  SCENARIO_PRESETS,
  ShockEvent,
  SimParams,
  StagedBodySpec,
  T0_HOURS,
  TelemetryData,
  V0_KM_S,
  ReplaySnapshot
} from './types';

// Octree & SPH buffer capacities (zero GC allocation per physics step)
const MAX_OCT_NODES = MAX_PARTICLES * 5 + 4096;
const HASH_SIZE = 16384;
const HASH_MASK = HASH_SIZE - 1;
const MAX_SPH_PAIRS = 165000;
const CLUMP_HASH_SIZE = 4096;
const CLUMP_HASH_MASK = CLUMP_HASH_SIZE - 1;
export const TRAIL_LEN = 48;
export const EJECTA_TRAIL_COUNT = 8;

// Material reference parameters (normalized astrophysical units)
const MAT_RHO0 = [0.42, 0.21, 0.10] as const; // Iron (~9.7 g/cm3), Silicate (~4.8 g/cm3), Volatile (~2.3 g/cm3)
const MAT_K_COLD = [0.56, 0.28, 0.13] as const; // Cold compression stiffness
const MAT_TEMP_FLOOR = [1650, 320, 180] as const;

export function enthalpyToTempAndPhase(u: number, material: number): [number, number] {
  if (material === MAT_IRON) {
    if (u < 1800) return [Math.max(150, u), PHASE_SOLID];
    if (u < 2250) return [1800 + (u - 1800) * 0.35, PHASE_MOLTEN];
    if (u < 6600) return [1957.5 + (u - 2250) * 1.021, PHASE_MOLTEN];
    if (u < 7400) return [6400 + (u - 6600) * 0.4, PHASE_VAPOR];
    return [Math.min(20000, 6720 + (u - 7400) * 1.05), PHASE_VAPOR];
  }
  if (material === MAT_VOLATILE) {
    if (u < 273) return [Math.max(90, u), PHASE_SOLID];
    if (u < 450) return [273 + (u - 273) * 0.3, PHASE_MOLTEN];
    if (u < 720) return [326 + (u - 450) * 1.2, PHASE_MOLTEN];
    if (u < 1100) return [650 + (u - 720) * 0.45, PHASE_VAPOR];
    return [Math.min(18000, 821 + (u - 1100) * 1.1), PHASE_VAPOR];
  }
  // Silicate mantle (dunite / basalt)
  if (u < 1350) return [Math.max(180, u), PHASE_SOLID];
  if (u < 1850) return [1350 + (u - 1350) * 0.35, PHASE_MOLTEN];
  if (u < 3900) return [1525 + (u - 1850) * 1.012, PHASE_MOLTEN];
  if (u < 4750) return [3600 + (u - 3900) * 0.38, PHASE_VAPOR];
  return [Math.min(20000, 3923 + (u - 4750) * 1.06), PHASE_VAPOR];
}

export function tempToEnthalpy(tempK: number, material: number): number {
  if (material === MAT_IRON) {
    if (tempK <= 1800) return tempK;
    if (tempK <= 6400) return 2250 + (tempK - 1957.5) / 1.021;
    return 7400 + (tempK - 6720) / 1.05;
  }
  if (material === MAT_VOLATILE) {
    if (tempK <= 273) return tempK;
    if (tempK <= 650) return 450 + (tempK - 326) / 1.2;
    return 1100 + (tempK - 821) / 1.1;
  }
  if (tempK <= 1350) return tempK;
  if (tempK <= 3600) return 1850 + (tempK - 1525) / 1.012;
  return 4750 + (tempK - 3923) / 1.06;
}

export interface KeplerOrbit3D {
  a: number;
  e: number;
  incDeg: number;
  periodHr: number;
  periapsis: number;
  bound: boolean;
  argPeriapsis: number;
}

export function computeKeplerOrbit3D(
  rx: number,
  ry: number,
  rz: number,
  rvx: number,
  rvy: number,
  rvz: number,
  mu: number
): KeplerOrbit3D | null {
  const r = Math.hypot(rx, ry, rz);
  if (r < 1e-4 || mu < 1e-4) return null;
  const v2 = rvx * rvx + rvy * rvy + rvz * rvz;

  // 3D specific angular momentum h = r x v
  const hx = ry * rvz - rz * rvy;
  const hy = rz * rvx - rx * rvz;
  const hz = rx * rvy - ry * rvx;
  const hMag = Math.hypot(hx, hy, hz);

  const eps = 0.5 * v2 - mu / r;
  const a = Math.abs(eps) > 1e-6 ? -mu / (2 * eps) : Infinity;

  // Eccentricity vector e_vec = (v x h)/mu - r/|r|
  const vxhX = rvy * hz - rvz * hy;
  const vxhY = rvz * hx - rvx * hz;
  const vxhZ = rvx * hy - rvy * hx;
  const ex = vxhX / mu - rx / r;
  const ey = vxhY / mu - ry / r;
  const ez = vxhZ / mu - rz / r;
  const e = Math.hypot(ex, ey, ez);

  const periapsis = (hMag * hMag) / (mu * (1 + e));
  const incRad = hMag > 1e-8 ? Math.acos(Math.max(-1, Math.min(1, hz / hMag))) : 0;
  const incDeg = (incRad * 180) / Math.PI;
  const periodHr =
    eps < 0 && Number.isFinite(a) && a > 0
      ? 2 * Math.PI * Math.sqrt((a * a * a) / mu) * T0_HOURS
      : Infinity;

  return {
    a,
    e,
    incDeg,
    periodHr,
    periapsis,
    bound: eps < 0,
    argPeriapsis: Math.atan2(ey, ex)
  };
}

export interface PreviewArc {
  label: string;
  color: string;
  pts: Array<[number, number, number]>;
}

/**
 * Predicts 3D N-body approach trajectory curves for staged impact preview and slingshot targeting.
 */
export function integratePreviewArcs(
  bodies: StagedBodySpec[],
  steps = 180,
  dt = 0.03
): PreviewArc[] {
  const sim = bodies.map((b) => ({
    label: b.label,
    color: b.color,
    x: b.x,
    y: b.y,
    z: b.z,
    vx: b.vx,
    vy: b.vy,
    vz: b.vz,
    m: b.mass,
    r: b.radius,
    pts: [[b.x, b.y, b.z]] as Array<[number, number, number]>
  }));

  const axArr = new Float64Array(sim.length);
  const ayArr = new Float64Array(sim.length);
  const azArr = new Float64Array(sim.length);

  for (let s = 0; s < steps; s++) {
    axArr.fill(0);
    ayArr.fill(0);
    azArr.fill(0);

    for (let i = 0; i < sim.length; i++) {
      for (let j = i + 1; j < sim.length; j++) {
        const dx = sim[j].x - sim[i].x;
        const dy = sim[j].y - sim[i].y;
        const dz = sim[j].z - sim[i].z;
        const d2 = dx * dx + dy * dy + dz * dz + 0.06;
        const invD = 1 / Math.sqrt(d2);
        const f = G_CONST * invD * invD * invD;
        axArr[i] += dx * f * sim[j].m;
        ayArr[i] += dy * f * sim[j].m;
        azArr[i] += dz * f * sim[j].m;
        axArr[j] -= dx * f * sim[i].m;
        ayArr[j] -= dy * f * sim[i].m;
        azArr[j] -= dz * f * sim[i].m;
      }
    }

    let collided = false;
    for (let i = 0; i < sim.length; i++) {
      sim[i].vx += axArr[i] * dt;
      sim[i].vy += ayArr[i] * dt;
      sim[i].vz += azArr[i] * dt;
      sim[i].x += sim[i].vx * dt;
      sim[i].y += sim[i].vy * dt;
      sim[i].z += sim[i].vz * dt;
      if (s % 2 === 0) {
        sim[i].pts.push([sim[i].x, sim[i].y, sim[i].z]);
      }
    }

    for (let j = 1; j < sim.length; j++) {
      const d = Math.hypot(
        sim[j].x - sim[0].x,
        sim[j].y - sim[0].y,
        sim[j].z - sim[0].z
      );
      if (d < sim[0].r + sim[j].r * 0.68) {
        collided = true;
        break;
      }
    }
    if (collided) break;
  }

  return sim.map((s) => ({ label: s.label, color: s.color, pts: s.pts }));
}

/**
 * High-performance 3D Barnes-Hut Octree + 3D Smoothed Particle Hydrodynamics (SPH) engine.
 * Completely decoupled from DOM/WebGL for deterministic execution and fast unit testing.
 */
export class PlanetaryPhysicsEngine {
  // Particle Structure-of-Arrays (SoA)
  readonly x = new Float32Array(MAX_PARTICLES);
  readonly y = new Float32Array(MAX_PARTICLES);
  readonly z = new Float32Array(MAX_PARTICLES);
  readonly vx = new Float32Array(MAX_PARTICLES);
  readonly vy = new Float32Array(MAX_PARTICLES);
  readonly vz = new Float32Array(MAX_PARTICLES);
  readonly ax = new Float32Array(MAX_PARTICLES);
  readonly ay = new Float32Array(MAX_PARTICLES);
  readonly az = new Float32Array(MAX_PARTICLES);
  readonly m = new Float32Array(MAX_PARTICLES);
  readonly h = new Float32Array(MAX_PARTICLES); // SPH smoothing radius (support H)
  readonly rho = new Float32Array(MAX_PARTICLES);
  readonly pressure = new Float32Array(MAX_PARTICLES);
  readonly soundSpeed = new Float32Array(MAX_PARTICLES);
  readonly u = new Float32Array(MAX_PARTICLES); // Specific enthalpy / internal energy
  readonly du = new Float32Array(MAX_PARTICLES);
  readonly shockHeat = new Float32Array(MAX_PARTICLES); // Active irreversible Mach shock dissipation [0..1.5]
  readonly compressWave = new Float32Array(MAX_PARTICLES); // Longitudinal adiabatic compression wave (-div v & P surge) [0..1.5]
  readonly shearFlux = new Float32Array(MAX_PARTICLES); // Oblique tangential shear kinetic transfer [0..1.5]
  readonly temp = new Float32Array(MAX_PARTICLES);
  readonly mat = new Uint8Array(MAX_PARTICLES);
  readonly phase = new Uint8Array(MAX_PARTICLES);
  readonly bodyTag = new Uint8Array(MAX_PARTICLES);

  // GPU-advected incandescent micro-spark & vapor-filament tracer pool (massless, zero SPH overhead)
  readonly tracerX = new Float32Array(MAX_TRACERS);
  readonly tracerY = new Float32Array(MAX_TRACERS);
  readonly tracerZ = new Float32Array(MAX_TRACERS);
  readonly tracerVx = new Float32Array(MAX_TRACERS);
  readonly tracerVy = new Float32Array(MAX_TRACERS);
  readonly tracerVz = new Float32Array(MAX_TRACERS);
  readonly tracerTemp = new Float32Array(MAX_TRACERS);
  readonly tracerLife = new Float32Array(MAX_TRACERS);
  readonly tracerMaxLife = new Float32Array(MAX_TRACERS);
  tracerCount = 0;
  private tracerWriteCursor = 0;

  // Orbital trail ring buffers
  readonly earthTrailX = new Float32Array(TRAIL_LEN);
  readonly earthTrailY = new Float32Array(TRAIL_LEN);
  readonly earthTrailZ = new Float32Array(TRAIL_LEN);
  readonly clumpTrailX = new Float32Array(TRAIL_LEN);
  readonly clumpTrailY = new Float32Array(TRAIL_LEN);
  readonly clumpTrailZ = new Float32Array(TRAIL_LEN);
  readonly ejectaIds = new Int32Array(EJECTA_TRAIL_COUNT);
  readonly ejectaTrailX = Array.from({ length: EJECTA_TRAIL_COUNT }, () => new Float32Array(TRAIL_LEN));
  readonly ejectaTrailY = Array.from({ length: EJECTA_TRAIL_COUNT }, () => new Float32Array(TRAIL_LEN));
  readonly ejectaTrailZ = Array.from({ length: EJECTA_TRAIL_COUNT }, () => new Float32Array(TRAIL_LEN));
  trailHead = 0;
  trailCount = 0;
  private trailAccum = 0;

  // 3D Barnes-Hut Octree typed pools
  private readonly oCx = new Float32Array(MAX_OCT_NODES);
  private readonly oCy = new Float32Array(MAX_OCT_NODES);
  private readonly oCz = new Float32Array(MAX_OCT_NODES);
  private readonly oHalf = new Float32Array(MAX_OCT_NODES);
  private readonly oMass = new Float32Array(MAX_OCT_NODES);
  private readonly oComX = new Float32Array(MAX_OCT_NODES);
  private readonly oComY = new Float32Array(MAX_OCT_NODES);
  private readonly oComZ = new Float32Array(MAX_OCT_NODES);
  private readonly oChild = new Int32Array(MAX_OCT_NODES * 8);
  private readonly oBody = new Int32Array(MAX_OCT_NODES);
  private readonly oStack = new Int32Array(512);

  // 3D Spatial hash & cached SPH pair list
  private readonly hashHead = new Int32Array(HASH_SIZE);
  private readonly hashNext = new Int32Array(MAX_PARTICLES);
  private readonly pairI = new Int32Array(MAX_SPH_PAIRS);
  private readonly pairJ = new Int32Array(MAX_SPH_PAIRS);
  private readonly pairDx = new Float32Array(MAX_SPH_PAIRS);
  private readonly pairDy = new Float32Array(MAX_SPH_PAIRS);
  private readonly pairDz = new Float32Array(MAX_SPH_PAIRS);
  private readonly pairD = new Float32Array(MAX_SPH_PAIRS);
  private readonly pairH = new Float32Array(MAX_SPH_PAIRS);

  // 3D FoF clump finder scratch arrays
  private readonly cHashHead = new Int32Array(CLUMP_HASH_SIZE);
  private readonly cHashNext = new Int32Array(MAX_PARTICLES);
  private readonly cVisited = new Uint8Array(MAX_PARTICLES);
  private readonly cQueue = new Int32Array(MAX_PARTICLES);

  // State
  N = 0;
  simTime = 0;
  E0 = 0;
  L0 = 0;
  peakTempEver = 0;
  lastSubSteps = 2;
  maxAccelSeen = 1.0;
  maxSoundSeen = 0.6;
  frameShockHeat = 0;
  lastShockSpikeTime = -10;
  impactCount = 0;
  moonDetectedEventFired = false;

  readonly shockwaves: ShockEvent[] = [];
  impactFlash = 0;
  shakeMag = 0;

  stagedBodies: StagedBodySpec[] = [];
  params: SimParams;
  telemetry: TelemetryData;

  private rng = new DeterministicRNG(1337);

  constructor(initialParams?: Partial<SimParams>) {
    const p = SCENARIO_PRESETS.theia;
    this.params = {
      preset: p.key,
      seed: 1337,
      angle: p.angle,
      vel: p.vel,
      massRatio: p.massRatio,
      coreFrac: p.coreFrac,
      earthSpin: p.earthSpin,
      targetN: 1600,
      eosStiffness: 1.0,
      viscosity: 1.1,
      timeScale: 1.0,
      ...initialParams
    };
    this.telemetry = this.createEmptyTelemetry();
    this.initScenario();
  }

  private createEmptyTelemetry(): TelemetryData {
    return {
      simTimeHr: 0,
      earthX: 0,
      earthY: 0,
      earthZ: 0,
      earthVx: 0,
      earthVy: 0,
      earthVz: 0,
      earthR: 1.0,
      earthMass: 1.0,
      earthCoreMass: 0.32,
      earthMantleMass: 0.68,
      diskMassML: 0,
      diskIronPct: 0,
      escapingPct: 0,
      peakTempK: 0,
      peakPressureGPa: 0,
      meanDensityGcm3: 5.51,
      shockRate: 0,
      solidPct: 0,
      moltenPct: 100,
      vaporPct: 0,
      angMomLEM: 0,
      eDriftPct: 0,
      lDriftPct: 0,
      escRadiusAvg: 4.5,
      subSteps: 2,
      clumps: []
    };
  }

  /**
   * Builds a differentiated 3D spherical protoplanet using Fibonacci-shell low-discrepancy packing
   * so initial hydrostatic density is uniform and smooth across iron core, silicate mantle, and optional volatile shell.
   */
  addPlanetBody(
    cx: number,
    cy: number,
    cz: number,
    cvx: number,
    cvy: number,
    cvz: number,
    mass: number,
    radius: number,
    coreFrac: number,
    coreTemp: number,
    mantleTemp: number,
    spinOmega: number,
    count: number,
    tag: number,
    volatileShellFrac = 0
  ): void {
    const safeCount = Math.max(24, Math.min(count, MAX_PARTICLES - this.N));
    const coreCount = Math.max(8, Math.round(safeCount * coreFrac));
    const remCount = Math.max(12, safeCount - coreCount);
    const volCount = volatileShellFrac > 0.01 ? Math.max(6, Math.round(remCount * volatileShellFrac)) : 0;
    const mantleCount = Math.max(8, remCount - volCount);

    // Core radius based on iron being ~2x denser than silicate mantle
    const coreVolFrac = (coreFrac / MAT_RHO0[MAT_IRON]) /
      (coreFrac / MAT_RHO0[MAT_IRON] + (1 - coreFrac) / MAT_RHO0[MAT_SILICATE]);
    const rCore = radius * Math.cbrt(Math.max(0.08, Math.min(0.65, coreVolFrac)));
    const rMantleOuter = volCount > 0 ? radius * 0.91 : radius;

    const coreMass = (mass * coreFrac) / coreCount;
    const mantleMass = (mass * (1 - coreFrac) * (1 - volatileShellFrac * 0.5)) / mantleCount;
    const volMass = volCount > 0 ? (mass * (1 - coreFrac) * (volatileShellFrac * 0.5)) / volCount : 0;

    // Smoothing radius scales as ~2.25 * mean particle spacing
    const meanSpacing = radius * Math.cbrt((4.1888) / safeCount);
    const baseH = Math.max(0.20, Math.min(0.46, meanSpacing * 2.35));

    const halton = (index: number, base: number): number => {
      let f = 1;
      let r = 0;
      let idx = index;
      while (idx > 0) {
        f /= base;
        r += f * (idx % base);
        idx = Math.floor(idx / base);
      }
      return r;
    };

    const seedOffset = Math.floor(this.rng.next() * 257) + 17;
    const azOffset = this.rng.next() * Math.PI * 2;

    const placeShell = (
      nShell: number,
      rInner: number,
      rOuter: number,
      pMass: number,
      material: number,
      tInner: number,
      tOuter: number,
      hScale: number,
      shellSeedBias: number
    ) => {
      const rIn3 = rInner * rInner * rInner;
      const rOut3 = rOuter * rOuter * rOuter;
      for (let i = 0; i < nShell && this.N < MAX_PARTICLES; i++) {
        const hi = i + seedOffset + shellSeedBias;
        // Independent Halton (2, 3, 5) fills 3D spherical shell with uniform isotropic density
        const uR = (i + 0.5) / nShell;
        const r = Math.cbrt(rIn3 + uR * (rOut3 - rIn3));
        const cosTheta = 1.0 - 2.0 * halton(hi, 2);
        const sinTheta = Math.sqrt(Math.max(0, 1.0 - cosTheta * cosTheta));
        const phi = halton(hi, 3) * Math.PI * 2 + azOffset;

        const dx = Math.cos(phi) * sinTheta * r;
        const dy = Math.sin(phi) * sinTheta * r;
        const dz = cosTheta * r;

        const idx = this.N++;
        this.x[idx] = cx + dx;
        this.y[idx] = cy + dy;
        this.z[idx] = cz + dz;
        // Rigid-body rotation around Z axis
        this.vx[idx] = cvx - spinOmega * dy;
        this.vy[idx] = cvy + spinOmega * dx;
        this.vz[idx] = cvz;
        this.ax[idx] = 0;
        this.ay[idx] = 0;
        this.az[idx] = 0;
        this.m[idx] = pMass;
        this.h[idx] = baseH * hScale;
        this.rho[idx] = MAT_RHO0[material];
        this.pressure[idx] = 0;
        this.soundSpeed[idx] = 0.6;
        this.mat[idx] = material;
        this.bodyTag[idx] = tag;

        const radialFrac = rOuter > rInner ? (r - rInner) / (rOuter - rInner) : 0;
        const tInit = tInner + (tOuter - tInner) * radialFrac + this.rng.signed() * 80;
        this.u[idx] = tempToEnthalpy(Math.max(MAT_TEMP_FLOOR[material], tInit), material);
        const [tk, ph] = enthalpyToTempAndPhase(this.u[idx], material);
        this.temp[idx] = tk;
        this.phase[idx] = ph;
      }
    };

    placeShell(coreCount, 0, rCore * 0.96, coreMass, MAT_IRON, coreTemp + 900, coreTemp, 0.92, 0);
    placeShell(mantleCount, rCore * 1.02, rMantleOuter, mantleMass, MAT_SILICATE, mantleTemp + 800, mantleTemp - 250, 1.04, 521);
    if (volCount > 0) {
      placeShell(volCount, rMantleOuter * 1.01, radius * 1.02, volMass, MAT_VOLATILE, 340, 210, 1.08, 1103);
    }
  }

  /**
   * Initializes/stages the configured giant-impact scenario at t = 0.
   */
  initScenario(): void {
    this.rng.seed(this.params.seed);
    this.N = 0;
    this.simTime = 0;
    this.peakTempEver = 0;
    this.frameShockHeat = 0;
    this.lastShockSpikeTime = -10;
    this.impactCount = 0;
    this.moonDetectedEventFired = false;
    this.impactFlash = 0;
    this.shakeMag = 0;
    this.shockwaves.length = 0;
    this.shockHeat.fill(0);
    this.compressWave.fill(0);
    this.shearFlux.fill(0);
    this.tracerCount = 0;
    this.tracerWriteCursor = 0;
    this.tracerLife.fill(0);
    this.trailHead = 0;
    this.trailCount = 0;
    this.trailAccum = 0;
    this.stagedBodies = [];

    const preset = SCENARIO_PRESETS[this.params.preset] || SCENARIO_PRESETS.theia;
    const mE = 1.0;
    const rE = 1.0;
    const mT = this.params.massRatio;
    const rT = Math.cbrt(mT) * rE;
    const contactR = rE + rT;
    const impactParam = Math.sin((this.params.angle * Math.PI) / 180) * contactR;
    const sep = Math.max(contactR + 1.05, preset.startSep);

    const vEsc = Math.sqrt((2 * G_CONST * (mE + mT)) / contactR);
    const vContact = vEsc * this.params.vel;
    const vSq = Math.max(
      0.08,
      vContact * vContact -
        (2 * G_CONST * (mE + mT)) / contactR +
        (2 * G_CONST * (mE + mT)) / sep
    );
    const vInit = Math.sqrt(vSq);

    const tx = Math.sqrt(Math.max(0.25, sep * sep - impactParam * impactParam));
    const ty = -impactParam;

    if (this.params.preset === 'double') {
      const m1 = mT * 0.72;
      const r1 = Math.cbrt(m1);
      const m2 = mT * 0.48;
      const r2 = Math.cbrt(m2);
      const totalM = mE + m1 + m2;
      const nE = Math.round(this.params.targetN * (mE / totalM));
      const n1 = Math.round(this.params.targetN * (m1 / totalM));
      const n2 = Math.max(64, this.params.targetN - nE - n1);

      const cx = (m1 * tx + m2 * (-tx * 1.18)) / totalM;
      const cy = (m1 * ty + m2 * (impactParam * 1.32)) / totalM;
      const cvx = (m1 * -vInit + m2 * (vInit * 0.86)) / totalM;

      this.addPlanetBody(-cx, -cy, 0, -cvx, 0, 0, mE, rE, this.params.coreFrac, 4700, 1750, this.params.earthSpin, nE, 0, 0);
      this.addPlanetBody(tx - cx, ty - cy, 0.08, -vInit - cvx, 0.08, -0.04, m1, r1, this.params.coreFrac * 0.9, 3400, 1550, preset.impactorSpin, n1, 1, 0);
      this.addPlanetBody(-tx * 1.18 - cx, impactParam * 1.32 - cy, -0.14, vInit * 0.86 - cvx, -0.12, 0.06, m2, r2, this.params.coreFrac * 0.75, 2900, 1350, -0.12, n2, 1, preset.volatileShell);

      this.stagedBodies = [
        { label: 'PROTO-EARTH', x: -cx, y: -cy, z: 0, vx: -cvx, vy: 0, vz: 0, mass: mE, radius: rE, color: '#22d3ee' },
        { label: 'IMPACTOR A', x: tx - cx, y: ty - cy, z: 0.08, vx: -vInit - cvx, vy: 0.08, vz: -0.04, mass: m1, radius: r1, color: '#f59e0b' },
        { label: 'VOLATILE B', x: -tx * 1.18 - cx, y: impactParam * 1.32 - cy, z: -0.14, vx: vInit * 0.86 - cvx, vy: -0.12, vz: 0.06, mass: m2, radius: r2, color: '#38bdf8' }
      ];
    } else {
      const totalM = mE + mT;
      const nE = Math.round(this.params.targetN * (mE / totalM));
      const nT = Math.max(80, this.params.targetN - nE);
      const cmX = (mT * tx) / totalM;
      const cmY = (mT * ty) / totalM;
      const cmVx = (mT * -vInit) / totalM;

      this.addPlanetBody(-cmX, -cmY, 0, -cmVx, 0, 0, mE, rE, this.params.coreFrac, 4800, 1750, this.params.earthSpin, nE, 0, 0);
      this.addPlanetBody(tx - cmX, ty - cmY, 0.04, -vInit - cmVx, 0, -0.02, mT, rT, this.params.coreFrac * 0.9, 3400, 1550, preset.impactorSpin, nT, 1, preset.volatileShell);

      this.stagedBodies = [
        { label: 'PROTO-EARTH', x: -cmX, y: -cmY, z: 0, vx: -cmVx, vy: 0, vz: 0, mass: mE, radius: rE, color: '#22d3ee' },
        { label: 'THEIA', x: tx - cmX, y: ty - cmY, z: 0.04, vx: -vInit - cmVx, vy: 0, vz: -0.02, mass: mT, radius: rT, color: '#f59e0b' }
      ];
    }

    this.pickEjectaTracers();
    this.computeForces(0.015, false);
    const cons = this.computeConservedQuantities();
    this.E0 = cons.E;
    this.L0 = cons.Lmag;
    this.updateTelemetry();
  }

  /**
   * Launches an additional custom impactor body mid-simulation or from staged mode.
   */
  spawnCustomImpactor(
    wx: number,
    wy: number,
    wz: number,
    wvx: number,
    wvy: number,
    wvz: number,
    massRatio: number
  ): boolean {
    const desired = Math.max(64, Math.min(280, Math.round(massRatio * 950)));
    const avail = Math.min(desired, MAX_PARTICLES - this.N);
    if (avail < 32) return false;

    this.addPlanetBody(
      wx,
      wy,
      wz,
      wvx,
      wvy,
      wvz,
      massRatio,
      Math.cbrt(massRatio),
      this.params.coreFrac * 0.88,
      3600,
      1650,
      0.16,
      avail,
      2,
      0
    );
    this.computeForces(0.015, false);
    const cons = this.computeConservedQuantities();
    this.E0 = cons.E;
    this.L0 = cons.Lmag;
    this.updateTelemetry();
    return true;
  }

  private pickEjectaTracers(): void {
    const candidates: number[] = [];
    for (let i = 0; i < this.N; i++) {
      if (this.mat[i] !== MAT_IRON && this.bodyTag[i] === 1) {
        candidates.push(i);
      }
    }
    const stride = Math.max(1, Math.floor(candidates.length / EJECTA_TRAIL_COUNT));
    for (let k = 0; k < EJECTA_TRAIL_COUNT; k++) {
      this.ejectaIds[k] = candidates.length > 0 ? candidates[(k * stride) % candidates.length] : -1;
    }
  }

  /**
   * Builds the 3D Barnes-Hut Octree for O(N log N) self-gravity.
   */
  private buildOctree(): void {
    const N = this.N;
    if (N === 0) return;

    let minX = this.x[0], maxX = this.x[0];
    let minY = this.y[0], maxY = this.y[0];
    let minZ = this.z[0], maxZ = this.z[0];

    for (let i = 1; i < N; i++) {
      const xi = this.x[i], yi = this.y[i], zi = this.z[i];
      if (xi < minX) minX = xi; else if (xi > maxX) maxX = xi;
      if (yi < minY) minY = yi; else if (yi > maxY) maxY = yi;
      if (zi < minZ) minZ = zi; else if (zi > maxZ) maxZ = zi;
    }

    const cx = 0.5 * (minX + maxX);
    const cy = 0.5 * (minY + maxY);
    const cz = 0.5 * (minZ + maxZ);
    const half = Math.max(maxX - minX, maxY - minY, maxZ - minZ) * 0.52 + 0.5;

    let nodeCount = 1;
    this.oCx[0] = cx;
    this.oCy[0] = cy;
    this.oCz[0] = cz;
    this.oHalf[0] = half;
    this.oMass[0] = 0;
    this.oComX[0] = 0;
    this.oComY[0] = 0;
    this.oComZ[0] = 0;
    this.oBody[0] = -1;
    for (let k = 0; k < 8; k++) this.oChild[k] = -1;

    const allocNode = (ncx: number, ncy: number, ncz: number, nh: number): number => {
      if (nodeCount >= MAX_OCT_NODES) return -1;
      const id = nodeCount++;
      this.oCx[id] = ncx;
      this.oCy[id] = ncy;
      this.oCz[id] = ncz;
      this.oHalf[id] = nh;
      this.oMass[id] = 0;
      this.oComX[id] = 0;
      this.oComY[id] = 0;
      this.oComZ[id] = 0;
      this.oBody[id] = -1;
      const b8 = id * 8;
      this.oChild[b8] = -1;
      this.oChild[b8 + 1] = -1;
      this.oChild[b8 + 2] = -1;
      this.oChild[b8 + 3] = -1;
      this.oChild[b8 + 4] = -1;
      this.oChild[b8 + 5] = -1;
      this.oChild[b8 + 6] = -1;
      this.oChild[b8 + 7] = -1;
      return id;
    };

    for (let i = 0; i < N; i++) {
      const px = this.x[i], py = this.y[i], pz = this.z[i], pm = this.m[i];
      if (!Number.isFinite(px) || !Number.isFinite(py) || !Number.isFinite(pz)) continue;

      let cur = 0;
      let depth = 0;
      while (depth < 20) {
        const oldM = this.oMass[cur];
        const newM = oldM + pm;
        const invM = 1.0 / newM;
        this.oComX[cur] = (this.oComX[cur] * oldM + px * pm) * invM;
        this.oComY[cur] = (this.oComY[cur] * oldM + py * pm) * invM;
        this.oComZ[cur] = (this.oComZ[cur] * oldM + pz * pm) * invM;
        this.oMass[cur] = newM;

        const b8 = cur * 8;
        let isLeaf = true;
        for (let k = 0; k < 8; k++) {
          if (this.oChild[b8 + k] !== -1) {
            isLeaf = false;
            break;
          }
        }

        if (isLeaf && this.oBody[cur] === -1) {
          this.oBody[cur] = i;
          break;
        }

        if (isLeaf && this.oBody[cur] >= 0) {
          const old = this.oBody[cur];
          this.oBody[cur] = -1;
          const oh = this.oHalf[cur] * 0.5;
          const oq =
            (this.x[old] >= this.oCx[cur] ? 1 : 0) |
            (this.y[old] >= this.oCy[cur] ? 2 : 0) |
            (this.z[old] >= this.oCz[cur] ? 4 : 0);
          let c = this.oChild[b8 + oq];
          if (c === -1) {
            c = allocNode(
              this.oCx[cur] + ((oq & 1) ? oh : -oh),
              this.oCy[cur] + ((oq & 2) ? oh : -oh),
              this.oCz[cur] + ((oq & 4) ? oh : -oh),
              oh
            );
            this.oChild[b8 + oq] = c;
          }
          if (c !== -1) {
            this.oMass[c] = this.m[old];
            this.oComX[c] = this.x[old];
            this.oComY[c] = this.y[old];
            this.oComZ[c] = this.z[old];
            this.oBody[c] = old;
          }
        }

        const q =
          (px >= this.oCx[cur] ? 1 : 0) |
          (py >= this.oCy[cur] ? 2 : 0) |
          (pz >= this.oCz[cur] ? 4 : 0);
        let c = this.oChild[b8 + q];
        if (c === -1) {
          const nh = this.oHalf[cur] * 0.5;
          c = allocNode(
            this.oCx[cur] + ((q & 1) ? nh : -nh),
            this.oCy[cur] + ((q & 2) ? nh : -nh),
            this.oCz[cur] + ((q & 4) ? nh : -nh),
            nh
          );
          this.oChild[b8 + q] = c;
          if (c === -1) break;
          this.oMass[c] = pm;
          this.oComX[c] = px;
          this.oComY[c] = py;
          this.oComZ[c] = pz;
          this.oBody[c] = i;
          break;
        }
        cur = c;
        depth++;
      }
    }
  }

  /**
   * Computes 3D Barnes-Hut self-gravity + 3D SPH Density, EOS Pressure, Monaghan Artificial Viscosity,
   * and Shock Heating / Thermal Conduction in two cached-pair passes.
   */
  computeForces(dt: number, heatEnabled: boolean): void {
    const N = this.N;
    for (let i = 0; i < N; i++) {
      this.ax[i] = 0;
      this.ay[i] = 0;
      this.az[i] = 0;
      this.du[i] = 0;
    }
    if (N === 0) return;

    this.buildOctree();

    // -----------------------------------------------------------------------
    // 1. 3D Barnes-Hut Self-Gravity (Plummer softening eps = 0.085)
    // -----------------------------------------------------------------------
    const soft2 = 0.085 * 0.085;
    const theta2 = 0.65 * 0.65;

    for (let i = 0; i < N; i++) {
      const px = this.x[i], py = this.y[i], pz = this.z[i];
      let fx = 0, fy = 0, fz = 0;
      let sp = 0;
      this.oStack[sp++] = 0;

      while (sp > 0) {
        const node = this.oStack[--sp];
        const nm = this.oMass[node];
        if (nm === 0) continue;
        const body = this.oBody[node];
        if (body === i) continue;

        const dx = this.oComX[node] - px;
        const dy = this.oComY[node] - py;
        const dz = this.oComZ[node] - pz;
        const d2 = dx * dx + dy * dy + dz * dz + soft2;
        const w = this.oHalf[node] * 2;

        if (body >= 0 || w * w < theta2 * d2) {
          const invD = 1.0 / Math.sqrt(d2);
          const f = G_CONST * nm * invD * invD * invD;
          fx += dx * f;
          fy += dy * f;
          fz += dz * f;
        } else {
          const b8 = node * 8;
          for (let k = 0; k < 8; k++) {
            const c = this.oChild[b8 + k];
            if (c >= 0 && sp < 508) this.oStack[sp++] = c;
          }
        }
      }
      this.ax[i] = fx;
      this.ay[i] = fy;
      this.az[i] = fz;
    }

    // -----------------------------------------------------------------------
    // 2. 3D Spatial Hash + SPH Pass 1: Density rho_i & Pair Caching
    // -----------------------------------------------------------------------
    let maxH = 0.24;
    for (let i = 0; i < N; i++) {
      if (this.h[i] > maxH) maxH = this.h[i];
      // Self-density contribution W(0, H) = 8 / (pi * H^3)
      const hi = this.h[i];
      this.rho[i] = this.m[i] * (2.546479089 / (hi * hi * hi));
    }

    const cellSize = Math.max(0.22, maxH);
    const invCell = 1.0 / cellSize;
    this.hashHead.fill(-1);

    for (let i = 0; i < N; i++) {
      const cx = Math.floor(this.x[i] * invCell);
      const cy = Math.floor(this.y[i] * invCell);
      const cz = Math.floor(this.z[i] * invCell);
      const hIdx = ((cx * 73856093) ^ (cy * 19349663) ^ (cz * 83492791)) & HASH_MASK;
      this.hashNext[i] = this.hashHead[hIdx];
      this.hashHead[hIdx] = i;
    }

    let pairCount = 0;
    for (let i = 0; i < N; i++) {
      const xi = this.x[i], yi = this.y[i], zi = this.z[i];
      const hi = this.h[i], mi = this.m[i];
      const cx = Math.floor(xi * invCell);
      const cy = Math.floor(yi * invCell);
      const cz = Math.floor(zi * invCell);

      for (let ox = -1; ox <= 1; ox++) {
        const hx = (cx + ox) * 73856093;
        for (let oy = -1; oy <= 1; oy++) {
          const hxy = hx ^ ((cy + oy) * 19349663);
          for (let oz = -1; oz <= 1; oz++) {
            const hIdx = (hxy ^ ((cz + oz) * 83492791)) & HASH_MASK;
            for (let j = this.hashHead[hIdx]; j !== -1; j = this.hashNext[j]) {
              if (j <= i) continue;
              const dx = this.x[j] - xi;
              const dy = this.y[j] - yi;
              const dz = this.z[j] - zi;
              const hij = 0.5 * (hi + this.h[j]);
              const d2 = dx * dx + dy * dy + dz * dz;
              if (d2 >= hij * hij || d2 < 1e-12) continue;

              const d = Math.sqrt(d2);
              const q = d / hij;
              const sigma = 2.546479089 / (hij * hij * hij); // 8 / (pi * H^3)
              const wVal =
                q <= 0.5
                  ? sigma * (1.0 - 6.0 * q * q + 6.0 * q * q * q)
                  : sigma * 2.0 * (1.0 - q) * (1.0 - q) * (1.0 - q);

              this.rho[i] += this.m[j] * wVal;
              this.rho[j] += mi * wVal;

              if (pairCount < MAX_SPH_PAIRS) {
                this.pairI[pairCount] = i;
                this.pairJ[pairCount] = j;
                this.pairDx[pairCount] = dx;
                this.pairDy[pairCount] = dy;
                this.pairDz[pairCount] = dz;
                this.pairD[pairCount] = d;
                this.pairH[pairCount] = hij;
                pairCount++;
              }
            }
          }
        }
      }
    }

    // -----------------------------------------------------------------------
    // 3. Dual-Material Mie-Grüneisen / Tillotson-Inspired Equation of State
    // -----------------------------------------------------------------------
    const stiffMult = this.params.eosStiffness;
    let maxCs = 0.35;

    for (let i = 0; i < N; i++) {
      const mType = this.mat[i];
      const rho0 = MAT_RHO0[mType];
      const kCold = MAT_K_COLD[mType] * stiffMult;
      const ri = Math.max(0.015, this.rho[i]);
      this.rho[i] = ri;

      const ratio = ri / rho0;
      const pCold = ratio > 1.0 ? kCold * (ratio * ratio - 1.0) : 0.0;

      // Thermal expansion + supercritical vapor ideal-gas branch
      const T = this.temp[i];
      const tVap = mType === MAT_IRON ? 4800 : mType === MAT_VOLATILE ? 650 : 3600;
      const tMelt = mType === MAT_IRON ? 1800 : mType === MAT_VOLATILE ? 273 : 1350;
      let pTherm = 0;
      if (T > tVap) {
        pTherm = Math.min(0.42, 0.000032 * ri * (T - tVap));
      } else if (T > tMelt && ratio > 0.85) {
        pTherm = Math.min(0.08, 0.000006 * ri * (T - tMelt));
      }

      const pTot = Math.max(0, pCold + pTherm);
      this.pressure[i] = pTot;

      const dPdrho = (2.0 * kCold * Math.max(1.0, ratio)) / rho0 + (pTherm > 0 ? (1.35 * pTherm) / ri : 0);
      const cs = Math.sqrt(Math.max(0.18, dPdrho));
      this.soundSpeed[i] = cs;
      if (cs > maxCs) maxCs = cs;
    }
    this.maxSoundSeen = maxCs;

    // -----------------------------------------------------------------------
    // 4. SPH Pass 2: Symmetric Pressure Gradient + Monaghan Artificial Viscosity
    //    + Shock Heating + Thermal Conduction (Strictly conserves P and L!)
    // -----------------------------------------------------------------------
    const alphaVisc = this.params.viscosity;
    const betaVisc = alphaVisc * 1.85;
    const SHOCK_K_PER_SIM_E = 11500.0;
    let stepShockSum = 0;

    for (let p = 0; p < pairCount; p++) {
      const i = this.pairI[p];
      const j = this.pairJ[p];
      const dx = this.pairDx[p]; // x_j - x_i
      const dy = this.pairDy[p];
      const dz = this.pairDz[p];
      const d = this.pairD[p];
      const hij = this.pairH[p];

      const q = d / hij;
      const sigma = 2.546479089 / (hij * hij * hij);
      // Positive radial gradient magnitude (-dW/dr > 0)
      const negDWdr =
        q <= 0.5
          ? (sigma / hij) * (12.0 * q - 18.0 * q * q)
          : (sigma / hij) * (6.0 * (1.0 - q) * (1.0 - q));

      if (negDWdr <= 0) continue;

      const rhoI = this.rho[i];
      const rhoJ = this.rho[j];
      const pTerm = this.pressure[i] / (rhoI * rhoI) + this.pressure[j] / (rhoJ * rhoJ);

      // Relative velocity v_j - v_i
      const dvx = this.vx[j] - this.vx[i];
      const dvy = this.vy[j] - this.vy[i];
      const dvz = this.vz[j] - this.vz[i];
      const vDotR = dvx * dx + dvy * dy + dvz * dz;

      let piVisc = 0;
      if (vDotR < 0) {
        // Approaching pair -> Monaghan shock-capturing viscosity
        const mu = (hij * vDotR) / (d * d + 0.01 * hij * hij); // negative
        const cBar = 0.5 * (this.soundSpeed[i] + this.soundSpeed[j]);
        const rhoBar = 0.5 * (rhoI + rhoJ);
        piVisc = (-alphaVisc * cBar * mu + betaVisc * mu * mu) / rhoBar;
      }

      const factor = pTerm + piVisc;
      const gradScale = negDWdr / d; // grad_i W = gradScale * (dx, dy, dz)

      // Equal and opposite pair forces: a_i -= m_j * factor * grad_i W; a_j += m_i * factor * grad_i W
      const gx = dx * gradScale;
      const gy = dy * gradScale;
      const gz = dz * gradScale;

      const mi = this.m[i];
      const mj = this.m[j];
      const aiScale = mj * factor;
      const ajScale = mi * factor;

      this.ax[i] -= aiScale * gx;
      this.ay[i] -= aiScale * gy;
      this.az[i] -= aiScale * gz;

      this.ax[j] += ajScale * gx;
      this.ay[j] += ajScale * gy;
      this.az[j] += ajScale * gz;

      if (heatEnabled) {
        // 1. Longitudinal adiabatic compression wave (-div v converging fluid + acoustic wave propagation across SPH neighbors)
        if (vDotR < 0) {
          const vRad = -vDotR / Math.max(0.05, d);
          const comp = Math.min(1.5, vRad * (1.0 - q) * 1.65);
          if (comp > this.compressWave[i]) this.compressWave[i] = comp;
          if (comp > this.compressWave[j]) this.compressWave[j] = comp;

          // 2. Irreversible Monaghan viscous shock dissipation (KE -> internal thermal energy)
          if (piVisc > 0) {
            const shockPower = 0.5 * piVisc * (-vDotR) * gradScale * SHOCK_K_PER_SIM_E;
            const dUi = Math.min(48000, mj * shockPower);
            const dUj = Math.min(48000, mi * shockPower);
            this.du[i] += dUi;
            this.du[j] += dUj;
            stepShockSum += (dUi * mi + dUj * mj) * dt;

            const sNormI = Math.min(1.5, dUi / 12500);
            const sNormJ = Math.min(1.5, dUj / 12500);
            if (sNormI > this.shockHeat[i]) this.shockHeat[i] = sNormI;
            if (sNormJ > this.shockHeat[j]) this.shockHeat[j] = sNormJ;
          }
        }

        // Acoustic pressure-wave propagation between contacting SPH neighbors (transmits seismic wavefront to antipode!)
        const wCouple = 0.26 * (1.0 - q);
        const cDiff = this.compressWave[j] - this.compressWave[i];
        if (cDiff > 0.04) {
          this.compressWave[i] = Math.min(1.5, this.compressWave[i] + cDiff * wCouple);
        } else if (cDiff < -0.04) {
          this.compressWave[j] = Math.min(1.5, this.compressWave[j] - cDiff * wCouple);
        }

        // 3. Oblique tangential shear velocity transfer |v_rel x r_hat| across contacting layers
        const dv2 = dvx * dvx + dvy * dvy + dvz * dvz;
        const vRadSq = (vDotR * vDotR) / Math.max(1e-5, d * d);
        const vTan = Math.sqrt(Math.max(0, dv2 - vRadSq));
        if (vTan > 0.14) {
          const sh = Math.min(1.5, (vTan - 0.14) * (1.0 - q) * 1.45);
          if (sh > this.shearFlux[i]) this.shearFlux[i] = sh;
          if (sh > this.shearFlux[j]) this.shearFlux[j] = sh;
        }

        // Artificial thermal conductivity (smooths hot/cold interface noise into continuous gradients)
        const dT = this.temp[j] - this.temp[i];
        const cond = 0.11 * (1.0 - q) * dT;
        this.du[i] += cond;
        this.du[j] -= cond;
      }
    }

    if (heatEnabled) {
      this.frameShockHeat += stepShockSum;
    }

    let maxA2 = 0;
    for (let i = 0; i < N; i++) {
      const a2 = this.ax[i] * this.ax[i] + this.ay[i] * this.ay[i] + this.az[i] * this.az[i];
      if (a2 > maxA2) maxA2 = a2;
    }
    this.maxAccelSeen = Math.sqrt(maxA2);
  }

  /**
   * Computes total mechanical energy E = KE + PE and 3D angular momentum vector L.
   */
  computeConservedQuantities(): { E: number; Lx: number; Ly: number; Lz: number; Lmag: number } {
    const N = this.N;
    let KE = 0, PE = 0;
    let Lx = 0, Ly = 0, Lz = 0;
    const soft2 = 0.085 * 0.085;
    const theta2 = 0.65 * 0.65;

    for (let i = 0; i < N; i++) {
      const pm = this.m[i];
      const px = this.x[i], py = this.y[i], pz = this.z[i];
      const pvx = this.vx[i], pvy = this.vy[i], pvz = this.vz[i];

      KE += 0.5 * pm * (pvx * pvx + pvy * pvy + pvz * pvz);
      Lx += pm * (py * pvz - pz * pvy);
      Ly += pm * (pz * pvx - px * pvz);
      Lz += pm * (px * pvy - py * pvx);

      let pot = 0;
      let sp = 0;
      this.oStack[sp++] = 0;
      while (sp > 0) {
        const node = this.oStack[--sp];
        const nm = this.oMass[node];
        if (nm === 0) continue;
        const body = this.oBody[node];
        if (body === i) continue;

        const dx = this.oComX[node] - px;
        const dy = this.oComY[node] - py;
        const dz = this.oComZ[node] - pz;
        const d2 = dx * dx + dy * dy + dz * dz + soft2;
        const w = this.oHalf[node] * 2;

        if (body >= 0 || w * w < theta2 * d2) {
          pot -= (G_CONST * nm) / Math.sqrt(d2);
        } else {
          const b8 = node * 8;
          for (let k = 0; k < 8; k++) {
            const c = this.oChild[b8 + k];
            if (c >= 0 && sp < 508) this.oStack[sp++] = c;
          }
        }
      }
      PE += 0.5 * pm * pot;
    }

    return {
      E: KE + PE,
      Lx,
      Ly,
      Lz,
      Lmag: Math.hypot(Lx, Ly, Lz)
    };
  }

  /**
   * Advances physics by one Velocity Verlet (Kick-Drift-Kick) substep.
   */
  stepSubstep(dt: number): void {
    const N = this.N;
    if (N === 0) return;

    const halfDt = 0.5 * dt;
    for (let i = 0; i < N; i++) {
      this.vx[i] += this.ax[i] * halfDt;
      this.vy[i] += this.ay[i] * halfDt;
      this.vz[i] += this.az[i] * halfDt;
      this.x[i] += this.vx[i] * dt;
      this.y[i] += this.vy[i] * dt;
      this.z[i] += this.vz[i] * dt;
    }

    this.computeForces(dt, true);

    for (let i = 0; i < N; i++) {
      this.vx[i] += this.ax[i] * halfDt;
      this.vy[i] += this.ay[i] * halfDt;
      this.vz[i] += this.az[i] * halfDt;

      // Update internal energy u + optical-depth radiative cooling
      const mType = this.mat[i];
      const floorU = MAT_TEMP_FLOOR[mType];
      const rho0 = MAT_RHO0[mType];
      // Exposed low-density ejecta cools faster than optically thick planetary core
      const exposure = Math.max(0.08, Math.min(1.6, 1.35 - this.rho[i] / rho0));
      const T = this.temp[i];
      const radCool = exposure * (mType === MAT_IRON ? 0.006 : 0.022) * Math.pow(Math.max(0, T - floorU) / 2500, 1.45) * 1400;

      const deltaU = Math.max(-1800, Math.min(2800, (this.du[i] - radCool) * dt));
      this.u[i] = Math.max(floorU, Math.min(24000, this.u[i] + deltaU));

      const [tk, ph] = enthalpyToTempAndPhase(this.u[i], mType);
      this.temp[i] = tk;
      this.phase[i] = ph;
      // Fast shock decay keeps Mach front razor-thin; slightly slower wave decay reveals acoustic propagation to antipode
      this.shockHeat[i] *= Math.exp(-5.0 * dt);
      this.compressWave[i] *= Math.exp(-2.8 * dt);
      this.shearFlux[i] *= Math.exp(-2.4 * dt);
      if (tk > this.peakTempEver) this.peakTempEver = tk;
    }

    this.simTime += dt;
  }

  /**
   * CFL-driven adaptive substep count based on peak speed, sound speed, and peak acceleration.
   */
  chooseAdaptiveSubSteps(simDtTotal: number): number {
    let maxV2 = 0;
    for (let i = 0; i < this.N; i++) {
      const v2 = this.vx[i] * this.vx[i] + this.vy[i] * this.vy[i] + this.vz[i] * this.vz[i];
      if (v2 > maxV2) maxV2 = v2;
    }
    const maxSig = Math.sqrt(maxV2) + this.maxSoundSeen;
    const cflNeed = Math.ceil((maxSig * simDtTotal) / 0.072);
    const accNeed = Math.ceil(Math.sqrt(Math.max(0.01, this.maxAccelSeen) * simDtTotal) * 2.1);
    return Math.max(2, Math.min(8, Math.max(cflNeed, accNeed)));
  }

  /**
   * Advances one simulation frame with adaptive sub-stepping and detects collision shock events.
   */
  advanceFrame(baseDt = 0.036): { shockTriggered: boolean; isReimpact: boolean; newMoonSeed: boolean } {
    const simDtTotal = Math.min(0.11, baseDt * this.params.timeScale);
    const subSteps = this.chooseAdaptiveSubSteps(simDtTotal);
    this.lastSubSteps = subSteps;
    const subDt = simDtTotal / subSteps;

    this.frameShockHeat = 0;
    for (let s = 0; s < subSteps; s++) {
      this.stepSubstep(subDt);
    }

    this.updateMicroTracers(simDtTotal);
    this.recordTrails(simDtTotal);

    let shockTriggered = false;
    let isReimpact = false;
    if (this.frameShockHeat > 135 && this.simTime - this.lastShockSpikeTime > 1.45) {
      this.lastShockSpikeTime = this.simTime;
      this.impactCount++;
      shockTriggered = true;
      isReimpact = this.impactCount >= 2;
      this.shockwaves.push({
        x: this.telemetry.earthX,
        y: this.telemetry.earthY,
        z: this.telemetry.earthZ,
        r: Math.max(0.6, this.telemetry.earthR * 0.72),
        maxR: isReimpact ? 10.5 : 8.5,
        alpha: 0.92,
        color: isReimpact ? '#fde047' : '#22d3ee'
      });
      this.impactFlash = isReimpact ? 0.78 : 0.95;
      this.shakeMag = isReimpact ? 3.2 : 4.8;
    }

    let newMoonSeed = false;
    if (!this.moonDetectedEventFired && this.simTime > 4.0) {
      if (this.telemetry.clumps.some((c) => c.kind === 'moon' && c.massML >= 0.35)) {
        this.moonDetectedEventFired = true;
        newMoonSeed = true;
      }
    }

    return { shockTriggered, isReimpact, newMoonSeed };
  }

  /**
   * Emits and advects lightweight incandescent micro-sparks and vapor-plume filaments
   * from active shock fronts and superheated shear zones without adding SPH O(N^2) overhead.
   */
  private updateMicroTracers(dt: number): void {
    const N = this.N;
    if (N === 0) return;

    // 1. Spawn micro-sparks from actively shocked or superheated vaporizing particles
    let spawned = 0;
    const maxPerFrame = this.frameShockHeat > 80 ? 85 : 22;
    const stride = Math.max(1, Math.floor(N / 420));
    const offset = Math.floor(this.rng.next() * stride);

    for (let i = offset; i < N && spawned < maxPerFrame; i += stride) {
      const sh = this.shockHeat[i];
      const T = this.temp[i];
      if (sh < 0.22 && T < 4400) continue;

      const emitProb = sh > 0.28 ? Math.min(0.95, sh * 0.85) : 0.16;
      if (this.rng.next() > emitProb) continue;

      const slot = this.tracerWriteCursor;
      this.tracerWriteCursor = (this.tracerWriteCursor + 1) % MAX_TRACERS;
      if (this.tracerCount < MAX_TRACERS) this.tracerCount++;

      // Spray slightly outward from local motion with chaotic turbulence
      const jitter = 0.08 + sh * 0.16;
      const sprayV = 0.22 + sh * 0.65;
      this.tracerX[slot] = this.x[i] + this.rng.signed() * jitter;
      this.tracerY[slot] = this.y[i] + this.rng.signed() * jitter;
      this.tracerZ[slot] = this.z[i] + this.rng.signed() * jitter;
      this.tracerVx[slot] = this.vx[i] + this.rng.signed() * sprayV;
      this.tracerVy[slot] = this.vy[i] + this.rng.signed() * sprayV;
      this.tracerVz[slot] = this.vz[i] + this.rng.signed() * sprayV;
      this.tracerTemp[slot] = Math.min(14000, Math.max(3200, T + sh * 4200));
      const maxLife = 1.6 + this.rng.next() * 3.6;
      this.tracerLife[slot] = maxLife;
      this.tracerMaxLife[slot] = maxLife;
      spawned++;
    }

    // 2. Ballistic gravity advection around Proto-Earth remnant
    const ex = this.telemetry.earthX;
    const ey = this.telemetry.earthY;
    const ez = this.telemetry.earthZ;
    const mu = G_CONST * Math.max(0.4, this.telemetry.earthMass);
    const soft2 = 0.35;

    for (let k = 0; k < this.tracerCount; k++) {
      const life = this.tracerLife[k];
      if (life <= 0) continue;
      this.tracerLife[k] = life - dt;
      if (this.tracerLife[k] <= 0) continue;

      const dx = ex - this.tracerX[k];
      const dy = ey - this.tracerY[k];
      const dz = ez - this.tracerZ[k];
      const d2 = dx * dx + dy * dy + dz * dz + soft2;
      const invD3 = mu / (d2 * Math.sqrt(d2));

      this.tracerVx[k] += dx * invD3 * dt;
      this.tracerVy[k] += dy * invD3 * dt;
      this.tracerVz[k] += dz * invD3 * dt;
      this.tracerX[k] += this.tracerVx[k] * dt;
      this.tracerY[k] += this.tracerVy[k] * dt;
      this.tracerZ[k] += this.tracerVz[k] * dt;
      // Radiative cooling of fine droplets
      this.tracerTemp[k] = Math.max(1200, this.tracerTemp[k] * Math.exp(-0.28 * dt));
    }
  }

  /**
   * Computes a clamped impact angle [0..82 deg] when the user directly drags staged Theia on canvas.
   */
  computeStagedAngleFromWorld(wx: number, wy: number): number {
    const eB = this.stagedBodies[0];
    if (!eB) return this.params.angle;
    const contactR = 1.0 + Math.cbrt(this.params.massRatio);
    const dy = eB.y - wy; // negative y below Earth gives positive oblique impact parameter b
    const ratio = Math.max(0, Math.min(0.985, dy / Math.max(0.5, contactR)));
    return Math.round((Math.asin(ratio) * 180) / Math.PI);
  }

  private recordTrails(dt: number): void {
    this.trailAccum += dt;
    if (this.trailAccum < 0.14) return;
    this.trailAccum = 0;

    this.earthTrailX[this.trailHead] = this.telemetry.earthX;
    this.earthTrailY[this.trailHead] = this.telemetry.earthY;
    this.earthTrailZ[this.trailHead] = this.telemetry.earthZ;

    const c1 = this.telemetry.clumps[0];
    this.clumpTrailX[this.trailHead] = c1 ? c1.x : this.telemetry.earthX;
    this.clumpTrailY[this.trailHead] = c1 ? c1.y : this.telemetry.earthY;
    this.clumpTrailZ[this.trailHead] = c1 ? c1.z : this.telemetry.earthZ;

    for (let k = 0; k < EJECTA_TRAIL_COUNT; k++) {
      const id = this.ejectaIds[k];
      if (id >= 0 && id < this.N) {
        this.ejectaTrailX[k][this.trailHead] = this.x[id];
        this.ejectaTrailY[k][this.trailHead] = this.y[id];
        this.ejectaTrailZ[k][this.trailHead] = this.z[id];
      }
    }

    this.trailHead = (this.trailHead + 1) % TRAIL_LEN;
    if (this.trailCount < TRAIL_LEN) this.trailCount++;
  }

  /**
   * 3D Friends-of-Friends clump finder + Roche accretion disk, iron depletion, phase fractions, and conservation metrics.
   */
  updateTelemetry(): TelemetryData {
    const N = this.N;
    if (N === 0) return this.telemetry;

    let solidN = 0, moltenN = 0, vaporN = 0;
    let rhoSum = 0;
    for (let i = 0; i < N; i++) {
      const ph = this.phase[i];
      if (ph === PHASE_SOLID) solidN++;
      else if (ph === PHASE_MOLTEN) moltenN++;
      else vaporN++;
      rhoSum += this.rho[i];
    }

    // 3D FoF spatial hash
    const clumpCell = 0.48;
    const invC = 1.0 / clumpCell;
    this.cHashHead.fill(-1);
    this.cVisited.fill(0, 0, N);

    for (let i = 0; i < N; i++) {
      const cx = Math.floor(this.x[i] * invC);
      const cy = Math.floor(this.y[i] * invC);
      const cz = Math.floor(this.z[i] * invC);
      const hIdx = ((cx * 73856093) ^ (cy * 19349663) ^ (cz * 83492791)) & CLUMP_HASH_MASK;
      this.cHashNext[i] = this.cHashHead[hIdx];
      this.cHashHead[hIdx] = i;
    }

    interface RawClump {
      x: number; y: number; z: number;
      vx: number; vy: number; vz: number;
      r: number; mass: number; coreMass: number; mantleMass: number; coreFrac: number;
    }

    const found: RawClump[] = [];
    const linkDist2 = 0.42 * 0.42;

    for (let i = 0; i < N; i++) {
      if (this.cVisited[i]) continue;
      let qHead = 0, qTail = 0;
      this.cQueue[qTail++] = i;
      this.cVisited[i] = 1;

      let cm = 0, ccx = 0, ccy = 0, ccz = 0;
      let cvx = 0, cvy = 0, cvz = 0;
      let cCore = 0, cMantle = 0;

      while (qHead < qTail) {
        const u = this.cQueue[qHead++];
        const um = this.m[u];
        cm += um;
        ccx += this.x[u] * um;
        ccy += this.y[u] * um;
        ccz += this.z[u] * um;
        cvx += this.vx[u] * um;
        cvy += this.vy[u] * um;
        cvz += this.vz[u] * um;
        if (this.mat[u] === MAT_IRON) cCore += um; else cMantle += um;

        const ucx = Math.floor(this.x[u] * invC);
        const ucy = Math.floor(this.y[u] * invC);
        const ucz = Math.floor(this.z[u] * invC);

        for (let ox = -1; ox <= 1; ox++) {
          const hx = (ucx + ox) * 73856093;
          for (let oy = -1; oy <= 1; oy++) {
            const hxy = hx ^ ((ucy + oy) * 19349663);
            for (let oz = -1; oz <= 1; oz++) {
              const hIdx = (hxy ^ ((ucz + oz) * 83492791)) & CLUMP_HASH_MASK;
              for (let v = this.cHashHead[hIdx]; v !== -1; v = this.cHashNext[v]) {
                if (this.cVisited[v]) continue;
                const dx = this.x[v] - this.x[u];
                const dy = this.y[v] - this.y[u];
                const dz = this.z[v] - this.z[u];
                if (dx * dx + dy * dy + dz * dz <= linkDist2) {
                  this.cVisited[v] = 1;
                  this.cQueue[qTail++] = v;
                }
              }
            }
          }
        }
      }

      if (qTail >= 8 && cm > 0.003) {
        const invCm = 1.0 / cm;
        const fx = ccx * invCm, fy = ccy * invCm, fz = ccz * invCm;
        let maxD2 = 0;
        for (let k = 0; k < qTail; k++) {
          const u = this.cQueue[k];
          const d2 = (this.x[u] - fx) ** 2 + (this.y[u] - fy) ** 2 + (this.z[u] - fz) ** 2;
          if (d2 > maxD2) maxD2 = d2;
        }
        found.push({
          x: fx, y: fy, z: fz,
          vx: cvx * invCm, vy: cvy * invCm, vz: cvz * invCm,
          r: Math.min(3.4, Math.sqrt(maxD2)),
          mass: cm,
          coreMass: cCore,
          mantleMass: cMantle,
          coreFrac: cm > 0 ? cCore / cm : 0
        });
      }
    }

    found.sort((a, b) => b.mass - a.mass);

    let earth = found[0];
    if (!earth) {
      let tm = 0, ex = 0, ey = 0, ez = 0, evx = 0, evy = 0, evz = 0, cM = 0, mM = 0;
      for (let i = 0; i < N; i++) {
        const pm = this.m[i];
        tm += pm;
        ex += this.x[i] * pm; ey += this.y[i] * pm; ez += this.z[i] * pm;
        evx += this.vx[i] * pm; evy += this.vy[i] * pm; evz += this.vz[i] * pm;
        if (this.mat[i] === MAT_IRON) cM += pm; else mM += pm;
      }
      if (tm > 0) {
        ex /= tm; ey /= tm; ez /= tm;
        evx /= tm; evy /= tm; evz /= tm;
      }
      earth = {
        x: ex, y: ey, z: ez,
        vx: evx, vy: evy, vz: evz,
        r: 1.0, mass: tm, coreMass: cM, mantleMass: mM,
        coreFrac: tm > 0 ? cM / tm : 0.32
      };
    }

    const clumps: ClumpInfo[] = [];
    let moonIdx = 1;
    let clumpIdx = 1;
    for (let i = 1; i < Math.min(found.length, 6); i++) {
      const c = found[i];
      const rx = c.x - earth.x, ry = c.y - earth.y, rz = c.z - earth.z;
      const dist = Math.hypot(rx, ry, rz);
      const orb = computeKeplerOrbit3D(
        rx, ry, rz,
        c.vx - earth.vx, c.vy - earth.vy, c.vz - earth.vz,
        G_CONST * (earth.mass + c.mass)
      );
      const bound = orb ? orb.bound : false;
      const isMoon = bound && dist > ROCHE_LIMIT_RE;
      const kind: ClumpInfo['kind'] = !bound ? 'escaping' : isMoon ? 'moon' : 'clump';
      const label =
        kind === 'moon'
          ? `MOON-${moonIdx++}`
          : kind === 'escaping'
            ? `ESC-${clumpIdx++}`
            : `CLUMP-${clumpIdx++}`;

      clumps.push({
        id: i,
        label,
        kind,
        x: c.x, y: c.y, z: c.z,
        vx: c.vx, vy: c.vy, vz: c.vz,
        radius: c.r,
        mass: c.mass,
        massML: c.mass / LUNAR_MASS_IN_ME,
        coreFrac: c.coreFrac,
        dist,
        a: orb ? orb.a : Infinity,
        e: orb ? orb.e : 0,
        incDeg: orb ? orb.incDeg : 0,
        periodHr: orb ? orb.periodHr : Infinity,
        periapsis: orb ? orb.periapsis : dist,
        bound,
        recollide: orb ? orb.periapsis < earth.r + c.r * 0.85 : false,
        argPeriapsis: orb ? orb.argPeriapsis : 0
      });
    }

    let totalMass = 0, diskMass = 0, diskIronMass = 0, escMass = 0, pkT = 0, pkP = 0;
    let ejSpdSum = 0, ejSpdN = 0;
    const rocheSq = ROCHE_LIMIT_RE * ROCHE_LIMIT_RE;
    const coreRadSq = Math.max(earth.r * 1.15, 1.35) ** 2;

    for (let i = 0; i < N; i++) {
      const pm = this.m[i];
      totalMass += pm;
      if (this.temp[i] > pkT) pkT = this.temp[i];
      if (this.pressure[i] > pkP) pkP = this.pressure[i];

      const dx = this.x[i] - earth.x;
      const dy = this.y[i] - earth.y;
      const dz = this.z[i] - earth.z;
      const d2 = dx * dx + dy * dy + dz * dz;
      const d = Math.sqrt(d2 + 1e-6);

      const dvx = this.vx[i] - earth.vx;
      const dvy = this.vy[i] - earth.vy;
      const dvz = this.vz[i] - earth.vz;
      const v2 = dvx * dvx + dvy * dvy + dvz * dvz;
      const specE = 0.5 * v2 - (G_CONST * Math.max(0.2, earth.mass)) / d;

      if (specE > 0 && d2 > rocheSq) {
        escMass += pm;
      } else if (d2 > rocheSq && d2 > coreRadSq) {
        diskMass += pm;
        if (this.mat[i] === MAT_IRON) diskIronMass += pm;
      }

      if (d > 2.2) {
        ejSpdSum += Math.sqrt(v2);
        ejSpdN++;
      }
    }

    const avgEjV = ejSpdN > 10 ? Math.max(0.35, ejSpdSum / ejSpdN) : 0.72;
    const cons = this.computeConservedQuantities();
    const invN = 100 / N;

    this.telemetry = {
      simTimeHr: this.simTime * T0_HOURS,
      earthX: earth.x,
      earthY: earth.y,
      earthZ: earth.z,
      earthVx: earth.vx,
      earthVy: earth.vy,
      earthVz: earth.vz,
      earthR: earth.r,
      earthMass: earth.mass,
      earthCoreMass: earth.coreMass,
      earthMantleMass: earth.mantleMass,
      diskMassML: diskMass / LUNAR_MASS_IN_ME,
      diskIronPct: diskMass > 1e-6 ? (diskIronMass / diskMass) * 100 : 0,
      escapingPct: totalMass > 0 ? (escMass / totalMass) * 100 : 0,
      peakTempK: pkT,
      peakPressureGPa: pkP * 420,
      meanDensityGcm3: (rhoSum / N) * RHO_UNIT_G_CM3,
      shockRate: this.frameShockHeat,
      solidPct: solidN * invN,
      moltenPct: moltenN * invN,
      vaporPct: vaporN * invN,
      angMomLEM: cons.Lmag / EARTH_MOON_ANG_MOM,
      eDriftPct: Math.abs(this.E0) > 1e-8 ? ((cons.E - this.E0) / Math.abs(this.E0)) * 100 : 0,
      lDriftPct: Math.abs(this.L0) > 1e-8 ? ((cons.Lmag - this.L0) / Math.abs(this.L0)) * 100 : 0,
      escRadiusAvg: Math.max(3.4, Math.min(44, (2 * G_CONST * Math.max(0.5, earth.mass)) / (avgEjV * avgEjV))),
      subSteps: this.lastSubSteps,
      clumps
    };

    return this.telemetry;
  }

  /**
   * Captures a full 3D deep snapshot for the experiment flight recorder.
   */
  captureSnapshot(): ReplaySnapshot {
    const N = this.N;
    return {
      t: this.simTime,
      n: N,
      E0: this.E0,
      L0: this.L0,
      peakTempEver: this.peakTempEver,
      x: new Float32Array(this.x.subarray(0, N)),
      y: new Float32Array(this.y.subarray(0, N)),
      z: new Float32Array(this.z.subarray(0, N)),
      vx: new Float32Array(this.vx.subarray(0, N)),
      vy: new Float32Array(this.vy.subarray(0, N)),
      vz: new Float32Array(this.vz.subarray(0, N)),
      u: new Float32Array(this.u.subarray(0, N)),
      temp: new Float32Array(this.temp.subarray(0, N)),
      rho: new Float32Array(this.rho.subarray(0, N)),
      pressure: new Float32Array(this.pressure.subarray(0, N)),
      m: new Float32Array(this.m.subarray(0, N)),
      h: new Float32Array(this.h.subarray(0, N)),
      mat: new Uint8Array(this.mat.subarray(0, N)),
      tag: new Uint8Array(this.bodyTag.subarray(0, N)),
      shockHeat: new Float32Array(this.shockHeat.subarray(0, N)),
      compressWave: new Float32Array(this.compressWave.subarray(0, N)),
      shearFlux: new Float32Array(this.shearFlux.subarray(0, N)),
      telemetry: {
        ...this.telemetry,
        clumps: this.telemetry.clumps.map((c) => ({ ...c }))
      }
    };
  }

  /**
   * Restores full 3D particle & thermodynamic state from a recorded replay snapshot.
   */
  restoreSnapshot(snap: ReplaySnapshot, recomputeForces = false): void {
    const N = snap.n;
    this.N = N;
    this.simTime = snap.t;
    this.E0 = snap.E0;
    this.L0 = snap.L0;
    this.peakTempEver = snap.peakTempEver;

    this.x.set(snap.x, 0);
    this.y.set(snap.y, 0);
    this.z.set(snap.z, 0);
    this.vx.set(snap.vx, 0);
    this.vy.set(snap.vy, 0);
    this.vz.set(snap.vz, 0);
    this.u.set(snap.u, 0);
    this.temp.set(snap.temp, 0);
    this.rho.set(snap.rho, 0);
    this.pressure.set(snap.pressure, 0);
    this.m.set(snap.m, 0);
    this.h.set(snap.h, 0);
    this.mat.set(snap.mat, 0);
    this.bodyTag.set(snap.tag, 0);

    for (let i = 0; i < N; i++) {
      const [tk, ph] = enthalpyToTempAndPhase(this.u[i], this.mat[i]);
      this.temp[i] = tk;
      this.phase[i] = ph;
    }

    this.telemetry = {
      ...snap.telemetry,
      clumps: snap.telemetry.clumps.map((c) => ({ ...c }))
    };

    this.shockHeat.fill(0);
    this.compressWave.fill(0);
    this.shearFlux.fill(0);
    if (snap.shockHeat) this.shockHeat.set(snap.shockHeat, 0);
    if (snap.compressWave) this.compressWave.set(snap.compressWave, 0);
    if (snap.shearFlux) this.shearFlux.set(snap.shearFlux, 0);
    if (recomputeForces) {
      this.trailHead = 0;
      this.trailCount = 0;
      this.tracerCount = 0;
      this.tracerWriteCursor = 0;
      this.tracerLife.fill(0);
      this.computeForces(0.015, false);
      const cons = this.computeConservedQuantities();
      this.E0 = cons.E;
      this.L0 = cons.Lmag;
    }
  }

  /**
   * Samples local physical fields around a world position for the Touch Crosshair Probe.
   */
  sampleProbe(
    worldX: number,
    worldY: number,
    screenX: number,
    screenY: number,
    searchRadius: number
  ): ProbeReading | null {
    const r2Max = searchRadius * searchRadius;
    let wSum = 0;
    let tempSum = 0;
    let rhoSum = 0;
    let pSum = 0;
    let spdSum = 0;
    let zSum = 0;
    let count = 0;
    let ironW = 0, silW = 0, volW = 0;
    let solW = 0, molW = 0, vapW = 0;

    for (let i = 0; i < this.N; i++) {
      const dx = this.x[i] - worldX;
      const dy = this.y[i] - worldY;
      const d2 = dx * dx + dy * dy;
      if (d2 > r2Max) continue;
      const w = 1.0 - Math.sqrt(d2) / searchRadius + 0.08;
      wSum += w;
      tempSum += this.temp[i] * w;
      rhoSum += this.rho[i] * w;
      pSum += this.pressure[i] * w;
      const dvx = this.vx[i] - this.telemetry.earthVx;
      const dvy = this.vy[i] - this.telemetry.earthVy;
      const dvz = this.vz[i] - this.telemetry.earthVz;
      spdSum += Math.hypot(dvx, dvy, dvz) * w;
      zSum += this.z[i] * w;
      count++;

      if (this.mat[i] === MAT_IRON) ironW += w;
      else if (this.mat[i] === MAT_VOLATILE) volW += w;
      else silW += w;

      if (this.phase[i] === PHASE_SOLID) solW += w;
      else if (this.phase[i] === PHASE_VAPOR) vapW += w;
      else molW += w;
    }

    if (count === 0 || wSum <= 0) return null;

    const avgZ = zSum / wSum;
    const avgSpd = spdSum / wSum;
    const distEarth = Math.hypot(
      worldX - this.telemetry.earthX,
      worldY - this.telemetry.earthY,
      avgZ - this.telemetry.earthZ
    );
    const vEscLocal = Math.sqrt((2 * G_CONST * Math.max(0.2, this.telemetry.earthMass)) / Math.max(0.3, distEarth));

    const dominantMat: ProbeReading['dominantMat'] =
      ironW >= silW && ironW >= volW
        ? 'Iron Core'
        : volW >= silW
          ? 'Volatile Shell'
          : 'Silicate Mantle';

    const dominantPhase: ProbeReading['dominantPhase'] =
      vapW >= molW && vapW >= solW
        ? 'Vapor'
        : molW >= solW
          ? 'Molten'
          : 'Solid';

    // Convert sim pressure to GPa (P0 = G*M_E^2/R_E^4 ≈ 1,440 GPa)
    const pressureGPa = (pSum / wSum) * 1440;

    return {
      worldX,
      worldY,
      worldZ: avgZ,
      screenX,
      screenY,
      count,
      tempK: tempSum / wSum,
      densityGcm3: (rhoSum / wSum) * RHO_UNIT_G_CM3,
      speedKmS: avgSpd * V0_KM_S,
      pressureGPa,
      dominantMat,
      dominantPhase,
      boundToEarth: avgSpd < vEscLocal
    };
  }
}
