// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_audio.hpp"
#include <cmath>
static void genericEngineAudioTests(const std::function<void(const char*,const std::function<void()>&)>& test) {
    using namespace bf;
    using Source=SoundEnvelope::Source;
    auto envelope=[](Source source,std::initializer_list<float> values) {
        SoundEnvelope e;e.source=source;e.parameters=values;return e;
    };
    auto layer=[](bool loop=true,float value=.5f) {
        SoundLayer l;l.loop=loop;l.minDistance=1;
        auto sample=std::make_shared<SoundSample>();sample->rate=16000;sample->mono.assign(16000,value);l.sample=sample;return l;
    };
    auto script=[](std::initializer_list<SoundLayer> layers) {
        auto s=std::make_shared<VehicleSoundScript>();s->layers=layers;return s;
    };
    auto pcm=[](VehicleSoundScene& scene) {
        std::array<float,2> out{};scene.render(out.data(),1,16000);return out;
    };
    test("Generic engine silent running loops survive until their authored start",[=]{
        auto l=layer();l.effects={envelope(Source::Time,{.25f,.25f,0,1})};
        VehicleSoundScene scene({script({l})},[]{return 0u;});std::vector<EngineSoundInput> input(1);input[0].running=true;
        scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==0);
        scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==0);
        scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==1&&pcm(scene)[0]>0);
    });
    test("Generic engine ordinary loops can restart after zero gain while running",[=]{
        auto l=layer();l.effects={envelope(Source::Engine,{.5f,.5f,0,1})};unsigned draws=0;
        VehicleSoundScene scene({script({l})},[&]{++draws;return 0u;});std::vector<EngineSoundInput> input(1);input[0].running=true;
        scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==0);
        input[0].rpm=-1;scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==1&&draws==1);
        input[0].rpm=0;scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==0);
        input[0].rpm=1;scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==1&&draws==2);
    });
    test("Generic engine zero gain records loop history before a release tail",[=]{
        auto gated=layer(),tail=layer();auto release=envelope(Source::Release,{0,1,1,-1});
        gated.effects={envelope(Source::Engine,{.5f,.5f,0,1}),release};tail.effects={release};unsigned draws=0;
        VehicleSoundScene scene({script({gated,tail})},[&]{++draws;return 0u;});std::vector<EngineSoundInput> input(1);input[0].running=true;
        scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==1&&draws==1);
        input[0].running=false;scene.update(.1f,input,matrix_identity_float4x4);
        input[0].running=true;input[0].rpm=1;scene.update(.1f,input,matrix_identity_float4x4);
        check(scene.activeVoices()==1&&draws==1,"A previously evaluated silent loop restarted during release");
    });
    test("Generic engine untouched loop can begin once when stopped before first sound tick",[=]{
        auto l=layer(),stop=layer(false);l.effects={envelope(Source::Release,{0,1,1,-1})};stop.release=true;
        // The awaiting original Release recording keeps the patch alive when
        // isPlaying is queried at release time zero, before controls advance.
        VehicleSoundScene scene({script({l,stop})},[]{return 0u;});std::vector<EngineSoundInput> input(1);input[0].running=true;
        scene.update(.01f,input,matrix_identity_float4x4);input[0].running=false;
        scene.update(.09f,input,matrix_identity_float4x4);check(scene.activeVoices()==2);
    });
    test("Generic engine reentry preserves stop tail then starts a fresh lifetime",[=]{
        auto l=layer();l.effects={envelope(Source::Release,{0,.4f,1,-1})};unsigned draws=0;
        VehicleSoundScene scene({script({l})},[&]{++draws;return 0u;});std::vector<EngineSoundInput> input(1);input[0].running=true;
        scene.update(.1f,input,matrix_identity_float4x4);auto original=pcm(scene)[0];check(draws==1);
        input[0].running=false;scene.update(.1f,input,matrix_identity_float4x4);auto stop=pcm(scene)[0];
        input[0].running=true;scene.update(.1f,input,matrix_identity_float4x4);
        check(pcm(scene)[0]<stop&&stop<original&&draws==1);
        scene.update(.3f,input,matrix_identity_float4x4);check(scene.activeVoices()==0);
        // Original update tests isPlaying before advancing buffers. The audio
        // update after the last fade clears the latch; only a later Engine play
        // call starts a fresh lifetime.
        scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==0&&draws==1);
        scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==1&&draws==2&&pcm(scene)[0]==original);
    });
    test("Generic engine stops a dive loop without a release envelope immediately",[=]{
        auto dive=layer(),tail=layer();tail.effects={envelope(Source::Release,{0,1,1,-1})};
        VehicleSoundScene scene({script({dive,tail})},[]{return 0u;});std::vector<EngineSoundInput> input(1);input[0].running=true;
        scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==2);
        // stopBuffer runs in Engine::updateSound even before the next 15Hz
        // sound update. Its release-envelope sibling remains alive to fade.
        input[0].running=false;scene.update(.01f,input,matrix_identity_float4x4);check(scene.activeVoices()==1);
    });
    test("Generic engine acceleration retains root velocity across inactive intervals",[=]{
        auto l=layer();l.effects={envelope(Source::Acceleration,{1,1,0,1})};
        VehicleSoundScene scene({script({l})},[]{return 0u;});std::vector<EngineSoundInput> input(1);input[0].running=true;input[0].velocity={2,0,0};
        scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==1);
        input[0].running=false;scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==0);
        input[0].velocity={100,0,0};scene.update(.1f,input,matrix_identity_float4x4);
        input[0].running=true;input[0].velocity={2,0,0};scene.update(.1f,input,matrix_identity_float4x4);
        check(scene.activeVoices()==0,"Inactive audio replaced its previous root velocity");
        input[0].velocity={2.2f,0,0};scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==1);
    });
    test("Generic engine dive modifier remains separate from root speed",[=]{
        auto l=layer();l.effects={envelope(Source::External1,{.5f,.5f,0,1}),envelope(Source::Speed,{10,10,0,1})};
        VehicleSoundScene scene({script({l})},[]{return 0u;});std::vector<EngineSoundInput> input(1);input[0].running=true;input[0].velocity={30,0,0};
        auto pose=matrix_identity_float4x4;input[0].pose=pose;scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==0);
        pose.columns[1]={0,0,1,0};pose.columns[2]={0,-1,0,0};input[0].pose=pose;
        scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==1);
        input[0].velocity={0,0,0};scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==0);
        check(engineSoundDiveAngle(pose)==1);pose.columns[2].y=1;check(engineSoundDiveAngle(pose)==0);
        check(engineSoundDiveAngle(matrix_identity_float4x4)==0);
    });
    test("Generic engine listener attachment centers sound but retains world distance envelope",[=]{
        auto l=layer();l.effects={envelope(Source::Distance,{0,10,1,-1})};
        VehicleSoundScene scene({script({l})},[]{return 0u;});std::vector<EngineSoundInput> input(1);input[0].running=true;input[0].position={5,0,0};
        scene.update(.1f,input,matrix_identity_float4x4);auto world=pcm(scene);check(world[0]<world[1]);
        input[0].attachToListener=true;scene.update(.1f,input,matrix_identity_float4x4);auto attached=pcm(scene);
        check(attached[0]==attached[1]&&attached[1]>world[1]);
        check(attached[0]==.5f*soundGain(.28125f,1,1));
        input[0].position={10,0,0};scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==0);
    });
    test("Generic engine release retains attachment until a running update changes it",[=]{
        auto l=layer();l.effects={envelope(Source::Release,{0,1,1,-1})};unsigned draws=0;
        VehicleSoundScene scene({script({l})},[&]{++draws;return 0u;});std::vector<EngineSoundInput> input(1);
        input[0].running=true;input[0].attachToListener=true;input[0].position={5,0,0};
        scene.update(.1f,input,matrix_identity_float4x4);auto occupied=pcm(scene);check(occupied[0]==occupied[1]);
        // Engine::updateSound returns immediately after stop, before the
        // attachment setter. Leaving the cockpit cannot unattach its tail.
        input[0].running=false;input[0].attachToListener=false;
        scene.update(.1f,input,matrix_identity_float4x4);auto tail=pcm(scene);
        check(tail[0]==tail[1]&&tail[0]>0&&tail[0]<occupied[0]);
        // Reentry can update attachment while the same released patch runs.
        input[0].running=true;scene.update(.1f,input,matrix_identity_float4x4);auto world=pcm(scene);
        check(world[0]<world[1]&&draws==1);
    });
    test("Generic engine relative recording positions follow engine world orientation",[=]{
        auto l=layer();l.relativePosition={-10,0,0};l.effects={envelope(Source::Distance,{1,2,1,-1})};
        VehicleSoundScene scene({script({l})},[]{return 0u;});std::vector<EngineSoundInput> input(1);input[0].running=true;input[0].position={999,0,0};
        auto pose=matrix_identity_float4x4;pose.columns[3]={10,0,0,1};input[0].pose=pose;
        scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==1);
        pose.columns[0]={-1,0,0,0};pose.columns[2]={0,0,-1,0};input[0].pose=pose;
        scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==0);
    });
    test("Generic engine heterogeneous definitions retain separate running state",[=]{
        VehicleSoundScene scene({script({layer(true,.25f)}),script({layer(true,.75f)})},[]{return 0u;});
        std::vector<EngineSoundInput> input(2);input[0].running=true;
        scene.update(.1f,input,matrix_identity_float4x4);auto first=pcm(scene)[0];check(scene.activeVoices()==1);
        input[1].running=true;scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==2&&pcm(scene)[0]==4*first);
        input[0].running=false;scene.update(.1f,input,matrix_identity_float4x4);check(scene.activeVoices()==1&&pcm(scene)[0]==3*first);
    });
    test("Generic engine original random pitch endpoints are selected only on voice start",[=]{
        auto l=layer();auto sample=std::make_shared<SoundSample>();sample->rate=16000;sample->mono={0,.25f,.5f,.75f,1,.75f,.5f,.25f};l.sample=sample;l.randomPitchLow=.5f;
        l.effects={envelope(Source::Engine,{.5f,.5f,0,1})};unsigned draws=0;
        VehicleSoundScene scene({script({l})},[&]{return draws++==0?0u:32767u;});std::vector<EngineSoundInput> input(1);input[0].running=true;input[0].rpm=1;
        scene.update(.1f,input,matrix_identity_float4x4);std::array<float,4> low{};scene.render(low.data(),2,16000);
        check(draws==1&&low[0]==0&&low[2]==.125f*soundGain(.5625f,1,1));
        scene.update(.1f,input,matrix_identity_float4x4);check(draws==1);
        input[0].rpm=0;scene.update(.1f,input,matrix_identity_float4x4);input[0].rpm=1;
        scene.update(.1f,input,matrix_identity_float4x4);std::array<float,4> high{};scene.render(high.data(),2,16000);
        check(draws==2&&high[0]==0&&high[2]==.25f*soundGain(.5625f,1,1));
    });
    test("Generic engine zero gain does not cut off an already playing one-shot",[=]{
        auto l=layer(false),silent=layer();l.effects={envelope(Source::Distance,{1,2,1,-1})};silent.volume=0;
        VehicleSoundScene scene({script({l,silent})},[]{return 0u;});std::vector<EngineSoundInput> input(1);input[0].running=true;
        scene.update(.1f,input,matrix_identity_float4x4);auto before=pcm(scene)[0];check(before>0);
        input[0].position={10,0,0};scene.update(.1f,input,matrix_identity_float4x4);
        check(scene.activeVoices()==1&&pcm(scene)[0]==before,"stopBuffer incorrectly stopped a nonlooping original recording");
    });
}
