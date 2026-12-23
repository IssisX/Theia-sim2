import test from 'node:test';
import assert from 'node:assert/strict';
import {
  PlanetaryPhysicsEngine,
  computeKeplerOrbit3D,
  enthalpyToTempAndPhase,
  integratePreviewArcs,
  tempToEnthalpy
} from './physicsEngine';
import { ExperimentRecorder, parseImportedExperimentJSON } from './replayStore';
import { MAT_IRON, MAT_SILICATE, PHASE_MOLTEN, PHASE_SOLID, PHASE_VAPOR } from './types';

test('deterministic seeding produces identical initial 3D particle state', () => {
  const a = new PlanetaryPhysicsEngine({ preset: 'theia', seed: 4242, targetN: 600 });
  const b = new PlanetaryPhysicsEngine({ preset: 'theia', seed: 4242, targetN: 600 });

  assert.equal(a.N, b.N);
  assert.ok(a.N >= 550);
  for (let i = 0; i < a.N; i++) {
    assert.equal(a.x[i], b.x[i]);
    assert.equal(a.y[i], b.y[i]);
    assert.equal(a.z[i], b.z[i]);
    assert.equal(a.vx[i], b.vx[i]);
    assert.equal(a.mat[i], b.mat[i]);
  }
});

test('3D SPH density and angular momentum conservation remain tight across impact substeps', () => {
  const eng = new PlanetaryPhysicsEngine({ preset: 'theia', seed: 1337, targetN: 600 });
  const initCons = eng.computeConservedQuantities();

  // Iron core particles should have higher mean density than silicate mantle particles
  let ironRho = 0, ironN = 0, silRho = 0, silN = 0;
  for (let i = 0; i < eng.N; i++) {
    if (eng.mat[i] === MAT_IRON) { ironRho += eng.rho[i]; ironN++; }
    else if (eng.mat[i] === MAT_SILICATE) { silRho += eng.rho[i]; silN++; }
  }
  assert.ok(ironN > 50 && silN > 100);
  assert.ok(ironRho / ironN > silRho / silN, 'Iron core density should exceed silicate mantle density');

  // Advance 45 frames (through approach and initial giant-impact shock)
  for (let f = 0; f < 45; f++) {
    eng.advanceFrame(0.036);
  }
  const tel = eng.updateTelemetry();

  // All positions finite (no NaN / divergence)
  for (let i = 0; i < eng.N; i++) {
    assert.ok(Number.isFinite(eng.x[i]) && Number.isFinite(eng.y[i]) && Number.isFinite(eng.z[i]));
    assert.ok(Number.isFinite(eng.temp[i]) && eng.temp[i] > 0);
  }

  // 3D Angular momentum should be tightly conserved (< 3% drift even with Barnes-Hut theta=0.65)
  const postCons = eng.computeConservedQuantities();
  const relLDrift = Math.abs(postCons.Lmag - initCons.Lmag) / Math.max(1e-6, initCons.Lmag);
  assert.ok(relLDrift < 0.03, `Expected angular momentum drift < 3%, got ${(relLDrift * 100).toFixed(3)}%`);

  // Impact should generate significant shock heating (> 3500 K)
  assert.ok(tel.peakTempK > 3500 || eng.peakTempEver > 3500, `Expected shock heating, peak=${eng.peakTempEver}`);
});

test('enthalpy-temperature phase curve handles solid, molten, and vapor states monotonically', () => {
  const [tSol, pSol] = enthalpyToTempAndPhase(900, MAT_SILICATE);
  const [tMol, pMol] = enthalpyToTempAndPhase(2600, MAT_SILICATE);
  const [tVap, pVap] = enthalpyToTempAndPhase(6200, MAT_SILICATE);

  assert.equal(pSol, PHASE_SOLID);
  assert.equal(pMol, PHASE_MOLTEN);
  assert.equal(pVap, PHASE_VAPOR);
  assert.ok(tSol < tMol && tMol < tVap);

  // Round-trip sanity
  const uBack = tempToEnthalpy(3000, MAT_SILICATE);
  const [tBack] = enthalpyToTempAndPhase(uBack, MAT_SILICATE);
  assert.ok(Math.abs(tBack - 3000) < 5);
});

test('3D Keplerian orbit calculator computes circular and inclined orbits accurately', () => {
  // Circular equatorial orbit at r = 4, mu = 1 -> v = 0.5, a = 4, e = 0, inc = 0
  const circ = computeKeplerOrbit3D(4, 0, 0, 0, 0.5, 0, 1.0);
  assert.ok(circ);
  assert.equal(circ.bound, true);
  assert.ok(Math.abs(circ.a - 4.0) < 1e-4);
  assert.ok(Math.abs(circ.e) < 1e-4);
  assert.ok(Math.abs(circ.incDeg) < 1e-4);
  assert.ok(Math.abs(circ.periapsis - 4.0) < 1e-4);

  // Inclined 45-degree circular orbit
  const inc = computeKeplerOrbit3D(4, 0, 0, 0, 0.5 * Math.SQRT1_2, 0.5 * Math.SQRT1_2, 1.0);
  assert.ok(inc);
  assert.ok(Math.abs(inc.incDeg - 45) < 0.05);
});

test('preview trajectory integrator & touch probe return physically valid results', () => {
  const eng = new PlanetaryPhysicsEngine({ preset: 'theia', seed: 1337, targetN: 600 });
  const arcs = integratePreviewArcs(eng.stagedBodies, 120, 0.03);
  assert.equal(arcs.length, 2);
  assert.ok(arcs[1].pts.length > 5);

  // Probe near Proto-Earth center should detect high-density iron core
  const probe = eng.sampleProbe(eng.telemetry.earthX, eng.telemetry.earthY, 320, 240, 0.55);
  assert.ok(probe);
  assert.ok(probe.count > 10);
  assert.ok(probe.densityGcm3 > 3.0);
  assert.ok(probe.tempK > 1500);
});

test('experiment flight recorder captures, loops A-B, truncates on branch, and validates JSON import', () => {
  const eng = new PlanetaryPhysicsEngine({ preset: 'theia', seed: 99, targetN: 600 });
  const rec = new ExperimentRecorder();

  rec.pushSnapshot(eng.captureSnapshot());
  for (let i = 0; i < 6; i++) {
    eng.advanceFrame(0.036);
    eng.updateTelemetry();
    rec.pushSnapshot(eng.captureSnapshot());
  }
  assert.equal(rec.snapshots.length, 7);
  rec.addBookmark('IMPACT', 'impact', 3);

  // A-B Loop wrap-around test
  rec.loopStartIdx = 2;
  rec.loopEndIdx = 4;
  rec.loopEnabled = true;
  assert.equal(rec.getNextReplayIndex(4, 1), 2);
  assert.equal(rec.getNextReplayIndex(2, 1), 3);

  // Restore frame 2 & branch
  const snap2 = rec.snapshots[2];
  const t2 = snap2.t;
  eng.restoreSnapshot(snap2, true);
  rec.truncateAfter(2);
  assert.equal(rec.snapshots.length, 3);
  assert.equal(eng.simTime, t2);
  assert.equal(rec.bookmarks.length, 0);

  // JSON import validation
  assert.equal(parseImportedExperimentJSON('not json'), null);
  const parsed = parseImportedExperimentJSON(
    JSON.stringify({ name: 'Test Run', params: { angle: 52, vel: 1.15, seed: 777 } })
  );
  assert.ok(parsed);
  assert.equal(parsed.params.angle, 52);
  assert.equal(parsed.params.seed, 777);
});

test('collision emits shock front luminance, incandescent micro-sparks, and staged drag angle', () => {
  const eng = new PlanetaryPhysicsEngine({ preset: 'headon', seed: 2026, targetN: 600 });
  assert.equal(eng.tracerCount, 0);

  // Dragging directly below Proto-Earth increases impact angle smoothly
  const headOnDeg = eng.computeStagedAngleFromWorld(3.0, eng.stagedBodies[0].y);
  const obliqueDeg = eng.computeStagedAngleFromWorld(3.0, eng.stagedBodies[0].y - 1.15);
  assert.equal(headOnDeg, 0);
  assert.ok(obliqueDeg >= 40 && obliqueDeg <= 65, `Expected oblique angle, got ${obliqueDeg}`);

  // Run through supersonic impact and verify shockHeat, compression wave, shear flux, & micro-spark emission
  let maxShockSeen = 0;
  let maxCompSeen = 0;
  let maxShearSeen = 0;
  for (let f = 0; f < 55; f++) {
    eng.advanceFrame(0.036);
    for (let i = 0; i < eng.N; i++) {
      if (eng.shockHeat[i] > maxShockSeen) maxShockSeen = eng.shockHeat[i];
      if (eng.compressWave[i] > maxCompSeen) maxCompSeen = eng.compressWave[i];
      if (eng.shearFlux[i] > maxShearSeen) maxShearSeen = eng.shearFlux[i];
    }
  }
  const tel = eng.updateTelemetry();
  assert.ok(maxShockSeen > 0.2, `Expected active shock front heat > 0.2, got ${maxShockSeen}`);
  assert.ok(maxCompSeen > 0.25, `Expected compression wave > 0.25, got ${maxCompSeen}`);
  assert.ok(maxShearSeen > 0.15, `Expected shear flux > 0.15, got ${maxShearSeen}`);
  assert.ok(tel.peakPressureGPa > 50, `Expected interior shock pressure > 50 GPa, got ${tel.peakPressureGPa}`);
  assert.ok(eng.tracerCount > 30, `Expected incandescent micro-sparks emitted, got ${eng.tracerCount}`);
  for (let k = 0; k < eng.tracerCount; k++) {
    assert.ok(Number.isFinite(eng.tracerX[k]) && Number.isFinite(eng.tracerTemp[k]));
  }
});

