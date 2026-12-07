// SPDX-License-Identifier: GPL-3.0-or-later
#include "network_content_runtime132.hpp"
#include "animation_script.hpp"
#include "console_vector.hpp"
#include "gameplay_audio.hpp"
#include "animation_script_syntax.hpp"
#include "skeletal_animation.hpp"
#include "front_skirmish.hpp"
#include <algorithm>
#include <stdexcept>
#include <sstream>

namespace bf::net {
uint32_t networkModConsoleSeed132(const GameModDescriptor& mod) {
    if(mod.initSources.empty())throw std::invalid_argument("Original mod init source journal is unavailable");
    NetworkJoinChecksums seed(0);seed.consoleActive=true;
    for(const auto& source:mod.initSources)seed.consoleFileOpened(source.bytes);
    return seed.consoleValue();
}
NetworkContentRuntime132::NetworkContentRuntime132(Vfs& files,NetworkJoinContent content,
    NetworkContentServices132 services):files_(files),content_(std::move(content)),services_(std::move(services)),
    checksums_(networkModConsoleSeed132(content_.activation.mod())),
    soldierSounds_(std::make_shared<SoldierSoundProfile>()),
    materials_(services_.materials?services_.materials:std::make_shared<OriginalMaterialManager143>()),
    console_([this](const auto& path){return readConsoleSource(path);},
             [this](const auto& command){return dispatch(command);}) {
    if(files.levelPrefix()!=content_.levelPrefix)throw std::invalid_argument("Content runtime needs the selected mounted level");
    mode_=content_.level.gamePlayMode;
    console_.readProperty=[this](const std::string& name){
        return LevelScriptMode{LevelScriptMode::Role::Client,mode_}.readProperty(name);
    };
    if(mode_==5)objectives_.emplace();
    console_.relativePaths=services_.relativePaths;console_.workingPath=services_.workingPath;
    console_.constant=[this](const std::string& name){
        const auto pose=canonical(name);
        if(pose=="c_bfsoldierstanding")return std::optional<std::string>("0");
        if(pose=="c_bfsoldiercrouching")return std::optional<std::string>("1");
        if(pose=="c_bfsoldierlying")return std::optional<std::string>("2");
        if(auto value=originalAiStartupConstant(name))return value;
        if(auto value=originalAnimationConsoleConstant(name))return std::optional<std::string>(std::to_string(*value));
        return services_.constant?services_.constant(name):std::optional<std::string>{};
    };
    console_.knownMissingConstant=[](const std::string& name){return canonical(name).rfind("c_seat",0)==0;};
    console_.sourceOpened=[this](const std::string& requested,const std::string& bytes,bool included){
        const auto before=checksums_.consoleValue();checksums_.consoleFileOpened(bytes);
        sources_.push_back({requested,resolvedRead_,bytes.size(),before,checksums_.consoleValue(),included,checksums_.consoleActive,archiveOnly_});
        if(services_.sourceProgress)services_.sourceProgress(requested,sources_.size());
    };
    bindTemplateServices();
    // NetworkableInfo::createNewInfo reads the current console source file.
    networkInfo_.workingFile=[this]{return workingFile_;};
    geometry_.workingSource=[this]{return AiStartupSource{workingFile_,0};};
}
void NetworkContentRuntime132::bindTemplateServices(){
    objects_.soldierAnimations=[this]{return soldierAnimations_;};
    objects_.soundScripts=services_.soundScripts;
    objects_.projectileGeometryLookup=[this](const auto& name){geometry_.find(name);};
    objects_.loadSkeleton=[this](const auto& name)->std::shared_ptr<const SkeletalPose>{
        auto bytes=readFile(name);if(!bytes)return {};
        Reader header{*bytes};const auto version=header.u32();
        if(version!=1&&version!=2)return {};
        return std::make_shared<SkeletalPose>(decodeSkeleton(*bytes));
    };
}
int NetworkContentRuntime132::objectiveAttackerTicketsMod(){
    if(!objectiveAttackerTicketsMod_){
        const auto settings=FrontCreateSettings::load(content_.activation);
        const auto value=settings.numbers.at("Host/Create/AttackerTicketsModifier");
        demand(std::isfinite(value)&&double(value)>=INT32_MIN&&double(value)<=INT32_MAX,"Invalid configured Objective attacker ticket modifier");
        objectiveAttackerTicketsMod_=int(value);
    }
    return *objectiveAttackerTicketsMod_;
}
bool NetworkContentRuntime132::fileExists(const std::string& name)const {
    return files_.contains(name)||(levelSearchPathAdded_&&files_.contains(content_.levelPrefix+"/"+name));
}
std::optional<Bytes> NetworkContentRuntime132::readFile(const std::string& name) {
    resolvedRead_=canonical(name);
    if(auto bytes=files_.readOriginal(resolvedRead_,archiveOnly_))return bytes;
    if(!levelSearchPathAdded_)return {};
    const auto local=content_.levelPrefix+"/"+resolvedRead_;
    if(auto bytes=files_.readOriginal(local,archiveOnly_)){resolvedRead_=local;return bytes;}
    return {};
}
std::optional<std::string> NetworkContentRuntime132::readConsoleSource(const std::string& path) {
    auto bytes=readFile(path);if(!bytes)return {};
    return std::string(bytes->begin(),bytes->end());
}
AiStartupCommandResult NetworkContentRuntime132::dispatch(const AiStartupCommand& command) {
    workingFile_=command.source.file;
    const auto name=canonical(command.name);
    if(name=="objecttemplate.create")creations_.push_back(command);
    // These two authored legacy setters are absent from the complete original
    // ObjTemplNetwork table (0x6f35c/0x6ed58), including set-prefix fallback.
    // Keep the retail diagnostic; do not mutate descriptor state or call a stub.
    if(name=="networkableinfo.setiscontrolledby"||name=="networkableinfo.sethasorientation"){
        console_.diagnostics.push_back({command.source,"Original Mac console: Unknown object or method: "+command.name,true});
        return {AiStartupCommandStatus::Applied,{}};
    }
    // Both original binaries lack hasStartEffect, timeOnEndEffect, and rotatation. The
    // recovered exact-name console lookup (39169c) and set-prefix fallback
    // therefore report the original unknown-method error and continue. This
    // reports an authored command error without changing the preceding property.
    if(name=="objecttemplate.hasstarteffect"||name=="objecttemplate.sethasstarteffect"||
       name=="objecttemplate.timeonendeffect"||name=="objecttemplate.settimeonendeffect"||
       name=="objecttemplate.rotatation"||name=="objecttemplate.setrotatation"){
        console_.diagnostics.push_back({command.source,"Original Mac console: Unknown object or method: "+command.name,true});
        return {AiStartupCommandStatus::Applied,{}};
    }
    AiStartupCommandResult result;
    if(animationBuilder_&&!name.empty()&&name.find('.')==std::string::npos&&(name.front()=='-'||name.front()=='*'))
        throw OriginalConsoleError("Wrong syntax!");
    if(animationBuilder_&&command.args.empty()&&animationScriptSeparator({name})==AnimationScriptSeparator::UnknownNumericMethod)
        throw OriginalConsoleError("Unknown object or method!");
    if(animationBuilder_&&name.rfind("animationstatemachine.",0)==0){
        std::vector<std::string> words{command.name};words.insert(words.end(),command.args.begin(),command.args.end());
        if(const auto* error=animationScriptArgumentCountError(name,words.size()))throw OriginalConsoleError(error);
        const auto where=command.source.file+":"+std::to_string(command.source.line);
        try{
            animationBuilder_->execute(words,where,[this](const auto& path){return files_.contains(path);});
            result={AiStartupCommandStatus::Applied,{}};
        }catch(const std::exception& error){result={AiStartupCommandStatus::Rejected,error.what()};}
    }else if(name.rfind("objecttemplate.",0)==0||name.rfind("lodselectortemplate.",0)==0)result=objects_.dispatch(command);
    else if(name.rfind("geometrytemplate.",0)==0)result=geometry_.dispatch(command);
    else if(name.rfind("networkableinfo.",0)==0)result=networkInfo_.dispatch(command);
    else if(name.rfind("soldiersound.",0)==0){
        if(name=="soldiersound.addmaterialtosound"&&command.args.size()==2){
            std::istringstream argument(command.args[0]);uint32_t id;
            if(argument>>id){soldierSounds_->setMaterial(id,command.args[1]);result={AiStartupCommandStatus::Applied,{}};}
        }else if(command.args.size()==1&&soldierSounds_->setTiming(name,command.args[0]))result={AiStartupCommandStatus::Applied,{}};
    }
    else if(name=="objectivemanager.setdefender"||name=="objectivemanager.setrootobjectspawner"||
            name=="objectivemanager.registerobjectspawner"){
        const auto count=name=="objectivemanager.setrootobjectspawner"?2u:1u;
        try{originalConsoleArgumentCount(command.args.size(),count,count);}
        catch(const OriginalConsoleRejectedCommand& error){throw OriginalConsoleError(error.what());}
        if(!objectives_)result={AiStartupCommandStatus::Rejected,"ObjectiveManager command requires the Objective game mode"};
        else if(name=="objectivemanager.registerobjectspawner"){
            objectives_->namedSpawners.emplace(command.args.front(),0);
            result={AiStartupCommandStatus::Applied,{}};
        }else{
            std::istringstream input(command.args.front());int team=0;
            if(input>>team){
                if(count==2)objectives_->roots.emplace(static_cast<unsigned>(team),command.args[1]);
                else objectives_->defender=team;
                result={AiStartupCommandStatus::Applied,{}};
            }else result={AiStartupCommandStatus::Rejected,"ObjectiveManager requires a defined team number"};
        }
    }
    else if(name=="physics.wind"||name=="physics.setwind"){
        try{originalConsoleArgumentCount(command.args.size(),0,1);}
        catch(const OriginalConsoleRejectedCommand& error){throw OriginalConsoleError(error.what());}
        if(!command.args.empty())*physicsWind_=originalConsoleVector3(command.args.front());
        result={AiStartupCommandStatus::Applied,{}};
    }
    else if(name.rfind("materialmanager.",0)==0)result=materials_->dispatch(command,[this](const auto& name){return objects_.find(name);});
    else result=game_.dispatch(command);
    if(result.status==AiStartupCommandStatus::Unsupported&&services_.command){
        auto extra=services_.command(*this,command);
        if(extra.status==AiStartupCommandStatus::Applied)objects_.acknowledgeExternalCommand(command);
        if(extra.status!=AiStartupCommandStatus::Unsupported||!extra.diagnostic.empty())result=std::move(extra);
    }
    if(result.status!=AiStartupCommandStatus::Applied){
        auto& gap=gaps_[name];if(!gap.count){gap.firstSource=command.source;gap.diagnostic=result.diagnostic;}++gap.count;
    }
    return result;
}
void NetworkContentRuntime132::phase(NetworkJoinLoadPhase stage) {
    bool implemented=false;
    if(stage==NetworkJoinLoadPhase::ResetDdsChecksum){checksums_.resetDds();implemented=true;}
    if(stage==NetworkJoinLoadPhase::ClearObjectTemplates){
        objects_=ObjectTemplateRegistry{};bindTemplateServices();implemented=true;
    }
    // Game::load calls FileManager::addPath after GlobalSpawnGroups and before Init.con.
    if(stage==NetworkJoinLoadPhase::BeginLevelInit)levelSearchPathAdded_=true;
    if(stage==NetworkJoinLoadPhase::PrecacheObjectTemplates)archiveOnly_=false;
    if(services_.enginePhase)implemented=services_.enginePhase(*this,stage)||implemented;
    if(!implemented)missingPhases_.push_back(stage);
}
bool NetworkContentRuntime132::runScript(const AiStartupInvocation& invocation){
    if(canonical(invocation.file)!="animations/animationstates.con")return console_.run(invocation);
    soldierAnimations_.reset();
    AnimationScriptBuilder builder;
    animationBuilder_=&builder;
    struct Scope {AnimationScriptBuilder*& active;~Scope(){active=nullptr;}} scope{animationBuilder_};
    const bool loaded=console_.run(invocation);
    if(loaded&&builder.hasInitialization()){
        auto profile=builder.finish();
        soldierAnimations_=std::make_shared<AnimationStates>(std::move(profile.definitions));
    }
    return loaded;
}
void NetworkContentRuntime132::run() {
    if(started_)throw std::logic_error("Content runtime loading attempt already started");
    started_=true;
    NetworkJoinLoadProviders providers;
    providers.run=[this](const auto& invocation){return runScript(invocation);};
    providers.objectFiles=[this]{
        archiveOnly_=true;std::vector<AiObjectConEntry> entries;
        for(const auto& name:files_.findOriginalFiles("objects/",true))entries.push_back({name,true});return entries;
    };
    providers.isAiLevel=[this]{return game_.getIsAiLevel();};
    providers.gamePlayMode=[this]{return mode_;};
    providers.consoleCrcActive=[this]{return checksums_.consoleActive;};
    providers.setConsoleCrcActive=[this](bool active){checksums_.consoleActive=active;};
    providers.setDdsCrcActive=[this](bool active){checksums_.ddsActive=active;};
    providers.enginePhase=[this](auto stage){phase(stage);};
    try{runNetworkJoinLoadOrder(content_,providers);finished_=true;}
    catch(...){archiveOnly_=false;checksums_.consoleActive=false;checksums_.ddsActive=false;throw;}
}
bool NetworkContentRuntime132::hasUnimplementedWork()const {
    return !finished_||!gaps_.empty()||!missingPhases_.empty()||
        std::any_of(console_.diagnostics.begin(),console_.diagnostics.end(),[](const auto& d){return !d.originalError;});
}
}
