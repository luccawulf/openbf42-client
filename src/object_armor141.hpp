// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "object_armor_template141.hpp"
#include "object_graph.hpp"
namespace bf {
// Exact SimpleObjectTemplate::setArmorComponent construction boundary. The
// already recovered Armor status machine remains shared with live gameplay.
struct ArmorParticleMotion {
    simd::float3 center{},velocity{},angularVelocity{};
};
struct ArmorParticleOutput {
    std::function<uint64_t(const std::string&,const simd::float4x4&,simd::float3,float)> start;
    std::function<void(uint64_t,const simd::float4x4&,const ArmorParticleMotion&,float)> move;
    std::function<void(uint64_t)> stop;
};
struct ObjectArmorConstruction141 {
    ObjectNode* owner=nullptr;
    ArmorState state;
    const ArmorEffectTable141* effects=nullptr; // Armor +0x148 borrows the owning template’s map.
    uint32_t references=1;
    bool attached=false;
    const std::vector<ArmorEffectBinding141>* playingStage=nullptr;
    std::vector<std::pair<uint64_t,simd::float3>> playingParticles;
    bool finalStage=false;
    ObjectArmorConstruction141();
    void updateParticles(const ArmorParticleOutput&,const ArmorParticleMotion&);
    void stopParticles(const ArmorParticleOutput&);
};
struct ObjectArmorConstructionServices141 {
    std::function<bool(int)> playerPresent;
    // Called during setHitPoints, before this Armor is put into the component
    // map. The original SimpleObject base vtable is still active at this point.
    std::function<void(unsigned)> initialOwnerMessage;
    std::function<std::shared_ptr<const ObjectTemplateDeclaration>(const std::string&)> findTemplate;
};
std::unique_ptr<ObjectArmorConstruction141> originalConstructArmor141(ObjectNode&,
    const ObjectArmorTemplate141&,const ObjectArmorConstructionServices141&);
}
