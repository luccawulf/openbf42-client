// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <optional>
#include <string>
#include <vector>
namespace bf::ce {
struct WheelSpring {
    unsigned flags;
    float stiffness, damping;
};
struct WheelSettings {
    // Defaults support maps imported with build 202's four-wheel manifest.
    float thrustFactor=.002f, steeringNumerator=.05f;
    std::array<WheelSpring,6> springs{{{14,.1f,.75f},{14,.1f,.75f},{6,.2f,.75f},{6,.2f,.75f}}};
    unsigned ignitionTicks=0;
    bool independentSteering=false;
    float steeringLimit=.02f,reverseLimit=-1.f;
    bool fuelBeforeInput=false;
    struct TrackDrive {float axialDrag,lateralDrag,ratio;float textureDirection=0;};
    std::optional<TrackDrive> tracks;
    std::string steeringNode;
    std::vector<std::array<float,4>> steeringFrames;
    struct BoatDrive {unsigned count; float axialDrag,ratio,inertia; bool waterHull;
        float clearanceLimit=0,clearanceReset=0,initialLift=0;bool burnsFuel=true;float lateralDrag=.025f,floatDrag=.025f;
        std::string propeller,divePlane;};
    std::optional<BoatDrive> boat;
    unsigned partCount()const{return boat?boat->count:tracks?2:4;}
    float axialDrag()const{return boat?boat->axialDrag:tracks?tracks->axialDrag:.00015f;}
    float lateralDrag()const{return boat?boat->lateralDrag:tracks?tracks->lateralDrag:.00025f;}
};
}
