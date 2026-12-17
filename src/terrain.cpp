// SPDX-License-Identifier: GPL-3.0-or-later
#include "terrain.hpp"
#include "finite_water_surface.hpp"
#include "terrain_heightmap.hpp"
#include "mesh_landscape.hpp"
#include "terrain_patch_textures.hpp"
#include "binary.hpp"
#include "level_textures.hpp"
#include "sea_state.hpp"
#include <cmath>
#include <algorithm>
#include <functional>
#include <cstdio>
#include <sstream>
#include <stdexcept>

namespace bf {
#include "finite_water_surface.inc"
std::map<std::string,std::string> terrainProperties(const std::string& text) {
    std::map<std::string,std::string> result;
    std::istringstream lines(text); std::string line;
    bool block=false;
    while (std::getline(lines,line)) {
        std::istringstream tokens(line); std::string key,value;
        tokens >> key; key=canonical(key);
        if (key == "beginrem") { block=true; continue; }
        if (key == "endrem") { block=false; continue; }
        if (block || key.empty() || key == "rem") continue;
        std::getline(tokens,value);
        auto start=value.find_first_not_of(" \t\r");
        if (start==std::string::npos) continue;
        value=value.substr(start,value.find_last_not_of(" \t\r")-start+1);
        if (value.size()>=2 && value.front()=='"' && value.back()=='"') value=value.substr(1,value.size()-2);
        result[key]=value;
    }
    return result;
}
float Terrain::renderHeight(int x,int z) const {
    demand(side>0&&(side&(side-1))==0&&heights.size()==size_t(side)*side,
        "Invalid periodic terrain sample grid");
    return heights[(uint32_t(z)&(side-1))*side+(uint32_t(x)&(side-1))];
}
std::vector<simd::float3> Terrain::renderTileOffsets(simd::float3 eye,float radius) const {
    demand(std::isfinite(worldSize)&&worldSize>0&&std::isfinite(eye.x)&&std::isfinite(eye.z)&&
        std::isfinite(radius)&&radius>=0,"Invalid periodic terrain render range");
    auto tile=[&](float position){double value=std::floor(double(position/worldSize));
        demand(value>=-1000000&&value<=1000000,"Terrain render position outside supported range");return int(value);};
    const int x0=tile(eye.x-radius),x1=tile(eye.x+radius),z0=tile(eye.z-radius),z1=tile(eye.z+radius);
    demand(int64_t(x1-x0+1)*(z1-z0+1)<=65536,"Terrain render range too large");
    std::vector<simd::float3> result;
    for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)result.push_back(simd::float3{float(x)*worldSize,0,float(z)*worldSize});
    return result;
}
static Terrain loadTerrain(const std::string& configName,const std::function<Bytes(const std::string&)>& read,
    const std::function<std::optional<Bytes>(const std::string&)>& readOptional) {
    auto bytes=read(configName);
    auto properties=terrainProperties(std::string(bytes.begin(),bytes.end()));
    auto number=[&](const char* key) {
        auto it=properties.find(key);
        if (it==properties.end()) throw std::runtime_error(std::string("Missing terrain property: ")+key);
        size_t n; float value=std::stof(it->second,&n);
        if (n!=it->second.size() || !std::isfinite(value)) throw std::runtime_error("Invalid terrain number");
        return value;
    };
    auto heightPath=properties.at("geometrytemplate.file");
    if(heightPath.size()<4||canonical(heightPath.substr(heightPath.size()-4))!=".raw")heightPath+=".raw";
    const auto raw=read(heightPath);
    auto format=originalHeightmapFormat(raw.size());
    // Opt in only for a level with a matching extension. Keep the network
    // format test and all retail map sizes unchanged.
    if(raw.size()==8192ull*8192*2){
        const auto dir=configName.substr(0,configName.size()-std::string("Init/Terrain.con").size());
        const auto marker=readOptional(dir+"openbf42/terrain-grid");
        if(marker&&std::string(marker->begin(),marker->end())=="grid-v1 8192\n")
            format=HeightmapFormat{8192,16};
    }
    if(!format){
        // Keep the standalone importer's earlier 16-bit square format. The
        // network's PatchTerrain constructor uses the retail size check.
        const auto side=uint32_t(std::sqrt(raw.size()/2));
        if(side<2||side>4096||size_t(side)*side*2!=raw.size())
            throw std::runtime_error("Invalid terrain heightmap size: "+heightPath);
        format=HeightmapFormat{side,16};
    }
    const auto side=format->side;
    Terrain terrain;
    auto prefix=configName.substr(0,configName.size()-std::string("/Init/Terrain.con").size());
    terrain.name=prefix.substr(prefix.find_last_of("/\\")+1);
    terrain.prefix=canonical(prefix);
    terrain.textureBase=properties["geometrytemplate.texbasename"];
    if(const auto detail=properties.find("geometrytemplate.detailtexname");detail!=properties.end())terrain.detailTextureName=detail->second;
    if(properties.count("geometrytemplate.texoffsetx"))terrain.texOffsetX=number("geometrytemplate.texoffsetx");
    if(properties.count("geometrytemplate.texoffsety"))terrain.texOffsetY=number("geometrytemplate.texoffsety");
    terrain.side=side;
    terrain.worldSize=number("geometrytemplate.worldsize");
    terrain.yScale=number("geometrytemplate.yscale");
    terrain.waterLevel=number("geometrytemplate.waterlevel");
    if(properties.count("geometrytemplate.drawwaterbelowterrain")&&number("geometrytemplate.drawwaterbelowterrain")!=0)
        terrain.waterBelowLevel=number("geometrytemplate.waterbelowlevel");
    if(properties.count("geometrytemplate.seafloorlevel"))terrain.seaFloorLevel=number("geometrytemplate.seafloorlevel");
    if (terrain.worldSize<=0 || terrain.worldSize>100000 || terrain.yScale<=0 || terrain.yScale>1000)
        throw std::runtime_error("Terrain dimensions outside supported range");
    const auto count=size_t(side)*side;
    terrain.heightSamples.resize(count);
    if(format->bits==16){
        for(size_t i=0;i<count;++i)terrain.heightSamples[i]=uint16_t(raw[2*i])|(uint16_t(raw[2*i+1])<<8);
    }else{
        // HeightMap::expandDataTo16Bit, 0x3072d4. The optional detail
        // contributes only when both its dimensions and bit depth match.
        const auto detail=readOptional(heightPath.substr(0,heightPath.size()-4)+"_d.raw");
        if(detail&&detail->size()==count){
            for(size_t i=0;i<count;++i)terrain.heightSamples[i]=(uint16_t(raw[i])<<8)|(*detail)[i];
        }else{
            for(size_t i=0;i<count;++i)terrain.heightSamples[i]=uint16_t(raw[i])<<8;
        }
    }
    terrain.heights.resize(count);
    for(size_t i=0;i<count;++i)terrain.heights[i]=terrain.heightSamples[i]*terrain.yScale/256.f;
    auto material=properties.find("geometrytemplate.materialmap");
    if(material!=properties.end()) {
        float size=number("geometrytemplate.materialsize");
        if(size<2||(size>4096&&(size!=8192||side!=8192))||size!=std::floor(size))throw std::runtime_error("Invalid material map size");
        auto path=material->second;if(canonical(path).size()<4||canonical(path).substr(path.size()-4)!=".raw")path+=".raw";
        terrain.loadMaterialMap(read(path),uint32_t(size));
    }
    if(auto mesh=readOptional(terrain.prefix+"/openbf42/landscape.bin"))
        terrain.landscape=std::make_shared<MeshLandscape>(MeshLandscape::decode(*mesh,terrain.worldSize));
    if(auto mesh=readOptional(terrain.prefix+"/openbf42/water.mesh"))
        terrain.finiteWater=FiniteWaterSurface::decode(*mesh,terrain.worldSize);
    return terrain;
}
Terrain Terrain::load(Archive& archive) {
    std::string configName;
    for (const auto& e : archive.entries()) {
        auto key=canonical(e.name);
        const std::string suffix="/init/terrain.con";
        if (key.size()>=suffix.size() && key.compare(key.size()-suffix.size(),suffix.size(),suffix)==0) {
            if (!configName.empty()) throw std::runtime_error("Multiple terrain configurations in archive");
            configName=e.name;
        }
    }
    if (configName.empty()) throw std::runtime_error("No Init/Terrain.con; select a base level archive");
    return loadTerrain(configName,[&](const std::string& n){return archive.read(n);},[&](const std::string& n)->std::optional<Bytes>{
        const auto key=originalArchivePath(n);
        for(const auto& entry:archive.entries())if(canonical(entry.name)==key)return archive.read(entry);
        return {};
    });
}
Terrain Terrain::load(Vfs& assets,const std::string& level) {
    return loadTerrain("bf1942/levels/"+level+"/init/terrain.con",[&](const std::string& n){return assets.read(n);},
        [&](const std::string& n){return assets.readOriginal(n,false);});
}
void Terrain::loadMaterialMap(const Bytes& raw,uint32_t size) {
    if(size<2||(size>4096&&(size!=8192||side!=8192))||size%2||raw.size()!=size_t(size)*size||!std::isfinite(worldSize)||worldSize<size||worldSize>100000||worldSize!=std::floor(worldSize))
        throw std::runtime_error("Unsupported terrain material dimensions");
    // PatchTerrain::init, 0x2e49ac..0x2e4b50: two low-nibble IDs per byte.
    Bytes packed(raw.size()/2);
    for(size_t i=0;i<packed.size();++i)packed[i]=uint8_t((raw[i*2]<<4)|(raw[i*2+1]&15));
    packedMaterials=std::move(packed);materialSide=size;
    // Original 0x2e431c uses integer division, then takes its reciprocal.
    materialScale=1.0f/float(uint32_t(worldSize)/size);
}
unsigned Terrain::materialAt(float x,float z) const {
    if(!std::isfinite(x)||!std::isfinite(z))throw std::invalid_argument("Non-finite material coordinate");
    if(x<0||z<0||x>worldSize||z>worldSize||packedMaterials.empty())return 0;
    // getMaterial, 0x2e739c..0x2e7428. Preserve its combined-index clamp,
    // including x==worldSize; independently clamping each axis differs.
    int ix=int(x*materialScale),iz=int(z*materialScale);
    int address=ix/2+iz*int(materialSide/2);
    address=std::clamp(address,0,int(packedMaterials.size())-1);
    unsigned packed=packedMaterials[size_t(address)];
    return ix%2?packed&15:packed>>4;
}
float Terrain::heightAt(float x,float z) const {
    if(landscape){auto hit=landscape->at(x,z);return hit?hit->height:landscape->lowerBound;}
    float fx=std::clamp(x/worldSize*side,0.0f,float(side-1)),fz=std::clamp(z/worldSize*side,0.0f,float(side-1));
    auto ix=uint32_t(fx),iz=uint32_t(fz);auto nx=std::min(ix+1,side-1),nz=std::min(iz+1,side-1);
    float u=fx-ix,v=fz-iz;
    float a=heights[iz*side+ix],b=heights[iz*side+nx],c=heights[nz*side+ix],d=heights[nz*side+nx];
    if((ix+iz)%2==0)return v>u ? a+(d-c)*u+(c-a)*v : a+(b-a)*u+(d-b)*v;
    return u+v<=1 ? a+(b-a)*u+(c-a)*v : d+(c-d)*(1-u)+(b-d)*(1-v);
}
std::string Terrain::detailTextureAsset(Vfs& assets) const {
    // PatchTerrain::init0x2e4580 reads template virtual+0x40 and passes the
    // authored name to TextureManager::load, including its missing-file fallback.
    return LevelTexturePaths(assets,prefix).resolveWithFallback(assets,detailTextureName);
}
// BC1's RGB565 endpoints are very coarse in shadow: one red/blue step
// is eight byte values. Estimate low-light chroma from nearby similar
// texels, keeping each correction inside half an endpoint step. Preserve
// YCoCg luma exactly, including at the ends of the byte range.
static void filterDarkBC1Patch(Image& tile){
    const auto original=tile.rgba;
    const int side=int(tile.width);
    for(int y=0;y<side;++y)for(int x=0;x<side;++x){
        auto* p=&tile.rgba[(y*side+x)*4];
        const int peak=std::max({p[0],p[1],p[2]});
        if(peak>=64||p[3]!=255)continue;
        int co=0,cg=0,n=0;
        for(int j=std::max(y-2,0);j<=std::min(y+2,side-1);++j){
            const auto* q=&original[(j*side+std::max(x-2,0))*4];
            for(int i=std::max(x-2,0);i<=std::min(x+2,side-1);++i,q+=4){
                const int r=q[0]-p[0],g=q[1]-p[1],b=q[2]-p[2];
                if(q[3]!=255||std::abs(r)>16||std::abs(g)>8||std::abs(b)>16)continue;
                co+=r-b;cg+=2*g-r-b;++n;
            }
        }
        // Centre always contributes. Fade out between four and eight
        // endpoint steps, without changing the base colour of brighter maps.
        const float gain=float(std::min(32,64-peak))/(32*n);
        const int g=std::clamp(int(std::round(cg*gain*.25f)),-std::min(2,int(p[1])),2);
        const int limit=4-std::abs(g);
        const int lo=std::max(-limit,g-int(p[0])),hi=std::min(limit,int(p[2])-g);
        if(lo>hi)continue;
        const int c=std::clamp(int(std::round(co*gain*.5f)),lo,hi);
        p[0]+=c-g;p[1]+=g;p[2]-=c+g;
    }
}
bool Terrain::winterGround(Vfs& assets) const {
    const uint32_t cells=side/64;if(cells<1||landscape||textureBase.empty())return false;
    const float cell=worldSize/float(cells);size_t seen=0,white=0;
    visitTerrainPatchTextures(cells,terrainTextureOffset(texOffsetX),terrainTextureOffset(texOffsetY),textureBase,[&](auto dx,auto dz,const auto& name){
        const auto path=name+".dds";if(!assets.contains(path))return;
        try{
            const auto image=decodeDDS(assets.read(path),32); // its small copy is enough
            for(uint32_t y=0;y<image.height;++y)for(uint32_t x=0;x<image.width;++x){
                const float wx=(float(dx)+(float(x)+.5f)/float(image.width))*cell,wz=(float(dz)+(float(y)+.5f)/float(image.height))*cell;
                if(heightAt(wx,wz)<waterLevel&&heightAt(wx,worldSize-wz)<waterLevel)continue; // the sea bed
                const auto* c=image.rgba.data()+(size_t(y)*image.width+x)*4;
                const int high=std::max({c[0],c[1],c[2]}),low=std::min({c[0],c[1],c[2]});
                ++seen;white+=high>125&&high-low<32;
            }
        }catch(const std::exception&){} // a tile it can't read says nothing
    });
    return seen>0&&white*8>=seen;
}
Image Terrain::textureAtlas(Vfs& assets) const {
    // PatchTerrain::init divides the height map sample count by 64. World
    // size only determines the width in metres of the resulting patches.
    const uint32_t cells=side/64;
    if(cells<1||(cells>32&&cells!=128))throw std::runtime_error("Unsupported terrain texture grid");
    // Extended maps only use this bounded atlas for offline previews.
    // The live renderer binds the original DDS pages to individual blocks.
    const uint32_t tileSide=cells==128?64:256;
    uint32_t size=cells*tileSide;Image atlas{size,size,Bytes(size_t(size)*size*4)};
    for(size_t i=0;i<atlas.rgba.size();i+=4){atlas.rgba[i]=93;atlas.rgba[i+1]=108;atlas.rgba[i+2]=74;atlas.rgba[i+3]=255;}
    visitTerrainPatchTextures(cells,terrainTextureOffset(texOffsetX),terrainTextureOffset(texOffsetY),textureBase,[&](auto dx,auto dz,const auto& name){
        const auto path=name+".dds";if(!assets.contains(path))return;
        const auto data=assets.read(path);
        const auto image=decodeDDS(data);
        Image tile{tileSide,tileSide,Bytes(size_t(tileSide)*tileSide*4)};
        // Filter before packing the atlas. Taking just the first texel of
        // every 4x4 BC1 block aliases the endpoint colours onto dark ground.
        for(uint32_t py=0;py<tileSide;++py){
            const auto y0=py*image.height/tileSide,y1=std::max(y0+1,(py+1)*image.height/tileSide);
            for(uint32_t px=0;px<tileSide;++px){
                const auto x0=px*image.width/tileSide,x1=std::max(x0+1,(px+1)*image.width/tileSide);
                auto* dst=tile.rgba.data()+(size_t(py)*tileSide+px)*4;
                const uint32_t count=(x1-x0)*(y1-y0);
                uint32_t sum[4]={};
                for(auto y=y0;y<y1;++y){
                    const auto* src=image.rgba.data()+(size_t(y)*image.width+x0)*4;
                    for(auto x=x0;x<x1;++x,src+=4)
                        for(unsigned c=0;c<4;++c)sum[c]+=src[c];
                }
                for(unsigned c=0;c<4;++c)dst[c]=uint8_t((sum[c]+count/2)/count);
            }
        }
        if(!std::memcmp(data.data()+84,"DXT1",4))filterDarkBC1Patch(tile);
        for(uint32_t y=0;y<tileSide;++y){
            const auto dest=(size_t(dz*tileSide+y)*size+dx*tileSide)*4;
            std::copy_n(tile.rgba.data()+size_t(y)*tileSide*4,tileSide*4,atlas.rgba.data()+dest);
        }
    });
    return atlas;
}
}
