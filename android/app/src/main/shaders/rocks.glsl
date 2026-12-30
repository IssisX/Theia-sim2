// The shape of broken rocks: balls with flat faces cut off at random.
const int FACES = 7;  // pairs of them
vec3 faceAt(int j) {
    return j == 0 ? vec3(1.0, 0.0, 0.0) : j == 1 ? vec3(0.0, 1.0, 0.0) : j == 2 ? vec3(0.0, 0.0, 1.0) :
           0.57735 * vec3((j & 1) == 0 ? 1.0 : -1.0, j < 5 ? 1.0 : -1.0, 1.0);
}

// Where a ray meets the nearest of `rocks` rocks. `way`: from the eye to the frame, `eye`: the eye from their middle, both as the
// rocks lie and in their size, `dice`: a number of their own, `molten`: how round they are. Out: how far along `way` it is, a number
// that is different for each, which way its face looks, and where on a ball of its own size.
bool nearestRock(vec3 way, vec3 eye, uint dice, int rocks, float molten, out float best, out float vary, out vec3 n, out vec3 at) {
    float to[FACES], along[FACES];
    for (int j = 0; j < FACES; ++j) {
        to[j] = dot(faceAt(j), eye);
        float a = dot(faceAt(j), way);
        along[j] = 1.0 / (abs(a) < 1e-5 ? 1e-5 : a);
    }

    best = 1e9;
    vary = 0.5;
    n = at = vec3(0.0);
    float a = dot(way, way);
    for (int k = 0; k < rocks; ++k) {
        uint h = hashId(dice + uint(k) * 0x9E3779B9u), g = hashId(h);
        float size = rocks == 1 ? 1.14 : k == 0 ? 0.80 : 0.34 + 0.30 * float(g & 255u) / 255.0;
        vec3 c = rocks == 1 ? vec3(0.0) : (vec3((g >> 8) & 255u, (g >> 16) & 255u, g >> 24) / 127.5 - 1.0) * (k == 0 ? 0.25 : 0.62);
        vec3 o = eye - c;
        float b = dot(o, way), disc = b * b - a * (dot(o, o) - size * size);
        if (disc <= 0.0) continue;
        float s = sqrt(disc), near = (-b - s) / a, far = (-b + s) / a;
        if (near >= best) continue;
        int face = -1;
        for (int j = 0; j < FACES; ++j) {
            vec2 cut = vec2((h >> (4 * j)) & 3u, (h >> (4 * j + 2)) & 3u) / 3.0;
            cut = size * mix(mix(vec2(0.62), vec2(0.96), cut), vec2(1.1), molten);
            float q = dot(faceAt(j), c) - to[j], t0 = (q - cut.x) * along[j], t1 = (q + cut.y) * along[j];
            if (min(t0, t1) > near) {
                near = min(t0, t1);
                face = j;
            }
            far = min(far, max(t0, t1));
        }
        if (near >= far || near >= best) continue;
        best = near;
        vary = float(h >> 28) / 15.0;
        vec3 x = o + way * near;
        at = x / size;
        n = face < 0 ? normalize(x) : faceAt(face) * (along[face] > 0.0 ? -1.0 : 1.0);
    }
    return best < 1e8;
}
