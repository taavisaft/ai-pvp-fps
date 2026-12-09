#pragma once
#include <glm/glm.hpp>

struct Frustum;
struct Renderer;

// Walking Shin Godzilla in the offline lobby (open fields east of the road).
class LobbyGodzilla {
public:
    void reset();
    void tick(float dt);
    void draw(Renderer& r, const Frustum& frustum) const;
    glm::vec3 position() const { return pos; }

private:
    glm::vec3 pos{335.0f, 10.0f, 90.0f};
    float yawDeg = 0.0f;     // degrees; +Z forward at 0
    float pathAngle = 0.0f;  // radians along the field patrol loop
    float stridePhase = 0.0f;
    float animTime = 0.0f;
};
