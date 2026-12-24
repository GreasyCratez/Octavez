// octavez_programs.h - the built-in programs, as differences from the defaults. Shared by the plugin and the tests.
//
// SPDX-License-Identifier: MIT
#ifndef OCTAVEZ_PROGRAMS_H
#define OCTAVEZ_PROGRAMS_H

#include "octavez_params.h"

namespace ppz {

// The defaults, in ParamId order: what "Init" and a fresh instance play. Octavez.cpp takes them from here.
constexpr float kDefaults[kNumParams] = {
    0,  62, 0, 50, 58, 0,  0, 0,  0, 100, 0,  1,  40, 20, 0, 0, 0,  0, 0, 0, 0, 0, 0, 0, 0 };

struct Pv { int id = -1; float v = 0.0f; };
struct Program { const char* name; Pv list[14]; };

constexpr Program kPrograms[] = {
    { "Init", {} },
    { "Sunday Organ", { { kDry, 45 }, { kOct2Dn, 34 }, { kOct1Dn, 55 }, { kOct1Up, 60 }, { kOct2Up, 48 }, { kDetune, 18 }, { kDrive, 22 }, { kWidth, 55 } } },
    { "Sub Floor", { { kDry, 68 }, { kOct2Dn, 30 }, { kOct1Dn, 60 }, { kOct1Up, 0 }, { kTight, 32 } } },
    { "Twelve Strings", { { kDry, 66 }, { kOct1Dn, 0 }, { kOct1Up, 58 }, { kDetune, 30 }, { kTilt, 25 }, { kWidth, 80 } } },
    { "Slow Tide", { { kLevel, 0.6 }, { kDry, 48 }, { kOct2Dn, 0 }, { kOct1Dn, 55 }, { kOct1Up, 66 }, { kOct2Up, 50 }, { kAttack, 66 }, { kDetune, 45 }, { kFilter, 74 }, { kWidth, 90 } } },
    { "Ghost Choir", { { kLevel, -2.4 }, { kDry, 66 }, { kOct1Dn, 45 }, { kOct1Up, 70 }, { kOct2Up, 58 }, { kDryFx, 3 }, { kAttack, 48 }, { kFilter, 66 }, { kQ, 1 }, { kDetune, 60 }, { kWidth, 100 } } },
    { "Dub Pressure", { { kLevel, -1 }, { kDry, 56 }, { kOct2Dn, 26 }, { kOct1Dn, 70 }, { kOct1Up, 0 }, { kFilter, 44 }, { kQ, 1 }, { kDryFx, 2 }, { kDrive, 40 }, { kTight, 38 } } },
    { "Glass Toy", { { kLevel, -1.2 }, { kDry, 50 }, { kOct1Dn, 0 }, { kOct1Up, 60 }, { kOct2Up, 70 }, { kTilt, 40 }, { kDetune, 10 }, { kWidth, 70 } } },
    { "Deep Kit", { { kDry, 72 }, { kOct2Dn, 0 }, { kOct1Dn, 50 }, { kOct1Up, 0 }, { kTight, 48 }, { kDrive, 18 }, { kStereo, 1 } } },
    { "Roller Rink", { { kLevel, -1.8 }, { kDry, 55 }, { kOct1Dn, 58 }, { kOct1Up, 64 }, { kOct2Up, 40 }, { kDetune, 70 }, { kDrive, 48 }, { kFilter, 80 }, { kWidth, 60 } } },
    { "Vowel Pedal", { { kLevel, 1 }, { kDry, 62 }, { kOct1Dn, 60 }, { kOct1Up, 62 }, { kOct2Up, 30 }, { kFilter, 48 }, { kQ, 3 }, { kDryFx, 2 }, { kDrive, 25 } } },
    { "Bass Double", { { kLevel, -0.5 }, { kDry, 70 }, { kOct1Dn, 0 }, { kOct1Up, 52 }, { kOct2Up, 25 }, { kTilt, -35 }, { kDrive, 35 }, { kWidth, 20 } } },
    { "Cathedral Dust", { { kLevel, -0.8 }, { kDry, 30 }, { kOct2Dn, 44 }, { kOct1Dn, 64 }, { kOct1Up, 64 }, { kOct2Up, 60 }, { kAttack, 38 }, { kFilter, 70 }, { kDetune, 35 }, { kTilt, -30 }, { kWidth, 85 } } },
    { "Bent: Leaky Bag", { { kLevel, -0.8 }, { kDry, 60 }, { kOct1Dn, 58 }, { kOct1Up, 66 }, { kDetune, 25 }, { kFilter, 76 }, { kWidth, 80 }, { kBBag, 66 }, { kBend, 1 } } },
    { "Bent: Wrong Stops", { { kLevel, -1 }, { kDry, 50 }, { kOct1Dn, 50 }, { kOct1Up, 60 }, { kOct2Up, 66 }, { kDrive, 25 }, { kBStops, 1 }, { kBCross, 25 }, { kBend, 1 } } },
    { "Bent: Stairwell", { { kDry, 46 }, { kOct2Dn, 0 }, { kOct1Dn, 30 }, { kOct1Up, 66 }, { kFilter, 78 }, { kDetune, 20 }, { kWidth, 90 }, { kBRegen, 78 }, { kBend, 1 } } },
    { "Bent: Broken Reeds", { { kDry, 45 }, { kOct2Dn, 40 }, { kOct1Dn, 68 }, { kOct1Up, 50 }, { kBSlip, 55 }, { kBRot, 60 }, { kBXtal, 38 }, { kDrive, 30 }, { kBend, 1 } } },
};
constexpr int kNumPrograms = (int)(sizeof kPrograms / sizeof kPrograms[0]);

}  // namespace ppz

#endif
