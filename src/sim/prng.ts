/**
 * Deterministic Mulberry32 PRNG for reproducible planetary collision experiments.
 */
export class DeterministicRNG {
  private state: number;

  constructor(seed: number) {
    this.state = (seed >>> 0) || 1337;
  }

  seed(s: number): void {
    this.state = (s >>> 0) || 1337;
  }

  getState(): number {
    return this.state;
  }

  /** Returns float uniformly distributed in [0, 1). */
  next(): number {
    this.state |= 0;
    this.state = (this.state + 0x6d2b79f5) | 0;
    let t = Math.imul(this.state ^ (this.state >>> 15), 1 | this.state);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  }

  /** Returns float in [-1, 1). */
  signed(): number {
    return this.next() * 2 - 1;
  }
}
