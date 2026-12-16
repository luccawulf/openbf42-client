// SPDX-License-Identifier: GPL-3.0-or-later
#include "weapon_zoom.hpp"
#include <algorithm>
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
void WeaponZoomState::set(bool enabled,bool disabled) {
    if(parameters_.eagleSniper){
        if(!view_||!view_->localSoldier)return;
        if(enabled&&savedFieldOfView_<0)savedFieldOfView_=view_->fieldOfView;
        zoomed_=enabled;
        if(disabled&&savedFieldOfView_>0){
            view_->fieldOfView=savedFieldOfView_;view_->scopeVisible=false;
            savedFieldOfView_=-1;eagleStep_=0;
        }
        return;
    }
    if(parameters_.fieldOfView<0)return;
    if(!view_&&(enabled||savedFieldOfView_>0||targetFieldOfView_>0))
        throw std::runtime_error("Original weapon zoom requires the owning render view");
    countdown_=-1;
    if(enabled) {
        if(savedFieldOfView_!=-1)return;
        if(view_->hasSoldierParent&&!view_->localSoldier) {
            // Original early return deliberately leaves isZoomed unchanged.
            savedFieldOfView_=10000;return;
        }
        if(parameters_.useScope)view_->scopeVisible=true;
        savedFieldOfView_=targetFieldOfView_==-1?view_->fieldOfView:targetFieldOfView_;
        targetFieldOfView_=parameters_.fieldOfView;
        if(parameters_.soldierFieldOfView>0&&view_->hasSoldierParent) {
            view_->soldierFieldOfViewModifier=parameters_.soldierFieldOfView;
            view_->handOffsetTarget=parameters_.zoomPosition;
        }
    }else{
        if(savedFieldOfView_>0&&savedFieldOfView_<10000) {
            view_->scopeVisible=false;
            if(disabled){targetFieldOfView_=-1;view_->fieldOfView=savedFieldOfView_;}
            else targetFieldOfView_=savedFieldOfView_;
            if(view_->hasSoldierParent) {
                view_->soldierFieldOfViewModifier=1;
                view_->handOffsetTarget=parameters_.cameraPosition;
            }
        }else if(savedFieldOfView_<0&&targetFieldOfView_>0) {
            savedFieldOfView_=targetFieldOfView_;
            view_->fieldOfView=targetFieldOfView_;targetFieldOfView_=-1;
        }
        savedFieldOfView_=-1;
    }
    zoomed_=savedFieldOfView_>=0;
}
bool WeaponZoomState::alternate(float reload,float overheat,float fire) {
    if(parameters_.eagleSniper||parameters_.fieldOfView<=0||countdown_!=-1)return false;
    if(savedFieldOfView_>0){set(false);return true;}
    if(reload>0||overheat>0)return false;
    if(parameters_.unZoomBetweenFireTime!=0&&
        !(parameters_.unZoomBetweenFireTime>0&&fire<=0))return false;
    set(true);return true;
}
void WeaponZoomState::update(float seconds) {
    if(countdown_!=-1){countdown_-=seconds;if(countdown_<0)set(true);}
}
void WeaponZoomState::frame(float seconds) {
    if(!std::isfinite(seconds)||seconds<0)throw std::runtime_error("Invalid original weapon zoom frame time");
    if(parameters_.eagleSniper){
        if(savedFieldOfView_<0||seconds==0)return;
        if(zoomed_)eagleStep_=std::min(eagleStep_+1,16u);
        else if(eagleStep_)--eagleStep_;
        const float progress=eagleStep_/16.f;
        const float scale=1.f+15.f*progress*progress;
        view_->scopeVisible=eagleStep_==16;
        if(!eagleStep_){view_->fieldOfView=savedFieldOfView_;savedFieldOfView_=-1;}
        else view_->fieldOfView=2.f*std::atan(std::tan(savedFieldOfView_*.5f)/scale);
        return;
    }
    if(targetFieldOfView_==-1)return;
    if(!view_)throw std::runtime_error("Original weapon zoom frame requires the owning render view");
    const float current=view_->fieldOfView,target=targetFieldOfView_;
    if(std::fabs(current-target)<=.0010000000474974513f){
        view_->fieldOfView=target;targetFieldOfView_=-1;
    }else{
        const float step=5.f*seconds;
        view_->fieldOfView=current<target?std::min(current+step,target):std::max(current-step,target);
    }
}
}
