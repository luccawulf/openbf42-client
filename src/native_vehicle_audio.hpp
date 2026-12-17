// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_audio.hpp"
#include "ce_vehicle_audio.hpp"
#include "underwater_audio.hpp"
#include "gameplay_audio.hpp"
#include "object_gameplay_sound.hpp"
#include "ambient_audio.hpp"
#include "conquest_object.hpp"
#include "vehicle_engine_audio.hpp"
#include "vehicle_rotation_audio.hpp"
#include "jeep_live.hpp"
#include <AudioToolbox/AudioToolbox.h>
#include <atomic>
#include <condition_variable>
#include <thread>
#include <mutex>
#include <fstream>
namespace bf {
// Core Audio refills on its internal thread, independently of expensive world
// or drawing frames. Scene mutation/rendering is serialized; callbacks never
// read the world or invoke the simulation's random source.
class NativeVehicleAudio {
    AudioQueueRef queue=nullptr;
    AudioQueueBufferRef buffers[3]={};
    VehicleEngineSounds engines;
    VehicleRotationSounds rotations;
    ce::VehicleAudio imported;
    size_t initialEngines=0,initialRotations=0;
    VehicleSoundScene scene;
    VehicleSoundScene rotationScene;
    std::unique_ptr<GameplaySoundScene> gameplay;
    std::shared_ptr<ObjectGameplaySound> orderedObjects;
    std::unique_ptr<AmbientSoundState> ambient;
    std::unique_ptr<ConquestFlagSounds> flags;
    std::ofstream sourceLog;
    std::map<std::string,std::string> loggedSources;
    void logSourceChanges(const JeepLiveWorld&);
    struct ProjectileEngine {
        std::unique_ptr<VehicleSoundScene> scene;
        size_t scripts=0;
    };
    std::map<std::pair<uint64_t,size_t>,ProjectileEngine> projectileEngines;
    std::unique_ptr<VehicleSoundScene> carrier;EngineSoundInput carrierInput; size_t carrierEngines=0; // Battle Royale's plane, which is no vehicle of the world
    AnimationRandom soundRandom;
    std::mutex sceneMutex;
    std::mutex outputMutex;
    std::condition_variable outputChanged;
    std::thread outputThread;
    bool wantOutput=false,playing=false,changingOutput=false,stopOutputThread=false;
    OSStatus outputError=noErr;
    void driveOutput();
    std::atomic<bool> flushing{false};
    std::atomic<OSStatus> callbackError{noErr};
    UnderwaterAudio underwaterMix;
    std::atomic<float> immersion{0};
    std::atomic<size_t> rendered{0};
    static void refill(void*,AudioQueueRef,AudioQueueBufferRef);
public:
    NativeVehicleAudio(VehicleEngineSounds,const AnimationRandom&,VehicleRotationSounds={});
    ~NativeVehicleAudio();
    NativeVehicleAudio(const NativeVehicleAudio&)=delete;
    void update(float,const JeepLiveWorld&,M4 listener);
    void updateRemote(float seconds,M4 listener,std::optional<bool> environmentEnabled);
    std::vector<SoundVoiceSnapshot> audibleGameplaySources();
    void configureImported(Vfs&,const VehicleModels&);
    void sampleEngines(const JeepLiveWorld&);
    void eagleHullSound(size_t,unsigned,V3);
    std::vector<std::string> addVehicle(Vfs&,const VehicleModel&,size_t modelIndex);
    void sampleProjectileEngines(const JeepLiveWorld&);
    void configureCarrier(Vfs&,const VehicleModel&);
    void sampleCarrier(const std::optional<M4>& pose,V3 velocity);
    void bindObjectSounds(std::shared_ptr<ObjectGameplaySound>);
    void configureGameplay(GameplaySoundBank,const AnimationRandom&);
    void reloadTeamSounds(Vfs&,const ObjectSoundRuntimeDirectories&);
    void configureAmbient(AmbientSoundCatalog,const Scene&);
    void configureFlags(ConquestFlagSoundCatalog);
    void initializeFlags();
    void updateAmbientFrame(V3 objectManagerCamera);
    void sampleScenerySounds(const SceneAnimation&);
    void sound(const GameplaySoundEvent&);
    void stopGameplaySounds(uint64_t owner);
    void soundModifiers(uint64_t owner,float engine,float external1);
    void moveSounds(uint64_t owner,V3 position);
    void moveSounds(uint64_t owner,M4 pose);
    void enable(bool);
    static void setOutputLevel(float level); // every instance, at once; above 1 is louder than the original default
    static float outputLevelNow();           // the level set, for sounds played outside the game's mix (the weather's)
    void setImmersion(float amount){immersion.store(amount,std::memory_order_relaxed);}
    void setMenuMuted(bool);
    float outputGain() const;
    // Optional local diagnostic; writes only source activation/removal changes.
    void enableSourceDiagnostics(const std::string& path);
    void reset();
    size_t renderedFrames() const{return rendered.load();}
};
}
