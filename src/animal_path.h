#pragma once
#include <glm/glm.hpp>

// Straight-line clearance for lobby animals: arena edge, pond, map boxes, trunks.
bool animalClearPath(glm::vec3 from, glm::vec3 to, float footprint);
