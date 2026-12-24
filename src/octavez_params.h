// octavez_params.h - the parameter list and what every control means in numbers. Shared by the plugin and the tests.
//
// SPDX-License-Identifier: MIT
#ifndef OCTAVEZ_PARAMS_H
#define OCTAVEZ_PARAMS_H

#include <algorithm>
#include <cmath>

namespace ppz {

// Permanent once released: only ever append.
enum ParamId {
    kLevel,                                                    // the big corner knob (ours: output level)
    kDry, kOct2Dn, kOct1Dn, kOct1Up, kOct2Up,                  // VOICE MIX faders
    kDryFx, kQ,                                                // the two buttons
    kAttack, kFilter, kDetune,                                 // EFFECTS faders
    kEngage,                                                   // right footswitch
    kWidth, kTight, kTilt, kDrive, kStereo,                    // control deck (ours)
    kBSlip, kBCross, kBRot, kBRegen, kBBag, kBXtal, kBStops, kBend,   // BENT
    kNumParams
};

struct Settings {
    float v[kNumParams] = {};
    float operator[](int i) const { return v[i]; }
};

// Faders: 0 = off, 75 = as loud as the input, 100 = +5 dB
inline float faderGain(float v) { v = std::min(100.0f, std::max(0.0f, v)) / 75.0f; return v * v; }
inline float attackSec(float v) { return v < 0.5f ? 0.0f : 0.02f * std::pow(150.0f, (v - 0.5f) / 99.5f); }     // 20 ms .. 3 s
inline float filterHz(float v) { return 90.0f * std::pow(200.0f, std::min(100.0f, std::max(0.0f, v)) * 0.01f); } // 90 Hz .. 18 kHz
inline float detuneCents(float v) { return v < 0.5f ? 0.0f : 2.0f + 24.0f * std::pow(v * 0.01f, 1.4f); }          // 2 .. 26 cents each way
inline float tightHz(float v) { return 18.0f * std::pow(11.0f, std::min(100.0f, std::max(0.0f, v)) * 0.01f); }   // 18 .. 198 Hz
constexpr float kResonance[4] = { 0.62f, 1.5f, 3.4f, 7.5f };   // the Q button

}  // namespace ppz

#endif
