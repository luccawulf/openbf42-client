// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#import "../ios/platform.h"
#else
#import <AppKit/NSSound.h>
#endif
#include "audio_test_output.hpp"
#include "mod_extension.hpp"
#include <optional>

namespace bf {
// Playback is attached to the occupied vehicle. AppKit plays the WAV at
// its recorded sample rate and has no listener or emitter velocity input.
class VehicleMusicPlayer {
    NSSound* sound=nil;
    std::optional<size_t> vehicle,selected;
    bool listOpen=false;
    float gain=1;
public:
    ~VehicleMusicPlayer(){[sound stop];}
    void stop(){
        [sound stop];sound=nil;selected.reset();listOpen=false;
    }
    void updateVehicle(std::optional<size_t> current){
        if(current!=vehicle){stop();vehicle=current;}
        else if(sound&&!sound.playing){sound=nil;selected.reset();}
    }
    void pauseForReplay(bool paused){
        if(!sound)return;
        if(paused)[sound pause];else [sound resume];
    }
    bool available() const{return vehicle.has_value();}
    bool visible() const{return listOpen;}
    void toggle(){listOpen=vehicle&&!listOpen;}
    void close(){listOpen=false;}
    void setGain(float volume){gain=silentTestAudio()?0:volume;sound.volume=gain;}
    std::optional<size_t> track() const{return selected;}
    double playbackTime() const{return sound.currentTime;}
    bool play(size_t index,const std::vector<ModMusicTrack>& tracks){
        if(!vehicle||index>=tracks.size())return false;
        const auto& file=tracks[index].file;
        NSURL* url=[NSURL fileURLWithFileSystemRepresentation:file.c_str() isDirectory:NO relativeToURL:nil];
        NSSound* next=[[NSSound alloc] initWithContentsOfURL:url byReference:YES];
        if(!next)return false;
        next.volume=gain;
        if(![next play])return false;
        [sound stop];sound=next;selected=index;listOpen=false;
        return true;
    }
};
}
