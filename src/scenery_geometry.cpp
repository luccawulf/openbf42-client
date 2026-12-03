// SPDX-License-Identifier: GPL-3.0-or-later
#include "scenery_geometry.hpp"
#include "tree_sway_commands.hpp"
#include "console_reused_float.hpp"
#include "binary.hpp"
#include "geometry_reference.hpp"
#include "soldier_geometry151.hpp"
#include "soldier_template_geometry.hpp"
#include <cmath>
#include <sstream>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
std::string key(std::string text){for(char& c:text)if(c>='A'&&c<='Z')c+=32;return text;}
float number(const std::string& text){std::istringstream input(text);float value=0;
    demand(bool(input>>value)&&std::isfinite(value),"Native admission requires a defined finite numeric argument");return value;}
simd::float3 vector(const std::string& text){
    // ref2::operator>>(Vec3), 0x8228a8: formatted float, character,
    // formatted float, character, formatted float. Separator isn't compared.
    std::istringstream input(text);float x=0,y=0,z=0;char a=0,b=0;
    demand(bool(input>>x>>a>>y>>b>>z)&&std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z),
        "Native admission requires three defined finite vector components");return {x,y,z};
}

}
std::shared_ptr<const SceneryGeometryTemplate> SceneryGeometryRegistry::find(const std::string& name)const{
    const auto i=templates_.find(key(name));if(i!=templates_.end()){i->second->used=true;return i->second;}
    const auto reference=originalGeometryStringReference(name);if(!reference)return {};
    demand(key(reference->className)=="standardmesh",("Lazy geometry class requires its original constructor and IStringInit: "+reference->className).c_str());
    demand(bool(workingSource),"Lazy geometry creation needs the original console source owner");
    auto value=std::make_shared<SceneryGeometryTemplate>();value->name=name;value->source=workingSource();
    templates_.emplace(key(name),value);active_=value;unadmittedSelection_=false;
    // createTemplate publishes and selects first. StandardMesh IStringInit
    // assigns the complete suffix to file without loading any resources.
    value->file=reference->initializer;value->used=true;return value;
}
std::shared_ptr<const SceneryGeometryTemplate> SceneryGeometryRegistry::active()const{
    demand(!unadmittedSelection_,"Native guard: geometry selection crossed an unsupported class/lookup");return active_;
}
AiStartupCommandResult SceneryGeometryRegistry::dispatch(const AiStartupCommand& command){
    const auto name=key(command.name);if(name.rfind("geometrytemplate.",0)!=0)return {AiStartupCommandStatus::Unsupported,{}};
    const auto property=name.substr(17);const auto& args=command.args;
    auto count=[&](size_t n){demand(args.size()==n,"Unsupported GeometryTemplate argument count/getter form");};
    try{
        if(property=="create"){
            count(2);
            // ClassManager::getClassInfo compares the complete registered name
            // with equalsIgnoreCase (0x390fbc -> 0x3a4d98), not a prefix.
            const auto kind=key(args[0]);
            if(kind!="standardmesh"&&kind!="animatedmesh"&&kind!="skeletoncollisionmesh"&&kind!="patchterrain"&&!(kind=="treemesh"&&treeRandom)){
                unadmittedSelection_=true;
                return {AiStartupCommandStatus::Unsupported,"GeometryTemplate class is not admitted: "+args[0]};
            }
            unadmittedSelection_=false;
            const auto found=templates_.find(key(args[1]));
            // Original createTemplate rejects duplicate names and clears active.
            // It does not replace or mutate the existing declaration.
            if(found!=templates_.end()){active_.reset();return {AiStartupCommandStatus::Applied,{}};}
            auto value=std::make_shared<SceneryGeometryTemplate>();value->name=args[1];value->source=command.source;
            if(kind=="animatedmesh")value->geometryClass=SceneryGeometryClass::AnimatedMesh;
            else if(kind=="skeletoncollisionmesh")value->geometryClass=SceneryGeometryClass::SkeletonCollisionMesh;
            else if(kind=="patchterrain"){
                value->geometryClass=SceneryGeometryClass::PatchTerrain;
                value->patchTerrain=std::make_shared<SceneryPatchTerrainTemplate>();
            }else if(kind=="treemesh"){
                value->geometryClass=SceneryGeometryClass::TreeMesh;
                value->treeSway.direction=originalTreeSwayDirection(treeRandom);
            }
            templates_.emplace(key(args[1]),value);active_=std::move(value);return {AiStartupCommandStatus::Applied,{}};
        }
        if(property=="active"){
            count(1);
            try{const auto value=find(args[0]);active_=value?templates_.at(key(value->name)):nullptr;unadmittedSelection_=false;}
            catch(...){unadmittedSelection_=true;throw;}
            return {AiStartupCommandStatus::Applied,{}};
        }
        // A bare file property reads the currently selected template's filename.
        if(!unadmittedSelection_&&active_&&property=="file"&&args.empty())return {AiStartupCommandStatus::Applied,{}};
        if(!unadmittedSelection_&&active_&&active_->patchTerrain){
            auto& terrain=*active_->patchTerrain;
            auto integer=[&]{count(1);std::istringstream input(args[0]);int32_t value;
                demand(bool(input>>value),"Invalid PatchTerrain integer");return value;};
            auto scalar=[&]{count(1);return number(args[0]);};
            auto string=[&]{count(1);return args[0];};
            if(property=="file")active_->file=string();
            else if(property=="materialmap")terrain.materialMap=string();
            else if(property=="materialsize")terrain.materialSize=integer();
            else if(property=="texbasename")terrain.texBaseName=string();
            else if(property=="detailtexname")terrain.detailTexName=string();
            else if(property=="detailtexscale")terrain.detailTexScale=scalar();
            else if(property=="texoffsetx")terrain.texOffsetX=integer();
            else if(property=="texoffsety")terrain.texOffsetY=integer();
            else if(property=="targettricount")terrain.targetTriCount=integer();
            else if(property=="worldsize")terrain.worldSize=scalar();
            else if(property=="yscale")terrain.yScale=scalar();
            else if(property=="waterlevel")terrain.waterLevel=scalar();
            else if(property=="seafloorlevel")terrain.seaFloorLevel=scalar();
            else if(property=="waveheight")(void)scalar(); // Original 0x2f0be0 immediately returns.
            else return {AiStartupCommandStatus::Unsupported,"Unrecovered PatchTerrain setter: "+command.name};
            active_->propertySources[property]=command.source;
            return {AiStartupCommandStatus::Applied,{}};
        }
        const bool treeProperty=property=="billboard"||property=="billboarddistance"||isTreeSwayProperty(property)||property=="color";
        if(property!="file"&&property!="scale"&&property!="setskin"&&property!="setloddistance"&&property!="texturefademaxdist"&&!(treeProperty&&treeRandom))
            return {AiStartupCommandStatus::Unsupported,"Unsupported GeometryTemplate command: "+command.name};
        demand(!unadmittedSelection_&&bool(active_),"GeometryTemplate setter needs an admitted active template");
        if(property=="file"){count(1);active_->file=args[0];}
        else if(treeProperty){
            count(1);
            if(active_->geometryClass!=SceneryGeometryClass::TreeMesh)
                return {AiStartupCommandStatus::Unsupported,"Geometry property requires its class-specific setter: "+command.name};
            if(property=="color"){
                const auto rgb=originalConsoleReusedFloatComponents<3>(args[0],"GeometryTemplate.color");
                active_->treeColor={rgb[0],rgb[1],rgb[2]};
            }else if(property=="billboarddistance")active_->billboardDistance=number(args[0]);
            else if(isTreeSwayProperty(property))setTreeSwayProperty(active_->treeSway,property,args[0],treeSwayArgument_,treeRandom);
            else{
                active_->billboard=treeBillboardArgument_.extract(args[0]);
                if(changedTreeBillboard)changedTreeBillboard(active_);
            }
        }
        else if(property=="setskin"){
            count(1);demand(active_->geometryClass==SceneryGeometryClass::AnimatedMesh,
                "GeometryTemplate.setSkin requires the original AnimatedMesh interface");active_->skin=args[0];
        }
        else if(property=="scale"){count(1);active_->scale=vector(args[0]);}
        else if(property=="setloddistance"){
            demand(active_->geometryClass!=SceneryGeometryClass::TreeMesh,"TreeMesh has no StandardMesh LOD-distance interface");
            count(2);std::istringstream input(args[0]);unsigned index=0;demand(bool(input>>index)&&index<10,
                "Native guard: original LOD-distance setter would exceed its ten-float array");
            active_->authoredLodDistances[index]=number(args[1]);
            active_->propertySources[property+":"+std::to_string(index)]=command.source;
        }else{
            demand(active_->geometryClass!=SceneryGeometryClass::TreeMesh,"TreeMesh has no StandardMesh texture-fade interface");
            count(1);const float distance=number(args[0]);active_->authoredTextureFadeMaxDistance=distance;
            active_->authoredTextureFadeInverseSquared=1.f/float(distance*distance);
        }
        active_->propertySources[property]=command.source;return {AiStartupCommandStatus::Applied,{}};
    }catch(const std::exception& error){return {AiStartupCommandStatus::Rejected,error.what()};}
}
StandardMeshInstance::StandardMeshInstance(std::shared_ptr<const SceneryGeometryTemplate> definition,GeometryBounds bounds)
    :declaration_(std::move(definition)),bounds_(bounds),scale_(declaration_?declaration_->scale:simd::float3{1,1,1}){
    demand(bool(declaration_),"StandardMesh instance requires actual template identity");
    if(declaration_->geometryClass==SceneryGeometryClass::PatchTerrain){
        // PatchTerrain::getRadius uses half the integral world width. The
        // terrain is world aligned and has no IScale interface.
        radius_=.5f*bounds_.maximum.x;
        geometry.radius=[this]{return radius_;};geometry.localBounds=[this]{return bounds_;};
        geometry.setTransformation=[](const auto&){};
        return;
    }
    if(declaration_->geometryClass==SceneryGeometryClass::SkeletonCollisionMesh){
        soldierCollision=std::make_shared<SoldierGeometry151>();
        const auto& shape=originalSoldierTemplateGeometry();
        radius_=shape.radius;bounds_=shape.bounds;
        geometry.radius=[this]{return radius_;};geometry.localBounds=[this]{return bounds_;};
        // SkeletonCollisionMesh::setTransformation (0x323b84) immediately returns.
        geometry.setTransformation=[](const auto&){};
        geometry.vertices=&soldierCollision->vertices;geometry.faces=&soldierCollision->faces;
        return;
    }
    radius_=bounds_.originRadius();
    // Original 0x870f10 copies the template scale before this same-scale call.
    // Consequently initial zero components also retain the original 0/0 path.
    if(declaration_->geometryClass!=SceneryGeometryClass::TreeMesh)setScale(declaration_->scale);
    geometry.radius=[this]{return radius_;};
    if(declaration_->geometryClass!=SceneryGeometryClass::SkeletonCollisionMesh){
        geometry.queryScale=[this]()->std::optional<simd::float3>{return scale_;};
        geometry.setScale=[this](simd::float3 scale){setScale(scale);};
    }
    if(declaration_->geometryClass==SceneryGeometryClass::TreeMesh){
        geometry.getObjectColor=[this]{
            demand(tree.has_value(),"Tree geometry lacks its instance");
            return simd::float3{float(tree->color[0]),float(tree->color[1]),float(tree->color[2])}/255.f;
        };
        geometry.setObjectColor=[this](simd::float3 rgb){
            demand(tree.has_value(),"Tree geometry lacks its instance");
            std::array<uint8_t,3> packed{};
            for(unsigned i=0;i<3;++i){
                const double scaled=double(rgb[i]*255.f);
                demand(std::isfinite(scaled)&&scaled>=INT32_MIN&&scaled<=INT32_MAX,"Tree color outside recovered integer range");
                packed[i]=uint8_t(uint32_t(int32_t(scaled))&255u);
            }
            tree->color=packed;
        };
    }
    geometry.localBounds=[this]{return bounds_;};
    geometry.setTransformation=[this](const auto& matrix){setTransformation(matrix);};
}
void StandardMeshInstance::bindStandardCollision(std::shared_ptr<CollisionSource> source){
    demand(source&&(declaration_->geometryClass==SceneryGeometryClass::StandardMesh||
        declaration_->geometryClass==SceneryGeometryClass::AnimatedMesh),"Invalid StandardMesh collision source");
    collisionSource_=std::move(source);
    standardCollision_=std::make_unique<MeshCollisionBinding>(collisionSource_->lods,collisionSource_->selected);
    if(scaled_)standardCollision_->standardScale=scale_;
    geometry.vertices=&standardCollision_->vertices;
    geometry.faces=&standardCollision_->faces;
}
void StandardMeshInstance::setTransformation(const simd::float4x4& matrix){
    // Standard86fcf0/Animated85dde0 retain the actual source matrix pointer.
    // Their shared scale helper8701ec has the same identity-scale/rotation/
    // restored-translation order as TreeMesh's recovered scale helper.
    transformation_=&matrix;if(scaled_)scaledTransformation_=treeCollisionTransform(matrix,scale_);
    if(tree&&tree->collision)tree->collision->treeWorld=treeCollisionTransform(matrix,scale_);
}
void StandardMeshInstance::setScale(simd::float3 requested){
    if(tree)tree->billboardBounds=tree->billboardBounds.rescaled(scale_,requested);
    bounds_=bounds_.rescaled(scale_,requested);
    // The original does not reorder the bounds after a negative scale.
    radius_=bounds_.originRadius();scale_=requested;largestScale_=scale_.x;
    if(largestScale_<scale_.y)largestScale_=scale_.y;
    if(largestScale_<scale_.z)largestScale_=scale_.z;
    scaled_=!(scale_.x==1.f&&scale_.y==1.f&&scale_.z==1.f);
    if(standardCollision_)standardCollision_->standardScale=scaled_?std::optional<simd::float3>{scale_}:std::nullopt;
    if(tree)setTransformation(*transformation_);
}
AiGeometryOperations StandardMeshInstance::aiOperations()const{
    return {[this]{return bounds_;},[this]()->std::optional<std::string>{
        if(declaration_->geometryClass==SceneryGeometryClass::TreeMesh||declaration_->geometryClass==SceneryGeometryClass::PatchTerrain)return {};
        return declaration_->file;
    }};
}
}
