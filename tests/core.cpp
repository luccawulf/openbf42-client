// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/royale_screen.hpp"
#include "../src/royale_rooms.hpp"
#include "../src/weather.hpp"
#include "../src/vehicle_entry.hpp"
#include "../src/ai_object_declarations.hpp"
#include "sound_panning.hpp"
#include "rfa.hpp"
#include "terrain.hpp"
#include "terrain_heightmap.hpp"
#include "proving_ground.hpp"
#include "bfv_growth_config.hpp"
#include "mesh_landscape.hpp"
#include "finite_water_surface.hpp"
#include "scene.hpp"
#include "conquest.hpp"
#include "dds.hpp"
#include "player.hpp"
#include "camera.hpp"
#include "soldier_motion.hpp"
#include "soldier_contact.hpp"
#include "soldier_response.hpp"
#include "soldier_collision.hpp"
#include "soldier_terrain.hpp"
#include "soldier_object.hpp"
#include "collision_transform.hpp"
#include "object_selection.hpp"
#include "object_graph.hpp"
#include "collision_geometry.hpp"
#include "object_grid.hpp"
#include "object_schedule.hpp"
#include "object_routing.hpp"
#include "positional_physics.hpp"
#include "materials.hpp"
#include "simulation_timing.hpp"
#include "soldier_frame.hpp"
#include "soldier_preview.hpp"
#include "soldier_swim.hpp"
#include "soldier_ladder.hpp"
#include "environment.hpp"
#include "soldier_orientation.hpp"
#include "animation_state.hpp"
#include "animation_profile.hpp"
#include <limits>
#include <cmath>
#include <cstring>
#include "minilzo.h"
#include <functional>
#include <iostream>
#include <stdexcept>
#include <unistd.h>

using bf::Bytes;
static void check(bool condition,const char* message="Test assertion failed") { if (!condition) throw std::runtime_error(message); }
#include "vehicle.hpp"
#include "vehicle_turret.hpp"
#include "turret_audio.hpp"
#include "land_sea_controls.hpp"
#include "tracked_vehicle_engine.hpp"
#include "audio.hpp"
#include "generic_engine_audio.hpp"
#include "vehicle_engine_visuals.hpp"
#include "vehicle_camera.hpp"
#include "vehicle_weapons.hpp"
#include "vehicle_weapon_audio.hpp"
#include "projectile_damage.hpp"
#include "projectile_contacts.hpp"
#include "projectile_grid.hpp"
#include "vehicle_projectile_world.hpp"
#include "combat_area.hpp"
#include "water_extent.hpp"
#include "particle_effects.hpp"
#include "effect_child_placement.hpp"
#include "object_line.hpp"
#include "crosshair.hpp"
#include "explosion_queries.hpp"
#include "soldier_lifecycle.hpp"
#include "spawn_menu_state.hpp"
#include "menu_font.hpp"
#include "ui_viewport.hpp"
#include "hud_profile.hpp"
#include "gameplay_map.hpp"
#include "aircraft_controls.hpp"
#include "soldier_health.hpp"
#include "soldier_parachute.hpp"
#include "animation_script.hpp"
#include "hand_weapon.hpp"
#include "gameplay_audio.hpp"
static void put(Bytes& b, uint32_t value) { for (int i=0;i<4;++i) b.push_back(uint8_t(value>>(8*i))); }
static void set(Bytes& b,size_t at,uint32_t value) { for (int i=0;i<4;++i) b.at(at+i)=uint8_t(value>>(8*i)); }
static Bytes compressed(const Bytes& input) {
    Bytes output(input.size()+input.size()/16+64+3);
    std::vector<lzo_align_t> work((LZO1X_1_MEM_COMPRESS+sizeof(lzo_align_t)-1)/sizeof(lzo_align_t));
    lzo_uint length=output.size();
    check(lzo1x_1_compress(input.data(),input.size(),output.data(),&length,work.data())==LZO_E_OK);
    output.resize(length); return output;
}
struct Fixture { Bytes bytes; size_t table, metadata, offset; };
static Fixture fixture(const Bytes& input,bool packed=true,bool segments=false,std::string name="folder/Test.con") {
    Bytes payload;
    if (packed) {
        size_t split=segments ? input.size()/2 : input.size();
        std::vector<Bytes> parts{Bytes(input.begin(),input.begin()+split)};
        if (segments) parts.emplace_back(input.begin()+split,input.end());
        put(payload,uint32_t(parts.size()));
        Bytes bodies;
        for (auto& part:parts) {
            auto encoded=compressed(part);
            put(payload,uint32_t(encoded.size())); put(payload,uint32_t(part.size())); put(payload,uint32_t(bodies.size()));
            bodies.insert(bodies.end(),encoded.begin(),encoded.end());
        }
        payload.insert(payload.end(),bodies.begin(),bodies.end());
    } else payload=input;
    Bytes file(156,0); set(file,4,packed);
    file.insert(file.end(),payload.begin(),payload.end());
    size_t table=file.size(); set(file,0,uint32_t(table)); put(file,1); put(file,uint32_t(name.size()));
    file.insert(file.end(),name.begin(),name.end()); size_t metadata=file.size();
    put(file,uint32_t(payload.size()));put(file,uint32_t(input.size()));put(file,156);put(file,0);put(file,0);put(file,0);
    return {file,table,metadata,156};
}
static Bytes terrainFixture(Bytes raw={0,0,0,1,0,2,0,3},std::string scale="0.5",std::optional<Bytes> detail=std::nullopt) {
    std::string con="GeometryTemplate.file bf1942/levels/Test/Heightmap\nGeometryTemplate.worldSize 8\nGeometryTemplate.yScale "+scale+"\nGeometryTemplate.waterLevel 1\n";
    std::vector<std::pair<std::string,Bytes>> assets={
        {"bf1942/levels/Test/Heightmap.raw",raw},
        {"bf1942/levels/Test/Init/Terrain.con",Bytes(con.begin(),con.end())}};
    if(detail)assets.emplace_back("bf1942/levels/Test/Heightmap_d.raw",std::move(*detail));
    Bytes b(156,0); std::vector<uint32_t> offsets;
    for(auto& item:assets) {offsets.push_back(uint32_t(b.size()));b.insert(b.end(),item.second.begin(),item.second.end());}
    set(b,0,uint32_t(b.size()));put(b,uint32_t(assets.size()));
    for(size_t i=0;i<assets.size();++i) {
        auto& item=assets[i];put(b,uint32_t(item.first.size()));b.insert(b.end(),item.first.begin(),item.first.end());
        put(b,uint32_t(item.second.size()));put(b,uint32_t(item.second.size()));put(b,offsets[i]);put(b,0);put(b,0);put(b,0);
    }
    return b;
}
static Bytes scriptsFixture(std::initializer_list<std::pair<std::string,std::string>> files) {
    Bytes b(156,0);std::vector<uint32_t> offsets;
    for(const auto& item:files){offsets.push_back(uint32_t(b.size()));b.insert(b.end(),item.second.begin(),item.second.end());}
    set(b,0,uint32_t(b.size()));put(b,uint32_t(files.size()));size_t i=0;
    for(const auto& item:files) {
        put(b,uint32_t(item.first.size()));b.insert(b.end(),item.first.begin(),item.first.end());
        put(b,uint32_t(item.second.size()));put(b,uint32_t(item.second.size()));put(b,offsets[i++]);put(b,0);put(b,0);put(b,0);
    }
    return b;
}
static Bytes ddsFixture(uint32_t code=0x31545844) {
    Bytes b(128,0);set(b,0,0x20534444);set(b,4,124);set(b,12,4);set(b,16,4);set(b,76,32);set(b,80,4);set(b,84,code);
    if(code!=0x31545844)b.insert(b.end(),8,255);
    b.insert(b.end(),{0,248,224,7,0,0,0,0});return b;
}
static void floatValue(Bytes& b,float f){uint32_t v;std::memcpy(&v,&f,4);put(b,v);}
static Bytes meshFixture() {
    Bytes b;put(b,10);put(b,0);for(int i=0;i<6;++i)floatValue(b,0);b.push_back(1);put(b,0);put(b,1);put(b,1);
    put(b,1);b.push_back('m');for(int i=0;i<3;++i)put(b,0);put(b,4);put(b,1041);put(b,32);put(b,3);put(b,3);put(b,0);
    for(int i=0;i<3;++i){floatValue(b,i==1?1:0);floatValue(b,0);floatValue(b,i==2?1:0);floatValue(b,0);floatValue(b,1);floatValue(b,0);floatValue(b,0);floatValue(b,0);}
    b.insert(b.end(),{0,0,1,0,2,0});return b;
}
static Bytes treeFixture() {
    Bytes b;put(b,3);put(b,0);put(b,8);for(int i=0;i<12;++i)floatValue(b,0);
    put(b,0);put(b,1);put(b,0);put(b,1);put(b,1);b.push_back('t');put(b,0);put(b,0);put(b,0);
    put(b,3);for(int i=0;i<3;++i){for(int j=0;j<6;++j)floatValue(b,j==i?1:0);put(b,0);for(int j=0;j<4;++j)floatValue(b,0);}
    put(b,3);b.insert(b.end(),{0,0,1,0,2,0});return b;
}
static void halfValue(Bytes& b,uint16_t n){b.push_back(uint8_t(n));b.push_back(uint8_t(n>>8));}
static Bytes collisionFixture(uint16_t material=88) {
    Bytes b;put(b,0xeb97c2fa);put(b,5);put(b,3);
    for(auto p:{bf::V3{0,-2,-2},bf::V3{0,2,-2},bf::V3{0,0,2}}) {
        for(unsigned i=0;i<3;++i)floatValue(b,p[i]);halfValue(b,0xabcd);b.push_back(0x12);b.push_back(0x34);
    }
    put(b,1);halfValue(b,0);halfValue(b,1);halfValue(b,2);halfValue(b,material);
    put(b,1);put(b,0);put(b,1); // reference capacity, descendant capacity, BSP faces
    floatValue(b,1);floatValue(b,0);floatValue(b,0);put(b,0x7fc00000); // stamp is NOT a float
    put(b,0);put(b,1);put(b,2);put(b,90); // independent BSP material
    for(int i=0;i<6;++i)floatValue(b,0);put(b,1);put(b,0);b.push_back(0);b.push_back(0);
    return b;
}
struct RoutingFixture {
    bf::GridUpdateSchedule schedule;
    bf::BinSphereGrid binary,otherBinary;
    bf::QuadSphereGrid quad,otherQuad;
    bf::ObjectGridRouting routing;
    explicit RoutingFixture(bool initialized=false):schedule(initialized),quad(bf::V3{0,0,0},4,64),otherQuad(bf::V3{0,0,0},4,64),routing(schedule,binary,quad,otherBinary,otherQuad){}
};
static bf::CollisionMeshData collisionData() {auto b=collisionFixture();bf::Reader r{b};return bf::readCollisionMesh(r,b.size());}
static bf::M4 quarterTurn() {
    bf::M4 m=matrix_identity_float4x4;m.columns[0]={0,0,-1,0};m.columns[2]={1,0,0,0};m.columns[3]={10,20,30,1};return m;
}
static bf::CollisionObjectState objectState(uintptr_t id,float radius=1) {
    bf::CollisionObjectState s;s.identity=id;s.root.identity=id;s.radius=s.root.radius=radius;
    s.root.hasNode=s.root.mobile=true;return s;
}
static Bytes meshWithCollision(const std::vector<Bytes>& lods) {
    auto b=meshFixture();set(b,33,uint32_t(lods.size()));Bytes sections;
    for(const auto& lod:lods){put(sections,uint32_t(lod.size()));sections.insert(sections.end(),lod.begin(),lod.end());}
    b.insert(b.begin()+37,sections.begin(),sections.end());return b;
}
static bf::Terrain previewTerrain(float slope=0) {
    bf::Terrain t;t.side=64;t.worldSize=256;t.yScale=4;t.waterLevel=0;
    for(unsigned z=0;z<t.side;++z)for(unsigned x=0;x<t.side;++x) {
        float raw=(10+slope*float(x)*4)*256/t.yScale;check(raw>=0&&raw<=65535);
        auto sample=uint16_t(raw);
        t.heightSamples.push_back(sample);t.heights.push_back(float(sample)*t.yScale/256);
    }
    return t;
}
static bf::AnimationStates previewAnimationFixture() {
    bf::AnimationStates d;d.states.resize(3);
    auto& s=d.states[0];s.name="Lb_Stand";s.sound=1;s.clips={{"stand",.8f,true}};s.transitions={{{{9,.5f,1}},1}};
    auto& j=d.states[1];j.name="Lb_StandJump";j.sound=4;j.clips={{"jump",1.1f,false}};j.doneState=0;
    d.states[2].name="Ub_StandAim";d.states[2].itemTransition=true;return d;
}
static bf::SoldierPoseCameras previewCameraFixture() {
    return bf::SoldierPoseCameras::load("ObjectTemplate.setPoseCameraPos c_BfSoldierStanding 0/.65/0\nObjectTemplate.setPoseCameraPos c_BfSoldierCrouching 0/.12/0\nObjectTemplate.setPoseCameraPos c_BfSoldierLying 0/-.7/0\n");
}
static bf::AnimationStates previewCrouchFixture() {
    auto d=previewAnimationFixture();
    bf::AnimationState enter;enter.name="Lb_StandToCrouch";enter.flags=0x20;enter.sound=6;
    enter.clips={{"crouch",12,false}};enter.doneState=4;d.states.push_back(enter);
    bf::AnimationState hold;hold.name="Lb_Crouch";hold.flags=0x20;hold.clips={{"hold",.8f,true}};
    hold.transitions={{{{29,.5f,100}},4}};hold.returnState=5;d.states.push_back(hold);
    bf::AnimationState leave;leave.name="Lb_CrouchToStand";leave.sound=7;leave.clips={{"crouch",-10,false}};
    leave.doneState=0;d.states.push_back(leave);return d;
}
static bf::AnimationStates previewProneFixture() {
    auto d=previewCrouchFixture();
    auto add=[&](const char* name,float speed,int done,uint32_t flags=0x40,float movement=1) {
        bf::AnimationState s;s.name=name;s.clips={{name,speed,done<0}};s.doneState=done;s.flags=flags;s.movement={movement,1,1};d.states.push_back(s);
    };
    add("Lb_StandToLie",6,7);add("Lb_CrouchToLie",1.6f,11);
    add("Lb_LieToCrouch",-2,4,0x20);add("Lb_LieToStand",-3,5);
    add("Lb_RunStandToLie",1.4f,11,0x40,6);add("Lb_Lie",1,-2);
    return d;
}
static bf::AnimationStates previewSwimFixture() {
    auto d=previewProneFixture();
    for(auto prefix:{"Lb_","Ub_"})for(auto suffix:{"StartSwim","Floating","SwimForward","SwimBackward","EndSwim"}) {
        bf::AnimationState s;s.name=std::string(prefix)+suffix;s.flags=prefix==std::string("Lb_")?10:0;s.morph=4;s.clips={{s.name,1,true}};d.states.push_back(s);
    }
    bf::AnimationState stand;stand.name="Ub_Stand";stand.itemTransition=true;d.states.push_back(stand);
    for(auto prefix:{"Lb_","Ub_"}) {
        auto id=[&](const char* suffix){return d.find(std::string(prefix)+suffix);};
        auto& enter=d.states[id("StartSwim")];enter.clips[0].speed=3.6f;enter.clips[0].loop=false;enter.doneState=id("SwimForward");
        auto& leave=d.states[id("EndSwim")];leave.clips[0].speed=-3.2f;leave.clips[0].loop=false;leave.doneState=id("Stand");
        auto& floating=d.states[id("Floating")];floating.clips[0].speed=.4f;floating.transitions={{{{3,.5f,1}},id("SwimForward")},{{{3,-1,-.5f}},id("SwimBackward")}};
        for(auto suffix:{"SwimForward","SwimBackward"}){auto& moving=d.states[id(suffix)];bool forward=suffix==std::string("SwimForward");moving.returnState=id("Floating");moving.transitions={{{{3,forward?.5f:-1,forward?1:-.5f}},id(suffix)}};}
    }
    return d;
}
// Integration fixture with supplied animation sound/flags, NOT an animation
// scheduler. Reuses the native input, node, serialized object and terrain paths.
struct JumpFrameFixture {
    bf::Terrain terrain=previewTerrain();
    bf::ObjectNode node;
    bf::RootSoldierFrame frame{node,1,100};
    bf::SoldierCollisionPoints body;
    bf::CollisionMeshData ceiling=collisionData();
    bf::M4 ceilingPose=matrix_identity_float4x4;
    bf::SoldierNodeParameters parameters{30,-14.729999542236328f,1,1,100,{0,0,0},100};
    unsigned stamp=0,jumps=0,objectHits=0;
    explicit JumpFrameFixture(bool overhead=false):withCeiling(overhead) {
        node.flags=bf::collisionCandidateFlags|0x04000000;node.refreshGrid=[](auto&){};
        node.world.columns[3]={100,11,100,1};frame.physics.position={100,11,100};
        // Turn the serialized +X-facing triangle into a downward-facing ceiling.
        ceilingPose.columns[0]={0,-1,0,0};ceilingPose.columns[1]={1,0,0,0};
        ceilingPose.columns[3]={100,12.2f,100,1};
    }
    bool withCeiling;
    void step(float action=0,int sound=0,uint32_t animationFlags=0) {
        float accepted=bf::soldierJumpAction(action,animationFlags,frame.support,[&]{return sound;});
        if(accepted!=0){bf::applyRootSoldierJumpRequest(frame,bf::V3{0,0,0},30);++jumps;}
        else bf::applyRootSoldierLandRequest(frame,bf::V3{0,0,0});
        frame.support.finishInput(1.0f/30);
        bf::SoldierFrameCalls calls;calls.worldCollision=[&](float){return ++stamp;};
        calls.objectContacts=[&](float dt) {
            if(!withCeiling)return;
            bf::SoldierObjectSweep sweep{node.worldPosition(),node.worldPosition(),frame.physics.velocity,{0,0,0},matrix_identity_float3x3,dt,{1,0},true,true};
            bf::SoldierObjectCalls c;c.query=[&](auto start,auto direction,uint32_t material)->std::optional<bf::ObjectGeometryHit> {
                auto h=bf::queryCollisionMeshWorld(ceiling,ceilingPose,start,direction,material);if(!h)return {};
                return bf::ObjectGeometryHit{h->point,h->normal,h->normalDistance,h->segmentDistance,h->material};
            };
            c.firstPosition=[&]{return node.worldPosition();};c.secondPosition=[&]{return ceilingPose.columns[3].xyz;};
            c.firstTangentSpeed=[&](auto){return frame.physics.velocity;};c.secondTangentSpeed=[](auto){return bf::V3{0,0,0};};
            c.firstCollision=[&](const auto& contact){frame.support.collision(frame.response,contact.normal,false,contact.secondMaterial);return true;};
            c.secondCollision=[](const auto&){return true;};
            c.firstImpulse=[&](const auto& contact){frame.response.accumulate(contact.relativePoint,contact.velocity,contact.normal,{1,0,0},{1,0,0},contact.penetration);};
            objectHits+=bf::visitSoldierObjectContacts(body,sweep,c);
        };
        calls.terrainContacts=[&](float) {
            bf::TerrainBroadPhaseGeometry bounds{{-.4f,-1,-.4f},{.4f,.8f,.4f},{0,0,1}};
            auto gate=bf::soldierTerrainPointGate(0,true,17,node.worldPosition(),bounds,[&](float x,float z){return terrain.facetedCollisionSurfaceAt(x,z).height;});
            if(gate==bf::TerrainPointGate::CheckVertices)bf::visitSoldierTerrainContacts(terrain,body,matrix_identity_float3x3,node.worldPosition(),
                [&](auto){return frame.physics.velocity;},[&](const auto& contact) {
                    if(contact.invokesCollisionCallback)frame.support.collision(frame.response,contact.normal,true,contact.terrainMaterial);
                    frame.response.accumulate(contact.relativePoint,contact.velocity,contact.normal,{1,0,0},{1,0,0},contact.penetration);
                });
        };
        bf::advanceRootSoldierFrame(frame,parameters,calls);
    }
};
#include "vehicle_damage.hpp"
#include "barbed_wire.hpp"
#include "passive_vehicle_forces.hpp"
#include "object_armor_equipment166.hpp"
#include "passive_vehicle_integration.hpp"
#include "object_spawner_hold.hpp"
#include "boat_ladders.hpp"
#include "bfv_vehicle_winch.hpp"
#include "bfv_local_rounds.hpp"
#include "midway_bots.hpp"
#include "expansion_coop.hpp"
#include "match_demo_weather.hpp"
#include "explosion.hpp"
int main() {
    auto path=std::filesystem::temp_directory_path()/("bf1942-tests-"+std::to_string(getpid())+".rfa");
    auto write=[&](const Bytes& bytes) { std::ofstream file(path,std::ios::binary);file.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());check(bool(file)); };
    int count=0;
    auto test=[&](const char* label,const std::function<void()>& run) {
        try{run();}catch(const std::exception& e){throw std::runtime_error(std::string(label)+": "+e.what());}
        ++count; std::cout<<"PASS "<<label<<'\n';
    };
    auto rejects=[&](const Bytes& b) { write(b); bool failed=false;try { bf::Archive a(path); for(auto& e:a.entries()) a.read(e); }catch(const std::exception&) {failed=true;}check(failed); };
    try {
        vehicleTests(test);
        objectSpawnerHoldTests(test);
        boatLadderTests(test);
        bfvVehicleWinchTests(test);
        bfvLocalRoundTests(test,write,path);
        midwayBotTests(test,write,path);
        matchDemoWeatherTests(test,[](bool ok){check(ok);});
        expansionCoopTests(test,write,path);
        vehicleTurretTests(test);
        turretAudioTests(test);
        landSeaControlTests(test);
    trackedVehicleEngineTests(test);
        audioTests(test);
        genericEngineAudioTests(test);
        vehicleEngineVisualTests(test);
        vehicleCameraTests(test);
        vehicleWeaponTests(test);
        vehicleWeaponAudioTests(test);
        projectileDamageTests(test);
        projectileContactTests(test);
        projectileGridTests(test);
        vehicleProjectileWorldTests(test);
        combatAreaTests(test);
        waterExtentTests(test);
        particleEffectTests(test);
        objectLineTests(test);
        explosionQueryTests(test);
        soldierLifecycleTests(test);
        spawnMenuStateTests(test);
        menuFontTests(test);
        uiViewportTests(test);
        hudProfileTests(test);
        gameplayMapTests(test);
        aircraftControlTests(test);
        soldierHealthTests(test);
        soldierParachuteTests(test);
        animationScriptTests(test);
        handWeaponTests(test);
        gameplayAudioTests(test);
        crosshairTests(test);
        vehicleDamageTests(test);
        barbedWireTests(test);
        passiveVehicleForceTests(test);
        armorEquipmentTests166(test);
        passiveVehicleIntegrationTests(test);
        explosionTests(test);
        test("Effect siblings keep authored ordinals while a later placement can repair a rejected field",[]{
            bf::EffectChildPlacementEdits edits;
            std::vector<bf::Placement> children;std::vector<std::string> issues;
            for(const char* name:{"One","Bad","Three","Repaired"}){
                edits.apply("addtemplate",name,children);
                edits.apply("setposition","-/0/-30",children);
            }
            edits.apply("setposition","\"-30 / 0 / 0\" 0",children);
            edits.apply("setposition","0/0/30 2",children);
            edits.apply("setactivetemplate","3",children);
            edits.apply("setposition","30/0/0",children);
            edits.finish("smoke",children,issues);
            check(children.size()==3&&children[0].position.x==-30&&children[1].position.z==30&&children[2].position.x==30);
            check(issues.size()==1&&issues[0].find("child 1 (bad)")!=std::string::npos);
        });
        test("soldier look loads raw template limits without substituting lying bone limits",[&] {
            auto l=bf::SoldierLookLimits::load("ObjectTemplate.setTurnLeftRightAngle 20 14\nObjectTemplate.setPointUpDownAngle 38 38\nObjectTemplate.setLiePointUpDownAngle 0 -6\n");
            check(l.left==20&&l.right==14&&l.up==38&&l.down==38);
            bool rejected=false;try{bf::SoldierLookLimits::load("ObjectTemplate.setTurnLeftRightAngle 20 14\n");}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("stationary head turns through inclusive limits before enabling body turn animation",[&] {
            bf::SoldierLook l;bf::SoldierLookLimits limits{20,14,38,38};bf::AnimationInput in;in.set(4,14);
            check(l.beforeTransitions(14,0,0,0,1,1,limits,in)==0&&l.yaw==-14&&in.get(4)==0);
            in.set(4,1);check(l.beforeTransitions(1,0,0,0,1,1,limits,in)==1&&l.yaw==-14&&in.get(4)==1);
            l={};in.set(4,-20);check(l.beforeTransitions(-20,0,0,0,1,1,limits,in)==0&&l.yaw==20&&in.get(4)==0);
            in.set(4,-1);check(l.beforeTransitions(-1,0,0,0,1,1,limits,in)==-1&&l.yaw==20&&in.get(4)==-1);
        });
        test("look suppression preserves unmapped input and full overshoot body request",[&] {
            bf::SoldierLook l;bf::SoldierLookLimits limits{20,14,38,38};bf::AnimationInput in;
            l.beforeTransitions(1,0,0,0,1,1,limits,in);check(in.present==0);
            in.set(4,100);check(l.beforeTransitions(100,0,0,0,1,1,limits,in)==100&&l.yaw==-14&&in.get(4)==100);
        });
        test("movement rotates the body to the head and clears relative head yaw",[&] {
            bf::SoldierLook l;l.yaw=-10;bf::SoldierLookLimits limits{20,14,38,38};bf::AnimationInput in;in.set(4,0);
            auto turn=l.beforeTransitions(0,1,0,0,1.0f/30,30,limits,in);
            auto body=l.afterTransitions(matrix_identity_float3x3,turn,0,1,0,0,1.0f/30,30,limits);
            check(l.yaw==0&&std::abs(body.columns[2].x-.5f)<.000001f&&std::abs(body.columns[2].z-.8660254f)<.000001f);
        });
        test("movement retains input turn before its separate head recenter",[&] {
            bf::SoldierLook l;bf::SoldierLookLimits limits{20,14,38,38};bf::AnimationInput in;in.set(4,5);
            auto turn=l.beforeTransitions(5,1,0,0,1,1,limits,in);check(turn==5&&in.get(4)==0);
            auto body=l.afterTransitions(matrix_identity_float3x3,turn,0,1,0,0,1,1,limits);
            check(l.yaw==0&&std::abs(body.columns[2].x-.5f)<.000001f);
        });
        test("soldier yaw preserves tilted up axis and handles its alternate basis seed",[&] {
            auto b=bf::advanceAliveSoldierOrientation(matrix_identity_float3x3,0x40,false,{-.6f,.8f,0},{});
            auto turned=bf::originalSoldierYaw(b,90);
            check(simd::length(b.columns[1]-turned.columns[1])<.000001f);
            check(std::abs(simd::dot(b.columns[2],turned.columns[2]))<.000001f&&std::abs(simd::determinant(turned)-1)<.000001f);
            simd::float3x3 pole{bf::V3{1,0,0},bf::V3{0,0,1},bf::V3{0,-1,0}};
            turned=bf::originalSoldierYaw(pole,90);check(simd::length(turned.columns[1]-pole.columns[1])<.000001f&&std::abs(simd::determinant(turned)-1)<.000001f);
            auto same=bf::originalSoldierYaw(b,0);for(unsigned i=0;i<3;++i)check(simd::all(same.columns[i]==b.columns[i]));
        });
        test("pitch reaches original template bounds without a viewer pitch clamp",[&] {
            bf::SoldierLook l;bf::SoldierLookLimits limits{20,14,38,38};
            l.afterTransitions(matrix_identity_float3x3,0,-100,0,0,0,1,1,limits);check(l.pitch==38&&l.swayPitch==30);
            auto camera=l.cameraRelative({0,.65f,0});check(camera.columns[2].y>.99f&&camera.columns[2].z<0); // 95 degrees, past vertical.
            l.afterTransitions(matrix_identity_float3x3,0,100,0,0,0,1,1,limits);check(l.pitch==-38&&l.swayPitch==-30);
        });
        test("look sway resets only through the original nonzero yaw fire branch",[&] {
            bf::SoldierLook l;bf::SoldierLookLimits limits{20,14,38,38};bf::AnimationInput in;
            l.swayPitch=7;l.beforeTransitions(0,0,0,1,1,1,limits,in);check(l.swayPitch==7);
            l.swayYaw=1;l.beforeTransitions(0,0,0,1,1,1,limits,in);check(l.swayYaw==0&&l.swayPitch==0);
            l.swayYaw=-10;l.beforeTransitions(0,1,0,0,1.0f/30,30,limits,in);check(std::abs(l.swayYaw+5)<.000001f);
            l.beforeTransitions(0,1,0,0,1,1,limits,in);check(l.swayYaw==0);
        });
        test("camera applies pitch then head yaw and inherits body tilt and local eye offset",[&] {
            bf::SoldierLook l;l.pitch=12;l.yaw=-10;auto local=l.cameraRelative({0,-.7f,0});
            check(std::abs(local.columns[2].x-.4330127f)<.000001f&&std::abs(local.columns[2].y-.5f)<.000001f&&std::abs(local.columns[2].z-.75f)<.000001f);
            auto body=bf::transform({10,20,30},{0,0,30});auto world=bf::originalMatrixMultiply(local,body);
            check(simd::length(world.columns[3].xyz-bf::originalTransformPoint(body,{0,-.7f,0}))<.000001f);
            auto view=bf::originalRigidInverse(world);auto center=bf::originalTransformPoint(view,bf::originalTransformPoint(world,{0,0,10}));
            check(simd::length(center-bf::V3{0,0,10})<.00001f);
        });
        test("infantry mouse settings require both installed literal values",[&] {
            auto s=bf::SoldierMouseSettings::load("rem ignored\ngame.setInfMouseSensitivity .25\ngame.setInfMouseInvert 0\n");check(s.sensitivity==.25f&&!s.invert);
            for(auto text:{"game.setInfMouseSensitivity .25", "game.setInfMouseSensitivity x\ngame.setInfMouseInvert 0", "game.setInfMouseSensitivity .25\ngame.setInfMouseInvert 2"}) {
                bool rejected=false;try{bf::SoldierMouseSettings::load(text);}catch(const std::exception&){rejected=true;}check(rejected);
            }
        });
        test("mouse scaling uses sensitivity affine mapping and finite input thresholds",[&] {
            float value=bf::soldierMouseAxis(100,1,.25f);check(std::abs(value-.135f)<.0000001f);
            check(bf::soldierMouseAxis(100,1,.25f,true)==-value);
            check(bf::sanitizeSoldierLookAxis(.001f)==.001f&&bf::sanitizeSoldierLookAxis(std::nextafter(.001f,0.0f))==0);
            check(bf::sanitizeSoldierLookAxis(99999)==99999&&bf::sanitizeSoldierLookAxis(100000)==0);
        });
        test("prone turning uses cached forward for motion and rotates camera with tilted body",[&] {
            auto t=previewTerrain(.5f);bf::Scene scene;bf::ContactMaterials m;auto d=previewProneFixture();auto c=previewCameraFixture();bf::SoldierLookLimits l{20,14,38,38};
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,61,100},&d,&c,0,&l);
            for(unsigned i=0;i<20;++i){p.stepInput({});p.visualUpdate(1.0f/30);}
            bf::SoldierPreviewInput in;in.prone=true;p.stepInput(in);
            for(unsigned i=0;i<120;++i){p.stepInput({});p.visualUpdate(1.0f/30);}
            check(p.pose()==2);auto before=p.state().object.worldTransform();auto position=p.state().physics.position;
            in={};in.forward=1;in.mouseX=5;p.stepInput(in);
            check(p.look().yaw==0&&p.state().physics.position.z>position.z&&std::abs(p.state().physics.position.x-position.x)<.001f);
            auto after=p.state().object.worldTransform();check(simd::length(before.columns[2].xyz-after.columns[2].xyz)>.3f);
            auto camera=p.cameraWorld();check(simd::length(camera.columns[1].xyz-after.columns[1].xyz)<.000001f&&camera.columns[1].x<-.4f);
            check(simd::length(camera.columns[3].xyz-bf::originalTransformPoint(after,p.cameraOffset()))<.000001f);
        });
        test("look rollback restores angles camera and body when leaving the trial",[&] {
            auto t=previewTerrain(.5f);bf::Scene scene;bf::ContactMaterials m;auto d=previewProneFixture();auto c=previewCameraFixture();bf::SoldierLookLimits l{20,14,38,38};
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,61,100},&d,&c,0,&l);
            for(unsigned i=0;i<20;++i)p.stepInput({});auto camera=p.cameraWorld();auto frames=p.frames();
            t.waterLevel=p.state().physics.position.y-1.001f;bf::SoldierPreviewInput in;in.prone=true;in.mouseX=100;in.mouseY=5;p.stepInput(in);
            check(!p.stoppedReason().empty()&&p.frames()==frames&&p.look().yaw==0&&p.look().pitch==0);
            auto after=p.cameraWorld();for(unsigned i=0;i<4;++i)check(simd::all(after.columns[i]==camera.columns[i]));
        });
        test("desktop adapter retains short-frame edges and samples catch-up mouse only once",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewProneFixture();auto c=previewCameraFixture();bf::SoldierLookLimits l{20,14,38,38};
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d,&c,0,&l);bf::SoldierPreviewControls pending;pending.prone=true;pending.mouseX=100;
            unsigned samples=0,edges=0,mouse=0;
            auto read=[&]{auto in=pending.sample({},.25f);++samples;edges+=in.prone;mouse+=in.mouseX!=0;return in;};
            p.updateInput(.001,read);check(samples==0&&pending.prone);
            p.updateInput(.1,read);check(samples==3&&edges==1&&mouse==1&&p.pose()==2&&p.look().yaw<0);
            p.updateInput(.2,read);check(edges==1&&mouse==1&&p.pose()==2);
        });
        test("BFV soldier leaves a zero-speed standing state and runs at the executable speed cap",[&] {
            auto terrain=previewTerrain();bf::Scene scene;bf::ContactMaterials materials;
            auto states=previewAnimationFixture();states.vietnamSoldierPhysics=true;
            states.states[0].movement={0,0,0};
            const auto run=int(states.states.size());
            states.states[0].transitions.push_back({{{3,.5f,1}},run});
            bf::AnimationState running;running.name="Lb_RunForward";running.movement={3,.3f,3.5f};
            running.clips={{"run",1.6f,true}};states.states.push_back(running);
            bf::SoldierPreview soldier(terrain,scene,materials,100,1,bf::V3{100,11,100},&states);
            for(unsigned i=0;i<60;++i)soldier.step(1,0,false,0);
            const auto position=soldier.state().object.worldPosition();
            check(soldier.lowerAnimation()->name()=="Lb_RunForward"&&position.z>110&&position.z<114);
            check(std::abs(position.y-terrain.heightAt(position.x,position.z)-1)<.05f);
        });
        test("BFV ramps, reverses and stops both signed axes and caps walk, crawl, swim and climb",[&] {
            bf::SoldierMotion motion;
            auto velocity=[&](unsigned pose,bool walk,unsigned flags){
                return motion.vietnamWorldVelocity({0,0,1},{1,0,0},pose,walk,flags,1,.5f);
            };
            motion.advance(1,-1,true);check(motion.forwardState==23&&motion.strafeState==-23);
            check(std::abs(velocity(0,false,0).z-6*std::pow(23.f/127,2))<.000001f);
            for(int i=0;i<5;++i)motion.advance(1,-1,true);
            check(motion.forwardState==127&&motion.strafeState==-127);
            check(std::abs(simd_length(velocity(0,false,0))-6)<.000001f);
            motion.advance(-1,0,true);check(motion.forwardState==-23&&motion.strafeState==-104);
            for(int i=0;i<5;++i)motion.advance(-1,0,true);
            check(velocity(0,false,0).z==-4&&velocity(0,true,0).z==-2&&velocity(2,false,0).z==-1);
            check(velocity(0,false,8).z==-4&&velocity(0,false,16).z==-2);
            check(velocity(0,false,0x80).z==-4&&velocity(0,false,0x80).z==-3&&velocity(0,false,0x80).z==-2);
            check(velocity(1,false,0x100).z==-2&&velocity(1,false,0x100).z==-1.5f&&velocity(1,false,0x100).z==-1);
            for(int i=0;i<6;++i)motion.advance(0,0,true);
            check(motion.forwardState==0&&motion.strafeState==0);
        });
        test("animation movement axes use strict signed-byte thresholds and preserve mapping",[&] {
            bf::SoldierMotion m;bf::AnimationInput input;input.set(3,.7f);input.set(0,-.7f);input.set(29,1);
            for(int n:{-127,-51,-50,0,50,51,127}) {
                m.forwardState=n;m.strafeState=-n;m.filterAnimationInput(input);
                float expected=n>50?1:n<-50?-1:0;check(input.get(3)==expected&&input.get(0)==-expected&&input.get(29)==1);
            }
            bf::AnimationInput absent;m.filterAnimationInput(absent);check(absent.present==0);
            m={-128,-128};m.advance(0,-1);check(m.forwardState==-116&&m.strafeState==-127);
            m={-128,-128};m.advance(1,1);check(m.forwardState==20&&m.strafeState==20);
        });
        test("animation axes sample momentum before ramp and during release",[&] {
            bf::SoldierMotion m;bf::AnimationInput input;input.set(3,1);
            for(int i=0;i<3;++i){m.filterAnimationInput(input);check(input.get(3)==0);m.advance(1,0);}
            m.filterAnimationInput(input);check(input.get(3)==1&&m.forwardState==60);
            m.advance(0,0);m.filterAnimationInput(input);check(input.get(3)==0);
        });
        test("crouch selector preserves original gates and release semantics",[&] {
            auto select=[](float input,uint32_t flags,uint16_t support=0,bool mounted=false,bool fall=false){return bf::soldierCrouchState(input,flags,support,mounted,fall);};
            check(std::string(select(1,0))=="Lb_StandToCrouch"); // No invented ground-contact gate.
            check(std::string(select(-1,0x40))=="Lb_LieToCrouch");
            for(uint32_t flag:{8u,16u,32u})check(select(1,flag)==nullptr);
            check(!select(0,0x20)&&!select(1,0,0x10)&&!select(1,0,0,true)&&!select(1,0,0,false,true));
            check(bf::soldierPose(0)==0&&bf::soldierPose(0x20)==1&&bf::soldierPose(0x40)==2&&bf::soldierPose(0x60)==1);
        });
        test("pose cameras load body-relative offsets and halve the difference per update",[&] {
            auto p=previewCameraFixture();check(p.positions[0].y==.65f&&p.positions[1].y==.12f&&p.positions[2].y==-.7f);
            auto c=bf::advanceSoldierPoseCamera(p.positions[0],p.positions[1]);check(std::fabs(c.y-.385f)<1e-7f);
            c=bf::advanceSoldierPoseCamera(c,p.positions[1]);check(std::fabs(c.y-.2525f)<1e-7f);
            for(auto s:{"", "ObjectTemplate.setPoseCameraPos bad 0/1/0", "ObjectTemplate.setPoseCameraPos c_BfSoldierStanding 0/nan/0"}) {
                bool rejected=false;try{bf::SoldierPoseCameras::load(s);}catch(const std::exception&){rejected=true;}check(rejected);
            }
        });
        test("prone selector uses old pose flags and current scaled physical input",[&] {
            auto select=[](uint32_t flags,float f=0,float scale=1){return std::string(bf::soldierProneState(1,flags,0,false,false,f,scale));};
            check(select(0)=="Lb_StandToLie"&&select(0,1)=="Lb_RunStandToLie");
            check(select(0,-1)=="Lb_StandToLie"&&select(0,1,0)=="Lb_StandToLie"&&select(0,-1,-1)=="Lb_RunStandToLie");
            check(select(0x60,1)=="Lb_CrouchToLie"&&select(0x48,1)=="Lb_LieToStand");
            check(!bf::soldierProneState(0,0,0,false,false,1,1));
            for(auto flags:{8u,16u})check(!bf::soldierProneState(1,flags,0,false,false,1,1));
            check(!bf::soldierProneState(1,0,0x10,false,false,1,1));
            check(!bf::soldierProneState(1,0,0,true,false,1,1)&&!bf::soldierProneState(1,0,0,false,true,1,1));
        });
        test("prone constants load without admitting unrelated state flags",[&] {
            auto p=bf::loadAnimationProjection([](const auto&){return "AnimationStateMachine.createState crawl\nAnimationStateMachine.addAnimation crawl 1 c_AsmLooping\nAnimationStateMachine.setFlag c_AsmIsLying\nAnimationStateMachine.setSoundTrigger c_SstCrawlMove\nAnimationStateMachine.addTransitionOne c_PILie .5 1 crawl\n";},"root.con",{"crawl"});
            auto& s=p.definitions.states[0];check(s.flags==0x40&&s.sound==11&&s.transitions[0].conditions[0].input==28);
        });
        test("prone terrain orientation queries current terrain and preserves an orthonormal body",[&] {
            unsigned queries=0;bf::V3 normal={-.6f,.8f,0};
            auto m=bf::advanceAliveSoldierOrientation(matrix_identity_float3x3,0x40,true,{0,0,1},[&]{++queries;return normal;});
            check(queries==1&&m.columns[1].x<-.06f&&m.columns[1].x>-.062f);
            for(unsigned i=0;i<120;++i)m=bf::advanceAliveSoldierOrientation(m,0x40,true,{0,0,1},[&]{return normal;});
            check(simd::length(m.columns[1]-normal)<.00001f);
            for(unsigned i=0;i<3;++i)check(std::fabs(simd::length(m.columns[i])-1)<.000001f);
            check(std::fabs(simd::dot(m.columns[0],m.columns[1]))<.000001f&&simd::dot(simd::cross(m.columns[0],m.columns[1]),m.columns[2])>.99999f);
        });
        test("prone object normal threshold is inclusive and never calls the terrain query",[&] {
            auto callback=[]()->bf::V3{throw std::runtime_error("Unexpected terrain query");};
            auto a=bf::advanceAliveSoldierOrientation(matrix_identity_float3x3,0x40,false,{.8f,std::nextafter(.3f,0.0f),0},callback);
            auto b=bf::advanceAliveSoldierOrientation(matrix_identity_float3x3,0x40,false,{.8f,.3f,0},callback);
            check(simd::all(a.columns[1]==bf::V3{0,1,0})&&b.columns[1].x>0);
        });
        test("standing body recovers upright with original strict threshold",[&] {
            auto m=matrix_identity_float3x3;m.columns[1]={1,.1f,0};
            auto a=bf::advanceAliveSoldierOrientation(m,0,false,{0,0,0},{});check(simd::all(a.columns[1]==bf::V3{0,1,0}));
            m.columns[1].y=std::nextafter(.1f,1.0f);
            auto b=bf::advanceAliveSoldierOrientation(m,0x20,false,{0,0,0},{});check(b.columns[1].x>.6f&&b.columns[1].y>.7f);
            for(unsigned i=0;i<24;++i)b=bf::advanceAliveSoldierOrientation(b,0,false,{0,0,0},{});
            check(simd::length(b.columns[1]-bf::V3{0,1,0})<.000001f);
        });
        test("degenerate prone basis preserves original early-exit writes",[&] {
            auto a=bf::advanceAliveSoldierOrientation(matrix_identity_float3x3,0x40,true,{0,0,0},[]{return bf::V3{0,-9,0};});
            check(simd::all(a.columns[1]==bf::V3{0,0,0})&&simd::all(a.columns[0]==bf::V3{1,0,0}));
            auto m=matrix_identity_float3x3;m.columns[2]={0,0,0};
            auto b=bf::advanceAliveSoldierOrientation(m,0x40,false,{.6f,.8f,0},{});
            check(b.columns[1].x>0&&simd::all(b.columns[0]==bf::V3{1,0,0}));
            m.columns[2]={0,2,0};auto c=bf::advanceAliveSoldierOrientation(m,0,false,{0,0,0},{});
            check(simd::all(c.columns[0]==bf::V3{0,0,0})&&simd::all(c.columns[2]==bf::V3{0,1,0}));
        });
        test("prone normal query covers all facet diagonals and ignores sea floor",[&] {
            bf::Terrain t;t.side=2;t.worldSize=8;t.yScale=1;t.heightSamples={0,256,512,1024};t.seaFloorLevel=NAN;
            const bf::V3 expected[]={{-2,4,-2},{-1,4,-3},{1,4,-3},{2,4,-2}};
            const simd::float2 points[]={{1,3},{3,1},{5,1},{7,3}};
            for(unsigned i=0;i<4;++i){auto n=t.collisionNormalAt(points[i].x,points[i].y);check(simd::length(n-simd::normalize(expected[i]))<.000001f);}
            check(simd::all(t.collisionNormalAt(1,3)==t.collisionNormalAt(9,11)));
            t.heightSamples={0,0,0,0};check(simd::all(t.collisionNormalAt(-1,-1)==bf::V3{0,1,0}));
        });
        test("world movement caps combined old forward and new right vectors",[&] {
            bf::SoldierMotion m;m.forwardState=m.strafeState=127;
            auto same=m.worldVelocity({0,0,1},{0,0,1});check(simd::all(same==bf::V3{0,0,6}));
            auto opposite=m.worldVelocity({0,0,1},{0,0,-1});check(simd::all(opposite==bf::V3{0,0,2}));
            m.strafeState=0;auto slope=m.worldVelocity({0,.6f,.8f},{1,0,0},2);
            check(simd::all(slope==bf::V3{0,.6f,.8f}));
            auto dive=m.worldVelocity({0,0,1},{1,0,0},2,true,1,6);check(dive.z==6); // Walk has no prone effect.
            m.forwardState=-127;check(m.worldVelocity({0,0,1},{1,0,0},2).z==-1);
        });
        test("crouch script constants flags and backward completion are resolved",[&] {
            auto p=bf::loadAnimationProjection([](const auto&){return "AnimationStateMachine.createState s\nAnimationStateMachine.addAnimation crouch -10 c_AsmPlayOnce\nAnimationStateMachine.setFlag c_AsmIsCrouching\nAnimationStateMachine.setFlag c_AsmIsCrouching\nAnimationStateMachine.setSoundTrigger c_SstFromCrouch\nAnimationStateMachine.addTransitionOne c_PICrouch .5 100 s\n";},"root.con",{"s"});
            auto& s=p.definitions.states[0];check(s.flags==32&&s.sound==7&&!s.clips[0].loop&&s.transitions[0].conditions[0].input==29);
        });
        test("animation script projection follows includes overrides and forward targets",[&] {
            std::map<std::string,std::string> files={
                {"animations/root.con","AnimationStateMachine.init\nrun states\ninclude speed.inc 1.10\n"},
                {"animations/states.con","AnimationStateMachine.createState stand\nAnimationStateMachine.addAnimation stand.baf 1 1\nAnimationStateMachine.addTransitionOne c_PIAction .5 1 jump\nAnimationStateMachine.addToLatestTransition c_PIWalk 0 .5\nAnimationStateMachine.createState jump\nAnimationStateMachine.addAnimation jump.baf .8 0\nAnimationStateMachine.setSoundTrigger c_SstJump\nAnimationStateMachine.addTransitionWhenDone stand\n"},
                {"animations/speed.inc","AnimationStateMachine.set3pAnimationSpeed jump v_arg1\nAnimationStateMachine.set1pAnimationSpeed jump 5\n"}};
            auto p=bf::loadAnimationProjection([&](const auto& name){return files.at(name);},"animations/root.con",{"stand","jump"});
            check(p.scripts.size()==3&&p.definitions.states[1].clips[0].speed==1.1f&&p.definitions.states[1].sound==4);
            check(p.definitions.states[0].transitions[0].conditions.size()==2&&p.definitions.states[1].doneState==0);
        });
        test("animation projection honors comments and omits unrelated references",[&] {
            auto p=bf::loadAnimationProjection([](const auto&){return "beginRem\nAnimationStateMachine.createState selected\nendRem\nAnimationStateMachine.createState selected\nAnimationStateMachine.setCameraShakeYaw 0 1 2\nAnimationStateMachine.createState omitted\nAnimationStateMachine.returnToState selected\n";},"root.con",{"selected"});
            check(p.definitions.states.size()==1&&p.visualCommands==1&&p.definitions.states[0].returnState==-1);
        });
        test("both animation loaders preserve fast mouse turns and literal secondary ranges",[&] {
            const std::string script=
                "AnimationStateMachine.init\n"
                "AnimationStateMachine.createState Stand\n"
                "AnimationStateMachine.setSpeed 0 0 0\n"
                "AnimationStateMachine.addTransitionOne c_PIMouseLookX -1 -.01 Left\n"
                "AnimationStateMachine.addToLatestTransition c_PIThrottle -1 1\n"
                "AnimationStateMachine.addTransitionOne c_PIMouseLookX .01 1 Right\n"
                "AnimationStateMachine.createState Left\nAnimationStateMachine.setSpeed 0 .8 0\n"
                "AnimationStateMachine.createState Right\nAnimationStateMachine.setSpeed 0 .8 0\n";
            auto read=[&](const auto&){return script;};
            auto projected=bf::loadAnimationProjection(read,"root.con",{"Stand","Left","Right"});
            auto full=bf::loadAnimationScript(read,[](const auto&){return true;},"root.con");
            for(const auto* definitions:{&projected.definitions,&full.definitions}){
                auto turn=[&](float mouse,float throttle){
                    bf::AnimationInstance actor(*definitions,0);bf::AnimationInput input;
                    input.set(4,mouse);input.set(3,throttle);actor.checkTransitions(input,{});
                    return actor.name();
                };
                check(turn(-2.43f,1)=="Left"&&turn(2.43f,0)=="Right");
                check(turn(-999999,0)=="Left"&&turn(999999,0)=="Right");
                check(turn(1000000,0)=="Stand"&&turn(-.005f,0)=="Stand");
                check(turn(-2.43f,1.01f)=="Stand");
            }
        });
        test("animation projection rejects incomplete modified and recursive definitions",[&] {
            for(auto script:{"AnimationStateMachine.createState selected\nAnimationStateMachine.addTransitionWhenDone missing",
                "AnimationStateMachine.createState selected\nAnimationStateMachine.setOtherState 0 missing",
                "AnimationStateMachine.createState selected\nAnimationStateMachine.addAnimation a 1 1\nAnimationStateMachine.set3pAnimationSpeed selected variable",
                "AnimationStateMachine.createState selected\nif variable", "run root", "rem no definition"}) {
                bool rejected=false;try{bf::loadAnimationProjection([&](const auto&){return script;},"root.con",{"selected"});}catch(const std::exception&){rejected=true;}check(rejected);
            }
        });
        test("animation speed sentinel preserves existing entries",[&] {
            auto p=bf::loadAnimationProjection([](const auto&){return "AnimationStateMachine.createState s\nAnimationStateMachine.addAnimation 3p .8 1\nAnimationStateMachine.addAnimation 1p .5 1\nAnimationStateMachine.setAnimationSpeed s 1.1 4711\n";},"root.con",{"s"});
            check(p.definitions.states[0].clips[0].speed==1.1f&&p.definitions.states[0].clips[1].speed==.5f);
        });
        test("unarmed item transition resolves itself and requires an explicit provider",[&] {
            auto d=previewAnimationFixture();bf::AnimationInstance a(d,2);a.update(.1f,1,[]{return 0u;},std::string{});
            check(a.current==2&&a.sound()==0&&a.phase==100);
            bool rejected=false;try{a.update(.1f,1,[]{return 0u;});}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("missing compound item returns to the default state without recursion",[&] {
            auto d=previewAnimationFixture();bf::AnimationInstance a(d,0);a.setCurrent(2);a.update(.1f,1,[]{return 0u;},std::string("missing"));check(a.current==0);
        });
        test("animation input preserves absent values as zero and inclusive transition bounds",[&] {
            bf::AnimationStates d;d.states.resize(2);d.states[0].name="stand";d.states[1].name="jump";
            d.states[0].transitions={{{{9,.5f,1}},1}};bf::AnimationInstance a(d,0);bf::AnimationInput input;
            input.values[9]=1;a.checkTransitions(input,{});check(a.current==0);
            input.set(9,.5f);a.checkTransitions(input,{});check(a.current==1);
            a.reset(0);input.set(9,1);a.checkTransitions(input,{});check(a.current==1);
            a.reset(0);input.set(9,std::nextafter(1.0f,2.0f));a.checkTransitions(input,{});check(a.current==0);
        });
        test("animation follows ordered transitions recursively and returns final movement scales",[&] {
            bf::AnimationStates d;d.states.resize(3);for(int i=0;i<3;++i)d.states[i].name=std::to_string(i);
            d.states[0].transitions={{{{3,.5f,1}},1},{{{9,.5f,1}},2}};
            d.states[1].transitions={{{{9,.5f,1},{12,.5f,1}},2}};d.states[2].movement={.5f,.25f,.75f};
            bf::AnimationInstance a(d,0);bf::AnimationInput input;input.set(3,1);input.set(9,1);
            a.checkTransitions(input,{});check(a.current==1);input.set(12,1);
            auto movement=a.checkTransitions(input,{});check(a.current==2&&movement&&(*movement)[0]==.5f&&(*movement)[2]==.75f);
        });
        test("animation selection consumes a random draw without advancing first tick",[&] {
            bf::AnimationStates d;d.states.push_back({});auto& s=d.states[0];s.name="jump";s.clips={{"jump.baf",1.1f,false}};s.sound=4;
            bf::AnimationInstance a(d,0);unsigned draws=0;auto random=[&]{++draws;return 3u;};a.update(.1f,58,random);
            check(a.phase==0&&a.previousState==0&&std::fabs(a.idleTime-6.9f)<1e-6f&&draws==1&&a.sound()==4);
            a.update(.1f,58,random);check(a.phase==(.1f*1.1f)&&draws==1);
        });
        test("forward and backward completion require crossing strict phase endpoints",[&] {
            for(float speed:{2.0f,-2.0f}) {
                bf::AnimationStates d;d.states.resize(2);d.states[0].name="stand";d.states[1].name="jump";
                d.states[1].clips={{"jump.baf",speed,false}};d.states[1].doneState=0;
                bf::AnimationInstance a(d,0);a.setCurrent(1);auto random=[]{return 0u;};
                a.update(.25f,0,random);a.update(.25f,0,random);a.update(.25f,0,random);
                check(a.current==1&&a.phase==(speed>0?1.0f:0.0f));a.update(.25f,0,random);
                check(a.current==0&&a.previousState==1&&a.idleTime==1000); // Default target defers its update.
            }
        });
        test("nondefault completion recursively initializes target within the same update",[&] {
            bf::AnimationStates d;d.states.resize(3);for(int i=0;i<3;++i)d.states[i].name=std::to_string(i);
            d.states[1].clips={{"jump",2,false}};d.states[1].doneState=2;d.states[2].clips={{"run",1,true}};
            bf::AnimationInstance a(d,0);unsigned draws=0;auto random=[&]{++draws;return 0u;};a.setCurrent(1);
            a.update(1,0,random);a.update(1,0,random);check(a.current==2&&a.previousState==2&&draws==2&&a.idleTime==3&&a.phase==2);
        });
        test("pose sentinel resolves to default and input return transition runs immediately",[&] {
            bf::AnimationStates d;d.states.resize(2);d.states[0].name="stand";d.states[1].name="run";d.states[1].returnState=65535;
            bf::AnimationInstance a(d,0);a.setCurrent(1);bf::AnimationInput input;a.checkTransitions(input,{});check(a.current==0);
        });
        test("animation input changes use sentinel timer until next state update",[&] {
            bf::AnimationStates d;d.states.resize(2);d.states[0].name="a";d.states[1].name="b";d.states[1].clips={{"b",1,true}};
            bf::AnimationInstance a(d,0);a.setCurrent(1);a.idleTime=-1;a.checkTransitions({},{});check(a.idleTime==1000);
            a.update(.1f,0,[]{return 2u;});check(a.idleTime==6.0f-.1f);a.checkTransitions({},{});check(a.idleTime==6.0f-.1f);
        });
        test("expired idle selection is overridden by a matching input but still consumes random",[&] {
            bf::AnimationStates d;d.states.resize(3);for(int i=0;i<3;++i)d.states[i].name=std::to_string(i);
            d.states[0].clips={{"stand",1,true}};d.states[0].idleStates={1};d.states[0].transitions={{{{9,.5f,1}},2}};
            bf::AnimationInstance a(d,0);a.update(0,0,[]{return 0u;});a.idleTime=-.1f;unsigned draws=0;bf::AnimationInput input;input.set(9,1);
            a.checkTransitions(input,[&]{++draws;return 0u;});check(draws==1&&a.current==2);
        });
        test("loop selection supports synchronized and random phase with original divisors",[&] {
            bf::AnimationStates d;d.states.push_back({});auto& s=d.states[0];s.name="loop";s.clips={{"loop",1,true}};
            bf::AnimationInstance a(d,0);a.synchronizedPhase=.75f;a.update(.1f,0,[]{return 0u;});check(a.phase==.75f);
            s.randomizeLoop=true;bf::AnimationInstance b(d,0);unsigned draws=0;b.update(.1f,0,[&]{++draws;return 127u;});
            check(b.phase==127.0f/255&&draws==2);
        });
        test("animation index 58 resolves only when selecting and invalid index uses phase 100",[&] {
            bf::AnimationStates d;d.states.resize(2);d.states[0].name="default";d.states[1].name="jump";
            d.states[1].clips={{"3p",1,false},{"1p",-2,false}};d.states[1].doneState=0;
            bf::AnimationInstance a(d,0);a.setCurrent(1);a.update(.1f,58,[]{return 0u;});check(a.phase==1);
            a.update(.1f,0,[]{return 0u;});check(a.phase==.8f); // Existing entry remains selected.
            a.reset(0);a.setCurrent(1);a.update(.1f,7,[]{return 0u;});check(a.current==0&&a.phase==100);
        });
        test("nonloop fire input restarts phase only on the original rising edge",[&] {
            bf::AnimationStates d;d.states.push_back({});auto& s=d.states[0];s.name="fire";s.clips={{"fire",1,false}};s.transitions={{{{8,.5f,1}},0}};
            bf::AnimationInstance a(d,0);auto random=[]{return 0u;};a.update(.2f,0,random);a.update(.2f,0,random);
            bf::AnimationInput input;input.set(8,1);a.checkTransitions(input,random);check(a.phase==0&&a.firePressed);
            a.update(.2f,0,random);a.checkTransitions(input,random);check(a.phase==.2f);
            input.set(8,0);a.checkTransitions(input,random);input.set(8,1);a.checkTransitions(input,random);check(a.phase==0);
        });
        test("animation cycle safeguards reject unresolved recursive input loops",[&] {
            bf::AnimationStates d;d.states.resize(2);d.states[0].name="a";d.states[1].name="b";d.states[0].returnState=1;d.states[1].returnState=0;
            bf::AnimationInstance a(d,0);bool rejected=false;try{a.checkTransitions({},{});}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("retail random arithmetic uses wrapping 32 bit state and 15 bit output",[&] {
            bf::AnimationRandomStream r{1};check(r.next()==16838&&r.seed==1103527590u);check(r.next()==5758&&r.seed==2524885223u);check(r.next()==10113);
        });
        check(lzo_init()==LZO_E_OK);
        Bytes data(20000);for(size_t i=0;i<data.size();++i)data[i]=uint8_t(i*37);
        test("original archive path cleanup is distinct from object and host paths",[&] {
            check(bf::originalArchivePath("/StandardMesh/\\DesertCombat//ArmoryKits/tabuk_kit.sm")=="standardmesh/desertcombat/armorykits/tabuk_kit.sm");
            check(bf::originalArchivePath("a/b/../../Folder/Test.CON")=="folder/test.con");
            check(bf::originalArchivePath("./folder/./test.con")=="./folder/./test.con");
            check(bf::originalArchivePath("folder/..")=="folder/.."&&bf::originalArchivePath("../folder/test.con")=="../folder/test.con");
            check(bf::canonical("A//B/../C")=="a//b/../c");
        });
        test("uncompressed round trip",[&] {auto f=fixture(data,false);write(f.bytes);bf::Archive a(path);check(a.read("folder/test.CON")==data);});
        test("LZO single segment",[&] {auto f=fixture(data);write(f.bytes);bf::Archive a(path);check(a.read("FOLDER\\TEST.CON")==data);});
        test("LZO multiple segments",[&] {auto f=fixture(data,true,true);write(f.bytes);bf::Archive a(path);check(a.read(a.entries().at(0))==data);});
        test("empty compressed resources retain metadata without decoding their unused block",[&] {
            // Exact zero-output block carrier in the unchanged H6_Skid.rs and
            // SA342_Skid.rs. FlatLZOReadStream::read makes no payload request.
            Bytes b(156,0);set(b,4,1);put(b,1);put(b,4);put(b,0);put(b,0);
            b.insert(b.end(),{0x11,0x11,0,0});set(b,0,uint32_t(b.size()));
            put(b,1);const std::string name="empty.rs";put(b,uint32_t(name.size()));b.insert(b.end(),name.begin(),name.end());
            put(b,20);put(b,0);put(b,156);put(b,0);put(b,0);put(b,0);
            write(b);{bf::Archive a(path);check(a.entries().front().size==0&&a.read(name).empty());}
            auto invalid=b;set(invalid,168,1);rejects(invalid); // Still enforce payload extent.
            invalid=b;set(invalid,164,1);rejects(invalid); // Still enforce declared output total.
        });
        test("missing asset",[&] {write(fixture(data).bytes);bf::Archive a(path);bool failed=false;try {a.read("absent");}catch(const std::exception&) {failed=true;}check(failed);});
        test("truncated header",[&] {rejects(Bytes(100));});
        test("table outside file",[&] {auto f=fixture(data);set(f.bytes,0,0xfffffff0);rejects(f.bytes);});
        test("entry count overflow",[&] {auto f=fixture(data);set(f.bytes,f.table,0xffffffff);rejects(f.bytes);});
        test("name length overflow",[&] {auto f=fixture(data);set(f.bytes,f.table+4,0xffffffff);rejects(f.bytes);});
        test("truncated metadata",[&] {auto f=fixture(data);f.bytes.pop_back();rejects(f.bytes);});
        test("asset range overflow",[&] {auto f=fixture(data);set(f.bytes,f.metadata+8,0xfffffff0);rejects(f.bytes);});
        test("decoded allocation limit",[&] {auto f=fixture(data);set(f.bytes,f.metadata+4,0xffffffff);rejects(f.bytes);});
        test("segment count overflow",[&] {auto f=fixture(data);set(f.bytes,156,0xffffffff);rejects(f.bytes);});
        test("segment range overflow",[&] {auto f=fixture(data);set(f.bytes,168,0xfffffff0);rejects(f.bytes);});
        test("segment size mismatch",[&] {auto f=fixture(data);set(f.bytes,164,3);rejects(f.bytes);});
        test("damaged LZO stream",[&] {auto f=fixture(data);for(size_t i=172;i<f.table;++i)f.bytes[i]=0;rejects(f.bytes);});
        test("unsupported compression",[&] {auto f=fixture(data);set(f.bytes,4,2);rejects(f.bytes);});
        test("Shared transform conversion retains the prior axis after a failed later extraction",[]{
            const auto value=bf::originalConsoleReusedFloatComponents<3>("-5.004/-5.384-/0.473","child rotation");
            check(value[0]==-5.004f&&value[1]==-5.384f&&value[2]==value[1]);
            const auto sticky=bf::originalConsoleReusedFloatComponents<3>("4/x/9","child rotation");
            check(sticky[0]==4&&sticky[1]==4&&sticky[2]==4);
            bool undefined=false;
            try{bf::originalConsoleReusedFloatComponents<3>("-/0/9","child rotation");}
            catch(const std::runtime_error&){undefined=true;}
            check(undefined);
        });
        test("Conquest executes nested map scripts using the actual session rules", [&]{
            write(scriptsFixture({
                {"bf1942/game/init.con","Game.setNumberOfTickets 1 75\nGame.setNumberOfTickets 2 95\nGame.setTicketLostPerMin 1 4\nGame.setTicketLostPerMin 2 8\n"},
                {"bf1942/game/rules.con","Game.gamePlayMode -> v_mode\nif v_mode == GPM_COOP\nv_custom = Coop\nelse\nv_custom = PvP\nendif\n"},
                {"test/init.con","var v_custom\nconsole.useRelativePaths 0\nrun bf1942/game/rules.con\nconsole.useRelativePaths 1\nif v_custom == PvP\nrun objects/pvp\nelse\ninclude objects/coop.inc\nendif\n"},
                {"test/objects/pvp.con","Game.setTimeLimit 24\n"},
                {"test/objects/coop.inc","Game.setTimeLimit 89\n"},
                {"test/conquest.con","rem complete\n"}
            }));
            bf::Vfs assets;assets.mount(path);
            for(unsigned rules:{2u,4u}){
                assets.levelScriptMode.gameplay=rules;
                const auto mode=bf::ConquestCatalog::loadScript(assets,"test","conquest.con");
                check(mode.settings.timeLimitSeconds==(rules==2?24u:89u));
                check(mode.settings.authoredTickets[1]==75&&mode.settings.authoredTickets[2]==95);
            }
        });
        test("Conquest run unwinds unfinished host branches at file end",[&] {
            write(scriptsFixture({
                {"bf1942/game/init.con","Game.setNumberOfTickets 1 100\nGame.setNumberOfTickets 2 100\nGame.setTicketLostPerMin 1 5\nGame.setTicketLostPerMin 2 5\n"},
                {"test/init.con","rem level init\n"},
                {"test/conquest.con","run settings v_arg1\nGame.setTimeLimit 51\n"},
                {"test/settings.con","if v_arg1 == host\nGame.setTicketLosePerDeath 3\nelse\nGame.setTicketLosePerDeath 4\n"}
            }));
            bf::Vfs assets;assets.mount(path);
            for(const bool hosting:{true,false}){
                const auto mode=bf::ConquestCatalog::loadScript(assets,"test","conquest.con",hosting);
                check(mode.settings.ticketLossPerDeath==(hosting?3u:4u));
                check(mode.settings.timeLimitSeconds==51);
            }
        });
        test("scenery geometry scale changes the selected mesh and preserves child poses",[&] {
            const auto bytes=meshWithCollision({collisionFixture()});
            write(scriptsFixture({
                {"standardmesh/fixture.sm",std::string(bytes.begin(),bytes.end())},
                {"objects/fixture/geometries.con","GeometryTemplate.create StandardMesh parentMesh\nGeometryTemplate.file fixture\nGeometryTemplate.scale 4\nGeometryTemplate.create StandardMesh childMesh\nGeometryTemplate.file fixture\n"},
                {"objects/fixture/objects.con","ObjectTemplate.create SimpleObject child\nObjectTemplate.geometry childMesh\nObjectTemplate.create Bundle parent\nObjectTemplate.geometry parentMesh\nObjectTemplate.addTemplate child\nObjectTemplate.setPosition 1/5/0\nObjectTemplate.setRotation 0/-2/0\n"},
                {"test/init.con","rem level init\n"},
                {"test/staticobjects.con","Object.create parent\nObject.geometry.scale 2/3/1\nObject.create parent\nObject.geometry.scale 1\nObject.create parent\n"}
            }));
            bf::Vfs assets;assets.mount(path);auto scene=bf::Scene::load(assets,"test");
            check(scene.objects.size()==6&&scene.instances.size()==6);
            const bf::V3 scales[]={{2,3,1},{1,1,1},{4,4,4}};
            const auto childPose=bf::placementTransform({1,5,0},{0,-2,0});
            for(size_t i=0;i<3;++i){
                check(simd_equal(scene.objects[2*i].world,matrix_identity_float4x4));
                check(simd::all(scene.instances[2*i].meshScale==scales[i]));
                check(simd_equal(scene.objects[2*i+1].world,childPose));
                check(simd_equal(scene.instances[2*i+1].matrix,childPose));
            }
        });
        test("vehicle child position and rotation use the original component extraction",[&] {
            write(scriptsFixture({
                {"objects/test/objects.con","ObjectTemplate.create Camera camera\nObjectTemplate.create Bundle holder\nObjectTemplate.addTemplate camera\nObjectTemplate.create PlayerControlObject testship\nObjectTemplate.addTemplate holder\nObjectTemplate.setPosition 0.329\nObjectTemplate.addTemplate camera\nObjectTemplate.setPosition 1/2/3\nObjectTemplate.addTemplate camera\nObjectTemplate.setPosition broken\nObjectTemplate.addTemplate camera\nObjectTemplate.setRotation 0.329\nObjectTemplate.addTemplate camera\nObjectTemplate.setRotation 180/0/180a\n"},
                {"test/conquest/objectspawntemplates.con","ObjectTemplate.create ObjectSpawner spawn\nObjectTemplate.setObjectTemplate 1 testship\n"},
                {"test/conquest/objectspawns.con","Object.create spawn\nObject.setTeam 1\n"}
            }));
            bf::Vfs assets;assets.mount(path);auto models=bf::VehicleModels::load(assets,"test");
            check(models.vehicles.size()==1&&models.vehicles.front().nodes.size()==6,"Expected the camera hierarchy and both valid rotated children");
            const auto& nodes=models.vehicles.front().nodes;
            check(nodes[1].name=="holder"&&nodes[2].name=="camera"&&nodes[2].parent==1,"Camera subtree parent changed");
            check(simd::all(nodes[1].relative.columns[3].xyz==bf::V3{.329f,.329f,.329f}),"Scalar child position changed");
            check(simd::all(nodes[2].model.columns[3].xyz==bf::V3{.329f,.329f,.329f}),"Inherited camera position changed");
            check(simd::all(nodes[3].relative.columns[3].xyz==bf::V3{1,2,3}),"Three-component child position changed");
            check(simd_equal(nodes[4].relative,bf::placementTransform(bf::V3{},bf::V3{.329f,.329f,.329f})),"Scalar child rotation did not reuse the last component");
            check(simd_equal(nodes[5].relative,bf::placementTransform(bf::V3{},bf::V3{180,0,180})),"Rotation with an authored numeric suffix changed");
            check(models.omitted.size()==1,("Expected only the malformed position diagnostic, found "+std::to_string(models.omitted.size())).c_str());
        });
        test("CON comments and quoted paths",[&] {
            auto p=bf::terrainProperties("rem comment\r\nbeginrem\nGeometryTemplate.yScale 99\nendrem\nGeometryTemplate.yScale 0.6\r\nGeometryTemplate.file \"bf1942\\levels\\Wake\\Heightmap\"\r\n");
            check(p.at("geometrytemplate.yscale")=="0.6"); check(p.at("geometrytemplate.file")=="bf1942\\levels\\Wake\\Heightmap");
        });
        test("mesh landscape preserves narrow elevated faces for both rendering and contact",[&] {
            Bytes mesh;put(mesh,0x314d4c4f);put(mesh,9);put(mesh,1);
            for(bf::V3 v:{bf::V3{0,0,0},bf::V3{10,0,0},bf::V3{0,0,10},
                          bf::V3{4,17,1},bf::V3{4.2f,17,1},bf::V3{4,17,5},
                          bf::V3{8,0,1},bf::V3{8,3,1},bf::V3{8,0,5}}){
                floatValue(mesh,v.x);floatValue(mesh,v.y);floatValue(mesh,v.z);
            }
            put(mesh,0);put(mesh,3);
            for(unsigned i=0;i<9;++i){put(mesh,i);floatValue(mesh,0);floatValue(mesh,0);put(mesh,0xffffffff);}
            auto terrain=previewTerrain();
            terrain.landscape=std::make_shared<bf::MeshLandscape>(bf::MeshLandscape::decode(mesh,16));
            check(terrain.landscape->parts.at(0).corners.size()==9);
            check(terrain.heightAt(4.05f,2)==17&&terrain.facetedCollisionSurfaceAt(4.05f,2).height==17);
            terrain.seaFloorLevel=-7;
            check(terrain.heightAt(4.3f,2)==0&&terrain.collisionNormalAt(4.3f,2).y==1);
            check(terrain.facetedCollisionSurfaceAt(4.3f,2).height==0);
            check(!terrain.landscape->at(12,12)&&terrain.heightAt(12,12)==-1);
            auto above=bf::originalPointProjectileTerrainRay(terrain,{4.05f,18,2},{0,-30,0});
            auto below=bf::originalPointProjectileTerrainRay(terrain,{4.05f,15,2},{0,-20,0});
            check(above&&above->point.y==17&&below&&below->point.y==0);
            check(!bf::originalPointProjectileTerrainRay(terrain,{4.05f,15,2},{0,4,0}));
            check(!bf::originalExplosionTerrainBlocked(terrain,{}, {4.05f,19,2},{0,-1,0}));
            check(bf::originalExplosionTerrainBlocked(terrain,{}, {4.05f,19,2},{0,-3,0}));
            // Several cells, starting outside the map. A vertical face has
            // no ground height but still intercepts shots from its front.
            auto cliff=bf::originalTerrainVectorRay(terrain,{}, {-10,1,2},{20,0,0});
            check(cliff&&cliff->point.x==8&&cliff->normal.x==-1&&cliff->normalDistance==-2);
            check(!bf::originalPointProjectileTerrainRay(terrain,{10,1,2},{-5,0,0}));
            mesh.pop_back();bool rejected=false;
            try{bf::MeshLandscape::decode(mesh,16);}catch(const std::exception&){rejected=true;}
            check(rejected);
        });
        test("finite water uses separate pools and moves only the original free vertices",[&] {
            Bytes mesh;put(mesh,0x31535746);floatValue(mesh,2);put(mesh,1);
            const std::string texture="texture/pool.dds";put(mesh,texture.size());
            mesh.insert(mesh.end(),texture.begin(),texture.end());put(mesh,6);
            for(float offset:{0.f,8.f})for(bf::V3 p:{bf::V3{0,0,0},bf::V3{4,0,0},bf::V3{0,0,4}}){
                floatValue(mesh,p.x+offset);floatValue(mesh,8+offset);floatValue(mesh,p.z);
                floatValue(mesh,0);floatValue(mesh,0);put(mesh,p.x==4?64:UINT32_MAX);put(mesh,0xffffff);
            }
            auto t=previewTerrain();t.finiteWater=bf::FiniteWaterSurface::decode(mesh,16);
            check(t.waterLevelAt(1,1)==8&&t.waterLevelAt(9,1)==16&&t.waterLevelAt(6,1)==-1);
            t.finiteWater->setWaveTime(0);
            check(t.waterLevelAt(0,0)==8&&t.waterLevelAt(1,1)==7.5f&&t.waterLevelAt(9,1)==15.5f);
            t.finiteWater->setWaveTime(128.5/36.4);
            check(t.waterLevelAt(0,0)==8&&t.waterLevelAt(1,1)==8.5f);
            check(t.finiteWater->entryFraction({1,10,1},{1,7,1})==.5f);
            check(!t.finiteWater->entryFraction({6,20,1},{6,0,1}));
        });
        test("terrain endian and vertical scale",[&] {
            write(terrainFixture());bf::Archive a(path);auto t=bf::Terrain::load(a);
            check(t.side==2 && t.worldSize==8 && t.waterLevel==1 && t.name=="Test");
            check(t.heights==std::vector<float>({0,0.5,1,1.5}));
            check(t.heightSamples==std::vector<uint16_t>({0,256,512,768})&&t.seaFloorLevel==5);
        });
        test("Two 8-bit height planes reconstruct the original samples, drawing and collision heights",[&] {
            const Bytes high{0,1,128,255},low{7,255,0,254};
            write(terrainFixture(high,"0.5",low));
            bf::Archive archive(path);auto a=bf::Terrain::load(archive);
            bf::Vfs v;v.mount(path);auto b=bf::Terrain::load(v,"Test");
            const std::vector<uint16_t> expected{7,511,32768,65534};
            check(a.heightSamples==expected&&b.heightSamples==expected&&a.heights==b.heights);
            check(a.renderHeight(-1,0)==511.f/512.f&&b.facetedCollisionSurfaceAt(4,4).height==65534.f/512.f);
        });
        test("An absent or mismatched 8-bit terrain detail contributes zero",[&] {
            const std::vector<std::optional<Bytes>> details{std::nullopt,Bytes{},Bytes{42},Bytes(8,42)};
            for(const auto& detail:details){
                write(terrainFixture({0,1,128,255},"1",detail));
                bf::Vfs v;v.mount(path);auto t=bf::Terrain::load(v,"Test");
                check(t.heightSamples==std::vector<uint16_t>({0,256,32768,65280}));
            }
        });
        test("Packed 16-bit terrain ignores an adjacent 8-bit detail file",[&] {
            write(terrainFixture({1,2,7,0,255,255,4,3},"1",Bytes(4,84)));
            bf::Vfs v;v.mount(path);bool readDetail=false;
            v.loadingRead=[&](const std::string& name,uint64_t){if(name.find("_d.raw")!=std::string::npos)readDetail=true;};
            const auto t=bf::Terrain::load(v,"Test");
            check(!readDetail&&t.heightSamples==std::vector<uint16_t>({513,7,65535,772}));
        });
        test("Terrain render closes the final cell using periodic original samples",[&] {
            write(terrainFixture());bf::Archive a(path);auto t=bf::Terrain::load(a);
            check(t.renderHeight(2,0)==t.renderHeight(0,0)&&t.renderHeight(0,2)==t.renderHeight(0,0));
            check(t.renderHeight(-1,-1)==1.5f&&t.renderHeight(3,2)==.5f);
            check(t.renderHeight(1,0)!=t.renderHeight(2,0),"Final cell was clamped away");
        });
        test("Terrain draw instances cover both sides of wrapped world boundaries",[&] {
            write(terrainFixture());bf::Archive a(path);auto t=bf::Terrain::load(a);
            auto offsets=t.renderTileOffsets(bf::V3{0,0,8},1);
            check(offsets.size()==4&&simd::all(offsets[0]==bf::V3{-8,0,0})&&simd::all(offsets[3]==bf::V3{0,0,8}));
            offsets=t.renderTileOffsets(bf::V3{-9,0,17},0);check(offsets.size()==1&&simd::all(offsets[0]==bf::V3{-16,0,16}));
        });
        test("non-square terrain rejected",[&] {
            write(terrainFixture({0,0,1,0,2,0}));bf::Archive a(path);bool failed=false;
            try {bf::Terrain::load(a);}catch(const std::exception&) {failed=true;}check(failed);
        });
        test("nonfinite terrain scale rejected",[&] {
            write(terrainFixture({0,0,0,1,0,2,0,3},"nan"));bf::Archive a(path);bool failed=false;
            try {bf::Terrain::load(a);}catch(const std::exception&) {failed=true;}check(failed);
        });
        test("negative terrain scale rejected",[&] {
            write(terrainFixture({0,0,0,1,0,2,0,3},"-1"));bf::Archive a(path);bool failed=false;
            try {bf::Terrain::load(a);}catch(const std::exception&) {failed=true;}check(failed);
        });
        test("DDS BC1 RGB565 endpoint",[&] {auto image=bf::decodeDDS(ddsFixture());check(image.width==4&&image.height==4&&image.rgba[0]==255&&image.rgba[1]==0&&image.rgba[2]==0&&image.rgba[3]==255);});
        test("DDS BC1 transparent selector",[&] {auto b=ddsFixture();b[128]=b[129]=0;b[130]=255;b[131]=255;set(b,132,0xffffffff);auto im=bf::decodeDDS(b);check(im.rgba[3]==0);});
        test("DDS BC2 explicit alpha",[&] {auto b=ddsFixture(0x33545844);b[128]=0x80;auto im=bf::decodeDDS(b);check(im.rgba[3]==0&&im.rgba[7]==136);});
        test("DDS BC3 interpolated alpha",[&] {auto b=ddsFixture(0x35545844);b[128]=255;b[129]=0;for(int i=130;i<136;++i)b[i]=0;b[130]=2;auto im=bf::decodeDDS(b);check(im.rgba[3]==218&&im.rgba[7]==255);});
        test("DDS truncated block rejected",[&] {auto b=ddsFixture();b.pop_back();bool failed=false;try{bf::decodeDDS(b);}catch(const std::exception&){failed=true;}check(failed);});
        test("DDS oversized image rejected",[&] {auto b=ddsFixture();set(b,16,0xffffffff);bool failed=false;try{bf::decodeDDS(b);}catch(const std::exception&){failed=true;}check(failed);});
        test("DDS uncompressed channel masks",[&] {auto b=ddsFixture();set(b,12,1);set(b,16,1);set(b,20,4);set(b,80,65);set(b,84,0);set(b,88,32);set(b,92,0xff0000);set(b,96,0xff00);set(b,100,0xff);set(b,104,0xff000000);b.resize(132);b[128]=3;b[129]=2;b[130]=1;b[131]=4;auto im=bf::decodeDDS(b);check(im.rgba==Bytes({1,2,3,4}));});
        test("StandardMesh triangle and UV decode",[&] {auto m=bf::decodeStandardMesh(meshFixture());check(m.parts.size()==1&&m.parts[0].vertices.size()==3&&m.parts[0].indices==std::vector<uint32_t>({0,1,2}));check(m.parts[0].vertices[1].position.x==1);});
        test("partial vehicle rendering drops invalid UV faces without changing strict decode",[&] {
            auto b=meshFixture();size_t first=b.size()-6-3*32;set(b,first+24,0x7fc00000);
            bool rejected=false;try{bf::decodeStandardMesh(b);}catch(const std::exception&){rejected=true;}check(rejected);
            auto projected=bf::decodeStandardMesh(b,true);check(projected.omittedInvalidUvTriangles==1&&projected.parts.empty());
            set(b,first+24,0);auto valid=bf::decodeStandardMesh(b,true);check(valid.omittedInvalidUvTriangles==0&&valid.parts.size()==1&&valid.parts[0].indices==std::vector<uint32_t>({0,1,2}));
            set(b,first,0x7fc00000);rejected=false;try{bf::decodeStandardMesh(b,true);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("StandardMesh bad index rejected",[&] {auto b=meshFixture();b.back()=255;bool failed=false;try{bf::decodeStandardMesh(b);}catch(const std::exception&){failed=true;}check(failed);});
        test("StandardMesh truncated vertex rejected",[&] {auto b=meshFixture();b.resize(b.size()-20);bool failed=false;try{bf::decodeStandardMesh(b);}catch(const std::exception&){failed=true;}check(failed);});
        test("VFS later mount overrides and records source",[&] {
            auto other=path;other+=".patch";write(fixture(Bytes{1},false).bytes);auto patch=fixture(Bytes{2},false);
            {std::ofstream f(other,std::ios::binary);f.write(reinterpret_cast<const char*>(patch.bytes.data()),patch.bytes.size());}
            bf::Vfs v;v.mount(path);v.mount(other);check(v.read("FOLDER/test.con")==Bytes{2});check(v.source("folder/test.con")==other.string());std::filesystem::remove(other);
        });
        test("placement rotation and scale",[&] {auto p=bf::parsePlacements("Object.create House\nObject.absolutePosition 1/2/3\nObject.rotation 90/0/0\nObject.geometry.scale 2/2/2\n");check(p.size()==1&&p[0].position.y==2&&p[0].scale.x==2);auto m=bf::transform(p[0].position,p[0].rotation,p[0].scale);auto v=m*simd::float4{1,0,0,1};check(std::abs(v.x-1)<1e-5f&&std::abs(v.z-1)<1e-5f);});
        test("terrain interpolation and bounds",[&] {write(terrainFixture());bf::Archive a(path);auto t=bf::Terrain::load(a);check(t.heightAt(2,2)==0.75f&&t.heightAt(-100,-100)==0&&t.heightAt(100,100)==1.5f);});
        test("static wall blocks movement",[&] {bf::Scene scene;bf::Collider c;c.low={0,-1,-5};c.high={0,5,5};c.triangles={{{0,-1,-5},{0,5,-5},{0,-1,5}},{{0,5,-5},{0,5,5},{0,-1,5}}};scene.colliders.push_back(c);auto p=scene.moveCapsule(bf::V3{-1,0,0},bf::V3{2,0,0});check(p.x< -0.3f);});
        test("static floor height query",[&] {bf::Scene scene;bf::Collider c;c.low={0,2,0};c.high={10,2,10};c.triangles={{{0,2,0},{10,2,0},{0,2,10}}};scene.colliders.push_back(c);check(scene.floorAt(bf::V3{2,2,2},0)==2);check(scene.floorAt(bf::V3{20,2,20},0)==0);});
        test("TreeMesh trunk decode ignores texture alpha",[&] {auto mesh=bf::decodeTreeMesh(treeFixture());check(mesh.parts.size()==1&&mesh.parts[0].vertices.size()==3&&mesh.parts[0].texture=="t.dds"&&!mesh.parts[0].alphaTest);});
        test("TreeMesh shared texture retains separate solid and foliage materials",[&] {
            auto b=treeFixture();
            // Reuse the same triangle and texture in group 0's selected sort
            // slot while retaining the existing group 1.
            Bytes group;put(group,1);put(group,0);put(group,1);put(group,1);group.push_back('t');
            b.erase(b.begin()+60,b.begin()+64);b.insert(b.begin()+60,group.begin(),group.end());
            auto mesh=bf::decodeTreeMesh(b);
            check(mesh.parts.size()==2&&mesh.parts[0].texture==mesh.parts[1].texture);
            check(mesh.parts[0].alphaTest&&!mesh.parts[1].alphaTest);
            check(mesh.parts[0].indices==mesh.parts[1].indices);
        });
        test("TreeMesh invalid index rejected",[&] {auto b=treeFixture();b.back()=255;bool failed=false;try{bf::decodeTreeMesh(b);}catch(const std::exception&){failed=true;}check(failed);});
        test("TreeMesh truncated geometry rejected",[&] {auto b=treeFixture();b.resize(b.size()-10);bool failed=false;try{bf::decodeTreeMesh(b);}catch(const std::exception&){failed=true;}check(failed);});
        test("terrain query follows triangle diagonal",[&] {bf::Terrain t;t.side=2;t.worldSize=8;t.heights={0,0,0,10};check(t.heightAt(1,3)==2.5f);});
        test("player falls and lands on terrain",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.waterLevel=0;t.heights={0,0,0,0};bf::Scene scene;bf::Player p;p.feet={2,4,2};p.grounded=false;for(int i=0;i<240;++i)p.update(t,scene,{},0,1.0f/120);check(p.grounded&&std::abs(p.feet.y)<0.001f);});
        test("player jump returns to ground",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.waterLevel=0;t.heights={0,0,0,0};bf::Scene scene;bf::Player p;p.feet={2,0,2};bf::MoveInput input;input.jump=true;p.update(t,scene,input,0,1.0f/120);check(!p.grounded&&p.feet.y>0);for(int i=0;i<240;++i)p.update(t,scene,{},0,1.0f/120);check(p.grounded&&std::abs(p.feet.y)<0.001f);});

        test("recovered input ramp takes seven updates",[&] {bf::SoldierMotion m;const int expected[]={20,40,60,80,100,120,127};for(int value:expected){m.advance(1,0);check(m.forwardState==value);}check(std::abs(m.velocity().forward-6)<1e-6f);});
        test("recovered release takes eleven updates",[&] {bf::SoldierMotion m;m.forwardState=127;for(int i=0;i<10;++i)m.advance(0,0);check(m.forwardState==7);m.advance(0,0);check(m.forwardState==0);});
        test("recovered reversal resets sign",[&] {bf::SoldierMotion m;m.forwardState=100;m.advance(-1,0);check(m.forwardState==-20);m.advance(1,0);check(m.forwardState==20);});
        test("recovered input depends on sign not magnitude",[&] {bf::SoldierMotion a,b;a.advance(0.01f,-0.2f);b.advance(1,-1);check(a.forwardState==b.forwardState&&a.strafeState==b.strafeState);});
        test("recovered squared response",[&] {bf::SoldierMotion m;m.advance(1,0);check(std::abs(m.velocity().forward-0.1488003f)<1e-6f);});
        test("recovered directional defaults and walk factor",[&] {bf::SoldierMotion m;m.forwardState=-127;check(std::abs(m.velocity().forward+4)<1e-6f);m.forwardState=127;check(std::abs(m.velocity(0,true).forward-2)<1e-6f);check(std::abs(m.velocity(1,true).forward-2)<1e-6f);check(std::abs(m.velocity(2).forward-1)<1e-6f);});
        test("recovered combined vector capped",[&] {bf::SoldierMotion m;m.forwardState=127;m.strafeState=127;auto v=m.velocity();check(std::abs(std::hypot(v.forward,v.strafe)-6)<1e-5f);check(std::abs(v.forward/v.strafe-1.5f)<1e-5f);});
        test("recovered invalid inputs rejected without mutation",[&] {bf::SoldierMotion m;bool fail=false;try{m.advance(1,NAN);}catch(const std::invalid_argument&){fail=true;}check(fail&&m.forwardState==0);fail=false;try{m.velocity(3);}catch(const std::invalid_argument&){fail=true;}check(fail);});
        test("game camera preserves left and right",[&] {auto m=bf::projectionMatrix(1)*bf::viewMatrix({0,0,0},{0,0,1});auto left=m*simd::float4{-1,0,5,1},right=m*simd::float4{1,0,5,1};check(left.w>0&&left.x/left.w<0&&right.x/right.w>0);auto n=m*simd::float4{0,0,0.05f,1},f=m*simd::float4{0,0,30000,1};check(std::abs(n.z/n.w)<1e-5&&std::abs(f.z/f.w-1)<1e-5);});
        test("north oriented map projects x right and z up",[&] {auto m=bf::projectionMatrix(1)*bf::viewMatrix({0,10,-10},{0,0,0});auto east=m*simd::float4{1,0,0,1},north=m*simd::float4{0,0,1,1};check(east.x/east.w>0&&north.y/north.w>0);});
        test("strafe follows game camera right",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.heights={0,0,0,0};t.waterLevel=0;bf::Scene scene;bf::Player p;p.feet={20,0,20};bf::MoveInput in;in.strafe=1;p.update(t,scene,in,0,0.05f);check(p.feet.x>20&&std::abs(p.feet.z-20)<1e-5);check(bf::cameraRight({0,0,1}).x>0);});
        test("integrated movement independent of render rate",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.heights={0,0,0,0};t.waterLevel=0;bf::Scene scene;bf::V3 baseline{};for(int hz:{30,60,120,144}){bf::Player p;p.feet={20,0,20};bf::MoveInput in;in.forward=1;for(int i=0;i<hz*2;++i)p.update(t,scene,in,0,1.0f/hz);if(hz==30)baseline=p.feet;else check(simd::length(p.feet-baseline)<0.001f);check(p.motion.forwardState==127);}});
        test("integrated input runs thirty samples per second",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.heights={0,0,0,0};t.waterLevel=0;bf::Scene scene;bf::Player p;p.feet={20,0,20};bf::MoveInput in;in.forward=1;for(int i=0;i<4;++i)p.update(t,scene,in,0,1.0f/120);check(p.motion.forwardState==20);p.update(t,scene,in,0,1.0f/120);check(p.motion.forwardState==40);});
        test("integrated release reaches stationary state",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.heights={0,0,0,0};t.waterLevel=0;bf::Scene scene;bf::Player p;p.feet={20,0,20};bf::MoveInput in;in.forward=1;for(int i=0;i<30;++i)p.update(t,scene,in,0,1.0f/30);for(int i=0;i<11;++i)p.update(t,scene,{},0,1.0f/30);check(p.motion.forwardState==0);auto stop=p.feet;p.update(t,scene,{},0,0.1f);check(simd::length(p.feet-stop)<1e-6f);});
        test("integrated walk is one third forward speed",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.heights={0,0,0,0};t.waterLevel=0;bf::Scene scene;bf::Player run,walk;run.feet=walk.feet={20,0,20};bf::MoveInput a,b;a.forward=b.forward=1;b.walk=true;for(int i=0;i<60;++i){run.update(t,scene,a,0,1.0f/60);walk.update(t,scene,b,0,1.0f/60);}check(std::abs((run.feet.z-20)-3*(walk.feet.z-20))<0.001f);});
        test("jump edge survives frame shorter than substep",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.heights={0,0,0,0};t.waterLevel=0;bf::Scene scene;bf::Player p;p.feet={20,0,20};bf::MoveInput in;in.jump=true;p.update(t,scene,in,0,0.001f);p.update(t,scene,{},0,0.01f);check(!p.grounded&&p.feet.y>0);});
        test("reset clears recovered movement and jump",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.heights={0,0,0,0};t.waterLevel=0;bf::Scene scene;bf::Player p;p.feet={20,0,20};p.motion.forwardState=127;bf::MoveInput in;in.jump=true;p.update(t,scene,in,0,0.001f);p.resetMotion();p.update(t,scene,{},0,0.02f);check(p.motion.forwardState==0&&p.grounded&&p.feet.z==20);});
        test("recovered controller cannot walk through wall",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.heights={0,0,0,0};t.waterLevel=0;bf::Scene scene;bf::Collider c;c.low={10,-1,22};c.high={30,5,22};c.triangles={{{10,-1,22},{30,-1,22},{30,5,22}},{{10,-1,22},{30,5,22},{10,5,22}}};scene.colliders.push_back(c);bf::Player p;p.feet={20,0,20};bf::MoveInput in;in.forward=1;for(int i=0;i<120;++i)p.update(t,scene,in,0,1.0f/60);check(p.feet.z<21.7f&&p.feet.z>20);});
        test("integrated gravity uses recovered default",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.heights={0,0,0,0};t.waterLevel=0;bf::Scene scene;bf::Player p;p.feet={20,30,20};p.grounded=false;for(int i=0;i<60;++i)p.update(t,scene,{},0,1.0f/120);check(std::abs(p.verticalSpeed+7.365f)<0.0001f);check(p.feet.y<29&&p.feet.y>27);});
        test("pose cameras load original-style declarations",[&] {bf::Player p;p.loadPoseCameras("rem ignored\nObjectTemplate.setCharacterHeight -1\nObjectTemplate.setPoseCameraPos c_BfSoldierStanding 0/0.65/0\nObjectTemplate.setPoseCameraPos c_BfSoldierCrouching 0/0.12/0\nObjectTemplate.setPoseCameraPos c_BfSoldierLying 0/-0.7/0\n");bf::Scene scene;check(std::abs(p.eyeHeight()-1.65f)<1e-6f);check(p.setPose(bf::SoldierPose::Crouching,scene));check(std::abs(p.eyeHeight()-1.12f)<1e-6f);check(p.setPose(bf::SoldierPose::Prone,scene));check(std::abs(p.eyeHeight()-0.3f)<1e-6f);});
        test("incomplete camera settings rejected atomically",[&] {bf::Player p;bool failed=false;try{p.loadPoseCameras("ObjectTemplate.setCharacterHeight -1\n");}catch(const std::exception&){failed=true;}check(failed&&std::abs(p.eyeHeight()-1.65f)<1e-6f);});
        test("low ceiling blocks standing but allows crouching",[&] {bf::Scene scene;bf::Player p;p.feet={2,0,2};check(p.setPose(bf::SoldierPose::Crouching,scene));bf::Collider c;c.low={0,1.3f,0};c.high={10,1.3f,10};c.triangles={{{0,1.3f,0},{10,1.3f,0},{0,1.3f,10}},{{10,1.3f,0},{10,1.3f,10},{0,1.3f,10}}};scene.colliders.push_back(c);check(!p.setPose(bf::SoldierPose::Standing,scene));check(p.pose()==bf::SoldierPose::Crouching);check(p.setPose(bf::SoldierPose::Prone,scene));check(p.setPose(bf::SoldierPose::Crouching,scene));scene.colliders.clear();check(p.setPose(bf::SoldierPose::Standing,scene));});
        test("airborne pose change rejected",[&] {bf::Player p;bf::Scene scene;p.grounded=false;check(!p.setPose(bf::SoldierPose::Prone,scene));check(p.pose()==bf::SoldierPose::Standing);});
        test("stance speed tables drive actual player",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.heights={0,0,0,0};t.waterLevel=0;bf::Scene scene;float distance[3];for(unsigned i=0;i<3;++i){bf::Player p;p.feet={20,0,20};check(p.setPose(bf::SoldierPose(i),scene));bf::MoveInput in;in.forward=1;for(int j=0;j<120;++j)p.update(t,scene,in,0,1.0f/60);distance[i]=p.feet.z-20;}check(std::abs(distance[0]-3*distance[1])<0.002f);check(std::abs(distance[1]-2*distance[2])<0.002f);});
        test("crouching and prone cannot use standing jump",[&] {bf::Terrain t;t.side=2;t.worldSize=100;t.heights={0,0,0,0};t.waterLevel=0;bf::Scene scene;for(auto pose:{bf::SoldierPose::Crouching,bf::SoldierPose::Prone}){bf::Player p;p.feet={20,0,20};check(p.setPose(pose,scene));bf::MoveInput in;in.jump=true;p.update(t,scene,in,0,1.0f/30);check(p.grounded&&p.verticalSpeed==0);}});
        test("original contact limits use distinct friction constant",[&] {auto a=bf::soldierContactLimits(1,1,30);check(std::abs(a.sticking-2.3568f)<1e-6f&&std::abs(a.sliding-1.5712f)<1e-6f);});
        test("original soldier traction falls with fifth power",[&] {auto a=bf::soldierContactLimits(0.5f,1,30);check(std::abs(a.sticking-0.07365f)<1e-7f&&std::abs(a.sliding-0.0491f)<1e-7f);auto wall=bf::soldierContactLimits(0,1,30);check(wall.sticking==0&&wall.sliding==0);});
        test("contact limits honor material pair and simulation rate",[&] {check(bf::contactMaterialAverage(0.25f,0.75f)==0.5f);auto a=bf::soldierContactLimits(1,0.5f,60);check(std::abs(a.sticking-0.5892f)<1e-6f&&std::abs(a.sliding-0.3928f)<1e-6f);});
        test("contact slip removes normal motion and includes gravity",[&] {auto a=bf::soldierContactSlip({2,3,4},{1,0,1},{0,2,0},-14.73f,30);check(simd::length(a-bf::V3{1,0,3})<1e-6f);auto b=bf::soldierContactSlip({0,0,0},{0,0,0},{0,1,-1},-14.73f,30);check(simd::length(b-bf::V3{0,-0.2455f,-0.2455f})<1e-6f);});
        test("zero normal follows original projection guard",[&] {auto a=bf::soldierContactSlip({1,2,3},{0,0,0},{0,0,0},-15,30);check(simd::length(a-bf::V3{1,1.5f,3})<1e-6f);});
        test("sticking contact retains full correction below static limit",[&] {auto a=bf::limitSoldierContact({1.8f,0,0},{2,1},true);check(a.sticking&&a.deltaVelocity.x==1.8f);});
        test("static breakaway uses sliding limit",[&] {auto a=bf::limitSoldierContact({3,0,4},{2,1},true);check(!a.sticking&&simd::length(a.deltaVelocity-bf::V3{0.6f,0,0.8f})<1e-6f);});
        test("sliding contact regains grip only below sliding limit",[&] {auto a=bf::limitSoldierContact({1.8f,0,0},{2,1},false);check(!a.sticking&&a.deltaVelocity.x==1);auto b=bf::limitSoldierContact({1,0,0},{2,1},false);check(b.sticking&&b.deltaVelocity.x==1);});
        test("original tiny correction guard is preserved",[&] {auto a=bf::limitSoldierContact({0.0005f,0,0},{0,0},true);check(a.sticking&&a.deltaVelocity.x==0.0005f);auto b=bf::limitSoldierContact({0.002f,0,0},{0,0},true);check(!b.sticking&&simd::length(b.deltaVelocity)==0);});
        test("contact input rejects invalid sampling rate",[&] {bool rejected=false;try{bf::soldierContactLimits(1,1,0);}catch(const std::invalid_argument&){rejected=true;}check(rejected);});
        test("original friction contacts are averaged not added",[&] {bf::PositionalPhysics p;p.addFriction({0,0,0},{6,0,0});p.addFriction({0,0,0},{0,0,0});p.addFriction({0,0,0},{0,0,0});check(p.friction.x==2&&p.frictionCount==3);});
        test("original friction moment uses absolute lever arm",[&] {bf::PositionalPhysics p;p.position={10,20,30};p.addFriction({11,20,30},{0,2,0});check(simd::length(p.rotationalFriction-bf::V3{0,0,2})==0);});
        test("original positional update uses new velocity",[&] {bf::PositionalPhysics p;p.velocity={2,0,0};p.acceleration={4,0,0};p.friction={-1,0,0};p.updatePosition(0.5f);check(p.velocity.x==3.5f&&p.position.x==1.75f&&simd::length(p.acceleration)==0&&simd::length(p.friction)==0);});
        test("original acceleration is capped but excessive friction discarded",[&] {bf::PositionalPhysics p;p.acceleration={0,1200,1600};p.friction={251,0,0};p.updatePosition(1);check(simd::length(p.velocity-bf::V3{0,600,800})<1e-4f);});
        test("original friction cutoff is strict",[&] {bf::PositionalPhysics p;p.friction={250,0,0};p.updatePosition(1);check(p.velocity.x==250);});
        test("original nonfinite acceleration clears whole vector",[&] {bf::PositionalPhysics p;p.acceleration={1,std::numeric_limits<float>::quiet_NaN(),3};p.friction={0,0,2};p.updatePosition(1);check(simd::length(p.velocity-bf::V3{0,0,2})==0);});
        test("original nonfinite friction clears whole vector",[&] {bf::PositionalPhysics p;p.friction={1,2,std::numeric_limits<float>::infinity()};p.acceleration={0,1,0};p.updatePosition(1);check(simd::length(p.velocity-bf::V3{0,1,0})==0);});
        test("contact count resets after rotational phase not positional",[&] {bf::PositionalPhysics p;p.addFriction({1,0,0},{0,2,0});p.updatePosition(0.1f);check(p.frictionCount==1&&p.rotationalFriction.z==2);p.finishRotationalFriction();check(p.frictionCount==0&&simd::length(p.rotationalFriction)==0);p.addFriction(p.position,{3,0,0});check(p.friction.x==3);});
        test("force accumulators do not persist into next positional update",[&] {bf::PositionalPhysics p;p.acceleration={6,0,0};p.updatePosition(0.5f);p.updatePosition(0.5f);check(p.velocity.x==3&&p.position.x==3);});
        test("gravity is queued for the following original update",[&] {bf::PositionalPhysics p;p.updatePosition(0.5f);p.finishRotationalFriction();p.queueGravity(-10,0.5f);check(p.velocity.y==0&&p.acceleration.y==-5);p.updatePosition(0.5f);check(p.velocity.y==-2.5f&&p.position.y==-1.25f);});
        test("material packing follows original nibble ordering",[&] {bf::Terrain t;t.worldSize=8;t.loadMaterialMap({0x21,0x32,3,4,5,6,7,8,9,10,11,12,13,14,15,0},4);check(t.packedMaterials[0]==0x12&&t.materialAt(0,0)==1&&t.materialAt(2,0)==2&&t.materialAt(0,2)==5);});
        test("material coordinate boundaries match combined clamp",[&] {bf::Terrain t;t.worldSize=8;t.loadMaterialMap({1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,0},4);check(t.materialAt(-1,0)==0&&t.materialAt(9,0)==0&&t.materialAt(8,0)==5&&t.materialAt(8,8)==15);});
        test("material sampling preserves integer cell size",[&] {bf::Terrain t;t.worldSize=10;t.loadMaterialMap({1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,0},4);check(t.materialAt(2.1f,0)==2);});
        test("invalid material replacement preserves existing map",[&] {bf::Terrain t;t.worldSize=8;t.loadMaterialMap({1,2,3,4},2);bool rejected=false;try{t.loadMaterialMap({1,2},2);}catch(const std::runtime_error&){rejected=true;}check(rejected&&t.materialAt(0,0)==1);});
        test("contact means and soldier support normal remain distinct",[&] {bf::SoldierResponse r(1);r.considerSupport({0,0.6f,-0.8f});r.accumulate({0,0,0},{2,0,0},{0,0.6f,-0.8f},{},{});r.considerSupport({0,1,0});r.accumulate({2,0,0},{4,0,0},{0,1,0},{},{});check(r.count==2&&r.meanPoint.x==1&&r.meanVelocity.x==3&&std::abs(r.meanNormal.y-0.8f)<1e-6f&&r.supportNormal.y==1);});
        test("equal-height contact normal preserves first selection",[&] {bf::SoldierResponse r(1);r.considerSupport({0.8f,0.6f,0});r.accumulate({0,0,0},{0,0,0},{0.8f,0.6f,0},{},{});r.considerSupport({-0.8f,0.6f,0});check(r.supportNormal.x==0.8f);});
        test("last contact material pair wins rather than contact average",[&] {bf::SoldierResponse r(1);r.accumulate({0,0,0},{0,0,0},{0,1,0},{0.2f,0,0},{0.4f,0,0});r.accumulate({0,0,0},{0,0,0},{0,1,0},{0.8f,0.2f,0.1f},{1,0.4f,0.3f});check(std::abs(r.material.friction-0.9f)<1e-6f&&std::abs(r.material.resistance-0.2f)<1e-6f);});
        test("friction lifecycle preserves grip and clears contact inputs",[&] {bf::SoldierResponse r(1);r.surfaceSpeed={0.5f,0,0};r.considerSupport({0,1,0});r.accumulate({0,0,0},{0,0,0},{0,1,0},{},{});auto out=r.frictionResponse(-14.73f,30,0);check(out.applied&&std::abs(out.frictionAcceleration.x-15)<1e-5f&&r.flags==0x81&&r.count==0&&simd::length(r.surfaceSpeed)==0&&simd::length(r.supportNormal)==0);r.considerSupport({0,1,0});r.accumulate({0,0,0},{2,0,0},{0,1,0},{},{});out=r.frictionResponse(-14.73f,30,0);check(std::abs(out.frictionAcceleration.x+60)<1e-5f&&r.flags==0x81);});
        test("contact loss clears remembered grip",[&] {bf::SoldierResponse r(1);r.flags=0x81;r.surfaceSpeed={1,0,0};auto out=r.frictionResponse(-14.73f,30,0);check(!out.applied&&r.flags==0&&r.surfaceSpeed.x==1);});
        test("disabled grip retains pending contacts like original early return",[&] {bf::SoldierResponse r(0);r.accumulate({0,0,0},{2,0,0},{0,1,0},{},{});auto out=r.frictionResponse(-14.73f,30,0);check(!out.applied&&r.flags==0&&r.count==1&&r.meanVelocity.x==2);});
        test("resistance and wake requests remain separate from friction",[&] {bf::SoldierResponse r(1);r.considerSupport({0,1,0});r.accumulate({0,0,0},{3,0,0},{0,1,0},{1,0,0.2f},{1,0,0.2f});auto out=r.frictionResponse(-14.73f,30,0);check(out.requestWake&&std::abs(out.resistanceAcceleration.x+0.6f)<1e-6f&&std::abs(out.frictionAcceleration.x+47.136f)<1e-4f);});
        test("unsupported grip flags fail explicitly",[&] {bool rejected=false;try{bf::SoldierResponse r(3);}catch(const std::invalid_argument&){rejected=true;}check(rejected);});
        test("recovered response supplies the original positional accumulator",[&] {bf::SoldierResponse r(1);bf::PositionalPhysics p;r.surfaceSpeed={0.5f,0,0};r.considerSupport({0,1,0});r.accumulate(p.position,p.velocity,{0,1,0},{1,0,0},{1,0,0});auto out=r.frictionResponse(-14.73f,30,0);p.addFriction(p.position,out.frictionAcceleration);p.updatePosition(1.0f/30);check(std::abs(p.velocity.x-0.5f)<1e-6f&&std::abs(p.position.x-1.0f/60)<1e-6f);});
        test("steep contact has insufficient grip to cancel downhill slip",[&] {bf::SoldierResponse r(1);bf::V3 normal={0,0.5f,-std::sqrt(0.75f)};r.considerSupport(normal);r.accumulate({0,0,0},{0,0,0},normal,{1,0,0},{1,0,0});auto out=r.frictionResponse(-14.73f,30,0);bf::V3 projectedGravity={0,-11.0475f,-6.3782775f};auto remaining=projectedGravity+out.frictionAcceleration;check(remaining.y<0&&remaining.z<0&&r.flags==1);});
        test("recovered terrain plane height and normal across both cell parities",[&] {
            bf::Terrain t;t.side=4;t.worldSize=8;t.yScale=256;
            for(unsigned z=0;z<4;++z)for(unsigned x=0;x<4;++x)t.heightSamples.push_back(uint16_t(100+3*x+5*z));
            auto normal=simd::normalize(bf::V3{-1.5f,1,-2.5f});
            for(float z:{0.2f,1.5f,2.2f,3.5f})for(float x:{0.2f,1.5f,2.2f,3.5f}) {
                auto sample=t.facetedCollisionSurfaceAt(x,z);
                check(std::abs(sample.height-(100+1.5f*x+2.5f*z))<3e-5f&&simd::length(sample.normal-normal)<1e-6f);
            }
        });
        test("even terrain diagonal preserves original normal tie branch",[&] {
            bf::Terrain t;t.side=2;t.worldSize=2;t.yScale=256;t.heightSamples={10,10,10,20};
            auto tie=t.facetedCollisionSurfaceAt(0.5f,0.5f),other=t.facetedCollisionSurfaceAt(0.75f,0.25f);
            check(tie.height==15&&simd::length(tie.normal-simd::normalize(bf::V3{-10,1,0}))<1e-6f);
            check(other.height==12.5f&&simd::length(other.normal-simd::normalize(bf::V3{0,1,-10}))<1e-6f);
        });
        test("odd terrain diagonal equality selects upper triangle",[&] {
            bf::Terrain t;t.side=4;t.worldSize=4;t.yScale=256;t.heightSamples.assign(16,10);t.heightSamples[6]=20;
            auto lower=t.facetedCollisionSurfaceAt(1.25f,0.25f),tie=t.facetedCollisionSurfaceAt(1.5f,0.5f);
            check(lower.height==10&&lower.normal.y==1&&tie.height==10);
            check(simd::length(tie.normal-simd::normalize(bf::V3{-10,1,-10}))<1e-6f);
        });
        test("collision height samples wrap and negative coordinates truncate",[&] {
            bf::Terrain t;t.side=2;t.worldSize=2;t.yScale=256;t.heightSamples={10,30,50,70};
            check(t.facetedCollisionSurfaceAt(1.5f,0).height==20&&t.facetedCollisionSurfaceAt(2,0).height==10);
            check(t.facetedCollisionSurfaceAt(-0.25f,0).height==5);
        });
        test("zero terrain height substitutes sea floor but preserves slope normal",[&] {
            bf::Terrain t;t.side=2;t.worldSize=2;t.yScale=256;t.seaFloorLevel=7;t.heightSamples={0,10,10,20};
            auto a=t.facetedCollisionSurfaceAt(0,0),b=t.facetedCollisionSurfaceAt(0.1f,0);
            check(a.height==7&&std::abs(b.height-1)<1e-6f);
            check(simd::length(a.normal-simd::normalize(bf::V3{-10,1,-10}))<1e-6f);
        });
        test("collision height query uses original integer cell spacing",[&] {
            bf::Terrain t;t.side=4;t.worldSize=10;t.yScale=256;
            for(int i=0;i<16;++i)t.heightSamples.push_back(uint16_t(10+10*(i%4)));
            check(std::abs(t.facetedCollisionSurfaceAt(2.1f,0).height-20.5f)<1e-5f);
        });
        test("extended local height grids leave original network dimensions unchanged",[&] {
            const auto standard=bf::originalHeightmapFormat(2048ull*2048*2);
            check(standard&&standard->side==2048&&standard->bits==16);
            check(!bf::originalHeightmapFormat(4096ull*4096*2));
            check(!bf::originalHeightmapFormat(8192ull*8192*2));
        });
        test("local range visits, name priority, numeric lookup and section wrap",[&] {
            bf::Terrain t{};t.worldSize=8192;
            auto guide=bf::ProvingGround::read("Aircraft Scout_2 30 10 40\nKit Scout 2 10 4\nKit Pilot 2 10 7\nShips Ferry 0 1 99\n",t);
            guide.query="sCoUt";check(guide.match()==1);
            guide.query="3";check(guide.match()==2);
            guide.query="Ferr";check(guide.match()==3);
            guide.query.assign(22, '9');check(!guide.match());
            check(guide.nearest({2,10,4})==1);
            check(guide.step(false,true).name=="Ferry");
            check(guide.step(false,true).name=="Scout");
            check(guide.step(true,true).name=="Ferry");
            check(guide.step(true,false).name=="Scout_2");
        });
        test("range rejects empty and off-map directories before enabling travel",[&] {
            bf::Terrain t{};t.worldSize=8192;
            for(const char* text:{"","Kit X nan 1 2","Ships X 1 2 8192","Kit X -1 3 4","Kit X 1 2 3 extra"}){
                bool bad=false;
                try{(void)bf::ProvingGround::read(text,t);}catch(const std::runtime_error&){bad=true;}
                check(bad);
            }
        });
        test("unsupported collision heightmap and nonfinite position reject",[&] {
            bf::Terrain t;t.side=3;t.worldSize=3;t.yScale=1;t.heightSamples.assign(9,1);bool bad=false;
            try{t.facetedCollisionSurfaceAt(0,0);}catch(const std::invalid_argument&){bad=true;}check(bad);
            t.side=2;t.heightSamples.resize(4);bad=false;try{t.facetedCollisionSurfaceAt(NAN,0);}catch(const std::invalid_argument&){bad=true;}check(bad);
        });
        test("root soldier impulse projects velocity and leaves tangential motion",[&] {
            bf::SoldierResponse r(1);r.accumulate({1,2,3},{3,-4,5},{0,2,0},{1,0.2f,0},{1,0.6f,0},-0.25f);
            auto out=r.solveRootSoldierImpulse(30);
            check(out.applied&&out.positionDelta.y==0.5f&&std::abs(out.accelerationAtBodyOrigin.y-84)<1e-5f);
            check(out.accelerationAtBodyOrigin.x==0&&out.accelerationAtBodyOrigin.z==0&&simd::length(r.meanPoint)==0&&r.count==1);
        });
        test("five contacts do not multiply penetration or normal correction",[&] {
            bf::SoldierResponse r(1);for(int i=0;i<5;++i)r.accumulate({float(i),0,0},{0,-6,0},{0,1,0},{1,0,0},{1,0,0},-0.1f);
            auto out=r.solveRootSoldierImpulse(30);check(out.positionDelta.y==0.1f&&out.accelerationAtBodyOrigin.y==90&&r.count==5);
        });
        test("opposing contact corrections cancel per component in contact order",[&] {
            bf::SoldierResponse r(1);for(float depth:{5.0f,3.0f})r.accumulate({0,0,0},{0,0,0},{1,0,0},{},{},-depth);
            r.accumulate({0,0,0},{0,0,0},{-1,0,0},{},{},-4);check(r.penetrationCorrection.x==1);
            r.accumulate({0,0,0},{0,0,0},{1,0,0},{},{},-3);check(r.solveRootSoldierImpulse(30).positionDelta.x==3);
        });
        test("zero separation suppresses impulse without clearing friction contacts",[&] {
            bf::SoldierResponse r(1);r.considerSupport({0,1,0});r.accumulate({1,0,0},{0,-6,0},{0,1,0},{},{},0);
            auto out=r.solveRootSoldierImpulse(30);check(!out.applied&&r.count==1&&r.meanPoint.x==1&&r.supportNormal.y==1&&simd::length(r.normalVelocityCorrection)==0);
        });
        test("original impulse does not discard separating velocity",[&] {
            bf::SoldierResponse r(1);r.accumulate({0,0,0},{0,2,0},{0,1,0},{1,0,0},{1,0,0},-0.1f);
            auto out=r.solveRootSoldierImpulse(30);check(out.accelerationAtBodyOrigin.y==-30);
        });
        test("root impulse correction integrates once and clears its own state",[&] {
            bf::SoldierResponse r(1);bf::PositionalPhysics p;p.position={0,0.9f,0};p.velocity={0,-6,0};
            r.accumulate({0,-1,0},p.velocity,{0,1,0},{1,0,0},{1,0,0},-0.1f);auto out=r.solveRootSoldierImpulse(30);
            p.position+=out.positionDelta;p.acceleration+=out.accelerationAtBodyOrigin;p.updatePosition(1.0f/30);
            check(std::abs(p.position.y-0.9f)<1e-6f&&std::abs(p.velocity.y+3)<1e-6f&&!r.solveRootSoldierImpulse(30).applied);
        });
        test("invalid impulse timestep preserves pending correction",[&] {
            bf::SoldierResponse r(1);r.accumulate({0,0,0},{0,-1,0},{0,1,0},{},{},-0.2f);bool bad=false;
            try{r.solveRootSoldierImpulse(0);}catch(const std::invalid_argument&){bad=true;}check(bad&&r.penetrationCorrection.y==0.2f);
        });
        test("soldier terrain loop emits original point and material pair",[&] {
            bf::Terrain t;t.side=4;t.worldSize=4;t.yScale=256;t.heightSamples.assign(16,10);t.loadMaterialMap(bf::Bytes(16,3),4);
            bf::SoldierCollisionPoints body;unsigned queried=0,accepted=0;
            auto count=bf::visitSoldierTerrainContacts(t,body,matrix_identity_float3x3,{1.5f,10.9f,1.5f},
                [&](bf::V3 p){++queried;check(p.y==10);return bf::V3{0,-1,0};},
                [&](const bf::SoldierTerrainContact& c){++accepted;check(c.vertex==0&&c.bodyMaterial==41&&c.terrainMaterial==3&&c.invokesCollisionCallback);check(std::abs(c.penetration+0.1f)<1e-5f&&std::abs(c.relativePoint.y+0.9f)<1e-5f);});
            check(count==1&&queried==1&&accepted==1);
        });
        test("stationary terrain contact survives collision callback gate",[&] {
            bf::Terrain t;t.side=4;t.worldSize=4;t.yScale=256;t.heightSamples.assign(16,10);bf::SoldierCollisionPoints body;
            for(float speed:{0.0f,0.3f,0.4f}) {
                unsigned count=bf::visitSoldierTerrainContacts(t,body,matrix_identity_float3x3,{1.5f,11,1.5f},
                    [&](bf::V3){return bf::V3{0,-speed,0};},[&](const bf::SoldierTerrainContact& c){check(c.penetration==0&&c.invokesCollisionCallback==(speed==0.4f));});
                check(count==1);
            }
        });
        test("terrain contact transform applies rotation before translation",[&] {
            bf::Terrain t;t.side=4;t.worldSize=4;t.yScale=256;t.heightSamples.assign(16,10);bf::SoldierCollisionPoints body;
            simd::float3x3 rotation;rotation.columns[0]={0,1,0};rotation.columns[1]={-1,0,0};rotation.columns[2]={0,0,1};
            unsigned count=bf::visitSoldierTerrainContacts(t,body,rotation,{1.5f,10,1.5f},[](bf::V3){return bf::V3{0,0,0};},
                [&](const bf::SoldierTerrainContact& c){check(c.vertex<5);if(c.vertex==0)check(c.worldPoint.x==2.5f&&c.worldPoint.y==10&&c.relativePoint.x==1);});
            check(count==3);
        });
        test("airborne body does not query tangent speed or emit contacts",[&] {
            bf::Terrain t;t.side=4;t.worldSize=4;t.yScale=256;t.heightSamples.assign(16,10);bf::SoldierCollisionPoints body;
            auto count=bf::visitSoldierTerrainContacts(t,body,matrix_identity_float3x3,{1.5f,12,1.5f},
                [](bf::V3){check(false);return bf::V3{0,0,0};},[](const bf::SoldierTerrainContact&){check(false);});check(count==0);
        });
        test("recovered contact forces integrate on the following positional update",[&] {
            bf::Terrain t;t.side=4;t.worldSize=4;t.yScale=256;t.heightSamples.assign(16,10);bf::SoldierCollisionPoints body;
            bf::PositionalPhysics p;p.position={1.5f,10.9f,1.5f};p.velocity={0,-1,0};bf::SoldierResponse r(1);r.surfaceSpeed={0.5f,0,0};
            auto count=bf::visitSoldierTerrainContacts(t,body,matrix_identity_float3x3,p.position,[&](bf::V3){return p.velocity;},
                [&](const bf::SoldierTerrainContact& c){if(c.invokesCollisionCallback)r.considerSupport(c.normal);r.accumulate(c.relativePoint,c.velocity,c.normal,{1,0,0},{1,0,0},c.penetration);});
            auto impact=r.solveRootSoldierImpulse(30);p.position+=impact.positionDelta;p.acceleration+=impact.accelerationAtBodyOrigin;
            auto grip=r.frictionResponse(-14.73f,30,0);p.addFriction(p.position,grip.frictionAcceleration);p.acceleration+=grip.resistanceAcceleration;p.updatePosition(1.0f/30);
            check(count==1&&impact.applied&&grip.applied&&std::abs(p.velocity.x-0.5f)<1e-6f&&std::abs(p.velocity.y+0.5f)<1e-6f);
            check(r.count==0&&r.flags==0x81&&std::abs(p.position.y-(11-1.0f/60))<1e-5f);
        });
        test("material creation differs from missing-ID manager fallback",[&] {
            bf::ContactMaterials m;auto missing=m.lookup(41);check(!missing.resolvedId&&missing.values.friction==1&&missing.values.elasticity==1&&missing.values.resistance==1);
            m.select(41,"create");auto body=m.lookup(41);check(body.resolvedId==41&&body.values.elasticity==0&&body.values.resistance==0.01f);
            m.select(0,"default");m.assign(bf::ContactMaterials::Property::Resistance,0.02f,"write");
            check(m.lookup(999).resolvedId==0&&m.lookup(999).values.resistance==0.02f&&m.lookup(41).values.resistance==0.01f);
        });
        test("material reselection retains coefficients and original creation provenance",[&] {
            bf::ContactMaterials m;m.select(3,"first");m.assign(bf::ContactMaterials::Property::Friction,-0.5f,"override");
            m.select(41,"body");m.select(3,"again");check(m.lookup(3).values.friction==-0.5f);
            check(m.definitions().at(3).createdAt=="first"&&m.definitions().at(3).writtenAt[0]=="override");
        });
        test("SSC ignores unknown commands before a patch or recording and preserves the next authored recording",[&]{
            write(scriptsFixture({{"s/mix.ssc","rem newPatch\nnewPatch\n#include empty.ssc\nnewPatch\nload sound/silence.wav\nrem load missing.wav\nvolume .25\n"},
                {"s/empty.ssc","rem load disabled.wav\nunusedModCommand 7\n"}}));
            bf::Vfs v;v.mount(path);bf::GameplaySoundBank bank;bf::GameplaySoundPerformance definition;
            check(bank.parseObjectTemplate(v,"s/mix.ssc",definition));
            check(definition.patches.size()==2&&definition.patches.front().layers.empty());
            const auto& layers=definition.patches.back().layers;
            check(layers.size()==1&&layers[0].sound.path=="sound/silence.wav"&&layers[0].sound.volume==.25f);
            check(bank.issues.size()==4&&std::all_of(bank.issues.begin(),bank.issues.end(),bf::originalSoundCommandDiagnostic));
            const auto object=bank.instantiate(v,definition);
            bank.load(v,"s/mix.ssc","");
            const auto& direct=bank.performances.at("s/mix.ssc");
            check(object.patches.size()==1&&direct.patches.size()==1);
            check(direct.patches[0].layers[0].sound.volume==object.patches[0].layers[0].sound.volume);
            bf::VehicleSoundScene engine(bf::VehicleSoundScript::fromPerformance(direct),1);
            bf::EngineSoundInput input;input.running=true;
            engine.update(1.f/30,{input},matrix_identity_float4x4);
            check(engine.activeVoices()==0);
        });
        test("SSC load preserves fixed-rate recordings and expands only authored runtime directories",[&]{
            write(scriptsFixture({{"s/mix.ssc","newPatch\nload @ROOT/Sound/11khz/mod/birds.wav\nload @ROOT/Sound/@RTD/base.wav\nload Sound/custom/third.wav\n"}}));
            bf::Vfs v;v.mount(path);bf::GameplaySoundBank bank;bf::GameplaySoundPerformance definition;
            check(bank.parseObjectTemplate(v,"s/mix.ssc",definition));
            const auto& layers=definition.patches.at(0).layers;
            check(layers.size()==3&&layers[0].sound.path=="sound/11khz/mod/birds.wav"&&
                layers[1].sound.path=="sound/44khz/base.wav"&&layers[2].sound.path=="sound/custom/third.wav");
            check(bank.instantiate(v,definition).patches.empty());
        });
        test("material runs preserve selection, override order, comments and repeated execution",[&] {
            write(scriptsFixture({{"m/root.con","MaterialManager.material 3\nRUN \"sub\\child\"\nMaterialManager.materialFriction .8\nrun sub/child\nMaterialManager.materialResistance .08\n"},
                {"m/sub/child.con","beginrem *\nMaterialManager.material 99\nendrem *\nMaterialManager.material 41\nMaterialManager.materialFriction .7\nrem MaterialManager.materialResistance 99\n"}}));
            bf::Vfs v;v.mount(path);auto m=bf::loadContactMaterials(v,"M/ROOT");
            check(m.complete()&&m.scripts.size()==3&&m.propertyWrites==4&&m.materials.definitions().size()==2);
            auto value=m.materials.lookup(41).values;check(value.friction==0.7f&&value.resistance==0.08f&&m.materials.lookup(3).values.friction==1);
            check(m.materials.definitions().at(41).writtenAt[2].find("m/root.con:5")!=std::string::npos);
        });
        test("material loader reports missing dependencies and unknown commands",[&] {
            write(scriptsFixture({{"m/root.con","MaterialManager.material 3\nrun absent\nif v_test\nMaterialManager.materialFriction .8\n"}}));
            bf::Vfs v;v.mount(path);auto m=bf::loadContactMaterials(v,"m/root.con");check(!m.complete()&&m.issues.size()==2);
        });
        test("material loader rejects cycles, traversal and unsupported numeric syntax",[&] {
            for(auto script:{"run root","run ../escape","MaterialManager.material 3\nMaterialManager.materialFriction 0.8junk",
                "MaterialManager.materialResistance .1","MaterialManager.material 4294967296"}) {
                write(scriptsFixture({{"m/root.con",script}}));bf::Vfs v;v.mount(path);bool bad=false;
                try{bf::loadContactMaterials(v,"m/root.con");}catch(const std::exception&){bad=true;}check(bad);
            }
        });
        test("terrain prelude gates avoid unnecessary height queries",[&] {
            using G=bf::TerrainPointGate;auto fail=[](float,float)->float{throw std::runtime_error("Unexpected query");};
            check(bf::soldierTerrainPointGate(1,true,17,{0,0,0},std::nullopt,fail)==G::DisabledCollisionGroup);
            check(bf::soldierTerrainPointGate(0,false,17,{0,0,0},std::nullopt,fail)==G::NoVertices);
            check(bf::soldierTerrainPointGate(0,true,0,{0,0,0},std::nullopt,fail)==G::NoVertices);
            check(bf::soldierTerrainPointGate(0,true,17,{0,0,0},std::nullopt,fail)==G::CheckVertices);
        });
        test("terrain broad-phase preserves max-Z first and short-circuits at equality",[&] {
            bf::TerrainBroadPhaseGeometry g={{-1,-2,-3},{1,2,4},{1,0,0}};unsigned calls=0;
            auto result=bf::soldierTerrainPointGate(0,true,17,{10,2*1.43f,20},g,[&](float x,float z){++calls;check(x==14&&z==20);return 0.0f;});
            check(result==bf::TerrainPointGate::CheckVertices&&calls==1);
        });
        test("terrain broad-phase checks both ends and caps padding at thirty",[&] {
            bf::TerrainBroadPhaseGeometry g={{-100,-2,-3},{100,2,4},{0,0,1}};std::vector<float> z;
            auto result=bf::soldierTerrainPointGate(0,true,17,{10,30.01f,20},g,[&](float x,float value){check(x==10);z.push_back(value);return 0.0f;});
            check(result==bf::TerrainPointGate::AboveBroadPhase&&z==std::vector<float>({24,17}));
            unsigned calls=0;result=bf::soldierTerrainPointGate(0,true,17,{10,30.01f,20},g,[&](float,float value){++calls;return value==17?1.0f:0.0f;});
            check(result==bf::TerrainPointGate::CheckVertices&&calls==2);
        });
        test("broad-phase threshold uses geometry count before soldier five-point override",[&] {
            bf::TerrainBroadPhaseGeometry g={{-1,-1,-1},{1,1,1},{0,0,1}};unsigned calls=0;
            auto height=[&](float,float){++calls;return 0.0f;};
            check(bf::soldierTerrainPointGate(0,true,10,{0,100,0},g,height)==bf::TerrainPointGate::CheckVertices&&calls==0);
            check(bf::soldierTerrainPointGate(0,true,11,{0,100,0},g,height)==bf::TerrainPointGate::AboveBroadPhase&&calls==2);
        });
        test("original cadence keeps double deadlines and float physical timestep",[&] {
            bf::SimulationCadence c(30,0,0,0);const double tick=1.0/30;
            check(c.physicsDt()==1.0f/30&&double(c.physicsDt())!=tick);
            check(c.poll(std::nextafter(tick,0.0),{}).samples==0&&c.last()==0);
            check(c.poll(tick,{}).samples==1&&c.last()==tick&&c.next()==tick*2&&c.previous()==0);
            check(c.poll(tick,{}).samples==0);
            check(c.poll(0.101,{}).samples==2&&c.previous()==tick*2&&c.last()==std::fma(2.0,tick,tick));
        });
        test("input backlog and server frame caps have different boundaries",[&] {
            bf::SimulationCadence c(32,0,0,0);auto r=c.poll(10.0/32,{});
            check(r.samples==10&&!r.resynchronized&&bf::serverSimulationFrames(r.samples)==1);
            check(bf::serverSimulationFrames(9)==9&&bf::serverSimulationFrames(0)==0);
            unsigned reads=0;bf::SimulationCadence d(32,0,0,0);r=d.poll(11.0/32,[&]{++reads;return 0.4;});
            check(r.samples==1&&r.resynchronized&&reads==1&&d.last()==0.4&&d.previous()==0.4&&d.next()==0.4);
        });
        test("cadence invalid resynchronization preserves prior clock state",[&] {
            bf::SimulationCadence c(30,0,0,0);bool bad=false;
            try{c.poll(1,[]{return NAN;});}catch(const std::invalid_argument&){bad=true;}
            check(bad&&c.last()==0&&c.poll(-1,{}).samples==0);
        });
        test("single-object response preserves original callback order and live state",[&] {
            std::vector<int> order;bool sleeping=true;uint32_t checked=0;
            bf::SingleObjectResponseCalls c;
            c.setCollisionChecked=[&](uint32_t n){checked=n;sleeping=false;order.push_back(1);};
            c.isSleeping=[&]{order.push_back(2);return sleeping;};
            c.objectContacts=[&](float dt){check(dt==1.0f/30);order.push_back(3);};
            c.terrainContacts=[&](float){order.push_back(4);};c.solveImpulse=[&]{order.push_back(5);};c.addFriction=[&]{order.push_back(6);};
            check(bf::dispatchSingleObjectResponse({0x200,true,true},1.0f/30,0,c));
            check(checked==UINT32_MAX&&order==std::vector<int>({1,2,3,4,5,6}));
        });
        test("sleeping body still resolves pending impulse and friction",[&] {
            std::vector<int> order;bf::SingleObjectResponseCalls c;
            c.setCollisionChecked=[&](uint32_t n){check(n==6);};c.isSleeping=[]{return true;};
            c.solveImpulse=[&]{order.push_back(1);};c.addFriction=[&]{order.push_back(2);};
            check(bf::dispatchSingleObjectResponse({0x200,true,true},1.0f/30,7,c)&&order==std::vector<int>({1,2}));
            check(!bf::dispatchSingleObjectResponse({0x201,true,true},0,7,{}));
            check(!bf::dispatchSingleObjectResponse({0,true,true},0,7,{}));
            check(!bf::dispatchSingleObjectResponse({0x200,false,true},0,7,{}));
        });
        test("awake response cannot silently omit object collisions",[&] {
            bf::SingleObjectResponseCalls c;c.setCollisionChecked=[](uint32_t){};c.isSleeping=[]{return false;};
            c.solveImpulse=[]{};c.addFriction=[]{};c.terrainContacts=[](float){};bool bad=false;
            try{bf::dispatchSingleObjectResponse({0x200,true,true},1.0f/30,1,c);}catch(const std::invalid_argument&){bad=true;}check(bad);
        });
        test("response acceleration carries across frame boundary after integration",[&] {
            bf::PositionalPhysics p;p.position={0,1,0};p.velocity={0,-1,0};bf::SoldierResponse response(1);
            const float dt=1.0f/30;
            // Restricted analytical fixture: no drag/rotation/gravity/object contact.
            p.updatePosition(dt);p.finishRotationalFriction();auto integrated=p.position;
            bf::SingleObjectResponseCalls c;c.setCollisionChecked=[](uint32_t){};c.isSleeping=[]{return false;};
            c.objectContacts=[](float){};
            c.terrainContacts=[&](float){response.considerSupport({0,1,0});response.accumulate({0,0,0},p.velocity,{0,1,0},{1,0,0},{1,0,0},p.position.y-1);};
            c.solveImpulse=[&]{auto r=response.solveRootSoldierImpulse(30);p.position+=r.positionDelta;p.acceleration+=r.accelerationAtBodyOrigin;};
            c.addFriction=[&]{auto r=response.frictionResponse(0,30,0);p.addFriction(p.position,r.frictionAcceleration);p.acceleration+=r.resistanceAcceleration;};
            bf::dispatchSingleObjectResponse({0x200,true,true},dt,1,c);
            check(integrated.y<1&&p.position.y==1&&p.velocity.y==-1&&p.acceleration.y==15);
            p.updatePosition(dt);check(p.velocity.y==-0.5f&&std::abs(p.position.y-(1-1.0f/60))<1e-7f);
        });
        test("soldier fixed terrain points retain engine count and material",[&] {bf::SoldierCollisionPoints p;check(p.points().size()==17&&p.terrainPointCount==5);for(auto& point:p.points())check(point.material==41);check(p.points()[0].position.y==-1);for(unsigned i=1;i<p.terrainPointCount;++i)check(p.points()[i].position.y==-0.6f);});
        test("collision offset gate compares to last accepted displacement",[&] {bf::SoldierCollisionPoints p;check(!p.setOffset({0,0.2f,0}));check(!p.setOffset({0,0.3f,0}));check(p.offset().y==0&&p.points()[0].position.y==-1);check(p.setOffset({0,0.32f,0}));check(std::abs(p.points()[0].position.y+0.68f)<1e-6f);check(!p.setOffset({0,0.5f,0})&&p.offset().y==0.32f);});
        test("collision offsets rebuild template points without accumulating drift",[&] {bf::SoldierCollisionPoints p;check(p.setOffset({1,2,3}));check(p.setOffset({2,3,4}));check(simd::length(p.points()[0].position-bf::V3{2,2,4})==0);check(p.setOffset({0,0,0}));check(simd::length(p.points()[16].position-bf::V3{-0.4f,0.8f,0})==0&&p.points()[16].material==41);});
        test("nonfinite collision offset rejected without changing points",[&] {bf::SoldierCollisionPoints p;bool rejected=false;try{p.setOffset({NAN,0,0});}catch(const std::invalid_argument&){rejected=true;}check(rejected&&simd::length(p.offset())==0&&p.points()[0].position.y==-1);});
        test("pose clearance permits floor contact",[&] {bf::Scene scene;bf::Collider c;c.low={0,0,0};c.high={10,0,10};c.triangles={{{0,0,0},{10,0,0},{0,0,10}}};scene.colliders.push_back(c);bf::Player p;p.feet={2,0,2};check(p.setPose(bf::SoldierPose::Crouching,scene));check(p.setPose(bf::SoldierPose::Standing,scene));});
        test("collision loader retains vertex face and BSP materials independently",[&] {
            auto b=collisionFixture();bf::Reader r{b};auto d=bf::readCollisionMesh(r,b.size());
            check(r.p==b.size()&&d.vertices.size()==3&&d.faces.size()==1&&d.bspNodes.size()==1);
            check(d.vertices[0].material==0xabcd&&d.vertices[0].opaque==std::array<uint8_t,2>{0x12,0x34});
            check(d.faces[0].material==88&&d.bspFaces[0].material==90&&d.bspFaces[0].storedQueryStamp==0x7fc00000);
        });
        test("StandardMesh preserves every collision LOD and empty slots",[&] {
            auto m=bf::decodeStandardMesh(meshWithCollision({collisionFixture(88),{},collisionFixture(99)}));
            check(m.collisionLods.size()==3&&m.collisionLods[1].vertices.empty());
            check(m.collisionLods[2].faces[0].material==99&&m.collision[0].material==88&&m.parts.size()==1);
        });
        test("TreeMesh shares collision decoder without consuming render data",[&] {
            auto b=treeFixture();auto c=collisionFixture();b.erase(b.begin()+89,b.begin()+93);b.insert(b.begin()+89,c.begin(),c.end());
            auto m=bf::decodeTreeMesh(b);check(m.collisionLods.size()==1&&m.collisionLods[0].bspFaces[0].material==90&&m.parts[0].vertices.size()==3);
        });
        test("collision section cannot borrow bytes from the next LOD",[&] {
            auto b=meshWithCollision({collisionFixture(),collisionFixture()});set(b,37,uint32_t(collisionFixture().size()-1));bool bad=false;
            try{bf::decodeStandardMesh(b);}catch(const std::exception&){bad=true;}check(bad);
        });
        test("collision BSP invalid indices counts and child flags reject",[&] {
            auto original=collisionFixture();
            for(auto [at,value]:std::vector<std::pair<size_t,uint32_t>>{{64,3},{100,3},{144,3},{72,0},{76,0xffffffff}}) {
                auto b=original;set(b,at,value);bool bad=false;bf::Reader r{b};try{bf::readCollisionMesh(r,b.size());}catch(const std::exception&){bad=true;}check(bad);
            }
            auto b=original;b.back()=2;bool bad=false;bf::Reader r{b};try{bf::readCollisionMesh(r,b.size());}catch(const std::exception&){bad=true;}check(bad);
        });
        test("original face crossing retains two signed distances and BSP material",[&] {
            auto d=collisionData();auto h=bf::queryCollisionMeshLocal(d,{2,0,0},{-3,0,0});check(bool(h));
            check(std::abs(h->point.x)<1e-6f&&h->normal.x==1&&h->normalDistance==-1&&h->segmentDistance<-.999999f&&h->material==90);
            check(bf::queryCollisionMeshLocal(d,{2,0,0},{-2,0,0})->normalDistance==0);
        });
        test("original query rejects reverse stationary parallel and coplanar start",[&] {
            auto d=collisionData();check(!bf::queryCollisionMeshLocal(d,{-1,0,0},{2,0,0}));
            check(!bf::queryCollisionMeshLocal(d,{1,0,0},{0,0,0}));check(!bf::queryCollisionMeshLocal(d,{1,0,0},{0,1,0}));
            check(!bf::queryCollisionMeshLocal(d,{0,0,0},{-1,0,0}));check(!bf::queryCollisionMeshLocal(d,{1,3,0},{-2,0,0}));
        });
        test("original material-zero query skips BSP material ninety",[&] {
            auto d=collisionData();check(!bf::queryCollisionMeshLocal(d,{1,0,0},{-2,0,0},0));
            d.bspFaces[0].material=88;check(bf::queryCollisionMeshLocal(d,{1,0,0},{-2,0,0},0)->material==88);
        });
        test("BSP plane routing equality leaf order and duplicate references",[&] {
            auto d=collisionData();auto f=d.bspFaces[0];f.material=77;d.bspFaces.push_back(f);
            d.bspNodes={{{0,0,0},{0,1,0},{},{1,2}},{{0,0,0},{0,0,0},{1,0,1},{-1,-1}},{{0,0,0},{0,0,0},{0},{-1,-1}}};
            check(bf::queryCollisionMeshLocal(d,{1,0,0},{-2,0,0})->material==77); // equality goes to first child
            check(bf::queryCollisionMeshLocal(d,{1,-.1f,0},{-2,0,0})->material==90);
            check(bf::queryCollisionMeshLocal(d,{1,.1f,0},{-2,-.2f,0})->material==77); // first child wins tie
        });
        test("BSP chooses earliest crossing even when a later face was visited first",[&] {
            auto d=collisionData();for(unsigned i=0;i<3;++i){auto v=d.vertices[i];v.position.x=.5f;d.vertices.push_back(v);}
            auto f=d.bspFaces[0];f.vertices={3,4,5};f.material=77;d.bspFaces.push_back(f);d.bspNodes[0].faces={0,1};d.maximum.x=.5f;
            auto h=bf::queryCollisionMeshLocal(d,{1,0,0},{-2,0,0});check(h&&h->material==77&&h->point.x==.5f&&h->segmentDistance==-1.5f);
        });
        test("tangent speed uses root origin angular cross product and linear addition",[&] {
            auto v=bf::rootTangentSpeed({12,23,34},{10,20,30},{1,2,3},{4,5,6});check(simd::length(v-bf::V3{3,-2,5})==0);
            check(simd::length(bf::rootTangentSpeed({10,20,30},{10,20,30},{1,2,3},{4,5,6})-bf::V3{1,2,3})==0);
        });
        test("object mass shares retain original sign and strict thresholds",[&] {
            auto a=bf::objectMassResponseShares(1,1,.5f);check(a.first==.25f&&a.second==-.25f);
            a=bf::objectMassResponseShares(1,99,1);check(a.first==1&&a.second==0);
            a=bf::objectMassResponseShares(99,1,1);check(a.first==0&&a.second==1);
            a=bf::objectMassResponseShares(5,95,1);check(a.first==.95f&&a.second<0);
            a=bf::objectMassResponseShares(95,5,1);check(a.first==.05f&&a.second<0);
        });
        test("object loop sweeps all seventeen points and includes root offset",[&] {
            bf::SoldierCollisionPoints body;bf::SoldierObjectSweep s{{10,20,30},{9,18,27},{3,4,5},{1,2,1},matrix_identity_float3x3,.5f,{1,0},true,false};
            bf::SoldierObjectCalls c;unsigned n=0;
            c.query=[&](bf::V3 start,bf::V3 dir,uint32_t material)->std::optional<bf::ObjectGeometryHit>{check(simd::length(start-bf::V3{8,17,25})==0);check(simd::length(dir-(body.points()[n++].position+bf::V3{2,3,5}))==0&&material==1);return {};};
            c.firstTangentSpeed=c.secondTangentSpeed=[](bf::V3){return bf::V3{0,0,0};};c.firstPosition=c.secondPosition=[]{return bf::V3{0,0,0};};
            c.firstCollision=c.secondCollision=[](const auto&){check(false);return true;};c.firstImpulse=[](const auto&){check(false);};
            check(bf::visitSoldierObjectContacts(body,s,c)==0&&n==17);
        });
        test("object callbacks precede soldier normal adjustment and preserve live positions",[&] {
            bf::SoldierCollisionPoints body;bf::SoldierObjectSweep s{{0,0,0},{0,0,0},{0,0,0},{0,0,0},matrix_identity_float3x3,1.0f/30,{.5f,-.5f},true,true};
            bf::SoldierObjectCalls c;unsigned query=0;std::string order;bf::V3 position={0,0,0};
            c.query=[&](bf::V3,bf::V3,uint32_t material)->std::optional<bf::ObjectGeometryHit>{check(material==(query<=1?1:7));if(query++!=1)return {};order+='q';return bf::ObjectGeometryHit{{.2f,-.6f,.2f},{1,0,0},-.1f,-.3f,7};};
            c.secondTangentSpeed=[&](bf::V3){order+='t';return bf::V3{0,0,0};};c.firstTangentSpeed=[&](bf::V3){order+='s';return bf::V3{2,0,0};};
            c.firstPosition=[&]{return position;};c.secondPosition=[]{return bf::V3{0,0,0};};
            c.firstCollision=[&](const auto& hit){order+='a';check(hit.normal.x==1&&hit.firstMaterial==41&&hit.secondMaterial==7);position.x=1;return true;};
            c.secondCollision=[&](const auto& hit){order+='b';check(hit.velocity.x==-2&&hit.normal.x==1&&hit.firstMaterial==7&&hit.secondMaterial==41);return true;};
            c.firstImpulse=[&](const auto& hit){order+='i';check(hit.normal.x<0&&hit.normal.y==0&&hit.velocity.x==1&&hit.penetration==-.05f&&hit.relativePoint.x==-.8f);};
            c.secondImpulse=[&](const auto& hit){order+='j';check(hit.velocity.x==-1&&hit.penetration==.05f&&hit.firstMaterial==41&&hit.secondMaterial==7);};
            check(bf::visitSoldierObjectContacts(body,s,c)==1&&order=="qtsabij");
        });
        test("stationary mesh hits reach recovered material accumulation and positional impulse",[&] {
            auto mesh=collisionData();bf::SoldierCollisionPoints body;bf::SoldierResponse response(1);bf::PositionalPhysics p;p.position={.1f,0,0};
            bf::SoldierObjectSweep s{p.position,p.position,{0,0,0},{0,0,0},matrix_identity_float3x3,1.0f/30,{1,0},true,false};
            bf::SoldierObjectCalls c;c.query=[&](bf::V3 start,bf::V3 dir,uint32_t mat)->std::optional<bf::ObjectGeometryHit>{auto h=bf::queryCollisionMeshLocal(mesh,start,dir,mat);if(!h)return {};return bf::ObjectGeometryHit{h->point,h->normal,h->normalDistance,h->segmentDistance,h->material};};
            c.firstTangentSpeed=[&](bf::V3 point){return bf::rootTangentSpeed(point,p.position,p.velocity,{0,0,0});};c.secondTangentSpeed=[](bf::V3){return bf::V3{0,0,0};};
            c.firstPosition=[&]{return p.position;};c.secondPosition=[]{return bf::V3{0,0,0};};c.firstCollision=c.secondCollision=[](const auto&){check(false);return true;};
            c.firstImpulse=[&](const auto& h){check(h.firstMaterial==41&&h.secondMaterial==90);response.accumulate(h.relativePoint,h.velocity,h.normal,{1,0,.01f},{.8f,0,.02f},h.penetration);};
            auto n=bf::visitSoldierObjectContacts(body,s,c);check(n>0&&response.count==n&&response.material.friction==.9f);
            auto out=response.solveRootSoldierImpulse(30);check(out.applied&&out.positionDelta.x>0&&p.velocity.x==0);p.position+=out.positionDelta;
            check(p.position.x>.1f&&simd::length(out.accelerationAtBodyOrigin)==0);
        });
        test("retail leaf garbage is preserved without treating it as a split plane",[&] {
            auto b=collisionFixture();set(b,116,0x7fc00000);bf::Reader r{b};auto d=bf::readCollisionMesh(r,b.size());
            check(std::isnan(d.bspNodes[0].planePoint.x));check(bf::queryCollisionMeshLocal(d,{1,0,0},{-2,0,0}).has_value());
            set(b,140,0);bf::Reader invalid{b};bool bad=false;try{bf::readCollisionMesh(invalid,b.size());}catch(const std::exception&){bad=true;}check(bad);
        });
        test("collision bounds retain zero even when every vertex is positive",[&] {
            auto b=collisionFixture();for(unsigned i=0;i<3;++i)for(unsigned a=0;a<3;++a)set(b,12+i*16+a*4,0x3f800000);
            bf::Reader r{b};auto d=bf::readCollisionMesh(r,b.size());check(simd::length(d.minimum)==0&&simd::length(d.maximum-bf::V3{1,1,1})==0);
        });
        test("face projection branches cover X Y and Z normals",[&] {
            for(unsigned axis=0;axis<3;++axis) {
                auto d=collisionData();if(axis)for(auto& v:d.vertices){float x=v.position.x;v.position.x=v.position[axis];v.position[axis]=x;}
                d.bspFaces[0].normal={0,0,0};d.bspFaces[0].normal[axis]=1;d.minimum={-2,-2,-2};d.maximum={2,2,2};
                bf::V3 start={0,0,0},direction={0,0,0};start[axis]=1;direction[axis]=-2;
                auto h=bf::queryCollisionMeshLocal(d,start,direction);check(h&&h->normal[axis]==1&&simd::length(h->point)==0);
            }
        });
        test("object callback veto skips impulse and proceeds to the next point",[&] {
            for(unsigned veto=0;veto<2;++veto) {
                bf::SoldierCollisionPoints body;bf::SoldierObjectSweep s{{0,0,0},{0,0,0},{0,0,0},{0,0,0},matrix_identity_float3x3,0,{1,0},true,false};
                bf::SoldierObjectCalls c;unsigned queries=0,first=0,second=0;
                c.query=[&](bf::V3,bf::V3,uint32_t)->std::optional<bf::ObjectGeometryHit>{++queries;return bf::ObjectGeometryHit{{1,0,0},{-1,0,0},-.1f,-.2f,7};};
                c.firstTangentSpeed=[](bf::V3){return bf::V3{1,0,0};};c.secondTangentSpeed=[](bf::V3){return bf::V3{0,0,0};};
                c.firstPosition=c.secondPosition=[]{return bf::V3{0,0,0};};
                c.firstCollision=[&](const auto&){++first;return veto!=0;};c.secondCollision=[&](const auto&){++second;return false;};
                c.firstImpulse=[](const auto&){check(false);};check(bf::visitSoldierObjectContacts(body,s,c)==0);
                check(queries==17&&first==17&&second==(veto?17:0));
            }
        });
        test("soldier object normal uses strict height boundary and segment distance",[&] {
            for(float height:{std::nextafter(.65f,0.0f),.65f,std::nextafter(.65f,1.0f)}) {
                bf::SoldierCollisionPoints body;bf::SoldierObjectSweep s{{0,0,0},{0,0,0},{0,0,0},{0,0,0},matrix_identity_float3x3,0,{1,0},true,false};
                bf::SoldierObjectCalls c;unsigned q=0,n=0;
                c.query=[&](bf::V3,bf::V3,uint32_t)->std::optional<bf::ObjectGeometryHit>{if(q++>1)return {};return bf::ObjectGeometryHit{{.2f,-height,0},{1,0,0},-.1f,-.3f,7};};
                c.firstTangentSpeed=c.secondTangentSpeed=[](bf::V3){return bf::V3{0,0,0};};c.firstPosition=c.secondPosition=[]{return bf::V3{0,0,0};};
                c.firstCollision=c.secondCollision=[](const auto&){check(false);return true;};
                c.firstImpulse=[&](const auto& h){++n;if(h.vertex==0){check(h.normal.x==1&&h.penetration==-.1f);return;}if(height<.65f)check(h.normal.y==0&&h.penetration==-.1f);else check(h.normal.y>0&&h.penetration==-.3f);};
                check(bf::visitSoldierObjectContacts(body,s,c)==2&&n==2);
            }
        });
        test("soldier zero radial normal stays zero without inventing a fallback",[&] {
            bf::SoldierCollisionPoints body;bf::SoldierObjectSweep s{{0,0,0},{0,0,0},{0,0,0},{0,0,0},matrix_identity_float3x3,0,{1,0},true,false};
            bf::SoldierObjectCalls c;unsigned q=0;c.query=[&](bf::V3,bf::V3,uint32_t)->std::optional<bf::ObjectGeometryHit>{if(q++!=1)return {};return bf::ObjectGeometryHit{{0,0,0},{1,0,0},-.1f,-.3f,7};};
            c.firstTangentSpeed=c.secondTangentSpeed=[](bf::V3){return bf::V3{0,0,0};};c.firstPosition=c.secondPosition=[]{return bf::V3{0,0,0};};
            c.firstCollision=c.secondCollision=[](const auto&){check(false);return true;};c.firstImpulse=[](const auto& h){check(simd::length(h.normal)==0&&h.penetration==-.1f);};
            check(bf::visitSoldierObjectContacts(body,s,c)==1);
        });
        test("original affine multiplication composes second after first",[&] {
            auto move=matrix_identity_float4x4;move.columns[3]={2,3,4,1};auto m=bf::originalMatrixMultiply(move,quarterTurn());
            check(simd::length(m.columns[3].xyz-bf::V3{14,23,28})==0);
            check(simd::length(bf::originalTransformPoint(m,{1,0,0})-bf::V3{14,23,27})==0);
            auto inverse=bf::originalRigidInverse(quarterTurn());
            check(simd::length(bf::originalTransformPoint(inverse,{14,23,27})-bf::V3{3,3,4})==0);
        });
        test("original matrix product retains fused cancellation",[&] {
            auto m=matrix_identity_float4x4;m.columns[0].x=0x1.000002p0f;m.columns[1].x=1;m.columns[2].x=0;
            check(bf::originalTransformDirection(m,{0x1.fffffcp-1f,-1,0}).x==-0x1p-46f);
        });
        test("original rigid inverse transposes scaled axes without reciprocal",[&] {
            auto m=matrix_identity_float4x4;m.columns[0].x=2;m.columns[1].y=3;m.columns[2].z=4;m.columns[3]={5,6,7,1};
            auto inverse=bf::originalRigidInverse(m);check(inverse.columns[0].x==2&&inverse.columns[1].y==3&&inverse.columns[2].z==4);
            check(simd::length(inverse.columns[3].xyz-bf::V3{-10,-18,-28})==0);
        });
        test("world collision applies rotation translation and material filtering",[&] {
            auto d=collisionData();auto m=quarterTurn();
            auto h=bf::queryCollisionMeshWorld(d,m,{10.25f,20.5f,29},{0,0,2});
            check(h&&simd::length(h->point-bf::V3{10.25f,20.5f,30})==0&&simd::length(h->normal-bf::V3{0,0,-1})==0);
            check(h->normalDistance==-1&&h->segmentDistance==-1&&h->material==90);
            check(!bf::queryCollisionMeshWorld(d,m,{10.25f,20.5f,29},{0,0,2},0));
            check(!bf::queryCollisionMeshWorld(d,m,{10,20,31},{0,0,-2}));
        });
        test("StandardMesh scale multiplies normals and keeps local distances",[&] {
            auto d=collisionData();auto h=bf::queryCollisionMeshWorld(d,quarterTurn(),{11,21.5f,28},{0,0,4},1,bf::V3{2,3,4});
            check(h&&simd::length(h->point-bf::V3{11,21.5f,30})==0&&simd::length(h->normal-bf::V3{0,0,-2})==0);
            check(h->normalDistance==-1&&h->segmentDistance==-1);
            auto plain=bf::queryCollisionMeshWorld(d,quarterTurn(),{10,20,29},{0,0,2});check(plain&&plain->normal.z==-1);
        });
        test("TreeMesh cached scaled matrix preserves transpose query behavior",[&] {
            auto m=bf::treeCollisionTransform(quarterTurn(),{2,3,4});
            check(m.columns[0].z==-2&&m.columns[1].y==3&&m.columns[2].x==4&&simd::length(m.columns[3].xyz-bf::V3{10,20,30})==0);
            auto h=bf::queryCollisionMeshWorld(collisionData(),m,{10.25f,20,29},{0,0,2});
            check(h&&simd::length(h->point-bf::V3{14,20,30})==0&&h->normal.z==-2&&h->normalDistance==-2&&h->segmentDistance==-2);
        });
        test("world collision rejects invalid scale instead of propagating infinities",[&] {
            for(float bad:{0.0f,std::numeric_limits<float>::infinity()}) {
                bool rejected=false;try{bf::queryCollisionMeshWorld(collisionData(),quarterTurn(),{10,20,29},{0,0,2},1,bf::V3{bad,1,1});}catch(const std::exception&){rejected=true;}check(rejected);
            }
        });
        test("collision LOD uses byte counts and retains state on zero count",[&] {
            uint32_t selected=7;check(!bf::selectResponseCollisionLod(0,1,selected)&&selected==7);
            check(!bf::selectResponseCollisionLod(256,1,selected)&&selected==7);
            check(bf::selectResponseCollisionLod(2,257,selected)&&selected==1);
            check(bf::selectResponseCollisionLod(1,1,selected)&&selected==0);
            check(bf::selectResponseCollisionLod(258,2,selected)&&selected==0);
        });
        test("soldier face request and shared template selection preserve empty slots",[&] {
            check(bf::objectFaceCollisionLod(4,false)==0&&bf::objectFaceCollisionLod(std::nextafter(4.0f,0.0f),false)==1);
            check(bf::objectFaceCollisionLod(100,true)==1);
            std::vector<bf::CollisionMeshData> entries{collisionData(),{}};uint32_t selected=0;
            bf::selectResponseCollisionLod(2,bf::objectFaceCollisionLod(100,true),selected);
            auto mesh=bf::selectedCollisionMesh(entries,selected);check(mesh&&mesh->vertices.empty());
            check(!bf::queryCollisionMeshWorld(*mesh,quarterTurn(),{10,20,29},{0,0,2}));
            bf::selectResponseCollisionLod(2,0,selected);check(bf::selectedCollisionMesh(entries,selected)->vertices.size()==3);
            check(!bf::selectedCollisionMesh({},0));
        });
        test("candidate sphere uses squared displacement padding and midpoint",[&] {
            auto r=bf::collisionCandidateRequest({20,20,30},2,bf::V3{6,0,8},.5f,false);
            check(r&&r->kind==bf::CollisionCandidateRequest::Kind::Sphere&&r->radius==9.25f);
            check(simd::length(r->origin-bf::V3{18.5f,20,28})==0&&r->requiredFlags==0x02000200);
            auto still=bf::collisionCandidateRequest({0,0,0},2,bf::V3{0,0,0},.5f,false);check(still&&still->radius==3);
            check(!bf::collisionCandidateRequest({0,0,0},2,std::nullopt,.5f,false));
        });
        test("point response candidate request is a swept segment",[&] {
            auto r=bf::collisionCandidateRequest({20,20,30},200,bf::V3{6,0,8},.5f,true);
            check(r&&r->kind==bf::CollisionCandidateRequest::Kind::Segment&&simd::length(r->origin-bf::V3{17,20,26})==0&&simd::length(r->direction-bf::V3{3,0,4})==0);
            check(bf::acceptsCollisionCandidateFlags(0x02000201)&&!bf::acceptsCollisionCandidateFlags(0x200)&&!bf::acceptsCollisionCandidateFlags(0x02000000));
        });
        test("object pair rejects excluded states before touching geometry",[&] {
            bf::ObjectPairCalls calls;calls.selectVertices=[](auto,uint8_t)->std::function<uint32_t()>{check(false);return {};};calls.check=[](auto,float,float){check(false);};
            for(unsigned gate=0;gate<10;++gate) {
                auto a=objectState(1),b=objectState(2);
                switch(gate) {
                    case 0:b.identity=1;break;case 1:b.root.identity=1;break;
                    case 2:a.root.sleeping=b.root.sleeping=true;break;
                    case 3:a.root.mobile=false;b.root.hasNode=false;break;
                    case 4:b.flags=1;break;case 5:b.checkedStamp=19;break;
                    case 6:a.groups=b.groups=8;break;
                    case 7:a.root.identity=3;b.root.identity=4;break;
                    case 8:a.radius=b.radius=std::nextafter(.45f,0.0f);break;
                    case 9:b.position.x=std::nextafter(2.0f,3.0f);break;
                }
                check(bf::dispatchObjectPair(a,b,0,19,calls)==0);
            }
        });
        test("pair broad phase includes equality and uses dt times speed squared",[&] {
            auto a=objectState(1),b=objectState(2);bf::ObjectPairCalls c;unsigned checked=0;
            c.selectVertices=[](auto,uint8_t lod)->std::function<uint32_t()>{check(lod==0);return []{return 4;};};
            c.check=[&](auto,float dt,float){check(dt==.5f);++checked;};
            b.position.x=2;check(bf::dispatchObjectPair(a,b,.5f,1,c)==2);
            a.root.velocity={4,0,0};b.position.x=4;check(bf::dispatchObjectPair(a,b,.5f,1,c)==2);
            b.position.x=std::nextafter(4.0f,5.0f);check(bf::dispatchObjectPair(a,b,.5f,1,c)==0&&checked==4);
            b.root.velocity={0,4,0};b.position.x=6;check(bf::dispatchObjectPair(a,b,.5f,1,c)==2);
            a.radius=.45f;b.radius=.1f;b.position={0,0,0};check(bf::dispatchObjectPair(a,b,.5f,1,c)==2);
        });
        test("both geometry selections precede count reads on shared state",[&] {
            auto a=objectState(1),b=objectState(2);bf::ObjectPairCalls c;std::string order;uint32_t shared=4;
            c.selectVertices=[&](auto side,uint8_t)->std::function<uint32_t()>{order+=side==bf::PairSide::Source?'A':'B';if(side==bf::PairSide::Target)shared=3;return [&,side]{order+=side==bf::PairSide::Source?'a':'b';return shared;};};
            c.check=[](auto,float,float){check(false);};check(bf::dispatchObjectPair(a,b,0,1,c)==0&&order=="ABab");
        });
        test("vertex count gate short circuits and missing geometry does not veto pair",[&] {
            auto a=objectState(1),b=objectState(2);bf::ObjectPairCalls c;unsigned reads=0;
            c.selectVertices=[&](auto side,uint8_t)->std::function<uint32_t()>{return [&,side]{++reads;check(side==bf::PairSide::Source);return 4;};};c.check=[](auto,float,float){};
            check(bf::dispatchObjectPair(a,b,0,1,c)==2&&reads==1);
            c.selectVertices=[&](auto side,uint8_t)->std::function<uint32_t()>{if(side==bf::PairSide::Target)return {};return []()->uint32_t{check(false);return 0;};};
            check(bf::dispatchObjectPair(a,b,0,1,c)==2);
        });
        test("static response precedence and live half-check ordering",[&] {
            auto a=objectState(1),b=objectState(2);bf::ObjectPairCalls c;std::string order;float total=0;
            c.selectVertices=[](auto,uint8_t)->std::function<uint32_t()>{return {};};
            c.check=[&](auto side,float,float fraction){order+=side==bf::PairSide::Source?'A':'B';total+=fraction;};
            auto run=[&](const std::string& expected){order.clear();total=0;check(bf::dispatchObjectPair(a,b,0,1,c)==expected.size()&&order==expected&&total==1);};
            run("BA");a.root.radius=.75f;run("AB");b.staticResponse=true;run("A");a.staticResponse=true;run("A");b.staticResponse=false;run("B");
        });
        test("root quarter-radius strict boundary and soldier precedence",[&] {
            auto a=objectState(1),b=objectState(2);a.root.radius=.25f;bf::ObjectPairCalls c;std::string order;
            c.selectVertices=[](auto,uint8_t)->std::function<uint32_t()>{return {};};c.check=[&](auto side,float,float){order+=side==bf::PairSide::Source?'A':'B';};
            auto run=[&](const std::string& expected){order.clear();bf::dispatchObjectPair(a,b,0,1,c);check(order==expected);};
            run("A");a.root.radius=std::nextafter(.25f,1.0f);run("AB");b.root.soldier=true;run("B");a.root.soldier=true;run("B");
            a.root.radius=1;run("A");a.root.soldier=b.root.soldier=false;b.root.radius=.25f;run("B");
        });
        test("simple drag is linear relative to wind and queues before integration",[&] {
            bf::PositionalPhysics p;p.velocity={2,-4,0};p.acceleration={1,1,1};p.applySimpleDrag({0,0,0},1,1,1,2);
            check(std::fabs(p.acceleration.x+2.14f)<1e-6f&&std::fabs(p.acceleration.y-7.28f)<1e-6f&&p.acceleration.z==1);
            check(p.velocity.x==2&&p.velocity.y==-4&&simd::length(p.position)==0);
            p.updatePosition(.5f);check(std::fabs(p.velocity.x-.93f)<1e-6f&&std::fabs(p.position.x-.465f)<1e-6f);
            bf::PositionalPhysics windy;windy.velocity={2,0,-2};windy.applySimpleDrag({4,0,-4},1,2,1,100);check(simd::length(windy.acceleration)==0);
            windy.applySimpleDrag({6,0,-6},1,2,1,100);check(windy.acceleration.x>0&&windy.acceleration.z<0);
        });
        test("resolved nested geometry feeds pair dispatch soldier contacts and live position",[&] {
            std::vector<bf::CollisionMeshData> entries{{},collisionData()};auto m=quarterTurn();uint32_t selected=0;
            bf::MeshCollisionBinding binding(entries,selected);bf::ObjectNode target,branch,lodNode,shape;
            target.flags=bf::collisionCandidateFlags|0x01000000;target.world=m;target.firstChild=&branch;branch.firstChild=&lodNode;
            bf::ObjectLod lod;lodNode.templateClass=bf::lodObjectTemplateClass;lodNode.lod=&lod;lod.selectorClass=bf::distanceCompareLodSelectorClass;
            lod.children={&shape};shape.geometry=&binding.geometry;
            bf::CollisionGeometryCache geometry;geometry.owner=&target;bf::CollisionTraversalContext context;
            bf::SoldierCollisionPoints body;bf::SoldierResponse response(1);bf::PositionalPhysics p;p.position={10,20,29.9f};
            bf::ObjectNode soldier;soldier.flags=bf::ObjectNode::rootFlag;soldier.world.columns[3].xyz=p.position;
            unsigned refreshes=0;soldier.refreshGrid=[&](auto&){++refreshes;};
            auto a=objectState(1),b=objectState(2,4);a.position=p.position;b.position=m.columns[3].xyz;a.root.soldier=true;b.staticResponse=true;
            bf::ObjectPairCalls calls;unsigned contacts=0;
            calls.selectVertices=[&](auto side,uint8_t request)->std::function<uint32_t()>{if(side==bf::PairSide::Source)return []{return 17;};auto v=geometry.getVertices(request,context);return v?v->vertexCount:std::function<uint32_t()>{};};
            calls.check=[&](auto side,float dt,float fraction) {
                check(side==bf::PairSide::Source&&fraction==1);
                auto face=geometry.getFaces(bf::objectFaceCollisionLod(a.root.radius,a.root.soldier),context);check(face&&selected==1);
                bf::SoldierObjectSweep sweep{p.position,p.position,{0,0,0},{0,0,0},matrix_identity_float3x3,dt,{1,0},true,false};
                bf::SoldierObjectCalls c;c.query=[&](bf::V3 start,bf::V3 direction,uint32_t material)->std::optional<bf::ObjectGeometryHit>{auto h=face->query(target.worldTransform(),start,direction,material);if(!h)return {};return bf::ObjectGeometryHit{h->point,h->normal,h->normalDistance,h->segmentDistance,h->material};};
                c.firstTangentSpeed=c.secondTangentSpeed=[](bf::V3){return bf::V3{0,0,0};};c.firstPosition=[&]{return p.position;};c.secondPosition=[&]{return b.position;};
                c.firstCollision=c.secondCollision=[](const auto&){check(false);return true;};
                c.firstImpulse=[&](const auto& h){check(h.firstMaterial==41&&h.secondMaterial==90&&h.normal.z<0);response.accumulate(h.relativePoint,h.velocity,h.normal,{1,0,0},{1,0,0},h.penetration);};
                contacts=bf::visitSoldierObjectContacts(body,sweep,c);
            };
            bf::QuadSphereGrid grid(bf::V3{10,0,30},8,32);bf::GridObject gridTarget{&target,[]{return 4.0f;}};
            check(grid.create(gridTarget,target.worldPosition(),4));
            auto request=bf::collisionCandidateRequest(soldier.worldPosition(),a.radius,bf::V3{0,0,0},1.0f/30,false);
            bf::GridResults candidates;check(bool(request));bf::queryCollisionSphereGrid(nullptr,grid,*request,candidates);
            check(candidates.size()==1&&candidates[0]->owner==&target);
            check(bf::dispatchObjectPair(a,b,1.0f/30,1,calls)==1&&contacts>0&&response.count==contacts);
            auto impulse=response.solveRootSoldierImpulse(30);check(impulse.applied&&impulse.positionDelta.z<0);
            check(soldier.setPhysicsPosition(soldier.worldPosition()+impulse.positionDelta)&&refreshes==1&&soldier.worldPosition().z<p.position.z);
        });
        test("composite world poses resolve nested translations through original rotation",[&] {
            bf::ObjectNode root,child,leaf;root.flags=bf::ObjectNode::rootFlag;root.world=quarterTurn();
            root.firstChild=&child;child.parent=&root;child.firstChild=&leaf;leaf.parent=&child;
            child.flags=leaf.flags=bf::ObjectNode::poseDirty;child.relative.columns[3]={2,3,4,1};leaf.relative.columns[3]={1,0,0,1};
            check(simd::length(leaf.worldPosition()-bf::V3{14,23,27})==0);
            check(!(child.flags&bf::ObjectNode::poseDirty)&&!(leaf.flags&bf::ObjectNode::poseDirty));
            // Reads of a clean cache do not silently regenerate from edited data.
            leaf.relative.columns[3].x=99;check(leaf.worldPosition().z==27);
        });
        test("root move invalidates attached poses and refreshes grid before flag store",[&] {
            bf::ObjectNode root,child,leaf;root.flags=bf::ObjectNode::rootFlag;root.world=quarterTurn();root.firstChild=&child;
            child.parent=&root;child.firstChild=&leaf;leaf.parent=&child;child.relative.columns[3]={2,3,4,1};leaf.relative.columns[3]={1,0,0,1};
            child.flags=leaf.flags=bf::ObjectNode::poseDirty;leaf.worldPosition();unsigned refreshes=0;
            root.refreshGrid=[&](auto& object){++refreshes;check(!(object.flags&bf::ObjectNode::gridDirty)&&(object.flags&0x20));check(child.flags&bf::ObjectNode::gridDirty);check(simd::length(leaf.worldPosition()-bf::V3{22,19,29})==0);};
            check(root.setPhysicsPosition({18,16,32})&&refreshes==1&&!(root.flags&bf::ObjectNode::poseDirty));
            check(root.flags&bf::ObjectNode::gridDirty);
            check(root.setPhysicsPosition({18,16,32})&&refreshes==1); // grid flag already set
            root.updatePoseFlags(0,bf::ObjectNode::gridDirty);check(root.setPhysicsPosition({18,16,32})&&refreshes==2);
        });
        test("child absolute position setter updates relative translation and preserves rotations",[&] {
            bf::ObjectNode root,child;root.flags=bf::ObjectNode::rootFlag;root.world=quarterTurn();root.firstChild=&child;child.parent=&root;
            child.flags=bf::ObjectNode::poseDirty;child.relative=quarterTurn();child.relative.columns[3]={0,0,0,1};
            check(child.setPhysicsPosition({14,23,27}));
            check(simd::length(child.relative.columns[3].xyz-bf::V3{3,3,4})==0&&child.relative.columns[0].z==-1);
            check(child.flags&bf::ObjectNode::poseDirty);check(simd::length(child.worldPosition()-bf::V3{14,23,27})==0);
            check(!(root.flags&bf::ObjectNode::gridDirty)); // no invented parent refresh
        });
        test("physics position rejects any nonfinite coordinate without side effects",[&] {
            bf::ObjectNode node;node.flags=bf::ObjectNode::rootFlag;node.world=quarterTurn();node.refreshGrid=[](auto&){check(false);};
            for(unsigned axis=0;axis<3;++axis)for(float invalid:{INFINITY,-INFINITY,std::numeric_limits<float>::quiet_NaN()}) {
                bf::V3 p={1,2,3};p[axis]=invalid;check(!node.setPhysicsPosition(p));
                check(node.flags==bf::ObjectNode::rootFlag&&simd::length(node.worldPosition()-bf::V3{10,20,30})==0);
            }
        });
        test("absolute mode retains world pose and lazily rebuilds relative pose",[&] {
            bf::ObjectNode root,child;root.world=quarterTurn();root.flags=bf::ObjectNode::rootFlag;
            child.parent=&root;child.flags=bf::ObjectNode::poseDirty|bf::ObjectNode::absoluteMode;child.world=quarterTurn();child.world.columns[3]={14,23,27,1};
            check(simd::length(child.worldPosition()-bf::V3{14,23,27})==0&&(child.flags&bf::ObjectNode::poseDirty));
            auto r=child.relativeTransform();check(simd::length(r.columns[3].xyz-bf::V3{3,3,4})==0&&r.columns[0].x==1&&r.columns[2].z==1);
            check(!(child.flags&bf::ObjectNode::poseDirty)&&(child.flags&bf::ObjectNode::absoluteMode));
        });
        test("pose flags preserve unrelated state and suppressed roots do not refresh",[&] {
            bf::ObjectNode root,child;root.flags=bf::ObjectNode::rootFlag|8|0x400;root.firstChild=&child;child.parent=&root;child.flags=0x200;
            root.refreshGrid=[](auto&){check(false);};check(root.setPhysicsPosition({1,2,3}));
            check(root.flags==(bf::ObjectNode::rootFlag|8|0x400|bf::ObjectNode::gridDirty|0x20));
            check(child.flags==(0x200|bf::ObjectNode::poseDirty|bf::ObjectNode::gridDirty));
            root.updatePoseFlags(0,bf::ObjectNode::gridDirty);check(child.flags&bf::ObjectNode::gridDirty);
            bool rejected=false;try{root.updatePoseFlags(1);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("root cache uses original flag and remains cached until explicitly invalidated",[&] {
            bf::ObjectNode root,alternate,child,leaf;root.flags=alternate.flags=bf::ObjectNode::rootFlag;
            child.parent=&root;leaf.parent=&child;check(&leaf.root()==&root&&leaf.cachedRoot==&root&&child.cachedRoot==&root);
            child.parent=&alternate;check(&leaf.root()==&root);leaf.cachedRoot=child.cachedRoot=nullptr;check(&leaf.root()==&alternate);
            child.flags|=bf::ObjectNode::rootFlag;check(&child.root()==&child); // flag overrides cached root
        });
        test("malformed pose graphs fail with bounded traversal",[&] {
            bf::ObjectNode a,b;a.parent=&b;b.parent=&a;a.flags=b.flags=bf::ObjectNode::poseDirty;
            for(bool root:{false,true}){bool rejected=false;try{if(root)a.root();else a.worldPosition();}catch(const std::exception&){rejected=true;}check(rejected);}
            bf::ObjectNode parent,child;parent.firstChild=&child;child.parent=&parent;child.sibling=&child;
            bool rejected=false;try{parent.updatePoseFlags(bf::ObjectNode::poseDirty);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("response eligibility retains repeated LOD one calls and short circuits",[&] {
            bf::CollisionEligibilityCalls calls;std::string order;bool hasVertices=true,hasFaces=true;uint32_t count=3;
            calls.selectVertices=[&](uint8_t lod)->std::function<uint32_t()>{check(lod==1);order+='v';if(!hasVertices)return {};return [&]{order+='c';return count;};};
            calls.selectFaces=[&](uint8_t lod){check(lod==1);order+='f';return hasFaces;};
            check(!bf::shouldCheckObjectCollision(0,true,calls)&&order.empty());check(!bf::shouldCheckObjectCollision(0x200,false,calls)&&order.empty());
            hasVertices=false;check(!bf::shouldCheckObjectCollision(0x200,true,calls)&&order=="v");
            order.clear();hasVertices=true;count=0;check(!bf::shouldCheckObjectCollision(0x200,true,calls)&&order=="vvc");
            order.clear();count=3;check(bf::shouldCheckObjectCollision(0x200,true,calls)&&order=="vvcf");
            order.clear();hasFaces=false;check(!bf::shouldCheckObjectCollision(0x200,true,calls)&&order=="vvcf");
        });
        test("collision response chain visits sibling subtrees before first child subtree",[&] {
            bf::ObjectNode root,a,b,aa,ba;root.firstChild=&a;a.parent=b.parent=&root;a.sibling=&b;a.firstChild=&aa;b.firstChild=&ba;aa.parent=&a;ba.parent=&b;
            bf::ResponseLink r,ar,br,aar,bar;r.owner=&root;ar.owner=&a;br.owner=&b;aar.owner=&aa;bar.owner=&ba;
            root.response=&r;a.response=&ar;b.response=&br;aa.response=&aar;ba.response=&bar;std::string visits;
            ar.shouldCheck=[&](auto& c){check(c.forceHighestLod);visits+='A';return true;};br.shouldCheck=[&](auto&){visits+='B';return true;};
            aar.shouldCheck=[&](auto&){visits+='a';return true;};bar.shouldCheck=[&](auto&){visits+='b';return true;};
            bf::CollisionTraversalContext context;check(r.getNext(context)==&ar&&!context.forceHighestLod&&visits=="ABba");
            check(ar.next==&br&&br.next==&bar&&bar.next==&aar&&aar.next==nullptr&&!aar.dirty);
            check(r.getNext(context)==&ar&&visits=="ABba");r.markDirty();
            for(auto link:{&r,&ar,&br,&aar,&bar})check(link->dirty&&!link->next);
            check(r.getNext(context)==&ar&&visits=="ABbaABba");
        });
        test("ineligible response does not prune descendants and nonroot never rebuilds",[&] {
            bf::ObjectNode root,child,leaf;root.firstChild=&child;child.parent=&root;child.firstChild=&leaf;leaf.parent=&child;
            bf::ResponseLink r,c,l;r.owner=&root;c.owner=&child;l.owner=&leaf;root.response=&r;child.response=&c;leaf.response=&l;
            c.shouldCheck=[](auto&){return false;};l.shouldCheck=[](auto&){return true;};bf::CollisionTraversalContext context;
            check(!c.getNext(context)&&c.dirty);check(r.getNext(context)==&l&&c.dirty&&!l.dirty);
            r.markDirty();leaf.response=nullptr;check(!r.getNext(context)&&!r.dirty);
        });
        test("collision traversal preserves observable forced LOD state changes",[&] {
            bf::ObjectNode root,a,b;root.firstChild=&a;a.parent=b.parent=&root;a.sibling=&b;bf::ResponseLink r,ar;r.owner=&root;ar.owner=&a;a.response=&ar;
            root.selectChild=[&](bool force){check(force);return &a;};
            ar.shouldCheck=[](auto& context){context.forceHighestLod=false;return false;};
            unsigned reads=0;b.selectChild=[&](bool force)->bf::ObjectNode*{check(!force);++reads;return nullptr;};
            bf::CollisionTraversalContext context;check(!r.getNext(context)&&reads==1&&!context.forceHighestLod);
        });
        test("collision chain rejects cycles and clears temporary traversal state",[&] {
            bf::ObjectNode root,child;root.firstChild=&child;child.parent=&root;child.sibling=&child;bf::ResponseLink r;r.owner=&root;bf::CollisionTraversalContext context;
            bool rejected=false;try{r.getNext(context);}catch(const std::exception&){rejected=true;}check(rejected&&r.dirty&&!context.forceHighestLod);
        });
        test("moving parent relocates real collision query and removes stale wall hit",[&] {
            auto d=collisionData();bf::ObjectNode parent,wall;parent.flags=bf::ObjectNode::rootFlag;parent.world=quarterTurn();parent.firstChild=&wall;
            wall.parent=&parent;wall.relative.columns[3]={2,3,4,1};wall.flags=bf::ObjectNode::poseDirty;parent.refreshGrid=[](auto&){};
            auto hit=[&](bf::V3 start,bf::V3 dir){return bf::queryCollisionMeshWorld(d,wall.worldTransform(),start,dir);};
            auto h=hit(bf::V3{14,23,27},bf::V3{0,0,2});check(h&&h->point.z==28);
            check(parent.setPhysicsPosition({10,20,38}));check(!hit(bf::V3{14,23,27},bf::V3{0,0,2}));
            auto moved=hit(bf::V3{14,23,35},bf::V3{0,0,2});check(moved&&moved->point.z==36&&moved->material==h->material);
        });
        test("soldier positional impulse reaches object graph and attached collision pose",[&] {
            bf::ObjectNode soldier,attached;soldier.flags=bf::ObjectNode::rootFlag;soldier.world.columns[3]={0,2,0,1};soldier.firstChild=&attached;
            attached.parent=&soldier;attached.flags=bf::ObjectNode::poseDirty;attached.relative.columns[3]={0,1,0,1};check(attached.worldPosition().y==3);
            unsigned refreshed=0;soldier.refreshGrid=[&](auto&){++refreshed;};bf::SoldierResponse response(1);
            response.accumulate({0,-1,0},{0,-1,0},{0,1,0},{1,0,0},{1,0,0},-.2f);
            auto out=response.solveRootSoldierImpulse(30);check(out.applied&&out.positionDelta.y>0);
            check(soldier.setPhysicsPosition(soldier.worldPosition()+out.positionDelta)&&refreshed==1);
            check(std::fabs(attached.worldPosition().y-(3+out.positionDelta.y))<1e-6f);
        });

        test("forced LOD chooses array zero without consulting visual selection",[&] {
            bf::ObjectNode owner,near,far;bf::ObjectLod lod;owner.lod=&lod;lod.children={&near,&far};
            unsigned calls=0;lod.relativeLevel=[&](const auto& node){check(&node==&owner);++calls;return 1;};
            bf::CollisionTraversalContext context;check(owner.child(context)==&far&&calls==1);
            context.forceHighestLod=true;check(owner.child(context)==&near&&calls==1);
            context.forceHighestLod=false;lod.relativeLevel=[](const auto&){return 2;};
            bool rejected=false;try{owner.child(context);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("LOD pose invalidation updates all array levels and their siblings",[&] {
            bf::ObjectNode root,lodNode,near,extra,far,ignored;root.flags=bf::ObjectNode::rootFlag;
            root.firstChild=&lodNode;lodNode.parent=&root;near.parent=extra.parent=far.parent=&lodNode;
            bf::ObjectLod lod;lodNode.lod=&lod;lod.children={&near,&far};near.sibling=&extra;lodNode.firstChild=&ignored;
            lod.relativeLevel=[](const auto&){check(false);return 0;};near.relative.columns[3]={1,0,0,1};far.relative.columns[3]={2,0,0,1};
            root.refreshGrid=[](auto&){};check(root.setPhysicsPosition({8,0,0}));
            for(auto p:{&near,&extra,&far})check((p->flags&(bf::ObjectNode::poseDirty|bf::ObjectNode::gridDirty))==(bf::ObjectNode::poseDirty|bf::ObjectNode::gridDirty));
            check(ignored.flags==0&&near.worldPosition().x==9&&far.worldPosition().x==10);
        });
        test("collision LOD search visits children before siblings and checks selector class",[&] {
            bf::ObjectNode owner,branch,nested,sibling;owner.firstChild=&branch;branch.firstChild=&nested;branch.sibling=&sibling;
            bf::ObjectLod n,s;nested.templateClass=sibling.templateClass=bf::lodObjectTemplateClass;nested.lod=&n;sibling.lod=&s;
            n.selectorClass=s.selectorClass=bf::distanceCompareLodSelectorClass;bf::CollisionTraversalContext context;
            check(bf::findCollisionLod(&owner,context)==&n);
            n.selectorClass=123;n.children={nullptr};n.relativeLevel=[](const auto&){return 0;};
            check(bf::findCollisionLod(&owner,context)==&s);check(!bf::findCollisionLod(nullptr,context));
        });
        test("player-control template stops its remaining siblings but not ancestor siblings",[&] {
            bf::ObjectNode owner,branch,control,hidden,outer;owner.firstChild=&branch;branch.firstChild=&control;branch.sibling=&outer;control.sibling=&hidden;
            control.templateClass=bf::playerControlTemplateClass;bf::ObjectLod h,o;hidden.lod=&h;outer.lod=&o;
            hidden.templateClass=outer.templateClass=bf::lodObjectTemplateClass;h.selectorClass=o.selectorClass=bf::distanceCompareLodSelectorClass;
            bf::CollisionTraversalContext context;check(bf::findCollisionLod(&owner,context)==&o);
            owner.firstChild=&control;check(!bf::findCollisionLod(&owner,context));
        });
        test("collision LOD search visits siblings after a proven LOD-free subtree",[&] {
            bf::ObjectNode owner,details,collision;
            bf::ObjectLod distance,comparison;bf::CollisionTraversalContext context;
            owner.firstChild=&details;details.sibling=&collision;
            details.templateClass=collision.templateClass=bf::lodObjectTemplateClass;
            details.lod=&distance;distance.selectorClass=bf::distanceLodSelectorClass;distance.childrenHaveNoLodObjects=true;
            collision.lod=&comparison;comparison.selectorClass=bf::distanceCompareLodSelectorClass;
            check(bf::findCollisionLod(&owner,context)==&comparison);
        });
        test("collision LOD malformed cycle is bounded",[&] {
            bf::ObjectNode owner,a;owner.firstChild=&a;a.sibling=&a;bf::CollisionTraversalContext context;
            bool rejected=false;try{bf::findCollisionLod(&owner,context);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("direct collision interfaces cache separately but select on every face read",[&] {
            std::vector<bf::CollisionMeshData> meshes={collisionData(),{}};uint32_t selection=0;
            bf::MeshCollisionBinding binding(meshes,selection);bf::ObjectNode owner;owner.geometry=&binding.geometry;
            owner.selectChild=[](bool)->bf::ObjectNode*{check(false);return nullptr;};bf::CollisionGeometryCache cache;cache.owner=&owner;
            bf::CollisionTraversalContext context;
            check(cache.getFaces(1,context)==&binding.faces&&selection==1&&!cache.faceDirty&&!cache.vertexDirty);
            check(cache.getVertices(0,context)==&binding.vertices&&selection==0);
            check(cache.getFaces(1,context)==&binding.faces&&selection==1);
            check(!binding.faces.query(matrix_identity_float4x4,bf::V3{1,0,0},bf::V3{-2,0,0},1)); // selected empty stays empty
            check(cache.getFaces(258,context)==&binding.faces&&selection==0); // low byte 2 falls back
        });
        test("collision null cache persists until explicit invalidation",[&] {
            bf::ObjectNode owner;bf::CollisionGeometryCache cache;cache.owner=&owner;bf::CollisionTraversalContext context;
            check(!cache.getFaces(0,context)&&!cache.vertexDirty&&!cache.faceDirty);
            std::vector<bf::CollisionMeshData> meshes={collisionData()};uint32_t selection=0;bf::MeshCollisionBinding binding(meshes,selection);
            owner.geometry=&binding.geometry;check(!cache.getFaces(0,context));cache.markDirty();
            check(cache.vertexDirty&&cache.faceDirty&&cache.vertices==nullptr);
            check(cache.getFaces(0,context)==&binding.faces&&cache.vertices==&binding.vertices);
            owner.geometry=nullptr;cache.markDirty();check(cache.vertices==&binding.vertices&&cache.faces==&binding.faces);
            check(!cache.getFaces(0,context)&&!cache.vertices&&!cache.faces);
        });
        test("registered geometry component is used only without direct geometry",[&] {
            bf::CollisionVertexInterface direct,registered;direct.lodCount=registered.lodCount=[]{return 0;};
            bf::CollisionFaceInterface directFaces,registeredFaces;bf::GeometryBinding d{&direct,&directFaces},g{&registered,&registeredFaces};
            bf::GeometryComponentBinding entry{&registered,&g};bf::ObjectNode owner;owner.registeredGeometry=&entry;
            bf::CollisionGeometryCache cache;cache.owner=&owner;bf::CollisionTraversalContext context;
            check(cache.getFaces(0,context)==&registeredFaces&&cache.vertices==&registered);
            owner.geometry=&d;cache.markDirty();check(cache.getFaces(0,context)==&directFaces&&cache.vertices==&direct);
            d.vertices=nullptr;d.faces=nullptr;cache.markDirty();check(!cache.getFaces(0,context)&&!cache.vertices);
        });
        test("vertex component interface need not expose face geometry",[&] {
            bf::CollisionVertexInterface vertex;vertex.lodCount=[]{return 0;};bf::GeometryComponentBinding entry{&vertex,nullptr};
            bf::ObjectNode owner;owner.registeredGeometry=&entry;bf::CollisionGeometryCache cache;cache.owner=&owner;bf::CollisionTraversalContext context;
            check(!cache.getFaces(0,context)&&cache.vertices==&vertex);
        });
        test("first-child LOD resolves highest geometry regardless of selector class",[&] {
            bf::ObjectNode owner,lodNode,near,far;owner.flags=0x01000000;owner.firstChild=&lodNode;
            bf::ObjectLod lod;lodNode.lod=&lod;lod.children={&near,&far};lod.selectorClass=123;lod.relativeLevel=[](const auto&){return 1;};
            std::vector<bf::CollisionMeshData> meshes={collisionData()};uint32_t selection=0;bf::MeshCollisionBinding binding(meshes,selection);near.geometry=&binding.geometry;
            bf::CollisionGeometryCache cache;cache.owner=&owner;bf::CollisionTraversalContext context;
            check(lodNode.child(context)==&far);check(cache.getFaces(0,context)==&binding.faces&&cache.vertices==&binding.vertices);
            check(!context.forceHighestLod&&lodNode.child(context)==&far);
        });
        test("nested collision LOD resolver traverses real graph fallback",[&] {
            bf::ObjectNode owner,branch,lodNode,shape;owner.flags=0x01000000;owner.firstChild=&branch;branch.firstChild=&lodNode;
            bf::ObjectLod lod;lodNode.templateClass=bf::lodObjectTemplateClass;lodNode.lod=&lod;lod.selectorClass=bf::distanceCompareLodSelectorClass;
            lod.children={&shape};lod.relativeLevel=[](const auto&){return 0;};
            std::vector<bf::CollisionMeshData> meshes={collisionData()};uint32_t selection=0;bf::MeshCollisionBinding binding(meshes,selection);shape.geometry=&binding.geometry;
            bf::CollisionGeometryCache cache;cache.owner=&owner;bf::CollisionTraversalContext context;
            check(cache.getFaces(0,context)==&binding.faces&&cache.vertices==&binding.vertices);
        });
        test("vertex lookup repeats child selection and leaves forced flag cleared",[&] {
            bf::ObjectNode owner,lodNode,shape;bf::ObjectLod lod;lodNode.lod=&lod;lod.children={&shape};
            bf::CollisionVertexInterface vertex;vertex.lodCount=[]{return 0;};bf::GeometryBinding geometry{&vertex,nullptr};shape.geometry=&geometry;
            unsigned reads=0;owner.selectChild=[&](bool force){check(force);++reads;return &lodNode;};
            bf::CollisionGeometryCache cache;cache.owner=&owner;bf::CollisionTraversalContext context;context.forceHighestLod=true;
            check(cache.getVertices(0,context)==&vertex&&reads==2&&!context.forceHighestLod);
            context.forceHighestLod=true;check(cache.getVertices(0,context)==&vertex&&reads==2&&context.forceHighestLod);
        });
        test("face fallback requires composite flag while vertex fallback does not",[&] {
            bf::ObjectNode owner,lodNode,shape;owner.firstChild=&lodNode;bf::ObjectLod lod;lodNode.lod=&lod;lod.children={&shape};
            bf::CollisionVertexInterface vertex;vertex.lodCount=[]{return 0;};bf::CollisionFaceInterface face;bf::GeometryBinding geometry{&vertex,&face};shape.geometry=&geometry;
            bf::CollisionGeometryCache cache;cache.owner=&owner;bf::CollisionTraversalContext context;
            check(!cache.getFaces(0,context)&&cache.vertices==&vertex);
            owner.flags=0x01000000;cache.markDirty();check(cache.getFaces(0,context)==&face);
        });
        test("present face geometry without collider does not search another LOD",[&] {
            bf::ObjectNode owner,first,shape,alternative,other;owner.flags=0x01000000;owner.firstChild=&first;first.sibling=&alternative;
            bf::ObjectLod a,b;first.lod=&a;alternative.lod=&b;alternative.templateClass=bf::lodObjectTemplateClass;
            a.children={&shape};b.children={&other};b.selectorClass=bf::distanceCompareLodSelectorClass;
            a.relativeLevel=[](const auto&){return 0;};b.relativeLevel=[](const auto&){return 0;};
            bf::CollisionVertexInterface vertex;vertex.lodCount=[]{return 0;};bf::CollisionFaceInterface face;
            bf::GeometryBinding withoutFace{&vertex,nullptr},withFace{&vertex,&face};shape.geometry=&withoutFace;other.geometry=&withFace;
            bf::CollisionGeometryCache cache;cache.owner=&owner;bf::CollisionTraversalContext context;
            check(!cache.getFaces(0,context)&&cache.vertices==&vertex);
        });
        test("missing first LOD vertex interface searches fallback before final selection",[&] {
            bf::ObjectNode owner,first,empty,alternative,shape;owner.firstChild=&first;first.sibling=&alternative;
            bf::ObjectLod a,b;first.lod=&a;alternative.lod=&b;alternative.templateClass=bf::lodObjectTemplateClass;
            a.children={&empty};b.children={&shape};a.relativeLevel=[](const auto&){return 0;};b.selectorClass=bf::distanceCompareLodSelectorClass;
            bf::GeometryBinding noVertices;empty.geometry=&noVertices;bf::CollisionVertexInterface vertex;unsigned selected=99;
            vertex.lodCount=[]{return 2;};vertex.setLod=[&](uint32_t index){selected=index;};bf::GeometryBinding geometry{&vertex,nullptr};shape.geometry=&geometry;
            bf::CollisionGeometryCache cache;cache.owner=&owner;bf::CollisionTraversalContext context;
            check(cache.getVertices(1,context)==&vertex&&selected==1&&!context.forceHighestLod);
        });
        test("cached face query observes selection changes made by another response",[&] {
            auto wall=collisionData();
            std::vector<bf::CollisionMeshData> meshes={wall,{}};uint32_t selection=0;bf::MeshCollisionBinding binding(meshes,selection);
            bf::ObjectNode one,two;one.geometry=two.geometry=&binding.geometry;bf::CollisionGeometryCache a,b;a.owner=&one;b.owner=&two;bf::CollisionTraversalContext context;
            auto face=a.getFaces(0,context);check(face&&face->query(matrix_identity_float4x4,bf::V3{1,0,0},bf::V3{-2,0,0},1));
            b.getVertices(1,context);check(!face->query(matrix_identity_float4x4,bf::V3{1,0,0},bf::V3{-2,0,0},1));
            check(a.getFaces(0,context)==face&&face->query(matrix_identity_float4x4,bf::V3{1,0,0},bf::V3{-2,0,0},1));
        });
        test("resolved eligibility performs all three vertex selections before face result",[&] {
            bf::CollisionVertexInterface vertex;std::string order;
            vertex.lodCount=[&]{order+='l';return 2;};vertex.setLod=[&](uint32_t index){check(index==1);order+='s';};
            vertex.vertexCount=[&]{order+='c';return 3;};bf::CollisionFaceInterface face;bf::GeometryBinding geometry{&vertex,&face};
            bf::ObjectNode owner;owner.flags=0x200;owner.geometry=&geometry;bf::CollisionGeometryCache cache;cache.owner=&owner;
            bf::CollisionTraversalContext context;auto calls=cache.eligibilityCalls(context);
            check(bf::shouldCheckObjectCollision(owner.flags,owner.geometry!=nullptr,calls)&&order=="lslscls");
        });
        test("forced LOD invalid data restores temporary state and keeps lookup dirty",[&] {
            bf::ObjectNode owner,lodNode;owner.firstChild=&lodNode;bf::ObjectLod lod;lodNode.lod=&lod;
            bf::CollisionGeometryCache cache;cache.owner=&owner;bf::CollisionTraversalContext context;context.forceHighestLod=true;
            bool rejected=false;try{cache.getVertices(0,context);}catch(const std::exception&){rejected=true;}
            check(rejected&&cache.vertexDirty&&!context.forceHighestLod);
        });
        test("mesh interface preserves tree cached matrix instead of supplied matrix",[&] {
            std::vector<bf::CollisionMeshData> meshes={collisionData()};uint32_t selection=0;
            bf::MeshCollisionBinding tree(meshes,selection,bf::MeshCollisionBinding::Kind::Tree);
            bool rejected=false;try{tree.faces.query(matrix_identity_float4x4,bf::V3{1,0,0},bf::V3{-2,0,0},1);}catch(const std::exception&){rejected=true;}check(rejected);
            bf::M4 world=matrix_identity_float4x4;world.columns[3]={8,0,0,1};tree.treeWorld=world;
            auto h=tree.faces.query(matrix_identity_float4x4,bf::V3{9,0,0},bf::V3{-2,0,0},1);check(h&&h->point.x==8);
        });
        test("geometry radius uses farthest origin corner rather than centered half diagonal",[&] {
            bf::GeometryBounds b;b.minimum={10,2,-12};b.maximum={13,4,-3};
            check(b.originRadius()==std::sqrt(329.0f));
            b.minimum={-3,-4,-12};b.maximum={1,2,2};check(b.originRadius()==13);
        });
        test("mesh decoders retain the original geometry box and skip separate tree billboard box",[&] {
            auto s=meshFixture(),t=treeFixture();Bytes box;for(float f:{-3.0f,-4.0f,-12.0f,1.0f,2.0f,2.0f})floatValue(box,f);
            std::copy(box.begin(),box.end(),s.begin()+8);std::copy(box.begin(),box.end(),t.begin()+12);
            Bytes billboard;for(unsigned i=0;i<6;++i)floatValue(billboard,1000);std::copy(billboard.begin(),billboard.end(),t.begin()+36);
            check(bf::decodeStandardMesh(s).bounds.originRadius()==13&&bf::decodeTreeMesh(t).bounds.originRadius()==13);
        });
        test("disabled object radius bypasses dirty cache without consuming it",[&] {
            bf::ObjectNode n;bf::CollisionTraversalContext c;n.flags=1|bf::ObjectNode::boundsDirty;
            check(n.boundingRadius(c)==0&&!n.cachedBoundingRadius&&(n.flags&bf::ObjectNode::boundsDirty));
            n.flags=0;bool rejected=false;try{n.boundingRadius(c);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("composite radius combines direct geometry and attached offsets in sibling order",[&] {
            bf::ObjectNode p,a,b;bf::GeometryBinding gp,ga,gb;bf::CollisionTraversalContext c;std::string order;
            p.geometry=&gp;a.geometry=&ga;b.geometry=&gb;p.firstChild=&a;a.sibling=&b;a.parent=b.parent=&p;
            p.cachedBoundingRadius=a.cachedBoundingRadius=b.cachedBoundingRadius=0;
            p.flags=a.flags=b.flags=bf::ObjectNode::boundsDirty;
            a.relative.columns[3]={3,4,0,1};b.relative.columns[3]={0,0,12,1};
            gp.radius=[&]{order+='p';return 20.0f;};ga.radius=[&]{order+='a';return 2.0f;};gb.radius=[&]{order+='b';return 9.0f;};
            check(p.boundingRadius(c)==21&&order=="pab"&&!(p.flags&bf::ObjectNode::boundsDirty));
            check((p.flags&0x200020)==0x200020);check(p.boundingRadius(c)==21&&order=="pab");
        });
        test("bounds dirtiness propagates upward once and does not enqueue position refresh",[&] {
            bf::ObjectNode p,a;p.firstChild=&a;a.parent=&p;p.cachedBoundingRadius=5;a.cachedBoundingRadius=2;
            unsigned refresh=0;p.refreshGrid=[&](auto&){++refresh;};a.updateCollisionFlags(bf::ObjectNode::boundsDirty);
            check((p.flags&bf::ObjectNode::boundsDirty)&&(a.flags&bf::ObjectNode::boundsDirty)&&refresh==0);
            p.updateCollisionFlags(0,bf::ObjectNode::boundsDirty);a.updateCollisionFlags(bf::ObjectNode::boundsDirty);
            check(!(p.flags&bf::ObjectNode::boundsDirty)); // Already dirty child does not propagate twice.
            a.updateCollisionFlags(0,bf::ObjectNode::boundsDirty);a.updateCollisionFlags(bf::ObjectNode::boundsDirty);
            check(p.flags&bf::ObjectNode::boundsDirty);
        });
        test("unchanged composite radius clears only bounds dirtiness",[&] {
            bf::ObjectNode n;bf::GeometryBinding g;n.geometry=&g;g.radius=[]{return 5.0f;};n.cachedBoundingRadius=5;n.flags=bf::ObjectNode::boundsDirty;
            bf::CollisionTraversalContext c;check(n.boundingRadius(c)==5&&n.flags==0);
            n.flags=bf::ObjectNode::boundsDirty;n.geometry=nullptr;check(n.boundingRadius(c)==0&&(n.flags&0x200020)==0x200020);
            n.updateCollisionFlags(0,0x600000);check(n.flags==0x20);
        });
        test("composite bounds use selected child and include disabled child offset",[&] {
            bf::ObjectNode p,a,b;bf::ObjectLod lod;bf::CollisionTraversalContext c;p.lod=&lod;lod.children={&a,&b};
            lod.relativeLevel=[](const auto&){return 1;};p.cachedBoundingRadius=0;a.cachedBoundingRadius=2;b.cachedBoundingRadius=7;
            a.parent=b.parent=&p;a.relative.columns[3]={3,0,0,1};b.relative.columns[3]={0,12,0,1};b.flags=1;
            p.flags=bf::ObjectNode::boundsDirty;check(p.boundingRadius(c)==12);
            p.updateCollisionFlags(bf::ObjectNode::boundsDirty);c.forceHighestLod=true;check(p.boundingRadius(c)==5);
        });
        test("bounds radius resolves absolute child relative position before reading child radius",[&] {
            bf::ObjectNode p,a;bf::CollisionTraversalContext c;p.firstChild=&a;a.parent=&p;p.cachedBoundingRadius=0;a.cachedBoundingRadius=1;
            p.flags=bf::ObjectNode::boundsDirty;p.world.columns[3]={10,0,0,1};a.flags=bf::ObjectNode::poseDirty|bf::ObjectNode::absoluteMode;
            a.world.columns[3]={13,4,0,1};check(p.boundingRadius(c)==6&&!(a.flags&bf::ObjectNode::poseDirty));
        });
        test("bounds reject missing geometry operation and malformed recursive graphs",[&] {
            bf::ObjectNode n;bf::GeometryBinding g;bf::CollisionTraversalContext c;n.geometry=&g;n.cachedBoundingRadius=0;n.flags=bf::ObjectNode::boundsDirty;
            bool rejected=false;try{n.boundingRadius(c);}catch(const std::exception&){rejected=true;}check(rejected&&(n.flags&bf::ObjectNode::boundsDirty));
            n.geometry=nullptr;n.firstChild=&n;rejected=false;try{n.boundingRadius(c);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("routing assigns all four cullers using collision and initial mover flags",[&] {
            RoutingFixture f;bf::ObjectNode n[4];bf::GridObject g[4];bf::GridUpdateEntry e[4];
            for(unsigned i=0;i<4;++i){n[i].flags=bf::ObjectNode::rootFlag|((i&1)?8:0)|((i&2)?0x200:0);n[i].world.columns[3]={0,2,0,1};g[i]={&n[i],[]{return 1.0f;}};e[i]={&g[i],0,0,i};f.routing.add(e[i]);check(e[i].handle&&bool(n[i].flags&bf::ObjectNode::quadMember)==bool(i&1));}
            check(f.binary.nodeCount()==1&&f.otherBinary.nodeCount()==1&&f.quad.totalMemberships()&&f.otherQuad.totalMemberships());
            bf::GridResults out;auto req=bf::collisionCandidateRequest({0,2,0},2,bf::V3{0,0,0},.03f,false);bf::queryCollisionSphereGrid(f.binary.root(),f.quad,*req,out);
            check(out==bf::GridResults({&g[2],&g[3]}));for(auto& entry:e)f.routing.remove(entry);
            for(auto& node:n)check(!(node.flags&bf::ObjectNode::quadMember));check(!f.binary.root()&&!f.otherBinary.root()&&!f.quad.totalMemberships()&&!f.otherQuad.totalMemberships());
        });
        test("late static additions route to quad while existing binary handles stay binary",[&] {
            RoutingFixture f;bf::ObjectNode a,b;a.flags=b.flags=bf::collisionCandidateFlags;a.world.columns[3]=b.world.columns[3]=simd::float4{0,2,0,1};
            bf::GridObject ga{&a,[]{return 1.0f;}},gb{&b,ga.radius};bf::GridUpdateEntry ea{&ga},eb{&gb};
            f.routing.add(ea);auto old=ea.handle;f.schedule.drain(f.routing.calls());f.routing.add(eb);
            check(!(a.flags&bf::ObjectNode::quadMember)&&(b.flags&bf::ObjectNode::quadMember));
            a.world.columns[3].x=20;f.routing.update(ea);check(ea.handle==old&&f.binary.root()->center.x==20);
            f.routing.remove(ea);f.routing.remove(eb);
        });
        test("only binary additions probe direct scale and nonunit scale invalidates bounds",[&] {
            RoutingFixture f;bf::ObjectNode p,n;bf::GeometryBinding g;n.parent=&p;n.geometry=&g;n.flags=bf::collisionCandidateFlags;
            n.world.columns[3]={0,2,0,1};p.cachedBoundingRadius=n.cachedBoundingRadius=99;std::string order;
            g.queryScale=[&]()->std::optional<bf::V3>{check(!(n.flags&bf::ObjectNode::quadMember));order+='s';return bf::V3{2,1,1};};
            g.radius=[&]{order+='g';return 4.0f;};bf::CollisionTraversalContext c;bf::GridObject go{&n,[&]{order+='r';return n.boundingRadius(c);}};bf::GridUpdateEntry e{&go};
            f.routing.add(e);check(order=="srg"&&f.binary.root()->radius==4&&(p.flags&bf::ObjectNode::boundsDirty));f.routing.remove(e);
            f.schedule.initialized=true;order.clear();f.routing.add(e);check(order=="r");f.routing.remove(e);
        });
        test("unit scale and absent scale interface preserve clean radius cache",[&] {
            for(bool present:{false,true}) {
                RoutingFixture f;bf::ObjectNode n;bf::GeometryBinding geometry;n.geometry=&geometry;n.cachedBoundingRadius=7;n.flags=bf::collisionCandidateFlags;
                geometry.queryScale=[&]()->std::optional<bf::V3>{return present?std::optional<bf::V3>(bf::V3{1,1,1}):std::nullopt;};
                geometry.radius=[]{check(false);return 0.0f;};bf::CollisionTraversalContext c;bf::GridObject g{&n,[&]{return n.boundingRadius(c);}};bf::GridUpdateEntry e{&g};
                f.routing.add(e);check(f.binary.root()->radius==7);f.routing.remove(e);
            }
        });
        test("routing copies pose and captures old handle before radius side effects",[&] {
            RoutingFixture f;bf::ObjectNode n;n.flags=bf::collisionCandidateFlags;n.world.columns[3]={1,2,3,1};
            bf::GridUpdateEntry e;bf::GridObject g{&n,[&]{n.world.columns[3].x=40;e.handle=123;return 2.0f;}};e.object=&g;
            f.routing.add(e);check(e.handle!=123&&f.binary.root()->center.x==1);auto old=e.handle;
            n.world.columns[3].x=5;f.routing.update(e);check(e.handle==old&&f.binary.root()->center.x==5);f.routing.remove(e);
        });
        test("quad unchanged sentinel restores captured handle and null replacement is retained",[&] {
            RoutingFixture f(true);bf::ObjectNode n;n.flags=bf::collisionCandidateFlags;n.world.columns[3]={0,2,0,1};
            bf::GridObject g{&n,[]{return 1.0f;}};bf::GridUpdateEntry e{&g};f.routing.add(e);auto old=e.handle;
            g.radius=[&]{e.handle=123;return 1.0f;};f.routing.update(e);check(e.handle==old);
            n.world.columns[3].y=0;f.routing.update(e);check(!e.handle&&!f.quad.totalMemberships()&&(n.flags&bf::ObjectNode::quadMember));
            f.routing.remove(e);check(n.flags&bf::ObjectNode::quadMember); // No handle means no flag clear.
        });
        test("object ID registration preserves first duplicate and erases by ID",[&] {
            RoutingFixture f;bf::ObjectNode a,b;a.flags=b.flags=bf::collisionCandidateFlags|8;bf::GridObject ga{&a,{}},gb{&b,{}};
            bf::GridUpdateEntry ea{&ga,0,0,42},eb{&gb,0,0,42};f.routing.registerObject(ea);f.routing.registerObject(eb);
            check(f.routing.collisionObjects.at(42)==&ea&&f.schedule.collisionMovers.at(42)==&ea&&!ea.handle&&f.schedule.queued.empty());
            f.routing.unregisterObject(eb);check(f.routing.collisionObjects.empty()&&f.schedule.collisionMovers.empty());
        });
        test("registered movers refresh without queue and registration keeps unsigned ordering",[&] {
            RoutingFixture f;bf::ObjectNode a,b;a.flags=b.flags=bf::collisionCandidateFlags|8|2;a.world.columns[3]=b.world.columns[3]=simd::float4{0,2,0,1};
            std::string reads;bf::GridObject ga{&a,[&]{reads+='a';return 1.0f;}},gb{&b,[&]{reads+='b';return 1.0f;}};
            bf::GridUpdateEntry ea{&ga,0,0,0xffffffff},eb{&gb,0,0,0};f.routing.registerObject(ea);f.routing.registerObject(eb);f.schedule.drain(f.routing.calls());
            check(reads=="ba"&&ea.handle&&eb.handle&&f.binary.nodeCount()==0);f.routing.unregisterObject(ea);f.routing.unregisterObject(eb);
            check(f.schedule.collisionMovers.empty()&&f.routing.collisionObjects.empty()&&!f.quad.totalMemberships());
        });
        test("queued original bounds and routing connect hierarchy movement to mesh collision",[&] {
            RoutingFixture f;bf::ObjectNode root,shape;bf::GeometryBinding geometry;bf::CollisionTraversalContext c;
            root.flags=bf::collisionCandidateFlags|0x800|bf::ObjectNode::boundsDirty;shape.flags=bf::ObjectNode::boundsDirty;
            root.cachedBoundingRadius=shape.cachedBoundingRadius=0;root.firstChild=&shape;shape.parent=&root;shape.geometry=&geometry;geometry.radius=[]{return 2.0f;};
            root.world.columns[3]={-10,2,0,1};shape.relative.columns[3]={1,0,0,1};shape.flags|=bf::ObjectNode::poseDirty;
            bf::GridObject g{&root,[&]{return root.boundingRadius(c);}};bf::GridUpdateEntry e{&g,0,0,7};
            root.refreshGrid=[&](auto&){f.schedule.refresh(e);};f.routing.registerObject(e);f.schedule.refresh(e);f.schedule.drain(f.routing.calls());
            check(f.binary.root()->radius==3&&!(root.flags&bf::ObjectNode::quadMember));root.setPhysicsPosition({10,2,0});f.schedule.drain(f.routing.calls());
            bf::GridResults out;auto req=bf::collisionCandidateRequest({11,2,0},1,bf::V3{0,0,0},.03f,false);bf::queryCollisionSphereGrid(f.binary.root(),f.quad,*req,out);
            check(out==bf::GridResults({&g})&&bf::queryCollisionMeshWorld(collisionData(),shape.worldTransform(),bf::V3{12,2,0},bf::V3{-2,0,0}));
            f.routing.unregisterObject(e);check(!f.binary.root()&&f.routing.collisionObjects.empty());
        });
        test("full flags preserve manager call order and old versus new collision class",[&] {
            bf::ObjectNode n;n.flags=bf::ObjectNode::rootFlag|0x800;std::string order;
            auto old=[&](char c){check(n.flags==(bf::ObjectNode::rootFlag|0x800));order+=c;};
            n.refreshGrid=[&](auto&){old('r');};n.flagCalls.addUpdate=[&](auto&){old('u');};
            n.flagCalls.addName=[&](auto&){old('n');};n.flagCalls.removeGrid=[&](auto&){old('-');};
            n.flagCalls.addGrid=[&](auto&){check((n.flags&0x9201)==0x9201);order+='+';};
            n.updateFlags(0x9201);check(order=="run-+");
            order.clear();n.updateFlags(0x9201);check(order.empty());
            n.refreshGrid=[&](auto&){order+='r';check(n.flags&1);};
            n.flagCalls.removeUpdate=[&](auto&){order+='u';check(n.flags&0x1000);};
            n.flagCalls.removeName=[&](auto&){order+='n';check(n.flags&0x8000);};
            n.flagCalls.removeGrid=[&](auto&){order+='-';check(n.flags&0x200);};
            n.flagCalls.addGrid=[&](auto&){order+='+';check(!(n.flags&0x9201));};
            n.updateFlags(0,0x9201);check(order=="run-+"&&n.flags==(bf::ObjectNode::rootFlag|0x800));
        });
        test("collision regroup uses live registration state and retains callback writes",[&] {
            bf::ObjectNode n;n.flags=bf::ObjectNode::rootFlag;std::string order;
            n.flagCalls.addUpdate=[&](auto&){order+='u';n.flags|=0x800|bf::ObjectNode::quadMember;};
            n.flagCalls.removeGrid=[&](auto&){order+='-';check(!(n.flags&0x200));n.updateCollisionFlags(0,bf::ObjectNode::quadMember);n.flags|=0x400;};
            n.flagCalls.addGrid=[&](auto&){order+='+';check((n.flags&0x1600)==0x1600&&!(n.flags&bf::ObjectNode::quadMember));};
            n.updateFlags(0x1200);check(order=="u-+"&&(n.flags&0x1e00)==0x1e00);
            n.flagCalls.addName=[&](auto&){order+='n';n.flags&=~0x800u;};order.clear();
            n.updateFlags(0x8000,0x200);check(order=="n"&&!(n.flags&0xa00));
        });
        test("disabled refresh uses root and mover snapshot before state changes",[&] {
            for(uint32_t initial:{0u,bf::ObjectNode::rootFlag,bf::ObjectNode::rootFlag|8u}) {
                bf::ObjectNode n;n.flags=initial;unsigned calls=0;
                n.refreshGrid=[&](auto&){++calls;check(n.flags==initial);};
                n.updateFlags(1);check(calls==unsigned(initial==bf::ObjectNode::rootFlag));
                n.refreshGrid=[&](auto&){++calls;check(n.flags&1);};n.updateFlags(0,1);
                check(calls==2*unsigned(initial==bf::ObjectNode::rootFlag)&&!(n.flags&1));
            }
        });
        test("grid registration uses parent pointer and stores flag after manager call",[&] {
            bf::ObjectNode root,child;child.parent=&root;child.flags=bf::ObjectNode::rootFlag;std::string order;
            root.flagCalls.addGrid=[&](auto&){check(!(root.flags&0x800));order+='+';};
            root.flagCalls.removeGrid=[&](auto&){check(root.flags&0x800);order+='-';};
            root.updateFlags(0x800);root.updateFlags(0x800);child.updateFlags(0x800);
            check(order=="+"&&(child.flags&0x800));root.updateFlags(0,0x800);child.updateFlags(0,0x800);check(order=="+-");
        });
        test("mover inheritance visits every LOD and siblings without changing grid membership",[&] {
            bf::ObjectNode root,a,b,c,ignored;bf::ObjectLod lod;root.lod=&lod;root.firstChild=&ignored;
            lod.children={&a,&c};a.sibling=&b;a.parent=b.parent=c.parent=&root;
            lod.relativeLevel=[](const auto&){check(false);return 0;};
            root.updateFlags(8);check(root.flags==0x28&&a.flags==0x30&&b.flags==0x30&&c.flags==0x30&&!ignored.flags);
            root.updateFlags(0,8);check(!root.flags&&!a.flags&&!b.flags&&!c.flags);
        });
        test("own mover keeps descendant inheritance when inherited mover clears",[&] {
            bf::ObjectNode root,child;root.firstChild=&child;child.parent=&root;
            root.updateFlags(8|0x10);check(root.flags==0x38&&child.flags==0x30);
            root.updateFlags(0,0x10);check(root.flags==0x28&&child.flags==0x30);
            root.updateFlags(0x10);root.updateFlags(0,8);check(root.flags==0x10&&!child.flags); // No invented re-add of bit 0x20.
        });
        test("combined grid dirty and mover transition refreshes before mover is stored",[&] {
            bf::ObjectNode root,child;root.firstChild=&child;child.parent=&root;unsigned calls=0;
            root.refreshGrid=[&](auto&){++calls;check(!root.flags);check(child.flags&bf::ObjectNode::gridDirty);check(!(child.flags&0x10));};
            root.updateFlags(bf::ObjectNode::gridDirty|8);check(calls==1&&(child.flags&0x30)==0x30);
            root.updateFlags(0,bf::ObjectNode::gridDirty);root.updateFlags(bf::ObjectNode::gridDirty);check(calls==1);
        });
        test("absolute mode transitions preserve world pose with rotated parent",[&] {
            bf::ObjectNode parent,child;parent.world=quarterTurn();child.parent=&parent;
            child.flags=bf::ObjectNode::absoluteMode;child.world.columns[3]={14,23,28,1};
            child.updateFlags(0,bf::ObjectNode::absoluteMode);
            check(!child.flags&&simd::length(child.relative.columns[3].xyz-bf::V3{2,3,4})<1e-6f);
            parent.world.columns[3].z+=10;child.flags|=bf::ObjectNode::poseDirty;
            child.updateFlags(bf::ObjectNode::absoluteMode);
            check(child.flags==bf::ObjectNode::absoluteMode&&simd::length(child.worldPosition()-bf::V3{14,23,38})<1e-6f);
            parent.flags=bf::ObjectNode::absoluteMode;parent.updateFlags(0,bf::ObjectNode::absoluteMode);check(parent.flags==bf::ObjectNode::absoluteMode);
        });
        test("overlapping flag masks retain two-stage base and composite behavior",[&] {
            bf::ObjectNode n;n.updateFlags(2,2);check(n.flags==0);
            n.flags=2;n.updateFlags(2,2);check(n.flags==2);
        });
        test("full flag operations require only executed external hooks",[&] {
            bf::ObjectNode n;n.updateFlags(0x40);check(n.flags==0x40);
            bool rejected=false;try{n.updateFlags(0x1000);}catch(const std::exception&){rejected=true;}check(rejected&&!(n.flags&0x1000));
            rejected=false;try{n.updateCollisionFlags(1);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("template initialization preserves all three original inverted gates",[&] {
            for(uint32_t f=0;f<16;++f) {
                bf::ObjectNode n;n.destroyed=true;unsigned reads=0,updates=0,registered=0;
                bf::ObjectTemplateFlags t{[&]{++reads;check(!n.destroyed);return f;},[&](auto set,auto clear){++updates;check(reads==3*updates&&set==0x20&&!clear);}};
                n.objectTemplate=&t;n.flagCalls.addGrid=[&](auto&){++registered;check(reads==2&&!(n.flags&0x800));};n.initFromTemplate();
                uint32_t expected=((f&4)?0:2)|((f&2)?0:0x800)|((f&8)?0:0x40);
                check(n.flags==expected&&reads==3&&updates==1&&registered==unsigned(!(f&2)));
                n.initFromTemplate();check(reads==6&&updates==2&&registered==unsigned(!(f&2))); // Flags do not re-register.
            }
        });
        test("template initialization rereads live binding after grid registration",[&] {
            bf::ObjectNode n;unsigned reads=0,newReads=0;std::string order;
            bf::ObjectTemplateFlags replacement{[&]{++newReads;order+='b';return 8;},[&](auto set,auto clear){check(set==0x20&&!clear);order+='u';}};
            bf::ObjectTemplateFlags original{[&]{++reads;order+='a';return 0;},[](auto,auto){check(false);}};
            n.objectTemplate=&original;n.flagCalls.addGrid=[&](auto&){order+='g';n.objectTemplate=&replacement;};
            n.initFromTemplate();check(order=="aagbu"&&reads==2&&newReads==1&&n.flags==0x802);
            n.objectTemplate=nullptr;n.destroyed=true;n.initFromTemplate();check(!n.destroyed&&n.flags==0x802);
        });
        test("template init only sets gates and preserves pre-existing flags",[&] {
            bf::ObjectNode n;n.flags=0x842;bf::ObjectTemplateFlags t{[]{return 14;},[](auto,auto){}};n.objectTemplate=&t;
            n.initFromTemplate();check(n.flags==0x842);
        });
        test("flag-bound routing handles disable reenable class switch and removal",[&] {
            for(bool mover:{false,true}) {
                RoutingFixture f;bf::ObjectNode n;n.flags=bf::ObjectNode::rootFlag|2|0x200|(mover?8:0);n.world.columns[3]={0,2,0,1};
                bf::GridObject g{&n,[]{return 2.0f;}};bf::GridUpdateEntry e{&g,0,0,17};f.routing.bindFlagRouting(e);
                n.updateFlags(0x800);check(f.routing.collisionObjects.at(17)==&e&&!e.handle&&f.schedule.queued.empty());
                n.setPhysicsPosition({1,2,0});f.schedule.drain(f.routing.calls());check(e.handle);
                n.updateFlags(1);check(bool(f.schedule.queued.size())==!mover);f.schedule.drain(f.routing.calls());check(!e.handle);
                n.updateFlags(0,1);f.schedule.drain(f.routing.calls());check(e.handle&&(n.flags&bf::ObjectNode::quadMember));
                n.updateFlags(0,0x200);check(!e.handle&&f.routing.collisionObjects.empty()&&f.routing.otherObjects.at(17)==&e);
                check(f.schedule.collisionMovers.empty()&&f.schedule.otherMovers.size()==size_t(mover));
                n.setPhysicsPosition({12,2,0});f.schedule.drain(f.routing.calls());check(e.handle&&!f.quad.totalMemberships()&&f.otherQuad.totalMemberships());
                n.updateFlags(0,0x800);check(!e.handle&&f.routing.otherObjects.empty()&&f.schedule.otherMovers.empty()&&!f.otherQuad.totalMemberships());
            }
        });
        test("simultaneous mover and grid flags register using pre-store mover state",[&] {
            RoutingFixture f;bf::ObjectNode n;n.flags=bf::ObjectNode::rootFlag;
            bf::GridObject g{&n,{}};bf::GridUpdateEntry e{&g,0,0,9};f.routing.bindFlagRouting(e);
            n.updateFlags(0xa08);check(n.flags==(bf::ObjectNode::rootFlag|0xa28));
            check(f.routing.collisionObjects.at(9)==&e&&f.schedule.collisionMovers.empty());
            n.updateFlags(0,0x800);check(f.routing.collisionObjects.empty());
        });
        test("flag binding preserves other hooks and detects changed entry ownership",[&] {
            RoutingFixture f;bf::ObjectNode n,wrong;unsigned updates=0;n.flagCalls.addUpdate=[&](auto&){++updates;};
            bf::GridObject g{&n,{}};bf::GridUpdateEntry e{&g};f.routing.bindFlagRouting(e);n.updateFlags(0x1000);check(updates==1);
            g.owner=&wrong;bool rejected=false;try{n.updateFlags(0x800);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("binary sphere query preserves stored bounds inclusive ties and child order",[&] {
            bf::ObjectNode a,b;a.world.columns[3]={100,100,100,1};b.world=a.world;
            bf::GridObject ga{&a,[]{check(false);return 0.0f;}},gb{&b,ga.radius};
            bf::BinSphereNode left{{-2,0,0},1,&ga},right{{2,0,0},1,&gb},root{{0,0,0},3,nullptr,{&left,&right}};
            bf::GridResults out{&gb};std::string order;
            bf::queryBinSphere(&root,{0,0,0},1,out,[&](auto& g){order+=&g==&ga?'a':'b';return true;});
            check(out==bf::GridResults({&gb,&ga,&gb})&&order=="ab");
            out.clear();order.clear();bf::queryBinSphere(&root,{0,0,0},.99f,out,[&](auto&){order+='x';return true;});
            check(out.empty()&&order.empty());
        });
        test("binary sphere rejects malformed topology and prunes unvisited branches",[&] {
            bf::BinSphereNode cycle{{0,0,0},1};cycle.children[0]=cycle.children[1]=&cycle;bf::GridResults out;
            bf::queryBinSphere(&cycle,{100,0,0},1,out);check(out.empty());
            bool rejected=false;try{bf::queryBinSphere(&cycle,{0,0,0},1,out);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("binary creation stores zero-height bounds without reading live object",[&] {
            bf::BinSphereGrid grid;bf::ObjectNode n;bf::GridObject g{&n,[]{check(false);return 0.0f;}};
            grid.optimize();check(!grid.root()&&grid.nodeCount()==0);
            auto h=grid.create(g,{3,0,4},2);check(h&&grid.nodeCount()==1&&grid.root()->object==&g);
            bf::GridResults out;bf::queryBinSphere(grid.root(),{3,0,4},0,out);check(out==bf::GridResults({&g}));
            grid.optimize();check(!grid.mutationsDisabled);grid.destroy(h);grid.destroy(nullptr);check(!grid.root());
        });
        test("binary merged sphere preserves radius association and unequal-radius center",[&] {
            bf::BinSphereGrid grid;bf::ObjectNode n[2];bf::GridObject g[2]={{&n[0],{}},{&n[1],{}}};
            grid.create(g[0],{0,0,0},1);grid.create(g[1],{10,0,0},3);
            check(grid.nodeCount()==3&&grid.root()->center.x==6&&grid.root()->radius==7);
        });
        test("binary containment copies the larger sphere on either side",[&] {
            for(bool reversed:{false,true}) {
                bf::BinSphereGrid grid;bf::ObjectNode n[2];bf::GridObject g[2]={{&n[0],{}},{&n[1],{}}};
                grid.create(g[0],reversed?bf::V3{1,2,3}:bf::V3{2,2,3},reversed?5:1);
                grid.create(g[1],reversed?bf::V3{2,2,3}:bf::V3{1,2,3},reversed?1:5);
                check(grid.root()->center.x==1&&grid.root()->center.y==2&&grid.root()->center.z==3&&grid.root()->radius==5);
            }
        });
        test("binary tiny separation uses exact recovered threshold",[&] {
            bf::ObjectNode n[2];bf::GridObject g[2]={{&n[0],{}},{&n[1],{}}};
            bf::BinSphereGrid tiny;tiny.create(g[0],{0,0,0},0);tiny.create(g[1],{0x1p-24f,0,0},0);
            check(tiny.root()->center.x==0&&tiny.root()->radius==0);
            bf::BinSphereGrid boundary;boundary.create(g[0],{0,0,0},0);boundary.create(g[1],{0x1p-23f,0,0},0);
            check(boundary.root()->center.x==0x1p-24f&&boundary.root()->radius==0x1p-24f);
        });
        test("binary insertion ties select right and ignore child radii",[&] {
            bf::BinSphereGrid grid;bf::ObjectNode n[3];bf::GridObject g[3]={{&n[0],{}},{&n[1],{}},{&n[2],{}}};
            grid.create(g[0],{-10,0,0},100);grid.create(g[1],{10,0,0},1);grid.create(g[2],{0,0,0},1);
            check(grid.root()->children[0]->object==&g[0]);
            check(grid.root()->children[1]->children[0]->object==&g[1]&&grid.root()->children[1]->children[1]->object==&g[2]);
        });
        test("binary unchanged-position update reinserts the same handle",[&] {
            bf::BinSphereGrid grid;bf::ObjectNode n[3];bf::GridObject g[3]={{&n[0],{}},{&n[1],{}},{&n[2],{}}};
            grid.create(g[0],{-10,0,0},1);auto b=grid.create(g[1],{10,0,0},1);grid.create(g[2],{0,0,0},1);
            check(grid.update(b,{10,0,0},1)==b&&grid.nodeCount()==5);
            bf::GridResults out;bf::queryBinSphere(grid.root(),{0,0,0},100,out);check(out==bf::GridResults({&g[0],&g[2],&g[1]}));
            grid.destroy(b);check(grid.nodeCount()==3);
        });
        test("binary updates store negative radius and never substitute live bounds",[&] {
            bf::BinSphereGrid grid;bf::ObjectNode n;bf::GridObject g{&n,[]{check(false);return 123.0f;}};
            auto h=grid.create(g,{1,2,3},5);n.world.columns[3]={40,50,60,1};
            check(grid.root()->center.x==1&&grid.root()->radius==5);
            check(grid.update(h,{7,8,9},-1)==h&&grid.root()->center.x==7&&grid.root()->radius==-1);
        });
        test("binary removals collapse parents and shrink all affected ancestors",[&] {
            bf::BinSphereGrid grid;bf::ObjectNode n[4];bf::GridObject g[4];bf::BinSphereGrid::Handle h[4];
            for(unsigned i=0;i<4;++i){g[i].owner=&n[i];h[i]=grid.create(g[i],{10.0f*i,0,0},1);}
            check(grid.root()->radius==16);grid.destroy(h[3]);check(grid.nodeCount()==5&&grid.root()->center.x==10&&grid.root()->radius==11);
            grid.destroy(h[0]);check(grid.nodeCount()==3&&grid.root()->center.x==15&&grid.root()->radius==6);
            grid.destroy(h[2]);check(grid.root()->object==&g[1]&&grid.nodeCount()==1);grid.destroy(h[1]);check(!grid.root()&&grid.nodeCount()==0);
        });
        test("binary optimizer retains original iteration bound on equal-position triples",[&] {
            bf::BinSphereGrid grid;bf::ObjectNode n[3];bf::GridObject g[3];bf::BinSphereGrid::Handle h[3];
            for(unsigned i=0;i<3;++i){g[i].owner=&n[i];h[i]=grid.create(g[i],{0,0,0},1);}
            // Four moves (iterations 0..weight), traced at 0x19ea28: abc -> bca -> cab -> abc -> bca.
            grid.optimize();bf::GridResults out;bf::queryBinSphere(grid.root(),{0,0,0},1,out);
            check(out==bf::GridResults({&g[1],&g[2],&g[0]})&&grid.nodeCount()==5);
            for(auto handle:h)grid.destroy(handle);check(!grid.root());
        });
        test("binary optimizer uses ANDC for three versus four leaves",[&] {
            bf::BinSphereGrid grid;bf::ObjectNode n[7];bf::GridObject g[7];float x[7]={0,100,-10,110,-11,111,109};
            for(unsigned i=0;i<7;++i){g[i].owner=&n[i];grid.create(g[i],{x[i],0,0},1);}
            // Initial ((a,(c,e)),(b,((d,g),f))). 4 & ~3 == 4, so this must
            // rebalance despite being within a conventional two-to-one ratio.
            // Eight root moves, then child recursion, give ((d,f),(g,b)),((c,e),a).
            grid.optimize();bf::GridResults out;bf::queryBinSphere(grid.root(),{50,0,0},100,out);
            check(out==bf::GridResults({&g[3],&g[5],&g[6],&g[1],&g[2],&g[4],&g[0]})&&grid.nodeCount()==13);
        });
        test("binary mutation gate suppresses writes but allows optimize and clear",[&] {
            bf::BinSphereGrid grid;bf::ObjectNode n[3];bf::GridObject g[3];bf::BinSphereGrid::Handle h[3];
            for(unsigned i=0;i<3;++i){g[i].owner=&n[i];h[i]=grid.create(g[i],{0,0,0},1);}
            grid.mutationsDisabled=true;check(!grid.create(g[0],{1,2,3},1)&&!grid.update(h[0],{9,8,7},1));
            grid.destroy(h[0]);grid.optimize();bf::GridResults out;bf::queryBinSphere(grid.root(),{0,0,0},1,out);
            check(out==bf::GridResults({&g[1],&g[2],&g[0]})&&grid.mutationsDisabled);
            grid.clear();check(!grid.root()&&grid.nodeCount()==0&&grid.mutationsDisabled);
            grid.mutationsDisabled=false;check(grid.create(g[0],{0,0,0},1));
        });
        test("binary optimization and relocation preserve independent sphere candidates",[&] {
            bf::BinSphereGrid grid;bf::ObjectNode n[64];bf::GridObject g[64];bf::BinSphereGrid::Handle h[64];bf::V3 p[64];float r[64];
            for(unsigned i=0;i<64;++i){g[i].owner=&n[i];p[i]={float((i*17)%71)-35,float(i%5),float((i*23)%67)-33};r[i]=.25f+float(i%7);h[i]=grid.create(g[i],p[i],r[i]);}
            for(unsigned stage=0;stage<4;++stage) {
                if(stage==1||stage==3)grid.optimize();
                if(stage==2)for(unsigned i=0;i<64;++i){p[i]+=bf::V3{float(i%3),2,-3};check(grid.update(h[i],p[i],r[i])==h[i]);}
                for(unsigned q=0;q<100;++q) {
                    bf::V3 point={float((q*13)%79)-39,float(q%9),float((q*29)%73)-36};bf::GridResults out;
                    bf::queryBinSphere(grid.root(),point,6.25f,out);size_t expected=0;
                    for(unsigned i=0;i<64;++i){double x=double(p[i].x)-point.x,y=double(p[i].y)-point.y,z=double(p[i].z)-point.z,sum=double(r[i])+6.25;
                        bool hit=x*x+y*y+z*z<=sum*sum;expected+=hit;check(std::count(out.begin(),out.end(),&g[i])==int(hit));}
                    check(out.size()==expected);
                }
            }
            for(unsigned i=0;i<64;++i)grid.destroy(h[(i*17)%64]);check(!grid.root()&&grid.nodeCount()==0);
        });
        test("first world collision optimizes constructed binary grid before responses",[&] {
            bf::BinSphereGrid binary;bf::QuadSphereGrid quad(bf::V3{0,0,0},5,8);bf::GridUpdateSchedule schedule(false);
            bf::ObjectNode n[3];bf::GridObject g[3];bf::GridUpdateEntry entries[3];
            for(unsigned i=0;i<3;++i){n[i].flags=bf::collisionCandidateFlags|0x800;g[i]={&n[i],[]{return 1.0f;}};entries[i]={&g[i],0,0};schedule.refresh(entries[i]);}
            unsigned optimizations=0;bf::GridUpdateCalls c;c.clearFlags=[](auto&,uint32_t){};
            c.add=[&](auto& e){e.handle=reinterpret_cast<uintptr_t>(binary.create(*e.object,e.object->owner->worldPosition(),e.object->radius()));};
            c.optimizeBinary=[&]{check(schedule.initialized);++optimizations;binary.optimize();};uint32_t stamp=0;
            auto response=[&](float){check(stamp&&schedule.queued.empty());auto request=bf::collisionCandidateRequest({0,0,0},1,bf::V3{0,0,0},1.0f/30,false);
                bf::GridResults out;bf::queryCollisionSphereGrid(binary.root(),quad,*request,out);check(out==bf::GridResults({&g[1],&g[2],&g[0]}));};
            bf::runWorldCollisionPhase(schedule,c,stamp,1.0f/30,response);bf::runWorldCollisionPhase(schedule,c,stamp,1.0f/30,response);check(optimizations==1&&stamp==2);
        });
        test("quad zero height and outside root creation preserve empty membership counts",[&] {
            bf::QuadSphereGrid grid(bf::V3{0,500,0},5,8);bf::ObjectNode n;bf::GridObject g{&n,[]{return 1.0f;}};
            check(!grid.create(g,{0,0,0},1)&&!grid.create(g,{0,-0.0f,0},1));
            check(!grid.create(g,{100,1,0},1)&&grid.totalMemberships()==0);
            // Root radius is extent + 2, and its XZ boundary is inclusive.
            bf::QuadSphereGrid leaf(bf::V3{0,0,0},10,8);auto h=leaf.create(g,{11,1,0},1);
            check(h&&leaf.totalMemberships()==1);leaf.destroy(h);check(leaf.totalMemberships()==0);
        });
        test("large sparse quad worlds accept and retire objects in distant quadrants",[&] {
            bf::QuadSphereGrid grid(bf::V3{4096,0,4096},4,8192);
            bf::ObjectNode a,b;
            a.world.columns[3]={30,1,40,1};b.world.columns[3]={8000,1,8100,1};
            bf::GridObject first{&a,[]{return 1.f;}},second{&b,[]{return 1.f;}};
            auto distant=grid.create(second,b.worldPosition(),1);
            for(int i=0;i<2;++i){
                auto near=grid.create(first,a.worldPosition(),1);
                bf::GridResults out;grid.query(a.worldPosition(),2,out);
                check(near&&out==bf::GridResults{&first});grid.destroy(near);
            }
            bf::GridResults out;grid.query(b.worldPosition(),2,out);
            check(distant&&out==bf::GridResults{&second});grid.destroy(distant);
            check(!grid.totalMemberships());
        });
        test("quad emits newest cell members before children in original quadrant order",[&] {
            bf::QuadSphereGrid grid(bf::V3{0,0,0},5,8);bf::ObjectNode n[6];bf::GridObject g[6];
            bf::V3 pos[6]={{-3.5f,1,-3.5f},{3.5f,1,-3.5f},{3.5f,1,3.5f},{-3.5f,1,3.5f},{0,1,0},{0,1,0}};
            for(unsigned i=0;i<6;++i){n[i].world.columns[3].xyz=pos[i];g[i]={&n[i],[i]{return i<4?.1f:10.0f;}};check(grid.create(g[i],pos[i],g[i].radius()));}
            bf::GridResults out;grid.query({0,1,0},20,out);
            check(out==bf::GridResults({&g[5],&g[4],&g[0],&g[1],&g[2],&g[3]}));
        });
        test("quad overlapping memberships are visited once and removal clears ancestor counts",[&] {
            bf::QuadSphereGrid grid(bf::V3{0,0,0},5,8);bf::ObjectNode n;n.world.columns[3]={0,1,0,1};
            unsigned reads=0;bf::GridObject g{&n,[&]{++reads;return 1.0f;}};auto h=grid.create(g,n.worldPosition(),1);
            check(h&&grid.membershipCount(h)==4&&grid.totalMemberships()==4);
            bf::GridResults out;unsigned predicates=0;grid.query({0,1,0},2,out,[&](auto&){++predicates;return true;});
            check(out==bf::GridResults({&g})&&reads==1&&predicates==1);
            grid.destroy(h);check(grid.totalMemberships()==0);out.clear();grid.query({0,1,0},20,out);check(out.empty());
        });
        test("quad predicate rejection stamps before live bounds and survives append",[&] {
            bf::QuadSphereGrid grid(bf::V3{0,0,0},5,8);bf::ObjectNode n;n.world.columns[3]={0,1,0,1};
            unsigned reads=0;bf::GridObject g{&n,[&]{++reads;return 1.0f;}};check(grid.create(g,n.worldPosition(),1));
            bf::GridResults out;unsigned rejected=0;grid.query({0,1,0},2,out,[&](auto&){++rejected;return false;});
            grid.appendQuery({0,1,0},2,out);check(out.empty()&&reads==0&&rejected==1);
            grid.clearQuery();grid.appendQuery({0,1,0},2,out);check(out==bf::GridResults({&g})&&reads==1);
            grid.query({0,1,0},2,out);check(out==bf::GridResults({&g,&g})); // query itself never clears output.
        });
        test("quad exact sphere boundary is strict and rejected distances share append stamp",[&] {
            bf::QuadSphereGrid grid(bf::V3{0,0,0},10,8);bf::ObjectNode n;n.world.columns[3]={2,1,0,1};
            bf::GridObject g{&n,[]{return 1.0f;}};check(grid.create(g,n.worldPosition(),1));bf::GridResults out;
            grid.query({0,1,0},1,out);check(out.empty());grid.appendQuery({2,1,0},1,out);check(out.empty());
            grid.clearQuery();grid.appendQuery({2,1,0},1,out);check(out==bf::GridResults({&g}));
        });
        test("quad exact test reads live pose and radius while memberships stay cached",[&] {
            bf::QuadSphereGrid grid(bf::V3{0,0,0},10,8);bf::ObjectNode n;n.world.columns[3]={2,1,0,1};float radius=1;
            bf::GridObject g{&n,[&]{return radius;}};auto h=grid.create(g,n.worldPosition(),radius);bf::GridResults out;
            grid.query({0,1,0},1,out);check(out.empty());n.world.columns[3].x=1.5f;
            auto update=grid.update(h,{100,1,0},50);check(update.unchanged&&update.handle==h);
            grid.query({0,1,0},1,out);check(out==bf::GridResults({&g}));out.clear();radius=.5f;
            grid.query({0,1,0},1,out);check(out.empty());
        });
        test("quad update threshold uses live three dimensional movement and conditional radius read",[&] {
            bf::QuadSphereGrid grid(bf::V3{0,0,0},5,8);bf::ObjectNode n;n.world.columns[3]={0,1,0,1};unsigned reads=0;
            bf::GridObject g{&n,[&]{++reads;return 1.0f;}};auto h=grid.create(g,n.worldPosition(),1);
            n.world.columns[3].y=1.5f;auto same=grid.update(h,{100,9,0},-1);check(same.unchanged&&reads==0);
            n.world.columns[3].y=2;auto moved=grid.update(h,{0,2,0},-1);check(!moved.unchanged&&moved.handle&&reads==1);
            n.world.columns[3].y=3;auto removed=grid.update(moved.handle,{0,0,0},1);
            check(!removed.unchanged&&!removed.handle&&reads==1&&grid.totalMemberships()==0);
        });
        test("quad replacement entry resets stamp and membership order",[&] {
            bf::QuadSphereGrid grid(bf::V3{0,0,0},10,8);bf::ObjectNode a,b;a.world.columns[3]=b.world.columns[3]={0,1,0,1};
            bf::GridObject ga{&a,[]{return 1.0f;}},gb{&b,ga.radius};auto h=grid.create(ga,a.worldPosition(),1);check(grid.create(gb,b.worldPosition(),1));
            bf::GridResults out;grid.query({0,1,0},5,out);check(out==bf::GridResults({&gb,&ga}));
            a.world.columns[3].x=1;auto moved=grid.update(h,a.worldPosition(),1);check(!moved.unchanged&&moved.handle);
            grid.appendQuery({0,1,0},5,out);check(out==bf::GridResults({&gb,&ga,&ga}));
            out.clear();grid.query({0,1,0},5,out);check(out==bf::GridResults({&ga,&gb}));
        });
        test("manager sphere query clears output keeps bin before quad and checks all root flags",[&] {
            bf::QuadSphereGrid grid(bf::V3{0,0,0},10,8);bf::ObjectNode a,b;a.flags=bf::collisionCandidateFlags;b.flags=0x200;
            a.world.columns[3]=b.world.columns[3]={0,1,0,1};bf::GridObject ga{&a,[]{return 1.0f;}},gb{&b,ga.radius};
            check(grid.create(ga,a.worldPosition(),1)&&grid.create(gb,b.worldPosition(),1));bf::BinSphereNode binary{{0,1,0},1,&ga};
            auto request=bf::collisionCandidateRequest({0,1,0},1,bf::V3{0,0,0},1.0f/30,false);bf::GridResults out{&gb};
            bf::queryCollisionSphereGrid(&binary,grid,*request,out);check(out==bf::GridResults({&ga,&ga})); // no dedup between cullers
            b.flags|=bf::ObjectNode::rootFlag;bf::queryCollisionSphereGrid(&binary,grid,*request,out);check(out==bf::GridResults({&ga,&gb,&ga}));
        });
        test("grid rejects unsupported manager branches and invalid native lifecycle",[&] {
            bf::QuadSphereGrid grid(bf::V3{0,0,0},10,8);bf::GridResults out;auto request=bf::collisionCandidateRequest({0,1,0},1,bf::V3{0,0,0},1,true);
            bool rejected=false;try{bf::queryCollisionSphereGrid(nullptr,grid,*request,out);}catch(const std::exception&){rejected=true;}check(rejected);
            request->kind=bf::CollisionCandidateRequest::Kind::Sphere;request->requiredFlags=0x200;
            rejected=false;try{bf::queryCollisionSphereGrid(nullptr,grid,*request,out);}catch(const std::exception&){rejected=true;}check(rejected);
            rejected=false;try{grid.destroy(nullptr);}catch(const std::exception&){rejected=true;}check(rejected);
            rejected=false;try{bf::QuadSphereGrid invalid(bf::V3{0,0,0},0,8);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("deferred pose refresh relocates lookup and attached wall together",[&] {
            bf::QuadSphereGrid grid(bf::V3{0,0,0},2,64);bf::ObjectNode owner,wall;owner.flags=bf::collisionCandidateFlags;
            owner.world.columns[3]={-20,2,-20,1};owner.firstChild=&wall;wall.parent=&owner;wall.flags=bf::ObjectNode::poseDirty;
            bf::GridObject g{&owner,[]{return 2.0f;}};auto h=grid.create(g,owner.worldPosition(),2);check(h);std::vector<bf::ObjectNode*> pending;
            owner.refreshGrid=[&](auto& node){pending.push_back(&node);};auto mesh=collisionData();
            auto probe=[&](bf::V3 center){bf::GridResults results;auto request=bf::collisionCandidateRequest(center,1,bf::V3{0,0,0},1.0f/30,false);bf::queryCollisionSphereGrid(nullptr,grid,*request,results);
                if(results.empty())return false;check(results==bf::GridResults({&g}));return bool(bf::queryCollisionMeshWorld(mesh,wall.worldTransform(),center+bf::V3{1,0,0},bf::V3{-2,0,0}));};
            check(probe(bf::V3{-20,2,-20}));check(owner.setPhysicsPosition({20,2,20})&&pending==std::vector<bf::ObjectNode*>({&owner}));
            check(!probe(bf::V3{-20,2,-20})&&!probe(bf::V3{20,2,20})); // Pose is live, but spatial relocation is deferred.
            // Explicit fixture phase; the full ObjectManager drain schedule is not claimed.
            owner.updatePoseFlags(0,bf::ObjectNode::gridDirty);auto updated=grid.update(h,owner.worldPosition(),g.radius());h=updated.handle;
            check(h&&!updated.unchanged);pending.clear();check(!probe(bf::V3{-20,2,-20})&&probe(bf::V3{20,2,20}));grid.destroy(h);
        });
        test("queued grid drain preserves request order skips null and coalesces cleared dirtiness",[&] {
            bf::ObjectNode a,b;a.flags=b.flags=bf::collisionCandidateFlags|0x800|bf::ObjectNode::gridDirty;
            bf::GridObject ga{&a,{}},gb{&b,{}};bf::GridUpdateEntry ea{&ga,7,11},eb{&gb,0,12};bf::GridUpdateSchedule schedule(true);
            schedule.queued={&ea,nullptr,&eb,&ea};std::string events;
            bf::GridUpdateCalls c;c.clearFlags=[&](auto& e,uint32_t mask){check(mask==0x600000);events+='c';e.object->owner->flags&=~mask;};
            c.update=[&](auto& e){check(&e==&ea);events+='u';};c.add=[&](auto& e){check(&e==&eb);events+='a';e.handle=8;};
            c.updateAI=[&](uintptr_t id){events+=id==11?'1':'2';};schedule.drain(c);
            check(events=="cu1ca2"&&schedule.queued.empty()&&eb.handle==8);
        });
        test("queued grid eligibility removes stale handles without clearing flags",[&] {
            bf::ObjectNode nodes[4];bf::GridObject objects[4];bf::GridUpdateEntry entries[4];bf::GridUpdateSchedule schedule(true);
            uint32_t flags[4]={bf::collisionCandidateFlags,bf::collisionCandidateFlags|0x801,0xa00,bf::collisionCandidateFlags|0x800};
            for(unsigned i=0;i<4;++i){nodes[i].flags=flags[i];objects[i].owner=&nodes[i];entries[i]={&objects[i],i<3?1u:0u,0};schedule.refresh(entries[i]);}
            unsigned removed=0,added=0;bf::GridUpdateCalls c;c.remove=[&](auto& e){++removed;e.handle=0;};
            c.clearFlags=[](auto&,uint32_t){};c.add=[&](auto&){++added;};schedule.drain(c);check(removed==3&&added==1);
            for(unsigned i=0;i<4;++i)check(nodes[i].flags==flags[i]);
        });
        test("grid drain chooses add or update using handle captured before clear callback",[&] {
            bf::ObjectNode n;n.flags=bf::collisionCandidateFlags|0x800|bf::ObjectNode::gridDirty;bf::GridObject g{&n,{}};
            bf::GridUpdateEntry e{&g,1,0};bf::GridUpdateSchedule s(true);s.refresh(e);bool updated=false;
            bf::GridUpdateCalls c;c.clearFlags=[](auto& e,uint32_t){e.handle=0;};c.update=[&](auto&){updated=true;};s.drain(c);check(updated);
        });
        test("grid first drain sets initialized before optimize then clears queue before maps",[&] {
            bf::GridUpdateSchedule s(false);s.queued={nullptr};bf::ObjectNode n;n.flags=bf::collisionCandidateFlags|2;
            bf::GridObject g{&n,{}};bf::GridUpdateEntry e{&g,0,0};s.collisionMovers.emplace(1,&e);std::string events;
            bf::GridUpdateCalls c;c.optimizeBinary=[&]{check(s.initialized&&s.queued.size()==1);events+='o';};
            c.add=[&](auto& e){check(s.queued.empty());events+='a';e.handle=1;};c.update=[&](auto&){events+='u';};
            s.drain(c);s.drain(c);check(events=="oau"&&n.flags==(bf::collisionCandidateFlags|2));
        });
        test("grid maps update by unsigned key with separate AI pass and no other-map AI",[&] {
            bf::GridUpdateSchedule s(true);bf::ObjectNode nodes[3];bf::GridObject objects[3];bf::GridUpdateEntry entries[3];
            for(unsigned i=0;i<3;++i){nodes[i].flags=bf::collisionCandidateFlags|2;objects[i].owner=&nodes[i];entries[i]={&objects[i],1,i+1};}
            s.collisionMovers.emplace(0xffffffff,&entries[1]);s.collisionMovers.emplace(0,&entries[0]);s.otherMovers.emplace(0,&entries[2]);
            std::string events;bf::GridUpdateCalls c;c.update=[&](auto& e){events+=char('a'+e.aiObject-1);};c.updateAI=[&](uintptr_t id){events+=char('0'+id);};
            s.drain(c);check(events=="ab12c");for(auto& n:nodes)check(n.flags==(bf::collisionCandidateFlags|2));
        });
        test("grid map AI phase rereads flags after all culler callbacks",[&] {
            bf::GridUpdateSchedule s(true);bf::ObjectNode a,b;a.flags=b.flags=bf::collisionCandidateFlags|2;
            bf::GridObject ga{&a,{}},gb{&b,{}};bf::GridUpdateEntry ea{&ga,1,1},eb{&gb,1,2};s.collisionMovers={{1,&ea},{2,&eb}};
            std::string events;bf::GridUpdateCalls c;c.update=[&](auto& e){events+='u';if(&e==&eb)a.flags|=1;};c.updateAI=[&](uintptr_t id){check(id==2);events+='2';};
            s.drain(c);check(events=="uu2");
        });
        test("queued and mapped object retains bit two and receives both update phases",[&] {
            bf::GridUpdateSchedule s(true);bf::ObjectNode n;n.flags=bf::collisionCandidateFlags|0x802|bf::ObjectNode::gridDirty;
            bf::GridObject g{&n,{}};bf::GridUpdateEntry e{&g,1,0};s.refresh(e);s.collisionMovers.emplace(1,&e);unsigned updates=0;
            bf::GridUpdateCalls c;c.clearFlags=[](auto& e,uint32_t mask){e.object->owner->flags&=~mask;};c.update=[&](auto&){++updates;};s.drain(c);check(updates==2&&(n.flags&2));
        });
        test("candidate reuse follows queried parent rather than root flag or movement",[&] {
            bf::CandidateScratch scratch;bf::CandidateReuse reuse{scratch,false};bf::ObjectNode root,child;child.parent=&root;child.flags=bf::ObjectNode::rootFlag;
            bf::GridObject target{&root,{}};unsigned queries=0;auto query=[&](auto& out){check(out.empty()&&!reuse.refreshRequested);++queries;out.push_back(&target);};
            check(reuse.prepare(&root,false,query));child.world.columns[3].x=900;
            check(!reuse.prepare(&child,false,query)&&queries==1&&scratch.objects==bf::GridResults({&target}));
            check(reuse.prepare(&root,false,query)&&reuse.prepare(nullptr,false,query)&&queries==3);
        });
        test("candidate reset preserves results and point branch does not consume reset",[&] {
            bf::CandidateScratch scratch;bf::CandidateReuse reuse{scratch,false};bf::ObjectNode root,child;child.parent=&root;
            bf::GridObject target{&root,{}};scratch.objects={&target};reuse.reset();check(scratch.objects.size()==1);
            unsigned queries=0;auto query=[&](auto& out){check(out.empty());++queries;out.push_back(&target);};
            check(reuse.prepare(&child,true,query)&&reuse.refreshRequested);check(reuse.prepare(&child,false,query)&&!reuse.refreshRequested);
            check(!reuse.prepare(&child,false,query)&&queries==2);
        });
        test("candidate scratch is shared across manager states and failed-root query clears it",[&] {
            bf::CandidateScratch scratch;bf::CandidateReuse a{scratch,false},b{scratch,true};bf::ObjectNode root,child;child.parent=&root;bf::GridObject target{&root,{}};
            a.prepare(&root,false,[&](auto& out){out.push_back(&target);});b.prepare(&child,false,[](auto&){});
            check(scratch.objects.empty()&&!a.prepare(&child,false,{})&&!b.refreshRequested);
        });
        test("candidate response traversal retains grid duplicates and obtains next after visit",[&] {
            bf::ObjectNode root,child;root.firstChild=&child;child.parent=&root;bf::ResponseLink r,c;r.owner=&root;c.owner=&child;root.response=&r;child.response=&c;
            c.shouldCheck=[](auto&){return true;};r.dirty=false;bf::GridObject g{&root,{}};bf::CandidateScratch scratch;scratch.objects={&g,&g};
            bf::CollisionTraversalContext context;std::string visits;auto count=bf::visitCandidateResponses(scratch,context,[&](auto& node){
                if(&node==&root){visits+='r';r.markDirty();}else visits+='c';});
            check(count==4&&visits=="rcrc"&&!context.forceHighestLod);
        });
        test("original grid queue drain and cached child candidates follow moved real query shape",[&] {
            bf::QuadSphereGrid grid(bf::V3{0,0,0},2,64);bf::GridUpdateSchedule schedule(true);
            bf::ObjectNode root,child;root.flags=bf::collisionCandidateFlags|0x800;root.world.columns[3]={-20,2,-20,1};root.firstChild=&child;child.parent=&root;
            bf::GridObject object{&root,[]{return 2.0f;}};auto h=grid.create(object,root.worldPosition(),2);bf::GridUpdateEntry entry{&object,reinterpret_cast<uintptr_t>(h),0};
            root.refreshGrid=[&](auto&){schedule.refresh(entry);};bf::CandidateScratch scratch;bf::CandidateReuse cache{scratch,true};unsigned queries=0;
            auto search=[&](bf::ObjectNode& source,bf::V3 point){return cache.prepare(&source,false,[&](auto& out){++queries;
                auto req=bf::collisionCandidateRequest(point,1,bf::V3{0,0,0},1.0f/30,false);bf::queryCollisionSphereGrid(nullptr,grid,*req,out);});};
            check(search(root,root.worldPosition())&&scratch.objects.size()==1);check(root.setPhysicsPosition({20,2,20}));
            check(!search(child,bf::V3{20,2,20})&&queries==1); // Cached roots are live pointers, not cloned poses.
            bf::GridUpdateCalls c;c.clearFlags=[](auto& e,uint32_t mask){check(!(e.object->owner->flags&0x200000));e.object->owner->updatePoseFlags(0,mask&bf::ObjectNode::gridDirty);};
            c.update=[&](auto& e){auto u=grid.update(reinterpret_cast<bf::QuadSphereGrid::Handle>(e.handle),e.object->owner->worldPosition(),e.object->radius());e.handle=reinterpret_cast<uintptr_t>(u.handle);};
            schedule.drain(c);cache.reset();check(search(child,bf::V3{20,2,20})&&queries==2&&scratch.objects==bf::GridResults({&object}));
            auto hit=bf::queryCollisionMeshWorld(collisionData(),child.worldTransform(),bf::V3{21,2,20},bf::V3{-2,0,0});check(bool(hit));
            grid.destroy(reinterpret_cast<bf::QuadSphereGrid::Handle>(entry.handle));
        });
        test("world collision drains before stamp and responses defer new refreshes",[&] {
            bf::GridUpdateSchedule schedule(true);bf::ObjectNode n;n.flags=bf::collisionCandidateFlags|0x800|bf::ObjectNode::gridDirty;
            bf::GridObject object{&n,{}};bf::GridUpdateEntry entry{&object,1,0};schedule.refresh(entry);n.refreshGrid=[&](auto&){schedule.refresh(entry);};
            uint32_t stamp=0xffffffff;std::string events;bf::GridUpdateCalls c;
            c.clearFlags=[](auto& e,uint32_t mask){e.object->owner->flags&=~mask;};
            c.update=[&](auto&){events+='g';check(stamp==(events.size()==1?0xffffffff:0));};
            auto response=[&](float dt){check(dt==1.0f/30&&schedule.queued.empty());events+='r';if(stamp==0)n.setPhysicsPosition({1,2,3});};
            bf::runWorldCollisionPhase(schedule,c,stamp,1.0f/30,response);check(stamp==0&&events=="gr"&&schedule.queued.size()==1);
            bf::runWorldCollisionPhase(schedule,c,stamp,1.0f/30,response);check(stamp==1&&events=="grgr"&&schedule.queued.empty());
        });
        test("position callback observes uncleared force accumulators",[&] {
            bf::PositionalPhysics p;p.acceleration={3,0,0};p.friction={1,0,0};bool visited=false;
            p.updatePosition(.5f,[&](auto point){visited=true;check(point.x==1&&p.velocity.x==2&&p.acceleration.x==3&&p.friction.x==1);});
            check(visited&&p.acceleration.x==0&&p.friction.x==0);
        });
        test("response node calls happen before original accumulator cleanup",[&] {
            bf::SoldierResponse r(1);r.surfaceSpeed={1,0,0};r.considerSupport(bf::V3{0,1,0});
            r.accumulate(bf::V3{1,2,3},bf::V3{2,-1,0},bf::V3{0,1,0},{1,0,2},{1,0,2},-.1f);
            std::string order;r.solveRootSoldierImpulse(30,[&](auto delta){order+='p';check(delta.y==.1f&&r.meanPoint.x==1&&r.penetrationCorrection.y==.1f);},
                [&](auto a){order+='a';check(a.y==15&&r.meanPoint.x==0&&r.normalVelocityCorrection.y==1);});
            bf::SoldierResponse::FrictionCalls c;
            c.friction=[&](auto){order+='f';check(r.count==1&&r.surfaceSpeed.x==1);};
            c.resistance=[&](auto){order+='r';check(r.meanVelocity.x==2);};
            c.wake=[&]{order+='w';check(r.count==1);};
            r.frictionResponse(-14.73f,30,0,c);check(order=="pafrw"&&r.count==0&&r.surfaceSpeed.x==0);
        });
        test("land request uses live contact count and preserves actual momentum",[&] {
            bf::ObjectNode n;bf::RootSoldierFrame f(n,1,100);f.physics.velocity={7,8,9};
            bf::applyRootSoldierLandRequest(f,bf::V3{4,0,-2});
            check(f.physics.acceleration.x==3&&f.physics.acceleration.z==-1.5f&&f.physics.velocity.x==7&&f.response.surfaceSpeed.x==4);
            f.response.count=1;bf::applyRootSoldierLandRequest(f,bf::V3{20,0,0});check(f.physics.acceleration.x==3&&f.response.surfaceSpeed.x==20);
        });
        test("soldier support starts with original constructor state",[&] {
            bf::SoldierSupport s;check(s.normal.x==0&&s.normal.y==1&&s.normal.z==0&&!s.terrain&&s.airborneTime==0&&s.flags==0);
        });
        test("support persists after response cleanup and first contact replaces it",[&] {
            bf::SoldierSupport s;bf::SoldierResponse r(1);
            s.collision(r,bf::V3{0,1,0},true,2);r.accumulate(bf::V3{0,0,0},bf::V3{0,-1,0},s.normal,{1,0,0},{1,0,0},-.1f);
            r.solveRootSoldierImpulse(30);r.frictionResponse(-14.73f,30,100);
            check(r.count==0&&r.supportNormal.y==0&&s.normal.y==1&&s.terrain&&s.hasContact());
            s.finishInput(1.0f/30);s.collision(r,bf::V3{1,0,0},false,2);
            check(s.normal.x==1&&s.normal.y==0&&!s.terrain&&!s.hasContact()&&r.supportNormal.x==1);
        });
        test("support uses persistent normal and current contact material",[&] {
            bf::SoldierSupport s;bf::SoldierResponse r(1);
            s.collision(r,bf::V3{0,1,0},true,1);check(!s.hasContact());r.count=1;
            s.collision(r,bf::V3{1,0,0},false,2);check(s.hasContact()&&s.terrain&&s.normal.y==1&&r.supportNormal.y==1);
            s.collision(r,bf::V3{0,1,0},false,2);check(s.terrain); // Equal Y does not replace.
            s.collision(r,bf::V3{0,2,0},false,1);check(!s.terrain&&s.normal.y==2&&r.supportNormal.y==2&&s.hasContact());
        });
        test("support material and normal thresholds preserve other flags",[&] {
            bf::SoldierSupport s;bf::SoldierResponse r(1);s.flags=0x8010;
            s.collision(r,bf::V3{0,.1f,0},true,2);check(s.flags==0x8010);
            s.collision(r,bf::V3{0,std::nextafter(.1f,1.0f),0},true,1);check(s.flags==0x8010);
            s.collision(r,bf::V3{0,std::nextafter(.1f,1.0f),0},true,0);check(s.flags==0x8050);
        });
        test("airborne flag uses previous timer and strict original threshold",[&] {
            bf::SoldierSupport s;s.flags=0x8050;s.finishInput(1.0f/30);
            check(s.flags==0x8010&&s.airborneTime==1.0f/30&&s.normal.y==1);
            s.airborneTime=.34f;s.finishInput(.01f);check(s.flags==0x8010&&s.airborneTime>.34f);
            auto time=s.airborneTime;s.finishInput(.01f);check(s.flags==0xc010&&s.airborneTime==time);
            s.flags|=0x40;s.finishInput(.02f);check(s.flags==0x8010&&s.airborneTime==.02f);
        });
        test("jump gate samples sound only after pose and contact gates",[&] {
            bf::SoldierSupport s;int sounds=0;auto sound=[&]{++sounds;return 0;};
            check(bf::soldierJumpAction(1,0,s,sound)==0&&sounds==0);s.flags=0x40;
            for(auto flags:{0x20u,0x40u,0x60u})check(bf::soldierJumpAction(1,flags,s,sound)==0&&sounds==0);
            check(bf::soldierJumpAction(0,0,s,sound)==0&&sounds==1);
            check(bf::soldierJumpAction(-.1f,0,s,sound)==-.1f&&sounds==2);
            check(bf::soldierJumpAction(1,0,s,[]{return 4;})==0);
            check(bf::soldierJumpAction(1,0x80,s,[]{return 3;})==1);
        });
        test("upper sound has priority and mounted soldiers never read lower",[&] {
            std::string calls;int upper=0;auto u=[&]{calls+='u';return upper;};auto l=[&]{calls+='l';return 4;};
            check(bf::soldierSoundTrigger(false,u,l)==4&&calls=="ul");calls.clear();upper=2;
            check(bf::soldierSoundTrigger(false,u,l)==2&&calls=="u");calls.clear();upper=0;
            check(bf::soldierSoundTrigger(true,u,l)==0&&calls=="u");
        });
        test("standing jump queues six metres per second through acceleration",[&] {
            auto a=bf::soldierJumpAcceleration(bf::V3{0,0,0},bf::V3{0,1,0},30);
            check(a.x==0&&a.y==180&&a.z==0);
            auto b=bf::soldierJumpAcceleration(bf::V3{4,0,-2},bf::V3{0,1,0},60);
            check(b.x==-60&&b.y==360&&b.z==30);
        });
        test("jump is reduced uphill and capped downhill without normalizing support",[&] {
            auto up=bf::soldierJumpAcceleration(bf::V3{4,0,0},bf::V3{-.6f,.8f,0},30);
            auto down=bf::soldierJumpAcceleration(bf::V3{-4,0,0},bf::V3{-.6f,.8f,0},30);
            check(std::fabs(up.y-57.6f)<1e-5f&&std::fabs(down.y-144)<1e-5f&&up.x==-30&&down.x==30);
            auto raw=bf::soldierJumpAcceleration(bf::V3{0,0,0},bf::V3{0,2,0},30);check(raw.y==360);
        });
        test("jump has no lower factor clamp and subtracts vertical request quarter",[&] {
            auto a=bf::soldierJumpAcceleration(bf::V3{1,4,0},bf::V3{-2,1,0},30);
            check(a.x==-7.5f&&a.y==-210&&a.z==0);
        });
        test("jump horizontal direction uses original near-zero squared-length boundary",[&] {
            float small=std::sqrt(std::numeric_limits<float>::epsilon())*.5f;
            auto a=bf::soldierJumpAcceleration(bf::V3{small,0,0},bf::V3{-1,1,0},30);
            auto b=bf::soldierJumpAcceleration(bf::V3{.001f,0,0},bf::V3{-1,1,0},30);
            check(a.y==180&&std::fabs(b.y)<1e-4f);
        });
        test("jump preserves queued forces and velocity while cancelling surface request",[&] {
            bf::ObjectNode n;bf::RootSoldierFrame f(n,1,100);f.physics.velocity={7,8,9};f.physics.acceleration={1,2,3};f.physics.friction={4,5,6};
            bf::applyRootSoldierJumpRequest(f,bf::V3{-4,0,2},30);
            check(f.physics.acceleration.x==31&&f.physics.acceleration.y==182&&f.physics.acceleration.z==-12);
            check(f.physics.velocity.x==7&&f.physics.velocity.y==8&&f.physics.friction.y==5);
            check(f.response.surfaceSpeed.x==0&&std::signbit(f.response.surfaceSpeed.x)&&!std::signbit(f.response.surfaceSpeed.z));
        });
        test("jump enters recovered integration exactly once and gravity stays delayed",[&] {
            bf::ObjectNode n;n.flags=bf::collisionCandidateFlags|0x04000000;n.refreshGrid=[](auto&){};
            bf::RootSoldierFrame f(n,1,100);bf::SoldierNodeParameters p{30,-14.73f,1,0,100,{0,0,0},100};
            bf::SoldierFrameCalls c;c.worldCollision=[](float){return 1;};c.objectContacts=c.terrainContacts=[](float){};
            bf::applyRootSoldierJumpRequest(f,bf::V3{0,0,0},30);bf::advanceRootSoldierFrame(f,p,c);
            check(std::fabs(f.physics.velocity.y-6)<1e-6f&&std::fabs(f.physics.position.y-.2f)<1e-7f&&f.physics.acceleration.y==p.gravity);
            bf::advanceRootSoldierFrame(f,p,c);check(std::fabs(f.physics.velocity.y-(6+p.gravity/30))<1e-6f);
        });
        test("jump takes off and lands through recovered terrain and force integration",[&] {
            JumpFrameFixture f;for(unsigned i=0;i<60;++i)f.step();check(f.frame.support.hasContact());
            f.step(1);check(f.jumps==1&&f.frame.physics.position.y>11&&f.frame.physics.velocity.y>0);
            float highest=f.frame.physics.position.y;bool falling=false;
            for(unsigned i=0;i<120;++i){f.step();highest=std::max(highest,f.frame.physics.position.y);falling|=f.frame.physics.velocity.y<0;}
            check(falling&&highest>11.5f&&f.jumps==1&&std::fabs(f.frame.physics.position.y-11)<.02f&&f.frame.support.hasContact());
        });
        test("airborne action cannot restart jump and supplied jump animation vetoes landing repeat",[&] {
            JumpFrameFixture f;for(unsigned i=0;i<60;++i)f.step();f.step(1);
            for(unsigned i=0;i<8;++i)f.step(1);check(f.jumps==1&&!f.frame.support.hasContact());
            for(unsigned i=0;i<120;++i)f.step(1,4);check(f.jumps==1&&f.frame.support.hasContact());
            f.step(1,0);check(f.jumps==2&&f.frame.physics.velocity.y>0);
        });
        test("jump hits serialized ceiling then lands without ceiling support",[&] {
            JumpFrameFixture f(true);for(unsigned i=0;i<60;++i)f.step();f.step(1);
            float highest=f.frame.physics.position.y;bool downwardNormal=false;
            for(unsigned i=0;i<120;++i) {
                f.step();highest=std::max(highest,f.frame.physics.position.y);
                if(f.frame.support.normal.y<0){downwardNormal=true;check(!f.frame.support.hasContact());}
            }
            check(f.objectHits>0&&downwardNormal&&highest<11.6f&&f.jumps==1&&std::fabs(f.frame.physics.position.y-11)<.02f);
        });
        test("recovered frame preserves phase order and next-frame contact forces",[&] {
            bf::ObjectNode n;n.flags=bf::collisionCandidateFlags|0x04000000;bf::RootSoldierFrame f(n,1,100);
            n.refreshGrid=[](auto&){}; // This isolated frame test supplies no spatial grid.
            bf::SoldierNodeParameters p{30,-14.73f,1,0,100,{0,0,0},100};std::string order;unsigned ticks=0;
            bf::SoldierFrameCalls c;c.observe=[&](auto stage){order+=char('0'+unsigned(stage));};
            c.worldCollision=[&](float dt){check(dt==1.0f/30&&f.physics.acceleration.y==-14.73f);return ++ticks;};
            c.objectContacts=[&](float){check(f.checkedStamp==ticks-1);};
            c.terrainContacts=[&](float){if(ticks==1){f.response.considerSupport(bf::V3{0,1,0});
                f.response.accumulate(bf::V3{0,-1,0},bf::V3{0,-1,0},bf::V3{0,1,0},{1,0,0},{1,0,0},-.1f);}};
            bf::applyRootSoldierLandRequest(f,bf::V3{3,0,0});bf::advanceRootSoldierFrame(f,p,c);
            check(order=="012345"&&std::fabs(f.physics.velocity.x-.075f)<1e-6f&&f.physics.friction.x>0&&f.response.count==0);
            auto before=f.physics.velocity;order.clear();bf::advanceRootSoldierFrame(f,p,c);
            check(order=="012345"&&f.physics.velocity.x>before.x&&f.sleepiness==100&&ticks==2);
        });
        test("sleeping and disabled root soldier keep original dispatch gates",[&] {
            bf::ObjectNode n;n.flags=bf::collisionCandidateFlags|0x04000000;bf::RootSoldierFrame f(n,1,0);
            f.physics.velocity={1,2,3};f.physics.acceleration={1,2,3};f.physics.friction={1,2,3};
            bf::SoldierNodeParameters p{30,-14.73f,1,1,100,{0,0,0},100};std::string phases;
            bf::SoldierFrameCalls c;c.worldCollision=[](float){return 9;};c.objectContacts=[](float){check(false);};c.terrainContacts=c.objectContacts;
            c.observe=[&](auto s){phases+=char('0'+unsigned(s));};bf::advanceRootSoldierFrame(f,p,c);
            check(phases=="0145"&&f.physics.velocity.x==0&&f.physics.acceleration.y==0&&f.checkedStamp==8);
            n.flags|=1;f.physics.velocity={1,2,3};phases.clear();bf::advanceRootSoldierFrame(f,p,c);
            check(phases=="01"&&f.physics.velocity.x==1);
        });
        test("soldier root rotation follows position and missing world providers still reject the step",[&] {
            bf::ObjectNode n;n.flags=bf::collisionCandidateFlags|0x04000000;bf::RootSoldierFrame f(n,1,100);
            n.refreshGrid=[](auto&){};
            bf::SoldierNodeParameters p{30,-14.73f,1,1,100,{0,0,0},100};bf::SoldierFrameCalls c;
            bool rejected=false;try{bf::advanceRootSoldierFrame(f,p,c);}catch(const std::exception&){rejected=true;}check(rejected);
            c.worldCollision=[](float){return 1;};c.objectContacts=c.terrainContacts=[](float){};f.angularVelocity={0,1,0};
            bf::advanceRootSoldierFrame(f,p,c);
            check(f.physics.position.y==0&&std::abs(n.world.columns[2].x)>0.03f&&f.angularVelocity.y==1.f);
        });
        test("soldier angular inertia follows current geometry and sleep clears both force accumulators",[&] {
            bf::ObjectNode n;n.flags=bf::collisionCandidateFlags;
            n.refreshGrid=[](auto&){};
            bf::RootSoldierFrame f(n,1,100);
            bf::SoldierNodeParameters p{30,-14.73f,1,1,100,{0,0,0},100};
            f.physics.velocity={3,0,0};f.angularAcceleration={0,1,0};
            bf::integrateRootSoldierFrame(f,p);
            check(f.physics.velocity.x==3&&std::abs(f.angularVelocity.y-(1.f/30)/.03140000253915787f)<1e-6f);
            p.drag=0;p.dragBounds=bf::GeometryBounds{{-1,-2,-1},{1,2,1}};p.inertiaModifier={1,2,1};
            f.angularVelocity={};f.angularAcceleration={0,1,0};n.world=matrix_identity_float4x4;
            bf::integrateRootSoldierFrame(f,p);
            check(std::abs(f.angularVelocity.y-1.f/160.f)<1e-6f);
            check(simd_all(f.angularAcceleration==bf::V3{}));
            f.sleepiness=0;f.angularAcceleration={3,0,0};f.physics.rotationalFriction={2,0,0};
            bf::integrateRootSoldierFrame(f,p);
            check(simd_all(f.angularVelocity==bf::V3{})&&simd_all(f.angularAcceleration==bf::V3{})&&simd_all(f.physics.rotationalFriction==bf::V3{}));
            f.centerOfMass={0,2,0};
            bf::applyRootSoldierLandRequest(f,{4,0,0});bf::applyRootSoldierSwimRequest(f,{0,0,1});
            check(simd_all(f.physics.acceleration==bf::V3{3,0,5})&&simd_all(f.angularAcceleration==bf::V3{-10,0,6}));
        });
        test("preview jump force precedes transition and lands with original contacts",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewAnimationFixture();
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d);
            for(unsigned i=0;i<10;++i)p.update(1.0/30,0,0,false,0);
            p.step(0,0,false,0,true);check(p.jumps()==1&&p.lowerAnimation()->sound()==4&&p.state().physics.velocity.y>5);
            float peak=p.state().physics.position.y;
            for(unsigned i=0;i<120;++i){p.step(0,0,false,0);p.visualUpdate(1.0f/30);peak=std::max(peak,p.state().physics.position.y);}
            check(peak>11.5f&&std::fabs(p.state().physics.position.y-11)<.1f&&p.state().support.hasContact()&&p.jumps()==1);
        });
        test("passenger animation retains state flags with missing or view-specific clips",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials materials;auto states=previewAnimationFixture();
            auto& empty=states.states.emplace_back();empty.name="Lb_SitInVehicle";empty.flags=2;
            auto& paired=states.states.emplace_back();paired.name="Lb_Passenger";paired.flags=2;
            paired.clips={{"third",1,true},{"first",1,true}};
            bf::SoldierPreview soldier(t,scene,materials,100,1,bf::V3{100,11,100},&states);
            const auto* lower=soldier.lowerAnimation();
            for(const bool firstPerson:{false,true}){
                soldier.setFirstPersonAnimation(firstPerson);
                soldier.setSeatAnimation(0,"Lb_Passenger","Ub_StandAim");
                soldier.visualUpdate(1.f/30);soldier.finishAnimationFrame();
                check(lower->activeClip()&&lower->activeClip()->path==(firstPerson?"first":"third"));
                soldier.setSeatAnimation(0,"Lb_SitInVehicle","Ub_StandAim");
                soldier.visualUpdate(1.f/30);soldier.finishAnimationFrame();
                check(lower->name()=="Lb_SitInVehicle"&&lower->flags()==2&&lower->phase==100);
                check(!lower->hasActiveClipReference()&&!lower->previousAnimationClip()&&!lower->canSample(0));
            }
        });
        test("Battle Royale gives every player a side of his own",[&] {
            bf::RespawnPlayer a,b;a.team=b.team=1;check(a.side()==1&&a.side()==b.side(),"a team is a side in every other mode");
            a.squad=bf::firstSquad;b.squad=bf::firstSquad+1;check(a.side()!=b.side());
            check(bf::vehicleEntryTeamPermits(a.side(),1)&&bf::vehicleEntryTeamPermits(a.side(),2)&&bf::vehicleEntryTeamPermits(a.side(),0),"a level's vehicles are anybody's");
            check(bf::vehicleEntryTeamPermits(a.side(),a.side())&&!bf::vehicleEntryTeamPermits(a.side(),b.side()),"but not while somebody else sits inside");
            check(!bf::vehicleEntryTeamPermits(1,2)&&bf::vehicleEntryTeamPermits(1,0));
            bf::WeatherPlan plan{bf::Weather::Storm,true,5};plan.held=0;check(bf::weatherIntensity(plan,900)==0);plan.held=1;check(bf::weatherIntensity(plan,0)==1);
        });
        test("Battle Royale's words, ring and wall come from its view alone",[&] {
            bf::RoyaleView v;v.players=32;v.alive=12;v.phase=bf::RoyalePhase::Wait;v.remaining=64.2f;
v.lasts=75;v.shrink=100;v.stage=2;v.stages=7;v.hurt=.01f;v.announced=true;v.circle={{1000,1000},500};v.next={{1000,1000},200};
            bf::RoyaleMe me;me.at={1000,1100};
            auto w=bf::royaleWords(v,me,"",false,"");check(w.alive=="12 players left"&&w.notice.empty()&&!w.danger);
            const auto said=[&](const bf::RoyaleMe& who){std::string all;for(const auto& d:bf::royalePanel(v,who,{620,30,175,175},"f"))all+=d.text+"|";return all;};
            check(said(me)=="|Wall moves in|1:05|||Stage 3/8|takes 1:40|You are in the safe zone|","when the wall moves, for how long, and no need to go");
            me.at={1000,1300};me.kills=1;check(said(me).find("Safe zone|100 m")!=std::string::npos&&bf::royaleWords(v,me,"",false,"").alive=="12 players left     1 kill");
            me.at={1000,1800};w=bf::royaleWords(v,me,"",false,"");check(w.danger&&w.notice.find("600 m")!=std::string::npos,"outside, and how far it is");
            v.remaining=74;me.at={1000,1000};check(bf::royaleWords(v,me,"",false,"").notice.find("1:14")!=std::string::npos,"a new circle is news");
{ // before the circles: the plane, the fall, and time for loot
                bf::RoyaleView early;early.players=early.alive=32;early.aboard=20;early.stages=7;early.phase=bf::RoyalePhase::Flight;early.lasts=50;early.remaining=20;
                bf::RoyaleMe up;up.alive=false;up.aboard=true;const auto show=[&]{std::string all;for(const auto& d:bf::royalePanel(early,up,{620,30,175,175},"f"))all+=d.text+"|";return all;};
                check(bf::royaleWords(early,up,"",false,"").hint.empty()&&show()=="|Last jump in|0:20|||Stage 1/8|jump|");
                up.mayJump=true;w=bf::royaleWords(early,up,"",false,"");check(w.alive=="32 players left     20 in the plane"&&w.hint.find("leave the plane")!=std::string::npos);
                up.alive=true;up.aboard=up.mayJump=false;up.falling=true;check(bf::royaleWords(early,up,"",false,"").hint.find("open the parachute")!=std::string::npos);
                early.phase=bf::RoyalePhase::Loot;early.lasts=180;early.remaining=161;up.falling=false;
                check(show()=="|First circle in|2:41|||Stage 1/8|loot|"&&!up.outside(early)&&up.toSafety(early)==0&&bf::royaleWords(early,up,"",false,"").notice.empty());
            }
            v.phase=bf::RoyalePhase::Shrink;v.lasts=100;v.remaining=42;check(said(me).find("Wall is moving|0:42")!=std::string::npos);
            for(const auto& map:{std::array<float,4>{620,30,175,175},std::array<float,4>{280,30,512,512}})for(const auto& d:bf::royalePanel(v,me,map,"f"))
                check(d.rectangle[0]>=0&&d.rectangle[0]+d.rectangle[2]<=800&&d.rectangle[1]+d.rectangle[3]<=600,"the panel stays on the screen");
            me.place=22;me.alive=false;check(bf::royaleWords(v,me,"",false,"Otto").notice=="You came 22nd of 32.  Watching Otto"&&bf::royalePlace(11)=="11th"&&bf::royalePlace(3)=="3rd");
            v.phase=bf::RoyalePhase::Over;v.alive=1;check(bf::royaleWords(v,me,"Otto",false,"").notice=="Otto is the last one standing"&&said(me).empty());
            check(bf::royaleWords(v,me,"Me",true,"").alive.rfind("1 player left",0)==0&&bf::royaleWords(v,me,"Me",true,"").notice=="You are the last one standing!");
            const bf::RoyaleCircle c{{500,500},100};
            const auto wall=bf::royaleWall(c,{500,10,500},1000,0,[](float,float){return 5.f;});
            check(!wall.empty()&&wall.size()%3==0);
            for(const auto& p:wall){check(std::fabs(std::hypot(p.at.x-500,p.at.z-500)-100)<.1f&&p.at.y>=3.9f&&p.strength>=0&&p.strength<1);}
const simd::float3 far{3000,20,3000};const auto seen=bf::royaleWall(c,far,400,0,[](float,float){return 0.f;});
            check(seen.size()==wall.size(),"as much of it from across the map");
            for(size_t i=0;i<seen.size();++i){ // never behind the end of the picture, and where it really is
                const auto way=seen[i].at-far,real=wall[i].at-simd::float3{0,5,0}-far;
                check(simd::length(way)<400.5f&&simd::dot(simd::normalize(way),simd::normalize(real))>.9999f);
            }
// On the map: a place lies where the game's own marker for it does, and every piece has a colour of its own.
            for(const bool full:{false,true}){
                bf::SpawnMenuMap map;map.configureWorld(2048,{});bf::GameplayMapState state;state.fullscreen=full;map.expansion=full?1:0;
                for(int i=0;i<300;++i)state.update(map,1/30.f,{900,0,1100},{0,0,1},true,false);
                for(const auto p:{simd::float2{900,1100},simd::float2{930,1140},simd::float2{880,1060}}){
                    const auto mine=bf::royaleMapPoint(map,state,full,p),game=bf::originalGameplayMapMarker(map,state,{p.x,0,p.y},full);
                    check(std::fabs(mine.x-game.x)<1.1f&&std::fabs(mine.y-game.y)<1.1f,"a place on the map");
                }
                bf::GameplayMapFrame frame;const auto at=map.position(),size=map.size();frame.clip={at.x,at.y,size.x,size.y};frame.draws.resize(2);
                v.phase=bf::RoyalePhase::Wait;v.announced=true;v.circle={{1000,1000},900};v.next={{1300,1100},300};bf::RoyaleMe who;who.at={900,1100};
                bf::royaleMapZone(frame,map,state,full,v,who);check(frame.draws.size()>2+(full?90:1));
                for(const auto& d:frame.draws)for(const auto& p:d.corners)check(std::isfinite(p.x)&&std::isfinite(p.y));
                check(std::count_if(frame.draws.begin(),frame.draws.end(),[](const auto& d){return !d.solid;})==2,"the viewer paints what has no picture only when told");
                check(full||!frame.draws.back().solid,"the small map's frame stays on top");
{ // the end of it stays on the map, with a circle and without
                    auto end=v;end.last=true;end.next={{1000,1000},0};end.circle={{1000,1000},20};bf::GameplayMapFrame closing;closing.clip=frame.clip;
                    for(const float radius:{20.f,0.f}){
                        if(radius==0){end.phase=bf::RoyalePhase::Closed;end.announced=false;end.circle.radius=0;}
                        closing.draws.clear();bf::RoyaleMe at;at.at={1000,1000};bf::royaleMapZone(closing,map,state,full,end,at);
                        check(std::count_if(closing.draws.begin(),closing.draws.end(),[](const auto& d){return d.rgba[0]==1&&d.rgba[2]==1;})==2,"a cross where it ends");
                    }
                }
                v.phase=bf::RoyalePhase::Flight;v.announced=false;v.flight.from={0,1000};v.flight.to={2000,1200};v.flight.seconds=50;v.flight.opens=5;v.flight.closes=45;v.flown=23;
                bf::GameplayMapFrame way;way.clip=frame.clip;bf::royaleMapZone(way,map,state,full,v,who);check(way.draws.size()>=4&&way.draws.size()<8,"the plane and its way, and no circle");
                v.phase=bf::RoyalePhase::Loot;way.draws.clear();bf::royaleMapZone(way,map,state,full,v,who);check(way.draws.empty(),"nothing on the map while everybody looks for weapons");
            }
        });
        test("loot lies in rooms one can walk to, upstairs too",[&] {
            using P=simd::float3;bf::RoyaleHouse house;house.box={P{10,0,10},P{22,6.4f,20}};
            const auto quad=[&](bf::RoyaleHouse& h,P a,P b,P c,P d){h.triangles.push_back({a,b,c});h.triangles.push_back({a,c,d});};
            const auto wallX=[&](bf::RoyaleHouse& h,float x,float z0,float z1,float y0,float y1){quad(h,P{x,y0,z0},P{x,y0,z1},P{x,y1,z1},P{x,y1,z0});};
            const auto wallZ=[&](bf::RoyaleHouse& h,float z,float x0,float x1,float y0,float y1){quad(h,P{x0,y0,z},P{x1,y0,z},P{x1,y1,z},P{x0,y1,z});};
            const auto floor=[&](bf::RoyaleHouse& h,float y,float x0,float x1,float z0,float z1){quad(h,P{x0,y,z0},P{x1,y,z0},P{x1,y,z1},P{x0,y,z1});};
            const auto shell=[&](bf::RoyaleHouse& h,bool door){
                wallX(h,10,10,20,0,6.4f);wallX(h,22,10,20,0,6.4f);wallZ(h,20,10,22,0,6.4f);floor(h,6.4f,10,22,10,20);
                if(door){wallZ(h,10,10,15,0,6.4f);wallZ(h,10,16.5f,22,0,6.4f);wallZ(h,10,15,16.5f,2.2f,6.4f);}else wallZ(h,10,10,22,0,6.4f);
            };
            const auto land=[](float,float){return 0.f;};
            const auto count=[&](const bf::RoyaleHouse& h,bool up){size_t n=0;for(const auto& r:bf::royaleRooms(h,land)){
                n+=(r.up>2)==up;check(r.at.x>10&&r.at.x<22&&r.at.z>10&&r.at.z<20&&std::fabs(r.up-(r.up>2?3.2f:0.f))<.05f,"a place inside, on a floor");}return n;};
            shell(house,false);check(count(house,false)==0,"no way in, no loot");
            house.triangles.clear();shell(house,true);const size_t below=count(house,false);check(below>5&&count(house,true)==0,"through the door");
            auto loft=house;floor(loft,3.2f,10,18,10,20);check(count(loft,false)>3&&count(loft,true)==0,"a floor nobody can climb to holds nothing");
            auto stairs=loft;quad(stairs,P{18,3.2f,17},P{18,3.2f,19},P{22,0,19},P{22,0,17});check(count(stairs,true)>2,"up the stairs");
            auto ladder=loft;ladder.ladders.push_back({P{18.1f,0,14},P{18.4f,3.3f,14.6f}});check(count(ladder,true)>2,"up a ladder");
            bf::RoyaleHouse shed;shed.box={P{10,0,10},P{22,3,20}};floor(shed,3,10,22,10,20);check(count(shed,false)==0,"a roof on posts is no room");
        });
        test("bots' weapon data is found where each game keeps it",[&] {
            check(bf::isAiDeclarationFile("objects/handweapons/k98/ai/weapons.con")&&bf::isAiDeclarationFile("objects/handweapons/common/aitemplates.con"));
            check(!bf::isAiDeclarationFile("objects/handweapons/k98/objects.con")&&!bf::isAiDeclarationFile("ai/aitemplates.con")&&!bf::isAiDeclarationFile("objects/x/notaitemplates.con"));
        });
        test("a Vietnam crew member's legs stay still while he steers",[&] {
            // BFV handlePlayerInput 0x87c71d8..0x87c71f0 clears forward, strafe and jump of every
            // parented soldier, so the rudder never reaches the strafing twist of his hips.
            for(const bool vietnam:{true,false}){
                auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials materials;auto states=previewProneFixture();
                states.vietnamSoldierPhysics=vietnam;
                auto& lower=states.states.emplace_back();lower.name="Lb_SitInVehicle";lower.flags=2;lower.movement={0,0,0};
                auto& upper=states.states.emplace_back();upper.name="Ub_SitInVehicle";upper.flags=2;upper.movement={0,0,0};
                const bf::SoldierLookLimits limits{20,14,38,38};auto cameras=previewCameraFixture();
                bf::ObjectNode seat;seat.flags|=bf::ObjectNode::rootFlag;
                bf::SoldierPreview soldier(t,scene,materials,100,1,bf::V3{100,11,100},&states,&cameras,0,&limits);
                soldier.attachVehicleSeat(seat);soldier.setSeatAnimation(0,"","");
                for(const float rudder:{1.f,-1.f}){
                    bf::SoldierPreviewInput input;input.strafe=rudder;input.forward=rudder;
                    for(unsigned i=0;i<15;++i)soldier.updateMountedLook(input);
                    check((soldier.state().support.flags&0xf)==0,"steering moved the seated soldier's legs");
                }
                soldier.detachVehicleSeat(matrix_identity_float4x4,{0,0,0});
            }
        });
        test("held jump waits for animation completion even after landing",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewAnimationFixture();
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d);
            for(unsigned i=0;i<120;++i)p.step(0,0,false,0,true);
            check(p.jumps()==1&&p.state().support.hasContact()&&p.lowerAnimation()->sound()==4);
            p.visualUpdate(0);p.visualUpdate(.9f);p.step(0,0,false,0,true);check(p.jumps()==1);
            p.visualUpdate(.02f);check(p.lowerAnimation()->sound()==1);
            p.step(0,0,false,0,true);check(p.jumps()==2&&p.state().physics.velocity.y>5);
        });
        test("display updates advance animation without advancing physics",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewAnimationFixture();
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d);
            for(unsigned i=0;i<20;++i)p.step(0,0,false,0,true);
            p.visualUpdate(1.0f/60);auto before=p.state().physics;auto frames=p.frames();
            for(unsigned i=0;i<30;++i)p.visualUpdate(1.0f/60);
            check(p.frames()==frames&&simd::all(p.state().physics.position==before.position)&&p.lowerAnimation()->phase>.54f&&p.lowerAnimation()->phase<.56f);
        });
        test("preview uses the same two-clock order through update and explicit calls",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewAnimationFixture();
            bf::SoldierPreview a(t,scene,m,100,1,bf::V3{100,11,100},&d),b(t,scene,m,100,1,bf::V3{100,11,100},&d);
            for(unsigned i=0;i<360;++i) {
                auto before=a.frames();a.update(1.0/60,0,0,false,0,true);
                for(unsigned j=before;j<a.frames();++j)b.step(0,0,false,0,true);
                b.visualUpdate(1.0f/60);
                check(a.jumps()==b.jumps()&&a.lowerAnimation()->current==b.lowerAnimation()->current&&a.lowerAnimation()->phase==b.lowerAnimation()->phase);
                check(simd::all(a.state().physics.position==b.state().physics.position));
            }
            check(a.jumps()>4);
        });
        test("crouch camera and speed follow input pose while animation follows display time",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewCrouchFixture();auto c=previewCameraFixture();
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d,&c);
            for(unsigned i=0;i<60;++i){p.step(1,0,false,0);p.visualUpdate(1.0f/30);}
            p.step(1,0,false,0,false,true);
            check(p.pose()==1&&p.lowerAnimation()->name()=="Lb_StandToCrouch");
            check(std::fabs(p.cameraOffset().y-.385f)<1e-7f);auto camera=p.cameraOffset();
            p.visualUpdate(0);p.visualUpdate(.09f);check(p.lowerAnimation()->name()=="Lb_Crouch"&&simd::all(camera==p.cameraOffset()));
            for(unsigned i=0;i<60;++i){p.step(1,0,true,0,true,true);p.visualUpdate(1.0f/30);}
            check(p.jumps()==0&&p.state().physics.velocity.z>1.9f&&p.state().physics.velocity.z<2.1f);
            p.step(1,0,false,0,false,false);check(p.pose()==0&&p.lowerAnimation()->name()=="Lb_CrouchToStand");
            p.visualUpdate(0);p.visualUpdate(.11f);check(p.lowerAnimation()->name()=="Lb_Stand");
            for(unsigned i=0;i<60;++i)p.step(1,0,false,0);
            check(p.state().physics.velocity.z>5.9f);
        });
        test("simultaneous jump and crouch use the pre-transition jump gate",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewCrouchFixture();auto c=previewCameraFixture();
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d,&c);
            for(unsigned i=0;i<10;++i)p.step(0,0,false,0);
            p.step(0,0,false,0,true,true);check(p.jumps()==1&&p.pose()==1&&p.state().physics.velocity.y>5);
            p.step(0,0,false,0,true,true);check(p.jumps()==1);
        });
        test("crouch releases through its clip and can reverse without resetting momentum",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewCrouchFixture();auto c=previewCameraFixture();
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d,&c);
            p.step(1,0,false,0,false,true);p.visualUpdate(0);
            p.step(1,0,false,0);check(p.pose()==1&&p.lowerAnimation()->name()=="Lb_StandToCrouch");
            p.visualUpdate(.09f);p.step(1,0,false,0);check(p.pose()==0&&p.lowerAnimation()->name()=="Lb_CrouchToStand");
            p.step(1,0,false,0,false,true);check(p.pose()==1&&p.lowerAnimation()->name()=="Lb_StandToCrouch");
            check(p.state().physics.position.z>100);
        });
        test("preview selects run from previous momentum and keeps it during early release",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewAnimationFixture();
            bf::AnimationState run;run.name="Lb_RunForward";run.clips={{"run",1,true}};
            run.transitions={{{{3,.5f,1}},3}};run.returnState=0;d.states.push_back(run);
            d.states[0].transitions.push_back({{{3,.5f,1}},3});
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d);
            for(unsigned i=0;i<3;++i){p.step(1,0,false,0);check(p.lowerAnimation()->name()=="Lb_Stand");}
            p.step(1,0,false,0);check(p.lowerAnimation()->name()=="Lb_RunForward");
            p.step(0,0,false,0);check(p.lowerAnimation()->name()=="Lb_RunForward");
            for(unsigned i=0;i<4;++i)p.step(0,0,false,0);
            check(p.lowerAnimation()->name()=="Lb_Stand");
        });
        test("crouch rollback restores animation camera and force at water boundary",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewCrouchFixture();auto c=previewCameraFixture();
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d,&c);
            p.step(0,0,false,0);auto camera=p.cameraOffset();auto position=p.state().physics.position;
            t.waterLevel=9.999f;p.step(0,0,false,0,false,true);
            check(!p.stoppedReason().empty()&&p.pose()==0&&simd::all(p.cameraOffset()==camera)&&simd::all(p.state().physics.position==position));
        });
        test("prone trial preserves dive speed then reduces to original crawl speed",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewProneFixture();auto c=previewCameraFixture();
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d,&c,0);
            for(unsigned i=0;i<40;++i){p.step(1,0,false,0);p.visualUpdate(1.0f/30);}
            p.step(1,0,false,0,false,false,true);check(p.pose()==2&&p.lowerAnimation()->name()=="Lb_RunStandToLie","Dive selection");
            check(p.state().physics.velocity.z>5.9f,"Dive speed");
            for(unsigned i=0;i<100;++i){p.visualUpdate(1.0f/30);p.step(1,0,true,0,true);}
            check(p.jumps()==0&&p.lowerAnimation()->name()=="Lb_Lie","Crawl selection/jump gate");
            // The requested speed is 1; queued acceleration and contact forces
            // determine actual velocity, rather than assigning it directly.
            check(p.state().physics.velocity.z>.95f&&p.state().physics.velocity.z<1.1f,"Crawl speed");
            check(std::fabs(p.cameraOffset().y+.7f)<.000001f);
            p.step(0,0,false,0,false,false,true);check(p.pose()==2&&p.lowerAnimation()->name()=="Lb_LieToStand","Prone exit selection");
            for(unsigned i=0;i<60;++i){p.visualUpdate(1.0f/30);p.step(0,0,false,0);}
            check(p.pose()==0&&p.lowerAnimation()->name()=="Lb_Stand","Prone exit completion");
        });
        test("prone input ordering uses physical axis and pre-crouch flags",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewProneFixture();auto c=previewCameraFixture();
            bf::SoldierPreview a(t,scene,m,100,1,bf::V3{100,11,100},&d,&c,0);
            a.step(1,0,false,0,false,true,true); // Momentum byte is still zero; old pose was standing.
            check(a.lowerAnimation()->name()=="Lb_RunStandToLie");
            bf::SoldierPreview b(t,scene,m,100,1,bf::V3{100,11,100},&d,&c,0);
            for(unsigned i=0;i<30;++i)b.step(1,0,false,0);
            b.step(0,0,false,0,false,false,true);check(b.lowerAnimation()->name()=="Lb_StandToLie"); // Residual momentum does not select dive.
            bf::SoldierPreview jump(t,scene,m,100,1,bf::V3{100,11,100},&d,&c,0);
            for(unsigned i=0;i<10;++i)jump.step(0,0,false,0);
            jump.step(0,0,false,0,true,false,true);check(jump.jumps()==1&&jump.pose()==2&&jump.state().physics.velocity.y>5);
            jump.step(0,0,false,0,true);check(jump.jumps()==1);
        });
        test("prone trial tilts collisions from previous support and returns upright",[&] {
            auto t=previewTerrain(.5f);bf::Scene scene;bf::ContactMaterials m;auto d=previewProneFixture();auto c=previewCameraFixture();
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,61,100},&d,&c,0);
            for(unsigned i=0;i<20;++i)p.step(0,0,false,0);
            check(p.state().support.terrain);p.step(0,0,false,0,false,false,true);
            auto up=p.state().object.worldTransform().columns[1].xyz;check(up.x<0&&up.y<1);
            auto contacts=p.terrainContacts();
            for(unsigned i=0;i<120;++i){p.visualUpdate(1.0f/30);p.step(1,0,false,0);}
            check(p.terrainContacts()>contacts&&p.pose()==2&&p.stoppedReason().empty());
            up=p.state().object.worldTransform().columns[1].xyz;check(simd::length(up-t.collisionNormalAt(100,100))<.00001f);
            p.step(0,0,false,0,false,false,true);
            for(unsigned i=0;i<100;++i){p.visualUpdate(1.0f/30);p.step(0,0,false,0);}
            up=p.state().object.worldTransform().columns[1].xyz;check(p.pose()==0&&simd::length(up-bf::V3{0,1,0})<.000001f);
        });
        test("prone trial rolls back body rotation as well as state at water boundary",[&] {
            auto t=previewTerrain(.5f);bf::Scene scene;bf::ContactMaterials m;auto d=previewProneFixture();auto c=previewCameraFixture();
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,61,100},&d,&c,0);
            for(unsigned i=0;i<20;++i)p.step(0,0,false,0);
            auto before=p.state().object.worldTransform();auto camera=p.cameraOffset();auto frames=p.frames();
            t.waterLevel=p.state().physics.position.y-1.001f;p.step(0,0,false,0,false,false,true);
            check(!p.stoppedReason().empty()&&p.pose()==0&&p.frames()==frames&&simd::all(camera==p.cameraOffset()));
            for(unsigned i=0;i<4;++i)check(simd::all(before.columns[i]==p.state().object.worldTransform().columns[i]));
        });
        test("prone cannot enter interactive upright preview or change fixture heading",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewProneFixture();auto c=previewCameraFixture();
            bool rejected=false;try{bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d,&c);}catch(const std::exception&){rejected=true;}check(rejected);
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d,&c,0);
            rejected=false;try{p.step(0,0,false,.1f,false,false,true);}catch(const std::exception&){rejected=true;}check(rejected&&p.frames()==0);
            auto upright=previewCrouchFixture();bf::SoldierPreview q(t,scene,m,100,1,bf::V3{100,11,100},&upright,&c);
            rejected=false;try{q.step(0,0,false,0,false,false,true);}catch(const std::exception&){rejected=true;}check(rejected&&q.frames()==0);
        });
        test("crouch rejects missing camera or animation dependencies",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;auto d=previewCrouchFixture();
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100},&d);
            bool rejected=false;try{p.step(0,0,false,0,false,true);}catch(const std::exception&){rejected=true;}check(rejected&&p.frames()==0);
        });
        test("preview rejects jump without an animation profile",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100});
            bool rejected=false;try{p.step(0,0,false,0,true);}catch(const std::exception&){rejected=true;}check(rejected&&p.frames()==0);
        });
        test("standing preview integrates terrain support movement and release momentum",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100});
            for(unsigned i=0;i<90;++i)p.step(1,0,false,0);
            auto moving=p.state().physics;check(p.frames()==90&&p.terrainContacts()>0&&moving.position.z>110&&std::fabs(moving.position.y-11)<.1f&&moving.velocity.z>5);
            p.step(0,0,false,0);check(p.state().physics.position.z>moving.position.z&&p.state().physics.velocity.z>0);
            for(unsigned i=0;i<45;++i)p.step(0,0,false,0);
            check(std::fabs(p.state().physics.velocity.z)<.01f&&p.stoppedReason().empty());
        });
        test("standing preview slides down a steep real-sampled terrain plane",[&] {
            auto t=previewTerrain(2);bf::Scene scene;bf::ContactMaterials m;bf::SoldierPreview p(t,scene,m,100,1,bf::V3{40,91,100});
            for(unsigned i=0;i<60;++i)p.step(0,0,false,0);
            check(p.stoppedReason().empty()&&p.terrainContacts()>0&&p.state().physics.position.x<39&&p.state().physics.velocity.x<0);
        });
        test("standing preview cannot force constant-speed movement up a steep slope",[&] {
            auto t=previewTerrain(2);bf::Scene scene;bf::ContactMaterials m;bf::SoldierPreview p(t,scene,m,100,1,bf::V3{40,91,100});
            for(unsigned i=0;i<90;++i)p.step(1,0,false,1.57079632679f);
            check(p.stoppedReason().empty()&&p.terrainContacts()>0&&p.state().physics.position.x<40&&p.state().physics.velocity.x<0);
        });
        test("standing preview contacts serialized BSP wall and cannot cross it",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;
            auto mesh=bf::decodeStandardMesh(meshWithCollision({collisionFixture(),collisionFixture()}));
            mesh.bounds={bf::V3{0,-2,-2},bf::V3{0,2,2}};scene.meshes.emplace("wall",std::move(mesh));
            scene.instances.push_back({"wall",bf::transform(bf::V3{100,11,100},bf::V3{0,0,0},bf::V3{1,2,20})});
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{103,11,100});
            for(unsigned i=0;i<120;++i)p.step(1,0,false,-1.57079632679f);
            check(p.stoppedReason().empty()&&p.objectContacts()>0&&p.state().physics.position.x>100&&p.state().physics.position.x<101);
        });
        test("prone tilted collision body cannot crawl through a serialized BSP wall",[&] {
            auto t=previewTerrain(.25f);bf::Scene scene;bf::ContactMaterials m;auto d=previewProneFixture();auto c=previewCameraFixture();
            auto mesh=bf::decodeStandardMesh(meshWithCollision({collisionFixture(),collisionFixture()}));
            mesh.bounds={bf::V3{0,-2,-2},bf::V3{0,2,2}};scene.meshes.emplace("wall",std::move(mesh));
            scene.instances.push_back({"wall",bf::transform(bf::V3{100,36,100},bf::V3{0,0,0},bf::V3{1,4,20})});
            constexpr float heading=-1.57079632679f;
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{103,36.75f,100},&d,&c,heading);
            for(unsigned i=0;i<20;++i)p.step(0,0,false,heading);
            p.step(0,0,false,heading,false,false,true);
            for(unsigned i=0;i<60;++i){p.visualUpdate(1.0f/30);p.step(0,0,false,heading);}
            check(p.pose()==2&&p.state().object.worldTransform().columns[1].x<-.2f);
            auto before=p.objectContacts();
            for(unsigned i=0;i<180;++i){p.step(1,0,false,heading);p.visualUpdate(1.0f/30);}
            check(p.stoppedReason().empty()&&p.pose()==2&&p.objectContacts()>before&&p.state().physics.position.x>100&&p.state().physics.position.x<101);
        });
        test("prone body keeps colliding with a serialized wall while turning",[&] {
            auto t=previewTerrain(.25f);bf::Scene scene;bf::ContactMaterials m;auto d=previewProneFixture();auto c=previewCameraFixture();
            auto mesh=bf::decodeStandardMesh(meshWithCollision({collisionFixture(),collisionFixture()}));
            mesh.bounds={bf::V3{0,-2,-2},bf::V3{0,2,2}};scene.meshes.emplace("wall",std::move(mesh));
            scene.instances.push_back({"wall",bf::transform(bf::V3{100,36,100},bf::V3{0,0,0},bf::V3{1,4,20})});
            constexpr float heading=-1.57079632679f;
            bf::SoldierLookLimits limits{20,14,38,38};
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{103,36.75f,100},&d,&c,heading,&limits);
            for(unsigned i=0;i<20;++i)p.stepInput({});
            bf::SoldierPreviewInput input;input.prone=true;p.stepInput(input);
            for(unsigned i=0;i<60;++i){p.visualUpdate(1.0f/30);p.stepInput({});}
            check(p.pose()==2&&p.state().object.worldTransform().columns[1].x<-.2f);
            auto before=p.objectContacts();
            for(unsigned i=0;i<180;++i){input={};input.forward=1;input.mouseX=i>=100&&i<110?.1f:i>=110&&i<120?-.1f:0;p.stepInput(input);p.visualUpdate(1.0f/30);}
            check(p.stoppedReason().empty()&&p.pose()==2&&p.objectContacts()>before&&p.state().physics.position.x>100&&p.state().physics.position.x<101);
        });
        test("preview render cadence agrees at shared input ticks",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;bf::SoldierPreview a(t,scene,m,100,1,bf::V3{100,11,100}),b(t,scene,m,100,1,bf::V3{100,11,100});
            for(unsigned i=0;i<240;++i)a.update(1.0/60,1,0,false,0);
            for(unsigned i=0;i<a.frames();++i)b.step(1,0,false,0);
            check(a.frames()>=119&&a.frames()<=120&&simd::all(a.state().physics.position==b.state().physics.position)&&a.terrainContacts()==b.terrainContacts());
        });
        test("preview rejects water and unresolved scene shear explicitly",[&] {
            auto t=previewTerrain();bf::Scene scene;bf::ContactMaterials m;bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,0,100});
            p.step(1,0,false,0);check(p.frames()==0&&!p.stoppedReason().empty());
            scene.meshes["wall"].collisionLods={collisionData()};auto matrix=matrix_identity_float4x4;matrix.columns[1].x=.2f;
            scene.instances.push_back({"wall",matrix});bool rejected=false;
            try{bf::SoldierPreview q(t,scene,m,100,1,bf::V3{100,11,100});}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("preview stops before entering an unsupported water frame",[&] {
            auto t=previewTerrain();t.waterLevel=9.99f;bf::Scene scene;bf::ContactMaterials m;
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,11,100});p.step(0,0,false,0);auto before=p.state().physics;auto support=p.state().support;
            p.step(0,0,false,0);check(!p.stoppedReason().empty()&&p.frames()==1&&simd::all(p.state().physics.position==before.position));
            check(p.state().support.flags==support.flags&&p.state().support.airborneTime==support.airborneTime&&simd::all(p.state().support.normal==support.normal));
        });
        test("swim entry uses strict depth threshold and independent camera submersion",[&] {
            using T=bf::SwimTransition;
            check(bf::updateSoldierSwimming(0,0,0,-.43f,1).transition==T::None);
            check(bf::updateSoldierSwimming(0,0,0,-std::nextafter(.43f,1.0f),1).transition==T::Enter);
            check(bf::updateSoldierSwimming(0,0,0,1,-.001f).transition==T::Enter);
            check(bf::updateSoldierSwimming(0,0,0,0,0).transition==T::None);
        });
        test("swim exit uses strict hysteresis and does not clamp while leaving",[&] {
            using T=bf::SwimTransition;
            auto at=bf::updateSoldierSwimming(8,0,0,-.35f,1);check(at.transition==T::None&&at.bodyY==-.4f);
            auto above=bf::updateSoldierSwimming(8,0,0,-std::nextafter(.35f,0.0f),1);check(above.transition==T::Leave&&!above.bodyY);
            check(bf::updateSoldierSwimming(8,0,0,1,1).transition==T::Leave);
        });
        test("swim entry does not snap position until the following update",[&] {
            auto enter=bf::updateSoldierSwimming(0,95,95,93,94);check(enter.transition==bf::SwimTransition::Enter&&!enter.bodyY);
            auto hold=bf::updateSoldierSwimming(8,95,95,93,94);check(hold.bodyY==95-.4f);
        });
        test("swimming is bypassed for absent water or climbing",[&] {
            for(auto flags:{0u,8u}){auto a=bf::updateSoldierSwimming(flags,-1,95,0,0);check(a.transition==bf::SwimTransition::None&&!a.bodyY);}
            auto b=bf::updateSoldierSwimming(0x18,95,95,0,0);check(b.transition==bf::SwimTransition::None&&!b.bodyY);
        });
        test("swim movement adds five times request after ordinary no-contact force",[&] {
            bf::ObjectNode n;bf::RootSoldierFrame f(n,1,100);bf::V3 request={2,0,-4};
            bf::applyRootSoldierLandRequest(f,request);bf::applyRootSoldierSwimRequest(f,request);
            check(simd::all(f.physics.acceleration==request*5.75f)&&simd::all(f.response.surfaceSpeed==request));
            f.physics.acceleration={1,2,3};f.response.count=1;bf::applyRootSoldierLandRequest(f,request);bf::applyRootSoldierSwimRequest(f,request);
            check(simd::all(f.physics.acceleration==bf::V3{11,2,-17}));
        });
        test("water callback updates support normal without granting land jump support",[&] {
            bf::SoldierSupport s;bf::SoldierResponse r(1);s.collision(r,{0,1,0},true,1);
            check(s.terrain&&s.normal.y==1&&!s.hasContact()&&r.count==0);
        });
        test("immersion uses transformed first five collision points",[&] {
            bf::SoldierCollisionPoints body;simd::float3x3 identity=matrix_identity_float3x3;
            check(std::fabs(bf::soldierImmersion(body,identity,{0,94.6f,0},95)-1.4f)<.00001f);
            check(bf::soldierImmersion(body,identity,{0,96,0},95)==0);
            // Ninety-degree roll exposes the inner ring, not the outer 12 points.
            simd::float3x3 roll{bf::V3{0,1,0},bf::V3{-1,0,0},bf::V3{0,0,1}};
            check(std::fabs(bf::soldierImmersion(body,roll,{0,95,0},95)-.2f)<.00001f);
        });
        test("geometry drag is quadratic and uses projected local cross sections",[&] {
            bf::PositionalPhysics p;p.velocity={10,0,0};p.applyAdvancedDrag({0,0,0},matrix_identity_float3x3,{0,0,0},{2,4,8},0,1,100);
            check(std::fabs(p.acceleration.x+25.12f)<.00001f&&p.acceleration.y==0&&p.acceleration.z==0);
            bf::PositionalPhysics q;q.velocity={20,0,0};q.applyAdvancedDrag({0,0,0},matrix_identity_float3x3,{0,0,0},{2,4,8},0,1,100);
            check(q.acceleration.x==p.acceleration.x*4);
        });
        test("immersed drag interpolates relative velocity before squaring and caps depth",[&] {
            bf::PositionalPhysics a,b,c,d;for(auto* p:{&a,&b,&c,&d})p->velocity={10,0,0};
            a.applyAdvancedDrag({0,0,0},matrix_identity_float3x3,{0,0,0},{2,4,8},0,1,100);
            b.applyAdvancedDrag({0,0,0},matrix_identity_float3x3,{0,0,0},{2,4,8},2,1,100);
            c.applyAdvancedDrag({0,0,0},matrix_identity_float3x3,{0,0,0},{2,4,8},4,1,100);
            d.applyAdvancedDrag({0,0,0},matrix_identity_float3x3,{0,0,0},{2,4,8},40,1,100);
            check(std::fabs(b.acceleration.x/a.acceleration.x-169)<.0001f);
            check(std::fabs(c.acceleration.x/a.acceleration.x-625)<.0001f&&simd::all(c.acceleration==d.acceleration));
        });
        test("geometry drag rotates with body and respects wind",[&] {
            simd::float3x3 turn{bf::V3{0,0,-1},bf::V3{0,1,0},bf::V3{1,0,0}};bf::PositionalPhysics a,b;
            a.velocity={10,0,0};a.applyAdvancedDrag({0,0,0},turn,{0,0,0},{2,4,8},0,1,100);
            check(std::fabs(a.acceleration.x+6.28f)<.00001f);
            b.velocity={10,0,0};b.applyAdvancedDrag({10,0,0},turn,{0,0,0},{2,4,8},0,1,100);check(simd::all(b.acceleration==bf::V3{0,0,0}));
        });
        test("geometry drag does not normalize nonunit basis or inject velocity",[&] {
            bf::PositionalPhysics p;p.velocity={1,2,3};auto velocity=p.velocity;
            simd::float3x3 basis{bf::V3{2,0,0},bf::V3{0,3,0},bf::V3{0,0,4}};
            p.applyAdvancedDrag({0,0,0},basis,{0,0,0},{2,2,2},0,1,100);auto a=p.acceleration;
            p.acceleration={0,0,0};p.applyAdvancedDrag({0,0,0},matrix_identity_float3x3,{0,0,0},{2,2,2},0,1,100);
            check(simd::all(a==p.acceleration)&&simd::all(velocity==p.velocity));
        });
        test("water color uses byte truncation depth fade and distinct dry-side alpha",[&] {
            bf::WaterAppearance w{};w.shallow={.95f,1,.85f};w.deep={.5f,.5f,.5f};w.alphaDepth=3;w.colorDepth=6;w.shallowAlpha=.1f;
            check(w.vertexColor(0,0).w==0);check(w.vertexColor(0,.001f).w==25.0f/255);
            auto half=w.vertexColor(0,-1.5f);check(half.w==127.0f/255&&half.x==213.0f/255&&half.y==223.0f/255&&half.z==194.0f/255);
            check(w.vertexColor(0,-3).w==1);check(simd::all(w.vertexColor(0,-6)==simd::float4{127.0f/255,127.0f/255,127.0f/255,1}));
            check(simd::all(w.vertexColor(0,-60)==w.vertexColor(0,-6)));
        });
        test("connected swim floats with finite gravity drag and no invented ground support",[&] {
            auto t=previewTerrain();t.waterLevel=30;bf::Scene scene;bf::ContactMaterials m;auto d=previewSwimFixture();auto c=previewCameraFixture();bf::SoldierLookLimits l{20,14,38,38};
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,29.4f,100},&d,&c,0,&l,true);
            for(unsigned i=0;i<900;++i){p.stepInput({});p.visualUpdate(1.0f/60);p.visualUpdate(1.0f/60);}
            check(p.frames()==900&&p.stoppedReason().empty()&&p.lowerAnimation()->name()=="Lb_Floating");
            check(p.state().physics.position.y>29.4f&&p.state().physics.position.y<29.6f&&p.cameraWorld().columns[3].y>30);
            check(p.state().underWater>1&&!p.state().support.hasContact()&&p.terrainContacts()==0);
        });
        test("connected swim suppresses jump crouch prone and slows after release",[&] {
            auto t=previewTerrain();t.waterLevel=30;bf::Scene scene;bf::ContactMaterials m;auto d=previewSwimFixture();auto c=previewCameraFixture();bf::SoldierLookLimits l{20,14,38,38};
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,29.4f,80},&d,&c,0,&l,true);
            for(unsigned i=0;i<300;++i){bf::SoldierPreviewInput in;in.forward=1;in.jump=i>0;in.crouch=i>0;in.prone=i>0;p.stepInput(in);p.visualUpdate(1.0f/30);}
            check(p.jumps()==0&&p.pose()==0&&p.lowerAnimation()->name()=="Lb_SwimForward");
            float speed=p.state().physics.velocity.z;check(speed>1&&speed<4);
            p.stepInput({});check(p.state().physics.velocity.z>0);
            for(unsigned i=0;i<120;++i){p.stepInput({});p.visualUpdate(1.0f/30);}
            check(std::fabs(p.state().physics.velocity.z)<.05f&&p.lowerAnimation()->name()=="Lb_Floating");
        });
        test("connected shoreline enters swims backwards and returns to terrain support",[&] {
            auto t=previewTerrain(.125f);t.waterLevel=30;bf::Scene scene;bf::ContactMaterials m;auto d=previewSwimFixture();auto c=previewCameraFixture();bf::SoldierLookLimits l{20,14,38,38};
            bf::SoldierPreview p(t,scene,m,100,1,bf::V3{175,32.875f,100},&d,&c,-1.57079632679f,&l,true);
            bool entered=false,leaving=false;int start=-1;
            for(int i=0;i<1300;++i){bf::SoldierPreviewInput in;in.forward=start<0||i-start<180?1:-1;p.stepInput(in);p.visualUpdate(1.0f/30);
                if(!entered&&(p.lowerAnimation()->flags()&8)){entered=true;start=i;}
                leaving|=p.lowerAnimation()->name()=="Lb_EndSwim";
                if(leaving&&!(p.lowerAnimation()->flags()&8)&&p.state().support.hasContact())break;}
            check(entered&&leaving&&p.stoppedReason().empty()&&!(p.lowerAnimation()->flags()&8)&&p.state().support.hasContact());
        });
        test("swim sideways request survives while lower animation remains floating",[&] {
            auto t=previewTerrain();t.waterLevel=30;bf::Scene scene;bf::ContactMaterials m;auto d=previewSwimFixture();auto c=previewCameraFixture();bf::SoldierLookLimits l{20,14,38,38};
            for(float side:{-1.0f,1.0f}) {
                bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,29.4f,100},&d,&c,0,&l,true);
                for(unsigned i=0;i<90;++i){p.stepInput({});p.visualUpdate(1.0f/30);}
                auto start=p.state().physics.position;
                for(unsigned i=0;i<180;++i){bf::SoldierPreviewInput in;in.strafe=side;p.stepInput(in);p.visualUpdate(1.0f/30);}
                auto delta=p.state().physics.position-start;
                check(p.stoppedReason().empty()&&delta.x*side>5&&std::fabs(delta.z)<.001f&&p.jumps()==0);
                check(p.lowerAnimation()->name()=="Lb_Floating");
                float speed=p.state().physics.velocity.x;p.stepInput({});check(p.state().physics.velocity.x*speed>0);
                for(unsigned i=0;i<120;++i){p.stepInput({});p.visualUpdate(1.0f/30);}
                check(std::fabs(p.state().physics.velocity.x)<.05f&&p.lowerAnimation()->name()=="Lb_Floating");
            }
        });
        test("swim diagonal requests retain both axes and never enable ground actions",[&] {
            auto t=previewTerrain();t.waterLevel=30;bf::Scene scene;bf::ContactMaterials m;auto d=previewSwimFixture();auto c=previewCameraFixture();bf::SoldierLookLimits l{20,14,38,38};
            for(float side:{-1.0f,1.0f})for(float forward:{-1.0f,1.0f}) {
                bf::SoldierPreview p(t,scene,m,100,1,bf::V3{100,29.4f,100},&d,&c,0,&l,true);
                for(unsigned i=0;i<90;++i){p.stepInput({});p.visualUpdate(1.0f/30);}
                for(unsigned i=0;i<180;++i){bf::SoldierPreviewInput in;in.forward=forward;in.strafe=side;in.jump=in.crouch=in.prone=true;p.stepInput(in);p.visualUpdate(1.0f/30);}
                auto delta=p.state().physics.position-bf::V3{100,29.4f,100};
                check(delta.x*side>3&&delta.z*forward>3&&p.jumps()==0&&p.pose()==0&&p.stoppedReason().empty());
                check(p.lowerAnimation()->name()==(forward>0?"Lb_SwimForward":"Lb_SwimBackward"));
            }
        });
        test("water half-vector cube uses retail face axes byte encoding and shared edges",[&] {
            bf::WaterAppearance w{};w.light={0,0,0};w.streak=1;auto faces=w.halfVectorCube();
            auto pixel=[&](unsigned face,unsigned x,unsigned y){auto& p=faces[face].rgba;size_t i=(y*64+x)*4;return std::array<uint8_t,4>{p[i],p[i+1],p[i+2],p[i+3]};};
            // Light zero reduces to the cube ray. Components are +/-1/sqrt(3).
            check(pixel(0,0,0)==(std::array<uint8_t,4>{201,201,201,255}));
            check(pixel(1,0,0)==(std::array<uint8_t,4>{54,201,54,255}));
            for(unsigned i=0;i<64;++i){check(pixel(0,0,i)==pixel(4,63,i));check(pixel(0,63,i)==pixel(5,0,i));}
            for(auto& f:faces){check(f.width==64&&f.height==64&&f.rgba.size()==16384);for(size_t p=3;p<f.rgba.size();p+=4)check(f.rgba[p]==255);}
        });
        test("water streak scales light height before half-vector normalization",[&] {
            bf::WaterAppearance a{},b{},c{};a.light={-.3f,.5f,-.65f};a.streak=.001f;
            b=a;b.light.y*=a.streak;b.streak=1;c=a;c.streak=1;
            auto x=a.halfVectorCube(),y=b.halfVectorCube(),z=c.halfVectorCube();bool differs=false;
            for(unsigned i=0;i<6;++i){check(x[i].rgba==y[i].rgba);differs|=x[i].rgba!=z[i].rgba;}check(differs);
        });
        test("water specular color truncates and mip bias tracks camera distance",[&] {
            bf::WaterAppearance w{};w.specular={.75f,.73f,.78f};
            check(simd::all(w.specularColor()==bf::V3{191.0f/255,186.0f/255,198.0f/255}));
            check(bf::WaterAppearance::normalMipBias(95,95)==-5);
            check(bf::WaterAppearance::normalMipBias(105,95)==std::nextafter(-2.0f,0.0f)&&bf::WaterAppearance::normalMipBias(85,95)==std::nextafter(-2.0f,0.0f));
            check(bf::WaterAppearance::normalMipBias(115,95)==0);
            w.normalScroll=.01f;w.normalDirection={-1,0};bf::WaterScroll scroll;scroll.advance(150,w);
            check(simd::all(scroll.normalOffset(w)==simd::float2{-.5f,0}));
        });
        test("swim display cadence and explicit physics ticks agree",[&] {
            auto t=previewTerrain();t.waterLevel=30;bf::Scene scene;bf::ContactMaterials m;auto d=previewSwimFixture();auto c=previewCameraFixture();bf::SoldierLookLimits l{20,14,38,38};
            bf::SoldierPreview a(t,scene,m,100,1,bf::V3{100,29.4f,80},&d,&c,0,&l,true),b(t,scene,m,100,1,bf::V3{100,29.4f,80},&d,&c,0,&l,true);
            for(unsigned i=0;i<600;++i){bf::SoldierPreviewInput in;in.forward=i<300?1:0;
                a.updateInput(1.0/60,[&]{return in;});while(b.frames()<a.frames())b.stepInput(in);b.visualUpdate(1.0f/60);
                check(simd::all(a.state().physics.position==b.state().physics.position)&&a.lowerAnimation()->phase==b.lowerAnimation()->phase&&a.state().underWater==b.state().underWater);}
        });
        test("CON placement pitches about the yawed local axis",[&] {
            auto m=bf::placementTransform({12,34,56},{90,30,0});
            check(simd::length(m.columns[2].xyz-bf::V3{.8660254f,-.5f,0})<.00001f);
            check(simd::all(m.columns[3].xyz==bf::V3{12,34,56}));
            check(std::fabs(bf::transform({12,34,56},{90,30,0}).columns[2].y)<.00001f);
        });
        test("CON child offsets follow the parent's recovered rotation",[&] {
            auto parent=bf::placementTransform({10,20,30},{90,30,0});
            auto child=bf::originalMatrixMultiply(bf::placementTransform({0,0,4},{0,0,0}),parent);
            check(simd::length(child.columns[3].xyz-bf::V3{13.4641016f,18,30})<.00001f);
        });
        test("CON placement preserves authored nonuniform scale and height",[&] {
            auto m=bf::placementTransform({1,200,3},{31,17,-23},{2,3,4});
            for(unsigned i=0;i<3;++i)check(std::fabs(simd::length(m.columns[i].xyz)-float(i+2))<.00001f);
            check(m.columns[3].y==200&&std::fabs(simd::dot(m.columns[0].xyz,m.columns[1].xyz))<.00001f);
        });
        const bf::SoldierLadderGeometry ladderGeometry{bf::placementTransform({0,5,0},{0,0,0}),{{-1,-5,-.1f},{1,5,.1f}}};
        auto ladderGround=[](float,float){return 0.0f;};
        test("Ladder contact needs both original material and ladder group",[&] {
            bf::SoldierLadder l;l.collision(nullptr,192);check(!l.target);
            l.collision(&ladderGeometry,191);check(!l.target);l.collision(&ladderGeometry,196);check(!l.target);
            l.collision(&ladderGeometry,192);check(l.target==&ladderGeometry&&l.contactMaterial==192);
            l.collision(&ladderGeometry,195);check(l.contactMaterial==192);
        });
        test("Ladder attachment clamps and retains local lateral position",[&] {
            float x=-4711;auto a=bf::ladderClosestPosition({4,3,-2},x,ladderGeometry);
            check(x==.6f&&simd::length(a-bf::V3{.6f,3,-.48f})<.000001f);
            auto b=bf::ladderClosestPosition({-4,7,3},x,ladderGeometry);
            check(x==.6f&&simd::length(b-bf::V3{.6f,7,-.48f})<.000001f);
        });
        test("Ladder mount requires forward input and the original facing threshold",[&] {
            for(auto [throttle,forward]:std::vector<std::pair<float,bf::V3>>{{0,bf::V3{0,0,1}},{-1,bf::V3{0,0,1}},{1,bf::V3{0,0,.8f}},{1,bf::V3{0,0,-1}}}) {
                bf::SoldierLadder l;l.collision(&ladderGeometry,193);
                auto r=l.input(bf::placementTransform({0,1,-.5f},{0,0,0}),forward,throttle,false,0,"Lb_Stand",ladderGround);
                check(!r.entered&&!l.target&&!l.excludesLadders&&!r.poseWritten);
            }
            bf::SoldierLadder l;l.collision(&ladderGeometry,195);
            auto r=l.input(bf::placementTransform({0,1,-.5f},{0,0,0}),{0,0,1},1,false,0,"Lb_Stand",ladderGround);
            check(r.entered&&!r.exited&&r.poseWritten&&l.target&&l.excludesLadders&&simd::all(r.forward==bf::V3{0,1,0}));
        });
        test("Ladder top approach lowers the body before attaching",[&] {
            bf::SoldierLadder l;l.collision(&ladderGeometry,192);
            auto r=l.input(bf::placementTransform({0,10.5f,.5f},{180,0,0}),{0,0,-1},1,false,0,"Lb_Stand",ladderGround);
            check(r.entered&&!r.exited&&r.world.columns[3].y==8.5f&&l.target);
        });
        test("Ladder movement follows existing pitch without adding strafing",[&] {
            bf::SoldierLadder l;l.target=&ladderGeometry;l.excludesLadders=true;
            auto body=bf::placementTransform({0,5,-.48f},{0,0,0});
            auto r=l.input(body,{0,0,1},1,false,-1,"Lb_ClimbLadder1",ladderGround);check(r.throttle==-1&&!r.exited);
            r=l.input(body,{0,0,1},-1,false,1,"Lb_ClimbLadder1",ladderGround);check(r.throttle==1);
            r=l.input(body,{0,0,1},0,false,1,"Lb_ClimbLadderIdle1",ladderGround);check(r.throttle==0);
        });
        test("Ladder bottom release uses strict height and downward direction",[&] {
            bf::SoldierLadder l;l.target=&ladderGeometry;l.excludesLadders=true;
            auto body=bf::placementTransform({0,1,-.48f},{0,0,0});
            auto r=l.input(body,{0,0,1},1,false,0,"Lb_ClimbLadder1",ladderGround);check(!r.exited);
            r=l.input(body,{0,0,1},-1,false,0,"Lb_ClimbLadder1B",ladderGround);
            check(r.exited&&!l.target&&!l.excludesLadders&&l.lateral==-4711&&r.world.columns[3].y==1);
        });
        test("Ladder top release steps two units up and one body-forward",[&] {
            bf::SoldierLadder l;l.target=&ladderGeometry;l.excludesLadders=true;
            auto body=bf::placementTransform({0,9.3f,-.48f},{0,0,0});
            auto r=l.input(body,{0,0,1},1,false,0,"Lb_ClimbLadder1",ladderGround);
            check(r.exited&&!l.target&&std::fabs(r.world.columns[3].y-11.3f)<.000001f&&std::fabs(r.world.columns[3].z-.52f)<.000001f);
        });
        test("Ladder jump releases and consumes the jump action",[&] {
            bf::SoldierLadder l;l.target=&ladderGeometry;l.excludesLadders=true;
            auto r=l.input(bf::placementTransform({0,5,-.48f},{0,0,0}),{0,0,1},0,true,0,"Lb_ClimbLadderIdle1",ladderGround);
            check(r.exited&&!r.jump&&!l.target&&simd::all(r.forward==bf::V3{0,0,1}));
        });
        test("Ladder completion and exit animation branches retain original gates",[&] {
            bf::SoldierLadder l;l.target=&ladderGeometry;l.excludesLadders=true;
            auto body=bf::placementTransform({0,9.3f,-.48f},{0,0,0});
            auto r=l.input(body,{0,0,1},0,false,0,"Lb_ClimbLadderExit",ladderGround);check(!r.exited&&r.throttle==1);
            r=l.input(body,{0,0,1},0,false,0,"StopClimbing",ladderGround);check(r.exited&&!l.target);
        });
        test("BFV growth reads mixed-case map and plant properties",[] {
            const std::string xml=R"(<WRAPPER_TREE><underGrowth viewdistance="60" MATERIALMAPFILENAME="level/growth/Field">
                <materials><juicyGrass><types><tuft GEOMETRYNAME="Tuft" normalSCALE="0.4"/></types></juicyGrass></materials>
                </underGrowth></WRAPPER_TREE>)";
            const auto field=bf::readBfvGrowthConfig(Bytes(xml.begin(),xml.end()),"underGrowth");
            check(field.number("viewDistance",70)==60&&field.materialMapPath("map","default")=="map/growth/field.raw");
            check(field.materials[3].at(0).name=="tuft"&&field.materials[3].at(0).normalScale==.4f);
        });
        test("DDS RGB565 ignores a linear-size field when row pitch is absent",[&] {
            auto b=ddsFixture();set(b,8,0x81007);set(b,12,1);set(b,16,2);set(b,20,0x80000);set(b,80,64);set(b,84,0);set(b,88,16);
            set(b,92,0xf800);set(b,96,0x7e0);set(b,100,0x1f);b.resize(132);b[128]=0;b[129]=248;b[130]=224;b[131]=7;
            check(bf::decodeDDS(b).rgba==Bytes({255,0,0,255,0,255,0,255}));
        });
        test("DDS preserves supplied mip pixels instead of regenerating them",[&] {
            auto b=ddsFixture();set(b,8,0xa1007);set(b,28,3);b.insert(b.end(),{224,7,0,0,0,0,0,0,31,0,0,0,0,0,0,0});
            auto m=bf::decodeDDSMipmaps(b);check(m.size()==3&&m[0].width==4&&m[1].width==2&&m[2].width==1);
            check(m[0].rgba[0]==255&&m[1].rgba[1]==255&&m[2].rgba[2]==255);
            b.pop_back();bool rejected=false;try{bf::decodeDDSMipmaps(b);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("DDS rejects mip chains extending past one pixel",[&] {
            auto b=ddsFixture();set(b,8,0xa1007);set(b,28,4);b.insert(b.end(),24,0);bool rejected=false;
            try{bf::decodeDDSMipmaps(b);}catch(const std::exception&){rejected=true;}check(rejected);
        });
        test("water texture scroll preserves signed wrap and separate layer directions",[&] {
            bf::WaterAppearance w{};w.scroll1=.03f;w.scroll2=-.03f;w.normalScroll=.01f;w.direction1={1,0};w.direction2={0,1};
            bf::WaterScroll clock;clock.advance(50,w);auto o=clock.offsets(w);
            check(o.x==.5f&&o.y==0&&o.z==0&&o.w==-.5f&&clock.normal==.5f);
            auto before=clock;clock.advance(0,w);check(clock.layer1==before.layer1&&clock.layer2==before.layer2);
        });
        test("preview settings read retail literal mass and drag without defaults",[&] {
            auto s=bf::SoldierPreviewSettings::load("rem ObjectTemplate.mass 1\nObjectTemplate.mass 100\nOBJECTTEMPLATE.DRAG 1.0\n");check(s.mass==100&&s.drag==1);
            for(auto text:{"ObjectTemplate.mass 100", "ObjectTemplate.mass 0\nObjectTemplate.drag 1", "ObjectTemplate.mass variable\nObjectTemplate.drag 1"}) {
                bool rejected=false;try{bf::SoldierPreviewSettings::load(text);}catch(const std::exception&){rejected=true;}check(rejected);
            }
        });
        std::filesystem::remove(path);std::cout<<count<<" tests passed\n";
    } catch (const std::exception& e) {std::filesystem::remove(path);std::cerr<<e.what()<<'\n';return 1;}
}
