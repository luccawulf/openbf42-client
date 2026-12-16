// SPDX-License-Identifier: GPL-3.0-or-later
// What ended local rounds on Midway: the torpedo a bot is given with an SBD-T or AichiVal-T (floaters and a
// water trail), and an enemy a distant bot had only fired "virtual" shots at.
#pragma once
#include "../src/ai_bot_firing_state.hpp"
#include "../src/ai_bot_runtime.hpp"
#include "../src/ai_bot_sensing.hpp"
#include "../src/ai_virtual_fire.hpp"
#include "../src/ai_weapon_template.hpp"
#include "../src/vehicle_model.hpp"
#include "../src/vehicle_weapons.hpp"
#include "../src/vfs.hpp"
static void midwayBotTests(const std::function<void(const char*,const std::function<void()>&)>& test,
        const std::function<void(const bf::Bytes&)>& write,const std::filesystem::path& path){
    using namespace bf;
    test("A torpedo's water trail doesn't keep it from a bot",[&]{
        // Both original servers read moveToWaterSurface and the depth limits only once an effect starts or runs
        // (Emitter and EffectBundle handleMessage/handleUpdate), never in init, so they can't change the size a
        // bot's weapon measures before that.
        auto radius=[&](const std::string& trail,const std::string& streak){
            write(scriptsFixture({{"objects/test/objects.con",
                "ObjectTemplate.create FireArms rack\nObjectTemplate.projectileTemplate torpedo\n"
                "ObjectTemplate.create FloatingBundle floater\nObjectTemplate.setHullHeight 4.3\n"
                "ObjectTemplate.create Projectile torpedo\nObjectTemplate.setHasPointPhysics 0\nObjectTemplate.timeToLive CRD_NONE/20/0/0\n"
                "ObjectTemplate.addTemplate trail\nObjectTemplate.setPosition 0/0/1\n"
                "ObjectTemplate.addTemplate floater\nObjectTemplate.setPosition 0/3/2\n"
                "ObjectTemplate.create EffectBundle trail\nObjectTemplate.addTemplate streak\nObjectTemplate.setPosition 0/0/4\n"
                "ObjectTemplate.setRotation 90/0/0\nObjectTemplate.timeToLive CRD_NONE/-1/0/0\n"+trail+
                "ObjectTemplate.create Emitter streak\nObjectTemplate.template foam\nObjectTemplate.looping 1\nObjectTemplate.startAtCreation 1\n"+streak+
                "ObjectTemplate.create Particle foam\n"}}));
            Vfs files;files.mount(path);
            VehicleModels models;auto& plane=models.vehicles.emplace_back();plane.name="plane";
            auto& gun=plane.nodes.emplace_back();gun.name="rack";gun.type="firearms";
            const auto catalog=VehicleWeaponCatalog::load(files,models,[](const std::string&){return true;},nullptr,false);
            return catalog.projectiles.at("torpedo").aiVisualChildRadius;
        };
        const auto plain=radius("","");
        check(plain&&*plain==5);
        const auto water=radius("ObjectTemplate.minDistanceUnderwaterSurface 0\nObjectTemplate.maxDistanceUnderwaterSurface 50\n",
            "ObjectTemplate.moveToWaterSurface 1\n");
        check(water&&*water==5);
        // Anything else the size could depend on is still left out.
        check(!radius("ObjectTemplate.hasMobilePhysics 1\n","")&&!radius("","ObjectTemplate.geometry torpedo\n"));
    });
    test("A distant bot's first shot starts the enemy's fire counters, as an ordinary shot does",[]{
        AiBotRuntime manager;AiWeaponTemplate weapon;weapon.battleStrength.fill(1);
        const AiVirtualShotTarget target{nullptr,0,0,0,[]{return 30.f;}};
        auto miss=[&](AiSpottedObject& seen){
            return originalAiRegisterVirtualShot(manager,0,0,weapon,0,target,&seen,[]{return .5f;},[]{return .5f;});};
        AiSpottedObject seen;
        check(!miss(seen)&&seen.field28&&seen.field30==0&&seen.notificationCount==1);
        check(!miss(seen)&&seen.field30==0&&seen.notificationCount==2);
        AiSpottedObject ordinary;originalAiInitializeFireObservation(ordinary);
        check(ordinary.field28&&ordinary.field30==0&&ordinary.notificationCount==0);
        // An enemy already given up on (-100) stays that way.
        ordinary.field30=-100;miss(ordinary);check(ordinary.field30==-100&&ordinary.notificationCount==1);
    });
}
