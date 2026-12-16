// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scene.hpp"
namespace bf {
struct WeaponZoomParameters {
    float fieldOfView=-1,soldierFieldOfView=-1,unZoomBetweenFireTime=0;
    V3 cameraPosition={0,0,0},zoomPosition={0,0,0};
    bool useScope=false,sniperSight=false,eagleSniper=false;
    std::string scopeIcon="sniper.tga",sightIcon="scout_ring_128x128.tga";
};
// A shared local render view, explicitly supplied by the owning world. This
// uses the original FOV scalar, not degrees or a multiplier of world FOV.
// Soldier FOV is a separate multiplier of the authored first-person FOV.
struct WeaponZoomView {
    float fieldOfView=1,soldierFieldOfViewModifier=1;
    V3 handOffsetTarget={0,0,0};
    bool scopeVisible=false,hasSoldierParent=true,localSoldier=true;
};
class WeaponZoomState {
    WeaponZoomParameters parameters_;
    WeaponZoomView* view_=nullptr;
    float countdown_=-1,savedFieldOfView_=-1,targetFieldOfView_=-1;
    bool zoomed_=false;
    unsigned eagleStep_=0;
public:
    explicit WeaponZoomState(WeaponZoomParameters p={}):parameters_(std::move(p)){}
    void bind(WeaponZoomView* view){view_=view;}
    const WeaponZoomParameters& parameters() const{return parameters_;}
    float savedFieldOfView() const{return savedFieldOfView_;}
    float targetFieldOfView() const{return targetFieldOfView_;}
    float countdown() const{return countdown_;}
    bool zoomed() const{return zoomed_;}
    // setZoom0xe5e10. disabled is the object's original flag1; disabling a
    // selected item restores FOV immediately, ordinary unzoom interpolates.
    void set(bool enabled,bool disabled=false);
    // handleMessage(7), after the alternate-fire latch and strength branch.
    bool alternate(float reloadRemaining,float overheatRemaining,float fireRemaining);
    // handleUpdate0xe670c precedes the fire-once latch update. No recovered
    // local producer sets countdown to a positive value; retain that boundary.
    void update(float seconds);
    // Original display update0xe6484, once per frame, separate from simulation.
    void frame(float seconds);
};
}
