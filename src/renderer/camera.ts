import { CameraMode, TelemetryData } from '../sim/types';

export interface ProjectedPoint {
  sx: number;
  sy: number;
  depth: number;
  scale: number; // pixels per world unit at this depth
  visible: boolean;
}

export class SimCamera {
  // 2D orthographic state
  x = 0;
  y = 0;
  scale = 52;
  targetX = 0;
  targetY = 0;
  targetScale = 52;

  // 3D turntable perspective state (default to dramatic cinematic 3D orbital angle)
  is3D = true;
  yaw = -0.46;
  pitch = 0.42;
  dist = 8.4;
  focusX = 0;
  focusY = 0;
  focusZ = 0;
  targetYaw = -0.46;
  targetPitch = 0.42;
  targetDist = 8.4;
  targetFocusX = 0;
  targetFocusY = 0;
  targetFocusZ = 0;

  // Inertia for smooth touch panning/orbiting
  velYaw = 0;
  velPitch = 0;

  mode: CameraMode = 'closeup';
  viewW = 800;
  viewH = 600;

  // Precomputed trig per frame
  private cY = 1;
  private sY = 0;
  private cP = 1;
  private sP = 0;
  private fovPx = 700;

  resize(w: number, h: number): void {
    this.viewW = Math.max(120, w);
    this.viewH = Math.max(120, h);
    this.fovPx = Math.min(this.viewW, this.viewH) * 1.24;
    if (this.mode === 'wide') {
      this.applyPreset('wide', 0, 0, 0, false, true);
    }
  }

  applyPreset(
    mode: CameraMode,
    earthX: number,
    earthY: number,
    earthZ: number,
    isStaged: boolean,
    snap: boolean,
    clumpX?: number,
    clumpY?: number,
    clumpZ?: number
  ): void {
    this.mode = mode;
    const minDim = Math.min(this.viewW, this.viewH);

    if (mode === 'closeup') {
      // Frame both Proto-Earth and staged Theia prominently in cinematic close-up
      const fx = isStaged ? earthX + 0.55 : earthX;
      const fy = isStaged ? earthY - 0.22 : earthY;
      this.targetX = fx;
      this.targetY = fy;
      this.targetScale = Math.max(22, minDim / (isStaged ? 7.6 : 7.8));
      this.targetFocusX = fx;
      this.targetFocusY = fy;
      this.targetFocusZ = earthZ;
      this.targetDist = isStaged ? 8.2 : 8.8;
    } else if (mode === 'wide') {
      this.targetX = 0;
      this.targetY = 0;
      this.targetScale = Math.max(2.4, (minDim * 0.8) / 100);
      this.targetFocusX = 0;
      this.targetFocusY = 0;
      this.targetFocusZ = 0;
      this.targetDist = 68;
    } else if (mode === 'clump') {
      const tx = clumpX !== undefined ? 0.35 * earthX + 0.65 * clumpX : earthX;
      const ty = clumpY !== undefined ? 0.35 * earthY + 0.65 * clumpY : earthY;
      const tz = clumpZ !== undefined ? 0.35 * earthZ + 0.65 * clumpZ : earthZ;
      this.targetX = tx;
      this.targetY = ty;
      this.targetScale = Math.max(16, minDim / 10.5);
      this.targetFocusX = tx;
      this.targetFocusY = ty;
      this.targetFocusZ = tz;
      this.targetDist = 12.2;
    }

    if (snap) {
      this.x = this.targetX;
      this.y = this.targetY;
      this.scale = this.targetScale;
      this.focusX = this.targetFocusX;
      this.focusY = this.targetFocusY;
      this.focusZ = this.targetFocusZ;
      this.dist = this.targetDist;
      this.yaw = this.targetYaw;
      this.pitch = this.targetPitch;
    }
    this.updateFrameBasis();
  }

  set3DAngle(preset: 'top' | 'edge' | 'tilt'): void {
    this.velYaw = 0;
    this.velPitch = 0;
    if (preset === 'top') {
      this.targetYaw = 0;
      this.targetPitch = 1.54;
    } else if (preset === 'edge') {
      this.targetYaw = 0.16;
      this.targetPitch = 0.09;
    } else {
      this.targetYaw = -0.46;
      this.targetPitch = 0.42;
    }
  }

  update(dtSec: number, telemetry: TelemetryData, isStaged = false): void {
    if (this.mode === 'closeup') {
      const fx = isStaged ? telemetry.earthX + 0.55 : telemetry.earthX;
      const fy = isStaged ? telemetry.earthY - 0.22 : telemetry.earthY;
      this.targetX = fx;
      this.targetY = fy;
      this.targetFocusX = fx;
      this.targetFocusY = fy;
      this.targetFocusZ = telemetry.earthZ;
    } else if (this.mode === 'clump') {
      const c1 = telemetry.clumps[0];
      if (c1) {
        this.targetX = 0.35 * telemetry.earthX + 0.65 * c1.x;
        this.targetY = 0.35 * telemetry.earthY + 0.65 * c1.y;
        this.targetFocusX = this.targetX;
        this.targetFocusY = this.targetY;
        this.targetFocusZ = 0.35 * telemetry.earthZ + 0.65 * c1.z;
      } else {
        this.targetX = telemetry.earthX;
        this.targetY = telemetry.earthY;
        this.targetFocusX = telemetry.earthX;
        this.targetFocusY = telemetry.earthY;
        this.targetFocusZ = telemetry.earthZ;
      }
    }

    // Apply subtle touch orbit inertia in 3D mode
    if (this.is3D && (Math.abs(this.velYaw) > 1e-4 || Math.abs(this.velPitch) > 1e-4)) {
      this.targetYaw += this.velYaw * dtSec * 60;
      this.targetPitch = Math.max(-1.52, Math.min(1.55, this.targetPitch + this.velPitch * dtSec * 60));
      const damp = Math.exp(-8 * dtSec);
      this.velYaw *= damp;
      this.velPitch *= damp;
    }

    const alpha = this.mode === 'free' ? 1 - Math.exp(-22 * dtSec) : 1 - Math.exp(-10 * dtSec);
    this.x += (this.targetX - this.x) * alpha;
    this.y += (this.targetY - this.y) * alpha;
    this.scale += (this.targetScale - this.scale) * alpha;

    this.focusX += (this.targetFocusX - this.focusX) * alpha;
    this.focusY += (this.targetFocusY - this.focusY) * alpha;
    this.focusZ += (this.targetFocusZ - this.focusZ) * alpha;
    this.yaw += (this.targetYaw - this.yaw) * alpha;
    this.pitch += (this.targetPitch - this.pitch) * alpha;
    this.dist += (this.targetDist - this.dist) * alpha;

    this.updateFrameBasis();
  }

  updateFrameBasis(): void {
    this.cY = Math.cos(this.yaw);
    this.sY = Math.sin(this.yaw);
    this.cP = Math.cos(this.pitch);
    this.sP = Math.sin(this.pitch);
    this.fovPx = Math.min(this.viewW, this.viewH) * 1.24;
  }

  /** Projects a 3D world point to screen CSS pixel coordinates (works identically for 2D & 3D). */
  project(wx: number, wy: number, wz = 0): ProjectedPoint {
    if (!this.is3D) {
      return {
        sx: this.viewW * 0.5 + (wx - this.x) * this.scale,
        sy: this.viewH * 0.5 - (wy - this.y) * this.scale,
        depth: -wz + 20,
        scale: this.scale,
        visible: true
      };
    }

    const dx = wx - this.focusX;
    const dy = wy - this.focusY;
    const dz = wz - this.focusZ;

    // Rotate around Z (yaw), then around X (pitch)
    const rx = dx * this.cY - dy * this.sY;
    const ry = dx * this.sY + dy * this.cY;
    const py = ry * this.sP - dz * this.cP;
    const pz = ry * this.cP + dz * this.sP + this.dist;

    if (pz < 0.4) {
      return { sx: -9999, sy: -9999, depth: pz, scale: 0, visible: false };
    }
    const sc = this.fovPx / pz;
    return {
      sx: this.viewW * 0.5 + rx * sc,
      sy: this.viewH * 0.5 + py * sc,
      depth: pz,
      scale: sc,
      visible: true
    };
  }

  /**
   * Unprojects screen pixel coordinates onto the equatorial plane z = focusZ.
   * Used by Touch Slingshot and Touch Crosshair Probe in both 2D and 3D modes.
   */
  unprojectToEquatorial(sx: number, sy: number): { wx: number; wy: number; wz: number } {
    if (!this.is3D) {
      return {
        wx: this.x + (sx - this.viewW * 0.5) / this.scale,
        wy: this.y - (sy - this.viewH * 0.5) / this.scale,
        wz: 0
      };
    }

    const u = (sx - this.viewW * 0.5) / this.fovPx;
    const v = (sy - this.viewH * 0.5) / this.fovPx;
    const denom = this.sP - v * this.cP;
    const safeDenom = Math.abs(denom) < 0.08 ? (denom >= 0 ? 0.08 : -0.08) : denom;
    const ry = Math.max(-90, Math.min(90, (v * this.dist) / safeDenom));
    const pz = Math.max(0.6, ry * this.cP + this.dist);
    const rx = Math.max(-90, Math.min(90, u * pz));

    const dx = rx * this.cY + ry * this.sY;
    const dy = -rx * this.sY + ry * this.cY;
    return {
      wx: this.focusX + dx,
      wy: this.focusY + dy,
      wz: this.focusZ
    };
  }

  /** Pans focus smoothly in screen space (for 1-finger 2D pan or 2-finger 3D pan). */
  panByScreenDelta(dsx: number, dsy: number): void {
    this.mode = 'free';
    if (!this.is3D) {
      this.x -= dsx / this.scale;
      this.y += dsy / this.scale;
      this.targetX = this.x;
      this.targetY = this.y;
      return;
    }
    const pxPerWorld = this.fovPx / Math.max(1.5, this.dist);
    const drx = -dsx / pxPerWorld;
    const dry = -dsy / pxPerWorld;
    const dx = drx * this.cY + dry * this.sY;
    const dy = -drx * this.sY + dry * this.cY;
    this.focusX += dx;
    this.focusY += dy;
    this.targetFocusX = this.focusX;
    this.targetFocusY = this.focusY;
  }

  /** Zooms centered around a screen point (for wheel or 2-finger pinch). */
  zoomAtScreenPoint(factor: number, sx: number, sy: number): void {
    if (this.is3D) {
      this.targetDist = Math.max(2.8, Math.min(130, this.dist / factor));
      this.dist = this.targetDist;
      return;
    }
    const before = this.unprojectToEquatorial(sx, sy);
    this.scale = Math.max(1.5, Math.min(280, this.scale * factor));
    this.targetScale = this.scale;
    this.x = before.wx - (sx - this.viewW * 0.5) / this.scale;
    this.y = before.wy + (sy - this.viewH * 0.5) / this.scale;
    this.targetX = this.x;
    this.targetY = this.y;
    this.mode = 'free';
  }

  /** Pixels per 1 R_Earth at the current focus plane. */
  getFocusPixelsPerRE(): number {
    if (!this.is3D) return this.scale;
    return this.fovPx / Math.max(1.0, this.dist);
  }

  /** Returns shader uniforms matching project() identically. */
  getShaderParams() {
    return {
      is3D: this.is3D ? 1.0 : 0.0,
      viewW: this.viewW,
      viewH: this.viewH,
      camX: this.x,
      camY: this.y,
      scale: this.scale,
      focusX: this.focusX,
      focusY: this.focusY,
      focusZ: this.focusZ,
      cY: this.cY,
      sY: this.sY,
      cP: this.cP,
      sP: this.sP,
      yaw: this.yaw,
      pitch: this.pitch,
      dist: this.dist,
      fovPx: this.fovPx
    };
  }
}
