// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_firearms151.hpp"
#include "animation_state.hpp"
#include "console_reused_float.hpp"
#include "console_vector.hpp"
#include "vehicle_console_enums.hpp"
namespace bf {
namespace {
template<class T>T* findProperty(const std::string& name,std::initializer_list<std::pair<const char*,T*>> fields){
    for(const auto& [key,value]:fields)if(name==key)return value;
    return nullptr;
}
}
bool applyOriginalFireArmsProperty151(ObjectTemplateDeclaration& definition,const std::string& prop,const AiStartupCommand& command,
    std::map<std::string,std::string>& words,std::map<std::string,OriginalConsoleBoolArgument>& bools,
    const std::function<std::shared_ptr<const AnimationStates>()>& animations){
    const auto& args=command.args;auto& field=*definition.firearms;
    auto& fire=field.fire;auto& hand=field.hand;auto& zoom=hand.zoom;auto& hud=field.ammoHud;
    auto count=[&](size_t lo,size_t hi){
        if(args.size()<lo)throw OriginalConsoleError("Too few arguments, the min no of arguments is "+std::to_string(lo)+"!");
        if(args.size()>hi)throw OriginalConsoleError("Too many arguments, the max no of arguments is "+std::to_string(hi)+"!");
    };
    auto handheld=[&]{if(!fire.handheld)throw OriginalConsoleError("Method is not active!");};
    auto name=prop;
    if(name.rfind("set",0)==0||name.rfind("get",0)==0)name.erase(0,3);
    auto scalar=[&](size_t index){return originalConsoleReusedFloatComponents<1>(args[index],prop)[0];};
    auto word=[&]{return originalRetainedConsoleWord(words,"firearms."+name,args[0]);};
    // These are registered properties. Console aliases and the zero-argument
    // getter reach the same binding across both template classes.
    if(name=="itemindex"||name=="itemtype"||name=="cantselectwhennoammo")handheld();
    auto* number=findProperty<int>(name,{
        {"itemindex",&hand.itemIndex},{"itemtype",&field.itemType},{"magsize",&fire.magazineSize},
        {"numofmag",&fire.magazines},{"magtype",&fire.magazineType},{"weaponlink",&fire.weaponLink},
        {"selectinhibitlink",&hand.linkedItem},{"guiindex",&fire.guiIndex},{"ammobarsize",&hud.barSize},{"inputfire",&field.inputFire},
        {"ammobarposx",&hud.x},{"ammobarposy",&hud.y},{"ammobartextposx",&hud.textX},{"ammobartextposy",&hud.textY}
    });
    auto* real=findProperty<float>(name,{
        {"velocity",&fire.velocity},{"roundoffire",&fire.roundsPerSecond},{"reloadtime",&fire.reloadTime},
        {"zoomfov",&zoom.fieldOfView},{"soldierzoomfov",&zoom.soldierFieldOfView},
        {"unzoombetweenfiretime",&zoom.unZoomBetweenFireTime},{"timetonotallowchange",&hand.changeInhibitTime},
        {"hideduringfiretime",&fire.hideDuringFireTime},{"firedelay",&fire.fireDelay},{"heataddwhenfire",&fire.heatPerFire},
        {"ejectcliptime",&fire.ejectClipTime},{"cooldownpersec",&fire.coolingPerSecond},{"timedelayonoverheat",&fire.overheatDelay},
        {"recoilspeed",&fire.recoilSpeed},{"recoilsize",&fire.recoilSize},{"fireingforce",&fire.firingAcceleration},{"delaytouse",&fire.delayToUse}
    });
    auto* flag=findProperty<bool>(name,{
        {"startunloaded",&fire.startUnloaded},{"fireonce",&fire.fireOnce},{"altfireonce",&fire.altFireOnce},
        {"addrootspeed",&fire.addRootSpeed},{"usescope",&zoom.useScope},{"snipersight",&zoom.sniperSight},
        {"fireincameradof",&fire.fireInCameraDof},{"autoreload",&fire.autoReload},{"hasmag",&fire.hasMag},
        {"cantselectwhennoammo",&hand.cantSelectEmpty},{"changeweaponwhennoammo",&hand.changeWeaponWhenEmpty},
        {"velocitydependentonheat",&fire.velocityDependentOnHeat},{"allowreloadonemptycliponly",&fire.reloadOnlyWhenEmpty},
        {"asynchronyfire",&fire.asynchronous},{"autofire",&field.autoFire},{"destroyvehiclewhennoammo",&fire.destroyVehicleWhenNoAmmo},
        {"disablewhenfired",&fire.disableWhenFired}
    });
    auto* text=findProperty<std::string>(name,{
        {"projectiletemplate",&fire.projectile},{"projectile2template",&fire.projectile2},
        {"visibledummyprojectiletemplate",&fire.visibleDummy},{"visiblebarreltemplate",&field.visibleBarrel},
        {"ammobar",&hud.bar},{"ammobarfill",&hud.fill},{"ammoicon",&hud.icon},
        {"crosshairicon",&field.crosshairIcon},{"scopeicon",&zoom.scopeIcon},{"sighticon",&zoom.sightIcon}
    });
    if(number||real||flag||text){
        count(0,1);if(args.empty())return true;
        if(number){
            int value;std::istringstream in(args[0]);demand(bool(in>>value),"Unestablished FireArms integer argument");*number=value;
            if(name=="inputfire")fire.input=value==8?"c_pifire":value==23?"c_pialtfire":std::to_string(value);
        }else if(real)*real=scalar(0);
        else if(flag){
            *flag=bools[name].extract(args[0]);
            if(name=="fireonce")hand.fireOnce=*flag;
            else if(name=="altfireonce")hand.altFireOnce=*flag;
            else if(name=="hasmag")hud.hasMag=*flag;
        }else *text=word();
    }else if(name=="soldierzoomposition"||name=="soldiercameraposition"||name=="rotationalspeed"){
        count(0,1);if(args.empty())return true;
        const auto xyz=originalConsoleReusedFloatComponents<3>(args[0],prop);const V3 position={xyz[0],xyz[1],xyz[2]};
        if(name=="rotationalspeed")fire.rotationalSpeed=position;
        else if(name=="soldierzoomposition")hand.zoomPosition=zoom.zoomPosition=position;
        else hand.cameraPosition=zoom.cameraPosition=position;
    }else if(prop=="setfirecamerashakeanimationstate"){
        count(1,1);const auto state=word();
        demand(bool(animations),"FireArms camera shake requires the level animation manager lookup");
        if(const auto manager=animations()){
            field.fireCameraShakeStateId=manager->find(state);
            fire.fireCameraShakeState=state;
        }
    }else if(prop=="sethudammotype"||prop=="setcrosshairtype"){
        count(1,1);
        if(prop=="sethudammotype")hud.type=originalHudAmmoTypeValue(args[0]);else field.crosshairType=originalCrosshairTypeValue(args[0]);
    }else if(prop=="addfirearmsposition"){
        count(2,2);fire.muzzles.push_back({originalConsoleVector3(args[0]),originalConsoleVector3(args[1])});
    }else if(prop=="setblastammocount"){
        count(1,1);fire.blastAmmoCount=bools[prop].extract(args[0]);
    }else if(prop=="setrecoilforceup"||prop=="setrecoilforceleftright"){
        count(1,1);auto& target=prop=="setrecoilforceup"?hand.recoilUp:hand.recoilSide;
        target=ParticleDistribution::parse(args[0]);
    }else if(prop=="sethasrecoilforce"||prop=="setgobackonrecoil"){
        count(1,1);auto& target=prop=="sethasrecoilforce"?hand.hasRecoil:hand.returnRecoil;
        target=bools[prop].extract(args[0]);
    }else if(prop=="setfiredev"){
        count(3,3);
        const auto maximum=scalar(0),increase=scalar(1),decrease=scalar(2);
        fire.maximumFireDeviation=maximum;fire.fireDeviationIncrease=increase;fire.fireDeviationDecrease=decrease;
    }else if(prop=="setmindev"){
        count(1,1);fire.minimumDeviation=scalar(0);
    }else if(prop=="setturndev"||prop=="setspeeddev"||prop=="setmiscdev"||prop=="setdevmod"){
        handheld();
        if(prop=="setturndev"||prop=="setspeeddev"){
            count(4,4);auto& target=prop=="setturndev"?hand.turnDeviation:hand.speedDeviation;
            target={scalar(0),scalar(1),scalar(2),scalar(3)};
        }else{
            count(3,3);auto& target=prop=="setmiscdev"?hand.miscellaneousDeviation:hand.poseDeviation;
            target={scalar(0),scalar(1),scalar(2)};
        }
    }else if(prop=="settracertemplate"){
        count(2,2);auto distribution=ParticleDistribution::parse(args[1]);fire.tracer=word();fire.tracerInterval=distribution;
    }else if(prop=="adddevfire"||prop=="adddevjump"||prop=="adddevpitch"||prop=="adddevrun"||prop=="adddevstrafe"||
             prop=="adddevwalk"||prop=="adddevyaw"||prop=="mindevstanding"||prop=="mindevcrouching"||prop=="mindevlying"||
             prop=="subdevstanding"||prop=="subdevcrouching"||prop=="subdevlying"||prop=="subdev"||prop=="projectilevisible"||
             prop=="mindeviation"||prop=="maxdeviation"||prop=="startoneffects"||name=="amombarposx"||name=="amombarposy"||
             name=="amombartextposx"||name=="amombartextposy"){
        // The original uses some of these spellings when writing scripts,
        // but never registers them for reading. Preserve original error 2.
        throw OriginalConsoleError("Unknown object or method: "+command.name);
    }else return false;
    definition.propertySources[prop]=command.source;return true;
}
}
