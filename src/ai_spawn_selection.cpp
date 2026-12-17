// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_spawn_selection.hpp"
#include "ai_strategic_spawn.hpp"
#include "binary.hpp"
#include <cmath>
#include <sstream>
namespace bf {
namespace {
std::string lower(std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;}
int number(const std::string& s){std::istringstream in(s);int value=0;demand(bool(in>>value),"Invalid original AI kit integer");return value;}
int add32(int a,int b){const uint32_t n=uint32_t(a)+uint32_t(b);return n<=0x7fffffff?int(n):int(int64_t(n)-0x100000000LL);}
int sub32(int a,int b){const uint32_t n=uint32_t(a)-uint32_t(b);return n<=0x7fffffff?int(n):int(int64_t(n)-0x100000000LL);}
float nonnegative(float value){return 0.f<value?value:0.f;}
}
int originalAiKitType(const std::string& name){
    static const std::array<std::string,6> names={"Scout","Assault","AT","Medic","Engineer","RocketPack"};
    for(int i=0;i<6;++i)if(name==names[i]||name=="KT"+names[i]||name==std::to_string(i))return i;
    return 6;
}
AiCommandResult AiKitRegistry::command(const std::string& name,const std::vector<std::string>& args,AiDeclarationSource source){
    auto result=[&](AiCommandStatus s,const std::string& m){return AiCommandResult{s,source.file+":"+std::to_string(source.line)+": "+name+": "+m};};
    const auto command=lower(name);
    if(command.rfind("kittemplate.",0))return result(AiCommandStatus::Unsupported,"not an admitted KitTemplate command");
    try{
        if(command=="kittemplate.create"){
            demand(args.size()==2,"Expected KitTemplate name and type");const int type=originalAiKitType(args[1]);
            if(type==6)return result(AiCommandStatus::Rejected,"KTNoKit cannot be created"); // retains previous active
            if(names_.count(args[0])){active_.reset();return result(AiCommandStatus::Rejected,"KitTemplate already exists");}
            auto kit=std::make_shared<AiKitTemplate>();kit->name=args[0];kit->type=type;kit->source=source;
            names_.emplace(kit->name,kit);types_[type]=kit;active_=std::move(kit);return {};
        }
        if(command=="kittemplate.active"){
            demand(args.size()==1,"Expected active KitTemplate name");auto found=names_.find(args[0]);active_=found==names_.end()?nullptr:found->second;return {};
        }
        if(command!="kittemplate.setstrategicstrength"&&command!="kittemplate.setbattlestrength"&&command!="kittemplate.setallowedallied"&&command!="kittemplate.setallowedaxis")return result(AiCommandStatus::Unsupported,"unrecovered KitTemplate command");
        demand(bool(active_),"No active KitTemplate");
        if(command=="kittemplate.setstrategicstrength"){
            demand(args.size()==2,"Expected strategic type and integer strength");const int i=number(args[0]);demand(i>=0&&i<2,"Native guard: strategic type out of bounds");active_->strategicStrength[i]=number(args[1]);
        }else if(command=="kittemplate.setbattlestrength"){
            demand(args.size()==2,"Expected combat type and integer strength");const int i=originalAiCombatStrengthType(args[0]);demand(i>=0&&i<6,"Native guard: combat type out of bounds");active_->battleStrength[i]=number(args[1]);
        }else{
            demand(args.size()==1&&(args[0]=="0"||args[0]=="1"),"Expected admitted boolean 0 or 1");
            if(command=="kittemplate.setallowedallied")active_->allowedAllied=args[0]=="1";else active_->allowedAxis=args[0]=="1";
        }
        return {};
    }catch(const std::exception& e){return result(AiCommandStatus::Rejected,e.what());}
}
const AiKitTemplate* AiKitRegistry::named(const std::string& name)const{auto i=names_.find(name);return i==names_.end()?nullptr:i->second.get();}
std::array<const AiKitTemplate*,6> AiKitRegistry::byType()const{std::array<const AiKitTemplate*,6> out{};for(unsigned i=0;i<6;++i)out[i]=types_[i].get();return out;}
bool AiKitRegistry::initializeFromUnit(int type,const std::array<int,6>& battle){
    demand(type>=0&&type<=6,"Kit initialization outside the original types");
    if(type==6||!types_[size_t(type)])return false; // the bots were never told about this kind, such as the rocket pack
    auto& kit=*types_[size_t(type)];if(kit.initialized)return false;
    kit.battleStrength=battle;kit.initialized=true;return true; // 66be7c..66bf0c
}
std::array<float,6> originalAiArmourClassValues(){return {1,3,8,15,1,6};}
float originalAiKitSpawnWeight(const std::array<float,6>& weights,const std::array<int,6>& battle,const std::array<float,6>& armour){
    float total=1;
    for(unsigned i=0;i<6;++i){float value=float(battle[i])*weights[i];value*=armour[i];value*=value;total+=value;}
    return total;
}
namespace {
class SpawnReservationAccess {
    const AiSpawnEnvironment& environment_;
    int side_;
    AiSpawnReservations* captured_;
public:
    SpawnReservationAccess(const AiSpawnEnvironment& env,int side):environment_(env),side_(side),
        captured_(env.captureReservations?env.captureReservations(side):nullptr){}
    int get(int group)const{
        if(!environment_.captureReservations)return environment_.reservedSpawns(side_,group);
        demand(captured_,"Missing captured SAI for spawn reservation read");return captured_->get(group);
    }
    void add(int group)const{
        if(!environment_.captureReservations){environment_.reserveSpawn(side_,group);return;}
        demand(captured_,"Missing captured SAI for spawn reservation");captured_->add(group);
    }
};
}
int originalAiWeightedSpawnGroup(int side,const AiSpawnEnvironment& env){
    demand(bool(env.spawnGroups)&&bool(env.groupActive)&&bool(env.groupPosition)&&bool(env.objectAtPosition)&&(bool(env.captureReservations)||(bool(env.reservedSpawns)&&bool(env.reserveSpawn)))&&bool(env.uniform),"Missing original weighted spawn providers");
    if(env.spawnGroups(side).empty())return 0;
    const auto& groups=env.spawnGroups(side);
    const SpawnReservationAccess reservations(env,side);
    struct Point {int group;float value;int units;};std::vector<Point> points;float total=0,largest=0;int units=0;
    for(int group:groups){
        if(!env.groupActive(side,group))continue;
        env.groupPosition(group); // original position projection, then a fresh query for object lookup
        const auto* object=env.objectAtPosition(env.groupPosition(group),side);if(!object)continue;
        demand(bool(object->spawnValue)&&bool(object->objectType),"Missing strategic spawn value/type provider");
        const float value=object->spawnValue(side);int count=0;
        if(object->objectType()==0){demand(bool(object->knownEmptyVehicleCount),"Missing strategic known-empty-vehicle provider");const int found=object->knownEmptyVehicleCount(side);count=sub32(found,reservations.get(group));units=add32(units,count);}
        points.push_back({group,value,count});total+=value;if(largest<value)largest=value;
    }
    if(points.empty())return 0;
    const float base=largest*.1f;
    total=std::fma(5.f*float(units),base,total);
    const float range=std::fma(base,float(points.size()),nonnegative(total));
    float remaining=std::fma(range-0.f,env.uniform(),0.f);
    int group=points.back().group;
    for(const auto& point:points){const float weight=nonnegative(std::fma(5.f*base,float(point.units),point.value))+base;remaining-=weight;if(remaining<=0){group=point.group;break;}}
    reservations.add(group);
    return group;
}
bool originalAiSelectBotSpawn(const AiBotSpawnSelection& bot,const AiSpawnEnvironment& env,
    const std::array<const AiKitTemplate*,6>& kits,const std::array<float,6>& weights,
    const std::array<float,6>& armour,AiSpawnSelectionScratch& scratch){
    if(bot.requestedGroup>0)return true;
    demand(bool(env.uniform)&&bool(env.strategicObject)&&bool(env.groupActive)&&bool(env.spawnGroups)&&(bool(env.captureReservations)||bool(env.reserveSpawn))&&bool(bot.botSpawnPoint)&&bool(bot.setSpawnTarget),"Missing original bot spawn providers");
    const auto* previous=env.uniform()>.5f?env.strategicObject(bot.previousStrategicObject):nullptr;
    unsigned write=0;float total=0;
    for(const auto* kit:kits){
        if(!kit)scratch.kitWeights[write]={-1,6};
        else if(!(bot.side==1?kit->allowedAxis:kit->allowedAllied))scratch.kitWeights[write]={-1,kit->type};
        else{const float weight=originalAiKitSpawnWeight(weights,kit->battleStrength,armour);total+=weight;scratch.kitWeights[write++]={weight,kit->type};}
    }
    float remaining=std::fma(total-0.f,env.uniform(),0.f);unsigned selected=0;
    for(;selected<6;++selected){const float weight=scratch.kitWeights[selected].weight;if(weight<0)continue;remaining-=weight;if(!(0<remaining))break;}
    if(selected>=6||scratch.kitWeights[selected].weight<0){selected=6;while(selected&&scratch.kitWeights[selected-1].weight<0)--selected;demand(selected,"Native guard: original kit selection would read before vector");--selected;}
    const int kit=scratch.kitWeights[selected].type;
    const SpawnReservationAccess reservations(env,bot.side);
    if(env.groupActive(bot.side,bot.botSpawnPoint())){reservations.add(bot.botSpawnPoint());return true;}
    const auto& groups=env.spawnGroups(bot.side);
    if(groups.empty()){bot.setSpawnTarget(-1,kit);return false;}
    int group=0;
    if(previous){
        demand(bool(previous->position)&&bool(env.groupPosition),"Missing previous strategic position provider");const auto origin=previous->position(bot.side);bool assigned=false;
        for(int candidate:groups){if(!env.groupActive(bot.side,candidate))continue;const auto p=env.groupPosition(candidate);const float x=p[0]-origin[0],y=p[2]-origin[1];const float distance=std::fma(x,x,y*y);if(distance<1000000000.f){group=candidate;assigned=true;}}
        // 6135c8..6136a4 never updates the 1e9 threshold: the last qualifying
        // entry wins. If none qualifies, retail reads unwritten r29. Repair
        // only that undefined outcome with the weighted overload's no-choice
        // contract: group 0, no reservation, no additional random draw. The
        // pending-dead roster retains this bot and retries on its next prepare.
        if(assigned)reservations.add(group);
    }else group=originalAiWeightedSpawnGroup(bot.side,env);
    bot.setSpawnTarget(group,kit);return true;
}
}
