// For the view from Earth in a scene of galaxies.
//
// From within a galaxy a particle right beside the eye would be a million stars in one place. What is that near is left out, and the
// few thousand stars that the eye sees around it are painted instead, see galaxy_far.vert.
float farEnough(vec3 rel) { return mix(1.0, smoothstep(0.10, 0.60, length(rel)), fr.ground.w); }
