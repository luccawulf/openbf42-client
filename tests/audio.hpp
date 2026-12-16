// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_audio.hpp"
#include "underwater_audio.hpp"
static void audioTests(const std::function<void(const char*,const std::function<void()>&)>& test) {
    using namespace bf;
    test("Underwater mix rolls off high frequencies and returns to dry stereo",[]{
        UnderwaterAudio filter;
        std::array<float,2048> pcm,dry;
        double low=0,high=0;
        for(int block=0;block<40;++block){
            for(size_t i=0;i<1024;++i){
                const auto t=(block*1024+i)/44100.;
                pcm[2*i]=std::sin(6.2831853*200*t);pcm[2*i+1]=std::sin(6.2831853*6000*t);
            }
            dry=pcm;filter.mix(pcm.data(),1024,1);
            if(block==39)for(size_t i=0;i<1024;++i){low+=pcm[2*i]*pcm[2*i];high+=pcm[2*i+1]*pcm[2*i+1];}
        }
        check(low>512*.45&&high<512*.025);
        for(int i=0;i<40;++i){pcm=dry;filter.mix(pcm.data(),1024,0);}
        check(pcm==dry&&filter.wet==0);
    });
    test("Sound linear envelope uses source plus authored intercept",[]{
        SoundEnvelope e;e.linear=true;e.parameters={.45f,.55f};SoundControls c;c.engine=.6f;
        check(e.value(c)==std::fma(.55f,.6f,.45f));
        e.source=SoundEnvelope::Source::Speed;e.parameters={.4f,.01f};c.speed=20;check(std::abs(e.value(c)-.6f)<1e-7f);
    });
    test("Sound ramp retains saturation, negative extent and equality step",[]{
        SoundEnvelope e;e.source=SoundEnvelope::Source::Time;e.parameters={.2f,.8f,0,1};SoundControls c;c.time=.1f;check(e.value(c)==0);
        c.time=.8f;check(e.value(c)==1);c.time=.5f;check(std::fabs(e.value(c)-.5f)<1e-7f);
        e.source=SoundEnvelope::Source::Release;e.parameters={0,.2f,1,-1};c.release=-1;check(e.value(c)==1);c.release=.3f;check(e.value(c)==0);
        e.parameters={.5f,.5f,2,3};c.release=.5f;check(e.value(c)==5);c.release=.49f;check(e.value(c)==2);
    });
    test("Curved engine pitch follows retail slow ramp exponent",[]{
        SoundEnvelope e;e.parameters={.55f,1.2f,.25f,.75f,2,.35f};SoundControls c;c.engine=.8f;
        float ratio=(c.engine-.55f)/(1.2f-.55f);float expected=.25f+.75f*float(std::pow(double(ratio),double(.35f)));
        check(e.value(c)==expected);c.engine=.55f;check(e.value(c)==.25f);c.engine=1.2f;check(e.value(c)==1);
    });
    test("Sound layer multiplies volume effects independently of pitch",[]{
        auto script=VehicleSoundScript::parse("newPatch\nload x.wav\nminDistance 1\nvolume .3\nbeginEffect\ncontrolDestination Volume\ncontrolSource Default\nenvelope Linear\nparam 0\nparam 1\nendEffect\nbeginEffect\ncontrolDestination Pitch\ncontrolSource Speed\nenvelope Linear\nparam .4\nparam .01\nendEffect\n");
        SoundControls c;c.engine=.5f;c.speed=20;check(script.layers[0].gain(c)==.15f);check(std::fabs(script.layers[0].pitch(c)-.6f)<1e-7f);
        bool rejected=false;try{VehicleSoundScript::parse("newPatch\nload x.wav\nminDistance 1\nunknown 1\n");}catch(...){rejected=true;}check(rejected);
    });
    test("Original Mac audio retains cardinal pan and inverse distance",[]{
        auto p=retailMacSoundSpatial(simd::float3{0,0,10},simd::float3{0,0,10},2);check(p[0]==1&&p[1]==1&&p[2]==.2f);
        p=retailMacSoundSpatial(simd::float3{10,0,0},simd::float3{10,0,0},2);check(p[0]==.4f&&p[1]==1);
        p=retailMacSoundSpatial(simd::float3{0,0,-10},simd::float3{0,0,-10},2);check(p[0]==.3f&&p[1]==.3f);
        p=retailMacSoundSpatial(simd::float3{0,0,0},simd::float3{0,0,0},2);check(p[2]==1);
    });
    test("Original Mac channel volume preserves mute and byte quantization",[]{
        check(retailMacSoundGain(0,1,1)==0&&retailMacSoundGain(1,1,1)==1);
        check(retailMacSoundGain(1,.5f,.4f)==51.f/256);
        float previous=0;for(unsigned i=0;i<=100;++i){auto v=retailMacSoundGain(i/100.f,1,1);check(v>=previous&&v*256==int(v*256));previous=v;}
    });
    test("Original gameplay group precedes envelopes and global master gain",[]{
        SoundVolumeProfile profile;SoundLayer sound;SoundControls controls;
        check(profile.layer(sound,controls)==.75f);
        check(profile.layer(sound,controls)*profile.global==.5625f);
        sound.volume=.7f;check(profile.layer(sound,controls)==.7f*.75f);
        sound.volumeGroup="Menu";check(profile.layer(sound,controls)==.7f);
        sound.volumeGroup="unregistered";check(profile.layer(sound,controls)==.7f*.75f);
        sound.volume=2;SoundEnvelope effect;effect.linear=true;effect.parameters={2,0};sound.effects={effect};
        // Base clamp, group, envelope and final clamp; multiplying the group
        // after the final clamp would incorrectly return .75 here.
        check(profile.layer(sound,controls)==1);
        profile.global=0;check(profile.layer(sound,controls)==0);
        auto script=VehicleSoundScript::parse("newPatch\nload x.wav\nminDistance 1\naddGroup Volume \"Menu\"\nload y.wav\nminDistance 1\n");
        check(script.layers[0].volumeGroup=="Menu"&&script.layers[1].volumeGroup.empty());
    });
    test("WAV reader validates truncation before reading samples",[]{
        for(auto b:{std::vector<uint8_t>{},std::vector<uint8_t>{'R','I','F','F',255,255,255,255,'W','A','V','E'}}){bool rejected=false;try{SoundSample::decode(b);}catch(...){rejected=true;}check(rejected);}
    });
    test("PCM16 stereo decoding preserves channel order and signed samples",[]{
        std::vector<uint8_t> b(44,0);auto u16=[&](size_t p,uint16_t v){b[p]=uint8_t(v);b[p+1]=uint8_t(v>>8);};
        auto u32=[&](size_t p,uint32_t v){for(unsigned i=0;i<4;++i)b[p+i]=uint8_t(v>>(8*i));};
        auto tag=[&](size_t p,const char* v){std::copy(v,v+4,b.begin()+p);};
        tag(0,"RIFF");tag(8,"WAVE");tag(12,"fmt ");tag(36,"data");u32(4,44);u32(16,16);
        u16(20,1);u16(22,2);u32(24,44100);u32(28,176400);u16(32,4);u16(34,16);u32(40,8);
        b.insert(b.end(),{0,128,255,127,0,64,0,192});auto s=SoundSample::decode(b);
        check(s.rate==44100&&s.mono==std::vector<float>({-1,.5f})&&s.right==std::vector<float>({32767.f/32768.f,-.5f}));
        b.resize(50);u32(4,42);u32(40,6);bool rejected=false;try{SoundSample::decode(b);}catch(...){rejected=true;}check(rejected);
    });
    test("Unsigned PCM8 supports silence, peaks and an odd-sized padded payload",[]{
        std::vector<uint8_t> b={'R','I','F','F',40,0,0,0,'W','A','V','E','f','m','t',' ',
            16,0,0,0,1,0,1,0,0x22,0x56,0,0,0x22,0x56,0,0,1,0,8,0,
            'd','a','t','a',3,0,0,0,0,128,255,0};
        const auto s=SoundSample::decode(b);
        check(s.rate==22050&&s.right.empty()&&s.mono==std::vector<float>({-1,0,127.f/128}));
    });
    test("Mac sound pitch retains original secondary-rate caps",[]{
        check(retailMacSoundFrequency(44100,1)==44100);
        check(retailMacSoundFrequency(44100,2)==48000);
        check(retailMacSoundFrequency(44100,0)==8000);
        check(retailMacSoundFrequency(44100,.5f)==22050);
    });
}
