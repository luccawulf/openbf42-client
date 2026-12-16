// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "network_content_objects136.hpp"
#include "object_network_components143.hpp"
#include "player_network_registration.hpp"
#include "network_startup.hpp"
#include "weapon_selection.hpp"
#include "remote_soldier_ladder178.hpp"
namespace bf {
class PlayerRenderView;
struct HudView;
struct CandidateReuse;
struct MovingVehicleContactPass;
struct RemoteInfantryView;
struct RemoteFlightPose175;
struct Terrain;
struct ObjectContact;
// Live received objects use the same native template constructors and the
// same level managers as precache. This factory does not create a local server.
class RemoteActorWorld143 {
    friend class RemoteAircraftPrediction175;
    friend class RemoteGroundVehiclePrediction175;
    friend class RemoteSeaVehiclePrediction175;
    net::NetworkContentRuntime132& runtime_;
    CollisionTraversalContext& traversal_;
    std::function<simd::float3()> managerCameraPosition_;
    std::function<std::function<float()>()> renderView_;
    ContactMaterial vehicleContactMaterial(uint32_t id)const;
    void gatherObservedVehicleContacts(ObjectNode& peer,const ObjectSimpleOwner136&,ObjectNode* sleepingDriver);
    ObjectResponseRegistry* responses_;
    ObjectWorldRegistry* world_;
    ObjectPcoRegistry143* pcos_;
    std::function<std::pair<float,simd::float3>(float,float)> dropTerrain_;
    std::function<double()> exactTime_;
    std::function<uint8_t()> framesBeforeSleep_;
    std::function<float()> waterLevel_;
    float simulationFps_;
    void presentVehicleSoldierContact(ObjectNode& soldier,ObjectNode& other,const ObjectContact&);
    ObjectIdentityRegistry* soldierIdentities_=nullptr;
    RemoteLadderSelection178 ladder_;
    std::function<ObjectSimpleOwner136*(ObjectNode&)> placedCollisionOwner_;
    GridSegmentSortState dropSort_;
    void returnKitContents(ObjectNode& soldier,ObjectNode& kit);
    void detachItem(ObjectNode& parent,ObjectNode& item);
    void attachItem(ObjectNode& parent,ObjectNode& item);
    void selectItem(ObjectNode&,int,bool forced,bool replay=false);
    void selectBestLoadedWeapon(ObjectNode&);
    void updateSoldierVisibleSets(ObjectNode&);
    void updateThirdPersonSoldier(ObjectNode&,float);
    void updateSoldierVisual(ObjectNode&,float);
    void updateMountedHands(ObjectNode&,const ObjectAnimatedTemplate150&);
    void updateHeldModel(ObjectNode&,const SkeletalPose&,float);
    bool useResourceTool(ObjectNode&,const ObjectTemplateDeclaration&);
    bool enableHandItem(ObjectNode&,bool);
    ObjectNetworkComponents143 components_;
    std::unique_ptr<net::NetworkContentObjectResources136> resources_;
    std::vector<ObjectNode*> roots_;
    void resetTree(ObjectNode&);
public:
    std::function<void(ObjectNode&,int,PlayerConstruction&)> personalCameraMessage;
    RemoteActorWorld143(net::NetworkContentRuntime132&,net::NetworkTextureLoading&,
        net::NetworkGeometryResources133&,net::NetworkContentObjectServices136,
        const ObjectFreeCameraNetworkServices&);
    ~RemoteActorWorld143();
    std::function<void(ObjectNode&,uint16_t,bool)> scoutMarker;
    std::function<void(const ObjectContact&)> vehicleSoldierImpact;
    float vehicleSoldierImpactRange=std::numeric_limits<float>::infinity();
    ObjectNode& create(const net::ServerCreateObjectEvent&);
    ObjectResponseRegistration* response(ObjectNode&)const;
    ObjectNetworkRegistrationServices registration();
    SimpleObjectNetworkable* component(ObjectNode&)const;
    ProjectileNetworkable143* projectile(ObjectNode& object)const{return components_.projectile(object);}
    SoldierNetworkable151* soldier(ObjectNode& object)const{return components_.soldier(object);}
    VehiclePartNetworkable150* vehiclePart(ObjectNode& object)const{return components_.vehiclePart(object);}
    PlayerControlNetworkable* positionComponent(ObjectNode& object)const{return components_.position(object);}
    ObjectPcoConstruction143* directPlayerControl(ObjectNode&)const;
    const ObjectPcoRegistry143* registeredPlayerControls()const{return pcos_;}
    const ObjectSoldierLife151* soldierLife(ObjectNode&)const;
    uint64_t geometryRevision()const{return resources_->geometryRevision();}
    ObjectSimpleOwner136* owner(ObjectNode& object)const{return resources_->simpleOwner(object);}
    ObjectNode* child(ObjectNode& object){return object.child(traversal_);}
    void updateControlledObject(ObjectNode&,ObjectNode* occupant,float seconds,bool replayTurrets=false);
    void separatePlayerPhysics(ObjectNode&,bool);
    void soldierView(ObjectNode&,bool);
    std::array<float,3> applyInfantryAnimationInput(ObjectNode&,const AiPlayerInput&,float seconds,bool correctionReplay=false,float lookScale=1);
    WeaponSelection weaponSelection;
    void applyNumberedWeaponInput(ObjectNode&,const AiPlayerInput&,bool replay);
    void predictInfantryWeapon(ObjectNode&,const AiPlayerInput&,uint32_t,const simd::float4x4* cameraWorld,const PlayerRenderView*,bool localHuman=true);
    void advanceInfantryWeapon(ObjectNode&,uint32_t,const simd::float4x4* cameraWorld,float seconds,bool localHuman=true);
    void predictStationWeapons(ObjectNode&,const AiPlayerInput&,uint32_t,bool replicatedTriggers=false);
    void startWeaponEffects(ObjectNode&);
    void advanceStationWeapon(ObjectNode& weapon,float seconds);
    struct GroundInput {
        uint32_t priorPoseFlags=0;
        float jumpAction=0;
        std::optional<simd::float3> ladderForward;
        bool leftLadder=false;
        float lookScale=1;
    };
    GroundInput prepareLadderInput(ObjectNode&,const Terrain*,AiPlayerInput&,const RemoteLadderPose178* recorded=nullptr);
    void contactLadder(ObjectNode& soldier,const ObjectSimpleOwner136& target,uint32_t material);
    std::shared_ptr<const RemoteLadderHistory178> captureLadder(ObjectSimpleOwner136&)const;
    void restoreLadder(ObjectSimpleOwner136&,const RemoteLadderHistory178*);
    void clearLocalLadder();
    void updateInfantryDeviation(ObjectNode&,const AiPlayerInput&,GroundInput);
    GroundInput groundInput(ObjectNode&,const AiPlayerInput&,std::optional<uint32_t> priorFlags={})const;
    bool advanceGroundInfantry(ObjectNode&,const Terrain&,const AiPlayerInput&,GroundInput,const std::array<float,3>& scales,
        const std::function<ObjectSimpleOwner136*(ObjectNode&)>& placedOwner,bool presentContacts,
        const std::function<void()>& updateSoldier,bool networkPosition=false,const RemoteFlightPose175* exitAircraft=nullptr);
    void clearTemporaryCamera(ObjectNode&);
    std::function<void()> stationViewMode(ObjectNode&,int,bool,ObjectNode* retainedSoldier=nullptr);
    simd::float4x4 stationCameraTransform(ObjectNode&,const simd::float4x4& base,const simd::float4x4& cockpit,float seconds,
        const std::function<simd::float4x4(ObjectNode&)>& displayed={})const;
    void soldierEntry(ObjectNode&,PlayerConstruction&);
    void mountStationObject(ObjectNode& station,ObjectNode& previous);
    void updateWorldVisuals(float seconds);
    simd::float3 physicsWind()const{return runtime_.physicsWind();}
    void updateAircraftParts(float,ObjectNode* separatelySimulated=nullptr);
    void updateLandingGear(ObjectNode&,ObjectSimpleOwner136&,float);
    void bindPlacedCollisionOwner(std::function<ObjectSimpleOwner136*(ObjectNode&)> owner){placedCollisionOwner_=std::move(owner);}
    ObjectSimpleOwner136* groundCollisionOwner(ObjectNode&)const;
    enum class VehicleContactPass {Normal,Replay,ObservedSpring,ObservedHull,ObservedDriver};
    bool gatherGroundScenery(ObjectNode&,const ObjectSimpleOwner136&,VehicleResponse&,const VehicleRootPhysics&,
        const std::function<ContactMaterial(uint32_t)>&,CandidateReuse* candidates=nullptr,std::optional<int>* springMaterial=nullptr,VehicleContactPass mode=VehicleContactPass::Normal,ObjectNode* controlledRecipient=nullptr,MovingVehicleContactPass* pass=nullptr);
    void updateVehicleSprings(float,ObjectNode* separatelySimulated=nullptr);
    void updateVehicleSpring(ObjectNode&,const ObjectSimpleOwner136&,float,VehicleRootPhysics*);
    bool solveControlledVehicleContacts(ObjectNode& root,const std::vector<ObjectNode*>&,const Terrain&,bool replay,MovingVehicleContactPass* pass=nullptr);
    void solveVehicleWheels(const Terrain*,ObjectNode* separatelySimulated=nullptr,bool driverContactTick=false);
    bool solveGroundVehicleContact(ObjectNode&,const ObjectSimpleOwner136&,const Terrain*,VehicleRootPhysics*,CandidateReuse* candidates=nullptr,std::optional<int>* springMaterial=nullptr,VehicleContactPass mode=VehicleContactPass::Normal,MovingVehicleContactPass* pass=nullptr,const VehicleResponse* observedHull=nullptr);
    void sampleStationMotion(ObjectNode&,const AiPlayerInput&,bool replay,float seconds);
    void sampleStationCamera(PlayerConstruction&,const AiPlayerInput&,float,const net::ServerGameRulesEvent*);
    void sampleVehicleSounds(PlayerConstruction* local,uint32_t componentClass);
    void dismountStationObject(ObjectNode& station,ObjectNode& previous);
    void setStationOccupiedLod(ObjectNode& station,bool occupied);
    void setStationSonar(ObjectNode& station,bool active);
    std::function<ObjectNode*()> localSonarListener;
    void updateSonar(ObjectNode&,float);
    void pickupKit(ObjectNode& soldier,ObjectNode& kit);
    void dropKit(ObjectNode& soldier);
    void releaseDestroyedInventory(ObjectNode&);
    bool infantryHud(ObjectNode&,HudView&)const;
    void soldierControlMessage(ObjectNode&,int,PlayerConstruction&);
    const ObjectTemplateDeclaration* definitionFor(ObjectNode&)const;
    RemoteInfantryView updateInfantryView(ObjectNode& soldier,const simd::float4x4& cameraRelative,float seconds);
    enum class Traversal {Runtime,Render,AllLodLevels};
    void visit(const std::function<void(ObjectNode&,const ObjectSimpleOwner136&)>&,Traversal=Traversal::Runtime, const RenderLodFrame* frame=nullptr)const;
    float soldierLodDistance(simd::float3 position)const;
    void exteriorStationLod(ObjectNode&,RenderLodFrame&)const;
    void advanceProjectileMessages(float);
    void requestDestroy(ObjectNode&);
    bool immediateDestroy(ObjectNode&);
    void destroyObjects();
    void discardReleasedOwners();
};
}
