// SPDX-License-Identifier: GPL-3.0-or-later
#include "team_skin.hpp"
#include "vehicle_console_enums.hpp"
#include "hud_profile.hpp"
#include "gameplay_hud_layout.hpp"
#include "console_reused_float.hpp"
#include "binary.hpp"
#include "jeep_live.hpp"
#include "ai_server_spawn_selection.hpp"
#include "ai_startup.hpp"
#include "level_object_scripts.hpp"
#include <set>
#include <cmath>
#include <sstream>
namespace bf {
namespace {
std::string trim(std::string s){const auto a=s.find_first_not_of(" \r\n\t");if(a==std::string::npos)return {};s=s.substr(a,s.find_last_not_of(" \r\n\t")-a+1);if(s.size()>=2&&s.front()=='"'&&s.back()=='"')s=s.substr(1,s.size()-2);return s;}
template<class F>void commands(const std::string& text,F f){std::istringstream lines(text);std::string line;bool comment=false;while(std::getline(lines,line)){std::istringstream in(line);std::string cmd;in>>cmd;cmd=canonical(cmd);if(cmd=="beginrem"){comment=true;continue;}if(cmd=="endrem"){comment=false;continue;}if(comment||cmd.empty()||cmd=="rem")continue;std::string args;std::getline(in,args);f(cmd,trim(args));}}
using Fields=std::map<std::string,std::string>;
std::map<std::string,Fields> hudTemplates(Vfs& files,const std::string& level,const std::set<std::string>& wanted) {
    std::map<std::string,Fields> result;Fields* active=nullptr;
    // Battlefield Vietnam spells the soldier's pose icons without "set" (ObjectTemplate.soldierStandingIcon).
    static const std::set<std::string> indexed{"setkiticon","setkitname","setkitactivename"};
    static const std::set<std::string> scalar{"sethealthbaricon","sethealthbarfullicon","setteamflagicon",
        "setsoldierstandingicon","setsoldiercrouchicon","setsoldierproneicon",
        "soldierstandingicon","soldiercrouchicon","soldierproneicon","teamflagicon"};
    AiStartupConsole console([&](const std::string& path)->std::optional<std::string>{
        if(!files.contains(path))return {};return files.text(path);
    },[&](const AiStartupCommand& cmd){
        const auto key=canonical(cmd.name);const auto& args=cmd.args;
        if(key=="objecttemplate.create"&&args.size()==2) {
            const auto name=canonical(args[1]);active=nullptr;
            if(wanted.count(name)) {
                auto [it,inserted]=result.try_emplace(name);
                if(inserted){active=&it->second;(*active)["type"]=canonical(args[0]);}
            }
        }else if(key=="objecttemplate.active"&&args.size()==1) {
            auto found=result.find(canonical(args.front()));active=found==result.end()?nullptr:&found->second;
        }else if(active&&key.rfind("objecttemplate.",0)==0) {
            const auto field=key.substr(15);
            if(indexed.count(field)&&args.size()==2) {
                std::istringstream in(args[0]);int index;
                if(in>>index)active->emplace(field+"/"+std::to_string(index),args[1]);
            }else if(scalar.count(field)&&args.size()==1)(*active)[field]=args[0];
        }
        return AiStartupCommandResult{AiStartupCommandStatus::Applied,{}};
    });
    console.relativePaths=true;console.constant=originalAiStartupConstant;
    console.readProperty=[&](const std::string& name){return files.levelScriptMode.readProperty(name);};
    console.projectCommand=[&](const std::string& key){
        if(key=="objecttemplate.create"||key=="objecttemplate.active")return true;
        if(!active||key.rfind("objecttemplate.",0)!=0)return false;
        const auto field=key.substr(15);return indexed.count(field)||scalar.count(field);
    };
    // Level Init runs first. A later duplicate clears the active template
    // and cannot overwrite the registered provider's UI metadata.
    runLevelObjectScripts(files,level,console);
    std::vector<AiObjectConEntry> sources;
    for(const auto& name:files.names())if(name.rfind("objects/",0)==0)sources.push_back({name,true});
    for(const auto& name:originalAiObjectConOrder("",sources,false))console.run({name});
    return result;
}
std::string value(const Fields& fields,const char* key){
    auto i=fields.find(key);
    if(i==fields.end()&&std::string(key).rfind("set",0)==0)i=fields.find(std::string(key).substr(3)); // BFV's spelling
#ifdef OPENBF42_BFV
    if(i==fields.end())return {}; // BFV drops some of BF1942's HUD icons (the kit health bars, the team flag)
#endif
    demand(i!=fields.end(),"Original kit/soldier HUD property missing");return i->second;}
std::string indexed(const Fields& fields,const char* key,int wanted){
    const auto found=fields.find(std::string(key)+"/"+std::to_string(wanted));
    // getKitIcon0xf380c/getKitName0xf3914/getKitActiveName0xf3a1c
    // return an empty std::string when their independent index is absent.
    return found==fields.end()?std::string():found->second;
}
}
KitMenuProfile KitMenuProfile::load(Vfs& v,const std::string& levelPrefix) {
    auto prefix=canonical(levelPrefix);if(!prefix.empty()&&prefix.back()!='/')prefix+='/';KitMenuProfile profile;std::map<int,std::string> soldierNames;
    commands(v.text(prefix+"init.con"),[&](auto cmd,auto args){
        if(cmd=="game.setkit"){std::istringstream in(args);int team=0,index=-1;std::string name;demand(bool(in>>team>>index>>name),"Invalid original level kit binding");MenuKit kit;kit.objectTemplate=canonical(name);profile.teams[team].emplace(index,std::move(kit));}
        else if(cmd=="game.setteamskin"){demand(args.find_first_not_of(" \t")!=std::string::npos,"Invalid original soldier binding");if(auto skin=teamSkinArguments(args))soldierNames[skin->first]=canonical(skin->second);}
    });
    std::set<std::string> wanted;for(const auto& [team,kits]:profile.teams)for(const auto& [i,k]:kits)wanted.insert(k.objectTemplate);
    for(const auto& [team,name]:soldierNames)wanted.insert(name);
    const auto definitions=hudTemplates(v,prefix.substr(0,prefix.size()-1),wanted);
    for(auto& [team,kits]:profile.teams)for(auto& [i,kit]:kits){const auto found=definitions.find(kit.objectTemplate);demand(found!=definitions.end()&&found->second.at("type")=="kit",("Original level kit template missing: "+kit.objectTemplate).c_str());const auto& f=found->second;kit.icon=indexed(f,"setkiticon",i);kit.name=indexed(f,"setkitname",i);kit.activeName=indexed(f,"setkitactivename",i);kit.healthEmpty=value(f,"sethealthbaricon");kit.healthFull=value(f,"sethealthbarfullicon");}
    for(const auto& [team,name]:soldierNames){const auto found=definitions.find(name);demand(found!=definitions.end(),"Original soldier HUD template missing");const auto& f=found->second;auto& icons=profile.soldiers[team];icons.teamFlag=value(f,"setteamflagicon");icons.pose={value(f,"setsoldierstandingicon"),value(f,"setsoldiercrouchicon"),value(f,"setsoldierproneicon")};}
    for(const auto& texture:profile.textures())(void)SpawnMenuProfile::textureAsset(v,texture);
    return profile;
}
bool KitMenuProfile::hasKit(int team,int index) const {
    const auto found=teams.find(team);return found!=teams.end()&&found->second.count(index)!=0;
}
void KitMenuProfile::bind(SpawnMenuView& view,int selectedKit,const std::array<int,5>& counts) const {
    const auto& kits=teams.at(view.team);demand(hasKit(view.team,selectedKit),"Selected kit is not declared for this team");view.includeKitPanel=true;view.numbers["Kit/SelectedKit"]=float(selectedKit);
    static const char* classes[]={"Scout","Assault","AT","Medic","Engineer"};
    // SpawnInterface::update still publishes five legacy variable rows. Custom
    // authored rows can select other registered indexes and supply literal art.
    for(int i=0;i<5;++i){const auto suffix=std::to_string(i+1);auto found=kits.find(i);
        if(found!=kits.end()){const auto& kit=found->second;view.strings["Kit/Icons/KitIcon"+suffix]=kit.icon;view.strings["Kit/Strings/KitName"+suffix]=kit.name;view.strings["Kit/Strings/ActiveKitName"+suffix]=kit.activeName;}
        view.numbers[std::string("Kit/NrOf")+classes[i]]=float(counts[i]);
    }
    for(const auto& [team,soldier]:soldiers)view.strings[team==1?"ChangeTeam/AxisTeamFlag":"ChangeTeam/AlliedTeamFlag"]=soldier.teamFlag;
}
std::vector<std::string> KitMenuProfile::textures() const {std::set<std::string> out;for(const auto& [team,kits]:teams){(void)team;for(const auto& [index,k]:kits){(void)index;out.insert(k.icon);out.insert(k.healthEmpty);out.insert(k.healthFull);}}for(const auto& [team,icons]:soldiers){(void)team;out.insert(icons.teamFlag);out.insert(icons.pose.begin(),icons.pose.end());}out.erase("");return {out.begin(),out.end()};}
void KitMenuInteraction::move(const SpawnMenuFrame& frame,float x,float y) {
    int hit=-1;for(const auto& button:frame.buttons)if(button.selectedKit>=0&&button.contains(x,y)){hit=button.selectedKit;break;}
    if(hit!=pointerKit){pointerKit=hit;hoverKit=hit;}
}
bool KitMenuInteraction::select(const SpawnMenuButton& button) {
    if(button.selectedKit<0||(button.action!="Kit/OnKitSelect"&&!button.numericWrites.count("Kit/SelectedKit")))return false;
    selectedKit=button.selectedKit;hoverKit=-1;return true;
}
void KitMenuInteraction::bind(SpawnMenuView& view) const {
    view.numbers["Kit/SelectedKit"]=float(selectedKit);
    static const char* classes[]={"Scout","Assault","AT","Medic","Engineer"};
    for(int i=0;i<5;++i)view.numbers[std::string("Kit/MouseOver/MouseOver")+classes[i]]=hoverKit==i;
}
std::array<int,5> originalKitClassCounts(int localId,int team,const std::vector<KitClassParticipant>& roster){
    std::array<int,5> counts{};
    for(const auto& p:roster)if(p.playerId!=localId&&p.team==team&&p.hasPrimarySoldier){
        // Original has five counters; a custom extra class has no legacy row.
        if(p.kitClass>=0&&p.kitClass<int(counts.size()))++counts[p.kitClass];
    }
    return counts;
}
std::array<int,5> originalKitClassCounts(const SoldierPlayerOwner& local,const std::vector<const SoldierPlayerOwner*>& roster){
    std::vector<KitClassParticipant> inputs;
    for(const auto* owner:roster)if(owner)inputs.push_back({owner->player.id,owner->player.team,owner->primarySoldierKitClass,
        owner->soldier()&&!owner->soldier()->removed()});
    return originalKitClassCounts(local.player.id,local.player.team,inputs);
}
void HudProfile::updateCrew(VehicleHudCrewState& state,float seconds,bool shown)const{
    for(const auto& entry:crew_.numericDefaults())state.numbers.emplace(entry);
    state.numbers["Vehicle/ShowVehicleIcon"]=shown;
    crew_.updateNumbers(state.numbers,seconds,{});
}
HudProfile HudProfile::fromMenu(const Bytes& bytes){HudProfile out;out.health_=SpawnMenuProfile::healthFromMenu(bytes);out.selection_=SpawnMenuProfile::weaponSelectionFromMenu(bytes);out.scope_=SpawnMenuProfile::scopeFromMenu(bytes);out.recovery_=SpawnMenuProfile::recoveryFromMenu(bytes);out.supply_=SpawnMenuProfile::supplyFromMenu(bytes);out.flag_=SpawnMenuProfile::nearbyFlagFromMenu(bytes);out.turret_=SpawnMenuProfile::turretFromMenu(bytes);out.crew_=SpawnMenuProfile::vehiclePlayersFromMenu(bytes);return out;}
HudProfile HudProfile::load(Vfs& v){return fromMenu(v.read("menu/ingame"));}
std::vector<std::string> HudProfile::textures() const {auto a=health_.textures(),b=selection_.textures(),c=scope_.textures(),d=recovery_.textures();std::set<std::string> all(a.begin(),a.end());all.insert(b.begin(),b.end());all.insert(c.begin(),c.end());all.insert(d.begin(),d.end());auto e=supply_.textures();all.insert(e.begin(),e.end());for(const auto* p:{&flag_,&turret_,&crew_}){auto f=p->textures();all.insert(f.begin(),f.end());}return {all.begin(),all.end()};}
std::vector<std::string> HudProfile::fonts() const {auto a=health_.fonts(),b=selection_.fonts(),c=scope_.fonts(),d=recovery_.fonts();std::set<std::string> all(a.begin(),a.end());all.insert(b.begin(),b.end());all.insert(c.begin(),c.end());all.insert(d.begin(),d.end());auto e=supply_.fonts();all.insert(e.begin(),e.end());auto f=crew_.fonts();all.insert(f.begin(),f.end());return {all.begin(),all.end()};}
VehicleHudDefinition VehicleHudDefinition::fromProperties(const std::map<std::string,std::string>& properties) {
    VehicleHudDefinition out;
    auto string=[&](const char* name,std::string& target){if(auto i=properties.find(name);i!=properties.end())target=trim(i->second);};
    auto bar=[&](const char* name){
        auto i=properties.find(name);if(i==properties.end())return 0;
        return originalAmmoBarValue(i->second);
    };
    string("setvehicleicon",out.icon);string("setprimaryammoicon",out.primaryAmmoIcon);string("setsecondaryammoicon",out.secondaryAmmoIcon);
    if(auto i=properties.find("setnumberofweaponicons");i!=properties.end()){std::istringstream in(i->second);demand(bool(in>>out.weaponIcons),"Invalid original weapon-icon count");}
    if(auto i=properties.find("setvehicleiconpos");i!=properties.end()){
        const auto position=originalConsoleReusedFloatComponents<2>(i->second,"ObjectTemplate.setVehicleIconPos");
        out.positionX=position[0];out.positionY=position[1];
    }
    if(auto i=properties.find("sethasturreticon");i!=properties.end())out.hasTurretIcon=std::stoi(i->second)!=0;
    out.primaryAmmoBar=bar("setprimaryammobar");out.secondaryAmmoBar=bar("setsecondaryammobar");
    return out; // PlayerControlObjectTemplate0x159074: empty strings, zero integers/position.
}
VehicleTurretHud vehicleTurretHud(const VehicleHudDefinition& definition,int cameraMode,
    simd::float4x4 world,simd::float3 direction) {
    VehicleTurretHud result;result.visible=cameraMode==3&&definition.hasTurretIcon;
    if(!result.visible)return result;
    const auto dot=[&](simd::float3 axis){return std::fma(direction.z,axis.z,std::fma(direction.x,axis.x,direction.y*axis.y));};
    const float forward=dot(world.columns[2].xyz),right=dot(world.columns[0].xyz);
    result.rotation=-float(std::atan2(double(-right),double(forward)));
    return result;
}
std::vector<VehicleHudSeat> vehicleHudSeatSnapshot(const JeepLiveWorld& world,
        const std::function<std::string(int)>& playerName){
    std::vector<VehicleHudSeat> result;if(!world.driving())return result;
    const auto model=*world.drivenModel(),control=*world.occupiedControlNode();
    const auto& local=world.localPlayerOwner();auto& graph=world.dynamics(model).graph;
    auto positions=[&](const auto& vehicles){for(const auto& vehicle:vehicles)if(vehicle->modelIndex==model)
        for(const auto& position:vehicle->positions){
            const auto& seat=position.definition;
            const auto metadata=VehicleHudDefinition::fromProperties(graph.model.nodes.at(seat.owner).properties);
            const bool occupied=world.hostedPlacements?world.hostedPlacements->seatOccupied(graph,seat.owner):seat.owner==control;
            const auto* player=world.hostedPlacements?world.hostedPlacements->occupyingPlayer(graph.nodes.at(seat.owner)->object):
                (occupied?&local:nullptr);
            result.push_back({seat.id,metadata.positionX,metadata.positionY,occupied,player!=nullptr,
                player==&local,player&&player->player.team==local.player.team,player&&playerName?playerName(player->player.id):std::string{},player?player->player.id:-1});
        }};
    positions(world.jeeps);positions(world.planes);positions(world.mounts);return result;
}
void bindVehicleHud(SpawnMenuView& view,const VehicleHudDefinition& definition,
    const std::vector<VehicleWeaponHudSample>& weapons,std::vector<VehicleHudSeat> seats) {
    auto& n=view.numbers;
    n["Ammo/NumberOfWeaponIcons"]=float(definition.weaponIcons);
    n["Ammo/PrimaryAmmoBar"]=float(definition.primaryAmmoBar);n["Ammo/SecondaryAmmoBar"]=float(definition.secondaryAmmoBar);
    view.strings["Ammo/PrimaryAmmoIcon"]=definition.primaryAmmoIcon;view.strings["Ammo/SecondaryAmmoIcon"]=definition.secondaryAmmoIcon;
    // Clear absent native inputs instead of displaying serialized menu-preview
    // values. Supported live weapons replace every relevant binding below.
    for(const auto* binding:{"PrimaryAmmo","PrimaryAmmoText","MaxPrimaryAmmo","PrimaryMag","SecondaryAmmo","SecondaryAmmoText","MaxSecondaryAmmo",
        "UnlimitedPrimaryAmmo","UnlimitedSecondaryAmmo","ReloadTime","ReloadTimeSecondary"})n[std::string("Ammo/")+binding]=0;
    n["Overheat/OverHeat"]=0;n["Recover/ShowRecover"]=0;
    std::string previous;unsigned accepted=0;bool heatAvailable=false;
    for(const auto& weapon:weapons) {
        if(weapon.templateName==previous)continue;
        previous=weapon.templateName;heatAvailable=weapon.available&&weapon.hasFiringTimers;
        if(!weapon.available){
            n[accepted==0?"Ammo/PrimaryAmmoBar":"Ammo/SecondaryAmmoBar"]=0;
            if(++accepted==2)break;
            continue;
        }
        const auto prefix=std::string("Ammo/")+(accepted==0?"Primary":"Secondary");
        n[prefix+"Ammo"]=float(weapon.totalAmmo);n[prefix+"AmmoText"]=float(weapon.currentAmmo);
        n[accepted==0?"Ammo/MaxPrimaryAmmo":"Ammo/MaxSecondaryAmmo"]=float(weapon.maximumAmmo);
        n[accepted==0?"Ammo/UnlimitedPrimaryAmmo":"Ammo/UnlimitedSecondaryAmmo"]=weapon.unlimited;
        if(accepted==0)n["Ammo/PrimaryMag"]=float(weapon.magazinesRemaining);
        if(!weapon.hasFiringTimers){
            auto& bar=n[accepted==0?"Ammo/PrimaryAmmoBar":"Ammo/SecondaryAmmoBar"];
            if(bar==2||bar==3)bar=1;
            if(bar==4||bar==5)bar=0;
            if(++accepted==2)break;
            continue;
        }
        // updateAmmoBar0x46b32c..0x46b394: single-precision division/subtract,
        // reload wins, then the firing interval; both comparisons are strict.
        const float ratio=weapon.reloadRemaining>.1f?weapon.reloadRemaining/weapon.reloadTime:
            (weapon.fireRemaining>.1f?weapon.fireRemaining/weapon.firePeriod:0.f);
        n[accepted==0?"Ammo/ReloadTime":"Ammo/ReloadTimeSecondary"]=1.f-ratio;
        n["Overheat/OverHeat"]=weapon.heat; // One shared binding, last accepted weapon.
        if(++accepted==2)break;
    }
    // Native capability boundary: rejected weapon lifecycles do not have a
    // live FireArms state. Keep their authored icon, but never
    // manufacture an empty-ammo count or ready timer from absent inputs.
    if(accepted<2)n["Ammo/SecondaryAmmoBar"]=0;
    if(accepted==0)n["Ammo/PrimaryAmmoBar"]=0;
    if(!heatAvailable)for(const auto* binding:{"Ammo/PrimaryAmmoBar","Ammo/SecondaryAmmoBar"}){
        if(n[binding]==2)n[binding]=1;else if(n[binding]==4)n[binding]=0;
    }
    std::stable_sort(seats.begin(),seats.end(),[](const auto& a,const auto& b){return a.id<b.id;});
    // outputVehicleOccupiedStatus0x46ba84 keeps the PCO-map ordinal in the
    // label and row, including gaps. It clears all seven registered text rows.
    for(unsigned i=0;i<7;++i){
        std::string text;if(i<seats.size()&&seats[i].occupied&&seats[i].hasPlayer)
            text="("+std::to_string(i+1)+") "+seats[i].playerName;
        view.strings["Vehicle/VehiclePlayers/VehiclePlayersText"+std::to_string(i+1)]=std::move(text);
    }
    // updateVehicleOccupiedStatus0x46bd08 clears ten slots, then walks getPcos'
    // ordered map. The menu's marker index is the ordinal, not the PCO ID.
    for(unsigned i=0;i<10;++i) {
        const auto suffix=std::to_string(i+1);int state=0,x=0,y=0;
        if(i<seats.size()) {
            const auto& seat=seats[i];x=int(seat.x);y=int(seat.y); // PPC fctiwz.
            if(x!=0||y!=0)state=!seat.occupied?2:(!seat.hasPlayer?0:(seat.localPlayer?1:(seat.sameTeam?3:4)));
        }
        n["Vehicle/VehiclePos/VehiclePosX"+suffix]=float(x);n["Vehicle/VehiclePos/VehiclePosY"+suffix]=float(y);
        n["Occupied/OccupiedData/"+std::to_string(i)]=float(state);
    }
}
SoldierAmmoHudDefinition SoldierAmmoHudDefinition::fromProperties(const std::map<std::string,std::string>& p) {
    SoldierAmmoHudDefinition d;
    auto string=[&](const char* key,std::string& target){if(auto i=p.find(key);i!=p.end())target=trim(i->second);};
    auto integer=[&](const char* key,int& target){if(auto i=p.find(key);i!=p.end())target=std::stoi(i->second);};
    if(auto i=p.find("sethudammotype");i!=p.end())d.type=originalHudAmmoTypeValue(i->second);
    string("setammobar",d.bar);string("setammobarfill",d.fill);string("setammoicon",d.icon);integer("setammobarsize",d.barSize);
    // Retail setAmomBar* misspellings have no registered ammoBar* property.
    // Keep the original constructor defaults rather than correcting the asset.
    integer("setammobarposx",d.x);integer("setammobarposy",d.y);integer("setammobartextposx",d.textX);integer("setammobartextposy",d.textY);
    if(auto i=p.find("sethasmag");i!=p.end())d.hasMag=std::stoi(i->second)!=0;
    return d;
}
void bindSoldierAmmoHud(SpawnMenuView& view,const SoldierAmmoHudDefinition& d,const VehicleWeaponHudSample& ammo) {
    // SoldierAmmo::setSoldierAmmoData0x4336bc and setPrimaryAmmo0x4337d0.
    view.numbers["Ammo/AmmoType"]=float(d.type);
    const std::string prefix="Ammo/SoldierAmmo/";
    for(const auto& [key,value]:std::map<std::string,int>{{"SoldierAmmoBarSize",d.barSize},{"SoldierAmmoPosX",d.x},{"SoldierAmmoPosY",d.y},
        {"SoldierAmmoTextPosX",d.textX},{"SoldierAmmoTextPosY",d.textY},{"SoldierAmmoHasMag",d.hasMag}})view.numbers[prefix+key]=float(value);
    view.strings[prefix+"SoldierAmmoBar"]=d.bar;view.strings[prefix+"SoldierAmmoBarFill"]=d.fill;view.strings[prefix+"SoldierAmmoIcon"]=d.icon;
    view.numbers["Ammo/PrimaryAmmo"]=float(ammo.currentAmmo);view.numbers["Ammo/MaxPrimaryAmmo"]=float(ammo.maximumAmmo);
    view.numbers["Ammo/PrimaryMag"]=float(ammo.magazinesRemaining);
    view.numbers["Overheat/OverHeat"]=ammo.heat;view.numbers["Recover/ShowRecover"]=0;
}
void bindWeaponSelectionHud(SpawnMenuView& view,bool visible,int highlighted,int active,const std::vector<std::string>& icons){
    // Weapon::registerMenuData/updateWeaponIcons: list order is the icon
    // index, including icons for items whose action is not yet implemented.
    view.numbers["Weapon/SelectingWeapon"]=visible;view.numbers["Weapon/WeaponSelect"]=float(highlighted);
    view.numbers["Weapon/ActiveWeapon"]=float(active);view.numbers["Weapon/NumberOfItems"]=float(icons.size());
    for(unsigned i=0;i<10;++i)view.strings["Weapon/Icon/WeaponIcon"+std::to_string(i+1)]=i<icons.size()?icons[i]:"";
}
std::vector<std::string> ScopeHudView::textures() const {
    std::set<std::string> out{scopeIcon,sightIcon};out.erase("");return {out.begin(),out.end()};
}
void bindScopeHud(SpawnMenuView& view,const ScopeHudView& scope) {
    view.numbers["CrossHair/ShowCrossHair"]=scope.showCrossHair;
    view.numbers["Submarine/ShowPeriscope"]=scope.showPeriscope;
    view.numbers["CrossHair/ScopeIndex"]=float(scope.scopeIndex);
    view.numbers["CrossHair/SniperSight"]=scope.sniperSight;
    view.strings["CrossHair/ScopeIcon"]=scope.scopeIcon;
    view.strings["CrossHair/SightIcon"]=scope.sightIcon;
}
SpawnMenuFrame HudProfile::paintScope(const ScopeHudView& scope) const {
    SpawnMenuView view;view.shown=false;bindScopeHud(view,scope);return scope_.paint(view);
}
SpawnMenuFrame HudProfile::paint(const HudView& state,const KitMenuProfile& kits,bool includeScope,float edgeGutter) const {
    SpawnMenuView view;view.shown=false;view.alive=state.alive;view.team=state.team;
    SpawnMenuFrame frame;if(includeScope)frame=paintScope(state.scope);
    auto append=[&](const SpawnMenuFrame& part){frame.draws.insert(frame.draws.end(),part.draws.begin(),part.draws.end());};
    bindWeaponSelectionHud(view,state.selectingWeapon,state.highlightedWeapon,state.activeWeapon,state.weaponIcons);
    // Original proximity icons precede weapon chooser/health in menu traversal.
    view.numbers["ShowHealIcon"]=state.alive&&state.nearHealing;
    view.numbers["ShowReloadIcon"]=state.alive&&state.nearAmmunition;
    view.numbers["ShowRepairIcon"]=state.alive&&state.nearRepair;
    view.numbers["ShowFlagIcon"]=state.nearCapturableFlag;
    // CTF: the flag the local player carries (0 in Conquest, where no flag is carried).
    view.numbers["AxisFlagIcon"]=state.carriedFlagTeam==1;view.numbers["AlliedFlagIcon"]=state.carriedFlagTeam==2;
    append(moveHudPanel(flag_.paint(view),edgeGutter));
    append(moveHudPanel(supply_.paint(view),edgeGutter));
    append(selection_.paint(view));
    // Full original traversal paints scope, MapPath, chooser, health, then
    // recovery. The viewer inserts its external map after paintScope().
    auto finish=[&]{bindRecoveryHud(view,state.recovery);append(alignHudEquipment(recovery_.paint(view),edgeGutter));return frame;};
    // The chooser's serialized CullNode has only SelectingWeapon as its
    // condition. Weapon::hide changes enabled, not retained selection.
    if(!state.alive||(state.spawnMenu&&state.spawnPanelReady))return finish();
    const auto* kit=state.heldKit;
    if(!kit&&kits.hasKit(state.team,state.kit))kit=&kits.teams.at(state.team).at(state.kit);
    demand((kit||state.occupied)&&state.pose<3,"Invalid soldier HUD appearance or undeclared kit");
    view.numbers["Soldier/ShowSoldierIcon"]=kit!=nullptr;view.numbers["Vehicle/ShowVehicleIcon"]=state.occupied&&!state.spawnMenu;
    view.numbers["Soldier/SoldierHitPoints"]=state.soldierHitPoints;view.numbers["Soldier/SoldierMaxHitPoints"]=state.soldierMaxHitPoints;
    // updateHud0x41df58..0x41dfec subtracts the critical threshold from
    // BOTH values; the empty bar therefore marks critical burning damage.
    view.numbers["Vehicle/VehicleHitPoints"]=state.vehicleHitPoints-state.vehicleCriticalDamage;view.numbers["Vehicle/VehicleMaxHitPoints"]=state.vehicleMaxHitPoints-state.vehicleCriticalDamage;
    if(kit){
        view.strings["Soldier/SoldierHealthBarIcon"]=kit->healthEmpty;view.strings["Soldier/SoldierHealthBarFullIcon"]=kit->healthFull;
        view.strings["Soldier/SoldierIcon"]=kits.soldiers.at(state.team).pose[state.occupied?0:state.pose];
    }
    view.strings["Vehicle/VehicleIcon"]=state.vehicleIcon;
    bindVehicleHud(view,state.vehicle,state.weapons,state.seats);
    view.numbers["Weapon/ShowWeaponIcon"]=state.hasSoldierWeapon&&!state.occupied&&!state.spawnMenu;
    view.numbers["Ammo/AmmoType"]=0;
    if(state.hasSoldierWeapon&&!state.occupied)bindSoldierAmmoHud(view,state.soldierWeapon,state.soldierAmmo);
    view.numbers["Vehicle/ShowTurretIcon"]=state.turret.visible;
    view.numbers["IconLookRotation"]=state.turret.rotation;
    append(turret_.paint(view));
    // Vehicle/ShowVehicleIcon owns its own Recover/ShowRecover color branches.
    bindRecoveryHud(view,state.recovery);
    append(alignHudEquipment(health_.paint(view),edgeGutter));
    view.numbers["Vehicle/ShowVehiclePlayers"]=state.occupied&&state.vehiclePlayersVisible;
    append(alignHudEquipment(crew_.paint(view),edgeGutter));return finish();
}
}
