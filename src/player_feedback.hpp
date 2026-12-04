// SPDX-License-Identifier: GPL-3.0-or-later
// What the player feels this frame, for rumble on iOS. The renderer fills it from what the
// game already tracks. docs/superpowers/specs/2026-12-04-ios-rumble-gyro-design.md
#pragma once
#include <cstddef>
#include <vector>

namespace bf {
struct PlayerFeedback {
    bool playing=false;                      // alive and in the game: no menu, not paused
    float soldierHealth=-1,vehicleHealth=-1; // 0 to 1; -1 when there is none
    size_t shots=0;float shotKick=0;         // every shot so far, and how hard the latest kicks (degrees)
    std::vector<float> explosionDistances,explosionRadii; // blasts since the last frame, in metres
    float engine=0;                          // 0 to 1: the land or water vehicle the player is in, by speed
};
}
