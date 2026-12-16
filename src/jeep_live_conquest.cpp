// SPDX-License-Identifier: GPL-3.0-or-later
#include "jeep_live.hpp"
#include "conquest_feedback.hpp"
#include "conquest_object.hpp"
namespace bf {
int JeepLiveWorld::serverGameStatus() const {
    if(hostedCollisionWorld)return hostedCollisionWorld->serverGameStatus();
    if(pregameRemaining)return 3;
    return conquest&&!conquest->playing()?2:1;
}
void JeepLiveWorld::configureConquest(ConquestCatalog catalog,bool networkMode,std::optional<float> startDelay) {
    demand(lifecycle,"Conquest requires the original soldier spawn catalog first");
    demand(ticks==0&&!conquest,"Conquest must be configured once before simulation");
    if(startDelay)demand(std::isfinite(*startDelay),"Invalid hosted game start delay");
    pregameRemaining=startDelay;
    conquest=std::make_unique<ConquestState>(std::move(catalog));
    conquestWorldTime=0;conquestNetworkMode=networkMode;conquestSpawners.clear();
    for(const auto& point:conquest->catalog().points){
        auto object=std::make_unique<ConquestFlagObject>(vehicleCatalog,point,point.team);
        collisions.addInitialStatic(object->graph());conquestObjects.push_back(std::move(object));
    }
    for(const auto& placement:conquest->catalog().modePlacements){
        const auto model=vehicleCatalog.controlPoints.find(placement.name);
        if(model==vehicleCatalog.controlPoints.end()||model->second.model.nodes.front().type!="flagbase")continue;
        auto object=std::make_unique<ConquestFlagObject>(vehicleCatalog,placement.name,
            placementTransform(placement.position,placement.rotation),0);
        collisions.addInitialStatic(object->graph());conquestObjects.push_back(std::move(object));
    }
    applyConquestControl(conquest->initialControlEvents());
}
std::vector<ConquestPlayer> JeepLiveWorld::conquestPlayers(SoldierPreview& soldier) {
    // Original capture iterates BFPlayers, not root objects. Occupants of
    // distinct positions are distinct players; an empty vehicle adds none.
    std::vector<ConquestPlayer> out;
    for(const auto& owner:playerOwners_.records()){
        if(!owner->bot)out.push_back({player.id,player.team,player.alive,controlledObjectWorld(soldier).columns[3].xyz});
        else if(independentRootPlayerActive(owner->player.id))out.push_back({owner->player.id,owner->player.team,owner->player.alive,
            owner->soldier()?owner->soldier()->state().object.worldPosition():V3{0,0,0}});
    }
    if(appendHostedConquestPlayers)appendHostedConquestPlayers(out);
    return out;
}
void JeepLiveWorld::applyConquestControl(const std::vector<ConquestControlEvent>& events) {
    for(const auto& event:events) {
        const auto& definition=conquest->catalog().points.at(event.point);
        conquestObjects.at(event.point)->selectTeam(event.team);
        // ControlPoint::update0xe2d60..e2d8c awards Attack (1), not the
        // separately weighted flag-capture event (0), to each admitted player.
        if(playerScored)for(int id:event.captureScorePlayers)
            playerScored(id,event.team,1);
        for(const auto& assignment:conquestGroupAssignments(definition,event)) {
            spawns.assignControlPointGroup(assignment.group,assignment.team);
        }
        if(event.binding!=ConquestBindingChange::None&&definition.objectSpawnerGroup!=-1) {
            const bool active=event.binding==ConquestBindingChange::Enable;
            conquestSpawners[definition.objectSpawnerGroup]={event.team,active};
            if(conquestSpawnerChanged)conquestSpawnerChanged(definition.objectSpawnerGroup,event.team,active);
        }
        if(conquestControlChanged)conquestControlChanged(definition,event);
    }
}
void JeepLiveWorld::advanceConquestFrame(float seconds) {
    if(!conquest||!currentSoldier)return;
    applyConquestControl(conquest->advanceFrame(seconds,conquestPlayers(*currentSoldier)));
}
void JeepLiveWorld::advanceConquestTickets(SoldierPreview& soldier,float seconds) {
    if(!conquest)return;
    // GameServer::gameStatusPreGame decrements once after simulation, then
    // publishes the remaining time to every BFPlayer, including on transition.
    if(pregameRemaining){
        const float remaining=std::max(0.f,*pregameRemaining-seconds);
        for(const auto& owner:playerOwners_.records())owner->player.remaining=remaining;
        if(hostedPregameCountdown)hostedPregameCountdown(remaining);
        if(remaining==0)pregameRemaining.reset();
        else pregameRemaining=remaining;
        return;
    }
    // gameStatusFirstEndGame runs on the next game-logic dispatch after the
    // winning playing tick; world/player phases precede that dispatch.
    if(!conquest->playing()){
        if(!conquestWorldCleared)clearConquestWorld(soldier);
        else if(conquestNetworkMode){
            // gameStatusEndGame 0x3f9ed4..0x3f9f38, 0x3fa288. Compare
            // before subtracting the tick. The next map is loaded outside
            // the simulation call so the current world stays alive here.
            if(endRoundRemaining<0)endRoundRotationDue=true;
            else endRoundRemaining-=seconds;
        }
        return;
    }
    std::vector<ConquestSpawnGroupInput> groups;groups.reserve(spawns.groups.size());
    for(const auto& [id,group]:spawns.groups)
        groups.push_back({group.team,uint32_t(group.points.size()),group.teamCanChange});
    // gameStatusPlaying adds the float simulation delta to its double world
    // clock before ticket/time-limit decisions. Do not use wall/render time.
    conquestWorldTime+=double(seconds);
    if(updateMapCollectibles)updateMapCollectibles(soldier,conquestWorldTime);
    conquest->advanceTickets(seconds,conquestWorldTime,conquestAvailability(groups,conquestPlayers(soldier)));
}
void JeepLiveWorld::clearConquestWorld(SoldierPreview& soldier) {
    demand(conquest&&!conquest->playing(),"clearWorld requires an ended round");
    // GameServer::clearWorld 0x3fefc4. killPlayer(false) clears alive and
    // transfers control; status2/5 explicitly bypass its soldier damage path.
    // Do not manufacture a damage death/attacker or kill credit here.
    if(player.alive){
        dropSoldierKit(driving());respawnClock.killed(player);
        if(playerScored)playerScored(player.id,player.team,4);
        soldier.setFirstPersonAnimation(false);
        if(driving()&&player.returnVehicleId!=UINT32_MAX)exitGuidedControl(localPlayerOwner(),false);
        if(driving())clearOccupiedSeat();
    }
    const auto camera=spawns.preSpawnCameras.find(std::clamp(player.team,1,2));
    demand(camera!=spawns.preSpawnCameras.end(),"Round-end authored before-spawn camera missing");
    deathCamera.preSpawn(camera->second);message.clear();
    for(const auto& owner:playerOwners_.records())if(owner->bot&&independentRootPlayerActive(owner->player.id)&&owner->player.alive){
        killedIndependentPlayer(owner->player.id);
        if(auto* object=owner->controlledObject())object->setRootAbsoluteTransformation(placementTransform(V3{0,0,0},V3{0,0,0}));
    }
    if(hostedRoundPlayers)hostedRoundPlayers();
    // The first map is getPcoMap, not every world root. The retained native
    // PCO population consists of placed vehicle roots and soldier roots.
    for(size_t i=0;i<bodies.size();++i)retireSpawnerVehicle(i);
    for(auto* actor:allSoldiers())destroySoldierObject(*actor);
    // The later registered-object pass separately removes Kit roots. General
    // template flag0x80 producers remain outside this retained class slice.
    clearRoundKits();conquestWorldCleared=true;
}
void JeepLiveWorld::conquestPlayerDied() {
    if(conquest)conquest->playerDied(player.team,false,conquestNetworkMode);
}
std::array<bool,3> JeepLiveWorld::conquestMapBlinkRequests(bool spawnInterface) const {
    if(!conquest||conquest->catalog().captureTheFlag)return {};
    std::vector<ConquestSpawnGroupInput> groups;
    for(const auto& [id,group]:spawns.groups)groups.push_back({group.team,uint32_t(group.points.size()),group.teamCanChange});
    std::vector<ConquestPlayer> players;
    for(const auto& owner:playerOwners_.records())if(!owner->bot||independentRootPlayerActive(owner->player.id))
        players.push_back({owner->player.id,owner->player.team,owner->player.alive,{0,0,0}});
    if(appendHostedConquestPlayers)appendHostedConquestPlayers(players);
    return conquestMapTicketBlink(*conquest,players,groups,spawnInterface);
}
}
