import React, { useEffect, useRef } from 'react';
import { Crosshair, Maximize2, Minus, Plus, Target, X } from 'lucide-react';
import { SimCamera } from '../renderer/camera';
import { OverlayOptions, renderScientificOverlay } from '../renderer/overlayRenderer';
import { ParticleWebGLRenderer } from '../renderer/webglRenderer';
import { PlanetaryPhysicsEngine } from '../sim/physicsEngine';
import { CameraMode, InteractTool, ProbeReading, SimMode, VisualMode } from '../sim/types';

export interface StageStateRef {
  mode: SimMode;
  visualMode: VisualMode;
  tool: InteractTool;
  launchMass: number;
  cutaway: boolean;
  bloomIntensity: number;
  overlays: {
    axes: boolean;
    roche: boolean;
    escContour: boolean;
    trails: boolean;
    clumps: boolean;
    shock: boolean;
    glow: boolean;
  };
  replayPlaying: boolean;
  replaySpeed: number;
  panelOpen: boolean;
}

interface ViewportStageProps {
  engineRef: React.MutableRefObject<PlanetaryPhysicsEngine>;
  cameraRef: React.MutableRefObject<SimCamera>;
  stageRef: React.MutableRefObject<StageStateRef>;
  is3D: boolean;
  angle3D: 'top' | 'edge' | 'tilt';
  tool: InteractTool;
  launchMass: number;
  panelOpen: boolean;
  onCancelTool: () => void;
  onSelect3DAngle: (a: 'top' | 'edge' | 'tilt') => void;
  onCameraPreset: (m: CameraMode) => void;
  onZoomStep: (factor: number) => void;
  onDragStagedAngle: (angleDeg: number) => void;
  onCustomLaunch: (wx: number, wy: number, wz: number, wvx: number, wvy: number, wvz: number) => void;
  onBackendDetected: (name: string, isSoftware: boolean) => void;
  onFrameTick: (dtSec: number, fps: number) => void;
}

export const ViewportStage: React.FC<ViewportStageProps> = ({
  engineRef,
  cameraRef,
  stageRef,
  is3D,
  angle3D,
  tool,
  launchMass,
  panelOpen,
  onCancelTool,
  onSelect3DAngle,
  onCameraPreset,
  onZoomStep,
  onDragStagedAngle,
  onCustomLaunch,
  onBackendDetected,
  onFrameTick
}) => {
  const containerRef = useRef<HTMLDivElement | null>(null);
  const glCanvasRef = useRef<HTMLCanvasElement | null>(null);
  const overlayCanvasRef = useRef<HTMLCanvasElement | null>(null);

  const callbacksRef = useRef({
    onCustomLaunch,
    onBackendDetected,
    onFrameTick,
    onCameraPreset,
    onDragStagedAngle
  });
  callbacksRef.current = {
    onCustomLaunch,
    onBackendDetected,
    onFrameTick,
    onCameraPreset,
    onDragStagedAngle
  };

  const slingRef = useRef<OverlayOptions['sling']>({
    active: false,
    startSX: 0,
    startSY: 0,
    curSX: 0,
    curSY: 0,
    worldX: 0,
    worldY: 0,
    worldZ: 0
  });
  const slingPointerIdRef = useRef<number>(-1);
  const probeRef = useRef<ProbeReading | null>(null);
  const probePointerIdRef = useRef<number>(-1);
  const stagedDragPointerIdRef = useRef<number>(-1);

  useEffect(() => {
    const container = containerRef.current;
    const glCanvas = glCanvasRef.current;
    const overlayCanvas = overlayCanvasRef.current;
    if (!container || !glCanvas || !overlayCanvas) return;

    const webgl = new ParticleWebGLRenderer(glCanvas);
    const overlayCtx = overlayCanvas.getContext('2d');
    callbacksRef.current.onBackendDetected(webgl.backendName, webgl.isSoftwareGl);

    const fitSize = () => {
      const rect = container.getBoundingClientRect();
      const w = Math.max(120, Math.floor(rect.width));
      const h = Math.max(120, Math.floor(rect.height));
      const dpr = webgl.isSoftwareGl ? 1 : Math.min(window.devicePixelRatio || 1, 2);
      cameraRef.current.resize(w, h);
      webgl.resize(w, h);
      overlayCanvas.width = Math.floor(w * dpr);
      overlayCanvas.height = Math.floor(h * dpr);
      if (overlayCtx) {
        overlayCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
      }
    };

    fitSize();
    const ro = typeof ResizeObserver !== 'undefined' ? new ResizeObserver(fitSize) : null;
    if (ro) ro.observe(container);
    window.addEventListener('resize', fitSize);

    const pointers = new Map<number, { x: number; y: number }>();
    let lastPinchDist = 0;
    let lastPinchMidX = 0;
    let lastPinchMidY = 0;
    let lastTapMs = 0;
    let lastTapX = 0;
    let lastTapY = 0;

    const updateProbeAt = (sx: number, sy: number) => {
      const cam = cameraRef.current;
      const eng = engineRef.current;
      const world = cam.unprojectToEquatorial(sx, sy);
      const searchR = Math.max(0.45, 36 / Math.max(4, cam.getFocusPixelsPerRE()));
      probeRef.current = eng.sampleProbe(world.wx, world.wy, sx, sy, searchR);
    };

    const onPointerDown = (e: PointerEvent) => {
      if ((e.target as HTMLElement)?.closest('button, input, select, aside, nav, header')) return;
      container.setPointerCapture(e.pointerId);
      const rect = container.getBoundingClientRect();
      const sx = e.clientX - rect.left;
      const sy = e.clientY - rect.top;
      pointers.set(e.pointerId, { x: sx, y: sy });

      const curTool = stageRef.current.tool;
      const cam = cameraRef.current;
      const eng = engineRef.current;

      if (pointers.size === 1) {
        cam.velYaw = 0;
        cam.velPitch = 0;

        if (curTool === 'launch') {
          const w = cam.unprojectToEquatorial(sx, sy);
          slingPointerIdRef.current = e.pointerId;
          slingRef.current = {
            active: true,
            startSX: sx,
            startSY: sy,
            curSX: sx,
            curSY: sy,
            worldX: w.wx,
            worldY: w.wy,
            worldZ: w.wz
          };
          return;
        }

        if (curTool === 'probe') {
          probePointerIdRef.current = e.pointerId;
          updateProbeAt(sx, sy);
          return;
        }

        // Direct interactive touch-drag of staged Theia to aim impact angle θ
        if (stageRef.current.mode === 'staged' && eng.stagedBodies.length >= 2) {
          const theia = eng.stagedBodies[1];
          const tp = cam.project(theia.x, theia.y, theia.z);
          if (tp.visible) {
            const hitR = Math.max(38, theia.radius * tp.scale * 1.45);
            if (Math.hypot(sx - tp.sx, sy - tp.sy) <= hitR) {
              stagedDragPointerIdRef.current = e.pointerId;
              return;
            }
          }
        }

        const now = performance.now();
        if (now - lastTapMs < 310 && Math.hypot(sx - lastTapX, sy - lastTapY) < 36) {
          const nextMode: CameraMode = cam.mode === 'closeup' ? 'wide' : 'closeup';
          callbacksRef.current.onCameraPreset(nextMode);
          lastTapMs = 0;
          return;
        }
        lastTapMs = now;
        lastTapX = sx;
        lastTapY = sy;
      } else if (pointers.size === 2) {
        slingRef.current.active = false;
        slingPointerIdRef.current = -1;
        probePointerIdRef.current = -1;
        stagedDragPointerIdRef.current = -1;
        const pts = Array.from(pointers.values());
        lastPinchDist = Math.hypot(pts[1].x - pts[0].x, pts[1].y - pts[0].y);
        lastPinchMidX = 0.5 * (pts[0].x + pts[1].x);
        lastPinchMidY = 0.5 * (pts[0].y + pts[1].y);
      }
    };

    const onPointerMove = (e: PointerEvent) => {
      if (!pointers.has(e.pointerId)) return;
      const rect = container.getBoundingClientRect();
      const sx = e.clientX - rect.left;
      const sy = e.clientY - rect.top;
      const prev = pointers.get(e.pointerId)!;
      const dsx = sx - prev.x;
      const dsy = sy - prev.y;
      pointers.set(e.pointerId, { x: sx, y: sy });

      if (slingRef.current.active && e.pointerId === slingPointerIdRef.current) {
        slingRef.current.curSX = sx;
        slingRef.current.curSY = sy;
        return;
      }

      if (e.pointerId === probePointerIdRef.current) {
        updateProbeAt(sx, sy);
        return;
      }

      if (e.pointerId === stagedDragPointerIdRef.current) {
        const w = cameraRef.current.unprojectToEquatorial(sx, sy);
        const deg = engineRef.current.computeStagedAngleFromWorld(w.wx, w.wy);
        callbacksRef.current.onDragStagedAngle(deg);
        return;
      }

      const cam = cameraRef.current;
      if (pointers.size === 1) {
        if (cam.is3D) {
          cam.targetYaw += dsx * 0.0085;
          cam.targetPitch = Math.max(-1.52, Math.min(1.55, cam.targetPitch + dsy * 0.0085));
          cam.yaw = cam.targetYaw;
          cam.pitch = cam.targetPitch;
          cam.velYaw = dsx * 0.0035;
          cam.velPitch = dsy * 0.0035;
        } else {
          cam.panByScreenDelta(dsx, dsy);
        }
      } else if (pointers.size === 2) {
        const pts = Array.from(pointers.values());
        const dist = Math.hypot(pts[1].x - pts[0].x, pts[1].y - pts[0].y);
        const midX = 0.5 * (pts[0].x + pts[1].x);
        const midY = 0.5 * (pts[0].y + pts[1].y);
        cam.panByScreenDelta(midX - lastPinchMidX, midY - lastPinchMidY);
        if (lastPinchDist > 10 && dist > 10) {
          cam.zoomAtScreenPoint(dist / lastPinchDist, midX, midY);
        }
        lastPinchDist = dist;
        lastPinchMidX = midX;
        lastPinchMidY = midY;
      }
    };

    const onPointerUp = (e: PointerEvent) => {
      if (slingRef.current.active && e.pointerId === slingPointerIdRef.current) {
        const s = slingRef.current;
        const dx = s.startSX - s.curSX;
        const dy = s.startSY - s.curSY;
        const pullPx = Math.hypot(dx, dy);
        if (pullPx > 8) {
          const velNorm = Math.min(3.0, pullPx * 0.014);
          const cam = cameraRef.current;
          const tipW = cam.unprojectToEquatorial(s.startSX + dx, s.startSY + dy);
          const dirX = tipW.wx - s.worldX;
          const dirY = tipW.wy - s.worldY;
          const dirLen = Math.hypot(dirX, dirY) || 1;
          const vWorld = velNorm * Math.SQRT2;
          const tel = engineRef.current.telemetry;
          callbacksRef.current.onCustomLaunch(
            s.worldX,
            s.worldY,
            s.worldZ,
            tel.earthVx + (dirX / dirLen) * vWorld,
            tel.earthVy + (dirY / dirLen) * vWorld,
            tel.earthVz
          );
        }
        slingRef.current.active = false;
        slingPointerIdRef.current = -1;
      }

      if (e.pointerId === probePointerIdRef.current) probePointerIdRef.current = -1;
      if (e.pointerId === stagedDragPointerIdRef.current) stagedDragPointerIdRef.current = -1;

      pointers.delete(e.pointerId);
      if (pointers.size < 2) lastPinchDist = 0;
      try {
        container.releasePointerCapture(e.pointerId);
      } catch {
        // Ignore if capture already released
      }
    };

    const onWheel = (e: WheelEvent) => {
      if ((e.target as HTMLElement)?.closest('aside')) return;
      e.preventDefault();
      const rect = container.getBoundingClientRect();
      const sx = e.clientX - rect.left;
      const sy = e.clientY - rect.top;
      const factor = e.deltaY < 0 ? 1.14 : 1 / 1.14;
      cameraRef.current.zoomAtScreenPoint(factor, sx, sy);
    };

    container.addEventListener('pointerdown', onPointerDown);
    container.addEventListener('pointermove', onPointerMove);
    container.addEventListener('pointerup', onPointerUp);
    container.addEventListener('pointercancel', onPointerUp);
    container.addEventListener('wheel', onWheel, { passive: false });

    let rafId = 0;
    let timerId = 0;
    let disposed = false;
    let lastMs = performance.now();
    let fpsSmooth = 60;

    const frame = (now: number) => {
      if (disposed) return;
      const rawDt = Math.min(0.05, Math.max(0.001, (now - lastMs) / 1000));
      lastMs = now;
      fpsSmooth = fpsSmooth * 0.9 + (1 / rawDt) * 0.1;

      callbacksRef.current.onFrameTick(rawDt, fpsSmooth);

      const eng = engineRef.current;
      const cam = cameraRef.current;
      const st = stageRef.current;

      cam.update(rawDt, eng.telemetry, st.mode === 'staged');

      let shakeX = 0;
      let shakeY = 0;
      if (st.overlays.shock && eng.shakeMag > 0.12) {
        shakeX = (Math.random() - 0.5) * eng.shakeMag * 2;
        shakeY = (Math.random() - 0.5) * eng.shakeMag * 2;
        eng.shakeMag *= 0.86;
      } else {
        eng.shakeMag = 0;
      }

      if (st.tool !== 'probe') {
        probeRef.current = null;
      } else if (probeRef.current) {
        updateProbeAt(probeRef.current.screenX, probeRef.current.screenY);
      }

      webgl.render(eng, cam, st.visualMode, st.overlays.glow, st.cutaway, st.bloomIntensity);

      if (overlayCtx) {
        const isWide = cam.viewW >= 768;
        overlayCtx.save();
        if (shakeX !== 0 || shakeY !== 0) overlayCtx.translate(shakeX, shakeY);
        renderScientificOverlay(overlayCtx, eng, cam, {
          mode: st.mode,
          visualMode: st.visualMode,
          showAxes: st.overlays.axes,
          showRoche: st.overlays.roche,
          showEscContour: st.overlays.escContour,
          showTrails: st.overlays.trails,
          showClumps: st.overlays.clumps,
          showShock: st.overlays.shock,
          launchMass: st.launchMass,
          sling: slingRef.current,
          probe: probeRef.current,
          safeLeftPx: isWide ? 16 : 12,
          safeTopPx: cam.viewW >= 640 ? 60 : 104
        });
        overlayCtx.restore();
      }

      if (webgl.isSoftwareGl) {
        timerId = window.setTimeout(() => {
          if (!disposed) rafId = requestAnimationFrame(frame);
        }, 16);
      } else {
        rafId = requestAnimationFrame(frame);
      }
    };

    rafId = requestAnimationFrame(frame);

    return () => {
      disposed = true;
      cancelAnimationFrame(rafId);
      clearTimeout(timerId);
      if (ro) ro.disconnect();
      window.removeEventListener('resize', fitSize);
      container.removeEventListener('pointerdown', onPointerDown);
      container.removeEventListener('pointermove', onPointerMove);
      container.removeEventListener('pointerup', onPointerUp);
      container.removeEventListener('pointercancel', onPointerUp);
      container.removeEventListener('wheel', onWheel);
      webgl.dispose();
    };
  }, [engineRef, cameraRef, stageRef]);

  return (
    <div
      ref={containerRef}
      data-testid="sim-viewport"
      className={`fixed inset-0 bg-[#03050b] overflow-hidden select-none touch-none ${
        tool === 'launch' || tool === 'probe' ? 'cursor-crosshair' : 'cursor-grab active:cursor-grabbing'
      }`}
    >
      {/* Layer 1: Multi-Pass HDR WebGL2 Fluid & Bloom Canvas */}
      <canvas
        ref={glCanvasRef}
        data-testid="webgl-canvas"
        className="absolute inset-0 w-full h-full block"
      />

      {/* Layer 2: Crisp Retina Canvas2D Scientific Vector Overlay */}
      <canvas
        ref={overlayCanvasRef}
        className="absolute inset-0 w-full h-full block pointer-events-none"
      />

      {/* Active Slingshot / Probe Banner (top-center below TopBar) */}
      {(tool === 'launch' || tool === 'probe') && (
        <div className="fixed top-14 left-1/2 -translate-x-1/2 z-20 flex items-center gap-2 px-3 py-1.5 rounded-lg border border-amber-500/60 bg-[#070b14]/92 text-xs font-mono text-amber-200 shadow-lg">
          {tool === 'launch' ? (
            <>
              <Target className="w-3.5 h-3.5 text-amber-400 shrink-0" />
              <span>Slingshot ({launchMass.toFixed(2)} M⊕): pull back &amp; release</span>
            </>
          ) : (
            <>
              <Crosshair className="w-3.5 h-3.5 text-cyan-400 shrink-0" />
              <span className="text-cyan-200">Touch Probe: drag across planet or debris</span>
            </>
          )}
          <button
            type="button"
            onClick={onCancelTool}
            aria-label="Exit active tool"
            className="ml-1 p-1 rounded hover:bg-slate-800 text-slate-300"
          >
            <X className="w-3.5 h-3.5" />
          </button>
        </div>
      )}

      {/* Floating Top-Right Camera & 3D Angle Controls (100% clear of bottom Flight Recorder on all viewports) */}
      <div
        className={`fixed top-14 z-20 flex flex-col items-end gap-1.5 transition-all duration-150 ${
          panelOpen ? 'right-3 md:right-[348px]' : 'right-3'
        }`}
      >
        <div className="flex items-center gap-1 bg-[#070b14]/88 p-1 rounded-lg border border-slate-700/75">
          {is3D && (
            <>
              {(['top', 'edge', 'tilt'] as const).map((a) => (
                <button
                  key={a}
                  type="button"
                  onClick={() => onSelect3DAngle(a)}
                  aria-pressed={angle3D === a}
                  className={`min-h-[34px] px-2 rounded text-[10px] font-mono uppercase transition-colors ${
                    angle3D === a
                      ? 'bg-cyan-500/20 text-cyan-200 border border-cyan-400/60'
                      : 'text-slate-400 hover:text-slate-100 border border-transparent'
                  }`}
                >
                  {a}
                </button>
              ))}
              <span className="w-px h-5 bg-slate-700/80 mx-0.5" aria-hidden="true" />
            </>
          )}
          <button
            type="button"
            onClick={() => onZoomStep(1 / 1.32)}
            aria-label="Zoom out"
            className="min-w-[34px] min-h-[34px] inline-flex items-center justify-center rounded border border-slate-700/80 bg-slate-900/90 text-slate-200 hover:border-slate-500"
          >
            <Minus className="w-3.5 h-3.5" />
          </button>
          <button
            type="button"
            onClick={() => onZoomStep(1.32)}
            aria-label="Zoom in"
            className="min-w-[34px] min-h-[34px] inline-flex items-center justify-center rounded border border-slate-700/80 bg-slate-900/90 text-slate-200 hover:border-slate-500"
          >
            <Plus className="w-3.5 h-3.5" />
          </button>
          <button
            type="button"
            onClick={() => onCameraPreset('wide')}
            title="Wide Disk View (-50..50 R⊕)"
            className="min-h-[34px] px-2 rounded border border-slate-700/80 bg-slate-900/90 text-[10px] font-mono text-slate-200 hover:border-slate-500"
          >
            Disk
          </button>
          <button
            type="button"
            onClick={() => onCameraPreset('closeup')}
            title="Focus Impact Core"
            className="min-h-[34px] px-2 rounded border border-slate-700/80 bg-slate-900/90 text-[10px] font-mono text-slate-200 hover:border-slate-500 inline-flex items-center gap-1"
          >
            <Maximize2 className="w-3 h-3" />
            <span>Core</span>
          </button>
        </div>
      </div>
    </div>
  );
};
