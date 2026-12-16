// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "player_construction.hpp"
#include <variant>
namespace bf {
class PlayerNetworkRegistration;
class FreeCameraNetworkable;
class RemoteManagerNetworkable;
class SimpleObjectNetworkable;
class PlayerControlNetworkable;
class VehiclePartNetworkable150;
class SoldierNetworkable151;
class ProjectileNetworkable143;
struct ObjectRotationalTemplate149;
class NetworkableInfo;
// Actual concrete INetworkable owners. Descriptors borrow these identities;
// they never manufacture another player/camera component or network-ID field.
class NetworkableReference {
    std::variant<PlayerConstruction*,FreeCameraNetworkable*,RemoteManagerNetworkable*,SimpleObjectNetworkable*,PlayerControlNetworkable*,VehiclePartNetworkable150*,SoldierNetworkable151*,ProjectileNetworkable143*> value_;
public:
    NetworkableReference(PlayerConstruction& value):value_(&value){}
    NetworkableReference(FreeCameraNetworkable& value):value_(&value){}
    NetworkableReference(RemoteManagerNetworkable& value):value_(&value){}
    NetworkableReference(SimpleObjectNetworkable& value):value_(&value){}
    NetworkableReference(PlayerControlNetworkable& value):value_(&value){}
    NetworkableReference(VehiclePartNetworkable150& value):value_(&value){}
    NetworkableReference(SoldierNetworkable151& value):value_(&value){}
    NetworkableReference(ProjectileNetworkable143& value):value_(&value){}
    ProjectileNetworkable143* projectile()const;
    SoldierNetworkable151* soldier()const;
    VehiclePartNetworkable150* vehiclePart()const;
    PlayerControlNetworkable* position()const;
    SimpleObjectNetworkable* simpleObject()const;
    const NetworkableInfo* info()const;
    PlayerConstruction* player()const;
    FreeCameraNetworkable* camera()const;
    RemoteManagerNetworkable* manager()const;
    uint16_t networkId()const;
    void publishNetworkId(uint16_t)const;
    uint32_t minimumBits()const;
    float priority()const;
    ObjectNode* associatedObject()const;
};
struct ObjectNetworkPco {
    ObjectNode* object=nullptr; // normalized actual interface owner
    std::function<int32_t()> id;
};
struct ObjectNetworkRegistrationServices {
    std::function<uint32_t(ObjectNode&)> templateId,templateClass;
    std::function<ObjectNode*(ObjectNode&)> queryObject,child;
    std::function<std::optional<ObjectNetworkPco>(ObjectNode&)> queryPco;
    // Null is proven absent raw+68; other component classes remain guarded
    // until their concrete native owners are recovered, never aliased here.
    std::function<FreeCameraNetworkable*(ObjectNode&)> component;
    std::function<SimpleObjectNetworkable*(ObjectNode&)> simpleComponent;
    std::function<const void*(ObjectNode&)> templateIdentity;
    std::function<PlayerControlNetworkable*(ObjectNode&)> positionComponent;
    std::function<VehiclePartNetworkable150*(ObjectNode&)> vehiclePartComponent;
    std::function<const ObjectRotationalTemplate149*(ObjectNode&)> rotationalTemplate;
    std::function<SoldierNetworkable151*(ObjectNode&)> soldierComponent;
    std::function<ProjectileNetworkable143*(ObjectNode&)> projectileComponent;
};
class PlayerNetworkDescriptor {
    friend class PlayerNetworkRegistration;
    std::optional<int32_t> controlObjectId_; // +00; unwritten for BFPlayer.
    std::optional<uint16_t> id_; // +04; set by addDescriptor.
    std::optional<uint32_t> field08_;
    std::vector<std::vector<NetworkableReference>> properties_; // +0c
    std::optional<bool> owned_; // +18; false during descriptor publication.
    std::optional<uint32_t> minimumBits_; // +1c
public:
    const auto& properties()const{return properties_;}
    PlayerConstruction& root()const;
    const NetworkableReference& rootNetworkable()const;
    std::optional<int32_t> controlObjectId()const{return controlObjectId_;}
    std::optional<uint16_t> id()const{return id_;}
    std::optional<uint32_t> field08()const{return field08_;}
    std::optional<bool> owned()const{return owned_;}
    std::optional<uint32_t> minimumBits()const{return minimumBits_;}
};
// Borrowed view of an already-created actual ClientConnection. Neither this
// view nor the map constructs its sockets/streams/GhostManager. Accessors must
// read the actual source at each original phase; no cached empty-client claim.
struct PlayerNetworkClientView {
    const void* source=nullptr;
    std::function<uint8_t()> activeFlag; // ClientConnection+8.
};
class PlayerNetworkServerClients {
    // Original GameServer constructor makes its +118 map empty; key is uchar
    // (getClient truncates int to a byte), with anchor at+11c/begin at+120.
    std::map<uint8_t,PlayerNetworkClientView> clients_;
public:
    // Native association of a proven existing entry, not original connection
    // creation/registration. Supplied source and views must outlive this owner.
    void attachExisting(int32_t,const PlayerNetworkClientView&);
    size_t size()const{return clients_.size();}
    void addStaticGhost(PlayerNetworkDescriptor&);
    void addScopableGhost(PlayerNetworkDescriptor&);
    // Original createObjectOnAllClients recipient gates. An actual recipient
    // reaches the unimplemented ClientConnection sendCreateObject boundary.
    void publishCreatedObject(bool onlyActive);
    void publishCreatedPlayer(PlayerConstruction&);
    void publishVehicleEntry(uint8_t playerId,uint16_t objectNetworkId);
    void publishVehicleExit(uint8_t playerId,bool deadExit);
    void publishPlayerReSpawn(uint8_t playerId);
};
struct PlayerNetworkGameBinding {
    // Required live Game-global presence. Only when true does original query
    // IGameServer; an actual non-server Game may return null from that query.
    std::function<bool()> gamePresent;
    std::function<PlayerNetworkServerClients*()> queryServer;
};
enum class PlayerNetworkDiagnostic {duplicateRequestedId,zeroAssignedId,duplicateDescriptor};
struct PlayerNetworkDiagnosticEntry {PlayerNetworkDiagnostic kind;uint16_t id;};
// One NetworkManager owner shared by players and actual admitted object
// networkables. Unrecovered component classes/active clients remain explicit.
class PlayerNetworkRegistration {
    uint16_t nextId_=0x201,field12_=1;
    uint32_t interpolation_=100,extrapolation_=1200,prediction_=1;
    bool dumpStats_=false;
    uint8_t movingObjectFlag_=0; // NetworkManager+0x51, set by BFSoldierNetworkable on mask 0x200.
    std::map<uint16_t,ObjectNode*> objects_;
    std::map<uint16_t,PlayerNetworkDescriptor*> descriptors_; // +14
    std::map<uint16_t,PlayerNetworkDescriptor*> static_; // +20
    std::map<uint16_t,PlayerNetworkDescriptor*> scopable_; // +2c
    std::vector<std::unique_ptr<PlayerNetworkDescriptor>> owned_;
    std::vector<PlayerNetworkDiagnosticEntry> diagnostics_;
    using PropertyLayout=std::vector<std::vector<uint32_t>>;
    std::map<uint32_t,bool> templateUsage_; // +38, not cleared by clear().
    std::map<int32_t,std::vector<PropertyLayout>> layouts_; // +54
    void addDescriptor(PlayerNetworkDescriptor&,uint16_t,const PlayerNetworkGameBinding&,
        const ObjectNetworkRegistrationServices* objects=nullptr);
    uint16_t analyseObject(ObjectNode&,uint16_t,const PlayerNetworkGameBinding&,const ObjectNetworkRegistrationServices&);
public:
    PlayerNetworkRegistration()=default;
    PlayerNetworkRegistration(const PlayerNetworkRegistration&)=delete;
    uint16_t nextId()const{return nextId_;}
    uint16_t field12()const{return field12_;}
    uint32_t interpolationTime()const{return interpolation_;}
    uint32_t extrapolationTime()const{return extrapolation_;}
    void setPredictionTimes(uint32_t interpolation,uint32_t extrapolation){
        interpolation_=interpolation;extrapolation_=extrapolation;
    }
    uint32_t predictionMode()const{return prediction_;}
    bool dumpStats()const{return dumpStats_;}
    uint8_t& movingObjectFlag(){return movingObjectFlag_;}
    // Exact assignId phase: zero increments the ushort counter without a
    // free-ID scan. Duplicate explicit ID reports zero; caller still proceeds.
    uint16_t assignId(uint16_t requested);
    int32_t regressNetworkableIds();
    uint16_t addPlayerNetworkable(PlayerConstruction&,const PlayerNetworkGameBinding&);
    uint16_t addNetworkable(PlayerConstruction&,uint16_t requested,const PlayerNetworkGameBinding&);
    uint16_t addNetworkable(RemoteManagerNetworkable&,uint16_t requested,const PlayerNetworkGameBinding&);
    uint16_t addNetworkable(FreeCameraNetworkable&,uint16_t requested,const PlayerNetworkGameBinding&,
        const ObjectNetworkRegistrationServices&);
    uint16_t addObject(ObjectNode&,uint16_t requested,const PlayerNetworkGameBinding&,
        const ObjectNetworkRegistrationServices&);
    // Original clear resets four maps and counters, not the player's own ID,
    // interpolation/extrapolation settings, or retained descriptor allocations.
    void clear();
    void removeClientObject(ObjectNode&,const ObjectNetworkRegistrationServices&);
    void removeClientNetworkable(uint16_t id);
    const auto& objects()const{return objects_;}
    const auto& descriptors()const{return descriptors_;}
    const auto& scopableDescriptors()const{return scopable_;}
    const auto& staticDescriptors()const{return static_;}
    const auto& retainedDescriptors()const{return owned_;}
    const auto& diagnostics()const{return diagnostics_;}
    const auto& templateUsage()const{return templateUsage_;}
    const auto& objectLayouts()const{return layouts_;}
};
}
