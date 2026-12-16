// SPDX-License-Identifier: GPL-3.0-or-later
#include "network_content_objects136.hpp"
#include "object_kit151.hpp"
#include "object_firearm_life151.hpp"
#include "network_effect_resources132.hpp"
#include "bundle_child_variant.hpp"
#include "lens_flare.hpp"
namespace bf::net {
NetworkContentObjectResources136::NetworkContentObjectResources136(NetworkContentRuntime132& runtime,
    NetworkTextureLoading& textures,NetworkGeometryResources133& geometry,NetworkContentObjectServices136 services)
    :runtime_(runtime),textures_(textures),geometry_(geometry),services_(std::move(services)){
    demand(services_.common.identities&&services_.common.world&&services_.common.responses&&
        services_.common.game==&runtime_.game()&&services_.common.traversal&&services_.common.destruction&&services_.particles,
        "Content objects require the actual level Game and shared world/component owners");
}
ObjectSimpleOwner136* NetworkContentObjectResources136::simpleOwner(ObjectNode& object)const{
    const auto found=simpleByNode_.find(&object);
    return found==simpleByNode_.end()?nullptr:found->second;
}
size_t NetworkContentObjectResources136::flareVertexCount(ObjectNode& object)const{
    auto it=flareGeometry_.find(&object);return it==flareGeometry_.end()?0:it->second.vertices.size();
}
void NetworkContentObjectResources136::constructFlare(ObjectNode& object,const ObjectTemplateDeclaration& definition){
    const auto& data=*definition.lensFlare;
    if(data.parts.empty())return;
    const size_t count=size_t(data.flareCount)+size_t(data.coronaCount);
    demand(count<=data.parts.size(),"LensFlare template contains fewer parts than its declared counts");
    object.updateFlags(0x1000);
    // The constructor creates render-only geometry. LensFlare::getGeometry
    // itself returns null, so it cannot supply the object's collision bounds.
    auto& geometry=flareGeometry_[&object];
    geometry.vertices.resize(count*4,simd::float3{0,0,0});
    if(!flareShader_){
        demand(!runtime_.fileExists("shaders/flareshader.vsh"),"LensFlare vertex shader source requires renderer compile-time selection");
        if(auto compiled=runtime_.readFile("shaders/flareshader.vso"))flareShader_=std::make_shared<Bytes>(std::move(*compiled));
        else runtime_.console().diagnostics.push_back({definition.source,"Error loading: Shaders/FlareShader vertex shader",true});
    }
    geometry.shader=flareShader_;
}
NetworkContentObjectResources136::~NetworkContentObjectResources136(){
    // Native cancellation after a partial constructor still owns the complete
    // graph. Delete roots while every child owner remains available to dispatch.
    try{destroyAll();}catch(...){std::terminate();}
}
void NetworkContentObjectResources136::discardReleasedOwners(){
    auto discard=[](auto& owners){
        owners.erase(std::remove_if(owners.begin(),owners.end(),[](const auto& o){return o->released();}),owners.end());
    };
    for(const auto& entry:simple_)if(entry->released()){
        auto* node=entry->allocatedObject();
        flareGeometry_.erase(node);
        simpleByNode_.erase(node);
    }
    discard(simple_);discard(sprites_);discard(meshParticles_);
}
void NetworkContentObjectResources136::destroyAll(){
    for(auto& owner:simple_)if(owner->allocatedObject()&&!owner->released()&&!owner->allocatedObject()->parent)owner->immediateDestroy();
    flareGeometry_.clear();
}
ObjectPrecacheInstance136 NetworkContentObjectResources136::create(std::shared_ptr<const ObjectTemplateDeclaration> definition){
    // Console callers may recover from one failed create and try another. Keep
    // this diagnostic local to the current graph construction, while retaining
    // the deepest failure as nested parents unwind.
    if(!constructionDepth_)failedConstruction_.reset();
    struct ConstructionScope {size_t& depth;explicit ConstructionScope(size_t& d):depth(d){++depth;}~ConstructionScope(){--depth;}} scope(constructionDepth_);
    demand(bool(definition),"Null original object template factory input");
    try{
    if(definition->templateClass==0x94a0){
        ObjectSpriteServices136 sprite{services_.common.identities,services_.common.world,
            services_.common.destruction,services_.particles,
            [this](const auto& d){return buildOriginalSpriteResources132(d,textures_);}};
        auto owner=std::make_unique<ObjectSpriteOwner136>(definition,std::move(sprite));
        auto* retained=owner.get();sprites_.push_back(std::move(owner));retained->construct();return retained->precacheInstance();
    }
    if(definition->templateClass==0x947b){
        ObjectParticleServices140 particle;particle.common=services_.common;particle.random=services_.random;particle.physics=services_.physics;
        particle.liveParticleCount=services_.liveMeshParticleCount;particle.rendererFrame=services_.rendererFrame;particle.pointFramesBeforeSleep=services_.pointFramesBeforeSleep;
        particle.findGeometry=[this](const auto& name){return runtime_.geometry().find(name);};
        particle.createGeometry=[this](auto definition){
            if(definition&&definition->geometryClass==SceneryGeometryClass::TreeMesh)return geometry_.createMeshInstance(definition);
            return geometry_.createStandardMeshInstance(definition);
        };
        auto owner=std::make_unique<ObjectParticleOwner140>(definition,std::move(particle));auto* retained=owner.get();
        meshParticles_.push_back(std::move(owner));retained->construct();return retained->precacheInstance();
    }
    if(definition->objective||definition->controlPoint||definition->flagBase||definition->flag||definition->area||definition->obstacleDamage||definition->lensFlare||definition->spawnPoint||definition->sonar||definition->supplyDepot||definition->landingGear||definition->firearms||definition->kit||definition->kitPart||definition->soldierSkeleton||definition->templateClass==0x947d||definition->templateClass==0x947e||definition->templateClass==0x9477||definition->templateClass==0xc4c6||definition->templateClass==0x94a7||definition->templateClass==0x9471||definition->templateClass==0x9474||definition->templateClass==0x949c||definition->templateClass==0x9472||definition->templateClass==0x9475||definition->templateClass==0x9495||definition->templateClass==0x94a1||definition->templateClass==0xc4c2||definition->templateClass==0x9476||definition->templateClass==0x9478||definition->templateClass==0x9483||definition->spring){
        auto common=services_.common;common.physics=services_.physics;
        common.simulationFps=services_.simulationFps;
        common.soldierSoundProfile=&runtime_.soldierSounds();
        common.createWeaponChild=[this](auto declaration){return create(std::move(declaration)).object;};
        common.setupAreaObject=&setupAreaObject_;
        common.objectiveManager=runtime_.objectiveManager();
        common.objectiveAttackerTicketsMod=[this]{return runtime_.objectiveAttackerTicketsMod();};
        common.findLodSelector=[this](const std::string& name){return runtime_.objects().findLodSelector(name);};
        common.pointFramesBeforeSleep=services_.pointFramesBeforeSleep;
        common.random=services_.random;
        if(!common.precacheWeaponDependency)common.precacheWeaponDependency=[this](auto value){
            if(precache_)precache_->precacheTemplate(std::move(value));
            else{
                ObjectTemplatePrecache136 nested(runtime_.objects(),{
                    [this](auto dependency){return create(std::move(dependency));},services_.common.sound.createSoundObject});
                nested.precacheTemplate(std::move(value));
            }
        };
        if(!common.projectile.getMaterial)common.projectile.getMaterial=[this](uint32_t id)->const void*{return runtime_.materials().getMaterialPtr(id);};
        common.projectile.findTemplate=[this](const std::string& name){return runtime_.objects().find(name);};
        common.clientSpawnerTemplate=common.projectile.findTemplate;
        common.effects.findTemplate=[this](const std::string& name){return runtime_.objects().find(name);};
        common.effects.start=[this](ObjectNode& object){auto* owner=simpleOwner(object);demand(owner,"Missing original effect start receiver");owner->startEffect();};
        common.effects.stop=[this](ObjectNode& object){auto* owner=simpleOwner(object);demand(owner,"Missing original effect stop receiver");owner->stopEffect();};
        common.effects.removePlayingEmitter=[this](ObjectNode& object){auto* owner=simpleOwner(object);demand(owner,"Missing original parent effect owner");owner->removePlayingEmitter();};
        common.effects.addPlayingEmitter=[this](ObjectNode& object){auto* owner=simpleOwner(object);demand(owner,"Missing original parent effect owner");owner->addPlayingEmitter();};
        common.pco.traversal=services_.common.traversal;
        common.pco.camera=[this](ObjectNode& o){auto* owner=simpleOwner(o);return owner?owner->camera():nullptr;};
        common.pco.objectId=[this](ObjectNode& o){auto* owner=simpleOwner(o);demand(owner&&owner->identity(),"PCO input object has no registered identity");return owner->identity()->id;};
        common.pco.pco=[this](ObjectNode& object){auto* owner=simpleOwner(object);return owner?owner->pco():nullptr;};
        common.pco.definition=[this](ObjectNode& object){auto* owner=simpleOwner(object);demand(owner,"Missing PCO child declaration owner");return owner->definition();};
        common.objectDefinition=[this](ObjectNode& object){auto* owner=simpleOwner(object);demand(owner,"Missing concrete child template owner");return owner->definition();};
        common.itemIndex=[this](ObjectNode& object)->std::optional<int>{
            auto* owner=simpleOwner(object);demand(owner,"Kit child has no concrete owner");
            if(const auto* item=owner->kitItem())return item->index;
            if(const auto* item=owner->flagItem())return item->index;
            if(object.templateClass==0x9497){auto* firearm=owner->firearm();demand(firearm,"HandFireArms item requires its concrete owner");return firearm->source.hand.itemIndex;}
            demand(object.templateClass!=0x9492&&object.templateClass!=0x949a,
                "Kit child needs its concrete item interface");
            return {};
        };
        common.objectDiagnostic=[this,definition](const std::string& message){
            runtime_.console().diagnostics.push_back({definition->source,message,true});
        };
        common.animationStates=runtime_.objects().soldierAnimations;
        common.simpleOwner=[this](ObjectNode& object){return simpleOwner(object);};
        common.animationClip=[this](const std::string& source)->const BoneAnimation&{
            auto path=canonical(source);if(std::filesystem::path(path).extension()!=".baf")path+=".baf";
            auto found=animationClips_.find(path);
            if(found==animationClips_.end()){
                const auto bytes=runtime_.readFile(path);if(!bytes)throw std::runtime_error("AnimatedBundle clip unavailable: "+path);
                found=animationClips_.emplace(path,decodeBoneAnimation(*bytes)).first;
            }
            return found->second;
        };
        common.geometryForObject=[this](ObjectNode& object){
            auto* owner=simpleOwner(object);demand(owner,"Missing soldier visual child owner");return owner->geometryInstance();
        };
        common.createGeometry=[this](const std::string& name){
            auto instance=geometry_.createMeshInstance(runtime_.geometry().find(name));
            if(instance)++geometryRevision_;
            return instance;
        };
        common.immediateDestroyChild=[this](ObjectNode& child){demand(immediateDestroy(child),"Unknown concrete child object");};
        auto& children=common.bundleChildren;
        children.resolveTemplate=[this,definition](size_t index)->std::optional<ObjectChildFactory>{
            const auto& child=definition->children.at(index);auto name=child.name;
            if(child.variantCount>0){
                demand(services_.bundleVariantOrdinal,"Bundle variants need the actual shared selection counter");
                name=originalBundleVariantName(name,unsigned(child.variantCount),*services_.bundleVariantOrdinal);
            }
            auto selected=runtime_.objects().find(name);if(!selected)return std::nullopt;
            return ObjectChildFactory{[this,selected]{auto result=create(selected);return ObjectCreatedInterface{[object=result.object]{return object;}};}};
        };
        children.missingTemplate=[this,definition](size_t index){
            const auto& child=definition->children.at(index);
            runtime_.console().diagnostics.push_back({child.source,"Bundle child template is missing: "+child.name,true});
        };
        children.setChildId=[this](ObjectNode& child,int8_t id){auto* owner=simpleOwner(child);demand(owner,"Child ID needs its actual composite owner");owner->setChildId(id);};
        children.addChild=[this](ObjectNode& parent,ObjectNode& child){
            if(parent.lod){
                auto* parentOwner=simpleOwner(parent);auto* childOwner=simpleOwner(child);
                demand(parentOwner&&childOwner,"LOD attachment needs its concrete component owners");
                parentOwner->attachLodChild(*childOwner);return;
            }
            demand(simpleOwner(parent)&&simpleOwner(child),"Composite attachment needs concrete ordinary physics owners");
            // Both ordinary PhysicsNode and StaticPhysicsNode setParent are
            // no-ops; response removal precedes all hierarchy writes.
            services_.common.responses->removeObject(child);parent.appendChild(child);
        };
        children.childRelative=[definition](size_t index){return definition->children.at(index).relative;};
        children.setRelative=originalSetObjectRelativeTransformation;
        children.initialize=[this](ObjectNode& child){auto* owner=simpleOwner(child);demand(owner,"Missing child initialize owner");owner->initialize();};
        auto owner=std::make_unique<ObjectSimpleOwner136>(definition,std::move(common),definition->templateClass==0xc4c2);
        auto* retained=owner.get();simple_.push_back(std::move(owner));
        // Nested constructors query parents and their siblings before the outer
        // factory returns. Publish at allocation, and retain through teardown.
        retained->construct([this,retained](ObjectNode& node){simpleByNode_.emplace(&node,retained);});
        if(definition->lensFlare)constructFlare(retained->object(),*definition);
        return retained->precacheInstance();
    }
    throw std::runtime_error("Original content factory is not implemented for "+definition->type+" '"+definition->name+"'");
    }catch(...){
        // A nested child records the actual failing definition first. Parent
        // unwinding must not replace it with the outer precache target.
        if(!failedConstruction_)failedConstruction_=definition;
        throw;
    }
}
bool NetworkContentObjectResources136::immediateDestroy(ObjectNode& object){
    for(auto& owner:meshParticles_)if(owner->allocatedObject()==&object){owner->immediateDestroy();return true;}
    for(auto& owner:sprites_)if(owner->allocatedObject()==&object){owner->immediateDestroy();return true;}
    if(auto* owner=simpleOwner(object)){owner->immediateDestroy();return true;}
    return false;
}
ObjectResponseRegistration* NetworkContentObjectResources136::response(ObjectNode& object)const{
    const auto* owner=simpleOwner(object);return owner?owner->responseRegistration():nullptr;
}
bool NetworkContentObjectResources136::phase(NetworkJoinLoadPhase phase){
    if(phase==NetworkJoinLoadPhase::PrecacheObjectTemplates){
        demand(!precache_,"Object template precache phase repeated for one level load");
        precache_=std::make_unique<ObjectTemplatePrecache136>(runtime_.objects(),ObjectPrecacheServices136{
            [this](auto definition){return create(std::move(definition));},services_.common.sound.createSoundObject});
        precache_->run();
        // Unadmitted template classes may themselves have a precache override.
        // Reaching the end of our admitted list never certifies those omissions.
        return runtime_.commandGaps().count("objecttemplate.create")==0;
    }
    if(phase==NetworkJoinLoadPhase::DestroyPrecachedObjects){services_.common.destruction->drain();return true;}
    return false;
}
}
