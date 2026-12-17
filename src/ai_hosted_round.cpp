// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_hosted_round.hpp"
#include "ai_hosted_round_setup.hpp"
#include "front_skirmish.hpp"
#include "ai_infantry_fire_internal.hpp"
#include <iostream>

namespace bf {
struct AiHostedRound::Impl {
    static constexpr bool audited=false;
    JeepLiveWorld& local;
    const unsigned requestedBots;
    uint32_t& spawnRandomState;
    const uint32_t uniformSeed;
    std::array<uint32_t,2> display;
    const float* vehicleFieldOfView;
    const std::optional<FrontMatchSettings> matchSettings;
    std::vector<PlayerConstruction*> bots;
    std::function<VehicleDynamics*(size_t)> placement;
    ServerSoldierActors* actors=nullptr;
    AiHostedBotLives* lives=nullptr;
    AiRadioRuntime* radio=nullptr;
    AiMainClock* clock=nullptr;
    std::optional<AiRadioRecipients> radioRecipients;
    JeepLiveWorld* serverWeapons=nullptr;
    unsigned frames=0;
    std::set<std::pair<std::string,std::string>> reportedPlans;
    std::function<Observation(size_t)> observation;
    std::function<SetupObservation()> setupObservation;
    std::function<bool(size_t,size_t,size_t)> auditEntry;
    std::function<AiBotMainOwner&(size_t)> controller;
    std::function<bool(size_t)> auditExit;
    std::function<void(size_t)> auditTransfer;
    std::function<bool(size_t,V3,float,int)> sendBot;
    std::function<bool(float,float)> walkable;
    std::function<void()> simulate;
    std::function<void(const ConquestControlEvent&)> changeControl;
    // Last member: the server services must be released while their host exists.
    AiHostedLifetime lifetime;

    Impl(Vfs& assets,const std::filesystem::path& path,const Terrain& terrain,const VehicleModels& placements,
            ConquestState& conquest,JeepLiveWorld& world,std::array<uint32_t,2> dimensions,unsigned count,uint32_t& spawnState,uint32_t seed,const float* vehicleFov,const FrontMatchSettings* match)
        :local(world),requestedBots(count),spawnRandomState(spawnState),uniformSeed(seed),display(dimensions),vehicleFieldOfView(vehicleFov),
         matchSettings(match?std::optional<FrontMatchSettings>(*match):std::nullopt),
         lifetime(openAiHostedRound(*this,assets,path,terrain,placements,conquest)){
        demand(display[0]&&display[1],"Hosted RenderView requires the current display mode");
        try{lifetime.initialize();}
        catch(...){unbindLocalWorld();throw;}
    }
    void unbindLocalWorld(){
        local.hostedDamagePlayers.clear();
        local.hostedCollisionTime={};
        local.hostedSpawnPoll={};
        local.hostedPregameCountdown={};
        local.hostedVehicleCreated={};
        local.hostedGuidedEnter={};local.hostedGuidedExit={};local.hostedGuidedKill={};
        local.hostedVehicleRemovalPhase={};
        local.hostedVehicleRequest={};
        local.hostedRoundPlayers={};
    }
    ~Impl(){unbindLocalWorld();}
    bool moving() const{return true;}
    bool admitVehicle(const VehicleModel&) const{return true;}
    auto displayDimensions() const{return display;}
    AiPerformanceCounter performance() const{return nativeAiPerformanceCounter();}
    auto makePlacements(Vfs&,const VehicleModels& v,const Terrain& terrain){
        return std::make_unique<AiServerPlacedSpawnWorld>(v,terrain,local);
    }
    void ready(auto& s){
        clock=&s.clock;
        setupObservation=[&s]{return SetupObservation{s.actualSettings.turn.botSkill,
            s.main.actionState().systemQuotient,s.server.maximumPlayers(),s.teamRatios,s.levelScript,
            {s.hostLevel.conquestCatalog().settings.ticketLossPerMinute[1],s.hostLevel.conquestCatalog().settings.ticketLossPerMinute[2]}};};
        actors=&s.actorWorld.actors;
        lives=&s.lives;
        radio=s.capacity.radio();
        radioRecipients.emplace(s.runtime,s.aiWorld.informationWorld);
        for(auto* record:s.registered){
            auto& owner=record->lifecycle().player();
            radioRecipients->bindPlayer(record->bot().id(),owner);
            bots.push_back(s.manager.findId(owner.player.id));
        }
        for(auto* record:s.registered){
            record->bot().decisions().reportDeferredPlan=[this](const std::string& name,const char* reason){
                if(reportedPlans.emplace(name,reason).second)
                    std::cerr<<"Wake co-op deferred "<<name<<" at update "<<frames<<". "<<reason<<std::endl;
            };
        }
        placement=[&s,this](size_t i){return s.placed.dynamics(local.dynamics(i).graph);};
        auto humanTargets=[this]{
            auto targets=local.retainedSoldiers();
            if(auto* actor=local.localPlayerOwner().soldier();actor&&!actor->removed())targets.push_back(actor);
            return targets;
        };
        local.hostedVehicleRequest=[&s](SoldierPlayerOwner& requester,SoldierPlayerOwner& occupant){
            // BotManager 718c68..718d08: actual AI, equal teams, registered
            // player-to-bot mapping and BotMain::isDead before the request.
            if(requester.bot||!occupant.bot||requester.player.side()!=occupant.player.side())return;
            const auto& indices=s.pool.playerBotIds();
            if(occupant.player.id<0||size_t(occupant.player.id)>=indices.size())return;
            const int slot=indices[size_t(occupant.player.id)];
            if(slot<0||originalAiLiveBotIsDead(occupant))return;
            auto& bot=s.registered.at(size_t(slot))->bot();
            auto* object=occupant.controlledObject();
            demand(object,"Bot vehicle request lost its controlled object");
            const auto* info=s.aiWorld.informationWorld.information(*object);
            demand(info,"Bot vehicle request lacks its actual current vehicle AI");
            bot.requestPlayerControlObject(requester.player.side(),*info,s.clock.gameTime());
        };
        walkable=[&s](float x,float z){return s.walkable(x,z);};
        sendBot=[&s](size_t i,V3 place,float radius,int pace){return s.sendBot(i,place,radius,pace);};
        controller=[&s](size_t i)->AiBotMainOwner&{return s.registered.at(i)->bot();};
        auditTransfer=[&s](size_t index){s.spawnBehaviors.teleportBot(s.registered.at(index)->lifecycle().player());};
        auditExit=[this,&s](size_t i){return s.infantryFrame.exitVehicle(*bots.at(i));};
        auditEntry=[this,&s](size_t index,size_t model,size_t station){
            auto& record=*bots.at(index);auto& owner=*record.nativeOwner();
            auto& target=local.dynamics(model).graph.nodes.at(station)->object;
            if(auto missing=s.placed.missingBotStationProvider(target,owner.player.side()))throw std::runtime_error(missing);
            return s.admitSpawnSeat(owner,target)&&s.enterRequestedStation(record,[&]{return &target;});
        };
        observation=[this,&s](size_t index){
            auto& bot=s.registered.at(index)->bot();
            Observation result{false,bot.incomingFire.incomingCount(),bot.plan.plan?bot.plan.plan->behaviorId:-1,bot.plan.plan&&bot.plan.plan->infoType()==7};
            const auto& player=local.localPlayerOwner();auto* actor=player.soldier();
            if(!player.player.alive||!actor)return result;
            const auto& memory=bot.vision;
            auto* controlled=local.playerControlledObject(player.player.id);
            if(const auto fire=std::dynamic_pointer_cast<AiInfantryFireInfoPlan>(bot.plan.plan)){
                if(const auto* real=s.aiWorld.informationWorld.lookup(fire->target)){
                    result.targetingLocalControlled=real->object==controlled;result.fireTargetTypes=real->types;
                }else if(const auto* known=s.actorWorld.soldiers.knowledge().world().lookup(fire->target)){
                    result.targetingLocalControlled=&known->object()==controlled;result.fireTargetTypes=known->types();
                }
            }
            for(auto h:memory.revisitOrder()){
                const auto* known=s.actorWorld.soldiers.knowledge().world().lookup(h);
                if(known){
                    result.seenLocalSoldier|=&known->object()==&actor->state().object;
                    result.seenLocalControlled|=&known->object()==controlled;
                }
            }
            return result;
        };
        s.infantryFrame.useClientActionSequences();
        s.infantryFrame.bindLocalProjectileTargets(humanTargets);
        serverWeapons=&s.actorWorld.inventoryWorld();
        serverWeapons->friendlyFire=local.friendlyFire;
        serverWeapons->replayDamageFilter=local.replayDamageFilter;
        local.hostedCollisionTime=[&s]{return s.clock.gameTime();};
        local.hostedDamagePlayers={&local.localPlayerOwner()};
        for(auto* p:bots)local.hostedDamagePlayers.push_back(p->nativeOwner());
        serverWeapons->hostedDamagePlayers=local.hostedDamagePlayers;
        serverWeapons->playerDamageFeedback=[this](int id,const DamageHudEvent& event){if(local.playerDamageFeedback)local.playerDamageFeedback(id,event);};
        serverWeapons->playerHitIndication=[this](int id){if(local.playerHitIndication)local.playerHitIndication(id);};
        serverWeapons->playerKilled=[this](int attacker,int victim,bool friendly,const std::string& weapon){
            if(local.playerKilled)local.playerKilled(attacker,victim,friendly,weapon);
        };
        serverWeapons->playerScored=[this](int id,int team,unsigned event){
            if(local.playerScored)local.playerScored(id,team,event);
        };
        // Each projectile manager allocates its own presentation handles. Bit 59
        // distinguishes the server's effects and sounds in the one local mixer.
        serverWeapons->weaponEvent=[this](VehicleWeaponEvent event){
            event.owner|=uint64_t(1)<<59;
            if(local.weaponEvent)local.weaponEvent(event);
        };
        serverWeapons->weaponSound=[this](GameplaySoundEvent event){
            event.owner|=uint64_t(1)<<59;
            if(local.weaponSound)local.weaponSound(event);
        };
        s.actorWorld.inventoryWorld().hostedSoldiers=[this,humanTargets]{
            auto targets=humanTargets();
            for(auto* actor:lives->retained())targets.push_back(actor);
            for(auto* p:bots)if(auto* actor=p->nativeOwner()->soldier();actor&&!actor->removed())targets.push_back(actor);
            return targets;
        };
        changeControl=[&s](const ConquestControlEvent& event){
            for(auto change:conquestGroupAssignments(s.conquest.catalog().points.at(event.point),event)){
                s.spawns.assignControlPointGroup(change.group,change.team);
                s.selection.markGroupPositionDirty(change.group);
            }
        };
        local.hostedRoundPlayers=[this,&s]{for(auto* record:bots)s.lives.clearRoundPlayer(*record->nativeOwner());};
        simulate=[this,&s]{
            const char* phase="AI decisions and plans";
            try{
                if(s.conquest.playing())s.frame.updateAI(1.f/30);
                phase="player input and world simulation";
                s.infantryPhases();
                ++s.updates;
                frames=s.updates;
            }catch(const std::exception& e){
                throw std::runtime_error(std::string(phase)+": "+e.what());
            }
        };
        local.hostedSpawnPoll=s.poll;
        local.hostedPregameCountdown=[this](float remaining){
            for(auto* bot:bots)bot->nativeOwner()->player.remaining=remaining;
        };
    }
};
AiHostedRound::AiHostedRound(Vfs& assets,const std::filesystem::path& path,const Terrain& terrain,
        const VehicleModels& placements,ConquestState& conquest,JeepLiveWorld& local,std::array<uint32_t,2> dimensions,unsigned count,uint32_t& spawnState,uint32_t seed,const float* vehicleFov,const FrontMatchSettings* match)
    :impl_(std::make_unique<Impl>(assets,path,terrain,placements,conquest,local,dimensions,count,spawnState,seed,vehicleFov,match)){}
AiHostedRound::~AiHostedRound()=default;
AiHostedRound::SetupObservation AiHostedRound::setupObservation()const{return impl_->setupObservation();}
void AiHostedRound::auditBotStrategicTransfer(size_t i){impl_->auditTransfer(i);}
bool AiHostedRound::auditBotVehicleExit(size_t i){return impl_->auditExit(i);}
AiBotMainOwner& AiHostedRound::auditBotController(size_t bot){return impl_->controller(bot);}
bool AiHostedRound::auditBotVehicleEntry(size_t bot,size_t model,size_t station){return impl_->auditEntry(bot,model,station);}
AiHostedRound::Observation AiHostedRound::botObservation(size_t i)const{return impl_->observation(i);}
void AiHostedRound::step(){impl_->simulate();}
void AiHostedRound::setBudgetSampler(std::function<double(double)> sample){impl_->clock->replayBudgetSample=std::move(sample);}
std::vector<AiHostedRound::SoldierLife> AiHostedRound::soldierLives()const{
    std::vector<SoldierLife> result;
    for(auto* p:impl_->bots){
        auto* owner=p->nativeOwner();
        if(auto* actor=owner->soldier();actor&&!actor->removed())
            result.push_back({actor,&impl_->actors->body(*actor),owner});
    }
    for(auto* actor:impl_->lives->retained())result.push_back({actor,&impl_->actors->body(*actor),nullptr});
    return result;
}
void AiHostedRound::updateDisplayFrame(float seconds){
    if(seconds>0)for(const auto& life:soldierLives())life.actor->visualUpdate(seconds);
}
void AiHostedRound::refreshWeaponVisualPoses(){
    // A hosted bot's flash was created by the server weapon world. Its pose
    // update must pass through the same owner-ID translation as its creation.
    for(auto* bot:impl_->bots)impl_->serverWeapons->refreshSoldierWeaponVisualPose(*bot->nativeOwner());
}
void AiHostedRound::finishDisplayFrame(float seconds){
    if(seconds<=0)return;
    for(const auto& life:soldierLives())life.actor->finishAnimationFrame();
    // JeepLiveWorld processes this same placement registry's ObjectSpawner display phase.
}
void AiHostedRound::sendPlayerRadio(unsigned message,bool broadcast){
    const auto& sender=impl_->local.playerState();
    if(!sender.alive)return;
    auto* source=impl_->local.playerControlledObject(sender.id);
    demand(source,"A living radio sender needs its controlled object");
    const auto p=source->worldPosition();
    impl_->radioRecipients->send(*impl_->radio,message,sender.team,sender.id,{p.x,p.y,p.z},70.f,broadcast);
}
float AiHostedRound::botRadioStrength(size_t i,unsigned message)const{
    return impl_->radio->strength(message,unsigned(i));
}
void AiHostedRound::applyControlEvent(const ConquestControlEvent& event){impl_->changeControl(event);}
bool AiHostedRound::sendBot(size_t bot,simd::float3 place,float radius,Pace pace){return impl_->sendBot(bot,place,radius,int(pace));}
bool AiHostedRound::pickUpKit(size_t bot,float reach){
    auto& owner=*impl_->bots.at(bot)->nativeOwner();
    if(!owner.player.alive||!owner.soldier()||owner.soldier()->seated())return false;
    const auto* before=owner.hand.inventory.get();
    impl_->serverWeapons->pickupIndependentItem(owner,reach);
    if(owner.hand.inventory.get()==before)return false;
    // His plan may still be to fire the weapon he just put down, which is gone in half a minute. As when the
    // original's bots change vehicle: think again.
    auto& mind=impl_->controller(bot);mind.plan.invalid=true;
    mind.decisions().resetSelector();mind.decisions().memory.reset(); // nor which of them he would have used on whom
    return true;
}
bool AiHostedRound::walkable(float x,float z)const{return impl_->walkable(x,z);}
size_t AiHostedRound::botCount()const{return impl_->bots.size();}
const std::string& AiHostedRound::botName(size_t i)const{return impl_->bots.at(i)->identity().name();}
double AiHostedRound::botConnectedTime(size_t i)const{return impl_->bots.at(i)->connectedTime();}
SoldierPlayerOwner& AiHostedRound::bot(size_t i)const{return *impl_->bots.at(i)->nativeOwner();}
const SoldierBodyVisualModel* AiHostedRound::body(size_t i)const{
    auto* actor=bot(i).soldier();
    return actor&&!actor->removed()?&impl_->actors->body(*actor):nullptr;
}
VehicleDynamics* AiHostedRound::vehicle(size_t i)const{return impl_->placement(i);}
std::vector<VehicleProjectileVisual> AiHostedRound::projectileVisuals(bool inFlightOnly)const{return impl_->serverWeapons->projectileVisuals(inFlightOnly);}
unsigned AiHostedRound::ticks()const{return impl_->frames;}
}
