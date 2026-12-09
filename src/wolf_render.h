#pragma once
#include "skinned_animal_model.h"
#include <glm/glm.hpp>

class Renderer;

// Wolf body from QuadrupedGait/QuadrupedBody joints: skinned mesh, or boxes when
// the mesh is missing. jaw 0..1 open, ears -1 back .. 1 pricked.
void drawWolfBody(Renderer& r, const glm::vec3* joints, float jaw, float ears);

// Shared wolf mesh: init("wolf") once; destroy before the renderer shuts down.
inline SkinnedAnimalModel gWolfModel;
