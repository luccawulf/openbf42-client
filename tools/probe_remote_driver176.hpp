// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "remote_vehicle_correction176.hpp"
#include "remote_vehicle_body175.hpp"
#include "remote_aircraft_sample175.hpp"
#include "object_world_registry.hpp"
#include "network_client_level143.hpp"
#include "object_rotational149.hpp"

namespace bf::driverfixture {
inline net::NetworkGhostPayload drivingSnapshot(RemoteGameWorld& world,RemoteActorWorld143& actors,uint16_t id,bool control){
    net::NetworkBitWriter bits(8192);
    const auto& descriptor=*world.network().descriptors().at(id);
    for(const auto& group:descriptor.properties()){
        const auto& ref=group.front();auto* part=ref.vehiclePart();auto* node=ref.associatedObject();
        auto* owner=node?actors.owner(*node):nullptr;
        if(ref.simpleObject()){
            const bool root=node==world.network().objects().at(id);
            vehiclefixture176::writeBody(bits,root?0x3ef:0,node->worldTransform(),*owner->dynamicPhysics(),control);
        }else if(ref.position())continue;
        else if(dynamic_cast<EngineNetworkable150*>(part)){
            const auto& drive=owner->engine()->state();const auto& steering=*owner->definition()->rotational;
            bits.writeUnsigned(0x3ff,10);
            bits.writeBool(drive.running);bits.writeBool(drive.disabled);bits.writeBool(drive.braking);
            unsigned width=0;while(((1u<<width)-1u)<drive.settings.gears+1u)++width;
            bits.writeUnsigned(drive.gear,width);
            const auto angle=[&](unsigned axis,float value){
                const float span=1.25f*std::max(std::abs(steering.minimum[axis]),std::abs(steering.maximum[axis]));
                vehiclefixture176::writeNormalized(bits,span?value/span:0,16);
            };
            angle(2,drive.settings.throttle.angle);angle(0,drive.yaw.angle);angle(2,drive.settings.throttle.speed);
            for(float value:{drive.rpm,drive.normalizedYaw,drive.feedback})vehiclefixture176::writeNormalized(bits,value/1.25f,12);
            bits.writeUnsigned(0,32);
        }else if(dynamic_cast<SpringNetworkable151*>(part)){
            bits.writeBool(true);vehiclefixture176::writeVector(bits,node->relativeTransform().columns[3].xyz);
            vehiclefixture176::writeVector(bits,owner->spring()->suspension.previousError);
        }else if(auto* rotation=dynamic_cast<RotationalNetworkable150*>(part)){
            const auto& state=*owner->rotational();const auto& axes=*owner->definition()->rotational;
            const unsigned mask=control?0x7f:rotation->enabledFields();bits.writeUnsigned(mask,7);
            for(unsigned axis=0;axis<3;++axis)if(mask&(1u<<axis))vehiclefixture176::writeNormalized(bits,state.angles[axis]/180.f,16);
            for(unsigned axis=0;axis<3;++axis)if(mask&(8u<<axis)){
                float span=16.f*std::abs(axes.maximumSpeed[axis]);
                vehiclefixture176::writeNormalized(bits,span?state.speeds[axis]/span:0,16);
            }
            if(mask&64)vehiclefixture176::writeNormalized(bits,state.excess.y/41.f,16);
        }else if(dynamic_cast<FirearmNetworkable151*>(part))bits.writeUnsigned(0,2);
        else throw std::runtime_error("Unknown ground driver correction fixture property");
    }
    return {bits.bytes(),bits.bitSize()};
}
inline void drivingRtt(RemoteGameWorld& world,RemoteActorWorld143& actors,net::NetworkClientLevel143& level,ObjectNode& root,
                       uint16_t id,unsigned throttle,unsigned steer,float dt,const Terrain& terrain){
    auto& objects=level.worldObjects();
    auto& queue=world.localPlayer()->identity().actions();queue.clear(48000);
    const auto start=root.worldPosition();auto* body=actors.owner(root)->dynamicPhysics();
    auto active=[&](uint16_t object){
        net::NetworkGhostBatch batch;batch.simulationFrame=500;
        auto& rec=batch.records.emplace_back();rec.networkId=object;rec.action=net::NetworkGhostRecord::Action::Update;
        rec.initial=true;rec.state=drivingSnapshot(world,actors,object,false);world.applyGhosts(batch);
    };
    const bool takeover=std::getenv("OPENBF42_AUDIT_ACTIVE_GHOST176");
    if(takeover)active(id);
    CollisionTraversalContext traversal;
    if(std::getenv("OPENBF42_AUDIT_NEARBY_DRIVERS176")){
        const auto bounds=remoteVehiclePhysicsBounds175(root,traversal);
        demand(bounds.has_value(),"Nearby vehicle fixture requires the real hull bounds");
        const float separation=bounds->maximum.x-bounds->minimum.x+.35f;
        const auto second=start+V3{separation,0,0};
        net::ServerCreateObjectEvent create;create.templateId=actors.owner(root)->definition()->id();create.networkId=51031;
        create.transform=net::ServerCreateObjectEvent::Transform{{second.x,second.y,second.z},{0,0,0}};
        world.applyEvent(create);active(create.networkId);
        if(std::getenv("OPENBF42_AUDIT_OCCUPIED_PEER176")){
            auto* soldier=world.localPlayer()->identity().defaultVehicle();

            auto createActor=[&](uint16_t netId,uint32_t declaration){
                net::ServerCreateObjectEvent event;event.networkId=netId;event.templateId=declaration;world.applyEvent(event);
            };
            createActor(52000,level.runtime().objects().find("MultiPlayerFreeCamera")->id());createActor(53000,actors.owner(*soldier)->definition()->id());
            net::ServerCreatePlayerEvent player;player.team=2;player.remote=true;player.playerId=27;
            player.networkId=54000;player.defaultCameraId=player.defaultVehicleId=52000;player.name="Second driver";
            auto activateSoldier=[&](uint16_t netId,V3 position){
                net::NetworkBitWriter payload(64);
                payload.writeUnsigned(1,14);payload.writeBool(false);
                vehiclefixture176::writeVector(payload,position);
                net::NetworkGhostBatch packet;packet.simulationFrame=500;
                packet.records.push_back({net::NetworkGhostRecord::Action::Update,netId,true,{payload.bytes(),payload.bitSize()}});
                world.applyGhosts(packet);
            };
            activateSoldier(53000,second);
            world.applyEvent(player);world.applyEvent(net::ServerSetVehicleEvent{27,53000,true});
            net::ServerScoreMessageEvent live;live.playerId=27;live.reason=7;world.applyEvent(live);
            world.applyEvent(net::ServerSetVehicleEvent{27,51031,false});
            auto* peer=world.network().objects().at(51031);
            demand(world.player(27)->controlState().controlled==peer&&
                &world.network().objects().at(53000)->root()==peer,"Second player did not enter the adjacent vehicle");
            if(std::getenv("OPENBF42_AUDIT_FOOT_PEER176")){
                createActor(55000,actors.owner(*soldier)->definition()->id());
                activateSoldier(55000,start-V3{separation,0,0});
            }
        }
        objects.drainGrid();
        std::cout<<"driving176 adjacent hull separation="<<separation<<" root radii="<<2*root.boundingRadius(traversal)<<std::endl;
    }
    const auto verifyMobileContact=[&]{
        auto* peer=world.network().objects().at(51031);auto* peerOwner=actors.owner(*peer);
        auto* peerBody=peerOwner->dynamicPhysics();const auto peerPose=peer->worldTransform();
        const auto ourPose=root.worldTransform();auto& chassis=*actors.owner(root);
        auto* lod=chassis.dynamicResponse()->cache.getVertices(0,traversal);
        auto* points=lod&&lod->selectedVertices?lod->selectedVertices():nullptr;
        demand(points&&!points->empty(),"Ground RTT fixture has no hull collision vertices");
        const auto front=std::max_element(points->begin(),points->end(),[](const auto& a,const auto& b){return a.position.z<b.position.z;});
        auto* faces=peerOwner->dynamicResponse()->cache.getFaces(objectFaceCollisionLod(root.boundingRadius(traversal),false),traversal);
        const float r=peer->boundingRadius(traversal);std::optional<CollisionMeshHit> face;
        for(float y=-1;faces&&!face&&y<=1;y+=.25f){
            auto hit=faces->query(peerPose,peer->worldPosition()+V3{0,y,-r},V3{0,0,2*r},1);
            if(hit&&hit->normal.z<-.65f)face=hit;
        }
        demand(face.has_value(),"No rear hull face for a moving-peer impact");
        auto approach=matrix_identity_float4x4;approach.columns[3].xyz=face->point+V3{0,0,.08f}-front->position;
        root.setRootAbsoluteTransformation(approach);
        auto sourceBody=readRemoteVehicleBody175(root,*body);sourceBody.linear.velocity={0,0,9};
        auto collision=[&](float peerSpeed){
            peerBody->linear.velocity={0,0,peerSpeed};
            VehicleResponse result(chassis.dynamicResponse()->permanentGrip());
            actors.gatherGroundScenery(root,chassis,result,sourceBody,[](uint32_t){return ContactMaterial{};});
            std::cout<<"contact176 localGroups="<<chassis.dynamicResponse()->collisionGroups()<<" peerGroups="<<peerOwner->dynamicResponse()->collisionGroups()<<" contacts="<<result.contacts.count<<" correctionZ="<<result.contacts.penetrationCorrection.z<<" velocity="<<result.contacts.meanVelocity.z<<" targetDist="<<simd_distance(root.worldPosition(),peer->worldPosition())<<std::endl;
            demand(result.contacts.count>0&&result.contacts.penetrationCorrection.z<0,"Vehicle hulls touched without a blocking local contact");
            demand(simd_equal(peerPose,peer->worldTransform())&&simd_all(peerBody->linear.velocity==V3{0,0,peerSpeed}),
                "Driver prediction changed the peer's authoritative motion");
            return result.contacts.meanVelocity.z;
        };
        const float stopped=collision(0),closing=collision(-2);
        demand(closing>stopped,"Vehicle-to-vehicle contact ignored the peer's closing speed");
        if(std::getenv("OPENBF42_AUDIT_RAMMED_DRIVER207")){
            // A server-owned vehicle reaches an idle local driver. Use the
            // real hulls and suspension phases, preserving the peer's motion.
            body->linear.velocity={};body->sleepiness=0;
            auto* response=chassis.dynamicResponse();
            response->contacts=SoldierResponse(response->permanentGrip());
            peerBody->sleepiness=20;
            const auto before=root.worldPosition();
            actors.solveVehicleWheels(&terrain,&root,false);
            demand(!response->contacts.count,"Queued a peer collision when no numbered driver tick would consume it");
            actors.solveVehicleWheels(&terrain,&root,true);
            const auto queued=response->contacts.penetrationCorrection;
            const auto contacts=response->contacts.count;
            demand(contacts>0&&queued.z<0,"An approaching occupied vehicle did not queue its impact on the sleeping local driver");
            demand(actors.solveControlledVehicleContacts(root,{&root},terrain,false),"Sleeping driver failed its separate contact solve");
            const auto shift=root.worldPosition()-before;
            demand(simd_distance(shift,queued)<.0002f&&simd_equal(peerPose,peer->worldTransform())&&
                simd_all(peerBody->linear.velocity==V3{0,0,-2}),"Sleeping hull missed the pending impact or changed its network-owned peer");
            std::cout<<"PASS approaching peer rammed sleeping "<<chassis.definition()->name
                <<" with "<<contacts<<" contacts, shifting the local chassis "<<simd_length(shift)<<" m before the next receipt"<<std::endl;
            // Repeat the impact through the game world's normal ordered phases,
            // then acknowledge that impact with three newer inputs still queued.
            constexpr uint32_t impactSequence=52500;
            queue.clear(impactSequence);
            auto tickToContact=[&]{
                world.beginClientFrame(dt,1,0,{});world.advanceSimulationTick();
                const auto& action=queue.add(originalAiPlayerAction({}));
                world.applyLocalStationInput(originalServerActionInput(action.payload),dt);
                world.updateControlledObjects(dt);world.updateVehicleSprings(dt);world.predictSimulationObjects();
            };
            tickToContact();
            root.setRootAbsoluteTransformation(approach);body->linear.velocity={};body->sleepiness=0;
            peer->setRootAbsoluteTransformation(peerPose);peerBody->linear.velocity={0,0,-2};peerBody->sleepiness=20;
            response->contacts=SoldierResponse(response->permanentGrip());
            world.solveVehicleWheels();world.finishObjectUpdate();
            demand(simd_distance(root.worldPosition(),before)>.001f,"The game's ordinary contact phases lost the incoming impact");
            const auto impactPosition=root.worldPosition();
            const auto impactState=drivingSnapshot(world,actors,id,true);
            auto clearRoad=peerPose;clearRoad.columns[3].x+=100;
            peer->setRootAbsoluteTransformation(clearRoad);peerBody->linear.velocity={};active(51031);
            for(int tick=0;tick<3;++tick){tickToContact();world.solveVehicleWheels();world.finishObjectUpdate();}
            const auto predicted=root.worldPosition();
            net::NetworkGhostBatch receipt;receipt.simulationFrame=803;
            auto& ack=receipt.control.emplace();ack.networkId=id;ack.inputSequence=impactSequence;ack.state=impactState;
            world.applyGhosts(receipt);
            const float error=simd_distance(predicted,root.worldPosition());
            const auto first=root.worldTransform();
            demand(queue.size()==3,"An impact receipt did not leave exactly three outstanding inputs");
            world.applyGhosts(receipt);
            std::cout<<"driving207 travelled "<<simd_distance(impactPosition,predicted)<<" m after impact; ACK three inputs late: "<<error<<" m, duplicate displacement "
                <<simd_distance(first.columns[3].xyz,root.worldPosition())<<" m"<<std::endl;
            demand(simd_distance(impactPosition,predicted)>.001f&&error<.025f&&simd_distance(first.columns[3].xyz,root.worldPosition())<.0001f,
                "Replaying a delayed or duplicate impact receipt changed subsequent driving");
            peer->setRootAbsoluteTransformation(peerPose);
        }
        peerBody->linear.velocity={};root.setRootAbsoluteTransformation(ourPose);
        std::cout<<"PASS non-intersecting mobile hulls and contact using relative speed ("<<stopped<<" vs "<<closing<<") with server-owned peer intact\n";
    };
    AiPlayerInput input;input.enabled=uint64_t(1)<<throttle;input.values[throttle]=1;
    std::vector<net::NetworkGhostPayload> samples;
    float maxCorrection=0,maxBasis=0,takeoverCorrection=0;size_t moving=0,corrections=0;
    const unsigned ticks=75;
    const auto step=[&](unsigned tick){
        if(tick==38){input.enabled|=uint64_t(1)<<steer;input.values[steer]=-.25f;}
        if(tick==56)input.values[steer]=0;
        world.beginClientFrame(dt,1,0,{});world.advanceSimulationTick();
        auto& action=queue.add(originalAiPlayerAction(input));world.applyLocalStationInput(originalServerActionInput(action.payload),dt);
        world.updateControlledObjects(dt);world.updateVehicleSprings(dt);
        world.predictSimulationObjects();objects.drainGrid();world.solveVehicleWheels();world.finishObjectUpdate();
    };
    // A matching authority drives independently and never consumes its own
    // rounded receipts. Keep the explicit mid-run scope handoff fixture below.
    const bool independent=!takeover&&!std::getenv("OPENBF42_AUDIT_NEARBY_DRIVERS176");
    if(independent){
        net::NetworkGhostBatch entry;entry.simulationFrame=470;
        auto& initial=entry.control.emplace();initial.networkId=id;initial.inputSequence=47999;
        initial.state=drivingSnapshot(world,actors,id,true);world.applyGhosts(entry);
        for(unsigned tick=0;tick<ticks;++tick){step(tick);samples.push_back(drivingSnapshot(world,actors,id,true));}
        queue.clear(48000);world.applyGhosts(entry);
        input={};input.enabled=uint64_t(1)<<throttle;input.values[throttle]=1;
    }
    for(unsigned tick=0;tick<ticks;++tick){
        if(takeover&&tick==3){
            // getRelevantObjects removes the new owner from ordinary ghosting.
            // Deliver its reliable scope removal after the first three inputs.
            net::NetworkGhostBatch release;
            auto& record=release.records.emplace_back();record.networkId=id;
            record.action=net::NetworkGhostRecord::Action::Deactivate;world.applyGhosts(release);
        }
        const auto previous=root.worldPosition();step(tick);
        if(simd_distance(previous,root.worldPosition())>.001f)++moving;
        if(!independent)samples.push_back(drivingSnapshot(world,actors,id,true));
        if(tick>=3&&tick%3==0&&tick!=18){
            net::NetworkGhostBatch correction;correction.simulationFrame=500+tick-3;
            auto& ack=correction.control.emplace();ack.networkId=id;ack.inputSequence=48000+tick-3;ack.state=samples[tick-3];
            const auto pose=root.worldTransform();world.applyGhosts(correction);
            if(tick==30){
                const auto first=root.worldTransform();world.applyGhosts(correction);
                demand(simd_distance(first.columns[3].xyz,root.worldPosition())<.0001f,"Duplicate ground ACK changed the replayed position");
            }
            ++corrections;const float magnitude=simd_distance(pose.columns[3].xyz,root.worldPosition());
            if(takeover&&tick==3)takeoverCorrection=magnitude;
            else maxCorrection=std::max(maxCorrection,magnitude);
            maxBasis=std::max(maxBasis,simd_distance(pose.columns[2].xyz,root.worldTransform().columns[2].xyz));
        }
    }
    std::cout<<"driving176 "<<actors.owner(root)->definition()->name<<" delayedSnapshots="<<corrections<<" movingTicks="<<moving
        <<" distance="<<simd_distance(start,root.worldPosition())<<" speed="<<simd_length(body->linear.velocity)<<" maxPositionCorrection="<<maxCorrection
        <<" initialScopeHandoff="<<takeoverCorrection<<" maxForwardCorrection="<<maxBasis<<std::endl;
    demand(moving>ticks-7&&simd_distance(start,root.worldPosition())>3,"Adjacent parked hull blocked independent driver motion between round-trip corrections");
    if(std::getenv("OPENBF42_AUDIT_NEARBY_DRIVERS176")){
        verifyMobileContact();
        if(std::getenv("OPENBF42_AUDIT_OCCUPIED_PEER176")){
            if(std::getenv("OPENBF42_AUDIT_FOOT_PEER176"))world.applyEvent(net::ServerDestroyObjectEvent{55000});
            world.applyEvent(net::ServerExitVehicleEvent{27,false});world.applyEvent(net::ServerDestroyPlayerEvent{27});
            world.applyEvent(net::ServerDestroyObjectEvent{53000});world.applyEvent(net::ServerDestroyObjectEvent{52000});
        }
        world.applyEvent(net::ServerDestroyObjectEvent{51031});world.finishObjectUpdate();objects.drainGrid();
    }
    demand(maxCorrection<.025f&&maxBasis<.015f,"Delayed correction forced a visible change on a matching driving trajectory");
}
}
