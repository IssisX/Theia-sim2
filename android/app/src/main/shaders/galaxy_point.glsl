// How many dots a point in the picture of galaxies is wide: as many as it should be, but no more than the GPU can draw. Some can only
// draw points of a single dot.
float pointOf(float wanted) { return clamp(wanted, 1.0, max(fr.starlight.w, 1.0)); }
