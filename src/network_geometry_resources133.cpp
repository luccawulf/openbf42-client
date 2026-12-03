// SPDX-License-Identifier: GPL-3.0-or-later
#include "network_geometry_resources133.hpp"
#include "tree_mesh_stream.hpp"
#include "skeletal_animation.hpp"
#include "soldier_template_geometry.hpp"
#include "binary.hpp"
#include "portal_mesh.hpp"
#include "ppc_numeric.hpp"
#include "terrain_patch_textures.hpp"
#include "terrain_heightmap.hpp"
#include <sstream>

namespace bf::net {
namespace {
// Patch::load reads one RLE block for each *named* patch. The ordinary file
// stream never enters the DDS checksum. Keep its cursor across patch rows.
void readPatchShadowBits(Reader& reader){
    if(!reader.u32())return;
    const auto rows=reader.u32();reader.need(size_t(rows)*4);
    uint64_t words=rows;
    for(uint32_t i=0;i<rows;++i)words+=reader.u32();
    demand(words<=(reader.bytes.size()-reader.p)/2,"Truncated terrain lightmap shadow runs");
    reader.skip(size_t(words)*2);
}
bool loadPatchTerrain(const SceneryGeometryTemplate& definition,const NetworkTextureFiles& files,
    NetworkTextureLoading& textures,const std::string& levelPath,GeometryBounds& bounds){
    const auto& terrain=*definition.patchTerrain;
    const auto heights=files.open(definition.file+".raw");if(!heights)return false;
    const auto format=originalHeightmapFormat(heights->size());if(!format)return false;
    const auto side=format->side;
    if(format->bits==8)(void)files.open(definition.file+"_d.raw");
    demand(side>=64&&terrain.materialSize>0&&terrain.worldSize>=1&&double(terrain.worldSize)<=UINT32_MAX,
        "PatchTerrain configuration would give an undefined grid dimension");
    const float width=float(uint32_t(terrain.worldSize));
    bounds={{0,0,0},{width,65535.f*(terrain.yScale/256.f),width}};

    // PatchTerrain resets the temporary override to DEFSKIPMMTMP after its
    // detail lookup, even when an earlier caller had installed another value.
    {
        struct Reset{NetworkTextureLoading& textures;~Reset(){textures.setTemporaryMipSkip(UINT32_MAX);}} reset{textures};
        textures.setTemporaryMipSkip(0);textures.loadTexture(terrain.detailTexName);
    }
    auto slash=terrain.texBaseName.rfind('/');
    if(slash==std::string::npos)slash=terrain.texBaseName.rfind('\\');
    const auto shadow=files.open(terrain.texBaseName.substr(0,slash)+"\\LightmapShadowBits.lsb");
    std::optional<Reader> shadowStream;
    if(shadow)shadowStream.emplace(Reader{*shadow});
    visitTerrainPatchTextures(side/64,terrain.texOffsetX,terrain.texOffsetY,terrain.texBaseName,
        [&](uint32_t,uint32_t,const auto& name){
            textures.loadTexture(name);textures.loadTexture("defaultTexture");
            if(shadowStream)readPatchShadowBits(*shadowStream);
        });
    const auto materials=files.open(terrain.materialMap+".raw");
    const auto size=uint32_t(terrain.materialSize);
    if(materials&&((size&1)||materials->size()!=uint64_t(size)*size))return false;
    demand(!levelPath.empty(),"PatchTerrain needs the current game level path");
    textures.loadTexture(levelPath+"Textures/terrainDefault");
    const auto end=definition.file.find_last_of("/\\");
    const auto dir=end==std::string::npos?std::string{}:definition.file.substr(0,end)+"/";
    textures.loadShader(dir+"WaterShader/WaterElala");
    return true;
}
auto readCollisionSections(const Bytes& bytes,uint32_t version){
    Reader reader{bytes};reader.skip(version>=10?33:32);
    const auto count=reader.count(64);
    auto source=std::make_shared<StandardMeshInstance::CollisionSource>();
    source->lods.reserve(count);
    for(uint32_t i=0;i<count;++i){
        const auto size=reader.u32();reader.need(size);const auto end=reader.p+size;
        source->lods.push_back(size?readCollisionMesh(reader,end):CollisionMeshData{});
        demand(reader.p==end,"Original geometry collision section was not fully consumed");
    }
    return source;
}
void validateMeshTail(const Bytes& bytes,const OriginalMeshShaderMetadata& metadata){
    if(metadata.version<=8)return;
    Reader reader{bytes,metadata.afterLodsOffset};
    // Stream load's first word gates the separate shadow-LOD count. The
    // shadow loader reads the same serialized block headers/data, but neither
    // shadow material names nor renderer buffer allocation request shaders.
    if(reader.u32()){
        const auto lods=reader.count(64);
        for(uint32_t lod=0;lod<lods;++lod){
            const auto count=reader.count(4096);std::vector<uint64_t> sizes;sizes.reserve(count);
            for(uint32_t block=0;block<count;++block){
                (void)reader.string();reader.skip(12);reader.u32();reader.u32();
                const auto stride=reader.u32(),vertices=reader.u32(),indices=reader.u32();reader.u32();
                sizes.push_back(uint64_t(stride)*vertices+uint64_t(indices)*2);
            }
            for(const auto size:sizes){demand(size<=SIZE_MAX,"Geometry shadow block size overflow");reader.skip(size_t(size));}
        }
    }
    if(reader.u32()){
        // The shared recovered parser validates the registered PortalMesh
        // class and performs its required pre-v4 BSP rebuild. Its original
        // stream loader does not issue texture or console-file requests.
        (void)readStandardMeshPortals(bytes);
    }
    // Retail stream loading does not require EOF after the optional portal.
}
}
NetworkGeometryResources133::NetworkGeometryResources133(NetworkTextureFiles files,
    NetworkTextureLoading& textures,NetworkGeometrySettings133 settings)
    :files_(std::move(files)),textures_(textures),settings_(std::move(settings)){
    demand(bool(files_.exists)&&bool(files_.open),"Geometry resources require original file-manager services");
}
bool NetworkGeometryResources133::isBuilt(const Definition& definition)const{
    const auto at=states_.find(definition);return at!=states_.end()&&at->second.built;
}
const std::string& NetworkGeometryResources133::builtMeshFile(const Definition& definition)const{
    demand(isBuilt(definition),"Received geometry has no completed resource build");
    return states_.at(definition).builtMeshFile;
}
void NetworkGeometryResources133::loadTreeBillboard(const Definition& definition){
    if(!definition->billboard)return;
    textures_.setTemporaryMipSkip(0);
    struct Restore{NetworkTextureLoading& textures;~Restore(){textures.setTemporaryMipSkip(UINT32_MAX);}} restore{textures_};
    textures_.loadTexture(settings_.treeBillboardPath+"/"+definition->name);
}
AiStartupCommandResult NetworkGeometryResources133::rendererCommand(const AiStartupCommand& command,const SceneryGeometryRegistry& registry){
    const auto name=canonical(command.name);
    if(name=="treerenderer.billboardpath"&&command.args.size()==1){
        settings_.treeBillboardPath=command.args.front();
    }else if(name=="sky.setskytextures"&&command.args.size()==skyFaceNames_.size()){
        // The six command arguments are distinct retained extractor destinations.
        for(size_t i=0;i<skyFaceNames_.size();++i){
            std::istringstream input(command.args[i]);std::string value;
            if(input>>value)skyFaceNames_[i]=std::move(value);
        }
    }else if(name=="sky.initsky"&&command.args.empty()){
        if(auto definition=registry.find("SkyBox")){
            // 0x356e6c..0x356ebc temporarily disables StandardMesh simplification
            // during createGeometry, then restores the engine-wide setting.
            {
                struct Restore{bool& setting;bool previous;~Restore(){setting=previous;}} restore{settings_.simplifyMeshes,settings_.simplifyMeshes};
                settings_.simplifyMeshes=false;
                skyBox_=createMeshInstance(definition);
            }
            // up, down, front, back, left, right follow the mesh's own shader loads.
            // The six calls still happen when a template exists but creation failed.
            for(const auto& face:skyFaceNames_)textures_.loadTexture(face);
        }
    }else if(name=="sky.addcloud"&&command.args.empty()){
        cloudLayers_.push_back(createMeshInstance(registry.find("Cloud")));
    }else return {};
    return {AiStartupCommandStatus::Applied,{}};
}
std::shared_ptr<StandardMeshInstance> NetworkGeometryResources133::createStandardMeshInstance(const Definition& definition){
    if(!definition)return {};
    demand(definition->geometryClass==SceneryGeometryClass::StandardMesh,
        "Animated geometry instances require their actual skeleton/skin owner");
    return createMeshInstance(definition);
}
std::shared_ptr<StandardMeshInstance> NetworkGeometryResources133::createMeshInstance(const Definition& definition){
    if(!definition||!prepare(definition))return {};
    const auto& state=states_.at(definition);
    auto mesh=std::make_shared<StandardMeshInstance>(definition,state.bounds);
    if(definition->geometryClass==SceneryGeometryClass::StandardMesh||definition->geometryClass==SceneryGeometryClass::AnimatedMesh)
        mesh->bindStandardCollision(state.collision);
    if(definition->geometryClass==SceneryGeometryClass::TreeMesh){
        demand(bool(settings_.treeScaleRandom)&&bool(settings_.treeSwayRandom),"Tree instance requires the shared libc and engine random owners");
        auto& tree=mesh->tree.emplace();
        mesh->geometry.setObjectColor(definition->treeColor);
        tree.billboardBounds=state.billboardBounds;tree.source=state.collision;
        auto scale=definition->scale;
        // 0x32c29c..0x32c408: one libc rand()%255 per axis, then a
        // double-precision multiply, divide and fused addition before stfs.
        for(size_t axis=0;axis<3;++axis){
            const auto draw=settings_.treeScaleRandom();
            scale[axis]=float(std::fma(-.3,.6*double(draw%255)/255.,double(scale[axis])));
        }
        tree.collision=std::make_shared<MeshCollisionBinding>(tree.source->lods,tree.source->selected,MeshCollisionBinding::Kind::Tree);
        mesh->geometry.vertices=&tree.collision->vertices;mesh->geometry.faces=&tree.collision->faces;
        mesh->setScale(scale);
        // CollisionSwayer constructs its Swayer base only after setScale.
        tree.swayPhasesAndSpeed=originalTreeSwayPhases(settings_.treeSwayRandom);
    }else if(definition->geometryClass==SceneryGeometryClass::AnimatedMesh){
        // IAnimatedMesh::setSkeleton keeps the prior skeleton if the counts disagree.
        // The ARM renderer skins on the CPU using the ordered source influences.
        mesh->geometry.setSkeleton=[owner=mesh.get(),source=state.animatedMesh,skin=state.skin](const auto& skeleton){
            auto previous=owner->boundSkeleton.lock();
            if(!skeleton||previous==skeleton||(previous&&previous->bones.size()!=skeleton->bones.size()))return;
            owner->boundSkeleton=skeleton;
            if(source&&skin){
                if(!source->mesh){source->mesh=decodeStandardMesh(source->bytes,false,NonfiniteMeshUv::PreserveOriginal);Bytes{}.swap(source->bytes);}
                if(!source->mesh->parts.empty())owner->skinnedMesh=std::make_shared<SkinnedMesh>(*source->mesh,*skin,*skeleton);
            }
        };
    }
    // removeMesh (0x327510) shifts the remaining pointers left. Filtering
    // expired weak pointers at traversal preserves that order and never
    // prolongs a temporary precache object's life.
    if(state.needsInstanceLightmap&&!lightmapsLoaded_)lightmapInstances_.push_back(mesh);
    return mesh;
}
bool NetworkGeometryResources133::prepare(const Definition& definition){
    demand(bool(definition),"Geometry resource creation requires a real template identity");
    demand(states_.size()<65536||states_.count(definition),"Native geometry resource owner exceeds 65536 templates");
    auto& state=states_[definition];
    demand(!state.building,"Native guard: recursive geometry resource construction");
    NetworkGeometryRequest133 request;request.templateName=definition->name;request.geometryClass=definition->geometryClass;
    if(definition->geometryClass==SceneryGeometryClass::PatchTerrain){
        // Its template constructs and initializes a fresh terrain each time.
        // Only TextureManager/ShaderManager retain named resources.
        demand(bool(definition->patchTerrain),"PatchTerrain lacks its declaration");
        request.meshFile=definition->file+".raw";
        request.built=loadPatchTerrain(*definition,files_,textures_,settings_.levelPath,state.bounds);
        state.built=request.built;state.builtMeshFile=request.meshFile;requests_.push_back(std::move(request));
        return state.built;
    }
    request.alreadyBuilt=state.built;
    if(state.built){request.built=true;request.skinLoaded=bool(state.skin);requests_.push_back(std::move(request));return true;}
    state.building=true;
    try{
        if(definition->geometryClass==SceneryGeometryClass::TreeMesh){
            request.meshFile="TreeMesh/"+definition->file+".tm";
            const auto bytes=files_.open(request.meshFile);
            if(!bytes||bytes->size()<4||Reader{*bytes}.u32()!=3){
                state.building=false;requests_.push_back(std::move(request));return false;
            }
            auto tree=readTreeMeshStream(*bytes);
            for(const auto& group:tree.groups)for(const auto& block:group)textures_.loadTexture(block.texture);
            loadTreeBillboard(definition);
            state.collision=std::make_shared<StandardMeshInstance::CollisionSource>();
            state.collision->lods.push_back(std::move(tree.collision));
            state.bounds=tree.bounds;state.billboardBounds=tree.billboardBounds;
            state.builtMeshFile=request.meshFile;state.built=true;state.building=false;request.built=true;
            requests_.push_back(std::move(request));return true;
        }
        if(definition->geometryClass==SceneryGeometryClass::SkeletonCollisionMesh){
            // 0x324dc8 creates directly from the template's embedded point
            // table. It performs no file, skin, shader or texture load.
            state.bounds=originalSoldierTemplateGeometry().bounds;
            state.building=false;state.built=true;request.built=true;
            requests_.push_back(std::move(request));return true;
        }
        const bool animated=definition->geometryClass==SceneryGeometryClass::AnimatedMesh;
        demand(animated||definition->geometryClass==SceneryGeometryClass::StandardMesh,"Unsupported geometry resource class");
        request.meshFile=(animated?settings_.animatedMeshPath:settings_.standardMeshPath)+definition->file+".sm";
        auto bytes=files_.open(request.meshFile);
        if(!bytes){state.building=false;requests_.push_back(std::move(request));return false;}
        const auto metadata=animated?readOriginalAnimatedMeshShaderMetadata(*bytes):readOriginalMeshShaderMetadata(*bytes);
        state.collision=readCollisionSections(*bytes,metadata.version);
        request.storedLods=metadata.storedLods.size();request.retainedLods=metadata.retainedLodCount;
        if(animated){
            // AnimatedMeshTemplate::loadLod2fc0a0 returns the underlying mesh
            // loader's result even if Skin construction fails. Each reached LOD
            // retries only while the template's skin pointer remains null.
            for(size_t lod=0;lod<metadata.storedLods.size()&&!state.skin;++lod){
                ++request.skinLoadAttempts;
                if(const auto skin=files_.open(definition->skin)){
                    Reader header{*skin};const auto version=header.u32();
                    if(version==1||version==2)state.skin=std::make_shared<TrackSkin>(decodeTrackSkin(*skin));
                }
            }
        }
        request.skinLoaded=bool(state.skin);
        validateMeshTail(*bytes,metadata);
        // load(stream)86cf9c/861378 performs this request after the mesh stream
        // sections and before build invokes loadShaders. The gate uses .tga;
        // TextureManager still chooses its actual handler by original rules.
        state.needsInstanceLightmap=metadata.objectLightmap;
        if(metadata.objectLightmap){
            const auto lightmap="Texture/ObjectLightmaps/"+definition->name+".tga";
            if(files_.exists(lightmap)){
                request.objectLightmapRequested=true;
                state.needsInstanceLightmap=!textures_.loadTexture(lightmap);
            }
        }
        if(animated)textures_.loadAnimatedMeshShaders(metadata,definition->file,settings_.simplifyMeshes);
        else textures_.loadStandardMeshShaders(metadata,definition->file,settings_.simplifyMeshes);
        // build86d324/861700 publishes the byte only after stream resources and
        // all material shader requests. The following builder query/addRef has
        // no additional resource request; no native renderer object is claimed.
        if(animated&&state.skin){state.animatedMesh=std::make_shared<AnimatedSource>();state.animatedMesh->bytes=std::move(*bytes);}
        state.builtMeshFile=request.meshFile;state.bounds=metadata.bounds;state.built=true;state.building=false;request.built=true;
        requests_.push_back(std::move(request));return true;
    }catch(...){state.building=false;requests_.push_back(std::move(request));throw;}
}
void NetworkGeometryResources133::loadLightmapPalette(const std::string& levelPath){
    const auto base=levelPath+"ObjectLightmaps/Palette";
    auto bytes=files_.open(base+".pal");
    size_t at=24,stride=4;
    if(!bytes){bytes=files_.open(base+".act");at=0;stride=3;}
    ObjectLightmapPalette palette;
    if(bytes&&bytes->size()<at+palette.size()*stride)
        throw std::runtime_error("Truncated level lightmap palette: "+base);
    for(size_t i=0;i<palette.size();++i,at+=stride){
        if(bytes)palette[i]={(*bytes)[at],(*bytes)[at+1],(*bytes)[at+2],255};
        else palette[i]={0,uint8_t(i),uint8_t(i),255};
    }
    palette_=palette;
}
void NetworkGeometryResources133::loadLightmaps(const std::string& levelPath){
    if(lightmapsLoaded_||!palette_)return;
    textures_.withObjectLightmapPalette(*palette_,[&]{
        for(const auto& entry:lightmapInstances_)if(auto mesh=entry.lock()){
            const auto position=mesh->sourceTransformation().columns[3];
            const auto path=levelPath+"ObjectLightmaps/"+mesh->declaration().name+"_"+
                std::to_string(originalPpcFctiwz(position.x))+"-"+std::to_string(originalPpcFctiwz(position.y))+"-"+
                std::to_string(originalPpcFctiwz(position.z))+".tga";
            textures_.loadTexture(path);
        }
    });
    lightmapsLoaded_=true;
    lightmapInstances_.clear();
}
}
