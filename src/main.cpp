// SPDX-License-Identifier: GPL-3.0-or-later
#include "rfa.hpp"
#include "scene.hpp"
#include "vehicle_model.hpp"
#include "vehicle_physics.hpp"
#include "vehicle_graph.hpp"
#include "vehicle_entry.hpp"
#include "jeep_terrain_trial.hpp"
#include "jeep_live.hpp"
#include "vehicle_audio.hpp"
#include "soldier_motion.hpp"
#include "soldier_preview.hpp"
#include "environment.hpp"
#include "animation_profile.hpp"
#include "soldier_response.hpp"
#include "soldier_collision.hpp"
#include "soldier_terrain.hpp"
#include "soldier_object.hpp"
#include "collision_transform.hpp"
#include "object_graph.hpp"
#include "collision_geometry.hpp"
#include "object_grid.hpp"
#include "object_schedule.hpp"
#include "object_routing.hpp"
#include "materials.hpp"
#include "simulation_timing.hpp"
#include "positional_physics.hpp"
#include <cmath>
#include "terrain.hpp"
#include <algorithm>
#include <iostream>
#include <sstream>
#include <regex>
#include <set>

int main(int argc, char** argv) {
    try {
        if (argc < 3) {
            std::cerr << "BF1942 native ARM64 asset tools\nUsage:\n  bfassets list ARCHIVE\n  bfassets cat ARCHIVE ASSET\n  bfassets verify DATA_DIRECTORY\n  bfassets audit-level BASE_MAP_ARCHIVE\n  bfassets physics-inventory BASE_MAP_ARCHIVE\n  bfassets motion-trace standing\n  bfassets contact-trace fixture\n  bfassets collision-points recovered\n  bfassets terrain-contact-probe BASE_MAP_ARCHIVE\n  bfassets material-map-inventory BASE_MAP_ARCHIVE\n  bfassets material-contact-profile BASE_MAP_ARCHIVE\n  bfassets object-collision-audit BASE_MAP_ARCHIVE\n  bfassets object-transform-audit BASE_MAP_ARCHIVE\n  bfassets object-hierarchy-audit BASE_MAP_ARCHIVE\n  bfassets object-geometry-audit BASE_MAP_ARCHIVE\n  bfassets object-grid-audit BASE_MAP_ARCHIVE\n  bfassets object-binary-grid-audit BASE_MAP_ARCHIVE\n  bfassets object-bounds-routing-audit BASE_MAP_ARCHIVE\n  bfassets object-lifecycle-audit BASE_MAP_ARCHIVE\n  bfassets terrain-response-trace BASE_MAP_ARCHIVE fixture\n  bfassets soldier-preview-trace BASE_MAP_ARCHIVE fixture\n";
            std::cerr<<"  bfassets upright-animation-profile BASE_MAP_ARCHIVE\n  bfassets soldier-jump-preview-trace BASE_MAP_ARCHIVE fixture\n  bfassets soldier-crouch-preview-trace BASE_MAP_ARCHIVE fixture\n";
            std::cerr<<"  bfassets land-animation-profile BASE_MAP_ARCHIVE\n  bfassets soldier-prone-preview-trace BASE_MAP_ARCHIVE fixture\n  bfassets soldier-look-preview-trace BASE_MAP_ARCHIVE fixture\n";
            std::cerr<<"  bfassets vehicle-model-audit BASE_MAP_ARCHIVE\n  bfassets jeep-component-audit BASE_MAP_ARCHIVE\n  bfassets jeep-terrain-trace BASE_MAP_ARCHIVE\n  bfassets jeep-drive-trace BASE_MAP_ARCHIVE\n";
            return 2;
        }
        std::string command=argv[1];
        if(command=="vehicle-pair-trace") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto loaded=bf::VehicleModels::load(v,t.prefix);auto first=std::find_if(loaded.vehicles.begin(),loaded.vehicles.end(),[](const auto& m){return m.name=="willy";});
            bf::demand(first!=loaded.vehicles.end(),"No Willy for pair fixture");auto willy=*first;
            std::fill(t.heights.begin(),t.heights.end(),120);std::fill(t.heightSamples.begin(),t.heightSamples.end(),uint16_t(120*256/t.yScale));std::fill(t.packedMaterials.begin(),t.packedMaterials.end(),0);
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::Scene scene;
            auto common=v.text("objects/soldiers/common/commonsoldierdata.inc");auto settings=bf::SoldierPreviewSettings::load(common);
            auto cameras=bf::SoldierPoseCameras::load(common);auto animations=bf::loadMovementAnimations(v);auto limits=bf::SoldierLookLimits::load(common);
            std::cout.precision(9);
            for(const std::string scenario:{"parked","head_on","glancing","separated"}) {
                auto models=loaded;models.vehicles.assign(2,willy);
                models.vehicles[0].world=bf::placementTransform(bf::V3{1024,122,1024},bf::V3{0,0,0});
                models.vehicles[1].world=bf::placementTransform(bf::V3{scenario=="glancing"?1025.f:(scenario=="separated"?1034.f:1024.f),122,scenario=="head_on"?1034.f:1036.f},bf::V3{scenario=="head_on"?180.f:0.f,0,0});
                bf::JeepLiveWorld world(models,t,scene,materials.materials);
                bf::SoldierPreview soldier(t,scene,materials.materials,settings.mass,settings.drag,bf::V3{1022.8f,121,1023},&animations.definitions,&cameras,0,&limits,true);
                for(unsigned i=0;i<300;++i)world.step(soldier,{});
                auto& a=world.jeeps[0]->physics;auto& b=world.jeeps[1]->physics;
                bf::demand(a.body.sleepiness==0&&b.body.sleepiness==0,"Pair fixture failed to settle");
                auto start=b.body.linear.position;
                if(scenario=="head_on") {
                    a.body.linear.velocity={0,0,8};b.body.linear.velocity={0,0,-8};a.body.sleepiness=b.body.sleepiness=100;
                }else {bf::JeepLiveInput enter;enter.use=true;world.step(soldier,enter);bf::demand(world.driving(),"Pair fixture entry failed");}
                bool woken=false;float targetSpeed=0,rotation=0,minSeparation=10000;
                for(unsigned i=0;i<240;++i) {
                    bf::JeepLiveInput input;if(scenario!="head_on")input.soldier.forward=1;world.step(soldier,input);
                    woken|=b.body.sleepiness!=0;targetSpeed=std::max(targetSpeed,simd::length(b.body.linear.velocity));
                    rotation=std::max(rotation,simd::length(b.body.angular.velocity));minSeparation=std::min(minSeparation,simd::length(b.body.linear.position-a.body.linear.position));
                    for(auto& jeep:world.jeeps)bf::demand(simd::all(simd::isfinite(jeep->physics.body.linear.position))&&simd::all(simd::isfinite(jeep->physics.body.linear.velocity)),"Nonfinite pair state");
                }
                std::cout<<"scenario="<<scenario<<" contacts="<<world.vehiclePairContacts()<<" checks="<<world.vehiclePairChecks()<<" target_woke="<<woken<<" target_speed="<<targetSpeed<<" target_displacement="<<simd::length(b.body.linear.position-start)<<" target_rotation="<<rotation<<" minimum_separation="<<minSeparation<<'\n';
                if(scenario=="separated")bf::demand(world.vehiclePairContacts()==0&&!woken&&simd::length(b.body.linear.position-start)==0,"Separated vehicle changed");
                else {
                    bf::demand(world.vehiclePairContacts()>0&&world.vehiclePairChecks()>1,"Vehicle pair did not query original meshes repeatedly");
                    bf::demand(woken&&targetSpeed>.1f&&simd::length(b.body.linear.position-start)>.1f,"Target did not receive physical response");
                    if(scenario=="parked"||scenario=="head_on")bf::demand(a.body.linear.position.z<b.body.linear.position.z,"Vehicles passed through each other");
                }
            }
            for(const std::string name:{"defgun","aa_allies","sherman","m3a1","corsair","zero","daihatsu"}) {
                auto other=std::find_if(loaded.vehicles.begin(),loaded.vehicles.end(),[&](const auto& m){return m.name==name;});
                bf::demand(other!=loaded.vehicles.end(),"Missing vehicle pair fixture");
                auto models=loaded;models.vehicles={willy,*other};
                models.vehicles[0].world=bf::placementTransform(bf::V3{1024,122,1024},bf::V3{0,0,0});
                // The defense-gun barrel is authored >5 m above its origin.
                // Put its original collision parts at bonnet height for this
                // isolated fixture (the actual map placements are unchanged).
                const float mountY=name=="defgun"?114.f:120.f;
                models.vehicles[1].world=bf::placementTransform(bf::V3{1024,mountY,1036},bf::V3{0,0,0});
                bf::JeepLiveWorld world(models,t,scene,materials.materials);
                bf::SoldierPreview soldier(t,scene,materials.materials,settings.mass,settings.drag,bf::V3{1022.8f,121,1023},&animations.definitions,&cameras,0,&limits,true);
                for(unsigned i=0;i<300;++i)world.step(soldier,{});
                auto targetStart=world.dynamics(1).body.linear.position;
                bf::JeepLiveInput input;input.use=true;world.step(soldier,input);bf::demand(world.driving(),"Vehicle fixture entry failed");
                input.use=false;input.soldier.forward=1;
                for(unsigned i=0;i<240;++i)world.step(soldier,input);
                const auto position=world.jeeps.front()->physics.body.linear.position;
                std::cout<<"scenario="<<name<<" contacts="<<world.vehiclePairContacts()<<" checks="<<world.vehiclePairChecks()<<" source_z="<<position.z<<" target_displacement="<<simd::length(world.dynamics(1).body.linear.position-targetStart)<<'\n';
                bf::demand(world.vehiclePairContacts()>0&&world.vehiclePairChecks()>1,"Original vehicle meshes failed to contact");
                if(name=="defgun"||name=="aa_allies")bf::demand(position.z<1100,"Authored gun contact did not affect jeep travel");
                else bf::demand(simd::length(world.dynamics(1).body.linear.position-targetStart)>.01f,"Mobile target did not receive collision response");
            }
            return 0;
        }
        if(command=="jeep-exit-trace") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto models=bf::VehicleModels::load(v,t.prefix);auto original=std::find_if(models.vehicles.begin(),models.vehicles.end(),[](const auto& m){return m.name=="willy";});
            bf::demand(original!=models.vehicles.end(),"No Willy for exit fixture");auto willy=*original;models.vehicles.assign(3,willy);
            for(size_t i=0;i<3;++i){
                models.vehicles[i].spawnPlacement.reset(); // The fixture places each chassis directly.
                models.vehicles[i].world=bf::placementTransform(bf::V3{1024+20.f*float(i),122,1024},bf::V3{0,0,0});
            }
            // Controlled placements and flat terrain isolate exit obstruction;
            // the models, collision meshes, exit offsets and controller are retail.
            std::fill(t.heights.begin(),t.heights.end(),120);
            std::fill(t.heightSamples.begin(),t.heightSamples.end(),uint16_t(120*256/t.yScale));
            std::fill(t.packedMaterials.begin(),t.packedMaterials.end(),0);
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::Scene scene;
            auto common=v.text("objects/soldiers/common/commonsoldierdata.inc");auto settings=bf::SoldierPreviewSettings::load(common);
            auto cameras=bf::SoldierPoseCameras::load(common);auto animations=bf::loadMovementAnimations(v);auto limits=bf::SoldierLookLimits::load(common);
            for(unsigned scenario=0;scenario<6;++scenario) {
                const unsigned blockedSides=scenario%3;
                const bool authoredAlternate=scenario>=3;
                if(authoredAlternate){
                    // Exercise a modded PCO on the installed Willy. The rear
                    // exit is deliberately distinct from both side probes.
                    models.vehicles[0].nodes[0].properties["altsoldierexitposition"]="0/2/-5";
                }
                bf::JeepLiveWorld world(models,t,scene,materials.materials);
                bf::SoldierPreview soldier(t,scene,materials.materials,settings.mass,settings.drag,bf::V3{1022.8f,121,1023},&animations.definitions,&cameras,0,&limits,true);
                for(unsigned i=0;i<300;++i)world.step(soldier,{});
                bf::JeepLiveInput use;use.use=true;world.step(soldier,use);bf::demand(world.driving(),"Exit fixture entry failed");
                for(unsigned i=0;i<31;++i)world.step(soldier,{});
                auto& driven=world.jeeps[0]->physics;auto owner=driven.graph.nodes[0]->object.worldTransform();
                auto move=[&](unsigned index,bf::V3 offset){
                    auto& body=world.jeeps[index]->physics;auto& root=body.graph.nodes[0]->object;
                    root.world=owner;auto p=bf::originalTransformPoint(owner,offset);root.setPhysicsPosition(p);body.body.linear.position=p;
                };
                if(blockedSides>=1)move(1,bf::V3{-2,0,0});
                if(blockedSides==2)move(2,bf::V3{2,0,0});
                // No intervening world/grid update: exit must use current poses.
                world.step(soldier,use);
                if(blockedSides==2) {
                    bf::demand(world.driving()&&soldier.seated()&&world.status()=="Exit blocked","Two blocked exits did not retain driver");
                    move(1,bf::V3{-20,0,0});world.step(soldier,use);
                    bf::demand(!world.driving()&&!soldier.seated(),"Cleared blocker left stale exit collision or use cooldown");
                }else bf::demand(!world.driving()&&!soldier.seated(),"Clear or alternate exit rejected");
                auto local=bf::originalTransformPoint(bf::originalRigidInverse(owner),soldier.state().object.worldPosition());
                if(authoredAlternate&&blockedSides==1){
                    bf::demand(simd::length(local-bf::V3{0,2,-5})<.1f,"Clear mirrored probe did not select the authored alternate exit transform");
                }else bf::demand(blockedSides==1?local.x>0:local.x<0,"Wrong exit side selected");
                std::cout<<"scenario="<<scenario<<" exited=1 side="<<(blockedSides==1?(authoredAlternate?"custom":"mirrored"):"primary")<<" blocked_retry="<<(blockedSides==2)<<" current_pose=1\n";
            }
            return 0;
        }
        if(command=="vehicle-collision-audit") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto models=bf::VehicleModels::load(v,t.prefix);auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");
            bf::Scene scene;bf::JeepLiveWorld world(models,t,scene,materials.materials);
            bf::demand(world.collisionAssemblies()==models.vehicles.size(),"Vehicle assembly omitted from soldier collision grid");
            for(auto& model:models.vehicles) {
                bf::VehicleCollisionGraph graph(model,models.meshes);size_t faces=0,exitFaces=0;
                for(auto i:graph.responseOrder())if(graph.nodes[i]->cache.getFaces(1,graph.context))++faces;
                for(auto& node:graph.nodes)if(node->object.flags&0x200)
                    if(auto geometry=bf::objectQueryGeometry(node->object,graph.context);geometry&&geometry->faces)++exitFaces;
                bf::demand(faces>0,"Vehicle lacks original collision faces");
                bf::demand(exitFaces>0,"Vehicle lacks exit-query collision faces");
                if(graph.nodes[0]->mobile)bf::demand(model.nodes[0].scalar("mass")>=2500,"Unresolved light-vehicle response share");
                std::cout<<"vehicle="<<model.name<<" face_owners="<<faces<<" exit_face_owners="<<exitFaces<<" mobile="<<graph.nodes[0]->mobile<<'\n';
            }
            std::cout<<"collision_assemblies="<<world.collisionAssemblies()<<" original_faces=1\n";return 0;
        }
        if(command=="jeep-audio-trace") {
            bf::Vfs v;v.mountLevel(argv[2]);auto script=bf::VehicleSoundScript::load(v,"objects/vehicles/land/willy/sounds/willyengine.ssc");
            bf::demand(script.layers.size()==7,"Changed Willy sound layer count");
            for(auto& layer:script.layers)std::cout<<"sound="<<layer.path<<" rate="<<layer.sample->rate<<" frames="<<layer.sample->mono.size()<<" loop="<<layer.loop<<" release="<<layer.release<<'\n';
            bf::VehicleSoundScene audio(script,1);std::vector<bf::EngineSoundInput> input(1);std::vector<float> buffer(1470*2);
            double energy=0;size_t peakVoices=0;
            for(unsigned i=0;i<240;++i) {
                input[0].running=i>=30&&i<150;input[0].rpm=i<90?.2f:.9f;input[0].position={0,0,1};input[0].velocity={0,0,i<90?0.f:12.f};
                audio.update(1.f/30,input,matrix_identity_float4x4);audio.render(buffer.data(),1470,44100);
                peakVoices=std::max(peakVoices,audio.activeVoices());
                for(float f:buffer){bf::demand(std::isfinite(f),"Nonfinite mixed sound");if(i<30||i>220)bf::demand(f==0,"Engine played while stopped");energy+=double(f)*f;}
            }
            bf::demand(energy>1&&peakVoices>=5&&audio.activeVoices()==0,"Engine audio lifecycle failed");
            std::cout<<"layers=7 peak_voices="<<peakVoices<<" start_idle_accelerate_stop=1 silent_before_and_after=1 energy="<<energy<<'\n';return 0;
        }
        if(command=="soldier-vehicle-trace") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto models=bf::VehicleModels::load(v,t.prefix);bf::Scene scene; // Isolate vehicle contacts from nearby sandbags and wire.
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::demand(materials.complete(),"Incomplete materials");
            auto common=v.text("objects/soldiers/common/commonsoldierdata.inc");auto settings=bf::SoldierPreviewSettings::load(common);
            auto cameras=bf::SoldierPoseCameras::load(common);auto animations=bf::loadMovementAnimations(v);auto limits=bf::SoldierLookLimits::load(common);
            for(unsigned moved=0;moved<2;++moved)for(unsigned awake=0;awake<2;++awake)for(unsigned pose=0;pose<(moved?1u:3u);++pose)for(unsigned side=0;side<4;++side) {
                auto surface=t;
                if(moved){
                    // Isolate grid relocation from a vehicle rolling down the
                    // slope at the synthetic destination. Original placements
                    // above retain the real Wake surface and materials.
                    std::fill(surface.heights.begin(),surface.heights.end(),120);
                    std::fill(surface.heightSamples.begin(),surface.heightSamples.end(),uint16_t(120*256/surface.yScale));
                    std::fill(surface.packedMaterials.begin(),surface.packedMaterials.end(),0);
                }
                bf::JeepLiveWorld world(models,surface,scene,materials.materials);auto& jeep=world.jeeps[0]->physics;
                if(moved) {
                    // Move AFTER grid registration: guard against colliding with
                    // an invisible hull left behind at the authored spawn.
                    auto p=jeep.body.linear.position+bf::V3{64,0,0};p.y=surface.facetedCollisionSurfaceAt(p.x,p.z).height+1;
                    jeep.graph.nodes[0]->object.setPhysicsPosition(p);jeep.body.linear.position=p;
                }
                bf::V3 offsets[]={{-4,0,0},{4,0,0},{0,0,-5},{0,0,5}};
                auto spawn=bf::originalTransformPoint(jeep.graph.nodes[0]->object.worldTransform(),offsets[side]);spawn.y=surface.facetedCollisionSurfaceAt(spawn.x,spawn.z).height+1;
                auto direction=jeep.body.linear.position-spawn;direction.y=0;direction=simd::normalize(direction);
                bf::SoldierPreview soldier(surface,scene,materials.materials,settings.mass,settings.drag,spawn,&animations.definitions,&cameras,std::atan2(direction.x,direction.z),&limits,true);
                for(unsigned i=0;i<300;++i){bf::JeepLiveInput in;in.soldier.crouch=pose==1;in.soldier.prone=pose==2&&i==0;world.step(soldier,in);soldier.visualUpdate(1.f/30);}
                bf::demand(jeep.body.sleepiness==0,"Jeep did not sleep before approach");
                float furthest=-1000;
                for(unsigned i=0;i<360;++i){if(awake)jeep.body.sleepiness=100;bf::JeepLiveInput in;in.soldier.forward=1;in.soldier.crouch=pose==1;world.step(soldier,in);soldier.visualUpdate(1.f/30);
                    furthest=std::max(furthest,simd::dot(soldier.state().object.worldPosition()-jeep.body.linear.position,direction));}
                bf::demand(soldier.vehicleContacts()>0,"Soldier missed original vehicle mesh");
                if(side<2)bf::demand(furthest<0,"Soldier crossed the side of the jeep hull");
                std::cout<<"moved="<<moved<<" awake="<<awake<<" pose="<<pose<<" side="<<side<<" contacts="<<soldier.vehicleContacts()<<" max_center_crossing="<<furthest<<" sleeping="<<(jeep.body.sleepiness==0)<<'\n';
            }
            return 0;
        }
        if(command=="jeep-live-trace") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto models=bf::VehicleModels::load(v,t.prefix);auto scene=bf::Scene::load(v,t.prefix);
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::demand(materials.complete(),"Incomplete materials");
            auto common=v.text("objects/soldiers/common/commonsoldierdata.inc");auto settings=bf::SoldierPreviewSettings::load(common);
            auto cameras=bf::SoldierPoseCameras::load(common);auto animations=bf::loadMovementAnimations(v);auto limits=bf::SoldierLookLimits::load(common);
            bf::JeepLiveWorld world(models,t,scene,materials.materials);bf::demand(!world.jeeps.empty(),"No Willy");
            auto origin=bf::originalTransformPoint(world.jeeps[0]->physics.graph.nodes[0]->object.worldTransform(),bf::V3{-1.2f,0,-1});
            origin.y=t.facetedCollisionSurfaceAt(origin.x,origin.z).height+1;
            bf::SoldierPreview soldier(t,scene,materials.materials,settings.mass,settings.drag,origin,&animations.definitions,&cameras,0,&limits,true);
            for(unsigned i=0;i<300;++i)world.step(soldier,{});
            for(const auto& jeep:world.jeeps) {
                bf::JeepTerrainTrial separate(models.vehicles[jeep->modelIndex],models.meshes,t,materials.materials);separate.attachFixedScenery(scene);
                for(unsigned i=0;i<300;++i)separate.step();
                for(unsigned i=0;i<3;++i)bf::demand(separate.body.linear.position[i]==jeep->physics.body.linear.position[i],"Shared live scenery changed parked contact results");
            }
            bf::JeepLiveInput input;input.use=true;world.step(soldier,input);bf::demand(world.driving()&&soldier.seated(),"Live entry failed");
            auto start=world.jeeps[0]->physics.body.linear.position;
            input.soldier.forward=1;
            for(unsigned i=0;i<90;++i) {
                input.use=i<20;world.step(soldier,input);
                bf::demand(world.driving(),"Use cooldown failed while held");
            }
            auto moved=world.jeeps[0]->physics.body.linear.position-start;
            bf::demand(simd::length(moved)>1,"Live throttle failed to move jeep");
            auto camera=world.cameraWorld();bf::demand(simd::length(camera.columns[3].xyz-soldier.state().object.worldPosition())<2,"Seat/camera detached");
            input.soldier.forward=0;input.use=true;world.step(soldier,input);
            bf::demand(!world.driving()&&!soldier.seated(),"Live exit failed");
            bf::demand(simd::length(soldier.state().physics.velocity)>0,"Exit lost inherited momentum");
            input.use=false;for(unsigned i=0;i<30;++i)world.step(soldier,input);
            bf::demand(soldier.stoppedReason().empty(),"Soldier stopped after exit");
            std::cout<<"live_entry=1 drive_displacement="<<simd::length(moved)<<" seated_camera=1 exit_momentum=1 soldier_resumed=1 frames="<<world.frames()<<"\n";
            // Same live controller, sampled at different display rates. Stop
            // at an equal number of simulation frames instead of comparing
            // arbitrary floating point display boundaries.
            std::vector<bf::V3> finalPositions;std::vector<float> finalRpm;
            for(unsigned hz:{30u,60u,144u}) {
                bf::JeepLiveWorld clocked(models,t,scene,materials.materials);
                bf::SoldierPreview local(t,scene,materials.materials,settings.mass,settings.drag,origin,&animations.definitions,&cameras,0,&limits,true);
                unsigned samples=0;bf::SoldierPreviewControls pending;pending.mouseX=5;
                while(clocked.frames()<180)clocked.update(1.0/hz,local,[&](bool seated) {
                    bf::JeepLiveInput sample;sample.use=samples==90;
                    bf::SoldierPreviewInput held;held.forward=seated?1:0;
                    if(samples==100)pending.mouseX=5;
                    sample.soldier=pending.sample(held,.25f);++samples;return sample;
                });
                bf::demand(clocked.driving()&&samples==180,"Clock sampled the wrong number of inputs");
                finalPositions.push_back(clocked.jeeps[0]->physics.body.linear.position);finalRpm.push_back(clocked.jeeps[0]->physics.engine.rpm);
                for(unsigned i=0;i<3;++i)bf::demand(finalPositions.back()[i]==finalPositions.front()[i],"Display rate changed live driving position");
                bf::demand(finalRpm.back()==finalRpm.front(),"Display rate changed engine state");
            }
            std::cout<<"display_rates=30,60,144 identical_physics=1 held_use_cooldown=1 shared_scenery_matches=1\n";
            return 0;
        }
        if(command=="jeep-drive-trace") {
            bf::Vfs v;v.mountLevel(argv[2]);auto terrain=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());auto models=bf::VehicleModels::load(v,terrain.prefix);
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::demand(materials.complete(),"Unresolved contact material profile");
            auto original=std::find_if(models.vehicles.begin(),models.vehicles.end(),[](const auto& m){return m.name=="willy";});bf::demand(original!=models.vehicles.end(),"No Willy found");
            // Deliberate flat test surface. It isolates drivetrain/control
            // changes from unknown entry, obstacles, damage and water paths.
            std::fill(terrain.heights.begin(),terrain.heights.end(),120);
            std::fill(terrain.heightSamples.begin(),terrain.heightSamples.end(),uint16_t(120*256/terrain.yScale));
            std::fill(terrain.packedMaterials.begin(),terrain.packedMaterials.end(),0);
            std::cout.precision(9);std::cout<<"scope=offline occupied control fixture on flat material-0 terrain; not original runtime parity\n";
            for(const std::string scenario:{"forward","reverse","yaw_positive","yaw_negative","brake","release","barrier"}) {
                auto model=*original;model.world=bf::placementTransform({1024,122,1024},{0,0,0});
                bf::Scene fixedScenery;
                bf::JeepTerrainTrial trial(model,models.meshes,terrain,materials.materials);
                if(scenario=="barrier") {
                    bf::CollisionMeshData wall;wall.minimum={-30,-6,0};wall.maximum={30,10,0};
                    for(auto p:{bf::V3{-30,-6,0},bf::V3{-30,10,0},bf::V3{30,10,0},bf::V3{30,-6,0}})wall.vertices.push_back({p,45,{0,0}});
                    wall.faces={{{0,1,2},45},{{0,2,3},45}};
                    wall.bspFaces={{{0,0,-1},0,{0,1,2},45},{{0,0,-1},0,{0,2,3},45}};
                    wall.bspNodes={{{0,0,0},{0,0,0},{0,1},{-1,-1}}};
                    auto& mesh=fixedScenery.meshes["fixture-wall"];mesh.bounds={wall.minimum,wall.maximum};mesh.collisionLods.push_back(wall);
                    fixedScenery.instances.push_back({"fixture-wall",bf::placementTransform({1024,120,1044},{0,0,0}),"fixture-wall",false});
                    trial.attachFixedScenery(fixedScenery);
                }
                for(unsigned i=0;i<300;++i)trial.step();
                auto origin=trial.body.linear.position;
                for(unsigned i=0;i<300;++i) {
                    float throttle=scenario=="reverse"?-1:1,yaw=0;
                    if(i>=90){if(scenario=="yaw_positive")yaw=1;if(scenario=="yaw_negative")yaw=-1;if(scenario=="brake")throttle=-1;if(scenario=="release")throttle=0;}
                    trial.stepOccupied(throttle,yaw);
                    if(i%30==29){auto p=trial.body.linear.position,s=trial.body.linear.velocity;auto f=trial.graph.nodes[0]->object.worldTransform().columns[2].xyz;
                        std::cout<<"scenario="<<scenario<<" tick="<<i+1<<" displacement="<<p.x-origin.x<<'/'<<p.y-origin.y<<'/'<<p.z-origin.z<<" speed="<<s.x<<'/'<<s.y<<'/'<<s.z<<" forward="<<f.x<<'/'<<f.y<<'/'<<f.z<<" rpm="<<trial.engine.rpm<<" gear="<<trial.engine.gear<<" object_contacts="<<(trial.scenery?trial.scenery->contacts:0)<<'\n';}
                }
                if(scenario=="yaw_positive") {
                    for(unsigned i=0;i<10;++i)trial.step();
                    bf::demand(trial.engine.rpm==0,"Empty engine did not stop");
                    for(size_t i=0;i<model.nodes.size();++i)if(model.nodes[i].type=="rotationalbundle")
                        for(unsigned c=0;c<4;++c)bf::demand(simd::length(trial.graph.nodes[i]->object.relativeTransform().columns[c]-model.nodes[i].relative.columns[c])<1e-5f,"Unoccupied steering failed to reset");
                    bf::demand(simd::length(trial.body.linear.velocity)>0,"Empty transition improperly stopped vehicle momentum");
                    std::cout<<"empty_transition=steering_centered engine_stopped=1 momentum_retained=1\n";
                }
            }return 0;
        }
        if(command=="jeep-terrain-trace") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());auto models=bf::VehicleModels::load(v,t.prefix);
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::demand(materials.complete(),"Unresolved contact material profile");
            std::cout.precision(9);size_t jeeps=0;
            std::cout<<"scope=offline unoccupied terrain-only suspension fixture; excludes objects, damage, water, entry and driving\n";
            for(const auto& vehicle:models.vehicles)if(vehicle.name=="willy") {
                bf::JeepTerrainTrial trial(vehicle,models.meshes,t,materials.materials);
                for(unsigned frame=0;frame<900;++frame) {
                    trial.step();if(frame%30==29) {
                        auto p=trial.body.linear.position,speed=trial.body.linear.velocity;
                        std::cout<<"jeep="<<jeeps<<" frame="<<trial.frames<<" position="<<p.x<<'/'<<p.y<<'/'<<p.z<<" velocity="<<speed.x<<'/'<<speed.y<<'/'<<speed.z
                            <<" contacts="<<trial.contactCount<<" sleepiness="<<trial.body.sleepiness<<'\n';
                    }
                }
                for(const auto& [index,spring]:trial.springs) {
                    (void)spring;auto& node=trial.graph.nodes[index]->object;auto* points=trial.graph.vertices(index);float minimum=INFINITY;
                    for(const auto& vertex:points->vertices){auto p=bf::originalTransformPoint(node.worldTransform(),vertex.position);minimum=std::min(minimum,p.y-t.facetedCollisionSurfaceAt(p.x,p.z).height);}
                    std::cout<<"wheel="<<vehicle.nodes[index].name<<" jeep="<<jeeps<<" final_contact_gap="<<minimum<<'\n';
                    bf::demand(minimum>-.05f&&minimum<.05f,"Resting tyre lost its last contact correction");
                }
                ++jeeps;
            }
            bf::demand(jeeps>0,"No Willy found");return 0;
        }
        if(command=="jeep-component-audit") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());auto models=bf::VehicleModels::load(v,t.prefix);
            std::cout.precision(9);size_t jeeps=0;
            for(const auto& vehicle:models.vehicles)if(vehicle.name=="willy") {
                bf::VehicleCollisionGraph graph(vehicle,models.meshes);
                std::cout<<"world_physics_order=";for(auto index:graph.worldPhysicsOrder())std::cout<<vehicle.nodes[index].name<<',';std::cout<<'\n';
                std::cout<<"player_physics_order=";for(auto index:graph.playerPhysicsOrder())std::cout<<vehicle.nodes[index].name<<',';std::cout<<'\n';
                std::cout<<"player_collision_order=";for(auto index:graph.playerCollisionOrder())std::cout<<vehicle.nodes[index].name<<',';std::cout<<'\n';
                auto responses=graph.responseOrder();bf::demand(responses.size()==5,"Unexpected Willy response chain");
                std::cout<<"collision_response_order=";for(auto index:responses)std::cout<<vehicle.nodes[index].name<<',';std::cout<<'\n';
                auto* rootVertices=graph.vertices(0);bf::demand(rootVertices&&rootVertices->vertices.size()==16,"Willy root collision did not select original hull");
                auto* rootMesh=graph.resolvedMesh(0);bf::demand(rootMesh==&models.meshes.at("standardmesh/willy_hul_m1.sm"),"Willy root selected wrong geometry");
                auto& engineNode=vehicle.nodes.at(vehicle.find("WillyEngine"));auto settings=bf::CarEngineSettings::load(engineNode);bf::CarEngine engine(settings);
                auto origin=vehicle.world.columns[3].xyz;std::cout<<"jeep="<<jeeps++<<" origin="<<origin.x<<'/'<<origin.y<<'/'<<origin.z<<" torque="<<settings.torque<<" differential="<<settings.differential<<" gears="<<settings.gears<<'\n';
                bf::VehicleEntryCalls entryCalls{false,[](size_t){return false;},[&](size_t i)->std::optional<bool>{
                    const auto& n=vehicle.nodes[i];if(n.properties.count("hasarmor")&&n.scalar("hasarmor")==1)return false;return {};}};
                for(size_t i=0;i<vehicle.nodes.size();++i) {
                    const auto& n=vehicle.nodes[i];
                    if(n.type=="entrypoint") {
                        auto p=graph.nodes[i]->object.worldPosition();auto owner=bf::validateVehicleEntry(graph,i,p,0,true,entryCalls);
                        bf::demand(owner.has_value(),"Willy entry did not resolve an intact unoccupied seat");
                        bf::demand(!bf::validateVehicleEntry(graph,i,p+bf::V3{0,2.4f,0},10,true,entryCalls),"Willy entry radius ignores vertical distance");
                        std::cout<<"entry="<<i<<" owner="<<vehicle.nodes[*owner].name<<" radius="<<n.scalar("setentryradius")<<'\n';
                    }
                    if(n.type=="camera") {
                        auto yaw=bf::RateVehicleAxis::load(n,0),pitch=bf::RateVehicleAxis::load(n,1);
                        bf::demand(yaw.minimum==-110&&yaw.maximum==110&&pitch.minimum==-40&&pitch.maximum==10,"Unexpected Willy camera limits");
                        yaw.update(1,1.f/30);pitch.update(-1,1.f/30);auto initialYaw=yaw.angle,initialPitch=pitch.angle;
                        yaw.update(0,1.f/30);pitch.update(0,1.f/30);
                        bf::demand(yaw.angle==initialYaw&&pitch.angle==initialPitch,"Willy camera incorrectly resets on release");
                        std::cout<<"camera="<<i<<" yaw="<<initialYaw<<" pitch="<<initialPitch<<" release_holds=1\n";
                    }
                }
                for(const auto& n:vehicle.nodes) {
                    if(!n.mesh.empty()) {
                        auto& mesh=models.meshes.at(n.mesh);auto p=n.model.columns[3].xyz;
                        std::cout<<"part="<<n.name<<" mesh="<<n.mesh<<" local="<<p.x<<'/'<<p.y<<'/'<<p.z<<" collision_vertices=";
                        for(const auto& lod:mesh.collisionLods)std::cout<<lod.vertices.size()<<',';std::cout<<'\n';
                    }
                    if(n.type=="spring") {
                        bf::demand(n.scalar("setstrength")==25&&n.scalar("setdamping")==5,"Unexpected Willy suspension");
                        bf::demand(!n.mesh.empty()&&!models.meshes.at(n.mesh).collisionLods.empty(),"Missing Willy wheel collision geometry");
                    }
                }
                for(unsigned gear=1;gear<=settings.gears;++gear){engine.gear=gear;std::cout<<"gear="<<gear<<" ratio="<<engine.currentRatio()<<'\n';}
                engine.gear=1;engine.running=true;for(unsigned tick=0;tick<120;++tick)engine.inputUpdate(1,1.f/30);
                std::cout<<"no_load_120_ticks rpm="<<engine.rpm<<" gear="<<engine.gear<<" clutch="<<engine.clutch<<'\n';
            }
            bf::demand(jeeps>0,"No Willy found");
            std::cout<<"jeeps="<<jeeps<<" scope=component_inputs_only; no complete driving or original-runtime parity claim\n";return 0;
        }
        if(command=="vehicle-model-audit") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());auto models=bf::VehicleModels::load(v,t.prefix);
            std::cout.precision(9);size_t parts=0;
            for(const auto& vehicle:models.vehicles) {
                auto p=vehicle.world.columns[3].xyz;size_t count=0;for(const auto& n:vehicle.nodes)if(!n.mesh.empty())++count;parts+=count;
                std::cout<<"vehicle="<<vehicle.name<<" team="<<vehicle.team<<" parts="<<count<<" position="<<p.x<<'/'<<p.y<<'/'<<p.z<<'\n';
            }
            for(const auto& [name,count]:models.omitted)std::cout<<"omitted="<<count<<' '<<name<<'\n';
            std::cout<<"vehicles="<<models.vehicles.size()<<" parts="<<parts<<" meshes="<<models.meshes.size()<<'\n';return 0;
        }
        if(command=="scene-placement-audit") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());auto scene=bf::Scene::load(v,t.prefix);
            size_t ladders=0;std::cout.precision(9);
            for(const auto& i:scene.instances)if(i.ladder) {
                const auto& mesh=scene.meshes.at(i.mesh);std::map<unsigned,unsigned> materials;
                for(const auto& tri:mesh.collision)++materials[tri.material];auto p=i.matrix.columns[3];
                std::cout<<"ladder="<<ladders++<<" object="<<i.object<<" origin="<<p.x<<'/'<<p.y<<'/'<<p.z
                    <<" local_y="<<mesh.bounds.minimum.y<<'/'<<mesh.bounds.maximum.y<<" materials=";
                for(auto [mat,count]:materials)std::cout<<mat<<':'<<count<<' ';std::cout<<'\n';
            }
            auto placements=bf::parsePlacements(v.text(t.prefix+"/staticobjects.con"));unsigned fences=0;double before=0,after=0;size_t samples=0;
            for(const auto& p:placements)if(p.name=="stebarbwire_m1") {
                const auto& mesh=scene.meshes.at("standardmesh/stebarbwire_m1.sm");float low=INFINITY;
                for(const auto& part:mesh.parts)for(const auto& vertex:part.vertices)low=std::min(low,vertex.position.y);
                auto old=bf::transform(p.position,p.rotation,p.scale),now=bf::placementTransform(p.position,p.rotation,p.scale);
                double oldSum=0,newSum=0;unsigned n=0;float oldHigh=-INFINITY,newHigh=-INFINITY;
                for(const auto& part:mesh.parts)for(const auto& vertex:part.vertices)if(vertex.position.y<low+.1f) {
                    auto a=bf::originalTransformPoint(old,vertex.position),b=bf::originalTransformPoint(now,vertex.position);
                    float x=a.y-t.heightAt(a.x,a.z),y=b.y-t.heightAt(b.x,b.z);oldSum+=x*x;newSum+=y*y;oldHigh=std::max(oldHigh,x);newHigh=std::max(newHigh,y);++n;
                }
                std::cout<<"fence="<<fences++<<" origin="<<p.position.x<<'/'<<p.position.y<<'/'<<p.position.z<<" old_max_gap="<<oldHigh<<" new_max_gap="<<newHigh<<'\n';
                before+=oldSum;after+=newSum;samples+=n;
            }
            std::cout<<"ladders="<<ladders<<" fences="<<fences<<" base_samples="<<samples<<" old_rms="<<std::sqrt(before/samples)<<" new_rms="<<std::sqrt(after/samples)<<'\n';
            unsigned foliage=0,raised=0,oldRaised=0;
            for(const auto& instance:scene.instances)if(instance.mesh.rfind("treemesh/",0)==0) {
                auto& mesh=scene.meshes.at(instance.mesh);float lowest=INFINITY,oldLowest=INFINITY;bf::V3 bottom{},oldBottom{};
                auto placement=std::find_if(placements.begin(),placements.end(),[&](const auto& p){return p.name==instance.object&&simd::all(p.position==instance.matrix.columns[3].xyz);});
                bf::demand(placement!=placements.end(),"Unresolved foliage audit hierarchy");
                bf::V3 scale={simd::length(instance.matrix.columns[0].xyz),simd::length(instance.matrix.columns[1].xyz),simd::length(instance.matrix.columns[2].xyz)};
                auto old=bf::transform(placement->position,placement->rotation,scale);
                for(const auto& part:mesh.parts)for(const auto& vertex:part.vertices) {
                    auto p=bf::originalTransformPoint(instance.matrix,vertex.position);
                    p.y+=vertex.spriteOffset.y*simd::length(instance.matrix.columns[1].xyz);
                    if(p.y<lowest){lowest=p.y;bottom=p;}
                    auto q=bf::originalTransformPoint(old,vertex.position);q.y+=vertex.spriteOffset.y*scale.y;
                    if(q.y<oldLowest){oldLowest=q.y;oldBottom=q;}
                }
                float gap=bottom.y-t.heightAt(bottom.x,bottom.z);++foliage;
                float oldGap=oldBottom.y-t.heightAt(oldBottom.x,oldBottom.z);if(oldGap>.1f)++oldRaised;
                if(oldGap>.1f&&gap<=.1f)std::cout<<"corrected_foliage="<<instance.object<<" old_gap="<<oldGap<<" new_gap="<<gap<<'\n';
                if(gap>.1f){++raised;auto p=instance.matrix.columns[3];std::cout<<"raised_foliage="<<instance.object<<" origin="<<p.x<<'/'<<p.y<<'/'<<p.z<<" lowest_gap="<<gap<<'\n';}
            }
            std::cout<<"foliage="<<foliage<<" old_raised_lowest_vertex_over_10cm="<<oldRaised<<" raised_lowest_vertex_over_10cm="<<raised<<'\n';return 0;
        }
        if(command=="soldier-ladder-audit") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());auto scene=bf::Scene::load(v,t.prefix);
            auto common=v.text("objects/soldiers/common/commonsoldierdata.inc");auto settings=bf::SoldierPreviewSettings::load(common);
            auto cameras=bf::SoldierPoseCameras::load(common);auto animations=bf::loadMovementAnimations(v);auto limits=bf::SoldierLookLimits::load(common);
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::demand(materials.complete(),"Unresolved materials");
            unsigned id=0;std::cout.precision(9);
            for(const auto& instance:scene.instances)if(instance.ladder)for(const std::string scenario:{"up","down","jump"}) {
                auto& mesh=scene.meshes.at(instance.mesh);auto direction=instance.matrix.columns[2].xyz;
                auto spawn=bf::originalTransformPoint(instance.matrix,{0,mesh.bounds.minimum.y+1.5f,-2});
                spawn.y=std::max(spawn.y,t.facetedCollisionSurfaceAt(spawn.x,spawn.z).height+1);
                bf::SoldierPreview p(t,scene,materials.materials,settings.mass,settings.drag,spawn,&animations.definitions,&cameras,std::atan2(direction.x,direction.z),&limits,true);
                bool entered=false,exited=false,idleChecked=false;float highest=spawn.y;unsigned first=0;size_t climbTicks=0;unsigned idleTicks=0;
                for(unsigned tick=0;tick<600;++tick) {
                    bf::SoldierPreviewInput input;input.forward=tick<30?0:1;
                    if(entered&&climbTicks>=2) {
                        if(scenario=="jump"){input.forward=0;input.jump=true;}
                        else if(idleTicks<30){input.forward=0;++idleTicks;}
                        else if(scenario=="down")input.forward=-1;
                    }
                    p.stepInput(input);p.visualUpdate(1.0f/60);p.visualUpdate(1.0f/60);
                    bool climbing=(p.lowerAnimation()->flags()&16)!=0;
                    if(climbing&&!entered){entered=true;first=tick;}
                    if(climbing)++climbTicks;
                    auto pos=p.state().physics.position;highest=std::max(highest,pos.y);
                    if(idleTicks==30&&!idleChecked){bf::demand(climbing&&simd::length(p.state().physics.velocity)<.01f,"Ladder idle did not stop");idleChecked=true;}
                    if(argc>3)std::cout<<id<<','<<tick<<','<<pos.x<<','<<pos.y<<','<<pos.z<<','<<p.state().physics.velocity.y<<','<<p.lowerAnimation()->name()<<','<<p.objectContacts()<<'\n';
                    if(entered&&!climbing){exited=true;break;}
                    if(!p.stoppedReason().empty())break;
                }
                float landingLow=INFINITY,landingHigh=-INFINITY;
                for(unsigned settle=0;settle<120;++settle){p.stepInput({});p.visualUpdate(1.0f/60);p.visualUpdate(1.0f/60);
                    if(settle>=90){landingLow=std::min(landingLow,p.state().physics.position.y);landingHigh=std::max(landingHigh,p.state().physics.position.y);}}
                auto pos=p.state().physics.position;
                std::cout<<"ladder="<<id++<<" scenario="<<scenario<<" object="<<instance.object<<" entered="<<entered<<" exited="<<exited<<" entry_tick="<<first
                    <<" climb_ticks="<<climbTicks<<" rise="<<highest-spawn.y<<" position="<<pos.x<<'/'<<pos.y<<'/'<<pos.z<<" landing_y_span="<<landingHigh-landingLow<<" supported="<<p.state().support.hasContact()<<" paused="<<p.stoppedReason()<<'\n';
                bf::demand(entered&&exited&&p.stoppedReason().empty()&&p.jumps()==0,"Incomplete original ladder trial");
                // The recovered contact solver retains a downward velocity at
                // rest and corrects position. Test supported position stability.
                bf::demand(landingHigh-landingLow<.01f&&p.state().support.hasContact(),"Ladder exit did not settle on solid support");
                if(scenario=="up")bf::demand(climbTicks>10&&highest-spawn.y>2&&idleChecked&&pos.y>spawn.y+2,"Incomplete ladder ascent");
                if(scenario=="down")bf::demand(idleChecked&&pos.y<spawn.y+1.2f,"Incomplete ladder descent");
            }
            bf::demand(id>0,"Map has no ladders");return 0;
        }
        if(command=="standing-animation-profile"||command=="upright-animation-profile"||command=="land-animation-profile") {
            bool prone=command=="land-animation-profile";
            bf::Vfs v;v.mountLevel(argv[2]);auto p=prone?bf::loadLandAnimations(v):bf::loadUprightAnimations(v);
            std::cout<<(prone?"PROJECTION ONLY: standing/jump/crouch/prone lower body and unarmed upper default; no skeleton/weapon construction\n":"PROJECTION ONLY: standing/jump/crouch lower body and unarmed upper default; no skeleton/weapon construction\n");
            for(const auto& path:p.scripts)std::cout<<"script="<<path<<" source="<<(v.contains(path)?v.source(path):"ABSENT MOD HOOK")<<'\n';
            std::cout<<"states="<<p.definitions.states.size()<<" scripts="<<p.scripts.size()<<" visual_commands_omitted="<<p.visualCommands<<'\n';
            for(const auto& s:p.definitions.states) {
                std::cout<<s.name<<" sound="<<s.sound<<" flags="<<s.flags<<" morph="<<s.morph;
                if(prone)std::cout<<" movement="<<s.movement[0]<<'/'<<s.movement[1]<<'/'<<s.movement[2];
                for(const auto& c:s.clips)std::cout<<" clip="<<c.path<<" speed="<<c.speed<<" loop="<<c.loop;
                std::cout<<'\n';
            }
            return 0;
        }
        if(command=="water-sky-audit") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto sky=bf::SkyAppearance::load(v,t.prefix);auto water=bf::WaterAppearance::load(v,t.prefix);
            std::cout<<"sky="<<sky.meshPath<<" rotation="<<sky.rotationDegrees<<" height="<<sky.heightOffset<<" faces="<<sky.mesh.parts.size()<<'\n';
            bf::demand(sky.mesh.parts.size()==6,"Expected six original sky mesh parts");
            auto image=[&](const auto& path){auto levels=bf::decodeDDSMipmaps(v.read(path));const auto& texture=levels.front();unsigned lo=255,hi=0;
                for(size_t i=3;i<texture.rgba.size();i+=4){lo=std::min(lo,unsigned(texture.rgba[i]));hi=std::max(hi,unsigned(texture.rgba[i]));}
                std::cout<<path<<" dimensions="<<texture.width<<'x'<<texture.height<<" mips="<<levels.size()<<" alpha="<<lo<<".."<<hi<<" source="<<v.source(path)<<'\n';};
            for(const auto& part:sky.mesh.parts)image(part.texture);
            if(water.bfv){
                const auto& m=*water.bfv;
                for(const auto& frame:m.frames)image(frame);
                for(const auto& face:m.cubeFaces)image(face);
                std::cout<<"BFV water sequence frames="<<m.frames.size()<<" cycle="<<m.cycle<<" opacity="<<m.opacity<<" reflectivity="<<m.reflectivity<<'\n';
                return 0;
            }
            image(water.layer1);image(water.layer2);image(water.normalMap);
            for(float depth:{-.01f,0.0f,.01f,1.5f,3.0f,6.0f,10.0f}){auto color=water.vertexColor(0,-depth);std::cout<<"depth="<<depth<<" rgba="<<color.x<<'/'<<color.y<<'/'<<color.z<<'/'<<color.w<<'\n';}
            auto cube=water.halfVectorCube();uint64_t checksum=14695981039346656037ull;
            for(const auto& face:cube)for(auto byte:face.rgba){checksum^=byte;checksum*=1099511628211ull;}
            std::cout<<"Sunlight specular enabled="<<water.specularEnabled<<" half-vector cube=64x64x6 fnv1a64="<<std::hex<<checksum<<std::dec<<" streak="<<water.streak<<'\n';
            std::cout<<"Two-layer base plus additive normal-map sunlight pass; no reflected scene image.\n";return 0;
        }
        if(command=="soldier-swim-direction-audit") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());auto scene=bf::Scene::load(v,t.prefix);
            auto common=v.text("objects/soldiers/common/commonsoldierdata.inc");auto settings=bf::SoldierPreviewSettings::load(common);
            auto cameras=bf::SoldierPoseCameras::load(common);auto animations=bf::loadSwimmingAnimations(v);auto limits=bf::SoldierLookLimits::load(common);
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::demand(materials.complete(),"Unresolved materials");
            bf::V3 spawn{};bool found=false;
            for(float z=128;z<t.worldSize-128&&!found;z+=16)for(float x=128;x<t.worldSize-128&&!found;x+=16) {
                bool clear=true;for(float dz=-48;dz<=48;dz+=8)for(float dx=-48;dx<=48;dx+=8)if(t.facetedCollisionSurfaceAt(x+dx,z+dz).height>t.waterLevel-4)clear=false;
                for(const auto& c:scene.colliders)if(c.low.x<x+48&&c.high.x>x-48&&c.low.z<z+48&&c.high.z>z-48)clear=false;
                if(clear){spawn={x,t.waterLevel-.6f,z};found=true;}
            }
            bf::demand(found,"No clear directional water fixture");
            std::cout<<"Native reconstruction audit; static retail input evidence, not original-runtime measurement\n"
                <<"forward,side,dx,dz,vx,vz,state,release_speed,jumps\n";std::cout.precision(9);
            for(float forward:{0.0f,1.0f,-1.0f})for(float side:{-1.0f,0.0f,1.0f}) {
                bf::SoldierPreview p(t,scene,materials.materials,settings.mass,settings.drag,spawn,&animations.definitions,&cameras,0,&limits,true);
                for(unsigned i=0;i<90;++i){p.stepInput({});p.visualUpdate(1.0f/30);}
                auto start=p.state().physics.position;
                for(unsigned i=0;i<180;++i){bf::SoldierPreviewInput input;input.forward=forward;input.strafe=side;input.jump=input.crouch=input.prone=true;p.stepInput(input);p.visualUpdate(1.0f/30);}
                auto delta=p.state().physics.position-start,velocity=p.state().physics.velocity;auto state=p.lowerAnimation()->name();
                bf::demand((side==0?std::fabs(delta.x)<.001f:delta.x*side>3)&&(forward==0?std::fabs(delta.z)<.001f:delta.z*forward>3),"Unexpected swim direction");
                bf::demand(state==(forward==0?"Lb_Floating":forward>0?"Lb_SwimForward":"Lb_SwimBackward"),"Unexpected directional animation");
                for(unsigned i=0;i<120;++i){p.stepInput({});p.visualUpdate(1.0f/30);}
                auto speed=simd::length(simd::float2{p.state().physics.velocity.x,p.state().physics.velocity.z});
                bf::demand(speed<.05f&&p.jumps()==0&&p.stoppedReason().empty()&&!p.state().support.hasContact(),"Swim release/support mismatch");
                std::cout<<forward<<','<<side<<','<<delta.x<<','<<delta.z<<','<<velocity.x<<','<<velocity.z<<','<<state<<','<<speed<<','<<p.jumps()<<'\n';
            }
            return 0;
        }
        if(command=="soldier-swim-preview-trace") {
            if(argc!=4||std::string(argv[3])!="fixture")throw std::runtime_error("Use soldier-swim-preview-trace MAP fixture");
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());auto scene=bf::Scene::load(v,t.prefix);
            auto common=v.text("objects/soldiers/common/commonsoldierdata.inc");auto settings=bf::SoldierPreviewSettings::load(common);
            auto cameras=bf::SoldierPoseCameras::load(common);auto animations=bf::loadSwimmingAnimations(v);auto limits=bf::SoldierLookLimits::load(common);
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::demand(materials.complete(),"Unresolved materials");
            // Deterministic clear west-facing shoreline corridor, selected from
            // the loaded terrain and existing static bounds; no terrain edits.
            bf::V3 spawn={0,0,0};bool found=false;
            for(float z=128;z<t.worldSize-128&&!found;z+=16)for(float x=128;x<t.worldSize-128&&!found;x+=8) {
                auto h=[&](float dx){return t.facetedCollisionSurfaceAt(x+dx,z).height;};
                if(h(0)<t.waterLevel-2||h(0)>t.waterLevel+2||h(32)<t.waterLevel+.5f||h(32)>t.waterLevel+20||h(-32)>t.waterLevel-1)continue;
                bool clear=true;for(const auto& c:scene.colliders)if(c.low.x<x+40&&c.high.x>x-64&&c.low.z<z+3&&c.high.z>z-3)clear=false;
                if(clear){spawn={x+32,h(32)+1,z};found=true;}
            }
            bf::demand(found,"No clear swimming trial shore");
            bf::SoldierPreview p(t,scene,materials.materials,settings.mass,settings.drag,spawn,&animations.definitions,&cameras,-1.57f,&limits,true);
            std::set<std::string> visited;int firstSwim=-1;bool exited=false;float maxSpeed=0;
            std::cout<<"FIXTURE: real Wake terrain/static scene, original swim states, neutral skeleton bounds, geometry drag; no damage or weapons\n"
                <<"tick,x,y,z,vx,vy,vz,immersion,camera_y,jumps,state,phase,object_contacts,terrain_contacts\n";std::cout.precision(9);
            for(int i=0;i<2400&&p.stoppedReason().empty();++i) {
                bf::SoldierPreviewInput in;int swimTicks=firstSwim<0?-1:i-firstSwim;
                in.forward=swimTicks<180?1:swimTicks<300?0:swimTicks<420?1:-1;
                in.jump=swimTicks==200;in.crouch=swimTicks==210;in.prone=swimTicks==220;
                p.stepInput(in);p.visualUpdate(1.0f/60);p.visualUpdate(1.0f/60);
                auto* a=p.lowerAnimation();visited.insert(a->name());if(firstSwim<0&&(a->flags()&8))firstSwim=i;
                if(firstSwim>=0&&swimTicks>420&&!(a->flags()&8))exited=true;
                const auto& q=p.state().physics;maxSpeed=std::max(maxSpeed,simd::length(q.velocity));
                bf::demand(std::isfinite(q.position.y)&&std::isfinite(maxSpeed),"Nonfinite swimming state");
                std::cout<<i+1<<','<<q.position.x<<','<<q.position.y<<','<<q.position.z<<','<<q.velocity.x<<','<<q.velocity.y<<','<<q.velocity.z<<','<<p.state().underWater<<','<<p.cameraWorld().columns[3].y<<','<<p.jumps()<<','<<a->name()<<','<<a->phase<<','<<p.objectContacts()<<','<<p.terrainContacts()<<'\n';
                if(exited&&swimTicks>600)break;
            }
            std::cout<<"completed="<<p.frames()<<" first_swim="<<firstSwim<<" exited="<<exited<<" max_speed="<<maxSpeed<<" states="<<visited.size()<<" paused="<<p.stoppedReason()<<'\n';
            bf::demand(firstSwim>=0&&exited&&p.jumps()==0&&p.stoppedReason().empty(),"Incomplete shoreline swimming trial");
            for(auto name:{"Lb_StartSwim","Lb_SwimForward","Lb_Floating","Lb_SwimBackward","Lb_EndSwim"})bf::demand(visited.count(name),"Missing swimming state");return 0;
        }
        if(command=="soldier-look-preview-trace") {
            if(argc!=4||(std::string(argv[3])!="fixture"&&std::string(argv[3])!="swimming-fixture"))throw std::runtime_error("Use soldier-look-preview-trace MAP fixture|swimming-fixture");
            bool swimming=std::string(argv[3])=="swimming-fixture";
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());auto scene=bf::Scene::load(v,t.prefix);
            auto common=v.text("objects/soldiers/common/commonsoldierdata.inc");auto settings=bf::SoldierPreviewSettings::load(common);
            auto cameras=bf::SoldierPoseCameras::load(common);auto animations=swimming?bf::loadSwimmingAnimations(v):bf::loadLandAnimations(v);
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::demand(materials.complete(),"Unresolved material definitions");
            bf::V3 spawn={t.worldSize*.65f,0,t.worldSize*.60f};spawn.y=t.facetedCollisionSurfaceAt(spawn.x,spawn.z).height+1;
            constexpr float heading=-1.57f;auto limits=bf::SoldierLookLimits::load(common);
            bf::SoldierPreview p(t,scene,materials.materials,settings.mass,settings.drag,spawn,&animations.definitions,&cameras,heading,&limits,swimming);
            std::set<std::string> visited;float maxTilt=0;
            std::cout<<"FIXTURE ONLY: turning and camera hierarchy; flattened static scene; alive local unarmed body; sampled prone pulses; 60 Hz display / 30 Hz input\n"
                <<"display_frame,physics_frame,x,y,z,vx,vy,vz,up_x,up_y,up_z,pose,local_camera_y,head_yaw,pitch,camera_x,camera_y,camera_z,jumps,state,phase,object_contacts,terrain_contacts\n";std::cout.precision(9);
            for(unsigned i=0;i<2100&&p.stoppedReason().empty();++i) {
                float forward=i>=120&&i<400?1:i>=400&&i<520?-1:0;
                float strafe=i>=520&&i<640?1:i>=640&&i<760?-1:0;
                bool crouch=i>=1500&&i<1620,prone=i==180||i==1200||i==1320||i==1620||i==1800;
                if(i%2==0) {
                    bf::SoldierPreviewInput input;input.forward=forward;input.strafe=strafe;input.walk=i>=640&&i<760;
                    input.jump=i==300||i==1980;input.crouch=crouch;input.prone=prone;
                    input.mouseX=i>=780&&i<900?1:i>=900&&i<1140?-1:i>=240&&i<300?.25f:0;
                    input.mouseY=i==820?-4:i==1040?8:i==1060?-4:0;
                    p.stepInput(input);
                }
                p.visualUpdate(1.0f/60);
                if(i<1980)bf::demand(p.jumps()==0,"Prone trial unexpectedly jumped");
                const auto& q=p.state().physics;const auto* a=p.lowerAnimation();visited.insert(a->name());
                auto camera=p.cameraWorld();auto up=p.state().object.worldTransform().columns[1].xyz;maxTilt=std::max(maxTilt,std::hypot(up.x,up.z));
                std::cout<<i+1<<','<<p.frames()<<','<<q.position.x<<','<<q.position.y<<','<<q.position.z<<','<<q.velocity.x<<','<<q.velocity.y<<','<<q.velocity.z<<','
                    <<up.x<<','<<up.y<<','<<up.z<<','<<p.pose()<<','<<p.cameraOffset().y<<','<<p.look().yaw<<','<<p.look().pitch<<','<<camera.columns[3].x<<','<<camera.columns[3].y<<','<<camera.columns[3].z<<','<<p.jumps()<<','<<a->name()<<','<<a->phase<<','<<p.objectContacts()<<','<<p.terrainContacts()<<'\n';
            }
            bf::demand(p.frames()==1050&&p.stoppedReason().empty()&&p.jumps()==1&&p.pose()==0&&maxTilt>.001f,"Incomplete prone/stand/jump trial");
            for(auto name:{"Lb_RunStandToLie","Lb_StandToLie","Lb_CrouchToLie","Lb_LieToStand","Lb_LieToCrouch","Lb_Lie",
                "Lb_LieTurnLeft","Lb_LieTurnRight","Lb_LieForward","Lb_LieBackward","Lb_LieStrafeLeft","Lb_LieStrafeRight"})bf::demand(visited.count(name)!=0,"Prone trial missed a required state");
            std::cout<<"completed="<<p.frames()<<" jumps="<<p.jumps()<<" max_tilt="<<maxTilt<<" states="<<visited.size()<<" paused="<<p.stoppedReason()<<'\n';return 0;
        }
        if(command=="soldier-prone-preview-trace") {
            if(argc!=4||std::string(argv[3])!="fixture")throw std::runtime_error("Use soldier-prone-preview-trace MAP fixture");
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());auto scene=bf::Scene::load(v,t.prefix);
            auto common=v.text("objects/soldiers/common/commonsoldierdata.inc");auto settings=bf::SoldierPreviewSettings::load(common);
            auto cameras=bf::SoldierPoseCameras::load(common);auto animations=bf::loadLandAnimations(v);
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::demand(materials.complete(),"Unresolved material definitions");
            bf::V3 spawn={t.worldSize*.65f,0,t.worldSize*.60f};spawn.y=t.facetedCollisionSurfaceAt(spawn.x,spawn.z).height+1;
            constexpr float heading=-1.57f;
            bf::SoldierPreview p(t,scene,materials.materials,settings.mass,settings.drag,spawn,&animations.definitions,&cameras,heading);
            std::set<std::string> visited;float maxTilt=0;
            std::cout<<"FIXTURE ONLY: fixed heading, no look/camera rotation; flattened static scene; alive local unarmed body; sampled prone pulses; 60 Hz display / 30 Hz input\n"
                <<"display_frame,physics_frame,x,y,z,vx,vy,vz,up_x,up_y,up_z,pose,local_camera_y,jumps,state,phase,object_contacts,terrain_contacts\n";std::cout.precision(9);
            for(unsigned i=0;i<1800&&p.stoppedReason().empty();++i) {
                float forward=i>=120&&i<400?1:i>=400&&i<520?-1:0;
                float strafe=i>=520&&i<640?1:i>=640&&i<760?-1:0;
                bool crouch=i>=1200&&i<1320,prone=i==180||i==900||i==1020||i==1320||i==1500;
                if(i%2==0)p.step(forward,strafe,i>=640&&i<760,heading,i==300||i==1680,crouch,prone);
                p.visualUpdate(1.0f/60);
                if(i<1680)bf::demand(p.jumps()==0,"Prone trial unexpectedly jumped");
                const auto& q=p.state().physics;const auto* a=p.lowerAnimation();visited.insert(a->name());
                auto up=p.state().object.worldTransform().columns[1].xyz;maxTilt=std::max(maxTilt,std::hypot(up.x,up.z));
                std::cout<<i+1<<','<<p.frames()<<','<<q.position.x<<','<<q.position.y<<','<<q.position.z<<','<<q.velocity.x<<','<<q.velocity.y<<','<<q.velocity.z<<','
                    <<up.x<<','<<up.y<<','<<up.z<<','<<p.pose()<<','<<p.cameraOffset().y<<','<<p.jumps()<<','<<a->name()<<','<<a->phase<<','<<p.objectContacts()<<','<<p.terrainContacts()<<'\n';
            }
            bf::demand(p.frames()==900&&p.stoppedReason().empty()&&p.jumps()==1&&p.pose()==0&&maxTilt>.001f,"Incomplete prone/stand/jump trial");
            for(auto name:{"Lb_RunStandToLie","Lb_StandToLie","Lb_CrouchToLie","Lb_LieToStand","Lb_LieToCrouch","Lb_Lie",
                "Lb_LieForward","Lb_LieBackward","Lb_LieStrafeLeft","Lb_LieStrafeRight"})bf::demand(visited.count(name)!=0,"Prone trial missed a required state");
            std::cout<<"completed="<<p.frames()<<" jumps="<<p.jumps()<<" max_tilt="<<maxTilt<<" states="<<visited.size()<<" paused="<<p.stoppedReason()<<'\n';return 0;
        }
        if(command=="soldier-crouch-preview-trace") {
            if(argc!=4||std::string(argv[3])!="fixture")throw std::runtime_error("Use soldier-crouch-preview-trace MAP fixture");
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());auto scene=bf::Scene::load(v,t.prefix);
            auto common=v.text("objects/soldiers/common/commonsoldierdata.inc");auto settings=bf::SoldierPreviewSettings::load(common);
            auto cameras=bf::SoldierPoseCameras::load(common);auto animations=bf::loadUprightAnimations(v);
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::demand(materials.complete(),"Unresolved material definitions");
            bf::V3 spawn={t.worldSize*.65f,0,t.worldSize*.60f};spawn.y=t.facetedCollisionSurfaceAt(spawn.x,spawn.z).height+1;
            bf::SoldierPreview p(t,scene,materials.materials,settings.mass,settings.drag,spawn,&animations.definitions,&cameras);
            std::set<std::string> visited;
            std::cout<<"FIXTURE ONLY: flattened static scene; local unarmed upright body; original crouch states; 60 Hz display / 30 Hz input; supplied standing camera child\n"
                <<"display_frame,physics_frame,x,y,z,vx,vy,vz,pose,camera_y,jumps,state,phase,object_contacts,terrain_contacts\n";std::cout.precision(9);
            for(unsigned i=0;i<1200&&p.stoppedReason().empty();++i) {
                bool crouch=i>=240&&i<840,jump=(i>=300&&i<800)||(i>=960&&i<1080);
                float forward=i>=120&&i<360?1:i>=360&&i<480?-1:0;
                float strafe=i>=480&&i<600?1:i>=600&&i<720?-1:0;
                p.update(1.0/60,forward,strafe,i>=600&&i<720,-1.57f,jump,crouch);
                if(i<960)bf::demand(p.jumps()==0,"Crouch failed to veto jump");
                const auto& q=p.state().physics;const auto* a=p.lowerAnimation();visited.insert(a->name());
                std::cout<<i+1<<','<<p.frames()<<','<<q.position.x<<','<<q.position.y<<','<<q.position.z<<','<<q.velocity.x<<','<<q.velocity.y<<','<<q.velocity.z<<','
                    <<p.pose()<<','<<p.cameraOffset().y<<','<<p.jumps()<<','<<a->name()<<','<<a->phase<<','<<p.objectContacts()<<','<<p.terrainContacts()<<'\n';
            }
            bf::demand(p.frames()>=599&&p.stoppedReason().empty()&&p.jumps()>0&&p.pose()==0,"Incomplete crouch/stand/jump trial");
            for(auto name:{"Lb_StandToCrouch","Lb_Crouch","Lb_CrouchForward","Lb_CrouchBackward","Lb_CrouchStrafeLeft","Lb_CrouchStrafeRight","Lb_CrouchToStand"})
                bf::demand(visited.count(name)!=0,"Crouch trial missed a required state");
            std::cout<<"completed="<<p.frames()<<" jumps="<<p.jumps()<<" camera_y="<<p.cameraOffset().y<<" states="<<visited.size()<<" paused="<<p.stoppedReason()<<'\n';return 0;
        }
        if(command=="soldier-jump-preview-trace") {
            if(argc!=4||std::string(argv[3])!="fixture")throw std::runtime_error("Use soldier-jump-preview-trace MAP fixture");
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());auto scene=bf::Scene::load(v,t.prefix);
            auto settings=bf::SoldierPreviewSettings::load(v.text("objects/soldiers/common/commonsoldierdata.inc"));auto animations=bf::loadUprightAnimations(v);
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");bf::demand(materials.complete(),"Unresolved material definitions");
            bf::V3 spawn={t.worldSize*.65f,0,t.worldSize*.60f};spawn.y=t.facetedCollisionSurfaceAt(spawn.x,spawn.z).height+1;
            bf::SoldierPreview p(t,scene,materials.materials,settings.mass,settings.drag,spawn,&animations.definitions);
            std::cout<<"FIXTURE ONLY: flattened static scene; unarmed upright body; zero animation offset; private random seed 1; 60 Hz display / 30 Hz input\n"
                <<"display_frame,physics_frame,x,y,z,vy,jumps,state,phase,object_contacts,terrain_contacts\n";std::cout.precision(9);
            for(unsigned i=0;i<1200&&p.stoppedReason().empty();++i) {
                // Settle, standing held jump, forward held jump, backward held
                // jump, then release. Display update follows the physics batch.
                float forward=i<240?0:i<600?1:i<960?-1:0;
                p.update(1.0/60,forward,0,false,-1.57f,(i>=60&&i<540)||(i>=660&&i<960));
                const auto& q=p.state().physics;const auto* a=p.lowerAnimation();
                std::cout<<i+1<<','<<p.frames()<<','<<q.position.x<<','<<q.position.y<<','<<q.position.z<<','<<q.velocity.y<<','<<p.jumps()<<','
                    <<a->name()<<','<<a->phase<<','<<p.objectContacts()<<','<<p.terrainContacts()<<'\n';
            }
            std::cout<<"completed="<<p.frames()<<" jumps="<<p.jumps()<<" paused="<<p.stoppedReason()<<'\n';return 0;
        }
        if(command=="soldier-preview-trace") {
            if(argc!=4||std::string(argv[3])!="fixture")throw std::runtime_error("Use soldier-preview-trace MAP fixture; fixed standing pose and preview scene only");
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto scene=bf::Scene::load(v,t.prefix);
            auto settings=bf::SoldierPreviewSettings::load(v.text("objects/soldiers/common/commonsoldierdata.inc"));
            auto materials=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");
            bf::demand(materials.complete(),"Unresolved material definitions");
            bf::V3 spawn={t.worldSize*.65f,0,t.worldSize*.60f};spawn.y=t.facetedCollisionSurfaceAt(spawn.x,spawn.z).height+1;
            auto animations=bf::loadUprightAnimations(v);
            bf::SoldierPreview p(t,scene,materials.materials,settings.mass,settings.drag,spawn,&animations.definitions);
            std::cout<<"FIXTURE ONLY: flattened static scene; standing neutral pose; zero animation offset; definitions-only material stage\n"
                <<"instances="<<scene.instances.size()<<" meshes="<<scene.meshes.size()<<" materials="<<materials.materials.definitions().size()
                <<" mass="<<settings.mass<<" drag="<<settings.drag<<"\nframe,x,y,z,vx,vy,vz,object_contacts,terrain_contacts\n";
            std::cout.precision(9);
            for(unsigned i=0;i<600&&p.stoppedReason().empty();++i) {
                unsigned phase=i%180;p.step(phase<90?1:0,phase>=120?1:0,false,-1.57f);
                p.visualUpdate(1.0f/30);
                auto& physics=p.state().physics;auto q=physics.position,velocity=physics.velocity;
                std::cout<<p.frames()<<','<<q.x<<','<<q.y<<','<<q.z<<','<<velocity.x<<','<<velocity.y<<','<<velocity.z<<','<<p.objectContacts()<<','<<p.terrainContacts()<<'\n';
            }
            std::cout<<"completed="<<p.frames()<<" paused="<<p.stoppedReason()<<'\n';return 0;
        }
        if(command=="object-grid-audit"||command=="object-binary-grid-audit"||command=="object-bounds-routing-audit"||command=="object-lifecycle-audit") {
            const bool useLifecycle=command=="object-lifecycle-audit";
            const bool useRouting=command=="object-bounds-routing-audit"||useLifecycle;
            const bool useBinary=command=="object-binary-grid-audit";
            bf::Vfs v;v.mountLevel(argv[2]);auto terrain=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto scene=bf::Scene::load(v,terrain.prefix);
            struct IndexedMesh {
                bf::ObjectNode owner,lodNode,shape;
                bf::ObjectLod lod;
                bf::GridObject object;
                bf::GridUpdateEntry scheduled;
                bf::ObjectTemplateFlags templateFlags;
                bf::CollisionGeometryCache geometry;
                uint32_t selection=0;
                float radius=1;
                bool tree=false;
                const bf::Mesh* mesh=nullptr;
                std::string name;
                std::unique_ptr<bf::MeshCollisionBinding> binding;
            };
            bf::QuadSphereGrid grid(bf::V3{0,0,0},128,4096);
            bf::BinSphereGrid binary,otherBinary;bf::QuadSphereGrid otherQuad(bf::V3{0,0,0},128,4096);
            std::vector<std::unique_ptr<IndexedMesh>> objects;bf::GridUpdateSchedule schedule(!(useBinary||useRouting));
            bf::ObjectGridRouting routing(schedule,binary,grid,otherBinary,otherQuad);bf::CollisionTraversalContext boundsContext;
            bf::CandidateScratch scratch;bf::CandidateReuse reuse{scratch,true};size_t reused=0;
            size_t queries=0,queryMatches=0,probes=0,matches=0,refreshes=0,relocations=0,index=0;
            size_t optimizations=0;bool movingStage=false;auto routedCalls=routing.calls();
            routedCalls.optimizeBinary=[&]{binary.optimize();++optimizations;};
            routedCalls.update=[&](auto& e){routing.update(e);if(movingStage)++relocations;};
            if(useLifecycle)std::cout<<"Real Wake meshes through recovered template init and composite flag-driven grid registration, disable/enable, collision-class changes and teardown.\n"
                <<"Templates, placements, graphs, scale and grid dimensions remain synthetic. This is not original scene construction or reference gameplay. Initial radius caches use the recovered base-constructor value 0.01.\n";
            else if(useRouting)std::cout<<"Real Wake meshes and serialized geometry boxes through recovered composite bounds, object registration and four-culler routing. Placements and graphs are synthetic; this is not reference gameplay.\n"
                <<"Every third initial object has mover bit 8; the last static object is added after initialization. Both collision cullers are populated. Unit geometry scale and explicit TreeMesh cache refresh are fixture inputs.\n";
            else std::cout<<"Real Wake meshes in a synthetic multi-object "<<(useBinary?"BinTree":"QuadTree")<<" grid. This is not retail object construction, bounds, full lifecycle or gameplay.\n"
                <<"Fixture bounds enclose collision vertices; placements use a 128-unit lattice, quarter-turn Y, height 32. All objects then move 64/4/48 through the recovered queued-update phase.\n"
                <<(useBinary?"Binary construction and first-drain optimization use recovered rules; QuadTree is empty. ":"Binary tree is empty. ")
                <<"LOD selection is recovered; TreeMesh cached transforms use identity scale and explicit refresh. Candidate sets are compared with independent double-precision sphere checks.\n";
            for(const auto& [name,mesh]:scene.meshes) {
                auto entry=std::make_unique<IndexedMesh>();auto& o=*entry;o.name=name;o.mesh=&mesh;o.tree=name.rfind("treemesh/",0)==0;
                if(useRouting)o.radius=mesh.bounds.originRadius();
                else for(const auto& lod:mesh.collisionLods)for(const auto& vertex:lod.vertices)o.radius=std::max(o.radius,simd::length(vertex.position)+1);
                o.owner.flags=bf::collisionCandidateFlags|0x01000800;
                if(useRouting) {
                    o.owner.flags|=bf::ObjectNode::boundsDirty|(index%3==0?8:0);
                    o.lodNode.flags=o.shape.flags=bf::ObjectNode::boundsDirty;
                    o.owner.cachedBoundingRadius=o.lodNode.cachedBoundingRadius=o.shape.cachedBoundingRadius=0;
                    if(useLifecycle) {
                        o.owner.flags&=~0x800u;
                        o.owner.cachedBoundingRadius=o.lodNode.cachedBoundingRadius=o.shape.cachedBoundingRadius=.01f;
                    }
                }
                o.owner.world.columns[0]={0,0,-1,0};o.owner.world.columns[2]={1,0,0,0};
                o.owner.world.columns[3]={-384+128*float(index%7),32,-384+128*float(index/7),1};++index;
                o.owner.firstChild=&o.lodNode;o.lodNode.parent=&o.owner;o.shape.parent=&o.lodNode;
                o.lodNode.lod=&o.lod;o.lodNode.templateClass=bf::lodObjectTemplateClass;o.lod.selectorClass=bf::distanceLodSelectorClass;
                o.lod.children={&o.shape};o.lod.relativeLevel=[](const auto&){return 0;};
                o.binding=std::make_unique<bf::MeshCollisionBinding>(mesh.collisionLods,o.selection,
                    o.tree?bf::MeshCollisionBinding::Kind::Tree:bf::MeshCollisionBinding::Kind::Standard);
                o.shape.geometry=&o.binding->geometry;o.geometry.owner=&o.owner;
                o.owner.refreshGrid=[&,p=&o](auto&){schedule.refresh(p->scheduled);++refreshes;};
                o.binding->geometry.radius=[p=&o]{return p->radius;};
                o.binding->geometry.queryScale=[]()->std::optional<bf::V3>{return bf::V3{1,1,1};};
                o.object.owner=&o.owner;
                if(useRouting)o.object.radius=[p=&o,&boundsContext]{return p->owner.boundingRadius(boundsContext);};
                else o.object.radius=[p=&o]{return p->radius;};
                if(useRouting) {
                    o.scheduled={&o.object,0,0,uint32_t(index)};
                    if(useLifecycle) {
                        routing.bindFlagRouting(o.scheduled);
                        o.owner.refreshGrid=[&,p=&o](auto&){schedule.refresh(p->scheduled);++refreshes;};
                        o.templateFlags={[]{return 0;},[](uint32_t set,uint32_t clear){bf::demand(set==0x20&&!clear,"Unexpected template init update");}};
                        o.owner.objectTemplate=&o.templateFlags;o.owner.initFromTemplate();
                    } else routing.registerObject(o.scheduled);
                    if(index==scene.meshes.size())schedule.drain(routedCalls);
                    if(useLifecycle)o.owner.updateFlags(bf::ObjectNode::gridDirty);
                    else schedule.refresh(o.scheduled);
                } else {
                uintptr_t handle=useBinary?reinterpret_cast<uintptr_t>(binary.create(o.object,o.owner.worldPosition(),o.radius)):
                    reinterpret_cast<uintptr_t>(grid.create(o.object,o.owner.worldPosition(),o.radius));
                bf::demand(handle,"Fixture mesh was not indexed");o.scheduled={&o.object,handle,0};
                }
                objects.push_back(std::move(entry));
            }
            if(useRouting)schedule.drain(routedCalls);
            else {bf::GridUpdateCalls initialCalls;initialCalls.optimizeBinary=[&]{binary.optimize();++optimizations;};schedule.drain(initialCalls);}
            const auto initialMemberships=grid.totalMemberships(),initialMovers=uint32_t(schedule.collisionMovers.size());
            const auto initialBinaryNodes=binary.nodeCount();
            if(useRouting)for(auto& o:objects)bf::demand(o->scheduled.handle&&o->object.radius()==o->radius,"Original geometry bounds did not reach object grid");
            auto query=[&](IndexedMesh& source,bf::V3 position) {
                auto request=bf::collisionCandidateRequest(position,.25f,bf::V3{0,0,0},1.0f/30,false);
                reuse.prepare(&source.owner,false,[&](auto& out){bf::queryCollisionSphereGrid(binary.root(),grid,*request,out);++queries;});
                if(!reuse.prepare(&source.lodNode,false,[](auto&){bf::demand(false,"Attached object unexpectedly repeated grid search");}))++reused;
                auto results=scratch.objects;
                std::vector<bf::GridObject*> expected;
                for(auto& o:objects) {
                    if(useLifecycle&&(!o->scheduled.handle||(o->owner.flags&1)||!(o->owner.flags&0x200)))continue;
                    auto p=o->owner.worldPosition();double x=double(p.x)-request->origin.x,y=double(p.y)-request->origin.y,z=double(p.z)-request->origin.z;
                    double radius=double(o->radius)+request->radius;
                    double squared=x*x+y*y+z*z;
                    bool binaryMember=useBinary||(useRouting&&!(o->owner.flags&bf::ObjectNode::quadMember));
                    if(binaryMember?squared<=radius*radius:squared<radius*radius)expected.push_back(&o->object);
                }
                bool same=results.size()==expected.size();
                for(auto* o:expected)if(std::count(results.begin(),results.end(),o)!=1)same=false;
                if(same)++queryMatches;return results;
            };
            for(unsigned stage=0;stage<2;++stage) {
                if(stage) {
                    movingStage=true;
                    for(auto& o:objects)o->owner.setPhysicsPosition(o->owner.worldPosition()+bf::V3{64,4,48});
                    if(useRouting)schedule.drain(routedCalls);
                    else {
                    bf::GridUpdateCalls calls;
                    calls.clearFlags=[](auto& e,uint32_t mask){
                        bf::demand(!(e.object->owner->flags&0x200000),"Fixture does not supply additional dirty-flag effects");
                        e.object->owner->updatePoseFlags(0,mask&bf::ObjectNode::gridDirty);
                    };
                    calls.update=[&](auto& e){
                        if(useBinary) {
                            auto result=binary.update(reinterpret_cast<bf::BinSphereGrid::Handle>(e.handle),e.object->owner->worldPosition(),e.object->radius());
                            bf::demand(result&&reinterpret_cast<uintptr_t>(result)==e.handle,"Fixture binary handle changed");
                        } else {
                            auto result=grid.update(reinterpret_cast<bf::QuadSphereGrid::Handle>(e.handle),e.object->owner->worldPosition(),e.object->radius());
                            bf::demand(result.handle&&!result.unchanged,"Fixture grid relocation failed");e.handle=reinterpret_cast<uintptr_t>(result.handle);
                        }
                        ++relocations;
                    };
                    schedule.drain(calls);
                    }
                }
                for(auto& item:objects) {
                    auto& o=*item;auto translation=o.owner.worldPosition();query(o,translation);
                    if(o.tree)o.binding->treeWorld=bf::treeCollisionTransform(o.owner.worldTransform(),bf::V3{1,1,1});
                    bf::CollisionTraversalContext context;auto face=o.geometry.getFaces(1,context);
                    auto data=bf::selectedCollisionMesh(o.mesh->collisionLods,o.selection);if(!face||!data)continue;
                    auto world=[&](bf::V3 p){return bf::V3{p.z,p.y,-p.x}+translation;};unsigned attempted=0;
                    for(const auto& f:data->bspFaces) {
                        if(simd::length_squared(f.normal)==0)continue;
                        auto center=(data->vertices[f.vertices[0]].position+data->vertices[f.vertices[1]].position+data->vertices[f.vertices[2]].position)/3.0f;
                        auto start=center+f.normal*.25f,direction=f.normal*-.5f;
                        auto expected=bf::queryCollisionMeshLocal(*data,start,direction);auto candidates=query(o,world(start));
                        std::optional<bf::CollisionMeshHit> h;
                        if(std::find(candidates.begin(),candidates.end(),&o.object)!=candidates.end())
                            h=face->query(o.owner.worldTransform(),world(start),bf::V3{direction.z,direction.y,-direction.x},1);
                        ++probes;
                        if(h&&expected&&h->face==expected->face&&h->material==expected->material&&
                            simd::length(h->point-world(expected->point))<.001f&&
                            simd::length(h->normal-bf::V3{expected->normal.z,expected->normal.y,-expected->normal.x})<.001f&&
                            std::fabs(h->normalDistance-expected->normalDistance)<.001f&&std::fabs(h->segmentDistance-expected->segmentDistance)<.001f)++matches;
                        if(++attempted==3)break;
                    }
                }
            }
            size_t lifecycleStages=0;
            if(useLifecycle) {
                movingStage=false;
                for(unsigned stage=0;stage<4;++stage) {
                    for(auto& o:objects) {
                        if(stage==0)o->owner.updateFlags(1);
                        else if(stage==1)o->owner.updateFlags(0,1);
                        else {
                            o->owner.updateFlags(stage==3?0x200:0,stage==2?0x200:0);
                            // The class change itself does not queue static objects.
                            // A separate recovered position write supplies dirtiness.
                            o->owner.setPhysicsPosition(o->owner.worldPosition());
                        }
                    }
                    schedule.drain(routedCalls);
                    for(auto& o:objects) {
                        bf::demand(bool(o->scheduled.handle)==(stage!=0),"Lifecycle handle mismatch");
                        query(*o,o->owner.worldPosition());
                    }
                    bf::demand(stage==2?routing.collisionObjects.empty():routing.otherObjects.empty(),"Stale collision-class registration");
                    if(stage==0||stage==2)bf::demand(!binary.nodeCount()&&!grid.totalMemberships(),"Stale collision membership");
                    ++lifecycleStages;
                }
            }
            for(auto& o:objects) {
                if(useLifecycle)o->owner.updateFlags(0,0x800);
                else if(useRouting)routing.unregisterObject(o->scheduled);
                else if(useBinary)binary.destroy(reinterpret_cast<bf::BinSphereGrid::Handle>(o->scheduled.handle));
                else grid.destroy(reinterpret_cast<bf::QuadSphereGrid::Handle>(o->scheduled.handle));
            }
            std::cout<<"meshes="<<objects.size()<<" initial_memberships="<<initialMemberships<<" refresh_requests="<<refreshes<<" relocations="<<relocations
                <<" reused_child_queries="<<reused<<" sphere_queries="<<queries<<" matching_candidate_sets="<<queryMatches<<" before_after_crossings="<<probes<<" matching_crossings="<<matches
                <<" remaining_memberships="<<grid.totalMemberships()<<'\n';
            if(useRouting)std::cout<<"registered_movers="<<initialMovers<<" registered_objects_remaining="<<routing.collisionObjects.size()<<" mover_entries_remaining="<<schedule.collisionMovers.size()<<'\n';
            if(useBinary||useRouting)std::cout<<"initial_binary_nodes="<<initialBinaryNodes<<" initial_optimizations="<<optimizations<<" remaining_binary_nodes="<<binary.nodeCount()<<'\n';
            if(useLifecycle)std::cout<<"completed_lifecycle_stages="<<lifecycleStages<<" other_class_objects_remaining="<<routing.otherObjects.size()
                <<" other_class_movers_remaining="<<schedule.otherMovers.size()<<" other_binary_nodes_remaining="<<otherBinary.nodeCount()<<" other_quad_memberships_remaining="<<otherQuad.totalMemberships()<<'\n';
            bool failedMesh=false;for(const auto& [reason,count]:scene.skipped){std::cout<<"unresolved="<<count<<' '<<reason<<'\n';if(reason.rfind("standardmesh/",0)==0||reason.rfind("treemesh/",0)==0)failedMesh=true;}
            return failedMesh||objects.empty()||refreshes!=(objects.size()-initialMovers)*(useLifecycle?6:1)||relocations!=objects.size()||queries!=queryMatches||reused!=queries||!probes||probes!=matches||grid.totalMemberships()||binary.nodeCount()||((useBinary||useRouting)&&optimizations!=1)||!routing.collisionObjects.empty()||!schedule.collisionMovers.empty()||!routing.otherObjects.empty()||!schedule.otherMovers.empty()||otherBinary.nodeCount()||otherQuad.totalMemberships()||(useLifecycle&&lifecycleStages!=4)?1:0;
        }
        if(command=="object-geometry-audit") {
            bf::Vfs v;v.mountLevel(argv[2]);auto terrain=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto scene=bf::Scene::load(v,terrain.prefix);size_t probes=0,matches=0,resolved=0,selectionMatches=0,refreshes=0;
            std::cout<<"Real Wake collision meshes through direct, first-child LOD and nested LOD resolution in synthetic objects. Not original scene construction or gameplay.\n"
                <<"Each route uses a quarter-turn Y matrix at 32/16/8, moves to 40/12/10, and checks request 1 before/after. LOD arrays contain real collision geometry at index 0 and an empty visual choice at index 1.\n"
                <<"Grid callbacks count requests only. Tree caches are explicitly refreshed with identity scale; no cache lifecycle is inferred.\n";
            for(const auto& entry:scene.meshes) {
                const auto& name=entry.first;const auto& mesh=entry.second;size_t objectMatches=0,objectProbes=0;
                for(unsigned route=0;route<3;++route) {
                    uint32_t selection=0;bool tree=name.rfind("treemesh/",0)==0;
                    bf::MeshCollisionBinding binding(mesh.collisionLods,selection,tree?bf::MeshCollisionBinding::Kind::Tree:bf::MeshCollisionBinding::Kind::Standard);
                    bf::ObjectNode owner,branch,lodNode,shape,visual;owner.flags=bf::ObjectNode::rootFlag|0x01000000;
                    owner.world.columns[0]={0,0,-1,0};owner.world.columns[2]={1,0,0,0};owner.world.columns[3]={32,16,8,1};owner.refreshGrid=[&](auto&){++refreshes;};
                    bf::ObjectLod lod;lodNode.lod=&lod;lodNode.templateClass=bf::lodObjectTemplateClass;lod.selectorClass=bf::distanceLodSelectorClass;
                    lod.children={&shape,&visual};lod.relativeLevel=[](const auto&){return 1;};shape.geometry=&binding.geometry;shape.parent=visual.parent=&lodNode;
                    if(route==0)owner.geometry=&binding.geometry;
                    else if(route==1){owner.firstChild=&lodNode;lodNode.parent=&owner;}
                    else {owner.firstChild=&branch;branch.parent=&owner;branch.firstChild=&lodNode;lodNode.parent=&branch;}
                    bf::CollisionGeometryCache cache;cache.owner=&owner;bf::CollisionTraversalContext context;
                    auto face=cache.getFaces(1,context);auto vertex=cache.getVertices(1,context);
                    if(face==&binding.faces&&vertex==&binding.vertices&&!context.forceHighestLod)++resolved;
                    uint32_t expectedSelection=0;bf::selectResponseCollisionLod(uint32_t(mesh.collisionLods.size()),1,expectedSelection);
                    if(selection==expectedSelection&&lodNode.child(context)==&visual)++selectionMatches;
                    auto data=bf::selectedCollisionMesh(mesh.collisionLods,expectedSelection);
                    for(unsigned stage=0;stage<2;++stage) {
                        if(stage)owner.setPhysicsPosition({40,12,10});
                        if(tree)binding.treeWorld=bf::treeCollisionTransform(owner.worldTransform(),bf::V3{1,1,1});
                        if(!data||!face)continue;
                        bf::V3 translation=stage?bf::V3{40,12,10}:bf::V3{32,16,8};
                        auto point=[&](bf::V3 p){return bf::V3{p.z,p.y,-p.x}+translation;};unsigned attempted=0;
                        for(const auto& f:data->bspFaces) {
                            if(simd::length_squared(f.normal)==0)continue;
                            auto center=(data->vertices[f.vertices[0]].position+data->vertices[f.vertices[1]].position+data->vertices[f.vertices[2]].position)/3.0f;
                            auto start=center+f.normal*.25f,direction=f.normal*-.5f;
                            auto expected=bf::queryCollisionMeshLocal(*data,start,direction);
                            auto h=face->query(owner.worldTransform(),point(start),bf::V3{direction.z,direction.y,-direction.x},1);
                            ++probes;++objectProbes;
                            if(h&&expected&&h->face==expected->face&&h->material==expected->material&&simd::length(h->point-point(expected->point))<.001f&&
                                simd::length(h->normal-bf::V3{expected->normal.z,expected->normal.y,-expected->normal.x})<.001f&&
                                std::fabs(h->normalDistance-expected->normalDistance)<.001f&&std::fabs(h->segmentDistance-expected->segmentDistance)<.001f){++matches;++objectMatches;}
                            if(++attempted==3)break;
                        }
                    }
                }
                std::cout<<name<<" routes=3 matches="<<objectMatches<<'/'<<objectProbes<<'\n';
            }
            auto routes=scene.meshes.size()*3;
            std::cout<<"meshes="<<scene.meshes.size()<<" routes="<<routes<<" resolved="<<resolved<<" matching_selections="<<selectionMatches
                <<" refresh_requests="<<refreshes<<" before_after_probes="<<probes<<" matches="<<matches<<'\n';
            bool failedMesh=false;for(const auto& [reason,count]:scene.skipped){std::cout<<"unresolved="<<count<<' '<<reason<<'\n';if(reason.rfind("standardmesh/",0)==0||reason.rfind("treemesh/",0)==0)failedMesh=true;}
            return failedMesh||resolved!=routes||selectionMatches!=routes||probes==0||matches!=probes?1:0;
        }
        if(command=="object-hierarchy-audit") {
            bf::Vfs v;v.mountLevel(argv[2]);auto terrain=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto scene=bf::Scene::load(v,terrain.prefix);size_t probes=0,matches=0,refreshes=0,linked=0;
            std::cout<<"Retail collision shapes in a synthetic connected-object fixture. Not retail scene placement or a complete world update.\n"
                <<"Root: quarter turn about Y, position 32/16/8. Child offset 2/3/4; grandchild offset 1/0/0. Move root to 40/12/10 through recovered position setter.\n"
                <<"Use collision request 1 with count fallback; direct mesh interfaces are fixture inputs. Test three face centers before and after movement; compare against independently translated local hits.\n"
                <<"Grid refresh callback records requests only; native world-grid contents are not modeled. Tree scale is identity.\n";
            for(const auto& entry:scene.meshes) {
                const auto& name=entry.first;const auto& mesh=entry.second;
                bf::ObjectNode root,child,shape;root.flags=bf::ObjectNode::rootFlag;root.world.columns[0]={0,0,-1,0};root.world.columns[2]={1,0,0,0};root.world.columns[3]={32,16,8,1};
                root.firstChild=&child;child.parent=&root;child.firstChild=&shape;shape.parent=&child;
                child.relative.columns[3]={2,3,4,1};shape.relative.columns[3]={1,0,0,1};child.flags=shape.flags=bf::ObjectNode::poseDirty;
                shape.flags|=0x200;root.refreshGrid=[&](auto&){++refreshes;};uint32_t selection=0;
                bf::CollisionEligibilityCalls eligible;
                eligible.selectVertices=[&](uint8_t request)->std::function<uint32_t()>{bf::selectResponseCollisionLod(uint32_t(mesh.collisionLods.size()),request,selection);return [&]{auto m=bf::selectedCollisionMesh(mesh.collisionLods,selection);return m?uint32_t(m->vertices.size()):0;};};
                eligible.selectFaces=[&](uint8_t request){eligible.selectVertices(request);return true;};
                bf::ResponseLink rootResponse,shapeResponse;rootResponse.owner=&root;shapeResponse.owner=&shape;root.response=&rootResponse;shape.response=&shapeResponse;
                shapeResponse.shouldCheck=[&](auto&){return bf::shouldCheckObjectCollision(shape.flags,true,eligible);};
                bf::CollisionTraversalContext context;bool included=rootResponse.getNext(context)==&shapeResponse;if(included)++linked;
                auto data=bf::selectedCollisionMesh(mesh.collisionLods,selection);size_t objectProbes=0,objectMatches=0;
                for(unsigned stage=0;stage<2;++stage) {
                    if(stage)root.setPhysicsPosition({40,12,10});
                    if(!included||!data)continue;
                    bf::V3 translation=stage?bf::V3{44,15,7}:bf::V3{36,19,5};unsigned attempted=0;
                    auto point=[&](bf::V3 p){return bf::V3{p.z,p.y,-p.x}+translation;};
                    for(const auto& f:data->bspFaces) {
                        if(simd::length_squared(f.normal)==0)continue;
                        auto center=(data->vertices[f.vertices[0]].position+data->vertices[f.vertices[1]].position+data->vertices[f.vertices[2]].position)/3.0f;
                        auto start=center+f.normal*.25f,direction=f.normal*-.5f;
                        auto expected=bf::queryCollisionMeshLocal(*data,start,direction);
                        auto h=bf::queryCollisionMeshWorld(*data,shape.worldTransform(),point(start),bf::V3{direction.z,direction.y,-direction.x});
                        ++probes;++objectProbes;
                        if(h&&expected&&h->face==expected->face&&h->material==expected->material&&simd::length(h->point-point(expected->point))<.001f&&
                            simd::length(h->normal-bf::V3{expected->normal.z,expected->normal.y,-expected->normal.x})<.001f&&
                            std::fabs(h->normalDistance-expected->normalDistance)<.001f&&std::fabs(h->segmentDistance-expected->segmentDistance)<.001f){++matches;++objectMatches;}
                        if(++attempted==3)break;
                    }
                }
                std::cout<<name<<" selected="<<selection<<" linked="<<included<<" matches="<<objectMatches<<'/'<<objectProbes<<'\n';
            }
            std::cout<<"meshes="<<scene.meshes.size()<<" linked_shapes="<<linked<<" root_refresh_requests="<<refreshes<<" before_after_probes="<<probes<<" matches="<<matches<<'\n';
            bool failedMesh=false;for(const auto& [reason,count]:scene.skipped){std::cout<<"unresolved="<<count<<' '<<reason<<'\n';if(reason.rfind("standardmesh/",0)==0||reason.rfind("treemesh/",0)==0)failedMesh=true;}
            return failedMesh||probes==0||matches!=probes?1:0;
        }
        if(command=="object-transform-audit") {
            bf::Vfs v;v.mountLevel(argv[2]);auto terrain=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto scene=bf::Scene::load(v,terrain.prefix);size_t probes=0,hits=0,matches=0,selectedProbes=0,selectedHits=0;
            size_t selectedZero=0,selectedOne=0,emptySelected=0;
            // Exact quarter turn and power-of-two scale keep the expectations
            // independent of the recovered matrix routines and bound rounding.
            bf::M4 m=matrix_identity_float4x4;m.columns[0]={0,0,-1,0};m.columns[2]={1,0,0,0};m.columns[3]={32,16,8,1};
            std::cout<<"Retail collision data with synthetic world transforms and collision-entry requests. Not original gameplay or original scene placement.\n"
                <<"Fixtures: quarter turn about Y, translation 32/16/8, with and without StandardMesh scale 2/0.5/4; at most three face-center crossings per entry.\n"
                <<"Selection fixture: source is soldier, target has directly resolved geometry; request 1 with the original count fallback. World grid, owner graph and TreeMesh scale lifecycle are not simulated.\n";
            for(const auto& [name,mesh]:scene.meshes) {
                uint32_t selected=0;bf::selectResponseCollisionLod(uint32_t(mesh.collisionLods.size()),bf::objectFaceCollisionLod(1,true),selected);
                auto chosen=bf::selectedCollisionMesh(mesh.collisionLods,selected);
                if(selected)++selectedOne;else ++selectedZero;if(!chosen||chosen->bspFaces.empty())++emptySelected;
                std::cout<<name<<" entries="<<mesh.collisionLods.size()<<" soldier_request=1 selected="<<selected<<" selected_faces="<<(chosen?chosen->bspFaces.size():0)<<'\n';
                for(size_t lod=0;lod<mesh.collisionLods.size();++lod) {
                    const auto& d=mesh.collisionLods[lod];unsigned attempted=0;
                    for(const auto& f:d.bspFaces) {
                        if(simd::length_squared(f.normal)==0)continue;
                        auto center=(d.vertices[f.vertices[0]].position+d.vertices[f.vertices[1]].position+d.vertices[f.vertices[2]].position)/3.0f;
                        auto start=center+f.normal*.25f,direction=f.normal*-.5f;
                        auto expected=bf::queryCollisionMeshLocal(d,start,direction);
                        for(bool scaled:{false,true}) {
                            bf::V3 scale=scaled?bf::V3{2,.5f,4}:bf::V3{1,1,1};
                            auto toWorld=[&](bf::V3 p,bool point){p*=scale;bf::V3 r={p.z,p.y,-p.x};if(point)r+=bf::V3{32,16,8};return r;};
                            auto h=bf::queryCollisionMeshWorld(d,m,toWorld(start,true),toWorld(direction,false),1,scaled?std::optional<bf::V3>{scale}:std::nullopt);
                            ++probes;if(lod==selected)++selectedProbes;
                            if(h){++hits;if(lod==selected)++selectedHits;}
                            auto close=[](bf::V3 a,bf::V3 b){return simd::length(a-b)<.001f;};
                            if(h&&expected&&h->face==expected->face&&h->material==expected->material&&close(h->point,toWorld(expected->point,true))&&close(h->normal,toWorld(expected->normal,false))&&
                                std::fabs(h->normalDistance-expected->normalDistance)<.001f&&std::fabs(h->segmentDistance-expected->segmentDistance)<.001f)++matches;
                            else std::cout<<"mismatch="<<name<<" entry="<<lod<<" face="<<attempted<<" scaled="<<scaled<<'\n';
                        }
                        if(++attempted==3)break;
                    }
                }
            }
            std::cout<<"meshes="<<scene.meshes.size()<<" world_probes="<<probes<<" hits="<<hits<<" matching_local_expectations="<<matches
                <<" selected_zero="<<selectedZero<<" selected_one="<<selectedOne<<" selected_empty="<<emptySelected<<" selected_probes="<<selectedProbes<<" selected_hits="<<selectedHits<<'\n';
            bool failedMesh=false;
            for(const auto& [reason,count]:scene.skipped){std::cout<<"unresolved="<<count<<' '<<reason<<'\n';if(reason.rfind("standardmesh/",0)==0||reason.rfind("treemesh/",0)==0)failedMesh=true;}
            return failedMesh||probes==0||matches!=probes?1:0;
        }
        if(command=="object-collision-audit") {
            bf::Vfs v;v.mountLevel(argv[2]);auto terrain=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto scene=bf::Scene::load(v,terrain.prefix);size_t lods=0,vertices=0,faces=0,bspFaces=0,nodes=0,probes=0,hits=0;
            std::map<uint32_t,size_t> vertexMaterials,faceMaterials,bspMaterials;
            std::cout<<"Retail object collision data and synthetic mesh-local crossing probes. Not original gameplay or a full object collision manager.\n"
                <<"Probe assumptions: at most three faces per collision LOD; start 0.25 along stored normal from triangle center; direction -0.5 times that normal; no object transform/scale or eligibility selection.\n";
            for(const auto& [name,mesh]:scene.meshes) {
                std::cout<<name<<" lods="<<mesh.collisionLods.size();
                for(const auto& d:mesh.collisionLods) {
                    ++lods;vertices+=d.vertices.size();faces+=d.faces.size();bspFaces+=d.bspFaces.size();nodes+=d.bspNodes.size();
                    for(const auto& p:d.vertices)++vertexMaterials[p.material];for(const auto& f:d.faces)++faceMaterials[f.material];for(const auto& f:d.bspFaces)++bspMaterials[f.material];
                    unsigned attempted=0,found=0;
                    for(const auto& f:d.bspFaces) {
                        if(simd::length_squared(f.normal)==0)continue;
                        auto center=(d.vertices[f.vertices[0]].position+d.vertices[f.vertices[1]].position+d.vertices[f.vertices[2]].position)/3.0f;
                        auto hit=bf::queryCollisionMeshLocal(d,center+f.normal*.25f,f.normal*-.5f);
                        ++probes;++attempted;if(hit){++hits;++found;}if(attempted==3)break;
                    }
                    std::cout<<" [vertices="<<d.vertices.size()<<" faces="<<d.faces.size()<<" bsp_faces="<<d.bspFaces.size()<<" nodes="<<d.bspNodes.size()<<" probe_hits="<<found<<'/'<<attempted<<']';
                }
                std::cout<<'\n';
            }
            std::cout<<"meshes="<<scene.meshes.size()<<" instances="<<scene.instances.size()<<" colliders="<<scene.colliders.size()<<" lods="<<lods<<" vertices="<<vertices<<" faces="<<faces<<" bsp_faces="<<bspFaces<<" nodes="<<nodes<<" probes="<<probes<<" hits="<<hits<<'\n';
            auto materials=[&](const char* label,const auto& counts){std::cout<<label;for(auto [id,n]:counts)std::cout<<' '<<id<<':'<<n;std::cout<<'\n';};
            materials("vertex_material_counts",vertexMaterials);materials("face_material_counts",faceMaterials);materials("bsp_material_counts",bspMaterials);
            bool failedMesh=false;
            for(const auto& [reason,count]:scene.skipped) {
                std::cout<<"unresolved="<<count<<' '<<reason<<'\n';
                if(reason.rfind("standardmesh/",0)==0||reason.rfind("treemesh/",0)==0)failedMesh=true;
            }
            return failedMesh?1:0;
        }
        if(command=="material-contact-profile") {
            bf::Vfs v;v.mountLevel(argv[2]);auto loaded=bf::loadContactMaterials(v);
            std::cout<<"Contact-property projection of the mounted material startup scripts. General mod/console execution is outside this loader.\n";
            std::cout<<"scripts="<<loaded.scripts.size()<<" definitions="<<loaded.materials.definitions().size()<<" writes="<<loaded.propertyWrites
                <<" non_contact_commands="<<loaded.nonContactCommands<<" unresolved="<<loaded.issues.size()<<" complete="<<loaded.complete()<<'\n';
            for(const auto& script:loaded.scripts)std::cout<<"script="<<script<<'\n';
            for(const auto& issue:loaded.issues)std::cout<<"unresolved="<<issue<<'\n';
            for(unsigned id:{0,3,10,11,12,13,41,999}) {
                auto result=loaded.materials.lookup(id);const auto& m=result.values;
                std::cout<<"material="<<id<<" resolved="<<(result.resolvedId?std::to_string(*result.resolvedId):"builtin")
                    <<" friction="<<m.friction<<" elasticity="<<m.elasticity<<" resistance="<<m.resistance<<'\n';
                if(result.resolvedId) {
                    const auto& d=loaded.materials.definitions().at(*result.resolvedId);
                    std::cout<<"  created="<<d.createdAt<<'\n';
                    for(unsigned i=0;i<3;++i)std::cout<<"  "<<std::array<const char*,3>{"friction","elasticity","resistance"}[i]<<"_source="
                        <<(d.writtenAt[i].empty()?"Material constructor":d.writtenAt[i])<<'\n';
                }
            }
            return 0;
        }
        if(command=="terrain-response-trace") {
            if(argc!=4||std::string(argv[3])!="fixture")throw std::runtime_error("Use terrain-response-trace MAP fixture; this is not a gameplay simulation");
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            // Explicitly use the self-contained definition stage, not an
            // unresolved projection of the whole material startup chain.
            auto loaded=bf::loadContactMaterials(v,"bf1942/game/materialmanagerdefine.con");
            if(!loaded.complete())throw std::runtime_error("Material definition stage is incomplete");
            bf::PositionalPhysics p;bf::SoldierCollisionPoints body;bf::SoldierResponse response(1);
            const float x=t.worldSize*0.65f,z=t.worldSize*0.60f;
            p.position={x,t.facetedCollisionSurfaceAt(x,z).height+0.9f,z};p.velocity={0,-1,0};
            bf::SimulationCadence cadence(30,0,0,0);const float dt=cadence.physicsDt();unsigned contacts=0;
            std::cout<<"Restricted synthetic integration fixture on retail terrain. Not reference gameplay and not the viewer controller.\n"
                <<"Assumptions: awake root soldier; grip 1; zero body offset; fixed identity rotation; no angular velocity, drag, object contacts or water; land broad-phase admitted; gravity modifier 1; initial velocity 0/-1/0; no movement input.\n"
                <<"Materials: definition-stage only ("<<loaded.scripts.front()<<"); later startup execution is not claimed.\n"
                <<"Order: positional update, rotational accumulator clear, gravity queue, object contacts (empty fixture), terrain contacts, impulse, friction. New response forces remain queued until the next frame.\n"
                <<"frame,stage,x,y,z,vx,vy,vz,queued_ay,queued_fx,queued_fy,queued_fz,contacts\n";
            auto row=[&](unsigned frame,const char* stage){std::cout<<frame<<','<<stage<<','<<p.position.x<<','<<p.position.y<<','<<p.position.z<<','<<p.velocity.x<<','<<p.velocity.y<<','<<p.velocity.z<<','<<p.acceleration.y<<','<<p.friction.x<<','<<p.friction.y<<','<<p.friction.z<<','<<contacts<<'\n';};
            for(unsigned frame=1;frame<=6;++frame) {
                contacts=0;p.updatePosition(dt);p.finishRotationalFriction();p.queueGravity(-14.73f,1);row(frame,"integrated");
                bf::SingleObjectResponseCalls calls;calls.setCollisionChecked=[](uint32_t){};calls.isSleeping=[]{return false;};
                calls.objectContacts=[](float){};
                calls.terrainContacts=[&](float) {
                    contacts=bf::visitSoldierTerrainContacts(t,body,matrix_identity_float3x3,p.position,[&](bf::V3 point){return bf::rootTangentSpeed(point,p.position,p.velocity,{0,0,0});},
                        [&](const bf::SoldierTerrainContact& c) {
                            if(c.invokesCollisionCallback)response.considerSupport(c.normal);
                            response.accumulate(c.relativePoint,c.velocity,c.normal,loaded.materials.lookup(c.bodyMaterial).values,
                                loaded.materials.lookup(c.terrainMaterial).values,c.penetration);
                        });
                };
                calls.solveImpulse=[&]{auto r=response.solveRootSoldierImpulse(30);p.position+=r.positionDelta;p.acceleration+=r.accelerationAtBodyOrigin;};
                calls.addFriction=[&] {
                    auto r=response.frictionResponse(-14.73f,30,0);
                    if(r.applied){p.addFriction(p.position,r.frictionAcceleration);p.acceleration+=r.resistanceAcceleration;}
                };
                bf::dispatchSingleObjectResponse({0x200,true,true},dt,frame,calls);row(frame,"response_queued");
            }
            return 0;
        }
        if(command=="terrain-contact-probe") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            bf::SoldierCollisionPoints body;float x=t.worldSize*0.65f,z=t.worldSize*0.60f;
            auto surface=t.facetedCollisionSurfaceAt(x,z);bf::V3 origin={x,surface.height+0.9f,z};
            std::cout<<"Retail terrain contact probe; synthetic placement: zero body offset, identity rotation, origin 0.9 above sampled terrain, velocity 0/-1/0. Faceted query; eligibility, water and scheduling are not simulated.\n";
            std::cout<<"origin="<<origin.x<<'/'<<origin.y<<'/'<<origin.z<<" sea_floor="<<t.seaFloorLevel<<" normal="<<surface.normal.x<<'/'<<surface.normal.y<<'/'<<surface.normal.z<<'\n';
            std::cout<<"vertex,world_x,world_y,world_z,normal_x,normal_y,normal_z,penetration,body_material,terrain_material,collision_callback\n";
            unsigned count=bf::visitSoldierTerrainContacts(t,body,matrix_identity_float3x3,origin,[](bf::V3){return bf::V3{0,-1,0};},
                [](const bf::SoldierTerrainContact& c){std::cout<<c.vertex<<','<<c.worldPoint.x<<','<<c.worldPoint.y<<','<<c.worldPoint.z<<','<<c.normal.x<<','<<c.normal.y<<','<<c.normal.z<<','<<c.penetration<<','<<c.bodyMaterial<<','<<c.terrainMaterial<<','<<c.invokesCollisionCallback<<'\n';});
            std::cout<<"contacts="<<count<<'\n';return 0;
        }
        if(command=="collision-points") {
            if(std::string(argv[2])!="recovered")throw std::runtime_error("Use collision-points recovered");
            bf::SoldierCollisionPoints points;
            std::cout<<"Recovered fixed collision points, zero offset; not animated bone hit volumes.\nindex,x,y,z,material,used_by_soldier_terrain_loop\n";
            for(unsigned i=0;i<points.points().size();++i) {
                const auto& point=points.points()[i];
                std::cout<<i<<','<<point.position.x<<','<<point.position.y<<','<<point.position.z<<','<<point.material<<','<<(i<points.terrainPointCount)<<'\n';
            }
            return 0;
        }
        if(command=="contact-trace") {
            if(std::string(argv[2])!="fixture")throw std::runtime_error("Use contact-trace fixture");
            std::cout<<"Synthetic contact fixture: stationary body, uphill surface input 6, material pair 1/0.8, gravity -14.73, fps 30. Forces only; no simulated terrain or gameplay equivalence.\n";
            std::cout<<"slope_degrees,friction_y,friction_z,resistance_y,resistance_z,grip_flags\n";
            for(float degrees:{0.0f,30.0f,45.0f,60.0f}) {
                float angle=degrees*3.14159265358979323846f/180.0f;
                bf::SoldierResponse response(1);bf::V3 normal={0,std::cos(angle),-std::sin(angle)};
                response.surfaceSpeed={0,0,6};response.considerSupport(normal);
                response.accumulate({0,0,0},{0,0,0},normal,{1,0,0.01f},{0.8f,0,0.08f});
                auto out=response.frictionResponse(-14.73f,30,0);
                std::cout<<degrees<<','<<out.frictionAcceleration.y<<','<<out.frictionAcceleration.z<<','<<out.resistanceAcceleration.y<<','<<out.resistanceAcceleration.z<<','<<unsigned(response.flags)<<'\n';
            }
            return 0;
        }
        if(command=="motion-trace") {
            if(std::string(argv[2])!="standing")throw std::runtime_error("Use motion-trace standing");
            bf::SoldierMotion motion;
            std::cout<<"input_update,forward_input,forward_state,local_forward_velocity\n";
            for(int i=0;i<25;++i){float input=i<7?1:(i<18?0:-1);motion.advance(input,0);auto v=motion.velocity();std::cout<<i+1<<','<<input<<','<<motion.forwardState<<','<<v.forward<<'\n';}
            return 0;
        }
        if(command=="physics-inventory") {
            bf::Vfs v;v.mountLevel(argv[2]);
            const std::regex key("(speed|acceleration|deacceleration|gravity|mass|drag|grip|friction|restitution|spring|damping|torque|jump|posecamerapos|characterheight|collision|responsephysics|mobilephysics)",std::regex::icase);
            for(const auto& name:v.names()) {
                auto ext=std::filesystem::path(name).extension().string();
                if(ext!=".con" && ext!=".inc")continue;
                std::istringstream lines(v.text(name));std::string line;size_t number=0;bool comment=false;
                while(std::getline(lines,line)) {
                    ++number;auto normalized=bf::canonical(line);auto start=normalized.find_first_not_of(" \t\r");
                    if(start==std::string::npos)continue;normalized=normalized.substr(start);
                    if(normalized.rfind("beginrem",0)==0){comment=true;continue;}
                    if(normalized.rfind("endrem",0)==0){comment=false;continue;}
                    if(comment||normalized.rfind("rem ",0)==0)continue;
                    if(std::regex_search(line,key))std::cout<<v.source(name)<<"\t"<<name<<":"<<number<<"\t"<<line<<'\n';
                }
            }
            return 0;
        }
        if(command=="material-map-inventory") {
            bf::Vfs v;v.mountLevel(argv[2]);auto t=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            size_t counts[16]={};for(auto packed:t.packedMaterials){++counts[packed>>4];++counts[packed&15];}
            std::cout<<"map="<<t.name<<" material_side="<<t.materialSide<<" packed_bytes="<<t.packedMaterials.size()<<" coordinate_scale="<<t.materialScale<<'\n';
            for(unsigned id=0;id<16;++id)if(counts[id])std::cout<<"material="<<id<<" samples="<<counts[id]<<'\n';
            std::cout<<"east_village_spawn_material="<<t.materialAt(t.worldSize*0.65f,t.worldSize*0.60f)<<'\n';
            return 0;
        }
        if(command=="audit-level") {
            bf::Vfs v;v.mountLevel(argv[2]);auto terrain=bf::Terrain::load(v,std::filesystem::path(argv[2]).stem().string());
            auto scene=bf::Scene::load(v,terrain.prefix);auto atlas=terrain.textureAtlas(v);
            std::cout<<"archives="<<v.archiveCount()<<" placements="<<scene.placementCount<<" instances="<<scene.instances.size()<<" meshes="<<scene.meshes.size()<<" colliders="<<scene.colliders.size()<<" atlas="<<atlas.width<<"x"<<atlas.height<<'\n';
            for(auto& [reason,count]:scene.skipped)std::cout<<"Skipped "<<count<<" "<<reason<<'\n';
            return 0;
        }
        if (command == "verify") {
            std::vector<std::filesystem::path> paths;
            for (auto& f : std::filesystem::recursive_directory_iterator(argv[2]))
                if (f.is_regular_file() && bf::canonical(f.path().extension().string()) == ".rfa") paths.push_back(f.path());
            if (paths.empty()) throw std::runtime_error("No RFA archives found");
            std::sort(paths.begin(),paths.end());
            uint64_t bytes=0, files=0, failures=0;
            for (auto& path : paths) {
                try {
                    bf::Archive archive(path);
                    for (const auto& entry : archive.entries()) {
                        try { bytes += archive.read(entry).size(); ++files; }
                        catch (const std::exception& e) { ++failures; std::cerr << path << ": " << entry.name << ": " << e.what() << '\n'; }
                    }
                    std::cout << path.filename().string() << ": " << archive.entries().size() << " entries\n";
                } catch (const std::exception& e) { ++failures; std::cerr << path << ": " << e.what() << '\n'; }
            }
            std::cout << "Archives=" << paths.size() << " decoded_assets=" << files << " decoded_bytes=" << bytes << " failures=" << failures << '\n';
            return failures ? 1 : 0;
        }
        bf::Archive archive(argv[2]);
        if (command == "list") {
            for (const auto& e : archive.entries()) std::cout << e.size << '\t' << e.name << '\n';
        } else if (command == "cat" && argc == 4) {
            auto bytes=archive.read(argv[3]);
            std::cout.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());
        } else throw std::runtime_error("Unknown command or missing asset name");
    } catch (const std::exception& e) { std::cerr << "Error: " << e.what() << '\n'; return 1; }
}
