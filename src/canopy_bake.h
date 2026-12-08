#pragma once
#include "vegetation.h"
#include <algorithm>

inline float canopyCrown(const Vegetation::Tree& tree) {
    return tree.scale * trainingTreeWidth(tree.type) * .48f;
}
inline float canopyRoot(const Vegetation::Tree& tree) {
    return std::clamp(tree.scale * .16f, 1.2f, 3.2f);
}

#ifdef __APPLE__
void primeMetalCanopy();
bool bakeMetalCanopy(const std::vector<Vegetation::Tree>& trees, int side, float half,
                     float texel, glm::vec2 away, float slope, bool verify, std::vector<uint8_t>& pixels);
#endif
