// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gameplay_audio.hpp"
#include "camera.hpp"
static void gameplayAudioTests(const std::function<void(const char*,const std::function<void()>&)>& test) {
    using namespace bf;
    auto soundEvent=[](uint64_t owner,const std::string& name){GameplaySoundEvent event;event.owner=owner;event.performance=name;return event;};
    auto profile=[] {SoldierSoundProfile p;p.frequency={.36f,.66f,1,.5f,.6f,.46f,1};p.randomFrequency={.017f,.04f,.025f,.04f,.3f,.01f,.2f};p.materials={{0,4},{45,1}};for(unsigned i=0;i<26;++i)p.performances[i]="sound"+std::to_string(i+1);return p;};
    test("Soldier sound uses strict independent original clocks",[=]{
        SoldierSoundState state(profile());unsigned draws=0;auto random=[&]{++draws;return 32767u;};
        check(!state.update(0,2,random));auto first=state.update(.01f,2,random);check(first&&first->trigger==2&&draws==1);
        check(!state.update(.66f+.04f,2,random));check(state.update(.0001f,2,random).has_value()&&draws==2);
        // Injury timer advanced even while walking, direct callback supplies dt0.
        check(state.update(0,19,random).has_value());check(!state.update(1.2f,19,random));check(state.update(.001f,19,random).has_value());
    });
    test("Soldier contact material retains swim and 0.65 normal gates",[=]{
        SoldierSoundState state(profile());state.contact(0,.65f,false);check(state.materialPatch()==0);
        state.contact(0,.650001f,false);check(state.materialPatch()==4);
        state.contact(45,1,true);check(state.materialPatch()==4);state.contact(45,1,false);check(state.materialPatch()==1);
        state.contact(999,1,false);check(state.materialPatch()==1);
        auto event=state.update(1,3,[]{return 0u;});check(event&&event->patches==std::vector<unsigned>({1,8,9}));
    });
    test("Soldier jump contact overrides trigger with throttled landing",[=]{
        SoldierSoundState state(profile());auto random=[]{return 0u;};check(state.update(2,4,random).has_value());
        check(!state.update(.5f,3,random));state.contact(0,1,false);auto land=state.update(0,3,random);
        check(land&&land->trigger==5&&land->patches==std::vector<unsigned>({4,8,9}));
        check(state.update(0,4,random).has_value());state.contact(0,1,false);check(!state.update(.5f,3,random));
        check(!state.update(.5f,5,random));check(state.update(.001f,5,random).has_value());
    });
    test("Original transition triggers and ladder patch selection",[=]{
        SoldierSoundState state(profile());auto random=[]{return 0u;};auto ladder=state.update(.1f,23,random);check(ladder&&ladder->patches==std::vector<unsigned>({0,8,9}));
        auto fall=state.update(0,17,random);check(fall&&!fall->stopFalling);check(!state.update(0,17,random));
        auto dead=state.update(0,21,random);check(dead&&dead->stopFalling&&dead->performance=="sound21");check(!state.update(0,21,random));
    });
    test("Original collision sound controls and normal-aligned basis",[]{
        auto controls=collisionEffectControls(V3{0,3,4},V3{0,0,1});check(controls.engine==5&&controls.speed==.8f);
        auto pose=collisionEffectTransform(V3{1,2,3},V3{0,2,0});check(simd::all(pose.columns[3].xyz==V3{1,2,3}));check(simd::all(pose.columns[1].xyz==V3{0,1,0}));
        auto parallel=collisionEffectTransform(V3{0,0,0},V3{0,0,1});check(simd::all(parallel.columns[0].xyz==V3{0,0,0}));
        auto zero=collisionEffectControls(V3{0,0,0},V3{0,0,0});check(zero.engine==0&&zero.speed==0);
    });
    auto bank=[] {
        GameplaySoundBank b;auto sample=std::make_shared<SoundSample>();sample->rate=44100;sample->mono.assign(44100,.5f);
        GameplaySoundLayer layer;layer.sound.sample=sample;layer.sound.minDistance=1;
        b.performances["one"].patches={GameplaySoundPatch{{layer},false}};
        layer.sound.loop=true;b.performances["loop"].patches={GameplaySoundPatch{{layer},false}};
        layer.finishSample=true;b.performances["finish"].patches={GameplaySoundPatch{{layer},false}};layer.finishSample=false;
        layer.sound.loop=false;layer.volumeTrigger=true;SoundEnvelope delay;delay.source=SoundEnvelope::Source::Time;delay.parameters={.2f,.2f,0,1};layer.sound.effects={delay};b.performances["delay"].patches={GameplaySoundPatch{{layer},false}};
        return b;
    };
    test("Gameplay audio adds to engine PCM and respects 15Hz update",[=]{
        GameplaySoundScene scene(bank(),[]{return 0u;});scene.event(soundEvent(1,"one"));std::vector<float> pcm(20,.1f);
        scene.update(1.f/30,matrix_identity_float4x4);scene.mix(pcm.data(),10,44100);check(pcm[0]==.1f);
        scene.update(1.f/30,matrix_identity_float4x4);scene.mix(pcm.data(),10,44100);check(pcm[0]>.1f&&scene.activeVoices()==1);
    });
    test("Stereo output follows the camera for engines and bound multiplayer sounds",[=]{
        auto b=bank();auto& performance=b.performances.at("loop");
        performance.patches[0].layers[0].sound.minDistance=50;
        VehicleSoundScene engines(VehicleSoundScript::fromPerformance(performance),1);
        GameplaySoundScene gameplay(std::move(b),[]{return 0u;});gameplay.event(soundEvent(1,"loop"));
        auto render=[&](V3 eye,V3 facing,V3 offset){
            const M4 camera=originalRigidInverse(viewMatrix(eye,eye+facing));
            M4 source=matrix_identity_float4x4;source.columns[3].xyz=eye+offset;
            EngineSoundInput input;input.running=true;input.position=eye+offset;input.pose=source;
            engines.update(.1f,{input},camera);
            gameplay.update(.1f,camera,[&](uint64_t id)->std::optional<BoundSoundSource>{
                check(id==1);return BoundSoundSource{source,{}};
            });
            std::array<float,2> local{},remote{};
            engines.render(local.data(),1,44100);gameplay.mix(remote.data(),1,44100);
            check(local==remote&&local[0]>0&&local[1]>0);
            return local;
        };
        const V3 eye={1350,5,710},ahead={0,0,1};
        // This port keeps each ear's level unrounded (sound_panning.hpp), so the same
        // direction seen from far out on a map agrees to the float's last digits.
        auto same=[](float a,float b){return std::abs(a-b)<1e-4f;};
        auto front=render(eye,ahead,V3{0,0,10}),back=render(eye,-ahead,V3{0,0,10});
        check(same(front[0],front[1])&&same(back[0],back[1])&&back[0]<front[0]);
        auto left=render(eye,V3{1,0,0},V3{0,0,10}),right=render(eye,V3{-1,0,0},V3{0,0,10});
        check(left[0]>left[1]&&same(left[0],right[1])&&same(left[1],right[0]));
        // The view matrix round trip at a large origin can move a source
        // off the exact axis by one quantized channel step.
        auto near=[](const auto& a,const auto& b){
            return std::abs(a[0]-b[0])<=.5f/256&&std::abs(a[1]-b[1])<=.5f/256;
        };
        // Looking up doesn't move a sound. One above the listener sits nearer the middle here, so it is
        // compared with itself rather than with the level one.
        check(near(render(eye,V3{1,0,0},V3{0,8,10}),render(eye,V3{1,1,0},V3{0,8,10})));
        check(near(front,render(eye,V3{3,0,4},V3{6,0,8})));
        for(float depth:{10.f,2.f,-2.f,-6.f}) {
            auto a=render(eye,ahead,V3{-2,0,depth}),b=render(eye,ahead,V3{2,0,depth});
            check(a[0]>a[1]&&same(a[0],b[1])&&same(a[1],b[0]));
            const auto origin=render(V3{0,0,0},ahead,V3{-2,0,depth});
            check(same(a[0],origin[0])&&same(a[1],origin[1]));
        }
    });
    test("Engine and gameplay PCM share original Default and Menu volume groups",[=]{
        for(const auto& name:{"Default","Menu","unknown"}) {
            auto b=bank();auto& performance=b.performances.at("loop");
            performance.patches[0].layers[0].sound.volumeGroup=name;
            VehicleSoundScene engine(VehicleSoundScript::fromPerformance(performance),1);
            GameplaySoundScene gameplay(b,[]{return 0u;});gameplay.event(soundEvent(1,"loop"));
            EngineSoundInput input;input.running=true;
            engine.update(.1f,{input},matrix_identity_float4x4);gameplay.update(.1f,matrix_identity_float4x4);
            std::array<float,2> epcm{},gpcm{};engine.render(epcm.data(),1,44100);gameplay.mix(gpcm.data(),1,44100);
            // Whole decibels as in the original: Default .75*.75, Menu 1*.75.
            float expected=.5f*soundGain(std::string(name)=="Menu"?.75f:.5625f,1,1);
            check(epcm==gpcm&&epcm[0]==expected&&epcm[1]==expected);
        }
    });
    test("A silent release recording cannot keep a returning engine stopped",[=]{
        auto b=bank();auto& layers=b.performances.at("loop").patches[0].layers;
        auto stop=layers.front();stop.sound.loop=false;stop.sound.release=true;stop.sound.volume=0;
        layers.push_back(stop);
        GameplaySoundScene audio(std::move(b),[]{return 0u;});
        EngineSoundInput input;input.running=true;input.rpm=.85f;
        const auto sample=[&]{
            audio.sampleEngine(5,"loop",input);
            audio.update(.1f,matrix_identity_float4x4);
            std::array<float,8> pcm{};audio.mix(pcm.data(),4,44100);
            return std::any_of(pcm.begin(),pcm.end(),[](float v){return v!=0;});
        };
        check(sample());input.running=false;check(!sample());check(!sample());
        input.running=true;sample();check(sample());
    });
    test("Native gameplay mixer preserves separate stereo source channels",[=]{
        auto b=bank();auto sample=std::make_shared<SoundSample>();sample->rate=44100;
        sample->mono={.5f,.25f};sample->right={-.25f,-.5f};b.performances.at("one").patches[0].layers[0].sound.sample=sample;
        GameplaySoundScene scene(std::move(b),[]{return 0u;});scene.event(soundEvent(1,"one"));scene.update(.1f,matrix_identity_float4x4);
        std::array<float,6> pcm{};scene.mix(pcm.data(),3,44100);
        check(pcm[0]>0&&pcm[1]==-.5f*pcm[0]&&pcm[2]==.5f*pcm[0]&&pcm[3]==-pcm[0]&&pcm[4]==0&&pcm[5]==0);
    });
    test("SSC Stereo selects per-recording 2D mode and Load restores 3D",[]{
        auto script=VehicleSoundScript::parse("newPatch\nload first.wav\nminDistance 1\nstereo\nload second.wav\nminDistance 1\n");
        check(script.layers.size()==2&&!script.layers[0].spatial&&script.layers[1].spatial);
    });
    test("2D playback preserves source channels and authored distance envelope",[=]{
        auto render=[&](bool spatial,float distance,bool envelope){
            auto b=bank();auto& layer=b.performances.at("one").patches[0].layers[0].sound;
            auto sample=std::make_shared<SoundSample>();sample->rate=44100;sample->mono={.5f,.5f};sample->right={-.25f,-.25f};
            layer.sample=sample;layer.spatial=spatial;
            if(envelope){SoundEnvelope e;e.source=SoundEnvelope::Source::Distance;e.linear=true;e.parameters={1,-.05f};layer.effects={e};}
            GameplaySoundScene scene(std::move(b),[]{return 0u;});auto event=soundEvent(1,"one");event.position={distance,0,0};scene.event(event);
            scene.update(.1f,matrix_identity_float4x4);std::array<float,2> pcm{};scene.mix(pcm.data(),1,44100);return pcm;
        };
        auto near=render(false,1,false),far=render(false,10,false),enveloped=render(false,10,true),spatial=render(true,10,false);
        check(near==far&&far[0]>0&&far[1]==-.5f*far[0]);
        check(enveloped[0]>0&&enveloped[0]<far[0]&&enveloped[1]==-.5f*enveloped[0]);
        check(spatial[0]<far[0]&&spatial[1]!=-.5f*spatial[0]);
    });
    test("Shared vehicle audio preserves SSC 2D mode and distance controls",[=]{
        auto render=[&](float distance,bool envelope){
            auto b=bank();auto& performance=b.performances.at("loop");auto& layer=performance.patches[0].layers[0].sound;layer.spatial=false;
            if(envelope){SoundEnvelope e;e.source=SoundEnvelope::Source::Distance;e.linear=true;e.parameters={1,-.05f};layer.effects={e};}
            VehicleSoundScene scene(VehicleSoundScript::fromPerformance(performance),1);EngineSoundInput input;input.running=true;input.position={distance,0,0};
            scene.update(.1f,{input},matrix_identity_float4x4);std::array<float,2> pcm{};scene.render(pcm.data(),1,44100);return pcm;
        };
        auto near=render(1,false),far=render(10,false),enveloped=render(10,true);
        check(near==far&&far[0]>0&&far[0]==far[1]&&enveloped[0]>0&&enveloped[0]<far[0]&&enveloped[0]==enveloped[1]);
    });
    test("Original volume trigger waits for authored delayed envelope",[=]{
        GameplaySoundScene scene(bank(),[]{return 0u;});scene.event(soundEvent(1,"delay"));scene.update(.1f,matrix_identity_float4x4);check(scene.activeVoices()==0);
        scene.update(.1f,matrix_identity_float4x4);check(scene.activeVoices()==1);
    });
    test("Gameplay owner stop ends loop without resetting other voices",[=]{
        GameplaySoundScene scene(bank(),[]{return 0u;});scene.event(soundEvent(1,"loop"));scene.event(soundEvent(2,"one"));scene.update(.1f,matrix_identity_float4x4);check(scene.activeVoices()==2);
        GameplaySoundEvent stop;stop.owner=1;stop.performance="loop";stop.stop=true;scene.event(stop);scene.update(.1f,matrix_identity_float4x4);check(scene.activeVoices()==1);scene.reset();check(scene.activeVoices()==0);
    });
    test("Explicit one-shot replay restarts active buffer while loop play preserves cursor",[=]{
        for(bool loop:{false,true}){
            auto b=bank();auto name=loop?"loop":"one";auto sample=std::make_shared<SoundSample>();sample->rate=44100;sample->mono.assign(44100,0.f);sample->mono[0]=1;
            b.performances.at(name).patches[0].layers[0].sound.sample=sample;
            GameplaySoundScene scene(std::move(b),[]{return 0u;});auto event=soundEvent(1,name);scene.event(event);scene.update(.1f,matrix_identity_float4x4);
            std::array<float,200> first{};scene.mix(first.data(),100,44100);check(first[0]>0&&scene.activeVoices()==1);
            scene.event(event);scene.update(.1f,matrix_identity_float4x4);std::array<float,2> replay{};scene.mix(replay.data(),1,44100);
            check(loop?replay[0]==0:replay[0]==first[0]);
        }
    });
    test("Completed effect patches release storage and replay cleanly",[=]{
        GameplaySoundScene scene(bank(),[]{return 0u;});scene.event(soundEvent(1,"one"));scene.update(.1f,matrix_identity_float4x4);
        std::vector<float> pcm(88204);scene.mix(pcm.data(),44102,44100);scene.update(.1f,matrix_identity_float4x4);
        check(scene.residentPatches()==0);scene.event(soundEvent(1,"one"));scene.update(.1f,matrix_identity_float4x4);check(scene.activeVoices()==1&&scene.residentPatches()==1);
        scene.event(soundEvent(2,"delay"));scene.update(.1f,matrix_identity_float4x4);check(scene.residentPatches()==2);
    });

    test("Authored FinishSample stop finishes current loop exactly once",[=]{
        GameplaySoundScene scene(bank(),[]{return 0u;});scene.event(soundEvent(1,"finish"));scene.update(.1f,matrix_identity_float4x4);
        GameplaySoundEvent stop;stop.owner=1;stop.performance="finish";stop.stop=true;scene.event(stop);scene.update(.1f,matrix_identity_float4x4);check(scene.activeVoices()==1);
        std::vector<float> pcm(88204);scene.mix(pcm.data(),44102,44100);scene.update(.1f,matrix_identity_float4x4);check(scene.activeVoices()==0&&scene.residentPatches()==0);
    });

}
