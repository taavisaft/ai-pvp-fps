#pragma once
#include <glm/glm.hpp>

// Straight-line clearance for lobby animals: arena edge, pond, map boxes, trunks.
// solids = false leaves boxes and trunks to the caller (a mover that slides along them).
bool animalClearPath(glm::vec3 from, glm::vec3 to, float footprint, bool solids = true);
