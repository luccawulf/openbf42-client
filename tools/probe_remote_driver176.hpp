// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "remote_vehicle_correction176.hpp"
#include "remote_vehicle_body175.hpp"
#include "remote_aircraft_sample175.hpp"
#include "object_world_registry.hpp"
#include "network_client_level143.hpp"
#include "object_rotational149.hpp"
#include "soldier_object.hpp"

namespace bf::driverfixture {
inline net::NetworkGhostPayload drivingSnapshot(RemoteGameWorld& world,RemoteActorWorld143& actors,uint16_t id,bool control,
        unsigned rootMask=0x3ef){
    net::NetworkBitWriter bits(8192);
    const auto& descriptor=*world.network().descriptors().at(id);
    for(const auto& group:descriptor.properties()){
        const auto& ref=group.front();auto* part=ref.vehiclePart();auto* node=ref.associatedObject();
        auto* owner=node?actors.owner(*node):nullptr;
        if(ref.simpleObject()){
            const bool root=node==world.network().objects().at(id);
            vehiclefixture176::writeBody(bits,root?rootMask:0,node->worldTransform(),*owner->dynamicPhysics(),control);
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
// A mobile attachment below a static pivot is registered for the ordinary
// update, but the driver's recursive physics walk stops at the pivot.
inline void fixedAttachment(RemoteGameWorld& world,RemoteActorWorld143& actors,uint16_t id){
    auto& root=*world.network().objects().at(id);
    auto& chassis=*actors.owner(root)->dynamicPhysics();
    ObjectNode* selected=nullptr;
    actors.visit([&](ObjectNode& node,const ObjectSimpleOwner136& part){
        if(selected||!node.parent||&node.root()!=&root||!part.dynamicPhysics()||!part.dynamicResponse()||
            part.spring()||part.engine()||part.wing()||part.floater()||part.soldier()||part.pco()||(node.flags&1))return;
        for(auto* p=node.parent;p!=&root;p=p->parent)
            if(!actors.owner(*p)->dynamicPhysics()){selected=&node;break;}
    });
    demand(selected,"Fixture requires a vehicle with a physical attachment below a static pivot");
    auto& child=*actors.owner(*selected)->dynamicPhysics();
    constexpr float dt=1.f/30;
    uint32_t frame=500;
    const auto receive=[&](bool asleep){
        net::NetworkGhostBatch batch;batch.simulationFrame=frame++;
        auto& rec=batch.records.emplace_back();rec.networkId=id;rec.action=net::NetworkGhostRecord::Action::Update;
        rec.initial=batch.simulationFrame==500;
        chassis.sleepiness=asleep?-1:1;
        rec.state=drivingSnapshot(world,actors,id,false);
        chassis.sleepiness=asleep?1:-1;
        world.applyGhosts(batch);
        // Only an initial update installs the body immediately. Later sleep
        // bits reach the root when its buffered snapshot is predicted.
        world.predict(float(batch.simulationFrame*1000./30.)+world.network().interpolationTime());
        demand((chassis.sleepiness<=0)==asleep,"Vehicle sleep bit was not received");
    };
    receive(true);
    child.linear.velocity={1,2,3};child.rotationalAcceleration={3,2,1};child.linear.frictionCount=4;
    const auto rest=selected->relativeTransform().columns[3].xyz;
    actors.updateVehicleSprings(dt);
    demand(child.sleepiness==chassis.sleepiness&&simd_length(child.linear.velocity)==0&&
        simd_length(child.rotationalAcceleration)==0&&child.linear.frictionCount==0&&
        simd_distance(rest,selected->relativeTransform().columns[3].xyz)==0,
        "Parked vehicle left an active or displaced attachment below a static pivot");
    selected->updateFlags(1);receive(false);actors.updateVehicleSprings(dt);
    demand(child.sleepiness<=0,"A disabled attachment ran ordinary physics");
    selected->updateFlags(0,1);actors.updateVehicleSprings(dt);
    demand(child.sleepiness==chassis.sleepiness&&child.sleepiness>0,"Observed attachment failed to wake");
    receive(true);actors.updateVehicleSprings(dt);
    world.applyEvent(net::ServerSetVehicleEvent{1,id,false});
    demand(child.separateUpdate&&child.sleepiness<=0,"Vehicle entry lost the parked attachment state");
    chassis.sleepiness=20;actors.updateVehicleSprings(dt);
    demand(child.sleepiness<=0,"Ordinary physics updated a separately controlled attachment");
    std::cout<<"PASS fixed attachment sleep, wake, disabled branch and driver takeover below a static pivot\n";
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
        const auto* peerName=std::getenv("OPENBF42_AUDIT_GROUND_PEER233");
        const auto definition=peerName?level.runtime().objects().find(peerName):actors.owner(root)->definition();
        demand(bool(definition),"Unregistered peer vehicle requested in driver fixture");
        net::ServerCreateObjectEvent create;create.templateId=definition->id();create.networkId=51031;
        create.transform=net::ServerCreateObjectEvent::Transform{{start.x,start.y,start.z},{0,0,0}};
        world.applyEvent(create);
        auto* other=world.network().objects().at(create.networkId);
        const auto peerBounds=remoteVehiclePhysicsBounds175(*other,traversal);
        demand(peerBounds.has_value(),"Nearby peer has no physical hull bounds");
        const float separation=bounds->maximum.x-peerBounds->minimum.x+.35f;
        const auto second=start+V3{separation,0,0};
        auto adjacent=other->worldTransform();adjacent.columns[3].xyz=second;
        other->setRootAbsoluteTransformation(adjacent);active(create.networkId);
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
    const auto verifySoldierImpact=[&]{
        // Place the network-owned infantryman against a real vehicle face.
        // Rewind the driver with a fresh contact history: replay is silent
        // even if it has to query both meshes again.
        auto& soldier=*world.network().objects().at(55000);
        auto& chassis=*actors.owner(root);auto* armor=actors.owner(soldier)->directArmorState();
        auto* faces=chassis.dynamicResponse()->cache.getFaces(objectFaceCollisionLod(root.boundingRadius(traversal),true),traversal);
        auto pose=matrix_identity_float4x4;pose.columns[3].xyz=start+V3{0,5,0};
        root.setRootAbsoluteTransformation(pose);
        const auto radius=root.boundingRadius(traversal);
        std::optional<CollisionMeshHit> face;
        for(float y=-1;!face&&y<=1;y+=.1f){
            auto hit=faces->query(pose,root.worldPosition()+V3{0,y,radius},V3{0,0,-2*radius},1);
            if(hit&&hit->normal.z>.65f)face=hit;
        }
        demand(face&&armor,"Thud fixture needs a real front hull face and a soldier Armor");
        const auto contactPoint=face->point;
        soldier.setPhysicsPosition(contactPoint+V3{0,0,.05f});
        objects.drainGrid();
        unsigned count=0;
        actors.vehicleSoldierImpact=[&](const ObjectContact& c){
            demand(c.firstMaterial==41&&simd_length(c.velocity)>5&&simd_distance(c.worldPoint,contactPoint)<1,
                "Thud lost its soldier material, speed or contact position");++count;
        };
        auto collide=[&](bool replay){
            root.setRootAbsoluteTransformation(pose);
            body->linear.velocity={0,0,12};body->rotationalSpeed={};body->sleepiness=20;
            auto* response=chassis.dynamicResponse();response->contacts=SoldierResponse(response->permanentGrip());
            demand(actors.solveControlledVehicleContacts(root,{&root},terrain,replay),"Soldier hull contact fixture could not simulate");
        };
        collide(true);
        demand(!count&&!armor->collisions.contains(reinterpret_cast<uintptr_t>(&root)),"Replaying vehicle contact played or consumed a thud");
        collide(false);collide(false);
        demand(count==1&&armor->collisions.contains(reinterpret_cast<uintptr_t>(&root)),"Repeated ordinary hull contacts must produce one soldier thud");
        // The local player can also hear someone else's vehicle strike the
        // remote soldier. Observing the mesh must leave both peers authoritative.
        auto& observed=*world.network().objects().at(51031);
        auto* observedBody=actors.owner(observed)->dynamicPhysics();
        observedBody->linear.velocity={0,0,12};observedBody->rotationalSpeed={};observedBody->sleepiness=20;
        const auto soldierPose=soldier.worldTransform();
        auto distant=pose;distant.columns[3].y+=10000;
        actors.vehicleSoldierImpactRange=10; // Wake SSC distance envelope.
        observed.setRootAbsoluteTransformation(distant);
        soldier.setPhysicsPosition(soldierPose.columns[3].xyz+V3{0,10000,0});
        actors.solveVehicleWheels(&terrain,&root);
        demand(count==1&&!armor->collisions.contains(reinterpret_cast<uintptr_t>(&observed)),"An inaudible distant observed chassis was swept for sound");
        actors.vehicleSoldierImpactRange=std::numeric_limits<float>::infinity();
        observed.setRootAbsoluteTransformation(pose);soldier.setRootAbsoluteTransformation(soldierPose);
        actors.solveVehicleWheels(&terrain,&root);
        actors.solveVehicleWheels(&terrain,&root);
        demand(count==2&&armor->collisions.contains(reinterpret_cast<uintptr_t>(&observed))&&
            simd_equal(soldierPose,soldier.worldTransform())&&simd_equal(pose,observed.worldTransform())&&
            simd_all(observedBody->linear.velocity==V3{0,0,12}),"Observer missed a thud, repeated it, or moved the network-owned actors");
        actors.vehicleSoldierImpact={};
        std::cout<<"PASS vehicle-soldier mesh contact: one driver thud, one observer thud, zero on correction replay"<<std::endl;
    };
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
            if(std::getenv("OPENBF42_AUDIT_MIXED_WAKE233")){
                // The local motor can wake from natural rest (0). The same
                // state on the wire is a server sleep instruction (-1).
                queue.clear(impactSequence-1);
                auto clearRoad=peerPose;clearRoad.columns[3].x+=100;
                peer->setRootAbsoluteTransformation(clearRoad);peerBody->linear.velocity={};active(51031);
                tickToContact();
                root.setRootAbsoluteTransformation(approach);body->linear.velocity={};body->linear.acceleration={};
                body->rotationalSpeed={};body->rotationalAcceleration={};body->sleepiness=0;
                response->contacts=SoldierResponse(response->permanentGrip());
                world.solveVehicleWheels();world.finishObjectUpdate();
                demand(body->sleepiness==0,"Mixed correction fixture did not start from natural rest");
                net::NetworkGhostBatch receipt;receipt.simulationFrame=801;
                auto& ack=receipt.control.emplace();ack.networkId=id;ack.inputSequence=impactSequence-1;
                ack.state=drivingSnapshot(world,actors,id,true);
                tickToContact();
                demand(body->sleepiness>0,"Running motor did not wake the naturally resting driver");
                peer->setRootAbsoluteTransformation(peerPose);peerBody->linear.velocity={0,0,-2};peerBody->sleepiness=20;
                world.solveVehicleWheels();world.finishObjectUpdate();
                peer->setRootAbsoluteTransformation(clearRoad);peerBody->linear.velocity={};active(51031);
                for(int i=0;i<3;++i){tickToContact();world.solveVehicleWheels();world.finishObjectUpdate();}
                const auto predicted=root.worldPosition();
                world.beginClientFrame(dt,1,0,[&]{world.applyGhosts(receipt);});
                const auto confirmed=root.worldPosition();
                demand(body->sleepiness==-1&&queue.size()==4,"Driver lost the explicit server sleep or pending inputs");
                demand(simd_distance(world.displayTransform(root).columns[3].xyz,predicted)<.0005f,
                    "An explicit sleep correction snapped the drawn chassis to the received pose");
                world.beginClientFrame(dt*.5,0,.5,{});
                demand(simd_distance(world.displayTransform(root).columns[3].xyz,(predicted+confirmed)*.5f)<.0005f,
                    "The explicit sleep correction skipped the intermediate render frame");
                world.applyGhosts(receipt);
                demand(simd_distance(confirmed,root.worldPosition())<.0005f,"Duplicate sleep correction moved the jeep twice");
                std::cout<<"PASS natural wake vs server sleep: "<<simd_distance(predicted,confirmed)
                    <<" m of physical correction, interpolated for drawing; duplicate stable"<<std::endl;
                return;
            }
            tickToContact();
            root.setRootAbsoluteTransformation(approach);body->linear.velocity={};body->sleepiness=0;
            peer->setRootAbsoluteTransformation(peerPose);peerBody->linear.velocity={0,0,-2};peerBody->sleepiness=20;
            response->contacts=SoldierResponse(response->permanentGrip());
            world.solveVehicleWheels();world.finishObjectUpdate();
            demand(simd_distance(root.worldPosition(),before)>.001f,"The game's ordinary contact phases lost the incoming impact");
            const auto impactPosition=root.worldPosition();
            const bool impactReportedSleeping=body->sleepiness<=0;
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
            if(impactReportedSleeping){
                demand(body->sleepiness==-1&&simd_distance(impactPosition,root.worldPosition())<.001f,
                    "Delayed impact receipt did not preserve the authoritative resting hull");
            }else demand(simd_distance(impactPosition,predicted)>.001f&&error<.025f,
                "Replaying a delayed awake impact receipt changed subsequent driving");
            demand(simd_distance(first.columns[3].xyz,root.worldPosition())<.0001f,"Duplicate impact receipt moved the driver again");
            // Start from a genuinely server-sleeping body (the wire decoder
            // writes -1), with the peer clear. Confirm this tick AFTER the
            // subsequent impact and after the peer has moved out of range.
            constexpr uint32_t restingSequence=52510;
            queue.clear(restingSequence);
            root.setRootAbsoluteTransformation(approach);body->sleepiness=-1;
            tickToContact();world.solveVehicleWheels();world.finishObjectUpdate();
            const auto restingPose=root.worldTransform();
            ack.inputSequence=restingSequence;ack.state=drivingSnapshot(world,actors,id,true);
            auto serverMoved=restingPose;serverMoved.columns[3].x+=2;
            root.setRootAbsoluteTransformation(serverMoved);
            const auto movedState=drivingSnapshot(world,actors,id,true);
            root.setRootAbsoluteTransformation(restingPose);
            tickToContact();
            peer->setRootAbsoluteTransformation(peerPose);peerBody->linear.velocity={0,0,-2};peerBody->sleepiness=20;
            world.solveVehicleWheels();world.finishObjectUpdate();
            const float ramDistance=simd_distance(restingPose.columns[3].xyz,root.worldPosition());
            demand(ramDistance>.005f,"Approaching hull missed the server-sleeping vehicle");
            peer->setRootAbsoluteTransformation(clearRoad);peerBody->linear.velocity={};active(51031);
            for(int tick=0;tick<3;++tick){tickToContact();world.solveVehicleWheels();world.finishObjectUpdate();}
            const auto rammed=root.worldPosition();
            M4 driverEye;demand(world.cameraTransform(driverEye,0,false),"Missing driver camera after incoming contact");
            const auto peerAfter=peer->worldTransform();const auto peerSpeed=peerBody->linear.velocity;
            world.applyGhosts(receipt);
            const float olderError=simd_distance(rammed,root.worldPosition());
            world.applyGhosts(receipt);
            std::cout<<"Pre-impact ACK with peer now clear: impact "<<ramDistance<<" m, driver correction "<<olderError
                <<" m, duplicate "<<simd_distance(rammed,root.worldPosition())<<" m"<<std::endl;
            demand(queue.size()==4&&olderError<.001f&&simd_distance(rammed,root.worldPosition())<.001f,
                "Older server receipt erased a later incoming impact on the driver");
            M4 correctedEye;
            demand(world.cameraTransform(correctedEye,0,false)&&simd_distance(driverEye.columns[3].xyz,correctedEye.columns[3].xyz)<.001f,
                "Pre-impact receipt displaced the driver camera");
            ack.state=movedState;world.applyGhosts(receipt);
            demand(simd_distance(root.worldPosition(),serverMoved.columns[3].xyz)<.001f,
                "A server reposition picked up the old impact at a different location");
            demand(simd_equal(peerAfter,peer->worldTransform())&&simd_all(peerSpeed==peerBody->linear.velocity),
                "Replaying the driver's contact moved the network-owned peer");
            // The same receipt must reproduce an awake driver's outgoing mesh
            // contact after the second driver has already left the scene.
            constexpr uint32_t movingSequence=52600;
            queue.clear(movingSequence);
            auto movingStart=approach;movingStart.columns[3].z-=.25f;
            root.setRootAbsoluteTransformation(movingStart);
            body->linear.velocity={0,0,5};body->linear.acceleration={};
            body->rotationalSpeed={};body->rotationalAcceleration={};body->sleepiness=100;
            tickToContact();world.solveVehicleWheels();world.finishObjectUpdate();
            ack.inputSequence=movingSequence;ack.state=drivingSnapshot(world,actors,id,true);
            const auto movingAuthority=root.worldTransform();
            auto alternate=movingAuthority;alternate.columns[3].x+=12;
            root.setRootAbsoluteTransformation(alternate);
            const auto alternateState=drivingSnapshot(world,actors,id,true);
            root.setRootAbsoluteTransformation(movingAuthority);
            tickToContact();
            const auto preContact=root.worldPosition();
            peer->setRootAbsoluteTransformation(peerPose);peerBody->linear.velocity={0,0,-2};peerBody->sleepiness=20;
            demand(body->sleepiness>0&&body->linear.velocity.z>1,"Local collision source was not driving forward");
            world.solveVehicleWheels();world.finishObjectUpdate();
            const float movingImpact=preContact.z-root.worldPosition().z;
            demand(movingImpact>.001f,"Two awake, occupied vehicles did not make a blocking mesh contact");
            peer->setRootAbsoluteTransformation(clearRoad);peerBody->linear.velocity={};active(51031);
            for(int tick=0;tick<3;++tick){tickToContact();world.solveVehicleWheels();world.finishObjectUpdate();}
            const auto livePose=root.worldTransform();const auto liveSpeed=body->linear.velocity;
            M4 liveEye;demand(world.cameraTransform(liveEye,0,false),"Missing camera for driver of moving vehicle");
            world.applyGhosts(receipt);
            const float movingError=simd_distance(livePose.columns[3].xyz,root.worldPosition());
            const float speedError=simd_distance(liveSpeed,body->linear.velocity);
            std::cout<<"Moving-driver ACK with peer now clear: impact "<<movingImpact<<" m, correction "
                <<movingError<<" m, speed difference "<<speedError<<" m/s"<<std::endl;
            demand(queue.size()==4&&movingError<.003f&&speedError<.015f,
                "Pre-impact receipt lost the later collision between moving drivers");
            demand(world.cameraTransform(correctedEye,0,false)&&simd_distance(liveEye.columns[3].xyz,correctedEye.columns[3].xyz)<.003f,
                "Moving driver's camera jumped during a pre-impact receipt");
            const auto replayPose=root.worldTransform();const auto replaySpeed=body->linear.velocity;
            // The peer re-enters the road after all four stored inputs. Neither
            // the original hit nor the following clear ticks may hit it again.
            peer->setRootAbsoluteTransformation(peerPose);peerBody->linear.velocity={0,0,-2};peerBody->sleepiness=20;
            objects.drainGrid();
            world.applyGhosts(receipt);
            demand(simd_distance(replayPose.columns[3].xyz,root.worldPosition())<.0001f&&
                simd_distance(replaySpeed,body->linear.velocity)<.0001f,"Duplicate receipt applied the moving vehicle collision twice");
            demand(simd_equal(peerPose,peer->worldTransform())&&simd_all(peerBody->linear.velocity==V3{0,0,-2}),
                "Duplicate receipt moved the returning peer");
            peer->setRootAbsoluteTransformation(clearRoad);peerBody->linear.velocity={};active(51031);
            ack.state=alternateState;world.applyGhosts(receipt);
            demand(simd_distance(root.worldPosition()-V3{12,0,0},livePose.columns[3].xyz)>movingImpact*.5f,
                "Moving driver inherited the old mesh contact after a server reposition");
            demand(simd_equal(clearRoad,peer->worldTransform())&&simd_all(peerBody->linear.velocity==V3{}),
                "Moving contact replay changed the other player's vehicle");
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
            // A station samples its look/pivot once on the live input. The
            // delayed chassis ACK must never replace that local camera pose.
            auto* camera=world.localPlayer()->controlState().selectedCamera;
            demand(camera&&camera->parent,"Missing local driver camera during correction");
            const auto local=camera->relativeTransform();
            const auto pose=root.worldTransform();world.applyGhosts(correction);
            demand(camera==world.localPlayer()->controlState().selectedCamera&&simd_equal(local,camera->relativeTransform()),
                "Ground correction rewound the driver's current camera");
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
        if(std::getenv("OPENBF42_AUDIT_SOLDIER_IMPACT"))verifySoldierImpact();
        if(std::getenv("OPENBF42_AUDIT_OCCUPIED_PEER176")){
            if(std::getenv("OPENBF42_AUDIT_FOOT_PEER176"))world.applyEvent(net::ServerDestroyObjectEvent{55000});
            world.applyEvent(net::ServerExitVehicleEvent{27,false});world.applyEvent(net::ServerDestroyPlayerEvent{27});
            world.applyEvent(net::ServerDestroyObjectEvent{53000});world.applyEvent(net::ServerDestroyObjectEvent{52000});
        }
        world.applyEvent(net::ServerDestroyObjectEvent{51031});world.finishObjectUpdate();objects.drainGrid();
    }
    if(std::getenv("OPENBF42_AUDIT_DRIVER_WAKE233")){
        // The sender puts sleep in the change mask only when the boolean
        // changes. A later receipt can acknowledge the very same input.
        constexpr uint32_t sequence=52700;
        queue.clear(sequence);
        body->sleepiness=100;
        step(0);
        demand(body->sleepiness>0,"Driver was not locally awake at the acknowledged input");
        net::NetworkGhostBatch receipt;receipt.simulationFrame=900;
        auto& control=receipt.control.emplace();control.networkId=id;control.inputSequence=sequence;
        const auto awakeState=drivingSnapshot(world,actors,id,true);
        body->sleepiness=-1;body->linear.velocity={};body->linear.acceleration={};
        body->rotationalSpeed={};body->rotationalAcceleration={};
        control.state=drivingSnapshot(world,actors,id,true);
        body->sleepiness=100;
        world.applyGhosts(receipt);
        demand(body->sleepiness==-1,"Explicit server sleep did not reach the driver");
        control.state=drivingSnapshot(world,actors,id,true,0x3ef&~0x80);
        ++receipt.simulationFrame;
        world.applyGhosts(receipt);
        demand(body->sleepiness==-1,"Sparse confirmation revived the already server-sleeping driver");
        for(int i=0;i<4;++i)step(0);
        const auto resting=root.worldPosition();
        world.applyGhosts(receipt);
        demand(queue.size()==4&&body->sleepiness==-1&&simd_distance(resting,root.worldPosition())<.0005f,
            "Replaying pending inputs from the sparse confirmation lost server sleep");
        control.state=awakeState;
        ++receipt.simulationFrame;
        M4 eyeBefore,eyeStart,eyeHalf,eyeEnd;
        demand(world.cameraTransform(eyeBefore,0,false),"Missing resting driver camera");
        world.beginClientFrame(dt,1,0,[&]{world.applyGhosts(receipt);});
        demand(body->sleepiness>0&&world.cameraTransform(eyeStart,0,true)&&world.cameraTransform(eyeEnd,0,false),
            "Explicit awake confirmation did not resume driving");
        const auto startEye=eyeBefore.columns[3].xyz,endEye=eyeEnd.columns[3].xyz;
        demand(simd_distance(startEye,endEye)>.01f&&simd_distance(startEye,eyeStart.columns[3].xyz)<.001f,
            "Driver camera snapped on the frame a changed authority arrived");
        world.beginClientFrame(dt*.5,0,.5,{});
        demand(world.cameraTransform(eyeHalf,0,true)&&simd_distance(eyeHalf.columns[3].xyz,(startEye+endEye)*.5f)<.003f,
            "Driver camera skipped the intermediate drawing pose after a changed authority");
        std::cout<<"PASS full sleep, sparse repeat, four pending inputs and authoritative wake; driver camera interpolated "
            <<simd_distance(startEye,endEye)<<" m"<<std::endl;
    }
    demand(maxCorrection<.025f&&maxBasis<.015f,"Delayed correction forced a visible change on a matching driving trajectory");
}
}
