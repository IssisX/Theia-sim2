#!/usr/bin/env python3
"""Makes app/src/main/cpp/core/rock.bin: rock and iron as measured, in the form that cpp/shared/rock.h reads.

    make_rock.py ANEOS_forsterite_S19.txt ANEOS_Fe85Si15_S20.txt OUT

Both inputs are equations of state that were fitted to experiments, tabulated over density and temperature:
  rock  Stewart et al. (2019), forsterite, https://doi.org/10.5281/zenodo.3478631
  iron  Stewart (2020), Fe85Si15, an iron as light as the one in Earth's core, https://doi.org/10.5281/zenodo.3866550
in the format of the Python package WoMa (woma/data): per density and temperature the energy, pressure, speed of sound
and entropy. The solver knows density and energy instead, so this turns them around: a row per density, a column per
energy above the coldest one of the row. All in SI units and kelvin here, in the solver's units in the output.
"""
import sys

import numpy as np

THIN_FROM, DENSE_FROM = 2.0**-7, 1024.0           # kg/m^3
THIN_STEPS, DENSE_STEPS, ENERGY_STEPS = 3, 32, 12  # per factor of two
ROWS, COLUMNS = 199, 136
ENERGY = 5e5    # J/kg: the columns are even in log2(1 + energy / ENERGY)
COLDEST = 150.0  # K, as kColdestK in core/materials.h
UNIT_DENSITY, UNIT_ENERGY, UNIT_SPEED = 23094.657606020024, 6.2565145911159955e7, 7909.81326651647

thin_rows = THIN_STEPS * int(np.log2(DENSE_FROM / THIN_FROM))
rows = np.where(np.arange(ROWS) < thin_rows, THIN_FROM * 2.0 ** (np.arange(ROWS) / THIN_STEPS),
                DENSE_FROM * 2.0 ** ((np.arange(ROWS) - thin_rows) / DENSE_STEPS))
columns = ENERGY * (2.0 ** (np.arange(COLUMNS) / ENERGY_STEPS) - 1)


class Table:
    def __init__(self, path, dense, reference, bulk):
        # `dense`: from here on the coldest values are not sound. `reference`, `bulk`: density without pressure, and the
        # squared speed of sound there, for the slowest that sound may get.
        self.dense, self.reference, self.bulk = dense, reference, bulk
        with open(path) as f:
            lines = [line for line in f if not line.startswith("#")]
        n, m = map(int, lines[1].split())
        values = np.array(" ".join(lines[2:]).split(), dtype=float)
        self.log_rho, self.T = np.log(values[:n]), values[n:n + m]
        self.u, self.P, self.c = values[n + m:].reshape(m, n, 4)[:, :, :3].transpose(2, 0, 1)
        self.find_dome()

    def find_dome(self):
        """Densities of vapor and liquid beside each other, per temperature: between them pressure does not change."""
        rho, found = np.exp(self.log_rho), []
        for T, P, u in zip(self.T, self.P, self.u):
            if T < 900:
                continue
            log_p = np.log(np.maximum(P, 1e-300))
            slope = np.diff(log_p) / np.diff(self.log_rho)
            flat = (np.abs(slope) < 2e-3) & (rho[:-1] < 9000) & (rho[:-1] > 1e-9) & (P[:-1] > 0)
            edges = np.flatnonzero(np.diff(np.concatenate([[0], flat.astype(int), [0]])))
            if not len(edges):
                continue
            length, begin = max((b - a, a) for a, b in zip(edges[::2], edges[1::2]))
            end = begin + length
            if length < 2 or begin < 2:
                continue
            p = P[(begin + end) // 2]
            vapor = np.exp(self.log_rho[begin - 1] + (np.log(p) - log_p[begin - 1]) / slope[begin - 2])
            liquid = rho[end + 1] - (P[end + 1] - p) * (rho[end + 2] - rho[end + 1]) / (P[end + 2] - P[end + 1])
            found.append((T, np.clip(vapor, rho[begin - 1], rho[begin]), np.clip(liquid, rho[end], rho[end + 1])))
        dome = np.array(found)
        self.dome_T, self.dome_vapor, self.dome_liquid = dome[np.isfinite(dome).all(1)].T
        self.critical = self.dome_T[-1]
        self.critical_rho = np.sqrt(self.dome_vapor[-1] * self.dome_liquid[-1])

    def along(self, rho):
        """Energy, temperature, pressure and speed of sound at one density, from the coldest up, energy ever rising."""
        k = int(np.clip(np.searchsorted(self.log_rho, np.log(rho)) - 1, 0, len(self.log_rho) - 2))
        f = (np.log(rho) - self.log_rho[k]) / (self.log_rho[k + 1] - self.log_rho[k])
        u, P, c = (q[:, k] * (1 - f) + q[:, k + 1] * f for q in (self.u, self.P, self.c))
        begin = np.searchsorted(self.T, COLDEST) - 1
        if rho > self.dense:  # cold and dense, the original repeats its last sound value: draw the rest straight on
            top = np.searchsorted(self.T, 2000.0)
            broken = np.flatnonzero((np.diff(u[:top + 1]) > 4000 * np.diff(self.T[:top + 1])) & (self.T[1:top + 1] <= 2000))
            if len(broken):
                begin = max(begin, broken[-1] + 1)
        # Right below the melting line some energies overshoot: keep only what is below everything hotter.
        later = np.minimum.accumulate(u[::-1])[::-1]
        keep = np.flatnonzero(u <= later)
        keep = keep[np.concatenate([[True], np.diff(u[keep]) > 0])]
        keep = keep[keep >= begin]
        T, u, P, c = self.T[keep], u[keep], P[keep], c[keep]
        if T[0] > COLDEST:
            w = (COLDEST - T[0]) / (T[1] - T[0])
            T, u, P, c = (np.concatenate([[q[0] + w * (q[1] - q[0])], q]) for q in (T, u, P, c))
        return u, T, P, c

    def vapor(self, rho, T):
        """Share of the mass that is vapor. Hotter than the critical point there is only thin (1) and dense (0)."""
        thin = np.exp(np.interp(T, self.dome_T, np.log(self.dome_vapor)))
        dense = np.interp(T, self.dome_T, self.dome_liquid)
        share = np.where(rho >= dense, 0, np.clip((1 / rho - 1 / dense) / (1 / thin - 1 / dense), 0, 1))
        return np.where(T < self.critical, share, 1 / (1 + (rho / self.critical_rho) ** 3))

    def melting(self, without_pressure):
        """Energies at which melting begins and ends in each row: the widest stretch in which heat hardly warms.
        `without_pressure`: density up to which these two are taken instead, and both."""
        upto, *ends = without_pressure
        out = np.empty((ROWS, 2))
        for i, rho in enumerate(rows):
            if rho < upto:
                out[i] = ends
                continue
            u, T, _, _ = self.along(rho)
            u, T = u[(T > 1300) & (T < 20000)], T[(T > 1300) & (T < 20000)]
            per_kelvin = np.gradient(u, T)
            steep = np.flatnonzero(per_kelvin > 1.8 * np.median(per_kelvin))
            stretches = np.split(steep, np.flatnonzero(np.diff(steep) > 3) + 1)
            widest = max(stretches, key=lambda s: u[s[-1]] - u[s[0]])
            out[i] = u[widest[0]], u[widest[-1]]
        k = int(np.searchsorted(rows, upto))
        out[k + 2:-2] = (out[k + 1:-3] + out[k + 2:-2] + out[k + 3:-1]) / 3  # the original's steps in temperature show
        return out

    def resampled(self, without_pressure):
        """Per row: floor energy, melting begins, melting ends, critical temperature. Then per cell: pressure over
        density, temperature, speed of sound, share of vapor. Energies in the solver's units, temperatures in 1000 K."""
        head, cells = np.empty((ROWS, 4)), np.empty((ROWS, COLUMNS, 4))
        head[:, 1:3] = self.melting(without_pressure) / UNIT_ENERGY
        head[:, 3] = self.critical / 1000
        for i, rho in enumerate(rows):
            u, T, P, c = self.along(rho)
            least = np.interp(COLDEST, T, u)
            head[i, 0] = least / UNIT_ENERGY
            at = least + columns
            kelvin = np.interp(at, u, T)
            slowest = np.sqrt(self.bulk * (0.25 if rho > 0.8 * self.reference else 0.0025))  # as in shared/eos.h
            cells[i] = np.stack([np.maximum(np.interp(at, u, P), 0) / rho / UNIT_ENERGY, kelvin / 1000,
                                 np.maximum(np.interp(at, u, c), slowest) / UNIT_SPEED, self.vapor(rho, kelvin)], 1)
        assert np.isfinite(head).all() and np.isfinite(cells).all() and (head[:, 2] > head[:, 1]).all()
        assert (np.diff(cells[:, :, 1], axis=1) >= 0).all()
        return np.concatenate([head, cells.reshape(-1, 4)])


def main():
    rock_path, iron_path, out = sys.argv[1:]
    rock = Table(rock_path, dense=4300, reference=3040, bulk=1.31e11 / 3500)
    iron = Table(iron_path, dense=9700, reference=6950, bulk=1.28e11 / 7800)
    table = np.concatenate([rock.resampled((2830, 2.827e6, 3.872e6)), iron.resampled((6480, 0.9768e6, 1.2359e6))])
    assert table.max() < 65504
    table.astype("<f2").tofile(out)


if __name__ == "__main__":
    main()
