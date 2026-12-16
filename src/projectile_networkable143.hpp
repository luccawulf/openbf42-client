// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "free_camera_networkable.hpp"
#include "object_free_camera_owner.hpp"
#include "object_projectile_owner143.hpp"
namespace bf {
class ObjectSimpleOwner136;
// The original projectile component owns its own mask and sixteen snapshots.
class ProjectileNetworkable143 {
    FreeCameraNetworkMemory& memory_;
    uint8_t* allocation_=nullptr;uint8_t* updates_=nullptr;
    ObjectNode* object_=nullptr;
    ObjectNetworkableBaseState state_;
    std::unique_ptr<ProjectileBaselineStorage143> baseline_;
    std::optional<int32_t> field50_;
    ObjectSimpleOwner136* owner_=nullptr;
    // Presentation only. Neither the authoritative ring nor simulation
    // transforms are snapped to a cell.
    bool lastPositionCompressed_=false,drawingAhead_=false;
    std::optional<simd::float3> displayAnchor_;
    simd::float3 position(size_t slot)const;
    simd::float4 orientation(size_t slot)const;
    void place(simd::float3,simd::float4);
    void reset();
    std::optional<float> remainingUntilReset_,scoutExpiry_;
    void presentMovement()const;
    void presentDetonation()const;
    void setMotion(simd::float3);
    explicit ProjectileNetworkable143(FreeCameraNetworkMemory&);
    void initialize(ObjectNode&,const ObjectProjectileConstruction143&,int damageType);
public:
    static constexpr uint32_t classId=0x9860;
    static std::unique_ptr<ProjectileNetworkable143> attach(ObjectNode&,const std::string&,
        const ObjectFreeCameraNetworkServices&,const ObjectProjectileConstruction143&,int damageType);
    ~ProjectileNetworkable143();
    ProjectileNetworkable143(const ProjectileNetworkable143&)=delete;
    const ObjectNetworkableBaseState& state()const{return state_;}
    const ProjectileBaselineStorage143& baseline()const{return *baseline_;}
    std::optional<int32_t> field50()const{return field50_;}
    ObjectNode* object()const{return object_;}
    const NetworkableInfo* info()const{return state_.info;}
    uint32_t minimumNetworkBitSize()const{return 8;}
    uint16_t networkId()const{return state_.networkId;}
    void publishNetworkId(uint16_t id){state_.networkId=id;}
    float priority()const{return state_.priority;}
    void setCreateObjectFlag(uint8_t flag){state_.field14=flag;}
    void setGhostActive(bool active){state_.field0c=uint8_t(active);}
    void bindOwner(ObjectSimpleOwner136&);
    bool active()const;
    std::optional<simd::float3> displayPosition()const{
        return drawingAhead_?displayAnchor_:std::nullopt;
    }
    void advanceMessages(float seconds);
    void stopPresentation();
    void validate(net::NetworkBitReader&,const std::array<float,3>& origin)const;
    void receive(net::NetworkBitReader&,const std::array<float,3>& origin,float milliseconds,bool initial);
    void predict(float milliseconds,uint32_t interpolation,uint32_t extrapolation);
};
}
