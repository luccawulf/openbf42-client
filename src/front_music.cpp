// SPDX-License-Identifier: GPL-3.0-or-later
// Format references: FFmpeg libavformat/bink.c and libavcodec/binkaudio.c,
// Bink decoder by Peter Ross and Daniel Verkamp (LGPL-2.1-or-later).
#include "audio_test_output.hpp"
#include "front_music.hpp"
#include "object_sound_language.hpp"
#include "ai_startup.hpp"
#include "game_mods.hpp"
#include "binary.hpp"
#include <Accelerate/Accelerate.h>
#include <AudioToolbox/AudioToolbox.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <fstream>
#include <iterator>
#include <mutex>

namespace bf {
namespace {
uint32_t le32(const uint8_t* p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}
void readExactly(std::istream& in,void* data,size_t count){
    in.read(static_cast<char*>(data),count);demand(size_t(in.gcount())==count,"Truncated Bink audio file");
}
struct Bits {
    const Bytes& data;size_t bit=0;
    unsigned take(unsigned n){
        demand(n<=24&&bit<=data.size()*8&&n<=data.size()*8-bit,"Truncated Bink audio block");
        uint32_t word=0;
        const size_t byte=bit/8;
        for(size_t i=0;i<(bit%8+n+7)/8;++i)word|=uint32_t(data[byte+i])<<(8*i);
        const unsigned result=(word>>(bit%8))&((uint32_t(1)<<n)-1);
        bit+=n;return result;
    }
    float fractional(){
        const int power=int(take(5));const float magnitude=std::ldexp(float(take(23)),power-23);
        return take(1)?-magnitude:magnitude;
    }
};
const unsigned criticalHz[]={100,200,300,400,510,630,770,920,1080,1270,1480,1720,2000,2320,2700,3150,3700,4400,5300,6400,7700,9500,12000,15500,24500};
const unsigned runLengths[]={2,3,4,5,6,8,9,10,11,12,13,14,15,16,32,64};
}
struct BinkMusicStream::Impl {
    std::ifstream file;
    unsigned rate=0,channels=0,length=0,streams=0,overlap=0;
    bool dct=false,first=true;
    size_t frame=0,packetBit=0,readyIndex=0;
    std::vector<uint32_t> offsets;
    std::vector<unsigned> bands;
    std::array<float,96> quant{};
    Bytes packet;
    std::vector<float> coefficient,real,imag,reOut,imOut,decoded,ready;
    std::array<std::vector<float>,2> previous;
    vDSP_DFT_Setup transform=nullptr;
    explicit Impl(const std::filesystem::path& path):file(path,std::ios::binary){
        demand(file.is_open(),"Cannot open configured Bink music file");
        std::array<uint8_t,44> header;readExactly(file,header.data(),header.size());
        demand(header[0]=='B'&&header[1]=='I'&&header[2]=='K'&&std::string("fghi").find(char(header[3]))!=std::string::npos,
            "Unsupported Bink music container");
        const uint64_t size=uint64_t(le32(header.data()+4))+8;
        const auto frames=le32(header.data()+8);const auto tracks=le32(header.data()+40);
        demand(frames&&frames<=1000000&&tracks&&tracks<=256&&size<=std::filesystem::file_size(path)&&size<=UINT32_MAX,"Invalid Bink music index");
        Bytes table(12*tracks+4*size_t(frames));readExactly(file,table.data(),table.size());
        const uint8_t* format=table.data()+4*tracks;rate=format[0]+(unsigned(format[1])<<8);
        demand(rate>0,"Bink audio has zero sample rate");
        channels=(format[3]&0x20)?2:1;dct=(format[3]&0x10)!=0;
        streams=dct?channels:1;length=rate<22050?512:rate<44100?1024:2048;
        if(!dct)length*=channels;
        overlap=length/16;
        const unsigned nyquist=((dct?rate:rate*channels)+1)/2;
        bands.push_back(2);
        for(unsigned i=0;i<24&&criticalHz[i]<nyquist;++i)bands.push_back((criticalHz[i]*length/nyquist)&~1u);
        const float root=float((dct?std::sqrt(double(length)):2./std::sqrt(double(length)))/32768.);
        for(unsigned i=0;i<quant.size();++i)quant[i]=root*std::exp(float(i)*.15289164787221954f);
        offsets.reserve(frames+1);
        const uint32_t minOffset=44+uint32_t(table.size());
        for(unsigned i=0;i<frames;++i){
            const auto at=le32(table.data()+12*tracks+4*i)&~1u;
            demand(at>=minOffset&&at<size&&(offsets.empty()||at>offsets.back()),"Invalid Bink frame offset");
            offsets.push_back(at);
        }
        offsets.push_back(uint32_t(size));coefficient.resize(length);decoded.resize(length);
        real.resize(length/2);imag.resize(length/2);reOut.resize(length/2);imOut.resize(length/2);
        for(auto& p:previous)p.resize(overlap);
        transform=dct?vDSP_DCT_CreateSetup(nullptr,length,vDSP_DCT_III):vDSP_DFT_zrop_CreateSetup(nullptr,length,vDSP_DFT_INVERSE);
        demand(transform,"Cannot initialize Bink audio transform");
    }
    ~Impl(){if(transform)vDSP_DFT_DestroySetup(transform);}
    bool nextPacket(){
        while(frame+1<offsets.size()){
            const auto start=offsets[frame++];const size_t size=offsets[frame]-start;
            demand(size>=4,"Truncated Bink music frame");
            file.seekg(start);uint8_t header[4];readExactly(file,header,4);
            const auto count=le32(header);demand(count<=size-4,"Invalid Bink audio packet length");
            if(count<=4)continue;
            packet.resize(count);readExactly(file,packet.data(),count);packetBit=32;
            return true;
        }
        return false;
    }
    void transformBlock(){
        if(dct){
            coefficient[0]*=2;
            vDSP_DCT_Execute(transform,coefficient.data(),decoded.data());
            const float scale=2.f/length;
            vDSP_vsmul(decoded.data(),1,&scale,decoded.data(),1,length);
        }else{
            real[0]=coefficient[0];imag[0]=coefficient[1];
            for(unsigned k=1;k<length/2;++k){real[k]=coefficient[2*k];imag[k]=-coefficient[2*k+1];}
            vDSP_DFT_Execute(transform,real.data(),imag.data(),reOut.data(),imOut.data());
            for(unsigned k=0;k<length/2;++k){decoded[2*k]=.5f*reOut[k];decoded[2*k+1]=.5f*imOut[k];}
        }
    }
    bool block(){
        if(packetBit>=packet.size()*8&&!nextPacket())return false;
        Bits bits{packet,packetBit};
        if(dct)bits.take(2);
        ready.resize(streams*(length-overlap));readyIndex=0;
        for(unsigned ch=0;ch<streams;++ch){
            coefficient[0]=bits.fractional()*quant[0];coefficient[1]=bits.fractional()*quant[0];
            std::array<float,25> bandGain{};
            for(size_t b=0;b<bands.size();++b)bandGain[b]=quant[std::min(bits.take(8),95u)];
            size_t band=0;
            for(unsigned at=2;at<length;){
                const unsigned run=bits.take(1)?runLengths[bits.take(4)]:1;
                const unsigned end=std::min(length,at+8*run),width=bits.take(4);
                for(;at<end;++at){
                    while(band+1<bands.size()&&bands[band+1]<=at)++band;
                    const unsigned value=width?bits.take(width):0;
                    coefficient[at]=value?(bits.take(1)?-float(value):float(value))*bandGain[band]:0;
                }
            }
            transformBlock();
            if(!first){
                const float count=float(overlap*streams);
                for(unsigned i=0;i<overlap;++i){
                    const float j=float(i*streams+ch);
                    decoded[i]=(previous[ch][i]*(count-j)+decoded[i]*j)/count;
                }
            }
            std::copy(decoded.end()-overlap,decoded.end(),previous[ch].begin());
            for(unsigned i=0;i<length-overlap;++i)ready[i*streams+ch]=decoded[i];
        }
        first=false;packetBit=(bits.bit+31)&~size_t(31);
        demand(packetBit<=packet.size()*8,"Invalid Bink audio alignment");return true;
    }
};
BinkMusicStream::BinkMusicStream(const std::filesystem::path& p):impl_(std::make_unique<Impl>(p)){}
BinkMusicStream::~BinkMusicStream()=default;
unsigned BinkMusicStream::rate()const{return impl_->rate;}
unsigned BinkMusicStream::channels()const{return impl_->channels;}
size_t BinkMusicStream::read(float* out,size_t frames){
    auto& s=*impl_;demand(frames<=SIZE_MAX/s.channels,"Bink output buffer too large");
    size_t remaining=frames*s.channels;
    while(remaining){
        if(s.readyIndex==s.ready.size()&&!s.block())break;
        const size_t n=std::min(remaining,s.ready.size()-s.readyIndex);
        std::copy_n(s.ready.data()+s.readyIndex,n,out);out+=n;s.readyIndex+=n;remaining-=n;
    }
    return frames-remaining/s.channels;
}
void BinkMusicStream::rewind(){
    auto& s=*impl_;s.file.clear();s.frame=s.packetBit=s.readyIndex=0;s.packet.clear();s.ready.clear();s.first=true;
}
std::filesystem::path fileWithinMod(const std::filesystem::path& root,const std::string& name){
    auto path=root;
    const std::filesystem::path relative(canonical(name));
    if(relative.empty()||relative.is_absolute())return {};
    for(const auto& part:relative){
        if(part=="..")return {};
        if(part==".")continue;
        std::error_code ec;
        if(std::filesystem::exists(path/part,ec)){path/=part;continue;}
        bool found=false;
        for(const auto& entry:std::filesystem::directory_iterator(path,ec))
            if(canonical(entry.path().filename().string())==part.string()){path=entry.path();found=true;break;}
        if(!found)return {};
    }
    return path;
}
struct FrontMusic::Impl {
    ObjectSoundLanguageOptions language;
    std::array<std::filesystem::path,9> paths;
    std::filesystem::path modDirectory;
    std::optional<GameModActivation> gameMod;
    std::unique_ptr<BinkMusicStream> stream;
    AudioQueueRef queue=nullptr;
    std::atomic<bool> stopping{true};
    std::mutex errorMutex;std::string error;
    float volume=1.f,master=1.f;bool enabled=true,loop=true,menuMuted=false;int track=0;
    float gain(FrontMusicTrack selection) const {
        return menuMuted&&(selection==FrontMusicTrack::Menu||selection==FrontMusicTrack::Loading)?0.f:volume;
    }
    void applyGain(){
        if(queue&&AudioQueueSetParameter(queue,kAudioQueueParam_Volume,gain(FrontMusicTrack(track)))!=noErr)
            fail("Could not update music volume");
    }
    void fail(const std::string& message){std::lock_guard<std::mutex> l(errorMutex);error=message;}
    static void output(void* owner,AudioQueueRef queue,AudioQueueBufferRef buffer){
        auto& self=*static_cast<Impl*>(owner);
        if(self.stopping.load())return;
        try{self.enqueue(queue,buffer);}
        catch(const std::exception& e){
            self.fail(e.what());self.stopping=true;
            AudioQueueStop(queue,false);
        }
    }
    void enqueue(AudioQueueRef q,AudioQueueBufferRef buffer){
        const unsigned channels=stream->channels();
        auto* pcm=static_cast<float*>(buffer->mAudioData);
        const size_t capacity=buffer->mAudioDataBytesCapacity/(channels*sizeof(float));
        size_t done=stream->read(pcm,capacity);
        while(loop&&done<capacity){
            stream->rewind();
            const size_t n=stream->read(pcm+done*channels,capacity-done);
            demand(n>0,"Bink music track has no audio frames");
            done+=n;
        }
        if(!done)return;
        buffer->mAudioDataByteSize=UInt32(done*channels*sizeof(float));
        if(!stopping.load())demand(enqueueOutput(q,buffer)==noErr,"Could not enqueue menu music");
    }
    void stop(){
        stopping=true;
        if(queue){AudioQueueStop(queue,true);AudioQueueDispose(queue,true);queue=nullptr;}
        stream.reset();track=0;
    }
    ~Impl(){stop();}
};
FrontMusic::FrontMusic():impl_(std::make_unique<Impl>()){}
FrontMusic::~FrontMusic()=default;
bool FrontMusic::configure(const std::filesystem::path& root){
    auto& s=*impl_;s.stop();s.paths={};s.language={};s.modDirectory=root;s.gameMod.reset();s.enabled=true;s.fail({});
    try{
        const std::array<std::string,7> commands={"","game.setmenumusicfilename","game.setloadmusicfilename",
            "game.setwinmusicfilename","game.setlosemusicfilename","game.setcampaignlosemusicfilename","game.setdebriefingmusicfilename"};
        float master=1.f,music=1.f;bool musicOn=true,soundOn=true;
        AiStartupConsole con([&](const std::string& name)->std::optional<std::string>{
            std::ifstream in(fileWithinMod(root,name));if(!in)return {};
            return std::string(std::istreambuf_iterator<char>(in),{});
        },[&](const AiStartupCommand& command){
            const auto name=canonical(command.name);
            if(name=="game.setlocalizeddialog")return s.language.dispatch(command);
            auto match=std::find(commands.begin()+1,commands.end(),name);
            if(match!=commands.end()){
                if(command.args.size()!=1)return AiStartupCommandResult{AiStartupCommandStatus::Rejected,"Music filename requires one value"};
                s.paths.at(size_t(match-commands.begin()))=fileWithinMod(root,command.args[0]);
            }
            if(command.args.size()==1){
                const auto& value=command.args.front();
                if(name=="game.setmastervolume")master=std::clamp(std::stof(value)/100.f,0.f,1.f);
                if(name=="game.setmenumusicvolume")music=std::clamp(std::stof(value)/100.f,0.f,1.f);
                if(name=="game.setmusiconoff")musicOn=std::stoi(value)!=0;
                if(name=="game.setdisablesound")soundOn=std::stoi(value)==0;
            }
            return AiStartupCommandResult{AiStartupCommandStatus::Applied,{}};
        });
        con.relativePaths=true;
        demand(con.run({"init.con"})&&con.diagnostics.empty(),"Cannot read the active mod's music configuration");
        // Stock high/medium/low sound presets share these music settings.
        // Per-profile commands override them when the installation has a profile.
        con.run({"settings/default/soundhigh.con"});
        con.run({"settings/sound.con"});
        s.volume=master*music;s.master=soundOn?master:0.f;s.enabled=musicOn&&soundOn;
        return true;
    }catch(const std::exception& e){s.fail(e.what());return false;}
}
bool FrontMusic::configure(const GameModActivation& mod){
    auto& s=*impl_;s.stop();s.paths={};s.language={};s.modDirectory=mod.mod().directory;s.gameMod=mod;s.enabled=true;s.fail({});
    try{
        for(size_t i=0;i<mod.mod().music.size();++i)
            if(!mod.mod().music[i].empty())s.paths[i+1]=mod.resolveFile(mod.mod().music[i]);
        float master=1.f,music=1.f;bool musicOn=true,soundOn=true;
        AiStartupConsole console([&](const std::string& name)->std::optional<std::string>{
            const auto path=mod.resolveFile(name);std::ifstream input(path);if(!input)return {};
            return std::string(std::istreambuf_iterator<char>(input),{});
        },[&](const AiStartupCommand& command){
            const auto name=canonical(command.name);
            if(name=="game.setlocalizeddialog")return s.language.dispatch(command);
            if(command.args.size()==1){const auto& value=command.args[0];
                if(name=="game.setmastervolume")master=std::clamp(std::stof(value)/100.f,0.f,1.f);
                if(name=="game.setmenumusicvolume")music=std::clamp(std::stof(value)/100.f,0.f,1.f);
                if(name=="game.setmusiconoff")musicOn=std::stoi(value)!=0;
                if(name=="game.setdisablesound")soundOn=std::stoi(value)==0;
            }
            return AiStartupCommandResult{AiStartupCommandStatus::Applied,{}};
        });
        console.relativePaths=true;console.run({"settings/default/soundhigh.con"});console.run({"settings/sound.con"});
        s.volume=master*music;s.master=soundOn?master:0.f;s.enabled=musicOn&&soundOn;return true;
    }catch(const std::exception& error){s.fail(error.what());return false;}
}
bool FrontMusic::play(FrontMusicTrack track){
    auto& s=*impl_;
    if(playing(track))return true;
    s.stop();s.fail({});
    try{
        if(track==FrontMusicTrack::Intro&&s.gameMod)
            s.paths.at(size_t(track))=s.gameMod->resolveFile(s.gameMod->mod().introMovie);
        const auto& path=s.paths.at(size_t(track));
        if(path.empty()||!s.enabled)return true; // Retail null handle: selecting an omitted track is silent.
        s.stream=std::make_unique<BinkMusicStream>(path);const auto channels=s.stream->channels();
        AudioStreamBasicDescription fmt{};
        fmt.mSampleRate=s.stream->rate();fmt.mFormatID=kAudioFormatLinearPCM;
        fmt.mFormatFlags=kAudioFormatFlagIsFloat|kAudioFormatFlagIsPacked|kAudioFormatFlagsNativeEndian;
        fmt.mBytesPerPacket=fmt.mBytesPerFrame=UInt32(channels*sizeof(float));
        fmt.mFramesPerPacket=1;fmt.mChannelsPerFrame=channels;fmt.mBitsPerChannel=32;
        demand(AudioQueueNewOutput(&fmt,Impl::output,&s,nullptr,nullptr,0,&s.queue)==noErr,"Could not create menu music output");
        s.loop=track!=FrontMusicTrack::Intro;s.stopping=false;
        for(unsigned i=0;i<3;++i){
            AudioQueueBufferRef b=nullptr;
            demand(AudioQueueAllocateBuffer(s.queue,2048*fmt.mBytesPerFrame,&b)==noErr,"Could not allocate menu music buffer");
            s.enqueue(s.queue,b);
        }
        demand(AudioQueueSetParameter(s.queue,kAudioQueueParam_Volume,s.gain(track))==noErr,"Could not set menu volume");
        demand(AudioQueueStart(s.queue,nullptr)==noErr,"Could not start menu music");
        s.track=int(track);return true;
    }catch(const std::exception& e){s.stop();s.fail(e.what());return false;}
}
bool FrontMusic::playLevel(const std::string& relativeFilename){
    auto& s=*impl_;
    auto& selected=s.paths.at(size_t(FrontMusicTrack::Level));
    const auto path=s.gameMod?s.gameMod->resolveFile(relativeFilename):fileWithinMod(s.modDirectory,relativeFilename);
    if(path!=selected&&s.track==int(FrontMusicTrack::Level))s.stop();
    selected=path;
    return play(FrontMusicTrack::Level);
}
bool FrontMusic::playing()const{return !impl_->stopping.load();}
bool FrontMusic::playing(FrontMusicTrack track) const{return playing()&&impl_->track==int(track);}
void FrontMusic::stop(){impl_->stop();}
void FrontMusic::setVolume(float value){
    auto& s=*impl_;s.volume=std::isfinite(value)?std::clamp(value,0.f,1.f):0.f;
    s.applyGain();
}
void FrontMusic::setLevels(float music,float effects){
    impl_->master=std::clamp(effects,0.f,1.f);impl_->enabled=true;setVolume(music); // a silent track keeps its place
}
void FrontMusic::setMenuMuted(bool muted){
    impl_->menuMuted=muted;impl_->applyGain();
}
float FrontMusic::playbackVolume()const{
    Float32 gain=0;
    if(impl_->queue)demand(AudioQueueGetParameter(impl_->queue,kAudioQueueParam_Volume,&gain)==noErr,"Could not read music volume");
    return gain;
}
float FrontMusic::effectsVolume()const{return impl_->master;}
float FrontMusic::configuredMusicVolume()const{return impl_->enabled?impl_->volume:0.f;}
const ObjectSoundLanguageOptions& FrontMusic::soundLanguageOptions()const{return impl_->language;}
std::string FrontMusic::lastError()const{
    std::lock_guard<std::mutex> lock(impl_->errorMutex);return impl_->error;
}
}
