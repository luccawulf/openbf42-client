// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <simd/simd.h>
namespace bf {
struct ObjectNode;
class ObjectSimpleOwner136;
class ObjectWorldRegistry;
class ParticleScene;
class ContactMaterials;
struct Terrain;
struct Scene;
// Detached client effects collide in their own response pass. Replicated
// actors continue to receive their transforms and damage from the server.
class RemoteDebrisPhysics {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    RemoteDebrisPhysics(const Scene&,const Terrain&,const ContactMaterials&);
    ~RemoteDebrisPhysics();
    void bind(ParticleScene&);
    void integrate(ParticleScene&,float seconds,float gravity,simd::float3 wind);
};
class RemoteVehicleEffects180 {
    uint64_t tick_=0;
    std::map<uint32_t,uint64_t> active_;
    struct WeaponStart {uint64_t serial=0,seen=0;};
    std::map<uint32_t,WeaponStart> weaponStarts_;
public:
    void update(const ObjectWorldRegistry&,const std::function<ObjectSimpleOwner136*(ObjectNode&)>&,ParticleScene&);
};
}
