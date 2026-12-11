// SPDX-License-Identifier: GPL-3.0-or-later
// BFV port, phase 2 and 3: loads a level's game round the way the renderer's round setup does (viewer.mm
// initWithTerrain, "the game round" block), without drawing it, then runs the local round world for a few seconds
// with a soldier who gets into the first vehicle and drives. Each stage runs on its own, so one failure doesn't hide
// the next. Desktop only (reads your installed game files; nothing is copied anywhere). Build with OPENBF42_BFV for
// Battlefield Vietnam, against the engine sources and a simd stand-in off Apple.
// Usage: bfv_round_check <level archive .rfa> [level script, default Conquest.con]
#include "animation_profile.hpp"
#include "animation_script.hpp"
#include "camera_shake.hpp"
#include "combat_area.hpp"
#include "conquest.hpp"
#include "conquest_object.hpp"
#include "conquest_round.hpp"
#include "dds.hpp"
#include "front_controls.hpp"
#include "front_skirmish.hpp"
#include "front_levels.hpp"
#include "crosshair.hpp"
#include "front_key_bindings.hpp"
#include "front_profiles.hpp"
#include "retail_ai_curves.hpp"
#include "game_profile.hpp"
#include "gameplay_audio.hpp"
#include "gameplay_map.hpp"
#include "handheld_model.hpp"
#include "hud_profile.hpp"
#include "ingame_chat.hpp"
#include "jeep_live.hpp"
#include "materials.hpp"
#include "menu_font.hpp"
#include "particle_effects.hpp"
#include "player_nametags.hpp"
#include "player_score.hpp"
#include "retail_front_menu.hpp"
#include "game_mods.hpp"
#include "scene.hpp"
#include "soldier_inventory.hpp"
#include "soldier_kit_model.hpp"
#include "soldier_lifecycle.hpp"
#include "soldier_model.hpp"
#include "soldier_preview.hpp"
#include "spawn_menu.hpp"
#include "terrain.hpp"
#include "vehicle_engine_audio.hpp"
#include "vehicle_model.hpp"
#include "vehicle_rotation_audio.hpp"
#include "vehicle_tracks.hpp"
#include "vehicle_weapons.hpp"
#include "ambient_audio.hpp"
#include "vfs.hpp"
#include <functional>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <set>

static int failures=0,passed=0;
static void stage(const char* name,const std::function<void()>& run){
    try{run();++passed;std::cout<<"ok    "<<name<<"\n";}
    catch(const std::exception& e){++failures;std::cout<<"FAIL  "<<name<<": "<<e.what()<<"\n";}
}
template<class List> static void show(const char* what,const List& list,size_t most=6){
    size_t n=0;for(const auto& item:list){if(n++<most)std::cout<<"      "<<what<<": "<<item<<"\n";}
    if(n>most)std::cout<<"      ... "<<n<<" "<<what<<" in all\n";
}

int main(int argc,char** argv){
    if(argc<2){std::cerr<<"Usage: bfv_round_check <level archive .rfa> [level script]\n";return 2;}
    const std::filesystem::path path=argv[1];const std::string levelScript=argc>2?argv[2]:"Conquest.con";
    std::cout<<"game folder: "<<bf::gameFolder()<<", level script "<<levelScript<<"\n";
    bf::Vfs assets;bf::Terrain terrain;bf::Scene scene;
    try{assets.mountLevel(path);terrain=bf::Terrain::load(assets,path.stem().string());scene=bf::Scene::load(assets,terrain.prefix,&terrain);}
    catch(const std::exception& e){std::cout<<"FAIL  level, terrain and scene: "<<e.what()<<"\n";return 1;}
    const std::string placementMode="Conquest";

    // The soldier and the physics materials.
    std::string soldierScript;bf::ContactMaterialLoad contact;bool haveContact=false;
    bf::SoldierPreviewSettings previewSettings{};bf::SoldierPoseCameras poseCameras{};bf::SoldierLookLimits lookLimits{};
    stage("soldier data (commonsoldierdata.inc)",[&]{
        soldierScript=assets.text("objects/soldiers/common/commonsoldierdata.inc");
        previewSettings=bf::SoldierPreviewSettings::load(soldierScript);poseCameras=bf::SoldierPoseCameras::load(soldierScript);
        lookLimits=bf::SoldierLookLimits::load(soldierScript);
    });
    decltype(bf::loadArmedAnimations(std::declval<bf::Vfs&>())) landAnimations;bool haveArmed=false;
    stage("armed soldier animations",[&]{
        landAnimations=bf::loadArmedAnimations(assets);haveArmed=true;
        std::cout<<"      "<<landAnimations.definitions.states.size()<<" animation states\n";show("issue",landAnimations.diagnostics);
    });
    stage("physics materials (materialmanagerdefine.con)",[&]{
        contact=bf::loadContactMaterials(assets,bf::gamePath("game/materialmanagerdefine.con"));haveContact=true;
        if(!contact.complete())throw std::runtime_error("material definitions are incomplete");
    });

    // The round: control points, vehicles, kits, weapons, effects.
    bf::ConquestCatalog conquest;bool haveConquest=false;
    stage("control points and round settings (conquest)",[&]{
        conquest=bf::ConquestCatalog::loadScript(assets,terrain.prefix,levelScript,true);haveConquest=true;
        std::cout<<"      "<<conquest.points.size()<<" control points\n";
        for(const auto& p:conquest.points)std::cout<<"      point "<<p.name<<" team "<<p.team<<" at "<<p.position.x<<", "<<p.position.z<<"\n";
    });
    bf::VehicleModels vehicles;bool haveVehicles=false;
    stage("vehicles (objects, geometry, physics)",[&]{
        vehicles=bf::VehicleModels::load(assets,terrain.prefix,placementMode,conquest,true);haveVehicles=true;
        std::cout<<"      "<<vehicles.vehicles.size()<<" placed vehicles, "<<vehicles.spawnTemplates.size()<<" spawn templates, "<<vehicles.meshes.size()<<" meshes\n";
        std::map<std::string,int> names;for(const auto& v:vehicles.vehicles)names[v.name]++;
        for(const auto& [n,c]:names)std::cout<<"      vehicle "<<n<<" x"<<c<<"\n";
        show("omitted",[&]{std::vector<std::string> o;for(const auto& [k,c]:vehicles.omitted)o.push_back(std::to_string(c)+" "+k);return o;}(),12);
        show("console warning",vehicles.consoleWarnings);
    });
    bf::VehicleModels presentation;
    if(haveVehicles){
        presentation=vehicles;
        for(const auto& entry:vehicles.spawnTemplates)
            if(std::none_of(vehicles.vehicles.begin(),vehicles.vehicles.end(),[&](const auto& o){return o.name==entry.first;}))presentation.vehicles.push_back(entry.second);
    }
    bf::CameraShakeDefinitions shakes;
    stage("camera shakes",[&]{shakes=bf::CameraShakeDefinitions::forVehicles(assets,presentation);show("issue",shakes.issues);});
    bf::KitMenuProfile kitProfile;bf::SoldierInventoryCatalog inventory;bool haveInventory=false;
    stage("kits (kit menu, inventory, hand weapons)",[&]{
        kitProfile=bf::KitMenuProfile::load(assets,terrain.prefix);
        std::vector<std::string> kitNames;for(const auto& [team,kits]:kitProfile.teams){(void)team;for(const auto& [i,kit]:kits){(void)i;kitNames.push_back(kit.objectTemplate);}}
        for(const auto& [name,object]:vehicles.spawnTemplates)
            if(!object.nodes.empty()&&object.nodes.front().type=="kit"&&std::find(kitNames.begin(),kitNames.end(),name)==kitNames.end())kitNames.push_back(name);
        show("kit",kitNames,12);
        inventory=bf::SoldierInventoryCatalog::load(assets,kitNames);haveInventory=true;
        std::cout<<"      "<<inventory.kits.size()<<" kits, "<<inventory.items.size()<<" hand items\n";
        show("issue",inventory.issues);show("console warning",inventory.consoleWarnings);
    });
    bf::VehicleWeaponCatalog weapons;bool haveWeapons=false;
    stage("weapons and projectiles",[&]{
        auto weaponModels=presentation;auto hand=inventory.weaponProjection();
        weaponModels.vehicles.insert(weaponModels.vehicles.end(),hand.vehicles.begin(),hand.vehicles.end());
        weapons=bf::VehicleWeaponCatalog::load(assets,weaponModels,[&](const std::string& n){return shakes.find(n)!=nullptr;},nullptr,false);haveWeapons=true;
        std::cout<<"      "<<weapons.weapons.size()<<" weapons, "<<weapons.projectiles.size()<<" projectiles\n";show("issue",weapons.issues);
    });
    std::vector<std::string> effects(vehicles.spawnerEffectResources.begin(),vehicles.spawnerEffectResources.end());std::vector<uint32_t> projectileMaterials;
    for(const auto& [n,w]:weapons.weapons){(void)n;if(!w.barrelEffect.empty())effects.push_back(w.barrelEffect);for(const auto& c:w.childEffects)effects.push_back(c.effect);}
    for(const auto& [n,p]:weapons.projectiles){(void)n;projectileMaterials.push_back(uint32_t(p.material));if(p.useMMOnEndEffect)projectileMaterials.push_back(uint32_t(p.secondaryMaterial));
        if(!p.startEffect.empty())effects.push_back(p.startEffect);if(!p.endEffect.empty())effects.push_back(p.endEffect);for(const auto& c:p.childEffects)effects.push_back(c.effect);}
    bf::GameplaySoundBank bank;
    stage("effect sounds (impacts, weapons)",[&]{
        auto effectSounds=bf::VehicleEffectSounds::load(assets,presentation,bank,projectileMaterials,effects);
        for(auto m:projectileMaterials){auto names=effectSounds.collisionTemplateNames(m);effects.insert(effects.end(),names.begin(),names.end());}
    });
    effects.insert(effects.end(),vehicles.vehicleEffectResources.begin(),vehicles.vehicleEffectResources.end());
    stage("particle effects",[&]{auto p=bf::ParticleEffects::load(assets,presentation,effects,1024);
        std::cout<<"      "<<p.meshes.size()<<" effect meshes, "<<p.textures.size()<<" textures\n";show("issue",p.issues);});
    stage("damage materials",[&]{(void)bf::DamageMaterials::load(assets);});
    bf::SoldierSpawnCatalog spawns;bool haveSpawns=false;
    stage("spawn points and soldier templates",[&]{
        spawns=bf::SoldierSpawnCatalog::load(assets,terrain.prefix,vehicles,placementMode);haveSpawns=true;
        for(const auto& [team,name]:spawns.soldierTemplates)std::cout<<"      team "<<team<<" soldier "<<name<<"\n";
    });
    stage("round text and combat area",[&]{(void)bf::ConquestRoundText::load(assets,terrain.prefix);(void)bf::CombatAreaSettings::load(assets,terrain.prefix);});

    // Sounds.
    stage("engine and rotation sounds",[&]{
        auto engines=bf::VehicleEngineSounds::load(assets,vehicles,bank);std::cout<<"      "<<engines.bindings.size()<<" engine sound bindings\n";show("issue",engines.issues);
        auto rotations=bf::VehicleRotationSounds::load(assets,vehicles,bank);std::cout<<"      "<<rotations.bindings.size()<<" rotation sound bindings\n";show("issue",rotations.issues);
    });
    stage("soldier sounds and radio voices",[&]{
        auto soldierSounds=bf::SoldierSoundProfile::load(assets);bank.loadSoldier(assets,soldierSounds,"USEnglish");
        for(const auto& [team,name]:spawns.soldierTemplates){
            auto definition=bf::SoldierVisualDefinition::load(assets,name);
            if(definition.radioLanguage.empty())throw std::runtime_error("missing soldier radio language for "+name);
            bank.load(assets,soldierSounds.performances[23],definition.radioLanguage,soldierSounds.performances[23]+"@"+bf::canonical(definition.radioLanguage));
            std::cout<<"      team "<<team<<" radio language "<<definition.radioLanguage<<"\n";
        }
    });
    stage("gameplay, menu and weapon sounds",[&]{
        bank.load(assets,bf::gamePath("game/gameplay.ssc"),"USEnglish");bank.load(assets,bf::gamePath("game/heartbeats.ssc"),"");
        bank.load(assets,"menu/menuradiosound.ssc","UsEnglish");
        for(const auto& [n,w]:weapons.weapons){(void)n;for(const auto& s:w.soundScripts)bank.load(assets,s,"");}
        show("missing include",bank.missingIncludes);
    });
    stage("ambient and flag sounds",[&]{
        auto ambient=bf::AmbientSoundCatalog::load(assets,scene,bank,&presentation);std::cout<<"      "<<ambient.objects.size()<<" ambient bindings\n";show("issue",ambient.issues);
        auto flags=bf::ConquestFlagSoundCatalog::load(assets,vehicles,conquest,bank);show("issue",flags.issues);
    });

    // HUD, menus and fonts.
    bf::SpawnMenuProfile spawnMenu;
    stage("spawn menu and in-game HUD profiles (menu/ingame, loadmenu, radiomenu)",[&]{
        spawnMenu=bf::SpawnMenuProfile::load(assets);
        const auto ingame=assets.read("menu/ingame");
        (void)bf::SpawnMenuProfile::conquestFromMenu(ingame);(void)bf::SpawnMenuProfile::scoreboardFromMenu(ingame);
        (void)bf::SpawnMenuProfile::roundClockFromMenu(ingame);(void)bf::SpawnMenuProfile::messagesFromMenu(ingame);
        (void)bf::IngameChat::load(ingame);(void)bf::SpawnMenuProfile::artilleryFromMenu(ingame);
        (void)bf::SpawnMenuProfile::hitIndicationFromMenu(ingame);(void)bf::SpawnMenuProfile::combatAreaFromMenu(ingame);
        (void)bf::SpawnMenuProfile::damageFromMenu(ingame);(void)bf::SpawnMenuProfile::submarineFromMenu(ingame);
        const auto load=assets.read("menu/loadmenu");
        (void)bf::SpawnMenuProfile::debriefingHeadingFromMenu(load);(void)bf::SpawnMenuProfile::debriefingFromMenu(load);
        (void)bf::SpawnMenuProfile::radioFromMenu(assets.read("menu/radiomenu"));
    });
    stage("menu text, scores and HUD",[&]{(void)bf::MenuLexicon::load(assets);(void)bf::PlayerScoreWeights::load(assets,2);(void)bf::HudProfile::load(assets);});
    stage("fonts and name tags",[&]{
        auto names=spawnMenu.fonts();size_t n=0;for(const auto& name:names){(void)bf::MenuFont::load(assets,name);++n;}
        auto tags=bf::RenderFont::parse(assets.text(bf::gameFolder()=="bfvietnam"?"font/BfVietnam.font":"font/BF1942.font"));
        (void)bf::decodeMenuTGA(assets.read(tags.texture));std::cout<<"      "<<n<<" menu fonts\n";
    });
    stage("spawn map and minimap",[&]{
        auto map=bf::SpawnMapProfile::load(assets,terrain.prefix,conquest);auto gameplay=bf::GameplayMapProfile::load(assets,terrain.prefix);
        auto names=map.textures();for(const auto& n:gameplay.textures())names.push_back(n);
        for(const auto& n:names)(void)bf::decodeDDS(assets.read(n));std::cout<<"      "<<names.size()<<" map pictures\n";
    });

    // Models: hand weapons, kits, soldiers, vehicle tracks.
    stage("hand weapon models",[&]{size_t n=0;std::vector<std::string> bad;
        for(const auto& [name,item]:inventory.items)try{bf::HandheldModel m(assets,bf::HandheldVisualDefinition::load(assets,item.name,item.source,inventory.geometryDeclarations),landAnimations.definitions);++n;}
            catch(const std::exception& e){bad.push_back(name+": "+e.what());}
        std::cout<<"      "<<n<<" loaded\n";show("failed",bad,12);if(!bad.empty())throw std::runtime_error(std::to_string(bad.size())+" hand weapons failed");});
    stage("kit models",[&]{for(const auto& [name,kit]:inventory.kits)bf::SoldierKitVisualModel model(assets,kit);});
    stage("soldier models",[&]{for(const auto& [team,name]:spawns.soldierTemplates){bf::SoldierFirstPersonModel m(assets,bf::SoldierVisualDefinition::load(assets,name));
        std::cout<<"      team "<<team<<": "<<m.parts.size()<<" parts\n";}});
    stage("vehicle tracks",[&]{size_t n=0;for(const auto& v:vehicles.vehicles)for(size_t node=0;node<v.nodes.size();++node){const auto& s=v.nodes[node];
        if(s.animatedSkin.empty()||s.animationBoneNodes.empty()||s.mesh.empty())continue;bf::VehicleTrackMesh t(assets,v,node,vehicles.meshes.at(s.mesh));++n;}
        std::cout<<"      "<<n<<" tracks\n";});

    // The main menu (front end): the game's shared archives, the menu graph and its text, and every page's frame.
    stage("main menu (front end): graph, text and every page",[&]{
        const auto root=path.parent_path().parent_path().parent_path().parent_path().parent_path().parent_path();
        const auto mod=bf::GameModCatalog::discover(root).activate(path.parent_path().parent_path().parent_path().parent_path().filename().string());
        bf::Vfs shared;mod.mountShared(shared);
        auto graph=bf::RetailFrontMenu::load(shared);const auto lexicon=bf::MenuLexicon::load(shared);
        // what initForMenu needs before the first page: the mouse pointer picture and the default player name
        const auto pointer=bf::decodeMenuTGA(shared.read(bf::SpawnMenuProfile::textureAsset(shared,"mouse_s2.tga")));
        std::cout<<"      mouse pointer "<<pointer.width<<"x"<<pointer.height<<", default name \""<<bf::menuUTF8(lexicon.at("DEFAULT_PLAYER_NAME"))<<"\"\n";
        const char* names[]={"Home","SinglePlayer","InstantBattle","Profile","Options","GeneralOptions","Controls","CustomGame","Multiplayer",
            "Internet","Local","CreateGame","Loading","Intro","Sound","Video","Credits"};
        std::vector<std::string> bad;size_t items=0;
        for(int page=0;page<=int(bf::RetailFrontPage::Credits);++page)try{auto frame=graph.frame(bf::RetailFrontPage(page));items+=frame.draws.size();}
            catch(const std::exception& e){bad.push_back(std::string(names[page])+": "+e.what());}
        std::cout<<"      "<<items<<" things drawn across the pages\n";show("page failed",bad,17);
        if(!bad.empty())throw std::runtime_error(std::to_string(bad.size())+" menu pages failed");
        // the way into a round: Home's navigation, Single Player's Instant Battle, and its start button
        auto has=[&](bf::RetailFrontPage page,const char* action){const auto f=graph.frame(page);
            return std::any_of(f.buttons.begin(),f.buttons.end(),[&](const auto& b){return b.action==action;});};
        std::vector<std::string> missing;
        for(const auto& [page,action]:std::vector<std::pair<bf::RetailFrontPage,const char*>>{
            {bf::RetailFrontPage::Home,"MainNavigationSingleplayer"},{bf::RetailFrontPage::Home,"MainNavigationMultiplayer"},
            {bf::RetailFrontPage::Home,"MainNavigationOptions"},{bf::RetailFrontPage::SinglePlayer,"SkirmishNavigation"},
            {bf::RetailFrontPage::InstantBattle,"Skirmish/StartSkirmish"}})
            if(!has(page,action))missing.push_back(std::string(names[int(page)])+": "+action);
        show("button missing",missing,10);
        if(!missing.empty())throw std::runtime_error(std::to_string(missing.size())+" menu buttons missing");
    });
    stage("original AI curves and recoil tables (from the game's exe)",[&]{
        bf::initializeRetailValuesForLevel(path);
        const auto& t=bf::retailGameplayTables();
        std::cout<<"      steering[50] "<<t.steering[50]<<", recoil return[1] "<<t.recoilReturn[1]<<"\n";
    });
    stage("round settings: crosshair, name tags, chat controls (loadMapRenderer)",[&]{
        const auto root=path.parent_path().parent_path().parent_path().parent_path().parent_path().parent_path();
        const auto mod=bf::GameModCatalog::discover(root).activate(path.parent_path().parent_path().parent_path().parent_path().filename().string());
        auto read=[&](const std::string& name)->std::string{const auto file=mod.resolveFile(name);if(!std::filesystem::exists(file))return {};
            std::ifstream in(file);return std::string(std::istreambuf_iterator<char>(in),{});};
        const auto general=read("Settings/Profiles/Default/GeneralOptions.con"),server=read("Settings/ServerSettings.con");
        std::cout<<"      general options "<<general.size()<<" bytes, server settings "<<server.size()<<" bytes\n";
        (void)bf::CrosshairProfile::load(assets,general,server,true);(void)bf::originalNameTagSettings(server);
        (void)bf::ChatControls::load(mod,"Custom");
    });
    stage("main menu settings: match, create game, profiles, controls, keys",[&]{
        const auto root=path.parent_path().parent_path().parent_path().parent_path().parent_path().parent_path();
        const auto mod=bf::GameModCatalog::discover(root).activate(path.parent_path().parent_path().parent_path().parent_path().filename().string());
        (void)bf::FrontSkirmishSettings::load(mod);(void)bf::FrontCreateSettings::load(mod);
        const auto profiles=bf::FrontProfiles::installed(mod.mod().directory);
        (void)bf::FrontAirSettings::load(mod,"Default");(void)bf::FrontKeyBindings::load(mod,"Default");
        std::cout<<"      "<<profiles.rows.size()<<" profile(s)\n";
    });
    stage("main menu intro movie",[&]{
        const auto root=path.parent_path().parent_path().parent_path().parent_path().parent_path().parent_path();
        const auto mod=bf::GameModCatalog::discover(root).activate(path.parent_path().parent_path().parent_path().parent_path().filename().string());
        const auto file=mod.resolveFile(mod.mod().introMovie);
        std::cout<<"      "<<mod.mod().introMovie<<(file.empty()?" not installed: the menu skips it":" found")<<"\n";
    });
    stage("level list and loading pictures (main menu)",[&]{
        const auto root=path.parent_path().parent_path().parent_path().parent_path().parent_path().parent_path();
        const auto mod=bf::GameModCatalog::discover(root).activate(path.parent_path().parent_path().parent_path().parent_path().filename().string());
        const auto levels=bf::FrontLevel::catalog(mod);size_t pictures=0;std::vector<std::string> without;
        for(const auto& l:levels){if(!l.levelLoadPictureAsset.empty())++pictures;else without.push_back(l.archive.stem().string());}
        std::cout<<"      "<<levels.size()<<" levels, "<<pictures<<" with a loading picture\n";show("no loading picture",without,20);
        if(levels.empty())throw std::runtime_error("no levels in the menu's catalog");
    });

    // A few seconds of the local round: a soldier walks to the first vehicle, gets in and drives.
    if(haveVehicles&&haveContact)stage("local round: soldier gets into a vehicle and drives",[&]{
        std::string step="movement animations";
        try{
        auto animations=bf::loadMovementAnimations(assets);step="live world (vehicle physics)";
        bf::JeepLiveWorld world(vehicles,terrain,scene,contact.materials);step="first vehicle";
        if(world.jeeps.empty())throw std::runtime_error("no drivable vehicle in the live world");
        auto origin=bf::originalTransformPoint(world.jeeps[0]->physics.graph.nodes[0]->object.worldTransform(),bf::V3{-1.2f,0,-1});
        origin.y=terrain.facetedCollisionSurfaceAt(origin.x,origin.z).height+1;
        step="soldier";
        bf::SoldierPreview soldier(terrain,scene,contact.materials,previewSettings.mass,previewSettings.drag,origin,&animations.definitions,&poseCameras,0,&lookLimits,true);
        step="stepping the world";
        for(unsigned i=0;i<120;++i)world.step(soldier,{});step="getting in and driving";
        bf::JeepLiveInput input;input.use=true;world.step(soldier,input);
        std::cout<<"      "<<world.jeeps.size()<<" live vehicles; first "<<vehicles.vehicles[world.jeeps[0]->modelIndex].name<<"; entered "<<(world.driving()?"yes":"no")<<"\n";
        const auto start=world.jeeps[0]->physics.body.linear.position;input.soldier.forward=1;
        for(unsigned i=0;i<90;++i){input.use=i<20;world.step(soldier,input);}
        const auto moved=simd::length(world.jeeps[0]->physics.body.linear.position-start);
        std::cout<<"      drove "<<moved<<" m in 3 s\n";
        if(!soldier.stoppedReason().empty())throw std::runtime_error("soldier stopped: "+soldier.stoppedReason());
        }catch(const std::exception& e){throw std::runtime_error(step+": "+e.what());}
    });

    std::cout<<passed<<" stages passed, "<<failures<<" failed\n";
    return failures?1:0;
}
