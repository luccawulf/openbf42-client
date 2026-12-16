// SPDX-License-Identifier: GPL-3.0-or-later
#include "network_client_level143.hpp"
#include "object_camera_owner.hpp"
#include "bundle_child_variant.hpp"
#include "remote_actor_world143.hpp"
#include "free_camera_networkable.hpp"
#include "network_level_objects143.hpp"
#include "scene.hpp"
#include "projectile_contacts.hpp"
#include "soldier_spotting.hpp"
#include "soldier_object.hpp"
#include "environment.hpp"
#include "front_profiles.hpp"
#include "retail_front_menu.hpp"
#include <cmath>
#include <fstream>

namespace bf::net {
std::optional<bool> readClientObjectLightmaps(const GameModActivation& mod,const std::string& profile){
    auto read=[&](const std::string& name)->std::optional<std::string>{
        std::ifstream input(mod.resolveFile(name));
        if(!input)return {};
        return std::string(std::istreambuf_iterator<char>(input),{});
    };
    std::optional<bool> result;
    AiStartupConsole console(read,[&](const AiStartupCommand& cmd)->AiStartupCommandResult{
        if(canonical(cmd.name)!="game.setlightmaps")return {};
        if(cmd.args.size()!=1||(cmd.args[0]!="1"&&cmd.args[0]!="0")){
            result.reset();return {AiStartupCommandStatus::Rejected,"Invalid lightmaps setting"};
        }
        result=cmd.args[0]=="1";return {AiStartupCommandStatus::Applied,{}};
    });
    console.relativePaths=true;
    console.projectCommand=[](const auto& cmd){return cmd=="game.setlightmaps";};
    // Local profiles created in the front end inherit the installed Default
    // settings. Follow the mod-selected Video.con, then the active profile.
    const std::string base="Settings/Profiles/Default/Video.con";
    if(read(base))console.run({base});
    if(read("Settings/Video.con"))console.run({"Settings/Video.con"});
    if(!profile.empty()&&profile!="."&&profile!=".."&&profile.find_first_of("/\\")==std::string::npos){
        const auto file="Settings/Profiles/"+FrontProfiles::folderName(profile)+"/Video.con";
        if(canonical(file)!=canonical(base)&&read(file))console.run({file});
    }
    return result;
}
void applyRemoteClientPackets143(RemoteGameWorld& world,NetworkClientBridge143& bridge,uint64_t generation,const std::function<void(const StartupEvent&)>& observed){
    auto incoming=bridge.takeReceived(generation);
    if(incoming.connectionType)world.setConnectionType(*incoming.connectionType);
    for(auto& packet:incoming.packets){
        for(const auto& event:packet.events){world.applyEvent(event);if(observed)observed(event);
            if(auto player=world.takeCreatedLocalPlayer())bridge.playerConstructed(generation,*player);
            if(world.databaseReady())bridge.databaseConstructed(generation);}
        if(packet.ghosts)world.applyGhosts(*packet.ghosts);
    }
}
struct NetworkClientLevel143::Impl {
    NetworkClientLevel143& owner;
    std::shared_ptr<Vfs> files;
    NetworkClientLevelServices143 services;
    ObjectIdentityRegistry identities;
    CollisionTraversalContext traversal;
    ObjectWorldRegistry world;
    ParticleSystemRegistry136 particles;
    GridSegmentSortState projectileSort;
    ParticleRandom random;
    ObjectPhysicsRegistry140 physics;
    ObjectPcoRegistry143 pcos;
    uint32_t liveMeshParticles=0,bundleVariantOrdinal=originalInitialBundleVariantOrdinal;
    ObjectResponseRegistry responses;
    ObjectDestroyQueue136 destruction;
    NetworkContentTextureResources132 textures;
    OriginalMenuTextureCache133 pictures;
    std::set<std::string> globalFontHandles;
    OriginalMenuFontCache fonts;
    std::optional<OriginalMenuStreamResult143> initialMenu;
    RemoteSpawnPointManager spawns;
    RemoteScoreManager scores;
    PlayerNetworkMemoryState memorySettings;
    FreeCameraNetworkMemory networkMemory{memorySettings};
    std::unique_ptr<NetworkContentRuntime132> runtime;
    std::unique_ptr<NetworkGeometryResources133> geometry;
    LevelRenderSettings renderSettings;
    std::unique_ptr<ObjectNetworkComponents143> components;
    std::unique_ptr<NetworkContentObjectResources136> objects;
    std::unique_ptr<ObjectManagerCameraOwner> managerCamera;
    std::unique_ptr<NetworkLevelObjects143> levelObjects;
    std::unique_ptr<RemoteGameWorld> remote;
    bool attempted=false,initialResources=false,unverifiedBrowser=false;
    double elapsedSimulationTicks=0;
    std::string boundary;

    Impl(NetworkClientLevel143& o,std::shared_ptr<Vfs> f,NetworkJoinContent content,NetworkClientLevelServices143 s)
        :owner(o),files(std::move(f)),services(std::move(s)),
         world(identities,originalObjectWorldGridParameters(simd::float2{0,0},services.terrainSize),services.world),
         random(services.randomState),
         responses([this](ObjectNode& node){
             if(managerCamera)if(auto* r=managerCamera->response(node))return &r->registration;
             if(objects)if(auto* response=objects->response(node))return response;
             // Remote camera/actor owners resolve their actual response through
             // the shared context supplied at their construction boundary.
             if(remote)if(auto* response=remoteResponse(node))return response;
             return static_cast<ObjectResponseRegistration*>(nullptr);
         }),
         destruction({services.removeMessages,[this](ObjectNode& object){
             if(managerCamera&&managerCamera->allocatedObject()==&object){managerCamera->destroyConstructed();return;}
             if(objects&&objects->immediateDestroy(object))return;
             demand(remote&&remote->immediateDestroy(object),"Unknown retained client object destruction");
         },[this]{return managerCamera->cachedObject();},[this]{managerCamera->clearCache();}}),pictures(textures.textures()),fonts(textures.textures(),globalFontHandles),
         spawns([this]{return services.terrainSize.x;},[this]{return services.terrainSize.y;}) {
        demand(files&&services.terrainSize.x>0&&services.terrainSize.y>0,"Remote content requires actual mounted files and terrain bounds");
        auto console=services.console;
        const auto priorCommand=console.command;const auto priorPhase=console.enginePhase;
        console.command=[this,priorCommand](auto& runtime,const auto& command){
            auto result=textures.command(runtime,command);
            if(result.status==AiStartupCommandStatus::Unsupported)result=geometry->rendererCommand(command,runtime.geometry());
            if(result.status==AiStartupCommandStatus::Unsupported)result=renderSettings.command(command,runtime.game().getIsAiLevel());
            if(result.status==AiStartupCommandStatus::Unsupported)result=spawns.dispatch(command);
            if(result.status==AiStartupCommandStatus::Unsupported)result=scores.dispatch(command);
            if(result.status==AiStartupCommandStatus::Unsupported)result=levelObjects->command(command);
            if(result.status==AiStartupCommandStatus::Unsupported&&services.command)result=services.command(owner,command);
            if(result.status==AiStartupCommandStatus::Unsupported&&priorCommand)result=priorCommand(runtime,command);
            return result;
        };
        console.enginePhase=[this,priorPhase](auto& runtime,auto phase){
            const bool texture=textures.phase(runtime,phase);
            const bool object=objects->phase(phase);
            const bool level=levelObjects->phase(phase);
            bool network=false;
            if(phase==NetworkJoinLoadPhase::InitializeNetworkManager){initializeRemote();network=true;}
            if(phase==NetworkJoinLoadPhase::FinishLoadingGraphics){
                const auto& path=runtime.content().level.levelPath;
                geometry->loadLightmapPalette(path);
                if(services.objectLightmaps){
                    if(*services.objectLightmaps)geometry->loadLightmaps(path);
                    network=true;
                }
            }
            const bool external=services.phase&&services.phase(owner,phase);
            const bool prior=priorPhase&&priorPhase(runtime,phase);
            return texture||object||level||network||external||prior;
        };
        runtime=std::make_unique<NetworkContentRuntime132>(*files,std::move(content),std::move(console));
        initializeOriginalEngineConsole133(runtime->console());
        auto* engineRandom=services.sharedRandom?services.sharedRandom:&random;
        services.geometry.treeScaleRandom=services.construction.common.soldierAnimationRandom;
        services.geometry.treeSwayRandom=[engineRandom]{return engineRandom->uniform();};
        if(services.geometry.treeScaleRandom)runtime->geometry().treeRandom=services.geometry.treeSwayRandom;
        services.geometry.levelPath=runtime->content().level.levelPath;
        geometry=std::make_unique<NetworkGeometryResources133>(NetworkTextureFiles{
            [this](const auto& name){return runtime->fileExists(name);},[this](const auto& name){return runtime->readFile(name);}},textures.textures(),services.geometry);
        runtime->geometry().changedTreeBillboard=[this](const auto& tree){
            if(geometry->isBuilt(tree))geometry->loadTreeBillboard(tree);
        };
        auto& c=services.construction;c.simulationFps=services.remote.simulationFps;auto& common=c.common;
        common.identities=&identities;common.world=&world;common.responses=&responses;common.game=&runtime->game();common.traversal=&traversal;
        common.destruction=&destruction;common.physics=&physics;common.random=engineRandom;
        common.pco.manager=&pcos;
        common.spawnPoints=&spawns;
        common.createGeometry=[this](const auto& name){
            const auto definition=runtime->geometry().find(name);
            if(definition&&definition->geometryClass==SceneryGeometryClass::TreeMesh)return geometry->createMeshInstance(definition);
            return geometry->createStandardMeshInstance(definition);
        };
        common.projectile.getMaterial=[this](int id){return runtime->materials().getMaterialPtr(id);};
        c.particles=&particles;c.random=common.random;c.physics=&physics;c.liveMeshParticleCount=&liveMeshParticles;c.bundleVariantOrdinal=&bundleVariantOrdinal;
        ObjectFreeCameraNetworkServices network;
        network.infoManager=[this]{return &runtime->networkInfo();};network.classInfo=services.remote.networkClass;
        network.memory=&networkMemory;network.enableFreeCamera=[this]{return services.remote.enableFreeCamera;};
        components=std::make_unique<ObjectNetworkComponents143>(network,[this](ObjectNode& object){return objects?objects->simpleOwner(object):nullptr;},common.framesBeforeSleep);
        common.createNetworkable=[this](ObjectNode& object){components->construct(object);};
        common.directNetworkablePresent=[this](ObjectNode& object){return components->present(object);};
        common.unregisterKitWeapon=[this](ObjectNode& object){components->unregisterKitWeapon(object);};
        common.removeNetworkable=[this](ObjectNode& object){components->remove(object);};
        objects=std::make_unique<NetworkContentObjectResources136>(*runtime,textures.textures(),*geometry,c);
        ObjectManagerCameraServices camera;
        camera.createTemplate=[this](const auto& type,const auto& name){
            return runtime->objects().createTemplate(type,name,{"ObjectManager::getCamera",0});
        };
        camera.identities=&identities;camera.world=&world;camera.responses=&responses;camera.game=&runtime->game();
        camera.traversal=&traversal;camera.aiMainPresent=common.aiMainPresent;camera.sound=common.sound;
        managerCamera=std::make_unique<ObjectManagerCameraOwner>(std::move(camera));
        levelObjects=std::make_unique<NetworkLevelObjects143>(owner,NetworkLevelObjectServices143{
            [this]{
                if(services.observeLoadingCameraRead)services.observeLoadingCameraRead();
                return managerCamera->getCamera().worldTransform();
            },[this](const auto& name){return world.namedObject(name);}});
    }
    ~Impl(){
        if(remote)remote->destroyObjects();
        if(objects)objects->destroyAll();
        if(managerCamera){managerCamera->destroyConstructed();managerCamera->clearCache();}
    }
    ObjectResponseRegistration* remoteResponse(ObjectNode& node){
        // Cameras are registered before their descriptor is published, so the
        // factory's response resolver must be exposed by RemoteGameWorld.
        return remote->constructionResponse(node);
    }
    void initializeRemote(){
        demand(!remote,"Remote network manager initialization repeated");
        auto settings=services.remote;settings.bounds=services.terrainSize;settings.isAiLevel=runtime->game().getIsAiLevel();
        if(services.construction.kitDropTerrain)
            settings.terrainHeight=[surface=services.construction.kitDropTerrain](float x,float z){return surface(x,z).first;};
        settings.memorySettings=&memorySettings;settings.networkMemory=&networkMemory;
        settings.makeActorWorld=[this](const auto& network){return std::make_unique<RemoteActorWorld143>(*runtime,textures.textures(),*geometry,services.construction,network);};
        settings.objectives=runtime->objectiveManager();
        settings.levelObjectIdentities=&identities;
        settings.captureTheFlag=runtime->content().level.gamePlayMode==1;
        settings.placedObjectOwner=[this](ObjectNode& node){return objects->simpleOwner(node);};
        settings.spawnPoints=&spawns;settings.scores=&scores;settings.destruction=&destruction;
        settings.sharedCameraServices=[this](const auto& network){
            ObjectFreeCameraServices result;const auto& common=services.construction.common;
            result.identities=&identities;result.world=&world;result.responses=&responses;result.game=&runtime->game();
            result.traversal=&traversal;result.aiMainPresent=common.aiMainPresent;result.sound=common.sound;result.network=network;return result;
        };
        remote=std::make_unique<RemoteGameWorld>(runtime->objects(),runtime->networkInfo(),std::move(settings));
    }
};
NetworkClientLevel143::NetworkClientLevel143(std::shared_ptr<Vfs> files,NetworkJoinContent content,NetworkClientLevelServices143 services)
    :impl_(std::make_unique<Impl>(*this,std::move(files),std::move(content),std::move(services))){}
NetworkClientLevel143::~NetworkClientLevel143()=default;
const OriginalMenuStreamResult143& NetworkClientLevel143::loadStartupMenuPrefix(Vfs& shared,const std::string& language,InternetJoinMenu route,const FrontProfiles* startupProfiles,const RetailLoadMenuPictures* loadingPictures,const MainMenuListPictures* listPictures,const std::filesystem::path& userGameDirectory){
    auto& s=*impl_;demand(!s.initialMenu,"Menu startup replayed twice for the same resource history");
    const bool skirmish=route==InternetJoinMenu::Browser&&listPictures&&listPictures->returningToSkirmish;
    const auto flags=skirmish?6u:static_cast<uint32_t>(route);
    NetworkTextureFiles files{[&](const auto& name){return shared.contains(name);},
        [&](const auto& name){return shared.readOriginal(name,false);}};
    try{
        s.textures.withStartupFiles(files,[&]{
            const auto initializationReloads=reloadOriginalArchiveTextures(s.textures.textures());
            OriginalMenuStartupSettings settings;settings.userGameDirectory=userGameDirectory;
            const auto& menuMod=route==InternetJoinMenu::Browser&&listPictures&&listPictures->expansionBrowser?
                listPictures->expansionBrowser->mod():s.runtime->content().activation.mod();
            settings.activeModDirectory="mods/"+menuMod.directory.filename().string()+"/";
            settings.activeVideoProfile=s.services.activeVideoProfile;
            settings.catalogue=&shared;
            settings.returningToSkirmish=skirmish;
            settings.levelConsole=&s.runtime->console();
            for(const auto& command:menuMod.initCommands){
                const auto key=canonical(command.name);
                if((key=="game.settingspath"||key=="game.setsettingspath")&&command.args.size()==1)
                    settings.path=command.args.front();
            }
            s.initialMenu=loadOriginalClientMenuResources(flags,files,s.fonts,s.pictures,language,startupProfiles,settings);
            if(!settings.activeVideoProfile.empty())s.services.objectLightmaps=s.initialMenu->activeObjectLightmaps;
            s.initialMenu->archiveTextureReloads=initializationReloads;
            if(s.initialMenu->boundary.empty()){
                OriginalMenuPaintResources paint;
                if(route==InternetJoinMenu::Browser){
                    // The mask-6 restart already performed Main's cached
                    // System::load in loadOriginalClientMenuResources.
                    const auto availableGroups=flags|(skirmish&&s.initialMenu->rootUpdates==4?1u:0u);
                    paint.changeScreen(OriginalMenuScreen::Main,availableGroups,s.pictures);
                    if(listPictures){
                        size_t interactiveReloads=0;
                        s.initialMenu->interactiveListPictures=listPictures->acquire(s.pictures,paint.group,&interactiveReloads);
                        s.initialMenu->paintedTextureReloads+=interactiveReloads;
                        if(s.initialMenu->startupScriptsReplayed){
                            s.initialMenu->unverifiedStartup=listPictures->firstUnobservedJoinResource(s.pictures,s.initialMenu->skirmishThumbnail);
                            s.unverifiedBrowser=!s.initialMenu->unverifiedStartup.empty();
                        }
                    }
                }else if(s.initialMenu->startupScriptsReplayed&&loadingPictures){
                    // The new process goes straight to LoadMenu. Its Main
                    // handles were streamed delayed and were never painted.
                    s.initialMenu->unverifiedStartup.clear();
                }
                s.initialMenu->releasedMainPictures=paint.changeScreen(OriginalMenuScreen::Loading,flags,s.pictures);
                // SetLevel resets the registered load-screen callback before
                // Game::load remounts archives. Use the active graph's handles.
                if(loadingPictures){
                    for(const auto& name:loadingPictures->selected){
                        (void)s.pictures.pictureHandle(name,false,paint.group);
                        ++s.initialMenu->levelPictureRequests;
                    }
                    for(const auto& name:loadingPictures->painted)
                        if(s.pictures.reloadForPaint(name))++s.initialMenu->paintedTextureReloads;
                }
            }
        });
        // Game::load remounts archives through the selected level's actual
        // file manager before GlobalSpawnGroups and the DDS reset.
        if(s.initialMenu->boundary.empty())
            s.initialMenu->archiveTextureReloads+=reloadOriginalArchiveTextures(s.textures.textures());
    }catch(const std::runtime_error& error){
        if(!s.initialMenu)s.initialMenu.emplace();
        s.initialMenu->boundary="Menu startup stopped. "+std::string(error.what());
    }
    return *s.initialMenu;
}
NetworkClientLevel143::LoadResult NetworkClientLevel143::load(){
    auto& s=*impl_;demand(!s.attempted,"Remote level loading already attempted");s.attempted=true;
    try{
        s.textures.bind(*s.runtime);
        s.initialResources=s.services.initialResources&&s.services.initialResources(*this);
        // Only incomplete interactive history is recoverable. Stop before
        // the world, registries, random streams or packet delivery are used.
        // A failed archive read, settings script or map never takes this path.
        if(s.unverifiedBrowser&&s.initialMenu->boundary.empty()){
            s.boundary=s.initialMenu->unverifiedStartup;
            return LoadResult::UnverifiedBrowser;
        }
        s.runtime->run();
    }catch(const std::exception& e){
        s.boundary=e.what();
        if(const auto failed=s.objects->failedConstruction()){
            auto source=failed->source;
            std::string context=failed->type+" "+failed->name;
            if(!failed->unappliedCommands.empty()){
                const auto& command=failed->unappliedCommands.front();
                source=command.source;context+=" ("+command.name+")";
            }
            s.boundary=source.file+":"+std::to_string(source.line)+" — "+context+". "+s.boundary;
        }
        return LoadResult::Incomplete;
    }
    if(!s.initialResources){
        if(!s.initialMenu)s.boundary="Original startup resource history was not supplied";
        else s.boundary=s.initialMenu->boundary.empty()?s.initialMenu->unverifiedStartup:s.initialMenu->boundary;
        if(s.boundary.empty())s.boundary="Original startup resource history is incomplete";
    }
    const auto& gaps=s.runtime->commandGaps();
    // Report a creation failure before its dependent position and rotation calls.
    auto worldGap=gaps.find("object.create");
    if(worldGap==gaps.end())worldGap=std::find_if(gaps.begin(),gaps.end(),[](const auto& item){
        const auto& name=item.first;
        return name.rfind("object.",0)==0||name.rfind("networkableinfo.",0)==0||
               name=="objecttemplate.create"||name=="geometrytemplate.create";
    });
    // GameClient::load reports the measured streams after Game::load returns.
    // The server checks the value. A draw-setting diagnostic can survive a
    // completed load; a missing phase, placement or world registry cannot.
    if(s.boundary.empty()&&(!s.runtime->finished()||!s.remote||!s.runtime->missingPhases().empty()||worldGap!=gaps.end())){
        s.boundary="Remote world initialization is incomplete";
        if(worldGap!=gaps.end())s.boundary+=" ("+worldGap->first+")";
    }
    if(worldGap!=gaps.end()){
        const auto& gap=worldGap->second;
        s.boundary+=". "+std::to_string(gap.count)+" unresolved calls to "+worldGap->first+". First at "+
            gap.firstSource.file+":"+std::to_string(gap.firstSource.line)+" ("+gap.diagnostic+")";
    }
    return loaded()?LoadResult::Loaded:LoadResult::Incomplete;
}
bool NetworkClientLevel143::loaded()const{return impl_->initialResources&&impl_->remote&&impl_->runtime->finished()&&impl_->boundary.empty();}
std::optional<uint32_t> NetworkClientLevel143::verifiedChecksum(const std::array<uint8_t,10>& challenge)const{
    if(!loaded())return {};const auto& c=impl_->runtime->checksums();return networkLevelAckValue(challenge,c.ddsValue(),c.consoleValue());
}
const std::string& NetworkClientLevel143::loadingBoundary()const{return impl_->boundary;}
NetworkContentRuntime132& NetworkClientLevel143::runtime(){return *impl_->runtime;}
NetworkContentTextureResources132& NetworkClientLevel143::textureResources(){return impl_->textures;}
size_t NetworkClientLevel143::bindTreeSway(Scene& scene){
    // The renderer flattens scenery separately from the server-selected world.
    // Object template and world location survive in both. Exact duplicates
    // consume their original registration/placement order at that location.
    using Key=std::tuple<std::string,float,float,float>;
    auto key=[](const std::string& name,simd::float3 p){return Key{canonical(name),float(p.x),float(p.y),float(p.z)};};
    std::map<Key,std::vector<Instance*>> placements;
    for(auto i=scene.instances.rbegin();i!=scene.instances.rend();++i)
        if(i->treeSway)placements[key(i->object,i->matrix.columns[3].xyz)].push_back(&*i);
    if(placements.empty())return 0;
    size_t bound=0;
    for(const auto& entry:identities().allRegisteredObjects()){
        auto* owner=contentObjects().simpleOwner(*entry.second);
        if(!owner)continue;
        auto* mesh=owner->geometryInstance();
        if(!mesh||!mesh->tree)continue;
        const auto found=placements.find(key(owner->definition()->name,entry.second->worldPosition()));
        if(found==placements.end())continue;
        auto& matches=found->second;
        matches.back()->treeSway=SceneTreeSway{mesh->declaration().treeSway,mesh->tree->swayPhasesAndSpeed};
        matches.pop_back();if(matches.empty())placements.erase(found);
        ++bound;
        if(placements.empty())break;
    }
    return bound;
}
const LevelRenderSettings& NetworkClientLevel143::renderSettings() const{return impl_->renderSettings;}
NetworkGeometryResources133& NetworkClientLevel143::geometry(){return *impl_->geometry;}
NetworkContentObjectResources136& NetworkClientLevel143::contentObjects(){return *impl_->objects;}
NetworkContentObjectServices136& NetworkClientLevel143::constructionServices(){return impl_->services.construction;}
OriginalMenuTextureCache133& NetworkClientLevel143::pictures(){return impl_->pictures;}
ObjectIdentityRegistry& NetworkClientLevel143::identities(){return impl_->identities;}
ObjectNode* NetworkClientLevel143::cachedManagerCamera()const{return impl_->managerCamera->cachedObject();}
ObjectWorldRegistry& NetworkClientLevel143::worldObjects(){return impl_->world;}
ObjectResponseRegistry& NetworkClientLevel143::responses(){return impl_->responses;}
ObjectDestroyQueue136& NetworkClientLevel143::destruction(){return impl_->destruction;}
RemoteSpawnPointManager& NetworkClientLevel143::spawnPoints(){return impl_->spawns;}
RemoteScoreManager& NetworkClientLevel143::scores(){return impl_->scores;}
RemoteGameWorld* NetworkClientLevel143::remoteWorld(){return impl_->remote.get();}
void NetworkClientLevel143::receive(NetworkClientBridge143& bridge,uint64_t generation,const std::function<void(const StartupEvent&)>& observed){
    demand(loaded(),"Remote packets require completed original content loading");
    applyRemoteClientPackets143(*impl_->remote,bridge,generation,observed);
}
ObjectNode* NetworkClientLevel143::nameTagTarget(const simd::float4x4& camera,float range,const ObjectNode* observer,bool* unobstructed){
    auto& s=*impl_;
    if(!s.services.remote.infantryTerrain)return nullptr;
    auto spotSort=s.projectileSort;
    return originalNameTagTarget(camera,range,*s.services.remote.infantryTerrain,s.traversal,
        [&](V3 start,V3 delta,GridSegmentResults& hits){
            s.world.collisionQuad().querySegment(start,delta,hits);
            queryBinSegment(s.world.collisionBinary().root(),start,delta,hits);
            sortGridSegmentResults(hits,(observer||unobstructed)?spotSort:s.projectileSort);
        },observer,unobstructed);
}
void NetworkClientLevel143::gatherLocalProjectileContacts(const PointProjectileFrame& frame,ObjectNode& source,uint32_t groups,PointProjectileContacts& contacts,ObjectNode* controlled){
    auto& s=*impl_;const auto request=collisionCandidateRequest(frame.position,0,frame.velocity,frame.seconds,true);
    if(!request)return;
    CandidateScratch candidates;
    queryCollisionSegmentGrid(s.world.collisionBinary().root(),s.world.collisionQuad(),*request,candidates.objects,s.projectileSort,
        [&](GridObject& entry){return objectQueryGeometry(*entry.owner,s.traversal);});
    visitCandidateResponses(candidates,s.traversal,[&](ObjectNode& object){
        if(!object.collisionCache||(object.flags&1)||&object==&source)return;
        auto* owner=s.remote->simpleOwner(object);if(!owner)return;
        const auto* fixed=owner->response();const auto* dynamic=owner->dynamicResponse();
        if((!fixed&&!dynamic)||(groups&(fixed?fixed->collisionGroups():dynamic->collisionGroups())))return;
        auto& root=object.root();auto* physicsOwner=s.remote->simpleOwner(root);
        if(!physicsOwner||(owner->soldier()&&controlled&&&root==&controlled->root()))return;
        auto* body=physicsOwner->dynamicPhysics();auto* point=physicsOwner->pointPhysics();
        const V3 linear=body?body->linear.velocity:point?point->linear.velocity:V3{};
        const V3 angular=body?body->rotationalSpeed:V3{};
        contacts.considerObject(frame,reinterpret_cast<uintptr_t>(&object),object.worldPosition(),linear,
            [&](uint8_t lod,V3 from,V3 delta,uint32_t mask)->std::optional<CollisionMeshHit>{
                auto* faces=object.collisionCache->getFaces(lod,s.traversal);
                return faces?faces->query(object.worldTransform(),from,delta,mask):std::nullopt;
            },[&](V3 at){return rootTangentSpeed(at,root.worldPosition(),linear,angular);});
    });
}
int NetworkClientLevel143::updateObjectLifetime(double seconds,const SampleInput& sampleInput,std::optional<int> replayTicks){
    auto& s=*impl_;if(!loaded()||!s.remote->databaseReady())return 0;
    demand(std::isfinite(seconds)&&seconds>=0,"Invalid remote simulation interval");
    s.elapsedSimulationTicks+=seconds*s.services.remote.simulationFps;
    demand(s.elapsedSimulationTicks<=std::numeric_limits<int>::max(),"Remote simulation frame count exceeds original integer range");
    const int due=int(s.elapsedSimulationTicks);s.elapsedSimulationTicks-=due;
    // ThreadedInput::update 0x3be2f8..31c resynchronizes all sample
    // clocks and supplies one input following a stall longer than ten ticks.
    const int ticks=replayTicks.value_or(due>10?1:due);
    demand(ticks>=0&&ticks<=10,"Invalid remote simulation frame count");
    if(due>10)s.elapsedSimulationTicks=0;
    s.remote->beginClientFrame(seconds,ticks,s.elapsedSimulationTicks,s.services.receiveGamePackets);
    if(!s.remote->simulationActive())return ticks; // Transmit still receives the sampled input count.
    for(int i=0;i<ticks;++i){
        s.remote->advanceSimulationTick();
        s.remote->dispatchReplicatedWeaponTriggers();
        s.remote->updateLocalFeedback(1.f/s.services.remote.simulationFps);
        // ThreadedInput::update 0x3be354 passes N/Hz to the first device
        // update and 0 at 0x3be3a4 to each subsequent device poll.
        if(sampleInput)sampleInput(*s.remote,1.f/s.services.remote.simulationFps,
            i==0?float(double(ticks)/s.services.remote.simulationFps):0.f);
        const float step=1.f/s.services.remote.simulationFps;
        s.remote->updateControlledObjects(step);
        s.remote->updateReplicatedHandWeapons(step);
        s.world.dispatchRegisteredUpdates(0,step,3); // GameClient::simulateFrame 0x407428..0x40743c.
        s.remote->updateTemporaryCameras(step);
        s.remote->sampleRotationSounds(); // RotationalBundle ends its normal update with updateSound (0x191e84).
        if(s.services.updateScenery)s.services.updateScenery(step);
        s.remote->updateVehicleSprings(step); // Player and world physics precede network prediction.
        s.remote->predictSimulationObjects(); // 0x40747c, using WorldPref::mWorldTime.
        s.remote->updateAircraftParts(step);
        s.remote->solveVehicleWheels(); // Collision solve follows ghost prediction at 40749c/4074bc.
        s.remote->sampleEngineSounds();
        if(s.services.updateParticles)s.services.updateParticles(step);
        // ObjectManager::updateObjects drains both destruction queues at its tail.
        s.remote->finishObjectUpdate();
        s.remote->checkProjectileMessages(step);
        if(s.services.integrateParticleObjects)s.services.integrateParticleObjects(step);
    }
    return ticks;
}
bool NetworkClientLevel143::requestSpawn(NetworkClientBridge143& bridge,uint64_t generation,int group,int selectedKit){
    if(!loaded()||!bridge.ready(generation))return false;auto* player=impl_->remote->localPlayer();if(!player)return false;
    // SpawnInterface copies the highlighted class to BFPlayer +0x90 before
    // setSpawnGroup reads it, even when the selected group is zero.
    player->setKit(selectedKit);
    auto event=impl_->remote->requestSpawn(*player,group);return event&&bridge.submit(generation,std::move(*event));
}
bool NetworkClientLevel143::requestKit(NetworkClientBridge143& bridge,uint64_t generation,uint8_t kit){
    return loaded()&&bridge.ready(generation)&&bridge.submit(generation,impl_->remote->requestKit(kit));
}
bool NetworkClientLevel143::requestTeam(NetworkClientBridge143& bridge,uint64_t generation,int team){
    if(!loaded()||!bridge.ready(generation)||team==-1)return false;
    auto* player=impl_->remote->localPlayer();if(!player)return false;
    return bridge.submit(generation,serializeSetTeamRequest(uint8_t(team),uint8_t(player->identity().id())));
}
std::vector<SpawnMenuGroup> NetworkClientLevel143::spawnGroups()const{
    std::vector<SpawnMenuGroup> result;
    for(const auto& [id,group]:impl_->spawns.groups())
        result.push_back({int(id),group.team,group.active,{group.position[0],group.position[1],group.position[2]}});
    return result;
}
bool NetworkClientLevel143::menuStateReady()const{return impl_->remote&&impl_->remote->localPlayer()&&impl_->remote->gameStatus().has_value();}
bool NetworkClientLevel143::deploymentStateReady()const{
    if(!menuStateReady())return false;
    const auto player=menuPlayer();
    if(player.alive||player.gameState==4||(player.team!=1&&player.team!=2))return true;
    // Networked groups can have placeholder positions until their first server sample.
    const auto& spawns=impl_->spawns;
    return spawns.networkOrder().empty()||spawns.networkState().samples!=0;
}
SpawnMenuPlayerView NetworkClientLevel143::menuPlayer()const{
    demand(menuStateReady(),"Remote spawn menu requires the actual player and server game status");
    const auto* player=impl_->remote?impl_->remote->localPlayer():nullptr;if(!player)return {};
    return {player->alive(),player->team(),player->spawnGroup(),*impl_->remote->gameStatus(),player->respawnRemaining()};
}
}
