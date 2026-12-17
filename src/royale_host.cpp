// SPDX-License-Identifier: GPL-3.0-or-later
#include "royale_host.hpp"
#include "ai_hosted_round.hpp"
#include "combat_area.hpp"
#include "jeep_live.hpp"
#include "scene.hpp"
#include "soldier_inventory.hpp"
#include "soldier_preview.hpp"
#include "terrain.hpp"
#include <algorithm>
#include <cmath>
namespace bf {
namespace {
constexpr float arm=8;          // where a bot stops for a kit, and so from where he takes it
constexpr float kitReach=2.6f;  // and from where the player does
constexpr float onFoot=3.6f;    // metres a second a bot makes good, with the way round things
bool light(const std::string& kit){
    const std::string mark=SoldierInventoryCatalog::lightKit;
    return kit.size()>mark.size()&&kit.compare(kit.size()-mark.size(),mark.size(),mark)==0;
}
simd::float2 flat(V3 p){return simd::float2{p.x,p.z};}
}
void RoyaleHost::prepare(SoldierSpawnCatalog& spawns){
    for(auto& [key,name]:spawns.kits){(void)key;if(!light(name))name+=SoldierInventoryCatalog::lightKit;}
}
void RoyaleHost::prepare(ConquestCatalog& conquest){
    // The flags decide nothing, but a level's vehicles come with their owner: a flag without one has none.
    int team=1;
    for(auto& point:conquest.points)if(!point.team){point.team=team;team=3-team;}
    conquest.settings.timeLimitSeconds=0;
    for(int t:{1,2})conquest.settings.authoredTickets[size_t(t)]=std::max(1u,conquest.settings.authoredTickets[size_t(t)]);
}
float RoyaleHost::uniform(){return float(originalSpawnRandom(random_))/32768.f;}
RoyaleHost::RoyaleHost(JeepLiveWorld& world,AiHostedRound& bots,const Terrain& terrain,const Scene& scene,
        const CombatAreaSettings& area,uint32_t seed):world_(world),bots_(bots),terrain_(terrain),random_(seed^0x5bd1e995u){
    demand(world.conquestState(),"Battle Royale needs the level's round");
    world.conquestState()->useExternalObjective(true);world.soldierKitReach=kitReach;
    findLand(scene,area);
    RoyaleGround ground;ground.land=land_;ground.world=terrain.worldSize;
    match_=std::make_unique<RoyaleMatch>(std::move(ground),seed,bots.botCount()+1);
    minds_.resize(bots.botCount());
    for(auto& mind:minds_)mind.eager=1.f+uniform()*1.1f;
    players_.resize(bots.botCount()+1);
    layLoot(std::min<size_t>(160,(bots.botCount()+1)*3));
    drop();
    world.roundRules=[this](SoldierPreview& human,const JeepLiveInput& in){step(human,1/30.f);watch(in.fire);};
    world.watchCamera=[this](float)->std::optional<M4>{if(!watching_)return {};return view(watch_);};
}
RoyaleHost::~RoyaleHost(){world_.roundRules={};world_.watchCamera={};world_.soldierKitReach=0;}
M4 RoyaleHost::view(const Watch& w){
    const V3 forward=simd::normalize(w.at-w.eye),right=simd::normalize(simd::cross(V3{0,1,0},forward));
    M4 m=matrix_identity_float4x4;m.columns[0].xyz=right;m.columns[1].xyz=simd::cross(forward,right);
    m.columns[2].xyz=forward;m.columns[3].xyz=w.eye;return m;
}
std::optional<M4> RoyaleHost::shownCamera(float part)const{
    if(!watching_)return {};
    return view({watchBefore_.eye+(watch_.eye-watchBefore_.eye)*part,watchBefore_.at+(watch_.at-watchBefore_.at)*part});
}
void RoyaleHost::next(){
    for(size_t i=0;i<minds_.size();++i){
        const int bot=int((size_t(watched_+1)+i)%minds_.size());
        if(players_[size_t(bot)+1].alive){watched_=bot;watching_=false;return;}
    }
}
void RoyaleHost::watch(bool fire){
    const bool pressed=fire&&!firing_;firing_=fire;
    if(players_[0].alive||!match_->place(0)){watching_=false;dead_=0;watched_=-1;return;}
    dead_+=1/30.f;if(dead_<4)return; // the original's own look at the fallen first
    if(watched_<0||pressed||(!players_[size_t(watched_)+1].alive&&match_->view().phase!=RoyalePhase::Over))next();
    if(watched_<0)return;
    const auto& owner=bots_.bot(size_t(watched_));auto* object=owner.controlledObject();if(!object)return;
    const auto& pose=object->worldTransform();V3 ahead=pose.columns[2].xyz;ahead.y=0;
    ahead=simd::length(ahead)>.01f?simd::normalize(ahead):V3{0,0,1};
    const bool riding=owner.soldier()&&owner.soldier()->seated();
    Watch to;to.at=pose.columns[3].xyz+V3{0,riding?2.f:1.f,0};to.eye=to.at-ahead*(riding?11.f:4.5f)+V3{0,riding?3.5f:1.3f,0};
    to.eye.y=std::max(to.eye.y,terrain_.facetedCollisionSurfaceAt(to.eye.x,to.eye.z).height+.6f);
    watchBefore_=watch_;
    if(!watching_)watch_=watchBefore_=to;
    else{watch_.eye+=(to.eye-watch_.eye)*.18f;watch_.at+=(to.at-watch_.at)*.35f;}
    watching_=true;
}
std::string RoyaleHost::watchedName()const{return watched_>=0&&!players_[0].alive?bots_.botName(size_t(watched_)):std::string{};}
int RoyaleHost::winner()const{
    const auto& v=match_->view();if(v.phase!=RoyalePhase::Over||v.winner<=0)return -1;
    for(size_t i=0;i<players_.size();++i)if(players_[i].side==v.winner)return i?bots_.bot(i-1).player.id:world_.playerState().id;
    return -1;
}
void RoyaleHost::findLand(const Scene& scene,const CombatAreaSettings& area){
    const float spacing=spacing_=std::clamp(terrain_.worldSize/400,2.5f,8.f); // towns are narrow
    const int side=std::max(1,int(terrain_.worldSize/spacing));
    std::vector<uint8_t> dry(size_t(side)*size_t(side),0),roof=dry;
    const simd::float2 whole{terrain_.worldSize,terrain_.worldSize};
    const auto at=[&](int x,int z){return simd::float2{(float(x)+.5f)*spacing,(float(z)+.5f)*spacing};};
    for(int z=0;z<side;++z)for(int x=0;x<side;++x){
        const auto p=at(x,z);const float height=terrain_.facetedCollisionSurfaceAt(p.x,p.y).height;
        const V3 stand{p.x,height,p.y};const auto material=terrain_.materialAt(p.x,p.y);
        dry[size_t(z*side+x)]=height>terrain_.waterLevelAt(stand)+.3f&&material!=area.deadlyMaterial&&
            !area.outside(stand,material,whole)&&bots_.walkable(p.x,p.y);
    }
    // The largest piece of it one can walk through: no islets, no plateaus.
    std::vector<int> piece(dry.size(),-1);std::vector<size_t> queue,best;
    for(size_t start=0;start<dry.size();++start){
        if(!dry[start]||piece[start]>=0)continue;
        queue.assign(1,start);piece[start]=int(start);
        for(size_t n=0;n<queue.size();++n){
            const int x=int(queue[n])%side,z=int(queue[n])/side;
            for(const auto& [dx,dz]:{std::pair{1,0},{-1,0},{0,1},{0,-1}}){
                const int nx=x+dx,nz=z+dz;if(nx<0||nz<0||nx>=side||nz>=side)continue;
                const auto next=size_t(nz*side+nx);if(!dry[next]||piece[next]>=0)continue;
                const auto a=at(x,z),b=at(nx,nz);const auto half=(a+b)/2;
                if(!bots_.walkable(half.x,half.y))continue;
                piece[next]=int(start);queue.push_back(next);
            }
        }
        if(queue.size()>best.size())best=queue;
    }
    demand(best.size()>=200,"This map has too little connected ground for Battle Royale");
    for(const auto& c:scene.colliders){ // houses: something to stand under, well over the ground
        if(c.sceneInstance<scene.instances.size()){
            const auto& i=scene.instances[c.sceneInstance];if(i.moving||i.treeSway||i.bfvForest)continue;
        }
        for(const auto& t:c.triangles){
            const V3 middle=(t.a+t.b+t.c)/3.f;const V3 up=simd::cross(t.b-t.a,t.c-t.a);
            if(std::fabs(up.y)<.5f*simd::length(up))continue;
            const int x=int(middle.x/spacing),z=int(middle.z/spacing);if(x<0||z<0||x>=side||z>=side||middle.x<0||middle.z<0)continue;
            const float over=middle.y-terrain_.facetedCollisionSurfaceAt(middle.x,middle.z).height;
            if(over>2.2f&&over<25)roof[size_t(z*side+x)]=1;
        }
    }
    for(const auto n:best){
        const int x=int(n)%side,z=int(n)/side;land_.push_back(at(x,z));bool by=false;const int near=std::max(1,int(std::lround(8/spacing)));
        for(int dz=-near;dz<=near&&!by;++dz)for(int dx=-near;dx<=near;++dx){
            const int nx=x+dx,nz=z+dz;if(nx>=0&&nz>=0&&nx<side&&nz<side&&roof[size_t(nz*side+nx)]){by=true;break;}
        }
        if(by&&!roof[n])houses_.push_back(land_.back());
    }
}
void RoyaleHost::layLoot(size_t count){
    std::vector<std::string> kits; // the level's own, whole
    const std::string mark=SoldierInventoryCatalog::lightKit;
    for(const auto& [key,name]:world_.spawnCatalog().kits){
        (void)key;const auto whole=light(name)?name.substr(0,name.size()-mark.size()):name;
        if(std::find(kits.begin(),kits.end(),whole)==kits.end())kits.push_back(whole);
    }
    demand(!kits.empty(),"Battle Royale needs the level's kits");
    std::vector<simd::float2> laid;
    for(size_t tries=0;laid.size()<count&&tries<count*40;++tries){
        const auto& from=!houses_.empty()&&uniform()<.75f?houses_:land_;
        auto p=from[size_t(uniform()*float(from.size()))%from.size()];
        p+=simd::float2{uniform()-.5f,uniform()-.5f}*(spacing_*.6f);
        if(!bots_.walkable(p.x,p.y))continue;
        if(std::any_of(laid.begin(),laid.end(),[&](const auto& o){return simd::distance_squared(o,p)<15*15;}))continue;
        const float ground=terrain_.facetedCollisionSurfaceAt(p.x,p.y).height;
        world_.placeSoldierKit(kits[size_t(uniform()*float(kits.size()))%kits.size()],V3{p.x,ground+1,p.y},uniform()*360);
        laid.push_back(p);
    }
}
void RoyaleHost::drop(){
    auto& spawns=world_.spawnCatalog();
    // The level's own places are closed; each player gets one of his own, high over the ground.
    for(auto& [id,group]:spawns.groups){(void)id;group.active=false;group.disableBots=group.disableHumans=true;group.teamCanChange=false;}
    auto& clock=world_.spawnClock();clock.waves=false;clock.fixedDelay=0;
    const auto places=match_->drops(players_.size());
    for(size_t i=0;i<players_.size();++i){
        auto& owner=i?bots_.bot(i-1):world_.localPlayerOwner();
        SoldierSpawnPoint point;point.name="royale";point.group=firstDropGroup+int(i);point.parachute=true;
        const float ground=terrain_.facetedCollisionSurfaceAt(places[i].x,places[i].y).height;
        point.authoredWorld=placementTransform(V3{places[i].x,ground+dropHeight+uniform()*30,places[i].y},V3{uniform()*360-180,0,0});
        SoldierSpawnGroup group;group.id=point.group;group.team=owner.player.team;group.teamCanChange=false;
        group.points.push_back(spawns.points.size());spawns.points.push_back(point);spawns.groups.emplace(group.id,group);
        owner.player.remaining=0;
        int kit=0;for(const auto& [key,name]:spawns.kits){(void)name;if(key.first==owner.player.team){kit=key.second;break;}}
        if(i){owner.requestSpawn(group.id,kit);owner.aiLifecycle.inTransition=true;} // as the strategic layer does
        else demand(world_.chooseSpawnGroup(group.id),"The player at this machine could not be dropped");
    }
}
void RoyaleHost::gather(SoldierPreview& human){
    const auto& me=world_.playerState();
    players_[0]={me.side(),me.alive&&!human.dead(),flat(world_.controlledObjectWorld(human).columns[3].xyz)};
    for(size_t i=0;i<minds_.size();++i){
        const auto& owner=bots_.bot(i);auto* object=owner.controlledObject();
        players_[i+1].side=owner.player.side();players_[i+1].alive=owner.player.alive&&owner.soldier()&&!owner.soldier()->dead();
        if(object)players_[i+1].place=flat(object->worldPosition());
    }
}
void RoyaleHost::hurt(SoldierPreview& human){
    for(size_t i=0;i<players_.size();++i){
        if((tick_+i*7)%30)continue; // once a second, but not all in the same moment: somebody has to be last
        const float share=players_[i].alive?match_->hurtAt(players_[i].place):0;if(share<=0)continue;
        auto* soldier=i?bots_.bot(i-1).soldier():&human;
        auto* armor=soldier?soldier->obstacleArmor():nullptr;if(!armor||armor->destroyed)continue;
        // As the game's own surroundings would (a fall, the sea): whoever shot him last has the credit.
        armor->environmentalDamage(share*armor->maxHitpoints,soldier->state().object.worldPosition());
    }
}
std::optional<simd::float2> RoyaleHost::landIn(const RoyaleCircle& circle,std::optional<simd::float2> near){
    for(int tries=0;tries<160;++tries){
        const auto p=land_[size_t(uniform()*float(land_.size()))%land_.size()];
        if(simd::distance(p,circle.centre)>std::max(circle.radius*.85f,6.f))continue;
        if(near&&tries<120&&simd::distance(p,*near)>140)continue;
        return p;
    }
    return {};
}
void RoyaleHost::send(size_t bot,simd::float2 place,bool hurry){
    auto& mind=minds_[bot];
    const float ground=terrain_.facetedCollisionSurfaceAt(place.x,place.y).height;
    mind.ordered=bots_.sendBot(bot,V3{place.x,ground,place.y},1,hurry);
    mind.goal=place;mind.since=0;mind.patience=15+uniform()*25;
}
void RoyaleHost::think(size_t bot){
    auto& mind=minds_[bot];const auto& owner=bots_.bot(bot);const auto& me=players_[bot+1];
    mind.since+=.5f;
    if(!me.alive||owner.soldier()->parachuteOpen())return;
    const bool seated=owner.soldier()->seated();
    const auto* kit=owner.hand.inventory?owner.hand.inventory->kit():nullptr;
    const auto& goal=match_->goal();
    // First a real weapon, if there is one this side of the circle.
    if(!seated&&(!kit||light(kit->name))&&match_->hurtAt(me.place)<=0){
        const Loot* nearest=nullptr;float best=220;
        for(const auto& laid:loot_){
            if(canonical(laid.kind)=="rocketpack")continue; // they can't fly one
            const float away=simd::distance(laid.place,me.place);if(away>=best)continue;
            if(std::any_of(minds_.begin(),minds_.end(),[&](const Mind& o){ // somebody nearer is on his way
                return &o!=&mind&&o.kit==laid.id&&simd::distance(players_[size_t(&o-minds_.data())+1].place,laid.place)<away;}))continue;
            best=away;nearest=&laid;
        }
        if(nearest){
            if(best<arm&&bots_.pickUpKit(bot,arm)){mind.kit=0;mind.ordered=false;return;}
            if(mind.kit!=nearest->id||!mind.ordered||mind.since>6){mind.kit=nearest->id;send(bot,nearest->place,true);}
            return;
        }
    }
    mind.kit=0;
    const float away=simd::distance(me.place,goal.centre)-goal.radius*.85f;
    const bool going=mind.ordered&&simd::distance(mind.goal,goal.centre)<=goal.radius;
    if(away>0){ // later for the near, sooner for the far
        const float need=(away+goal.radius*.3f)/(seated?9.f:onFoot);
        const bool late=match_->view().phase!=RoyalePhase::Drop&&(need*mind.eager*1.4f+8>match_->secondsToGoal()||match_->hurtAt(me.place)>0);
        if(late){
            if(!going||mind.since>25)if(const auto p=landIn(goal))send(bot,*p,true);
            return;
        }
    }
    const bool there=simd::distance(me.place,mind.goal)<7;
    if(!mind.ordered||mind.since>mind.patience*(there?1.f:4.f))if(const auto p=landIn(away>0?match_->view().circle:goal,me.place))send(bot,*p);
}
std::string RoyaleHost::mindOf(size_t bot)const{
    const auto& mind=minds_.at(bot);const auto& me=players_[bot+1];
    return std::string(mind.kit?"for a kit ":"to a place ")+std::to_string(int(simd::distance(me.place,mind.goal)))+" m away, "+
        std::to_string(int(mind.since))+" s ago"+(mind.ordered?"":", not ordered")+(match_->hurtAt(me.place)>0?", outside":"");
}
void RoyaleHost::step(SoldierPreview& human,float seconds){
    gather(human);
    const bool playing=match_->view().phase!=RoyalePhase::Over;
    match_->step(seconds,players_);
    if(match_->view().phase==RoyalePhase::Over){
        // A moment with the winner before the level is put away.
        if(playing)after_=8;
        else if(after_>0&&(after_-=seconds)<=0){
            int team=0;for(size_t i=0;i<players_.size();++i)if(players_[i].side==match_->view().winner)team=i?bots_.bot(i-1).player.team:world_.playerState().team;
            world_.conquestState()->finishExternalObjective(std::clamp(team,0,2));
        }
        return;
    }
    if(!dropped_&&match_->view().phase!=RoyalePhase::Drop){
        dropped_=true;
        for(auto& [id,group]:world_.spawnCatalog().groups)if(id>=firstDropGroup)group.active=false;
    }
    if(tick_%15==0){
        loot_.clear();
        for(const auto& laid:world_.droppedSoldierKits())if(laid.definition&&!light(laid.definition->name))
            loot_.push_back({laid.identity,flat(laid.world.columns[3].xyz),laid.definition->type});
    }
    kitNear_.clear();
    if(players_[0].alive&&!human.seated()&&!human.parachuteOpen()){
        float best=kitReach*kitReach;
        for(const auto& laid:loot_)if(const float away=simd::distance_squared(laid.place,players_[0].place);away<best){best=away;kitNear_=laid.kind;}
    }
    hurt(human);
    for(size_t i=0;i<minds_.size();++i)if((tick_+i)%15==0)think(i);
    ++tick_;
}
}
