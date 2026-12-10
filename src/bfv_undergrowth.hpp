// SPDX-License-Identifier: GPL-3.0-or-later
// A level's undergrowth layer (growth/underGrowth.wst): settings, material map, plant meshes and atlas.
// Loading only; the renderer builds and draws patches from it.
#pragma once
#include "bfv_growth.hpp"
#include "scene.hpp"
#include "vfs.hpp"
#include <map>
#include <string>

namespace bf {
struct BfvUndergrowthSource {
    BfvGrowthMaterials materials;
    std::map<std::string,Mesh> meshes;
    Bytes map;
    unsigned side=0;
    float viewDistance=70.f,fadeFraction=.3f;
    float nearHeight=1.f,nearAlpha=.4f,nearDistance=12.f,density=1.f;
    std::string texturePath;
};
BfvUndergrowthSource loadBfvUndergrowth(Vfs& resources,const std::string& prefix);
}
