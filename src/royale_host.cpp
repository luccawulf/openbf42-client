// SPDX-License-Identifier: GPL-3.0-or-later
#include "royale_host.hpp"
#include "ai_hosted_round.hpp"
#include "combat_area.hpp"
#include "jeep_live.hpp"
#include "royale_house_shapes.hpp"
#include "scene.hpp"
#include "soldier_inventory.hpp"
#include "soldier_preview.hpp"
#include "terrain.hpp"
#include <algorithm>
#include <cmath>
namespace bf {
namespace {
constexpr float arm=8;          // how near a bot comes to the place he was sent to
constexpr float kitReach=1.95f; // from where the player takes a kit: not through the ceiling
constexpr float onFoot=3.6f;    // metres a second a bot makes good, with the way round things
// How the game's own soldier falls: so fast down, and at most so fast over the ground; then under his canopy.
constexpr float fallDown=44,fallAcross=42,canopyDown=9.5f,canopyAcross=8.5f;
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
    findLand(area);findRooms(scene);
    RoyaleGround ground;ground.land=land_;ground.world=terrain.worldSize;
    match_=std::make_unique<RoyaleMatch>(std::move(ground),seed,bots.botCount()+1);
    minds_.resize(bots.botCount());
    for(auto& mind:minds_)mind.eager=1.f+uniform()*1.1f;
    players_.resize(bots.botCount()+1);
    layLoot(std::min<size_t>(90,size_t(std::lround(float(bots.botCount()+1)*1.25f)))); // a weapon for each, and a few over
    boardPlane();
    world.roundRules=[this](SoldierPreview& human,const JeepLiveInput& in){step(human,in,1/30.f);watch(in.fire);};
    world.watchCamera=[this](float)->std::optional<M4>{if(flying())return view(ride_);if(!watching_)return {};return view(watch_);};
}
RoyaleHost::~RoyaleHost(){world_.roundRules={};world_.watchCamera={};world_.soldierKitReach=0;}
M4 RoyaleHost::view(const Watch& w){
    const V3 forward=simd::normalize(w.at-w.eye),right=simd::normalize(simd::cross(V3{0,1,0},forward));
    M4 m=matrix_identity_float4x4;m.columns[0].xyz=right;m.columns[1].xyz=simd::cross(forward,right);
    m.columns[2].xyz=forward;m.columns[3].xyz=w.eye;return m;
}
std::optional<M4> RoyaleHost::shownCamera(float part)const{
    if(!flying()&&!watching_)return {};
    const auto& a=flying()?rideBefore_:watchBefore_;const auto& b=flying()?ride_:watch_;
    return view({a.eye+(b.eye-a.eye)*part,a.at+(b.at-a.at)*part});
}
std::optional<M4> RoyaleHost::plane(float part)const{
    const auto& v=match_->view();if(v.flown>=v.flight.seconds-.1f||v.phase==RoyalePhase::Over)return {};
    const float flown=v.flown+(part-1)/30;const auto at=v.flight.at(std::max(0.f,flown)),way=v.flight.velocity();
    // A heavy aircraft is never quite still.
    const float sway=std::sin(flown*.7f)*1.2f,nod=std::sin(flown*.43f+1)*.5f;
    return placementTransform(V3{at.x,v.flight.height+std::sin(flown*.5f)*.6f,at.y},V3{std::atan2(way.x,way.y)*57.29578f,nod,sway});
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
void RoyaleHost::findLand(const CombatAreaSettings& area){
    spacing_=std::clamp(terrain_.worldSize/400,2.5f,8.f); // towns are narrow
    side_=std::max(1,int(terrain_.worldSize/spacing_));
    const simd::float2 whole{terrain_.worldSize,terrain_.worldSize};
    const auto allowed=[&](simd::float2 p,float height){
        const V3 stand{p.x,height,p.y};const auto material=terrain_.materialAt(p.x,p.y);
        return material!=area.deadlyMaterial&&!area.outside(stand,material,whole)&&bots_.walkable(p.x,p.y);
    };
    // What one can walk through, looked at closely enough to find a bridge: that has water under it, not land.
    const int finer=std::max(1,int(std::ceil(spacing_/3))),side=side_*finer;const float step=spacing_/float(finer);
    std::vector<uint8_t> way(size_t(side)*size_t(side),0);
    for(int z=0;z<side;++z)for(int x=0;x<side;++x){
        const simd::float2 p{(float(x)+.5f)*step,(float(z)+.5f)*step};
        way[size_t(z)*size_t(side)+size_t(x)]=allowed(p,terrain_.facetedCollisionSurfaceAt(p.x,p.y).height);
    }
    std::vector<int> piece(way.size(),-1);std::vector<size_t> queue;int pieces=0;
    for(size_t start=0;start<way.size();++start){
        if(!way[start]||piece[start]>=0)continue;
        queue.assign(1,start);piece[start]=pieces;
        for(size_t n=0;n<queue.size();++n){
            const int x=int(queue[n]%size_t(side)),z=int(queue[n]/size_t(side));
            for(const auto& [dx,dz]:{std::pair{1,0},{-1,0},{0,1},{0,-1}}){
                const int nx=x+dx,nz=z+dz;if(nx<0||nz<0||nx>=side||nz>=side)continue;
                const auto next=size_t(nz)*size_t(side)+size_t(nx);if(!way[next]||piece[next]>=0)continue;
                piece[next]=pieces;queue.push_back(next);
            }
        }
        ++pieces;
    }
    // The match is played on the piece with the most dry ground: no islets, no plateaus.
    const auto at=[&](int x,int z){return simd::float2{(float(x)+.5f)*spacing_,(float(z)+.5f)*spacing_};};
    std::vector<int> owner(size_t(side_)*size_t(side_),-1);std::vector<size_t> size(size_t(std::max(1,pieces)),0);
    for(int z=0;z<side_;++z)for(int x=0;x<side_;++x){
        const auto p=at(x,z);const float height=terrain_.facetedCollisionSurfaceAt(p.x,p.y).height;
        if(height<=terrain_.waterLevelAt(V3{p.x,height,p.y})+.3f||!allowed(p,height))continue;
        const int here=piece[size_t(z*finer+finer/2)*size_t(side)+size_t(x*finer+finer/2)];if(here<0)continue;
        owner[size_t(z)*size_t(side_)+size_t(x)]=here;++size[size_t(here)];
    }
    const int best=int(std::max_element(size.begin(),size.end())-size.begin());
    demand(size[size_t(best)]>=200,"This map has too little connected ground for Battle Royale");
    main_.assign(owner.size(),0);
    for(size_t n=0;n<owner.size();++n)if(owner[n]==best){main_[n]=1;land_.push_back(at(int(n%size_t(side_)),int(n/size_t(side_))));}
}
std::optional<simd::float2> RoyaleHost::landNear(simd::float2 p,float reach)const{
    const int x=int(p.x/spacing_),z=int(p.y/spacing_),far=int(std::ceil(reach/spacing_));float best=reach*reach;std::optional<simd::float2> found;
    for(int cz=std::max(0,z-far);cz<=std::min(side_-1,z+far);++cz)for(int cx=std::max(0,x-far);cx<=std::min(side_-1,x+far);++cx){
        if(!main_[size_t(cz)*size_t(side_)+size_t(cx)])continue;
        const simd::float2 at{(float(cx)+.5f)*spacing_,(float(cz)+.5f)*spacing_};
        if(const float away=simd::distance_squared(at,p);away<best){best=away;found=at;}
    }
    return found;
}
void RoyaleHost::findRooms(const Scene& scene){
    const auto ground=[this](float x,float z){return terrain_.facetedCollisionSurfaceAt(x,z).height;};
    for(const auto& [name,house]:royaleHouses(scene)){
        (void)name;size_t found=0;
        for(const auto& room:royaleRooms(house,ground)){
            const simd::float2 p{room.at.x,room.at.z};
            if(std::any_of(rooms_.begin(),rooms_.end(),[&](const Room& o){return simd::distance_squared(o.at,room.at)<2;}))continue; // two objects, one room
            // The nearest place of the ground everybody walks on. A room far from all of it is nobody's.
            auto from=landNear(p,30);if(!from)continue;
            if(bots_.walkable(p.x,p.y)&&std::fabs(room.up)<1)from=p; // they can go in here
            Room r;r.at=room.at;r.house=roomHouses_;const float through=simd::distance(*from,p);
            if(through<14){r.from=from;r.work=1.5f+through*.35f+std::fabs(room.up)*.9f;} // looking for the door and the stairs
            rooms_.push_back(r);++found;
        }
        roomHouses_+=found>0;
    }
}
void RoyaleHost::layLoot(size_t count){
    std::vector<std::string> kits; // the level's own, whole; what stops tanks only, half as often
    const std::string mark=SoldierInventoryCatalog::lightKit;
    for(const auto& [key,name]:world_.spawnCatalog().kits){
        (void)key;const auto whole=light(name)?name.substr(0,name.size()-mark.size()):name;
        if(std::find(kits.begin(),kits.end(),whole)==kits.end())kits.push_back(whole);
    }
    demand(!kits.empty(),"Battle Royale needs the level's kits");
    const auto lay=[&](V3 floor,bool exactly){
        const auto& kit=kits[size_t(uniform()*float(kits.size()))%kits.size()];
        // Indoors just where the floor was found: the game's own search for one looks at a rougher shape of the house.
        world_.placeSoldierKit(kit,exactly?floor:floor+V3{0,1,0},uniform()*360,exactly);
        const auto all=world_.droppedSoldierKits();return all.empty()?uint64_t(0):all.back().identity;
    };
    // House by house, in a new order each round, so that none has a second weapon before every other has one.
    std::vector<std::vector<size_t>> houses(roomHouses_);
    for(size_t i=0;i<rooms_.size();++i)houses[rooms_[i].house].push_back(i);
    std::vector<size_t> order(houses.size()),taken(houses.size(),0);for(size_t i=0;i<order.size();++i)order[i]=i;
    std::vector<V3> laid;
    const auto fill=[&](size_t wanted,size_t share,float apart){ // one for so many places of a house, so many metres apart
        for(size_t round=0;round<16&&laid.size()<wanted;++round){
            for(size_t i=order.size();i>1;--i)std::swap(order[i-1],order[size_t(uniform()*float(i))%i]);
            for(const size_t h:order){
                if(laid.size()>=wanted)break;
                if(taken[h]>=std::max<size_t>(1,houses[h].size()/share))continue; // a shed holds one
                for(int tries=0;tries<20;++tries){
                    const size_t r=houses[h][size_t(uniform()*float(houses[h].size()))%houses[h].size()];
                    if(std::any_of(laid.begin(),laid.end(),[&](V3 o){return simd::distance_squared(o,rooms_[r].at)<apart*apart;}))continue;
                    laid_[lay(rooms_[r].at,true)]=r;laid.push_back(rooms_[r].at);++taken[h];break;
                }
            }
        }
    };
    fill(count,4,4.5f);
    fill(count*5/8,2,2.4f); // few buildings: fuller ones, so that every second player at least finds a weapon
    // Only where there are next to no buildings at all does anything lie in the open.
    for(size_t tries=0;laid.size()<std::min<size_t>(count/2,8)&&tries<count*40;++tries){
        const auto p=land_[size_t(uniform()*float(land_.size()))%land_.size()];const V3 at{p.x,terrain_.facetedCollisionSurfaceAt(p.x,p.y).height,p.y};
        if(std::any_of(laid.begin(),laid.end(),[&](V3 o){return simd::distance_squared(o,at)<25*25;}))continue;
        lay(at,false);laid.push_back(at);
    }
}
void RoyaleHost::boardPlane(){
    double sum=0;float highest=-1e9f;
    for(const auto& p:land_){const float h=terrain_.facetedCollisionSurfaceAt(p.x,p.y).height;sum+=h;highest=std::max(highest,h);}
    match_->flyAt(std::max(float(sum/double(land_.size()))+planeHeight,highest+200));
    auto& spawns=world_.spawnCatalog();
    // The level's own places are closed; each player gets one of his own.
    for(auto& [id,group]:spawns.groups){(void)id;group.active=false;group.disableBots=group.disableHumans=true;group.teamCanChange=false;}
    auto& clock=world_.spawnClock();clock.waves=false;clock.fixedDelay=0;
    air_.resize(players_.size());
    for(size_t i=0;i<players_.size();++i){
        auto& owner=i?bots_.bot(i-1):world_.localPlayerOwner();
        SoldierSpawnPoint point;point.name="royale";point.group=firstDropGroup+int(i);point.parachute=true;
        SoldierSpawnGroup group;group.id=point.group;group.team=owner.player.team;group.teamCanChange=false;
        group.points.push_back(spawns.points.size());spawns.points.push_back(point);spawns.groups.emplace(group.id,group);
        owner.player.remaining=0;
    }
    // Every bot picks a weapon within reach of the plane's way, not the one everybody else has picked, and goes when he
    // is abreast of it.
    const auto& f=match_->view().flight;const auto way=f.velocity();const float speed=std::max(1.f,simd::length(way));const auto along=way/speed;
    std::vector<std::pair<simd::float2,int>> wishes;
    for(const auto& [id,room]:laid_){(void)id;if(rooms_[room].from)wishes.push_back({*rooms_[room].from,0});}
    yaw_=std::atan2(way.x,way.y)*57.29578f;
    for(size_t i=1;i<air_.size();++i){
        auto& a=air_[i];a.open=45+uniform()*60;float best=1e9f;std::pair<simd::float2,int>* pick=nullptr;
        for(auto& w:wishes){
            const auto off=w.first-f.from;const float when=std::clamp(simd::dot(off,along)/speed,f.opens,f.closes);
            const float far=simd::distance(w.first,f.at(when)),worth=uniform()*260+float(w.second)*150+std::max(0.f,far-330)*3;
            if(worth<best){best=worth;pick=&w;a.leave=when;}
        }
        if(pick){++pick->second;a.goal=pick->first+simd::float2{uniform()-.5f,uniform()-.5f}*24;a.leave=std::clamp(a.leave-uniform()*4,f.opens+.3f,f.closes-.2f);}
        else{a.goal=land_[size_t(uniform()*float(land_.size()))%land_.size()];a.leave=f.opens+uniform()*(f.closes-f.opens);}
    }
    lookOut(0,0);rideBefore_=ride_;
}
void RoyaleHost::lookOut(float turned,float tilted){
    yaw_+=turned;pitch_=std::clamp(pitch_+tilted,-80.f,35.f);const auto& v=match_->view();
    const float turn=yaw_/57.29578f,tilt=pitch_/57.29578f;const V3 look{std::sin(turn)*std::cos(tilt),std::sin(tilt),std::cos(turn)*std::cos(tilt)};
    const auto at=v.flight.at(v.flown);rideBefore_=ride_;ride_.at={at.x,v.flight.height+2,at.y};ride_.eye=ride_.at-look*36;
}
void RoyaleHost::leavePlane(size_t i){
    auto& spawns=world_.spawnCatalog();auto& owner=i?bots_.bot(i-1):world_.localPlayerOwner();auto& group=spawns.groups.at(firstDropGroup+int(i));
    // The game lets nobody in over ground that kills, and the plane may be over some: he comes in over good ground, and
    // is put under the plane in the same moment.
    const auto& good=land_[size_t(uniform()*float(land_.size()))%land_.size()];
    spawns.points[group.points.front()].authoredWorld=placementTransform(V3{good.x,match_->view().flight.height,good.y},V3{0,0,0});
    owner.player.remaining=0;
    int kit=0;for(const auto& [key,name]:spawns.kits){(void)name;if(key.first==owner.player.team){kit=key.second;break;}}
    if(i){owner.requestSpawn(group.id,kit);owner.aiLifecycle.inTransition=true;} // as the strategic layer does
    else demand(world_.chooseSpawnGroup(group.id),"The player at this machine could not leave the plane");
    air_[i].state=Air::State::Out;air_[i].waited=0;
}
void RoyaleHost::glide(size_t i,SoldierPreview& soldier){
    auto& a=air_[i];const V3 at=soldier.state().object.worldPosition();
    const float height=at.y-std::max(terrain_.facetedCollisionSurfaceAt(at.x,at.z).height,terrain_.waterLevelAt(at));
    soldier.setPhysicsAwake(); // six seconds without a touch, and the game would let him hang there asleep
    if(!soldier.falling()&&!soldier.parachuteOpen()){
        // Two who touch on the way down take each other for the ground, and would stand there. No roof is that high.
        if(height>45){
            const auto v=soldier.fallVelocity();const float turn=uniform()*6.2831853f;
            soldier.jumpOut(V3{v.x+std::cos(turn)*14,-12-uniform()*14,v.z+std::sin(turn)*14});a.state=Air::State::Falling;
        }
        else{a.state=Air::State::Down;a.waited=0;soldier.landed();return;}
    }
    if(a.state==Air::State::Falling){
        if(height<a.open)(void)soldier.openCarriedParachute();
        if(soldier.parachuteOpen())a.state=Air::State::Canopy;
    }
    if(!i)return; // the player steers with his eyes, as in the original
    // Most of the way he makes before the canopy opens: under it he is slow.
    const bool canopy=a.state==Air::State::Canopy;const float drift=canopyAcross*.85f*a.open/canopyDown;
    const auto way=a.goal-flat(at);const float far=simd::length(way);if(far<1)return soldier.steerFall({0,0},.3f);
    const float speed=canopy?std::min(canopyAcross,far/std::max(.5f,height/canopyDown)):
        std::min(fallAcross,std::max(0.f,far-drift)/std::max(.5f,(height-a.open)/fallDown));
    auto wish=way/far*speed;
    for(size_t o=0;o<air_.size();++o){ // clear of the others
        const auto& other=air_[o];if(o==i||other.state<Air::State::Falling||other.state==Air::State::Down)continue;
        auto* body=o?bots_.bot(o-1).soldier():nullptr;if(!body)continue;
        const V3 apart=at-body->state().object.worldPosition();const float near=simd::length(flat(apart));
        if(near<14&&std::fabs(apart.y)<14)wish+=(near>.1f?flat(apart)/near:simd::float2{o<i?1.f:-1.f,0})*(14-near);
    }
    soldier.steerFall(wish,canopy?.12f:.3f);
}
void RoyaleHost::fly(SoldierPreview& human,const JeepLiveInput& in){
    const auto& v=match_->view();
    if(flying())lookOut(in.soldier.mouseX*3,-in.soldier.mouseY*2.5f); // degrees, as a soldier's head turns
    const bool asks=in.use||in.soldier.jump||in.soldier.parachute,asked=asks&&!asked_;asked_=asks;
    for(size_t i=0;i<air_.size();++i){
        auto& a=air_[i];
        auto& owner=i?bots_.bot(i-1):world_.localPlayerOwner();auto* soldier=i?owner.soldier():&human;
        if(a.state==Air::State::Down){ // who came down on a roof or on somebody's head may have some way to go yet
            if(a.waited<120&&++a.waited&&owner.player.alive&&soldier&&!soldier->dead()&&!soldier->seated()&&soldier->falling())
                if(soldier->openCarriedParachute())a.state=Air::State::Canopy;
            continue;
        }
        if(a.state==Air::State::Aboard){if(match_->mustJump()||(match_->mayJump()&&(i?v.flown>=a.leave:asked)))leavePlane(i);continue;}
        if(a.state==Air::State::Out){
            if(!owner.player.alive||!soldier){if(++a.waited>90)leavePlane(i);continue;}
            const auto way=v.flight.velocity(),along=simd::normalize(way),at=v.flight.at(v.flown);const float side=(i%2?1.f:-1.f)*(2+uniform()*14);
            soldier->relocateLiving(placementTransform(V3{at.x-along.x*9+along.y*side,v.flight.height-6-uniform()*9,at.y-along.y*9-along.x*side},
                V3{i?std::atan2(way.x,way.y)*57.29578f:yaw_,0,0}));
            if(!i)soldier->lookUp(pitch_); // he goes on looking where he looked
            soldier->jumpOut(V3{way.x*.8f,-4,way.y*.8f});a.state=Air::State::Falling;continue;
        }
        if(!owner.player.alive||!soldier||soldier->dead()||soldier->seated()){a.state=Air::State::Down;if(soldier)soldier->landed();continue;}
        if(!i&&asked&&a.state==Air::State::Falling)(void)soldier->openCarriedParachute();
        glide(i,*soldier);
    }
    if(!landed_&&std::none_of(air_.begin(),air_.end(),[](const Air& a){return a.state<=Air::State::Out;})){
        landed_=true;for(auto& [id,group]:world_.spawnCatalog().groups)if(id>=firstDropGroup)group.active=false;
    }
}
void RoyaleHost::gather(SoldierPreview& human){
    const auto& me=world_.playerState();
    players_[0]={me.side(),me.alive&&!human.dead(),flying()?match_->view().flight.at(match_->view().flown):flat(world_.controlledObjectWorld(human).columns[3].xyz)};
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
void RoyaleHost::send(size_t bot,simd::float2 place,Pace pace){
    auto& mind=minds_[bot];
    const float ground=terrain_.facetedCollisionSurfaceAt(place.x,place.y).height;
    mind.ordered=bots_.sendBot(bot,V3{place.x,ground,place.y},1,AiHostedRound::Pace(pace));
    mind.goal=place;mind.pace=pace;mind.since=0;mind.patience=15+uniform()*25;
}
std::optional<simd::float2> RoyaleHost::about(const RoyalePlayer& prey,float nearest,float furthest){
    for(int tries=0;tries<60;++tries){
        const float angle=uniform()*6.2831853f,out=nearest+uniform()*(furthest-nearest);
        const auto p=prey.place+simd::float2{std::cos(angle),std::sin(angle)}*out;
        if(bots_.walkable(p.x,p.y)&&match_->hurtAt(p)<=0)return p;
    }
    return {};
}
void RoyaleHost::think(size_t bot){
    auto& mind=minds_[bot];const auto& owner=bots_.bot(bot);const auto& me=players_[bot+1];
    mind.since+=.5f;
    if(!me.alive)return;
    if(air_[bot+1].state!=Air::State::Down){ // one order for the way down, or he lands with the game's own ideas
        if(!mind.ordered)if(const auto p=landIn(match_->view().circle,me.place))send(bot,*p,Pace::Run);
        return;
    }
    const bool seated=owner.soldier()->seated(),looting=match_->view().phase<RoyalePhase::Wait;
    const auto* kit=owner.hand.inventory?owner.hand.inventory->kit():nullptr;
    const auto& goal=match_->goal();
    const RoyalePlayer* prey=nullptr;float hunt=190; // the nearest of all the others
    for(const auto& o:players_)if(&o!=&me&&o.alive)if(const float far=simd::distance(o.place,me.place);far<hunt&&match_->hurtAt(o.place)<=0){hunt=far;prey=&o;}
    const bool close=prey&&hunt<(looting?9:18);
    if(simd::distance_squared(mind.spot,me.place)>3*3){mind.spot=me.place;mind.stood=0;}else mind.stood+=.5f;
    if(mind.push>0&&(mind.push-=.5f)>0)return;
    // First a real weapon, if there is one this side of the circle. With a pistol he doesn't stand and shoot at whoever
    // he sees far off, as the game's own bots would: he runs, unless somebody is upon him.
    if(!seated&&(!kit||light(kit->name))&&match_->hurtAt(me.place)<=0){
        const Loot* nearest=nullptr;float best=300;
        for(const auto& laid:loot_){
            if(!laid.bots)continue;
            // A bazooka is no use against men: only if there is nothing else about.
            const float away=simd::distance(laid.from,me.place),worth=away+(canonical(laid.kind)=="at"?120:0);if(worth>=best)continue;
            if(std::any_of(minds_.begin(),minds_.end(),[&](const Mind& o){ // somebody nearer is on his way
                return &o!=&mind&&o.kit==laid.id&&simd::distance(players_[size_t(&o-minds_.data())+1].place,laid.from)<away;}))continue;
            best=worth;nearest=&laid;
        }
        if(nearest){
            if(mind.kit!=nearest->id)mind.search=0;
            if(simd::distance(nearest->from,me.place)<arm){
                mind.search+=.5f; // the way in and up, for one who can't take it
                const V3 here=owner.controlledObject()->worldPosition();
                if(mind.search>=nearest->work&&bots_.pickUpKit(bot,simd::distance(here,nearest->at)+.5f)){mind.kit=0;mind.search=0;mind.ordered=false;return;}
            }
            const Pace pace=close?Pace::Go:Pace::Run;
            if(mind.kit!=nearest->id||!mind.ordered||mind.since>6||mind.pace!=pace){mind.kit=nearest->id;send(bot,nearest->from,pace);}
            return;
        }
    }
    mind.kit=0;
    const float away=simd::distance(me.place,goal.centre)-goal.radius*.85f;
    const bool going=mind.ordered&&simd::distance(mind.goal,goal.centre)<=goal.radius;
    if(away>0){ // later for the near, sooner for the far
        const float need=(away+goal.radius*.3f)/(seated?9.f:onFoot);const bool hurting=match_->hurtAt(me.place)>0;
        const bool late=!looting&&(need*mind.eager*1.4f+8>match_->secondsToGoal()||hurting);
        if(late){
            const Pace pace=close?Pace::Fight:hurting||need*1.2f>match_->secondsToGoal()?Pace::Run:Pace::Go;
            if(!going||mind.since>25||mind.pace!=pace)if(const auto p=going?std::optional(mind.goal):landIn(goal))send(bot,*p,pace);
            return;
        }
    }
    // A shooting match that leads nowhere: up and at him, or round him.
    if(mind.stood>7+mind.eager*3&&prey&&!seated&&!looting){
        if(const auto p=about(*prey,6,std::max(10.f,hunt*.45f))){send(bot,*p,hunt>35?Pace::Run:Pace::Go);mind.push=3+uniform()*3;mind.stood=0;return;}
    }
    const bool there=simd::distance(me.place,mind.goal)<7;
    // While everybody looks for weapons he leaves the others alone unless they come too near.
    const Pace pace=looting&&hunt>13?Pace::Quiet:Pace::Fight;
    if(mind.ordered&&mind.pace==pace&&mind.since<=mind.patience*(there?1.f:4.f))return;
    if(mind.ordered&&(mind.pace==Pace::Quiet||mind.pace==Pace::Fight)&&mind.pace!=pace&&mind.since<=mind.patience*(there?1.f:4.f)){
        const float since=mind.since,patience=mind.patience;send(bot,mind.goal,pace);mind.since=since;mind.patience=patience;return;
    }
    // Mostly he goes after somebody he could have heard, not to where the man is but to somewhere about him.
    if(!looting&&prey&&uniform()<.5f)if(const auto p=about(*prey,8,30)){send(bot,*p);mind.patience=4+uniform()*6;return;}
    if(const auto p=landIn(away>0?match_->view().circle:goal,me.place)){send(bot,*p,pace);if(looting)mind.patience*=1.6f;}
}
std::string RoyaleHost::mindOf(size_t bot)const{
    const auto& mind=minds_.at(bot);const auto& me=players_[bot+1];
    if(const auto state=air_[bot+1].state;state!=Air::State::Down)
        return state<=Air::State::Out?"in the plane":(state==Air::State::Falling?"falling, ":"under his canopy, ")+std::to_string(int(simd::distance(me.place,air_[bot+1].goal)))+" m to go";
    return std::string(mind.kit?"for a kit ":"to a place ")+std::to_string(int(simd::distance(me.place,mind.goal)))+" m away, "+
        std::to_string(int(mind.since))+" s ago"+(mind.search>0?", looking for "+std::to_string(int(mind.search))+" s":"")+(mind.ordered?"":", not ordered")+(match_->hurtAt(me.place)>0?", outside":"");
}
void RoyaleHost::step(SoldierPreview& human,const JeepLiveInput& in,float seconds){
    gather(human);
    // While the round counts down nobody can be let into the world, so the plane waits too.
    if(world_.serverGameStatus()!=1&&match_->view().flown<=0)return lookOut(in.soldier.mouseX*3,-in.soldier.mouseY*2.5f);
    const bool playing=match_->view().phase!=RoyalePhase::Over;
    match_->step(seconds,players_);fly(human,in);
    if(match_->view().phase==RoyalePhase::Over){
        // A moment with the winner before the level is put away.
        if(playing)after_=8;
        else if(after_>0&&(after_-=seconds)<=0){
            int team=0;for(size_t i=0;i<players_.size();++i)if(players_[i].side==match_->view().winner)team=i?bots_.bot(i-1).player.team:world_.playerState().team;
            world_.conquestState()->finishExternalObjective(std::clamp(team,0,2));
        }
        return;
    }
    if(tick_%15==0){
        loot_.clear();const V3 here=world_.controlledObjectWorld(human).columns[3].xyz;
        for(const auto& laid:world_.droppedSoldierKits()){
            if(!laid.definition||light(laid.definition->name))continue;
            Loot l;l.id=laid.identity;l.at=laid.world.columns[3].xyz;l.from=flat(l.at);l.kind=laid.definition->type;
            l.bots=canonical(l.kind)!="rocketpack"; // they can't fly one
            if(const auto room=laid_.find(l.id);room!=laid_.end()){
                const auto& r=rooms_[room->second];l.work=r.work;if(r.from)l.from=*r.from;else l.bots=false;
                if(players_[0].alive&&simd::distance_squared(l.at,here)<12*12)l.bots=false; // never out of somebody's sight
            }
            loot_.push_back(std::move(l));
        }
    }
    kitNear_.clear();
    if(players_[0].alive&&!human.seated()&&air_[0].state==Air::State::Down){
        float best=kitReach*kitReach;const V3 here=world_.controlledObjectWorld(human).columns[3].xyz;
        for(const auto& laid:loot_)if(const float away=simd::distance_squared(laid.at,here);away<best){best=away;kitNear_=laid.kind;}
    }
    hurt(human);
    for(size_t i=0;i<minds_.size();++i)if((tick_+i)%15==0)think(i);
    ++tick_;
}
}
