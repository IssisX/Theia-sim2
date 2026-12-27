// The energy per time and mass that a shock front gives to particle `i`: what the viscosity of a shock would heat,
// wherever matter is being squeezed. Unlike the heating itself it is next to nothing where matter only shears. Nor can
// a front give more than the work of the pressure. The outermost particles of a planet always tremble a little, but
// under hardly any pressure, while a front that gets there has crossed the planet with more than these limits.
float frontPower(uint i) {
    float squeeze = max(-aux[i].z, 0.0), rho = thermo[i].x, pressure = max(thermo[i].y, 0.0) * rho * rho;
    return squeeze * min(pred[i].w * abs(thermo[i].z) * squeeze, pressure / rho) * smoothstep(0.005, 0.015, pressure);
}
