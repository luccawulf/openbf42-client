// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <memory>
namespace bf {
struct AiPlayerInput;
struct ObjectNode;
struct Terrain;
class RemoteActorWorld143;
// Local occupied hull physics and contact history for numbered correction replay.
class RemoteSeaVehiclePrediction175 {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    RemoteSeaVehiclePrediction175();
    ~RemoteSeaVehiclePrediction175();
    void clear();
    void beforeInput(RemoteActorWorld143&,ObjectNode&,uint32_t sequence);
    ObjectNode* retainedRoot()const;
    ObjectNode* pendingRoot()const;
    bool finish(RemoteActorWorld143&,const Terrain&,bool replay=false);
    bool restore(RemoteActorWorld143&,ObjectNode&,uint32_t confirmed);
    void retainConfirmation(RemoteActorWorld143&,ObjectNode&,uint32_t confirmed);
    bool advance(RemoteActorWorld143&,ObjectNode&,const Terrain&,const AiPlayerInput&,float seconds,uint32_t sequence,bool deferCollision=false);
};
}
