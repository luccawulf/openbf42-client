// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "network_content_objects136.hpp"
#include "network_content_textures132.hpp"
#include "network_menu_resources143.hpp"
#include "network_client_bridge143.hpp"
#include "remote_game_world.hpp"
#include "remote_world_managers133.hpp"
#include "spawn_menu_state.hpp"

namespace bf {struct RetailLoadMenuPictures;}
namespace bf {struct Scene;struct LevelRenderSettings;struct PointProjectileFrame;class PointProjectileContacts;}
namespace bf::net {
std::optional<bool> readClientObjectLightmaps(const GameModActivation&,const std::string& profile);
// Setup::initMenu passes 7 on interactive startup and 6 for +restart 1.
enum class InternetJoinMenu : uint32_t { Browser=7, Restart=6 };
class NetworkClientLevel143;
struct NetworkClientLevelServices143 {
    simd::float2 terrainSize{};
    // Values/services of the actual application owners. This aggregate does
    // not select a synthetic RNG seed, disable audio, or invent a menu cache.
    uint32_t randomState=0; // Only used by explicit isolated owners.
    ParticleRandom* sharedRandom=nullptr;
    NetworkContentServices132 console;
    NetworkContentObjectServices136 construction;
    NetworkGeometrySettings133 geometry;
    std::optional<bool> objectLightmaps;
    std::string activeVideoProfile;
    RemoteGameWorldSettings remote;
    ObjectWorldRegistryServices world;
    std::function<void(ObjectNode&)> removeMessages;
    std::function<void()> observeLoadingCameraRead,receiveGamePackets;
    std::function<void(float)> updateScenery,updateParticles,integrateParticleObjects;
    std::function<AiStartupCommandResult(NetworkClientLevel143&,const AiStartupCommand&)> command;
    std::function<bool(NetworkClientLevel143&,NetworkJoinLoadPhase)> phase;
    // Replay/bind the actual preceding engine/menu resource calls, before run.
    // False retains an explicit missing lifecycle and withholds the checksum.
    std::function<bool(NetworkClientLevel143&)> initialResources;
};
// One retained server-selected level. The content checksum, original template
// IDs, native world construction and subsequent receive descriptors share
// these exact managers throughout loading and play. No local server exists.
class NetworkClientLevel143 {
    struct Impl;std::unique_ptr<Impl> impl_;
public:
    NetworkClientLevel143(std::shared_ptr<Vfs>,NetworkJoinContent,NetworkClientLevelServices143);
    ~NetworkClientLevel143();
    NetworkClientLevel143(const NetworkClientLevel143&)=delete;
    enum class LoadResult {Loaded,UnverifiedBrowser,Incomplete};
    LoadResult load();
    size_t bindTreeSway(Scene&);
    const OriginalMenuStreamResult143& loadStartupMenuPrefix(Vfs& sharedFiles,const std::string& language,InternetJoinMenu route,
        const FrontProfiles* startupProfiles=nullptr,const RetailLoadMenuPictures* loadingPictures=nullptr,
        const MainMenuListPictures* listPictures=nullptr,const std::filesystem::path& userGameDirectory={});
    bool loaded()const;
    std::optional<uint32_t> verifiedChecksum(const std::array<uint8_t,10>& challenge)const;
    const std::string& loadingBoundary()const;
    NetworkContentRuntime132& runtime();
    NetworkContentTextureResources132& textureResources();
    NetworkGeometryResources133& geometry();
    const LevelRenderSettings& renderSettings() const;
    NetworkContentObjectResources136& contentObjects();
    NetworkContentObjectServices136& constructionServices();
    OriginalMenuTextureCache133& pictures();
    ObjectIdentityRegistry& identities();
    ObjectWorldRegistry& worldObjects();
    ObjectNode* cachedManagerCamera()const;
    ObjectNode* nameTagTarget(const simd::float4x4& camera,float range,const ObjectNode* observer=nullptr,bool* unobstructed=nullptr);
    void gatherLocalProjectileContacts(const PointProjectileFrame&,ObjectNode&,uint32_t groups,PointProjectileContacts&,ObjectNode* controlled=nullptr);
    ObjectResponseRegistry& responses();
    ObjectDestroyQueue136& destruction();
    RemoteSpawnPointManager& spawnPoints();
    RemoteScoreManager& scores();
    RemoteGameWorld* remoteWorld();
    void receive(NetworkClientBridge143&,uint64_t generation,const std::function<void(const StartupEvent&)>& observed={});
    // One callback per numbered action. The first device poll covers the whole
    // batch. Zero on later polls retains its mouse X/Y rates.
    using SampleInput=std::function<void(RemoteGameWorld&,float simulationStep,float deviceInterval)>;
    int updateObjectLifetime(double elapsedSeconds,const SampleInput& sampleInput={},std::optional<int> replayTicks={});
    bool requestSpawn(NetworkClientBridge143&,uint64_t,int group,int selectedKit);
    bool requestKit(NetworkClientBridge143&,uint64_t,uint8_t kit);
    bool requestTeam(NetworkClientBridge143&,uint64_t,int team);
    std::vector<SpawnMenuGroup> spawnGroups()const;
    bool menuStateReady()const;
    bool deploymentStateReady()const;
    SpawnMenuPlayerView menuPlayer()const;
};
}
