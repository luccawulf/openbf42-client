// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scene.hpp"
#include "level_textures.hpp"
#include "terrain.hpp"
#include <functional>

namespace bf {
struct BfvForestObject {
    std::string name,type,source,geometryFile;
    std::map<std::string,std::string> properties;
    uint32_t collisionGroups=0;
};
void loadBfvForest(Scene&,Vfs&,const Terrain&,const LevelTexturePaths&,
                   const std::function<BfvForestObject(const std::string&)>& object);
}
