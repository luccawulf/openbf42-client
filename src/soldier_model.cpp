// SPDX-License-Identifier: GPL-3.0-or-later
#include "soldier_model.hpp"
#include "frame_share.hpp"
#include "soldier_kit_geometry.hpp"
#include "geometry_scale.hpp"
#include "binary.hpp"
#include "collision_transform.hpp"
#include "vehicle_model.hpp"
#include <algorithm>
#include <set>
#include <sstream>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
void demand(bool ok,const std::string& reason){if(!ok)throw std::runtime_error(reason);}
struct Command {std::string key,args;size_t line;};
std::vector<Command> commands(const std::string& text) {
    std::istringstream in(text);std::string line;size_t n=0;bool block=false;std::vector<Command> out;
    while(std::getline(in,line)) {
        ++n;std::istringstream words(line);std::string key,args;words>>key;key=canonical(key);
        if(key=="beginrem"){block=true;continue;}if(key=="endrem"){block=false;continue;}
        if(block||key.empty()||key=="rem")continue;
        std::getline(words,args);auto first=args.find_first_not_of(" \t\r");
        if(first!=std::string::npos)args=args.substr(first,args.find_last_not_of(" \t\r")-first+1);else args.clear();
        out.push_back({key,args,n});
    }
    demand(!block,"Unclosed soldier visual comment");return out;
}
std::string unquote(std::string value){if(value.size()>=2&&value.front()=='"'&&value.back()=='"')value=value.substr(1,value.size()-2);return value;}
std::vector<std::string> words(const std::string& text){std::istringstream in(text);std::vector<std::string> out;std::string s;while(in>>s)out.push_back(s);return out;}
float number(const std::string& text){size_t n;float f=std::stof(text,&n);demand(n==text.size()&&std::isfinite(f),"Nonliteral soldier visual number");return f;}
int integer(const std::string& text){size_t n;int i=std::stoi(text,&n);demand(n==text.size(),"Nonliteral soldier visual integer");return i;}
V3 vector(std::string text){std::replace(text.begin(),text.end(),'/',' ');auto v=words(text);demand(v.size()==3,"Invalid soldier visual vector");return {number(v[0]),number(v[1]),number(v[2])};}
struct Child {SoldierVisualPart part;V3 position={0,0,0},rotation={0,0,0};};
struct Object {std::string type,geometry,skeleton,source;std::vector<Child> children;std::map<std::string,std::string> properties;};
struct Geometry {std::string type,file,skin;V3 scale={1,1,1};bool dynamicShadow=false;};
}
SoldierVisualDefinition SoldierVisualDefinition::load(Vfs& assets,const std::string& requested) {
    SoldierVisualDefinition out;out.name=canonical(requested);
    std::map<std::string,std::vector<std::string>> declarationSources;
    for(const auto& path:assets.names()) {
        if(path.rfind("objects/",0)!=0||std::filesystem::path(path).filename()!="objects.con")continue;
        for(const auto& c:commands(assets.text(path)))if(c.key=="objecttemplate.create") {
            auto w=words(c.args);
            if(w.size()==2)declarationSources[canonical(w[1])].push_back(path);
            if(w.size()==2&&canonical(w[0])=="bfsoldier"&&canonical(w[1])==out.name) {
                demand(out.source.empty(),"Ambiguous BFSoldier declaration: "+requested);out.source=path;
            }
        }
    }
    demand(!out.source.empty(),"BFSoldier declaration not found: "+requested);
    std::map<std::string,Object> objects;std::map<std::string,Geometry> geometries;
    std::string activeObject,activeGeometry;std::set<std::string> stack;
    std::function<void(const std::string&)> visit;
    visit=[&](const std::string& path) {
        demand(stack.size()<32&&stack.insert(path).second,"Recursive soldier visual include: "+path);
        out.scripts.push_back(path);
        for(const auto& c:commands(assets.text(path)))try {
            auto key=c.key,args=unquote(c.args);auto w=words(args);
            if(key=="run"||key=="include") {
                demand(w.size()==1,"Unresolved soldier visual include arguments");
                auto child=(std::filesystem::path(path).parent_path()/w[0]).lexically_normal();
                if(!child.has_extension())child+=".con";visit(canonical(child.generic_string()));continue;
            }
            if(key=="objecttemplate.create") {
                demand(w.size()==2,"Invalid soldier object declaration");activeObject=canonical(w[1]);
                demand(!objects.count(activeObject),"Repeated soldier visual object declaration: "+activeObject);
                objects[activeObject].type=canonical(w[0]);objects[activeObject].source=path;continue;
            }
            if(key=="objecttemplate.active"){activeObject=canonical(args);demand(objects.count(activeObject),"Unknown active soldier object");continue;}
            if(key=="geometrytemplate.create") {
                demand(w.size()==2,"Invalid soldier geometry declaration");activeGeometry=canonical(w[1]);
                geometries[activeGeometry].type=canonical(w[0]);continue;
            }
            if(key=="geometrytemplate.active"){activeGeometry=canonical(args);demand(geometries.count(activeGeometry),"Unknown active soldier geometry");continue;}
            if(key.rfind("geometrytemplate.",0)==0) {
                demand(!activeGeometry.empty(),"Soldier geometry property without target");auto& g=geometries.at(activeGeometry);
                if(key=="geometrytemplate.file"){if(!args.empty())g.file=canonical(args);}
                else if(key=="geometrytemplate.setskin")g.skin=canonical(args);
                else if(key=="geometrytemplate.scale")g.scale=originalGeometryTemplateScale(args);
                else if(key=="geometrytemplate.hasdynamicshadow")g.dynamicShadow=number(args)!=0;
                else demand(key=="geometrytemplate.setlodrange"||key=="geometrytemplate.setlodpercent","Unsupported soldier geometry property: "+key);
                continue;
            }
            if(key.rfind("objecttemplate.",0)==0) {
                demand(!activeObject.empty(),"Soldier object property without target");auto& o=objects.at(activeObject);auto prop=key.substr(15);
                if(prop=="createskeleton")o.skeleton=canonical(args);
                else if(prop=="geometry")o.geometry=canonical(args);
                else if(prop=="addtemplate") {Child ch;ch.part.name=canonical(args);ch.part.source=path;ch.part.childIndex=o.children.size();o.children.push_back(ch);}
                else if(prop=="setposition"||prop=="setrotation"||prop=="setisfirstpersonpart"||prop=="setlodvalue"||prop=="setrandomgeometries"||prop=="bindtoskeletonpart") {
                    demand(!o.children.empty(),"Soldier child property without child");auto& ch=o.children.back();
                    if(prop=="setposition")ch.position=vector(args);
                    else if(prop=="setrotation")ch.rotation=vector(args);
                    else if(prop=="setisfirstpersonpart"){ch.part.firstPerson=integer(args);demand(ch.part.firstPerson>=0&&ch.part.firstPerson<=2,"Unknown first-person part selector");}
                    else if(prop=="setlodvalue")ch.part.lodValue=number(args);
                    else if(prop=="setrandomgeometries"){int count=integer(args);demand(count>0&&count<256,"Invalid random geometry count");ch.part.randomVariants=unsigned(count);}
                    else {demand(w.size()==2,"Invalid skeleton binding");ch.part.boundBone=canonical(w[0]);std::replace(ch.part.boundBone.begin(),ch.part.boundBone.end(),'_',' ');ch.part.boundBoneCount=integer(w[1]);demand(ch.part.boundBoneCount>=0,"Negative skeleton binding count");}
                }else o.properties[prop]=args; // Retain gameplay properties without evaluating them.
                continue;
            }
            // The Soldier console configures movement and camera shake. It can
            // share a file with the soldier model without changing its mesh.
            if(key.rfind("soldier.",0)==0||key.rfind("sound.",0)==0||
               key.rfind("soldiersound.",0)==0||key.rfind("game.",0)==0)continue;
            throw std::runtime_error("Unsupported soldier visual control flow: "+key);
        }catch(const std::exception& e){throw std::runtime_error(path+":"+std::to_string(c.line)+": "+e.what());}
        stack.erase(path);
    };
    auto geometryFile=canonical((std::filesystem::path(out.source).parent_path()/"geometries.con").generic_string());
    demand(assets.contains(geometryFile),"Missing soldier geometry declarations");
    // Shared authored EntryPoint/Camera declarations precede the per-soldier
    // templates. The rendering projection formerly left these external; Control
    // needs the real Camera declaration instead of an invented eye transform.
    const std::string commonObjects="objects/soldiers/common/objects.con";
    demand(assets.contains(commonObjects),"Missing shared soldier component declarations");
    visit(commonObjects);visit(geometryFile);visit(out.source);
    const auto& root=objects.at(out.name);out.skeleton=root.skeleton;demand(!out.skeleton.empty(),"Soldier has no authored skeleton");
    if(auto net=root.properties.find("networkableinfo");net!=root.properties.end())out.networkableInfo=net->second;
    if(auto material=root.properties.find("material");material!=root.properties.end())out.material=integer(material->second);
    if(auto ai=root.properties.find("aitemplate");ai!=root.properties.end())out.aiTemplate=ai->second;
    if(auto offset=root.properties.find("setnametagoffset");offset!=root.properties.end())out.nameTagOffset=vector(offset->second);
    // Retain metadata only. Never mutate render/camera objects or infer absent
    // AI from a missing template. External non-leaves, and an include or any
    // other unevaluated command inside the part's own block, remain unresolved
    // until the complete ordered object registry is available. The rest of the
    // file belongs to other templates. Several declarations (XPack1's soldiers
    // wear 1PUSSoldierRightHand, which USSoldier and USMarineSoldier both
    // declare) resolve only when they agree, so their order cannot matter.
    std::map<std::string,Object> externalAiObjects;
    auto externalLeaf=[&](const std::string& name)->const Object*{
        if(auto cached=externalAiObjects.find(name);cached!=externalAiObjects.end())return &cached->second;
        const auto sources=declarationSources.find(name);
        if(sources==declarationSources.end())return nullptr;
        std::optional<Object> agreed;
        for(const auto& path:sources->second){
            Object object;object.source=path;
            std::string active;
            for(const auto& c:commands(assets.text(path))){
                const auto w=words(c.args);
                if(c.key=="objecttemplate.create"){
                    if(w.size()!=2)return nullptr;active=canonical(w[1]);
                    if(active==name)object.type=canonical(w[0]);continue;
                }
                if(c.key=="objecttemplate.active"){
                    active=canonical(c.args);if(active==name)return nullptr;continue;
                }
                if(active!=name)continue;
                if(c.key.rfind("objecttemplate.",0)!=0)return nullptr;
                const auto prop=c.key.substr(15);
                if(prop!="name"&&prop!="geometry"&&prop!="createskeleton"&&prop!="hasdynamicshadow"&&prop!="aitemplate")return nullptr;
                if(w.size()!=1)return nullptr; // No unresolved query/argument substitution.
                object.properties[prop]=unquote(c.args);
            }
            if(object.type.empty())return nullptr;
            if(!agreed)agreed=std::move(object);
            else if(agreed->type!=object.type||agreed->properties!=object.properties)return nullptr;
        }
        return &externalAiObjects.emplace(name,std::move(*agreed)).first->second;
    };
    std::set<std::string> aiStack;
    std::function<void(const std::string&,size_t,const std::string&,size_t,unsigned,unsigned)> aiChildren;
    aiChildren=[&](const std::string& name,size_t parent,const std::string& source,size_t childIndex,unsigned variant,unsigned variantCount){
        demand(aiStack.size()<64&&aiStack.insert(name).second,"Recursive soldier authored AI hierarchy: "+name);
        const size_t index=out.aiHierarchy.size();SoldierAiHierarchyNode node;node.templateName=name;node.parentIndex=parent;node.source=source;
        node.childIndex=childIndex;node.variant=variant;node.variantCount=variantCount;
        const auto found=objects.find(name);
        const Object* object=found==objects.end()?externalLeaf(name):&found->second;
        if(object){
            node.resolved=true;node.type=object->type;node.source=object->source;
            if(auto ai=object->properties.find("aitemplate");ai!=object->properties.end())node.aiTemplate=ai->second;
        }
        out.aiHierarchy.push_back(std::move(node));
        if(object)for(const auto& child:object->children){
            if(child.part.randomVariants)for(unsigned n=1;n<=child.part.randomVariants;++n)
                aiChildren(child.part.name+std::to_string(n),index,child.part.source,child.part.childIndex,n,child.part.randomVariants);
            else aiChildren(child.part.name,index,child.part.source,child.part.childIndex,0,0);
        }
        aiStack.erase(name);
    };
    aiChildren(out.name,SIZE_MAX,out.source,SIZE_MAX,0,0);
    if(auto radio=root.properties.find("setradiolanguage");radio!=root.properties.end())out.radioLanguage=radio->second;
    out.portalPassing=PortalPassingDefinition::fromProperties(root.properties);
    out.center1pHands=vector(root.properties.at("center1phands"));out.characterHeight=number(root.properties.at("setcharacterheight"));
    out.firstPersonFov=number(root.properties.at("set1pfov"));
    const auto lying=words(root.properties.at("setliepointupdownangle"));
    demand(lying.size()==2,"Invalid soldier lying look bounds");
    out.lyingLookBounds={number(lying[0]),number(lying[1])};
    // Retain real camera children before the rendering-only projection below.
    // Nested cameras require the original hierarchy/PCO lookup, not an assumed
    // composition through a visual skeleton. Fail if such a declaration occurs.
    std::set<std::string> cameraStack;
    std::function<void(const std::string&,unsigned)> cameraChildren=[&](const std::string& owner,unsigned depth){
        demand(depth<64&&cameraStack.insert(owner).second,"Recursive soldier camera hierarchy");
        const auto& declaration=objects.at(owner);
        for(const auto& ch:declaration.children){auto found=objects.find(ch.part.name);if(found==objects.end())continue;
            const auto& child=found->second;
            if(child.type=="camera"){
                demand(depth==0&&ch.part.boundBone.empty(),"Unsupported nested/skeleton-bound soldier camera: "+ch.part.name);
                SoldierCameraDefinition c;c.name=ch.part.name;c.source=ch.part.source;c.childIndex=ch.part.childIndex;
                c.relative=placementTransform(ch.position,ch.rotation);
                if(auto i=child.properties.find("cameraid");i!=child.properties.end())c.cameraId=integer(i->second);
                if(auto i=child.properties.find("pcoid");i!=child.properties.end())c.pcoId=integer(i->second);
                out.cameras.push_back(std::move(c));
            }
            if(!child.children.empty())cameraChildren(ch.part.name,depth+1);
        }
        cameraStack.erase(owner);
    };
    cameraChildren(out.name,0);
    std::stable_sort(out.cameras.begin(),out.cameras.end(),[](const auto& a,const auto& b){return a.cameraId<b.cameraId;});
    std::shared_ptr<const SoldierKitGeometryCatalog> levelGeometries;
    for(const auto& ch:root.children) {
        auto p=ch.part;p.relative=placementTransform(ch.position,ch.rotation);
        auto object=objects.find(p.name);
        if(p.randomVariants) {
            out.unresolved.push_back("Random geometry selection requires original spawn draw: "+p.name);
            out.parts.push_back(p);continue;
        }
        if(object==objects.end()) {out.unresolved.push_back("Nonvisual/external child declaration: "+p.name);out.parts.push_back(std::move(p));continue;}
        const auto& o=object->second;p.type=o.type;p.skeleton=o.skeleton;
        if(o.geometry.empty())continue;
        auto g=geometries.find(o.geometry);
        if(g==geometries.end()){
            // GeometryTemplateManager resolves by global template name. A mod can
            // equip a soldier with an animated mesh declared by another archetype.
            if(!levelGeometries)levelGeometries=SoldierKitGeometryCatalog::load(assets);
            const auto external=levelGeometries->definitions.find(o.geometry);
            demand(external!=levelGeometries->definitions.end(),"Unresolved soldier geometry: "+o.geometry);
            const auto& model=external->second;
            g=geometries.emplace(o.geometry,Geometry{model.type,model.file,model.skin,model.scale,false}).first;
        }
        demand(g->second.type=="animatedmesh","Unsupported soldier visual geometry type: "+g->second.type);
        p.skin=g->second.skin;p.scale=g->second.scale;p.mesh=g->second.file;p.dynamicShadow=g->second.dynamicShadow;
        if(auto shadow=o.properties.find("hasdynamicshadow");shadow!=o.properties.end())p.dynamicShadow=number(shadow->second)!=0;
        if(p.mesh.rfind("standardmesh/",0)!=0)p.mesh="standardmesh/"+p.mesh;
        if(std::filesystem::path(p.mesh).extension()!=".sm")p.mesh+=".sm";
        demand(!p.skin.empty(),"Animated soldier geometry has no skin");out.parts.push_back(std::move(p));
    }
    return out;
}
bool soldierVisualPartVisible(const SoldierVisualPart& part,bool firstPerson,bool parented,float lodMetric) {
    demand(std::isfinite(lodMetric),"Nonfinite soldier LOD metric");
    if(firstPerson)return part.firstPerson==1&&!parented;
    bool visible=part.firstPerson==0;
    if(part.lodValue>=0) {if(lodMetric>part.lodValue)visible=false;}
    else visible=lodMetric>-part.lodValue;
    return visible;
}
std::optional<bool> soldierFirstPersonRenderEnabled(bool firstPerson,bool hasItem,uint32_t flags) {
    if(!firstPerson||!hasItem)return {};
    return (flags&2)==0;
}
V3 soldierHandOffsetStep(V3 current,V3 target) {
    for(unsigned i=0;i<3;++i){float delta=target[i]-current[i];float increment=delta*frameBlend(.25f);current[i]=current[i]+increment;}return current;
}
float soldierFovModifierStep(float current,float target) {
    demand(std::isfinite(current)&&std::isfinite(target),"Nonfinite soldier FOV modifier");
    if(current==target)return current;
    if(std::abs(current-target)<=.001f)return target;
    if(const float blend=frameBlend(.3f);blend!=.3f)return current+(target-current)*blend;
    float weightedTarget=.3f*target;
    return std::fma(.7f,current,weightedTarget); // 0xd4488 fmuls, 0xd448c fmadds.
}
M4 soldierSkeletonBasis() {
    // Original static initializer 0xe0604..0xe06b8, float -pi/2 at0x8f00e0.
    constexpr float angle=-1.5707963705062866f;
    float c=float(std::cos(double(angle))),s=float(std::sin(double(angle)));
    M4 m=matrix_identity_float4x4;m.columns[1].xyz={0,c,-s};m.columns[2].xyz={0,s,c};return m;
}
M4 soldierFirstPersonRoot(const M4& camera,const M4& shake,V3 center,V3 handOffset) {
    M4 out=originalMatrixMultiply(shake,camera);V3 offset=center+handOffset;
    // 0xcf12c..0xcf1bc uses separate products/adds, unlike generic matrix FMA.
    for(unsigned i=0;i<3;++i) {
        float x=out.columns[0][i]*offset.x,y=out.columns[1][i]*offset.y,z=out.columns[2][i]*offset.z;
        float sum=y+x;sum=sum+z;out.columns[3][i]=out.columns[3][i]+sum;
    }
    return originalMatrixMultiply(soldierSkeletonBasis(),out);
}
SoldierFirstPersonModel::SoldierFirstPersonModel(Vfs& v,SoldierVisualDefinition d):assets(&v),definition(std::move(d)) {
    bindPose=decodeSkeleton(v.read(definition.skeleton));pose=bindPose;
    setSpawnParts(definition);
}
void SoldierFirstPersonModel::setSpawnParts(const SoldierVisualDefinition& instance) {
    parts.clear();
    for(const auto& p:instance.parts)if(p.firstPerson==1&&!p.mesh.empty()) {
        demand(p.randomVariants==0&&p.boundBone.empty()&&p.skeleton.empty(),"Unresolved nested first-person skeleton");
        for(unsigned axis=0;axis<4;++axis)
            demand(simd::all(p.relative.columns[axis]==matrix_identity_float4x4.columns[axis]),"Unrecovered first-person child transform");
        demand(simd::all(p.scale==V3{1,1,1}),"Unrecovered first-person geometry scale");
        auto source=loadVehicleMesh(*assets,p.mesh);parts.push_back({p,SkinnedMesh(source,decodeTrackSkin(assets->read(p.skin)),pose)});
    }
    demand(!parts.empty()||std::any_of(instance.parts.begin(),instance.parts.end(),[](const auto& p){
        return p.firstPerson==1&&p.randomVariants;
    }),"No authored first-person soldier meshes");
}
const BoneAnimation& SoldierFirstPersonModel::animation(const AnimationClip& clip) {
    auto path=canonical(clip.path);if(std::filesystem::path(path).extension()!=".baf")path+=".baf";
    auto i=clips.find(path);if(i==clips.end())i=clips.emplace(path,decodeBoneAnimation(assets->read(path))).first;return i->second;
}
void SoldierFirstPersonModel::apply(const AnimationInstance& state) {
    // ASM instance updateAnimations0x3a89bc applies previous before current.
    if(!state.canSample(1))return;
    if(auto previous=state.previousAnimationClip())animation(*previous).apply(pose,state.previousPhase,1.f-state.blend,previous->loop);
    if(auto current=state.activeClip())animation(*current).apply(pose,state.phase,state.blend,current->loop);
}
void SoldierFirstPersonModel::reset(){
    // setFirstPerson restores local pose; only BFSoldier::enter clears IK.
    const auto targets=std::move(pose.ikTargets);pose=bindPose;pose.ikTargets=targets;sampledPose=false;
}
bool SoldierFirstPersonModel::applyIk(const std::string& name,const SkeletalPose::IkTarget& target){
    const int bone=pose.find(name);if(bone<0)return false;
    pose.applyIk(size_t(bone),target.position,target.orientation);return true;
}
void SoldierFirstPersonModel::update(const AnimationInstance& upper,const M4& camera,const M4& shake,V3 handOffset,const AnimationInstance* overlay) {
    apply(upper);if(overlay)apply(*overlay);
    auto sampled=[](const AnimationInstance& state){return state.canSample(1)&&
        (state.activeClip()||state.previousAnimationClip());};
    sampledPose|=sampled(upper)||(overlay&&sampled(*overlay));
    pose.transform(soldierFirstPersonRoot(camera,shake,definition.center1pHands,handOffset));
    for(auto& p:parts)p.geometry.update(pose);
}
}
