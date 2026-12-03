// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_plan.hpp"
#include "ai_template_registry.hpp"
#include "scene.hpp"
#include <functional>
namespace bf {
// InformationReal and IAIEnvironment ask the terrain for both the ground and water.
struct AiPilotGround {
    std::function<float(float,float)> groundHeight,waterHeight;
};
float originalAiPilotAltitude(V3 position,const AiPilotGround&);
float originalAiPilotAltitudeAhead(V3 position,V3 displacement,const AiPilotGround&);
struct AiPilotWaypoint {
    V3 direction;
    float distance,clearanceDeficit,clearance,speed;
    bool takingOff;
};
AiPilotWaypoint originalAiPilotWaypoint(const M4&,V3 velocity,float speed,float maxSpeed,V3 target,
    float desiredClearance,bool& airborne,const AiPilotGround&,bool airEquipment=true);
void originalAiPlaneWaypointControls(const AiPilotWaypoint&,const M4&,V3 angularVelocity,
    const AiControlProperty&,const AiControl3dProperty&,AiPlayerInput&,float minimumThrottle=1,bool aimMode=false);
// PlaneControl::aimAtDirection has a distinct, 50m clearance probe and takeoff
// direction. It shares the final aircraft axes with towardsPoint.
AiPilotWaypoint originalAiPilotAim(const M4&,V3 velocity,float speed,float maxSpeed,V3 direction,
    float desiredClearance,bool& airborne,const AiPilotGround&,bool airEquipment=true);
// ControlFunctions::updateLinear. delta is the original IAITimer increase;
// prediction and thresholdScale are not inferred from rendered frame time.
float originalAiUpdateLinear(float desired,float current,float previous,float output,
    float gain,float prediction,float thresholdScale,double delta);
struct AiPlaneFlightFrame {
    M4 pose;
    V3 velocity,angularVelocity;
    float speed,maxSpeed;
    const AiControlProperty& base;
    const AiControl3dProperty& flight;
    bool airEquipment=true; // Current Information type bit 4, checked by the bot airborne event.
    float turnRadius=0; // Authored Mobile +0xc; used by the bombing escape plan.
};
// Optional local-mod input to the hosted pilot. This belongs to the AI plan,
// before the same pilot controls and rotor simulation used by human players.
struct AiPilotRoute {
    const AiPlaneFlightFrame& frame;
    V3 destination; // World waypoint for travel, relative firing vector for aim.
    float heightAboveSurface;
    bool airborne;
    const AiPilotGround& terrain;
    bool aiming=false;
};
struct AiPilotRouteInput {
    float throttle=0,pitch=0,roll=0,yaw=0;
    bool airborne=false;
    std::optional<V3> waypoint;
};
using AiPilotRouteHandler=std::function<std::optional<AiPilotRouteInput>(const AiPilotRoute&)>;
struct AiPlaneMotionServices {
    std::function<std::optional<AiPlaneFlightFrame>()> current;
    AiPilotGround terrain;
    bool* airborne=nullptr;
    std::function<double()> timeIncrease={};
    AiPilotRouteHandler route;
    bool applyRoute(const AiPlaneFlightFrame&,V3& destination,AiPlayerInput&,bool aiming=false)const;
};
uint64_t originalAiPlaneFlightControls(const AiPlaneFlightFrame&);
uint64_t originalAiPlaneAimControls(const AiPlaneFlightFrame&);
class AiPlanePointPlan final:public AiPlanStatement {
    AiPlaneMotionServices services_;
    std::function<bool(AiPlanContext&)> stop_;
    uint64_t controls_;
    V3 target_;
    float clearance_;
public:
    M4 previousPose;
    float initialAheadAltitude;
    AiPlanePointPlan(AiPlaneMotionServices,V3 target,float clearance,uint64_t controls,int behavior,
        std::function<bool(AiPlanContext&)> stop);
    unsigned id()const override{return 7;}
    uint64_t controls()const override{return controls_;}
    bool executeDefault(AiPlanContext&,AiPlanFlow&)override;
    bool executeEntry(AiPlanContext&,AiPlanFlow&);
};
std::shared_ptr<AiPlanePointPlan> originalAiPlanePoint(AiPlaneMotionServices,V3 target,float clearance,float arrivalRadius,int behavior);
struct AiGotoWaypointState;
struct AiGotoWaypointPlanServices;
struct AiBotPlanState;
class AiWaypointList;
std::shared_ptr<AiPlanStatement> originalAiGotoAltitudeWaypointPlan(AiGotoWaypointState&,AiWaypointList&,int,
    AiBotPlanState&,const AiGotoWaypointPlanServices&);
class AiPlaneIdlePlan final:public AiPlanStatement {
public:
    AiPlaneIdlePlan(V3 origin,std::shared_ptr<AiPlanStatement> body,int behavior);
    const V3 origin;
    const std::shared_ptr<AiPlanStatement> body;
    unsigned id()const override{return 14;}
    unsigned infoType()const override{return 3;}
    uint64_t controls()const override{return body->controls();}
    bool executeDefault(AiPlanContext&,AiPlanFlow&)override;
};
class AiDecisionBehavior;
struct AiBehaviorDeclaration;
std::shared_ptr<AiDecisionBehavior> originalAiPlaneIdleBehavior(const AiBehaviorDeclaration&,
    AiPlaneMotionServices,std::function<void()> clearContext);
bool originalAiPlanePointEntry(AiPlanStatement&,AiPlanContext&,AiPlanFlow&);
bool originalAiPlaneResetEntry(AiPlanStatement&,AiPlanContext&,AiPlanFlow&);
void originalAiResetPlaneControls(AiPlayerInput&,bool movement,bool look,bool actions,bool airborne,
    const std::function<float()>& speed);
}
