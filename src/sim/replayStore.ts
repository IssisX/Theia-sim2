import {
  BookmarkKind,
  ReplayBookmark,
  ReplaySnapshot,
  SavedExperiment,
  SimParams,
  T0_HOURS,
  TelemetryData,
  TelemetryPoint
} from './types';

export const MAX_REPLAY_SNAPSHOTS = 360;
export const MAX_SAVED_EXPERIMENTS = 8;
const STORAGE_KEY = 'theia_impact_lab_experiments_v3';

export class ExperimentRecorder {
  snapshots: ReplaySnapshot[] = [];
  bookmarks: ReplayBookmark[] = [];
  history: TelemetryPoint[] = [];
  snapInterval = 0.18;
  snapAccum = 0;
  currentIdx = 0;
  loopStartIdx: number | null = null;
  loopEndIdx: number | null = null;
  loopEnabled = false;

  clear(): void {
    this.snapshots = [];
    this.bookmarks = [];
    this.history = [];
    this.snapInterval = 0.18;
    this.snapAccum = 0;
    this.currentIdx = 0;
    this.loopStartIdx = null;
    this.loopEndIdx = null;
    this.loopEnabled = false;
  }

  pushSnapshot(snap: ReplaySnapshot): number {
    if (this.snapshots.length >= MAX_REPLAY_SNAPSHOTS) {
      // Adaptive temporal decimation: keep every even frame + last frame and double interval
      const keptSnaps: ReplaySnapshot[] = [];
      const keptHist: TelemetryPoint[] = [];
      const indexMap = new Map<number, number>();

      for (let i = 0; i < this.snapshots.length; i++) {
        if (i % 2 === 0 || i === this.snapshots.length - 1) {
          indexMap.set(i, keptSnaps.length);
          keptSnaps.push(this.snapshots[i]);
          if (this.history[i]) keptHist.push(this.history[i]);
        }
      }
      this.snapshots = keptSnaps;
      this.history = keptHist;

      this.bookmarks = this.bookmarks.map((bm) => ({
        ...bm,
        idx: indexMap.has(bm.idx)
          ? indexMap.get(bm.idx)!
          : Math.min(this.snapshots.length - 1, Math.floor(bm.idx / 2))
      }));

      if (this.loopStartIdx !== null) {
        this.loopStartIdx = Math.min(this.snapshots.length - 1, Math.floor(this.loopStartIdx / 2));
      }
      if (this.loopEndIdx !== null) {
        this.loopEndIdx = Math.min(this.snapshots.length - 1, Math.floor(this.loopEndIdx / 2));
      }
      this.snapInterval *= 2;
    }

    this.snapshots.push(snap);
    this.history.push({
      tHr: snap.t * T0_HOURS,
      peakTempK: snap.telemetry.peakTempK,
      diskMassML: snap.telemetry.diskMassML,
      shockRate: snap.telemetry.shockRate,
      vaporPct: snap.telemetry.vaporPct,
      escapingPct: snap.telemetry.escapingPct,
      lDriftPct: snap.telemetry.lDriftPct
    });
    this.currentIdx = this.snapshots.length - 1;
    return this.currentIdx;
  }

  addBookmark(label: string, kind: BookmarkKind, atIdx?: number): ReplayBookmark | null {
    if (this.snapshots.length === 0) return null;
    const idx = Math.max(0, Math.min(this.snapshots.length - 1, atIdx ?? this.currentIdx));
    const timeHr = this.snapshots[idx].t * T0_HOURS;

    // Avoid duplicate auto-bookmarks within 2 frames
    if (
      kind !== 'manual' &&
      this.bookmarks.some((b) => b.kind === kind && Math.abs(b.idx - idx) <= 2)
    ) {
      return null;
    }

    const bm: ReplayBookmark = {
      id: `${kind}-${idx}-${Date.now()}-${Math.random().toString(36).slice(2, 6)}`,
      idx,
      timeHr,
      label,
      kind
    };
    this.bookmarks.push(bm);
    this.bookmarks.sort((a, b) => a.idx - b.idx);
    return bm;
  }

  /**
   * Truncates future timeline frames and bookmarks when branching live physics from a scrubbed frame.
   */
  truncateAfter(idx: number): void {
    const safeIdx = Math.max(0, Math.min(this.snapshots.length - 1, idx));
    this.snapshots = this.snapshots.slice(0, safeIdx + 1);
    this.history = this.history.slice(0, safeIdx + 1);
    this.bookmarks = this.bookmarks.filter((b) => b.idx <= safeIdx);
    this.currentIdx = safeIdx;
    if (this.loopEndIdx !== null && this.loopEndIdx > safeIdx) {
      this.loopEndIdx = safeIdx;
    }
    if (this.loopStartIdx !== null && this.loopStartIdx >= safeIdx) {
      this.loopStartIdx = null;
      this.loopEnabled = false;
    }
  }

  /**
   * Returns next frame index during replay playback, respecting optional A-B loop range.
   */
  getNextReplayIndex(curIdx: number, stepFrames: number): number {
    const total = this.snapshots.length;
    if (total <= 1) return 0;

    if (
      this.loopEnabled &&
      this.loopStartIdx !== null &&
      this.loopEndIdx !== null &&
      this.loopEndIdx > this.loopStartIdx
    ) {
      const start = Math.max(0, Math.min(total - 1, this.loopStartIdx));
      const end = Math.max(start + 1, Math.min(total - 1, this.loopEndIdx));
      const span = end - start + 1;
      const offset = ((curIdx - start + stepFrames) % span + span) % span;
      return start + offset;
    }

    return (curIdx + stepFrames) % total;
  }

  /**
   * Downsamples full history to at most maxPts points for compact localStorage persistence.
   */
  getCompactHistory(maxPts = 64): TelemetryPoint[] {
    if (this.history.length <= maxPts) return this.history.map((p) => ({ ...p }));
    const out: TelemetryPoint[] = [];
    const step = (this.history.length - 1) / (maxPts - 1);
    for (let i = 0; i < maxPts; i++) {
      out.push({ ...this.history[Math.round(i * step)] });
    }
    return out;
  }
}

export function createSavedExperiment(
  name: string,
  params: SimParams,
  telemetry: TelemetryData,
  history: TelemetryPoint[]
): SavedExperiment {
  return {
    id: `exp-${Date.now()}-${Math.random().toString(36).slice(2, 6)}`,
    name,
    createdAt: new Date().toISOString(),
    params: { ...params },
    finalTimeHr: +telemetry.simTimeHr.toFixed(2),
    earthMass: +telemetry.earthMass.toFixed(3),
    diskMassML: +telemetry.diskMassML.toFixed(2),
    diskIronPct: +telemetry.diskIronPct.toFixed(1),
    escapingPct: +telemetry.escapingPct.toFixed(1),
    peakTempK: Math.round(telemetry.peakTempK),
    vaporPct: +telemetry.vaporPct.toFixed(1),
    angMomLEM: +telemetry.angMomLEM.toFixed(2),
    lDriftPct: +telemetry.lDriftPct.toFixed(3),
    clumpCount: telemetry.clumps.length,
    moonSeedCount: telemetry.clumps.filter((c) => c.kind === 'moon').length,
    history
  };
}

export function loadSavedExperiments(): SavedExperiment[] {
  try {
    const raw = localStorage.getItem(STORAGE_KEY);
    if (!raw) return [];
    const parsed = JSON.parse(raw);
    if (!Array.isArray(parsed)) return [];
    return parsed.slice(0, MAX_SAVED_EXPERIMENTS);
  } catch {
    return [];
  }
}

export function persistSavedExperiments(list: SavedExperiment[]): void {
  try {
    localStorage.setItem(STORAGE_KEY, JSON.stringify(list.slice(0, MAX_SAVED_EXPERIMENTS)));
  } catch {
    // Ignore storage quota errors cleanly
  }
}

export function parseImportedExperimentJSON(jsonText: string): SavedExperiment | null {
  try {
    const obj = JSON.parse(jsonText);
    if (!obj || typeof obj !== 'object' || !obj.params || typeof obj.params.angle !== 'number') {
      return null;
    }
    const p = obj.params;
    const validParams: SimParams = {
      preset: p.preset || 'theia',
      seed: Number.isFinite(p.seed) ? Math.max(1, Math.floor(p.seed)) : 1337,
      angle: Math.max(0, Math.min(85, Number(p.angle) || 45)),
      vel: Math.max(0.6, Math.min(2.8, Number(p.vel) || 1.04)),
      massRatio: Math.max(0.05, Math.min(0.55, Number(p.massRatio) || 0.15)),
      coreFrac: Math.max(0.15, Math.min(0.55, Number(p.coreFrac) || 0.32)),
      earthSpin: Math.max(0, Math.min(0.9, Number(p.earthSpin) || 0.18)),
      targetN: Math.max(600, Math.min(3600, Math.round(Number(p.targetN) || 1600))),
      eosStiffness: Math.max(0.6, Math.min(1.8, Number(p.eosStiffness) || 1.0)),
      viscosity: Math.max(0.4, Math.min(2.0, Number(p.viscosity) || 1.1)),
      timeScale: Math.max(0.1, Math.min(4.0, Number(p.timeScale) || 1.0))
    };
    return {
      id: `imp-${Date.now()}`,
      name: typeof obj.name === 'string' && obj.name.trim() ? obj.name.trim().slice(0, 48) : 'Imported Run',
      createdAt: typeof obj.createdAt === 'string' ? obj.createdAt : new Date().toISOString(),
      params: validParams,
      finalTimeHr: Number(obj.finalTimeHr) || 0,
      earthMass: Number(obj.earthMass) || 1.0,
      diskMassML: Number(obj.diskMassML) || 0,
      diskIronPct: Number(obj.diskIronPct) || 0,
      escapingPct: Number(obj.escapingPct) || 0,
      peakTempK: Number(obj.peakTempK) || 0,
      vaporPct: Number(obj.vaporPct) || 0,
      angMomLEM: Number(obj.angMomLEM) || 0,
      lDriftPct: Number(obj.lDriftPct) || 0,
      clumpCount: Number(obj.clumpCount) || 0,
      moonSeedCount: Number(obj.moonSeedCount) || 0,
      history: Array.isArray(obj.history) ? obj.history.slice(0, 64) : []
    };
  } catch {
    return null;
  }
}
