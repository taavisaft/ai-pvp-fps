#include "wolf_music.h"
#include "audio.h"
#include "audio_spatial.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {
constexpr float TAU = 6.28318530718f;
constexpr int SR = AUDIO_SAMPLE_RATE;

float nextRand(uint32_t& s) {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return float(s >> 16) / 32768.0f - 1.0f;
}

// Snap oscillator frequency to exact integer cycles over `dur` for click-free looping.
float snapHz(float hz, float dur) {
    return std::max(1.0f, roundf(hz * dur)) / dur;
}

void buildRoamTrack(std::vector<float>& out, int& frames) {
    constexpr float dur = 24.0f;
    frames = int(dur * SR);
    const int fade = SR * 2;
    const int total = frames + fade;
    out.assign(size_t(frames) * 2, 0.0f);

    const float fD2L = snapHz(73.42f, dur);
    const float fD2R = fD2L + 1.0f / dur;
    const float fA2L = snapHz(110.00f, dur);
    const float fA2R = fA2L - 1.0f / dur;
    const float fD3  = snapHz(146.83f, dur);

    struct Note { float start, len, hz, pan, amp; };
    const Note notes[] = {
        { 2.0f, 5.2f, 220.00f, -0.35f, 0.055f }, // A3
        { 8.2f, 5.0f, 174.61f,  0.30f, 0.050f }, // F3
        {14.0f, 4.8f, 164.81f, -0.25f, 0.045f }, // E3
        {19.2f, 4.4f, 293.66f,  0.40f, 0.040f }, // D4
    };

    // Stereo filtered breeze generated with tail for seamless wrap crossfade.
    std::vector<float> wind(size_t(total) * 2, 0.0f);
    uint32_t seedL = 0x51a7c31du, seedR = 0x9b42e107u;
    float lp1L = 0, lp2L = 0, lp1R = 0, lp2R = 0;
    for (int i = 0; i < total; ++i) {
        float t = float(i) / SR;
        float swell = 0.55f + 0.45f * sinf(TAU * (t / 12.0f));
        float cut = 0.025f + 0.020f * swell;
        lp1L += (nextRand(seedL) - lp1L) * cut;
        lp2L += (lp1L - lp2L) * cut;
        lp1R += (nextRand(seedR) - lp1R) * cut;
        lp2R += (lp1R - lp2R) * cut;
        wind[2 * i]     = lp2L * 0.22f * swell;
        wind[2 * i + 1] = lp2R * 0.22f * swell;
    }

    for (int i = 0; i < frames; ++i) {
        float t = float(i) / SR;
        float lfo1 = 0.65f + 0.35f * sinf(TAU * (t / 12.0f));
        float lfo2 = 0.55f + 0.45f * sinf(TAU * (t / 8.0f) + 1.1f);
        float lfo3 = 0.40f + 0.40f * sinf(TAU * (t / 24.0f) - 0.7f);

        float padL = 0.14f * lfo1 * sinf(TAU * fD2L * t)
                   + 0.08f * lfo2 * sinf(TAU * fA2L * t)
                   + 0.04f * lfo3 * sinf(TAU * fD3 * t);
        float padR = 0.14f * lfo1 * sinf(TAU * fD2R * t)
                   + 0.08f * lfo2 * sinf(TAU * fA2R * t)
                   + 0.04f * lfo3 * sinf(TAU * fD3 * t);

        float melL = 0.0f, melR = 0.0f;
        for (const auto& n : notes) {
            if (t >= n.start && t < n.start + n.len) {
                float u = (t - n.start) / n.len;
                float env = sinf(3.14159265f * u);
                env *= env;
                float s = (0.78f * sinf(TAU * n.hz * t) + 0.22f * sinf(TAU * 2.0f * n.hz * t))
                        * env * n.amp;
                melL += s * (0.5f - 0.5f * n.pan);
                melR += s * (0.5f + 0.5f * n.pan);
            }
        }

        float wL = wind[2 * i], wR = wind[2 * i + 1];
        if (i < fade) {
            float a = float(i) / float(fade);
            wL = wL * a + wind[2 * (frames + i)] * (1.0f - a);
            wR = wR * a + wind[2 * (frames + i) + 1] * (1.0f - a);
        }

        out[2 * i]     = padL + melL + wL;
        out[2 * i + 1] = padR + melR + wR;
    }
}

void buildRunTrack(std::vector<float>& out, int& frames) {
    constexpr float dur = 12.0f;
    constexpr int beats = 20; // 100 BPM
    constexpr float beatDur = dur / beats;
    frames = int(dur * SR);
    out.assign(size_t(frames) * 2, 0.0f);

    const float fD2 = snapHz(73.42f, dur);
    const float fA2 = snapHz(110.00f, dur);
    uint32_t seed = 0x31415926u;
    float skinLp = 0.0f;

    for (int i = 0; i < frames; ++i) {
        float t = float(i) / SR;
        int beat = int(t / beatDur);
        float bt = t - beat * beatDur;
        static const float accents[4] = { 1.0f, 0.42f, 0.72f, 0.38f };
        float acc = accents[beat % 4];

        // Warm frame-drum thump.
        float pitch = 88.0f - 38.0f * (1.0f - expf(-bt * 24.0f));
        float body = sinf(TAU * pitch * bt) * expf(-bt * 11.0f);
        skinLp += (nextRand(seed) - skinLp) * 0.12f;
        float tap = skinLp * expf(-bt * 38.0f) * 0.35f;
        float drum = (body * 0.24f + tap) * acc;

        // Low rhythmic pulse swell.
        float pulse = 0.45f + 0.55f * sinf(TAU * (t / (beatDur * 2.0f)));
        float ost = (0.10f * sinf(TAU * fD2 * t) + 0.06f * sinf(TAU * fA2 * t)) * pulse;

        float pan = (beat % 2 == 0) ? -0.15f : 0.15f;
        out[2 * i]     = drum * (0.55f - pan) + ost;
        out[2 * i + 1] = drum * (0.55f + pan) + ost;
    }
}
} // namespace

void WolfMusic::init() {
    roamTrack = audioMusicLoadWav("sounds/music/wolf_roam.wav");
    if (roamTrack < 0) {
        std::vector<float> pcm;
        int frames = 0;
        buildRoamTrack(pcm, frames);
        roamTrack = audioMusicCreate(pcm.data(), frames);
    }

    runTrack = audioMusicLoadWav("sounds/music/wolf_run.wav");
    if (runTrack < 0) {
        std::vector<float> pcm;
        int frames = 0;
        buildRunTrack(pcm, frames);
        runTrack = audioMusicCreate(pcm.data(), frames);
    }

    if (roamTrack >= 0) audioMusicPlay(0, roamTrack, 0.45f, 2.0f, true);
    if (runTrack >= 0) audioMusicPlay(1, runTrack, 0.0f, 0.0f, true);
    lastRunGain = 0.0f;
}

void WolfMusic::update(float pace) {
    if (runTrack < 0) return;
    float runT = std::clamp((pace - 3.2f) / 6.0f, 0.0f, 1.0f);
    float runGain = runT * 0.40f;
    if (fabsf(runGain - lastRunGain) < 0.025f) return;
    lastRunGain = runGain;
    audioMusicSetLayerVolume(1, runGain, 0.8f);
    audioMusicSetLayerVolume(0, 0.45f - 0.10f * runT, 0.8f);
}
