import React, { useMemo } from 'react';
import {
  BookmarkPlus,
  ChevronLeft,
  ChevronRight,
  GitBranch,
  Layers,
  Pause,
  Play,
  Repeat
} from 'lucide-react';
import {
  PresetKey,
  ReplayBookmark,
  SCENARIO_PRESETS,
  SimMode,
  TelemetryPoint
} from '../sim/types';

interface ReplayDockProps {
  mode: SimMode;
  activePreset: PresetKey;
  cutaway: boolean;
  panelOpen: boolean;
  totalFrames: number;
  currentIdx: number;
  currentTimeHr: number;
  endTimeHr: number;
  replayPlaying: boolean;
  replaySpeed: number;
  bookmarks: ReplayBookmark[];
  history: TelemetryPoint[];
  loopStartIdx: number | null;
  loopEndIdx: number | null;
  loopEnabled: boolean;
  onSelectPreset: (preset: PresetKey) => void;
  onToggleCutaway: () => void;
  onStartImpact: () => void;
  onToggleReplayPlay: () => void;
  onSeek: (idx: number) => void;
  onStepReplay: (delta: number) => void;
  onChangeSpeed: (speed: number) => void;
  onAddBookmark: () => void;
  onJumpBookmark: (idx: number) => void;
  onSetLoopIn: () => void;
  onSetLoopOut: () => void;
  onToggleLoop: () => void;
  onBranchLive: () => void;
}

const PRESET_SHORT: Array<[PresetKey, string]> = [
  ['theia', 'Theia'],
  ['synestia', 'Synestia'],
  ['grazing', 'Hit-Run'],
  ['headon', 'Head-On'],
  ['equalmass', 'Equal'],
  ['double', 'Double']
];

export const ReplayDock: React.FC<ReplayDockProps> = ({
  mode,
  activePreset,
  cutaway,
  panelOpen,
  totalFrames,
  currentIdx,
  currentTimeHr,
  endTimeHr,
  replayPlaying,
  replaySpeed,
  bookmarks,
  history,
  loopStartIdx,
  loopEndIdx,
  loopEnabled,
  onSelectPreset,
  onToggleCutaway,
  onStartImpact,
  onToggleReplayPlay,
  onSeek,
  onStepReplay,
  onChangeSpeed,
  onAddBookmark,
  onJumpBookmark,
  onSetLoopIn,
  onSetLoopOut,
  onToggleLoop,
  onBranchLive
}) => {
  const hasRecording = totalFrames > 1;
  const canBranch =
    totalFrames > 0 &&
    (mode === 'replay' || (mode === 'paused' && currentIdx < totalFrames - 1));

  const { tempPath, diskPath } = useMemo(() => {
    if (history.length < 2) return { tempPath: '', diskPath: '' };
    const maxT = Math.max(4500, ...history.map((p) => p.peakTempK));
    const maxD = Math.max(1.5, ...history.map((p) => p.diskMassML));
    const denom = history.length - 1;
    const tPts: string[] = [];
    const dPts: string[] = [];
    for (let i = 0; i < history.length; i++) {
      const x = (i / denom) * 100;
      const yt = 26 - (history[i].peakTempK / maxT) * 23;
      const yd = 26 - (history[i].diskMassML / maxD) * 23;
      tPts.push(`${x.toFixed(2)},${yt.toFixed(2)}`);
      dPts.push(`${x.toFixed(2)},${yd.toFixed(2)}`);
    }
    return { tempPath: tPts.join(' '), diskPath: dPts.join(' ') };
  }, [history]);

  const denom = Math.max(1, totalFrames - 1);
  const cursorPct = (Math.min(denom, Math.max(0, currentIdx)) / denom) * 100;
  const loopLeftPct = loopStartIdx !== null ? (loopStartIdx / denom) * 100 : 0;
  const loopRightPct = loopEndIdx !== null ? (loopEndIdx / denom) * 100 : 100;

  const handleChartPointer = (e: React.PointerEvent<HTMLDivElement>) => {
    if (!hasRecording) return;
    const rect = e.currentTarget.getBoundingClientRect();
    const frac = Math.max(0, Math.min(1, (e.clientX - rect.left) / Math.max(1, rect.width)));
    onSeek(Math.round(frac * (totalFrames - 1)));
  };

  // Clean non-overlapping bounds: leaves bottom-left scale bar clear on desktop and fits cleanly next to Inspector on Fold 6 (840px)
  const horizontalBounds = panelOpen
    ? 'left-2 right-2 md:left-[16px] md:right-[348px] lg:left-[180px] lg:right-[356px]'
    : 'left-2 right-2 md:left-[172px] md:right-[84px] lg:left-[210px] lg:right-[210px]';

  // Staged Launch Deck (before recording starts)
  if (mode === 'staged' && !hasRecording) {
    return (
      <section
        aria-label="Staged mission launch bar"
        className={`fixed bottom-[56px] md:bottom-4 z-20 mx-auto max-w-[720px] ${horizontalBounds}`}
      >
        <div className="bg-[#070b14]/92 border border-slate-700/75 rounded-xl px-2.5 py-2 flex flex-col gap-2 shadow-2xl">
          <div className="flex items-center justify-between gap-2">
            {/* One-tap Scenario Presets */}
            <div className="flex items-center gap-1 overflow-x-auto no-scrollbar">
              {PRESET_SHORT.map(([key, label]) => {
                const active = activePreset === key;
                return (
                  <button
                    key={key}
                    type="button"
                    onClick={() => onSelectPreset(key)}
                    aria-pressed={active}
                    title={SCENARIO_PRESETS[key].name}
                    className={`min-h-[36px] px-2.5 rounded-lg text-xs font-medium whitespace-nowrap shrink-0 transition-colors border ${
                      active
                        ? 'bg-cyan-500/20 border-cyan-400/70 text-cyan-200'
                        : 'bg-slate-900/80 border-slate-800 text-slate-300 hover:border-slate-600'
                    }`}
                  >
                    {label}
                  </button>
                );
              })}
            </div>

            <div className="flex items-center gap-1.5 shrink-0">
              <button
                type="button"
                onClick={onToggleCutaway}
                aria-pressed={cutaway}
                title="Toggle 3D Core Cutaway X-Ray Slice"
                className={`hidden sm:inline-flex min-h-[38px] px-2.5 rounded-lg border text-xs font-medium items-center gap-1.5 whitespace-nowrap transition-colors ${
                  cutaway
                    ? 'bg-cyan-500/20 border-cyan-400/70 text-cyan-200'
                    : 'bg-slate-900/90 border-slate-700 text-slate-300 hover:border-slate-500'
                }`}
              >
                <Layers className="w-3.5 h-3.5" />
                <span>Cutaway</span>
              </button>

              <button
                type="button"
                onClick={onStartImpact}
                className="min-h-[38px] px-3.5 rounded-lg bg-emerald-600 hover:bg-emerald-500 text-white text-xs font-semibold inline-flex items-center gap-1.5 whitespace-nowrap transition-colors"
              >
                <Play className="w-3.5 h-3.5 fill-current" />
                <span>Start Impact</span>
              </button>
            </div>
          </div>
        </div>
      </section>
    );
  }

  // Interactive Flight Recorder & Telemetry Scrubber Dock
  return (
    <section
      aria-label="Experiment replay timeline"
      className={`fixed bottom-[56px] md:bottom-4 z-20 mx-auto max-w-[740px] ${horizontalBounds}`}
    >
      <div className="bg-[#070b14]/92 border border-slate-700/75 rounded-xl px-2.5 py-2 flex flex-col gap-1.5 shadow-2xl">
        {/* Top Transport Row */}
        <div className="flex items-center justify-between gap-2 flex-wrap">
          <div className="flex items-center gap-1">
            <button
              type="button"
              disabled={!hasRecording}
              onClick={() => onStepReplay(-1)}
              aria-label="Previous replay frame"
              className="h-8 w-8 inline-flex items-center justify-center rounded-lg border border-slate-700/80 bg-slate-900/90 text-slate-200 hover:border-slate-500 disabled:opacity-40"
            >
              <ChevronLeft className="w-4 h-4" />
            </button>

            <button
              type="button"
              disabled={!hasRecording}
              onClick={onToggleReplayPlay}
              className={`h-8 px-2.5 inline-flex items-center gap-1 rounded-lg border text-xs font-mono font-semibold whitespace-nowrap disabled:opacity-40 ${
                replayPlaying
                  ? 'bg-cyan-500/20 border-cyan-400 text-cyan-200'
                  : 'bg-slate-900/90 border-slate-700/80 text-slate-200 hover:border-slate-500'
              }`}
            >
              {replayPlaying ? <Pause className="w-3.5 h-3.5" /> : <Play className="w-3.5 h-3.5" />}
              <span>Replay</span>
            </button>

            <button
              type="button"
              disabled={!hasRecording}
              onClick={() => onStepReplay(1)}
              aria-label="Next replay frame"
              className="h-8 w-8 inline-flex items-center justify-center rounded-lg border border-slate-700/80 bg-slate-900/90 text-slate-200 hover:border-slate-500 disabled:opacity-40"
            >
              <ChevronRight className="w-4 h-4" />
            </button>

            <select
              aria-label="Replay playback speed"
              value={replaySpeed}
              onChange={(e) => onChangeSpeed(parseFloat(e.target.value))}
              className="h-8 px-1.5 rounded-lg border border-slate-700/80 bg-slate-900/90 text-slate-200 font-mono text-xs"
            >
              <option value={0.1}>0.1×</option>
              <option value={0.25}>0.25×</option>
              <option value={0.5}>0.5×</option>
              <option value={1}>1×</option>
              <option value={2}>2×</option>
              <option value={4}>4×</option>
            </select>

            <span className="font-mono text-[11px] text-cyan-300 tabular-nums whitespace-nowrap ml-1">
              {currentTimeHr.toFixed(2)}h / {endTimeHr.toFixed(2)}h
            </span>
          </div>

          <div className="flex items-center gap-1">
            <div className="hidden sm:flex items-center gap-1">
              <button
                type="button"
                disabled={!hasRecording}
                onClick={onSetLoopIn}
                title="Set loop start (A)"
                className="h-8 px-2 rounded-lg border border-slate-700/80 bg-slate-900/90 text-[11px] font-mono text-slate-300 hover:border-slate-500 disabled:opacity-40"
              >
                In
              </button>
              <button
                type="button"
                disabled={!hasRecording}
                onClick={onSetLoopOut}
                title="Set loop end (B)"
                className="h-8 px-2 rounded-lg border border-slate-700/80 bg-slate-900/90 text-[11px] font-mono text-slate-300 hover:border-slate-500 disabled:opacity-40"
              >
                Out
              </button>
              <button
                type="button"
                disabled={!hasRecording || loopStartIdx === null || loopEndIdx === null}
                onClick={onToggleLoop}
                aria-pressed={loopEnabled}
                title="Toggle A-B loop"
                className={`h-8 px-2 rounded-lg border text-[11px] font-mono inline-flex items-center gap-1 disabled:opacity-40 ${
                  loopEnabled
                    ? 'bg-cyan-500/20 border-cyan-400 text-cyan-200'
                    : 'bg-slate-900/90 border-slate-700/80 text-slate-300 hover:border-slate-500'
                }`}
              >
                <Repeat className="w-3 h-3" />
                <span>A-B</span>
              </button>
            </div>

            <button
              type="button"
              disabled={totalFrames === 0}
              onClick={onAddBookmark}
              title="Bookmark current frame"
              className="h-8 px-2 rounded-lg border border-slate-700/80 bg-slate-900/90 text-xs font-medium text-slate-200 hover:border-slate-500 inline-flex items-center gap-1 disabled:opacity-40 whitespace-nowrap"
            >
              <BookmarkPlus className="w-3.5 h-3.5 text-cyan-400" />
              <span className="hidden sm:inline">Mark</span>
            </button>

            <button
              type="button"
              disabled={!canBranch}
              onClick={onBranchLive}
              title="Resume live physics from this scrubbed frame"
              className="h-8 px-2.5 rounded-lg border border-amber-500/70 bg-amber-500/15 text-amber-200 hover:bg-amber-500/25 text-xs font-semibold inline-flex items-center gap-1 disabled:opacity-35 whitespace-nowrap"
            >
              <GitBranch className="w-3.5 h-3.5" />
              <span>Branch Here</span>
            </button>
          </div>
        </div>

        {/* Interactive Telemetry Sparkline + Scrubber Track */}
        <div className="relative flex flex-col">
          <div
            onPointerDown={handleChartPointer}
            onPointerMove={(e) => {
              if (e.buttons === 1) handleChartPointer(e);
            }}
            className="relative h-6 w-full bg-[#04070e] border border-slate-800 rounded-t overflow-hidden cursor-ew-resize select-none"
          >
            {loopEnabled && loopStartIdx !== null && loopEndIdx !== null && loopEndIdx > loopStartIdx && (
              <div
                className="absolute top-0 bottom-0 bg-cyan-500/15 border-x border-cyan-400/60 pointer-events-none"
                style={{
                  left: `${loopLeftPct}%`,
                  width: `${Math.max(1, loopRightPct - loopLeftPct)}%`
                }}
              />
            )}

            <svg
              viewBox="0 0 100 28"
              preserveAspectRatio="none"
              className="w-full h-full block pointer-events-none"
              aria-hidden="true"
            >
              {tempPath && (
                <polyline
                  fill="none"
                  stroke="#f59e0b"
                  strokeWidth="1.35"
                  vectorEffect="non-scaling-stroke"
                  points={tempPath}
                />
              )}
              {diskPath && (
                <polyline
                  fill="none"
                  stroke="#22d3ee"
                  strokeWidth="1.35"
                  vectorEffect="non-scaling-stroke"
                  points={diskPath}
                />
              )}
            </svg>

            {bookmarks.map((bm) => {
              const pct = (bm.idx / denom) * 100;
              const col =
                bm.kind === 'impact'
                  ? 'bg-amber-400'
                  : bm.kind === 'reimpact'
                    ? 'bg-rose-400'
                    : bm.kind === 'moon'
                      ? 'bg-emerald-400'
                      : 'bg-cyan-300';
              return (
                <span
                  key={bm.id}
                  className={`absolute top-0 bottom-0 w-[2px] ${col} pointer-events-none`}
                  style={{ left: `${pct}%` }}
                />
              );
            })}

            {hasRecording && (
              <span
                className="absolute top-0 bottom-0 w-[2px] bg-white pointer-events-none"
                style={{ left: `${cursorPct}%` }}
              />
            )}

            <div className="absolute top-0.5 right-1.5 flex items-center gap-2 font-mono text-[9px] text-slate-400 pointer-events-none">
              <span className="text-amber-400">T_pk</span>
              <span className="text-cyan-300">M_disk</span>
            </div>
          </div>

          <input
            type="range"
            aria-label="Replay frame scrubber"
            min={0}
            max={Math.max(0, totalFrames - 1)}
            step={1}
            value={Math.min(Math.max(0, totalFrames - 1), currentIdx)}
            disabled={!hasRecording}
            onChange={(e) => onSeek(parseInt(e.target.value, 10) || 0)}
            className="sim-range -mt-1.5"
          />
        </div>

        {/* Event Bookmark Jump Strip */}
        {bookmarks.length > 0 && (
          <div className="flex items-center gap-1.5 overflow-x-auto no-scrollbar">
            {bookmarks.map((bm) => {
              const tone =
                bm.kind === 'impact'
                  ? 'border-amber-500/60 text-amber-200 bg-amber-500/10'
                  : bm.kind === 'reimpact'
                    ? 'border-rose-500/60 text-rose-200 bg-rose-500/10'
                    : bm.kind === 'moon'
                      ? 'border-emerald-500/60 text-emerald-200 bg-emerald-500/10'
                      : 'border-cyan-500/50 text-cyan-200 bg-cyan-500/10';
              return (
                <button
                  key={bm.id}
                  type="button"
                  onClick={() => onJumpBookmark(bm.idx)}
                  className={`h-6 px-2 rounded border font-mono text-[10px] whitespace-nowrap shrink-0 transition-colors hover:brightness-125 ${tone}`}
                >
                  {bm.label} · {bm.timeHr.toFixed(2)}h
                </button>
              );
            })}
          </div>
        )}
      </div>
    </section>
  );
};
