#version 330 core
in vec2 uv0;
in vec2 uv1;
in vec2 uv2;
flat in vec2 cell0;
flat in vec2 cell1;
flat in vec2 cell2;
flat in vec3 weights;
uniform sampler2D impTex;

float frameAlpha(vec2 cell, vec2 uv) {
    const float pad = 0.5 / 128.0;
    return texture(impTex, (cell + clamp(uv, pad, 1.0-pad)) / 8.0).a;
}

void main() {
    float coverage = frameAlpha(cell0, uv0) * weights.x
                   + frameAlpha(cell1, uv1) * weights.y
                   + frameAlpha(cell2, uv2) * weights.z;
    if (coverage < 0.30) discard;
}
