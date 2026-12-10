// SPDX-License-Identifier: GPL-3.0-or-later
#include "network_join_content.hpp"
#include "game_profile.hpp"
#include <algorithm>
#include <stdexcept>

namespace bf::net {
namespace {
std::string safeVirtualPath(const std::string& value,const char* field,size_t maximum,
                            bool directory=false) {
    auto fail=[&]{throw std::runtime_error(std::string("Invalid server ")+field);};
    if(value.empty()||value.size()>maximum)fail();
    auto path=canonical(value);
    for(unsigned char c:path)if(c<32||c==127||c==':')fail();
    if(path.front()=='/'||path.find("//")!=std::string::npos)fail();
    if(directory){if(path.back()!='/')fail();path.pop_back();}
    if(path.empty()||path.back()=='/')fail();
    size_t start=0;
    for(;;){
        const auto end=path.find('/',start);
        const auto part=path.substr(start,end==std::string::npos?end:end-start);
        if(part.empty()||part=="."||part=="..")fail();
        if(end==std::string::npos)break;
        start=end+1;
    }
    return path;
}
}
AiStartupInvocation NetworkJoinContent::startupInvocation() const {
    AiStartupInvocation invocation{levelPrefix+"/"+startupScript,{}};
    invocation.args[0]="join";
    return invocation;
}
NetworkJoinContent resolveNetworkJoinContent(const GameModCatalog& catalog,
    const ServerContentEvent& content,const SetLevelEvent& level,
    std::optional<ServerGameRulesEvent> rules,std::optional<uint8_t> gameStatusAtLevel) {
    const auto mod=safeVirtualPath(content.modId,"mod identifier",15);
    if(mod.find('/')!=std::string::npos)
        throw std::runtime_error("Invalid server mod identifier");
    const auto prefix=safeVirtualPath(level.levelPath,"level path",63,true);
    const auto startup=safeVirtualPath(level.gameStartup,"startup script",63);
    auto activation=catalog.activate(mod);
    const auto archives=activation.levelArchives();
    // Setup's mod-path archive search and native VFS expose this namespace.
    // Match complete namespace identity, not a basename stripped from an
    // arbitrary remote path; the selected OS path comes only from the catalog.
    auto selected=std::find_if(archives.begin(),archives.end(),[&](const auto& archive){
        return bf::gamePath("levels/")+canonical(archive.stem().string())==prefix;
    });
    if(selected==archives.end())
        throw std::runtime_error("Server level is not installed in mod "+activation.mod().id+": "+prefix);
    NetworkJoinContent result{std::move(activation),*selected,
        canonical(selected->stem().string()),prefix,startup,level,std::move(rules),gameStatusAtLevel};
    return result;
}
void mountNetworkJoinContent(Vfs& files,const NetworkJoinContent& content) {
    content.activation.mountLevel(files,content.levelArchive);
    files.levelScriptMode={LevelScriptMode::Role::Client,content.level.gamePlayMode};
    if(files.levelPrefix()!=content.levelPrefix)
        throw std::runtime_error("Server level differs from the mounted content namespace");
    for(const auto& name:{content.levelPrefix+"/init.con",
                         AiStartupConsole::resolveRunPath(content.startupInvocation().file,false,""),
                         content.levelPrefix+"/staticobjects.con",
                         content.levelPrefix+"/init/terrain.con"})
        if(!files.contains(name))
            throw std::runtime_error("Required server level content is missing: "+name);
}
void NetworkJoinChecksums::consoleFileOpened(const std::string& bytes) {
    // OldConsole::run29b6ec..29b718 and include29c040..29c06c hash
    // nonempty complete file bytes plus LF, including inactive script branches.
    if(!consoleActive||bytes.empty())return;
    console_.update(reinterpret_cast<const uint8_t*>(bytes.data()),bytes.size());
    const uint8_t newline=10;console_.update(&newline,1);
}
void NetworkJoinChecksums::ddsFinalLoadedMip(const uint8_t* bytes,size_t size) {
    if(ddsActive)dds_.update(bytes,size);
}
uint32_t mergeNetworkJoinChecksums(uint32_t dds,uint32_t console) {
    std::array<uint8_t,8> bytes{};
    for(unsigned i=0;i<4;++i){bytes[i]=uint8_t(dds>>(i*8));bytes[i+4]=uint8_t(console>>(i*8));}
    return originalFileChecksum(bytes.data(),bytes.size());
}
uint32_t networkLevelAckValue(const std::array<uint8_t,10>& challenge,uint32_t dds,uint32_t console) {
    const uint32_t prefix=uint32_t(challenge[0])|(uint32_t(challenge[1])<<8)|
        (uint32_t(challenge[2])<<16)|(uint32_t(challenge[3])<<24);
    return prefix^mergeNetworkJoinChecksums(dds,console);
}
void runNetworkJoinLoadOrder(const NetworkJoinContent& content,const NetworkJoinLoadProviders& p) {
    if(!p.run||!p.objectFiles||!p.isAiLevel||!p.gamePlayMode||!p.consoleCrcActive||!p.setConsoleCrcActive||
       !p.setDdsCrcActive||!p.enginePhase)
        throw std::invalid_argument("Incomplete original network content load providers");
    p.run({bf::gamePath("Game/GlobalSpawnGroups.con")});
    p.enginePhase(NetworkJoinLoadPhase::ResetDdsChecksum);
    p.setDdsCrcActive(true);p.setConsoleCrcActive(true);
    p.enginePhase(NetworkJoinLoadPhase::ClearObjectTemplates);
    p.enginePhase(NetworkJoinLoadPhase::BeginLevelInit);
    p.run({content.levelPrefix+"/Init.con"});
    p.enginePhase(NetworkJoinLoadPhase::EndLevelInit);
    p.run({"Animations/AnimationStates.con"});
    const bool ai=p.isAiLevel();const auto files=p.objectFiles();
    const auto declarations=originalAiObjectConOrder("objects/",files,ai);
    originalAiRunObjectDeclarations(declarations,p.consoleCrcActive,p.setConsoleCrcActive,
        [&](const AiStartupInvocation& invocation){p.run(invocation);});
    p.enginePhase(NetworkJoinLoadPhase::PrecacheObjectTemplates);
    p.enginePhase(NetworkJoinLoadPhase::PrecacheFlagTexture);
    p.setDdsCrcActive(false);
    p.run(content.startupInvocation());
    p.setDdsCrcActive(true);
    p.enginePhase(NetworkJoinLoadPhase::PrecacheLevelObjects);
    p.enginePhase(NetworkJoinLoadPhase::DestroyPrecachedObjects);
    p.enginePhase(NetworkJoinLoadPhase::InitializeNetworkManager);
    p.run({content.levelPrefix+"/StaticObjects.con"});
    p.run({"Bf1942/Game/MaterialManagerSettings.con"});
    bool scoreLoaded=false;
    const auto mode=p.gamePlayMode();
    if(mode==3)scoreLoaded=p.run({"Bf1942/Game/ScoreManagerSettingsTDM.con"});
    else if(mode==1)scoreLoaded=p.run({"Bf1942/Game/ScoreManagerSettingsCTF.con"});
    if(!scoreLoaded)p.run({"Bf1942/Game/ScoreManagerSettings.con"});
    p.enginePhase(NetworkJoinLoadPhase::InitializeIngameMap);
    p.enginePhase(NetworkJoinLoadPhase::InitializeLoadedObjects);
    p.enginePhase(NetworkJoinLoadPhase::FinishLoadingGraphics);
    p.setDdsCrcActive(false);p.setConsoleCrcActive(false);
}
}
