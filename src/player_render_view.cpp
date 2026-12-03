// SPDX-License-Identifier: GPL-3.0-or-later
#include "player_render_view.hpp"
#include "binary.hpp"
#include "camera.hpp"
#include <cmath>
namespace bf { namespace {
float angle(float half){
    // BO4/BI1 and BO4/BI0 branches preserve unordered values.
    if(half>1000.f)return 1000.f;
    if(half<-1000.f)return -1000.f;
    return half;
}
float cotangent(float fov){
    const float half=fov*.5f;
    // Original calls double libm, rounds each result with frsp, then fdivs.
    const float c=float(std::cos(double(angle(half))));
    const float s=float(std::sin(double(angle(half))));
    return c/s;
}
}
float originalRenderViewFovModifier(float fieldOfView,float startFieldOfView){
    return cotangent(fieldOfView)/cotangent(startFieldOfView);
}
const std::array<float,4>& PlayerRenderView::viewport()const{
    demand(viewport_.has_value(),"Original RenderView viewport has not been initialized");return *viewport_;
}
void PlayerRenderView::setFieldOfView(float value){
    if(shared_.firstFieldOfView_){shared_.startFieldOfView_=value;shared_.firstFieldOfView_=false;}
    if(fieldOfView_!=value){
        modifier_=originalRenderViewFovModifier(value,shared_.startFieldOfView_);
        inverseModifier_=modifier_==0.f?0.f:1.f/modifier_;
    }
    fieldOfView_=value;invalidateProjection();
}
void PlayerRenderView::setAspect(float value){
    // Setup::getAllowedAspect has no mutable inputs in this Mac binary.
    aspect_=value==.75f?value:originalAllowedRenderAspect(value);invalidateProjection();
}
void PlayerRenderView::setProjectionType(int32_t value){
    if(projectionType_==value)return;
    projectionType_=value;invalidateProjection();
}
void PlayerRenderView::setOrthoWidth(float value){if(orthoWidth_==value)return;orthoWidth_=value;invalidateProjection();}
void PlayerRenderView::setOrthoHeight(float value){if(orthoHeight_==value)return;orthoHeight_=value;invalidateProjection();}
void PlayerRenderView::updateProjection()const{
    if(!projectionDirty_)return;
    simd::float4x4 result{};
    const float farPlane=nearPlane_+viewDistance_;
    if(projectionType_==1){
        // The rounded far-near subtraction is separate in D3DXMatrixOrthoLH.
        const float span=farPlane-nearPlane_;
        result.columns[0].x=2.f/orthoWidth_;
        result.columns[1].y=2.f/orthoHeight_;
        result.columns[2].z=1.f/span;
        result.columns[3].z=-nearPlane_/span;
        result.columns[3].w=1;
    }else{
        const float x=aspect_*cotangent(fieldOfView_);
        const float y=cotangent(fieldOfView_);
        const float z=farPlane/viewDistance_;
        result.columns[0].x=x;result.columns[1].y=y;
        result.columns[2].z=z;result.columns[2].w=1;
        result.columns[3].z=-z*nearPlane_;
    }
    projection_=result;projectionTranspose_=simd::transpose(result);projectionDirty_=false;
}
const simd::float4x4& PlayerRenderView::projectionMatrix()const{updateProjection();return *projection_;}
const simd::float4x4& PlayerRenderView::projectionMatrixTranspose()const{updateProjection();return *projectionTranspose_;}
void originalConfigureUnspawnedPlayerRenderView(PlayerRenderView& view,const PlayerRenderViewSources& sources){
    demand(bool(sources.rendererDimensions),"Missing actual renderer dimensions for unspawned AI RenderView");
    const float width=float(sources.rendererDimensions()[0]);
    const float height=float(sources.rendererDimensions()[1]);
    view.setAspect(height/width);
    demand(bool(sources.aiViewDistance),"Missing actual AISettings view distance for unspawned AI RenderView");
    view.setViewDistance(sources.aiViewDistance());
    demand(bool(sources.currentRenderView),"Missing actual current RenderView for unspawned AI RenderView");
    view.setFieldOfView(sources.currentRenderView().fieldOfView());
    view.setNearPlane(sources.currentRenderView().nearPlane());
    view.setViewport({0,0,1,1});
}
std::unique_ptr<PlayerRenderView> originalCreateUnspawnedPlayerRenderView(
    PlayerRenderViewSharedState& shared,const PlayerRenderViewSources& sources){
    auto view=std::make_unique<PlayerRenderView>(shared);
    originalConfigureUnspawnedPlayerRenderView(*view,sources);return view;
}
}
