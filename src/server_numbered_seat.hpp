// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_player_input.hpp"
#include "vehicle_entry.hpp"
namespace bf {
// GameServer::toggleEntryPoint compares double world time with the float stored on BFPlayer.
inline bool originalServerVehicleToggleReady(double worldTime,float lastToggle){return !(worldTime-double(lastToggle)<1.);}

// checkPlayerTriggers, vehicle branch 0x3f6d34. BFPlayer and the actual
// occupied PCO's root registration are established by the caller.
inline const VehiclePosition* originalServerSeatForNumberedKey(unsigned channel,const VehiclePosition& current,
        const std::vector<VehiclePosition>& positions,const std::function<bool(size_t)>& occupied){
    if(channel<14||channel>22)return nullptr;
    const int id=int(channel)-14;
    if(id==current.id||!current.permits(id))return nullptr;
    const auto seat=std::find_if(positions.begin(),positions.end(),[&](const auto& p){return p.id==id;});
    if(seat==positions.end()||occupied(seat->owner))return nullptr;
    return &*seat;
}
inline const VehiclePosition* originalServerBotSeatTarget(const AiPlayerInput& input,const VehiclePosition& current,
        const std::vector<VehiclePosition>& positions,const std::function<bool(size_t)>& occupied){
    for(unsigned channel=14;channel<=22;++channel)
        if(input.test(channel))return originalServerSeatForNumberedKey(channel,current,positions,occupied);
    return nullptr;
}
// Both server calls use the actual player, exit(false), enter(target,false,false).
// The original ignores the result of exit before entering. Validate all
// reached services before this operation mutates the player's cooldown.
inline void originalServerSwitchBotSeat(const VehiclePosition& target,float& lastVehicleToggle,
        const std::function<void()>& exitCurrent,const std::function<void(const VehiclePosition&)>& enterTarget){
    demand(exitCurrent&&enterTarget,"Bot seat switch requires both original server exit and entry services");
    lastVehicleToggle=0;
    exitCurrent();
    lastVehicleToggle=0;
    enterTarget(target);
}
}
