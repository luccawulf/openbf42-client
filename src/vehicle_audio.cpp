// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_audio.hpp"
#include "gameplay_audio.hpp"
#include "sound_panning.hpp"
#include "binary.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <iomanip>
#pragma STDC FP_CONTRACT OFF
namespace bf {
float SoundEnvelope::value(const SoundControls& c) const {
    float x=source==Source::Engine?c.engine:source==Source::Speed?c.speed:source==Source::Distance?c.distance:
        source==Source::Time?c.time:source==Source::Release?c.release:source==Source::External1?c.external1:c.acceleration;
    auto& p=parameters;
    if(linear){demand(p.size()==2,"Linear sound envelope needs two parameters");return std::fma(p[1],x,p[0]);}
    demand(p.size()>=4&&p.size()<=6,"Invalid Ramp sound envelope");
    // Ramp::getModulation, 0x3d1b54. Equal start/end is a step at equality.
    if(x<=p[0])return p[0]==p[1]&&x==p[0]?p[2]+p[3]:p[2];
    if(x>=p[1])return p[2]+p[3];
    unsigned mode=p.size()>4?unsigned(p[4]):0;float v;
    if(mode==0){v=p[3]*(x-p[0]);v/=p[1]-p[0];}
    else {
        demand(mode<=2&&p.size()==6,"Unsupported curved sound ramp");
        float t=mode==1?(x-p[1])/(p[0]-p[1]):(x-p[0])/(p[1]-p[0]);
        float powered=float(std::pow(double(t),double(p[5])));v=p[3]*(mode==1?1.f-powered:powered);
    }
    return p[2]+v;
}
SoundSample SoundSample::decode(const std::vector<uint8_t>& b) {
    auto u16=[&](size_t p){demand(p+2<=b.size(),"Truncated WAV");return uint16_t(b[p]|uint16_t(b[p+1])<<8);};
    auto u32=[&](size_t p){demand(p+4<=b.size(),"Truncated WAV");return uint32_t(b[p])|uint32_t(b[p+1])<<8|uint32_t(b[p+2])<<16|uint32_t(b[p+3])<<24;};
    auto tag=[&](size_t p,const char* s){return p+4<=b.size()&&std::equal(b.begin()+p,b.begin()+p+4,s);};
    demand(tag(0,"RIFF")&&tag(8,"WAVE"),"Unsupported sound container");
    size_t end=size_t(u32(4))+8;demand(end<=b.size()&&end>=12,"Invalid WAV size");
    SoundSample out;size_t data=0,length=0;bool format=false;unsigned channels=0,bytes=2;
    for(size_t p=12;p+8<=end;) {
        size_t n=u32(p+4),q=p+8;demand(n<=end-q,"Truncated WAV chunk");
        if(tag(p,"fmt ")){demand(n>=16,"Truncated PCM format");channels=u16(q+2);
            // BF1942's sounds are 16-bit; Battlefield Vietnam's sound/22khz copies are 8-bit (unsigned) PCM.
            const unsigned bits=u16(q+14);bytes=bits/8;
            demand(u16(q)==1&&(channels==1||channels==2)&&(bits==8||bits==16)&&u16(q+12)==channels*bytes,"Expected original mono/stereo PCM8/PCM16 WAV");
            out.rate=u32(q+4);format=true;}
        if(tag(p,"data")){data=q;length=n;}
        p=q+n+(n&1);
    }
    const size_t frame=size_t(channels)*bytes;
    if(format&&frame)length-=length%frame; // a trailing partial sample is ignored
    demand(format&&out.rate>0&&data,"Missing WAV format/data");
    // Battlefield Vietnam ships a few empty sounds (sound/44kHz/hullcreak1.wav: a data chunk of 0 bytes): one silent sample.
    if(length==0){out.mono.push_back(0.f);if(channels==2)out.right.push_back(0.f);return out;}
    out.mono.reserve(length/frame);
    if(channels==2)out.right.reserve(length/frame);
    auto sample=[&](size_t at){return bytes==1?(float(b[at])-128.f)/128.f:float(int16_t(u16(at)))/32768.f;};
    for(size_t i=0;i<length;i+=frame){out.mono.push_back(sample(data+i));if(channels==2)out.right.push_back(sample(data+i+bytes));}
    return out;
}
float SoundLayer::gain(const SoundControls& c,float groupVolume) const {
    // calculateVolume 0x3cc9e4 clamps the base, BufferControl::getVolume
    // 0x3c92cc applies its group, then SoundEffect::modulate 0x3d2048 multiplies
    // the envelopes in order. ToneStream clamps only after those stages.
    float v=std::clamp(volume,0.f,1.f)*groupVolume;
    for(auto& e:effects)if(!e.pitch)v*=e.value(c);return v;
}
float SoundVolumeProfile::layer(const SoundLayer& sound,const SoundControls& c) const {
    return global==0?0:std::clamp(sound.gain(c,group(sound.volumeGroup)),0.f,1.f);
}
float SoundLayer::pitch(const SoundControls& c) const {float v=1;for(auto& e:effects)if(e.pitch)v*=e.value(c);return v;}
VehicleSoundScript VehicleSoundScript::parse(const std::string& text) {
    VehicleSoundScript out;SoundLayer* layer=nullptr;SoundEnvelope* effect=nullptr;
    std::istringstream lines(text);std::string line;
    while(std::getline(lines,line)) {
        std::istringstream tokens(line);std::string key,args;tokens>>key;key=canonical(key);if(key.empty()||key[0]=='#'||key[0]=='*')continue;
        tokens>>args;auto arg=canonical(args);
        auto number=[&]{size_t n=0;float f=std::stof(args,&n);demand(n==args.size()&&std::isfinite(f),"Invalid sound scalar");return f;};
        if(key=="newpatch"){demand(out.layers.empty(),"Expected one engine patch");continue;}
        if(key=="load"){demand(!effect&&!args.empty(),"Invalid sound load");out.layers.emplace_back();layer=&out.layers.back();layer->path=arg;continue;}
        demand(layer,"Sound command before load");
        if(key=="begineffect"){demand(!effect,"Nested sound effect");layer->effects.emplace_back();effect=&layer->effects.back();}
        else if(key=="endeffect"){demand(effect,"Unmatched sound effect");effect=nullptr;}
        else if(effect) {
            if(key=="controldestination"){demand(arg=="pitch"||arg=="volume","Unsupported sound destination");effect->pitch=arg=="pitch";}
            else if(key=="controlsource") {
                if(arg=="default")effect->source=SoundEnvelope::Source::Engine;
                else if(arg=="speed")effect->source=SoundEnvelope::Source::Speed;
                else if(arg=="distance")effect->source=SoundEnvelope::Source::Distance;
                else if(arg=="time")effect->source=SoundEnvelope::Source::Time;
                else if(arg=="timerelease")effect->source=SoundEnvelope::Source::Release;
                else throw std::runtime_error("Unsupported engine sound source: "+arg);
            }else if(key=="envelope"){demand(arg=="linear"||arg=="ramp","Unsupported sound envelope");effect->linear=arg=="linear";}
            else if(key=="param")effect->parameters.push_back(number());
            else throw std::runtime_error("Unsupported sound effect command: "+key);
        }else if(key=="loop")layer->loop=true;
        else if(key=="stereo")layer->spatial=false;
        else if(key=="doppleroff")layer->doppler=false;
        else if(key=="mindistance")layer->minDistance=number();
        else if(key=="volume")layer->volume=number();
        else if(key=="addgroup"){demand(arg=="volume"&&bool(tokens>>std::quoted(layer->volumeGroup)),"Unsupported sound group");}
        else if(key=="priority")layer->priority=int(number());
        else if(key=="relativeposition")demand(args=="0/0/0","Unresolved sound offset");
        else if(key=="trigger"){demand(arg=="release","Unsupported sound trigger");layer->release=true;}
        else throw std::runtime_error("Unsupported sound command: "+key);
    }
    demand(!effect&&!out.layers.empty(),"Incomplete sound script");
    for(auto& l:out.layers){demand(l.volume>=0&&l.volume<=1&&l.minDistance>0,"Invalid sound layer controls");for(auto& e:l.effects)e.value({});}return out;
}
VehicleSoundScript VehicleSoundScript::fromPerformance(const GameplaySoundPerformance& performance) {
    demand(performance.patches.size()==1&&!performance.patches[0].randomPlay,"Unrecovered multi-patch/random engine performance");
    VehicleSoundScript out;
    for(const auto& definition:performance.patches[0].layers) {
        demand(definition.sound.sample||definition.sound.silentRecording(),"Missing original engine recording");
        demand(!definition.finishSample,"Unrecovered engine FinishSample branch");
        auto layer=definition.sound;layer.randomPitchLow=definition.randomPitchLow;layer.randomPitchHigh=definition.randomPitchHigh;
        layer.relativePosition=definition.relativePosition;layer.volumeTrigger=definition.volumeTrigger;
        layer.finishSample=definition.finishSample;out.layers.push_back(std::move(layer));
    }
    demand(!out.layers.empty(),"Empty original engine performance");return out;
}
VehicleSoundScript VehicleSoundScript::load(Vfs& v,const std::string& path) {
    GameplaySoundBank bank;bank.load(v,path,"");
    for(const auto& issue:bank.issues)if(!originalSoundCommandDiagnostic(issue))
        throw std::runtime_error("Incomplete original engine sound script: "+path+": "+issue);
    return fromPerformance(bank.performances.at(canonical(path)));
}
std::array<float,3> retailMacSoundSpatial(simd::float3 delta,simd::float3 local,float minimum) {
    // 0x1139c..0x11870; cardinal special cases deliberately precede listener
    // transform. Preserve this old Mac branch, including its unusual rear gain.
    constexpr float pan[4][2]={{.4f,1},{1,1},{1,.4f},{.3f,.3f}};
    float left=0,right=0;
    if(delta.x==0&&delta.z==0){left=right=1;}
    else if(delta.x==0){unsigned i=delta.z<0?3:1;left=pan[i][0];right=pan[i][1];}
    else if(delta.z==0){unsigned i=delta.x<0?2:0;left=pan[i][0];right=pan[i][1];}
    if(left==0&&right==0) {
        // GetXZQuadrant/GetXZAngle use -x/-z, add a quadrant, then +pi/2.
        constexpr double pi=3.14159265358979323846;
        float x=-local.x,z=-local.z;unsigned quadrant=x<0?(z<0?3:2):(z<0?4:1);
        float length=float(std::sqrt(double(std::fma(z,z,std::fma(x,x,local.y*local.y)))));
        float inverseLength=length>0?1.f/length:0;x*=inverseLength;z*=inverseLength;
        float angle=0;
        if(x!=0&&z!=0){angle=float(std::atan(double(z/x)));if(quadrant==2||quadrant==3)angle=float(double(angle)+pi);else if(quadrant==4)angle=float(double(angle)+2*pi);}
        angle=float(double(angle)+pi*.5);while(double(angle)>2*pi)angle=float(double(angle)-2*pi);
        unsigned next=quadrant==4?1:quadrant+1;float start=float(double(next-1)*pi*.5);
        float part=float(double(angle-start)/(pi*.5));auto i=next-1,j=next%4;
        left=std::clamp(std::fma(part,pan[j][0]-pan[i][0],pan[i][0]),.4f,1.f);
        right=std::clamp(std::fma(part,pan[j][1]-pan[i][1],pan[i][1]),.4f,1.f);
    }
    float squared=std::fma(delta.z,delta.z,std::fma(delta.x,delta.x,delta.y*delta.y));float distance=float(std::sqrt(double(squared)));
    float gain=distance<=minimum?1.f:float(1.0/double(distance/minimum));return {left,right,std::clamp(gain,0.f,1.f)};
}
float retailMacSoundGain(float volume,float spatial,float pan) {
    if(volume<=0)return 0;volume=std::min(volume,1.f);
    // BufferData::setVolume -> MacApplyVolumeAndPan: logarithmic dB, integer
    // one-dB steps, then the original 8-bit Sound Manager channel multiplier.
    float log=float(std::log(double(volume)));float db=6.f*log;db*=1.4426950216293335f;db*=100.f;
    int attenuation=std::clamp(int(db),-10000,0);if(attenuation==-10000)return 0;
    float gain=1;for(int i=0;i<-(attenuation/100);++i)gain=float(double(gain)*0.8912509383736036);
    int channel=int(double(gain)*256.0);channel=int(float(channel)*spatial);return float(int(float(channel)*pan))/256.f;
}
VehicleSoundScene::VehicleSoundScene(VehicleSoundScript s,size_t count):
    VehicleSoundScene(std::vector<std::shared_ptr<const VehicleSoundScript>>(count,std::make_shared<VehicleSoundScript>(std::move(s))),[]{return 0u;}) {}
VehicleSoundScene::VehicleSoundScene(std::vector<std::shared_ptr<const VehicleSoundScript>> definitions,std::function<uint32_t()> draw,SoundVolumeProfile profile):
    scripts(std::move(definitions)),patches(scripts.size()),random(std::move(draw)),volumes(profile) {
    demand(bool(random),"Missing engine sound random source");
    for(size_t i=0;i<patches.size();++i){demand(bool(scripts[i]),"Missing engine sound definition");patches[i].voices.resize(scripts[i]->layers.size());}
}
uint32_t retailMacSoundFrequency(uint32_t sourceRate,float pitch) {
    // BufferData::setLinearPitch retains its log2/pow conversion and integer
    // truncation. Mac GetCaps reports 8000..48000 secondary samples/second.
    pitch=std::max(pitch,.0010000000474974513f);
    float logarithm=float(std::log(double(pitch)))*1.4426950216293335f;
    float multiplier=float(std::pow(2.0,double(logarithm)));
    return std::clamp(uint32_t(float(sourceRate)*multiplier),8000u,48000u);
}
float engineSoundDiveAngle(const simd::float4x4& pose) {
    auto forward=pose.columns[2].xyz;
    float down=std::fma(0.f,forward.z,std::fma(0.f,forward.x,-forward.y));
    if(down<0)return 0;
    float angle=float(1.5707963705062866-double(float(std::acos(double(std::clamp(down,-1.f,1.f))))));
    return (2.f*angle)/3.1415927410125732f;
}
void VehicleSoundScene::append(std::shared_ptr<const VehicleSoundScript> script) {
    demand(bool(script),"Missing appended sound definition");
    Patch patch;patch.voices.resize(script->layers.size());scripts.push_back(std::move(script));patches.push_back(std::move(patch));
}
void VehicleSoundScene::truncate(size_t count) {
    demand(count<=scripts.size(),"Cannot grow audio bindings by truncation");scripts.resize(count);patches.resize(count);
}
void VehicleSoundScene::reset(){clock=0;for(size_t i=0;i<patches.size();++i){patches[i]={};patches[i].voices.resize(scripts[i]->layers.size());}}
void VehicleSoundScene::update(float seconds,const std::vector<EngineSoundInput>& inputs,const simd::float4x4& listener) {
    sampleEngines(inputs);updateAudio(seconds,inputs,listener);
}
namespace {
bool releaseEnvelope(const SoundLayer& layer) {
    return layer.release||std::any_of(layer.effects.begin(),layer.effects.end(),[](const auto& e){return !e.pitch&&e.source==SoundEnvelope::Source::Release;});
}
bool waitingTrigger(const SoundLayer& layer,bool active,bool history,const SoundControls& controls) {
    if(controls.release>=0&&(!releaseEnvelope(layer)||history))return false;
    bool triggered=!layer.release||controls.release>0;
    if(layer.volumeTrigger)for(const auto& effect:layer.effects)if(!effect.pitch&&effect.value(controls)<=0)triggered=false;
    return !triggered&&!active&&(layer.loop||!history);
}
}
void VehicleSoundScene::sampleEngines(const std::vector<EngineSoundInput>& inputs) {
    demand(inputs.size()==patches.size(),"Invalid engine sound sample");
    // Engine::handleUpdate ends with updateSound, after RPM/gear feedback,
    // before the physical integration pass. No sound-manager time advances here.
    for(size_t i=0;i<patches.size();++i) {
        auto& p=patches[i];const auto& in=inputs[i];
        if(in.removed){p.active=p.running=false;for(auto& v:p.voices)v={};continue;}
        if(!in.sample)continue;
        if(in.running&&!p.active){p.active=true;p.controls={};for(auto& v:p.voices)v={};}
        if(p.active&&p.running&&!in.running&&p.controls.release<0) {
            p.controls.release=0;
            for(size_t n=0;n<scripts[i]->layers.size();++n)if(scripts[i]->layers[n].loop&&!releaseEnvelope(scripts[i]->layers[n]))p.voices[n].active=false;
        }
        p.running=in.running;if(in.running){
            p.controls.engine=in.producer==EngineSoundInput::Producer::Rotation?in.rpm:std::fabs(in.rpm);
            if(in.producer==EngineSoundInput::Producer::Engine)p.controls.external1=in.pose?engineSoundDiveAngle(*in.pose):0;
            p.attachToListener=in.attachToListener;
        }
    }
}
void VehicleSoundScene::updateAudio(float seconds,const std::vector<EngineSoundInput>& inputs,const simd::float4x4& listener) {
    demand(inputs.size()==patches.size()&&std::isfinite(seconds)&&seconds>=0,"Invalid sound scene update");
    clock+=seconds;if(clock<1.f/15)return;float dt=clock;clock=0;
    auto inverse=originalRigidInverse(listener);
    for(size_t i=0;i<patches.size();++i) {
        auto& p=patches[i];const auto& in=inputs[i];
        if(in.removed){p.active=p.running=false;for(auto& v:p.voices)v={};continue;}
        if(!p.active)continue;const auto& script=*scripts[i];
        // SoundPatch::update checks isPlaying before updating its buffers. The
        // loop latch therefore survives the tick in which its final tail ends.
        bool playing=p.controls.release<0;
        for(size_t n=0;n<p.voices.size()&&!playing;++n){
            if(!script.layers[n].sample)continue;
            playing=p.voices[n].active||waitingTrigger(script.layers[n],p.voices[n].active,p.voices[n].played,p.controls);
        }
        if(!playing) {
            p.active=false;p.controls.release=-1;continue;
        }
        p.controls.time+=dt;if(p.controls.release>=0)p.controls.release+=dt;
        auto delta=in.position-listener.columns[3].xyz;float square=std::fma(delta.z,delta.z,std::fma(delta.x,delta.x,delta.y*delta.y));p.controls.distance=float(std::sqrt(double(square)));
        auto velocity=in.velocity;square=std::fma(velocity.z,velocity.z,std::fma(velocity.x,velocity.x,velocity.y*velocity.y));p.controls.speed=float(std::sqrt(double(square)));
        auto acceleration=(velocity-p.previousVelocity)*(1.f/dt);p.previousVelocity=velocity;
        square=std::fma(acceleration.z,acceleration.z,std::fma(acceleration.x,acceleration.x,acceleration.y*acceleration.y));p.controls.acceleration=float(std::sqrt(double(square)));
        for(size_t n=0;n<script.layers.size();++n) {
            auto& layer=script.layers[n];auto& voice=p.voices[n];
            if(!layer.sample)continue;
            bool released=p.controls.release>=0;
            bool releaseFade=std::any_of(layer.effects.begin(),layer.effects.end(),[](const auto& e){return !e.pitch&&e.source==SoundEnvelope::Source::Release;});
            bool eligible=layer.release?released:!(released&&layer.loop&&!releaseFade);
            auto position=in.pose?originalTransformPoint(*in.pose,layer.relativePosition):in.position+layer.relativePosition;
            auto layerDelta=position-listener.columns[3].xyz;auto controls=p.controls;
            square=std::fma(layerDelta.z,layerDelta.z,std::fma(layerDelta.x,layerDelta.x,layerDelta.y*layerDelta.y));controls.distance=float(std::sqrt(double(square)));
            float volume=eligible?volumes.layer(layer,controls):0;
            if(volume>0&&(layer.loop||!voice.played)) {
                if(!voice.active&&(!released||!layer.loop||!voice.played)){
                    voice.active=true;voice.cursor=0;voice.pitchTime=0;
                    auto draw=random();demand(draw<=32767,"Invalid engine sound random value");
                    voice.randomPitch=-layer.randomPitchLow+((layer.randomPitchLow+layer.randomPitchHigh)*float(draw))/32767.f;
                    voice.pitch=layer.pitch(controls)+voice.randomPitch;
                }
            }else if(volume<=0&&layer.loop)voice.active=false;
            // Original history is set after evaluating a non-waiting trigger,
            // even when zero gain prevented its buffer from starting.
            bool waiting=waitingTrigger(layer,voice.active,voice.played,controls);
            if(!waiting)voice.played=true;
            if(voice.active&&volume>0) {
                voice.pitchTime+=dt;if(voice.pitchTime>1.f/15){voice.pitch=layer.pitch(controls)+voice.randomPitch;voice.pitchTime=0;}
                const auto local=originalTransformPoint(inverse,position);
                auto spatial=(p.attachToListener||!layer.spatial)?std::array<float,3>{1,1,1}:soundSpatial(local.x,local.y,local.z,layer.minDistance);
                voice.left=soundGain(volume*volumes.global,spatial[2],spatial[0]);voice.right=soundGain(volume*volumes.global,spatial[2],spatial[1]);
            }
        }
    }
}
void VehicleSoundScene::render(float* output,size_t frames,uint32_t rate) {
    std::fill(output,output+frames*2,0.f);
    for(size_t i=0;i<patches.size();++i)for(size_t n=0;n<scripts[i]->layers.size();++n) {
        auto& p=patches[i];const auto& script=*scripts[i];
        auto& voice=p.voices[n];auto& layer=script.layers[n];if(!voice.active)continue;auto& sample=*layer.sample;
        // Core Audio output adapter. Linear interpolation is a native output
        // implementation, not an assertion about Classic Sound Manager output.
        auto frequency=retailMacSoundFrequency(sample.rate,voice.pitch);
        // Mac SetFrequency issues rateMultiplierCmd in 16.16 fixed point.
        auto fixed=uint32_t((float(frequency)/float(sample.rate))*65536.f);
        double step=double(sample.rate)*double(fixed)/65536.0/rate;
        for(size_t frame=0;frame<frames;++frame) {
            if(voice.cursor>=sample.mono.size()) {
                if(!layer.loop){voice.active=false;break;}voice.cursor=std::fmod(voice.cursor,double(sample.mono.size()));
            }
            size_t a=size_t(voice.cursor),b=a+1;float fraction=float(voice.cursor-double(a));
            if(b==sample.mono.size())b=layer.loop?0:a;
            float value=std::fma(fraction,sample.mono[b]-sample.mono[a],sample.mono[a]);
            float right=sample.right.empty()?value:std::fma(fraction,sample.right[b]-sample.right[a],sample.right[a]);
            output[frame*2]+=value*voice.left;output[frame*2+1]+=right*voice.right;voice.cursor+=step;
        }
    }
}
std::vector<SoundVoiceSnapshot> VehicleSoundScene::audibleSources() const {
    std::vector<SoundVoiceSnapshot> out;
    for(size_t instance=0;instance<patches.size();++instance)for(size_t layer=0;layer<patches[instance].voices.size();++layer){const auto& voice=patches[instance].voices[layer];if(!voice.active||(voice.left<=0&&voice.right<=0))continue;
        const auto& definition=scripts[instance]->layers[layer];out.push_back({0,instance,0,layer,"",definition.path,voice.left,voice.right,voice.pitch,voice.cursor,definition.loop});
    }return out;
}
size_t VehicleSoundScene::activeVoices() const {size_t n=0;for(auto& p:patches)for(auto& v:p.voices)n+=v.active;return n;}
}
