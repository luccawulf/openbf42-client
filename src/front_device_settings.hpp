// SPDX-License-Identifier: GPL-3.0-or-later
// The original menu's Sound and Video pages. Only what this client can really
// change is adjustable; the rest shows its value and stays dimmed.
#pragma once
#include <algorithm>
#include <cmath>
#include <map>
#include <string>

namespace bf {
class FrontDeviceSettings {
    struct Value {float value,minimum,maximum;bool adjustable;};
    std::map<std::string,Value> values_{initial()};
    static std::map<std::string,Value> initial(){
        return {
            {"Options/Sound/MasterVolume",{100,0,100,true}},{"Options/Sound/MusicVolume",{100,0,100,true}},
            {"Options/Sound/MusicOnOff",{1,0,1,true}},{"Options/Sound/DisableSound",{0,0,1,true}},
            {"Options/Sound/Quality",{3,1,3,false}},{"Options/Sound/SoundDetail",{3,1,3,false}},
            {"Options/Video/GraphicsQuality",{3,1,3,true}},{"Options/Video/EffectsQuality",{3,1,3,false}},
            {"Options/Video/DetailTexture",{5,1,5,false}},{"Options/Video/Viewdistance",{100,50,100,false}},
            {"Options/Video/EnvironmentMapping",{1,0,1,false}},{"Options/Video/Lightmaps",{1,0,1,true}},
            {"Options/Video/Shadows",{1,0,1,true}},{"Options/Video/RenderWhenSpawnMenu",{1,0,1,false}}};
    }
    float at(const char* name)const{return values_.at(name).value;}
public:
    static bool adjustable(const std::string& name){
        static const auto values=initial();const auto found=values.find(name);return found!=values.end()&&found->second.adjustable;
    }
    bool set(const std::string& name,float value){
        const auto found=values_.find(name);if(found==values_.end()||!found->second.adjustable)return false;
        auto& entry=found->second;entry.value=std::isfinite(value)?std::clamp(std::round(value),entry.minimum,entry.maximum):entry.minimum;return true;
    }
    template<class View> void bind(View& view)const{for(const auto& [name,entry]:values_)view.numbers[name]=entry.value;}
    template<class Visit> void saved(Visit visit)const{for(const auto& [name,entry]:values_)if(entry.adjustable)visit(name,entry.value);}
    float effectsGain()const{return at("Options/Sound/DisableSound")!=0?0:at("Options/Sound/MasterVolume")/100;}
    float musicGain()const{return at("Options/Sound/MusicOnOff")==0?0:effectsGain()*at("Options/Sound/MusicVolume")/100;}
    // World sounds are already mixed at the original default of 75 percent.
    static constexpr float mixed=.75f;
    float worldGain()const{return effectsGain()/mixed;}
    // Until the player changes something, the sliders show what is heard now.
    void startFrom(float music){
        set("Options/Sound/MasterVolume",100*mixed);set("Options/Sound/MusicOnOff",music>0);
        set("Options/Sound/MusicVolume",music>0?100*music/mixed:100);
    }
    bool lightmaps()const{return at("Options/Video/Lightmaps")!=0;}
    bool shadows()const{return at("Options/Video/Shadows")!=0;}
    int graphicsQuality()const{return int(at("Options/Video/GraphicsQuality"));}
};
}
