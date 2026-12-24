#version 460
layout(location = 0) in vec2 vUv;
void main() {
    if (dot(vUv, vUv) > 1.0) discard;
}
