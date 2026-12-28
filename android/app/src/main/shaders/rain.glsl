// Rock that falls back to Earth. A particle is a piece hundreds of kilometers across, so it burns all the way down
// through the vapor that the impact left around Earth, and lands like the largest of asteroids. Needs front.glsl.
const float LANDING = 0.01;  // energy of the shock that makes one

// Whether a shock comes from a landing: see publish() for `front`. `r`: distance from Earth's center. Deep in the rock it
// does not, nor before rock has had time to come back: that is the blast's own.
bool landed(vec3 front, float r, float rho, float surface) {
    float blast = front.x < fr.rain.y ? fr.rain.y : fr.rain.w;  // time since the one before this shock
    return fr.rain.x > 0.0 && front.z > 0.0 && blast - front.x > FALLS_BACK && front.y > LANDING &&
           r < 1.5 * fr.planet.w && (surface > 0.12 || condensedShare(rho) < 0.5);
}

// How hot rock burns that falls this fast, as the energy of a shock. The simulation does not have that thin vapor.
float burn(float r, float fall) {
    if (fr.rain.x <= 0.0 || fall < 0.3) return 0.0;
    return 0.1 * fr.rain.x * fall * fall * fall * exp(-max(r - fr.planet.w, 0.0) / 0.12);
}
// As a shock that is the younger the hotter it burns: from red high up to white just above the ground.
uint packBurn(float heat) { return packShown(mix(0.40, 0.05, min(pow(10.0 * heat, 1.0 / 3.0), 1.0)), heat); }

// Light of a landing over time, and the size of its fireball in radii of the ball.
float landingPulse(float t) {
    return smoothstep(-FRONT_RISE, 0.0, t) * (0.8 * exp(-max(t, 0.0) / 0.03) + 0.2 * exp(-max(t, 0.0) / 0.13));
}
float landingSize(float t) { return 1.2 + 2.8 * (1.0 - exp(-max(t, 0.0) / 0.08)); }

// The way of a ray through a ball, with the eye at `o` from its center: half its length, and how far ahead its middle is.
// No length if the ball lies behind the eye.
vec2 throughBall(vec3 o, vec3 ray, float radius) {
    float b = dot(o, ray), s = sqrt(max(b * b - dot(o, o) + radius * radius, 0.0));
    return b < s ? vec2(s, -b) : vec2(0.0);
}
