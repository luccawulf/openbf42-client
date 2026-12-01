// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "object_effect_template141.hpp"
#include "object_graph.hpp"
#include <memory>
namespace bf {
struct ObjectTemplateDeclaration;
struct ObjectEffectConstruction141 {
    bool active=false;uint32_t playingEmitters=0;
    float lifetime=0,startTime=0,elapsed=0; // +0x110, +0x114, +0x118 respectively.
};
struct ObjectEmitterConstruction141 {
    float field10c=-1;
    std::optional<float> field110,field114; // Not constructor writes.
    std::array<float,5> fields118to128{};
    std::shared_ptr<const ObjectTemplateDeclaration> emittedTemplate;
    uint32_t visibleUntilFrame=0;void* particleSystem=nullptr;
    uint64_t starts=0; // Presentation observes each accepted start once, including repeated shots.
};
struct ObjectEffectStartServices142 {
    std::function<bool()> particlesDisabled,hasGameServer;
    std::function<simd::float3()> cameraPosition;
    std::function<uint32_t()> rendererFrame;
    std::function<std::shared_ptr<const ObjectTemplateDeclaration>(const std::string&)> findTemplate;
    std::function<void(ObjectNode&)> start,addPlayingEmitter,stop,removePlayingEmitter;
};
void originalStartEmitter142(ObjectNode&,ObjectEmitterConstruction141&,const ObjectEmitterTemplate141&,
    const std::string& target,ParticleRandom&,const ObjectEffectStartServices142&);
ObjectEffectConstruction141 originalConstructEffect141(ObjectNode&,const ObjectEffectTemplate141&,ParticleRandom&);
ObjectEmitterConstruction141 originalConstructEmitter141(ObjectNode&);
void originalInitializeEffect141(ObjectNode&,ObjectEffectConstruction141&,const ObjectEffectTemplate141&,
    const std::function<std::shared_ptr<const ObjectTemplateDeclaration>(ObjectNode&)>&,
    const std::function<void(ObjectNode&)>& start={});
void originalInitializeEmitter141(ObjectNode&,const ObjectEmitterTemplate141&,const std::function<void(ObjectNode&)>& start={});
}
