// SPDX-License-Identifier: GPL-3.0-or-later
// Battlefield Vietnam maps in local rounds: two things BF1942's own maps never ask for.
#pragma once
#include "../src/ai_bot_decisions.hpp"
#include "../src/ai_infantry_change.hpp"
#include "../src/conquest.hpp"
#include "../src/soldier_lifecycle.hpp"
#include "../src/vehicle_model.hpp"
static void bfvLocalRoundTests(const std::function<void(const char*,const std::function<void()>&)>& test,
        const std::function<void(const bf::Bytes&)>& write,const std::filesystem::path& path){
    using namespace bf;
    test("A BFV control point's added spawn groups follow its owner",[]{
        ConquestControlPointDefinition base;
        check(base.command("spawnGroupId","1")&&base.command("addSpawnGroupId","9")&&base.command("addSpawnGroupId","7"));
        auto groups=[&](ConquestBindingChange binding,int team){
            ConquestControlEvent event;event.binding=binding;event.team=team;
            std::vector<std::pair<int,int>> out;
            for(const auto& change:conquestGroupAssignments(base,event))out.push_back({change.group,change.team});
            return out;
        };
        using Groups=std::vector<std::pair<int,int>>;
        check(groups(ConquestBindingChange::Enable,2)==Groups{{1,2},{9,2},{7,2}});
        check(groups(ConquestBindingChange::Enable,1)==Groups{{1,1},{9,1},{7,1}});
        check(groups(ConquestBindingChange::Disable,0)==Groups{{1,0},{9,0},{7,0}});
        check(groups(ConquestBindingChange::None,2).empty());
        // BF1942's second group still belongs to team 2 alone.
        base=ConquestControlPointDefinition{};base.command("spawnGroupId","1");base.command("secondSpawnGroupId","4");
        check(groups(ConquestBindingChange::Enable,1)==Groups{{1,1}}&&groups(ConquestBindingChange::Enable,2)==Groups{{4,2}});
    });
    test("A BFV base's bots-only group starts with the base's team",[&]{
        write(scriptsFixture({
            {"bf1942/levels/Fixture/SinglePlayer/SpawnPointManagerSettings.con",
                "spawnPointManager.group 1\nspawnPointManager.groupTeam 0\nspawnPointManager.OnlyForHuman 1\n"
                "spawnPointManager.group 9\nspawnPointManager.groupTeam 0\nspawnPointManager.OnlyForAI 1\n"},
            {"bf1942/levels/Fixture/SinglePlayer/SoldierSpawnTemplates.con",
                "ObjectTemplate.create SpawnPoint base1\nObjectTemplate.setSpawnId 1\nObjectTemplate.setGroup 1\n"
                "ObjectTemplate.create SpawnPoint heli1\nObjectTemplate.setSpawnId 2\nObjectTemplate.setGroup 9\nObjectTemplate.setAIEnterOnSpawn 1\n"},
            {"bf1942/levels/Fixture/SinglePlayer/SoldierSpawns.con",
                "Object.create base1\nObject.absolutePosition 1/2/3\nObject.create heli1\nObject.absolutePosition 4/5/6\n"},
            {"bf1942/levels/Fixture/SinglePlayer/ControlPointTemplates.con",
                "ObjectTemplate.create ControlPoint US_base\nObjectTemplate.team 2\nObjectTemplate.spawnGroupId 1\nObjectTemplate.addSpawnGroupId 9\n"},
            {"bf1942/levels/Fixture/SinglePlayer/ControlPoints.con","Object.create US_base\nObject.absolutePosition 1/2/3\n"}}));
        Vfs files;files.mount(path);
        const auto spawns=SoldierSpawnCatalog::load(files,"bf1942/levels/Fixture",VehicleModels{},"SinglePlayer");
        check(spawns.groups.at(1).team==2&&spawns.groups.at(9).team==2);
        check(spawns.groups.at(9).disableHumans&&spawns.groups.at(1).disableBots);
    });
    test("A passenger seat without its own medium changes seats by its vehicle's",[]{
        // Operation Game Warden: a Huey's passenger seat is ITUnit, ITBiological and ITObstructedView only.
        constexpr uint32_t seat=0x900008u,air=0x4018u,ground=0x4028u,boat=0x4048u;
        auto change=[](const char* urgency,const char* plan,uint32_t ownTypes,uint32_t hullTypes,bool pilot,float hullScore){
            AiLiveInformation own,hull;
            ObjectNode seatObject,hullObject;
            own.object=&seatObject;own.handle=2;own.types=ownTypes;hull.object=&hullObject;hull.handle=1;hull.types=hullTypes;
            AiChangeInformation station,primary;
            auto bind=[&](AiChangeInformation& info,AiLiveInformation& live,bool first){
                info.real=&live;info.isPrimary=[first]{return first;};
                info.unitIsOccupied=[=]{return first?pilot:true;};
                info.primaryInformation=[](int){return 1u;};
                info.childrenCursor=[]{return 0u;};
                info.nextChild=[](uint32_t& cursor,int){return cursor++==0?2u:UINT32_MAX;};
            };
            bind(station,own,false);bind(primary,hull,true);
            AiLandingCraftChangeServices s;
            s.resolve=[&](uint32_t h)->const AiChangeInformation*{return h==1?&primary:h==2?&station:nullptr;};
            s.currentHandle=[]{return 2u;};s.requestedPco=[]{return 0u;}; // not the seat the player asked for
            s.soldierHandle=[]{return UINT32_MAX;};s.side=[]{return 2;};
            s.moveInclination=s.fireInclination=s.orderFactor=[]{return 1.f;};
            const std::array<float,6> none{};s.enemyTypes=s.enemyStrengths=[&]()->const std::array<float,6>&{return none;};
            s.vehicleScorer=[&](const std::array<float,6>&,const std::array<float,6>&){
                return [&](uint32_t candidate,uint32_t,bool,float,float){return candidate==1?hullScore:1.f;};};
            s.radioValue=[](unsigned){return 0.f;};
            s.inLandingZone=[](V3){return false;};s.landContact=[](uint32_t){return false;};s.speed=[](uint32_t){return 9.f;};
            s.validSoldierPosition=[](uint32_t,V3){return false;};
            s.terrainHeight=[](float,float){return 0.f;};s.waterHeight=[](float,float){return 50.f;};
            s.terrainNormal=[](float,float){return V3{0,1,0};};s.lod=[]{return 0;};
            AiBehaviorDeclaration declaration;declaration.urgencyGenerator=urgency;declaration.planGenerator=plan;
            declaration.curve=std::make_shared<AiUrgencyCurve>();declaration.inhibitors=std::make_shared<std::vector<float>>(4,1.f);
            const auto behavior=originalAiLandingCraftChange(declaration,std::move(s));
            behavior->calculate(true,1.f);
            return behavior->urgency;
        };
        const char *landing="BBChangeLandingCraft",*landingPlan="BBPChangeLandingCraft",*ship="BBChangeTeleport",*shipPlan="BBPChangeTeleport";
        for(uint32_t hull:{air,ground,boat})for(bool pilot:{false,true})for(float score:{.1f,.3f,.45f,1.f,3.f}){
            // The same numbers as a seat that names its vehicle's medium itself.
            check(change(landing,landingPlan,seat,hull,pilot,score)==change(landing,landingPlan,seat|(hull&0x70u),hull,pilot,score));
            check(change(ship,shipPlan,seat,hull,pilot,score)==change(ship,shipPlan,seat|(hull&0x70u),hull,pilot,score));
        }
        // The three media do differ here, and a seat that names its own keeps it whatever the vehicle is.
        const auto at=[&](uint32_t own,uint32_t hull){return change(landing,landingPlan,own,hull,false,.3f);};
        check(at(seat,air)>at(seat,ground)&&at(seat,ground)>at(seat,boat));
        check(at(seat|0x40u,air)==at(seat,boat)&&at(seat|0x10u,boat)==at(seat,air));
    });
}
