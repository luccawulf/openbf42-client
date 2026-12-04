// SPDX-License-Identifier: GPL-3.0-or-later
// The cloud layers a map's sky file sets up (Init/SkyAndSun.con), the picture they use, and who
// draws them. Written for this client.
// docs/superpowers/specs/2026-12-04-ios-volumetric-clouds-design.md
#pragma once
#include <algorithm>
#include <cctype>
#include <functional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace bf {
struct MapCloudLayer {
    std::string texture; // lower case, with .dds; empty when the map names none
    float height=0,tiling=1;
    float speed[2]={0,0};
};
// Each Sky.addCloud starts a layer and the Cloud.* lines after it describe that layer. Commands
// are case-insensitive, `rem` lines are comments, and Cloud.* lines before any Sky.addCloud have
// no layer to describe.
inline std::vector<MapCloudLayer> readMapCloudLayers(std::string_view skyAndSun){
    std::vector<MapCloudLayer> layers;
    std::istringstream lines{std::string(skyAndSun)};std::string line;
    auto lower=[](std::string s){for(char& c:s)c=char(std::tolower(static_cast<unsigned char>(c)));return s;};
    while(std::getline(lines,line)){
        std::istringstream words(line);std::string command;if(!(words>>command))continue;
        command=lower(command);
        if(command=="rem")continue;
        if(command=="sky.addcloud"){layers.emplace_back();continue;}
        if(layers.empty()||command.rfind("cloud.",0)!=0)continue;
        auto& layer=layers.back();
        if(command=="cloud.setheight")words>>layer.height;
        else if(command=="cloud.settexscale")words>>layer.tiling;
        else if(command=="cloud.setspeed")words>>layer.speed[0]>>layer.speed[1];
        else if(command=="cloud.settexture"){
            std::string name;if(words>>name){name=lower(name);if(name.find('.')==std::string::npos)name+=".dds";layer.texture=name;}
        }
    }
    return layers;
}
// The picture the layer names if the game has it, else the shared texture/cloud1.dds, else none.
inline std::string cloudPicturePath(const MapCloudLayer& layer,const std::function<bool(const std::string&)>& exists){
    if(!layer.texture.empty()&&exists(layer.texture))return layer.texture;
    if(exists("texture/cloud1.dds"))return "texture/cloud1.dds";
    return {};
}
enum class CloudDrawing {None, Original, Volumetric, ModOwn};
// Desert Combat Neo draws its own clouds in both modes; otherwise only a map with a cloud layer and
// a picture for it gets clouds, and never at night.
inline CloudDrawing cloudDrawing(bool volumetricChosen,bool mapHasLayer,bool pictureFound,bool night,bool modOwnsClouds){
    if(modOwnsClouds)return CloudDrawing::ModOwn;
    if(!mapHasLayer||!pictureFound||night)return CloudDrawing::None;
    return volumetricChosen?CloudDrawing::Volumetric:CloudDrawing::Original;
}
}
