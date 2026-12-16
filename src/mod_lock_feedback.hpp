// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gameplay_audio.hpp"
#include "mod_extension.hpp"
#include "vehicle_projectile_world.hpp"
#include <optional>
namespace bf {
// The hosted simulation owns the selected target and acquisition clock. This
// component only presents those snapshots to a local player.
class ModLockFeedback {
    std::map<std::string,std::string> cues;
    std::string playing;
    bool warningPlaying=false;
    std::optional<uint32_t> target;
public:
    static constexpr uint64_t soundOwner=0x63a4000000000000ULL;

    void configure(ModExtensionRuntime* mod,Vfs& assets,GameplaySoundBank& bank){
        if(!mod||!mod->handles("weaponLockCues"))return;
        for(const auto& command:mod->dispatch("weaponLockCues",{})){
            const auto op=command.strings.find("op"),state=command.strings.find("state"),path=command.strings.find("sample");
            const auto gain=command.numbers.find("volume");
            if(op==command.strings.end()||op->second!="loop"||state==command.strings.end()||
               (state->second!="acquiring"&&state->second!="acquired"&&state->second!="lowAltitude")||path==command.strings.end()||
               gain==command.numbers.end()||gain->second<=0||gain->second>1||cues.count(state->second))continue;
            const auto sample=canonical(path->second);
            if(sample.rfind("sound/",0)!=0||sample.find("..")!=std::string::npos||
               std::filesystem::path(sample).extension()!=".wav"||!assets.contains(sample))continue;
            GameplaySoundLayer layer;layer.sound.path=sample;layer.sound.spatial=false;
            layer.sound.loop=true;layer.sound.doppler=false;layer.sound.volume=float(gain->second);
            GameplaySoundPatch patch;patch.layers.push_back(std::move(layer));
            GameplaySoundPerformance declaration;declaration.patches.push_back(std::move(patch));
            try{
                auto loaded=bank.instantiate(assets,declaration);
                if(loaded.patches.empty())continue;
                auto name="openbf42/weaponlock/"+canonical(state->second);
                if(bank.performances.emplace(name,std::move(loaded)).second)cues.emplace(state->second,std::move(name));
            }catch(const std::exception& err){
                bank.issues.push_back("Optional HUD recording "+sample+": "+err.what());
            }
        }
    }
    void reset(){playing.clear();target.reset();warningPlaying=false;}
    template<class Play>
    void altitudeWarning(bool active,Play&& play){
        const auto cue=cues.find("lowAltitude");
        if(cue==cues.end()||active==warningPlaying)return;
        GameplaySoundEvent event;event.owner=soundOwner+1;event.attachToListener=true;
        event.performance=cue->second;event.stop=!active;play(event);warningPlaying=active;
    }

    template<class Play>
    void present(const ModWeaponLock& lock,bool visible,Play&& play){
        if(cues.empty())return;
        const auto wanted=visible&&lock.equipped&&lock.targetId?
            cues.find(lock.acquired?"acquired":"acquiring"):cues.end();
        const auto identity=wanted==cues.end()?std::optional<uint32_t>{}:lock.targetId;
        static const std::string silence;
        const auto& next=wanted==cues.end()?silence:wanted->second;
        if(playing==next&&target==identity)return;
        GameplaySoundEvent event;event.owner=soundOwner;event.attachToListener=true;
        if(!playing.empty()){event.performance=playing;event.stop=true;play(event);}
        if(!next.empty()){event.performance=next;event.stop=false;play(event);}
        playing=next;target=identity;
    }
};

inline void writeModLockHud(const ModWeaponLock& lock,ModExtensionEvent& event){
    event.numbers["lockEquipped"]=lock.equipped?1:0;
    event.numbers["lockCandidate"]=lock.targetId.has_value()?1:0;
    event.numbers["lockProgress"]=lock.progress;
    event.numbers["lockAcquired"]=lock.acquired?1:0;
}
}
