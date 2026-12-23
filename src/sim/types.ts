// Physical constants & normalized astrophysical units:
// G = 1, L0 = 1 R_Earth (6,371 km), M0 = 1 M_Earth (5.972e24 kg)
// T0 = sqrt(R_E^3 / (G * M_E)) = 806.1 s = 0.2239 hr
// v0 = sqrt(G * M_E / R_E) = 7.909 km/s, v_esc(1 R_E) = sqrt(2) * v0 = 11.186 km/s
export const G_CONST = 1.0;
export const T0_HOURS = 0.22392;
export const V0_KM_S = 7.9095;
export const V_ESC_KM_S = 11.186;
export const RHO_UNIT_G_CM3 = 23.08; // 1 sim density unit = M_E / R_E^3 = 23.08 g/cm^3
export const LUNAR_MASS_IN_ME = 0.0123;
export const EARTH_MOON_ANG_MOM = 0.1163; // L_EM in normalized M_E * R_E * v0 units
export const ROCHE_LIMIT_RE = 2.9;
export const MAX_PARTICLES = 4200;
export const MAX_TRACERS = 2200;

export const MAT_IRON = 0;
export const MAT_SILICATE = 1;
export const MAT_VOLATILE = 2;

export const PHASE_SOLID = 0;
export const PHASE_MOLTEN = 1;
export const PHASE_VAPOR = 2;

export type PresetKey =
  | 'theia'
  | 'synestia'
  | 'grazing'
  | 'headon'
  | 'equalmass'
  | 'double';

export type SimMode = 'staged' | 'running' | 'paused' | 'replay';

export type VisualMode = 'thermal' | 'energy' | 'temperature' | 'density' | 'velocity' | 'phase';

export type CameraMode = 'closeup' | 'wide' | 'clump' | 'free';

export type InteractTool = 'orbit' | 'launch' | 'probe';

export interface ScenarioPreset {
  key: PresetKey;
  name: string;
  shortName: string;
  angle: number;
  vel: number;
  massRatio: number;
  coreFrac: number;
  earthSpin: number;
  impactorSpin: number;
  startSep: number;
  volatileShell: number; // fraction of mantle particles as volatile/icy outer layer
  defaultCam: CameraMode;
  description: string;
}

export const SCENARIO_PRESETS: Record<PresetKey, ScenarioPreset> = {
  theia: {
    key: 'theia',
    name: 'Canonical Theia Impact',
    shortName: 'Canonical Theia',
    angle: 45,
    vel: 1.04,
    massRatio: 0.15,
    coreFrac: 0.32,
    earthSpin: 0.18,
    impactorSpin: 0.10,
    startSep: 3.15,
    volatileShell: 0.0,
    defaultCam: 'closeup',
    description:
      'Oblique Mars-mass protoplanet shears silicate mantle into an iron-depleted protolunar disk outside the 2.9 R⊕ Roche limit while cores coalesce.'
  },
  synestia: {
    key: 'synestia',
    name: 'Fast-Spinning Synestia',
    shortName: 'Synestia Torus',
    angle: 48,
    vel: 1.20,
    massRatio: 0.36,
    coreFrac: 0.30,
    earthSpin: 0.68,
    impactorSpin: 0.42,
    startSep: 3.20,
    volatileShell: 0.0,
    defaultCam: 'closeup',
    description:
      'High-angular-momentum impact into a rapidly rotating proto-Earth, vaporizing outer mantle into a corotating incandescent silicate donut.'
  },
  grazing: {
    key: 'grazing',
    name: 'Hit-and-Run Core Stripping',
    shortName: 'Hit-and-Run',
    angle: 64,
    vel: 1.38,
    massRatio: 0.24,
    coreFrac: 0.34,
    earthSpin: 0.16,
    impactorSpin: 0.08,
    startSep: 3.45,
    volatileShell: 0.0,
    defaultCam: 'wide',
    description:
      'High impact parameter strips the impactor silicate mantle into a glowing tidal bridge while the dense iron core escapes on an eccentric track.'
  },
  headon: {
    key: 'headon',
    name: 'Head-On Cataclysm',
    shortName: 'Head-On Shock',
    angle: 5,
    vel: 1.54,
    massRatio: 0.28,
    coreFrac: 0.34,
    earthSpin: 0.05,
    impactorSpin: -0.05,
    startSep: 3.25,
    volatileShell: 0.0,
    defaultCam: 'closeup',
    description:
      'Near-direct supersonic impact driving global acoustic shockwaves, supercritical >10,000 K vaporization, and rapid violent core merger.'
  },
  equalmass: {
    key: 'equalmass',
    name: 'Half-Earth Equal Merger',
    shortName: 'Equal Merger',
    angle: 41,
    vel: 1.08,
    massRatio: 0.48,
    coreFrac: 0.32,
    earthSpin: 0.24,
    impactorSpin: 0.24,
    startSep: 3.35,
    volatileShell: 0.0,
    defaultCam: 'wide',
    description:
      'Canup (2012) twin-body collision producing symmetric twin spiral arms and well-mixed isotopic mantle composition matching Earth-Moon data.'
  },
  double: {
    key: 'double',
    name: 'Double Impactor & Icy Shell',
    shortName: 'Double Impact',
    angle: 39,
    vel: 1.12,
    massRatio: 0.20,
    coreFrac: 0.30,
    earthSpin: 0.22,
    impactorSpin: 0.12,
    startSep: 3.15,
    volatileShell: 0.18,
    defaultCam: 'closeup',
    description:
      'Primary silicate-iron impactor followed by a trailing volatile-rich secondary body that strikes the reforming magma ocean.'
  }
};

export interface SimParams {
  preset: PresetKey;
  seed: number;
  angle: number;        // degrees 0..85
  vel: number;          // v / v_esc 0.6..2.8
  massRatio: number;    // M_impactor / M_earth 0.05..0.55
  coreFrac: number;     // iron core mass fraction 0.15..0.55
  earthSpin: number;    // initial angular velocity rad / T0
  targetN: number;      // 600..3600
  eosStiffness: number; // multiplier 0.6..1.8
  viscosity: number;    // Monaghan alpha 0.4..2.0
  timeScale: number;    // 0.1..4.0
}

export interface StagedBodySpec {
  label: string;
  x: number;
  y: number;
  z: number;
  vx: number;
  vy: number;
  vz: number;
  mass: number;
  radius: number;
  color: string;
}

export interface ClumpInfo {
  id: number;
  label: string;
  kind: 'moon' | 'clump' | 'escaping';
  x: number;
  y: number;
  z: number;
  vx: number;
  vy: number;
  vz: number;
  radius: number;
  mass: number;
  massML: number;
  coreFrac: number;
  dist: number;
  a: number;
  e: number;
  incDeg: number;
  periodHr: number;
  periapsis: number;
  bound: boolean;
  recollide: boolean;
  argPeriapsis: number;
}

export interface TelemetryData {
  simTimeHr: number;
  earthX: number;
  earthY: number;
  earthZ: number;
  earthVx: number;
  earthVy: number;
  earthVz: number;
  earthR: number;
  earthMass: number;
  earthCoreMass: number;
  earthMantleMass: number;
  diskMassML: number;
  diskIronPct: number;
  escapingPct: number;
  peakTempK: number;
  peakPressureGPa: number;
  meanDensityGcm3: number;
  shockRate: number;
  solidPct: number;
  moltenPct: number;
  vaporPct: number;
  angMomLEM: number;
  eDriftPct: number;
  lDriftPct: number;
  escRadiusAvg: number;
  subSteps: number;
  clumps: ClumpInfo[];
}

export interface TelemetryPoint {
  tHr: number;
  peakTempK: number;
  diskMassML: number;
  shockRate: number;
  vaporPct: number;
  escapingPct: number;
  lDriftPct: number;
}

export interface ShockEvent {
  x: number;
  y: number;
  z: number;
  r: number;
  maxR: number;
  alpha: number;
  color: string;
}

export interface ReplaySnapshot {
  t: number;
  n: number;
  E0: number;
  L0: number;
  peakTempEver: number;
  x: Float32Array;
  y: Float32Array;
  z: Float32Array;
  vx: Float32Array;
  vy: Float32Array;
  vz: Float32Array;
  u: Float32Array;
  temp: Float32Array;
  rho: Float32Array;
  pressure: Float32Array;
  m: Float32Array;
  h: Float32Array;
  mat: Uint8Array;
  tag: Uint8Array;
  shockHeat?: Float32Array;
  compressWave?: Float32Array;
  shearFlux?: Float32Array;
  telemetry: TelemetryData;
}

export type BookmarkKind = 'staged' | 'impact' | 'reimpact' | 'moon' | 'custom' | 'manual';

export interface ReplayBookmark {
  id: string;
  idx: number;
  timeHr: number;
  label: string;
  kind: BookmarkKind;
}

export interface SavedExperiment {
  id: string;
  name: string;
  createdAt: string;
  params: SimParams;
  finalTimeHr: number;
  earthMass: number;
  diskMassML: number;
  diskIronPct: number;
  escapingPct: number;
  peakTempK: number;
  vaporPct: number;
  angMomLEM: number;
  lDriftPct: number;
  clumpCount: number;
  moonSeedCount: number;
  history: TelemetryPoint[];
}

export interface ProbeReading {
  worldX: number;
  worldY: number;
  worldZ: number;
  screenX: number;
  screenY: number;
  count: number;
  tempK: number;
  densityGcm3: number;
  speedKmS: number;
  pressureGPa: number;
  dominantMat: 'Iron Core' | 'Silicate Mantle' | 'Volatile Shell';
  dominantPhase: 'Solid' | 'Molten' | 'Vapor';
  boundToEarth: boolean;
}
