// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "rfa.hpp"
#include <map>
#include <memory>
#include <limits>
#include "vfs.hpp"
#include "dds.hpp"
#include <simd/simd.h>

namespace bf {
struct MeshLandscape;
struct FiniteWaterSurface;
struct Terrain {
    std::string name, prefix, textureBase;
    std::string detailTextureName="detailmap.tga"; // PatchTerrainTemplate +0x44 constructor default.
    float texOffsetX=0, texOffsetY=0;
    uint32_t side;
    float worldSize, yScale, waterLevel;
    std::vector<float> heights;
    std::vector<uint16_t> heightSamples; // Original samples for collision arithmetic.
    float seaFloorLevel=5; // PatchTerrainTemplate constructor, 0x2efd08.
    float waterBelowLevel=-std::numeric_limits<float>::infinity();
    Bytes packedMaterials;
    uint32_t materialSide=0;
    float materialScale=0;
    void loadMaterialMap(const Bytes& raw,uint32_t size);
    std::shared_ptr<const FiniteWaterSurface> finiteWater;
    // The weather's swell over the sea (0.24.0, sea_state.hpp): metres each side of waterLevel, which a
    // storm itself raises. seaMoves: either has ever moved on this map, so floating things must not doze.
    float seaLevel=0,seaSwell=0;double seaTime=0;bool seaMoves=false; // seaLevel: the map's own, once it moves
    // Raised this far over the map's own level; and that level again, for a copy that starts a new game.
    void raiseSea(float rise,float swell,double time){
        if(!seaMoves){seaLevel=waterLevel;seaMoves=true;}
        waterLevel=seaLevel+rise;seaSwell=swell;seaTime=time;
    }
    void settleSea(){if(seaMoves)waterLevel=seaLevel;seaSwell=0;seaMoves=false;}
    float waterLevelAt(float x,float z,float swellShare=1) const;
    float waterLevelAt(simd::float3 point,float swellShare=1) const;
    unsigned materialAt(float x,float z) const;
    static Terrain load(Archive& archive);
    static Terrain load(Vfs& assets, const std::string& level);
    float heightAt(float x,float z) const;
    // PatchTerrain render cells address the height grid periodically, including
    // the final cell connecting the last sample to sample zero.
    float renderHeight(int x,int z) const;
    // Conservative whole-tile draw instances of the original wrapped cells.
    // Coordinates are in the original world (before the viewer's half-map shift).
    std::vector<simd::float3> renderTileOffsets(simd::float3 eye,float radius) const;
    struct SurfaceSample {float height;simd::float3 normal;};
    // Recovered getHeightAndNormal branch with Phong interpolation disabled.
    // Separate from the viewer query until collision dispatch is integrated.
    SurfaceSample facetedCollisionSurfaceAt(float x,float z) const;
    // PatchTerrain::getNormal 0x2e7640, used by prone orientation. This query
    // uses the facet normal regardless of the height-query Phong setting.
    simd::float3 collisionNormalAt(float x,float z) const;
    std::shared_ptr<const MeshLandscape> landscape;
    Image textureAtlas(Vfs& assets) const;
    // Whether the dry ground is painted snowy (0.24.0): an eighth of it or more near white. Of the game's
    // own maps the Bulge, Telemark, Hellendoorn and Eagle's Nest are, by far; no other reaches 6%.
    bool winterGround(Vfs& assets) const;
    std::string detailTextureAsset(Vfs& assets) const;
};
// A deliberate subset: literal GeometryTemplate properties only, not a CON VM.
std::map<std::string,std::string> terrainProperties(const std::string& text);
}
