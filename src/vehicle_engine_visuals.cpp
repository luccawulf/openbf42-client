// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_engine_visuals.hpp"
#include "soldier_look.hpp"
#include "collision_transform.hpp"
#include <algorithm>
#pragma STDC FP_CONTRACT OFF
namespace bf {
VehicleEngineVisual::VehicleEngineVisual(const VehicleEngineRender& definition):
    engineNode(definition.engineNode),lodNode(definition.lodNode),comparisons(definition.comparisons) {
    demand(definition.levels.size()==comparisons.size()+1&&std::is_sorted(comparisons.begin(),comparisons.end()),"Invalid engine visual selector");
    // CompareLodSelector::init squares the authored comparisons while copying them (BF1942 Linux 0x8212d2c,
    // Vietnam 0x82c0632). lower_bound then looks up |revs| itself, so the blurred disc takes over early:
    // a Huey's tail rotor settles at .572, above .6 squared and below .6.
    for(float& comparison:comparisons)comparison*=comparison;
    for(const auto& level:definition.levels){demand(!level.empty(),"Empty engine visual tree");relative.push_back(level.front().relative);}
}
float VehicleEngineVisual::increment(float rpm) {
    demand(std::isfinite(rpm),"Nonfinite propeller RPM");
    // 0x4d4d4..0x4d578: promoted float absRPM compares with DOUBLE 0.08.
    // The following fmuls takes 400.f or 20.f. There is no dt multiplier.
    return rpm*(double(std::abs(rpm))<.08?400.f:20.f);
}
static M4 advanceBlade(M4 pose,float degrees){
    simd::float3x3 basis{pose.columns[0].xyz,pose.columns[1].xyz,pose.columns[2].xyz};
    // roll(current, increment): same setRotateAboutLine/makeOrthonormalBasis/
    // setRotateZDeg/rotMult arithmetic already recovered for object placement.
    basis=originalRotateAboutAxis(basis,basis.columns[2],degrees);
    for(unsigned i=0;i<3;++i)pose.columns[i].xyz=basis.columns[i];
    return pose;
}
M4 VehicleEngineVisual::rollSelected(M4 pose,float rpm){return advanceBlade(pose,increment(rpm));}
void VehicleEngineVisual::update(float rpm){update(rpm,increment(rpm));}
void VehicleEngineVisual::update(float rpm,float degrees) {
    demand(std::isfinite(rpm)&&std::isfinite(degrees),"Nonfinite propeller animation");
    // CompareLodSelector calls lower_bound: equality retains the lower LOD.
    selected=size_t(std::lower_bound(comparisons.begin(),comparisons.end(),std::abs(rpm))-comparisons.begin());
    relative.at(selected)=advanceBlade(relative.at(selected),degrees);
    ++updates;
}
std::vector<M4> vehicleEngineLevelWorld(const VehicleEngineRender& definition,const VehicleEngineVisual& state,
    size_t level,M4 lodWorld) {
    std::vector<M4> poses;
    for(const auto& node:definition.levels.at(level)) {
        const auto& relative=node.parent<0?state.relative.at(level):node.relative;
        poses.push_back(originalMatrixMultiply(relative,node.parent<0?lodWorld:poses.at(size_t(node.parent))));
    }
    return poses;
}
VehicleEngineVisuals::VehicleEngineVisuals(const VehicleModel& model) {
    for(const auto& definition:model.engineRender)engines.emplace_back(definition);
}
void VehicleEngineVisuals::update(size_t node,float rpm) {
    for(auto& state:engines)if(state.engineNode==node&&!state.modDriven)state.update(rpm);
}
}
