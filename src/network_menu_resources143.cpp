// SPDX-License-Identifier: GPL-3.0-or-later
#include "network_menu_resources143.hpp"
#include "network_menu_rules.hpp"
#include "meme_records.hpp"
#include "network_menu_update150.hpp"
#include "game_mods.hpp"
#include "front_levels.hpp"
#include "menu_font.hpp"
#include "vfs.hpp"
#include <fstream>
#include <sstream>
#ifdef __APPLE__
#include <dlfcn.h>
#include <TargetConditionals.h>
#endif
namespace bf::net {
const std::vector<std::string>& originalMainMenuPictureNames143(){
    static const std::vector<std::string> names={
        "Menu/serverInfo/serverInfo_xpack2.tga",
        "Menu/serverInfo/serverInfo_xpack1.tga",
        "Menu/serverInfo/unknown_game.tga",
    };return names;
}
void precacheOriginalMainMenuPictures143(OriginalMenuTextureCache133& pictures,bool delayed,uint32_t group){
    for(const auto& name:originalMainMenuPictureNames143())(void)pictures.pictureHandle(name,delayed,group);
}
const std::vector<std::string>& originalIngamePictureNames143(){
    static const std::vector<std::string> names={
        "Ammo/Icon_artillery.tga",
        "Ammo/Icon_bazooka_64x32.tga",
        "Ammo/Icon_bomb.tga",
        "Ammo/Icon_bullet.tga",
        "Ammo/Icon_cannon.tga",
        "Ammo/Icon_demokit.tga",
        "Ammo/Icon_depthcharge.tga",
        "Ammo/Icon_grenadeallies_64x32.tga",
        "Ammo/Icon_grenadeaxis_64x32.tga",
        "Ammo/Icon_landmine_64x64.tga",
        "Ammo/Icon_medkit_64x32.tga",
        "Ammo/Icon_repairkit_64x32.tga",
        "Ammo/Icon_rocket.tga",
        "Ammo/Icon_torpedo.tga",
        "Debriefing/classes/bot_dead_16x16.tga",
        "Debriefing/classes/class_assault_16x16.tga",
        "Debriefing/classes/class_at_16x16.tga",
        "Debriefing/classes/class_bot_assault_16x16.tga",
        "Debriefing/classes/class_bot_at_16x16.tga",
        "Debriefing/classes/class_bot_engineer_16x16.tga",
        "Debriefing/classes/class_bot_medic_16x16.tga",
        "Debriefing/classes/class_bot_scout_16x16.tga",
        "Debriefing/classes/class_engineer_16x16.tga",
        "Debriefing/classes/class_medic_16x16.tga",
        "Debriefing/classes/class_scout_16x16.tga",
        "Debriefing/classes/dead_16x16.tga",
        "Debriefing/medals/allied_bronze_8x8.tga",
        "Debriefing/medals/allied_gold_8x8.tga",
        "Debriefing/medals/allied_silver_8x8.tga",
        "Debriefing/medals/allied_XL_bronze_32x32.tga",
        "Debriefing/medals/allied_XL_gold_32x32.tga",
        "Debriefing/medals/allied_XL_silver_32x32.tga",
        "Debriefing/medals/axis_bronze_8x8.tga",
        "Debriefing/medals/axis_gold_8x8.tga",
        "Debriefing/medals/axis_silver_8x8.tga",
        "Debriefing/medals/axis_XL_bronze_32x32.tga",
        "Debriefing/medals/axis_XL_gold_32x32.tga",
        "Debriefing/medals/axis_XL_silver_32x32.tga",
        "Debriefing/medals/empty_8x8.tga",
        "Weapon/Icon_alliesKnife.tga",
        "Weapon/Icon_axisKnife.tga",
        "Weapon/Icon_bar1918.tga",
        "Weapon/Icon_bazooka.tga",
        "Weapon/Icon_binoculars.tga",
        "Weapon/Icon_colt.tga",
        "Weapon/Icon_demokit.tga",
        "Weapon/Icon_grenadeallies.tga",
        "Weapon/Icon_grenadeaxis.tga",
        "Weapon/Icon_japMg.tga",
        "Weapon/Icon_K98.tga",
        "Weapon/Icon_knife.tga",
        "Weapon/Icon_landmine.tga",
        "Weapon/Icon_m98.tga",
        "Weapon/Icon_m98_scope.tga",
        "Weapon/Icon_medpack.tga",
        "Weapon/Icon_mp40.tga",
        "Weapon/Icon_no4.tga",
        "Weapon/Icon_no4_scope.tga",
        "Weapon/Icon_p38.tga",
        "Weapon/Icon_panzerschreck.tga",
        "Weapon/Icon_repairpack.tga",
        "Weapon/Icon_sg44.tga",
        "Weapon/Icon_thompson.tga",
        "Weapon/Icon_walter.tga",
        "Vehicle/Icon_aichival.tga",
        "Vehicle/Icon_allies86.tga",
        "Vehicle/Icon_b17.tga",
        "Vehicle/Icon_bf109.tga",
        "Vehicle/Icon_Browning.tga",
        "Vehicle/Icon_ChiHa.tga",
        "Vehicle/Icon_corsair.tga",
        "Vehicle/Icon_defgun.tga",
        "Vehicle/Icon_dai-hatsu.tga",
        "Vehicle/Icon_enterprise.tga",
        "Vehicle/Icon_flak38.tga",
        "Vehicle/Icon_fletcher.tga",
        "Vehicle/Icon_gato.tga",
        "Vehicle/Icon_hanomag.tga",
        "Vehicle/Icon_hatsuzuki.tga",
        "Vehicle/Icon_ju87.tga",
        "Vehicle/Icon_katyusha.tga",
        "Vehicle/Icon_kubel.tga",
        "Vehicle/Icon_lcvp.tga",
        "Vehicle/Icon_M10.tga",
        "Vehicle/Icon_m3a1.tga",
        "Vehicle/Icon_MG42.tga",
        "Vehicle/Icon_mustang.tga",
        "Vehicle/Icon_panzeriv.tga",
        "Vehicle/Icon_priest.tga",
        "Vehicle/Icon_princeow.tga",
        "Vehicle/Icon_sbd.tga",
        "Vehicle/Icon_sherman.tga",
        "Vehicle/Icon_shokaku.tga",
        "Vehicle/Icon_spitfire.tga",
        "Vehicle/Icon_subVIIC.tga",
        "Vehicle/Icon_t34.tga",
        "Vehicle/Icon_t34_85.tga",
        "Vehicle/Icon_tiger.tga",
        "Vehicle/Icon_wespe.tga",
        "Vehicle/Icon_willy.tga",
        "Vehicle/Icon_yak9.tga",
        "Vehicle/Icon_yamato.tga",
        "Vehicle/Icon_zero.tga",
        "Ammobar_empty_32x64.tga",
        "Ammobar_full_32x64.tga",
        "Ammobar_soldier_panel_64x64.tga",
        "Ammobar_vehicle_panel_64x64.tga",
        "Healthbar_empty_32x64.tga",
        "Healthbar_empty_assault_64x64.tga",
        "Healthbar_empty_at_64x64.tga",
        "Healthbar_empty_engineer_64x64.tga",
        "Healthbar_empty_medic_64x64.tga",
        "Healthbar_empty_scout_64x64.tga",
        "Healthbar_full_assault_64x64.tga",
        "Healthbar_full_at_64x64.tga",
        "Healthbar_full_engineer_64x64.tga",
        "Healthbar_full_medic_64x64.tga",
        "Healthbar_full_scout_64x64.tga",
        "Heatbar_empty_32x64.tga",
        "Heatbar_full_32x64.tga",
        "Magbar_Bar_empty_32x64.tga",
        "Magbar_Bar_full_32x64.tga",
        "Magbar_Pistol_empty_32x64.tga",
        "Magbar_Pistol_full_32x64.tga",
        "Magbar_Rifle_empty_32x64.tga",
        "Magbar_Rifle_full_32x64.tga",
        "Magbar_Sg44_empty_32x64.tga",
        "Magbar_Sg44_full_32x64.tga",
        "Magbar_SMG_empty_32x64.tga",
        "Magbar_SMG_full_32x64.tga",
        "Medicbar_empty_32x64.tga",
        "Medicbar_full_32x64.tga",
        "ReloadTimebar_empty_32x64.tga",
        "ReloadTimebar_full_32x64.tga",
        "Staminabar_empty_64x32.tga",
        "Staminabar_full_64x32.tga",
        "Vehicle_healthbar_empty_32x64.tga",
        "Vehicle_healthbar_full_32x64.tga",
        "baseflag_conp_brit.tga",
        "baseflag_conp_ger.tga",
        "baseflag_conp_jp.tga",
        "baseflag_conp_rus.tga",
        "baseflag_conp_us.tga",
        "conp_brit.tga",
        "conp_ger.tga",
        "conp_jp.tga",
        "conp_neutral.tga",
        "conp_rus.tga",
        "conp_us.tga",
        "flag_brit.tga",
        "flag_ger.tga",
        "flag_jp.tga",
        "flag_rus.tga",
        "flag_us.tga",
        "flag_ticket_brit.tga",
        "flag_ticket_ger.tga",
        "flag_ticket_jp.tga",
        "flag_ticket_rus.tga",
        "flag_ticket_us.tga",
        "Icon_vehicledot_empty.tga",
        "Icon_vehicledot_enemy.tga",
        "Icon_vehicledot_friend.tga",
        "Icon_vehicledot_local.tga",
        "Menu/serverinfo/menu_icon_password_16x16.tga",
        "Menu/serverinfo/menu_icon_dedicated_16x16.tga",
        "Menu/serverinfo/menu_icon_dedicated_green_16x16.tga",
        "Menu/serverinfo/menu_icon_dedicated_yellow_16x16.tga",
        "Menu/serverinfo/menu_icon_dedicated_red_16x16.tga",
        "Menu/serverinfo/menu_icon_player_16x16.dds",
        "Menu/serverinfo/menu_icon_linux_16x16.tga",
        "Menu/serverinfo/menu_icon_linux_green_16x16.tga",
        "Menu/serverinfo/menu_icon_linux_yellow_16x16.tga",
        "Menu/serverinfo/menu_icon_linux_red_16x16.tga",
        "Menu/serverinfo/menu_icon_mac_player_16x16.tga",
        "Kits/Icon_antitank_allies_selected.tga",
        "Kits/Icon_antitank_axis_selected.tga",
        "Kits/Icon_assault_allies_selected.tga",
        "Kits/Icon_assault_axis_selected.tga",
        "Kits/Icon_engineer_allies_selected.tga",
        "Kits/Icon_engineer_axis_selected.tga",
        "Kits/Icon_medic_allies_selected.tga",
        "Kits/Icon_medic_axis_selected.tga",
        "Kits/Icon_scout_allies_selected.tga",
        "Kits/Icon_scout_axis_selected.tga",
        "empty.tga",
        "hk.tga",
    };return names;
}
void precacheOriginalIngamePictures143(OriginalMenuTextureCache133& pictures,bool delayed,uint32_t group){
    for(const auto& name:originalIngamePictureNames143())(void)pictures.pictureHandle(name,delayed,group);
}

namespace {
enum Field {Object,ObjectList,Byte,Word,FloatPair,FourFloats,String,WideString,Sound,Picture,Font,ListFonts};
using Layout=std::vector<Field>;
// Fields are in onLoad/onStream order, including inherited fields. A Node's
// first Object is its Next node. Rendering visits these graphs differently.
const std::map<std::string,Layout> menuStreamFields={
    {"NameNode",{Object}},{"PathNode",{Object}},{"ClipNode",{Object}},
    {"BfTransformNodeSize",{Object,FloatPair,Object,Object,Object}},
    {"BfBinkNode",{Object,Object,Object,Word,Object}},
    {"BfCreditsNode",{Object,Object,Word,Word,Word,Object}},
    {"BfCrosshairNode",Layout(7,Object)},{"BfEditNodeInt",{Object,Font,Object,Object,Word,Word,Object,Object,Byte}},
    {"BfFixedSliderNode",{Object,Object,Object,FourFloats}},{"BfSliderNode",{Object,Object,Object,FloatPair,Word}},
    {"BfOccupiedVehicleNode",{Object,Word,Byte,Object}},{"BfOccupiedVehicleData",{}},
    {"BfScrollPictureNode",{Object,Picture,Object,Object,Word,Word,Object,Object,Byte}},
    {"BfVariablePictureFillNode",{Object,Picture,Picture,Object,Object,Word,Byte,Byte}},
    {"BfVariablePictureFillNode2",{Object,Object,Object,Object,Object,Object,Byte,Byte}},
    {"BfTextNode",{Object,Object,Object,Object}},{"DisableNode",{Object,Object}},
    {"BfStyle",{Font}},{"BfStyle2",{Font}},{"BfCenterStyle",{Font}},{"BfOutlineStyle",{Font}},{"BfLeftOutlineStyle",{Font}},
    {"DataListData",{ObjectList}},{"IndexDataData",{Object,Object}},
    {"FloatRefData",{}},{"BfEditData",{}},{"RemoveEventAction",{}},{"AlphaFadeEffect",{}},
    {"PointerXData",{}},{"PointerYData",{}},{"DivData",{Object,Object}},{"MulData",{Object,Object}},{"AnyKeyEvent",{Byte,Word}},
    {"SplitNode",{Object,Object}},{"BfLocaleNode",{Object,Object}},
    {"CullNode",{Object,Object,FloatPair}},{"EffectNode",{Object,Object}},
    {"TranslateNode",{Object,Object,Object}},{"VariableEffectNode",{Object,Object,Object}},
    {"BfAddSubEffectNode",Layout(9,Object)},
    {"ActionFunction",{Object}},{"SetStringAction",{Object,Object}},{"ToggleVariableAction",{Object}},{"SplitAction",{Object,Object}},
    {"BfColorData",{FourFloats}},{"RotateEffect",{Object,Object}},{"RotateAroundCoordinateEffect",Layout(4,Object)},
    {"VariablePictureNode",Layout(4,Object)},{"BfVariablePictureNode",{Object,Object,Object}},
    {"TransformNode",{Object,FourFloats,Object}},{"BfTransformNode",{Object,Object,Object,FloatPair,Object}},
    {"BfButtonNode",{Object,Picture,Picture,Object,FloatPair}},
    {"BfSelectButtonNode",{Object,Picture,Picture,Picture,Object,Word,Object,FloatPair}},
    {"BfNavigationButtonNode",{Object,Picture,Picture,Picture,Object,Byte,Word,Object,Object,Object,FloatPair}},
    {"PictureNode",{Object,Picture}},{"TextNode",{Object,Object,Object}},
    {"VariableColorEffect",{Object,Object,Object,Object}},{"Style",{Font}},{"CenterAlignedStyle",{Font}},{"RightAlignedStyle",{Font}},
    {"ActionNode",{Object,Object}},{"CullEventActionNode",{Object,Object,Object}},
    {"BfAddSubNextEffectNode",Layout(10,Object)},{"CullVariableActionNode",{Object,Object,Object}},{"CullVariableAndEventActionNode",{Object,Object,Object,Object}},
    {"TimeoutActionNode",{Object,Object,Word}},{"BfVariableTimeoutActionNode",{Object,Object,Object}},
    {"BfVariableTimeoutActionNode2",{Object,Object,Object,Object}},{"ActionListAction",{ObjectList}},
    {"SetVariableAction",{Object,Object}},{"CallFunctionAction",{Object}},
    {"SetPathAction",{Object,Object,FourFloats,Byte}},
    {"BfNewListBoxNode",{Object,Object,Font,Object,Object,Sound,Sound,Sound,Word,Byte,Byte,
        FourFloats,Word,FourFloats,FourFloats,Byte,Word,ListFonts}},
    {"BfListBoxData",{Object,Object,Object}},{"BfEditNode",{Object,Font,Object,Word,Object,Object,Byte}},
    {"WstringData",{WideString}},{"ExtendedButtonEvent",{Byte,Word,Word,Word}},
    {"Function",{}},{"BoolData",{Byte}},{"FloatData",{Word}},{"IntData",{Word}},
    {"AndData",{Object,Object}},{"OrData",{Object,Object}},{"ExclusiveOrData",{Object,Object}},
    {"EqualData",{Object,Object}},{"NotEqualData",{Object,Object}},{"LessData",{Object,Object}},
    {"LessEqualData",{Object,Object}},{"AddData",{Object,Object}},{"SubData",{Object,Object}},
    {"NotData",{Object}},{"ColorEffect",{FourFloats}},{"BfMultiplyColorEffect2",{Object}},{"StringData",{String}},{"BfLocaleData",{Object}},{"BfLocaleStringData",{Object,Object,Object}},
    {"TypeEvent",{Byte,Word}},{"ButtonEvent",{Byte,Word,Word}}
};
struct MenuStreamReplay {
    const OriginalMenuStreamReader& read;
    const OriginalMenuHandleConsumer& resource;
    OriginalMenuStreamResult143 result;
    std::set<std::string>& registered;

    menu::StartupGraph* graph=nullptr;
    bool stream(const std::string& name,unsigned depth,menu::StartupObject*& out){
        if(registered.count(name)){if(graph)out=graph->find(name);return true;}
        auto bytes=read(name);if(!bytes)return false;
        if(!MemeRecords::hasClassDictionary(*bytes)){
            result.boundary="Menu stream "+name+" needs the original non-dictionary reader";return true;
        }
        MemeRecords m(*bytes);auto root=m.root();
        registered.insert(name);result.opened.push_back(name);
        if(graph)out=graph->add(m.type(root),name,name,root.at);
        load(name,m,root,root.at+2,depth,out);
        return true;
    }
    bool object(const std::string& streamName,const MemeRecords& m,Reader& fields,unsigned depth,menu::StartupObject*& out){
        const auto field=m.record(fields.p);fields.skip(field.size);
        auto name=m.binding(field);
        if(!name.empty()){
            if(registered.count(name)){
                if(graph){
                    out=graph->find(name);
                    if(!out)out=graph->add("",name,streamName,field.at);
                }
                return true;
            }
            if(!field.type){
                bool loaded=stream(name,depth,out);
                // An absent external name may have been supplied by an engine
                // menu owner. Keep its identity until a callback needs its value.
                if(graph&&!loaded)out=graph->add("",name,streamName,field.at);
                return loaded;
            }
            registered.insert(name);
        }
        if(!field.type)return false;
        if(graph)out=graph->add(m.type(field),name,streamName,field.at);
        load(streamName,m,field,field.at+8,depth,out);
        return true;
    }
    void handle(OriginalMenuStreamResource143::Kind kind,const std::string& name,const std::string& streamName){
        if(resource({kind,name,streamName}))++result.resources;
        else result.boundary="Menu "+std::string(kind==OriginalMenuStreamResource143::Kind::Picture?"picture":"font")+" handle "+name+" in "+streamName;
    }
    void load(const std::string& streamName,const MemeRecords& m,const MemeRecords::Record& node,size_t fieldsAt,unsigned depth,menu::StartupObject* out){
        if(depth>512){result.boundary="Menu stream nesting exceeded in "+streamName;return;}
        const auto& qualified=m.names.at(node.type);
        const std::string prefix="dice::meme::";
        auto layout=qualified.compare(0,prefix.size(),prefix)==0?menuStreamFields.find(qualified.substr(prefix.size())):menuStreamFields.end();
        if(layout==menuStreamFields.end()){
            result.boundary="Menu stream "+streamName+" needs "+qualified+" at "+std::to_string(node.at);
            return;
        }
        Reader fields{m.b,fieldsAt,node.at+node.size};
        for(auto field:layout->second){
            if(!result.boundary.empty())return;
            switch(field){
                case Object:case ObjectList:{
                    bool loaded;
                    do{
                        menu::StartupObject* child=nullptr;
                        loaded=object(streamName,m,fields,depth+1,child);
                        if(out)out->objects.push_back(child);
                    }while(field==ObjectList&&loaded&&result.boundary.empty());
                    break;
                }
                case Byte:{
                    auto byte=fields.u8();if(out)out->words.push_back(byte);break;
                }
                case Word:case FloatPair:case FourFloats:{
                    const unsigned count=field==Word?1:field==FloatPair?2:4;
                    for(unsigned i=0;i<count;++i){
                        auto word=fields.u32();if(out)out->words.push_back(word);
                    }
                    break;
                }
                case String:{
                    const size_t length=fields.u32();fields.need(length);
                    if(out)out->text.assign(m.b.begin()+fields.p,std::find(m.b.begin()+fields.p,m.b.begin()+fields.p+length,0));
                    fields.skip(length);break;
                }
                case WideString:fields.skip(size_t(fields.u32())*2);break;
                // Ref2System::soundHandle (0x33ec40) returns zero for every name.
                case Sound:fields.skip(fields.u8());break;
                case ListFonts:
                    handle(OriginalMenuStreamResource143::Kind::Font,"Outlands_2.dif",streamName);
                    if(result.boundary.empty())handle(OriginalMenuStreamResource143::Kind::Font,"Outlands_2_inv.dif",streamName);
                    break;
                case Picture:case Font:{
                    const size_t length=fields.u8();fields.need(length);
                    const auto first=m.b.begin()+fields.p,last=first+length;
                    // streamPicture/streamFont append a NUL before passing a C string.
                    std::string name(first,std::find(first,last,0));fields.skip(length);
                    const auto kind=field==Picture?OriginalMenuStreamResource143::Kind::Picture:OriginalMenuStreamResource143::Kind::Font;
                    handle(kind,name,streamName);
                    break;
                }
            }
        }
        if(result.boundary.empty()&&out){
            try{graph->streamed(*out);}
            catch(const std::runtime_error& error){result.boundary=error.what();}
        }
        if(result.boundary.empty()&&fields.p!=fields.limit)
            result.boundary="Unconsumed "+qualified+" fields in "+streamName+" at "+std::to_string(node.at);
    }
};
}
OriginalMenuStreamResult143 replayOriginalMenuStream143(const std::string& stream,
    const OriginalMenuStreamReader& read,const OriginalMenuHandleConsumer& resource,const std::set<std::string>& registered){
    auto names=registered;
    MenuStreamReplay replay{read,resource,{},names};
    menu::StartupObject* root=nullptr;
    if(!replay.stream(stream,0,root))replay.result.boundary="Missing menu stream "+stream;
    return std::move(replay.result);
}
OriginalMenuStreamResult143 replayOriginalMenuStartup(uint32_t flags,const OriginalMenuStreamReader& read,
    const std::function<bool(const OriginalMenuResourceStage133&,const OriginalMenuStreamResource143&)>& consume,
    const std::function<bool(const OriginalMenuResourceStage133&,std::set<std::string>&)>& finishLoad,
    std::set<std::string> registered,const FrontProfiles* startupProfiles,const std::function<void()>& beforeFirstGraph,menu::StartupGraph* retainedGraph){
    const auto stages=originalMenuResourceStages133(flags);
    const OriginalMenuResourceStage133* stage=nullptr;
    OriginalMenuHandleConsumer handle=[&](const auto& request){return consume(*stage,request);};
    menu::StartupGraph transient;
    auto& graph=retainedGraph?*retainedGraph:transient;
    if(!finishLoad)graph.bindOriginalMenuData(registered,startupProfiles);
    MenuStreamReplay replay{read,handle,{},registered,finishLoad?nullptr:&graph};
    const OriginalMenuResourceStage133 init{"Ref2System::init",0,false};
    if(!finishLoad){
        stage=&init;
        replay.handle(OriginalMenuStreamResource143::Kind::Font,"BF1942.font",init.stream);
        if(!replay.result.boundary.empty())return std::move(replay.result);
    }
    if(beforeFirstGraph)beforeFirstGraph();
    for(const auto& current:stages){
        stage=&current;
        menu::StartupObject* root=nullptr;
        if(!replay.stream(current.stream,0,root))replay.result.boundary="Missing menu stream "+std::string(current.stream);
        if(!replay.result.boundary.empty())break;
        if(!finishLoad){
            if(!root){replay.result.boundary="Menu startup root unavailable";break;}
            try{
                graph.finishLoad(root,[&](const auto& request){
                    replay.handle(request.kind,request.name,request.stream);
                    return replay.result.boundary.empty();
                },replay.result);
            }catch(const std::runtime_error& error){
                if(replay.result.boundary.empty())replay.result.boundary=error.what();
                break;
            }
        }else if(!finishLoad(current,registered)){
            replay.result.boundary=std::string("Menu System::load requires root initialization/update after ")+current.stream;
            break;
        }
        const std::vector<std::string>* fixed=nullptr;
        if(current.group==1)fixed=&originalMainMenuPictureNames143();
        if(current.group==2)fixed=&originalIngamePictureNames143();
        if(fixed)for(const auto& name:*fixed){
            replay.handle(OriginalMenuStreamResource143::Kind::Picture,name,current.stream);
            if(!replay.result.boundary.empty())break;
        }
        if(!replay.result.boundary.empty())break;
    }
    return std::move(replay.result);
}
namespace {
unsigned originalMacProfileQuality(){
#if TARGET_OS_IPHONE
    return profileQuality(0,uint32_t(INT32_MAX)>>20,1); // iOS reports no clock speed, the same as Apple silicon Macs
#elif defined(__APPLE__)
    // Mac CheckConfig leaves the BSS CPU value at zero when neither clock
    // selector is implemented. Current ARM64 macOS still exports these calls.
    const auto library=dlopen("/System/Library/Frameworks/CoreServices.framework/CoreServices",RTLD_LAZY|RTLD_LOCAL);
    if(!library)return 0;
    const auto gestalt=reinterpret_cast<int16_t(*)(uint32_t,int32_t*)>(dlsym(library,"Gestalt"));
    const auto processors=reinterpret_cast<uint32_t(*)()>(dlsym(library,"MPProcessors"));
    if(!gestalt||!processors){dlclose(library);return 0;}
    int32_t clock=0,ram=0;
    if(gestalt(0x6d636c6b,&clock)!=0){ // mclk, then pclk in Hz
        int32_t hz=0;
        clock=gestalt(0x70636c6b,&hz)==0?hz/1000000:0;
    }
    gestalt(0x72616d20,&ram);
    const auto count=processors();dlclose(library);
    return profileQuality(uint32_t(clock),uint32_t(ram)>>20,count);
#else
    return 0;
#endif
}

struct StartupProfileFiles {
    const NetworkTextureFiles& files;
    const OriginalMenuStartupSettings& settings;
    // The original Mac always uses its restricted-user Documents location.
    // The synthetic prefix gives a file-less test session an equally separate
    // user namespace and is never passed to the installed game VFS.
    std::string prefix;
    std::map<std::string,std::string> copies;
    std::filesystem::path userPath(const std::string& game)const{
        const auto relative=std::filesystem::path(game).lexically_normal();
        if(settings.userGameDirectory.empty()||relative.empty()||relative.is_absolute()||*relative.begin()=="..")return {};
        return gameModFile(settings.userGameDirectory,relative.generic_string());
    }
    bool existsUser(const std::string& game)const{
        return copies.count(canonical(game))||!userPath(game).empty();
    }
    std::optional<std::string> read(const std::string& name)const{
        if(name.compare(0,prefix.size(),prefix)==0){
            const auto game=name.substr(prefix.size());
            if(auto i=copies.find(canonical(game));i!=copies.end())return i->second;
            std::ifstream input(userPath(game),std::ios::binary);
            if(input)return std::string(std::istreambuf_iterator<char>(input),{});
            return {};
        }
        auto bytes=files.open(name);
        if(!bytes)return {};
        return std::string(bytes->begin(),bytes->end());
    }
    std::string loadPath(const std::string& name)const{
        const auto game=settings.path+name;
        return existsUser(game)?prefix+game:game;
    }
    void copy(const std::string& source,const std::string& dest){
        if(auto contents=read(settings.path+"Settings/Default/"+source))
            copies[canonical(settings.path+"Settings/"+dest)]=std::move(*contents);
    }
    bool profileNeedsCopy(const std::string& name)const{
        const auto directory=userPath(settings.path+"Settings/Profiles/"+name);
        if(directory.empty())return true;
        std::error_code error;
        size_t entries=0;
        for(std::filesystem::recursive_directory_iterator it(directory,error),end;!error&&it!=end;it.increment(error)){
            if(it->path().filename().string().front()=='.'){it.disable_recursion_pending();continue;}
            if(++entries>=10)return false;
        }
        if(error)throw std::runtime_error("Cannot enumerate original profile "+name+": "+error.message());
        return true;
    }
    bool prepare(unsigned quality){
        for(const auto* profile:{"Default","Custom"})if(profileNeedsCopy(profile)){
            if(quality<1||quality>3)return false;
            const std::string dest=std::string("Profiles/")+profile+"/";
            for(const auto* control:{"Air","Land","Common","Infantry"}){
                const std::string name=std::string("Controls/")+control+".con";
                copy(name,dest+name);
            }
            const std::string tier=quality==1?"Low":quality==2?"Medium":"High";
            copy("Video"+tier+".con",dest+"Video.con");
            copy("Video"+tier+".con",dest+"VideoCustom.con");
            copy("Sound"+tier+".con",dest+"Sound.con");
            copy("GeneralOptions"+tier+".con",dest+"GeneralOptions.con");
            copy("SinglePlayerSettings.con",dest+"SinglePlayerSettings.con");
        }
        const std::array<std::string,5> roots{"Controls.con","Profile.con","Video.con","Sound.con","GeneralOptions.con"};
        if(std::any_of(roots.begin(),roots.end(),[&](const auto& name){return !existsUser(settings.path+"Settings/"+name);}))
            for(const auto& name:roots)copy(name,name);
        return true;
    }
};
}
OriginalMenuStreamResult143 loadOriginalClientMenuResources(uint32_t flags,const NetworkTextureFiles& files,
    OriginalMenuFontCache& fonts,OriginalMenuTextureCache133& pictures,const std::string& language,
    const FrontProfiles* profiles,const OriginalMenuStartupSettings& settings){
    unsigned worldFonts=0;
    std::vector<std::string> settingsFiles;
    std::string profile,settingsBoundary;
    const auto userPrefix=settings.userGameDirectory.empty()?std::string("user-settings/"):settings.userGameDirectory.generic_string()+"/";
    StartupProfileFiles startup{files,settings,userPrefix,{}};
    unsigned quality=0;
    int detailTexture=1; // VideoOptions constructor, +0x08
    size_t startupTextureReloads=0;
    bool cataloguing=false;
    const std::map<std::string,std::string> skirmishBindings{
        {"game.setskirmishaiskill","Skirmish/SkirmishAiSkill"},{"game.setskirmishbotratio","Skirmish/SkirmishBotRatio"},
        {"game.setskirmishticketratio","Skirmish/SkirmishTicketRatio"},{"game.setskirmishnroflives","Skirmish/SkirmishNrOfLives"},
        {"game.setskirmishdifficulty","Skirmish/SkirmishDifficultyLevel"},{"game.setskirmishteam","Campaign/Team"},
        {"game.setskirmishpercentageofbots","Options/General/SkirmishPercentageOfBots"},
        {"game.setskirmishpercentageofcpu","Options/General/SkirmishPercentageOfCpu"}
    };
    std::map<std::string,int> skirmishSettings;
    std::string rowIcon;
    std::vector<std::string> skirmishRowIcons;
    menu::StartupGraph graph(settings.activeModDirectory);
    std::vector<std::string> levelMenuSources;
    std::optional<bool> lightmaps;
    auto applyLightmaps=[&](const AiStartupCommand& command)->AiStartupCommandResult{
        if(command.args.size()!=1||(command.args.front()!="1"&&command.args.front()!="0")){
            lightmaps.reset();return {AiStartupCommandStatus::Unsupported,"Unresolved profile lightmap value"};
        }
        lightmaps=command.args.front()=="1";return {AiStartupCommandStatus::Applied,{}};
    };
    AiStartupConsole console([&](const std::string& name){return startup.read(name);},[&](const AiStartupCommand& command)->AiStartupCommandResult{
        if(settings.returningToSkirmish&&!cataloguing){
            if(auto it=skirmishBindings.find(canonical(command.name));it!=skirmishBindings.end()){
                int number=0;
                if(command.args.size()!=1||!(std::istringstream(command.args.front())>>number))
                    return {AiStartupCommandStatus::Unsupported,"Expected an integer Skirmish setting"};
                skirmishSettings[it->second]=number;
                return {AiStartupCommandStatus::Applied,{}};
            }
        }
        if(settings.returningToSkirmish&&cataloguing&&canonical(command.name)=="game.setserverinfoicon"){
            if(command.args.size()!=1)return {AiStartupCommandStatus::Unsupported,"Expected one level server-info icon"};
            rowIcon=command.args.front();
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(canonical(command.name)=="game.setprofile"&&command.args.size()==1){
            profile=command.args[0];return {AiStartupCommandStatus::Applied,{}};
        }
        if(canonical(command.name)=="game.setdetailtexture"&&command.args.size()==1){
            std::istringstream value(command.args.front());
            if(!(value>>detailTexture))return {AiStartupCommandStatus::Unsupported,"Unresolved video detail integer"};
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(canonical(command.name)=="game.setlightmaps")return applyLightmaps(command);
        return pictures.textures().dispatchSettings(command);
    });
    console.relativePaths=true;
    console.projectCommand=[&](const auto& name){return (cataloguing&&(levelMenuCommandNeedsDispatch(name)||(settings.returningToSkirmish&&name=="game.setserverinfoicon")))||
        (settings.returningToSkirmish&&!cataloguing&&skirmishBindings.count(name))||name=="game.setprofile"||name=="game.setdetailtexture"||name=="game.setlightmaps"||
        name.rfind("texturemanager.",0)==0;};
    console.sourceOpened=[&](const std::string& name,const std::string&,bool){
        (cataloguing?levelMenuSources:settingsFiles).push_back(name);
    };
    auto readSettings=[&](const std::string& name){console.run({startup.loadPath(name)});};
    // RenderSetup::initRenderer runs the video defaults before BfMenu creates
    // its Ref2System. Setup explicitly disables mipmaps around that constructor.
    readSettings("Settings/VideoDefault.con");
    pictures.textures().setMipmapsEnabled(false);
    auto result=replayOriginalMenuStartup(flags,[&](const auto& name){return files.open("menu/"+name);},
        [&](const auto& stage,const auto& request){
            if(request.kind==OriginalMenuStreamResource143::Kind::Font)
                return fonts.fontHandle(request.name,language,files)!=OriginalMenuFontResult::Unsupported;
            // streamPicture serializes the null handle returned for a missing file.
            (void)pictures.pictureHandle(request.name,stage.delayed,stage.group);
            return true;
        },{},{},profiles,[&]{
            pictures.textures().setMipmapsEnabled(true);
            worldFonts=loadOriginalWorldFonts(pictures.textures(),files);
            quality=originalMacProfileQuality();
            if(!startup.prepare(quality)){
                settingsBoundary="Original renderer hardware profile inputs are unavailable";return;
            }
            readSettings("Settings/Default.con");
            readSettings("Settings/Profile.con");
            // GeneralOptions opens the active profile through the save directory.
            // The root settings script is run only when that open succeeds.
            if(!profile.empty()&&profile!="."&&profile!=".."&&profile.find_first_of("/\\")==std::string::npos){
                const auto profileFile=settings.path+"Settings/Profiles/"+profile+"/GeneralOptions.con";
                if(startup.read(userPrefix+profileFile))readSettings("Settings/GeneralOptions.con");
            }
            readSettings("Settings/Sound.con");
            // VideoOptions::loadVideoOptions on the interactive renderer.
            readSettings("Settings/Video.con");
            readSettings("Settings/VideoDefault.con");
            if(!profile.empty()&&profile!="."&&profile!=".."&&profile.find_first_of("/\\")==std::string::npos){
                for(const auto* control:{"Common","Infantry","Land","Air"})
                    readSettings("Settings/Profiles/"+profile+"/Controls/"+control+".con");
            }
            // reApplyAllVideoOptions sets flags 2|4. Setup calls BfMenu::update
            // before initMenu loads its first graph. MenuManager then dispatches
            // VideoOptions::update, which applies the pending texture quality.
            if(detailTexture<1||detailTexture>5){
                settingsBoundary="Original VideoOptions::update has no initialized mip selection for texture detail "+
                    std::to_string(detailTexture);return;
            }
            pictures.textures().setMipSkip(detailTexture<4?4-detailTexture:0);
            startupTextureReloads=pictures.textures().reloadAllTextures();
        },&graph);
    if(result.boundary.empty()&&settings.catalogue){
        // BfMenu::init invokes LevelManager only after the final menu stream.
        // addNewLevel tests the raw file first, then runs it on the main
        // console, with the original level-directory spelling.
        const auto before=pictures.textures().requests().size();
        cataloguing=true;
        for(const auto& directory:originalMenuLevelOrder(*settings.catalogue,MenuLexicon::load(*settings.catalogue,language))){
            const auto level="Bf1942/Levels/"+directory+"/";
            const auto file=level+"Menu/init.con";
            rowIcon.clear();
            if(files.open(file))console.run({file});
            if(settings.returningToSkirmish&&
               (files.exists(level+"SinglePlayerAllied.con")||files.exists(level+"SinglePlayerAxis.con"))){
                skirmishRowIcons.push_back(rowIcon);
                // LevelManager::addNewLevel prefers the installed DDS, then TGA.
                // An eligible level without either still occupies the first row.
                if(!result.skirmishThumbnail){
                    result.skirmishThumbnail="";
                    for(const auto* name:{"thumbnail.dds","thumbnail.tga"})
                        if(files.exists(level+"Menu/"+name)){result.skirmishThumbnail="../../"+level+"Menu/"+name;break;}
                }
            }
        }
        cataloguing=false;
        result.levelMenuSources=std::move(levelMenuSources);
        result.levelMenuTextureRequests=pictures.textures().requests().size()-before;
        readSettings("Settings/PBClient.con");
        if(settings.returningToSkirmish){
            result.skirmishRows=skirmishRowIcons.size();
            if(profile.empty()||profile=="."||profile==".."||profile.find_first_of("/\\")!=std::string::npos)
                settingsBoundary="Skirmish return has no active settings profile";
            else{
                readSettings("Settings/Profiles/"+profile+"/SinglePlayerSettings.con");
                // initSkirmish populates the entire list while Ref2System still
                // owns the final LoadMenu group; BfMenu::paint switches later.
                for(const auto& icon:skirmishRowIcons)if(!icon.empty()){
                    (void)pictures.pictureHandle(icon,false,4);++result.skirmishRowIconRequests;
                }
                if(settingsBoundary.empty()){
                    try{
                        graph.returnToSkirmish(result.skirmishThumbnail,skirmishSettings,[&](const auto& resource){
                            (void)pictures.pictureHandle(resource.name,false,4);++result.resources;return true;
                        },result);
                    }catch(const std::runtime_error& e){result.boundary=e.what();}
                }
            }
        }
    }
    for(const auto& diagnostic:console.diagnostics)if(!diagnostic.originalError){
        settingsBoundary=diagnostic.source.file+":"+std::to_string(diagnostic.source.line)+" "+diagnostic.message;break;
    }
    result.startupSettingsFiles=std::move(settingsFiles);
    result.consoleAliases=console.aliases.size();
    result.startupProfileQuality=quality;result.virtualProfileFiles=startup.copies.size();
    result.videoTextureReloads=startupTextureReloads;result.videoMipSkip=pictures.textures().mipSkip();
    const auto& selected=settings.activeVideoProfile;
    if(!selected.empty()&&canonical(selected)!=canonical(profile)){
        lightmaps.reset();
        if(selected!="."&&selected!=".."&&selected.find_first_of("/\\")==std::string::npos){
            auto activeVideo=startup.loadPath("Settings/Profiles/"+selected+"/Video.con");
            // Profiles newly created in OpenBF42 inherit the original Default
            // files. The virtual copy takes precedence over the shipped seed.
            if(!startup.read(activeVideo))activeVideo=startup.loadPath("Settings/Profiles/Default/Video.con");
            AiStartupConsole active([&](const auto& name){return startup.read(name);},applyLightmaps);
            active.relativePaths=true;active.aliases=console.aliases;
            active.projectCommand=[](const auto& name){return name=="game.setlightmaps";};
            active.run({activeVideo});
        }
    }
    result.activeObjectLightmaps=lightmaps;
    if(settings.levelConsole)settings.levelConsole->aliases.insert(console.aliases.begin(),console.aliases.end());
    if(!settingsBoundary.empty())result.unverifiedStartup=settingsBoundary;
    else if(!settings.catalogue)result.unverifiedStartup="Original LevelManager::initLevels requires the mounted level catalogue";
    else{
        result.startupScriptsReplayed=true;
        result.unverifiedStartup="A fresh Main to Internet menu visit has not been observed for the selected mod";
    }
    result.worldFontsLoaded=worldFonts;
    return result;
}

}
