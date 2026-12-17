// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_server_passenger_frame.hpp"
#include "ai_infantry_change.hpp"
#include "ai_server_vehicle_frame.hpp"
#include "ai_bot_registration.hpp"
#include "ai_hosted_main_world.hpp"
#include "ai_server_soldiers.hpp"
#include "ai_server_infantry_information.hpp"
#include "ai_server_infantry_frame.hpp"
#include "ai_infantry_encounter_sight.hpp"
#include "ai_hosted_local_soldier.hpp"
#include "ai_server_spawn_behaviors.hpp"
#include "player_control_networkable.hpp"
#include "simple_object_networkable.hpp"
#include "ai_host_level.hpp"
#include "ai_strategic_turn.hpp"
#include "ai_strategic_map.hpp"
#include "ai_strategic_side.hpp"
#include "ai_server_playing.hpp"
#include "ai_server_spawn_selection.hpp"
#include "ai_server_vehicle_positions.hpp"
#include "ai_player_identity.hpp"
#include "player_manager.hpp"
#include "server_ai_player_factory.hpp"
#include "ai_population_names.hpp"
#include "ai_population.hpp"
#include "ai_view_settings.hpp"
#include "ai_lod_manager.hpp"
#include "renderer_video_mode.hpp"
#include "render_view_runtime.hpp"
#include <fstream>
#include <sstream>
#include "player_network_registration.hpp"
#include "object_template_registry.hpp"
#include "ai_bot_capacity.hpp"
#include "ai_interpreter_setup.hpp"
#include "ai_main_clock.hpp"
#include "particle_effects.hpp"
#include "vfs.hpp"
#include "hosted_free_camera_world.hpp"
#include "system_exact_time.hpp"
#include "player_render_view.hpp"
#include <cstdlib>
#include <iostream>
#include <strings.h>
#include "ai_hosted_lifetime.hpp"
#include "ai_hosted_bot_lives.hpp"
#include "front_skirmish.hpp"
#include "ai_royale_orders.hpp"
#include <coroutine>
namespace bf {
// The same bootstrap binds real owners for the client and isolated server
// regressions. Setup supplies platform inputs and can inspect phase boundaries.
template<class Setup>
AiHostedLifetime openAiHostedRound(Setup& setup,Vfs& assets,const std::filesystem::path& levelArchive,
        const Terrain& terrain,const VehicleModels& vehicles,ConquestState& conquest) {
    const auto prefix=terrain.prefix+"/";
    const bool moving=setup.moving();
    const FrontMatchSettings* match=nullptr;
    if constexpr(requires{setup.matchSettings;})if(setup.matchSettings)match=&*setup.matchSettings;
    uint32_t auditRandomState=1;
    auto randomWord=[&]{
        if constexpr(Setup::audited)return originalSpawnRandom(auditRandomState);
        else return originalSpawnRandom(setup.spawnRandomState);
    };
    SoldierPlayerOwners players;AiPlayerIdentityBindings bindings;
    AiPlayerNameIndex names([](const std::string& a,const std::string& b){return strcasecmp(a.c_str(),b.c_str())==0;});
    PlayerNetworkMemoryState networkMemory;
    PlayerManager manager(names,{
        [](uint32_t cid)->std::optional<PlayerManagerClassInfo>{
            demand(cid==PlayerConstruction::classId,"Unregistered class in hosted BFPlayer factory");
            return PlayerManagerClassInfo{cid,0x8c425c};},
        {&networkMemory}});
    AiPlayerSharedState playerShared;AiLodManager* publishedLod=nullptr;
    AiLodManagerServices lodServices;lodServices.publishedPlayerManager=[&]{return &manager;};
    AiLodManagerConsole lodConsole(playerShared,lodServices,publishedLod);
    AiHostedMainWorld aiWorld;
    AiServerSoldierWorld* liveSoldiers=nullptr;
    AiServerSoldiers* serverActors=nullptr;
    AiInfantryEncounterSight* serverSight=nullptr;
    auto vehicleFor=[&](ObjectNode& o){return serverActors?serverActors->vehicle(o):nullptr;};
    std::map<const void*,AiSpawnWorldPosition> gridPositions;
    aiWorld.information.position=[&](void* p)->const AiSpawnWorldPosition&{
        if(const auto* real=aiWorld.informationWorld.identify(p))return gridPositions[p]=real->position();
        auto* known=liveSoldiers?liveSoldiers->knowledge().world().identify(p):nullptr;
        demand(known,"Grid position lost its Real or Known generation");return known->position();
    };
    aiWorld.information.largestRadius=[&](void* p){
        if(auto* r=aiWorld.informationWorld.identify(p))if(auto* v=vehicleFor(*r->object))
            return (r->flags&1)?v->physical(*r->object).radius(r->handle):0.f;
        if(auto* real=aiWorld.informationWorld.identify(p))if(serverSight){
            if(auto* cover=serverSight->coverInfo(*real))
                return cover->physical?cover->physical->radius():0.f;
        }
        demand(liveSoldiers,"Unexpected Physical before soldier world initialization");
        if(auto* known=liveSoldiers->knowledge().world().identify(p))if(auto* v=vehicleFor(known->object())){
            auto h=v->informationForSide(known->object(),known->observerSide());
            return known->flags()&1u?v->knownRadius(h):0.f;
        }
        return liveSoldiers->physicalRadius(p);};
    aiWorld.information.update=[&](void* p){
        if(auto* real=aiWorld.informationWorld.identify(p)){(void)real->sort();return;}
        auto* known=liveSoldiers?liveSoldiers->knowledge().world().identify(p):nullptr;
        demand(known,"Grid sort lost generation");(void)known->sort();};
    AiSetupRendererState setupRenderer;
    setupRenderer.setDedicatedServer(1);
    AiBotCapacitySettings capacity;AiInterpreterSetup interpreters;AiViewSettings viewSettings;
    AiPopulationNames authoredNames;
    AiViewBotManager* publishedViewBots=nullptr;
    AiViewSettingsServices viewServices{[&]{return publishedViewBots;},{},[&]{return publishedLod?&publishedLod->distances():nullptr;}};
    AiServerSpawnBehaviorCatalog spawnBehaviors(aiWorld.informationWorld,[&]{return capacity.maximumBots();},&interpreters);
    AiBehaviorRegistry behaviors([&](const std::string& name){return interpreters.vehicle(name);},
        [&](int vehicle,const AiBehaviorDeclaration& decl){spawnBehaviors.constructed(vehicle,decl);});
    AiMoralRegistry morals([&]{return behaviors.behaviorCount();});AiKitRegistry kits;
    unsigned unsupported=0;
    AiMainSettingsView actualSettings{interpreters,behaviors,aiWorld.navigation,capacity,aiWorld.gridSettings,&setupRenderer};
    // Setup::startSetup sets AISettingsModifier's skill before AIDefault and
    // level scripts. Later authored setters retain their original precedence.
    if(match)actualSettings.turn.botSkill=match->royale?1-(1-match->botSkill)*.35f:match->botSkill; // alone against all, they need it
    if(match&&match->royale)aiWorld.gridSettings.setSquads(firstSquad+int(setup.requestedBots)); // the human has the first
    ParticleRandom random(setup.uniformSeed);unsigned cDraws=0,moralDraws=0;
    auto mainSources=aiWorld.bind(assets,prefix,actualSettings,playerShared,
        {[&]{if constexpr (Setup::audited) ++cDraws;return randomWord();},[&]{return random.uniform();}});
    mainSources.performance=setup.performance();
    mainSources.publishedBehaviorManager = [&] { return &behaviors; };
    AiConsoleMainOwner mainConsole(aiWorld.main);
    AiHostLevel hostLevel(mainConsole, mainSources);
    AiStartupConsole console([&](const std::string& path)->std::optional<std::string>{
        return assets.contains(path)?std::optional<std::string>(assets.text(path)):std::nullopt;},
        [&](const AiStartupCommand& command){
            auto result=aiWorld.worldCommand(command);
            if(result.status==AiStartupCommandStatus::Unsupported)result=hostLevel.dispatch(command);
            if(result.status==AiStartupCommandStatus::Unsupported)result=capacity.dispatch(command);
            if(result.status==AiStartupCommandStatus::Unsupported)result=lodConsole.dispatch(command);
            if(result.status==AiStartupCommandStatus::Unsupported)result=viewSettings.dispatch(command,viewServices);
            if(result.status==AiStartupCommandStatus::Unsupported)result=authoredNames.dispatch(command);
            if(result.status==AiStartupCommandStatus::Unsupported)result=interpreters.dispatch(command);
            if(result.status==AiStartupCommandStatus::Unsupported)result=behaviors.dispatch(command);
            if(result.status==AiStartupCommandStatus::Unsupported)result=morals.dispatch(command);
            if(result.status==AiStartupCommandStatus::Unsupported&&capacity.radio())result=capacity.radio()->dispatch(command);
            if(result.status==AiStartupCommandStatus::Unsupported){
                const auto kit=kits.command(command.name,command.args,{command.source.file,command.source.line});
                if(kit.status==AiCommandStatus::Applied)return AiStartupCommandResult{AiStartupCommandStatus::Applied,{}};
                if(kit.status==AiCommandStatus::Rejected)return AiStartupCommandResult{AiStartupCommandStatus::Rejected,kit.diagnostic};
                if constexpr (Setup::audited) ++unsupported;
            }
            return result;
        });
    console.relativePaths=true;console.constant=originalAiStartupConstant;
    // These are unchanged authored inputs, not a substitute for full Game/Setup startup.
    demand(console.run({"bf1942/game/aidefault.con"})&&console.run({"bf1942/game/aibehaviours.con"})&&
        console.run({"objects/items/basekit/ai/objects.con"})&&
        console.run({*originalAiNameScript(prefix,true,2)}),"Original bot and Kit declarations missing");
    // The original level command creates Main on this same owner graph. The
    // later navigation commands populate its own pathfinding storage. Other
    // module/SAI/Game commands retain explicit unsupported diagnostics.
    AiStartupConsole levelSettings([&](const std::string& path)->std::optional<std::string>{
        return assets.contains(path)?std::optional<std::string>(assets.text(path)):std::nullopt;},
        [&](const AiStartupCommand& command)->AiStartupCommandResult{
            auto r=viewSettings.dispatch(command,viewServices);if(r.status!=AiStartupCommandStatus::Unsupported)return r;
            r=aiWorld.worldCommand(command);if(r.status!=AiStartupCommandStatus::Unsupported)return r;
            return hostLevel.dispatch(command);
        });
    levelSettings.relativePaths=true;levelSettings.constant=originalAiStartupConstant;
    const auto levelScript=match?match->levelScript():std::string("Coop.con");
    demand(levelSettings.run({"bf1942/game/init.con"})&&levelSettings.run({prefix+"init.con"})&&
        levelSettings.run({prefix+levelScript,{"host"}}),"Could not run selected hosted level declarations");
    if(!aiWorld.main.main||!aiWorld.main.main->owner->pathfinding().setup().loaded()){
        std::string message="Hosted navigation did not load";
        for(const auto& diagnostic:levelSettings.diagnostics)
            if(canonical(diagnostic.source.file).find("aipathfinding")!=std::string::npos)
                message+="\n"+diagnostic.source.file+":"+std::to_string(diagnostic.source.line)+": "+diagnostic.message;
        throw std::runtime_error(message);
    }
    if constexpr (Setup::audited) setup.checkSettings(capacity, behaviors, unsupported, viewSettings, publishedLod, lodConsole, levelSettings);

    demand(mainConsole.associatedMain()&&mainConsole.associatedMain()->initialization().initializationReturned(),"Level did not initialize actual Main");
    auto& main=*mainConsole.associatedMain();auto& clock=main.clock();
    const bool royale=match&&match->royale;
    if(royale)main.actionState().strategicEnabled=0; // no flags to win: RoyaleOrders sends the bots
    if(match)main.actionState().setSystemQuotient(double(float(match->cpuPercent)/100.f));
    auto& runtime=main.bots().runtime();auto& pool=main.bots().pool();auto& paths=main.pathfinding().resources();
    if constexpr (Setup::audited) setup.checkNavigation(paths, cDraws, main, runtime, pool, aiWorld);
    const auto& catalog = hostLevel.conquestCatalog();
    if constexpr (Setup::audited) setup.checkCatalog(catalog, hostLevel);
    auto rosterForSide = [&main](unsigned team) { return main.strategicRoster(team); };
    if constexpr (Setup::audited) setup.checkSides(main, aiWorld);
    ObjectTemplateRegistry cameraTemplates;
    AiStartupConsole cameraDeclarations([&](const std::string& path)->std::optional<std::string>{
        return assets.contains(path)?std::optional<std::string>(assets.text(path)):std::nullopt;},
        [&](const AiStartupCommand& command){return cameraTemplates.dispatch(command);});cameraDeclarations.relativePaths=true;
    demand(cameraDeclarations.run({"objects/move_files/freecamera/object.con"}),"Could not load FreeCamera declarations");
    if constexpr (Setup::audited) setup.checkCameraDeclarations(cameraDeclarations);
    NetworkableInfoManager cameraInfo;
    loadLevelNetworkableInfo(assets,cameraInfo,true);
    FreeCameraNetworkMemory cameraMemory(networkMemory);
    ObjectIdentityRegistry* hostedIds=nullptr;
    if constexpr (!Setup::audited){
        hostedIds=setup.local.weaponProjectiles().objectRegistry();
        demand(hostedIds,"The hosted equipment and actors require the same ObjectManager");
    }
    HostedFreeCameraWorld cameraWorld(cameraTemplates,cameraMemory,cameraInfo,simd::float2{aiWorld.world.x(),aiWorld.world.z()},hostedIds);
    RespawnClock dedicatedRespawn;
    auto& respawn=[&]() -> RespawnClock& {
        if constexpr(Setup::audited)return dedicatedRespawn;
        else return setup.local.spawnClock();
    }();
    PlayerNetworkRegistration network;PlayerNetworkServerClients serverClients;
    ServerPlayerCreationRecords server;server.initializePlayerCounters();
    if(match)server.setMaximumPlayers(int(match->players));
    SystemExactTime systemTime(nativeAiPerformanceCounter());systemTime.resetExactTime();
    auto& pendingAi=main.pendingPlayers();PlayerRenderViewSharedState renderShared;
    const auto videoDimensions=setup.displayDimensions();
    EngineClassRegistry renderClasses([](const auto& a,const auto& b){return strcasecmp(a.c_str(),b.c_str())==0;});
    RendererMiscModule renderModule;renderModule.registerClasses(renderClasses);
    PlayerRenderViewRuntime renderRuntime(renderClasses,renderShared);renderRuntime.createCurrentSingleton();
    auto& currentView=*renderRuntime.current();
    AiStartupConsole videoSettings([&](const std::string& path)->std::optional<std::string>{
        // The shared FileManager search context includes the active mod's
        // declared dependencies. A physical level path need not own settings.
        if(!assets.contains(path))return {};return assets.text(path);},
        [&](const AiStartupCommand& command)->AiStartupCommandResult{
            if(canonical(command.name)!="renderer.fieldofview")return {};
            // Explicit successful numeric-argument bridge for this unchanged
            // input. Full original typed Console argument conversion remains
            // separate from recovered5b80b4's already-float setter consumer.
            demand(command.args.size()==1,"Expected authored typed renderer FOV argument");
            std::istringstream input(command.args[0]);float value=0;input>>value;
            demand(!input.fail(),"Unadmitted renderer numeric argument");renderRuntime.setCurrentFieldOfView(value);
            return {AiStartupCommandStatus::Applied,{}};
        });
    demand(videoSettings.run({"Settings/VideoDefault.con"}),"Could not load installed video defaults");
    if constexpr (Setup::audited) setup.checkPlayerView(currentView, renderShared);
    PlayerRenderViewSources viewSources{[&]{return videoDimensions;},[&]{return viewSettings.viewDistance();},
        [&]()->const PlayerRenderView&{return renderRuntime.currentView();}};
    struct MenuCheckpoint {const void* mapNode=nullptr;} menu;
    ServerPlayerPublicationServices publication;
    publication.aiMain=[&]{return aiWorld.main.main?&aiWorld.main.main->owner->pendingPlayers():nullptr;};publication.clock=&systemTime;
    publication.playerManager=[&]{return &manager;};
    publication.menu=[&]()->std::optional<ServerPlayerMenuView>{return ServerPlayerMenuView{&menu,[&]{return menu.mapNode;}};};
    publication.clients=&serverClients;
    PlayerNetworkServerClients* actualServer=&serverClients;
    AiServerInfantryInformation* liveViews=nullptr;
    AiUnspawnedBotRegistration registration(main.registrationState(),pool,playerShared,behaviors,paths,rosterForSide,{
        [&]{return capacity.maximumBots();},[&]{return behaviors.behaviorCount();},[&]{return behaviors.botBehaviorCount();},
        [&]{return clock.gameTime();},[&](uint32_t h)->const AiStrategicInformation*{
            demand(liveViews,"Strategic equipment requested before authoring soldier world");
            return liveViews->unit(aiWorld.informationWorld.handles().lookup(h));}});
    AiBotActivationSettings activationSettings{behaviors,morals};unsigned activationSettingsReads=0;
    demand(capacity.maximumBots()>=0&&capacity.radio(),"Hosted AI requires authored bot capacity");
    // The client owns the local BFPlayer separately from the AI player factory.
    int localSlots=0,localTeam=0;
    if constexpr (!Setup::audited){
        if(!match&&setup.requestedBots>=unsigned(server.maximumPlayers()))server.setMaximumPlayers(ServerPlayerCreationRecords::playerLimit);
        localSlots=1;
        // Odd-sized bot rosters balance both teams including the human. The
        // smaller even presets continue to field equal bot squads on each side.
        if(match||setup.requestedBots%2)localTeam=setup.local.playerState().team;
        if(royale){
            auto& human=setup.local.localPlayerOwner().player;
            human.squad=firstSquad;main.assignSquad(firstSquad,std::clamp(human.team,1,2));
        }
    }
    const auto freePlayers=unsigned(std::max(0,server.maximumPlayers()-server.totalCount()-localSlots));
    const auto botCount=std::min({setup.requestedBots,unsigned(capacity.maximumBots()),unsigned(pool.size()),freePlayers});
    std::vector<AiRegisteredBot*> registered(botCount);
    ServerAiPlayerFactorySources factorySources;
    const std::array<float,2> teamRatios=match?std::array<float,2>{match->teamRatio[1],match->teamRatio[2]}:std::array<float,2>{1,1};
    factorySources.preparation={[&]{return &manager;},[]{return uint8_t(0);},[&]{return teamRatios;},
        [&]{return randomWord();},{}};
    factorySources.templates=&cameraTemplates;factorySources.respawn=&respawn;
    factorySources.networkManager=[&]{return &network;};
    factorySources.game={[&]{return actualServer!=nullptr;},[&]{return actualServer;}};
    factorySources.objectNetwork=cameraWorld.networkServices();factorySources.clients=&serverClients;
    factorySources.allocateCamera=[&](auto definition){return &cameraWorld.allocate(std::move(definition),cameraWorld.services());};
    factorySources.activeObject=&cameraWorld.activeObject;factorySources.controls=cameraWorld.controls();factorySources.publication=publication;
    ServerUnspawnedAiPlayers factory(server,std::move(factorySources),renderShared,viewSources);
    AiAutomaticPopulationProviders population;
    population.playerCount=[&]{return server.totalCount()+localSlots;};population.maxPlayers=[&]{return server.maximumPlayers();};
    population.captureBotCount=[&]{auto* captured=aiWorld.bots.manager;return [captured]{
        demand(captured,"Population dereferences absent BotManager");return int(captured->owner->runtime().registeredCount());};};
    // Limit this match without invoking the CON setter, which replaces the configured AIRadio.
    population.maxBots=[botCount]{return int(botCount);};
    population.chooseTeam=[&]{return manager.teamToAdd(teamRatios[0],teamRatios[1],[&]{return randomWord();},localTeam);};
    population.name=[&](unsigned team){return authoredNames.choose(team,[&]{return randomWord();},
        [&](const std::string& name){return manager.findName(name)!=nullptr;});};
    population.createUnspawned=[&](const std::string& name,int team){
        cameraWorld.messages.clear();auto& call=factory.begin(name,team);
        demand(call.advance(),"Actual original factory remains in identity retry; population cannot activate it yet");
        if constexpr (Setup::audited) setup.checkCreated(call, factory, cameraWorld, network, viewSettings, currentView, server, pendingAi);
        return call.result();
    };
    population.lookupPlayer=[&](int id)->SoldierPlayerOwner*{
        auto* constructed=manager.findId(id);if(!constructed)return nullptr;
        return &constructed->materialize(players,bindings);
    };
    population.activate=[&](SoldierPlayerOwner& player,int team,const std::string& name){
        // Actual Main association is read after returned-ID lookup, separately
        // from the Main pending FIFO captured by the inner publication.
        auto* publishedMain=aiWorld.main.main;
        demand(publishedMain && &publishedMain->owner->registrationState()==&registration.mainState(),"Population activation lost the published Main's registration state");
        const unsigned n=runtime.registeredCount();auto* constructed=manager.findId(player.player.id);
        demand(constructed&&constructed->nativeOwner()==&player,"Population lost original returned-ID owner");
        auto& identity=constructed->identity();demand(identity.name()==name,"Population changed authored name before activation");
        if constexpr (Setup::audited) setup.checkIdentity(constructed, player, respawn, names, identity, manager);
        if(royale){player.player.squad=firstSquad+1+int(n);main.assignSquad(player.player.squad,team);}
        demand(registration.activate(&player,team,identity.name(),[&]{if constexpr (Setup::audited) ++activationSettingsReads;return &activationSettings;},
            behaviors.basicWeights(),[&]{if constexpr (Setup::audited) ++moralDraws;return random.uniform();}),
            "Original fresh activation unexpectedly rejected a player");
        auto* record=registration.owned().back().get();registered[n]=record;
        record->bot().side=player.player.side();
        if constexpr (Setup::audited) setup.checkRegistered(record, n, player, playerShared, pool, identity, bindings, rosterForSide, team);
    };
    const bool aiLevel=true; // Shared with GameServer vehicle notifications.
    demand(originalAiPopulatePlaying(aiLevel,true,population)==botCount,"Automatic population did not fill the requested roster");
    // Late view-distance updates reach these exact published BFPlayers/views,
    // not the currently displayed view or the unused64 retained bot pool.
    AiViewBotManager viewBots{[&]{return uint32_t(runtime.registeredCount());},
        [&](uint32_t index)->AiBotMainOwner*{return &registration.owned().at(index)->bot();}};
    publishedViewBots=&viewBots;
    viewServices.playerRenderView=[&](SoldierPlayerOwner& player)->PlayerRenderView*{
        auto* constructed=manager.findId(player.player.id);
        demand(constructed&&constructed->nativeOwner()==&player,"View settings lost actual BFPlayer association");
        return constructed->renderView();
    };
    if constexpr (Setup::audited) setup.checkDistancePublication(viewSettings, viewServices, factory);
    publishedLod->updateAllPlayers();publishedLod->updatePlayers();
    if constexpr (Setup::audited) setup.checkPlayers(publishedLod);
    AiLodBotServices lodBots;lodBots.publishedBotManager=[&]{return publishedViewBots;};
    if constexpr (Setup::audited) setup.checkInitialDetail(registered);
    publishedLod->updateBots(lodBots);
    if constexpr (Setup::audited) setup.checkPopulation(registered, publishedLod, currentView, pool, registration, runtime, paths, cDraws, moralDraws, activationSettingsReads, pendingAi);
    AiHostInformationServices information;
    information.currentEquipment = [&](int id) -> std::optional<uint32_t> {
        if (id < 0 || size_t(id) >= registration.ownedCount()) return {};
        return registration.owned()[size_t(id)]->bot().currentEquipment;
    };
    auto placedStorage=setup.makePlacements(assets,vehicles,terrain);
    auto& placed=*placedStorage;
    auto pcoNet=*cameraWorld.services().network;
    pcoNet.classInfo=[](uint32_t id)->std::optional<ObjectNetworkableClassInfo>{
        if(id==SimpleObjectNetworkable::classId)return ObjectNetworkableClassInfo{id,0x80c938};
        demand(id==PlayerControlNetworkable::classId,"Unexpected PCO network class");return ObjectNetworkableClassInfo{id,0x80bda8};};
    placed.initializeNestedPcoNetworks(pcoNet);
    if(moving)placed.initializeRootPcoNetworks(pcoNet);
    std::optional<SoldierSpawnCatalog> standaloneSpawns;
    auto& spawns=[&]()->SoldierSpawnCatalog&{
        if constexpr(!Setup::audited){
            if(setup.local.hasSpawnCatalog())return setup.local.spawnCatalog();
        }
        return standaloneSpawns.emplace(SoldierSpawnCatalog::load(assets,terrain.prefix,vehicles,"SinglePlayer"));
    }();
    if constexpr (Setup::audited) setup.checkInventory(spawns);
    for (const auto& event : conquest.initialControlEvents()) {
        for (const auto& change : conquestGroupAssignments(catalog.points.at(event.point), event)) {
            spawns.assignControlPointGroup(change.group, change.team);
        }
    }
    auto aiTime=[&]{return clock.gameTime();};
    AiServerSoldierWorldSources lifeSources{aiTime,[&]{return aiWorld.gridSettings.knowledgeSides();},
        [&]{return &aiWorld.environment.active->grids();},cameraWorld.portals.mobileServices(),{}};
    AiServerSoldiers actorWorld(assets,terrain,spawns,players,cameraWorld.identities,kits,
        aiWorld.informationWorld,main.pathfinding().setup(),random,randomWord,lifeSources,
        vehicles.vehicles.empty()?nullptr:&vehicles);
    serverActors=&actorWorld;
    JeepLiveWorld* localProjectiles=nullptr;
    if constexpr (!Setup::audited)localProjectiles=&setup.local;
    actorWorld.bindProjectileEvents({registered.begin(),registered.end()},main,[&]{return random.uniform();},localProjectiles);
    liveSoldiers=&actorWorld.soldiers;
    std::vector<AiRealPositions::Position*> positionsInWorld;
    auto initializeAiVehicle=[&](VehicleCollisionGraph& graph){
        if(!setup.admitVehicle(graph.model))return;
        if(!graph.model.nodes.front().properties.count("aitemplate"))return;
        try{
            if(auto* owner=actorWorld.initializeVehicleIfPresent(placed,graph))
                for(const auto& node:graph.nodes)if(owner->owns(node->object))positionsInWorld.push_back(&owner->position(node->object));
        }catch(const std::exception& e){throw std::runtime_error(graph.model.name+" AI initialization: "+e.what());}
    };
    placed.visitCollisionGraphs([&](auto& graph,const auto&){initializeAiVehicle(graph);});
    AiServerSeatTail seatTail{serverClients,[&]{return aiLevel;},[&](int playerId)->SoldierPlayerOwner*{
        auto& ids=pool.playerBotIds();
        if(playerId<0||size_t(playerId)>=ids.size()||ids[playerId]<0)return nullptr;
        return &registered.at(size_t(ids[playerId]))->lifecycle().player();
    },{}};
    AiServerInfantryFrame infantryFrame(actorWorld.inventoryWorld(),placed,manager);
    liveSoldiers=&actorWorld.soldiers;
    AiServerInfantryInformation views(*liveSoldiers,[&](ObjectNode& o){return actorWorld.actors.occupied(o);});
    views.bindVehicles(vehicleFor,[&](ObjectNode& pco){return placed.pcoOccupied(pco);});
    liveViews=&views;views.bind(information);
    auto strategicWorld = hostLevel.turnWorld(aiWorld.main, conquest, information);
    AiSpawnSelectionScratch scratch;
    strategicWorld.kits = &kits;
    strategicWorld.sharedSpawnScratch = &scratch;
    AiServerSpawnSelection selection(spawns, hostLevel.strategicAreas().areas(), aiWorld.main,
        aiWorld.environment, [&](const SoldierSpawnPoint& point) {
            return placed.inputs(point, spawns.groups.at(point.group).team);
        }, [&] { return random.uniform(); });
    strategicWorld.spawnEnvironment = [&](AiStrategicSide&) { return selection.environment(); };

    AiServerPlayingServices frameAI;
    frameAI.strategicForSide = [&](AiStrategicSide& side) {
        auto turn=originalAiStrategicTurn(side,strategicWorld);
        if constexpr (Setup::audited) setup.observeStrategicTurn(turn,side);
        return turn;
    };
    AiServerDamageReceiver damageReceiver{[&](const AiServerDamageHit& hit){actorWorld.giveVirtualDamage(hit,placed);}};
    AiServerDamageGame damageGame{[&]{return &damageReceiver;}};
    frameAI.damages.environment=&aiWorld.environment;
    frameAI.damages.registeredBot=[&](uint32_t slot){return &registered.at(slot)->bot();};
    frameAI.damages.information=[&]{return &aiWorld.informationWorld.handles();};
    frameAI.damages.informationObject=[&](void* token){return aiWorld.informationWorld.identify(token)->object;};
    frameAI.damages.publishedGame=[&]{return &damageGame;};
    frameAI.publishedLod = [&] { return publishedLod; };
    frameAI.lodBots = &lodBots;
    frameAI.publishedRadio = [&] { return capacity.radio(); };
    frameAI.publishedSettings = [&] { return &capacity; };
    frameAI.renderResources = &aiWorld.resources;
    AiSoundEffectsServices effects;
    effects.playMaterial=[&](const AiQueuedSoundEffect& effect){
        auto& weapons=actorWorld.inventoryWorld();
        if(!weapons.weaponEvent)return; // Dedicated or undisplayed server world.
        VehicleWeaponEvent e;e.kind=VehicleWeaponEvent::Kind::EndEffect;
        e.world.columns[3].xyz={effect.position[0],effect.position[1],effect.position[2]};
        e.attackerMaterial=effect.attackMaterial;e.targetMaterial=effect.defenceMaterial;e.effectSelectionAngle=1.f;
        e.materialEffect=true;
        weapons.weaponEvent(e);
    };
    frameAI.effectServices = &effects;
    std::list<AiSoundPlayer> hearingEntries;
    std::list<const AiSoundPlayer*> hearingPlayers;
    frameAI.hearing.players = [&]() -> const std::list<const AiSoundPlayer*>& {
        hearingEntries.clear(); hearingPlayers.clear();
        if constexpr (!Setup::audited){
            hearingEntries.push_back({[&]()->ObjectNode*{
                auto& local=setup.local;
                // The listen-server deployment/death camera has no AI object.
                return local.playerState().alive?local.playerControlledObject(local.playerState().id):nullptr;
            }});
            hearingPlayers.push_back(&hearingEntries.back());
        }
        for (auto* player : manager.players()) {
            hearingEntries.push_back({[player] { return player->nativeOwner()->controlledObject(); }});
            hearingPlayers.push_back(&hearingEntries.back());
        }
        return hearingPlayers;
    };
    frameAI.hearing.queryAiObject = [&](ObjectNode& root) -> const AiSoundEmitter* {
        // actionHearing queries IAIObject on the controlled root. A mod can
        // give a passenger AI while leaving the vehicle root without one.
        if(auto* vehicle=vehicleFor(root))return &vehicle->sound(root);
        return views.sound(root);
    };
    ServerPlayerPhaseCalls frame;
    originalBindServerPlayingAI(frame, aiWorld.main, frameAI);
    std::map<AiBotRuntimeEntry*,AiBotObjectMapPlayer> objectPlayers;
    for(auto* record:registered)objectPlayers[&record->lifecycle().schedule()].vehicle=[record]{return record->lifecycle().player().controlledObject();};
    frameAI.objects.player=[&](AiBotRuntimeEntry& e)->const auto&{return objectPlayers.at(&e);};
    frameAI.objects.objectAi=[&](ObjectNode& o)->std::optional<const void*>{
        if(auto* v=vehicleFor(o))return &v->position(o);
        return liveSoldiers->primary().identity(o);};
    frameAI.objects.pluginFlags=[&](const void* id){
        if(auto* root=liveSoldiers->primary().objectForIdentity(id))return aiWorld.informationWorld.objectPluginFlags(*root);
        for(auto* pos:positionsInWorld)if(pos==id)return aiWorld.informationWorld.objectPluginFlags(pos->object);
        throw std::runtime_error("Unknown object plugin flags in BotManager");};
    lodBots.publishedInformation=[&]{return &aiWorld.informationWorld.handles();};
    auto realInfo=[&](const void* p)->const AiLiveInformation&{
        auto* r=aiWorld.informationWorld.identify(p);demand(r,"Bot LOD requires real equipment");return *r;};
    lodBots.informationObject=[&](const void* p){auto& o=*realInfo(p).object;
        if(auto* v=vehicleFor(o))return static_cast<const void*>(&v->position(o));
        return liveSoldiers->primary().identity(o);};
    lodBots.readPosition=[&](const void* p){auto* matrix=&realInfo(p).object->worldTransform();
        return [matrix]{return matrix->columns[3].xyz;};};
    lodBots.informationTypes=[&](const void* p){return realInfo(p).flags;};
    lodBots.mobileSpeedMagnitude=[&](const void* p){
        const auto& r=realInfo(p);if(auto* v=vehicleFor(*r.object))return v->mobile().speedMagnitude(r.handle);
        return liveSoldiers->primary().mobile(*r.object).speedMagnitude(r.handle);};
    lodBots.objectFlags=frameAI.objects.pluginFlags;
    lodBots.physicalPlugin=[&](const void* id)->AiLodPhysicalBinding{
        for(auto* pos:positionsInWorld)if(pos==id){
            const auto* info=aiWorld.informationWorld.information(pos->object);
            demand(info,"Bot LOD lost vehicle Physical Information");
            return {nullptr,&vehicleFor(pos->object)->physical(pos->object),info->handle};
        }
        if(auto* object=liveSoldiers->primary().objectForIdentity(id)){
            const auto* info=aiWorld.informationWorld.information(*object);
            demand(info,"Bot LOD lost soldier Physical Information");
            return {&liveSoldiers->primary().physical(*object),nullptr,info->handle};
        }
        throw std::runtime_error("Bot LOD lost equipment Physical owner");
    };
    std::map<int,SoldierVisualDefinition> localTemplates;
    std::map<int,bool> mobileSoldierTemplates;
    if constexpr (!Setup::audited){
        for(const auto& [team,name]:spawns.soldierTemplates){
            const auto& visual=localTemplates.emplace(team,SoldierVisualDefinition::load(assets,name)).first->second;
            const auto* definition=actorWorld.soldiers.primary().declarations().definition(visual.aiTemplate);
            demand(visual.aiTemplate.empty()||definition,"Local soldier references an undeclared AI template");
            mobileSoldierTemplates.emplace(team,definition&&bool(definition->plugins[2]));
        }
        lodBots.localObserver=[&](float basic,float speedFactor)->std::optional<AiLodObserver>{
            auto& world=setup.local;
            auto* soldier=world.localPlayerOwner().soldier();
            if(!soldier)return {};
            const auto pos=world.playerCamera(*soldier).columns[3].xyz;
            float speed=0;
            const auto* zoom=world.soldierZoomView();
            float fov=zoom?zoom->fieldOfView:currentView.startFieldOfView();
            if(world.driving()){
                // PlayerLODStats asks for the controlled PCO's side-specific
                // Information. A child seat need not have a Mobile plugin.
                auto& graph=world.dynamics(*world.drivenModel()).graph;
                auto& pco=graph.nodes.at(*world.occupiedControlNode())->object;
                if(auto* vehicle=vehicleFor(pco);world.playerState().alive&&vehicle){
                    const auto h=vehicle->informationForSide(pco,world.playerState().side());
                    if(const auto* real=aiWorld.informationWorld.lookup(h)){
                        if(real->flags&4u)speed=vehicle->mobile().speedMagnitude(h);
                    }else if(const auto* known=liveSoldiers->knowledge().world().lookup(h);known&&(known->flags()&4u)){
                        const auto v=vehicle->knownVelocity(h);
                        speed=float(std::sqrt(double(std::fma(v.z,v.z,std::fma(v.x,v.x,v.y*v.y)))));
                    }
                }
                fov=setup.vehicleFieldOfView?*setup.vehicleFieldOfView:currentView.startFieldOfView();
            }else if(world.playerState().alive&&mobileSoldierTemplates.at(world.playerState().team)&&!soldier->state().object.parent){
                const auto v=soldier->state().physics.velocity;
                speed=float(std::sqrt(double(std::fma(v.z,v.z,std::fma(v.x,v.x,v.y*v.y)))));
            }
            currentView.setFieldOfView(fov);
            return AiLodObserver{{pos.x,pos.y,pos.z},std::fma(speedFactor,speed,basic)*currentView.fieldOfViewModifier()};
        };
    }else setup.bindObserver(lodBots);
    auto controls=actorWorld.actors.controls(cameraWorld.controls());
    std::vector<std::unique_ptr<AiServerSpawnedBot>> living(botCount);
    frameAI.hearing.listener=[&](unsigned slot){return &living.at(slot)->soundListener();};
    frameAI.hearing.equipmentPosition=[&](uint32_t h)->std::optional<AiSoundPositionStorage>{
        auto* info=aiWorld.informationWorld.lookup(h);if(!info)return {};
        auto* matrix=&info->object->worldTransform();return [matrix]{return matrix->columns[3].xyz;};
    };
    std::vector<std::unique_ptr<AiBotBehaviorSet>> availableBehaviors(botCount);
    for(size_t n=0;n<registered.size();++n)
        living[n]=std::make_unique<AiServerSpawnedBot>(*registered[n],*liveSoldiers,interpreters,paths);
    for(auto& adapter:living)adapter->bindVehicles(vehicleFor);
    for(size_t slot=0;slot<living.size();++slot){
        auto& player=registered[slot]->lifecycle().player();
        living[slot]->bindSchedule({behaviors,main.collision().projectiles(),bindings.actionServices(),
            [&](const auto& p){return p[1]-terrain.facetedCollisionSurfaceAt(p[0],p[2]).height;},
            [&actorWorld,&player](const HandWeaponState&){
                // FireArms::reloadAmmo sends message 9 via its parent soldier.
                // That soldier forwards it to the currently selected item.
                return AiWeaponRefillCallbacks{
                    [&actorWorld,&player]{actorWorld.inventoryWorld().reloadIndependentHand(player);},
                    [&player]{player.soldier()->triggerRefillAmmoSound();}};
            }});
    }
    AiSenseCandidateSortState senseSort;
    std::vector<AiServerVehicleSight::Registration> sightOrder;
    std::unique_ptr<AiServerVehicleFrame> vehicleFrame;
    if(moving){
        placed.visitDynamics([&](VehicleDynamics& body){
            auto& root=body.graph.nodes.front()->object;
            // GameServer registers collision objects even when their template
            // has no AI component. They can still occlude an infantry sight ray.
            if((root.flags&0x200)&&setup.admitVehicle(body.graph.model))sightOrder.push_back({&root,true});
        });
        vehicleFrame=std::make_unique<AiServerVehicleFrame>(placed,actorWorld.inventoryWorld(),manager);
    }
    auto sight=actorWorld.makeSight(assets,terrain,placed,main.bots().objectMap(),runtime,[&]{return random.uniform();},moving?&sightOrder:nullptr);
    serverSight=sight.get();views.bindScenery(*sight);
    std::optional<AiHostedLocalSoldier> human;
    if constexpr (!Setup::audited)human.emplace(setup.local,actorWorld,*sight,cameraWorld.portals,placed,localTemplates);
    actorWorld.registerStaticCover(*sight);
    spawnBehaviors.bindInfantryWorld(capacity,hostLevel.strategicAreas(),main.pathfinding().setup(),[&]{return random.uniform();});
    spawnBehaviors.bindInfantryCoverWorld(terrain,main,actorWorld.actors,*sight,vehicleFor);
    spawnBehaviors.bindInfantryFireWorld(terrain,main,main.collision().projectiles(),actorWorld.actors,[&]{return viewSettings.viewDistance();},vehicleFor);
    for(size_t n=0;n<living.size();++n){
        AiServerSpawnSenseSources sources{senseSort,[&]{return clock.updateTime();},
        {[&](SoldierPlayerOwner& target)->std::optional<AiPlayerCameraBinding>{
            auto* selected=manager.findId(target.player.id)->controlState().selectedCamera;
            if(!selected)return {};
            if(target.controlledObject()&&vehicleFor(*target.controlledObject()))
                return AiPlayerCameraBinding{[selected]{return selected->worldTransform();},{}};
            demand(target.soldier() && target.controlledObject()==&target.soldier()->state().object,
                "AI sight needs the currently controlled vehicle camera");
            return actorWorld.actors.camera(*target.soldier(),*selected);
        }},[&]{return viewSettings.viewDistance();},{}};
        sources.hearing.resolve=[&views](uint32_t h){return views.hearing(h);};
        sources.hearing.currentInformation=[&views,record=registered[n]]{return views.hearing(record->bot().currentEquipment);};
        sources.hearing.sharedUniform=[&random]{return random.uniform();};
        if(!n)spawnBehaviors.bindInfantryActorWorld(actorWorld.actors,placed,sources.playerCamera,main,terrain);
        living[n]->bindSensing(std::move(sources),sight.get());
    }
    strategicWorld.orders.searchMapCount=[&]{return main.pathfinding().setup().maps().size();};
    strategicWorld.orders.ground.validPosition=[&](int v,AiSpawnPosition p){return main.pathfinding().setup().isValidPosition(v,p);};
    strategicWorld.orders.ground.terrainHeight=[&](float x,float z){return terrain.facetedCollisionSurfaceAt(x,z).height;};
    strategicWorld.orders.bot=[&](int n){return n>=0 && size_t(n)<registered.size()?&registered[n]->bot():nullptr;};
    strategicWorld.orders.liveInformation=[&](uint32_t h){return aiWorld.informationWorld.lookup(h);};
    strategicWorld.orders.ground.unitEquipmentType=[&](const AiLiveInformation& i){
        if(auto* v=vehicleFor(*i.object))return v->unit(*i.object).property(i.handle).equipmentType;
        return liveSoldiers->primary().unit(*i.object).property(i.handle).equipmentType;};
    strategicWorld.orders.ground.mobileSearchType=[&](const AiLiveInformation& i){
        if(auto* v=vehicleFor(*i.object))return v->mobile().searchType(i.handle);
        return liveSoldiers->primary().mobile(*i.object).searchType(i.handle);};
    strategicWorld.orders.ground.physicalRadius=[&](const AiLiveInformation& i){
        if(auto* v=vehicleFor(*i.object))return v->physical(*i.object).radius(i.handle);
        return liveSoldiers->primary().physical(*i.object).radius(i.handle);};
    strategicWorld.orders.unitStrengths=[&](const AiLiveInformation& i){
        if(auto* v=vehicleFor(*i.object))return &v->unit(*i.object).information(i.handle).strategic;
        return &liveSoldiers->primary().unit(*i.object).information(i.handle).strategic;};
    strategicWorld.orders.soldierHandle=[&](AiBotMainOwner& bot,int side){
        auto* soldier=bot.player().getPlayer()->soldier();return soldier?
            liveSoldiers->knowledge().world().getInformation(soldier->state().object,side):UINT32_MAX;};
    auto walkable=[&,type=-2](float x,float z)mutable{
        const auto& paths=main.pathfinding().setup();
        if(type==-2)for(const auto& [team,visual]:localTemplates){(void)team;
            const auto* definition=liveSoldiers->primary().declarations().definition(visual.aiTemplate);
            if(definition&&definition->plugins[2]&&definition->plugins[2]->mobile){type=definition->plugins[2]->mobile->vehicleNumber;break;}
        }
        return type>=0&&paths.isValidPosition(type,{x,z});
    };
    // Battle Royale's ways to go somewhere: fighting whoever he meets, going first, running, and keeping quiet. Made from the
    // strategic layer's own orders to move there but fire first and to move there. None of them lets him look for a
    // vehicle: alone he only sits in it.
    std::array<AiBotOrder,4> royaleOrders;
    if(royale)for(size_t i=0;i<4;++i){
        const auto& order=main.strategicSide(1)->orders()[i?1:3];
        auto weights=std::make_shared<std::vector<float>>(*order.modifiers);
        const auto weigh=[&](const char* name,float by){const int id=behaviors.behavior(name);if(id>=0&&size_t(id)<weights->size())(*weights)[size_t(id)]*=by;};
        weigh("Change",0);if(i==2){weigh("Fire",.1f);weigh("TakeCover",.2f);weigh("Scout",.2f);}
        if(i==3)weigh("Fire",.12f);
        royaleOrders[i]={std::move(weights),order.behavior};
    }
    const auto sendBot=[&](size_t slot,V3 place,float radius,int pace){
        auto& record=*registered.at(slot);
        if(originalAiLiveBotIsDead(record.lifecycle().player())||record.lifecycle().player().aiLifecycle.inTransition)return false;
        if(!royaleSendBot(record.bot(),strategicWorld.orders,place,radius,[&]{return random.uniform();}))return false;
        (void)record.bot().orders().receive(royaleOrders.at(size_t(pace)));
        return true;
    };
    std::list<AiStrategicMembershipObject> membership;
    std::vector<AiStrategicMembershipObject*> areas;
    for(auto* area:hostLevel.strategicAreas().areas()){
        auto& definition=hostLevel.strategicAreas().areaFor(*area);
        membership.push_back({*area->objectId,0,definition.allowedGroups,definition.expelledUnits,definition.landingZoneUsers,
            [area](auto position,int side){return originalAiStrategicAreaGravity(area->spatial,position,side);},{},&area->presentUnits});
        areas.push_back(&membership.back());
    }
    unsigned updates=0;
    for(size_t slot=0;slot<registered.size();++slot){
        living.at(slot)->bindEquipmentChanges([&,slot]() -> AiBotBehaviorSet& {
            availableBehaviors.at(slot)=spawnBehaviors.controlled(*registered.at(slot),*liveSoldiers,behaviors,interpreters,vehicleFor);
            return *availableBehaviors.at(slot);
        },[&,slot]{return main.strategicSide(registered.at(slot)->bot().side);},hostLevel.strategicAreas());
    }
    seatTail.suspendHand=[&](SoldierPlayerOwner& owner){actorWorld.inventoryWorld().suspendIndependentHand(owner);};
    seatTail.changedVehicle=[&](PlayerConstruction& player,ObjectNode* previous){
        const auto slot=pool.playerBotIds().at(player.identity().id());
        living.at(slot)->changedVehicle(previous,main.actionState().strategicEnabled!=0);
        if constexpr (Setup::audited) setup.seatChangeControls.push_back(player.controlState().controlled);
    };
    seatTail.worldTime=aiTime;
    seatTail.reenterSoldier=[&](PlayerConstruction& record){
        actorWorld.actors.enter(record,*record.nativeOwner(),controls,[&](auto& owner){actorWorld.soldiers.entered(owner);},randomWord);
    };
    if constexpr (!Setup::audited){
        setup.local.hostedGuidedEnter=[&](SoldierPlayerOwner& owner,VehicleCollisionGraph& graph,bool fake){
            auto* record=manager.findId(owner.player.id);demand(record&&record->nativeOwner()==&owner,"Guided entry lost its canonical BFPlayer");
            placed.enterGuidedControl(*record,graph,fake,controls,aiWorld.informationWorld,manager,seatTail);
        };
        setup.local.hostedGuidedExit=[&](SoldierPlayerOwner& owner,bool fake){
            auto* record=manager.findId(owner.player.id);demand(record&&record->nativeOwner()==&owner,"Guided exit lost its canonical BFPlayer");
            placed.exitGuidedControl(*record,fake,controls,aiWorld.informationWorld,manager,seatTail);
        };
    }
    actorWorld.bindSeatTail(seatTail);
    infantryFrame.bindSeatSwitch([&](PlayerConstruction& record,const VehiclePosition& target){
        placed.switchNumberedSeat(record,target,controls,aiWorld.informationWorld,manager,seatTail);
    });
    auto enterRequestedStation=[&](PlayerConstruction& player,const std::function<ObjectNode*()>& target){
        return placed.enterRequested(*player.nativeOwner(),aiTime(),target,[&](auto&,const AiServerSpawnSeat& seat){
            return placed.transferControl(player,seat,controls,aiWorld.informationWorld,manager,&seatTail);
        });
    };
    infantryFrame.bindVehicleEntry([&](PlayerConstruction& player){
        auto* owner=player.nativeOwner();
        auto requested=[&]() -> ObjectNode* {
            const int slot=pool.playerBotIds().at(player.identity().id());
            if(slot<0||originalAiLiveBotIsDead(*owner))return nullptr;
            const auto h=registered.at(slot)->bot().plan.changedTarget;
            if(const auto* real=aiWorld.informationWorld.lookup(h))return real->object;
            if(const auto* known=liveSoldiers->knowledge().world().lookup(h))return &known->object();
            return nullptr;
        };
        return enterRequestedStation(player,requested);
    });
    infantryFrame.bindVehicleExit([&](PlayerConstruction& player,const std::function<bool(V3,V3)>& blocked){
        return placed.toggleOccupiedSeat(player,controls,aiWorld.informationWorld,manager,seatTail,blocked);
    });
    AiHostedBotLives lives(actorWorld,manager,respawn,conquest,controls,hostLevel.strategicAreas(),
        [&](int playerId)->AiRegisteredBot&{return *registered.at(pool.playerBotIds().at(playerId));},
        [&](int side){return main.actionState().strategicEnabled?main.strategicSide(side):nullptr;},
        [&](ObjectNode& node)->ObjectFreeCameraOwner&{return cameraWorld.owner(node);},placed);
    if constexpr (!Setup::audited)setup.local.hostedGuidedKill=[&](SoldierPlayerOwner& owner){lives.killed(owner);};
    auto spawned=[&](SoldierPlayerOwner& target){
        const auto slot=pool.playerBotIds().at(target.player.id);
        auto& adapter=*living.at(slot);auto& side=*main.strategicSide(target.player.team);
        AiStrategicAliveProviders alive{[&](auto& bot){return adapter.aliveInformation(bot);},
            [&](int v){return interpreters.vehicleGroup(v);},areas,side.activeUnits()};
        const auto* own=liveSoldiers->information().information(target.soldier()->state().object);
        if(!own || own->side!=registered[slot]->bot().side)throw std::runtime_error("Spawn generation mismatch: player "+
            std::to_string(target.player.team)+" real "+std::to_string(own?own->side:-1)+" bot "+std::to_string(registered[slot]->bot().side));
        availableBehaviors[slot]=spawnBehaviors.controlled(*registered[slot],*liveSoldiers,behaviors,interpreters,vehicleFor);
        const bool done=adapter.notify(*availableBehaviors[slot],[&]{return main.actionState().strategicEnabled!=0;},alive);
        demand(done && !target.aiLifecycle.inTransition,"Equipped soldier lost its final BotManager notification");
        lives.observe(target);
        if constexpr (Setup::audited) setup.checkSpawn(side, slot, hostLevel, target, manager, liveSoldiers, registered, spawns, actorWorld, updates);
    };
    // A forced SpawnPoint toggle chooses its nearest PCO before this hosted
    // admission. Keep the spawned infantry on deck if that seat cannot run.
    auto admitSpawnSeat=[&](SoldierPlayerOwner& player,ObjectNode& pco){
        const char* missing=placed.missingBotStationProvider(pco,player.player.side());
        auto* vehicle=vehicleFor(pco);
        if(!missing&&(!vehicle||!vehicle->position(pco).definition.plugins[3]||
                !spawnBehaviors.supportsMountedChange(*vehicle,pco,behaviors)))
            missing="Selected spawn station needs its mounted AI behaviors";
        if(!missing)return true;
        auto& report=registered.at(pool.playerBotIds().at(player.player.id))->bot().decisions().reportDeferredPlan;
        if(report)report("spawn vehicle entry",missing);
        return false;
    };
    spawnBehaviors.teleportBot=[&](SoldierPlayerOwner& target){
        lives.teleport(target,selection.environment(),[&]{
            auto* record=manager.findId(target.player.id);
            demand(record&&record->nativeOwner()==&target,"Strategic transfer lost its canonical BFPlayer");
            AiServerReSpawnServices transfer;
            transfer.pointInputs=[&](const auto& point,int team){return placed.inputs(point,team);};
            transfer.pointWorld=[&](const auto& point){return placed.pointWorld(point);};
            transfer.random=randomWord;
            transfer.exitVehicle=[&]{placed.exitForReSpawn(*record,controls,aiWorld.informationWorld,manager,seatTail);};
            transfer.reposition=[&](const M4& pose){
                target.soldier()->relocateLiving(pose);
            };
            transfer.parachute=[&]{target.soldier()->enterParatrooperSpawn();};
            transfer.enterAtSpawn=[&]{placed.enterAtSpawn(target,aiTime(),[&](auto&,const AiServerSpawnSeat& seat){
                return placed.transferControl(*record,seat,controls,aiWorld.informationWorld,manager,&seatTail);
            },admitSpawnSeat);};
            transfer.publishReSpawn=[&]{serverClients.publishPlayerReSpawn(uint8_t(target.player.id));};
            transfer.spawned=[&]{spawned(target);};
            (void)originalServerReSpawnBot(target,spawns,transfer);
        });
    };
    strategicWorld.roster.handleTeleport=[&](int slot){
        spawnBehaviors.teleportBot(registered.at(size_t(slot))->lifecycle().player());
    };
    auto poll=[&](std::vector<RespawnPlayer*> localPlayers={},const RespawnClock::SpawnAttempt& spawnLocal={}){
        if constexpr (Setup::audited)
            for(auto* p:manager.players())setup.requestedGroups[p->respawnState().id]=p->respawnState().requestedGroup;
        actorWorld.updateBotSpawns(1.f/30,respawn,manager,placed,spawns,conquest,controls,randomWord,spawned,
            [&](SoldierPlayerOwner& owner,std::unique_ptr<SoldierPreview> old){lives.retain(owner,std::move(old));},admitSpawnSeat,std::move(localPlayers),spawnLocal);
    };
    // Living player phases enclose ordinary vehicle updates once per world tick.
    auto infantryPhases=[&]{
        lives.normal(clock.gameTime());
        std::vector<PlayerConstruction*> active;
        for(auto* player:manager.players()){
            auto* owner=player->nativeOwner();
            if(!owner->player.alive)continue;
            demand(infantryFrame.inputAndNormal(*player,1.f/30,clock.gameTime()),"Missing server infantry input update");
            active.push_back(player);
        }
        if(vehicleFrame)vehicleFrame->normal();
        for(auto* player:active)if(player->nativeOwner()->player.alive)infantryFrame.integrate(*player);
        lives.integrate();
        if(vehicleFrame){
            vehicleFrame->integrate();
            vehicleFrame->prepareGrids(*sight);
        }
        infantryFrame.updateGrids([&]{if(vehicleFrame)vehicleFrame->notifyGridAi(aiWorld.informationWorld);},lives.retained());
        if(vehicleFrame)vehicleFrame->collide();
        lives.collide();
        for(auto* player:active)if(player->nativeOwner()->player.alive)infantryFrame.collide(*player);
        if(vehicleFrame)vehicleFrame->finish();
    };
    struct BoundRound {
        decltype(registered)& registered;
        decltype(clock)& clock;
        decltype(frame)& frame;
        decltype(placed)& placed;
        decltype(liveSoldiers)& liveSoldiers;
        decltype(vehicleFor)& vehicleFor;
        decltype(hostLevel)& hostLevel;
        decltype(main)& main;
        decltype(infantryPhases)& infantryPhases;
        decltype(poll)& poll;
        decltype(manager)& manager;
        decltype(aiWorld)& aiWorld;
        decltype(terrain)& terrain;
        decltype(actorWorld)& actorWorld;
        decltype(rosterForSide)& rosterForSide;
        decltype(kits)& kits;
        decltype(selection)& selection;
        decltype(spawns)& spawns;
        decltype(infantryFrame)& infantryFrame;
        decltype(runtime)& runtime;
        decltype(capacity)& capacity;
        decltype(registration)& registration;
        decltype(pool)& pool;
        decltype(paths)& paths;
        decltype(updates)& updates;
        decltype(controls)& controls;
        decltype(cameraWorld)& cameraWorld;
        decltype(respawn)& respawn;
        decltype(conquest)& conquest;
        decltype(lives)& lives;
        decltype(enterRequestedStation)& enterRequestedStation;
        decltype(admitSpawnSeat)& admitSpawnSeat;
        decltype(actualSettings)& actualSettings;
        decltype(server)& server;
        decltype(teamRatios)& teamRatios;
        decltype(levelScript)& levelScript;
        decltype(spawnBehaviors)& spawnBehaviors;
        decltype(sendBot)& sendBot;
        decltype(walkable)& walkable;
    } bound{
        registered, clock, frame, placed, liveSoldiers, vehicleFor, hostLevel, main, infantryPhases, poll,
        manager, aiWorld, terrain, actorWorld, rosterForSide, kits, selection, spawns, infantryFrame, runtime,
        capacity, registration, pool, paths, updates, controls, cameraWorld, respawn, conquest, lives, enterRequestedStation, admitSpawnSeat, actualSettings, server, teamRatios, levelScript, spawnBehaviors, sendBot, walkable};
    setup.ready(bound);
    if constexpr (!Setup::audited){
        auto& local=setup.local;
        local.setVehicleSpawnerPopulation(int(registered.size())+1);
        local.hostedVehicleRemovalPhase=[&]{
            for(auto* body:vehicleFrame->removedBodies()){
                auto& graph=body->graph;
                sight->removePlacedVehicle(graph);
                auto* owner=actorWorld.vehicle(graph.nodes.front()->object);
                if(owner)std::erase_if(positionsInWorld,[&](auto* p){return owner->owns(p->object);});
                actorWorld.removeVehicle(graph);
                placed.removeHostedEntry(graph);
                infantryFrame.removeVehicle(graph);
                vehicleFrame->removeVehicle(*body);
            }
        };
        local.hostedVehicleCreated=[&](size_t id){
            // A nearby wreck can be retired during this same spawner visit.
            // Release its registrations before publishing the new generation.
            local.hostedVehicleRemovalPhase();
            placed.addHostedVehicle(id,pcoNet);
            auto& body=local.dynamics(id);
            initializeAiVehicle(body.graph);
            infantryFrame.addVehicle(body.graph,body.body);
            vehicleFrame->addVehicle(body);
            sight->addPlacedVehicle(body.graph,actorWorld.vehicle(body.graph.nodes.front()->object));
        };
    }
    co_await std::suspend_always{};
}
}
