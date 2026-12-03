// SPDX-License-Identifier: GPL-3.0-or-later
// The light baked onto each placed building. A level keeps one small indexed
// picture per building and one palette, from its shade colour to its sunlight.
// Plain C++ so it can be tested on any machine.
#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace bf {
// The original names the file after the geometry template and its place, without fractions.
inline std::string objectLightmapFile(const std::string& levelPrefix,const std::string& geometry,float x,float y,float z){
    std::string name=geometry;std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return char(std::tolower(c));});
    return levelPrefix+"objectlightmaps/"+name+"_"+std::to_string(int(x))+"-"+std::to_string(int(y))+"-"+std::to_string(int(z))+".tga";
}
// One size x size layer of palette indices, top row first. Empty when the file is not usable.
inline std::vector<uint8_t> decodeObjectLightmap(const std::vector<uint8_t>& b,int size){
    if(b.size()<18||b[2]!=1||b[16]!=8)return {};
    const size_t width=b[12]|b[13]<<8,height=b[14]|b[15]<<8;
    const size_t at=18+size_t(b[0])+size_t(b[5]|b[6]<<8)*(b[7]/8);
    if(!width||!height||at>b.size()||b.size()-at<width*height)return {};
    const bool topFirst=(b[17]&32)!=0;std::vector<uint8_t> layer(size_t(size)*size);
    for(int y=0;y<size;++y)for(int x=0;x<size;++x){
        size_t row=size_t(y)*height/size;if(!topFirst)row=height-1-row;
        layer[size_t(y)*size+x]=b[at+row*width+size_t(x)*width/size];
    }
    return layer;
}
// 256 RGBA colours from a .pal (after its RIFF header) or an .act file.
inline std::vector<uint8_t> decodeLightmapPalette(const std::vector<uint8_t>& b,bool pal){
    const size_t at=pal?24:0,stride=pal?4:3;if(b.size()<at+256*stride)return {};
    std::vector<uint8_t> colors(1024);
    for(size_t i=0;i<256;++i){for(size_t c=0;c<3;++c)colors[i*4+c]=b[at+i*stride+c];colors[i*4+3]=255;}
    return colors;
}
// A building's layer and its horizontal coordinate travel to the shader as one
// number: twice the layer plus one, plus a half, plus the coordinate. The half keeps
// edge pixels, which can fall just outside the triangle, in the same layer. No layer is 0.
inline float packLightmap(int layer,float u){return layer<0?0:2*float(layer+1)+.5f+(std::isfinite(u)?std::clamp(u,0.f,1.f):0.f);}
// The vertical coordinate. It stays 0 without a layer: landscapeFragment reads this place as a detail texture.
inline float lightmapRow(int layer,float v){return layer<0?0:v;}
}
