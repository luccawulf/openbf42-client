// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <simd/simd.h>
#include <array>
#include <functional>
#include <vector>
namespace bf {
// Where Battle Royale's loot may lie: places inside buildings, on any floor, that one can walk to from outside through
// a door, over stairs or up a ladder. Knows nothing but shapes.
struct RoyaleHouse {
    std::vector<std::array<simd::float3,3>> triangles; // everything solid here, in world coordinates
    struct Box {simd::float3 low={0,0,0},high={0,0,0};};
    Box box;                  // of the building itself; the triangles may be its neighbours' too
    std::vector<Box> ladders;
};
struct RoyaleRoom {
    simd::float3 at={0,0,0};  // on the floor
    float up=0;               // how far that is over the ground outside, or under it
};
// spacing: the least distance between two places of one floor.
std::vector<RoyaleRoom> royaleRooms(const RoyaleHouse&,const std::function<float(float,float)>& ground,float spacing=2.5f);
}
