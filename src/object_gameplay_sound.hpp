// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gameplay_audio.hpp"
#include "ambient_audio.hpp"
#include "object_construction_tail.hpp"
#include "object_graph.hpp"
#include "object_sound_language.hpp"
#include <mutex>

namespace bf {
// Native projection of SoundObject and Performance onto the existing PCM mixer.
// The simulation thread owns object bindings and SSC loading. The output thread
// only mixes prepared PCM under the scene lock and never dereferences ObjectNodes.
class ObjectGameplaySound : public std::enable_shared_from_this<ObjectGameplaySound> {
    struct Slot {uint64_t id;std::string key;};
    struct Object {
        std::shared_ptr<ObjectGameplaySound> system;
        std::vector<std::optional<Slot>> performances;
        ObjectNode* bound=nullptr;
        float modifier0=0,modifier1=0;
        void release(){
            std::lock_guard<std::mutex> lock(system->sceneMutex);
            for(const auto& slot:performances)if(slot){
                system->bindings.erase(slot->id);
                system->scene.erasePerformance(slot->key,slot->id);
            }
            performances.clear();bound=nullptr;
        }
        ~Object(){release();}
    };
    std::shared_ptr<Vfs> files;
    GameplaySoundBank recordings;
    GameplaySoundScene scene;
    struct Binding {ObjectNode* owner;size_t slot;std::shared_ptr<const AreaSoundDefinition> area;};
    std::map<uint64_t,Binding> bindings;
    std::mutex sceneMutex;
    uint64_t nextId=0;
public:
    ObjectSoundRuntimeDirectories directories;
    std::string voiceLanguage;
    ObjectGameplaySound(std::shared_ptr<Vfs> source,const AnimationRandom& random):
        files(std::move(source)),scene({},random){demand(bool(files),"SoundObject needs level resources");}

    ObjectSoundScriptServices scripts(std::function<bool()> disabled,std::function<std::string()> directory){
        return {std::move(disabled),[]{return std::make_shared<GameplaySoundPerformance>();},std::move(directory),
            [self=shared_from_this()](const std::string& path,GameplaySoundPerformance& performance){
                return self->recordings.parseObjectTemplate(*self->files,path,performance,&self->directories);
            }};
    }
    std::shared_ptr<ObjectConstructionSoundObject> create(){
        auto object=std::make_shared<Object>();object->system=shared_from_this();
        auto api=std::make_shared<ObjectConstructionSoundObject>();
        api->release=[object]{object->release();};
        api->addPerformance=[object](const ObjectSoundPerformance& definition){
            auto& self=*object->system;
            auto& slot=object->performances.emplace_back();
            if(!definition)return;
            auto loaded=self.recordings.instantiate(*self.files,*definition);
            if(loaded.patches.empty())return;
            auto id=++self.nextId;
            Slot entry{id,std::to_string(id)};
            std::lock_guard<std::mutex> lock(self.sceneMutex);
            self.scene.installPerformance(entry.key,std::move(loaded));
            slot=std::move(entry);
        };
        api->setObject=[object](ObjectNode& owner){
            object->bound=&owner;
            for(size_t i=0;i<object->performances.size();++i)if(const auto& slot=object->performances[i])
                object->system->bindings[slot->id]={&owner,i,{}};
        };
        api->bindArea=[object](std::shared_ptr<const AreaSoundDefinition> area){
            for(const auto& slot:object->performances)if(slot)
                object->system->bindings.at(slot->id).area=area;
        };
        auto playback=[object](bool stop){
            demand(object->bound,"SoundObject play needs an attached object");
            auto& self=*object->system;
            std::lock_guard<std::mutex> lock(self.sceneMutex);
            for(const auto& slot:object->performances)if(slot){
                GameplaySoundEvent event;
                event.owner=slot->id;event.performance=slot->key;event.stop=stop;
                event.controls.engine=object->modifier0;event.controls.external1=object->modifier1;
                event.pose=object->bound->worldTransform();event.position=event.pose->columns[3].xyz;
                self.scene.event(event);
            }
        };
        auto performance=[object](unsigned index,bool stop,std::optional<unsigned> patch){
            if(!object->bound||index>=object->performances.size()||!object->performances[index])return false;
            const auto& slot=*object->performances[index];auto& self=*object->system;
            GameplaySoundEvent event;event.owner=slot.id;event.performance=slot.key;event.stop=stop;
            event.controls.engine=object->modifier0;event.controls.external1=object->modifier1;
            if(patch)event.patches={*patch};
            event.pose=object->bound->worldTransform();event.position=event.pose->columns[3].xyz;
            std::lock_guard<std::mutex> lock(self.sceneMutex);self.scene.event(event);return true;
        };
        api->playPerformance=[performance](unsigned slot,bool stop){return performance(slot,stop,{});};
        api->playPatch=[performance](unsigned slot,unsigned patch){return performance(slot,false,patch);};
        api->stopPatch=[performance](unsigned slot,unsigned patch){return performance(slot,true,patch);};
        api->play=[playback]{playback(false);};
        api->stop=[playback]{playback(true);};
        api->sampleEngine=[object](const EngineSoundInput& input){
            std::lock_guard<std::mutex> lock(object->system->sceneMutex);
            for(const auto& slot:object->performances)if(slot)
                object->system->scene.sampleEngine(slot->id,slot->key,input);
        };
        api->setModifier=[object](unsigned channel,float value){
            demand(channel<2,"Unsupported object sound modifier");
            std::lock_guard<std::mutex> lock(object->system->sceneMutex);
            (channel==0?object->modifier0:object->modifier1)=value;
            for(const auto& slot:object->performances)if(slot){
                if(channel==0)object->system->scene.modifier0(slot->id,value);
                else object->system->scene.modifier1(slot->id,value);
            }
        };
        return api;
    }
    void update(float seconds,const M4& listener,std::optional<V3> managerCamera={},
        const std::function<V3(ObjectNode&)>& rootVelocity={},
        const std::function<M4(ObjectNode&)>& displayPose={}){
        std::lock_guard<std::mutex> lock(sceneMutex);
        for(const auto& [id,binding]:bindings){
            if(!binding.area||!managerCamera)continue;
            const auto sample=originalAreaSoundSample(*binding.area,binding.owner->worldPosition(),*managerCamera);
            if(sample.action==AreaSoundSample::Action::Unchanged)continue;
            GameplaySoundEvent event;
            event.owner=id;event.performance=std::to_string(id);event.pose=sample.pose;
            event.position=sample.pose.columns[3].xyz;event.stop=sample.action==AreaSoundSample::Action::Stop;
            scene.event(event);
        }
        scene.update(seconds,listener,[&](uint64_t id)->std::optional<BoundSoundSource>{
            const auto binding=bindings.find(id);
            if(binding==bindings.end()||binding->second.area)return {};
            auto& object=*binding->second.owner;
            return BoundSoundSource{displayPose?displayPose(object):object.worldTransform(),rootVelocity?std::optional<V3>(rootVelocity(object.root())):std::nullopt};
        });
    }
    std::vector<SoundVoiceSnapshot> audibleSources(const ObjectNode& owner,size_t slot){
        std::lock_guard<std::mutex> lock(sceneMutex);
        auto sources=scene.audibleSources();
        sources.erase(std::remove_if(sources.begin(),sources.end(),[&](const auto& source){
            auto binding=bindings.find(source.owner);
            return binding==bindings.end()||binding->second.owner!=&owner||binding->second.slot!=slot;
        }),sources.end());
        return sources;
    }
    void mix(float* samples,size_t frames,uint32_t rate){
        std::lock_guard<std::mutex> lock(sceneMutex);
        scene.mix(samples,frames,rate);
    }
};
}
