// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ce_vehicle_sound_state.hpp"
#include "vehicle_audio.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace bf::ce {
// Source data is generated from the owner's local CE installation at import.
class VehicleAudio {
    struct Recording {
        std::string path;
        float volume=0,reach=0;
        unsigned flags=0;
        std::shared_ptr<const SoundSample> sample;
    };
    struct Profile {
        unsigned delay=0;
        std::map<unsigned,Recording> slots;
    };
    struct Channel {
        const Recording* recording=nullptr;
        double cursor=0;
        uint32_t frequency=0;
        float left=0,right=0;
    };
    struct Emitter {
        const Profile* profile=nullptr;
        VehicleIgnition ignition;
        VehicleSoundSample state;
        simd::float3 position{},velocity{};
        std::vector<Channel> channels;
    };
    std::map<std::string,Profile> profiles;
    std::map<size_t,Emitter> emitters;
    std::map<size_t,std::string> initial;
    static float directSoundGain(int hundredthsOfDb) {
        return hundredthsOfDb<=-10000?0.f:float(std::pow(10.,double(hundredthsOfDb)/2000.));
    }
public:
    void load(Vfs& v) {
        const auto path=v.levelPrefix()+"/openbf42/cevehicleaudio.con";
        if(!v.contains(path))return;
        std::istringstream file(v.text(path));
        std::map<std::string,std::shared_ptr<const SoundSample>> cache;
        std::string line;Profile* profile=nullptr;
        while(std::getline(file,line)){
            std::istringstream row(line);std::string kind;row>>kind;
            if(kind=="controller"){
                std::string name;unsigned delay;
                demand(bool(row>>name>>delay)&&delay<=65535,"Malformed CE vehicle ignition");
                auto result=profiles.try_emplace(canonical(name));
                demand(result.second,"Duplicate CE audio controller");
                profile=&result.first->second;profile->delay=delay;
            }else{
                unsigned slot;Recording r;
                demand(kind=="recording"&&profile&&bool(row>>slot>>r.volume>>r.reach>>r.flags>>r.path)
                       &&slot<15&&r.volume>0&&r.volume<=1&&std::isfinite(r.reach)&&r.reach>0,"Malformed CE vehicle recording");
                auto path=v.levelPrefix()+"/"+r.path;
                auto& sample=cache[path];
                if(!sample)sample=std::make_shared<SoundSample>(SoundSample::decode(v.read(path)));
                r.sample=sample;
                demand(profile->slots.emplace(slot,std::move(r)).second,"Duplicate CE vehicle sound slot");
            }
        }
    }
    bool configured() const {return !profiles.empty();}
    void bind(size_t model,const std::string& name,bool initialModel=false) {
        if(profiles.empty())return;
        auto profile=profiles.find(canonical(name));
        if(profile!=profiles.end()){
            emitters[model].profile=&profile->second;
            if(initialModel)initial[model]=name;
        }
    }
    template<class Sample> void sample(Sample read) {
        for(auto it=emitters.begin();it!=emitters.end();){
            auto& emitter=it->second;
            const auto input=read(it->first,emitter.position,emitter.velocity);
            if(!input){it=emitters.erase(it);continue;}
            emitter.state=*input;
            auto play=[&](unsigned slot){
                auto r=emitter.profile->slots.find(slot);if(r==emitter.profile->slots.end())return;
                auto& channels=emitter.channels;
                if((r->second.flags&1)&&std::any_of(channels.begin(),channels.end(),[&](const Channel& c){return c.recording==&r->second;}))return;
                channels.push_back({&r->second,0,r->second.sample->rate,0,0});
            };
            auto stop=[&](unsigned slot){
                auto item=emitter.profile->slots.find(slot);if(item==emitter.profile->slots.end())return;
                auto& channels=emitter.channels;
                channels.erase(std::remove_if(channels.begin(),channels.end(),[&](const Channel& c){return c.recording==&item->second;}),channels.end());
            };
            emitter.ignition.sample(*input,emitter.profile->delay,play,stop);
            if(emitter.profile->slots.count(13)){
                // 44bbc0 compares squared speed in CE units per tick to 5.
                constexpr float velocityUnit=3.64f;
                if(!emitter.ignition.engineRunning()&&simd_length_squared(emitter.velocity)>5.f*velocityUnit*velocityUnit)
                    play(13);
                else stop(13);
            }
            ++it;
        }
    }
    void place(simd::float3 listener,simd::float3 right,simd::float3 listenerVelocity){
        // CE 0x484640, 0x484900, 0x484a60. World units are now metres.
        for(auto& [id,e]:emitters){
            if(e.channels.empty())continue;
            auto delta=e.position-listener;
            const float distance=simd_length(delta);
            const simd::float3 direction=distance>0?delta/distance:simd::float3{};
            const float pan=std::clamp(.5f*simd_dot(direction,right),-.499f,.499f);
            const float farGain=directSoundGain(int(1000.*std::log2(1.-std::abs(pan))));
            // (36.4 / 6000) per CE velocity unit, ten CE units per metre.
            const float radial=std::clamp(simd_dot(listenerVelocity-e.velocity,direction)/600.f,-1.f,1.f);
            for(auto& channel:e.channels){
                const auto& r=*channel.recording;
                const float remaining=std::max(0.f,1-distance/(800.f*r.reach));
                const float volume=std::min(1.f,r.volume*remaining*remaining);
                const float gain=volume<=.001f?0.f:directSoundGain(int(1000.*std::log2(volume)));
                channel.left=gain*(pan>0?farGain:1.f);channel.right=gain*(pan<0?farGain:1.f);
                const float motor=(r.flags&4)?float(1.+.75*std::abs(e.state.drive+e.state.speedContribution)):1.f;
                channel.frequency=std::clamp(uint32_t((1+radial)*r.sample->rate*motor),2000u,100000u);
            }
        }
    }
    void mix(float* output,size_t frames,uint32_t rate) {
        for(auto& [id,e]:emitters){
            for(auto it=e.channels.begin();it!=e.channels.end();){
                auto& c=*it;const auto& r=*c.recording;const auto& s=*r.sample;
                const bool loop=r.flags&1;size_t n=0;
                for(;n<frames;++n){
                    if(c.cursor>=s.mono.size()){
                        if(!loop)break;
                        c.cursor=std::fmod(c.cursor,double(s.mono.size()));
                    }
                    size_t a=size_t(c.cursor),b=a+1;
                    if(b==s.mono.size())b=loop?0:a;
                    float fraction=float(c.cursor-double(a));
                    auto interpolate=[&](const auto& channel){return std::fma(fraction,channel[b]-channel[a],channel[a]);};
                    output[2*n]+=interpolate(s.mono)*c.left;
                    output[2*n+1]+=interpolate(s.right.empty()?s.mono:s.right)*c.right;
                    c.cursor+=double(c.frequency)/rate;
                }
                if(!loop&&c.cursor>=s.mono.size())it=e.channels.erase(it);else ++it;
            }
        }
    }
    std::vector<SoundVoiceSnapshot> audible() const {
        std::vector<SoundVoiceSnapshot> result;
        for(const auto& [id,e]:emitters)for(const auto& c:e.channels)if(c.left>0||c.right>0){
            const auto& r=*c.recording;
            result.push_back({id,0,0,0,"ce/vehicle",r.path,c.left,c.right,float(c.frequency)/r.sample->rate,c.cursor,bool(r.flags&1)});
        }
        return result;
    }
    void reset(){emitters.clear();for(const auto& [id,name]:initial)bind(id,name);}
};
}
