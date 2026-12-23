import React from 'react';
import { Minus, Plus } from 'lucide-react';

interface PrecisionSliderProps {
  id: string;
  label: string;
  value: number;
  min: number;
  max: number;
  step: number;
  displayValue: string;
  onChange: (value: number) => void;
  onCommit?: (value: number) => void;
}

export const PrecisionSlider: React.FC<PrecisionSliderProps> = ({
  id,
  label,
  value,
  min,
  max,
  step,
  displayValue,
  onChange,
  onCommit
}) => {
  const clamp = (v: number) => {
    const decimals = step < 1 ? String(step).split('.')[1]?.length || 2 : 0;
    const clamped = Math.max(min, Math.min(max, v));
    return Number(clamped.toFixed(decimals));
  };

  const nudge = (dir: -1 | 1) => {
    const next = clamp(value + dir * step);
    onChange(next);
    if (onCommit) onCommit(next);
  };

  return (
    <div className="flex flex-col gap-1">
      <div className="flex items-baseline justify-between gap-2">
        <label htmlFor={id} className="text-xs font-medium text-slate-300 truncate">
          {label}
        </label>
        <span className="font-mono text-xs font-semibold text-cyan-300 tabular-nums shrink-0">
          {displayValue}
        </span>
      </div>
      <div className="flex items-center gap-1.5">
        <button
          type="button"
          onClick={() => nudge(-1)}
          aria-label={`Decrease ${label}`}
          className="min-w-[34px] min-h-[34px] sm:min-w-[36px] sm:min-h-[36px] flex items-center justify-center rounded border border-slate-700 bg-slate-900 text-slate-300 hover:border-slate-500 hover:text-white active:bg-slate-800 transition-colors shrink-0"
        >
          <Minus className="w-3.5 h-3.5" />
        </button>
        <input
          id={id}
          type="range"
          min={min}
          max={max}
          step={step}
          value={value}
          onChange={(e) => onChange(parseFloat(e.target.value))}
          onPointerUp={(e) => onCommit?.(parseFloat((e.target as HTMLInputElement).value))}
          onKeyUp={(e) => onCommit?.(parseFloat((e.target as HTMLInputElement).value))}
          className="sim-range flex-1 min-w-0"
        />
        <button
          type="button"
          onClick={() => nudge(1)}
          aria-label={`Increase ${label}`}
          className="min-w-[34px] min-h-[34px] sm:min-w-[36px] sm:min-h-[36px] flex items-center justify-center rounded border border-slate-700 bg-slate-900 text-slate-300 hover:border-slate-500 hover:text-white active:bg-slate-800 transition-colors shrink-0"
        >
          <Plus className="w-3.5 h-3.5" />
        </button>
      </div>
    </div>
  );
};
