import React, { useMemo, useState } from 'react';
import {
  Download,
  RefreshCw,
  Save,
  Trash2,
  Upload
} from 'lucide-react';
import {
  CameraMode,
  InteractTool,
  PresetKey,
  SavedExperiment,
  SCENARIO_PRESETS,
  SimParams,
  TelemetryData,
  VisualMode
} from '../sim/types';
import { PrecisionSlider } from './PrecisionSlider';

export type PanelTab = 'physics' | 'visuals' | 'telemetry' | 'runs';

interface ControlPanelProps {
  activeTab: PanelTab;
  onSelectTab: (tab: PanelTab) => void;
  params: SimParams;
  onUpdateParam: <K extends keyof SimParams>(key: K, val: SimParams[K], rebuild?: boolean) => void;
  onSelectPreset: (key: PresetKey) => void;
  onRandomizeSeed: () => void;
  onRestage: () => void;
  launchMass: number;
  onChangeLaunchMass: (m: number) => void;
  tool: InteractTool;
  onSetTool: (t: InteractTool) => void;
  visualMode: VisualMode;
  onSetVisualMode: (m: VisualMode) => void;
  cameraMode: CameraMode;
  onSetCameraMode: (m: CameraMode) => void;
  cutaway: boolean;
  onToggleCutaway: () => void;
  bloomIntensity: number;
  onChangeBloomIntensity: (v: number) => void;
  overlays: {
    axes: boolean;
    roche: boolean;
    escContour: boolean;
    trails: boolean;
    clumps: boolean;
    shock: boolean;
    glow: boolean;
  };
  onToggleOverlay: (key: keyof ControlPanelProps['overlays']) => void;
  telemetry: TelemetryData;
  particleCount: number;
  fps: number;
  backendName: string;
  recordedFrames: number;
  maxFrames: number;
  savedRuns: SavedExperiment[];
  onSaveRun: () => void;
  onLoadRun: (run: SavedExperiment) => void;
  onDeleteRun: (id: string) => void;
  onExportRun: (run: SavedExperiment) => void;
  onImportJSON: (json: string) => string | null;
}

const VISUAL_MODES: Array<{ key: VisualMode; label: string; desc: string }> = [
  { key: 'thermal', label: 'Thermal / Core', desc: 'Molten magma, seismic waves & iron core' },
  { key: 'energy', label: 'Energy Transfer', desc: 'Cyan compression wave, shear & Mach shock KE→Heat' },
  { key: 'temperature', label: 'Blackbody Kelvin', desc: 'Pure temperature ramp (400–16,000+ K)' },
  { key: 'density', label: 'Density / Shock', desc: 'Interior compression density field' },
  { key: 'velocity', label: 'Escape Velocity', desc: 'Bound orbital speed vs hyperbolic escape' },
  { key: 'phase', label: 'Phase State', desc: 'Solid rock, molten magma, supercritical vapor' }
];

const CAMERA_MODES: Array<{ key: CameraMode; label: string }> = [
  { key: 'closeup', label: 'Impact Close-Up' },
  { key: 'wide', label: 'Wide Disk (50 R⊕)' },
  { key: 'clump', label: 'Track Clump' },
  { key: 'free', label: 'Free Camera' }
];

export const ControlPanel: React.FC<ControlPanelProps> = ({
  activeTab,
  onSelectTab,
  params,
  onUpdateParam,
  onSelectPreset,
  onRandomizeSeed,
  onRestage,
  launchMass,
  onChangeLaunchMass,
  tool,
  onSetTool,
  visualMode,
  onSetVisualMode,
  cameraMode,
  onSetCameraMode,
  cutaway,
  onToggleCutaway,
  bloomIntensity,
  onChangeBloomIntensity,
  overlays,
  onToggleOverlay,
  telemetry,
  particleCount,
  fps,
  backendName,
  recordedFrames,
  maxFrames,
  savedRuns,
  onSaveRun,
  onLoadRun,
  onDeleteRun,
  onExportRun,
  onImportJSON
}) => {
  const [compareA, setCompareA] = useState<string>('');
  const [compareB, setCompareB] = useState<string>('');
  const [showImport, setShowImport] = useState(false);
  const [importText, setImportText] = useState('');
  const [importError, setImportError] = useState<string | null>(null);

  const runA = useMemo(() => savedRuns.find((r) => r.id === compareA) || savedRuns[0], [savedRuns, compareA]);
  const runB = useMemo(
    () => savedRuns.find((r) => r.id === compareB) || savedRuns[1],
    [savedRuns, compareB]
  );

  // Build A/B overlaid temperature comparison SVG paths
  const compareCurves = useMemo(() => {
    if (!runA || !runB || runA.id === runB.id) return null;
    const allPts = [...runA.history, ...runB.history];
    if (allPts.length < 4) return null;
    const maxT = Math.max(4000, ...allPts.map((p) => p.peakTempK));
    const maxHr = Math.max(0.5, ...allPts.map((p) => p.tHr));
    const toPoly = (pts: typeof runA.history) =>
      pts
        .map((p) => `${((p.tHr / maxHr) * 100).toFixed(1)},${(38 - (p.peakTempK / maxT) * 34).toFixed(1)}`)
        .join(' ');
    return {
      polyA: toPoly(runA.history),
      polyB: toPoly(runB.history),
      maxT: Math.round(maxT),
      maxHr: maxHr.toFixed(1)
    };
  }, [runA, runB]);

  const handleImportSubmit = () => {
    if (!importText.trim()) {
      setImportError('Paste a valid exported experiment JSON object first.');
      return;
    }
    const err = onImportJSON(importText);
    if (err) {
      setImportError(err);
    } else {
      setImportError(null);
      setImportText('');
      setShowImport(false);
    }
  };

  const preset = SCENARIO_PRESETS[params.preset];

  return (
    <div className="flex flex-col h-full min-h-0 bg-[#0c111d] text-slate-100">
      {/* 4-Tab Navigation Bar */}
      <div role="tablist" aria-label="Simulation controls" className="grid grid-cols-4 border-b border-slate-800 shrink-0">
        {(
          [
            ['physics', 'Physics'],
            ['visuals', 'Visuals'],
            ['telemetry', 'Telemetry'],
            ['runs', 'Lab Runs']
          ] as Array<[PanelTab, string]>
        ).map(([key, label]) => {
          const active = activeTab === key;
          return (
            <button
              key={key}
              type="button"
              role="tab"
              aria-selected={active}
              onClick={() => onSelectTab(key)}
              className={`min-h-[42px] text-xs font-semibold tracking-wide border-b-2 transition-colors whitespace-nowrap ${
                active
                  ? 'border-cyan-400 text-cyan-300 bg-slate-900/70'
                  : 'border-transparent text-slate-400 hover:text-slate-200'
              }`}
            >
              {label}
            </button>
          );
        })}
      </div>

      {/* Scrollable Panel Content */}
      <div className="flex-1 overflow-y-auto sim-scroll p-3.5 space-y-5">
        {/* TAB 1: PHYSICS */}
        {activeTab === 'physics' && (
          <>
            <section className="space-y-2.5">
              <div className="flex items-center justify-between">
                <h2 className="text-xs font-semibold text-slate-300">Scenario Preset</h2>
                <span className="font-mono text-[11px] text-slate-500">Keys 1–6</span>
              </div>
              <select
                aria-label="Scenario preset"
                value={params.preset}
                onChange={(e) => onSelectPreset(e.target.value as PresetKey)}
                className="w-full h-10 px-2.5 rounded border border-slate-700 bg-[#070b13] text-sm text-slate-100 font-medium focus:outline-none focus:border-cyan-400"
              >
                {Object.values(SCENARIO_PRESETS).map((p, idx) => (
                  <option key={p.key} value={p.key}>
                    {idx + 1}. {p.name}
                  </option>
                ))}
              </select>
              <p className="text-xs text-slate-400 leading-relaxed">{preset.description}</p>

              {/* Deterministic Seed Row */}
              <div className="flex items-center gap-2 pt-1">
                <label htmlFor="inp-seed" className="text-xs text-slate-400 font-mono shrink-0">
                  Seed
                </label>
                <input
                  id="inp-seed"
                  type="number"
                  min={1}
                  max={99999999}
                  value={params.seed}
                  onChange={(e) =>
                    onUpdateParam('seed', Math.max(1, parseInt(e.target.value, 10) || 1337), true)
                  }
                  className="flex-1 min-w-0 h-9 px-2.5 rounded border border-slate-700 bg-[#070b13] font-mono text-xs text-cyan-300 tabular-nums"
                />
                <button
                  type="button"
                  onClick={onRandomizeSeed}
                  className="h-9 px-3 rounded border border-slate-700 bg-slate-900 text-xs font-medium text-slate-200 hover:border-slate-500 inline-flex items-center gap-1.5 shrink-0"
                >
                  <RefreshCw className="w-3.5 h-3.5" />
                  <span>Random</span>
                </button>
              </div>
            </section>

            <hr className="border-slate-800" />

            <section className="space-y-3">
              <div className="flex items-center justify-between">
                <h2 className="text-xs font-semibold text-slate-300">Impact Geometry &amp; 3D SPH</h2>
                <button
                  type="button"
                  onClick={onRestage}
                  className="h-7 px-2.5 rounded border border-slate-700 bg-slate-900 text-[11px] font-medium text-cyan-300 hover:border-cyan-500"
                >
                  Re-Stage
                </button>
              </div>

              <PrecisionSlider
                id="sl-angle"
                label="Impact Angle (θ)"
                value={params.angle}
                min={0}
                max={85}
                step={1}
                displayValue={`${params.angle}°`}
                onChange={(v) => onUpdateParam('angle', v, false)}
                onCommit={(v) => onUpdateParam('angle', v, true)}
              />

              <PrecisionSlider
                id="sl-vel"
                label="Impact Velocity"
                value={params.vel}
                min={0.6}
                max={2.6}
                step={0.02}
                displayValue={`${params.vel.toFixed(2)} v_esc`}
                onChange={(v) => onUpdateParam('vel', v, false)}
                onCommit={(v) => onUpdateParam('vel', v, true)}
              />

              <PrecisionSlider
                id="sl-mass"
                label="Impactor Mass"
                value={params.massRatio}
                min={0.05}
                max={0.55}
                step={0.01}
                displayValue={`${params.massRatio.toFixed(2)} M⊕`}
                onChange={(v) => onUpdateParam('massRatio', v, false)}
                onCommit={(v) => onUpdateParam('massRatio', v, true)}
              />

              <PrecisionSlider
                id="sl-spin"
                label="Proto-Earth Spin (ω)"
                value={params.earthSpin}
                min={0.0}
                max={0.85}
                step={0.02}
                displayValue={`${params.earthSpin.toFixed(2)} rad/T₀`}
                onChange={(v) => onUpdateParam('earthSpin', v, false)}
                onCommit={(v) => onUpdateParam('earthSpin', v, true)}
              />

              <PrecisionSlider
                id="sl-core"
                label="Iron Core Fraction"
                value={params.coreFrac}
                min={0.15}
                max={0.55}
                step={0.01}
                displayValue={`${Math.round(params.coreFrac * 100)}%`}
                onChange={(v) => onUpdateParam('coreFrac', v, false)}
                onCommit={(v) => onUpdateParam('coreFrac', v, true)}
              />

              <PrecisionSlider
                id="sl-particles"
                label="3D Particle Resolution"
                value={params.targetN}
                min={600}
                max={3400}
                step={200}
                displayValue={`${params.targetN.toLocaleString()}`}
                onChange={(v) => onUpdateParam('targetN', v, false)}
                onCommit={(v) => onUpdateParam('targetN', v, true)}
              />

              <PrecisionSlider
                id="sl-eos"
                label="EOS Bulk Stiffness"
                value={params.eosStiffness}
                min={0.6}
                max={1.8}
                step={0.05}
                displayValue={`${params.eosStiffness.toFixed(2)}×`}
                onChange={(v) => onUpdateParam('eosStiffness', v, false)}
              />

              <PrecisionSlider
                id="sl-visc"
                label="Shock Viscosity (α)"
                value={params.viscosity}
                min={0.4}
                max={2.0}
                step={0.05}
                displayValue={params.viscosity.toFixed(2)}
                onChange={(v) => onUpdateParam('viscosity', v, false)}
              />

              <PrecisionSlider
                id="sl-timescale"
                label="Simulation Speed"
                value={params.timeScale}
                min={0.1}
                max={3.5}
                step={0.1}
                displayValue={`${params.timeScale.toFixed(1)}×`}
                onChange={(v) => onUpdateParam('timeScale', v, false)}
              />
            </section>

            <hr className="border-slate-800" />

            <section className="space-y-3">
              <h2 className="text-xs font-semibold text-slate-300">Touch Impactor Slingshot</h2>
              <PrecisionSlider
                id="sl-launch-mass"
                label="Slung Body Mass"
                value={launchMass}
                min={0.02}
                max={0.4}
                step={0.01}
                displayValue={`${launchMass.toFixed(2)} M⊕`}
                onChange={onChangeLaunchMass}
              />
              <div className="grid grid-cols-3 gap-1.5">
                {(
                  [
                    ['orbit', 'Navigate'],
                    ['launch', 'Slingshot'],
                    ['probe', 'Touch Probe']
                  ] as Array<[InteractTool, string]>
                ).map(([k, lbl]) => (
                  <button
                    key={k}
                    type="button"
                    onClick={() => onSetTool(k)}
                    aria-pressed={tool === k}
                    className={`min-h-[38px] px-2 rounded border text-xs font-medium transition-colors ${
                      tool === k
                        ? k === 'launch'
                          ? 'bg-amber-500/20 border-amber-400 text-amber-200'
                          : 'bg-cyan-500/20 border-cyan-400 text-cyan-200'
                        : 'bg-slate-900 border-slate-700 text-slate-300 hover:border-slate-500'
                    }`}
                  >
                    {lbl}
                  </button>
                ))}
              </div>
              <p className="text-xs text-slate-400 leading-relaxed">
                In Slingshot mode, pull back anywhere on the viewport to aim a custom impactor with live periapsis prediction. In Touch Probe mode, press and drag across debris to read local temperature, density, and pressure.
              </p>
            </section>
          </>
        )}

        {/* TAB 2: VISUALS */}
        {activeTab === 'visuals' && (
          <>
            <section className="space-y-2.5">
              <h2 className="text-xs font-semibold text-slate-300">GPU Scientific Shader Channel</h2>
              <div className="space-y-1.5">
                {VISUAL_MODES.map((m) => {
                  const active = visualMode === m.key;
                  return (
                    <button
                      key={m.key}
                      type="button"
                      onClick={() => onSetVisualMode(m.key)}
                      aria-pressed={active}
                      className={`w-full text-left px-3 py-2.5 rounded border transition-colors ${
                        active
                          ? 'bg-cyan-500/15 border-cyan-400 text-cyan-100'
                          : 'bg-[#070b13] border-slate-800 text-slate-300 hover:border-slate-600'
                      }`}
                    >
                      <div className="text-xs font-semibold">{m.label}</div>
                      <div className="text-[11px] text-slate-400 mt-0.5">{m.desc}</div>
                    </button>
                  );
                })}
              </div>
            </section>

            <hr className="border-slate-800" />

            <section className="space-y-2.5">
              <h2 className="text-xs font-semibold text-slate-300">Camera Tracking</h2>
              <div className="grid grid-cols-2 gap-1.5">
                {CAMERA_MODES.map((c) => (
                  <button
                    key={c.key}
                    type="button"
                    onClick={() => onSetCameraMode(c.key)}
                    aria-pressed={cameraMode === c.key}
                    className={`min-h-[40px] px-2.5 rounded border text-xs font-medium transition-colors ${
                      cameraMode === c.key
                        ? 'bg-cyan-500/20 border-cyan-400 text-cyan-200'
                        : 'bg-[#070b13] border-slate-800 text-slate-300 hover:border-slate-600'
                    }`}
                  >
                    {c.label}
                  </button>
                ))}
              </div>
            </section>

            <hr className="border-slate-800" />

            <section className="space-y-1.5">
              <h2 className="text-xs font-semibold text-slate-300 mb-2">Scientific Overlays &amp; Cutaway</h2>
              <label className="flex items-center justify-between min-h-[40px] px-2.5 rounded bg-cyan-500/10 border border-cyan-500/35 cursor-pointer select-none mb-1">
                <span className="text-xs font-medium text-cyan-200">3D Core Cutaway Slice</span>
                <input
                  type="checkbox"
                  checked={cutaway}
                  onChange={onToggleCutaway}
                  className="w-4 h-4 accent-cyan-400 cursor-pointer"
                />
              </label>
              <div className="pt-1 pb-2 px-1">
                <PrecisionSlider
                  id="sl-bloom"
                  label="HDR Bloom & Plume Glow"
                  value={bloomIntensity}
                  min={0}
                  max={1}
                  step={0.05}
                  displayValue={`${Math.round(bloomIntensity * 100)}%`}
                  onChange={onChangeBloomIntensity}
                />
              </div>
              {(
                [
                  ['glow', 'Enable Atmospheric Plumes & Bloom'],
                  ['roche', 'Roche Limit Ring (2.9 R⊕)'],
                  ['escContour', 'Escape Velocity Contour'],
                  ['trails', 'Orbital Trajectory Ribbons'],
                  ['clumps', 'Clump & Keplerian Orbit Ellipses'],
                  ['shock', 'Shockwaves & Impact Flash'],
                  ['axes', 'Equatorial Grid (−50..50 R⊕)']
                ] as Array<[keyof ControlPanelProps['overlays'], string]>
              ).map(([key, label]) => (
                <label
                  key={key}
                  className="flex items-center justify-between min-h-[40px] px-2.5 rounded hover:bg-slate-900/70 cursor-pointer select-none"
                >
                  <span className="text-xs text-slate-300">{label}</span>
                  <input
                    type="checkbox"
                    checked={overlays[key]}
                    onChange={() => onToggleOverlay(key)}
                    className="w-4 h-4 accent-cyan-400 cursor-pointer"
                  />
                </label>
              ))}
            </section>
          </>
        )}

        {/* TAB 3: TELEMETRY */}
        {activeTab === 'telemetry' && (
          <>
            <section className="space-y-2.5">
              <div className="flex items-center justify-between">
                <h2 className="text-xs font-semibold text-slate-300">Physical Conservation &amp; Disk</h2>
                <span className="font-mono text-[11px] text-slate-400">{backendName}</span>
              </div>

              <div className="grid grid-cols-2 gap-2">
                <MetricCard label="Elapsed Time" value={`${telemetry.simTimeHr.toFixed(2)} hr`} tone="cyan" />
                <MetricCard label="Protolunar Disk" value={`${telemetry.diskMassML.toFixed(2)} M_L`} tone="amber" />
                <MetricCard label="Disk Iron Frac." value={`${telemetry.diskIronPct.toFixed(1)} %`} tone="cyan" />
                <MetricCard label="System L / L_EM" value={`${telemetry.angMomLEM.toFixed(2)}×`} tone="emerald" />
                <MetricCard label="Earth Remnant" value={`${telemetry.earthMass.toFixed(3)} M⊕`} />
                <MetricCard label="Escaping Mass" value={`${telemetry.escapingPct.toFixed(1)} %`} tone="rose" />
                <MetricCard label="Peak Temperature" value={`${Math.round(telemetry.peakTempK).toLocaleString()} K`} tone="amber" />
                <MetricCard label="Peak Pressure" value={`${Math.round(telemetry.peakPressureGPa || 0).toLocaleString()} GPa`} tone="cyan" />
                <MetricCard label="Mean Density" value={`${telemetry.meanDensityGcm3.toFixed(2)} g/cm³`} />
                <MetricCard
                  label="Phase S / M / V"
                  value={`${Math.round(telemetry.solidPct)}/${Math.round(telemetry.moltenPct)}/${Math.round(telemetry.vaporPct)}%`}
                />
                <MetricCard label="CFL Sub-Steps" value={`${telemetry.subSteps}×`} tone="emerald" />
                <MetricCard
                  label="Ang. Mom. Drift"
                  value={`${telemetry.lDriftPct >= 0 ? '+' : ''}${telemetry.lDriftPct.toFixed(3)}%`}
                  tone={Math.abs(telemetry.lDriftPct) < 2.5 ? 'emerald' : 'amber'}
                />
                <MetricCard
                  label="Energy Drift"
                  value={`${telemetry.eDriftPct >= 0 ? '+' : ''}${telemetry.eDriftPct.toFixed(2)}%`}
                />
              </div>

              <div className="flex items-center justify-between text-[11px] font-mono text-slate-400 pt-1">
                <span>Particles: {particleCount.toLocaleString()}</span>
                <span>{Math.round(fps)} FPS</span>
                <span>Recorder: {recordedFrames}/{maxFrames}</span>
              </div>
            </section>

            <hr className="border-slate-800" />

            <section className="space-y-2.5">
              <h2 className="text-xs font-semibold text-slate-300">3D Bound Clumps &amp; Moon-Seeds</h2>
              {telemetry.clumps.length === 0 ? (
                <p className="text-xs text-slate-500">
                  No secondary bound clumps detected yet. Run the impact past T+1.0h to inspect coalescing Moon-seeds outside 2.9 R⊕.
                </p>
              ) : (
                <div className="space-y-2">
                  {telemetry.clumps.map((c) => (
                    <div
                      key={c.id}
                      className="p-2.5 rounded border border-slate-800 bg-[#070b13] font-mono text-[11px] space-y-1 tabular-nums"
                    >
                      <div className="flex items-center justify-between">
                        <span
                          className={
                            c.kind === 'moon'
                              ? 'font-semibold text-emerald-400'
                              : c.kind === 'escaping'
                                ? 'font-semibold text-rose-400'
                                : 'font-semibold text-amber-300'
                          }
                        >
                          {c.label}
                        </span>
                        <span className="font-semibold text-slate-100">{c.massML.toFixed(2)} M_L</span>
                      </div>
                      <div className="text-slate-400">
                        r = {c.dist.toFixed(2)} R⊕ · Core {Math.round(c.coreFrac * 100)}% · i = {c.incDeg.toFixed(1)}°
                      </div>
                      <div className="text-slate-400">
                        a = {Number.isFinite(c.a) ? `${c.a.toFixed(1)} R⊕` : '∞'} · e = {c.e.toFixed(2)} · P ={' '}
                        {Number.isFinite(c.periodHr) ? `${c.periodHr.toFixed(1)}h` : 'Esc'}
                        {c.recollide && <span className="text-rose-400"> · Re-impact</span>}
                      </div>
                    </div>
                  ))}
                </div>
              )}
            </section>

            <hr className="border-slate-800" />

            <section className="space-y-1.5">
              <h2 className="text-xs font-semibold text-slate-300">Solver Architecture</h2>
              <p className="text-xs text-slate-400 leading-relaxed">
                3D Barnes-Hut octree self-gravity (θ = 0.65, softened Plummer kernel) coupled with 3D spatial-hash Cubic Spline SPH density, dual-material Mie-Grüneisen / supercritical vapor EOS, Monaghan shock viscosity, latent-heat phase curves, optical-depth radiative cooling, and CFL adaptive Velocity Verlet sub-stepping.
              </p>
            </section>
          </>
        )}

        {/* TAB 4: LAB RUNS & A/B COMPARISON */}
        {activeTab === 'runs' && (
          <>
            <section className="space-y-2.5">
              <div className="flex items-center justify-between gap-2">
                <h2 className="text-xs font-semibold text-slate-300">Experiment Notebook ({savedRuns.length}/8)</h2>
                <div className="flex items-center gap-1.5">
                  <button
                    type="button"
                    onClick={() => setShowImport((v) => !v)}
                    className="h-8 px-2.5 rounded border border-slate-700 bg-slate-900 text-xs text-slate-200 hover:border-slate-500 inline-flex items-center gap-1"
                  >
                    <Upload className="w-3.5 h-3.5" />
                    <span>Import</span>
                  </button>
                  <button
                    type="button"
                    onClick={onSaveRun}
                    className="h-8 px-2.5 rounded border border-emerald-500/60 bg-emerald-500/15 text-xs font-semibold text-emerald-200 hover:bg-emerald-500/25 inline-flex items-center gap-1"
                  >
                    <Save className="w-3.5 h-3.5" />
                    <span>Save Run</span>
                  </button>
                </div>
              </div>

              {showImport && (
                <div className="p-2.5 rounded border border-slate-700 bg-[#070b13] space-y-2">
                  <label htmlFor="import-json" className="text-xs text-slate-300 block">
                    Paste exported experiment JSON
                  </label>
                  <textarea
                    id="import-json"
                    rows={3}
                    value={importText}
                    onChange={(e) => {
                      setImportText(e.target.value);
                      setImportError(null);
                    }}
                    placeholder='{"name":"Theia 45°","params":{"angle":45,"vel":1.04,"seed":1337}}'
                    className="w-full p-2 rounded border border-slate-700 bg-slate-950 font-mono text-[11px] text-slate-200"
                  />
                  {importError && <p className="text-xs text-rose-400">{importError}</p>}
                  <div className="flex justify-end gap-1.5">
                    <button
                      type="button"
                      onClick={() => {
                        setShowImport(false);
                        setImportError(null);
                      }}
                      className="h-8 px-2.5 rounded border border-slate-700 text-xs text-slate-300"
                    >
                      Cancel
                    </button>
                    <button
                      type="button"
                      onClick={handleImportSubmit}
                      className="h-8 px-3 rounded bg-cyan-600 hover:bg-cyan-500 text-xs font-semibold text-white"
                    >
                      Load Recipe
                    </button>
                  </div>
                </div>
              )}

              {savedRuns.length === 0 ? (
                <p className="text-xs text-slate-500 leading-relaxed">
                  No saved experiments yet. Run an impact and select Save Run to store its deterministic seed, parameters, disk outcome, and time-series curves for A/B comparison.
                </p>
              ) : (
                <div className="space-y-2">
                  {savedRuns.map((run) => (
                    <div
                      key={run.id}
                      className="p-2.5 rounded border border-slate-800 bg-[#070b13] space-y-2"
                    >
                      <div className="flex items-center justify-between gap-2">
                        <span className="text-xs font-semibold text-cyan-300 truncate">{run.name}</span>
                        <span className="font-mono text-[10px] text-slate-500 shrink-0">
                          #{run.params.seed} · T+{run.finalTimeHr}h
                        </span>
                      </div>

                      <div className="grid grid-cols-3 gap-x-2 gap-y-1 font-mono text-[11px] tabular-nums text-slate-300">
                        <div>
                          <span className="text-slate-500">Disk </span>
                          {run.diskMassML} M_L
                        </div>
                        <div>
                          <span className="text-slate-500">Fe </span>
                          {run.diskIronPct}%
                        </div>
                        <div>
                          <span className="text-slate-500">Esc </span>
                          {run.escapingPct}%
                        </div>
                        <div>
                          <span className="text-slate-500">T_pk </span>
                          {run.peakTempK}K
                        </div>
                        <div>
                          <span className="text-slate-500">L </span>
                          {run.angMomLEM}×
                        </div>
                        <div>
                          <span className="text-slate-500">Moons </span>
                          {run.moonSeedCount}
                        </div>
                      </div>

                      <div className="flex items-center gap-1.5 pt-0.5">
                        <button
                          type="button"
                          onClick={() => onLoadRun(run)}
                          className="flex-1 h-8 rounded border border-slate-700 bg-slate-900 text-xs font-medium text-slate-200 hover:border-cyan-400"
                        >
                          Load &amp; Stage
                        </button>
                        <button
                          type="button"
                          onClick={() => onExportRun(run)}
                          aria-label={`Export ${run.name} JSON`}
                          title="Export JSON"
                          className="h-8 w-8 inline-flex items-center justify-center rounded border border-slate-700 bg-slate-900 text-slate-300 hover:border-slate-500"
                        >
                          <Download className="w-3.5 h-3.5" />
                        </button>
                        <button
                          type="button"
                          onClick={() => onDeleteRun(run.id)}
                          aria-label={`Delete ${run.name}`}
                          title="Delete run"
                          className="h-8 w-8 inline-flex items-center justify-center rounded border border-rose-900/80 bg-rose-950/40 text-rose-300 hover:border-rose-600"
                        >
                          <Trash2 className="w-3.5 h-3.5" />
                        </button>
                      </div>
                    </div>
                  ))}
                </div>
              )}
            </section>

            {/* A/B Comparison Matrix when >= 2 runs exist */}
            {savedRuns.length >= 2 && runA && runB && (
              <>
                <hr className="border-slate-800" />
                <section className="space-y-2.5">
                  <h2 className="text-xs font-semibold text-slate-300">Side-by-Side A/B Comparison</h2>
                  <div className="grid grid-cols-2 gap-1.5">
                    <select
                      aria-label="Compare Run A"
                      value={runA.id}
                      onChange={(e) => setCompareA(e.target.value)}
                      className="h-8 px-2 rounded border border-cyan-500/50 bg-[#070b13] text-xs text-cyan-200 truncate"
                    >
                      {savedRuns.map((r) => (
                        <option key={r.id} value={r.id}>
                          A: {r.name}
                        </option>
                      ))}
                    </select>
                    <select
                      aria-label="Compare Run B"
                      value={runB.id}
                      onChange={(e) => setCompareB(e.target.value)}
                      className="h-8 px-2 rounded border border-amber-500/50 bg-[#070b13] text-xs text-amber-200 truncate"
                    >
                      {savedRuns.map((r) => (
                        <option key={r.id} value={r.id}>
                          B: {r.name}
                        </option>
                      ))}
                    </select>
                  </div>

                  {compareCurves && (
                    <div className="p-2 rounded border border-slate-800 bg-[#070b13] space-y-1">
                      <div className="flex items-center justify-between font-mono text-[10px] text-slate-400">
                        <span>Peak Temp Curve (0..{compareCurves.maxHr}h)</span>
                        <span>Max {compareCurves.maxT.toLocaleString()} K</span>
                      </div>
                      <svg viewBox="0 0 100 40" preserveAspectRatio="none" className="w-full h-14 block">
                        <polyline
                          fill="none"
                          stroke="#22d3ee"
                          strokeWidth="1.6"
                          vectorEffect="non-scaling-stroke"
                          points={compareCurves.polyA}
                        />
                        <polyline
                          fill="none"
                          stroke="#f59e0b"
                          strokeWidth="1.6"
                          strokeDasharray="4 2"
                          vectorEffect="non-scaling-stroke"
                          points={compareCurves.polyB}
                        />
                      </svg>
                    </div>
                  )}

                  <div className="rounded border border-slate-800 bg-[#070b13] overflow-hidden font-mono text-[11px] tabular-nums">
                    <table className="w-full text-left">
                      <thead className="border-b border-slate-800 text-slate-400 text-[10px]">
                        <tr>
                          <th className="py-1.5 px-2">Metric</th>
                          <th className="py-1.5 px-2 text-cyan-300">Run A</th>
                          <th className="py-1.5 px-2 text-amber-300">Run B</th>
                          <th className="py-1.5 px-2 text-right">Δ (B−A)</th>
                        </tr>
                      </thead>
                      <tbody className="divide-y divide-slate-800/70 text-slate-200">
                        <CompareRow label="Disk M_L" a={runA.diskMassML} b={runB.diskMassML} dec={2} />
                        <CompareRow label="Disk Fe%" a={runA.diskIronPct} b={runB.diskIronPct} dec={1} />
                        <CompareRow label="Peak K" a={runA.peakTempK} b={runB.peakTempK} dec={0} />
                        <CompareRow label="Esc %" a={runA.escapingPct} b={runB.escapingPct} dec={1} />
                        <CompareRow label="L / L_EM" a={runA.angMomLEM} b={runB.angMomLEM} dec={2} />
                      </tbody>
                    </table>
                  </div>
                </section>
              </>
            )}
          </>
        )}
      </div>
    </div>
  );
};

const MetricCard: React.FC<{
  label: string;
  value: string;
  tone?: 'cyan' | 'amber' | 'emerald' | 'rose';
}> = ({ label, value, tone }) => {
  const color =
    tone === 'cyan'
      ? 'text-cyan-300'
      : tone === 'amber'
        ? 'text-amber-300'
        : tone === 'emerald'
          ? 'text-emerald-400'
          : tone === 'rose'
            ? 'text-rose-400'
            : 'text-slate-100';

  return (
    <div className="p-2.5 rounded border border-slate-800 bg-[#070b13]">
      <div className="text-[10px] font-medium text-slate-400 truncate">{label}</div>
      <div className={`font-mono text-sm font-semibold tabular-nums mt-0.5 ${color}`}>{value}</div>
    </div>
  );
};

const CompareRow: React.FC<{ label: string; a: number; b: number; dec: number }> = ({
  label,
  a,
  b,
  dec
}) => {
  const diff = b - a;
  const sign = diff > 0 ? '+' : '';
  return (
    <tr>
      <td className="py-1.5 px-2 text-slate-400">{label}</td>
      <td className="py-1.5 px-2">{a.toFixed(dec)}</td>
      <td className="py-1.5 px-2">{b.toFixed(dec)}</td>
      <td className="py-1.5 px-2 text-right text-slate-300">
        {sign}
        {diff.toFixed(dec)}
      </td>
    </tr>
  );
};
