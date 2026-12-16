// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote_ground_vehicle_prediction175.hpp"
#include "remote_sea_vehicle_parts178.hpp"
#include "remote_actor_world143.hpp"
#include "remote_vehicle_body175.hpp"
#include "object_engine149.hpp"
#include "object_initialization.hpp"
#include "object_response_dynamic140.hpp"
#include "object_rotational149.hpp"
#include "object_spring151.hpp"
#include "object_schedule.hpp"
#include "object_soldier151.hpp"
#include "object_selection.hpp"
#include "soldier_object.hpp"
#include "soldier_geometry151.hpp"
#include "terrain.hpp"
#include <algorithm>
#include <deque>
namespace bf {
namespace {
struct WheelContactState {
    SoldierResponse contacts{0};
    V3 secondary{};
    float angle=0;
    bool intersectsTerrain=false;
};
struct GroundPartState {
    ObjectNode* node=nullptr;
    M4 relative=matrix_identity_float4x4;
    int sleep=0;
    float immersion=0;
    std::optional<CarEngine> engine;
    std::optional<ObjectRotationalConstruction149> rotation;
    std::optional<VehicleSpring> spring;
    float wheelSpeed=0;
    std::optional<WheelContactState> response;
};
struct GroundFrame {
    uint32_t sequence;
    M4 pose;
    VehicleRootPhysics body;
    std::vector<GroundPartState> parts;
    std::vector<std::pair<ObjectNode*,RemoteMarineState>> marine;
};
// An ordinary (server-owned) vehicle can push a sleeping local chassis before
// its separate collision pass. Keep only responses that reached that pass.
struct IncomingResponse {
    size_t part;
    M4 pose;
    uint32_t initialCount,groups;
    SoldierResponse contacts;
    V3 adjustment;
};
struct IncomingImpact {
    uint32_t sequence;
    M4 rootPose;
    std::vector<IncomingResponse> responses;
};
bool sameContactPose(const M4& a,const M4& b){
    // Control updates transmit orientation as a quaternion. Allow its matrix
    // round trip, but require the same world position at control precision.
    for(unsigned i=0;i<3;++i)
        if(!simd_all(simd_abs(a.columns[i].xyz-b.columns[i].xyz)<=0.00001f))return false;
    return simd_all(simd_abs(a.columns[3].xyz-b.columns[3].xyz)<=0.0005f);
}
// Values read by the mesh sweeps. A moved or steered local hull must query
// the corrected scene rather than receive the impulse from its previous path.
struct MovingContactSource {
    M4 pose;
    V3 rootPosition,velocity,spin;
    uint32_t groups;
    float partRadius,rootRadius,mass;
    bool sleeping;
    bool matches(const MovingContactSource& other,float dt)const{
        if(groups!=other.groups||sleeping!=other.sleeping||mass!=other.mass||
            partRadius!=other.partRadius||rootRadius!=other.rootRadius)return false;
        // Steering and drive feedback are normalized on the wire. Bound the
        // displacement of a mesh point over this sweep, including its rotation.
        const float speedDifference=simd_distance(velocity,other.velocity)+simd_distance(spin,other.spin)*rootRadius;
        float basisDifference=0;
        for(unsigned i=0;i<3;++i)basisDifference+=simd_length_squared(pose.columns[i].xyz-other.pose.columns[i].xyz);
        const float displacement=simd_distance(pose.columns[3].xyz,other.pose.columns[3].xyz)+
            std::sqrt(basisDifference)*partRadius+speedDifference*dt;
        return simd_distance(rootPosition,other.rootPosition)<=.0005f&&displacement<=.0005f;
    }
};
struct MovingContactPart {
    std::optional<MovingContactSource> source;
    std::vector<ObjectContact> ordered;
    bool hitVehicle=false;
};
struct MovingContactFrame {
    uint32_t sequence;
    std::vector<MovingContactPart> parts;
};
struct GroundTraversal {
    std::vector<ObjectNode*> physics,ordinary,contacts,rewind;
    void clear(){physics.clear();ordinary.clear();contacts.clear();rewind.clear();}
    bool operator==(const GroundTraversal& value)const{
        return physics==value.physics&&ordinary==value.ordinary&&contacts==value.contacts&&rewind==value.rewind;
    }
};
}
struct MovingVehicleContactPass {
    MovingContactFrame& frame;
    bool replay;
    std::vector<ObjectContact>& scratch;
    size_t index=0;
};
struct RemoteGroundVehiclePrediction175::Impl {
    ObjectNode* root=nullptr;
    std::optional<uint32_t> pending;
    GroundTraversal order,scratch;
    std::deque<GroundFrame> history;
    std::deque<IncomingImpact> impacts;
    std::deque<MovingContactFrame> movingContacts;
    std::vector<ObjectContact> contactScratch;
    std::vector<uint32_t> countsBeforeOrdinary;
    void beginOrdinaryContacts(RemoteActorWorld143& actors,bool sleeping){
        countsBeforeOrdinary.clear();
        if(sleeping)for(auto* node:order.contacts)
            countsBeforeOrdinary.push_back(actors.owner(*node)->dynamicResponse()->contacts.count);
    }
    void rememberIncomingContacts(RemoteActorWorld143& actors,uint32_t sequence){
        for(size_t i=0;i<countsBeforeOrdinary.size();++i){
            auto* node=order.contacts[i];
            const auto* response=actors.owner(*node)->dynamicResponse();
            if(response->contacts.count<=countsBeforeOrdinary[i])continue;
            if(impacts.empty()||impacts.back().sequence!=sequence)
                impacts.push_back({sequence,root->worldTransform(),{}});
            impacts.back().responses.push_back({i,node->worldTransform(),countsBeforeOrdinary[i],response->collisionGroups(),
                response->contacts,response->positionalAdjusts});
        }
        countsBeforeOrdinary.clear();
    }
    void replayIncomingContacts(RemoteActorWorld143& actors,uint32_t sequence)const{
        if(impacts.empty()||actors.owner(*root)->dynamicPhysics()->sleepiness>0)return;
        const auto it=std::find_if(impacts.begin(),impacts.end(),[&](const auto& impact){return impact.sequence==sequence;});
        if(it==impacts.end()||!sameContactPose(root->worldTransform(),it->rootPose))return;
        // A correction can put the driver elsewhere or change a steered wheel.
        // Validate the whole contact before touching any part of a compound hull.
        for(const auto& hit:it->responses){
            auto* node=order.contacts[hit.part];const auto* response=actors.owner(*node)->dynamicResponse();
            if(!sameContactPose(node->worldTransform(),hit.pose)||response->contacts.count!=hit.initialCount||
                response->collisionGroups()!=hit.groups||response->permanentGrip()!=hit.contacts.permanentGrip)return;
        }
        for(const auto& hit:it->responses){
            auto* response=actors.owner(*order.contacts[hit.part])->dynamicResponse();
            response->contacts=hit.contacts;
            response->positionalAdjusts=hit.adjustment;
        }
    }
    bool prepare(RemoteActorWorld143& actors,ObjectNode& vehicle){
        auto& root=vehicle;
        scratch.clear();
        bool wheel=false,groundEngine=false,otherForce=false;
        auto collect=[&](const auto& self,ObjectNode& node,bool mobilePath)->void{
            auto* owner=actors.owner(node);if(!owner||(node.flags&1))return;
            const bool mobile=owner->dynamicPhysics();
            if((node.flags&0x1000)&&(owner->wing()||owner->floater()||owner->engine()))scratch.ordinary.push_back(&node);
            // Static rotational parents can steer a mobile child. Their later
            // transform cannot be carried back across an acknowledged input.
            // The local view samples its own input once. Correction replays
            // chassis controls, but never resamples a Camera's look or pivot.
            if(!owner->camera()&&(mobile||owner->rotational()))scratch.rewind.push_back(&node);
            if((node.flags&0x200)&&owner->dynamicResponse())scratch.contacts.push_back(&node);
            for(auto* child=actors.child(node);child;child=child->sibling)
                if(child->templateClass!=0xc4c2&&child->templateClass!=0x9493)self(self,*child,mobilePath&&mobile);
            if(!mobilePath||!mobile)return;
            scratch.physics.push_back(&node);
            wheel=wheel||owner->spring();
            if(auto* e=owner->engine()){
                if(std::holds_alternative<CarEngine>(e->drive))groundEngine=true;
                else if(!std::holds_alternative<ShipVehicleEngine>(e->drive))otherForce=true;
            }
            if(owner->floater()&&(!node.parent||!actors.owner(*node.parent)||!actors.owner(*node.parent)->dynamicPhysics()))otherForce=true;
        };
        collect(collect,root,true);
        if(!wheel||!groundEngine||otherForce)return false;
        if(this->root==&root&&order==scratch)return true;
        this->root=&root;std::swap(order,scratch);history.clear();impacts.clear();movingContacts.clear();countsBeforeOrdinary.clear();pending.reset();
        return true;
    }
    GroundFrame capture(RemoteActorWorld143& actors,uint32_t sequence)const{
        GroundFrame f{sequence,root->worldTransform(),readRemoteVehicleBody175(*root,*actors.owner(*root)->dynamicPhysics()),{}, {}};
        f.parts.reserve(order.rewind.size());
        for(auto* node:order.rewind){
            auto* part=actors.owner(*node);
            GroundPartState state;state.node=node;state.relative=node->relativeTransform();
            if(auto* physics=part->dynamicPhysics()){state.sleep=physics->sleepiness;state.immersion=physics->underwater;}
            if(part->wing()||part->floater())f.marine.emplace_back(node,captureRemoteMarineState(*part));
            if(auto* e=part->engine())state.engine=e->state();
            if(auto* rotation=part->rotational())state.rotation=*rotation;
            if(auto* spring=part->spring()){state.spring=spring->suspension;state.wheelSpeed=spring->wheelSpeed;}
            if(auto* response=part->dynamicResponse())
                state.response=WheelContactState{response->contacts,response->positionalAdjusts,response->wheelAngle,response->intersectsTerrain};
            f.parts.push_back(std::move(state));
        }
        return f;
    }
};
RemoteGroundVehiclePrediction175::RemoteGroundVehiclePrediction175():impl_(std::make_unique<Impl>()){}
RemoteGroundVehiclePrediction175::~RemoteGroundVehiclePrediction175()=default;
void RemoteGroundVehiclePrediction175::clear(){*impl_=Impl{};}
ObjectNode* RemoteGroundVehiclePrediction175::pendingRoot()const{return impl_->pending?impl_->root:nullptr;}

void RemoteGroundVehiclePrediction175::beforeInput(RemoteActorWorld143& actors,ObjectNode& root,uint32_t sequence){
    auto& s=*impl_;if(s.root==&root&&!s.history.empty())return;
    auto* part=actors.owner(root);
    if(root.parent||!part||!part->definition()->pco||part->definition()->pco->vehicleCategory!=0||
        !part->dynamicPhysics()||!part->dynamicPhysics()->separateUpdate||!s.prepare(actors,root))return;
    // Called before the station receives controls, while steering, gearbox,
    // contact feedback and spring displacement still belong to sequence - 1.
    s.history.push_back(s.capture(actors,sequence-1));
}
ObjectNode* RemoteGroundVehiclePrediction175::retainedRoot()const{
    return impl_->history.empty()?nullptr:impl_->root;
}
bool RemoteGroundVehiclePrediction175::restore(RemoteActorWorld143& actors,ObjectNode& root,uint32_t confirmed){
    auto& s=*impl_;
    if(s.root!=&root)return false;
    auto it=std::find_if(s.history.begin(),s.history.end(),[&](const GroundFrame& f){return f.sequence==confirmed;});
    if(it==s.history.end()){clear();return false;}
    auto* rootPart=actors.owner(root);
    if(!rootPart||!rootPart->dynamicPhysics()){clear();return false;}
    for(const auto& snapshot:it->parts)if(!actors.owner(*snapshot.node)){clear();return false;}
    root.setRootAbsoluteTransformation(it->pose);
    storeRemoteVehicleBody175(*rootPart->dynamicPhysics(),it->body);
    for(const auto& snapshot:it->parts){
        auto& node=*snapshot.node;auto* part=actors.owner(node);
        if(node.parent)originalSetObjectRelativeTransformation(node,snapshot.relative);
        if(auto* physics=part->dynamicPhysics()){physics->sleepiness=snapshot.sleep;physics->underwater=snapshot.immersion;}
        if(snapshot.engine)part->engine()->state()=*snapshot.engine;
        if(snapshot.rotation)*part->rotational()=*snapshot.rotation;
        if(snapshot.spring){part->spring()->suspension=*snapshot.spring;part->spring()->wheelSpeed=snapshot.wheelSpeed;}
        if(snapshot.response){
            auto* response=part->dynamicResponse();const auto& r=*snapshot.response;response->contacts=r.contacts;
            response->positionalAdjusts=r.secondary;response->wheelAngle=r.angle;response->intersectsTerrain=r.intersectsTerrain;
        }
    }
    for(const auto& [node,state]:it->marine)restoreRemoteMarineState(*actors.owner(*node),state);
    while(!s.impacts.empty()&&int32_t(s.impacts.front().sequence-confirmed)<=0)s.impacts.pop_front();
    while(!s.movingContacts.empty()&&int32_t(s.movingContacts.front().sequence-confirmed)<=0)s.movingContacts.pop_front();
    s.history.erase(s.history.begin(),it);
    s.history.erase(std::next(s.history.begin()),s.history.end());
    s.pending.reset();return true;
}

void RemoteGroundVehiclePrediction175::retainConfirmation(RemoteActorWorld143& actors,ObjectNode& root,uint32_t confirmed){
    auto& s=*impl_;
    if(s.root==&root&&!s.history.empty()&&s.history.front().sequence==confirmed)
        s.history.front()=s.capture(actors,confirmed);
}
bool RemoteGroundVehiclePrediction175::advance(RemoteActorWorld143& actors,ObjectNode& root,const Terrain& terrain,
    const AiPlayerInput& input,float dt,uint32_t sequence,bool deferCollision){
    auto& s=*impl_;
    auto* part=actors.owner(root);
    if(root.parent||!part||!part->pco()||!part->definition()->pco||part->definition()->pco->vehicleCategory!=0||part->destroyedByDamage()||
        !part->dynamicPhysics()||!part->dynamicPhysics()->separateUpdate||!actors.framesBeforeSleep_){clear();return false;}
    auto& physics=*part->dynamicPhysics();
    const auto bounds=remoteVehiclePhysicsBounds175(root,actors.traversal_);
    if(!bounds||!s.prepare(actors,root)){clear();return false;}
    if(s.pending==sequence||(!s.history.empty()&&s.history.back().sequence==sequence))return true;
    if(s.history.empty())s.history.push_back(s.capture(actors,sequence-1));
    const auto frames=actors.framesBeforeSleep_();
    auto body=readRemoteVehicleBody175(root,physics);
    // Normal input updated these engines before player physics. During
    // correction replay only turret controls were sampled by the caller.
    const auto controls=VehicleTurretInput::sample(input);
    for(auto* inputNode:part->pco()->inputObjects){
        auto* owner=actors.owner(*inputNode);if(!owner)continue;
        if(sampleRemoteMarinePart(*owner,input,controls))continue;
        if(!deferCollision&&owner->engine())owner->engine()->state().sampleInput(controls);
    }
    for(auto* node:s.order.ordinary){
        auto* owner=actors.owner(*node);
        if(updateRemoteMarinePart(*node,*owner,dt))continue;
        if(!deferCollision&&owner->engine())owner->engine()->state().updateControls(dt);
    }
    for(auto* node:s.order.physics){
        auto* owner=actors.owner(*node);auto* childPhysics=owner->dynamicPhysics();
        if(node==&root)integrateRemoteVehicleBody175(root,physics,body,actors.traversal_,dt,frames,actors.physicsWind());
        else if(owner->spring())actors.updateVehicleSpring(*node,*owner,dt,&body);
        else if(applyRemoteMarinePart(actors,root,*node,*owner,body,actors.traversal_,terrain.waterLevel,frames,actors.physicsWind()))continue;
        else if(auto* e=owner->engine()){
            const auto rpm=e->state().rpm;
            if(std::abs(rpm)<.05000000074505806f)childPhysics->sleepiness=body.sleepiness;
            body.engineWake(rpm,frames);
        }else childPhysics->sleepiness=body.sleepiness;
    }
    storeRemoteVehicleBody175(physics,body);s.pending=sequence;
    if(deferCollision){
        s.beginOrdinaryContacts(actors,body.sleeping());
        return true;
    }
    return finish(actors,terrain,true);
}

bool RemoteGroundVehiclePrediction175::finish(RemoteActorWorld143& actors,const Terrain& terrain,bool replay){
    auto& s=*impl_;if(!s.pending)return true;
    const auto sequence=*s.pending;s.pending.reset();
    if(!s.history.empty()&&s.history.back().sequence==sequence)return true;
    if(replay)s.replayIncomingContacts(actors,sequence);
    else s.rememberIncomingContacts(actors,sequence);
    std::optional<MovingVehicleContactPass> pass;
    if(replay){
        const auto it=std::find_if(s.movingContacts.begin(),s.movingContacts.end(),
            [&](const auto& f){return f.sequence==sequence;});
        if(it!=s.movingContacts.end())pass.emplace(MovingVehicleContactPass{*it,true,s.contactScratch});
    }else{
        auto& f=s.movingContacts.emplace_back();
        f.sequence=sequence;f.parts.resize(s.order.contacts.size());
        pass.emplace(MovingVehicleContactPass{f,false,s.contactScratch});
    }
    if(!actors.solveControlledVehicleContacts(*s.root,s.order.contacts,terrain,replay,pass?&*pass:nullptr)){
        restore(actors,*s.root,s.history.back().sequence);
        actors.world_->drainGrid();
        clear();
        return false;
    }
    s.history.push_back(s.capture(actors,sequence));
    return true;
}
ObjectSimpleOwner136* RemoteActorWorld143::groundCollisionOwner(ObjectNode& object)const{
    auto* constructed=owner(object);
    return constructed?constructed:placedCollisionOwner_?placedCollisionOwner_(object):nullptr;
}
bool RemoteActorWorld143::solveControlledVehicleContacts(ObjectNode& root,const std::vector<ObjectNode*>& nodes,const Terrain& terrain,bool replay,MovingVehicleContactPass* pass){
    const auto mode=replay?VehicleContactPass::Replay:VehicleContactPass::Normal;
    world_->drainGrid();
    responses_->resetCollisionCheck();
    auto& physics=*owner(root)->dynamicPhysics();
    auto body=readRemoteVehicleBody175(root,physics);
    CandidateScratch scratch;
    CandidateReuse candidates{scratch,true};
    std::vector<std::pair<ObjectSpring151*,int>> materials;
    for(auto* node:nodes){
        // The normal client arms the manager before the local player pass.
        // Correction only increments the collision stamp. A checked root
        // unconditionally refreshes and establishes replay scratch for children.
        const bool shared=!replay||!node->parent||!candidates.refreshRequested;
        auto& part=*owner(*node);
        std::optional<int> material;
        if(!solveGroundVehicleContact(*node,part,&terrain,&body,shared?&candidates:nullptr,part.spring()&&!replay?&material:nullptr,mode,pass))return false;
        if(pass)++pass->index;
        if(material)materials.emplace_back(part.spring(),*material);
        storeRemoteVehicleBody175(physics,body);
    }
    for(auto [spring,material]:materials)spring->contacts.collision(material);
    return true;
}
bool RemoteActorWorld143::gatherGroundScenery(ObjectNode& node,const ObjectSimpleOwner136& part,VehicleResponse& wheel,
        const VehicleRootPhysics& body,const std::function<ContactMaterial(uint32_t)>& material,CandidateReuse* shared,std::optional<int>* springMaterial,VehicleContactPass mode,ObjectNode* controlledRecipient,MovingVehicleContactPass* pass){
    const bool observing=mode!=VehicleContactPass::Normal&&mode!=VehicleContactPass::Replay;
    auto* response=part.dynamicResponse();
    response->collisionChecked=responses_->collisionCheckedCounter(); // checkObjectVsObjects 3f364..3f380
    auto& root=node.root();const float dt=1.f/simulationFps_;
    auto* chassis=owner(root)->dynamicPhysics();
    const float radius=node.boundingRadius(traversal_),rootRadius=root.boundingRadius(traversal_);
    CandidateScratch local;
    CandidateReuse standalone{local,true};
    auto& candidates=shared?*shared:standalone;
    candidates.prepare(&node,false,[&](GridResults& results){
        const auto request=collisionCandidateRequest(node.worldPosition(),radius,body.linear.velocity,dt,false);
        queryCollisionSphereGrid(world_->collisionBinary().root(),world_->collisionQuad(),*request,results);
        if(mode==VehicleContactPass::ObservedHull||mode==VehicleContactPass::ObservedDriver){
            results.erase(std::remove_if(results.begin(),results.end(),[&](const auto* entry){
                const auto* peer=entry->owner;
                return peer!=controlledRecipient&&!(mode==VehicleContactPass::ObservedHull&&peer->templateClass==0x9493);
            }),results.end());
        }
    });
    const CollisionObjectState source{reinterpret_cast<uintptr_t>(&node),
        {reinterpret_cast<uintptr_t>(&root),rootRadius,false,true,true,body.sleeping(),body.linear.velocity},
        node.worldPosition(),radius,node.flags,response->collisionGroups(),response->collisionChecked,false};
    const auto applyContact=[&](const ObjectContact& c){
        wheel.accumulate(c.relativePoint,c.velocity,c.normal,material(c.firstMaterial),material(c.secondMaterial),c.penetration);
        if(&node!=&root)if(auto* sourceRoot=owner(root)->dynamicResponse())
            wheel.secondaryCorrection=sourceRoot->contacts.penetrationCorrection;
    };
    auto* sample=pass?&pass->frame.parts[pass->index]:nullptr;
    bool matched=false;
    if(sample){
        const MovingContactSource state{node.worldTransform(),root.worldPosition(),body.linear.velocity,
            body.angular.velocity,response->collisionGroups(),radius,rootRadius,chassis->mass,body.sleeping()};
        if(!pass->replay){sample->source=state;pass->scratch.clear();}
        else matched=sample->source&&sample->source->matches(state,dt);
        if(matched&&sample->hitVehicle){
            // Mixed contacts share a single order-sensitive response accumulator.
            // Apply this input's original mesh contributions, then let the normal
            // terrain, suspension and friction solve consume the result.
            for(const auto& hit:sample->ordered)applyContact(hit);
            return true;
        }
    }
    bool resolved=true;
    visitCandidateResponses(candidates.scratch,traversal_,[&](ObjectNode& object){
        auto& targetRoot=object.root();
        // A missing reciprocal response aborts driver prediction. An observer can
        // still receive material callbacks from the other fully resolved pairs.
        if((!observing&&!resolved)||&targetRoot==&root||(object.flags&1)||(node.parent&&object.parent))return;
        auto* other=groundCollisionOwner(object);auto* targetOwner=groundCollisionOwner(targetRoot);
        if(!other||!targetOwner){resolved=false;return;}
        const bool vehicle=targetOwner->pco()&&!targetOwner->soldier()&&targetOwner->dynamicPhysics();
        // A peer occupying this spot today cannot introduce a contact into a
        // numbered input which already ran here with the road clear.
        if(matched&&vehicle)return;
        auto* fixed=other->response();auto* dynamic=other->dynamicResponse();auto* point=other->pointResponse();
        if(!fixed&&!dynamic&&!point){resolved=false;return;}
        auto* targetPhysics=targetOwner->dynamicPhysics();
        auto* targetPoint=targetOwner->pointPhysics();
        auto* cache=fixed?&fixed->cache:dynamic?&dynamic->cache:nullptr;
        const V3 targetSpeed=targetPhysics?targetPhysics->linear.velocity:targetPoint?targetPoint->linear.velocity:V3{};
        const V3 targetSpin=targetPhysics?targetPhysics->rotationalSpeed:V3{};
        const bool targetMobile=targetPhysics||targetPoint;
        const float targetMass=targetPhysics?targetPhysics->mass:targetPoint?targetPoint->mass:0;
        const bool targetHasNode=other->dynamicPhysics()||other->pointPhysics();
        const uint32_t stamp=responses_->collisionCheckedCounter();
        const bool unknownStamp=point&&!point->collisionChecked;
        const CollisionObjectState target{reinterpret_cast<uintptr_t>(&object),
            {reinterpret_cast<uintptr_t>(&targetRoot),targetRoot.boundingRadius(traversal_),bool(targetOwner->soldier()),true,targetMobile,
                targetPhysics?targetPhysics->sleepiness<=0:targetPoint&&targetPoint->sleepiness<=0,targetSpeed},
            object.worldPosition(),object.boundingRadius(traversal_),object.flags,
            point?point->collisionGroups():fixed?fixed->collisionGroups():dynamic->collisionGroups(),
            point?point->collisionChecked.value_or(stamp-1):dynamic?dynamic->collisionChecked:0,bool(fixed)};
        const auto targetVertices=[&](uint8_t lod){return point?point->vertices(traversal_):cache->getVertices(lod,traversal_);};
        ObjectPairCalls pair;
        pair.selectVertices=[&](PairSide side,uint8_t lod){
            auto* vertices=side==PairSide::Source?response->cache.getVertices(lod,traversal_):targetVertices(lod);
            return vertices?vertices->vertexCount:std::function<uint32_t()>{};
        };
        pair.check=[&](PairSide side,float seconds,float fraction){
            const bool ours=side==PairSide::Source;
            // The point's own sweep reports to that object's solver only.
            // In the reverse direction the rigid source still queries its faces.
            if(!ours&&point)return;
            auto& first=ours?node:object;auto& second=ours?object:node;
            const bool sourceSoldier=first.templateClass==0x9493;
            if(sourceSoldier&&second.templateClass==0x9495)return; // 0x3b9b8..0x3b9c8
            auto* vertices=ours?response->cache.getVertices(0,traversal_):targetVertices(0);
            if(!vertices)return; // 0x3bf04
            const uint8_t lod=objectFaceCollisionLod(ours?rootRadius:target.root.radius,sourceSoldier);
            auto* faces=ours?(point?point->faces(traversal_):cache->getFaces(lod,traversal_)):response->cache.getFaces(lod,traversal_);
            if(!faces)return; // 0x3bf98
            auto* points=vertices->selectedVertices?vertices->selectedVertices():nullptr;
            const auto& sourceOwner=ours?part:*other;
            const auto soldierGeometry=sourceSoldier&&sourceOwner.soldier()?sourceOwner.soldier()->hitGeometry.lock():nullptr;
            const bool skeletonPoints=soldierGeometry&&vertices==&soldierGeometry->vertices;
            if(!skeletonPoints&&!points){
                if(vertices->vertexCount()!=0)resolved=false;
                return;
            }
            ObjectResponseShares shares{fraction,0};
            if(targetMobile&&targetHasNode){
                shares=ours?objectMassResponseShares(chassis->mass,targetMass,fraction):
                    objectMassResponseShares(targetMass,chassis->mass,fraction);
            }
            const auto m=first.worldTransform();
            SoldierObjectSweep sweep{first.worldPosition(),first.root().worldPosition(),
                ours?body.linear.velocity:targetSpeed,ours?targetSpeed:body.linear.velocity,
                {m.columns[0].xyz,m.columns[1].xyz,m.columns[2].xyz},seconds,shares,ours||targetHasNode,!ours||targetHasNode};
            SoldierObjectCalls calls;
            calls.query=[&](V3 p,V3 d,uint32_t filter)->std::optional<ObjectGeometryHit>{
                auto hit=faces->query(second.worldTransform(),p,d,filter);if(!hit)return {};
                return ObjectGeometryHit{hit->point,hit->normal,hit->normalDistance,hit->segmentDistance,hit->material};
            };
            calls.firstPosition=[&]{return first.worldPosition();};calls.secondPosition=[&]{return second.worldPosition();};
            const auto velocity=[&](V3 p,bool local){
                return local?rootTangentSpeed(p,root.worldPosition(),body.linear.velocity,body.angular.velocity):
                    rootTangentSpeed(p,targetRoot.worldPosition(),targetSpeed,targetSpin);
            };
            calls.firstTangentSpeed=[&](V3 p){return velocity(p,ours);};
            calls.secondTangentSpeed=[&](V3 p){return velocity(p,!ours);};
            const auto allowsContact=[&](ObjectNode& source,ObjectNode& peer,const ObjectContact& contact){
                if(mode!=VehicleContactPass::Replay&&source.templateClass==0x9493)presentVehicleSoldierContact(source,peer,contact);
                if(springMaterial && &source==&node)*springMaterial=int(contact.secondMaterial);
                if(&source==&targetRoot){
                    const auto* projectile=targetOwner->projectile();
                    if(projectile&&projectile->active&&!projectile->ended){
                        const auto& d=*targetOwner->definition()->projectile;
                        if(d.isSticky||d.dieAtObjectHit||d.dieAfterColl||d.hasCollisionEffect){
                            // 0x3c6d4 only calls here for a genuine, moving mesh hit.
                            // A reset/attachment cannot feed the driver when its original
                            // mass share is zero. Leave the remote round to its owner.
                            if((ours?shares.first:shares.second)!=0)resolved=false;
                            return false;
                        }
                        return contact.secondMaterial!=1;
                    }
                }
                return source.templateClass!=0x94af&&!(source.templateClass==0xc4c2&&peer.templateClass==0x94af);
            };
            calls.firstCollision=[&](const ObjectContact& c){return allowsContact(first,second,c);};
            calls.secondCollision=[&](const ObjectContact& c){return allowsContact(second,first,c);};
            const auto accumulate=[&](const ObjectContact& c){
                // PointResponse leaves its checked stamp unwritten until its
                // first manager pass. Only a real chassis impulse depends on it.
                if(unknownStamp){resolved=false;return;}
                if(sample&&!pass->replay){
                    pass->scratch.push_back(c);
                    if(vehicle)sample->hitVehicle=true;
                }
                applyContact(c);
            };
            const auto reciprocal=[&](const ObjectContact& c){
                // During the ordinary manager pass an awake peer can hit even
                // a sleeping driver. Only the local, separately updated nodes
                // receive this side of the impulse (0x3c914..0x3cab8).
                if(&targetRoot!=controlledRecipient||!dynamic||!other->dynamicPhysics()||
                    !other->dynamicPhysics()->separateUpdate)return;
                auto& contacts=dynamic->contacts;
                contacts.accumulate(c.relativePoint,c.velocity,c.normal,material(c.firstMaterial),material(c.secondMaterial),c.penetration);
                contacts.flags=uint8_t((contacts.flags&0x80)|dynamic->permanentGrip());
                if(&object!=&targetRoot)if(auto* primary=targetOwner->dynamicResponse())
                    dynamic->positionalAdjusts=primary->contacts.penetrationCorrection;
            };
            if(ours){calls.firstImpulse=accumulate;calls.secondImpulse=reciprocal;}
            else{calls.firstImpulse=reciprocal;calls.secondImpulse=accumulate;}
            if(skeletonPoints)visitSoldierObjectContacts(soldierGeometry->points,sweep,calls);
            else if(sourceSoldier)visitSoldierObjectContacts(*points,sweep,calls);
            else visitVehicleObjectContacts(*points,sweep,calls,bool((ours?part:*other).projectile()));
        };
        dispatchObjectPair(source,target,dt,responses_->collisionCheckedCounter(),pair);
    });
    if(sample&&!pass->replay&&sample->hitVehicle)sample->ordered=pass->scratch;
    return resolved;
}

}
