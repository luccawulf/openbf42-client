// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scene.hpp"
#include "terrain.hpp"
#include "ai_startup.hpp"
#include "console_arguments.hpp"
#include <array>
namespace bf {
// Authored ShaderManager texture parameter. RCM faces retain file order,
// matching TextureHandlerCube and D3DCUBEMAP_FACES (+X,-X,+Y,-Y,+Z,-Z).
struct AuthoredEnvironmentMap {
    std::string source;
    std::string texture2D;
    std::array<std::string,6> facePaths;
    std::array<Image,6> faces;
    static std::array<std::string,6> readFaces(const std::string&);
    static AuthoredEnvironmentMap load(Vfs&,const std::string& levelPrefix);
};
simd::float4 standardMeshEnvironmentColor(simd::float4 previous,simd::float3 environment);
// Original directional StandardMesh lighting. Material ambient is 1 and
// emissive is 0 in StandardMeshShaderBuilder::endShader. These world settings
// are distinct from water's specular light and animated-soldier lighting.
struct StandardMeshLighting {
    simd::float3 sunDirection={0,.707f,.707f};
    simd::float3 globalAmbient={1,1,1},ambient={0,0,0},diffuse={1,1,1},specular={1,1,1};
    // Battlefield Vietnam: renderer.SecondaryDiffuseColor, a back light from the sun's opposite bearing at its height, and
    // renderer.LMambientColor, the ambient a lightmapped object adds (RefractorForge, EngineLight.cs).
    simd::float3 secondaryDiffuse={0,0,0},lightmapAmbient={0,0,0};
    static StandardMeshLighting load(Vfs&,const std::string& levelPrefix);
    simd::float3 vertexColor(const MeshPart&,simd::float3 normalEye,simd::float3 eye,
                            simd::float3 lightEye) const;
};
// Literal map settings, with no procedural replacement textures.
struct WaterAppearance {
    std::string layer1,layer2,normalMap;
    simd::float3 shallow,deep,specular,light;
    simd::float2 direction1,direction2,normalDirection;
    float tile1,tile2,normalTile,scroll1,scroll2,normalScroll,alphaDepth,colorDepth,shallowAlpha,streak;
    bool specularEnabled;
    // False for Battlefield Vietnam's maps, which set their water by colour and depth only (its shader draws
    // the rest): no texture layers, scrolling or sun streak. Drawn as Enhanced water in their colours.
    bool authoredLayers=true;
    static WaterAppearance load(const std::string&);
    // All three original water setters use TextureManager::load, including
    // its missing-file fallback and the level's alternative texture paths.
    void resolveTextures(Vfs&,const std::string& levelPrefix);
    simd::float4 vertexColor(float waterHeight,float groundHeight) const;
    // Retail 64x64 lookup cube: encoded half vectors, not reflected scenery.
    std::array<Image,6> halfVectorCube() const;
    simd::float3 specularColor() const;
    static float normalMipBias(float cameraHeight,float waterHeight);
};
struct SkyAppearance {
    Mesh mesh;
    std::string meshPath;
    float rotationDegrees=0,heightOffset=0;
    static SkyAppearance load(Vfs&,const std::string& levelPrefix);
};
struct WaterScroll {
    float layer1=0,layer2=0,normal=0;
    void advance(float seconds,const WaterAppearance&);
    simd::float4 offsets(const WaterAppearance&) const;
    simd::float2 normalOffset(const WaterAppearance&) const;
};
struct WorldFog {
    float viewDistance=500,start=75,end=500;
    simd::float3 color={1,1,1};
    bool enabled=false;
    static WorldFog load(const std::string& mapInit);
    void setViewDistance(float);
    bool setStart(float);
    bool setEnd(float);
    // The Mac D3D wrapper ignores RANGEFOGENABLE and selects GL_LINEAR.
    // The caller supplies eye-space depth, not radial world distance.
    float visibility(float eyeDepth) const;
    // PatchShaderBuilder::beginDrawMesh halves and byte-quantizes fog RGB
    // for both passes when specular selects the two-pass water method.
    simd::float3 waterColor(bool specularEnabled) const;
};
// State written while executing a level's original renderer console commands.
struct LevelRenderSettings {
    WorldFog fog;
    StandardMeshLighting lighting;
    OriginalConsoleBoolArgument fogEnableArgument,treeSwayArgument;
    bool treeSwayEnabled=true; // Setup::loadWorld writes this before running scripts.
    bool assignedFogEnable=false,assignedFogColor=false,assignedFogStart=false,assignedFogEnd=false,assignedViewDistance=false;
    std::array<bool,6> assignedLighting{}; // one per entry of environment.cpp's mapLighting
    // Remote clients have no AI settings owner. A command requiring its
    // notification remains explicit when the loaded script enables AI.
    AiStartupCommandResult command(const AiStartupCommand&,bool aiLevel=false);
    void applyTo(WorldFog&,StandardMeshLighting&) const;
};
struct WaterSurfaceVertex {
    simd::float3 position; // 0..256 local X/Z, Y=0
    simd::float4 color;
    simd::float2 uv; // 0..16 original per-cell texture coordinates
    float shoreDistance=32,depth=0;
};
struct WaterSurfaceCell {
    unsigned divisions=16;
    bool visible=false;
    std::vector<WaterSurfaceVertex> vertices;
};
struct WaterSurfaceInstance {
    size_t sourceCell;
    simd::float3 origin;
};
// Original zero-wave water cell geometry. Source colors/masks are reused
// modulo the map size while instance coordinates continue beyond the map.
class WaterSurface {
    unsigned side_=0;
    float level_=0;
public:
    std::vector<WaterSurfaceCell> cells;
    static bool hasVisibleCells(const Terrain&);
    static WaterSurface load(const Terrain&,const WaterAppearance&,bool shorelineDetail=false);
    unsigned side() const{return side_;}
    static float visibleRadius(float fieldOfView,float aspect,float farPlane);
    // Conservative original camera range; renderer clipping may remove extra
    // cells. This avoids re-creating color vertices when the camera moves.
    std::vector<WaterSurfaceInstance> instances(simd::float3 camera,
        float fieldOfView,float aspect,float farPlane) const;
};
}
