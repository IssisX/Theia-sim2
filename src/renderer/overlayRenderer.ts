import {
  computeKeplerOrbit3D,
  EJECTA_TRAIL_COUNT,
  integratePreviewArcs,
  PlanetaryPhysicsEngine,
  TRAIL_LEN
} from '../sim/physicsEngine';
import {
  G_CONST,
  ProbeReading,
  ROCHE_LIMIT_RE,
  SimMode,
  V_ESC_KM_S,
  VisualMode
} from '../sim/types';
import { SimCamera } from './camera';

export interface OverlayOptions {
  mode: SimMode;
  visualMode: VisualMode;
  showAxes: boolean;
  showRoche: boolean;
  showEscContour: boolean;
  showTrails: boolean;
  showClumps: boolean;
  showShock: boolean;
  launchMass: number;
  sling: {
    active: boolean;
    startSX: number;
    startSY: number;
    curSX: number;
    curSY: number;
    worldX: number;
    worldY: number;
    worldZ: number;
  };
  probe: ProbeReading | null;
  safeLeftPx?: number;
  safeTopPx?: number;
  draggingStaged?: boolean;
}

const COLORBAR_SPECS: Record<
  VisualMode,
  { title: string; stops: string[]; labels: [string, string, string] }
> = {
  thermal: {
    title: 'Thermal / Core',
    stops: ['#38425c', '#ae1714', '#fa5712', '#ffcc3d', '#fffbe6'],
    labels: ['400 K', '4,500 K', '14,000+ K']
  },
  energy: {
    title: 'Energy Transfer',
    stops: ['#0f172a', '#06b6d4', '#10b981', '#f59e0b', '#f43f5e'],
    labels: ['Wave', 'Shear', 'Mach Shock']
  },
  temperature: {
    title: 'Blackbody Temp',
    stops: ['#38425c', '#ae1714', '#fa5712', '#ffcc3d', '#fffbe6'],
    labels: ['400 K', '3,500 K', '9,000 K']
  },
  density: {
    title: 'Density (g/cm³)',
    stops: ['#142461', '#1285ad', '#3dd18f', '#fac72e', '#fffbe0'],
    labels: ['0.5', '6.5', '13.5+']
  },
  velocity: {
    title: 'Rel. Speed (v_esc)',
    stops: ['#265ce0', '#05d1f0', '#47e07a', '#fac21f', '#f5383d'],
    labels: ['0.0', '0.65', '1.30+']
  },
  phase: {
    title: 'Phase State',
    stops: ['#3dade5', '#3dade5', '#fa751a', '#fa751a', '#fce040'],
    labels: ['Solid', 'Molten', 'Vapor']
  }
};

/**
 * Renders crisp Retina scientific instrumentation overlays on a transparent Canvas2D layer
 * aligned sub-pixel to the WebGL2 particle stage in both 2D and 3D modes.
 */
export function renderScientificOverlay(
  ctx: CanvasRenderingContext2D,
  engine: PlanetaryPhysicsEngine,
  camera: SimCamera,
  opts: OverlayOptions
): void {
  const viewW = camera.viewW;
  const viewH = camera.viewH;
  ctx.clearRect(0, 0, viewW, viewH);

  const tel = engine.telemetry;
  const pxPerRE = camera.getFocusPixelsPerRE();

  // 1. Coordinate Grid (-50..50 R⊕ equatorial reference plane)
  if (opts.showAxes) {
    drawCoordinateGrid(ctx, camera, pxPerRE);
  }

  // 2. Escape Velocity Contour Ring
  if (opts.showEscContour && opts.mode !== 'staged') {
    drawEquatorialCircle(
      ctx,
      camera,
      tel.earthX,
      tel.earthY,
      tel.earthZ,
      tel.escRadiusAvg,
      'rgba(245, 158, 11, 0.30)',
      [3, 6],
      `v_esc ${tel.escRadiusAvg.toFixed(1)} R⊕`,
      'rgba(245, 158, 11, 0.72)'
    );
  }

  // 3. Roche Limit Ring (2.9 R⊕)
  if (opts.showRoche) {
    drawEquatorialCircle(
      ctx,
      camera,
      tel.earthX,
      tel.earthY,
      tel.earthZ,
      ROCHE_LIMIT_RE,
      'rgba(34, 211, 238, 0.45)',
      [6, 5],
      'ROCHE 2.9 R⊕',
      'rgba(34, 211, 238, 0.88)'
    );
  }

  // 4. Persistent Orbital Trail Ribbons
  if (opts.showTrails && engine.trailCount > 1) {
    drawTrails(ctx, engine, camera);
  }

  // 5. Staged Trajectory Previews & Impact Parameter b
  if (opts.mode === 'staged' && engine.stagedBodies.length >= 2) {
    drawStagedPreview(ctx, engine, camera, pxPerRE);
  }

  // 6. Clump Markers & Projected Keplerian Orbital Ellipses
  if (opts.showClumps && opts.mode !== 'staged') {
    drawClumpsAndOrbits(ctx, engine, camera);
  }

  // 7. Expanding Shockwaves & Subtle Impact Flash
  if (opts.showShock) {
    drawShockwaves(ctx, engine, camera, viewW, viewH);
  }

  // 8. Touch Slingshot Aiming Arc & HUD (finger-offset so thumb never hides metrics)
  if (opts.sling.active) {
    drawSlingshotPreview(ctx, engine, camera, opts.sling, opts.launchMass);
  }

  // 9. Touch Crosshair Probe Reticle & Live Field Card
  if (opts.probe) {
    drawTouchProbe(ctx, opts.probe, viewW, viewH);
  }

  // 10. Dynamic R⊕ Scale Bar & Active Channel Colorbar (placed in open top-left sky zone)
  drawScaleAndColorbar(
    ctx,
    pxPerRE,
    opts.visualMode,
    viewW,
    opts.safeLeftPx ?? 14,
    opts.safeTopPx ?? 60
  );
}

function drawCoordinateGrid(
  ctx: CanvasRenderingContext2D,
  camera: SimCamera,
  pxPerRE: number
): void {
  const bound = 50;
  const step = pxPerRE > 34 ? 2 : pxPerRE > 16 ? 5 : pxPerRE > 7 ? 10 : 25;

  ctx.save();
  ctx.strokeStyle = 'rgba(148, 163, 184, 0.11)';
  ctx.lineWidth = 1;
  ctx.beginPath();

  for (let g = -bound; g <= bound; g += step) {
    const a1 = camera.project(g, -bound, 0);
    const a2 = camera.project(g, bound, 0);
    if (a1.visible && a2.visible) {
      ctx.moveTo(a1.sx, a1.sy);
      ctx.lineTo(a2.sx, a2.sy);
    }
    const b1 = camera.project(-bound, g, 0);
    const b2 = camera.project(bound, g, 0);
    if (b1.visible && b2.visible) {
      ctx.moveTo(b1.sx, b1.sy);
      ctx.lineTo(b2.sx, b2.sy);
    }
  }
  ctx.stroke();

  // Origin crosshairs
  const ox0 = camera.project(-bound, 0, 0);
  const ox1 = camera.project(bound, 0, 0);
  const oy0 = camera.project(0, -bound, 0);
  const oy1 = camera.project(0, bound, 0);
  ctx.strokeStyle = 'rgba(34, 211, 238, 0.18)';
  ctx.beginPath();
  if (ox0.visible && ox1.visible) {
    ctx.moveTo(ox0.sx, ox0.sy);
    ctx.lineTo(ox1.sx, ox1.sy);
  }
  if (oy0.visible && oy1.visible) {
    ctx.moveTo(oy0.sx, oy0.sy);
    ctx.lineTo(oy1.sx, oy1.sy);
  }
  ctx.stroke();

  // Outer simulation boundary box (-50..50 R⊕)
  const c0 = camera.project(-bound, -bound, 0);
  const c1 = camera.project(bound, -bound, 0);
  const c2 = camera.project(bound, bound, 0);
  const c3 = camera.project(-bound, bound, 0);
  if (c0.visible && c1.visible && c2.visible && c3.visible) {
    ctx.strokeStyle = 'rgba(56, 189, 248, 0.35)';
    ctx.lineWidth = 1.1;
    ctx.beginPath();
    ctx.moveTo(c0.sx, c0.sy);
    ctx.lineTo(c1.sx, c1.sy);
    ctx.lineTo(c2.sx, c2.sy);
    ctx.lineTo(c3.sx, c3.sy);
    ctx.closePath();
    ctx.stroke();
  }
  ctx.restore();
}

function drawEquatorialCircle(
  ctx: CanvasRenderingContext2D,
  camera: SimCamera,
  cx: number,
  cy: number,
  cz: number,
  radius: number,
  stroke: string,
  dash: number[],
  label: string,
  labelColor: string
): void {
  const segs = 72;
  ctx.save();
  ctx.strokeStyle = stroke;
  ctx.lineWidth = 1.15;
  ctx.setLineDash(dash);
  ctx.beginPath();
  let started = false;
  for (let i = 0; i <= segs; i++) {
    const ang = (i / segs) * Math.PI * 2;
    const p = camera.project(cx + Math.cos(ang) * radius, cy + Math.sin(ang) * radius, cz);
    if (!p.visible) continue;
    if (!started) {
      ctx.moveTo(p.sx, p.sy);
      started = true;
    } else {
      ctx.lineTo(p.sx, p.sy);
    }
  }
  ctx.stroke();
  ctx.setLineDash([]);

  const lp = camera.project(cx + radius * 0.707, cy + radius * 0.707, cz);
  const center = camera.project(cx, cy, cz);
  if (lp.visible && center.visible && Math.hypot(lp.sx - center.sx, lp.sy - center.sy) > 36) {
    ctx.font = '600 10px "JetBrains Mono", ui-monospace, monospace';
    const tw = ctx.measureText(label).width;
    ctx.fillStyle = 'rgba(6, 9, 17, 0.85)';
    ctx.fillRect(lp.sx - 2, lp.sy - 13, tw + 6, 14);
    ctx.fillStyle = labelColor;
    ctx.textAlign = 'left';
    ctx.textBaseline = 'bottom';
    ctx.fillText(label, lp.sx + 1, lp.sy - 1);
  }
  ctx.restore();
}

function drawTrails(
  ctx: CanvasRenderingContext2D,
  engine: PlanetaryPhysicsEngine,
  camera: SimCamera
): void {
  const count = engine.trailCount;
  const head = engine.trailHead;

  const drawRibbon = (
    tx: Float32Array,
    ty: Float32Array,
    tz: Float32Array,
    color: string,
    width: number
  ) => {
    ctx.strokeStyle = color;
    ctx.lineWidth = width;
    ctx.beginPath();
    let started = false;
    for (let t = 0; t < count; t++) {
      const idx = (head - count + t + TRAIL_LEN) % TRAIL_LEN;
      const p = camera.project(tx[idx], ty[idx], tz[idx]);
      if (!p.visible) continue;
      if (!started) {
        ctx.moveTo(p.sx, p.sy);
        started = true;
      } else {
        ctx.lineTo(p.sx, p.sy);
      }
    }
    ctx.stroke();
  };

  ctx.save();
  for (let k = 0; k < EJECTA_TRAIL_COUNT; k++) {
    drawRibbon(
      engine.ejectaTrailX[k],
      engine.ejectaTrailY[k],
      engine.ejectaTrailZ[k],
      'rgba(253, 224, 71, 0.22)',
      1.0
    );
  }
  drawRibbon(engine.earthTrailX, engine.earthTrailY, engine.earthTrailZ, 'rgba(56, 189, 248, 0.45)', 1.4);
  drawRibbon(engine.clumpTrailX, engine.clumpTrailY, engine.clumpTrailZ, 'rgba(250, 204, 21, 0.65)', 1.5);
  ctx.restore();
}

function drawStagedPreview(
  ctx: CanvasRenderingContext2D,
  engine: PlanetaryPhysicsEngine,
  camera: SimCamera,
  pxPerRE: number
): void {
  const bodies = engine.stagedBodies;
  const arcs = integratePreviewArcs(bodies, 180, 0.03);

  ctx.save();
  // Predicted gravitational approach arcs
  for (let i = 0; i < arcs.length; i++) {
    const a = arcs[i];
    ctx.strokeStyle = a.color;
    ctx.globalAlpha = i === 0 ? 0.55 : 0.88;
    ctx.lineWidth = i === 0 ? 1.2 : 1.85;
    ctx.setLineDash([6, 4]);
    ctx.beginPath();
    let started = false;
    for (let k = 0; k < a.pts.length; k++) {
      const p = camera.project(a.pts[k][0], a.pts[k][1], a.pts[k][2]);
      if (!p.visible) continue;
      if (!started) {
        ctx.moveTo(p.sx, p.sy);
        started = true;
      } else {
        ctx.lineTo(p.sx, p.sy);
      }
    }
    ctx.stroke();
  }
  ctx.setLineDash([]);
  ctx.globalAlpha = 1;

  // Impact parameter b dimension guide (in 2D mode for clearest reading)
  const eB = bodies[0];
  const tB = bodies[1];
  const ep = camera.project(eB.x, eB.y, eB.z);
  const tp = camera.project(tB.x, tB.y, tB.z);
  if (!camera.is3D && ep.visible && tp.visible) {
    ctx.strokeStyle = 'rgba(245, 158, 11, 0.45)';
    ctx.lineWidth = 1;
    ctx.setLineDash([3, 3]);
    ctx.beginPath();
    ctx.moveTo(ep.sx, ep.sy);
    ctx.lineTo(ep.sx, tp.sy);
    ctx.lineTo(tp.sx, tp.sy);
    ctx.stroke();
    ctx.setLineDash([]);

    const bRe = Math.abs(tB.y - eB.y);
    const bTxt = `b = ${bRe.toFixed(2)} R⊕`;
    ctx.font = '600 10.5px "JetBrains Mono", ui-monospace, monospace';
    const tw = ctx.measureText(bTxt).width;
    const lx = ep.sx - eB.radius * pxPerRE - 14;
    const ly = 0.5 * (ep.sy + tp.sy);
    ctx.fillStyle = 'rgba(6, 9, 17, 0.90)';
    ctx.fillRect(lx - tw - 8, ly - 9, tw + 10, 17);
    ctx.fillStyle = '#fbbf24';
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    ctx.fillText(bTxt, lx - 3, ly);
  }

  // Velocity arrows and body labels
  ctx.font = '600 10px "JetBrains Mono", ui-monospace, monospace';
  for (let i = 0; i < bodies.length; i++) {
    const b = bodies[i];
    const p0 = camera.project(b.x, b.y, b.z);
    if (!p0.visible) continue;

    const vMag = Math.hypot(b.vx, b.vy, b.vz);
    if (vMag > 0.05) {
      const p1 = camera.project(b.x + b.vx * 0.85, b.y + b.vy * 0.85, b.z + b.vz * 0.85);
      if (p1.visible) {
        ctx.strokeStyle = b.color;
        ctx.lineWidth = 2;
        ctx.beginPath();
        ctx.moveTo(p0.sx, p0.sy);
        ctx.lineTo(p1.sx, p1.sy);
        ctx.stroke();

        const ang = Math.atan2(p1.sy - p0.sy, p1.sx - p0.sx);
        ctx.fillStyle = b.color;
        ctx.beginPath();
        ctx.moveTo(p1.sx, p1.sy);
        ctx.lineTo(p1.sx - 8 * Math.cos(ang - 0.45), p1.sy - 8 * Math.sin(ang - 0.45));
        ctx.lineTo(p1.sx - 8 * Math.cos(ang + 0.45), p1.sy - 8 * Math.sin(ang + 0.45));
        ctx.closePath();
        ctx.fill();
      }
    }

    // Subtle interactive drag ring around staged Theia so touch users know they can drag to aim
    if (i === 1) {
      const dragR = Math.max(18, b.radius * p0.scale * 1.24);
      ctx.strokeStyle = 'rgba(251, 191, 36, 0.52)';
      ctx.lineWidth = 1.2;
      ctx.setLineDash([4, 4]);
      ctx.beginPath();
      ctx.arc(p0.sx, p0.sy, dragR, 0, Math.PI * 2);
      ctx.stroke();
      ctx.setLineDash([]);
    }

    const lbl = i === 1 ? `${b.label} · ${b.mass.toFixed(2)} M⊕ (drag θ)` : `${b.label} · ${b.mass.toFixed(2)} M⊕`;
    const tw = ctx.measureText(lbl).width;
    const ly = p0.sy - Math.max(22, b.radius * p0.scale * 1.28) - 10;
    ctx.fillStyle = 'rgba(5, 8, 16, 0.82)';
    ctx.fillRect(p0.sx - tw * 0.5 - 5, ly - 8, tw + 10, 16);
    ctx.fillStyle = b.color;
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.fillText(lbl, p0.sx, ly);
  }
  ctx.restore();
}

function drawClumpsAndOrbits(
  ctx: CanvasRenderingContext2D,
  engine: PlanetaryPhysicsEngine,
  camera: SimCamera
): void {
  const tel = engine.telemetry;
  ctx.save();
  ctx.font = '600 10px "JetBrains Mono", ui-monospace, monospace';

  // Primary Earth remnant marker
  const ep = camera.project(tel.earthX, tel.earthY, tel.earthZ);
  if (ep.visible) {
    const er = Math.max(12, tel.earthR * ep.scale * 1.06);
    ctx.strokeStyle = 'rgba(226, 232, 240, 0.30)';
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.arc(ep.sx, ep.sy, er, 0, Math.PI * 2);
    ctx.stroke();
    ctx.fillStyle = 'rgba(226, 232, 240, 0.72)';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'bottom';
    ctx.fillText(`EARTH ${tel.earthMass.toFixed(2)} M⊕`, ep.sx - er, ep.sy - er - 4);
  }

  for (let i = 0; i < tel.clumps.length; i++) {
    const c = tel.clumps[i];
    const col = c.kind === 'moon' ? '#4ade80' : c.kind === 'escaping' ? '#f87171' : '#facc15';

    // Draw Keplerian orbital ellipse for bound Moon-seeds & clumps
    if (c.bound && Number.isFinite(c.a) && c.a > 0.5 && c.a < 45 && c.e < 0.94) {
      const semiMinor = c.a * Math.sqrt(1 - c.e * c.e);
      const cosW = Math.cos(c.argPeriapsis);
      const sinW = Math.sin(c.argPeriapsis);
      ctx.strokeStyle = c.kind === 'moon' ? 'rgba(74, 222, 128, 0.36)' : 'rgba(250, 204, 21, 0.28)';
      ctx.lineWidth = 1.1;
      ctx.setLineDash([4, 4]);
      ctx.beginPath();
      let started = false;
      for (let s = 0; s <= 64; s++) {
        const E = (s / 64) * Math.PI * 2;
        const ox = c.a * (Math.cos(E) - c.e);
        const oy = semiMinor * Math.sin(E);
        const wx = tel.earthX + ox * cosW - oy * sinW;
        const wy = tel.earthY + ox * sinW + oy * cosW;
        const p = camera.project(wx, wy, tel.earthZ);
        if (!p.visible) continue;
        if (!started) {
          ctx.moveTo(p.sx, p.sy);
          started = true;
        } else {
          ctx.lineTo(p.sx, p.sy);
        }
      }
      ctx.stroke();
      ctx.setLineDash([]);
    }

    const cp = camera.project(c.x, c.y, c.z);
    if (!cp.visible) continue;
    const boxR = Math.max(8, Math.min(36, c.radius * cp.scale * 1.2));
    ctx.strokeStyle = col;
    ctx.lineWidth = 1.3;
    ctx.strokeRect(cp.sx - boxR, cp.sy - boxR, boxR * 2, boxR * 2);

    const lbl = `${c.label} · ${c.massML.toFixed(2)} M_L`;
    const tw = ctx.measureText(lbl).width;
    ctx.fillStyle = 'rgba(6, 9, 17, 0.88)';
    ctx.fillRect(cp.sx - boxR, cp.sy - boxR - 15, tw + 6, 14);
    ctx.fillStyle = col;
    ctx.textAlign = 'left';
    ctx.textBaseline = 'bottom';
    ctx.fillText(lbl, cp.sx - boxR + 3, cp.sy - boxR - 2);
  }
  ctx.restore();
}

function drawShockwaves(
  ctx: CanvasRenderingContext2D,
  engine: PlanetaryPhysicsEngine,
  camera: SimCamera,
  viewW: number,
  viewH: number
): void {
  if (engine.shockwaves.length > 0) {
    ctx.save();
    for (let i = engine.shockwaves.length - 1; i >= 0; i--) {
      const sw = engine.shockwaves[i];
      const p = camera.project(sw.x, sw.y, sw.z);
      if (p.visible) {
        ctx.strokeStyle = sw.color;
        ctx.globalAlpha = Math.max(0, sw.alpha);
        ctx.lineWidth = 2.0;
        ctx.beginPath();
        ctx.arc(p.sx, p.sy, Math.max(4, sw.r * p.scale), 0, Math.PI * 2);
        ctx.stroke();
      }
      sw.r += 0.16;
      sw.alpha *= 0.94;
      if (sw.alpha < 0.03 || sw.r > sw.maxR) {
        engine.shockwaves.splice(i, 1);
      }
    }
    ctx.restore();
  }

  if (engine.impactFlash > 0.01) {
    ctx.fillStyle = `rgba(255, 244, 214, ${engine.impactFlash * 0.14})`;
    ctx.fillRect(0, 0, viewW, viewH);
    engine.impactFlash *= 0.85;
  }
}

function drawSlingshotPreview(
  ctx: CanvasRenderingContext2D,
  engine: PlanetaryPhysicsEngine,
  camera: SimCamera,
  sling: OverlayOptions['sling'],
  launchMass: number
): void {
  const tel = engine.telemetry;
  const dx = sling.startSX - sling.curSX;
  const dy = sling.startSY - sling.curSY;
  const pullPx = Math.hypot(dx, dy);
  const velNorm = Math.min(3.0, pullPx * 0.014);

  // Convert screen pull vector to equatorial world velocity direction
  const tipWorld = camera.unprojectToEquatorial(sling.startSX + dx, sling.startSY + dy);
  const dirX = tipWorld.wx - sling.worldX;
  const dirY = tipWorld.wy - sling.worldY;
  const dirLen = Math.hypot(dirX, dirY) || 1;
  const vWorld = velNorm * Math.SQRT2;
  const wvx = tel.earthVx + (dirX / dirLen) * vWorld;
  const wvy = tel.earthVy + (dirY / dirLen) * vWorld;

  const orb = computeKeplerOrbit3D(
    sling.worldX - tel.earthX,
    sling.worldY - tel.earthY,
    sling.worldZ - tel.earthZ,
    wvx - tel.earthVx,
    wvy - tel.earthVy,
    0,
    G_CONST * (tel.earthMass + launchMass)
  );
  const impactRad = tel.earthR + Math.cbrt(launchMass) * 0.85;
  const directHit = orb ? orb.periapsis < impactRad : false;

  const preview = integratePreviewArcs(
    [
      {
        label: 'EARTH',
        x: tel.earthX,
        y: tel.earthY,
        z: tel.earthZ,
        vx: tel.earthVx,
        vy: tel.earthVy,
        vz: tel.earthVz,
        mass: tel.earthMass,
        radius: tel.earthR,
        color: '#22d3ee'
      },
      {
        label: 'SLING',
        x: sling.worldX,
        y: sling.worldY,
        z: sling.worldZ,
        vx: wvx,
        vy: wvy,
        vz: tel.earthVz,
        mass: launchMass,
        radius: Math.cbrt(launchMass),
        color: directHit ? '#ef4444' : '#4ade80'
      }
    ],
    140,
    0.03
  );

  ctx.save();
  // Predicted orbit/impact curve
  ctx.strokeStyle = directHit ? '#ef4444' : '#4ade80';
  ctx.lineWidth = 1.8;
  ctx.setLineDash([5, 4]);
  ctx.beginPath();
  let started = false;
  for (let k = 0; k < preview[1].pts.length; k++) {
    const p = camera.project(preview[1].pts[k][0], preview[1].pts[k][1], preview[1].pts[k][2]);
    if (!p.visible) continue;
    if (!started) {
      ctx.moveTo(p.sx, p.sy);
      started = true;
    } else {
      ctx.lineTo(p.sx, p.sy);
    }
  }
  ctx.stroke();
  ctx.setLineDash([]);

  // Impactor preview body
  const sp = camera.project(sling.worldX, sling.worldY, sling.worldZ);
  const rPx = Math.max(7, Math.cbrt(launchMass) * sp.scale);
  ctx.fillStyle = directHit ? 'rgba(239, 68, 68, 0.22)' : 'rgba(245, 158, 11, 0.22)';
  ctx.strokeStyle = directHit ? '#ef4444' : '#f59e0b';
  ctx.lineWidth = 1.6;
  ctx.beginPath();
  ctx.arc(sling.startSX, sling.startSY, rPx, 0, Math.PI * 2);
  ctx.fill();
  ctx.stroke();

  // Pullback band & launch arrow
  ctx.strokeStyle = 'rgba(245, 158, 11, 0.55)';
  ctx.setLineDash([3, 3]);
  ctx.beginPath();
  ctx.moveTo(sling.curSX, sling.curSY);
  ctx.lineTo(sling.startSX, sling.startSY);
  ctx.stroke();
  ctx.setLineDash([]);

  ctx.strokeStyle = '#22d3ee';
  ctx.lineWidth = 2.2;
  ctx.beginPath();
  ctx.moveTo(sling.startSX, sling.startSY);
  ctx.lineTo(sling.startSX + dx * 1.15, sling.startSY + dy * 1.15);
  ctx.stroke();

  // Floating HUD offset upward by 62px so thumb never covers readout on touchscreens
  const boxW = 204;
  const boxH = 44;
  const bx = Math.max(10, Math.min(camera.viewW - boxW - 10, sling.startSX - boxW * 0.5));
  const by = Math.max(12, sling.startSY - rPx - boxH - 22);
  ctx.fillStyle = 'rgba(8, 13, 24, 0.94)';
  ctx.fillRect(bx, by, boxW, boxH);
  ctx.strokeStyle = directHit ? '#ef4444' : '#f59e0b';
  ctx.lineWidth = 1.1;
  ctx.strokeRect(bx, by, boxW, boxH);

  ctx.font = '600 10.5px "JetBrains Mono", ui-monospace, monospace';
  ctx.textAlign = 'left';
  ctx.textBaseline = 'top';
  ctx.fillStyle = '#fde68a';
  ctx.fillText(
    `v = ${velNorm.toFixed(2)} v_esc (${(velNorm * V_ESC_KM_S).toFixed(1)} km/s)`,
    bx + 8,
    by + 7
  );
  ctx.fillStyle = directHit ? '#fca5a5' : '#86efac';
  const status = directHit
    ? `DIRECT HIT · r_p = ${orb!.periapsis.toFixed(2)} R⊕`
    : orb && orb.bound
      ? `ORBIT · e=${orb.e.toFixed(2)} r_p=${orb.periapsis.toFixed(1)} R⊕`
      : 'HYPERBOLIC FLYBY';
  ctx.fillText(status, bx + 8, by + 24);
  ctx.restore();
}

function drawTouchProbe(
  ctx: CanvasRenderingContext2D,
  probe: ProbeReading,
  viewW: number,
  viewH: number
): void {
  const sx = probe.screenX;
  const sy = probe.screenY;

  ctx.save();
  // Precision crosshair reticle
  ctx.strokeStyle = '#22d3ee';
  ctx.lineWidth = 1.4;
  ctx.beginPath();
  ctx.arc(sx, sy, 16, 0, Math.PI * 2);
  ctx.moveTo(sx - 24, sy);
  ctx.lineTo(sx - 8, sy);
  ctx.moveTo(sx + 8, sy);
  ctx.lineTo(sx + 24, sy);
  ctx.moveTo(sx, sy - 24);
  ctx.lineTo(sx, sy - 8);
  ctx.moveTo(sx, sy + 8);
  ctx.lineTo(sx, sy + 24);
  ctx.stroke();

  // Telemetry inspection card offset above the finger
  const w = 208;
  const h = 84;
  const bx = Math.max(10, Math.min(viewW - w - 10, sx - w * 0.5));
  const by = sy > h + 46 ? sy - h - 34 : Math.min(viewH - h - 10, sy + 34);

  ctx.fillStyle = 'rgba(8, 13, 24, 0.95)';
  ctx.fillRect(bx, by, w, h);
  ctx.strokeStyle = '#22d3ee';
  ctx.lineWidth = 1;
  ctx.strokeRect(bx, by, w, h);

  ctx.font = '600 10px "JetBrains Mono", ui-monospace, monospace';
  ctx.textAlign = 'left';
  ctx.textBaseline = 'top';
  ctx.fillStyle = '#22d3ee';
  ctx.fillText(`${probe.dominantMat.toUpperCase()} · ${probe.dominantPhase.toUpperCase()}`, bx + 8, by + 7);
  ctx.fillStyle = '#e2e8f0';
  ctx.fillText(`T = ${Math.round(probe.tempK).toLocaleString()} K   ρ = ${probe.densityGcm3.toFixed(2)} g/cm³`, bx + 8, by + 24);
  ctx.fillText(`v = ${probe.speedKmS.toFixed(2)} km/s  P = ${probe.pressureGPa.toFixed(1)} GPa`, bx + 8, by + 40);
  ctx.fillStyle = probe.boundToEarth ? '#4ade80' : '#f87171';
  ctx.fillText(
    `${probe.boundToEarth ? 'GRAV. BOUND' : 'ESCAPING'} · (${probe.worldX.toFixed(1)}, ${probe.worldY.toFixed(1)} R⊕)`,
    bx + 8,
    by + 58
  );
  ctx.restore();
}

function drawScaleAndColorbar(
  ctx: CanvasRenderingContext2D,
  pxPerRE: number,
  visualMode: VisualMode,
  viewW: number,
  safeLeftPx: number,
  safeTopPx: number
): void {
  const candidates = [0.5, 1, 2, 5, 10, 20, 50];
  let chosenRE = 1;
  for (const c of candidates) {
    if (c * pxPerRE >= 44 && c * pxPerRE <= 135) {
      chosenRE = c;
      break;
    }
    if (c * pxPerRE < 44) chosenRE = c;
  }
  const barPx = Math.max(36, Math.min(138, chosenRE * pxPerRE));

  ctx.save();
  const baseX = safeLeftPx;
  let curY = safeTopPx;

  // Calibrated mini colorbar (shown on unfolded/desktop viewports >= 640px)
  if (viewW >= 640) {
    const spec = COLORBAR_SPECS[visualMode];
    const cbW = 132;
    const cbH = 5;
    const cbX = baseX;
    const cbY = curY + 14;

    const grad = ctx.createLinearGradient(cbX, cbY, cbX + cbW, cbY);
    spec.stops.forEach((col, i) => grad.addColorStop(i / (spec.stops.length - 1), col));
    ctx.fillStyle = 'rgba(5, 8, 16, 0.72)';
    ctx.fillRect(cbX - 5, curY, cbW + 10, 32);
    ctx.fillStyle = grad;
    ctx.fillRect(cbX, cbY, cbW, cbH);

    ctx.fillStyle = '#94a3b8';
    ctx.font = '600 9px "JetBrains Mono", ui-monospace, monospace';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'bottom';
    ctx.fillText(spec.title, cbX, cbY - 2);

    ctx.textBaseline = 'top';
    ctx.fillText(spec.labels[0], cbX, cbY + cbH + 2);
    ctx.textAlign = 'center';
    ctx.fillText(spec.labels[1], cbX + cbW * 0.5, cbY + cbH + 2);
    ctx.textAlign = 'right';
    ctx.fillText(spec.labels[2], cbX + cbW, cbY + cbH + 2);
    curY += 48;
  } else {
    curY += 16;
  }

  // Dynamic R⊕ scale bar
  ctx.font = '600 10px "JetBrains Mono", ui-monospace, monospace';
  ctx.fillStyle = 'rgba(226, 232, 240, 0.84)';
  ctx.textAlign = 'left';
  ctx.textBaseline = 'bottom';
  const km = Math.round(chosenRE * 6371).toLocaleString();
  ctx.fillText(`${chosenRE} R⊕ (${km} km)`, baseX, curY - 4);

  ctx.strokeStyle = 'rgba(226, 232, 240, 0.75)';
  ctx.lineWidth = 1.4;
  ctx.beginPath();
  ctx.moveTo(baseX, curY - 3);
  ctx.lineTo(baseX, curY + 2);
  ctx.lineTo(baseX + barPx, curY + 2);
  ctx.lineTo(baseX + barPx, curY - 3);
  ctx.stroke();

  ctx.restore();
}
