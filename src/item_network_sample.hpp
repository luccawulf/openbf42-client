// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
namespace bf {
// dice.ref2.world.Networkable.Item (class 0x985d), the network state of a plain
// Item, which CTF flags keep (Flag 0x552ff0 inherits Item::initNetworkableComp
// 0x54ddc0). Layout of one 0x30-byte history entry in BF1942.exe 1.61.
struct ItemNetworkSample {
    float time=0;
    std::array<float,3> position{};         // +0x04
    std::array<float,4> quaternion{0,0,0,1}; // +0x10, kept from the object
    int32_t owner=-1;                        // +0x20, the carrying player's id (Item interface +0x14)
    int32_t value=0;                         // +0x24, Item interface +0x1c, kept only
    bool enabled=true;                       // +0x28, Item interface +0x24/+0x28
    int32_t team=-1;                         // +0x2c, Object +0xe0 (setTeam)
};
static_assert(sizeof(ItemNetworkSample)==0x30);
// ItemNetworkable receive 0x55da80: a 5-bit mask, then the marked fields as raw
// 32-bit values (position as three floats, 0x583180) and one bool.
template<class Reader> unsigned readItemNetworkSample(Reader& bits,ItemNetworkSample& sample){
    const unsigned mask=bits.readUnsigned(5);
    if(mask&1)for(auto& axis:sample.position){const uint32_t raw=bits.readUnsigned(32);std::memcpy(&axis,&raw,sizeof axis);}
    if(mask&2)sample.owner=int32_t(bits.readUnsigned(32));
    if(mask&4)sample.value=int32_t(bits.readUnsigned(32));
    if(mask&8)sample.enabled=bits.readBool();
    if(mask&16)sample.team=int32_t(bits.readUnsigned(32));
    return mask;
}
// A carried item follows its carrier on this client only. When an update frees
// it without a position, the server never moved it (a captured flag goes back to
// its pole), so it belongs at its last networked position again.
inline bool itemReleasedWithoutPosition(unsigned mask,int32_t previousOwner,int32_t owner){
    return (mask&2)&&previousOwner>=0&&owner<0&&!(mask&1);
}
inline bool itemNetworkPositionValid(const ItemNetworkSample& sample){
    for(float axis:sample.position)if(!std::isfinite(axis))return false;
    return true;
}
}
