// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio_test_output.hpp"
#include "native_vehicle_audio.hpp"
#include "head_turn.hpp"
#include <atomic>
#include <set>
#include <sstream>
#include <iomanip>
#include <iostream>
#include <chrono>
namespace bf {
static std::atomic<float> outputLevel{1.f};
void NativeVehicleAudio::setOutputLevel(float level){outputLevel=std::clamp(level,0.f,2.f);}
float NativeVehicleAudio::outputLevelNow(){return outputLevel;}
NativeVehicleAudio::NativeVehicleAudio(VehicleEngineSounds catalog,const AnimationRandom& random,VehicleRotationSounds rotationCatalog):
    engines(std::move(catalog)),rotations(std::move(rotationCatalog)),scene(engines.definitions(),random),rotationScene(rotations.definitions(),random),soundRandom(random) {
    initialEngines=engines.bindings.size();initialRotations=rotations.bindings.size();
    AudioStreamBasicDescription format{};format.mSampleRate=44100;format.mFormatID=kAudioFormatLinearPCM;
    format.mFormatFlags=kAudioFormatFlagIsFloat|kAudioFormatFlagIsPacked;format.mBytesPerPacket=8;
    format.mFramesPerPacket=1;format.mBytesPerFrame=8;format.mChannelsPerFrame=2;format.mBitsPerChannel=32;
    auto status=AudioQueueNewOutput(&format,&refill,this,nullptr,nullptr,0,&queue);
    demand(status==noErr,"Cannot create native vehicle audio output");
    try {
        for(auto& buffer:buffers) {
            demand(AudioQueueAllocateBuffer(queue,1024*8,&buffer)==noErr,"Cannot allocate audio output buffer");
            std::fill_n(static_cast<float*>(buffer->mAudioData),2048,0.f);buffer->mAudioDataByteSize=1024*8;
            demand(enqueueOutput(queue,buffer)==noErr,"Cannot queue vehicle audio");
        }
        outputThread=std::thread(&NativeVehicleAudio::driveOutput,this);
    }catch(...){flushing=true;AudioQueueDispose(queue,true);queue=nullptr;throw;}
}
NativeVehicleAudio::~NativeVehicleAudio(){
    flushing=true;
    {std::lock_guard<std::mutex> lock(outputMutex);stopOutputThread=true;}
    outputChanged.notify_all();outputThread.join();
    {std::lock_guard<std::mutex> lock(sceneMutex);}
    if(queue)AudioQueueDispose(queue,true);
}
void NativeVehicleAudio::refill(void* context,AudioQueueRef q,AudioQueueBufferRef buffer) {
    auto& self=*static_cast<NativeVehicleAudio*>(context);
    // Reset/Dispose return queued buffers through this same callback. The API
    // forbids enqueueing them during that flush; reset queues silence afterward.
    std::lock_guard<std::mutex> lock(self.sceneMutex);
    if(self.flushing)return;
    self.scene.render(static_cast<float*>(buffer->mAudioData),1024,44100);buffer->mAudioDataByteSize=1024*8;
    float rotationSamples[2048];self.rotationScene.render(rotationSamples,1024,44100);
    for(size_t i=0;i<2048;++i)static_cast<float*>(buffer->mAudioData)[i]+=rotationSamples[i];
    for(auto& [key,engine]:self.projectileEngines) {
        (void)key;engine.scene->render(rotationSamples,1024,44100);
        for(size_t i=0;i<2048;++i)static_cast<float*>(buffer->mAudioData)[i]+=rotationSamples[i];
    }
    if(self.carrier){
        self.carrier->render(rotationSamples,1024,44100);
        for(size_t i=0;i<2048;++i)static_cast<float*>(buffer->mAudioData)[i]+=rotationSamples[i];
    }
    self.imported.mix(static_cast<float*>(buffer->mAudioData),1024,44100);
    if(self.gameplay)self.gameplay->mix(static_cast<float*>(buffer->mAudioData),1024,44100);
    if(self.orderedObjects)self.orderedObjects->mix(static_cast<float*>(buffer->mAudioData),1024,44100);
    self.underwaterMix.mix(static_cast<float*>(buffer->mAudioData),1024,self.immersion.load(std::memory_order_relaxed));
    if(const float level=outputLevel;level!=1.f)for(size_t i=0;i<2048;++i)static_cast<float*>(buffer->mAudioData)[i]*=level;
    self.rendered+=1024;
    auto error=enqueueOutput(q,buffer);
    if(error!=noErr)self.callbackError=error;
}
void NativeVehicleAudio::driveOutput(){
    std::unique_lock lock(outputMutex);
    bool reportedUnavailable=false;
    for(;;){
        outputChanged.wait(lock,[&]{return stopOutputThread||(outputError==noErr&&wantOutput!=playing);});
        if(stopOutputThread)return;
        const bool start=wantOutput;
        changingOutput=true;
        lock.unlock();
        // A sleeping or switching output device can block AudioQueueStart for
        // seconds. The simulation and the mixer's refill thread must keep running.
        const auto result=start?AudioQueueStart(queue,nullptr):AudioQueuePause(queue);
        lock.lock();
        changingOutput=false;
        if(result==noErr){
            playing=start;
            reportedUnavailable=false;
        }else if(start&&result==kAudioQueueErr_CannotStart){
            if(!reportedUnavailable)std::clog<<"Gameplay audio output unavailable; waiting for Core Audio\n";
            reportedUnavailable=true;
            outputChanged.notify_all();
            outputChanged.wait_for(lock,std::chrono::seconds(1),[&]{return stopOutputThread||!wantOutput;});
        }else outputError=result;
        outputChanged.notify_all();
    }
}
void NativeVehicleAudio::enable(bool enabled) {
    std::lock_guard lock(outputMutex);
    if(outputError!=noErr)throw std::runtime_error("Cannot change gameplay audio playback ("+std::to_string(outputError)+")");
    if(wantOutput==enabled)return;
    wantOutput=enabled;outputChanged.notify_all();
}
void NativeVehicleAudio::setMenuMuted(bool muted) {
    // Continue mixing so one-shots expire and loops retain their live playheads.
    demand(AudioQueueSetParameter(queue,kAudioQueueParam_Volume,muted?0.f:1.f)==noErr,
        "Cannot change gameplay audio output gain");
}
float NativeVehicleAudio::outputGain() const {
    AudioQueueParameterValue value=0;
    demand(AudioQueueGetParameter(queue,kAudioQueueParam_Volume,&value)==noErr,
        "Cannot read gameplay audio output gain");
    return value;
}
void NativeVehicleAudio::reset(){
    enable(false);
    {
        std::unique_lock lock(outputMutex);
        outputChanged.wait(lock,[&]{return (!changingOutput&&!playing)||outputError!=noErr;});
        demand(outputError==noErr,"Cannot stop gameplay audio for reset");
    }
    flushing=true;
    // Let any callback already rendering/enqueueing finish before Reset. Do
    // not hold the mutex across the API call: Reset can call refill itself.
    {std::lock_guard<std::mutex> lock(sceneMutex);}
    auto error=AudioQueueReset(queue);
    demand(error==noErr,"Cannot reset vehicle audio");
    {std::lock_guard<std::mutex> lock(sceneMutex);underwaterMix={};immersion=0;engines.bindings.resize(initialEngines);rotations.bindings.resize(initialRotations);scene.truncate(initialEngines);rotationScene.truncate(initialRotations);scene.reset();rotationScene.reset();projectileEngines.clear();imported.reset();if(flags&&gameplay)flags->stop(*gameplay);if(gameplay)gameplay->reset();if(ambient)ambient->reset();if(sourceLog.is_open()){sourceLog<<"reset\n";sourceLog.flush();loggedSources.clear();}}
    for(auto buffer:buffers){std::fill_n(static_cast<float*>(buffer->mAudioData),2048,0.f);buffer->mAudioDataByteSize=1024*8;
        demand(enqueueOutput(queue,buffer)==noErr,"Cannot reset queued vehicle audio");}
    flushing=false;
}
void NativeVehicleAudio::update(float seconds,const JeepLiveWorld& world,M4 listener) {
    listener=turnedByHead(listener,headTurnNow().load(std::memory_order_relaxed)); // AirPods spatial audio (0.18.0)
    auto error=callbackError.load();
    if(error!=noErr)throw std::runtime_error("Vehicle audio output failed ("+std::to_string(error)+")");
    auto engineInputs=engines.inputs(world),rotationInputs=rotations.inputs(world);
    const auto projectileInputs=world.projectileEngineSounds();
    {std::lock_guard<std::mutex> lock(sceneMutex);
        if(imported.configured()){
            V3 velocity{};
            if(const auto driven=world.drivenModel())velocity=world.dynamics(*driven).body.linear.velocity;
            else if(const auto* soldier=world.localPlayerOwner().soldier())velocity=soldier->state().physics.velocity;
            imported.place(listener.columns[3].xyz,listener.columns[0].xyz,velocity);
        }
        scene.updateAudio(seconds,engineInputs,listener);rotationScene.updateAudio(seconds,rotationInputs,listener);
        if(carrier)carrier->updateAudio(seconds,std::vector<EngineSoundInput>(carrierEngines,carrierInput),listener);
        std::set<std::pair<uint64_t,size_t>> present;
        for(const auto& input:projectileInputs) {
            const auto key=std::make_pair(input.owner,input.node);present.insert(key);
            if(auto found=projectileEngines.find(key);found!=projectileEngines.end())
                found->second.scene->updateAudio(seconds,std::vector<EngineSoundInput>(found->second.scripts,input.input),listener);
        }
        for(auto it=projectileEngines.begin();it!=projectileEngines.end();)
            if(!present.count(it->first))it=projectileEngines.erase(it);else ++it;
        if(gameplay){
            if(ambient){ambient->frameVehicles(world,*gameplay);ambient->audio(seconds,world.environmentSoundEnabled(),*gameplay);}
            gameplay->update(seconds,listener,[&](uint64_t owner)->std::optional<BoundSoundSource>{
                if(auto pose=world.sonarSoundPose(owner))return BoundSoundSource{*pose,{}};
                return {};
            });
        }
        if(sourceLog.is_open())logSourceChanges(world);
    }
    enable(true);
}
void NativeVehicleAudio::updateRemote(float seconds,M4 listener,std::optional<bool> environmentEnabled){
    listener=turnedByHead(listener,headTurnNow().load(std::memory_order_relaxed));
    {
        std::lock_guard<std::mutex> lock(sceneMutex);
        if(gameplay){
            if(ambient)ambient->updateEnvironment(seconds,environmentEnabled,*gameplay);
            gameplay->update(seconds,listener);
        }
    }
    enable(true);
}
std::vector<SoundVoiceSnapshot> NativeVehicleAudio::audibleGameplaySources(){
    std::lock_guard<std::mutex> lock(sceneMutex);
    auto sources=gameplay?gameplay->audibleSources():std::vector<SoundVoiceSnapshot>{};
    auto extra=imported.audible();sources.insert(sources.end(),extra.begin(),extra.end());
    return sources;
}
void NativeVehicleAudio::sampleProjectileEngines(const JeepLiveWorld& world) {
    const auto inputs=world.projectileEngineSounds();
    std::lock_guard<std::mutex> lock(sceneMutex);if(!gameplay)return;
    std::set<std::pair<uint64_t,size_t>> present;
    for(const auto& input:inputs) {
        const auto key=std::make_pair(input.owner,input.node);present.insert(key);
        if(!projectileEngines.count(key)) {
            demand(input.definition,"Missing projectile engine sound definition");
            std::vector<std::shared_ptr<const VehicleSoundScript>> definitions;
            for(const auto& script:input.definition->soundScripts)
                definitions.push_back(std::make_shared<VehicleSoundScript>(VehicleSoundScript::fromPerformance(gameplay->definition().performances.at(script))));
            const auto count=definitions.size();
            projectileEngines.emplace(key,ProjectileEngine{std::make_unique<VehicleSoundScene>(std::move(definitions),soundRandom),count});
        }
        auto& engine=projectileEngines.at(key);
        engine.scene->sampleEngines(std::vector<EngineSoundInput>(engine.scripts,input.input));
    }
    for(auto it=projectileEngines.begin();it!=projectileEngines.end();)
        if(!present.count(it->first))it=projectileEngines.erase(it);else ++it;
}
void NativeVehicleAudio::configureCarrier(Vfs& assets,const VehicleModel& model){
    VehicleModels one;one.vehicles.push_back(model);one.vehicles.back().variantTrees.reset();GameplaySoundBank bank;
    const auto found=VehicleEngineSounds::load(assets,one,bank);auto scripts=found.definitions();
    std::lock_guard<std::mutex> lock(sceneMutex);carrier.reset();carrierEngines=scripts.size();
    if(carrierEngines)carrier=std::make_unique<VehicleSoundScene>(std::move(scripts),soundRandom);
}
void NativeVehicleAudio::sampleCarrier(const std::optional<M4>& pose,V3 velocity){
    std::lock_guard<std::mutex> lock(sceneMutex);if(!carrier)return;
    EngineSoundInput in;if(pose){in.running=true;in.rpm=.85f;in.position=pose->columns[3].xyz;in.velocity=velocity;in.pose=*pose;}
    carrierInput=in;carrier->sampleEngines(std::vector<EngineSoundInput>(carrierEngines,in));
}
std::vector<std::string> NativeVehicleAudio::addVehicle(Vfs& assets,const VehicleModel& model,size_t index) {
    VehicleModels one;one.vehicles.push_back(model);GameplaySoundBank bank;
    auto engine=VehicleEngineSounds::load(assets,one,bank);auto rotation=VehicleRotationSounds::load(assets,one,bank);
    // Match initial map admission: keep every resolved component and report
    // each unsupported script once, including for later spawner generations.
    std::vector<std::string> diagnostics;
    auto report=[&](auto& known,const auto& issues){
        for(const auto& issue:issues)if(std::find(known.begin(),known.end(),issue)==known.end()){
            known.push_back(issue);diagnostics.push_back(issue);
        }
    };
    report(engines.issues,engine.issues);report(rotations.issues,rotation.issues);
    // Keep data diagnostics separate from missing native functionality for
    // later spawner generations, just as on initial catalogue admission.
    auto retainNotes=[](auto& known,const auto& notes){for(const auto& note:notes)
        if(std::find(known.begin(),known.end(),note)==known.end())known.push_back(note);};
    retainNotes(engines.notes,engine.notes);retainNotes(rotations.notes,rotation.notes);
    std::lock_guard<std::mutex> lock(sceneMutex);
    imported.bind(index,model.name);
    for(auto& binding:engine.bindings){binding.model=index;scene.append(binding.script);engines.bindings.push_back(std::move(binding));}
    for(auto& binding:rotation.bindings){binding.model=index;rotationScene.append(binding.script);rotations.bindings.push_back(std::move(binding));}
    return diagnostics;
}
void NativeVehicleAudio::configureImported(Vfs& files,const VehicleModels& models){
    imported.load(files);
    for(size_t i=0;i<models.vehicles.size();++i)imported.bind(i,models.vehicles[i].name,true);
}
void NativeVehicleAudio::eagleHullSound(size_t model,unsigned slot,V3 position){
    std::lock_guard<std::mutex> lock(sceneMutex);
    imported.hullSound(model,slot,position);
}
void NativeVehicleAudio::sampleEngines(const JeepLiveWorld& world){
    auto engineInputs=engines.inputs(world),rotationInputs=rotations.inputs(world);
    std::lock_guard<std::mutex> lock(sceneMutex);scene.sampleEngines(engineInputs);rotationScene.sampleEngines(rotationInputs);
    imported.sample([&](size_t index,V3& position,V3& velocity)->std::optional<ce::VehicleSoundSample>{
        if(index>=world.modelCount()||world.modelRemoved(index))return {};
        const auto& live=world.dynamics(index);
        position=live.graph.nodes.front()->object.worldPosition();velocity=live.body.linear.velocity;
        const auto* body=dynamic_cast<const PassiveVehiclePhysics*>(&live);
        if(!body)return ce::VehicleSoundSample{};
        if(auto wheeled=body->importedWheelSound())return wheeled;
        if(auto rotorcraft=body->importedHelicopterSound())return rotorcraft;
        if(auto aircraft=body->importedAircraftSound())return aircraft;
        // Stationary CE hulls and airships can own collision/destruction bank sounds without a motor loop.
        return ce::VehicleSoundSample{};
    },uint64_t(world.frames())*91/75,soundRandom);
}
void NativeVehicleAudio::bindObjectSounds(std::shared_ptr<ObjectGameplaySound> sounds){
    std::lock_guard<std::mutex> lock(sceneMutex);orderedObjects=std::move(sounds);
}
void NativeVehicleAudio::reloadTeamSounds(Vfs& files,const ObjectSoundRuntimeDirectories& directories){
    GameplaySoundBank recordings;
    for(const std::string key:{"menu/menuradiosound.ssc","bf1942/game/gameplay.ssc","bf1942/game/ctf.ssc"}){
        {
            std::lock_guard<std::mutex> lock(sceneMutex);
            if(!gameplay||!gameplay->definition().performances.count(key))continue;
        }
        // Read and decode away from the Core Audio render lock.
        GameplaySoundPerformance source;
        recordings.parseObjectTemplate(files,key,source,&directories);
        auto loaded=recordings.instantiate(files,source);
        std::lock_guard<std::mutex> lock(sceneMutex);
        if(gameplay)gameplay->replacePerformance(key,std::move(loaded));
    }
}
void NativeVehicleAudio::configureGameplay(GameplaySoundBank bank,const AnimationRandom& random){
    auto configured=std::make_unique<GameplaySoundScene>(std::move(bank),random);
    std::lock_guard<std::mutex> lock(sceneMutex);gameplay=std::move(configured);
}
void NativeVehicleAudio::configureAmbient(AmbientSoundCatalog catalog,const Scene& scene){std::lock_guard<std::mutex> lock(sceneMutex);ambient=std::make_unique<AmbientSoundState>(std::move(catalog),scene);}
void NativeVehicleAudio::configureFlags(ConquestFlagSoundCatalog catalog){std::lock_guard<std::mutex> lock(sceneMutex);if(flags&&gameplay)flags->stop(*gameplay);flags=std::make_unique<ConquestFlagSounds>(std::move(catalog));}
void NativeVehicleAudio::initializeFlags(){std::lock_guard<std::mutex> lock(sceneMutex);if(flags&&gameplay)flags->initialize(*gameplay);}
void NativeVehicleAudio::updateAmbientFrame(V3 camera){std::lock_guard<std::mutex> lock(sceneMutex);if(ambient&&gameplay)ambient->frame(camera,*gameplay);}
void NativeVehicleAudio::sampleScenerySounds(const SceneAnimation& animation){std::lock_guard<std::mutex> lock(sceneMutex);if(ambient&&gameplay)ambient->sampleRotations(animation,*gameplay);}
void NativeVehicleAudio::enableSourceDiagnostics(const std::string& path){
    std::lock_guard<std::mutex> lock(sceneMutex);sourceLog.close();sourceLog.clear();loggedSources.clear();sourceLog.open(path,std::ios::out|std::ios::trunc);
    demand(bool(sourceLog),"Cannot create audio source diagnostic log");sourceLog<<"native_audio_sources v1: active buffers with positive output gain; not recording-content classification\n";sourceLog.flush();
}
void NativeVehicleAudio::logSourceChanges(const JeepLiveWorld& world){
    std::map<std::string,std::string> current;
    auto add=[&](const std::string& kind,const SoundVoiceSnapshot& v,const std::string& source,const std::string& context=std::string{}){std::ostringstream key,details;
        key<<kind<<':'<<v.owner<<':'<<v.instance<<':'<<v.patch<<':'<<v.layer<<':'<<source;
        details<<"kind="<<kind<<" owner="<<v.owner<<" binding="<<v.instance<<" patch="<<v.patch<<" layer="<<v.layer<<" performance="<<std::quoted(source)<<" recording="<<std::quoted(v.recording)<<" context="<<std::quoted(context)<<" loop="<<v.loop<<" left="<<v.left<<" right="<<v.right<<" pitch="<<v.pitch;
        current.emplace(key.str(),details.str());};
    for(const auto& v:scene.audibleSources()){const auto& b=engines.bindings.at(v.instance);const auto& model=world.dynamics(b.model).graph.model;add("engine",v,b.performance,"model="+model.name+" node="+model.nodes.at(b.node).name);}
    for(const auto& v:rotationScene.audibleSources()){const auto& b=rotations.bindings.at(v.instance);const auto& model=world.dynamics(b.model).graph.model;add("rotation",v,b.performance,"model="+model.name+" node="+model.nodes.at(b.node).name);}
    for(const auto& v:imported.audible())add("imported_engine",v,v.recording,v.performance);
    if(gameplay)for(const auto& v:gameplay->audibleSources())add("gameplay",v,v.performance);
    for(const auto& [key,engine]:projectileEngines)for(auto v:engine.scene->audibleSources()){v.owner=key.first;add("projectile_engine",v,"node="+std::to_string(key.second));}
    bool changed=false;for(const auto& [key,details]:current)if(!loggedSources.count(key)){sourceLog<<"frame="<<world.frames()<<" start "<<details<<'\n';changed=true;}
    for(const auto& [key,details]:loggedSources)if(!current.count(key)){sourceLog<<"frame="<<world.frames()<<" stop "<<details<<'\n';changed=true;}
    loggedSources=std::move(current);if(changed)sourceLog.flush();
}
void NativeVehicleAudio::sound(const GameplaySoundEvent& event){std::lock_guard<std::mutex> lock(sceneMutex);if(gameplay)gameplay->event(event);}
void NativeVehicleAudio::soundModifiers(uint64_t owner,float engine,float external1){std::lock_guard<std::mutex> lock(sceneMutex);if(gameplay){gameplay->modifier0(owner,engine);gameplay->modifier1(owner,external1);}}
void NativeVehicleAudio::stopGameplaySounds(uint64_t owner){std::lock_guard<std::mutex> lock(sceneMutex);if(gameplay)gameplay->remove(owner);}
void NativeVehicleAudio::moveSounds(uint64_t owner,V3 position){std::lock_guard<std::mutex> lock(sceneMutex);if(gameplay)gameplay->move(owner,position);}
void NativeVehicleAudio::moveSounds(uint64_t owner,M4 pose){std::lock_guard<std::mutex> lock(sceneMutex);if(gameplay)gameplay->move(owner,pose);}
}
