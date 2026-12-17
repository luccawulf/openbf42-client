// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_royale_orders.hpp"
#include "ai_bot_construction.hpp"
#include "ai_live_information.hpp"
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
bool royaleSendBot(AiBotMainOwner& bot,const AiStrategicOrderSources& orders,V3 place,float radius,
        const std::function<float()>& uniform){
    demand(orders.liveInformation&&uniform,"A Battle Royale order needs the match's bots");
    const auto* equipment=orders.liveInformation(bot.currentEquipment);
    if(!equipment)return false;
    AiOrderStrategicObject there; // no strategic area behind it: reaching the place ends the order
    there.landingZoneUser=[](int){return false;};
    there.position=[place](int){return AiSpawnPosition{place.x,place.z};};
    there.orderPosition=[place](int,int){return AiSpawnPosition{place.x,place.z};};
    there.radius=[radius](int){return radius;};
    there.randomPosition=[place,radius,&uniform](int,float share){
        const float angle=uniform()*6.2831853f,out=std::sqrt(uniform())*radius*share;
        return AiSpawnPosition{place.x+std::cos(angle)*out,place.z+std::sin(angle)*out};
    };
    auto ground=orders.ground;
    ground.currentEquipment=[&]{return orders.liveInformation(bot.currentEquipment);};
    const std::vector<const AiOrderStrategicObject*> route{&there};
    auto order=originalAiGroundStrategicOrder(there,1,route,ground);
    if(order.kind==AiStrategicOrderKind::RequiresNonMobileOrder)
        bot.waypoints.replace(originalAiFixedStrategicOrder(there,1,route,ground.terrainHeight));
    else if(order.kind==AiStrategicOrderKind::RequiresAirOrder)
        bot.waypoints.replace(originalAiAirStrategicOrder(there,1,route,ground.terrainHeight));
    else{
        demand(bool(order.waypoints),"A Battle Royale order lost its waypoints");
        bot.waypoints.replace(std::move(order.waypoints));
    }
    return true;
}
}
