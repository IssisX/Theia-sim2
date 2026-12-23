import React, { useCallback, useEffect, useRef, useState } from 'react';
import {
  Activity,
  Box,
  ChevronDown,
  Crosshair,
  Eye,
  FlaskConical,
  Layers,
  Orbit,
  SlidersHorizontal,
  Sparkles,
  Target,
  X
} from 'lucide-react';
import { ControlPanel, PanelTab } from './components/ControlPanel';
import { ReplayDock } from './components/ReplayDock';
import { TopBar } from './components/TopBar';
import { StageStateRef, ViewportStage } from './components/ViewportStage';
import { SimCamera } from './renderer/camera';
import { PlanetaryPhysicsEngine } from './sim/physicsEngine';
import {
  createSavedExperiment,
  ExperimentRecorder,
  loadSavedExperiments,
  MAX_REPLAY_SNAPSHOTS,
  MAX_SAVED_EXPERIMENTS,
  parseImportedExperimentJSON,
  persistSavedExperiments
} from './sim/replayStore';
import {
  CameraMode,
  InteractTool,
  PresetKey,
  ReplayBookmark,
  SavedExperiment,
  SCENARIO_PRESETS,
  SimMode,
  SimParams,
  T0_HOURS,
  TelemetryData,
  TelemetryPoint,
  VisualMode
} from './sim/types';

const VISUAL_CYCLE: VisualMode[] = ['thermal', 'energy', 'temperature', 'density', 'velocity', 'phase'];
const VISUAL_SHORT: Record<VisualMode, string> = {
  thermal: 'Thermal',
  energy: 'Energy',
  temperature: 'Kelvin',
  density: 'Density',
  velocity: 'Speed',
  phase: 'Phase'
};

export default function App() {
  const engineRef = useRef<PlanetaryPhysicsEngine>(
    new PlanetaryPhysicsEngine({ preset: 'theia', seed: 1337, targetN: 1600 })
  );
  const cameraRef = useRef<SimCamera>(new SimCamera());
  const recorderRef = useRef<ExperimentRecorder>(new ExperimentRecorder());

  const [mode, setMode] = useState<SimMode>('staged');
  const [params, setParams] = useState<SimParams>(() => ({ ...engineRef.current.params }));
  const [visualMode, setVisualMode] = useState<VisualMode>('thermal');
  const [cameraMode, setCameraMode] = useState<CameraMode>('closeup');
  const [is3D, setIs3D] = useState(true);
  const [cutaway, setCutaway] = useState(false);
  const [bloomIntensity, setBloomIntensity] = useState(0.30);
  const [angle3D, setAngle3D] = useState<'top' | 'edge' | 'tilt'>('tilt');
  const [tool, setTool] = useState<InteractTool>('orbit');
  const [launchMass, setLaunchMass] = useState(0.12);
  const [overlays, setOverlays] = useState({
    axes: false,
    roche: true,
    escContour: true,
    trails: true,
    clumps: true,
    shock: true,
    glow: true
  });

  // Start collapsed so 100% full-bleed 3D cosmos owns the viewport; 1-tap right-thumb rail opens any tab
  const [panelOpen, setPanelOpen] = useState<boolean>(false);
  const [activeTab, setActiveTab] = useState<PanelTab>('physics');

  const [telemetry, setTelemetry] = useState<TelemetryData>(() => ({
    ...engineRef.current.telemetry
  }));
  const [particleCount, setParticleCount] = useState<number>(() => engineRef.current.N);
  const [fps, setFps] = useState<number>(60);
  const [backendName, setBackendName] = useState<string>('WebGL2 HDR');

  const [replayPlaying, setReplayPlaying] = useState(false);
  const [replaySpeed, setReplaySpeed] = useState(1.0);
  const [replayTotal, setReplayTotal] = useState(1);
  const [replayIdx, setReplayIdx] = useState(0);
  const [replayEndHr, setReplayEndHr] = useState(0);
  const [bookmarks, setBookmarks] = useState<ReplayBookmark[]>([]);
  const [history, setHistory] = useState<TelemetryPoint[]>([]);
  const [loopStartIdx, setLoopStartIdx] = useState<number | null>(null);
  const [loopEndIdx, setLoopEndIdx] = useState<number | null>(null);
  const [loopEnabled, setLoopEnabled] = useState(false);

  const [savedRuns, setSavedRuns] = useState<SavedExperiment[]>(() => loadSavedExperiments());
  const [toast, setToast] = useState<string | null>(null);
  const toastTimerRef = useRef<number>(0);

  const stageRef = useRef<StageStateRef>({
    mode: 'staged',
    visualMode: 'thermal',
    tool: 'orbit',
    launchMass: 0.12,
    cutaway: false,
    bloomIntensity: 0.30,
    overlays,
    replayPlaying: false,
    replaySpeed: 1.0,
    panelOpen: false
  });
  stageRef.current = {
    mode,
    visualMode,
    tool,
    launchMass,
    cutaway,
    bloomIntensity,
    overlays,
    replayPlaying,
    replaySpeed,
    panelOpen
  };

  const replayAccumRef = useRef(0);
  const hudAccumRef = useRef(0);

  const showToast = useCallback((msg: string) => {
    setToast(msg);
    window.clearTimeout(toastTimerRef.current);
    toastTimerRef.current = window.setTimeout(() => setToast(null), 2100);
  }, []);

  const syncRecorderToUI = useCallback(() => {
    const rec = recorderRef.current;
    const total = rec.snapshots.length;
    setReplayTotal(total);
    setReplayIdx(rec.currentIdx);
    setReplayEndHr(total > 0 ? rec.snapshots[total - 1].t * T0_HOURS : 0);
    setBookmarks([...rec.bookmarks]);
    setHistory([...rec.history]);
    setLoopStartIdx(rec.loopStartIdx);
    setLoopEndIdx(rec.loopEndIdx);
    setLoopEnabled(rec.loopEnabled);
  }, []);

  const syncEngineToUI = useCallback(() => {
    const eng = engineRef.current;
    setTelemetry({ ...eng.telemetry, clumps: eng.telemetry.clumps.map((c) => ({ ...c })) });
    setParticleCount(eng.N);
  }, []);

  const applyCameraPreset = useCallback((m: CameraMode, snap = false) => {
    const tel = engineRef.current.telemetry;
    const c1 = tel.clumps[0];
    cameraRef.current.applyPreset(
      m,
      tel.earthX,
      tel.earthY,
      tel.earthZ,
      stageRef.current.mode === 'staged',
      snap,
      c1?.x,
      c1?.y,
      c1?.z
    );
    setCameraMode(m);
  }, []);

  const stageScenario = useCallback(
    (nextParams: SimParams, resetCam: boolean, camOverride?: CameraMode) => {
      const eng = engineRef.current;
      eng.params = { ...nextParams };
      eng.initScenario();

      const rec = recorderRef.current;
      rec.clear();
      rec.pushSnapshot(eng.captureSnapshot());
      rec.addBookmark('T0', 'staged', 0);

      setParams({ ...nextParams });
      setMode('staged');
      setReplayPlaying(false);
      stageRef.current.mode = 'staged';
      stageRef.current.replayPlaying = false;

      if (resetCam) {
        const targetCam = camOverride ?? cameraRef.current.mode;
        const tel = eng.telemetry;
        cameraRef.current.applyPreset(targetCam, tel.earthX, tel.earthY, tel.earthZ, true, true);
        setCameraMode(targetCam);
      }

      syncEngineToUI();
      syncRecorderToUI();
    },
    [syncEngineToUI, syncRecorderToUI]
  );

  // Initial boot: capture T0 snapshot & support ?autostart=1 and ?cutaway=1
  useEffect(() => {
    const eng = engineRef.current;
    const rec = recorderRef.current;
    if (rec.snapshots.length === 0) {
      rec.pushSnapshot(eng.captureSnapshot());
      rec.addBookmark('T0', 'staged', 0);
      syncRecorderToUI();
    }
    const tel = eng.telemetry;
    cameraRef.current.is3D = true;
    cameraRef.current.applyPreset('closeup', tel.earthX, tel.earthY, tel.earthZ, true, true);

    if (typeof window !== 'undefined') {
      const sp = new URLSearchParams(window.location.search);
      const qPreset = sp.get('preset') as PresetKey | null;
      const qVel = parseFloat(sp.get('vel') || '');
      if ((qPreset && SCENARIO_PRESETS[qPreset]) || (!Number.isNaN(qVel) && qVel >= 0.6 && qVel <= 2.6)) {
        const base = qPreset && SCENARIO_PRESETS[qPreset] ? SCENARIO_PRESETS[qPreset] : SCENARIO_PRESETS[eng.params.preset];
        const nextP: SimParams = {
          ...eng.params,
          preset: base.key,
          angle: base.angle,
          vel: !Number.isNaN(qVel) && qVel >= 0.6 && qVel <= 2.6 ? qVel : base.vel,
          massRatio: base.massRatio,
          coreFrac: base.coreFrac,
          earthSpin: base.earthSpin
        };
        eng.params = nextP;
        eng.initScenario();
        rec.clear();
        rec.pushSnapshot(eng.captureSnapshot());
        rec.addBookmark('T0', 'staged', 0);
        setParams(nextP);
      }

      const qMode = sp.get('mode') as VisualMode | null;
      if (qMode && VISUAL_CYCLE.includes(qMode)) {
        setVisualMode(qMode);
        stageRef.current.visualMode = qMode;
      }
      if (sp.get('cutaway') === '1') {
        setCutaway(true);
        stageRef.current.cutaway = true;
      }
      const advRaw = parseInt(sp.get('advance') || '0', 10);
      if (advRaw > 0 && advRaw <= 160) {
        for (let f = 0; f < advRaw; f++) {
          const ev = eng.advanceFrame(0.036);
          if (ev.shockTriggered || f % 4 === 0 || f === advRaw - 1) {
            eng.updateTelemetry();
            const idx = rec.pushSnapshot(eng.captureSnapshot());
            if (ev.shockTriggered) {
              rec.addBookmark(ev.isReimpact ? 'Re-Impact' : 'Impact', ev.isReimpact ? 'reimpact' : 'impact', idx);
            }
          }
        }
        setMode('paused');
        stageRef.current.mode = 'paused';
        syncEngineToUI();
        syncRecorderToUI();
      } else if (sp.get('autostart') === '1') {
        setMode('running');
        stageRef.current.mode = 'running';
      }
    }
  }, [syncEngineToUI, syncRecorderToUI]);

  const handleBranchLive = useCallback(() => {
    const rec = recorderRef.current;
    const eng = engineRef.current;
    if (rec.snapshots.length === 0) return;

    const idx = Math.max(0, Math.min(rec.snapshots.length - 1, rec.currentIdx));
    eng.restoreSnapshot(rec.snapshots[idx], true);
    rec.truncateAfter(idx);

    setReplayPlaying(false);
    setMode('running');
    stageRef.current.replayPlaying = false;
    stageRef.current.mode = 'running';

    syncEngineToUI();
    syncRecorderToUI();
    showToast(`Branched live physics from T+${(eng.simTime * T0_HOURS).toFixed(2)}h`);
  }, [showToast, syncEngineToUI, syncRecorderToUI]);

  const handleTogglePlay = useCallback(() => {
    const m = stageRef.current.mode;
    if (m === 'running') {
      setMode('paused');
      setReplayPlaying(false);
      stageRef.current.mode = 'paused';
      stageRef.current.replayPlaying = false;
    } else if (m === 'replay') {
      handleBranchLive();
    } else {
      setMode('running');
      setReplayPlaying(false);
      stageRef.current.mode = 'running';
      stageRef.current.replayPlaying = false;
    }
  }, [handleBranchLive]);

  const handleSeek = useCallback(
    (idx: number) => {
      const rec = recorderRef.current;
      if (rec.snapshots.length === 0) return;
      const safe = Math.max(0, Math.min(rec.snapshots.length - 1, idx));
      rec.currentIdx = safe;
      engineRef.current.restoreSnapshot(rec.snapshots[safe], false);
      setMode('replay');
      setReplayPlaying(false);
      stageRef.current.mode = 'replay';
      stageRef.current.replayPlaying = false;
      syncEngineToUI();
      syncRecorderToUI();
    },
    [syncEngineToUI, syncRecorderToUI]
  );

  const handleStep = useCallback(() => {
    const rec = recorderRef.current;
    if (stageRef.current.mode === 'replay') {
      if (rec.currentIdx < rec.snapshots.length - 1) {
        handleSeek(rec.currentIdx + 1);
      }
      return;
    }
    const eng = engineRef.current;
    setMode('paused');
    stageRef.current.mode = 'paused';
    eng.advanceFrame(0.036);
    eng.updateTelemetry();
    rec.pushSnapshot(eng.captureSnapshot());
    syncEngineToUI();
    syncRecorderToUI();
  }, [handleSeek, syncEngineToUI, syncRecorderToUI]);

  const handleSelectPreset = useCallback(
    (key: PresetKey) => {
      const p = SCENARIO_PRESETS[key];
      if (!p) return;
      const next: SimParams = {
        ...engineRef.current.params,
        preset: key,
        angle: p.angle,
        vel: p.vel,
        massRatio: p.massRatio,
        coreFrac: p.coreFrac,
        earthSpin: p.earthSpin
      };
      stageScenario(next, true, p.defaultCam);
      showToast(`Staged: ${p.name}`);
    },
    [stageScenario, showToast]
  );

  const handleUpdateParam = useCallback(
    <K extends keyof SimParams>(key: K, val: SimParams[K], rebuild = false) => {
      const next = { ...engineRef.current.params, [key]: val };
      engineRef.current.params = next;
      setParams(next);

      const isGeometryParam =
        key === 'angle' ||
        key === 'vel' ||
        key === 'massRatio' ||
        key === 'coreFrac' ||
        key === 'earthSpin' ||
        key === 'seed' ||
        key === 'targetN';

      if (isGeometryParam && (rebuild || stageRef.current.mode === 'staged')) {
        stageScenario(next, false);
      }
    },
    [stageScenario]
  );

  const handleDragStagedAngle = useCallback(
    (angleDeg: number) => {
      if (engineRef.current.params.angle === angleDeg) return;
      handleUpdateParam('angle', angleDeg, true);
    },
    [handleUpdateParam]
  );

  const handleToggle3D = useCallback(() => {
    setIs3D((prev) => {
      const next = !prev;
      cameraRef.current.is3D = next;
      if (next) {
        cameraRef.current.targetDist = cameraRef.current.mode === 'wide' ? 68 : 8.4;
        showToast('3D Orbital View — drag to orbit, 2-finger pinch & pan');
      } else {
        showToast('2D Planar View');
      }
      return next;
    });
  }, [showToast]);

  const handleToggleCutaway = useCallback(() => {
    setCutaway((prev) => {
      const next = !prev;
      showToast(next ? '3D Core Cutaway active — molten Iron cores exposed' : 'Core Cutaway off');
      return next;
    });
  }, [showToast]);

  const handleCycleVisual = useCallback(() => {
    setVisualMode((prev) => {
      const idx = (VISUAL_CYCLE.indexOf(prev) + 1) % VISUAL_CYCLE.length;
      const next = VISUAL_CYCLE[idx];
      showToast(`Channel: ${VISUAL_SHORT[next]}`);
      return next;
    });
  }, [showToast]);

  const handleSelect3DAngle = useCallback((a: 'top' | 'edge' | 'tilt') => {
    setAngle3D(a);
    cameraRef.current.set3DAngle(a);
  }, []);

  const handleCustomLaunch = useCallback(
    (wx: number, wy: number, wz: number, wvx: number, wvy: number, wvz: number) => {
      const eng = engineRef.current;
      const ok = eng.spawnCustomImpactor(wx, wy, wz, wvx, wvy, wvz, stageRef.current.launchMass);
      if (!ok) {
        showToast('Particle capacity reached — reset to launch more');
        return;
      }
      const rec = recorderRef.current;
      const idx = rec.pushSnapshot(eng.captureSnapshot());
      rec.addBookmark('Custom', 'custom', idx);
      if (stageRef.current.mode === 'staged') {
        setMode('running');
        stageRef.current.mode = 'running';
      }
      syncEngineToUI();
      syncRecorderToUI();
      showToast(`Launched ${stageRef.current.launchMass.toFixed(2)} M⊕ custom impactor`);
    },
    [showToast, syncEngineToUI, syncRecorderToUI]
  );

  const handleFrameTick = useCallback(
    (dtSec: number, smoothFps: number) => {
      const st = stageRef.current;
      const eng = engineRef.current;
      const rec = recorderRef.current;

      if (st.mode === 'running') {
        const events = eng.advanceFrame(0.036);
        const simDt = Math.min(0.11, 0.036 * eng.params.timeScale);

        if (events.shockTriggered) {
          eng.updateTelemetry();
          const idx = rec.pushSnapshot(eng.captureSnapshot());
          rec.addBookmark(
            events.isReimpact ? 'Re-Impact' : 'Impact',
            events.isReimpact ? 'reimpact' : 'impact',
            idx
          );
          syncRecorderToUI();
        } else if (events.newMoonSeed) {
          eng.updateTelemetry();
          const idx = rec.pushSnapshot(eng.captureSnapshot());
          rec.addBookmark('Moon-Seed', 'moon', idx);
          syncRecorderToUI();
        } else {
          rec.snapAccum += simDt;
          if (rec.snapAccum >= rec.snapInterval) {
            rec.snapAccum = 0;
            eng.updateTelemetry();
            rec.pushSnapshot(eng.captureSnapshot());
            syncRecorderToUI();
          }
        }
      } else if (st.mode === 'replay' && st.replayPlaying && rec.snapshots.length > 1) {
        replayAccumRef.current += dtSec * 14 * st.replaySpeed;
        const adv = Math.floor(replayAccumRef.current);
        if (adv >= 1) {
          replayAccumRef.current -= adv;
          const nextIdx = rec.getNextReplayIndex(rec.currentIdx, adv);
          rec.currentIdx = nextIdx;
          eng.restoreSnapshot(rec.snapshots[nextIdx], false);
          syncEngineToUI();
          setReplayIdx(nextIdx);
        }
      }

      hudAccumRef.current += dtSec;
      if (hudAccumRef.current >= 0.13) {
        hudAccumRef.current = 0;
        if (st.mode === 'running') {
          eng.updateTelemetry();
        }
        syncEngineToUI();
        setFps(smoothFps);
      }
    },
    [syncEngineToUI, syncRecorderToUI]
  );

  // Keyboard shortcuts
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      const tag = (e.target as HTMLElement)?.tagName?.toLowerCase();
      if (tag === 'input' || tag === 'select' || tag === 'textarea') return;

      if (e.code === 'Space') {
        e.preventDefault();
        handleTogglePlay();
      } else if (e.key === 's' || e.key === 'S') {
        handleStep();
      } else if (e.key === 'r' || e.key === 'R') {
        stageScenario(engineRef.current.params, true);
      } else if (e.key === 'v' || e.key === 'V') {
        handleToggle3D();
      } else if (e.key === 'c' || e.key === 'C') {
        handleToggleCutaway();
      } else if (e.key === 'l' || e.key === 'L') {
        setTool((t) => (t === 'launch' ? 'orbit' : 'launch'));
      } else if (e.key === 'p' || e.key === 'P') {
        setTool((t) => (t === 'probe' ? 'orbit' : 'probe'));
      } else if (e.key === 'ArrowLeft') {
        handleSeek(recorderRef.current.currentIdx - 1);
      } else if (e.key === 'ArrowRight') {
        handleSeek(recorderRef.current.currentIdx + 1);
      } else if (e.key >= '1' && e.key <= '6') {
        const keys = Object.keys(SCENARIO_PRESETS) as PresetKey[];
        const target = keys[parseInt(e.key, 10) - 1];
        if (target) handleSelectPreset(target);
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [
    handleTogglePlay,
    handleStep,
    stageScenario,
    handleToggle3D,
    handleToggleCutaway,
    handleSeek,
    handleSelectPreset
  ]);

  const handleSaveRun = useCallback(() => {
    const eng = engineRef.current;
    const p = SCENARIO_PRESETS[eng.params.preset];
    const runName = `${p.shortName} ${eng.params.angle}° · ${eng.params.vel.toFixed(2)}v`;
    const exp = createSavedExperiment(
      runName,
      eng.params,
      eng.telemetry,
      recorderRef.current.getCompactHistory(64)
    );
    setSavedRuns((prev) => {
      const next = [...prev, exp].slice(-MAX_SAVED_EXPERIMENTS);
      persistSavedExperiments(next);
      return next;
    });
    showToast(`Saved "${runName}"`);
  }, [showToast]);

  const handleLoadRun = useCallback(
    (run: SavedExperiment) => {
      stageScenario(run.params, true, SCENARIO_PRESETS[run.params.preset]?.defaultCam ?? 'closeup');
      showToast(`Loaded "${run.name}" (Staged)`);
    },
    [stageScenario, showToast]
  );

  const handleDeleteRun = useCallback((id: string) => {
    setSavedRuns((prev) => {
      const next = prev.filter((r) => r.id !== id);
      persistSavedExperiments(next);
      return next;
    });
  }, []);

  const handleExportRun = useCallback(
    (run: SavedExperiment) => {
      const blob = new Blob([JSON.stringify(run, null, 2)], { type: 'application/json' });
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a');
      a.href = url;
      a.download = `theia-run-${run.params.seed}.json`;
      a.click();
      URL.revokeObjectURL(url);
      showToast(`Exported seed #${run.params.seed} JSON`);
    },
    [showToast]
  );

  const handleImportJSON = useCallback(
    (json: string): string | null => {
      const parsed = parseImportedExperimentJSON(json);
      if (!parsed) {
        return 'Invalid experiment JSON. Expected an exported Theia run object with params.';
      }
      setSavedRuns((prev) => {
        const next = [...prev, parsed].slice(-MAX_SAVED_EXPERIMENTS);
        persistSavedExperiments(next);
        return next;
      });
      stageScenario(parsed.params, true);
      showToast(`Imported & staged "${parsed.name}"`);
      return null;
    },
    [stageScenario, showToast]
  );

  const openInspectorTab = (tab: PanelTab) => {
    if (panelOpen && activeTab === tab) {
      setPanelOpen(false);
    } else {
      setActiveTab(tab);
      setPanelOpen(true);
    }
  };

  const controlPanelProps = {
    activeTab,
    onSelectTab: setActiveTab,
    params,
    onUpdateParam: handleUpdateParam,
    onSelectPreset: handleSelectPreset,
    onRandomizeSeed: () => {
      const s = Math.floor(1000 + Math.random() * 900000);
      handleUpdateParam('seed', s, true);
      showToast(`Seed randomized to #${s}`);
    },
    onRestage: () => stageScenario(engineRef.current.params, true),
    launchMass,
    onChangeLaunchMass: setLaunchMass,
    tool,
    onSetTool: setTool,
    visualMode,
    onSetVisualMode: setVisualMode,
    cameraMode,
    onSetCameraMode: (m: CameraMode) => applyCameraPreset(m, false),
    cutaway,
    onToggleCutaway: handleToggleCutaway,
    bloomIntensity,
    onChangeBloomIntensity: setBloomIntensity,
    overlays,
    onToggleOverlay: (k: keyof typeof overlays) => setOverlays((o) => ({ ...o, [k]: !o[k] })),
    telemetry,
    particleCount,
    fps,
    backendName,
    recordedFrames: replayTotal,
    maxFrames: MAX_REPLAY_SNAPSHOTS,
    savedRuns,
    onSaveRun: handleSaveRun,
    onLoadRun: handleLoadRun,
    onDeleteRun: handleDeleteRun,
    onExportRun: handleExportRun,
    onImportJSON: handleImportJSON
  };

  return (
    <div
      data-sim-mode={mode}
      data-sim-time={telemetry.simTimeHr.toFixed(2)}
      className="relative w-full h-full bg-[#03050b] text-slate-100 overflow-hidden"
    >
      {/* 1. 100% Full-Bleed Multi-Pass HDR WebGL2 Cosmos Viewport */}
      <ViewportStage
        engineRef={engineRef}
        cameraRef={cameraRef}
        stageRef={stageRef}
        is3D={is3D}
        angle3D={angle3D}
        tool={tool}
        launchMass={launchMass}
        panelOpen={panelOpen}
        onCancelTool={() => setTool('orbit')}
        onSelect3DAngle={handleSelect3DAngle}
        onCameraPreset={(m) => applyCameraPreset(m, false)}
        onZoomStep={(f) => {
          const cam = cameraRef.current;
          cam.zoomAtScreenPoint(f, cam.viewW * 0.5, cam.viewH * 0.5);
          setCameraMode('free');
        }}
        onDragStagedAngle={handleDragStagedAngle}
        onCustomLaunch={handleCustomLaunch}
        onBackendDetected={(name) => setBackendName(name)}
        onFrameTick={handleFrameTick}
      />

      {/* 2. Floating Top Telemetry & Primary Transport Strip */}
      <TopBar
        mode={mode}
        panelOpen={panelOpen}
        telemetry={telemetry}
        onTogglePlay={handleTogglePlay}
        onStep={handleStep}
        onReset={() => stageScenario(engineRef.current.params, true)}
        onTogglePanel={() => setPanelOpen((v) => !v)}
      />

      {/* 3. Left-Edge Vertical Thumb Rail (Galaxy Z Fold 6 Left Thumb Zone — clear of center crease & ReplayDock) */}
      <nav
        aria-label="Viewport touch tools"
        className="hidden md:flex flex-col items-center gap-1 fixed left-3 top-[42%] -translate-y-1/2 z-20 p-1 rounded-xl bg-[#070b14]/90 border border-slate-700/75 shadow-xl"
      >
        <RailButton
          active={is3D}
          tone="cyan"
          label={is3D ? '3D' : '2D'}
          title="Toggle 3D / 2D View (V)"
          onClick={handleToggle3D}
        >
          <Box className="w-4 h-4" />
        </RailButton>

        <RailButton
          active={cutaway}
          tone="cyan"
          label="Cut"
          title="Toggle 3D Core Cutaway Slice (C)"
          onClick={handleToggleCutaway}
        >
          <Layers className="w-4 h-4" />
        </RailButton>

        <div className="w-7 h-px bg-slate-800 my-0.5" />

        <RailButton
          active={tool === 'orbit'}
          tone="cyan"
          label="Orbit"
          title="Orbit & Drag Staged Theia"
          onClick={() => setTool('orbit')}
        >
          <Orbit className="w-4 h-4" />
        </RailButton>

        <RailButton
          active={tool === 'launch'}
          tone="amber"
          label="Sling"
          title="Touch Slingshot Impactor (L)"
          onClick={() => setTool((t) => (t === 'launch' ? 'orbit' : 'launch'))}
        >
          <Target className="w-4 h-4" />
        </RailButton>

        <RailButton
          active={tool === 'probe'}
          tone="cyan"
          label="Probe"
          title="Touch Crosshair Field Probe (P)"
          onClick={() => setTool((t) => (t === 'probe' ? 'orbit' : 'probe'))}
        >
          <Crosshair className="w-4 h-4" />
        </RailButton>

        <div className="w-7 h-px bg-slate-800 my-0.5" />

        <RailButton
          active={visualMode !== 'thermal'}
          tone="amber"
          label={VISUAL_SHORT[visualMode]}
          title="Cycle Scientific GPU Shader Channel"
          onClick={handleCycleVisual}
        >
          <Sparkles className="w-4 h-4" />
        </RailButton>
      </nav>

      {/* 4. Right-Edge Quick Inspector Rail when closed (Fold 6 Right Thumb Zone) */}
      {!panelOpen && (
        <nav
          aria-label="Inspector sections"
          className="hidden md:flex flex-col items-center gap-1.5 fixed right-3 top-1/2 -translate-y-1/2 z-20 p-1.5 rounded-xl bg-[#070b14]/90 border border-slate-700/75 shadow-xl"
        >
          <RailButton
            active={false}
            tone="cyan"
            label="Phys"
            title="Open Physics & Scenario Controls"
            onClick={() => openInspectorTab('physics')}
          >
            <SlidersHorizontal className="w-4 h-4" />
          </RailButton>
          <RailButton
            active={false}
            tone="cyan"
            label="Vis"
            title="Open GPU Shaders & Overlays"
            onClick={() => openInspectorTab('visuals')}
          >
            <Eye className="w-4 h-4" />
          </RailButton>
          <RailButton
            active={false}
            tone="cyan"
            label="Data"
            title="Open Conservation & Clump Telemetry"
            onClick={() => openInspectorTab('telemetry')}
          >
            <Activity className="w-4 h-4" />
          </RailButton>
          <RailButton
            active={false}
            tone="amber"
            label="Runs"
            title="Open Saved Runs & A/B Comparison"
            onClick={() => openInspectorTab('runs')}
          >
            <FlaskConical className="w-4 h-4" />
          </RailButton>
        </nav>
      )}

      {/* 5. Floating Right-Edge Inspector Drawer (Fold 6 Unfolded & Desktop, strictly clear of center fold crease) */}
      {panelOpen && (
        <aside
          aria-label="Simulation instrumentation console"
          className="hidden md:flex flex-col fixed top-14 right-3 bottom-3 w-[328px] z-30 rounded-xl border border-slate-700/80 bg-[#080d18]/94 shadow-2xl overflow-hidden"
        >
          <div className="flex items-center justify-between px-3 py-2 border-b border-slate-800 bg-[#060a13] shrink-0">
            <span className="font-mono text-[11px] font-semibold uppercase tracking-wider text-slate-300">
              Instrumentation
            </span>
            <button
              type="button"
              onClick={() => setPanelOpen(false)}
              aria-label="Close inspector drawer"
              className="h-7 w-7 inline-flex items-center justify-center rounded border border-slate-700/80 bg-slate-900 text-slate-300 hover:text-white"
            >
              <X className="w-3.5 h-3.5" />
            </button>
          </div>
          <div className="flex-1 min-h-0">
            <ControlPanel {...controlPanelProps} />
          </div>
        </aside>
      )}

      {/* 6. Floating Bottom Mission Launch / Flight Recorder Scrubber */}
      <ReplayDock
        mode={mode}
        activePreset={params.preset}
        cutaway={cutaway}
        panelOpen={panelOpen}
        totalFrames={replayTotal}
        currentIdx={replayIdx}
        currentTimeHr={telemetry.simTimeHr}
        endTimeHr={replayEndHr}
        replayPlaying={replayPlaying}
        replaySpeed={replaySpeed}
        bookmarks={bookmarks}
        history={history}
        loopStartIdx={loopStartIdx}
        loopEndIdx={loopEndIdx}
        loopEnabled={loopEnabled}
        onSelectPreset={handleSelectPreset}
        onToggleCutaway={handleToggleCutaway}
        onStartImpact={() => {
          setMode('running');
          stageRef.current.mode = 'running';
        }}
        onToggleReplayPlay={() => {
          const rec = recorderRef.current;
          if (rec.snapshots.length < 2) return;
          if (stageRef.current.mode !== 'replay') {
            setMode('replay');
            stageRef.current.mode = 'replay';
            if (rec.currentIdx >= rec.snapshots.length - 1) {
              rec.currentIdx = 0;
              engineRef.current.restoreSnapshot(rec.snapshots[0], false);
              syncEngineToUI();
              setReplayIdx(0);
            }
          }
          setReplayPlaying((p) => {
            const next = !p;
            stageRef.current.replayPlaying = next;
            return next;
          });
        }}
        onSeek={handleSeek}
        onStepReplay={(delta) => handleSeek(recorderRef.current.currentIdx + delta)}
        onChangeSpeed={(spd) => {
          setReplaySpeed(spd);
          stageRef.current.replaySpeed = spd;
        }}
        onAddBookmark={() => {
          const bm = recorderRef.current.addBookmark('Mark', 'manual');
          if (bm) {
            syncRecorderToUI();
            showToast(`Bookmarked T+${bm.timeHr.toFixed(2)}h`);
          }
        }}
        onJumpBookmark={handleSeek}
        onSetLoopIn={() => {
          const rec = recorderRef.current;
          rec.loopStartIdx = rec.currentIdx;
          if (rec.loopEndIdx === null || rec.loopEndIdx <= rec.currentIdx) {
            rec.loopEndIdx = Math.max(rec.currentIdx + 1, rec.snapshots.length - 1);
          }
          rec.loopEnabled = true;
          syncRecorderToUI();
          showToast(`Loop In set at frame ${rec.currentIdx + 1}`);
        }}
        onSetLoopOut={() => {
          const rec = recorderRef.current;
          rec.loopEndIdx = rec.currentIdx;
          if (rec.loopStartIdx === null || rec.loopStartIdx >= rec.currentIdx) {
            rec.loopStartIdx = 0;
          }
          rec.loopEnabled = true;
          syncRecorderToUI();
          showToast(`Loop Out set at frame ${rec.currentIdx + 1}`);
        }}
        onToggleLoop={() => {
          const rec = recorderRef.current;
          rec.loopEnabled = !rec.loopEnabled;
          syncRecorderToUI();
        }}
        onBranchLive={handleBranchLive}
      />

      {/* 7. Bottom Thumb-Zone Action Bar on Fold 6 Cover Screen / Phones (< 768px) */}
      <nav
        aria-label="Mobile quick controls"
        className="flex md:hidden fixed bottom-0 inset-x-0 z-20 items-center justify-around px-1.5 h-12 bg-[#060a13]/95 border-t border-slate-800"
      >
        <button
          type="button"
          onClick={handleToggle3D}
          aria-pressed={is3D}
          className={`min-h-[44px] px-2.5 rounded-lg text-[11px] font-mono font-semibold inline-flex items-center gap-1 ${
            is3D ? 'text-cyan-300 bg-cyan-500/15' : 'text-slate-300'
          }`}
        >
          <Box className="w-4 h-4" />
          <span>{is3D ? '3D' : '2D'}</span>
        </button>

        <button
          type="button"
          onClick={handleToggleCutaway}
          aria-pressed={cutaway}
          className={`min-h-[44px] px-2.5 rounded-lg text-[11px] font-medium inline-flex items-center gap-1 ${
            cutaway ? 'text-cyan-300 bg-cyan-500/15' : 'text-slate-300'
          }`}
        >
          <Layers className="w-4 h-4" />
          <span>Cut</span>
        </button>

        <button
          type="button"
          onClick={() => setTool((t) => (t === 'launch' ? 'orbit' : 'launch'))}
          aria-pressed={tool === 'launch'}
          className={`min-h-[44px] px-2.5 rounded-lg text-[11px] font-medium inline-flex items-center gap-1 ${
            tool === 'launch' ? 'text-amber-300 bg-amber-500/15' : 'text-slate-300'
          }`}
        >
          <Target className="w-4 h-4" />
          <span>Sling</span>
        </button>

        <button
          type="button"
          onClick={() => setTool((t) => (t === 'probe' ? 'orbit' : 'probe'))}
          aria-pressed={tool === 'probe'}
          className={`min-h-[44px] px-2.5 rounded-lg text-[11px] font-medium inline-flex items-center gap-1 ${
            tool === 'probe' ? 'text-cyan-300 bg-cyan-500/15' : 'text-slate-300'
          }`}
        >
          <Crosshair className="w-4 h-4" />
          <span>Probe</span>
        </button>

        <button
          type="button"
          onClick={() => setPanelOpen((v) => !v)}
          aria-expanded={panelOpen}
          className={`min-h-[44px] px-2.5 rounded-lg text-[11px] font-semibold inline-flex items-center gap-1 ${
            panelOpen ? 'text-cyan-300 bg-cyan-500/15' : 'text-slate-200'
          }`}
        >
          <SlidersHorizontal className="w-4 h-4" />
          <span>Controls</span>
        </button>
      </nav>

      {/* 8. Slide-Up Bottom Sheet Drawer on Cover Screen / Mobile (< 768px) */}
      {panelOpen && (
        <aside
          aria-label="Mobile instrumentation drawer"
          className="md:hidden fixed inset-x-0 bottom-0 z-40 h-[58dvh] max-h-[540px] flex flex-col bg-[#080d18] border-t border-slate-700 rounded-t-2xl shadow-2xl overflow-hidden"
        >
          <div className="flex items-center justify-between px-4 py-2 border-b border-slate-800 bg-[#060a13] shrink-0">
            <div className="flex items-center gap-2 font-mono text-xs text-slate-300 tabular-nums">
              <Orbit className="w-3.5 h-3.5 text-cyan-400" />
              <span>T+{telemetry.simTimeHr.toFixed(2)}h</span>
              <span aria-hidden="true">·</span>
              <span>Disk {telemetry.diskMassML.toFixed(2)} M_L</span>
              <span aria-hidden="true">·</span>
              <span>{Math.round(telemetry.peakTempK)} K</span>
            </div>
            <button
              type="button"
              onClick={() => setPanelOpen(false)}
              aria-label="Collapse controls drawer"
              className="min-h-[36px] px-2.5 rounded-lg border border-slate-700 bg-slate-900 text-xs text-slate-200 inline-flex items-center gap-1"
            >
              <ChevronDown className="w-4 h-4" />
              <span>Hide</span>
            </button>
          </div>
          <div className="flex-1 min-h-0">
            <ControlPanel {...controlPanelProps} />
          </div>
        </aside>
      )}

      {/* Non-blocking ephemeral confirmation toast */}
      {toast && (
        <div
          role="status"
          aria-live="polite"
          className="fixed top-14 left-1/2 -translate-x-1/2 z-50 px-3.5 py-1.5 rounded-lg border border-cyan-500/60 bg-[#08101e] text-cyan-200 font-mono text-xs pointer-events-none shadow-lg"
        >
          {toast}
        </div>
      )}
    </div>
  );
}

const RailButton: React.FC<{
  active: boolean;
  tone: 'cyan' | 'amber';
  label: string;
  title: string;
  onClick: () => void;
  children: React.ReactNode;
}> = ({ active, tone, label, title, onClick, children }) => {
  const activeCls =
    tone === 'amber'
      ? 'bg-amber-500/20 border-amber-400/70 text-amber-200'
      : 'bg-cyan-500/20 border-cyan-400/70 text-cyan-200';
  return (
    <button
      type="button"
      onClick={onClick}
      aria-pressed={active}
      title={title}
      className={`w-12 min-h-[42px] rounded-lg border flex flex-col items-center justify-center gap-0.5 transition-colors ${
        active
          ? activeCls
          : 'bg-slate-900/70 border-transparent text-slate-400 hover:text-slate-100 hover:border-slate-700'
      }`}
    >
      {children}
      <span className="font-mono text-[9px] leading-none tracking-tight">{label}</span>
    </button>
  );
};
