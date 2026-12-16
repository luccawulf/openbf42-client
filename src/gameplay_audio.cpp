// SPDX-License-Identifier: GPL-3.0-or-later
#include "armor_effect_selection.hpp"
#include "gameplay_audio.hpp"
#include "sound_panning.hpp"
#include "object_sound_language.hpp"
#include "sound_script_path.hpp"
#include "sound_listener.hpp"
#include "effect_child_placement.hpp"
#include "soldier_collision.hpp"
#include "vehicle_damage.hpp"
#include <limits>
#include <algorithm>
#include <cmath>
#include <sstream>
#include <set>
#include <cstdlib>
#include <iomanip>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
// SoundScriptCommand::buildTranslationMap (0x3d36b0) installs these opcodes.
enum class SoundCommand {
    Load, Stream, Stereo, Loop, Volume, Pan, MinDistance, Priority, Trigger, RandomStartPitch,
    BeginEffect, EndEffect, ControlSource, ControlDestination, Envelope, Param, ParamController,
    NewPatch, RandomPlay, RelativePosition, DopplerOff, Stop, AddGroup
};
std::optional<SoundCommand> soundCommand(std::string_view name) {
    static constexpr std::array<std::string_view,23> names={
        "load","stream","stereo","loop","volume","pan","mindistance","priority","trigger","randomstartpitch",
        "begineffect","endeffect","controlsource","controldestination","envelope","param","paramcontroller",
        "newpatch","randomplay","relativeposition","doppleroff","stop","addgroup"
    };
    auto it=std::find(names.begin(),names.end(),name);
    if(it==names.end())return {};
    return static_cast<SoundCommand>(it-names.begin());
}
float scalar(const std::string& s) {
    // SoundScriptCommand::param 0x3d3b68 calls atof, then frsp. Preserve
    // numeric-prefix/no-conversion behavior, including Daihatsu's "-a1" -> 0.
    double n=std::strtod(s.c_str(),nullptr);
    demand(std::isfinite(float(n)),"Nonfinite original sound scalar");return float(n);
}
float randomUnit(const AnimationRandom& random){demand(bool(random),"Missing original sound random source");auto value=random();demand(value<=32767,"Invalid original sound random value");return float(value)/32767.f;}
}
bool SoldierSoundProfile::setTiming(const std::string& key,const std::string& value){
    if(key=="soldiersound.setstandfrequency"){stand=scalar(value);return true;}
    static const std::array<std::string,7> names={"run","walk","swim","crouch","crawl","ladder","hitdamage"};
    for(unsigned i=0;i<names.size();++i){
        if(key=="soldiersound.set"+names[i]+"frequency"){frequency[i]=scalar(value);return true;}
        if(key=="soldiersound.setrandom"+names[i]+"frequency"){randomFrequency[i]=scalar(value);return true;}
    }
    return false;
}
void SoldierSoundProfile::setMaterial(uint32_t id,const std::string& name){
    static const std::array<std::string,9> patches={"Sand","Metal","Wood","Concrete","Grass","Gravel","Frozen","Mud","Water"};
    unsigned patch=11;
    for(unsigned i=0;i<patches.size();++i)if(name.find(patches[i])!=std::string::npos){patch=i==8?10:i;break;}
    materials[id]=patch;
}
SoldierSoundProfile SoldierSoundProfile::load(Vfs& v) {
    SoldierSoundProfile p;const std::string base="objects/soldiers/common/sounds/";
    std::istringstream lines(v.text(base+"soldiersound.inc"));std::string line;unsigned count=0;
    while(std::getline(lines,line)) {
        std::istringstream in(line);std::string key,arg;in>>key>>arg;key=canonical(key);
        if(key=="objecttemplate.loadsoundscript"){demand(count<p.performances.size(),"Too many original soldier sounds");p.performances[count++]=base+canonical(arg);}
        else p.setTiming(key,arg);
    }
    demand(count==26,"Unresolved original soldier sound order");
    std::istringstream mappings(v.text(base+"materialtosound.con"));
    while(std::getline(mappings,line)) {
        std::istringstream in(line);std::string key,name;uint32_t material;in>>key;
        if(canonical(key)!="soldiersound.addmaterialtosound")continue;
        demand(bool(in>>material>>name),"Invalid original soldier material mapping");
        p.setMaterial(material,name);
    }
    return p;
}
void SoldierSoundState::contact(uint32_t id,float normalY,bool swimming) {
    if(swimming||double(normalY)<=.65)return;
    auto it=profile.materials.find(id);if(it!=profile.materials.end())material=it->second;
    contacted=true;
}
bool originalSoldierRefillSoundDue(float& elapsed){
    if(elapsed<=3.f)return false;
    elapsed=0;return true;
}
std::optional<SoldierSoundSelection> SoldierSoundState::update(float dt,unsigned trigger,const AnimationRandom& random) {
    demand(std::isfinite(dt)&&dt>=0,"Invalid soldier sound clock");for(auto& t:timers)t+=dt;
    if(jumping&&contacted){jumping=false;trigger=5;}contacted=false;
    bool play=false;
    auto periodic=[&](unsigned timer,unsigned rate){
        canJump=true;if(timers[timer]>thresholds[rate]){play=true;timers[timer]=0;thresholds[rate]=std::fma(profile.randomFrequency[rate],randomUnit(random),profile.frequency[rate]);}
    };
    switch(trigger) {
        case 0:canJump=true;break;
        case 1:canJump=true;if(trigger!=previous&&timers[0]>profile.stand){play=true;timers[0]=0;}break;
        case 2:if(!jumping)periodic(2,1);break;
        case 3:if(!jumping)periodic(1,0);break;
        case 5:canJump=true;if(timers[9]>1){play=true;timers[9]=0;}break;
        case 8:periodic(4,3);break;
        case 11:periodic(5,4);break;
        case 13:periodic(3,2);break;
        case 19:periodic(7,6);break;
        case 23:periodic(6,5);break;
        case 24:play=true;break;
        case 26:canJump=true;play=originalSoldierRefillSoundDue(timers[8]);break;
        default:if(trigger!=previous){play=true;if(trigger==4&&canJump){jumping=true;canJump=false;}}break;
    }
    previous=trigger;if(!play||trigger==0||trigger>profile.performances.size())return {};
    SoldierSoundSelection s;s.trigger=trigger;s.performance=profile.performances[trigger-1];s.stopFalling=trigger!=17;
    if(trigger==1||trigger==2||trigger==3||trigger==5)s.patches={material,8,9};
    else if(trigger==23)s.patches={0,8,9};
    return s;
}
bool originalSoundCommandDiagnostic(const std::string& diagnostic){
    return diagnostic.find(": ignored original unrecognized command ")!=std::string::npos;
}
void GameplaySoundBank::load(Vfs& v,const std::string& input,const std::string& language,const std::string& performanceKey) {
    const auto path=canonical(input),key=performanceKey.empty()?path:canonical(performanceKey);if(performances.count(key))return;
    GameplaySoundPerformance definition;
    parse(v,path,language,definition);
    performances.emplace(key,instantiate(v,definition));
}
bool GameplaySoundBank::parseObjectTemplate(Vfs& v,const std::string& path,GameplaySoundPerformance& out,
    const ObjectSoundRuntimeDirectories* directories) {
    if(!v.contains(path))return false;
    parse(v,canonical(path),{},out,directories);return true;
}
bool GameplaySoundBank::bindRecording(Vfs& v,SoundLayer& layer) {
    layer.path=resolveLevelFile(v,v.levelPrefix(),layer.path);
    auto sample=samples.find(layer.path);
    if(sample==samples.end()){
        if(!v.contains(layer.path)){issues.push_back("Missing original recording: "+layer.path);return false;}
        sample=samples.emplace(layer.path,std::make_shared<SoundSample>(SoundSample::decode(v.read(layer.path)))).first;
    }
    layer.sample=sample->second;return true;
}
GameplaySoundPerformance GameplaySoundBank::instantiate(Vfs& v,const GameplaySoundPerformance& source) {
    GameplaySoundPerformance loaded;
    for(const auto& authored:source.patches){
        if(authored.layers.empty())continue;
        auto patch=authored;
        bool valid=true;
        for(auto& layer:patch.layers){
            // SoundPatch::load 0x3cb570 skips tone allocation for this filename substring.
            if(layer.sound.silentRecording())continue;
            if(!bindRecording(v,layer.sound)){valid=false;break;}
        }
        if(valid)loaded.patches.push_back(std::move(patch));
    }
    return loaded;
}
void GameplaySoundBank::parse(Vfs& v,const std::string& path,const std::string& language,GameplaySoundPerformance& out,
    const ObjectSoundRuntimeDirectories* directories) {
    // SoundScriptCommand::commandLoad (0x3d3c34) substitutes registered keys
    // in the authored filename. Fixed-rate filenames have no @RTD to replace.
    ObjectSoundRuntimeDirectories paths=directories?*directories:ObjectSoundRuntimeDirectories{};
    if(!paths.entries().count("@ROOT"))paths.add("ROOT","");
    if(!paths.entries().count("@RTD"))paths.add("RTD","44kHz");
    if(!language.empty()&&!paths.entries().count("@Language"))paths.add("Language",language);
    std::set<std::string> active;std::map<std::string,unsigned> externalMap;GameplaySoundPatch* patch=nullptr;GameplaySoundLayer* layer=nullptr;std::optional<SoundEnvelope> effect;bool skip=false;
    std::function<void(const std::string&)> parse=[&](const std::string& file) {
        demand(active.size()<16&&active.insert(file).second,"Recursive sound script");
        if(!v.contains(file)){
            // SoundScriptParser::include returns false if openFile fails.
            // The parent parser continues with its next line (0x3d4d30..0x3d4d4c).
            if(file==path)issues.push_back("Missing original sound script: "+file);
            else missingIncludes.push_back(path+": missing included sound script "+file);
            active.erase(file);return;
        }
        std::istringstream lines(v.text(file));std::string line,mapScope;bool selected=true;unsigned mapIndex=0,lineNumber=0;
        while(std::getline(lines,line)) {
            ++lineNumber;std::istringstream in(line);std::string key,arg;in>>key>>arg;key=canonical(key);
            // SoundScriptParser::skipLine0x3d54d4 runs before includes and
            // template selection. End wins even on a line containing both
            // delimiters, and consumes the entire line, not a C-style suffix.
            auto trimmed=line;auto first=trimmed.find_first_not_of(" \t\r");
            trimmed=first==std::string::npos?"":trimmed.substr(first,trimmed.find_last_not_of(" \t\r")-first+1);
            if(trimmed=="endSkip"||line.find("*/")!=std::string::npos){skip=false;continue;}
            if(skip)continue;
            if(trimmed=="beginSkip"||line.find("/*")!=std::string::npos){skip=true;continue;}
            if(key=="#beginmap"){mapScope=canonical(arg);mapIndex=0;continue;}
            if(key=="#endmap"){mapScope.clear();continue;}
            if(!mapScope.empty()){if(!key.empty()&&key[0]!='#')externalMap[mapScope+"::"+key]=mapIndex++;continue;}
            if(key=="#templatelevel"){selected=canonical(arg)=="high";continue;}
            if(key=="#include"){if(selected)parse(originalSoundScriptPath(file,arg));continue;}
            if(!selected||key.empty()||key[0]=='#'||key[0]=='*')continue;
            // The command lookup returns before accessing the patch or its current recording.
            // A mod can therefore leave an unknown command in an empty patch or include.
            const auto command=soundCommand(key);
            if(!command){
                issues.push_back(file+":"+std::to_string(lineNumber)+": ignored original unrecognized command "+key);
                continue;
            }
            if(*command==SoundCommand::NewPatch){out.patches.emplace_back();patch=&out.patches.back();layer=nullptr;effect.reset();continue;}
            if(!patch)throw std::runtime_error(file+":"+std::to_string(lineNumber)+": "+key+" before original patch");
            if(*command==SoundCommand::Load) {
                // SoundPatchTemplate::load creates fresh per-recording data.
                // An effect without its recognized EndEffect was never added.
                effect.reset();
                patch->layers.emplace_back();layer=&patch->layers.back();
                layer->sound.path=originalArchivePath(paths.expand(soundRecordingName(arg,in)));layer->sound.minDistance=1;
                continue;
            }
            if(!layer)throw std::runtime_error(file+":"+std::to_string(lineNumber)+": "+key+" before original recording");
            auto value=canonical(arg);
            if(*command==SoundCommand::BeginEffect){effect.emplace();}
            else if(*command==SoundCommand::EndEffect){
                demand(effect.has_value(),"Unmatched sound effect");
                // Envelope/Ramp constructors zero parameters; Ramp additionally
                // sets mode=0 and exponent=1. setParameter ignores excess slots.
                std::vector<float> parameters(effect->linear?2:6,0.f);if(!effect->linear)parameters[5]=1;
                std::copy_n(effect->parameters.begin(),std::min(parameters.size(),effect->parameters.size()),parameters.begin());
                effect->parameters=std::move(parameters);layer->sound.effects.push_back(std::move(*effect));effect.reset();
            }
            else if(*command==SoundCommand::ControlDestination||*command==SoundCommand::ControlSource||*command==SoundCommand::Envelope||*command==SoundCommand::Param) {
                demand(effect.has_value(),"Sound effect property without BeginEffect");
                if(*command==SoundCommand::ControlDestination){demand(value=="pitch"||value=="volume","Unknown sound destination");effect->pitch=value=="pitch";}
                else if(*command==SoundCommand::ControlSource) {
                    if(value=="default")effect->source=SoundEnvelope::Source::Engine;
                    else if(value=="speed")effect->source=SoundEnvelope::Source::Speed;
                    else if(value=="distance")effect->source=SoundEnvelope::Source::Distance;
                    else if(value=="time")effect->source=SoundEnvelope::Source::Time;
                    else if(value=="timerelease")effect->source=SoundEnvelope::Source::Release;
                    else if(value=="acceleration")effect->source=SoundEnvelope::Source::Acceleration;
                    else if(value=="extern") {
                        std::string mapping;in>>mapping;mapping=canonical(mapping);
                        demand(mapping.rfind("#map<",0)==0&&mapping.back()=='>',"Unresolved original external sound map");
                        auto index=externalMap.at(mapping.substr(5,mapping.size()-6));demand(index<2,"Unsupported external sound index");
                        effect->source=index==0?SoundEnvelope::Source::Engine:SoundEnvelope::Source::External1;
                    }
                    else throw std::runtime_error("Unsupported sound source: "+value);
                }else if(*command==SoundCommand::Envelope){demand(value=="linear"||value=="ramp","Unsupported sound envelope");effect->linear=value=="linear";}
                else if(*command==SoundCommand::Param)effect->parameters.push_back(scalar(arg));
            }else if(*command==SoundCommand::RandomPlay){auto count=scalar(arg);demand(count==0||count==1,"Unsupported original random-play count");layer->randomPlay=unsigned(count);}
            else if(*command==SoundCommand::RandomStartPitch) {
                std::string tail;std::getline(in,tail);auto args=arg+tail;std::replace(args.begin(),args.end(),'/',' ');std::istringstream values(args);
                std::string low,high;values>>low>>high;
                // Original command initializes both token strings empty, then uses atof.
                layer->randomPitchLow=low.empty()?0:scalar(low);layer->randomPitchHigh=high.empty()?0:scalar(high);
            }else if(*command==SoundCommand::Loop)layer->sound.loop=true;
            // SoundPatchTemplate::stereo 0x3d3124 clears the is3D byte.
            // Authored distance envelopes still use the positioned controls.
            else if(*command==SoundCommand::Stereo)layer->sound.spatial=false;
            else if(*command==SoundCommand::DopplerOff)layer->sound.doppler=false;
            else if(*command==SoundCommand::MinDistance)layer->sound.minDistance=scalar(arg);
            else if(*command==SoundCommand::Volume)layer->sound.volume=scalar(arg);
            else if(*command==SoundCommand::AddGroup){demand(value=="volume"&&bool(in>>std::quoted(layer->sound.volumeGroup)),"Unsupported sound volume group");}
            else if(*command==SoundCommand::Priority)layer->sound.priority=int(scalar(arg));
            else if(*command==SoundCommand::Stop){
                // SoundScriptCommand::commandStop 0x3d41f4: Immediate=0,
                // FinishSample=2. The explicit Immediate token selects the
                // existing default immediate-stop path (e.g. AA rotation SSC).
                demand(value=="finishsample"||value=="immediate","Unsupported authored stop mode");
                layer->finishSample=value=="finishsample";
            }
            else if(*command==SoundCommand::RelativePosition) {
                std::string tail;std::getline(in,tail);auto args=arg+tail;std::replace(args.begin(),args.end(),'/',' ');std::istringstream values(args);
                float x=0,y=0,z=0;values>>x>>y>>z;layer->relativePosition={x,y,z};
            }
            else if(*command==SoundCommand::Trigger){demand(value=="volume"||value=="release","Unsupported sound trigger");layer->volumeTrigger=value=="volume";layer->sound.release=value=="release";}
            // These names are present in the original 23-command registry
            // (0x3d36b0). They must not be reported as rejected retail syntax.
            else if(*command==SoundCommand::Stream||*command==SoundCommand::Pan||*command==SoundCommand::ParamController)
                throw std::runtime_error(file+":"+std::to_string(lineNumber)+": unsupported original sound command "+key);
        }
        active.erase(file);
    };
    parse(path);
    // The command writes CURRENT recording data (0x3d31b8), not the patch.
    // SoundPatch::load0x3cb458 applies each recording in order; setRandomPlay
    // 0x3cbae0 accepts only counts below the number loaded so far. Later
    // default-zero recordings therefore clear an included randomPlay command.
    for(auto& p:out.patches)for(size_t i=0;i<p.layers.size();++i)
        if(p.layers[i].randomPlay<i+1)p.randomPlay=p.layers[i].randomPlay!=0;
    for(auto& p:out.patches)for(auto& l:p.layers)for(auto& e:l.sound.effects)try{e.value({});}
        catch(const std::exception& error){throw std::runtime_error(path+" ("+l.sound.path+"): "+error.what());}
}
void GameplaySoundBank::loadSoldier(Vfs& v,const SoldierSoundProfile& p,const std::string& language){
    for(size_t i=0;i<23;++i)load(v,p.performances[i],language);
    load(v,p.performances[25],language); // Original refill-ammo trigger26.
}
GameplaySoundScene::GameplaySoundScene(GameplaySoundBank b,const AnimationRandom& r,SoundVolumeProfile profile):bank(std::move(b)),random(r),volumes(profile){demand(bool(random),"Missing gameplay sound random source");}
void GameplaySoundScene::installPerformance(const std::string& key,GameplaySoundPerformance performance) {
    demand(bank.performances.emplace(key,std::move(performance)).second,"Sound performance already installed");
}
void GameplaySoundScene::replacePerformance(const std::string& key,GameplaySoundPerformance performance){
    auto at=bank.performances.find(key);
    if(at==bank.performances.end())return;
    patches.erase(std::remove_if(patches.begin(),patches.end(),[&](const Patch& p){return p.performance==key;}),patches.end());
    at->second=std::move(performance);
}
void GameplaySoundScene::erasePerformance(const std::string& key,uint64_t owner) {
    remove(owner);bank.performances.erase(key);
}
void GameplaySoundScene::event(const GameplaySoundEvent& e) {
    auto key=canonical(e.performance);auto found=bank.performances.find(key);demand(found!=bank.performances.end(),"Gameplay sound not loaded");
    std::vector<unsigned> selected=e.patches;
    if(selected.empty())for(unsigned n=0;n<found->second.patches.size();++n)selected.push_back(n);
    for(auto n:selected) {
        if(n>=found->second.patches.size())continue; // Performance::play(index) bounds check.
        const auto& definition=found->second.patches[n];
        auto it=std::find_if(patches.begin(),patches.end(),[&](const Patch& p){return p.owner==e.owner&&p.performance==key&&p.index==n;});
        if(e.stop){if(it!=patches.end()&&it->controls.release<0){it->controls.release=0;it->looping=false;}continue;}
        const bool existed=it!=patches.end();
        if(!existed){patches.push_back({e.owner,key,n,e.position,e.controls,e.pose,true,false,e.attachToListener,{},{},{},{0,0,0}});it=patches.end()-1;it->voices.resize(definition.layers.size());}
        auto& p=*it;p.position=e.position;p.pose=e.pose;p.attachToListener=e.attachToListener;if(p.enabled&&(p.looping||(existed&&e.continuous)))continue;
        p.controls=e.controls;p.controls.time=0;p.controls.release=-1;p.enabled=true;
        p.looping=std::any_of(definition.layers.begin(),definition.layers.end(),[](const auto& l){return l.sound.loop;});
        p.selected.clear();for(auto& voice:p.voices){voice.started=false;voice.finished=false;}
        if(definition.randomPlay&&!definition.layers.empty()){auto draw=random();demand(draw<=32767,"Invalid sound random draw");p.selected.push_back(draw%definition.layers.size());}
        else for(unsigned i=0;i<definition.layers.size();++i)p.selected.push_back(i);
    }
}
void GameplaySoundScene::sampleEngine(uint64_t owner,const std::string& performance,const EngineSoundInput& input){
    if(!input.sample)return;
    GameplaySoundEvent sample;sample.owner=owner;sample.performance=performance;sample.position=input.position;
    sample.stop=!input.running;sample.attachToListener=input.attachToListener;sample.pose=input.pose;sample.continuous=true;
    event(sample);
    for(auto& patch:patches)if(patch.owner==owner&&patch.performance==performance){
        patch.engineVelocity=input.velocity;
        if(input.running){
            if(input.producer==EngineSoundInput::Producer::Engine){
                patch.controls.engine=std::fabs(input.rpm);
                patch.controls.external1=input.pose?engineSoundDiveAngle(*input.pose):0;
            }else patch.controls.engine=input.rpm;
        }else{
            const auto& layers=bank.performances.at(performance).patches[patch.index].layers;
            for(size_t i=0;i<layers.size();++i){
                const auto& layer=layers[i].sound;
                if(layer.loop&&!layer.release&&std::none_of(layer.effects.begin(),layer.effects.end(),[](const auto& effect){
                    return !effect.pitch&&effect.source==SoundEnvelope::Source::Release;
                }))patch.voices[i].active=false;
            }
        }
    }
}
void GameplaySoundScene::modifier0(uint64_t owner,float value){for(auto& p:patches)if(p.owner==owner)p.controls.engine=value;}
void GameplaySoundScene::modifier1(uint64_t owner,float value){for(auto& p:patches)if(p.owner==owner)p.controls.external1=value;}
void GameplaySoundScene::remove(uint64_t owner){
    patches.erase(std::remove_if(patches.begin(),patches.end(),[=](const Patch& p){return p.owner==owner;}),patches.end());
}
void GameplaySoundScene::move(uint64_t owner,V3 position){for(auto& p:patches)if(p.owner==owner){p.position=position;if(p.pose)p.pose->columns[3]={position.x,position.y,position.z,1};}}
void GameplaySoundScene::move(uint64_t owner,M4 pose){for(auto& p:patches)if(p.owner==owner){p.pose=pose;p.position=pose.columns[3].xyz;}}
void GameplaySoundScene::update(float dt,M4 listener,const BoundSoundLookup& source) {
    demand(dt>=0&&std::isfinite(dt),"Invalid gameplay audio clock");clock+=dt;if(clock<1.f/15)return;dt=clock;clock=0;
    const HorizontalSoundListener heading(listener);
    for(auto& p:patches) {
        if(!p.enabled)continue;p.controls.time+=dt;if(p.controls.release>=0)p.controls.release+=dt;
        auto velocitySample=p.engineVelocity;
        if(source)if(auto bound=source(p.owner)){
            p.pose=bound->pose;p.position=bound->pose.columns[3].xyz;
            if(bound->velocity)velocitySample=bound->velocity;
        }
        if(velocitySample){
            const auto magnitude=[](V3 value){return float(std::sqrt(double(std::fma(value.z,value.z,std::fma(value.x,value.x,value.y*value.y)))));};
            const auto velocity=*velocitySample;
            p.controls.speed=magnitude(velocity);
            p.controls.acceleration=magnitude((velocity-p.previousVelocity)*(1.f/dt));
            p.previousVelocity=velocity;
        }
        auto delta=p.position-listener.columns[3].xyz;p.controls.distance=simd::length(delta);
        auto& definition=bank.performances.at(p.performance).patches.at(p.index);bool any=false;
        for(auto index:p.selected) {
            auto& voice=p.voices[index];auto& l=definition.layers[index];auto& sound=l.sound;
            if(!sound.sample)continue;
            auto position=p.pose?originalTransformPoint(*p.pose,l.relativePosition):p.position;auto layerDelta=position-listener.columns[3].xyz;
            auto controls=p.controls;controls.distance=float(std::sqrt(double(std::fma(layerDelta.z,layerDelta.z,std::fma(layerDelta.x,layerDelta.x,layerDelta.y*layerDelta.y)))));
            float volume=volumes.layer(sound,controls);
            if(sound.release&&p.controls.release<0)volume=0;
            if(p.controls.release>=0&&!sound.release&&!std::any_of(sound.effects.begin(),sound.effects.end(),[](const auto& x){return x.source==SoundEnvelope::Source::Release;}))volume=0;
            if(volume>0&&(!voice.finished||(sound.loop&&p.controls.release<0))) {
                if(!voice.started||(!voice.active&&sound.loop&&p.controls.release<0)) {
                    voice.cursor=0;voice.active=true;voice.started=true;voice.finished=false;voice.finishAfterSample=false;voice.pitchClock=0;
                    // ToneStream 0x3cedd0..0x3cee30: no fused multiply-add.
                    float sum=l.randomPitchLow+l.randomPitchHigh;float draw=float(random());demand(draw<=32767,"Invalid pitch random draw");
                    voice.randomPitch=-l.randomPitchLow+(sum*draw)/32767.f;
                    voice.pitch=sound.pitch(controls)+voice.randomPitch;
                }
                voice.pitchClock+=dt;if(voice.pitchClock>1.f/15){voice.pitch=sound.pitch(controls)+voice.randomPitch;voice.pitchClock=0;}
                const auto local=heading.local(layerDelta);
                auto spatial=(sound.spatial&&!p.attachToListener)?soundSpatial(local.x,local.y,local.z,sound.minDistance):std::array<float,3>{1,1,1};
                voice.left=soundGain(volume*volumes.global,spatial[2],spatial[0]);voice.right=soundGain(volume*volumes.global,spatial[2],spatial[1]);
            }else if(volume<=0){
                if(l.finishSample&&voice.active)voice.finishAfterSample=true;
                else voice.active=false;
                // The release trigger fires once even when distance gives its
                // stop recording zero gain. Otherwise a silent stop keeps the
                // patch enabled forever and continuous engine play cannot restart.
                const bool waitingForRelease=sound.release&&p.controls.release<0;
                if((!sound.loop&&!l.volumeTrigger&&!waitingForRelease)||(p.controls.release>=0&&!sound.release))
                    voice.finished=true;
            }
            any|=voice.active||(sound.loop&&p.controls.release<0)||(!voice.finished&&(l.volumeTrigger||sound.release));
        }
        if(!any)p.enabled=false;
    }
    // Engine SoundPatch retains its previous velocity between plays. Its owner releases it on destruction.
    patches.erase(std::remove_if(patches.begin(),patches.end(),[](const Patch& p){return !p.enabled&&!p.engineVelocity;}),patches.end());
}
void GameplaySoundScene::mix(float* output,size_t frames,uint32_t rate) {
    demand(rate>0,"Invalid output sample rate");
    for(auto& p:patches)for(size_t n=0;n<p.voices.size();++n) {
        auto& voice=p.voices[n];auto& sound=bank.performances.at(p.performance).patches.at(p.index).layers[n].sound;
        if(!voice.active||!sound.sample)continue;auto& sample=*sound.sample;
        auto frequency=retailMacSoundFrequency(sample.rate,voice.pitch);auto fixed=uint32_t((float(frequency)/float(sample.rate))*65536.f);
        double step=double(sample.rate)*double(fixed)/65536.0/rate;
        for(size_t frame=0;frame<frames;++frame) {
            if(voice.cursor>=sample.mono.size()){if(!sound.loop||voice.finishAfterSample){voice.active=false;voice.finished=true;break;}voice.cursor=std::fmod(voice.cursor,double(sample.mono.size()));}
            size_t a=size_t(voice.cursor),b=a+1;float part=float(voice.cursor-double(a));if(b==sample.mono.size())b=sound.loop?0:a;
            float value=std::fma(part,sample.mono[b]-sample.mono[a],sample.mono[a]);
            float right=sample.right.empty()?value:std::fma(part,sample.right[b]-sample.right[a],sample.right[a]);
            output[frame*2]+=value*voice.left;output[frame*2+1]+=right*voice.right;voice.cursor+=step;
        }
    }
}
void GameplaySoundScene::reset(){patches.clear();clock=0;}
std::vector<SoundVoiceSnapshot> GameplaySoundScene::audibleSources() const {
    std::vector<SoundVoiceSnapshot> out;
    for(const auto& p:patches)for(size_t index=0;index<p.voices.size();++index){const auto& voice=p.voices[index];if(!voice.active||(voice.left<=0&&voice.right<=0))continue;
        const auto& sound=bank.performances.at(p.performance).patches.at(p.index).layers.at(index).sound;
        out.push_back({p.owner,0,p.index,index,p.performance,sound.path,voice.left,voice.right,voice.pitch,voice.cursor,sound.loop});
    }return out;
}
size_t GameplaySoundScene::activeVoices() const {size_t count=0;for(auto& p:patches)for(auto& v:p.voices)count+=v.active;return count;}
}

namespace bf {
namespace {
struct SoundEffectObject {
    std::string type;
    std::vector<std::string> scripts;
    std::vector<Placement> children;
    EffectChildPlacementEdits childEdits;
};
V3 effectVector(std::string text) {
    std::replace(text.begin(),text.end(),'/',' ');std::istringstream in(text);float x,y,z;
    demand(bool(in>>x>>y>>z),"Invalid authored effect vector");return {x,y,z};
}
template<class Callback> void effectCommands(const std::string& text,Callback callback) {
    std::istringstream lines(text);std::string line;bool block=false;
    while(std::getline(lines,line)) {
        std::istringstream in(line);std::string key,args;in>>key;key=canonical(key);
        if(key=="beginrem"){block=true;continue;}if(key=="endrem"){block=false;continue;}
        if(block||key.empty()||key=="rem")continue;std::getline(in,args);
        auto first=args.find_first_not_of(" \t\r");if(first==std::string::npos)args.clear();
        else args=args.substr(first,args.find_last_not_of(" \t\r")-first+1);
        if(key!="objecttemplate.setposition"&&key!="objecttemplate.setrotation"&&args.size()>1&&args.front()=='"'&&args.back()=='"')args=args.substr(1,args.size()-2);
        callback(key,args);
    }
}
}
VehicleEffectSounds VehicleEffectSounds::load(Vfs& v,const VehicleModels& models,GameplaySoundBank& bank,const std::vector<uint32_t>& additionalAttackMaterials,const std::vector<std::string>& additionalEffects) {
    VehicleEffectSounds out;std::map<std::string,SoundEffectObject> objects;
    for(const auto& file:v.names()) {
        if(file.rfind("objects/effects/",0)!=0||file.size()<12||file.substr(file.size()-12)!="/effects.con")continue;
        std::string selected;
        effectCommands(v.text(file),[&](const std::string& key,const std::string& args){
            if(key=="objecttemplate.create") {std::istringstream in(args);std::string type;in>>type>>selected;selected=canonical(selected);objects[selected]=SoundEffectObject{canonical(type),{}, {},{}};}
            else if(key=="objecttemplate.active")selected=canonical(args);
            else if(!selected.empty()) {
                auto& object=objects[selected];
                if(key=="objecttemplate.loadsoundscript")object.scripts.push_back(originalSoundScriptPath(file,args));
                else if(key.rfind("objecttemplate.",0)==0)object.childEdits.apply(key.substr(15),args,object.children);
            }
        });
    }
    for(auto& [name,object]:objects)object.childEdits.finish(name,object.children,out.issues);
    std::function<std::vector<EffectSoundPlacement>(const std::string&,M4,unsigned)> gather;
    gather=[&](const std::string& name,M4 relative,unsigned depth) {
        demand(depth<32,"Recursive authored sound effect graph");std::vector<EffectSoundPlacement> result;
        auto found=objects.find(name);if(found==objects.end()){out.issues.push_back("Missing original effect template: "+name);return result;}
        const auto& object=found->second;
        for(const auto& script:object.scripts){bank.load(v,script,"");result.push_back({name,script,relative});}
        // Emitters create particles over time; their visual lifetime is not a
        // sound trigger. Only existing attached child objects are traversed.
        for(const auto& child:object.children) {
            auto nested=gather(child.name,originalMatrixMultiply(placementTransform(child.position,child.rotation),relative),depth+1);
            result.insert(result.end(),nested.begin(),nested.end());
        }
        return result;
    };
    auto ensureEffect=[&](const std::string& name)->const std::vector<EffectSoundPlacement>& {
        if(!out.effects.count(name))out.effects[name]=gather(name,matrix_identity_float4x4,0);return out.effects.at(name);
    };
    ensureEffect("e_barbwire");for(const auto& name:additionalEffects)if(!name.empty())ensureEffect(canonical(name));std::set<std::string> sources;
    for(const auto& model:models.vehicles)for(const auto& node:model.nodes)if(!node.source.empty())sources.insert(node.source);
    for(const auto& file:sources) {
        std::string selected;
        effectCommands(v.text(file),[&](const std::string& key,const std::string& args){
            if(key=="objecttemplate.create"){std::istringstream in(args);std::string type;in>>type>>selected;selected=canonical(selected);out.armor[selected].clear();}
            else if(key=="objecttemplate.active")selected=canonical(args);
            else if(key=="objecttemplate.addarmoreffect"&&!selected.empty()) {
                std::istringstream in(args);int threshold;std::string name,position;demand(bool(in>>threshold>>name>>position),"Invalid original Armor effect declaration");name=canonical(name);
                auto relative=placementTransform(effectVector(position),V3{0,0,0});auto& sounds=out.armor[selected][threshold];
                for(auto effect:ensureEffect(name)){effect.relative=originalMatrixMultiply(effect.relative,relative);sounds.push_back(effect);}
            }
        });
    }
    // Execute the same material include order as the damage loader, retaining
    // MMCell's insert_one semantics (an existing angular key is not replaced).
    auto materials=DamageMaterials::load(v);std::set<uint32_t> usedAttackGroups;
    for(const auto& [id,m]:materials.materials)out.materialGroups[id]={m.attack,m.defense};
    auto useMaterial=[&](uint32_t id){auto i=materials.materials.find(id);if(i==materials.materials.end())i=materials.materials.find(0);if(i!=materials.materials.end())usedAttackGroups.insert(i->second.attack);};
    for(const auto& model:models.vehicles)for(const auto& node:model.nodes)if(node.properties.count("material"))useMaterial(uint32_t(node.scalar("material")));
    for(const auto& [name,mesh]:models.meshes)for(const auto& triangle:mesh.collision)useMaterial(triangle.material);
    const auto vehicleAttackGroups=usedAttackGroups;
    const SoldierCollisionPoints soldier;
    std::set<uint32_t> soldierDefenseGroups;
    for(const auto& p:soldier.points()){
        auto i=out.materialGroups.find(p.material);
        if(i==out.materialGroups.end())i=out.materialGroups.find(0);
        if(i!=out.materialGroups.end())soldierDefenseGroups.insert(i->second.second);
    }
    useMaterial(0);useMaterial(1);
    for(auto material:additionalAttackMaterials)useMaterial(material);
    std::optional<uint32_t> attack,defense;std::set<std::string> active;
    std::function<void(std::string)> readMatrix=[&](std::string file){
        file=canonical(file);std::filesystem::path path(file);if(!path.has_extension())path+=".con";file=path.lexically_normal().generic_string();
        demand(active.size()<32&&active.insert(file).second,"Recursive effect matrix");
        if(v.contains(file))effectCommands(v.text(file),[&](const std::string& key,const std::string& args){
            std::istringstream in(args);std::string value,second;in>>value>>second;
            if(key=="run")readMatrix((path.parent_path()/value).generic_string());
            else if(key=="materialmanager.attgroup")attack=uint32_t(std::stoul(value));
            else if(key=="materialmanager.defgroup")defense=uint32_t(std::stoul(value));
            else if(key=="materialmanager.seteffecttemplate") {
                demand(attack&&defense,"Effect without material matrix cell");auto name=canonical(value);
                if(objects.count(name))out.collisionCells[{*attack,*defense}].try_emplace(second.empty()?1.f:scalar(second),name);
            }
        });
        active.erase(file);
    };
    readMatrix("bf1942/game/materialmanagersettings.con");
    for(const auto& [cell,entries]:out.collisionCells)if(usedAttackGroups.count(cell.first))for(const auto& [angle,name]:entries){
        const auto& sounds=ensureEffect(name);
        if(!vehicleAttackGroups.count(cell.first)||!soldierDefenseGroups.count(cell.second))continue;
        for(const auto& placement:sounds){
            auto performance=bank.performances.find(placement.performance);
            if(performance==bank.performances.end())continue;
            for(const auto& patch:performance->second.patches)for(const auto& layer:patch.layers){
                if(!layer.sound.sample||!layer.sound.volume)continue;
                // A multiplicative distance ramp which stays at zero gives an
                // exact outer bound. A mod without such a ramp stays unbounded.
                float range=std::numeric_limits<float>::infinity();
                for(const auto& e:layer.sound.effects)
                    if(e.source==SoundEnvelope::Source::Distance&&!e.pitch&&!e.linear&&e.parameters[2]+e.parameters[3]==0)
                        range=std::min(range,std::max(e.parameters[0],e.parameters[1]));
                range+=simd_length(placement.relative.columns[3].xyz)+simd_length(layer.relativePosition);
                out.soldierImpactRange_=std::max(out.soldierImpactRange_,range);
            }
        }
    }
    return out;
}
ArmorSoundSelection VehicleEffectSounds::select(const VehicleNode& node,float hp,int material,bool water) const {
    ArmorSoundSelection selection;auto found=armor.find(canonical(node.name));if(found==armor.end())return selection;
    auto& stages=found->second;auto chosen=originalArmorEffectStage(stages,hp,material,water);
    if(chosen!=stages.end()){selection.key=chosen->first;selection.sounds=chosen->second;}return selection;
}
const std::vector<EffectSoundPlacement>& VehicleEffectSounds::effect(const std::string& name) const {
    static const std::vector<EffectSoundPlacement> none;auto found=effects.find(canonical(name));return found==effects.end()?none:found->second;
}
}

namespace bf {
std::string VehicleEffectSounds::collisionTemplate(uint32_t attacker,uint32_t defender,float angle) const {
    auto a=materialGroups.find(attacker),d=materialGroups.find(defender);
    if(a==materialGroups.end())a=materialGroups.find(0);if(d==materialGroups.end())d=materialGroups.find(0);
    if(a==materialGroups.end()||d==materialGroups.end())return {};
    auto cell=collisionCells.find({a->second.first,d->second.second});if(cell==collisionCells.end()||cell->second.empty())return {};
    auto chosen=cell->second.lower_bound(std::clamp(angle,0.f,1.f));if(chosen==cell->second.end())chosen=std::prev(cell->second.end());
    return chosen->second;
}
std::vector<std::string> VehicleEffectSounds::collisionTemplateNames(uint32_t attacker) const {
    auto material=materialGroups.find(attacker);if(material==materialGroups.end())material=materialGroups.find(0);
    if(material==materialGroups.end())return {};
    std::set<std::string> names;
    for(const auto& [groups,angles]:collisionCells)if(groups.first==material->second.first)
        for(const auto& [angle,name]:angles){(void)angle;names.insert(name);}
    return {names.begin(),names.end()};
}
const std::vector<EffectSoundPlacement>& VehicleEffectSounds::collision(uint32_t attacker,uint32_t defender,float angle) const {
    return effect(collisionTemplate(attacker,defender,angle));
}
namespace {
float soundDot(V3 a,V3 b){return std::fma(a.z,b.z,std::fma(a.x,b.x,a.y*b.y));}
V3 soundCross(V3 a,V3 b){return {std::fma(a.y,b.z,-a.z*b.y),std::fma(a.z,b.x,-a.x*b.z),std::fma(a.x,b.y,-a.y*b.x)};}
bool soundNormalize(V3& v){float square=soundDot(v,v);if(std::fabs(square-1)<std::numeric_limits<float>::epsilon())return true;if(std::fabs(square)<std::numeric_limits<float>::epsilon()){v={0,0,0};return false;}v*=1.f/float(std::sqrt(double(square)));return true;}
}
M4 collisionEffectTransform(V3 p,V3 normal) {
    V3 up=normal,forward={0,0,1},right={1,0,0};
    if(soundNormalize(up)&&soundNormalize(forward)) {right=soundCross(up,forward);if(soundNormalize(right)){forward=soundCross(right,up);soundNormalize(forward);up=soundCross(forward,right);soundNormalize(up);}}
    M4 out=matrix_identity_float4x4;out.columns[0]={right.x,right.y,right.z,0};out.columns[1]={up.x,up.y,up.z,0};out.columns[2]={forward.x,forward.y,forward.z,0};out.columns[3]={p.x,p.y,p.z,1};return out;
}
SoundControls collisionEffectControls(V3 velocity,V3 normal) {
    SoundControls out;out.engine=float(std::sqrt(double(soundDot(velocity,velocity))));soundNormalize(velocity);soundNormalize(normal);out.external1=out.speed=std::fabs(soundDot(velocity,normal));return out;
}
}
