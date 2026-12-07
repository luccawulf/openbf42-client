// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.0): the C side of the Vision Pro replay volume. See replay_bridge.h.
#import <Foundation/Foundation.h>
#include "replay_bridge.h"
#include "game_mods.hpp"
#include "replay_recording.hpp"
#include "terrain.hpp"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>

namespace {
std::filesystem::path replayDataPath(){
    NSURL* documents=[NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    return std::filesystem::path(documents.fileSystemRepresentation)/"Data";
}
void copyError(const std::string& message,char* error,int errorSize){
    if(!error||errorSize<=0)return;
    const size_t n=std::min(message.size(),size_t(errorSize-1));
    std::memcpy(error,message.data(),n);error[n]=0;
}
// The installed mod a recording names: BattleView spells them in lower case (bf1942, xpack1, dc_final).
const bf::GameModDescriptor* findMod(const bf::GameModCatalog& catalog,const std::string& wanted){
    const auto key=bf::canonical(wanted.empty()?std::string("bf1942"):wanted);
    for(const auto& mod:catalog.mods())if(bf::canonical(mod.id)==key)return &mod;
    return nullptr;
}
std::filesystem::path findLevel(const bf::GameModActivation& active,const std::string& level){
    const auto key=bf::canonical(level);
    for(const auto& archive:active.levelArchives())if(bf::canonical(archive.stem().string())==key)return archive;
    return {};
}
}

struct OBRMap {
    OBRMapInfo info{};
    std::vector<float> heights;
    bf::Bytes atlas;
};
struct OBRReplay {
    bf::replay::Recording recording;
    std::string level,mod;
};

int openbf42ReplayMapAvailable(const char* mod,const char* level){
    try{
        const auto catalog=bf::GameModCatalog::discover(replayDataPath());
        const auto* found=findMod(catalog,mod?mod:"");
        if(!found)return 0;
        return findLevel(catalog.activate(found->id),level?level:"").empty()?0:1;
    }catch(const std::exception&){return 0;}
}

OBRMap* openbf42ReplayLoadMap(const char* mod,const char* level,uint32_t gridSide,char* error,int errorSize){
    try{
        if(gridSide<2||gridSide>1024)throw std::runtime_error("Unsupported terrain grid size");
        const auto catalog=bf::GameModCatalog::discover(replayDataPath());
        const auto* found=findMod(catalog,mod?mod:"");
        if(!found)throw std::runtime_error(std::string("The mod ")+(mod?mod:"")+" is not installed on this device");
        const auto active=catalog.activate(found->id);
        const auto archive=findLevel(active,level?level:"");
        if(archive.empty())throw std::runtime_error(std::string("The map ")+(level?level:"")+" is not installed on this device");
        bf::Vfs assets;active.mountLevel(assets,archive);
        const auto terrain=bf::Terrain::load(assets,archive.stem().string());
        auto map=std::make_unique<OBRMap>();
        map->info.side=gridSide;map->info.worldSize=terrain.worldSize;map->info.waterLevel=terrain.waterLevel;
        map->heights.resize(size_t(gridSide)*gridSide);
        float lowest=INFINITY,highest=-INFINITY;
        for(uint32_t z=0;z<gridSide;++z)for(uint32_t x=0;x<gridSide;++x){
            const float h=terrain.heightAt(terrain.worldSize*x/float(gridSide-1),terrain.worldSize*z/float(gridSide-1));
            map->heights[size_t(z)*gridSide+x]=h;lowest=std::min(lowest,h);highest=std::max(highest,h);
        }
        map->info.minHeight=lowest;map->info.maxHeight=highest;
        auto atlas=terrain.textureAtlas(assets);
        // Box-filter down to 2048 at most: plenty for a table-sized map.
        while(atlas.width>2048&&atlas.width==atlas.height&&atlas.width%2==0){
            bf::Image half{atlas.width/2,atlas.height/2,bf::Bytes(size_t(atlas.width/2)*(atlas.height/2)*4)};
            for(uint32_t y=0;y<half.height;++y)for(uint32_t x=0;x<half.width;++x)for(int c=0;c<4;++c){
                const auto at=[&](uint32_t px,uint32_t py){return unsigned(atlas.rgba[(size_t(py)*atlas.width+px)*4+c]);};
                half.rgba[(size_t(y)*half.width+x)*4+c]=uint8_t((at(x*2,y*2)+at(x*2+1,y*2)+at(x*2,y*2+1)+at(x*2+1,y*2+1)+2)/4);
            }
            atlas=std::move(half);
        }
        if(atlas.width!=atlas.height)throw std::runtime_error("The terrain colour map is not square");
        map->info.atlasSide=atlas.width;map->atlas=std::move(atlas.rgba);
        std::cout<<"[replay] map "<<archive.stem().string()<<": world "<<terrain.worldSize<<" m, heights "<<lowest<<".."<<highest
            <<", water "<<terrain.waterLevel<<", colour map "<<map->info.atlasSide<<std::endl;
        return map.release();
    }catch(const std::exception& e){
        std::cerr<<"[replay] the map could not be built: "<<e.what()<<std::endl;
        copyError(e.what(),error,errorSize);return nullptr;
    }
}
void openbf42ReplayMapInfo(const OBRMap* map,OBRMapInfo* info){if(map&&info)*info=map->info;}
const float* openbf42ReplayMapHeights(const OBRMap* map){return map?map->heights.data():nullptr;}
const uint8_t* openbf42ReplayMapAtlas(const OBRMap* map){return map?map->atlas.data():nullptr;}
void openbf42ReplayFreeMap(OBRMap* map){delete map;}

OBRReplay* openbf42ReplayOpen(const char* path,char* error,int errorSize){
    try{
        std::ifstream file(path?path:"",std::ios::binary);
        if(!file)throw std::runtime_error("The recording could not be opened");
        const std::string text((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
        auto replay=std::make_unique<OBRReplay>();
        replay->recording=bf::replay::Recording::parse(text);
        const auto& header=replay->recording.header();
        if(header.level.empty())throw std::runtime_error("The recording names no map");
        replay->level=header.level;replay->mod=header.mod;
        std::cout<<"[replay] "<<header.level<<" ("<<header.mod<<", "<<header.game<<"), "<<header.duration<<" s at "<<header.hz
            <<" Hz, "<<replay->recording.skippedLines()<<" lines skipped"<<std::endl;
        return replay.release();
    }catch(const std::exception& e){
        std::cerr<<"[replay] the recording could not be read: "<<e.what()<<std::endl;
        copyError(e.what(),error,errorSize);return nullptr;
    }
}
double openbf42ReplayDuration(const OBRReplay* replay){return replay?replay->recording.header().duration:0;}
const char* openbf42ReplayLevel(const OBRReplay* replay){return replay?replay->level.c_str():"";}
const char* openbf42ReplayMod(const OBRReplay* replay){return replay?replay->mod.c_str():"";}
int openbf42ReplayMarkers(const OBRReplay* replay,double t,OBRMarker* out,int max){
    if(!replay||!out||max<=0)return 0;
    int n=0;
    for(const auto& m:replay->recording.markersAt(t)){
        if(n==max)break;
        out[n++]={m.pose.x,m.pose.y,m.pose.z,m.pose.qx,m.pose.qy,m.pose.qz,m.pose.qw,m.team,int32_t(m.kind),m.pid,m.occupied?1:0,m.object};
    }
    return n;
}
int openbf42ReplayFlags(const OBRReplay* replay,double t,OBRFlag* out,int max){
    if(!replay||!out||max<=0)return 0;
    int n=0;
    for(const auto& f:replay->recording.flagsAt(t)){if(n==max)break;out[n++]={f.x,f.y,f.z,f.team};}
    return n;
}
void openbf42ReplayTickets(const OBRReplay* replay,double t,int32_t* team1,int32_t* team2){
    const auto tickets=replay?replay->recording.ticketsAt(t):std::pair<int,int>{-1,-1};
    if(team1)*team1=tickets.first;
    if(team2)*team2=tickets.second;
}
int openbf42ReplayShots(const OBRReplay* replay,double t0,double t1,OBRShot* out,int max){
    if(!replay||!out||max<=0)return 0;
    int n=0;
    for(const auto& s:replay->recording.shotsBetween(t0,t1)){if(n==max)break;out[n++]={s.x,s.y,s.z,s.dx,s.dy,s.dz,s.t};}
    return n;
}
void openbf42ReplayFree(OBRReplay* replay){delete replay;}
