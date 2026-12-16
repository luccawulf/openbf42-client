// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_player_identity.hpp"
#include "player_ownership.hpp"
#include "player_control_transition.hpp"
#include "player_weapon_statistics.hpp"
#include <bitset>
namespace bf {
class PlayerRenderView;
class PlayerConstruction;
namespace net { class NetworkBitReader; }
struct PlayerNetworkReceiveServices {
    std::function<const PlayerConstruction*()> localPlayer;
    std::function<double()> worldTime;
    // Resolve the actual selected Camera before any baseline/live state is
    // changed. The returned operation is ICameraObject::setViewMode(mode,0,flag).
    std::function<std::function<void()>(ObjectNode&,int,bool)> cameraMode;
};
struct PlayerReplicatedState {
    std::array<uint32_t,8> scoreCounters{}; // Original +b0..cc, in wire order.
    int32_t score=0;
    uint32_t ping=0;
    bool callForMedic=false;
    double callForMedicTime=-1;
    uint8_t field14c=0; // BFPlayer mask bit 2, carries the opposing flag in CTF.
    bool primaryFireHeld=false,alternateFireHeld=false;
    float outsideWorldElapsed=0; // BFPlayer +0x190, server-owned whole seconds on a network client.
    std::array<uint32_t,3> valuesF8{};
};
// Original shared NetworkableBase global initializer. Pool creation itself is
// separate; BFPlayer's 0x1d4 allocation uses the heap for this actual size100.
struct PlayerNetworkMemoryState {uint32_t blockSize=100;};
struct PlayerConstructionServices {const PlayerNetworkMemoryState* memory=nullptr;};
struct PlayerNetworkConstructionState {
    uint16_t networkId=0; // +0c
    const void* field10=nullptr;
    uint8_t field14=1;
    float priority=-1; // +18: base ctor1, BFPlayer ctor's final write -1.
    uint8_t field1c=1;
    uint32_t field20=0;
    uint8_t field24=0,field25=1;
    std::optional<uint32_t> field28; // Original constructor does not write it.
    uint32_t field2c=0,baselineIndex=0,field34=0;
    std::optional<uint32_t> field38;
};
// Only bytes written by original init/receive may be read. This is owned baseline
// storage, not the transport encoding or an invented all-zero snapshot.
class PlayerBaselineStorage {
    friend class PlayerConstruction;
    std::array<uint8_t,0x580> bytes_{};
    std::bitset<0x580> written_;
    void put(size_t index,size_t offset,uint32_t value,size_t width);
    void copySlot(size_t destination,size_t source);
public:
    static constexpr size_t count=16,stride=0x58;
    bool written(size_t index,size_t offset,size_t width=1)const;
    uint32_t read(size_t index,size_t offset,size_t width)const;
    size_t writtenBytes()const{return written_.count();}
};
class PlayerConstruction {
    struct State;
    std::unique_ptr<State> state_;
    std::optional<RespawnPlayer> pendingLifecycle_;
    std::optional<int> pendingKit_=0;
    std::unique_ptr<PlayerBaselineStorage> baseline_;
    // Construct the single action owner after basic state, destroy it before
    // baseline storage, matching BFPlayer's explicit resource order.
    AiPlayerIdentity identity_;
    SoldierPlayerOwner* native_=nullptr;
    bool aiSetterSeen_=false;
    RespawnPlayer& lifecycle();
    const RespawnPlayer& lifecycle()const;
public:
    static constexpr uint32_t classId=0xc3ea;
    // IDs are verified against original IID constants in the implementation.
    explicit PlayerConstruction(const PlayerConstructionServices&);
    ~PlayerConstruction();
    PlayerConstruction(const PlayerConstruction&)=delete;
    AiPlayerIdentity& identity(){return identity_;}
    const AiPlayerIdentity& identity()const{return identity_;}
    const PlayerNetworkConstructionState& networkState()const;
    // NetworkManager addDescriptor's exact halfword publication (+0c).
    void publishNetworkId(uint16_t);
    uint32_t minimumNetworkBitSize()const;
    bool ghostActive()const;
    void setGhostActive(bool);
    void validateNetworkUpdate(net::NetworkBitReader&,const PlayerNetworkReceiveServices&)const;
    void receiveNetworkUpdate(net::NetworkBitReader&,float timeMilliseconds,bool initial,
        const PlayerNetworkReceiveServices&);
    PlayerReplicatedState replicatedState()const;
    void setWeaponStatistic(PlayerWeaponStatistic,uint32_t templateId,uint16_t count);
    const std::map<uint32_t,uint16_t>& weaponStatistics(PlayerWeaponStatistic)const;
    const PlayerBaselineStorage* baseline()const{return baseline_.get();}
    // Original ctor invokes init through vtable+68 before its final writes.
    // Explicit re-init remains limited to pre-camera native materialization.
    bool initializeNetworkBaseline();
    bool supportsInterface(uint32_t interfaceId)const;
    uint32_t referenceCount()const;
    uint32_t updateFrequency()const;
    bool isAi()const;
    bool isRemote()const;
    bool isConnected()const;
    double connectedTime()const;
    // Borrowed original +74 publication. Caller owns the actual view lifetime.
    PlayerRenderView* renderView()const;
    void setRenderView(PlayerRenderView*);
    void setIsAi(bool);
    void setIsRemote(bool);
    void setNetworkField19c(float);
    float networkField19c()const;
    void setConnected(bool,const std::function<double()>& actualClock);
    // Original setTeam writes/reset-group before its actual local-player query.
    void setTeam(int,const std::function<const PlayerConstruction*()>& localPlayer,
        const std::function<void()>& checkLanguageSoundDirectory={});
    int team()const;
    void setSpawnGroup(int);
    int spawnGroup()const;
    void setKitNetworkId(uint16_t value);
    int kitNetworkId()const;
    void setKit(int);
    int kit()const;
    bool alive()const;
    void setAlive(bool);
    const std::string& spawnTemplateName()const;
    void setSpawnTemplateName(std::string);
    float respawnRemaining()const;
    // Exact server writes may use this single lifecycle carrier. Once bound,
    // this returns the actual native owner's record, never a second copy.
    RespawnPlayer& respawnState(){return lifecycle();}
    SoldierPlayerOwner* nativeOwner()const{return native_;}
    // Delayed until actual isAI setter and assigned identity exist. Native
    // representation has immutable bot/presentation ownership derived here.
    SoldierPlayerOwner& materialize(SoldierPlayerOwners&,AiPlayerIdentityBindings&);
    // Diagnostic of original unwritten fields, excluding native pointer bits.
    bool hasEstablishedDefaultCamera()const;
    PlayerControlState& controlState();
    const PlayerControlState& controlState()const;
};
// Concrete BFPlayer factory, not ClassManager lookup. Non-null outer returns
// null before construction; unsupported IID destroys the new owner and returns
// null. ClassManager chooses this factory only for its registered class ID.
std::unique_ptr<PlayerConstruction> originalCreateBfPlayerConstruction(
    uint32_t interfaceId,const void* outer,const PlayerConstructionServices&);
}
