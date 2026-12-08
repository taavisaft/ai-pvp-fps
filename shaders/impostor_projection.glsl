const float GRID_N = 8.0;
const float GRID_M = GRID_N - 1.0;

vec2 projectFrame(vec2 cellIdx, vec3 offL) {
    vec2 e = (cellIdx / GRID_M) * 2.0 - 1.0;
    float x = (e.x + e.y) * 0.5;
    float z = (e.x - e.y) * 0.5;
    float y = max(1.0 - abs(x) - abs(z), 0.0);
    vec3 d = normalize(vec3(x, y, z));
    vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), d));
    vec3 up = cross(d, right);
    return vec2(dot(offL, right), dot(offL, up)) * 0.5 + 0.5;
}

void impostorViews(vec3 direction, out vec2 cell0, out vec2 cell1, out vec2 cell2, out vec3 weights) {
    vec3 hemi = vec3(direction.x, max(direction.y, 0.0), direction.z);
    float l1 = max(abs(hemi.x) + abs(hemi.y) + abs(hemi.z), 0.0001);
    vec2 oct = hemi.xz / l1;
    vec2 grid = clamp(vec2(oct.x + oct.y, oct.x - oct.y) * 0.5 + 0.5, 0.0, 1.0) * GRID_M;
    vec2 cell = min(floor(grid), vec2(GRID_M - 1.0));
    vec2 f = grid - cell;
    bool upper = f.x >= f.y;
    cell0 = cell;
    cell1 = upper ? cell + vec2(1.0, 0.0) : cell + vec2(0.0, 1.0);
    cell2 = cell + vec2(1.0, 1.0);
    weights = upper ? vec3(1.0 - f.x, f.x - f.y, f.y)
                    : vec3(1.0 - f.y, f.y - f.x, f.x);
}
