// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_cover_runtime.hpp"
#include "ai_infantry_fire_target.hpp"
#include "ai_information_grid.hpp"
#include "ai_pathfinding_setup.hpp"
#include "ai_path_geometry.hpp"
#include "ai_strategic_area.hpp"
namespace bf {
struct AiCoverSelectionPhysical {
    std::function<GeometryBounds()> localBounds;
    std::function<float()> radius; // IPIPhysical virtual+0x28, not smallestRadius
};
// One actual Real/observed Known generation. Physical callbacks must belong to
// that Information; the Cover object is the actual AIObject's shared runtime.
struct AiCoverSelectionInformation:AiFireTargetInformation {
    std::optional<AiCoverSelectionPhysical> physical;
    const AiCoverObject* cover=nullptr;
    std::function<const std::string&()> objectTemplateName;
};
struct AiCoverSelectionServices {
    std::function<const AiCoverSelectionInformation*()> current;
    std::function<const AiCoverSelectionInformation*(uint32_t)> resolve;
    std::function<int()> side;
    std::function<AiInformationGrid&(int,bool primary)> grid;
    std::function<const AiCoverSelectionInformation&(void*)> gridInformation;
    // Actual current Mobile object/template, not an equipment-name lookup.
    // A missing Mobile is represented by current().mobile being absent.
    std::function<const AiMobileProperty&()> actualMobileProperty;
    // SAI::getBotOrderedPos -> manager getStrategicObject. Queried even when
    // useAssignedArea=false. Null means genuinely no assigned strategic area.
    std::function<const AiStrategicAreaSpatial*()> assignedArea;
    const AiPathfindingSetup* navigation=nullptr;
    std::function<bool(uint32_t,uint8_t)> isOrderedObject;
    std::function<float()> orderedMemoryFactor;
};
// Exact InfoCoverPredicate. It reads Information types before Cover presence;
// static type0x80000 bypasses side and aircraft/ship type exclusions.
bool originalAiCoverCandidate(const AiCoverSelectionInformation&,int side);
// Append-only primary then secondary queries; each visits neutral before own
// side and retains duplicate handles, exactly as BFEnvironment::getCover.
void originalAiNearbyCover(std::vector<uint32_t>&,const AiCoverSelectionServices&);
// AIPathfinding virtual+0x54, using its actual minimum local map and original
// first-valid-point line traversal. Output is unchanged on failure.
bool originalAiCoverTraceValidPoint(const AiPathfindingSetup&,int searchType,
    AiMapPoint start,AiMapPoint end,AiMapPoint& output);
struct AiGroundCoverChoice {
    uint32_t handle=UINT32_MAX;V3 point{};float multiplier=1;
};
AiGroundCoverChoice originalAiGroundVehicleCover(V3 danger,ObjectNode* excluded,
    const std::function<float(uint32_t)>& orderWeight,const AiCoverSelectionServices&);
// Boolean result of the original box-intersections helper. Preserve its early
// X-containment success, which does not check the Z intervals.
bool originalAiCoverStrategicIntersection(AiMapPoint lowA,AiMapPoint highA,
    AiMapPoint lowB,AiMapPoint highB);
// BBTakeCoverInfantry::getCoverObject0x6d9154. selected is reset to UINT_MAX
// and multiplier to1; point/rawDot remain untouched without a winner. Portal
// destinations have y=0. This does not admit the separate plan's out-of-bounds
// positive-portal extent read, nor synthesize strategic/Physical providers.
bool originalAiSelectCoverObject(V3 danger,const AiFireTargetInformation* excluded,
    bool allowTowardDanger,bool useAssignedArea,uint8_t behavior,
    uint32_t& selected,V3& point,float& rawDot,float& multiplier,
    const AiCoverSelectionServices&);
}
