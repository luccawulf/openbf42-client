// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstddef>
#include <map>
#include <list>
#include <optional>
#include <unordered_map>
#include <vector>
namespace bf {
struct ObjectNode;
struct ObjectTemplateDeclaration;
// Native storage for the retail IObject pointer and +0x48 ID field. The owner
// retains this record and object; the registry never owns/destroys either.
struct ObjectIdentityEntry {
    ObjectNode* object=nullptr;
    uint32_t id=0;
};
// ObjectManager::getNewID, including the PPC 32-bit wrap. This is NOT an
// Information handle, player index, network ID or generation allocator.
uint32_t originalNextObjectId(uint32_t& lastAllocated) noexcept;

// The recovered identity/registered-object/refresh-queue portion of the ONE
// world ObjectManager. All base object constructors must share this instance.
// Grid membership maps, name/update maps, cullers and destruction remain separate.
class ObjectIdentityRegistry {
public:
    ObjectIdentityRegistry()=default;
    ObjectIdentityRegistry(const ObjectIdentityRegistry&)=delete;
    ObjectIdentityRegistry& operator=(const ObjectIdentityRegistry&)=delete;
    uint32_t getNewID() noexcept;
    // Only the final identity portion of BObject construction: base fields and
    // manager binding have already been established, derived construction/init
    // have NOT happened. Publishes entry.id before registering the object.
    void constructIdentity(ObjectIdentityEntry&);
    void registerObject(const ObjectIdentityEntry&);
    // Retail does this after its base updateFlags clear, before the original
    // removeAlwaysVisibleObject (a no-op in this build) and remaining teardown.
    // Every matching queued pointer becomes null, then map.erase(entry.id).
    void unregisterObject(const ObjectIdentityEntry&);
    void refreshGridObject(ObjectNode&);
    const std::map<uint32_t,ObjectNode*>& allRegisteredObjects() const noexcept;
    // Native convenience over getAllRegisteredObjects, not grid lookup. Missing
    // IDs return null without insertion; collision/noncollision grids differ.
    ObjectNode* registeredObject(uint32_t) const noexcept;
    // Return the first matching entry in unsigned ID order, including ID zero.
    std::optional<uint32_t> registeredId(const ObjectNode&) const noexcept;
    void addObjectToPrecache(const ObjectTemplateDeclaration*);
    uint8_t addObjectSpawner(const ObjectIdentityEntry&);
    void removeObjectSpawner(const ObjectIdentityEntry&);
    void addSupplyDepot(const ObjectIdentityEntry&);
    std::size_t addControlPoint(const ObjectIdentityEntry&);
    void addFlag(const ObjectIdentityEntry&);
    const std::vector<uint32_t>& flagIds()const noexcept{return flagIds_;}
    const std::vector<uint32_t>& controlPointIds()const noexcept{return controlPointIds_;}
    void removeSupplyDepot(const ObjectIdentityEntry&);
    const std::map<uint32_t,ObjectNode*>& supplyDepots()const noexcept{return supplyDepots_;}
    const std::map<uint32_t,ObjectNode*>& objectSpawners()const noexcept{return spawners_;}
    const std::list<const ObjectTemplateDeclaration*>& objectsToPrecache()const{return precache_;}
    // The real manager queue permits duplicates and null tombstones. A shared
    // grid owner drains this live queue in insertion order and clears it only
    // after optimization; it must not invent a separate per-actor queue.
    std::vector<ObjectNode*>& queuedGridObjects() noexcept;
    uint32_t lastAllocated() const noexcept;
    // Only the identity-counter tail of deleteAllRegisteredObjects. The caller
    // must already finish actual destruction and all original culler/map clears.
    // The native guard rejects live registrations/queued objects. Null queue
    // slots remain, as in retail; this is not a general clear-world substitute.
    void resetIdsAfterWorldDeletion();
private:
    uint32_t lastAllocated_=0;
    std::map<uint32_t,ObjectNode*> registered_;
    std::unordered_multimap<const ObjectNode*,uint32_t> idsByObject_;
    void eraseReverse(const ObjectNode*,uint32_t) noexcept;
    std::map<uint32_t,ObjectNode*> spawners_; // ObjectManager +0x104
    std::map<uint32_t,ObjectNode*> supplyDepots_; // ObjectManager +0x110
    std::vector<ObjectNode*> queued_;
    std::list<const ObjectTemplateDeclaration*> precache_;
    std::vector<uint32_t> controlPointIds_; // ObjectManager +0xec, insertion order.
    std::vector<uint32_t> flagIds_; // +0xf8. IDs let the client skip released flags safely.
};
}
