// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_model.hpp"
namespace bf {
// PhysicsEngine's first-child visual branch. Comparison alternatives retain
// independent matrices; changing LOD neither transfers nor resets their phase.
struct VehicleEngineVisual {
    size_t engineNode=0,lodNode=0,selected=0;
    uint64_t updates=0;
    bool modDriven=false;
    std::vector<float> comparisons;
    std::vector<M4> relative;
    explicit VehicleEngineVisual(const VehicleEngineRender&);
    void update(float rpm);
    void update(float rpm,float degrees);
    static float increment(float rpm);
    static M4 rollSelected(M4,float rpm);
};
// Shared rendering/effect transforms, including inactive levels whose rotation
// phase is retained by the original LodObject.
std::vector<M4> vehicleEngineLevelWorld(const VehicleEngineRender&,const VehicleEngineVisual&,
    size_t level,M4 lodWorld);
class VehicleEngineVisuals {
public:
    std::vector<VehicleEngineVisual> engines;
    explicit VehicleEngineVisuals(const VehicleModel&);
    // Once per actual PhysicsEngine::updatePhysics, after its RPM/water work.
    // It is intentionally independent of render dt and engine-running flags.
    void update(size_t engineNode,float rpm);
};
}
