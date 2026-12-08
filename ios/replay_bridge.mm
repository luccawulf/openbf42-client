// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.0): the C side of the Vision Pro replay volume. See replay_bridge.h.
#import <Foundation/Foundation.h>
#include <mach/mach.h>
#include "replay_bridge.h"
#include "replay_models.h"
#include "dds.hpp"
#include "environment.hpp"
#include "game_mods.hpp"
#include "menu_font.hpp"
#include "object_lightmaps.hpp"
#include "texture_archives.hpp"
#include "player_score.hpp"
#include "radio_message.hpp"
#include "replay_camera.hpp"
#include "replay_ctf.hpp"
#include "replay_recording.hpp"
#include "replay_spectator.hpp"
#include "replay_statics.hpp"
#include "scene.hpp"
#include "spawn_map.hpp"
#include "terrain.hpp"
#include "terrain_patch_textures.hpp"
#include "water_tile.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>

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
    // The ground (0.22.8): pictures first, then the flat fill when some cells have no tile.
    struct GroundPiece {bf::replay::GroundChunk cells;uint32_t width=0,height=0;bf::Bytes pixels;bf::replay::StaticBatch mesh;};
    std::vector<GroundPiece> ground;
    OBRGroundInfo groundInfo{};
    bf::Image detail;                 // the level's detail texture, empty when it has none
    std::vector<bf::replay::StaticBatch> batches;
    std::vector<int> batchTextures;   // index into textures, -1 untextured
    std::vector<bf::Image> textures;
    std::vector<uint8_t> textureAlpha; // per texture: 1 when some pixel is not opaque (0.22.8)
    mutable std::vector<std::optional<bf::Bytes>> masks; // per texture, made when first asked for (0.22.8); empty when opaque
    bf::Image water;
    float waterTile=32,waterRGB[3]={0.16f,0.36f,0.52f};
    bf::Bytes waterNormals;uint32_t waterNormalSide=0; // the Enhanced water's wave tile as a normal map
    bf::Bytes lightmap;uint32_t lightmapSide=0;        // the buildings' lightmaps in one atlas (0.22.6)
    float fogStart=75,fogEnd=500,fogRGB[3]={1,1,1};    // the level's fog (init.con), for the Fog switch (0.22.7)
    bf::Image flagIcons[3][2];                         // per team: the map's flag (flag_<nation>), the carrier's (Icon_flag_<nation>)
    float viewDistance=500;                            // game.setViewDistance (0.22.9), for the camera window's far plane
    // The level's sky (0.22.9): the dome's parts in the table's handedness, turned as the game turns it, and their textures.
    struct SkyPart {std::vector<float> positions,uvs;std::vector<uint32_t> indices;int texture=-1;};
    std::vector<SkyPart> sky;
    std::vector<bf::Image> skyTextures;
    float skyHeight=0,skyRadius=0;
};

namespace {
bf::Image decodeTexture(const bf::Bytes& bytes,const std::string& path,uint32_t largestSide){
    if(path.size()>=4&&bf::canonical(path.substr(path.size()-4))==".tga"){
        auto image=bf::decodeMenuTGA(bytes);
        while(image.width>largestSide&&image.width%2==0&&image.height%2==0){ // halve by box filter
            bf::Image half{image.width/2,image.height/2,bf::Bytes(size_t(image.width/2)*(image.height/2)*4)};
            for(uint32_t y=0;y<half.height;++y)for(uint32_t x=0;x<half.width;++x)for(int c=0;c<4;++c){
                const auto at=[&](uint32_t px,uint32_t py){return unsigned(image.rgba[(size_t(py)*image.width+px)*4+c]);};
                half.rgba[(size_t(y)*half.width+x)*4+c]=uint8_t((at(x*2,y*2)+at(x*2+1,y*2)+at(x*2,y*2+1)+at(x*2+1,y*2+1)+2)/4);
            }
            image=std::move(half);
        }
        return image;
    }
    return bf::decodeDDS(bytes,largestSide);
}
bf::Image decodeTexture(bf::Vfs& assets,const std::string& path,uint32_t largestSide){
    return decodeTexture(assets.read(path),path,largestSide);
}
// A texture file's largest side from its header (DDS: height at 12, width at 16; TGA: width at 12, height at 14), 0 if unknown.
uint32_t textureFileSide(const bf::Bytes& bytes,const std::string& path){
    const auto u32=[&](size_t p){return uint32_t(bytes[p])|uint32_t(bytes[p+1])<<8|uint32_t(bytes[p+2])<<16|uint32_t(bytes[p+3])<<24;};
    if(path.size()>=4&&bf::canonical(path.substr(path.size()-4))==".tga")
        return bytes.size()>=18?std::max(uint32_t(bytes[12])|uint32_t(bytes[13])<<8,uint32_t(bytes[14])|uint32_t(bytes[15])<<8):0;
    return bytes.size()>=128&&u32(0)==0x20534444?std::max(u32(12),u32(16)):0;
}
// The game's light baked onto each building (object_lightmaps.hpp, as viewer.mm loadObjectLightmaps
// reads it): one shade picture per building and the level's palette, packed into one atlas.
struct LightmapReader {
    std::string prefix;std::vector<uint8_t> palette;
    std::map<std::string,std::optional<bf::replay::LightmapTile>> loaded;
    bf::replay::LightmapAtlas atlas{16,128}; // 255 buildings at 128 texels each, a 2048 atlas
    LightmapReader(bf::Vfs& assets,const bf::Terrain& terrain){
        prefix=bf::canonical(terrain.prefix);if(!prefix.empty()&&prefix.back()!='/')prefix+='/';
        const auto base=prefix+"objectlightmaps/palette";const bool pal=assets.contains(base+".pal");
        if(pal||assets.contains(base+".act"))palette=bf::decodeLightmapPalette(assets.read(base+(pal?".pal":".act")),pal);
    }
    const bf::replay::LightmapTile* tileFor(bf::Vfs& assets,const bf::Instance& instance,bool lit){
        if(palette.empty()||!lit)return nullptr;
        const auto at=instance.matrix.columns[3];
        const auto file=bf::objectLightmapFile(prefix,instance.geometry,at.x,at.y,at.z);
        auto found=loaded.find(file);
        if(found==loaded.end()){
            std::optional<bf::replay::LightmapTile> tile;
            if(assets.contains(file)){
                const auto shades=bf::decodeObjectLightmap(assets.read(file),256);
                if(!shades.empty())tile=atlas.add(bf::replay::lightmapColours(shades,palette),256);
            }
            found=loaded.emplace(file,tile).first;
        }
        return found->second?&*found->second:nullptr;
    }
};
// The level's static objects as batches (Scene::load, as the game's renderer groups them).
void loadStatics(OBRMap& map,bf::Vfs& assets,const bf::Terrain& terrain){
    const auto scene=bf::Scene::load(assets,terrain.prefix,&terrain);
    std::map<bf::replay::BatchKey,bf::replay::StaticBatch> grouped;
    const bf::replay::TableFrame frame{terrain.worldSize/2,map.info.minHeight};
    size_t instances=0,swaying=0,windy=0,trees=0,cards=0;
    std::vector<bf::replay::VertexIn> vertices;
    LightmapReader lightmaps(assets,terrain);
    for(const auto& instance:scene.instances){
        if(instance.moving||instance.bfvForest)continue;
        const auto mesh=scene.meshes.find(instance.mesh);
        if(mesh==scene.meshes.end())continue;
        float m[16];
        for(int c=0;c<4;++c)for(int r=0;r<4;++r)m[c*4+r]=instance.matrix.columns[c][r];
        const auto* tile=lightmaps.tileFor(assets,instance,mesh->second.objectLightmap);
        // A tree the game sways (0.22.8): the template's swayEnable, and the level's TreeRenderer.swayEnable.
        bf::replay::TreeSwayIn sway;
        const bool sways=scene.treeSwayEnabled&&instance.treeSway.has_value();
        if(instance.treeSway){
            ++trees;
            const auto& s=*instance.treeSway;
            sway.dirX=s.direction.x;sway.dirY=s.direction.y;sway.rangeDegrees=s.rangeDegrees;sway.primaryRate=s.primaryRate;
            sway.phase=s.phasesAndSpeed.x;sway.speed=s.phasesAndSpeed.z;
            if(sways)++swaying;
            if(sways&&s.hasSecondaryRate&&s.windFactor!=0)++windy;
        }
        // A leaf card's corner is its sprite offset times the placement's x and y scale (viewer.mm sceneryVertices).
        const float scaleX=std::sqrt(m[0]*m[0]+m[1]*m[1]+m[2]*m[2]),scaleY=std::sqrt(m[4]*m[4]+m[5]*m[5]+m[6]*m[6]);
        for(const auto& part:mesh->second.parts){
            vertices.clear();vertices.reserve(part.vertices.size());
            bool card=false;
            for(const auto& v:part.vertices){
                vertices.push_back({v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z,v.uv.x,v.uv.y,v.lightmapUv.x,v.lightmapUv.y,
                                    v.spriteOffset.x*scaleX,v.spriteOffset.y*scaleY});
                card|=v.spriteOffset.x!=0||v.spriteOffset.y!=0;
            }
            bf::replay::BatchKey key;key.texture=part.texture;key.alphaTest=part.alphaTest&&!part.texture.empty();
            key.alphaRef=part.alphaTestRef;key.twoSided=part.twoSided;key.transparent=part.transparent;key.sway=sways;key.card=card;
            bf::replay::addStaticPart(grouped,key,vertices,part.indices,m,frame,part.transparent?nullptr:tile,sways?&sway:nullptr);
            if(card)cards+=part.indices.size()/6; // two triangles a card
        }
        ++instances;
    }
    if(lightmaps.atlas.used()>0){
        map.lightmap=lightmaps.atlas.pixels();map.lightmapSide=uint32_t(lightmaps.atlas.side());
        std::cout<<"[replay] lightmaps: "<<lightmaps.atlas.used()<<" buildings"<<std::endl;
    }
    if(trees>0||cards>0){
        std::cout<<"[replay] trees: "<<trees<<" that sway in the game, "<<swaying<<" swaying here"
            <<(scene.treeSwayEnabled?"":" (the level turns sway off: TreeRenderer.swayEnable 0)");
        if(windy)std::cout<<", "<<windy<<" without their wind's second wave";
        std::cout<<"; "<<cards<<" leaf cards facing the viewer"<<std::endl;
    }
    // The textures (0.22.8): each at its own size up to 1024 px while the level's total holds within the budget, those
    // covering the most of the map first (replay_statics.hpp buildingTextureSide); 0.22.7 held all to 512.
    std::map<std::string,double> area;
    for(const auto& [key,batch]:grouped)if(!key.texture.empty()&&!batch.indices.empty())area[key.texture]+=bf::replay::batchArea(batch);
    std::vector<std::pair<double,std::string>> order;
    for(const auto& [name,metres]:area)order.emplace_back(metres,name);
    std::sort(order.begin(),order.end(),[](const auto& a,const auto& b){return a.first!=b.first?a.first>b.first:a.second<b.second;});
    std::map<std::string,int> textureIndex;
    uint64_t spent=0,atFloor=0;size_t full=0,held=0,alphas=0;std::map<uint32_t,uint32_t> ownSides;
    for(size_t i=0;i<order.size();++i){
        const auto& name=order[i].second;
        int index=-1;
        try{
            const auto bytes=assets.read(name);
            const uint32_t own=textureFileSide(bytes,name);
            ++ownSides[own];
            const uint32_t side=own?bf::replay::buildingTextureSide(own,spent,order.size()-1-i):bf::replay::buildingTextureFloor;
            auto image=decodeTexture(bytes,name,side);
            if(image.width&&image.height&&image.rgba.size()==size_t(image.width)*image.height*4){
                spent+=bf::replay::textureCost(image.width,image.height);
                const uint32_t floorSide=std::min(own?own:side,bf::replay::buildingTextureFloor);
                atFloor+=bf::replay::textureCost(std::min(image.width,floorSide),std::min(image.height,floorSide));
                if(std::max(image.width,image.height)<std::min(own,bf::replay::buildingTextureMost))++held;
                else if(std::max(image.width,image.height)>bf::replay::buildingTextureFloor)++full;
                bool alpha=false;
                for(size_t a=3;a<image.rgba.size();a+=4)if(image.rgba[a]!=255){alpha=true;break;}
                alphas+=alpha?1:0;
                map.textureAlpha.push_back(alpha?1:0);
                map.masks.emplace_back();
                map.textures.push_back(std::move(image));index=int(map.textures.size())-1;
            }
        }catch(const std::exception& e){std::cout<<"[replay] texture "<<name<<": "<<e.what()<<std::endl;}
        textureIndex.emplace(name,index);
    }
    size_t triangles=0,swayBatches=0,cardBatches=0;
    for(auto& [key,batch]:grouped){
        if(batch.indices.empty())continue;
        swayBatches+=key.sway&&!key.card?1:0;cardBatches+=key.card?1:0;
        const auto found=key.texture.empty()?textureIndex.end():textureIndex.find(key.texture);
        triangles+=batch.indices.size()/3;
        map.batchTextures.push_back(found==textureIndex.end()?-1:found->second);
        map.batches.push_back(std::move(batch));
    }
    std::cout<<"[replay] statics: "<<instances<<" instances, "<<map.batches.size()<<" batches ("<<swayBatches<<" swaying, "
        <<cardBatches<<" of leaf cards), "<<triangles<<" triangles"<<std::endl;
    std::cout<<"[replay] building textures: "<<map.textures.size()<<" ("<<alphas<<" with cut-outs), in the files";
    for(const auto& [s,n]:ownSides)std::cout<<" "<<n<<"x"<<s;
    std::cout<<"; "<<full<<" kept above 512 px, "<<held<<" held below their own size by the budget; "<<(spent>>20)<<" MB with mipmaps of a "
        <<(bf::replay::buildingTextureBudget>>20)<<" MB budget (0.22.7's 512 px cap: "<<(atFloor>>20)<<" MB)"<<std::endl;
}
// The level's sky (0.22.9), as viewer.mm draws it: init/skyandsun.con's dome, turned by Sky.setRotAngle about the up
// axis and raised by its height offset over the eye. Its pictures at up to 2048 px (the dome fills the view).
void loadSky(OBRMap& map,bf::Vfs& assets,const bf::Terrain& terrain){
    const auto sky=bf::SkyAppearance::load(assets,terrain.prefix);
    const bf::M4 turn=bf::transform(bf::V3{0,0,0},bf::V3{sky.rotationDegrees,0,0});
    std::map<std::string,int> textures;
    size_t triangles=0;
    for(const auto& part:sky.mesh.parts){
        if(part.vertices.empty()||part.indices.size()<3)continue;
        OBRMap::SkyPart out;
        out.positions.reserve(part.vertices.size()*3);out.uvs.reserve(part.vertices.size()*2);
        for(const auto& v:part.vertices){
            const simd::float4 p=simd_mul(turn,simd::float4{v.position.x,v.position.y,v.position.z,1});
            out.positions.insert(out.positions.end(),{p.x,p.y,-p.z});
            out.uvs.insert(out.uvs.end(),{v.uv.x,v.uv.y});
            const float r=std::sqrt(p.x*p.x+p.y*p.y+p.z*p.z);
            if(std::isfinite(r))map.skyRadius=std::max(map.skyRadius,r);
        }
        for(const auto index:part.indices)if(index<part.vertices.size())out.indices.push_back(index);
        out.indices.resize(out.indices.size()/3*3);
        if(!part.texture.empty()){
            auto known=textures.find(part.texture);
            if(known==textures.end()){
                int index=-1;
                try{
                    auto image=decodeTexture(assets,part.texture,2048);
                    if(image.width&&image.height&&image.rgba.size()==size_t(image.width)*image.height*4){
                        map.skyTextures.push_back(std::move(image));index=int(map.skyTextures.size())-1;
                    }
                }catch(const std::exception& e){std::cout<<"[replay] sky texture "<<part.texture<<": "<<e.what()<<std::endl;}
                known=textures.emplace(part.texture,index).first;
            }
            out.texture=known->second;
        }
        triangles+=out.indices.size()/3;
        map.sky.push_back(std::move(out));
    }
    map.skyHeight=std::isfinite(sky.heightOffset)?sky.heightOffset:0;
    std::cout<<"[replay] sky: "<<sky.meshPath<<", "<<map.sky.size()<<" parts, "<<triangles<<" triangles, "<<map.skyTextures.size()
        <<" textures, radius "<<map.skyRadius<<" m, turned "<<sky.rotationDegrees<<" degrees, raised "<<map.skyHeight<<" m"<<std::endl;
}
void loadWater(OBRMap& map,bf::Vfs& assets,const bf::Terrain& terrain){
    auto look=bf::WaterAppearance::load(assets.text(terrain.prefix+"/init.con"));
    look.resolveTextures(assets,terrain.prefix);
    if(std::isfinite(look.tile1)&&look.tile1>0)map.waterTile=look.tile1;
    map.waterRGB[0]=look.deep.x;map.waterRGB[1]=look.deep.y;map.waterRGB[2]=look.deep.z;
    if(!look.layer1.empty())map.water=decodeTexture(assets,look.layer1,256);
}
// The same 64-wave tile the game's Enhanced water uses (made by the app, nothing from the game).
void loadWaterWaves(OBRMap& map){
    const auto tile=bf::waterWaveTile(256);
    if(tile.empty())return;
    map.waterNormals=bf::replay::waterNormals(tile.front().rgba,bf::waterTileSlopeRange);
    map.waterNormalSide=map.waterNormals.empty()?0:tile.front().width;
}
// The ground (0.22.8). The tiles are found as Terrain::textureAtlas finds them (PatchTerrain::init: texBaseName and
// "XXxZZ.dds" from the texture offset) but kept at up to their own size (retail: 1024 px) in chunks
// (replay_statics.hpp groundPlan) instead of 256 px in one atlas; a cell without a tile keeps the game's flat green.
// Each chunk gets its piece of the terrain mesh; the level's detail texture goes with them.
void loadGround(OBRMap& map,bf::Vfs& assets,const bf::Terrain& terrain,uint32_t cells){
    if(cells<1||cells>32)throw std::runtime_error("Unsupported terrain texture grid");
    const auto integer=[](float offset){
        if(!std::isfinite(offset)||offset!=std::trunc(offset)||double(offset)<INT32_MIN||double(offset)>INT32_MAX)
            throw std::runtime_error("Invalid integer terrain texture offset");
        return int32_t(offset);
    };
    const auto u32=[](const bf::Bytes& b,size_t p){return uint32_t(b[p])|uint32_t(b[p+1])<<8|uint32_t(b[p+2])<<16|uint32_t(b[p+3])<<24;};
    std::vector<uint8_t> present(size_t(cells)*cells,0);
    // Only each tile's path and side are kept from this first read: a 256-cell map's files would hold 175 to 700 MB
    // at once. Each is read again for its chunk (0.22.8 review).
    std::vector<std::string> files(size_t(cells)*cells);
    std::map<uint32_t,uint32_t> sizes; // a tile's side in the files -> how many
    uint32_t largest=0,tiles=0,looked=0;
    bf::visitTerrainPatchTextures(cells,integer(terrain.texOffsetX),integer(terrain.texOffsetY),terrain.textureBase,
                                  [&](auto dx,auto dz,const auto& name){
        ++looked;
        const auto path=name+".dds";
        if(!assets.contains(path))return;
        const auto bytes=assets.read(path);
        if(bytes.size()<128||u32(bytes,0)!=0x20534444)return; // "DDS ", then the header: height at 12, width at 16
        const uint32_t side=std::max(u32(bytes,12),u32(bytes,16));
        if(side==0)return;
        const size_t at=size_t(dz)*cells+dx;
        present[at]=1;files[at]=path;
        largest=std::max(largest,side);++tiles;++sizes[side];
    });
    const auto plan=bf::replay::groundPlan(cells,present,largest);
    const uint32_t side=plan.tileSide;
    const float cellMetres=terrain.worldSize/float(cells);
    const bf::replay::TableFrame frame{terrain.worldSize/2,map.info.minHeight};
    const uint32_t gridSide=map.info.side;
    uint64_t pictureBytes=0;uint32_t broken=0;
    OBRMap::GroundPiece fill;fill.width=fill.height=1;fill.pixels.assign(bf::replay::groundFill,bf::replay::groundFill+4);
    for(const auto& chunk:plan.chunks){
        if(!chunk.picture){bf::replay::addGroundPiece(fill.mesh,map.heights,gridSide,terrain.worldSize,frame,cells,chunk);continue;}
        OBRMap::GroundPiece piece;piece.cells=chunk;
        piece.width=(chunk.x1-chunk.x0)*side;piece.height=(chunk.z1-chunk.z0)*side;
        piece.pixels.resize(size_t(piece.width)*piece.height*4);
        for(size_t i=0;i<piece.pixels.size();i+=4)std::copy_n(bf::replay::groundFill,4,&piece.pixels[i]);
        for(uint32_t z=chunk.z0;z<chunk.z1;++z)for(uint32_t x=chunk.x0;x<chunk.x1;++x){
            const auto& file=files[size_t(z)*cells+x];
            if(file.empty())continue;
            try{
                const auto image=bf::decodeDDS(assets.read(file),side); // the first mip level within the side: no full decode of big tiles
                if(image.rgba.size()==size_t(image.width)*image.height*4)
                    bf::replay::placeTile(piece.pixels,piece.width,(x-chunk.x0)*side,(z-chunk.z0)*side,side,image.rgba.data(),image.width,image.height);
                else ++broken;
            }catch(const std::exception& e){++broken;std::cout<<"[replay] ground tile "<<x<<","<<z<<": "<<e.what()<<std::endl;}
        }
        bf::replay::addGroundPiece(piece.mesh,map.heights,gridSide,terrain.worldSize,frame,cells,chunk);
        pictureBytes+=piece.pixels.size();
        map.ground.push_back(std::move(piece));
    }
    if(!fill.mesh.indices.empty()){fill.cells={0,0,cells,cells,false};map.ground.push_back(std::move(fill));}
    try{ // the detail texture the game multiplies in (PatchTerrain: detailTexName, its missing-file fallback)
        const auto path=terrain.detailTextureAsset(assets);
        if(!path.empty()&&assets.contains(path))map.detail=decodeTexture(assets,path,1024);
        if(map.detail.rgba.size()!=size_t(map.detail.width)*map.detail.height*4||map.detail.width==0)map.detail={};
        std::cout<<"[replay] ground detail: "<<(map.detail.width?path:std::string("none"))<<" "<<map.detail.width<<" px, every 16 m"<<std::endl;
    }catch(const std::exception& e){map.detail={};std::cout<<"[replay] no ground detail: "<<e.what()<<std::endl;}
    map.info.atlasSide=side;
    map.groundInfo={cells,uint32_t(map.ground.size()),side,largest,tiles,looked-tiles,cellMetres,terrain.worldSize/16};
    // Why one map looked worse than another in 0.22.7: its cells' pixels then, from the 256 px atlas, halved past 2048.
    uint32_t before=cells*256;while(before>2048)before/=2;
    const float beforeCell=float(before/cells),afterCell=float(side);
    std::cout<<"[replay] ground: "<<cells<<"x"<<cells<<" cells of "<<cellMetres<<" m, "<<tiles<<" tiles";
    if(looked>tiles)std::cout<<" ("<<looked-tiles<<" missing: flat green)";
    if(broken)std::cout<<" ("<<broken<<" unreadable)";
    std::cout<<", in the files";
    for(const auto& [s,n]:sizes)std::cout<<" "<<n<<"x"<<s<<" px";
    std::cout<<"; kept at "<<side<<" px a cell, "<<cellMetres/afterCell<<" m a pixel (0.22.7: "<<beforeCell<<" px, "
        <<cellMetres/beforeCell<<" m); "<<map.ground.size()<<" chunks, "<<(pictureBytes>>20)<<" MB of pictures, "
        <<((pictureBytes*4/3)>>20)<<" MB with mipmaps (0.22.7: "<<((uint64_t(before)*before*4*4/3)>>20)<<" MB)"<<std::endl;
    if(terrain.landscape)std::cout<<"[replay] ground: a mesh landscape level; its own parts are not drawn, the colour map's cells instead"<<std::endl;
}
}
struct OBRReplay {
    bf::replay::Recording recording;
    std::string level,mod;
    std::vector<std::pair<uint32_t,std::string>> flagNames; // every control point the round names
    std::vector<std::pair<int,std::string>> players;        // every player the round names, by pid
    bf::replay::ScoreWeights weights;                       // the mode's points (openbf42ReplayPrepare)
    mutable std::vector<bf::replay::LogLine> log;           // the last openbf42ReplayLog answer
    mutable std::vector<std::pair<int,std::string>> said;   // the last openbf42ReplayRadioSaid answer
    bf::replay::CtfTimeline ctf;                            // where the CTF flags are (0.22.7)
};

int openbf42ReplayMapAvailable(const char* mod,const char* level){
    try{
        const auto catalog=bf::GameModCatalog::discover(replayDataPath());
        const auto* found=findMod(catalog,mod?mod:"");
        if(!found)return 0;
        return findLevel(catalog.activate(found->id),level?level:"").empty()?0:1;
    }catch(const std::exception&){return 0;}
}

// The replay's own Original/HD choice while its archives mount; the game's choice is put back after.
struct TextureChoiceScope {
    bf::TextureArchiveChoice saved;
    explicit TextureChoiceScope(bool hd):saved(bf::textureArchiveChoice()){
        NSURL* documents=[NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
        bf::setTextureArchiveChoice({std::filesystem::path(documents.fileSystemRepresentation)/"HD Textures",hd});
    }
    ~TextureChoiceScope(){bf::setTextureArchiveChoice(saved);}
};

OBRMap* openbf42ReplayLoadMap(const char* mod,const char* level,uint32_t gridSide,int hd,char* error,int errorSize){
    try{
        if(gridSide<2||gridSide>1024)throw std::runtime_error("Unsupported terrain grid size");
        const auto catalog=bf::GameModCatalog::discover(replayDataPath());
        const auto* found=findMod(catalog,mod?mod:"");
        if(!found)throw std::runtime_error(std::string("The mod ")+(mod?mod:"")+" is not installed on this device");
        const auto active=catalog.activate(found->id);
        const auto archive=findLevel(active,level?level:"");
        if(archive.empty())throw std::runtime_error(std::string("The map ")+(level?level:"")+" is not installed on this device");
        bf::Vfs assets;
        {TextureChoiceScope choice(hd!=0);active.mountLevel(assets,archive);}
        std::cout<<"[replay] "<<(hd?"HD":"original")<<" textures"<<std::endl;
        const auto terrain=bf::Terrain::load(assets,archive.stem().string());
        auto map=std::make_unique<OBRMap>();
        // 0.22.8: the grid's lines on the colour map's cells' edges, so each ground chunk is whole quads.
        const uint32_t cells=terrain.side/64;
        const uint32_t side=bf::replay::groundGridSide(gridSide,cells>=1&&cells<=32?cells:0);
        map->info.side=side;map->info.worldSize=terrain.worldSize;map->info.waterLevel=terrain.waterLevel;
        map->heights.resize(size_t(side)*side);
        float lowest=INFINITY,highest=-INFINITY;
        for(uint32_t z=0;z<side;++z)for(uint32_t x=0;x<side;++x){
            const float h=terrain.heightAt(terrain.worldSize*x/float(side-1),terrain.worldSize*z/float(side-1));
            map->heights[size_t(z)*side+x]=h;lowest=std::min(lowest,h);highest=std::max(highest,h);
        }
        map->info.minHeight=lowest;map->info.maxHeight=highest;
        loadGround(*map,assets,terrain,cells);
        // Buildings and water are extras: a level they fail on still plays on its terrain.
        try{loadStatics(*map,assets,terrain);}catch(const std::exception& e){std::cerr<<"[replay] no buildings: "<<e.what()<<std::endl;}
        try{loadWater(*map,assets,terrain);}catch(const std::exception& e){std::cerr<<"[replay] plain water: "<<e.what()<<std::endl;}
        loadWaterWaves(*map);
        try{ // the level's fog as the game reads it (renderer.fogStart/End/Color, game.setViewDistance)
            const auto fog=bf::WorldFog::load(assets.text(terrain.prefix+"/init.con"));
            if(std::isfinite(fog.start)&&std::isfinite(fog.end)&&fog.end>fog.start){map->fogStart=fog.start;map->fogEnd=fog.end;}
            map->fogRGB[0]=fog.color.x;map->fogRGB[1]=fog.color.y;map->fogRGB[2]=fog.color.z;
            if(std::isfinite(fog.viewDistance)&&fog.viewDistance>0)map->viewDistance=fog.viewDistance;
            std::cout<<"[replay] fog "<<map->fogStart<<".."<<map->fogEnd<<" m, view distance "<<map->viewDistance<<" m"<<std::endl;
        }catch(const std::exception& e){std::cerr<<"[replay] no fog settings: "<<e.what()<<std::endl;}
        try{loadSky(*map,assets,terrain);}catch(const std::exception& e){map->sky.clear();map->skyTextures.clear();std::cerr<<"[replay] no sky: "<<e.what()<<std::endl;}
        try{ // the CTF flag icons, as the game's map and HUD draw them (the team's soldier: setMinimapIcon, setTeamFlagIcon)
            const auto profile=bf::SpawnMapProfile::load(assets,terrain.prefix,bf::ConquestCatalog{});
            for(const auto& [team,data]:profile.teams){
                if(team<1||team>2)continue;
                if(!data.minimapIcon.empty())map->flagIcons[team][0]=decodeTexture(assets,data.minimapIcon,64);
                if(!data.teamFlagIcon.empty())map->flagIcons[team][1]=decodeTexture(assets,data.teamFlagIcon,64);
            }
        }catch(const std::exception& e){std::cerr<<"[replay] no flag icons: "<<e.what()<<std::endl;}
        std::cout<<"[replay] map "<<archive.stem().string()<<": world "<<terrain.worldSize<<" m, heights "<<lowest<<".."<<highest
            <<", water "<<terrain.waterLevel<<", grid "<<side<<", colour map "<<cells<<" cells at "<<map->info.atlasSide<<" px"<<std::endl;
        return map.release();
    }catch(const std::exception& e){
        std::cerr<<"[replay] the map could not be built: "<<e.what()<<std::endl;
        copyError(e.what(),error,errorSize);return nullptr;
    }
}
void openbf42ReplayMapInfo(const OBRMap* map,OBRMapInfo* info){if(map&&info)*info=map->info;}
const float* openbf42ReplayMapHeights(const OBRMap* map){return map?map->heights.data():nullptr;}
void openbf42ReplayFreeMap(OBRMap* map){delete map;}
void openbf42ReplayMapGround(const OBRMap* map,OBRGroundInfo* info){if(map&&info)*info=map->groundInfo;}
static const OBRMap::GroundPiece* groundAt(const OBRMap* map,int chunk){
    return map&&chunk>=0&&chunk<int(map->ground.size())?&map->ground[size_t(chunk)]:nullptr;
}
void openbf42ReplayMapGroundChunk(const OBRMap* map,int chunk,OBRGroundChunk* out){
    const auto* g=groundAt(map,chunk);
    if(!g||!out)return;
    *out={g->cells.x0,g->cells.z0,g->cells.x1,g->cells.z1,g->width,g->height,uint32_t(g->mesh.positions.size()/3),uint32_t(g->mesh.indices.size())};
}
const uint8_t* openbf42ReplayMapGroundPixels(const OBRMap* map,int chunk){auto* g=groundAt(map,chunk);return g&&!g->pixels.empty()?g->pixels.data():nullptr;}
const float* openbf42ReplayMapGroundPositions(const OBRMap* map,int chunk){auto* g=groundAt(map,chunk);return g?g->mesh.positions.data():nullptr;}
const float* openbf42ReplayMapGroundNormals(const OBRMap* map,int chunk){auto* g=groundAt(map,chunk);return g?g->mesh.normals.data():nullptr;}
const float* openbf42ReplayMapGroundUVs(const OBRMap* map,int chunk){auto* g=groundAt(map,chunk);return g?g->mesh.uvs.data():nullptr;}
const float* openbf42ReplayMapGroundUV1s(const OBRMap* map,int chunk){auto* g=groundAt(map,chunk);return g?g->mesh.uv1s.data():nullptr;}
const uint32_t* openbf42ReplayMapGroundIndices(const OBRMap* map,int chunk){auto* g=groundAt(map,chunk);return g?g->mesh.indices.data():nullptr;}
const uint8_t* openbf42ReplayMapGroundDetail(const OBRMap* map,uint32_t* width,uint32_t* height){
    if(!map||map->detail.rgba.empty())return nullptr;
    if(width)*width=map->detail.width;
    if(height)*height=map->detail.height;
    return map->detail.rgba.data();
}
int openbf42ReplayMapBatchCount(const OBRMap* map){return map?int(map->batches.size()):0;}
void openbf42ReplayMapBatchInfo(const OBRMap* map,int batch,OBRBatchInfo* info){
    if(!map||!info||batch<0||batch>=int(map->batches.size()))return;
    const auto& b=map->batches[size_t(batch)];
    *info={uint32_t(b.positions.size()/3),uint32_t(b.indices.size()),map->batchTextures[size_t(batch)],
        b.key.alphaTest?1:0,b.key.twoSided?1:0,b.key.transparent?1:0,b.key.alphaRef};
}
static const bf::replay::StaticBatch* batchAt(const OBRMap* map,int batch){
    return map&&batch>=0&&batch<int(map->batches.size())?&map->batches[size_t(batch)]:nullptr;
}
const float* openbf42ReplayMapBatchPositions(const OBRMap* map,int batch){auto* b=batchAt(map,batch);return b?b->positions.data():nullptr;}
const float* openbf42ReplayMapBatchNormals(const OBRMap* map,int batch){auto* b=batchAt(map,batch);return b?b->normals.data():nullptr;}
const float* openbf42ReplayMapBatchUVs(const OBRMap* map,int batch){auto* b=batchAt(map,batch);return b?b->uvs.data():nullptr;}
const uint32_t* openbf42ReplayMapBatchIndices(const OBRMap* map,int batch){auto* b=batchAt(map,batch);return b?b->indices.data():nullptr;}
const float* openbf42ReplayMapBatchUV1s(const OBRMap* map,int batch){auto* b=batchAt(map,batch);return b&&!b->uv1s.empty()?b->uv1s.data():nullptr;}
const float* openbf42ReplayMapBatchSways(const OBRMap* map,int batch){
    auto* b=batchAt(map,batch);
    return b&&(b->key.sway||b->key.card)&&b->sways.size()==b->positions.size()/3*size_t(bf::replay::swayFloats)?b->sways.data():nullptr;
}
const float* openbf42ReplayMapBatchCards(const OBRMap* map,int batch){
    auto* b=batchAt(map,batch);
    return b&&b->key.card&&b->cards.size()==b->positions.size()/3*2?b->cards.data():nullptr;
}
void openbf42ReplayMapFog(const OBRMap* map,float* start,float* end,float* red,float* green,float* blue){
    if(!map)return;
    if(start)*start=map->fogStart;
    if(end)*end=map->fogEnd;
    if(red)*red=map->fogRGB[0];
    if(green)*green=map->fogRGB[1];
    if(blue)*blue=map->fogRGB[2];
}
const uint8_t* openbf42ReplayMapLightmap(const OBRMap* map,uint32_t* side){
    if(!map||map->lightmap.empty())return nullptr;
    if(side)*side=map->lightmapSide;
    return map->lightmap.data();
}
const uint8_t* openbf42ReplayMapFlagIcon(const OBRMap* map,int team,int carrier,uint32_t* width,uint32_t* height){
    if(!map||team<1||team>2)return nullptr;
    const auto& image=map->flagIcons[team][carrier?1:0];
    if(image.rgba.empty()||image.width==0||image.height==0)return nullptr;
    if(width)*width=image.width;
    if(height)*height=image.height;
    return image.rgba.data();
}
int openbf42ReplayMapTextureCount(const OBRMap* map){return map?int(map->textures.size()):0;}
const uint8_t* openbf42ReplayMapTexture(const OBRMap* map,int texture,uint32_t* width,uint32_t* height){
    if(!map||texture<0||texture>=int(map->textures.size())||map->textures[size_t(texture)].rgba.empty())return nullptr;
    const auto& image=map->textures[size_t(texture)];
    if(width)*width=image.width;
    if(height)*height=image.height;
    return image.rgba.data();
}
const uint8_t* openbf42ReplayMapTextureMask(const OBRMap* map,int texture,uint32_t* width,uint32_t* height){
    if(!map||texture<0||texture>=int(map->masks.size())||!map->textureAlpha[size_t(texture)]||map->textures[size_t(texture)].rgba.empty())return nullptr;
    const auto& image=map->textures[size_t(texture)];
    auto& mask=map->masks[size_t(texture)];
    if(!mask)mask=bf::replay::alphaMask(image.rgba); // 0.22.8: only the unlit fallback asks, so only it pays
    if(mask->empty())return nullptr;
    if(width)*width=image.width;
    if(height)*height=image.height;
    return mask->data();
}
// Letting go of pictures RealityKit has copied (0.22.8 review): the build then holds one copy of each, not two.
void openbf42ReplayMapReleaseGroundPixels(OBRMap* map,int chunk){
    if(map&&chunk>=0&&chunk<int(map->ground.size()))bf::Bytes{}.swap(map->ground[size_t(chunk)].pixels);
}
void openbf42ReplayMapReleaseGroundDetail(OBRMap* map){if(map)map->detail=bf::Image{};}
void openbf42ReplayMapReleaseTexture(OBRMap* map,int texture){
    if(!map||texture<0||texture>=int(map->textures.size()))return;
    map->textures[size_t(texture)].rgba=bf::Bytes{};
    map->masks[size_t(texture)].reset();
}
void openbf42ReplayMapReleaseLightmap(OBRMap* map){if(map)bf::Bytes{}.swap(map->lightmap);}
uint64_t openbf42ReplayFootprint(void){
    task_vm_info_data_t info{};mach_msg_type_number_t count=TASK_VM_INFO_COUNT;
    if(task_info(mach_task_self(),TASK_VM_INFO,reinterpret_cast<task_info_t>(&info),&count)!=KERN_SUCCESS)return 0;
    return info.phys_footprint;
}
int openbf42ReplayMapTextureHasAlpha(const OBRMap* map,int texture){
    return map&&texture>=0&&texture<int(map->textureAlpha.size())?map->textureAlpha[size_t(texture)]:0;
}
const uint8_t* openbf42ReplayMapWaterTexture(const OBRMap* map,uint32_t* width,uint32_t* height){
    if(!map||map->water.rgba.empty())return nullptr;
    if(width)*width=map->water.width;
    if(height)*height=map->water.height;
    return map->water.rgba.data();
}
const uint8_t* openbf42ReplayMapWaterNormals(const OBRMap* map,uint32_t* side){
    if(!map||map->waterNormals.empty())return nullptr;
    if(side)*side=map->waterNormalSide;
    return map->waterNormals.data();
}
void openbf42ReplayMapWaterLook(const OBRMap* map,float* tile,float* red,float* green,float* blue){
    if(!map)return;
    if(tile)*tile=map->waterTile;
    if(red)*red=map->waterRGB[0];
    if(green)*green=map->waterRGB[1];
    if(blue)*blue=map->waterRGB[2];
}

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
        for(const auto& f:replay->recording.flagsAt(header.duration))replay->flagNames.emplace_back(f.id,f.name);
        replay->players=replay->recording.players();
        replay->ctf=bf::replay::CtfTimeline::parse(text);
        if(replay->ctf.active())std::cout<<"[replay] Capture the Flag: "<<replay->ctf.flagsAt(header.duration).size()<<" flags"<<std::endl;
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
        out[n++]={m.pose.x,m.pose.y,m.pose.z,m.pose.qx,m.pose.qy,m.pose.qz,m.pose.qw,m.team,int32_t(m.kind),m.pid,m.occupied?1:0,m.object,m.health,m.model,m.hp,m.entered?1:0,m.camera?1:0};
    }
    return n;
}
int openbf42ReplayFlags(const OBRReplay* replay,double t,OBRFlag* out,int max){
    if(!replay||!out||max<=0)return 0;
    int n=0;
    for(const auto& f:replay->recording.flagsAt(t)){if(n==max)break;out[n++]={f.x,f.y,f.z,f.team,f.id};}
    return n;
}
const char* openbf42ReplayFlagName(const OBRReplay* replay,uint32_t id){
    if(!replay)return "";
    for(const auto& f:replay->flagNames)if(f.first==id)return f.second.c_str();
    return "";
}
int openbf42ReplaySpectatorMesh(int part,const float** positions,const float** normals,const uint32_t** indices,int* indexCount){
    static const bf::replay::SpectatorMesh shapes[3]={bf::replay::spectatorCamera(),bf::replay::spectatorCone(),bf::replay::spectatorConeEdges(.06f)};
    if(part<0||part>2)return 0;
    const auto& m=shapes[part];
    if(positions)*positions=m.positions.data();
    if(normals)*normals=m.normals.data();
    if(indices)*indices=m.indices.data();
    if(indexCount)*indexCount=int(m.indices.size());
    return int(m.positions.size()/3);
}
float openbf42ReplaySpectatorScale(float tableMetresPerMapMetre){return bf::replay::spectatorScale(tableMetresPerMapMetre);}
int openbf42ReplayRiders(const OBRReplay* replay,double t,OBRRider* out,int max){
    if(!replay||!out||max<=0)return 0;
    int n=0;
    for(const auto& r:replay->recording.ridersAt(t)){if(n==max)break;out[n++]={r.pid,r.object,r.order};}
    return n;
}
int openbf42ReplayPlayerCount(const OBRReplay* replay){return replay?int(replay->players.size()):0;}
int32_t openbf42ReplayPlayerAt(const OBRReplay* replay,int index){
    return replay&&index>=0&&index<int(replay->players.size())?replay->players[size_t(index)].first:-1;
}
const char* openbf42ReplayPlayerName(const OBRReplay* replay,int32_t pid){
    if(!replay)return "";
    for(const auto& p:replay->players)if(p.first==pid)return p.second.c_str();
    return "";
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
const char* openbf42ReplayMode(const OBRReplay* replay){return replay?replay->recording.header().mode.c_str():"";}

void openbf42ReplayPrepare(OBRReplay* replay,const char* modName,float worldSize){
    if(!replay)return;
    try{
        const auto catalog=bf::GameModCatalog::discover(replayDataPath());
        const auto* found=findMod(catalog,modName?modName:"");
        if(!found)return;
        const auto active=catalog.activate(found->id);
        bf::Vfs assets;active.mountShared(assets);
        const auto mode=bf::canonical(replay->recording.header().mode);
        const int gameMode=mode.find("ctf")!=std::string::npos?1:mode.find("tdm")!=std::string::npos?3:0;
        const auto w=bf::PlayerScoreWeights::load(assets,gameMode);
        replay->weights={w.death,w.kill,w.teamKill,w.flagCapture,w.attack,w.defence,w.objective,w.objectiveTeamKill};
        const auto lexicon=bf::MenuLexicon::load(assets);
        bf::RadioGridInput grid;grid.worldMapSize={worldSize,worldSize};grid.setupWorldSize=int(worldSize);
        const auto calls=replay->recording.radioCalls();
        size_t worded=0;
        for(size_t i=0;i<calls.size();++i){
            const auto& call=calls[i];
            bf::RadioMessageInput input;
            input.senderId=call.pid;input.localId=-2;input.gameMode=gameMode;
            input.senderTeam=replay->recording.playerTeamAt(call.pid,call.t);
            input.senderExists=input.localExists=input.senderAlive=input.localAlive=true;
            input.senderName=replay->recording.playerName(call.pid);
            bf::replay::Pose pose;
            if(replay->recording.playerPoseAt(call.pid,call.t,pose))input.controlledPosition={pose.x,pose.y,pose.z};
            if(call.msg>=22&&call.msg<=28){ // attack or defend the n-th control point
                auto flags=replay->recording.flagsAt(call.t);
                std::sort(flags.begin(),flags.end(),[](const auto& a,const auto& b){return a.id<b.id;});
                const size_t slot=size_t(call.msg-22);
                if(slot<flags.size())input.controlPoint=bf::RadioMessageInput::Point{{flags[slot].x,flags[slot].y,flags[slot].z},flags[slot].team,flags[slot].name};
            }
            std::optional<std::string> text;
            try{
                if(call.global){if(auto out=bf::originalRadioMessage(unsigned(call.msg),input,grid,lexicon))text=out->text;}
                else if(auto out=bf::originalLocalRadioMessage(unsigned(call.msg),input,input.senderTeam,false,"English",lexicon))text=out->text;
            }catch(const std::exception&){}
            if(!text)continue;
            // The game prints "[C4] Name: Armor spotted!"; the table shows the words after the name.
            const auto colon=text->find(": ");
            auto words=colon==std::string::npos?*text:text->substr(colon+2);
            const auto first=words.find_first_not_of(" 	"),last=words.find_last_not_of(" 	");
            words=first==std::string::npos?std::string():words.substr(first,last-first+1);
            replay->recording.setRadioText(i,words);
            ++worded;
        }
        std::cout<<"[replay] scoring for mode "<<gameMode<<" (kill "<<w.kill<<", capture "<<w.flagCapture<<"); "<<worded<<" of "
            <<calls.size()<<" radio calls worded"<<std::endl;
    }catch(const std::exception& e){std::cerr<<"[replay] scoring and radio left as they were: "<<e.what()<<std::endl;}
}
int openbf42ReplayScoreboard(const OBRReplay* replay,double t,OBRScoreRow* rows,int max,OBRTeamScore* teams){
    if(!replay)return 0;
    const auto board=replay->recording.scoreboardAt(t,replay->weights);
    if(teams)for(size_t i=0;i<3;++i){
        const auto& s=board.teams[i];
        teams[i]={s.players,s.kills,s.deaths,s.captures,s.objectives,s.total};
    }
    int n=0;
    if(rows)for(const auto& p:board.players){
        if(n==max)break;
        rows[n++]={p.pid,p.team,p.kills,p.deaths,p.captures,p.objectives,p.teamKills,p.total};
    }
    return n;
}
namespace {
std::string playerName(const OBRReplay& replay,int pid){
    for(const auto& [id,name]:replay.players)if(id==pid&&!name.empty())return name;
    return "Someone";
}
const char* flagSide(int team){return team==1?"the Axis flag":team==2?"the Allied flag":"a flag";}
}
int openbf42ReplayLog(const OBRReplay* replay,double t,int n){
    if(!replay||n<=0)return 0;
    replay->log=replay->recording.logAt(t,size_t(n));
    if(replay->ctf.active()){ // the flag's story in place of the bare "captured a flag"
        replay->log.erase(std::remove_if(replay->log.begin(),replay->log.end(),[](const bf::replay::LogLine& l){return l.kind==bf::replay::LogKind::Capture;}),replay->log.end());
        for(const auto& c:replay->ctf.linesUpTo(t)){
            bf::replay::LogLine line;line.t=c.t;line.pid=c.pid;line.kind=bf::replay::LogKind::Capture;
            line.team=c.pid>=0?replay->recording.playerTeamAt(c.pid,c.t):c.flagTeam;
            const std::string who=playerName(*replay,c.pid),flag=flagSide(c.flagTeam);
            switch(c.kind){
            case bf::replay::CtfEvent::Took:line.text=who+" took "+flag;break;
            case bf::replay::CtfEvent::Dropped:line.text=who+" dropped "+flag;break;
            case bf::replay::CtfEvent::Returned:line.text=c.pid>=0?who+" returned "+flag:std::string(c.flagTeam==1?"The Axis":"The Allied")+" flag went home";break;
            case bf::replay::CtfEvent::Captured:line.text=who+" captured "+flag;break;
            }
            replay->log.push_back(std::move(line));
        }
        std::stable_sort(replay->log.begin(),replay->log.end(),[](const bf::replay::LogLine& a,const bf::replay::LogLine& b){return a.t<b.t;});
        if(replay->log.size()>size_t(n))replay->log.erase(replay->log.begin(),replay->log.end()-std::ptrdiff_t(n));
    }
    return int(replay->log.size());
}
int openbf42ReplayCtfActive(const OBRReplay* replay){return replay&&replay->ctf.active()?1:0;}
int openbf42ReplayCtfFlags(const OBRReplay* replay,double t,OBRCtfFlag* out,int max){
    if(!replay||!out||max<=0)return 0;
    int n=0;
    for(const auto& f:replay->ctf.flagsAt(t)){
        if(n==max)break;
        out[n++]={f.x,f.y,f.z,f.team,int32_t(f.state),f.carrier,f.lastCarrier,f.placed?1:0,f.since};
    }
    return n;
}
int32_t openbf42ReplayCtfCarrying(const OBRReplay* replay,int32_t pid,double t){return replay?replay->ctf.carrierOf(pid,t):0;}
void openbf42ReplayLogLine(const OBRReplay* replay,int index,OBRLogLine* line){
    if(!replay||!line||index<0||index>=int(replay->log.size()))return;
    const auto& l=replay->log[size_t(index)];
    *line={l.t,int32_t(l.kind),l.pid,l.team};
}
const char* openbf42ReplayLogText(const OBRReplay* replay,int index){
    return replay&&index>=0&&index<int(replay->log.size())?replay->log[size_t(index)].text.c_str():"";
}
int openbf42ReplayRadioSaid(const OBRReplay* replay,double t,double window){
    if(!replay)return 0;
    replay->said=replay->recording.radioSaidAt(t,window);
    return int(replay->said.size());
}
int32_t openbf42ReplayRadioSaidPid(const OBRReplay* replay,int index){
    return replay&&index>=0&&index<int(replay->said.size())?replay->said[size_t(index)].first:-1;
}
const char* openbf42ReplayRadioSaidText(const OBRReplay* replay,int index){
    return replay&&index>=0&&index<int(replay->said.size())?replay->said[size_t(index)].second.c_str():"";
}
int openbf42ReplayEffects(const OBRReplay* replay,double t0,double t1,OBREffect* out,int max){
    if(!replay||!out||max<=0)return 0;
    int n=0;
    for(const auto& e:replay->recording.effectsBetween(t0,t1)){if(n==max)break;out[n++]={e.t,int32_t(e.kind),e.x,e.y,e.z,e.dx,e.dy,e.dz};}
    return n;
}
int openbf42ReplayModelKeyCount(const OBRReplay* replay){return replay?int(replay->recording.modelKeys().size()):0;}
const char* openbf42ReplayModelKey(const OBRReplay* replay,int index){
    if(!replay||index<0||index>=int(replay->recording.modelKeys().size()))return "";
    return replay->recording.modelKeys()[size_t(index)].c_str();
}
int openbf42ReplayShotCount(const OBRReplay* replay){return replay?int(replay->recording.shots().size()):0;}
void openbf42ReplayShotAt(const OBRReplay* replay,int index,OBRShotInfo* shot){
    if(!replay||!shot||index<0||index>=int(replay->recording.shots().size()))return;
    const auto& s=replay->recording.shots()[size_t(index)];
    *shot={s.t,s.x,s.y,s.z,s.dx,s.dy,s.dz,s.object,s.pid};
}
const char* openbf42ReplayShotWeapon(const OBRReplay* replay,int index){
    if(!replay||index<0||index>=int(replay->recording.shots().size()))return "";
    return replay->recording.shots()[size_t(index)].weapon.c_str();
}
int openbf42ReplayObjectPose(const OBRReplay* replay,uint32_t object,double t,OBRPose* pose){
    bf::replay::Pose p;
    if(!replay||!pose||!replay->recording.objectPoseAt(object,t,p))return 0;
    *pose={p.x,p.y,p.z,p.qx,p.qy,p.qz,p.qw};
    return 1;
}
int openbf42ReplayObjectVelocity(const OBRReplay* replay,uint32_t object,double t,float* vx,float* vy,float* vz){
    float x=0,y=0,z=0;
    if(!replay||!replay->recording.objectVelocityAt(object,t,x,y,z))return 0;
    if(vx)*vx=x;
    if(vy)*vy=y;
    if(vz)*vz=z;
    return 1;
}
void openbf42ReplayFree(OBRReplay* replay){delete replay;}
// A root object's moving parts and engine revs at t, for replay_models.mm (0.22.7).
int openbf42ReplayPartsAt(const OBRReplay* replay,uint32_t root,double t,OBRPartPose* out,int max){
    return replay&&out&&max>0?bf::replay::copyPartPoses(replay->recording.partsAt(root,t),out,max):0;
}
int openbf42ReplayRevsAt(const OBRReplay* replay,uint32_t root,double t,float* revs){
    const float v=replay?replay->recording.revsAt(root,t):std::numeric_limits<float>::quiet_NaN();
    if(!std::isfinite(v))return 0;
    if(revs)*revs=v;
    return 1;
}

// Soldiers that move (0.22.7): a body's recorded state and the recording's animation state table, for replay_models.mm.
int openbf42ReplaySoldierStateAt(const OBRReplay* replay,uint32_t object,double t,OBRSoldierState* out){
    return replay?bf::replay::copySoldierState(replay->recording,object,t,out):0;
}
int openbf42ReplayAnimationStateCount(const OBRReplay* replay){
    return replay?int(replay->recording.animationStateNames().size()):0;
}
const char* openbf42ReplayAnimationStateName(const OBRReplay* replay,int index){
    if(!replay||index<0||size_t(index)>=replay->recording.animationStateNames().size())return "";
    return replay->recording.animationStateNames()[size_t(index)].c_str();
}

// The camera window (0.22.9): see replay_bridge.h and src/replay_camera.hpp.
namespace {
namespace cam=bf::replay::camera;
cam::Vec3 vec(OBRVec3 v){return {v.x,v.y,v.z};}
OBRVec3 vec(cam::Vec3 v){return {v.x,v.y,v.z};}
cam::Quat quat(OBRQuat q){return {q.x,q.y,q.z,q.w};}
OBRQuat quat(cam::Quat q){return {q.x,q.y,q.z,q.w};}
}
struct OBRCameraGround {cam::HeightGrid grid;};

int openbf42ReplayPlayerSeat(const OBRReplay* replay,int32_t pid,double t,OBRPlayerSeat* out){
    if(!out)return 0;
    *out={};
    uint32_t seat=0,root=0;
    if(!replay||!replay->recording.playerSeatAt(pid,t,seat,root))return 0;
    out->seat=seat;out->root=root;
    const auto name=bf::canonical(replay->recording.templateAt(seat,t));
    const size_t n=std::min(name.size(),sizeof(out->seatTemplate)-1);
    std::memcpy(out->seatTemplate,name.data(),n);out->seatTemplate[n]=0;
    return 1;
}
int openbf42ReplayEyeLook(const OBRReplay* replay,uint32_t body,double t,OBREyeLook* out){
    if(!out)return 0;
    *out={cam::standingEye,0,0,0,0,-1,0};
    if(!replay)return 0;
    const auto eye=cam::eyeLookAt<bf::replay::Recording,bf::replay::Pose>(replay->recording,body,t);
    *out={eye.lift,eye.look.yaw,eye.look.pitch,int32_t(eye.stance),eye.zoomed?1:0,eye.item,eye.bits};
    return eye.recorded?1:0;
}
float openbf42ReplayMapViewDistance(const OBRMap* map){return map?map->viewDistance:500.f;}
OBRCameraGround* openbf42ReplayMapCameraGround(const OBRMap* map){
    if(!map||map->info.side<2||map->heights.size()<size_t(map->info.side)*map->info.side)return nullptr;
    auto ground=std::make_unique<OBRCameraGround>();
    auto& g=ground->grid;
    g.side=map->info.side;g.worldSize=map->info.worldSize;
    g.heights.reserve(map->heights.size());
    for(const float h:map->heights)g.heights.push_back(h-map->info.minHeight);
    if(map->info.waterLevel>map->info.minHeight)g.water=map->info.waterLevel-map->info.minHeight;
    return ground.release();
}
float openbf42ReplayCameraGroundAt(const OBRCameraGround* ground,float x,float z){return ground?ground->grid.at(x,z):0.f;}
void openbf42ReplayFreeCameraGround(OBRCameraGround* ground){delete ground;}
static const OBRMap::SkyPart* skyPart(const OBRMap* map,int part){
    return map&&part>=0&&part<int(map->sky.size())?&map->sky[size_t(part)]:nullptr;
}
void openbf42ReplayMapSky(const OBRMap* map,OBRSkyInfo* info){
    if(!info)return;
    *info={};
    if(map)*info={int32_t(map->sky.size()),map->skyHeight,map->skyRadius};
}
void openbf42ReplayMapSkyPart(const OBRMap* map,int part,uint32_t* vertexCount,uint32_t* indexCount){
    const auto* p=skyPart(map,part);
    if(vertexCount)*vertexCount=p?uint32_t(p->positions.size()/3):0;
    if(indexCount)*indexCount=p?uint32_t(p->indices.size()):0;
}
const float* openbf42ReplayMapSkyPositions(const OBRMap* map,int part){const auto* p=skyPart(map,part);return p?p->positions.data():nullptr;}
const float* openbf42ReplayMapSkyUVs(const OBRMap* map,int part){const auto* p=skyPart(map,part);return p?p->uvs.data():nullptr;}
const uint32_t* openbf42ReplayMapSkyIndices(const OBRMap* map,int part){const auto* p=skyPart(map,part);return p?p->indices.data():nullptr;}
const uint8_t* openbf42ReplayMapSkyTexture(const OBRMap* map,int part,uint32_t* width,uint32_t* height){
    const auto* p=skyPart(map,part);
    if(!p||p->texture<0||size_t(p->texture)>=map->skyTextures.size())return nullptr;
    const auto& image=map->skyTextures[size_t(p->texture)];
    if(width)*width=image.width;
    if(height)*height=image.height;
    return image.rgba.data();
}
void openbf42ReplayCameraConstants(OBRCameraConstants* out){
    if(out)*out={cam::worldFovDegrees,cam::footNear,cam::seatNear,cam::orbitStartPitch,cam::orbitTurn,cam::orbitTilt};
}
OBRVec3 openbf42ReplayEyePosition(OBRVec3 origin,OBRQuat body,float lift){return vec(cam::eyePosition(vec(origin),quat(body),lift));}
OBRQuat openbf42ReplayViewRotation(OBRQuat body,float yaw,float pitch){return quat(cam::viewRotation(quat(body),{yaw,pitch}));}
OBRQuat openbf42ReplayLookAt(OBRVec3 eye,OBRVec3 target){return quat(cam::lookAt(vec(eye),vec(target)));}
float openbf42ReplayHeadingOf(OBRVec3 forward){return cam::headingOf(vec(forward));}
float openbf42ReplayFarPlane(float viewDistance,float fogEnd){return cam::farPlane(viewDistance,fogEnd);}
float openbf42ReplayEaseFov(float current,float target,float dt){return cam::easeFov(current,target,dt);}
float openbf42ReplayZoomFovDegrees(float zoomFov){return cam::zoomFovDegrees(zoomFov);}
void openbf42ReplayPictureSize(float width,float height,float scale,uint32_t* pixelWidth,uint32_t* pixelHeight){
    uint32_t w=0,h=0;
    cam::pictureSize(width,height,scale,w,h);
    if(pixelWidth)*pixelWidth=w;
    if(pixelHeight)*pixelHeight=h;
}
float openbf42ReplayChaseDistance(int soldier,float radius){return cam::chaseDistance(soldier!=0,radius);}
OBRVec3 openbf42ReplayChaseEye(const OBRCameraGround* ground,OBRChase* state,int front,float dt,OBRVec3 anchor,OBRVec3 forward,OBRVec3 up,
                               OBRVec3 velocity,float distance){
    cam::ChaseState s;
    if(state){s.offset=vec(state->offset);s.ready=state->ready!=0;}
    const auto eye=cam::chaseEye(s,front!=0,dt,vec(anchor),vec(forward),vec(up),vec(velocity),distance,ground?&ground->grid:nullptr);
    if(state){state->offset=vec(s.offset);state->ready=s.ready?1:0;}
    return vec(eye);
}
OBRVec3 openbf42ReplayFlybyEye(const OBRCameraGround* ground,OBRFlyby* state,int soldier,double now,OBRVec3 anchor,OBRVec3 forward,
                               OBRVec3 velocity,float radius){
    cam::FlybyState s;
    if(state){s.valid=state->valid!=0;s.point=vec(state->point);s.heading=vec(state->heading);s.lead=state->lead;s.since=state->since;}
    const auto eye=cam::flybyEye(s,soldier!=0,now,vec(anchor),vec(forward),vec(velocity),radius,ground?&ground->grid:nullptr);
    if(state){state->valid=s.valid?1:0;state->point=vec(s.point);state->heading=vec(s.heading);state->lead=s.lead;state->since=s.since;}
    return vec(eye);
}
float openbf42ReplayOrbitBase(int soldier,float radius){return cam::orbitBase(soldier!=0,radius);}
float openbf42ReplayOrbitDistance(float base,float zoom){return cam::orbitDistance(base,zoom);}
float openbf42ReplayOrbitClampPitch(float pitch){return cam::clampOrbitPitch(pitch);}
float openbf42ReplayOrbitClampZoom(float zoom){return cam::clampOrbitZoom(zoom);}
float openbf42ReplayOrbitEase(float current,float target,float dt){return cam::easeOrbit(current,target,dt);}
OBRVec3 openbf42ReplayOrbitTarget(int soldier,OBRVec3 origin,float radius){return vec(cam::orbitTarget(soldier!=0,vec(origin),radius));}
OBRVec3 openbf42ReplayOrbitEye(const OBRCameraGround* ground,OBRVec3 target,float yaw,float pitch,float distance){
    return vec(cam::orbitEye(vec(target),yaw,pitch,distance,ground?&ground->grid:nullptr));
}
