#pragma once
#include "physics.h"

// Fans one bullet sweep out to several offline targets; the nearest hit wins.
struct PracticeTargets {
    static constexpr int Max = 4;
    PracticeBulletTarget list[Max];
    int count = 0;

    void add(const PracticeBulletTarget& target) { if (count < Max) list[count++] = target; }
    PracticeBulletTarget combined() {
        return {this,
            [](const void* context, const glm::vec3& a, const glm::vec3& b, float& best) {
                const auto& t = *static_cast<const PracticeTargets*>(context);
                int hit = -1;
                for (int i = 0; i < t.count; ++i) {
                    int region = t.list[i].sweep(t.list[i].context, a, b, best);
                    if (region >= 0) hit = i * 1000 + region;
                }
                return hit;
            },
            [](void* context, int code, const glm::vec3& direction) {
                auto& t = *static_cast<PracticeTargets*>(context);
                t.list[code / 1000].hit(t.list[code / 1000].context, code % 1000, direction);
            }};
    }
};
