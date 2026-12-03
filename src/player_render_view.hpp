// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <simd/simd.h>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace bf {
float originalRenderViewFovModifier(float fieldOfView,float startFieldOfView);
class PlayerRenderView;
// These two globals belong to the renderer lifetime, not to each view. The
// constructor does not capture the initial FOV; the first setFieldOfView does.
class PlayerRenderViewSharedState {
    friend class PlayerRenderView;
    bool firstFieldOfView_=true;
    float startFieldOfView_=0;
public:
    bool firstFieldOfViewPending()const{return firstFieldOfView_;}
    float startFieldOfView()const{return startFieldOfView_;}
};
// Original RenderView's owned projection/viewport/transform subgroup. Does not
// implement renderer submission, frustum construction or the native view's
// wider IRenderView interface. The shared state must outlive every view.
class PlayerRenderView {
    PlayerRenderViewSharedState& shared_;
    std::optional<std::array<float,4>> viewport_;
    int32_t projectionType_=0;
    float modifier_=1,inverseModifier_=1,fieldOfView_=0x1.0c1524p+0f;
    float nearPlane_=.1f,viewDistance_=1000,aspect_=.75f,orthoWidth_=1,orthoHeight_=1;
    simd::float4x4 transform_=matrix_identity_float4x4;
    mutable std::optional<simd::float4x4> projection_,projectionTranspose_;
    bool viewDirty_=true,frustumDirty_=true,playerDefinedFov_=false;
    mutable bool projectionDirty_=true;
    void invalidateProjection(){projectionDirty_=true;frustumDirty_=true;}
    void updateProjection()const;
public:
    explicit PlayerRenderView(PlayerRenderViewSharedState& shared):shared_(shared){}
    PlayerRenderView(const PlayerRenderView&)=delete;
    PlayerRenderView& operator=(const PlayerRenderView&)=delete;
    const PlayerRenderViewSharedState& sharedState()const{return shared_;}
    const auto& optionalViewport()const{return viewport_;}
    const std::array<float,4>& viewport()const;
    void setViewport(std::array<float,4> value){viewport_=value;}
    float fieldOfView()const{return fieldOfView_;}
    float fieldOfViewModifier()const{return modifier_;}
    float inverseFieldOfViewModifier()const{return inverseModifier_;}
    float startFieldOfView()const{return shared_.startFieldOfView_;}
    void setFieldOfView(float);
    float nearPlane()const{return nearPlane_;}
    void setNearPlane(float value){nearPlane_=value;invalidateProjection();}
    float viewDistance()const{return viewDistance_;}
    void setViewDistance(float value){viewDistance_=value;invalidateProjection();}
    float aspect()const{return aspect_;}
    void setAspect(float);
    int32_t projectionType()const{return projectionType_;}
    void setProjectionType(int32_t value);
    float orthoWidth()const{return orthoWidth_;}
    float orthoHeight()const{return orthoHeight_;}
    void setOrthoWidth(float);
    void setOrthoHeight(float);
    const simd::float4x4& transformation()const{return transform_;}
    void setTransformation(const simd::float4x4& value){transform_=value;viewDirty_=true;frustumDirty_=true;}
    const simd::float4x4& projectionMatrix()const;
    const simd::float4x4& projectionMatrixTranspose()const;
    bool projectionDirty()const{return projectionDirty_;}
    bool viewDirty()const{return viewDirty_;}
    bool frustumDirty()const{return frustumDirty_;}
    bool playerDefinedFovEnabled()const{return playerDefinedFov_;}
    void setPlayerDefinedFovEnabled(bool value){playerDefinedFov_=value;}
};
struct PlayerRenderViewSources {
    // Actual renderer virtual+0x30. Called separately for width and height.
    std::function<std::array<uint32_t,2>()> rendererDimensions;
    // Actual IAISettings virtual+0x28 (view distance, not near plane).
    std::function<float()> aiViewDistance;
    // Actual current RenderView global, independently selected for FOV and
    // near-plane reads. A presentation/chase-camera pose is not this object.
    std::function<const PlayerRenderView&()> currentRenderView;
};
void originalConfigureUnspawnedPlayerRenderView(PlayerRenderView&,const PlayerRenderViewSources&);
std::unique_ptr<PlayerRenderView> originalCreateUnspawnedPlayerRenderView(
    PlayerRenderViewSharedState&,const PlayerRenderViewSources&);
}
