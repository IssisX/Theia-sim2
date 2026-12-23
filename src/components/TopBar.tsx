import React from 'react';
import {
  PanelRight,
  Pause,
  Play,
  RotateCcw,
  SkipForward
} from 'lucide-react';
import { SimMode, TelemetryData } from '../sim/types';

interface TopBarProps {
  mode: SimMode;
  panelOpen: boolean;
  telemetry: TelemetryData;
  onTogglePlay: () => void;
  onStep: () => void;
  onReset: () => void;
  onTogglePanel: () => void;
}

export const TopBar: React.FC<TopBarProps> = ({
  mode,
  panelOpen,
  telemetry,
  onTogglePlay,
  onStep,
  onReset,
  onTogglePanel
}) => {
  const modeLabel =
    mode === 'staged'
      ? 'Staged'
      : mode === 'running'
        ? 'Live'
        : mode === 'replay'
          ? 'Replay'
          : 'Paused';

  const modeTone =
    mode === 'running'
      ? 'text-emerald-400'
      : mode === 'replay'
        ? 'text-cyan-300'
        : 'text-amber-400';

  const playLabel =
    mode === 'running' ? 'Pause' : mode === 'staged' ? 'Start Impact' : mode === 'replay' ? 'Branch Live' : 'Resume';

  return (
    <header className="fixed top-0 inset-x-0 z-30 flex items-center justify-between gap-2 px-3 h-12 bg-[#060a13]/88 border-b border-slate-800/80">
      {/* Left: Brand & quiet unboxed astrophysical telemetry stream */}
      <div className="flex items-center gap-3 min-w-0">
        <span className="text-sm sm:text-[15px] font-semibold tracking-tight text-slate-100 whitespace-nowrap shrink-0">
          Theia Impact Lab
        </span>
        <div className="hidden sm:flex items-center gap-2 font-mono text-xs text-slate-400 tabular-nums whitespace-nowrap overflow-hidden">
          <span className={modeTone}>{modeLabel}</span>
          <span aria-hidden="true">·</span>
          <span className="text-slate-200">T+{telemetry.simTimeHr.toFixed(2)}h</span>
          <span aria-hidden="true" className="hidden md:inline">·</span>
          <span className="hidden md:inline text-cyan-300">Disk {telemetry.diskMassML.toFixed(2)} M_L</span>
          <span aria-hidden="true" className="hidden lg:inline">·</span>
          <span className="hidden lg:inline text-amber-300">{Math.round(telemetry.peakTempK).toLocaleString()} K</span>
          <span aria-hidden="true" className="hidden xl:inline">·</span>
          <span className="hidden xl:inline text-emerald-400">
            ΔL {telemetry.lDriftPct >= 0 ? '+' : ''}
            {telemetry.lDriftPct.toFixed(2)}%
          </span>
        </div>
      </div>

      {/* Right: Primary Simulation Transport Actions */}
      <div className="flex items-center gap-1.5 shrink-0">
        <button
          type="button"
          onClick={onTogglePlay}
          className={`h-9 px-3 rounded-lg text-xs font-semibold inline-flex items-center gap-1.5 whitespace-nowrap transition-colors ${
            mode === 'running'
              ? 'bg-slate-800/95 border border-slate-600 text-slate-100 hover:bg-slate-700'
              : 'bg-emerald-600 hover:bg-emerald-500 text-white border border-emerald-400/50'
          }`}
        >
          {mode === 'running' ? <Pause className="w-3.5 h-3.5" /> : <Play className="w-3.5 h-3.5 fill-current" />}
          <span>{playLabel}</span>
        </button>

        <button
          type="button"
          onClick={onStep}
          aria-label="Step one physics frame"
          title="Step 1 frame (S)"
          className="hidden sm:inline-flex h-9 w-9 items-center justify-center rounded-lg border border-slate-700/80 bg-slate-900/90 text-slate-200 hover:border-slate-500 hover:bg-slate-800 transition-colors"
        >
          <SkipForward className="w-3.5 h-3.5" />
        </button>

        <button
          type="button"
          onClick={onReset}
          aria-label="Reset scenario to staged"
          title="Reset to Staged (R)"
          className="h-9 w-9 inline-flex items-center justify-center rounded-lg border border-slate-700/80 bg-slate-900/90 text-slate-200 hover:border-slate-500 hover:bg-slate-800 transition-colors"
        >
          <RotateCcw className="w-3.5 h-3.5" />
        </button>

        <button
          type="button"
          onClick={onTogglePanel}
          aria-expanded={panelOpen}
          aria-label={panelOpen ? 'Hide inspector console' : 'Open inspector console'}
          className={`h-9 px-2.5 inline-flex items-center gap-1.5 rounded-lg border text-xs font-medium whitespace-nowrap transition-colors ${
            panelOpen
              ? 'bg-cyan-500/20 border-cyan-400/70 text-cyan-200'
              : 'bg-slate-900/90 border-slate-700/80 text-slate-200 hover:border-slate-500'
          }`}
        >
          <PanelRight className="w-4 h-4" />
          <span className="hidden sm:inline">Inspector</span>
        </button>
      </div>
    </header>
  );
};
