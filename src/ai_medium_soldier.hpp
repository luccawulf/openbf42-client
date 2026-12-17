// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_plan.hpp"
#include "scene.hpp"

namespace bf {
struct AiLiveInformation;
struct AiMobileProperty;
struct AiMediumSoldierGround {
    float height;
    V3 normal;
    float fallStep;
};
// BFEnvironment+0xb8 supplies the surface, normal and fall distance together.
// The selected AIObjectReal may obtain its position separately from Information.
struct AiMediumSoldierServices {
    std::function<void(const AiLiveInformation&)> disablePhysics;
    // Battle Royale's jumpers are far over the ground this entry would walk them along: not before they are down.
    std::function<bool()> aloft;
    std::function<V3(const AiLiveInformation&)> objectPosition;
    std::function<M4(const AiLiveInformation&)> objectTransform;
    std::function<const AiMobileProperty&(const AiLiveInformation&)> mobileProperty;
    std::function<double()> timeIncrease;
    std::function<int(const AiLiveInformation&)> currentSoldierPose;
    std::function<AiMediumSoldierGround(float,float)> ground;
    std::function<void(const AiLiveInformation&,const M4&)> setTransform;
};
bool originalAiMediumSoldierObjectEntry(AiPlanStatement&,AiPlanContext&,AiPlanFlow&);
bool originalAiMediumSoldierPointEntry(AiPlanStatement&,AiPlanContext&,AiPlanFlow&);
}
