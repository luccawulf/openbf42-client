// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <cmath>
#include <stdexcept>

namespace bf {
inline int32_t terrainTextureOffset(float offset){
    if(!std::isfinite(offset)||offset!=std::trunc(offset)||double(offset)<INT32_MIN||double(offset)>INT32_MAX)
        throw std::runtime_error("Invalid integer terrain texture offset");
    return int32_t(offset);
}
// PatchTerrain::init 0x2e466c..0x2e4948. The writer addresses destination
// patches in rows, while the archive names start at zero inside the crop.
template<class Visit> void visitTerrainPatchTextures(uint32_t cells,int32_t offsetX,int32_t offsetZ,
    const std::string& base,Visit&& visit){
    const auto end=[cells](int32_t offset){return cells-(offset<0?0u-uint32_t(offset):uint32_t(offset));};
    const uint32_t firstX=uint32_t(std::max(offsetX,0)),firstZ=uint32_t(std::max(offsetZ,0));
    const uint32_t endX=std::min(cells,end(offsetX)),endZ=std::min(cells,end(offsetZ));
    for(uint32_t z=firstZ;z<endZ;++z)for(uint32_t x=firstX;x<endX;++x){
        char suffix[32];std::snprintf(suffix,sizeof(suffix),"%02ux%02u",x-firstX,z-firstZ);
        visit(x,z,base+suffix);
    }
}
}
