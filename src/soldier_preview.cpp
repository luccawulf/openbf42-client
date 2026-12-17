// SPDX-License-Identifier: GPL-3.0-or-later
#include "soldier_preview.hpp"
#include "soldier_body_presentation.hpp"
#include "soldier_swim.hpp"
#include "soldier_ladder.hpp"
#include "soldier_parachute.hpp"
#include "vehicle_seat.hpp"
#include "vehicle_dynamics.hpp"
#include "object_routing.hpp"
#include "collision_geometry.hpp"
#include "soldier_terrain.hpp"
#include "soldier_object.hpp"
#include "soldier_orientation.hpp"
#include "collision_transform.hpp"
#include "barbed_wire.hpp"
#include "explosion.hpp"
#include "soldier_skeleton_collision.hpp"
#include <cstring>
#include <mutex>
#include <cmath>
#include <sstream>
#include <deque>
namespace bf {
SoldierPreviewSettings SoldierPreviewSettings::load(const std::string& script) {
    SoldierPreviewSettings result{};unsigned seen=0;bool block=false;std::istringstream lines(script);std::string line;
    while(std::getline(lines,line)) {
        std::istringstream tokens(line);std::string key;tokens>>key;key=canonical(key);
        if(key=="beginrem"){block=true;continue;}if(key=="endrem"){block=false;continue;}if(block||key=="rem")continue;
        float* value=nullptr;
        if(key=="objecttemplate.mass"){value=&result.mass;seen|=1;}
        if(key=="objecttemplate.drag"){value=&result.drag;seen|=2;}
        if(value){std::string extra;demand(bool(tokens>>*value)&&!(tokens>>extra)&&std::isfinite(*value),"Unresolved soldier mass/drag setting");}
    }
    demand(seen==3&&result.mass>0&&result.drag>=0,"Missing or unsupported soldier mass/drag setting");return result;
}
namespace {
// What the map's own objects are to a soldier who runs into them. They are the same for everybody, so there is one
// set for all soldiers of a map: on the big ones each copy was 14 MB and took as long to make as several frames.
struct SceneShapes {
    struct Shape;
    struct ShapeGrid:GridObject {Shape* shape=nullptr;};
    struct Shape {
        ObjectNode node;
        std::unique_ptr<MeshCollisionBinding> binding;
        CollisionGeometryCache cache;
        ShapeGrid grid;
        GridUpdateEntry entry;
        float radius;
        std::optional<SoldierLadderGeometry> ladder;
        bool obstacle=false;uint64_t objectId=0;float obstacleDamage=5;uint32_t collisionGroups=0;
        const Instance* sceneInstance=nullptr;V3 scale={1,1,1};uint64_t poseRevision=0;bool tree=false;
    };
    std::map<std::string,uint32_t> selections;
    std::vector<std::unique_ptr<Shape>> shapes;
    std::vector<Shape*> movingShapes;
    BinSphereGrid binary,otherBinary;
    QuadSphereGrid quad,otherQuad;
    GridUpdateSchedule schedule{false};
    ObjectGridRouting routing;
    uint32_t nextId=1;
    SceneShapes(const Terrain& t,const Scene& scene):quad(V3{t.worldSize*.5f,0,t.worldSize*.5f},32,t.worldSize*2),
        otherQuad(V3{t.worldSize*.5f,0,t.worldSize*.5f},32,t.worldSize*2),routing(schedule,binary,quad,otherBinary,otherQuad) {
        // Supplied test graph/IDs and grid dimensions. Do not mistake these for
        // a reconstruction of ObjectTemplate::createObject or initGrid callers.
        uint32_t& id=nextId;
        for(const auto& instance:scene.instances) {
            const auto& mesh=scene.meshes.at(instance.mesh);if(mesh.collisionLods.empty())continue;
            auto shape=std::make_unique<Shape>();auto& s=*shape;
            s.obstacle=instance.type=="obstacle";s.objectId=instance.objectId;
            s.obstacleDamage=instance.obstacleDamage;s.collisionGroups=instance.collisionGroups;
            s.node.flags=collisionCandidateFlags|0x802;s.node.world=instance.matrix;
            // Represent the viewer's existing affine placement as rigid pose
            // plus mesh scale. This is a preview adapter, not original CON scale
            // semantics. Reject shear instead of silently changing geometry.
            V3 scale;
            for(unsigned i=0;i<3;++i) {
                scale[i]=simd::length(s.node.world.columns[i].xyz);
                demand(std::isfinite(scale[i])&&scale[i]>0,"Preview scene contains invalid scale");
                s.node.world.columns[i].xyz/=scale[i];
            }
            demand(std::fabs(simd::dot(s.node.world.columns[0].xyz,s.node.world.columns[1].xyz))<.0001f&&
                std::fabs(simd::dot(s.node.world.columns[0].xyz,s.node.world.columns[2].xyz))<.0001f&&
                std::fabs(simd::dot(s.node.world.columns[1].xyz,s.node.world.columns[2].xyz))<.0001f,"Preview scene contains unresolved shear");
            bool tree=instance.mesh.rfind("treemesh/",0)==0;
            s.scale=scale;s.tree=tree;
            if(instance.moving){s.sceneInstance=&instance;s.poseRevision=instance.poseRevision;movingShapes.push_back(&s);}
            s.binding=std::make_unique<MeshCollisionBinding>(mesh.collisionLods,selections[instance.mesh],
                tree?MeshCollisionBinding::Kind::Tree:MeshCollisionBinding::Kind::Standard);
            if(tree)s.binding->treeWorld=treeCollisionTransform(s.node.world,scale);
            else s.binding->standardScale=scale;
            GeometryBounds scaled{mesh.bounds.minimum*scale,mesh.bounds.maximum*scale};s.radius=scaled.originRadius();
            if(instance.ladder) {
                // StandardMesh::setScale0x870a80 scales both cached box
                // corners; ladder queries0xe06fc read that box through+1c.
                // The object pose and fixed body offsets remain unscaled.
                demand(!tree,"Unresolved tree ladder geometry");
                s.ladder=SoldierLadderGeometry{s.node.world,scaled};
            }
            s.node.geometry=&s.binding->geometry;s.cache.owner=&s.node;
            s.binding->geometry.radius=[p=&s]{return p->radius;};
            s.binding->geometry.queryScale=[scale]()->std::optional<V3>{return scale;};
            s.grid.owner=&s.node;s.grid.radius=[p=&s]{return p->radius;};s.grid.shape=&s;s.entry={&s.grid,0,0,id++};
            routing.bindFlagRouting(s.entry);routing.registerObject(s.entry);schedule.refresh(s.entry);
            shapes.push_back(std::move(shape));
        }
        schedule.drain(routing.calls());
    }
    SceneShapes(const SceneShapes&)=delete;
    void synchronize() {
        for(auto* shape:movingShapes) {
            auto& s=*shape;const auto& instance=*s.sceneInstance;if(s.poseRevision==instance.poseRevision)continue;
            auto world=instance.matrix;
            for(unsigned axis=0;axis<3;++axis) {
                demand(std::fabs(simd::length(world.columns[axis].xyz)-s.scale[axis])<.0001f,"Animated scenery changed collision scale");
                world.columns[axis].xyz/=s.scale[axis];
            }
            s.node.world=world;if(s.tree)s.binding->treeWorld=treeCollisionTransform(world,s.scale);
            if(s.ladder)s.ladder->world=world;
            s.node.updatePoseFlags(0x00500020);s.poseRevision=instance.poseRevision;
        }
        // Only the poses of the few that move can be waiting here.
        if(!schedule.queued.empty())schedule.drainQueued(routing.calls());
    }
    // The set of this map as it is now; what moves is kept up by synchronize().
    static std::shared_ptr<SceneShapes> of(const Terrain& terrain,const Scene& scene){
        uint64_t mark=1469598103934665603ull;
        const auto mix=[&](uint64_t v){mark=(mark^v)*1099511628211ull;mark^=mark>>29;};
        mix(uintptr_t(&scene));mix(uintptr_t(scene.instances.data()));mix(scene.instances.size());mix(scene.meshes.size());
        mix(uint64_t(double(terrain.worldSize)*16));
        for(const auto& [name,mesh]:scene.meshes){
            mix(std::hash<std::string>{}(name));mix(uintptr_t(mesh.collisionLods.data()));mix(mesh.collisionLods.size());
            for(int a=0;a<3;++a)mix(uint64_t(int64_t(double(mesh.bounds.minimum[a])*4096))^uint64_t(int64_t(double(mesh.bounds.maximum[a])*4096))<<20);
        }
        for(const auto& i:scene.instances){
            mix(std::hash<std::string>{}(i.mesh));mix(i.type=="obstacle");mix(i.objectId);mix(i.collisionGroups);mix(uint64_t(i.ladder)<<1|uint64_t(i.moving));
            mix(uint64_t(double(i.obstacleDamage)*1024));
            if(!i.moving){uint32_t words[16];static_assert(sizeof(words)==sizeof(i.matrix));std::memcpy(words,&i.matrix,sizeof(words));
                for(int w=0;w<16;w+=2)mix(uint64_t(words[w])<<32|words[w+1]);}
        }
        static std::mutex lock;static std::map<uint64_t,std::weak_ptr<SceneShapes>> made;
        const std::lock_guard<std::mutex> guard(lock);
        for(auto i=made.begin();i!=made.end();)i=i->second.expired()?made.erase(i):std::next(i);
        auto& kept=made[mark];auto out=kept.lock();
        if(!out)kept=out=std::make_shared<SceneShapes>(terrain,scene);
        out->synchronize();return out;
    }
};
}
struct SoldierPreview::Impl {
    using Shape=SceneShapes::Shape;
    const Terrain& terrain;
    const Scene& scene;
    std::string healthScript;
    const ContactMaterials& materials;
    std::shared_ptr<SceneShapes> statics; // the map's, shared
    ObjectNode soldier;
    std::shared_ptr<bool> destructionComplete=std::make_shared<bool>(false);
    RootSoldierFrame frame{soldier,1,100};
    struct SeatLaunch {float acceleration,burnSeconds,openBy,elapsed=0;};
    std::optional<SeatLaunch> seatLaunch;
    bool jumping=false; // from jumpOut to landed
    SoldierCollisionPoints body;
    Vfs* projectileAssets=nullptr;
    std::optional<SoldierVisualDefinition> projectileDefinition;
    std::unique_ptr<SoldierSkeletonCollision> projectileShape;
    std::function<const SkeletalPose&()> projectileVisualPose;
    CollisionVertexInterface projectileVertices;
    CollisionFaceInterface projectileFaces;
    GeometryBinding projectileBinding;
    CollisionGeometryCache projectileCache;
    ResponseLink projectileResponse;
    uint32_t mountedCollisionGroups=0;
    SoldierMotion motion;
    SoldierRecoveryState recovery;
    SoldierObstacleContacts obstacles;
    const DamageMaterials* damageMaterials=nullptr;
    std::function<void()> deathObserver;
    std::function<void(const ObjectNode&,float,V3,float)> damageObserver;
    V3 damageWorldPoint={0,0,0};
    std::function<void(unsigned,bool)> handWeaponInputObserver;
    std::function<void(const std::string&,const std::string&,const AnimationRandom&)> weaponAnimationObserver;
    std::function<void(const std::string&,float,const AnimationRandom&)> weaponVisualObserver;
    std::function<void(const std::string&,const AnimationRandom&)> faceAnimationObserver;
    std::optional<int> pendingFaceState;
    std::function<void(float,const AnimationRandom&)> bodyVisualObserver,boundVisualObserver;
    std::map<unsigned,int> speechConnections;
    std::deque<int> speechSymbols;
    float speechTime=0,lastVisualSeconds=0;
    bool firstPersonAnimation=true,animationRootVisible=true,pelvisDisabled=false,frameAnimationPending=false;
    uint64_t visualResetSerial=0,seatAnimationSerial=0,ikClearSerial=0;
    int weaponAnimationUpperState=-1;
    std::function<void(uint64_t,M4)> obstacleObserver;
    std::function<void(uint64_t)> sceneryContact;
    bool creditedDeath=false;
    bool dead=false,waitingForFirstSpawn=false,collisionSinceUpdate=false,waterCollision=false;
    // ResponsePhysics +c4/+d0; separate from SoldierSupport grounded state.
    V3 terrainIntersectionPoint{};bool terrainIntersection=false;
    float lastCollisionHeight=0;
    double worldTime=0,fallRequestTime=-1000;
    std::optional<SoldierSoundState> sound;
    std::function<void(bool)> eagleVoice;
    int vest=0,hurtQuiet=0;
    bool eagleWalking=false;
    unsigned eagleWaterFall=0;
    uint32_t eagleDeathFrame=0;
    float vestAbsorption=0;
    std::function<void(const SoldierSoundSelection&)> soundSink;
    std::function<void()> worldStep;
    std::function<void(float)> vehicleContacts;
    enum class PlayerPhase {Idle,Normal,Integrated};
    PlayerPhase playerPhase=PlayerPhase::Idle;
    bool deferPlayerPhysics=false;
    VehicleExitCollisionWindow exitWindow;
    AnimationStates definitions;
    std::optional<AnimationInstance> lower,upper,overlay;
    std::optional<SoldierParachuteSettings> parachute;
    std::optional<AnimationInstance> canopy;
    std::optional<SoldierPoseCameras> cameras;
    CameraShakeInstance cameraShake;
    size_t shakeCount=0;float shakeKick=0;
    M4 shakeTransform=matrix_identity_float4x4;
    V3 camera={0,0,0};
    std::optional<float> fixedHeading;
    std::optional<SoldierLookLimits> lookLimits;
    float lookForward=0,lookStrafe=0,lookFire=0; // of the last step, to predict the next turn
    SoldierLook look;
    bool swimmingEnabled=false;
    bool laddersEnabled=false;
    SoldierLadder ladder;
    std::shared_ptr<const SoldierLadderGeometry> vehicleLadder;
    // Explicit private preview seed; original global startup/draw order is not
    // reconstructed. It affects idle selection, not non-looping jump duration.
    AnimationRandomStream random{1};
    SoldierNodeParameters parameters;
    BinSphereGrid binary,otherBinary;
    QuadSphereGrid quad,otherQuad;
    GridUpdateSchedule schedule{false};
    ObjectGridRouting routing;
    GridObject soldierGrid;
    GridUpdateEntry soldierEntry;
    std::optional<uint32_t> worldGridId;
    std::function<void(uintptr_t)> gridAI;
    GridUpdateCalls gridCalls(){auto calls=routing.calls();calls.updateAI=gridAI;return calls;}
    enum class SharedGridPhase {Idle,Prepared,Notified};
    SharedGridPhase sharedGridPhase=SharedGridPhase::Idle;
    CandidateScratch candidates;
    CandidateReuse reuse{candidates,true};
    CollisionTraversalContext context;
    SimulationCadence cadence{30,0,0,0};
    double elapsed=0;
    uint32_t stamp=0,frames=0;
    uint64_t visualFrames=0;
    std::string equippedItem;
    bool itemReady=false;
    size_t objects=0,land=0,jumps=0,vehicles=0;
    std::string stopped;
    ~Impl(){if(soldier.parent)soldier.parent->removeChild(soldier);}
    Impl(const Terrain& t,const Scene& scene,const ContactMaterials& m,float mass,float drag,V3 spawn,const AnimationStates* animations,const SoldierPoseCameras* poseCameras,std::optional<float> heading,const SoldierLookLimits* limits,bool swimming):
        terrain(t),scene(scene),materials(m),statics(SceneShapes::of(t,scene)),fixedHeading(heading),parameters{30,-14.729999542236328f,1,drag,mass,{0,0,0},100},
        quad(V3{t.worldSize*.5f,0,t.worldSize*.5f},32,t.worldSize*2),
        otherQuad(V3{t.worldSize*.5f,0,t.worldSize*.5f},32,t.worldSize*2),routing(schedule,binary,quad,otherBinary,otherQuad) {
        swimmingEnabled=swimming;
        if(swimming){demand(animations&&poseCameras&&limits,"Swimming requires land/swim animations and full camera");parameters.dragBounds=GeometryBounds{{-.4f,-1,-.4f},{.4f,.8f,.4f}};}
        if(limits){demand(heading.has_value(),"Look trial needs an initial heading");lookLimits=*limits;}
        uint32_t id=statics->nextId;
        soldier.templateClass=0x9493;
        soldier.flags=collisionCandidateFlags|(swimming?0x0000082au:0x0400082au);soldier.world.columns[3]={spawn.x,spawn.y,spawn.z,1};
        // SkeletonCollisionMeshTemplate computes max vertex-origin length = 1;
        // unlike geometry box radius this is not the farthest AABB corner.
        soldier.cachedBoundingRadius=1;soldierGrid={&soldier,[]{return 1.0f;}};
        soldierEntry={&soldierGrid,0,0,id};routing.bindFlagRouting(soldierEntry);routing.registerObject(soldierEntry);
        frame.physics.position=spawn;schedule.drain(routing.calls());
        if(animations) {
            definitions=*animations;definitions.validate();
            laddersEnabled=definitions.find("Lb_ClimbLadder1")>=0;
            if(laddersEnabled)demand(limits&&swimming,"Ladders require the full movement/camera profile");
            lower.emplace(definitions,definitions.find("Lb_Stand"));upper.emplace(definitions,definitions.find("Ub_StandAim"));
            // BFSoldier constructor calls setDefaultAnimationStates0xccd34.
            // Asset presentation binds later in this native owner; retain the
            // command until that binding exists rather than losing FaceLook.
            pendingFaceState=definitions.find("FaceLook");
            if(definitions.find("HandSign_Freeze")>=0)overlay.emplace(definitions,0);
            if(swimming)for(auto name:{"Lb_StartSwim","Lb_EndSwim","Ub_StartSwim","Ub_EndSwim"})demand(definitions.find(name)>=0,"Missing swimming animation");
            const auto& u=definitions.states.at(upper->current);
            demand(u.itemTransition&&u.clips.empty()&&u.transitions.empty()&&u.sound==-1&&u.flags==0&&u.doneState<0&&u.idleStates.empty(),
                "Preview requires the original unarmed upper animation default");
            // addAnimation (0x3a76c8..0x3a76d8) leaves the state intact when
            // its asset is missing. AnimationInstance handles zero, one and two
            // slots on selection. The soldier still receives the state's flags.
            for(const auto& s:definitions.states)if(s.name.rfind("Lb_",0)==0) {
                // Seat states can combine hide-weapon, lock-free-look and crouch.
                // The three existing flag consumers apply independently.
                if((s.flags&2)&&!(s.flags&~0x26u)&&!s.itemTransition&&!s.resetSkeleton)continue;
                if(s.name.rfind("Lb_Parachute",0)==0&&s.name!="Lb_ParachuteDie") {
                    demand((s.flags&~6u)==0&&!s.itemTransition&&!s.resetSkeleton,
                        "Unsupported parachute animation property");continue;
                }
                if(laddersEnabled&&s.name.rfind("Lb_ClimbLadder",0)==0) {
                    demand(s.flags==0x16&&!s.resetSkeleton&&!s.itemTransition,"Unsupported climbing animation property");continue;
                }
                if(s.name.rfind("Lb_Hit",0)==0||s.name.rfind("Lb_Die",0)==0||s.name=="Lb_ParachuteDie"||s.name.rfind("Lb_Explosion",0)==0) {
                    demand((s.flags&~(swimming?0x6eu:0x66u))==0&&!s.itemTransition,
                        ("Unsupported damage animation property: "+s.name).c_str());continue;
                }
                // AnimationState::checkTransitions supplies the three authored
                // scale factors directly to BFSoldier::handlePlayerInput.
                const unsigned movementFlags=(swimming?0x6au:fixedHeading?0x60u:0x20u)|
                    (definitions.vietnamSoldierPhysics?0x180u:0u);
                demand((s.flags&~movementFlags)==0&&!s.resetSkeleton&&!s.itemTransition,
                    ("Unsupported lower-body animation properties: "+s.name).c_str());
            }
        }
        if(poseCameras) {
            cameras=*poseCameras;
            for(auto p:cameras->positions)demand(p.x==0&&p.z==0&&std::isfinite(p.y),"Preview requires vertical pose camera offsets");
            camera=cameras->positions[0]; // Supplied ready-standing camera child.
        }
        if(fixedHeading) {
            demand(std::isfinite(*fixedHeading)&&lower&&cameras,"Prone trial needs heading, animations and pose cameras");
            for(auto name:{"Lb_StandToLie","Lb_CrouchToLie","Lb_LieToCrouch","Lb_LieToStand","Lb_RunStandToLie","Lb_Lie"})
                demand(definitions.find(name)>=0,"Missing prone trial animation");
            auto rotation=transform(V3{0,0,0},V3{*fixedHeading*180.0f/3.14159265358979323846f,0,0});
            for(unsigned i=0;i<3;++i)soldier.world.columns[i]=rotation.columns[i];
        }
    }
    void setUpperState(int state) {
        upper->setCurrent(state);
        // BFSoldier::setAnimationState(int) 0xcce90..0xccf8c: this check also
        // runs when an explicit integer setter repeats the current state.
        // Automatic ASM transitions do not pass through this soldier setter.
        const auto& command=definitions.states.at(upper->current).weaponState;
        if(!equippedItem.empty()&&weaponAnimationObserver&&
           (command.empty()||definitions.find(command)<0)&&definitions.find("StopDummyState")>=0) {
            auto next=[&]{return random.next();};
            weaponAnimationObserver(equippedItem,"StopDummyState",next);
        }
    }
    void setFirstPersonAnimation(bool requested) {
        requested=requested&&!dead;
        if(firstPersonAnimation==requested)return;
        // 0xcd120..0xcd1d0: renderer restores local bind matrices/modifiers;
        // reset each original instance to its CURRENT state before selection.
        if(lower)lower->reset(lower->current);
        if(upper)upper->reset(upper->current);
        look.pitch=look.yaw=0;firstPersonAnimation=requested;
        if(!requested)animationRootVisible=true;
        ++visualResetSerial;
    }
    unsigned soundTrigger() const {
        if(!lower)return 0;
        return soldierSoundTrigger(soldier.parent!=nullptr,[&]{return upper->sound();},[&]{return lower->sound();});
    }
    void soundContact(uint32_t material,float normalY) {if(sound)sound->contact(material,normalY,lower&&(lower->flags()&8));}
    void prepareDamage(V3 point) {
        damageWorldPoint=point;
        if(auto* armor=obstacles.armor())armor->lastHitPlace=point-soldier.root().worldPosition();
    }
    void damageContinuation(float amount) {
        auto* armor=obstacles.armor();if(!damageMaterials||!armor)return;
        if(eagleVoice){
            if(armor->destroyed){
                if(!dead){eagleDeathFrame=frames;eagleVoice(true);}
            }
            else if(hurtQuiet)--hurtQuiet;
            else {eagleVoice(false);hurtQuiet=5;}
        }else if(!dead&&!armor->destroyed&&amount>0)updateSound(0,19);
        const auto hit=projectileShape?soldierDamageHit(soldier.worldTransform().columns[2].xyz,
            projectileShape->lastBone(),projectileShape->skeleton().find("Bip01 Head"),projectileShape->lastDelta()):SoldierDamageHit{};
        auto action=soldierDamageAnimation(dead,armor->destroyed,amount,lower?soldierPose(lower->flags()):0,
            lower?lower->flags():0,soldier.parent!=nullptr,frame.support.flags&0x10,
            lower&&lower->name()=="Lb_ParachuteFall",lower&&(lower->name()=="Lb_ExplosionForward"||lower->name()=="Lb_ExplosionBackward"),
            hit.back,hit.head,[&]{return random.next();});
        if(action.stopClimbing){
            // handleDamage0xd3f80..d3f90 calls stopClimbing only with a
            // retained ladder. Ordinary hits must not reset locomotion.
            if(ladder.target)resetDefaultAnimations();
            ladder={};parameters.gravityModifier=1;
        }
        if(!action.lower.empty())lower->setCurrent(definitions.find(action.lower));
        if(!action.upper.empty())setUpperState(definitions.find(action.upper));
        dead|=action.died;
        if(action.died){
            // The CE multiplayer death update at 412a91 detaches aparach.
            if(eagleVoice&&parachute&&(frame.support.flags&0x10)){
                frame.support.flags&=~0x10;
                parameters.eagleCanopyTicks=0;
                parameters.drag=parachute->normalDrag;
                canopy.reset();
            }
            seatLaunch.reset();setFirstPersonAnimation(false);if(deathObserver)deathObserver();
        }
    }
    void updateSound(float dt,unsigned trigger) {if(sound)if(auto event=sound->update(dt,trigger,[&]{return random.next();});event&&soundSink)soundSink(*event);}
    void healthUpdate(float dt) {
        // ObjectManager::updateObjects 0x1a23cc and BFSoldier::handleUpdate
        // 0xd524c skip disabled objects before SimpleObject/Armor updates.
        // Seatless PCO entry disables the attached soldier (0x154c20).
        if(soldier.flags&1)return;
        updateSound(dt,soundTrigger());
        if(!damageMaterials){obstacles.updateCollisionHistory(dt);return;}
        auto& a=*obstacles.armor();auto p=soldier.worldPosition();
        auto surface=terrain.facetedCollisionSurfaceAt(p.x,p.z);
        bool deep=terrain.waterLevelAt(p)>p.y-a.parameters.deepWaterLevel;
        ArmorUpdateInputs input;input.soldier=true;input.collisionSinceUpdate=collisionSinceUpdate;
        input.upsideDown=armorUpsideDown(soldier.worldTransform(),1,surface.height,surface.normal,lastCollisionHeight,collisionSinceUpdate,frame.sleeping());
        input.waterCollision=waterCollision||deep;input.deepWater=deep;a.update(dt,input);
        if(!collisionSinceUpdate)lastCollisionHeight=std::max(lastCollisionHeight,p.y);
        collisionSinceUpdate=false;if(!frame.sleeping())waterCollision=false;
    }
    void collisionDamage(const ObjectContact& c,uint64_t other,std::optional<V3> attackerVelocity,CollisionDamageSource source={}) {
        if(c.secondMaterial==99){if(damageMaterials){prepareDamage({0,0,0});obstacles.armor()->environmentalDamage(1e10f,{0,0,0});}return;}
        soundContact(c.secondMaterial,c.normal.y);
        auto* a=obstacles.armor();if(!damageMaterials||!a)return;
        if(c.firstMaterial==37||c.secondMaterial==37)return;
        collisionSinceUpdate=true;a->lastHitMaterial=int(c.secondMaterial);if(c.secondMaterial==1&&lower&&(lower->flags()&8))waterCollision=true;
        if(!a->collisions.contains(other)) {
            // BFSoldier::handleCollision 0xdea94..0xdead0 substitutes the collision
            // velocity argument only; physical response keeps its real velocity.
            const auto impactVelocity=frame.support.flags&0x10?V3{0,0,0}:c.velocity;
            if(source.vehicle&&source.vehicle->collisionSound){
                auto soundContact=c;
                soundContact.velocity=impactVelocity;
                source.vehicle->collisionSound(soundContact);
            }
            SoldierImpact impact{impactVelocity,c.normal,c.secondMaterial,c.firstMaterial,soldier.worldPosition().y,lastCollisionHeight,1,attackerVelocity,frame.physics.velocity};
            float damage=other?soldierObjectDamage(*damageMaterials,a->parameters,impact):soldierTerrainDamage(*damageMaterials,a->parameters,impact);
            if(damage>0){
                const auto place=other||c.secondMaterial==1?V3{0,0,0}:c.worldPoint;
                prepareDamage(place);
                a->collisionDamage({0,damage,place,impactVelocity,frame.physics.velocity,source});
            }
            a->collisions.add(other);
        }
        lastCollisionHeight=soldier.worldPosition().y;
    }
    void landing(V3 normal) {
        if(!damageMaterials||!lower)return;
        auto action=soldierExplosionLanding(dead,lower->name(),normal,soldier.worldTransform().columns[2].xyz,false);
        if(!action.lower.empty())lower->setCurrent(definitions.find(action.lower));
        if(!action.upper.empty())setUpperState(definitions.find(action.upper));
    }
    void explosionAnimation() {
        if(!damageMaterials||!lower)return;
        auto action=originalSoldierExplosionAnimation(worldTime,fallRequestTime,soldier.parent!=nullptr,frame.support.flags,
            lower->name()=="Lb_ExplosionForward"||lower->name()=="Lb_ExplosionBackward",frame.physics.velocity,soldier.worldTransform().columns[2].xyz,dead);
        if(action==SoldierExplosionAnimation::None)return;
        auto suffix=action==SoldierExplosionAnimation::Forward?"ExplosionForward":"ExplosionBackward";
        lower->setCurrent(definitions.find(std::string("Lb_")+suffix));setUpperState(definitions.find(std::string("Ub_")+suffix));
        if(dead) {
            auto w=soldier.worldTransform();
            auto basis=alignDeadSoldierToVelocity({w.columns[0].xyz,w.columns[1].xyz,w.columns[2].xyz},
                frame.physics.velocity,action==SoldierExplosionAnimation::Backward);
            for(unsigned n=0;n<3;++n)soldier.world.columns[n].xyz=basis.columns[n];
        }
    }
    void swimmingUpdate() {
        if(!swimmingEnabled)return;
        auto cameraWorld=originalMatrixMultiply(look.cameraRelative(camera),soldier.worldTransform());
        const auto position=soldier.worldPosition();
        auto swim=updateSoldierSwimming(lower->flags(),terrain.waterLevel,terrain.waterLevelAt(position),position.y,cameraWorld.columns[3].y);
        if(swim.transition!=SwimTransition::None) {
            bool enter=swim.transition==SwimTransition::Enter;
            lower->setCurrent(definitions.find(enter?"Lb_StartSwim":"Lb_EndSwim"));
            setUpperState(definitions.find(enter?"Ub_StartSwim":"Ub_EndSwim"));
        }
        if(swim.bodyY){auto p=soldier.worldPosition();p.y=*swim.bodyY;soldier.setPhysicsPosition(p);frame.physics.position=p;}
    }
    void setParachuting(bool open) {
        if(!parachute||bool(frame.support.flags&0x10)==open)return;
        if(open)frame.support.flags|=0x10;else {frame.support.flags&=~0x10;parameters.eagleCanopyTicks=0;}
        parameters.drag=open?parachute->openDrag:parachute->normalDrag;
        if(open)canopy.emplace(definitions,definitions.find("OpenParachute"));else canopy.reset();
        const auto suffix=open?"ParachuteOpen":dead?"ParachuteDeadHitGround":"ParachuteHitGround";
        lower->setCurrent(definitions.find(std::string("Lb_")+suffix));
        setUpperState(definitions.find(std::string("Ub_")+suffix));
    }
    void parachuteLandingUpdate(bool supported) {
        if(!parachute)return;
        if(frame.support.flags&0x10) {
            // Local-human/server early handleUpdate branch: clear contact,
            // then test absolute vertical speed before ordinary camera/swimming.
            // CE keeps its carried canopy attached near the top of a jump.
            // Its original contact callback at 4165fd..416633 detaches it.
            const bool landed=eagleVoice?supported:soldierParachuteLanding(frame.physics.velocity.y);
            frame.support.flags&=~0x40;
            if(landed)setParachuting(false);
        }else if(lower->name()=="Lb_ParachuteFall"&&soldierParachuteLanding(frame.physics.velocity.y)) {
            lower->setCurrent(definitions.find("Lb_ParachuteHitGround"));
            setUpperState(definitions.find("Ub_ParachuteHitGround"));
        }
    }
    void advanceSeatLaunch(float dt){
        if(!seatLaunch)return;
        auto& launch=*seatLaunch;
        if(dead||soldier.parent){seatLaunch.reset();return;}
        const float burn=std::clamp(launch.burnSeconds-launch.elapsed,0.f,dt);
        if(burn>0){
            frame.physics.acceleration.y+=launch.acceleration*(burn/dt);
            frame.sleepiness=parameters.framesBeforeSleep;
        }else if(frame.physics.velocity.y<=0||launch.elapsed>=launch.openBy){
            // Opening at the crest hands movement back to the normal canopy.
            frame.physics.velocity.y=-3;
            setParachuting(true);seatLaunch.reset();return;
        }
        launch.elapsed+=dt;
    }
    void parachuteAccelerationUpdate() {
        parameters.eagleCanopyTicks=0;
        if(!parachute||dead)return;
        const bool open=frame.support.flags&0x10,falling=lower->name()=="Lb_ParachuteFall";
        frame.support.flags&=~0x2000;if(!open&&falling)frame.support.flags|=0x2000;
        if(eagleVoice){
            if(open)parameters.eagleCanopyTicks=unsigned((uint64_t(frames)+1)*91/75-uint64_t(frames)*91/75);
            return;
        }
        auto pose=soldier.worldTransform();
        auto view=originalMatrixMultiply(look.cameraRelative(camera),pose);
        if(auto value=soldierParachuteAcceleration(*parachute,open,falling,pose.columns[2].xyz,V3(view.columns[2].xyz)))
            frame.physics.acceleration+=*value;
    }
    void configureProjectileGeometry(Vfs& assets,const SoldierVisualDefinition& definition,
        const std::function<const SkeletalPose&()>& visualPose) {
        demand(lower&&upper&&bool(visualPose),"Soldier projectile geometry requires original animation states and visual pose");
        projectileAssets=&assets;projectileDefinition=definition;projectileVisualPose=visualPose;
        projectileShape=std::make_unique<SoldierSkeletonCollision>(assets,definition);
        // SkeletonCollisionMesh exposes both interfaces. getNumCollisionLods
        // returns0; getVertexCount delegates to the17-point movement template.
        projectileVertices.lodCount=[]{return 0u;};
        projectileVertices.vertexCount=[this]{return uint32_t(body.points().size());};
        projectileVertices.setLod=[](uint32_t){};
        projectileFaces.query=[this](const M4& world,V3 start,V3 delta,uint32_t){
            return projectileShape->query(world,start,delta);
        };
        projectileBinding={&projectileVertices,&projectileFaces,[]{return 1.f;},{}};
        soldier.templateClass=0x9493;soldier.geometry=&projectileBinding;
        projectileCache.owner=&soldier;projectileCache.markDirty();soldier.collisionCache=&projectileCache;
        projectileResponse.owner=&soldier;projectileResponse.shouldCheck=[this](CollisionTraversalContext& context){
            return shouldCheckObjectCollision(soldier.flags,soldier.geometry!=nullptr,projectileCache.eligibilityCalls(context));
        };
        soldier.response=&projectileResponse;
    }
    void projectileGeometryUpdate(float dt) {
        if(!projectileShape||removed())return;
        SoldierSkeletonCollision::Update input;
        input.seconds=dt;input.simulationFps=parameters.simulationFps;
        input.disabled=bool(soldier.flags&1);input.firstPerson=firstPersonAnimation;
        input.authoritative=true; // Existing native world is the local authority.
        input.refreshVisualAtFullDetail=[this,dt]{visualUpdate(dt,true);};
        projectileShape->update(input,definitions,*lower,*upper,projectileVisualPose(),
            [this]{return random.next();});
    }
    bool removed()const{return obstacles.armor()&&obstacles.armor()->removed;}
    void synchronizeScene() {
        statics->synchronize();
    }
    void deadNormal(bool updateHealth=true) {
        synchronizeScene();
        const float dt=1.f/parameters.simulationFps;
        if(updateHealth)healthUpdate(dt);
        if(obstacles.armor()->removed)return;
        auto w=soldier.worldTransform();
        auto basis=advanceAliveSoldierOrientation({w.columns[0].xyz,w.columns[1].xyz,w.columns[2].xyz},0x40,
            frame.support.terrain,frame.support.normal,[&]{auto p=soldier.worldPosition();return terrain.collisionNormalAt(p.x,p.z);});
        basis=advanceDeadSoldierOrientation(basis,frame.support.normal);
        for(unsigned n=0;n<3;++n)soldier.world.columns[n].xyz=basis.columns[n];
        parachuteLandingUpdate(frame.support.hasContact());
        if(cameras)camera=advanceSoldierPoseCamera(camera,cameras->positions[lower?soldierPose(lower->flags()):0]);
        projectileGeometryUpdate(dt);
        recovery.update(dt,soldier.parent!=nullptr);
        frame.response.surfaceSpeed.x=frame.response.surfaceSpeed.z=0;frame.angularVelocity={0,0,0};
        explosionAnimation();
        swimmingUpdate();
    }
    void deadStep(bool updateHealth=true) {
        deadNormal(updateHealth);
        if(deferPlayerPhysics)return;
        if(removed()){if(worldStep)worldStep();++frames;return;}
        SoldierFrameCalls calls;
        calls.worldCollision=[&](float seconds){reuse.reset();runWorldCollisionPhase(schedule,gridCalls(),stamp,seconds,[&](float){if(worldStep)worldStep();});reuse.reset();return stamp;};
        calls.objectContacts=[&](float seconds){contacts(seconds);if(vehicleContacts)vehicleContacts(seconds);};
        calls.terrainContacts=[&](float){terrainContacts();};
        advanceRootSoldierFrame(frame,parameters,calls);++frames;
    }
    CollisionObjectState source() const {
        CollisionObjectState s;s.identity=reinterpret_cast<uintptr_t>(&soldier);s.position=const_cast<ObjectNode&>(soldier).worldPosition();s.radius=1;
        s.root={s.identity,1,true,true,true,frame.sleeping(),frame.physics.velocity};s.flags=soldier.flags;s.checkedStamp=frame.checkedStamp;
        s.groups=mountedCollisionGroups;if(ladder.excludesLadders)s.groups|=4;return s;
    }
    void contacts(float dt) {
        auto request=collisionCandidateRequest(soldier.worldPosition(),1,frame.physics.velocity,dt,false);
        reuse.prepare(&soldier,false,[&](auto& out){queryCollisionSphereGrid(statics->binary.root(),quad,*request,out);});
        for(auto* entry:candidates.objects) {
            if(entry->owner==&soldier)continue;
            auto& s=*static_cast<SceneShapes::ShapeGrid*>(entry)->shape; // the soldier's own grid holds nobody but him
            CollisionObjectState target;target.identity=reinterpret_cast<uintptr_t>(&s.node);target.position=s.node.worldPosition();target.radius=s.radius;
            target.root={target.identity,s.radius,false,true,false,false,{0,0,0}};target.flags=s.node.flags;target.staticResponse=true;
            target.groups=s.collisionGroups;
            if(s.ladder)target.groups|=4;
            ObjectPairCalls pair;
            pair.selectVertices=[&](PairSide side,uint8_t lod)->std::function<uint32_t()> {
                if(side==PairSide::Source)return []{return 17u;};
                auto vertices=s.cache.getVertices(lod,context);return vertices?vertices->vertexCount:std::function<uint32_t()>{};
            };
            pair.check=[&](PairSide side,float step,float fraction) {
                demand(side==PairSide::Source&&fraction==1,"Unsupported preview response pair");
                auto faces=s.cache.getFaces(objectFaceCollisionLod(1,true),context);if(!faces)return;
                auto transform=soldier.worldTransform();simd::float3x3 rotation{transform.columns[0].xyz,transform.columns[1].xyz,transform.columns[2].xyz};
                SoldierObjectSweep sweep{soldier.worldPosition(),soldier.worldPosition(),frame.physics.velocity,{0,0,0},rotation,step,{1,0},true,true};
                SoldierObjectCalls calls;
                calls.query=[&](auto p,auto direction,uint32_t material)->std::optional<ObjectGeometryHit> {
                    auto hit=faces->query(s.node.worldTransform(),p,direction,material);if(!hit)return {};
                    return ObjectGeometryHit{hit->point,hit->normal,hit->normalDistance,hit->segmentDistance,hit->material};
                };
                calls.firstTangentSpeed=[&](V3 p){return rootTangentSpeed(p,soldier.worldPosition(),frame.physics.velocity,V3{0,0,0});};
                calls.secondTangentSpeed=[](V3){return V3{0,0,0};};
                calls.firstPosition=[&]{return soldier.worldPosition();};calls.secondPosition=[&]{return s.node.worldPosition();};
                calls.firstCollision=[&](const auto& c){
                    if(sceneryContact&&!dead)sceneryContact(s.objectId);
                    if(s.obstacle){soundContact(c.secondMaterial,c.normal.y);if(obstacleObserver)obstacleObserver(s.objectId,s.node.worldTransform());prepareDamage(soldier.worldPosition());return obstacles.contact(s.objectId?s.objectId:reinterpret_cast<uintptr_t>(&s.node),s.obstacleDamage,soldier.worldPosition());}
                    collisionDamage(c,reinterpret_cast<uintptr_t>(&s.node),{});
                    if(laddersEnabled)ladder.collision(s.ladder?&*s.ladder:nullptr,c.secondMaterial);
                    if(c.secondMaterial!=99){frame.support.collision(frame.response,c.normal,false,c.secondMaterial);landing(c.normal);}return true;};
                calls.secondCollision=[](const auto&){return true;}; // Fixed non-damaging static trial target.
                calls.firstImpulse=[&](const auto& c){frame.response.accumulate(c.relativePoint,c.velocity,c.normal,
                    materials.lookup(c.firstMaterial).values,materials.lookup(c.secondMaterial).values,c.penetration);};
                objects+=visitSoldierObjectContacts(body,sweep,calls);
            };
            dispatchObjectPair(source(),target,dt,stamp,pair);
        }
    }
    void terrainContacts() {
        auto matrix=soldier.worldTransform();simd::float3x3 rotation{matrix.columns[0].xyz,matrix.columns[1].xyz,matrix.columns[2].xyz};
        TerrainBroadPhaseGeometry bounds{{-.4f,-1,-.4f},{.4f,.8f,.4f},matrix.columns[2].xyz};
        auto gate=soldierTerrainPointGate(0,true,17,soldier.worldPosition(),bounds,[&](float x,float z){return terrain.facetedCollisionSurfaceAt(x,z).height;});
        TerrainIntersectionMean intersection;
        if(gate==TerrainPointGate::CheckVertices)land+=visitSoldierTerrainContacts(terrain,body,rotation,soldier.worldPosition(),
            [&](V3 p){return rootTangentSpeed(p,soldier.worldPosition(),frame.physics.velocity,V3{0,0,0});},
            [&](const auto& c){if(c.invokesCollisionCallback){
                collisionDamage({c.vertex,c.worldPoint,c.relativePoint,c.velocity,c.normal,c.bodyMaterial,c.terrainMaterial,c.penetration},0,{});
                if(c.terrainMaterial!=99){frame.support.collision(frame.response,c.normal,true,c.terrainMaterial);landing(c.normal);}}
                frame.response.accumulate(c.relativePoint,c.velocity,c.normal,materials.lookup(c.bodyMaterial).values,
                    materials.lookup(c.terrainMaterial).values,c.penetration);
                // checkVsTerrain0x3d368..3d3f8: running mean of world
                // intersection POINTS after impulseOn, including quiet contacts.
                intersection.add(c.worldPoint);});
        if(swimmingEnabled) {
            const auto position=soldier.worldPosition();
            const float water=terrain.waterLevelAt(position);
            frame.underWater=soldierImmersion(body,rotation,position,water);
            if(frame.underWater>0){
                V3 relative{0,water-position.y,0};
                collisionDamage({0,position+relative,relative,frame.physics.velocity,V3{0,1,0},body.points()[0].material,1,0},0,{});
                frame.support.collision(frame.response,{0,1,0},true,1);landing({0,1,0});
            }
        }
        // Original publishes after water handling; water never adds a land
        // point. AboveBroadPhase clears; disabled/no-vertex exits retain cache.
        if(gate==TerrainPointGate::CheckVertices||gate==TerrainPointGate::AboveBroadPhase){
            terrainIntersection=intersection.count!=0;terrainIntersectionPoint=intersection.point;
        }
    }
    struct OutsideTrial {};
    void checkBoundary() {
        auto p=soldier.worldPosition();
        if(!swimmingEnabled&&p.y-1<=terrain.waterLevelAt(p))stopped="Water movement is not recovered; preview paused.";
        // Retail height queries wrap their sample indices outside the map;
        // the live server combat-area path supplies delayed desertion damage.
        if(!stopped.empty())throw OutsideTrial{};
    }
    void step(float forward,float strafe,bool walk,float yaw,bool jump,bool crouch,bool prone=false,const SoldierPreviewInput* controls=nullptr) {
        eagleWalking=forward!=0||strafe!=0;
        demand(!worldGridId||deferPlayerPhysics,"Shared-grid soldier requires the independent cohort phases");
        synchronizeScene();
        if(!stopped.empty())return;
        if(waitingForFirstSpawn){if(worldStep)worldStep();++frames;return;}
        demand(!soldier.parent,"Seated soldier cannot run root movement");
        if(dead){deadStep();return;}
        frame.angularVelocity={0,0,0}; // BFSoldier::handlePlayerInput, 0xd733c..0xd7374
        demand(std::isfinite(forward)&&std::isfinite(strafe)&&std::isfinite(yaw),"Invalid preview input");
        demand(!crouch||(lower&&cameras&&definitions.find("Lb_StandToCrouch")>=0),"Crouch needs original animations and pose cameras");
        demand(!prone||fixedHeading.has_value(),"Prone requires the fixed-heading native trial");
        demand(bool(controls)==lookLimits.has_value(),"Use sampled look inputs for the turning trial");
        demand(!fixedHeading||yaw==*fixedHeading,"Prone trial does not implement input yaw/head look");
        try{checkBoundary();}catch(const OutsideTrial&){return;}
        const auto beforeUnderWater=frame.underWater;
        const auto beforePhysics=frame.physics;const auto beforeResponse=frame.response;const auto beforeMotion=motion;const auto beforeSupport=frame.support;
        const auto beforeLower=lower,beforeUpper=upper;const auto beforeRandom=random;const auto beforeCamera=camera;const auto beforeLook=look;
        const auto beforePosition=soldier.worldPosition();const auto beforeObjects=objects,beforeLand=land,beforeJumps=jumps;
        const auto beforeTransform=soldier.worldTransform();
        const auto beforeLadder=ladder;const auto beforeVehicleLadder=vehicleLadder;
        const auto beforeGravity=parameters.gravityModifier;const auto beforeObstacles=obstacles;
        // 0xd737c: captured before handleClimbAction changes either animation.
        const auto originalFlags=lower?lower->flags():0;
        if(eagleVoice){
            // 411ef0 selects 10/12 from forward input in water. 41587e
            // reads downward CE velocity when the airborne player has its shadow.
            if(originalFlags&8)eagleWaterFall=forward!=0?12:10;
            else if(frame.support.hasContact()||(frame.support.flags&0x10))eagleWaterFall=0;
            else{
                const float down=-frame.physics.velocity.y/(36.4f*.1f);
                if(down>=7)eagleWaterFall=11;
                else if(down>5)eagleWaterFall=12;
                else eagleWaterFall=0;
            }
            parameters.gravity=-.11117316782474518f*(eagleWaterFall==12?.08f:.25f)*.1f*36.4f*36.4f;
        }
        auto rotation=beforeTransform;
        if(!fixedHeading) {
            rotation=transform(V3{0,0,0},V3{yaw*180.0f/3.14159265358979323846f,0,0});
            for(unsigned i=0;i<3;++i)soldier.world.columns[i]=rotation.columns[i];
        }
        auto cachedForward=rotation.columns[2].xyz;
        if(laddersEnabled) {
            auto climb=ladder.input(rotation,cachedForward,forward,jump,look.pitch,lower->name(),
                [&](float x,float z){return terrain.facetedCollisionSurfaceAt(x,z).height;});
            forward=climb.throttle;jump=climb.jump;cachedForward=climb.forward;
            if(climb.poseWritten) {
                soldier.world=rotation=climb.world;soldier.setPhysicsPosition(climb.world.columns[3].xyz);
                frame.physics.position=soldier.worldPosition();
            }
            if(climb.entered){lower->setCurrent(definitions.find("Lb_ClimbLadder1"));setUpperState(definitions.find("Ub_ClimbLadder1"));look.yaw=look.swayYaw=0;}
            if(climb.exited||climb.invalidated)resetDefaultAnimations();
            if(climb.exited)frame.physics.acceleration.y-=100;
            if(ladder.target!=vehicleLadder.get())vehicleLadder.reset();
        }
        // Input masking precedes movement/animation sampling (0xd74a8).
        if(parachute&&(frame.support.flags&0x10))forward=strafe=0;
        float mouseX=controls?sanitizeSoldierLookAxis(controls->mouseX):0;
        float mouseY=controls?sanitizeSoldierLookAxis(controls->mouseY):0;
        // 0xd7bac..0xd7bc4 adds pending item recoil AFTER mouse validation,
        // without replacing the raw mouse channels used by ASM transitions.
        if(controls){mouseX+=controls->recoilX;mouseY+=controls->recoilY;}
        const float fire=controls&&controls->fire?1.f:0.f;
        lookForward=forward;lookStrafe=strafe;lookFire=fire;
        float turn=0,action=0,animationForward=1,animationStrafe=1;
        const bool swimInput=swimmingEnabled&&(originalFlags&8);
        if(swimmingEnabled&&lower&&(lower->flags()&8))jump=false; // handleSwimAction reads live flags after climbing.
        demand(!jump||lower.has_value(),"Jump needs the original standing animation profile");
        if(lower) {
            action=eagleVoice?(jump&&!eagleWaterFall&&frame.support.hasContact()?1.f:0.f):soldierJumpAction(jump?1:0,originalFlags,frame.support,[&]{return soldierSoundTrigger(false,[&]{return upper->sound();},[&]{return lower->sound();});});
            if(parachute) {
                auto p=soldier.worldPosition();
                if(soldierStartsParachuteFall(frame.support.flags&0x10,lower->name()=="Lb_ParachuteFall",controls&&controls->overrideAirMovement,
                    frame.physics.velocity.y,p.y-terrain.facetedCollisionSurfaceAt(p.x,p.z).height)) {
                    lower->setCurrent(definitions.find("Lb_ParachuteFall"));
                    setUpperState(definitions.find("Ub_ParachuteFall"));
                }
            }
            bf::AnimationInput input;input.set(3,forward);input.set(0,strafe);input.set(12,walk?1:0);
            if(!equippedItem.empty()){input.set(8,fire);input.set(23,controls&&controls->alternateFire?1.f:0.f);}
            if(!definitions.vietnamSoldierPhysics)motion.filterAnimationInput(input);
            input.set(29,crouch?1:0);
            // Local unmounted/unarmed fixture: the current special-fall state and the
            // upper/weapon branches at 0xd7d34/0xd7e84 are not entered.
            const bool specialFall=parachute&&lower->name()=="Lb_ParachuteFall";
            if(auto target=soldierCrouchState(input.get(29),originalFlags,frame.support.flags,false,specialFall)) {
                lower->setCurrent(definitions.find(target));
                if(itemReady&&!equippedItem.empty())setUpperState(definitions.find(std::string("Ub_")+std::string(target).substr(3)));
            }
            if(fixedHeading) {
                input.set(28,prone?1:0);
                float currentScale=definitions.states.at(lower->current).movement[0];
                if(auto target=soldierProneState(input.get(28),originalFlags,frame.support.flags,false,specialFall,forward,currentScale)) {
                    lower->setCurrent(definitions.find(target));
                    if(itemReady&&!equippedItem.empty())setUpperState(definitions.find(std::string("Ub_")+std::string(target).substr(3)));
                }
            }
            // 0xd80c0: mask the animation input only for missing support. Do not
            // replace it with the separately gated force action at 0xd7860.
            input.set(9,frame.support.hasContact()&&jump?1:0);
            if(controls) {
                input.set(4,controls->mouseX);input.set(5,controls->mouseY);
                turn=look.beforeTransitions(mouseX,forward,strafe,fire,1.0f/parameters.simulationFps,parameters.simulationFps,*lookLimits,input);
            }
            auto next=[&]{return random.next();};
            auto scales=lower->checkTransitions(input,next);upper->checkTransitions(input,next);
            demand(scales.has_value(),"Missing standing animation movement scales");
            animationForward=(*scales)[0];animationStrafe=(*scales)[2];turn*=(*scales)[1];
            if(!definitions.vietnamSoldierPhysics||(originalFlags&0x18)){
                forward*=animationForward;strafe*=animationStrafe;
            }
        }
        if(controls) {
            auto basis=look.afterTransitions({rotation.columns[0].xyz,rotation.columns[1].xyz,rotation.columns[2].xyz},
                turn,mouseY,forward,strafe,fire,1.0f/parameters.simulationFps,parameters.simulationFps,*lookLimits);
            for(unsigned i=0;i<3;++i){rotation.columns[i].xyz=basis.columns[i];soldier.world.columns[i].xyz=basis.columns[i];}
        }
        unsigned pose=lower?soldierPose(lower->flags()):0;
        motion.advance(forward,strafe,definitions.vietnamSoldierPhysics);
        const float transientScale=obstacles.consumeMovementScale();
        // Original +3f6 direction bits at0xd8ee8..d8fe8 use filtered signed
        // movement bytes. Prone with no forward movement clears all four.
        frame.support.flags&=~0xfu;
        if(motion.forwardState>0)frame.support.flags|=1;else if(motion.forwardState<0)frame.support.flags|=2;
        if(motion.strafeState>0)frame.support.flags|=8;else if(motion.strafeState<0)frame.support.flags|=4;
        if((originalFlags&0x40)&&motion.forwardState==0)frame.support.flags&=~0xfu;
        V3 request;
        if(definitions.vietnamSoldierPhysics){
            request=motion.vietnamWorldVelocity(cachedForward,rotation.columns[0].xyz,pose,walk,originalFlags,
                transientScale,1.f/parameters.simulationFps);
        }else if(fixedHeading){
            request=motion.worldVelocity(cachedForward,rotation.columns[0].xyz,pose,walk,1,animationForward,transientScale);
        }else{
            auto velocity=motion.velocity(pose,walk,1,animationForward,transientScale);
            request=rotation.columns[2].xyz*velocity.forward+rotation.columns[0].xyz*velocity.strafe;
        }
        if(ladder.target) {
            // handlePlayerInput 0xd8ecc..0xd8ee4 and 0xd8fec..0xd9010.
            parameters.gravityModifier=0;frame.physics.velocity=request;
        } else {
            parameters.gravityModifier=1;
            if(action!=0){
                if(eagleVoice){
                    // CE 414477..4144ad adds the unit contact normal once.
                    // 46c352..46c430 integrates it as a velocity increment in
                    // CE units per tick. The host uses metres per second.
                    const float length=simd_length(frame.support.normal);
                    if(length>0){
                        frame.physics.acceleration+=frame.support.normal*(.1f*36.4f*parameters.simulationFps/length);
                        frame.response.surfaceSpeed={};++jumps;
                    }
                }else{applyRootSoldierJumpRequest(frame,request,parameters.simulationFps);++jumps;}
            }
            else if(!eagleVoice||!(frame.support.flags&0x10))applyRootSoldierLandRequest(frame,request);
            if(swimInput)applyRootSoldierSwimRequest(frame,request);
        }
        if(controls)frame.physics.acceleration+=originalTransformDirection(soldier.worldTransform(),controls->equipmentAcceleration);
        const bool supported=frame.support.hasContact();
        frame.support.finishInput(1.0f/parameters.simulationFps);
        // +0x3d8 is the ladder target, not the ordinary ground contact flag.
        // HandFireArms reads the post-transition pose and the gated jump action.
        if(handWeaponInputObserver)handWeaponInputObserver(pose,!ladder.target&&action!=0);
        // BFSoldier::handleUpdate calls SimpleObject/Armor before orientation;
        // collision callbacks later in this frame add fresh history entries.
        healthUpdate(1.0f/parameters.simulationFps);
        if(dead){deadStep(false);return;}
        // simulatePlayerUpdate calls handleUpdate after player input and before
        // simulatePlayersPhysics. Animation phase still uses the display clock.
        if(fixedHeading) {
            auto basis=advanceAliveSoldierOrientation({rotation.columns[0].xyz,rotation.columns[1].xyz,rotation.columns[2].xyz},
                lower->flags(),frame.support.terrain,frame.support.normal,[&]{auto p=soldier.worldPosition();return terrain.collisionNormalAt(p.x,p.z);});
            for(unsigned i=0;i<3;++i)soldier.world.columns[i].xyz=basis.columns[i];
        }
        parachuteLandingUpdate(supported);
        if(cameras)camera=advanceSoldierPoseCamera(camera,cameras->positions[pose]);
        projectileGeometryUpdate(1.f/parameters.simulationFps);
        recovery.update(1.f/parameters.simulationFps,soldier.parent!=nullptr);
        explosionAnimation();
        swimmingUpdate();
        advanceSeatLaunch(1.f/parameters.simulationFps);
        parachuteAccelerationUpdate();
        if(deferPlayerPhysics)return;
        SoldierFrameCalls calls;
        calls.worldCollision=[&](float dt){checkBoundary();reuse.reset();runWorldCollisionPhase(schedule,gridCalls(),stamp,dt,[&](float){if(worldStep)worldStep();});reuse.reset();return stamp;};
        calls.objectContacts=[&](float dt){contacts(dt);if(vehicleContacts)vehicleContacts(dt);};calls.terrainContacts=[&](float){terrainContacts();};
        try {
            advanceRootSoldierFrame(frame,parameters,calls);checkBoundary();++frames;
        } catch(const OutsideTrial&) {
            // A development-mode boundary, not retail water behavior. Retain
            // the last supported position rather than apply invented support.
            soldier.setPhysicsPosition(beforePosition);frame.physics=beforePhysics;frame.response=beforeResponse;motion=beforeMotion;
            soldier.world=beforeTransform;
            frame.support=beforeSupport;frame.underWater=beforeUnderWater;
            ladder=beforeLadder;vehicleLadder=beforeVehicleLadder;parameters.gravityModifier=beforeGravity;obstacles=beforeObstacles;
            lower=beforeLower;upper=beforeUpper;random=beforeRandom;camera=beforeCamera;look=beforeLook;
            objects=beforeObjects;land=beforeLand;jumps=beforeJumps;return;
        }
        if(const auto* armor=obstacles.armor();!damageMaterials&&armor&&armor->destroyed)
            stopped="Soldier killed; death animation and respawn are not implemented.";
        if(!std::isfinite(frame.physics.position.x)||!std::isfinite(frame.physics.position.y)||!std::isfinite(frame.physics.position.z))
            stopped="Nonfinite physics state; trial paused.";
    }
    int advanceBodyClocks(float dt,bool visualPhase) {
        auto next=[&]{return random.next();};
        const auto commands=advanceSoldierBodyClocks(definitions,*lower,*upper,dt,firstPersonAnimation,visualPhase,next,equippedItem,weaponAnimationUpperState);
        if(commands.weapon>=0&&weaponAnimationObserver)
            weaponAnimationObserver(equippedItem,definitions.states.at(commands.weapon).name,next);
        return commands.face;
    }
    void dispatchFace(int state) {
        if(state>=0&&size_t(state)<definitions.states.size()) {
            if(!faceAnimationObserver){pendingFaceState=state;return;}
            pendingFaceState.reset();
            auto next=[&]{return random.next();};faceAnimationObserver(definitions.states[state].name,next);
        }
    }
    void flushPendingFace() {if(pendingFaceState&&faceAnimationObserver)dispatchFace(*pendingFaceState);}
    void resetDefaultAnimations() {
        // 0xccd5c..ccd78 uses reset(), not setCurrent(): phase, previous
        // clip and camera oscillator state all return to defaults.
        if(lower)lower->reset(definitions.find("Lb_Stand"));
        if(upper)upper->reset(definitions.find("Ub_StandAim"));
        if(speechSymbols.empty())dispatchFace(definitions.find("FaceLook"));
    }
    void visualUpdate(float dt,bool forced=false) {
        demand(std::isfinite(dt)&&dt>=0,"Invalid preview animation clock");
        if(!lower||!stopped.empty()||soldier.destroyed)return;
        flushPendingFace();
        if(!forced) {
            lastVisualSeconds=dt;frameAnimationPending=true;
            // drawVisible0x1a039c uses ObjectFlagPredicator(2) before
            // objectsVisualUpdate0x1a0544. A hidden root gets only frame clocks.
            if(!animationRootVisible)return;
        }
        auto next=[&]{return random.next();};
        if(firstPersonAnimation)advanceBodyClocks(dt,true);
        // BFSoldier overlay+370 always advances at the visual site, selector0.
        if(overlay&&overlay->current!=0) {
            overlay->update(dt,0,next,std::string{});
            if(overlay->current==0)upper->blend=0;
        }
        if(bodyVisualObserver)bodyVisualObserver(dt,next);
        if(!equippedItem.empty()&&weaponVisualObserver)weaponVisualObserver(equippedItem,dt,next);
        if(boundVisualObserver)boundVisualObserver(dt,next);
        if(canopy)canopy->update(dt,0,next,std::string{});
        ++visualFrames;
    }
    void finishAnimationFrame() {
        if(!lower||!stopped.empty()||!frameAnimationPending)return;
        frameAnimationPending=false;const float dt=lastVisualSeconds;
        // ObjectManager::handleFrameUpdates0x1a250c excludes disabled roots.
        if(soldier.flags&1)return;
        // 0xd4658..0xd4738: one speech symbol per frame, then optional FaceLook.
        if(!speechSymbols.empty()) {
            speechTime-=dt;
            if(speechTime<=0) {
                const int symbol=speechSymbols.front();speechSymbols.pop_front();
                int state=0; // getSpeakConnectionState returns0 for out-of-range signed bytes.
                if(symbol>=0&&symbol<=255) {
                    auto found=speechConnections.find(unsigned(symbol));state=found==speechConnections.end()?-1:found->second;
                }
                if(state!=-1){dispatchFace(state);speechTime=.10000000149011612f;}
                if(speechSymbols.empty())speechTime=.5f;
            }
        }else if(speechTime>0) {
            speechTime-=dt;if(speechTime<=0){speechTime=0;dispatchFace(definitions.find("FaceLook"));}
        }
        if(definitions.caseInsensitiveNames) {
            const auto flags=lower->flags();
            const char* name=(flags&0x20)?"Ub_Crouch":(flags&0x40)?"Ub_Lie":"Ub_StandAim";
            const auto state=definitions.find(name);demand(state>=0,"Armed profile lacks upper pose default");upper->defaultState=state;
        }
        if(!firstPersonAnimation||!animationRootVisible) {
            const int face=advanceBodyClocks(dt,false);if(speechSymbols.empty())dispatchFace(face);
        }
        // 0xd4b6c: detachment restores the original disabled bone tree.
        if(!soldier.parent&&pelvisDisabled){pelvisDisabled=false;++seatAnimationSerial;}
    }

};
SoldierPreview::SoldierPreview(const Terrain& t,const Scene& s,const ContactMaterials& m,float mass,float drag,V3 spawn,const AnimationStates* animations,const SoldierPoseCameras* cameras,std::optional<float> heading,const SoldierLookLimits* limits,bool swimming):impl(std::make_shared<Impl>(t,s,m,mass,drag,spawn,animations,cameras,heading,limits,swimming)){}
SoldierPreview::SoldierPreview(std::shared_ptr<Impl> retained):impl(std::move(retained)){}
std::unique_ptr<SoldierPreview> SoldierPreview::pinLife()const{return std::unique_ptr<SoldierPreview>(new SoldierPreview(impl));}
SoldierPreview::~SoldierPreview()=default;
void SoldierPreview::update(double dt,float forward,float strafe,bool walk,float yaw,bool jump,bool crouch) {
    demand(!impl->worldGridId,"Shared-grid soldier requires the independent cohort phases");
    demand(std::isfinite(dt)&&dt>=0&&std::isfinite(yaw),"Invalid preview clock/input");impl->elapsed+=dt;
    auto poll=impl->cadence.poll(impl->elapsed,[&]{return impl->elapsed;});
    for(unsigned i=0;i<serverSimulationFrames(poll.samples);++i)impl->step(forward,strafe,walk,yaw,jump,crouch);
    impl->visualUpdate(float(dt));impl->finishAnimationFrame();
}
void SoldierPreview::step(float forward,float strafe,bool walk,float yaw,bool jump,bool crouch,bool prone){impl->step(forward,strafe,walk,yaw,jump,crouch,prone);}
SoldierPreviewInput SoldierPreviewControls::sample(SoldierPreviewInput held,float sensitivity,bool invert) {
    held.mouseX=soldierMouseAxis(mouseX,1.0f/30,sensitivity);
    held.mouseY=soldierMouseAxis(mouseY,1.0f/30,sensitivity,invert);
    held.jump=jump;held.prone=prone;held.parachute=parachute;*this={};return held;
}
void SoldierPreview::stepInput(const SoldierPreviewInput& input) {
    demand(!impl->worldGridId,"Shared-grid soldier requires the independent cohort phases");
    demand(impl->playerPhase==Impl::PlayerPhase::Idle,"Local step cannot interrupt independent player phases");
    demand(impl->lookLimits.has_value(),"Turning trial lacks original look limits");
    // This adapter currently supplies keyboard axes, not arbitrary analog axes.
    demand((input.forward==0||std::abs(input.forward)==1)&&(input.strafe==0||std::abs(input.strafe)==1),"Unsupported preview analog movement");
    if(!impl->seatLaunch&&impl->parachute&&soldierDeploysParachute(input.parachute,impl->dead,impl->lower->name()=="Lb_ParachuteFall"))
        impl->setParachuting(true);
    impl->step(input.forward,input.strafe,input.walk,*impl->fixedHeading,input.jump,input.crouch,input.prone,&input);
}
void SoldierPreview::stepInput(const SoldierPreviewInput& input,const std::function<void()>& worldStep,const std::function<void(float)>& vehicleContacts) {
    demand(!impl->worldGridId,"Shared-grid soldier requires the independent cohort phases");
    impl->worldStep=worldStep;impl->vehicleContacts=vehicleContacts;
    try{stepInput(input);}catch(...){impl->worldStep={};impl->vehicleContacts={};throw;}
    impl->worldStep={};impl->vehicleContacts={};
}
bool SoldierPreview::beginPlayerSimulation(const SoldierPreviewInput& wanted){
    auto& i=*impl;auto input=wanted;
    if(i.jumping&&falling()){ // the game's bots would open their canopy at once
        input.forward=input.strafe=0;input.jump=input.crouch=input.prone=input.parachute=false;}
    demand(i.playerPhase==Impl::PlayerPhase::Idle&&!i.worldStep&&!i.vehicleContacts,"Independent player phase already active");
    demand(!seated()&&!i.waitingForFirstSpawn,"Independent root phase requires an actual spawned root soldier");
    demand(i.lookLimits.has_value()&&i.fixedHeading.has_value(),"Independent input lacks original look configuration");
    demand(i.swimmingEnabled,"Independent phases require recovered water support, not the legacy rollback trial");
    demand(std::isfinite(input.forward)&&std::isfinite(input.strafe)&&std::abs(input.forward)<=16&&std::abs(input.strafe)<=16,
        "Independent movement requires decoded original action axes");
    if(i.removed()||!i.stopped.empty())return false;
    if(!i.seatLaunch&&i.parachute&&soldierDeploysParachute(input.parachute,i.dead,i.lower->name()=="Lb_ParachuteFall"))i.setParachuting(true);
    i.playerPhase=Impl::PlayerPhase::Normal;i.deferPlayerPhysics=true;
    try{i.step(input.forward,input.strafe,input.walk,*i.fixedHeading,input.jump,input.crouch,input.prone,&input);}
    catch(...){i.deferPlayerPhysics=false;i.playerPhase=Impl::PlayerPhase::Idle;throw;}
    i.deferPlayerPhysics=false;
    if(!i.stopped.empty()){i.playerPhase=Impl::PlayerPhase::Idle;return false;}
    return true;
}
void SoldierPreview::integratePlayerSimulation(){
    auto& i=*impl;demand(i.playerPhase==Impl::PlayerPhase::Normal,"Independent player integration requires normal update");
    if(!i.removed())integrateRootSoldierFrame(i.frame,i.parameters);
    i.playerPhase=Impl::PlayerPhase::Integrated;
}
void SoldierPreview::setWorldGridObjectId(uint32_t id){
    auto& i=*impl;demand(!i.worldGridId&&i.playerPhase==Impl::PlayerPhase::Idle&&i.sharedGridPhase==Impl::SharedGridPhase::Idle,
        "World grid ID is immutable within an actor generation");i.worldGridId=id;
}
std::optional<uint32_t> SoldierPreview::worldGridObjectId()const{return impl->worldGridId;}
bool SoldierPreview::registeredCollisionMover()const{
    auto& i=*impl;const auto& movers=i.schedule.collisionMovers;
    auto it=movers.find(i.soldierEntry.id);
    if(it==movers.end())return false;
    demand(it->second==&i.soldierEntry,"Soldier mover ID belongs to another object");
    return true;
}
void SoldierPreview::bindAIGridUpdate(uintptr_t identity,std::function<void(uintptr_t)> callback){
    auto& i=*impl;demand(identity&&callback&&!i.soldierEntry.aiObject&&!i.gridAI,
        "AI grid binding requires a unique actual component");
    i.soldierEntry.aiObject=identity;i.gridAI=std::move(callback);
}
void SoldierPreview::unbindAIGridUpdate(uintptr_t identity){
    auto& i=*impl;demand(identity&&i.soldierEntry.aiObject==identity,"AI grid removal lost its exact actor component");
    i.soldierEntry.aiObject=0;i.gridAI={};
}
void SoldierPreview::validateGridCohort(const std::vector<SoldierPreview*>& cohort){
    std::vector<uint32_t> ids;
    for(auto* actor:cohort){
        demand(actor,"Shared grid cohort contains an absent actor");const auto& i=*actor->impl;
        demand(i.worldGridId.has_value(),"Shared grid cohort lacks an explicit original object ID");
        demand(std::find(ids.begin(),ids.end(),*i.worldGridId)==ids.end(),"Shared grid cohort repeats an original object ID");ids.push_back(*i.worldGridId);
        demand(!i.soldier.parent&&(i.soldier.flags&ObjectNode::rootFlag)&&(i.soldier.flags&8),"Shared grid cohort requires the admitted root mobile Soldier");
        demand(i.schedule.collisionMovers.size()==1&&i.schedule.collisionMovers.begin()->second==&i.soldierEntry&&i.schedule.otherMovers.empty(),
            "Private Soldier cache contains an unadmitted additional mover");
        for(const auto* queued:i.schedule.queued)demand(!queued||(!queued->aiObject&&queued!=&i.soldierEntry),
            "Shared Soldier cohort has an unadmitted queued AI/root entry");
        demand(!i.soldierEntry.aiObject||bool(i.gridAI),"Shared Soldier grid lacks its actual AI callback");
        demand(i.sharedGridPhase!=Impl::SharedGridPhase::Prepared,"Previous shared grid notification phase did not finish");
    }
}
std::vector<SoldierPreview*> SoldierPreview::prepareGridCohort(std::vector<SoldierPreview*> cohort){
    validateGridCohort(cohort);
    std::sort(cohort.begin(),cohort.end(),[](auto* a,auto* b){return *a->impl->worldGridId<*b->impl->worldGridId;});
    // Private static queues have no AI and no cross-store references. Their
    // local order is retained; this is not a fabricated global ObjectManager
    // queue. Each cache has exactly one mobile entry, its actual soldier.
    for(auto* actor:cohort)actor->impl->schedule.drainQueued(actor->impl->routing.calls());
    for(auto* actor:cohort)actor->impl->schedule.updateCollisionMovers(actor->impl->routing.calls());
    for(auto* actor:cohort)actor->impl->sharedGridPhase=Impl::SharedGridPhase::Prepared;
    return cohort;
}
void SoldierPreview::finishGridCohort(const std::vector<SoldierPreview*>& cohort){
    std::optional<uint32_t> last;
    for(auto* actor:cohort){
        demand(actor&&actor->impl->worldGridId&&actor->impl->sharedGridPhase==Impl::SharedGridPhase::Prepared,"Shared grid finish lacks its prepared actor");
        demand(!last||*last<*actor->impl->worldGridId,"Shared grid finish changed original ID order");last=actor->impl->worldGridId;
    }
    for(auto* actor:cohort){auto& i=*actor->impl;auto calls=i.routing.calls();calls.updateAI=i.gridAI;
        // Original flags and identity are read live after ALL culler changes,
        // including any mutations from preceding ordered AI notifications.
        i.schedule.notifyCollisionMovers(calls);
    }
    for(auto* actor:cohort){auto& i=*actor->impl;i.schedule.updateOtherMovers(i.routing.calls());i.sharedGridPhase=Impl::SharedGridPhase::Notified;}
}
void SoldierPreview::finishPlayerSimulation(uint32_t worldStamp,const std::function<void(float)>& vehicles){
    auto& i=*impl;demand(i.playerPhase==Impl::PlayerPhase::Integrated,"Independent collision requires completed player integration");
    if(!i.removed()){
        // Preview static scenery retains a private cache. Drain that cache but
        // use the supplied shared collision stamp; never advance world physics.
        i.reuse.reset();
        if(i.worldGridId){demand(i.sharedGridPhase==Impl::SharedGridPhase::Notified,"Player contacts preceded shared grid/AI drain");i.sharedGridPhase=Impl::SharedGridPhase::Idle;}
        else i.schedule.drain(i.gridCalls());
        i.stamp=worldStamp;
        SoldierFrameCalls calls;calls.objectContacts=[&](float dt){i.contacts(dt);if(vehicles)vehicles(dt);};
        calls.terrainContacts=[&](float){i.terrainContacts();};
        collideRootSoldierFrame(i.frame,i.parameters,worldStamp,calls);i.reuse.reset();
    }
    ++i.frames;i.playerPhase=Impl::PlayerPhase::Idle;
    if(const auto* armor=i.obstacles.armor();!i.damageMaterials&&armor&&armor->destroyed)
        i.stopped="Soldier killed; death animation and respawn are not implemented.";
    if(!std::isfinite(i.frame.physics.position.x)||!std::isfinite(i.frame.physics.position.y)||!std::isfinite(i.frame.physics.position.z))
        i.stopped="Nonfinite physics state; trial paused.";
}
bool SoldierPreview::playerSimulationPending()const{return impl->playerPhase!=Impl::PlayerPhase::Idle;}
bool SoldierPreview::canBeginPlayerSimulation()const{
    return !seated()&&!impl->waitingForFirstSpawn&&!impl->removed()&&impl->stopped.empty()&&impl->lookLimits&&impl->fixedHeading&&impl->swimmingEnabled&&!playerSimulationPending();
}
void SoldierPreview::releasePlayerSimulation(){
    demand(dead()&&impl->playerPhase!=Impl::PlayerPhase::Idle,"Only a dead controlled object may release its pending player phase");
    ++impl->frames;impl->playerPhase=Impl::PlayerPhase::Idle;
}
bool SoldierPreview::seated() const{return impl->soldier.parent!=nullptr;}
void SoldierPreview::rememberVehicleExit(ObjectNode& n){impl->exitWindow.remember(n);}
void SoldierPreview::rememberVehicleExit(ObjectNode& n,float lastCollisionHeight){
    rememberVehicleExit(n);
    if(impl->obstacles.armor())impl->lastCollisionHeight=lastCollisionHeight;
}
void SoldierPreview::advanceVehicleMessages(float seconds){impl->exitWindow.advance(seconds);}
void SoldierPreview::updateMountedLook(const SoldierPreviewInput& controls,const SoldierSeatLook& seat) {
    auto& i=*impl;
    if(!seated()||i.dead||i.removed()||!i.lookLimits||!i.lower||!i.upper)return;
    // 0xd74e4..0xd7520 reads both enabled axes as floats. Network AI input
    // and the boat's braking controller can supply intermediate magnitudes.
    demand(std::isfinite(controls.forward)&&std::isfinite(controls.strafe),"Nonfinite mounted movement input");
    const auto flags=i.lower->flags();
    float forward=controls.forward,strafe=controls.strafe,rawX=controls.mouseX;
    // 0xd7468..0xd74a8: LockFreeLook masks mouse X and strafe, not mouse Y.
    if(flags&4){rawX=0;strafe=0;}
    if(i.frame.support.flags&0x10)forward=strafe=0;
    const float x=sanitizeSoldierLookAxis(rawX),y=sanitizeSoldierLookAxis(controls.mouseY);
    const float fire=controls.fire?1.f:0.f,dt=1.f/i.parameters.simulationFps;
    AnimationInput input;input.set(3,forward);input.set(0,strafe);input.set(4,rawX);input.set(5,controls.mouseY);
    input.set(8,fire);input.set(23,controls.alternateFire?1.f:0.f);input.set(12,controls.walk?1.f:0.f);
    input.set(9,controls.jump?1.f:0.f);input.set(28,controls.prone?1.f:0.f);input.set(29,controls.crouch?1.f:0.f);
    // BFV's handlePlayerInput clears forward and strafe of every parented soldier (Linux 0x87c71d8..0x87c71f0).
    // BF1942 needs no such line: it scales them by the sitting animation's speed, which is zero. Without it a
    // Huey's rudder twisted its pilot's hips as if he were strafing on foot.
    if(i.definitions.vietnamSoldierPhysics)forward=strafe=0;
    if(!i.definitions.vietnamSoldierPhysics)i.motion.filterAnimationInput(input);
    i.frame.support.flags&=~0xfu;
    const auto limits=seat.limits(*i.lookLimits);const float head=seat.headLimit();
    // Mounted input skips the retained handheld recoil/fire path at0xd7a48,
    // and skips the unmounted stance/jump mask at0xd7c98/0xd7cb0.
    float turn=i.look.beforeTransitions(x,forward,strafe,fire,dt,i.parameters.simulationFps,limits,input,head);
    auto next=[&]{return i.random.next();};
    auto scales=i.lower->checkTransitions(input,next);i.upper->checkTransitions(input,next);
    demand(scales.has_value(),"Missing mounted animation movement scales");
    if(!i.definitions.vietnamSoldierPhysics||(flags&0x18)){forward*=(*scales)[0];strafe*=(*scales)[2];}
    turn*=(*scales)[1];
    // get/setTransformation choose LOCAL transform for a parented composite.
    auto relative=i.soldier.relativeTransform();
    auto basis=i.look.afterTransitions({relative.columns[0].xyz,relative.columns[1].xyz,relative.columns[2].xyz},
        turn,y,forward,strafe,fire,dt,i.parameters.simulationFps,limits,head);
    bool changed=false;
    for(unsigned c=0;c<3;++c){changed|=simd::any(relative.columns[c].xyz!=basis.columns[c]);relative.columns[c].xyz=basis.columns[c];}
    if(changed){i.soldier.relative=relative;i.soldier.updatePoseFlags(0x00500020);}
    i.motion.advance(forward,strafe);
    if(i.motion.forwardState>0)i.frame.support.flags|=1;else if(i.motion.forwardState<0)i.frame.support.flags|=2;
    if(i.motion.strafeState>0)i.frame.support.flags|=8;else if(i.motion.strafeState<0)i.frame.support.flags|=4;
}
void SoldierPreview::updateMountedNormal(float seconds){
    if(!seated()||(impl->soldier.flags&1)||impl->removed())return;
    impl->healthUpdate(seconds);
    if(!seated()||impl->removed())return; // Armor can synchronously force an exit.
    if(impl->cameras)impl->camera=advanceSoldierPoseCamera(impl->camera,impl->cameras->positions[impl->lower?soldierPose(impl->lower->flags()):0]);
    impl->projectileGeometryUpdate(seconds);
    impl->recovery.update(seconds,true);
}
void SoldierPreview::updateRetainedNormal(float seconds) {
    demand(dead(),"Retained normal update requires a dead soldier");
    demand(seconds==1.f/impl->parameters.simulationFps,"Retained soldier requires original simulation interval");
    if(removed()||(impl->soldier.flags&1))return;
    advanceVehicleMessages(seconds);
    if(seated())updateMountedNormal(seconds);else impl->deadNormal();
    ++impl->frames;
}
void SoldierPreview::integrateRetained() {
    demand(dead(),"Retained integration requires a dead soldier");
    if(removed()||seated())return;
    integrateRootSoldierFrame(impl->frame,impl->parameters);
}
void SoldierPreview::gatherRetainedContacts(const std::function<void(float)>& vehicles) {
    demand(dead(),"Retained gathering requires a dead soldier");
    auto& i=*impl;
    if(removed()||seated()||(i.soldier.flags&1)||!(i.soldier.flags&0x200))return;
    i.reuse.reset();
    if(i.worldGridId){demand(i.sharedGridPhase==Impl::SharedGridPhase::Notified,"Retained contacts preceded shared grid/AI drain");i.sharedGridPhase=Impl::SharedGridPhase::Idle;}
    else i.schedule.drain(i.gridCalls());
    ++i.stamp;
    if(!i.frame.sleeping()){
        i.frame.checkedStamp=i.stamp;i.contacts(1.f/i.parameters.simulationFps);
        if(vehicles)vehicles(1.f/i.parameters.simulationFps);
        i.terrainContacts();
    }
    i.reuse.reset();
}
void SoldierPreview::solveRetainedContacts() {
    demand(dead(),"Retained solving requires a dead soldier");
    if(removed()||seated())return;
    solveRootSoldierResponse(impl->frame,impl->parameters);
}
bool SoldierPreview::exitedVehicle(const ObjectNode& n) const{return impl->exitWindow.matches(n);}
void SoldierPreview::attachVehicleSeat(ObjectNode& seat,bool seatless) {
    auto& i=*impl;demand(!seated(),"Soldier is already seated");
    i.seatLaunch.reset();seat.appendChild(i.soldier);i.mountedCollisionGroups|=3;
    i.ladder={};i.parameters.gravityModifier=1;
    // PCO::enter 0x154c20 sets disabled1. updateFlags arguments are set,clear;
    // BCompositeObject 0x7fdb5c computes (flags | set) & ~clear.
    i.shakeTransform=matrix_identity_float4x4; // setUseSeat resets output, not ASM.
    if(seatless){
        if(i.lower)i.lower->setCurrent(i.definitions.find("Lb_Stand"));
        if(i.upper)i.setUpperState(i.definitions.find("Ub_StandAim"));
        i.soldier.flags|=1u;
    }
    refreshVehicleSeat();
}
void SoldierPreview::refreshVehicleSeat() {
    demand(seated(),"No attached soldier seat");impl->soldier.flags|=ObjectNode::poseDirty;
    impl->frame.physics.position=impl->soldier.worldPosition();
}
void SoldierPreview::detachVehicleSeat(M4 world,V3 speed) {
    auto& i=*impl;demand(seated(),"Soldier is not seated");
    i.shakeTransform=matrix_identity_float4x4;
    i.soldier.parent->removeChild(i.soldier);i.mountedCollisionGroups&=~3u;
    i.soldier.flags&=~1u;
    i.soldier.world=world;i.soldier.setPhysicsPosition(world.columns[3].xyz);
    i.frame.physics.position=i.soldier.worldPosition();i.frame.physics.velocity=speed;
    // SeatObject::exit calls setUseSeat(0, empty, empty): restore the unarmed
    // template's standing animation defaults, retaining original look state.
    if(i.lower)i.lower->setCurrent(i.definitions.find("Lb_Stand"));
    if(i.upper)i.setUpperState(i.definitions.find("Ub_StandAim"));
}
void SoldierPreview::leaveVehicleSeat(M4 world,V3 speed){
    detachVehicleSeat(world,speed);
    auto& i=*impl;
    ++i.ikClearSerial; // BFSoldier::enter0xcc924 after control returns to soldier.
    i.resetDefaultAnimations(); // Original enter0xcc92c, after clearAllIk.
}
void SoldierPreview::inheritVehicleExitVelocity(V3 speed){impl->frame.physics.velocity=speed;}
void SoldierPreview::resetServerVehicleExitPhysics(){
    // GameServer::exitVehicle calls resetPhysics on the restored soldier.
    // PhysicsNode::reset preserves the transform, sleep counter and immersion.
    // ResponsePhysics::reset preserves material, grip and flags.
    auto& f=impl->frame;
    const auto position=f.physics.position;
    f.physics={};f.physics.position=position;
    f.angularVelocity={0,0,0};f.angularAcceleration={0,0,0};
    auto& response=f.response;
    response.count=0;
    response.meanPoint=response.meanVelocity=response.meanNormal={0,0,0};
    response.surfaceSpeed=response.supportNormal={0,0,0};
    response.penetrationCorrection=response.normalVelocityCorrection={0,0,0};
}
void SoldierPreview::updateInput(double dt,const std::function<SoldierPreviewInput()>& sample) {
    demand(!impl->worldGridId,"Shared-grid soldier requires the independent cohort phases");
    demand(std::isfinite(dt)&&dt>=0&&bool(sample),"Invalid preview input clock");impl->elapsed+=dt;
    auto poll=impl->cadence.poll(impl->elapsed,[&]{return impl->elapsed;});
    for(unsigned i=0;i<serverSimulationFrames(poll.samples);++i)stepInput(sample());
    impl->visualUpdate(float(dt));impl->finishAnimationFrame();
}
simd::float4x4 SoldierPreview::cameraObjectWorld() const {
    demand(impl->lookLimits&&impl->cameras,"Full preview camera requires the look trial");
    return originalMatrixMultiply(impl->look.cameraRelative(impl->camera),impl->soldier.worldTransform());
}
simd::float4x4 SoldierPreview::cameraWorld() const {
    auto camera=cameraObjectWorld();
    // The cached matrix also contains the upper/lower ASM contribution. It
    // must not be gated by the separate explicit firearm instance.
    return originalMatrixMultiply(impl->shakeTransform,camera);
}
simd::float4x4 SoldierPreview::cameraInSoldier() const {
    demand(impl->lookLimits&&impl->cameras,"Full preview camera requires the look trial");
    return originalMatrixMultiply(impl->shakeTransform,impl->look.cameraRelative(impl->camera));
}
simd::float4x4 SoldierPreview::cameraWorldAfterMouse(float mouseX,float mouseY) const {
    auto camera=cameraWorld();auto& i=*impl;
    if((mouseX==0&&mouseY==0)||!i.lookLimits||!i.lower||i.dead)return camera;
    // Copies of the look and the body, run through the original step arithmetic.
    const auto after=[&](float x,float y){
        auto look=i.look;auto world=i.soldier.worldTransform();AnimationInput input;const float fps=i.parameters.simulationFps;
        float turn=look.beforeTransitions(sanitizeSoldierLookAxis(x),i.lookForward,i.lookStrafe,i.lookFire,1.0f/fps,fps,*i.lookLimits,input);
        turn*=i.definitions.states.at(i.lower->current).movement[1];
        const auto basis=look.afterTransitions({world.columns[0].xyz,world.columns[1].xyz,world.columns[2].xyz},
            turn,sanitizeSoldierLookAxis(y),i.lookForward,i.lookStrafe,i.lookFire,1.0f/fps,fps,*i.lookLimits);
        for(unsigned n=0;n<3;++n)world.columns[n].xyz=basis.columns[n];
        return originalMatrixMultiply(look.cameraRelative(i.camera),world);
    };
    const auto still=after(0,0),moved=after(mouseX,mouseY);
    return originalMatrixMultiply(originalMatrixMultiply(camera,originalRigidInverse(still)),moved);
}
const SoldierLook& SoldierPreview::look() const {return impl->look;}
SoldierRecoveryState& SoldierPreview::recoveryState(){return impl->recovery;}
const SoldierRecoveryState& SoldierPreview::recoveryState() const{return impl->recovery;}
void SoldierPreview::visualUpdate(float dt){impl->visualUpdate(dt);}
void SoldierPreview::forceVisualUpdate(float dt){impl->visualUpdate(dt,true);}
void SoldierPreview::configureProjectileGeometry(Vfs& assets,const SoldierVisualDefinition& definition,
    const std::function<const SkeletalPose&()>& visualPose){impl->configureProjectileGeometry(assets,definition,visualPose);}
const SoldierVisualDefinition* SoldierPreview::soldierTemplate()const{return impl->projectileDefinition?&*impl->projectileDefinition:nullptr;}
const SoldierSkeletonCollision* SoldierPreview::projectileGeometry() const{return impl->projectileShape.get();}
void SoldierPreview::finishAnimationFrame(){impl->finishAnimationFrame();}
void SoldierPreview::triggerCameraShake(const CameraShakeDefinition& definition){
    impl->cameraShake.trigger(definition);++impl->shakeCount;impl->shakeKick=shakeKick(definition);
}
size_t SoldierPreview::cameraShakeCount() const{return impl->shakeCount;}
float SoldierPreview::cameraShakeKick() const{return impl->shakeKick;}
void SoldierPreview::advanceCameraShake(float dt){
    auto& i=*impl;
    // BFSoldierTemplate::cameraShakeFactor is zero-initialized BSS; no mounted
    // base-game CON/INC overrides it. The generic composer accepts the scale
    // separately for a future full console/global-template settings producer.
    i.shakeTransform=soldierCameraShake(i.lower?&*i.lower:nullptr,i.cameraShake,
        i.upper?&*i.upper:nullptr,i.soldier.parent!=nullptr,dt,0);
}
M4 SoldierPreview::cameraShakeTransform() const{return impl->shakeTransform;}
const CameraShakeInstance& SoldierPreview::cameraShakeState() const{return impl->cameraShake;}
const AnimationInstance* SoldierPreview::lowerAnimation() const{return impl->lower?&*impl->lower:nullptr;}
const AnimationInstance* SoldierPreview::upperAnimation() const{return impl->upper?&*impl->upper:nullptr;}
const AnimationInstance* SoldierPreview::overlayAnimation() const{return impl->overlay&&impl->overlay->current!=0?&*impl->overlay:nullptr;}
void SoldierPreview::setFirstPersonAnimation(bool first){impl->setFirstPersonAnimation(first);}
bool SoldierPreview::firstPersonAnimation() const{return impl->firstPersonAnimation;}
void SoldierPreview::setAnimationRootVisible(bool visible){impl->animationRootVisible=visible;}
uint64_t SoldierPreview::visualResetSerial() const{return impl->visualResetSerial;}
uint64_t SoldierPreview::seatAnimationSerial() const{return impl->seatAnimationSerial;}
uint64_t SoldierPreview::ikClearSerial() const{return impl->ikClearSerial;}
bool SoldierPreview::pelvisAnimationDisabled() const{return impl->pelvisDisabled;}
void SoldierPreview::setSeatAnimation(uint32_t flags,const std::string& lower,const std::string& upper) {
    auto& i=*impl;if(!i.lower||i.definitions.find("Lb_SitInVehicle")<0)return; // Historical movement-only fixture.
    i.pelvisDisabled=flags&1;++i.seatAnimationSerial;i.shakeTransform=matrix_identity_float4x4;
    const int u=i.definitions.find(upper.empty()?"Ub_SitInVehicle":upper);
    const int l=i.definitions.find(lower.empty()?(flags&0x10?"Lb_StandInVehicle":"Lb_SitInVehicle"):lower);
    demand(u>=0&&l>=0,"Seat animation outside original loaded profile");
    if(upper.empty()||i.upper->current!=u)i.setUpperState(u);
    if(lower.empty()||i.lower->current!=l)i.lower->setCurrent(l);
}
void SoldierPreview::configureSpeechAnimations(const std::map<unsigned,int>& connections) {
    for(auto [symbol,id]:connections)demand(symbol<=255&&id>=0&&size_t(id)<impl->definitions.states.size(),"Invalid speech animation mapping");
    impl->speechConnections=connections;
}
void SoldierPreview::speakAnimation(int sign,const std::string& symbols) {
    auto& i=*impl;
    if(sign>=0&&sign<7) {
        const int first=i.definitions.find("HandSign_Freeze");if(first<0||!i.overlay)return;
        demand(size_t(first+sign)<i.definitions.states.size(),"Unresolved contiguous hand-sign states");i.overlay->setCurrent(first+sign);
    }
    for(unsigned char symbol:symbols)i.speechSymbols.push_back(int(int8_t(symbol)));
}
void SoldierPreview::observeFaceAnimation(const std::function<void(const std::string&,const AnimationRandom&)>& f){impl->faceAnimationObserver=f;impl->flushPendingFace();}
void SoldierPreview::resetDefaultAnimations(){impl->resetDefaultAnimations();}
void SoldierPreview::observeBodyVisual(const std::function<void(float,const AnimationRandom&)>& f){impl->bodyVisualObserver=f;}
void SoldierPreview::observeBoundVisual(const std::function<void(float,const AnimationRandom&)>& f){impl->boundVisualObserver=f;}
uint64_t SoldierPreview::visualFrames() const{return impl->visualFrames;}
void SoldierPreview::setActiveItemAnimation(const std::string& item,const std::string& raise) {
    impl->equippedItem=item;
    if(!raise.empty())setUpperWeaponAnimation(raise);
}
void SoldierPreview::setUpperWeaponAnimation(const std::string& state) {
    demand(impl->upper.has_value(),"Item animation requires an upper state instance");
    const int target=impl->definitions.find(state);
    // BFSoldier's string setter0xccde4..cce70 leaves the current state
    // unchanged when getStateId returns -1 (cce28..cce2c). An authored
    // item without its named raise state does not stop the world.
    if(target<0)return;
    // String setter 0xccde4 skips equal states unless its force argument is
    // true. This public adapter supplies the original default (false).
    if(target!=impl->upper->current)impl->setUpperState(target);
}
void SoldierPreview::triggerReloadAnimation() {
    auto& i=*impl;demand(i.lower&&i.upper,"Reload animation requires body states");
    const bool prone=i.lower->flags()&0x40;
    // 0xdaa54..daa84: third-person prone transition must have exact phase0.
    if(prone&&!i.firstPersonAnimation&&i.lower->phase!=0)return;
    const int target=i.definitions.find(prone?"Ub_LieReload":"Ub_StandReload");
    demand(target>=0,"Missing original reload animation proxy");
    i.setUpperState(target); // Message uses the forced string setter.
    i.look.swayPitch=i.look.swayYaw=0; // 0xdaaec..daaf0, not view pitch/yaw.
}
void SoldierPreview::setItemReady(bool ready){impl->itemReady=ready;}
const AnimationInstance* SoldierPreview::parachuteAnimation() const{return impl->canopy?&*impl->canopy:nullptr;}
bool SoldierPreview::parachuteOpen() const{return impl->frame.support.flags&0x10;}
bool SoldierPreview::openCarriedParachute(){
    if(!impl->parachute||dead()||seated()||parachuteOpen()||impl->frame.support.hasContact())return false;
    impl->setParachuting(true);return true;
}
void SoldierPreview::configureParachute(const std::string& source) {
    auto& i=*impl;demand(i.lower&&i.lookLimits&&i.swimmingEnabled&&i.definitions.find("Lb_ParachuteOpen")>=0&&
        i.definitions.find("OpenParachute")>=0,"Parachute requires the complete gameplay profile and camera");
    i.parachute=SoldierParachuteSettings::load(source);i.parameters.drag=i.parachute->normalDrag;
}
float SoldierPreview::footOffsetY()const{return collisionPoints().points().front().position.y;}
unsigned SoldierPreview::pose() const{return impl->lower?soldierPose(impl->lower->flags()):0;}
V3 SoldierPreview::cameraOffset() const{demand(impl->cameras.has_value(),"Preview pose cameras not supplied");return impl->camera;}
V3 SoldierPreview::aiPoseCameraPosition(int pose) const{
    demand(impl->cameras.has_value(),"Original pose camera requires authored Soldier template offsets");
    demand(pose>=1&&pose<=3,"Native guard: unknown original AI SoldierPose");
    return impl->cameras->positions[size_t(pose-1)];
}
size_t SoldierPreview::jumps() const{return impl->jumps;}
const RootSoldierFrame& SoldierPreview::state() const{return impl->frame;}
uint32_t SoldierPreview::frames() const{return impl->frames;}
size_t SoldierPreview::objectContacts() const{return impl->objects;}
size_t SoldierPreview::terrainContacts() const{return impl->land;}
bool SoldierPreview::responseIntersectsTerrain(V3& point)const{point=impl->terrainIntersectionPoint;return impl->terrainIntersection;}
size_t SoldierPreview::vehicleContacts() const{return impl->vehicles;}
RootSoldierFrame& SoldierPreview::collisionFrame(){return impl->frame;}
const SoldierCollisionPoints& SoldierPreview::collisionPoints() const{return impl->body;}
CollisionObjectState SoldierPreview::collisionState() const{return impl->source();}
void SoldierPreview::vehicleLadderContact(const std::shared_ptr<const SoldierLadderGeometry>& geometry,unsigned material){
    if(!impl->laddersEnabled)return;
    impl->ladder.collision(geometry.get(),material);
    if(geometry&&impl->ladder.target==geometry.get())impl->vehicleLadder=geometry;
}
float SoldierPreview::collisionMass() const{return impl->parameters.mass;}
uint32_t SoldierPreview::collisionStamp() const{return impl->stamp;}
void SoldierPreview::noteVehicleContacts(size_t n){impl->vehicles+=n;}
const std::string& SoldierPreview::stoppedReason() const{return impl->stopped;}
void SoldierPreview::configureHealth(const std::string& script,const DamageMaterials& m) {
    auto& i=*impl;demand(i.lower&&i.definitions.find("Lb_DieSlow")>=0,"Health requires gameplay animation profile");
    auto profile=SoldierObstacleProfile::load(script);profile.armor=loadSoldierArmor(script);i.obstacles.configure(profile);
    i.healthScript=script;i.damageMaterials=&m;i.lastCollisionHeight=i.soldier.worldPosition().y;
    // Armor::update sends its enabled water/periodic damage through the same
    // GameServer path as collisions, with a literal world-origin hit point.
    i.obstacles.armor()->beforePeriodicDamage=[&i]{i.prepareDamage({0,0,0});};
    i.obstacles.armor()->beforeDamage=[&i](float amount){
        const auto* armor=i.obstacles.armor();
        if(i.damageObserver&&armor->maxHitpoints>0)
            i.damageObserver(i.soldier,amount,i.damageWorldPoint,armor->maxHitpoints);
    };
    i.obstacles.armor()->afterDamage=[&i](float amount){i.damageContinuation(amount);};
}
void SoldierPreview::awaitInitialSpawn() {
    auto& i=*impl;demand(i.damageMaterials&&!seated(),"Initial spawn requires an unmounted health-enabled carrier");
    // GameServer::createPlayer owns only a free camera here. The existing
    // native world adapter keeps an inert carrier, excluded from all contacts,
    // sounds and damage. No kill, injury, corpse or death delay is generated.
    i.dead=true;i.waitingForFirstSpawn=true;i.obstacles.armor()->removed=true;i.sound.reset();
}
std::unique_ptr<SoldierPreview> SoldierPreview::respawnRetaining(M4 world,V3 inheritedVelocity) {
    auto& old=*impl;demand(old.damageMaterials,"Respawn requires configured health");
    const bool retain=old.dead&&!old.waitingForFirstSpawn&&!old.removed();
    auto next=std::make_shared<Impl>(old.terrain,old.scene,old.materials,old.parameters.mass,old.parachute?old.parachute->normalDrag:old.parameters.drag,V3(world.columns[3].xyz),
        &old.definitions,&*old.cameras,std::atan2(world.columns[2].x,world.columns[2].z),&*old.lookLimits,old.swimmingEnabled);
    next->random=old.random;
    next->damageObserver=old.damageObserver;
    next->sceneryContact=std::move(old.sceneryContact);
    next->visualFrames=old.visualFrames;
    next->handWeaponInputObserver=old.handWeaponInputObserver;
    next->weaponAnimationObserver=old.weaponAnimationObserver;
    next->weaponVisualObserver=old.weaponVisualObserver;
    next->faceAnimationObserver=old.faceAnimationObserver;
    next->bodyVisualObserver=old.bodyVisualObserver;next->boundVisualObserver=old.boundVisualObserver;
    next->speechConnections=old.speechConnections;
    next->visualResetSerial=old.visualResetSerial+1;next->seatAnimationSerial=old.seatAnimationSerial+1;
    next->ikClearSerial=old.ikClearSerial+1;
    next->parachute=old.parachute;
    if(old.projectileAssets)next->configureProjectileGeometry(*old.projectileAssets,*old.projectileDefinition,old.projectileVisualPose);
    auto script=old.healthScript;auto* materials=old.damageMaterials;auto observer=old.deathObserver;
    std::unique_ptr<SoldierPreview> retired;
    if(retain) {
        retired=std::unique_ptr<SoldierPreview>(new SoldierPreview(std::move(impl)));
        // Player input/control moves to the new object; old body/head observers
        // remain with their real clocks until the presentation owner rebinds.
        auto& prior=*retired->impl;prior.deathObserver={};prior.damageObserver={};prior.handWeaponInputObserver={};
        prior.weaponAnimationObserver={};prior.weaponVisualObserver={};
        prior.worldStep={};prior.vehicleContacts={};
    }else if(old.soldier.parent)old.soldier.parent->removeChild(old.soldier);
    impl=std::move(next);configureHealth(script,*materials);impl->deathObserver=std::move(observer);
    impl->soldier.world=world;impl->frame.physics.velocity=inheritedVelocity;
    return retired;
}
void SoldierPreview::finishRootSpawn(V3 position,V3 inheritedVelocity){
    auto& i=*impl;demand(i.frames==0&&!dead()&&!seated()&&!playerSimulationPending()&&healthEnabled(),"Final spawn transform requires a fresh configured root soldier");
    demand(simd::all(simd::isfinite(position))&&simd::all(simd::isfinite(inheritedVelocity)),"Nonfinite original spawn state");
    i.soldier.setPhysicsPosition(position);i.frame.physics.position=position;i.frame.physics.velocity=inheritedVelocity;
}
void SoldierPreview::finishParatrooperSpawn(){
    auto& i=*impl;
    demand(i.frames==0&&!dead()&&!seated()&&!playerSimulationPending()&&healthEnabled()&&i.parachute,
        "Paratrooper spawn requires a fresh configured root soldier");
    enterParatrooperSpawn();
}
void SoldierPreview::beginSeatLaunch(float acceleration,float burnSeconds,float openBy){
    auto& i=*impl;demand(!dead()&&!seated()&&i.parachute,"Ejection requires a live pilot with a parachute");
    i.seatLaunch=Impl::SeatLaunch{acceleration,burnSeconds,openBy};
    setPhysicsAwake();
}
void SoldierPreview::jumpOut(V3 velocity){
    auto& i=*impl;demand(!dead()&&!seated()&&i.parachute&&simd::all(simd::isfinite(velocity)),"A jump needs a living soldier with a parachute");
    i.frame.support.flags&=~0x10u;i.canopy.reset();i.parameters.drag=i.parachute->normalDrag;i.parameters.eagleCanopyTicks=0;
    i.lower->setCurrent(i.definitions.find("Lb_ParachuteFall"));i.setUpperState(i.definitions.find("Ub_ParachuteFall"));
    i.frame.physics.velocity=velocity;i.jumping=true;setPhysicsAwake();
}
void SoldierPreview::landed(){impl->jumping=false;}
void SoldierPreview::lookUp(float degrees){
    auto& i=*impl;if(i.lookLimits)i.look.pitch=std::clamp(degrees/2.5f,-std::fabs(i.lookLimits->down),std::fabs(i.lookLimits->up)); // its own units
}
bool SoldierPreview::jumping()const{return impl->jumping;}
bool SoldierPreview::falling()const{return impl->lower&&impl->lower->name()=="Lb_ParachuteFall"&&!parachuteOpen();}
V3 SoldierPreview::fallVelocity()const{return impl->frame.physics.velocity;}
void SoldierPreview::steerFall(simd::float2 wish,float share){
    auto& v=impl->frame.physics.velocity;if(dead()||seated()||(!falling()&&!parachuteOpen()))return;
    v.x+=(wish.x-v.x)*share;v.z+=(wish.y-v.z)*share;
}
void SoldierPreview::enterParatrooperSpawn(){
    auto& i=*impl;
    demand(!dead()&&!seated()&&i.parachute,"Paratrooper transfer requires the living root's parachute");
    // spawnPlayer 3f4138..418c and reSpawnPlayer 3f2e74..2eb8.
    i.frame.physics.velocity={0,-3,0};i.setParachuting(true);
}
void SoldierPreview::relocateLiving(const M4& pose){
    auto& i=*impl;demand(!dead()&&!seated(),"reSpawn pose requires the living root soldier");
    i.soldier.setRootAbsoluteTransformation(pose);i.frame.physics.position=pose.columns[3].xyz;
}
void SoldierPreview::restoreReplayRootPosition(V3 position){
    auto& i=*impl;demand(!i.soldier.parent,"A parented replay soldier inherits its vehicle transform");
    i.soldier.setPhysicsPosition(position);i.frame.physics.position=position;
}
void SoldierPreview::respawn(M4 world,V3 inheritedVelocity){respawnRetaining(world,inheritedVelocity);}
bool SoldierPreview::healthEnabled() const{return impl->damageMaterials!=nullptr;}
void SoldierPreview::markCreditedDeath(){impl->creditedDeath=true;}
unsigned SoldierPreview::deathScoreEvent()const{return impl->creditedDeath?5u:4u;}
bool SoldierPreview::dead() const{return impl->dead;}
bool SoldierPreview::removed() const{return impl->obstacles.armor()&&impl->obstacles.armor()->removed;}
void SoldierPreview::removeDestroyed(){demand(dead(),"Cannot remove a live soldier");impl->obstacles.armor()->removed=true;}
std::function<void()> SoldierPreview::requestObjectDestruction(){
    auto& i=*impl;demand(!seated()||(dead()&&removed()),"GameServer must release a live soldier's PCO before destruction");
    if(i.soldier.destroyed)return {};
    i.soldier.updateFlags(1);i.soldier.destroyed=true;
    i.obstacles.armor()->removed=true;
    std::weak_ptr<bool> life=i.destructionComplete;
    // BComposite::immediateDestroy0x7fbe40 unlinks an orphaned/replaced
    // attached corpse only when ObjectManager drains its deletion queue.
    auto* object=&i.soldier;
    return [life,object]{if(auto completed=life.lock()){
        if(object->parent)object->parent->removeChild(*object);
        *completed=true;
    }};
}
bool SoldierPreview::objectDestructionComplete()const{return *impl->destructionComplete;}
void SoldierPreview::damageAt(float amount,V3 point,const std::function<void()>& onDestroyed,bool fromCollision){
    demand(healthEnabled(),"Soldier health is not configured");
    auto* armor=impl->obstacles.armor();
    impl->prepareDamage(point);
    armor->damage(amount,fromCollision,onDestroyed);
}
void SoldierPreview::observeSceneryContact(std::function<void(uint64_t)> callback){impl->sceneryContact=std::move(callback);}
void SoldierPreview::observeObstacle(const std::function<void(uint64_t,M4)>& f){impl->obstacleObserver=f;}
void SoldierPreview::damage(float amount,bool collision){demand(healthEnabled(),"Soldier health is not configured");impl->prepareDamage({0,0,0});impl->obstacles.armor()->damage(amount,collision);}
void SoldierPreview::observeDamage(const std::function<void(const ObjectNode&,float,V3,float)>& f){impl->damageObserver=f;}
void SoldierPreview::configureEaglePlayer(std::function<void(bool)> playVoice){
    auto& i=*impl;
    auto* armor=i.obstacles.armor();
    demand(armor&&armor->maxHitpoints>0,"CE soldier requires an initialized health component");
    if(!i.eagleVoice){
        const float healthRatio=armor->hitpoints/armor->maxHitpoints;
        armor->maxHitpoints=armor->parameters.maxHitpoints=armor->parameters.hitpoints=100;
        armor->hitpoints=std::round(100*healthRatio);
    }
    i.eagleVoice=std::move(playVoice);
    // 4112a0 creates the Tetra at mass 20. The live controller overwrites
    // its constructor gravity with 1/4 world gravity at 413fa3..413faf.
    i.parameters.mass=20;
    i.parameters.gravity=-.11117316782474518f*.25f*.1f*36.4f*36.4f;
    armor->filterDamage=[&i](float amount){
        // 416fb7..416fec truncates the signed armor share before subtracting
        // it in full, including a hit which exhausts the vest.
        int loss=int(std::min(32767.f,amount));
        int absorbed=int(loss*i.vestAbsorption);
        i.vest-=absorbed;
        if(i.vest<0){i.vest=0;i.vestAbsorption=0;}
        return float(loss-absorbed);
    };
}
bool SoldierPreview::takeEagleArmor(unsigned points,float absorption){
    auto& i=*impl;
    if(!i.eagleVoice||dead()||i.vest>=int(points))return false;
    i.vest=int(points);i.vestAbsorption=absorption;return true;
}
unsigned SoldierPreview::eagleArmor()const{return impl->vest;}
float SoldierPreview::eagleVestAbsorption()const{return impl->vestAbsorption;}
bool SoldierPreview::hasEagleMovementInput()const{return impl->eagleWalking;}
unsigned SoldierPreview::eagleWaterOrFallPose()const{return impl->eagleWaterFall;}
double SoldierPreview::eagleDeathSeconds()const{return double(impl->frames-impl->eagleDeathFrame)/impl->parameters.simulationFps;}
void SoldierPreview::heal(float amount){
    demand(healthEnabled(),"Soldier health is not configured");if(impl->dead)return;
    auto* armor=impl->obstacles.armor();armor->heal(amount);
    // BFSoldier::handleDamage0xd3db0..d3df4: after negative damage,
    // healing feedback is suppressed when the resulting health equals max.
    if(amount>0&&armor->hitpoints!=armor->maxHitpoints)impl->updateSound(0,22);
}
void SoldierPreview::triggerRefillAmmoSound(){impl->updateSound(0,26);}
void SoldierPreview::setPhysicsAwake(){impl->frame.sleepiness=impl->parameters.framesBeforeSleep;}
void SoldierPreview::setPhysicsSleepiness(int value){impl->frame.sleepiness=value;}
void SoldierPreview::addExplosionAcceleration(V3 value,double time){impl->frame.physics.acceleration+=value;impl->frame.sleepiness=impl->parameters.framesBeforeSleep;impl->fallRequestTime=time;}
void SoldierPreview::observeDeath(const std::function<void()>& f){impl->deathObserver=f;}
void SoldierPreview::observeHandWeaponInput(const std::function<void(unsigned,bool)>& f){impl->handWeaponInputObserver=f;}
void SoldierPreview::observeWeaponAnimation(const std::function<void(const std::string&,const std::string&,const AnimationRandom&)>& f){impl->weaponAnimationObserver=f;}
void SoldierPreview::observeWeaponVisual(const std::function<void(const std::string&,float,const AnimationRandom&)>& f){impl->weaponVisualObserver=f;}
uint32_t SoldierPreview::nextAnimationRandom(){return impl->random.next();}
void SoldierPreview::rebindProjectileVisualPose(const std::function<const SkeletalPose&()>& pose){
    demand(bool(pose),"Missing retained soldier visual pose");impl->projectileVisualPose=pose;
}
void SoldierPreview::rebindSoundSink(const std::function<void(const SoldierSoundSelection&)>& sink){impl->soundSink=sink;}
void SoldierPreview::setWorldTime(double t){impl->worldTime=t;}
unsigned SoldierPreview::rawSoundTrigger() const{return impl->soundTrigger();}
void SoldierPreview::configureSounds(const SoldierSoundProfile& p,const std::function<void(const SoldierSoundSelection&)>& sink){impl->sound.emplace(p);impl->soundSink=sink;}
void SoldierPreview::collisionDamage(const ObjectContact& c,uint64_t other,std::optional<V3> speed,CollisionDamageSource source){impl->collisionDamage(c,other,speed,source);}
void SoldierPreview::landAfterCollision(V3 n){impl->landing(n);}
void SoldierPreview::configureObstacles(const std::string& script){impl->obstacles.configure(SoldierObstacleProfile::load(script));}
size_t SoldierPreview::obstacleContacts() const{return impl->obstacles.contacts;}
size_t SoldierPreview::obstacleDamageEvents() const{return impl->obstacles.damageEvents;}
const ArmorState* SoldierPreview::obstacleArmor() const{return impl->obstacles.armor();}
ArmorState* SoldierPreview::obstacleArmor(){return impl->obstacles.armor();}

}
