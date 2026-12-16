// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "player_construction.hpp"
#include "object_graph.hpp"
#include <bitset>
namespace bf {
namespace net {class NetworkBitReader;}
class NetworkableInfo;
// The shared NetworkableBase pools use the existing game-lifetime size source.
// Native backing preserves block sizing, first-free/reuse and chained capacity;
// it does not expose host pointers as original 32-bit serialized addresses.
class PlayerControlNetworkable;
class SimpleObjectNetworkable;
class ProjectileNetworkable143;
class FreeCameraNetworkMemory {
    struct Impl;std::unique_ptr<Impl> impl_;
    friend class FreeCameraNetworkable;
    friend class PlayerControlNetworkable;
    friend class SimpleObjectNetworkable;
    friend class ProjectileNetworkable143;
    friend class SoldierNetworkable151;
    friend class EngineNetworkable150;
    friend class SpringNetworkable151;
    friend class FirearmNetworkable151;
    friend class ItemNetworkable237;
    friend class ControlPointNetworkable;
    friend class ObjectiveNetworkable161;
    friend class RotationalNetworkable150;
    friend class ItemNetworkable161;
    uint8_t* allocateUpdate(size_t);
    void releaseUpdate(uint8_t*);
    uint8_t* allocateObject(size_t size);
    void releaseObject(uint8_t*,bool);
public:
    explicit FreeCameraNetworkMemory(const PlayerNetworkMemoryState&);
    ~FreeCameraNetworkMemory();
    FreeCameraNetworkMemory(const FreeCameraNetworkMemory&)=delete;
    uint32_t currentBlockSize()const;
    size_t objectBlockSize()const;
    size_t objectCapacityPerChunk()const;
    size_t objectAllocations()const;
    size_t updateAllocations()const;
    size_t objectChunks()const;
    size_t updateChunks()const;
};
template<size_t Stride> class ObjectNetworkBaselineStorage {
    friend class FreeCameraNetworkable;
    friend class SimpleObjectNetworkable;
    friend class ProjectileNetworkable143;
    friend class SoldierNetworkable151;
    uint8_t* bytes_=nullptr; // Actual borrowed update-pool allocation.
    explicit ObjectNetworkBaselineStorage(uint8_t* bytes):bytes_(bytes){};
    std::bitset<16*Stride> written_;
    void put(size_t,size_t,uint32_t,size_t=4);
    void putFloat(size_t,size_t,float);
    void copySample(size_t to,size_t from);
public:
    static constexpr size_t count=16,stride=Stride;
    bool written(size_t index,size_t offset,size_t width=1)const;
    uint32_t read(size_t index,size_t offset,size_t width=4)const;
    float readFloat(size_t index,size_t offset)const;
    size_t writtenBytes()const{return written_.count();}
    const void* storageIdentity()const{return bytes_;}
};
using FreeCameraBaselineStorage=ObjectNetworkBaselineStorage<0x38>;
using SimpleObjectBaselineStorage=ObjectNetworkBaselineStorage<0x90>;
using ProjectileBaselineStorage143=ObjectNetworkBaselineStorage<0x48>;
struct ObjectNetworkableBaseState {
    uint16_t networkId=0; // +4
    const NetworkableInfo* info=nullptr; // +8
    uint8_t field0c=1;
    float priority=1.f; // +10
    uint8_t field14=1;
    bool objectInterfacePublished=false; // +18 points to self+34 after init.
    uint8_t pooledRelease=0,field1d=1;
    std::optional<uint32_t> field20; // Original constructor leaves this unwritten.
    uint32_t field24=0,baselineIndex=0,field2c=0;
    std::optional<uint32_t> field30;
    int32_t ownerPlayerId=-1; // +38
    uint8_t field40=0;
    int32_t field44=-1;
};
// Exact inlined BaseQuaternion::fromMat path in FreeCameraNetworkable::init.
// Unlike a renderer's convenience conversion, unordered/invalid input is not
// clamped or normalized and operation order retains original float rounding.
simd::float4 originalFreeCameraNetworkQuaternion(const simd::float4x4&);
using FreeCameraNetworkState=ObjectNetworkableBaseState;
class FreeCameraNetworkable {
    struct Impl;std::unique_ptr<Impl> impl_;
    void destroy();
public:
    static constexpr uint32_t classId=0x985a;
    explicit FreeCameraNetworkable(FreeCameraNetworkMemory&);
    ~FreeCameraNetworkable();
    FreeCameraNetworkable(const FreeCameraNetworkable&)=delete;
    bool initialize(ObjectNode&,const std::function<int32_t()>& actualField170,
        const std::function<uint8_t()>& actualEnableFreeCamera);
    bool supportsInterface(uint32_t)const;
    bool alive()const;
    uint32_t referenceCount()const;
    uint32_t addRef();
    uint32_t release();
    ObjectNode* object()const;
    int32_t& ownerPlayerId();
    int32_t ownerPlayerId()const;
    uint16_t networkId()const;
    void publishNetworkId(uint16_t);
    uint32_t minimumNetworkBitSize()const{return 0;}
    const NetworkableInfo* info()const;
    void setInfo(const NetworkableInfo*);
    float priority()const;
    void setPriority(float);
    void setCreateObjectFlag(uint8_t); // Server createObjectOnAllClients raw+14.
    void setGhostActive(bool); // Original raw+0c, distinct from construction byte.
    const FreeCameraNetworkState& state()const;
    const FreeCameraBaselineStorage* baseline()const;
    // Original setNetUpdate/predict over this component's existing 16 samples.
    // Timestamp and prediction clock are milliseconds, as supplied by the
    // original GhostManager/NetworkManager, not local wall-clock seconds.
    void receiveNetworkUpdate(net::NetworkBitReader&,const std::array<float,3>& compressionOrigin,
        float timestampMilliseconds,bool initial,
        const std::function<void(int32_t)>& writeField170,
        const std::function<void(bool)>& writeEnableFreeCamera);
    void predictNetwork(float timeMilliseconds,uint32_t interpolationMilliseconds,
        uint32_t extrapolationMilliseconds);
};
std::unique_ptr<FreeCameraNetworkable> originalCreateFreeCameraNetworkable(
    uint32_t interfaceId,const void* outer,FreeCameraNetworkMemory&);
}
