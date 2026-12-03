// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scene.hpp"
#include "dds.hpp"
#include "ai_startup.hpp"
#include <array>
namespace bf {
struct LensFlarePart {
    std::string texture,authoredTexture;
    simd::float2 size={1,1},size2={1,1};
    simd::float4 color={255,255,255,255},color2={255,255,255,255};
    float rotation=1,fadeAngleFactor=1;
    bool corona=false;
};
struct LensFlareDefinition {
    std::string name;
    int flareCount=0,coronaCount=0;
    float scaleDistance=15;
    bool isSun=false; // Set on the template when Sky resolves its named sun.
    std::vector<LensFlarePart> parts;
};
struct LensFlareInstance {
    std::shared_ptr<LensFlareDefinition> definition;
    std::string name;
    simd::float3 position={0,0,0};
};
struct LensFlareTextureRequest {
    std::string requested,resolved;
    bool usedFallback=false;
};
// Ordered projection of the authored environment scripts. It shares VFS/mod
// precedence and original run/include handling; no map-specific flare stack.
struct LensFlareScene {
    std::vector<LensFlareInstance> instances;
    std::map<std::string,Image> textures;
    std::vector<LensFlareTextureRequest> textureRequests;
    std::vector<AiStartupDiagnostic> diagnostics;
    std::string sunName;
    simd::float3 sunDirection={0,0,0};
    static LensFlareScene load(Vfs&,const std::string& levelPrefix);
};
AiStartupCommandResult applyLensFlareProperty(LensFlareDefinition&,const AiStartupCommand&,
    const std::function<std::string(const std::string&)>& loadTexture);
using SkyCommandObserver=std::function<void(const AiStartupCommand&,const LensFlareDefinition*)>;
LensFlareScene readLensFlareScene(const AiStartupConsole::Reader&,const std::string& entry,
    const std::function<std::string(const std::string&)>& loadTexture,const SkyCommandObserver& observe={});
}
