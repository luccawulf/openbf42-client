// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
namespace bf::ce {
struct WheelSpring {
    unsigned flags;
    float stiffness, damping;
};
struct WheelSettings {
    // Defaults support maps imported with build 202's four-wheel manifest.
    float thrustFactor=.002f, steeringNumerator=.05f;
    std::array<WheelSpring,4> springs{{{14,.1f,.75f},{14,.1f,.75f},{6,.2f,.75f},{6,.2f,.75f}}};
    unsigned ignitionTicks=0;
    bool independentSteering=false;
};
}
