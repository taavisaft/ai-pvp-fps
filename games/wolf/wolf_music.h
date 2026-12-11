#pragma once

// Adaptive two-layer wolf soundtrack: calm wilderness roam + rhythmic run layer.
// Loads sounds/music/wolf_roam.wav and wolf_run.wav if present, otherwise synthesizes
// seamless stereo loops at startup.

struct WolfMusic {
    int roamTrack = -1;
    int runTrack = -1;
    float lastRunGain = -1.0f;

    void init();
    void update(float pace);
};
