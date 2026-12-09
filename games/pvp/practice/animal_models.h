#pragma once
#include "practice_deer_model.h"
#include "skinned_animal_model.h"

// GL models of the lobby animals. Destroy before the renderer shuts down.
struct AnimalModels {
    PracticeDeerModel deer;
    PracticeDeerModel prey;   // second instance: its own skinning cache
    SkinnedAnimalModel wolf;
    SkinnedAnimalModel godzilla;
    void destroy() { deer.destroy(); prey.destroy(); wolf.destroy(); godzilla.destroy(); }
};
inline AnimalModels gAnimalModels;
