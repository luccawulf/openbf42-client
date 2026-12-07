// SPDX-License-Identifier: GPL-3.0-or-later
#include "particle_effects.hpp"
#include "explosion_flash.hpp"
#include "emitted_object_world.hpp"
#include "armor_effect_selection.hpp"
#include "collision_transform.hpp"
#include "menu_font.hpp"
#include "soldier_look.hpp"
#include "positional_physics.hpp"
#include "geometry_scale.hpp"
#include "geometry_reference.hpp"
#include "effect_child_placement.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <set>
#include <sstream>
#include "original_object_template_methods160.hpp"
#include <regex>
#include <iomanip>
#include <limits>
#include <unordered_map>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
float scalar(const std::string& s){return float(std::strtod(s.c_str(),nullptr));}
std::vector<std::string> split(std::string s,char delimiter){std::vector<std::string> out;std::istringstream in(s);while(std::getline(in,s,delimiter))out.push_back(s);return out;}
V3 vector(std::string s){auto v=split(s,'/');demand(v.size()==3,("Invalid particle placement: "+s).c_str());return {scalar(v[0]),scalar(v[1]),scalar(v[2])};}
using Properties=std::map<std::string,std::string>;
void requireProperties(const Properties& properties,const std::string& allowed,const std::string& owner,std::vector<std::string>& diagnostics) {
    std::set<std::string> known;std::istringstream in(allowed);std::string key;while(in>>key)known.insert(key);
    for(const auto& property:properties)if(!known.count(property.first)){
        if(originalObjectTemplateMethod(property.first))
            throw std::runtime_error("Unported original property "+property.first);
        diagnostics.push_back(owner+": original console rejected ObjectTemplate."+property.first);
    }
}
struct Object {std::string type;Properties properties;std::vector<Placement> children;std::vector<int> workOnMaterials;EffectChildPlacementEdits childEdits;};
template<class F>void commands(const std::string& source,const std::string& text,F f){std::istringstream lines(text);std::string line;bool block=false;size_t lineNumber=0;
    while(std::getline(lines,line)){++lineNumber;std::istringstream in(line);std::string key,value;in>>key;key=canonical(key);if(key=="beginrem"){block=true;continue;}if(key=="endrem"){block=false;continue;}if(block||key.empty()||key=="rem")continue;
        std::getline(in,value);auto p=value.find_first_not_of(" \t\r");value=p==std::string::npos?"":value.substr(p,value.find_last_not_of(" \t\r")-p+1);if(key!="objecttemplate.setposition"&&key!="objecttemplate.setrotation"&&value.size()>1&&value.front()=='"'&&value.back()=='"')value=value.substr(1,value.size()-2);
        try{f(key,value);}catch(const std::exception& error){throw std::runtime_error(source+":"+std::to_string(lineNumber)+": "+key+" "+value+": "+error.what());}}}
ParticleDistribution dist(const Properties& p,const std::string& key,float initial=0){auto i=p.find(key);return i==p.end()?ParticleDistribution{ParticleDistribution::None,initial,0,false}:ParticleDistribution::parse(i->second);}
float value(const Properties& p,const std::string& key,float initial=0){auto i=p.find(key);return i==p.end()?initial:scalar(i->second);}
ParticleCurve curve(const Properties& p,const std::string& key,float initial=1){auto i=p.find(key);return i==p.end()?ParticleCurve(initial):ParticleCurve::parse(i->second);}
std::array<ParticleCurve,4> colorCurve(const Properties& p){std::array<ParticleCurve,4> result={ParticleCurve(255),ParticleCurve(255),ParticleCurve(255),ParticleCurve(255)};auto i=p.find("colorrgbaovertime");if(i==p.end())return result;
    return originalParticleColorCurves(i->second);}
V3 basis(M4 m,float forward,float up,float right){V3 out=m.columns[2].xyz*forward;out+=m.columns[1].xyz*up;out+=m.columns[0].xyz*right;return out;}
V3 meshParticleCross(V3 a,V3 b){float x=a.z*b.y,y=a.x*b.z,z=a.y*b.x;
    return {std::fma(a.y,b.z,-x),std::fma(a.z,b.x,-y),std::fma(a.x,b.y,-z)};}
bool meshParticleNormalize(V3& v){float q=std::fma(v.z,v.z,std::fma(v.x,v.x,v.y*v.y));
    constexpr float epsilon=1.1920928955078125e-7f;if(std::abs(q-1)<epsilon)return true;
    if(std::abs(q)<epsilon){v={0,0,0};return false;}v*=1.f/float(std::sqrt(double(q)));return true;}
struct SpriteDefinition {
    std::string texture;ParticleDistribution lifetime,gravity,drag,size,aspect,rotation,rotationSpeed,frame,animationSpeed,colorOffset;
    ParticleCurve sizeCurve,aspectCurve,gravityCurve,dragCurve,rotationCurve,animationCurve;
    std::array<ParticleCurve,4> color;
    unsigned frames=0;bool additive=false,inverseSourceAlpha=false,staticColor=false,destinationAlpha=false;
};
struct MeshParticleDefinition {
    std::string mesh;V3 geometryScale={1,1,1},sizeModifier={0,0,0};
    ParticleDistribution lifetime,size,gravity,drag;
    ParticleCurve sizeCurve,gravityCurve,dragCurve,alphaCurve;
    bool hasAlphaCurve=false;float initialPointRadius=0;std::optional<GeometryBounds> resizablePointBounds;
};
V3 meshParticleScale(const MeshParticleDefinition& d,float size,float age){
    if(simd::all(d.sizeModifier==V3{}))return d.geometryScale;
    V3 scale{1,1,1};const float sampled=size*d.sizeCurve.at(age);
    for(unsigned axis=0;axis<3;++axis)if(d.sizeModifier[axis]>0)scale[axis]=sampled*d.sizeModifier[axis];
    return scale;
}
struct EmitterDefinition {
    std::string target;ParticleDistribution delay,lifetime,intensity,startRotation;std::array<ParticleDistribution,3> position,speed,angularSpeed;
    ParticleCurve intensityCurve;float emitterSpeedScale=1,intensityAtSpeed=0,startProbability=1,lodDistance=300;bool looping=false,inheritSpeed=false,overDamage=false,addChild=false,showInFirstPerson=false,showInThirdPerson=false,moveToWaterSurface=false;
};
struct BundleDefinition {std::vector<int> workOnMaterials;bool startsAtCreation=false;std::vector<Placement> children;ParticleDistribution lifetime;float minimumDepth=-1,maximumDepth=-1;};
}
struct ParticleDefinitions {
    std::map<std::string,EmittedObjectDefinition> objects;
    std::map<std::string,SpriteDefinition> sprites;
    std::map<std::string,MeshParticleDefinition> meshes;
    std::map<std::string,EmitterDefinition> emitters;
    std::map<std::string,BundleDefinition> bundles;
    std::map<std::string,std::map<int,std::vector<ParticleEffectPlacement>>> armor;
    std::map<std::string,std::vector<ParticleEffectPlacement>> attached;
};
ParticleDistribution ParticleDistribution::parse(std::string text){auto values=split(canonical(text),'/');demand(values.size()==4,"Invalid original particle distribution");ParticleDistribution p;
    const std::map<std::string,Kind> kinds={{"crd_none",None},{"crd_uniform",Uniform},{"crd_exponential",Exponential},{"crd_normal",Normal}};auto kind=kinds.find(values[0]);demand(kind!=kinds.end(),"Unrecovered original particle distribution");p.kind=kind->second;p.first=scalar(values[1]);p.second=scalar(values[2]);p.signedValue=scalar(values[3])!=0;return p;}
ParticleCurve ParticleCurve::parse(std::string text){std::map<int,float> keys;for(auto& item:split(text,'|')){auto v=split(item,'/');demand(v.size()==2,"Invalid particle time curve");int key=int(scalar(v[0]));demand(key>=0&&key<=100,"Particle time key outside original table");keys[key]=scalar(v[1]);}demand(!keys.empty(),"Empty particle curve");ParticleCurve out;
    for(int n=0;n<=100;++n){auto hi=keys.lower_bound(n);if(hi==keys.begin())out.samples[n]=hi->second;else if(hi==keys.end())out.samples[n]=std::prev(hi)->second;else if(hi->first==n)out.samples[n]=hi->second;else{auto lo=std::prev(hi);out.samples[n]=std::fma(lo->second,float(hi->first-n),hi->second*float(n-lo->first))/float(hi->first-lo->first);}}return out;}
float ParticleCurve::at(float fraction) const{float position=100*std::clamp(fraction,0.f,1.f);size_t index=size_t(position);if(index>=100)return samples[100];float t=position-float(index);return std::fma(1-t,samples[index],t*samples[index+1]);}
std::array<ParticleCurve,4> originalParticleColorCurves(const std::string& text){
    std::istringstream input(text);std::array<std::ostringstream,4> parts;bool first=true;
    do {int key;char separator;std::array<float,4> color;
        demand(bool(input>>key>>separator),"Unrecovered incomplete particle color key");
        for(unsigned component=0;component<4;++component){
            demand(bool(input>>color[component])&&std::isfinite(color[component]),"Unrecovered incomplete particle color tuple");
            if(component<3)demand(bool(input>>separator),"Unrecovered incomplete particle color separator");
        }
        // The render table samples percentages 0..100. Retail's setter has
        // no bounds check. Preserve valid keys around malformed mod/stock keys.
        if(key<0||key>100)continue;
        for(unsigned component=0;component<4;++component){if(!first)parts[component]<<'|';parts[component]<<key<<'/'<<std::setprecision(std::numeric_limits<float>::max_digits10)<<color[component];}first=false;
        // 0xb0214..0xb0258 consumes precisely one byte after the Vec4. Extra
        // fields (Hellfire/Katyusha) end the curve without discarding its keys.
    }while(input.get()=='|');
    std::array<ParticleCurve,4> out;for(unsigned i=0;i<4;++i)out[i]=ParticleCurve::parse(parts[i].str());return out;
}
float ParticleRandom::uniform(){return originalEngineUniform(state);}
float ParticleRandom::sample(const ParticleDistribution& d){float sign=1;if(d.signedValue)sign=uniform()>.5f?1.f:-1.f;float v=d.first;
    if(d.kind==ParticleDistribution::Uniform)v=std::fma(d.second-d.first,uniform(),d.first);
    else if(d.kind==ParticleDistribution::Exponential)v=-d.first*float(std::log(double(uniform())));
    else if(d.kind==ParticleDistribution::Normal){float n;if(normalCached){normalCached=false;n=normalValue;}else{float x,y,r;do{x=std::fma(2.f,uniform(),-1.f);y=std::fma(2.f,uniform(),-1.f);r=std::fma(x,x,y*y);}while(r>1);float scale=float(std::sqrt(double((-2.f*float(std::log(double(r))))/r)));normalValue=y*scale;normalCached=true;n=x*scale;}v=std::fma(d.second,n,d.first);}return v*sign;}
ParticleEffects ParticleEffects::load(Vfs& v,const VehicleModels& models,const std::vector<std::string>& additionalRoots,uint32_t textureLimit){ParticleEffects out;out.data=std::make_shared<ParticleDefinitions>();std::map<std::string,Object> objects;std::string selected;
    for(auto& file:v.names()){if(file.rfind("objects/effects/",0)||file.size()<12||file.substr(file.size()-12)!="/effects.con")continue;selected.clear();commands(file,v.text(file),[&](const std::string& key,const std::string& args){
        if(key=="objecttemplate.create"){std::istringstream in(args);std::string type;in>>type>>selected;selected=canonical(selected);objects[selected]=Object{canonical(type),{}, {},{},{}};}
        else if(key=="objecttemplate.active")selected=canonical(args);
        else if(!selected.empty()&&key.rfind("objecttemplate.",0)==0){auto& object=objects[selected];auto property=key.substr(15);
            if(object.childEdits.apply(property,args,object.children))return;
            if(property=="addworkonmaterial"){std::istringstream input(args);int material=0;
                demand(bool(input>>material),"Undefined EffectBundle material argument");object.workOnMaterials.push_back(material);}
            // Zero-argument console queries retain any existing curve:
            // alphaTestRefOverTime0xb1514 and intensityOverTime0x99f4c.
            // colorRGBAOverTime 0xb02e0 likewise reads the current four curves.
            else if((property=="alphatestrefovertime"||property=="intensityovertime"||property=="colorrgbaovertime")&&args.empty()){}
            else object.properties[property]=args;
        }});}
    for(auto& [name,object]:objects)object.childEdits.finish(name,object.children,out.issues);
    // Setup::updateBloodStatus (0x5e3dd0), after the map's declarations.
    // The retail console selects this emitter by name, including when a mod
    // replaces it. It does not rewrite sprite colors or material effects.
    if(auto blood=objects.find("em_blood02");blood!=objects.end()&&blood->second.type=="emitter")
        blood->second.properties["showinfirstperson"]="1";
    struct Geometry {std::string type,file;V3 scale={1,1,1};};std::map<std::string,Geometry> geometries;
    for(const auto& file:v.names())if(file.rfind("objects/effects/",0)==0&&std::filesystem::path(file).filename()=="geometries.con"){
        std::string active;commands(file,v.text(file),[&](const std::string& key,const std::string& args){
            if(key=="geometrytemplate.create"){std::istringstream in(args);std::string type;in>>type>>active;active=canonical(active);geometries[active]={canonical(type),""};}
            else if(key=="geometrytemplate.active")active=canonical(args);
            else if(!active.empty()&&key=="geometrytemplate.file")geometries[active].file=canonical(args);
            else if(!active.empty()&&key=="geometrytemplate.scale")geometries[active].scale=originalGeometryTemplateScale(args);
        });
    }
    std::set<std::string> sources,needed;for(auto& model:models.vehicles)for(auto& node:model.nodes)if(!node.source.empty())sources.insert(node.source);
    std::map<std::string,std::vector<Placement>> sourceChildren;std::set<std::string> springParents;
    for(const auto& model:models.vehicles)for(const auto& node:model.nodes)if(node.type=="spring")springParents.insert(canonical(node.name));
    auto underwater=[&](const std::string& name){auto i=objects.find(name);return i!=objects.end()&&i->second.type=="effectbundle"&&value(i->second.properties,"mindistanceunderwatersurface",-1)>=0;};
    for(auto& file:sources){selected.clear();commands(file,v.text(file),[&](const std::string& key,const std::string& args){
        if(key=="objecttemplate.create"){std::istringstream in(args);std::string type;in>>type>>selected;selected=canonical(selected);out.data->armor[selected].clear();sourceChildren[selected].clear();}
        else if(key=="objecttemplate.active")selected=canonical(args);
        else if(key=="objecttemplate.addtemplate"&&!selected.empty())sourceChildren[selected].push_back({canonical(args)});
        else if((key=="objecttemplate.setposition"||key=="objecttemplate.setrotation")&&!selected.empty()){
            auto& children=sourceChildren[selected];
            applyTemplateChildTransform(key.substr(15),args,int(children.size())-1,children);
        }
        else if(key=="objecttemplate.addarmoreffect"&&!selected.empty()){std::istringstream in(args);int threshold;std::string effect,pos;demand(bool(in>>threshold>>effect>>pos),"Invalid original Armor visual effect");effect=canonical(effect);out.data->armor[selected][threshold].push_back({effect,placementTransform(vector(pos),V3{0,0,0})});needed.insert(effect);}});}
    // Retain the model loader's exact source set; this does not discover templates
    // by scanning unrelated vehicle scripts or invent missing child placements.
    for(const auto& [parent,children]:sourceChildren)for(const auto& child:children){auto effect=objects.find(child.name);
        if(effect==objects.end()||effect->second.type!="effectbundle"||(!springParents.count(parent)&&!underwater(child.name)))continue;
        out.data->attached[parent].push_back({child.name,placementTransform(child.position,child.rotation)});needed.insert(child.name);
    }
    for(const auto& model:models.vehicles)for(const auto& visual:model.engineRender)
        for(const auto& level:visual.levels)for(const auto& node:level)
            if(node.type=="effectbundle")needed.insert(node.name);
    for(const auto& name:additionalRoots)if(!name.empty())needed.insert(canonical(name));
    auto loadMesh=[&](const std::string& path){if(!out.meshes.count(path)){
                    auto mesh=loadVehicleMesh(v,path);const auto rs=v.text(path.substr(0,path.size()-3)+".rs");
                    std::regex sub(R"re(subshader\s+"([^"]+)"\s+"[^"]+"\s*\{([^}]+)\})re",std::regex::icase);
                    std::map<std::string,std::string> bodies;for(std::sregex_iterator i(rs.begin(),rs.end(),sub),end;i!=end;++i)bodies[canonical((*i)[1].str())]=canonical((*i)[2].str());
                    std::vector<ParticleMeshMaterial> materials;
                    for(const auto& part:mesh.parts){const auto& body=bodies.at(part.material);ParticleMeshMaterial material;
                        std::smatch match;std::regex destination(R"(blenddest\s+(\w+))"),source(R"(blendsrc\s+(\w+))"),alpha(R"(alphatestref\s+([-+0-9.e]+))");
                        if(std::regex_search(body,match,destination)){auto mode=match[1].str();demand(mode=="one"||mode=="invsourcealpha","Unsupported mesh Particle destination blend");material.additive=mode=="one";}
                        if(std::regex_search(body,match,source))demand(match[1].str()=="sourcealpha","Unsupported mesh Particle source blend");
                        if(std::regex_search(body,match,alpha))material.alphaTestRef=scalar(match[1].str());
                        // StandardMeshShader::beginPass transparent branch 0x328738
                        // resets alpha reference to zero after its authored RS override.
                        if(part.transparent)material.alphaTestRef=0;
                        materials.push_back(material);
                    }
                    out.meshMaterials[path]=std::move(materials);out.meshes[path]=std::move(mesh);
                }};
    std::set<std::string> traversed;std::function<void(std::string)> visit=[&](std::string name){if(!traversed.insert(name).second)return;
        if(auto issue=models.emittedObjectIssues.find(name);issue!=models.emittedObjectIssues.end()){out.issues.push_back(issue->second);return;}
        if(auto emitted=models.emittedObjects.find(name);emitted!=models.emittedObjects.end()){
            try{const auto& node=emitted->second.nodes.at(0);loadMesh(node.mesh);out.data->objects.emplace(name,EmittedObjectDefinition::load(emitted->second,out.meshes.at(node.mesh)));}
            catch(const std::exception& error){out.issues.push_back(emitted->second.nodes.at(0).source+":"+std::to_string(emitted->second.nodes.at(0).sourceLine)+": "+name+": "+error.what());}return;
        }
        auto i=objects.find(name);if(i==objects.end()){out.issues.push_back("Missing original visual effect: "+name);return;}const auto& object=i->second;const auto& p=object.properties;
        try{if(object.type=="effectbundle"){// lodDistance's console accessor is Emitter-only (0x993d0),
            // so authored bundle occurrences do not set a bundle spawn gate.
            // Inertia is a SimpleObjectTemplate setting. A geometry-free
            // emitter or effect bundle here has no mobile rigid body on which
            // to apply it. Explicit physics construction remains separate.
            // setStart/StopOnEffects affects input/messages2..5, not message0
            // used by this start-only scene (0x88050 -> Bundle::handleMessage).
            requireProperties(p,"timetolive inertiamodifier saveinseparatefile loadsoundscript loddistance setstartoneffects setstoponeffects mindistanceunderwatersurface maxdistanceunderwatersurface",name,out.issues);BundleDefinition b;b.children=object.children;b.workOnMaterials=object.workOnMaterials;
            // EffectBundle::init0x879b0 follows the first-child chain, not all
            // siblings, and sends message0 when it reaches startAtCreation.
            const Object* first=&object;std::set<std::string> chain;
            while(!first->children.empty()) {
                const auto& name=first->children.front().name;
                demand(chain.insert(name).second,"Recursive effect initialization");
                auto found=objects.find(name);if(found==objects.end())break;first=&found->second;
                if(first->type=="emitter"&&value(first->properties,"startatcreation")!=0)b.startsAtCreation=true;
            }
b.lifetime=dist(p,"timetolive",1);b.minimumDepth=value(p,"mindistanceunderwatersurface",-1);b.maximumDepth=value(p,"maxdistanceunderwatersurface",-1);if(b.minimumDepth>=0&&b.maximumDepth<b.minimumDepth)out.issues.push_back(name+": original underwater interval is empty (missing maximum retains -1)");
            if(b.minimumDepth>=0)for(const auto& child:b.children)if(underwater(child.name))throw std::runtime_error("Nested underwater EffectBundle lifecycle is not recovered");
            if(value(p,"mindistancefromterrain",-1)>=0)throw std::runtime_error("terrain-height start gate");out.data->bundles[name]=b;for(auto& child:b.children)visit(child.name);}
            else if(object.type=="emitter") {requireProperties(p,"template inertiamodifier delay timetolive intensity intensityovertime looping addemitterspeed emitterspeedscale intensityatspeed startprobability loddistance hasoverdamage startrotation relativepositionindof relativepositioninup relativepositioninright positionalspeedindof positionalspeedinup positionalspeedinright rotationalspeedindof rotationalspeedinup rotationalspeedinright addchild nophysics startatcreation showinfirstperson showinthirdperson movetowatersurface",name,out.issues);EmitterDefinition e;auto target=p.find("template");demand(target!=p.end(),"Emitter lacks original target");e.target=canonical(target->second);e.delay=dist(p,"delay");e.lifetime=dist(p,"timetolive",10);e.intensity=dist(p,"intensity",1);e.intensityCurve=curve(p,"intensityovertime");e.looping=value(p,"looping")!=0;e.inheritSpeed=value(p,"addemitterspeed")!=0;e.emitterSpeedScale=value(p,"emitterspeedscale",1);e.intensityAtSpeed=value(p,"intensityatspeed");e.startProbability=value(p,"startprobability",1);e.lodDistance=value(p,"loddistance",300);e.overDamage=value(p,"hasoverdamage")!=0;e.addChild=value(p,"addchild")!=0;e.startRotation=dist(p,"startrotation");e.showInFirstPerson=value(p,"showinfirstperson")!=0;e.showInThirdPerson=value(p,"showinthirdperson")!=0;e.moveToWaterSurface=value(p,"movetowatersurface")!=0;
                const std::array<std::string,3> axes={"dof","up","right"};for(size_t axis=0;axis<3;++axis){e.position[axis]=dist(p,"relativepositionin"+axes[axis]);e.speed[axis]=dist(p,"positionalspeedin"+axes[axis]);e.angularSpeed[axis]=dist(p,"rotationalspeedin"+axes[axis]);}
                for(const char* unsupported:{"emitfromterrain","emitfromcamera","addtoobject","hasrelativeposition","hastarget"})if(value(p,unsupported)!=0)throw std::runtime_error(std::string("emitter ")+unsupported);
                visit(e.target);
                if(auto mesh=out.data->meshes.find(e.target);mesh!=out.data->meshes.end()){
                    demand(e.addChild==(value(p,"nophysics")!=0),"Unrecovered mesh Particle attachment/physics combination");
                    if(e.addChild){
                        // noPhysics bypasses the emitter velocity setters. Admission
                        // here covers attached geometry with no subsequent force.
                        const auto& m=mesh->second;
                        demand(m.gravity.kind==ParticleDistribution::None&&m.gravity.first==0&&
                            m.drag.kind==ParticleDistribution::None&&m.drag.first==0,
                            "Attached mesh Particle with active forces is not recovered");
                    }
                }
                if(out.data->objects.count(e.target))
                    demand(!e.addChild&&value(p,"nophysics")==0,"Attached/no-physics ordinary object emitter is not recovered");
                out.data->emitters[name]=e;
            }else if(object.type=="spriteparticle") {requireProperties(p,"texture timetolive gravitymodifier drag size xysizeratio initrotation rotationspeed initanimationframe animationspeed colorvariation numanimationframes hasstaticcolor sizeovertime xysizeratioovertime gravitymodifierovertime dragovertime rotationspeedovertime animationspeedovertime colorrgbaovertime srcblendmode destblendmode alphatestrefovertime usemipmaps useuvrotation hasprojectedlightmap haslighting hasstretchtomovement followemitter hasphysicalcollision hascollisionphysics hasresponsephysics turnsinmovingdirection",name,out.issues);SpriteDefinition s;auto tex=p.find("texture");demand(tex!=p.end(),"Particle lacks original texture");s.texture=canonical("texture/"+tex->second);s.lifetime=dist(p,"timetolive",10);s.lifetime.second=s.lifetime.first;s.lifetime.signedValue=false; // ParticleSystemTemplate::build.
                s.gravity=dist(p,"gravitymodifier",1);s.drag=dist(p,"drag");s.size=dist(p,"size",1);s.aspect=dist(p,"xysizeratio",1);s.rotation=dist(p,"initrotation",1);s.rotationSpeed=dist(p,"rotationspeed",1);s.frame=dist(p,"initanimationframe",1);s.animationSpeed=dist(p,"animationspeed",1);s.colorOffset=dist(p,"colorvariation");s.frames=unsigned(value(p,"numanimationframes"));s.staticColor=value(p,"hasstaticcolor")!=0;
                s.sizeCurve=curve(p,"sizeovertime");s.aspectCurve=curve(p,"xysizeratioovertime");s.gravityCurve=curve(p,"gravitymodifierovertime");s.dragCurve=curve(p,"dragovertime");s.rotationCurve=curve(p,"rotationspeedovertime");s.animationCurve=curve(p,"animationspeedovertime");s.color=colorCurve(p);
                auto blend=p.find("destblendmode");std::string dest=blend==p.end()?"bminvsourcealpha":canonical(blend->second);demand(dest=="bmone"||dest=="bminvsourcealpha"||dest=="bmdestalpha","Unrecovered particle destination blend");s.additive=dest=="bmone";s.destinationAlpha=dest=="bmdestalpha";
                auto src=p.find("srcblendmode");std::string source=src==p.end()?"bmsourcealpha":canonical(src->second);demand(source=="bmsourcealpha"||source=="bminvsourcealpha","Unrecovered particle source blend");s.inverseSourceAlpha=source=="bminvsourcealpha";
                // useMipMaps writes SpriteParticleNewTemplate+0x3c only
                // (0xaa24c), and makeScript serializes it (0xc0398).
                // Sprite construction reads the separate geometry template at
                // +0x40; ParticleSystemTemplate::build0x321048..3210c8 loads
                // its texture with a constant temporary mip skip of zero.
                // Both authored values therefore use this same Mac path.
                (void)value(p,"usemipmaps",1);
                // ParticleSystemTemplate initializes all 101 alpha-reference
                // samples to 1 (0x320b04..0x320c30). An authored all-ones
                // curve reproduces that state and shares its rendering path.
                if(p.count("alphatestrefovertime")){
                    auto ref=curve(p,"alphatestrefovertime");
                    demand(std::all_of(ref.samples.begin(),ref.samples.end(),[](float n){return n==1.f;}),
                        "Unrecovered non-default sprite alpha-reference curve");
                }
                for(const char* unsupported:{"useuvrotation","hasprojectedlightmap","haslighting","hasstretchtomovement","followemitter","hasphysicalcollision","hascollisionphysics","hasresponsephysics","turnsinmovingdirection"})if(value(p,unsupported)!=0)throw std::runtime_error(std::string("sprite ")+unsupported);
                if(!out.textures.count(s.texture)){std::string file=s.texture;if(v.contains(file+".dds")){file+=".dds";out.textures[s.texture]=decodeDDS(v.read(file),textureLimit);}else if(v.contains(file+".tga")){file+=".tga";out.textures[s.texture]=decodeMenuTGA(v.read(file));}else throw std::runtime_error("Missing original particle texture "+s.texture);}
                out.data->sprites[name]=std::move(s);
            }else if(object.type=="particle") {
                requireProperties(p,"geometry timetolive size gravitymodifier drag sizemodifier sizeovertime gravitymodifierovertime dragovertime alphaovertime",name,out.issues);
                auto geometry=p.find("geometry");demand(geometry!=p.end(),"Mesh Particle lacks original geometry");
                const auto geometryName=canonical(geometry->second);
                auto foundGeometry=geometries.find(geometryName);
                if(foundGeometry==geometries.end()){
                    const auto reference=originalGeometryStringReference(geometry->second);
                    demand(reference.has_value(),("Missing original Particle geometry: "+geometry->second).c_str());
                    demand(canonical(reference->className)=="standardmesh",("Unsupported lazy Particle geometry class: "+reference->className).c_str());
                    // IStringInit86acf4 assigns the whole suffix to file+28,
                    // returning true without loading or parsing extra fields.
                    // The projection retains the complete name as identity;
                    // explicit declarations above take priority over this path.
                    foundGeometry=geometries.emplace(geometryName,Geometry{"standardmesh",canonical(reference->initializer)}).first;
                }
                const auto& g=foundGeometry->second;demand(g.type=="standardmesh","Unsupported Particle geometry type");
                MeshParticleDefinition d;d.mesh="standardmesh/"+g.file+".sm";d.geometryScale=g.scale;
                d.lifetime=dist(p,"timetolive",10);d.size=dist(p,"size",1);d.gravity=dist(p,"gravitymodifier",1);d.drag=dist(p,"drag");
                if(p.count("sizemodifier"))d.sizeModifier=vector(p.at("sizemodifier"));
                d.sizeCurve=curve(p,"sizeovertime");d.gravityCurve=curve(p,"gravitymodifierovertime");d.dragCurve=curve(p,"dragovertime");
                d.alphaCurve=curve(p,"alphaovertime");d.hasAlphaCurve=p.count("alphaovertime");
                loadMesh(d.mesh);
                if(d.drag.kind!=ParticleDistribution::None||d.drag.first!=0){
                    demand(simd::all(simd::isfinite(g.scale))&&simd::all(g.scale!=V3{}),"Undefined initial mesh Particle drag scale");
                    const auto bounds=out.meshes.at(d.mesh).bounds;
                    d.initialPointRadius=bounds.originRadius();
                    demand(std::isfinite(d.initialPointRadius)&&d.initialPointRadius>0,"Degenerate mesh Particle drag radius");
                    if(simd::any(d.sizeModifier!=V3{}))d.resizablePointBounds=bounds;
                }
                out.data->meshes[name]=std::move(d);
            }else out.issues.push_back("Unported original visual component: "+name+" ("+object.type+")");
        }catch(const std::exception& e){out.issues.push_back(name+": "+e.what());}
    };for(auto& name:needed)visit(name);
    // An unsupported emitter target is skipped independently, preserving sibling layers.
    return out;
}
ArmorParticleSelection ParticleEffects::select(const VehicleNode& n,float hp,int material,bool water)const {ArmorParticleSelection result;if(!data)return result;auto found=data->armor.find(canonical(n.name));if(found==data->armor.end())return result;auto at=originalArmorEffectStage(found->second,hp,material,water);if(at!=found->second.end()){result.key=at->first;result.effects=at->second;}return result;}
std::vector<ParticleEffectPlacement> ParticleEffects::attached(const VehicleNode& node)const{
    if(!data)return {};auto i=data->attached.find(canonical(node.name));return i==data->attached.end()?std::vector<ParticleEffectPlacement>{}:i->second;
}
const std::vector<int>& ParticleEffects::workOnMaterials(const std::string& effect)const{
    static const std::vector<int> empty;if(!data)return empty;auto found=data->bundles.find(canonical(effect));
    return found==data->bundles.end()?empty:found->second.workOnMaterials;
}
bool ParticleEffects::startsAtCreation(const std::string& name)const{
    if(!data)return false;auto found=data->bundles.find(canonical(name));
    return found!=data->bundles.end()&&found->second.startsAtCreation;
}
// Replay Table (0.22.7): the emitters ParticleScene::start would create, walked as State::add walks them
// (bundle children placed by child × parent, an emitter only when its target is known), without sampling.
std::vector<ParticleEmitterSummary> ParticleEffects::describe(const std::string& effect)const{
    std::vector<ParticleEmitterSummary> out;if(!data)return out;
    std::function<void(const std::string&,const M4&,std::vector<ParticleDistribution>,unsigned)> visit=
        [&](const std::string& name,const M4& relative,std::vector<ParticleDistribution> lifetimes,unsigned depth){
        if(depth>=32)return; // State::add rejects deeper graphs as recursive
        if(auto bundle=data->bundles.find(name);bundle!=data->bundles.end()){
            if(bundle->second.minimumDepth>=0)return; // started only while under water
            lifetimes.push_back(bundle->second.lifetime);
            for(const auto& child:bundle->second.children)
                visit(child.name,originalMatrixMultiply(placementTransform(child.position,child.rotation),relative),lifetimes,depth+1);
            return;
        }
        auto found=data->emitters.find(name);if(found==data->emitters.end())return;
        const auto& d=found->second;
        const auto sprite=data->sprites.find(d.target);const auto mesh=data->meshes.find(d.target);
        if(sprite==data->sprites.end()&&mesh==data->meshes.end()&&!data->objects.count(d.target))return;
        ParticleEmitterSummary s;s.emitter=name;s.target=d.target;s.relative=relative;s.bundleLifetimes=std::move(lifetimes);
        s.delay=d.delay;s.lifetime=d.lifetime;s.intensity=d.intensity;s.startRotation=d.startRotation;
        s.position=d.position;s.speed=d.speed;s.intensityCurve=d.intensityCurve;
        s.startProbability=d.startProbability;s.emitterSpeedScale=d.emitterSpeedScale;s.intensityAtSpeed=d.intensityAtSpeed;s.lodDistance=d.lodDistance;
        s.looping=d.looping;s.inheritSpeed=d.inheritSpeed;s.overDamage=d.overDamage;
        s.showInFirstPerson=d.showInFirstPerson;s.showInThirdPerson=d.showInThirdPerson;
        if(sprite!=data->sprites.end()){const auto& p=sprite->second;s.sprite=true;s.texture=p.texture;
            s.particleLifetime=p.lifetime;s.gravity=p.gravity;s.drag=p.drag;s.size=p.size;s.aspect=p.aspect;s.rotation=p.rotation;
            s.rotationSpeed=p.rotationSpeed;s.frame=p.frame;s.animationSpeed=p.animationSpeed;s.colorOffset=p.colorOffset;
            s.sizeCurve=p.sizeCurve;s.aspectCurve=p.aspectCurve;s.gravityCurve=p.gravityCurve;s.dragCurve=p.dragCurve;
            s.rotationCurve=p.rotationCurve;s.animationCurve=p.animationCurve;s.color=p.color;s.frames=p.frames;
            s.additive=p.additive;s.inverseSourceAlpha=p.inverseSourceAlpha;s.staticColor=p.staticColor;s.destinationAlpha=p.destinationAlpha;
        }else if(mesh!=data->meshes.end())s.mesh=mesh->second.mesh;
        out.push_back(std::move(s));
    };
    visit(canonical(effect),matrix_identity_float4x4,{},0);
    return out;
}
std::map<int,std::vector<ParticleEffectPlacement>> ParticleEffects::armorStages(const std::string& name)const{
    if(!data)return {};auto found=data->armor.find(canonical(name));
    return found==data->armor.end()?std::map<int,std::vector<ParticleEffectPlacement>>{}:found->second;
}
size_t ParticleEffects::emittedObjectDefinitions()const{return data?data->objects.size():0;}
size_t ParticleEffects::meshDefinitions()const{return data?data->meshes.size():0;}
size_t ParticleEffects::emitterDefinitions()const{return data?data->emitters.size():0;}size_t ParticleEffects::spriteDefinitions()const{return data?data->sprites.size():0;}
struct ParticleScene::State {
    struct RigidSource { M4 pose;V3 root,linear,angular; };
    std::unordered_map<uint64_t,RigidSource> rigidSources;
    struct Emitter {uint64_t owner;const EmitterDefinition* definition;M4 relative,pose;V3 velocity,previous;float damage=0,delay=0,lifetime=0,elapsed=-1,next=0,bundleLife=-1,firstPersonFov=-1;bool active=true;uint64_t gate=0;bool renderTracked=false;uint64_t visibleUntil=0;};
    struct Particle {const SpriteDefinition* definition;V3 position,velocity;double age=0;float lifetime=0,gravity=0,drag=0,size=1,aspect=1,rotation=0,rotationSpeed=0,frame=0,animationSpeed=0,damage=0,colorOffset=0,renderStep=0;uint64_t bornGeneration=0;};
    struct MeshAttachment {uint64_t owner;M4 relative;};
    struct GeometryParticle {const MeshParticleDefinition* definition=nullptr;M4 world=matrix_identity_float4x4;PositionalPhysics body;V3 scale={1,1,1};float age=0,lifetime=0,size=1,gravity=1,drag=0,stepGravity=1,stepDrag=0,pointRadius=0;uint8_t alpha=255;uint64_t bornGeneration=0;std::optional<MeshAttachment> attachment;float firstPersonFov=-1;bool floats=false;};
    struct Gate {uint64_t owner=0,id=0;std::string name;M4 relative,pose;V3 velocity;float damage=0,lifetime=-1;bool emitting=false;};
    std::shared_ptr<EmittedObjectWorld> ordinaryObjects=std::make_shared<EmittedObjectWorld>();std::function<V3(uint64_t)> angularVelocityAt;
    std::vector<GeometryParticle> geometryParticles;std::vector<Gate> gates;uint64_t nextGate=1;
    float waterLevel=0;uint64_t renderGeneration=0;std::shared_ptr<ParticleDefinitions> definitions;std::function<V3(uint64_t,V3)> velocityAt;
    std::function<float(V3)> waterSurface;
    float waterAt(V3 point) const {return waterSurface?waterSurface(point):waterLevel;}
    bool surfaceFloats=false;
    ParticleRandom ownedRandom;ParticleRandom& random;std::vector<Emitter> emitters;std::vector<Particle> particles;
    ~State(){ordinaryObjects->clear();}
    State(const ParticleEffects& c,uint32_t seed):definitions(c.data),ownedRandom(seed),random(ownedRandom){}
    State(const ParticleEffects& c,ParticleRandom& shared):definitions(c.data),random(shared){}
    void add(uint64_t owner,const std::string& name,M4 relative,M4 pose,V3 velocity,float damage,float life,unsigned depth,uint64_t gateId=0){if(!definitions)return;demand(depth<32,"Recursive original effect graph");auto bundle=definitions->bundles.find(name);
        if(bundle!=definitions->bundles.end()){float limit=random.sample(bundle->second.lifetime);if(limit>0&&(life<0||limit<life))life=limit;
            if(bundle->second.minimumDepth>=0){demand(gateId==0,"Nested underwater EffectBundle lifecycle is not recovered");gates.push_back({owner,nextGate++,name,relative,pose,velocity,damage,life,false});return;}
            for(auto& child:bundle->second.children)add(owner,child.name,originalMatrixMultiply(placementTransform(child.position,child.rotation),relative),pose,velocity,damage,life,depth+1,gateId);return;}
        auto found=definitions->emitters.find(name);if(found==definitions->emitters.end())return;auto& d=found->second;if(!definitions->sprites.count(d.target)&&!definitions->meshes.count(d.target)&&!definitions->objects.count(d.target))return;
        if(d.startProbability<1&&d.startProbability<=random.uniform())return;auto transform=originalMatrixMultiply(relative,pose);Emitter e{owner,&d,relative,pose,velocity,transform.columns[3].xyz};e.damage=damage;e.delay=random.sample(d.delay);e.lifetime=random.sample(d.lifetime);e.bundleLife=life;e.gate=gateId;emitters.push_back(e);
    }
    float interval(Emitter& e){auto& d=*e.definition;float speed=d.intensityAtSpeed<1.1920928955078125e-7f?1:simd::length(e.velocity)/d.intensityAtSpeed;float intensity=speed*(d.intensityCurve.at(e.elapsed/e.lifetime)*random.sample(d.intensity));if(!std::isfinite(intensity))intensity=100;return std::fabs(intensity)<1.1920928955078125e-7f?100:std::fabs(1/intensity);}
    void emit(Emitter& e,M4& transform,float within,float dt,float worldGravity){auto& d=*e.definition;const bool meshParticle=definitions->meshes.count(d.target)!=0,ordinaryObject=definitions->objects.count(d.target)!=0;float forward=random.sample(d.speed[0]),up=random.sample(d.speed[1]),right=random.sample(d.speed[2]);V3 speed=basis(transform,forward,up,right);
        V3 center=e.previous+(transform.columns[3].xyz-e.previous)*(within/dt);forward=random.sample(d.position[0]);up=random.sample(d.position[1]);right=random.sample(d.position[2]);center+=basis(transform,forward,up,right);center+=speed*within;
        float rotation=random.sample(d.startRotation);if(!d.addChild&&rotation!=0){simd::float3x3 axes{transform.columns[0].xyz,transform.columns[1].xyz,transform.columns[2].xyz};axes=originalRotateAboutAxis(axes,axes.columns[2],rotation);for(unsigned n=0;n<3;++n)transform.columns[n].xyz=axes.columns[n];} // The mutated basis survives later emissions in this same update.
        // Emitter+0x461 snaps sprite origin after its sampled offset/speed;
        // the geometry-only up-basis rebuild is skipped by SpriteParticle.
        if(!d.addChild&&d.moveToWaterSurface){
            if(meshParticle||ordinaryObject){
                // Emitter0x8a2c0: up=(0,1,0), normalize retained DOF, then
                // right=up x DOF; rebuild DOF and up with normalized crosses.
                V3 upAxis{0,1,0},forwardAxis=transform.columns[2].xyz;transform.columns[1].xyz=upAxis;
                if(meshParticleNormalize(upAxis)&&meshParticleNormalize(forwardAxis)){
                    transform.columns[2].xyz=forwardAxis;V3 rightAxis=meshParticleCross(upAxis,forwardAxis);
                    if(meshParticleNormalize(rightAxis)){transform.columns[0].xyz=rightAxis;forwardAxis=meshParticleCross(rightAxis,upAxis);meshParticleNormalize(forwardAxis);transform.columns[2].xyz=forwardAxis;
                        upAxis=meshParticleCross(forwardAxis,rightAxis);meshParticleNormalize(upAxis);transform.columns[1].xyz=upAxis;}
                }
            }
            center.y=waterAt(center)+0.20000000298023224f;
        }
        if(d.inheritSpeed){
            V3 inherited=e.velocity;
            if(ordinaryObject){
                if(auto source=rigidSources.find(e.owner);source!=rigidSources.end()){
                    const auto& body=source->second;inherited=rootTangentSpeed(center,body.root,body.linear,body.angular);
                }else if(velocityAt)inherited=velocityAt(e.owner,center);
            }
            speed+=inherited*d.emitterSpeedScale;speed.y-=float(2.f/30)*worldGravity;}
        if(ordinaryObject){
            // Ordinary object constructor does not sample Particle properties.
            // Angular distributions follow positional-speed installation.
            float forwardAngular=random.sample(d.angularSpeed[0]),upAngular=random.sample(d.angularSpeed[1]),rightAngular=random.sample(d.angularSpeed[2]);
            V3 angular=basis(transform,forwardAngular,upAngular,rightAngular);
            if(d.inheritSpeed){
                if(auto source=rigidSources.find(e.owner);source!=rigidSources.end())angular+=source->second.angular*d.emitterSpeedScale;
                else if(angularVelocityAt)angular+=angularVelocityAt(e.owner)*d.emitterSpeedScale;
            }
            M4 world=transform;world.columns[3]={center.x,center.y,center.z,1};ordinaryObjects->spawn(definitions->objects.at(d.target),world,speed,angular);return;
        }
        if(meshParticle){
            const auto& definition=definitions->meshes.at(d.target);GeometryParticle p;p.definition=&definition;p.bornGeneration=renderGeneration;
            p.world=transform;p.world.columns[3]={center.x,center.y,center.z,1};p.body.position=center;p.body.velocity=speed;p.scale=definition.geometryScale;
            // Particle ctor0xbd448..bd5d8 samples TTL, size, gravity, drag in
            // this order, using the complete distributions (not sprite build).
            p.lifetime=random.sample(definition.lifetime);p.size=random.sample(definition.size);p.gravity=random.sample(definition.gravity);p.drag=random.sample(definition.drag);
            demand(p.lifetime>0&&std::isfinite(p.lifetime),"Invalid mesh Particle lifetime");
            p.firstPersonFov=e.firstPersonFov;p.floats=surfaceFloats&&!d.addChild&&d.moveToWaterSurface;
            if(d.addChild){
                // Emitter +78 calls BCompositeObject::addChild, which puts the
                // child at identity relative to the emitter. Then +6c/+70
                // read/rotate/write that relative matrix (0x8a770..0x8a878).
                M4 local=matrix_identity_float4x4;
                const auto basis=originalRotateAboutAxis(matrix_identity_float3x3,local.columns[2].xyz,rotation);
                for(unsigned i=0;i<3;++i)local.columns[i].xyz=basis.columns[i];
                p.attachment=MeshAttachment{e.owner,originalMatrixMultiply(local,e.relative)};
                p.world=originalMatrixMultiply(p.attachment->relative,e.pose);
            }else{
                // The point node ignores angular velocity, but the unattached
                // physics branch still consumes its angular distribution draws.
                for(const auto& distribution:d.angularSpeed)(void)random.sample(distribution);
            }
            p.pointRadius=definition.initialPointRadius;
            if(!p.attachment&&p.drag!=0&&definition.resizablePointBounds){
                // The awake childless Particle's first normal update scales geometry before
                // the drag pass queries its dirty composite radius. Later IScale calls
                // update the mesh radius, but never dirty the object's cached radius.
                const auto scale=meshParticleScale(definition,p.size,0);
                p.pointRadius=definition.resizablePointBounds->rescaled(definition.geometryScale,scale).originRadius();
                // A collapsed mesh cannot supply a finite original drag solution.
                if(!(p.pointRadius>0&&std::isfinite(p.pointRadius)))return;
            }
            geometryParticles.push_back(p);return;
        }
        const auto& s=definitions->sprites.at(d.target);Particle p;p.bornGeneration=renderGeneration;p.definition=&s;p.position=center;p.velocity=speed;p.lifetime=random.sample(s.lifetime);p.gravity=random.sample(s.gravity);p.drag=random.sample(s.drag);p.rotation=random.sample(s.rotation)*.01745329238474369f;p.rotationSpeed=random.sample(s.rotationSpeed);p.frame=random.sample(s.frame);p.animationSpeed=random.sample(s.animationSpeed);p.size=random.sample(s.size);p.aspect=random.sample(s.aspect);p.colorOffset=random.sample(s.colorOffset);p.damage=d.overDamage?e.damage:0;particles.push_back(p);
    }
};
ParticleScene::ParticleScene(const ParticleEffects& c,uint32_t seed):state(std::make_unique<State>(c,seed)){}ParticleScene::~ParticleScene()=default;ParticleScene::ParticleScene(ParticleScene&&)noexcept=default;ParticleScene& ParticleScene::operator=(ParticleScene&&)noexcept=default;
ParticleScene::ParticleScene(const ParticleEffects& c,ParticleRandom& shared):state(std::make_unique<State>(c,shared)){}
void ParticleScene::start(uint64_t owner,const std::string& effect,M4 pose,V3 velocity,float damage){stop(owner);
    if(isExplosionEffect(effect))explosionFlashes().add(pose.columns[3].xyz,explosionClock()); // its flash and shake (0.18.0)
   state->add(owner,canonical(effect),matrix_identity_float4x4,pose,velocity,damage,-1,0);}
void ParticleScene::startSampledEmitter(uint64_t owner,const std::string& name,const M4& pose,V3 previous,float delay,float lifetime,bool visible){
    const auto& definitions=state->definitions;
    if(!definitions)return;
    auto found=definitions->emitters.find(canonical(name));
    if(found==definitions->emitters.end())return;
    const auto& d=found->second;
    if(!definitions->sprites.count(d.target)&&!definitions->meshes.count(d.target)&&!definitions->objects.count(d.target))return;
    // Restart the emitter clock. Particles from the preceding shot keep
    // their own lifetimes, including meshes still attached to the station.
    for(auto& old:state->emitters)if(old.owner==owner)old.active=false;
    State::Emitter emitter{owner,&d,matrix_identity_float4x4,pose,{},previous};
    emitter.delay=delay;emitter.lifetime=lifetime;
    emitter.renderTracked=definitions->sprites.count(d.target)!=0;
    emitter.visibleUntil=visible?state->renderGeneration+100:0;
    state->emitters.push_back(emitter);
}
void ParticleScene::followRigidBody(uint64_t owner,const M4& pose,V3 root,V3 linear,V3 angular){
    state->rigidSources.insert_or_assign(owner,State::RigidSource{pose,root,linear,angular});
}
void ParticleScene::moveAttached(uint64_t owner,const M4& pose){
    for(auto& mesh:state->geometryParticles)if(mesh.attachment&&mesh.attachment->owner==owner)
        mesh.world=originalMatrixMultiply(mesh.attachment->relative,pose);
}
void ParticleScene::move(uint64_t owner,M4 pose,V3 velocity,float damage){
    moveAttached(owner,pose);
    for(auto& e:state->emitters)if(e.owner==owner){e.pose=pose;e.velocity=velocity;e.damage=damage;}for(auto& g:state->gates)if(g.owner==owner){g.pose=pose;g.velocity=velocity;g.damage=damage;}}
void ParticleScene::setVelocityProvider(std::function<V3(uint64_t,V3)> provider){state->velocityAt=std::move(provider);}
void ParticleScene::setAngularVelocityProvider(std::function<V3(uint64_t)> provider){state->angularVelocityAt=std::move(provider);}
bool originalEmitterVisible(float fov,bool first,bool third){return fov<=0?!first:!third;}
void ParticleScene::setFirstPersonFov(uint64_t owner,float fov){
    for(auto& mesh:state->geometryParticles)if(mesh.attachment&&mesh.attachment->owner==owner)mesh.firstPersonFov=fov;
    for(auto& emitter:state->emitters)if(emitter.owner==owner)emitter.firstPersonFov=fov;}
void ParticleScene::initializeRenderVisibility(uint64_t owner,V3 cameraPosition){
    demand(simd::all(simd::isfinite(cameraPosition)),"Invalid emitter initial camera position");
    for(auto& e:state->emitters)if(e.owner==owner){e.renderTracked=state->definitions->sprites.count(e.definition->target)!=0;
        const V3 delta=cameraPosition-e.previous;
        float square=std::fma(delta.x,delta.x,delta.y*delta.y);square=std::fma(delta.z,delta.z,square);
        e.visibleUntil=square<e.definition->lodDistance*e.definition->lodDistance?state->renderGeneration+100:0;}
}
void ParticleScene::visualUpdate(uint64_t owner,float distance){
    demand(std::isfinite(distance)&&distance>=0,"Invalid emitter visual distance");
    for(auto& e:state->emitters)if(e.owner==owner){e.renderTracked=state->definitions->sprites.count(e.definition->target)!=0;
        e.visibleUntil=distance<=e.definition->lodDistance?state->renderGeneration+100:0;}
}
void ParticleScene::setWaterLevel(float value){demand(std::isfinite(value),"Invalid particle water level");state->waterLevel=value;}
void ParticleScene::setWaterSurface(std::function<float(V3)> source){state->waterSurface=std::move(source);}
void ParticleScene::setSurfaceParticlesFloat(bool floats){state->surfaceFloats=floats;}
void ParticleScene::stop(uint64_t owner){
    state->rigidSources.erase(owner);
    auto& meshes=state->geometryParticles;
    meshes.erase(std::remove_if(meshes.begin(),meshes.end(),[&](const auto& mesh){
        return mesh.attachment&&mesh.attachment->owner==owner;}),meshes.end());
    for(auto& e:state->emitters)if(e.owner==owner)e.active=false;state->gates.erase(std::remove_if(state->gates.begin(),state->gates.end(),[&](const auto& g){return g.owner==owner;}),state->gates.end());}
void ParticleScene::update(float dt,float worldGravity,V3 wind){demand(std::isfinite(dt)&&dt>0&&dt<=1&&std::isfinite(worldGravity),"Invalid particle simulation clock");
    // EffectBundle ordinary update precedes its children. The gated bundle
    // persists outside water; crossing the inclusive range starts/stops children.
    for(size_t i=0;i<state->gates.size();++i){auto& gate=state->gates[i];
        if(auto source=state->rigidSources.find(gate.owner);source!=state->rigidSources.end()){
            gate.pose=source->second.pose;gate.velocity=source->second.linear;
        }
        bool expired=false;if(gate.lifetime>0){gate.lifetime-=dt;expired=gate.lifetime<0;}
        const auto& definition=state->definitions->bundles.at(gate.name);
        const auto location=originalMatrixMultiply(gate.relative,gate.pose).columns[3].xyz;
        float depth=state->waterAt(location)-location.y;
        bool active=!expired&&depth>=0&&depth>=definition.minimumDepth&&depth<=definition.maximumDepth;
        if(active!=gate.emitting){gate.emitting=active;
            if(active){const auto copy=gate;for(const auto& child:definition.children)state->add(copy.owner,child.name,
                originalMatrixMultiply(placementTransform(child.position,child.rotation),copy.relative),copy.pose,copy.velocity,copy.damage,copy.lifetime,1,copy.id);}
            else for(auto& emitter:state->emitters)if(emitter.gate==gate.id){if(emitter.definition->looping)(void)state->random.sample(emitter.definition->lifetime);emitter.active=false;}
        }
        if(expired)gate.id=0;
    }
    state->gates.erase(std::remove_if(state->gates.begin(),state->gates.end(),[](const auto& g){return g.id==0;}),state->gates.end());
    // The particle object receives the same simulation step as emitter objects.
    for(auto& e:state->emitters){if(!e.active)continue;if(e.bundleLife>0){e.bundleLife-=dt;if(e.bundleLife<0){e.active=false;continue;}}
        float seconds=dt;if(e.delay>0){e.delay-=seconds;if(e.delay>=0)continue;seconds+=e.delay;e.delay=0;}if(e.elapsed>=0)e.elapsed+=seconds;else e.elapsed=0;
        const auto rigid=state->rigidSources.find(e.owner);
        if(rigid!=state->rigidSources.end())e.pose=rigid->second.pose;
        M4 transform=originalMatrixMultiply(e.relative,e.pose);
        if(rigid!=state->rigidSources.end()){
            const auto& body=rigid->second;e.velocity=rootTangentSpeed(transform.columns[3].xyz,body.root,body.linear,body.angular);
        }
        auto& d=*e.definition;if(e.lifetime<=e.elapsed||e.lifetime==0){if(!d.looping){e.active=false;continue;}e.delay=state->random.sample(d.delay);e.lifetime=std::max(state->random.sample(d.lifetime),.01f);e.elapsed=0;e.next=state->interval(e);}
        if(rigid==state->rigidSources.end()&&state->velocityAt)e.velocity=state->velocityAt(e.owner,transform.columns[3].xyz);
        // Original visibility gate follows lifetime advancement. Suppressed
        // looping emitters discard overdue emissions only after a 1.5s lag.
        if((e.renderTracked&&(e.visibleUntil==0||e.visibleUntil<state->renderGeneration))||
           !originalEmitterVisible(e.firstPersonFov,d.showInFirstPerson,d.showInThirdPerson)){
            if(d.looping&&e.next+1.5f<e.elapsed)while(e.next<e.elapsed)e.next+=state->interval(e);
            continue;
        }
        float within=0;while(e.next<=e.elapsed){state->emit(e,transform,within,seconds,worldGravity);float interval=state->interval(e);within+=interval;e.next+=interval;}
        e.previous=transform.columns[3].xyz;
    }
    state->emitters.erase(std::remove_if(state->emitters.begin(),state->emitters.end(),[](const auto& e){return !e.active;}),state->emitters.end());
    for(auto& p:state->particles){if(p.bornGeneration!=state->renderGeneration)p.age+=dt;if(p.age>=p.lifetime)continue;const auto& s=*p.definition;float age=float(p.age/p.lifetime);V3 drag=(p.velocity-wind)*p.drag;drag*=s.dragCurve.at(age);V3 accel=-drag;accel.y+=-9.819999694824219f*p.gravity*s.gravityCurve.at(age);V3 delta=accel*dt;V3 mid=p.velocity+delta*.5f;p.position+=mid*dt;p.velocity+=delta;p.renderStep=dt;}
    state->particles.erase(std::remove_if(state->particles.begin(),state->particles.end(),[](const auto& p){return p.age>=p.lifetime;}),state->particles.end());
    // Geometry Particle::handleUpdate writes drag/gravity and render curves
    // at PRE-increment age, then ages and destroys after its creation frame.
    for(auto& p:state->geometryParticles){
        if(p.attachment)if(auto source=state->rigidSources.find(p.attachment->owner);source!=state->rigidSources.end())
            p.world=originalMatrixMultiply(p.attachment->relative,source->second.pose);
        const auto& definition=*p.definition;float fraction=p.age/p.lifetime;
        p.stepGravity=p.gravity*definition.gravityCurve.at(fraction);p.stepDrag=p.drag*definition.dragCurve.at(fraction);
        p.scale=meshParticleScale(definition,p.size,fraction);
        if(definition.hasAlphaCurve){uint8_t alpha=uint8_t(int(255.f*definition.alphaCurve.at(fraction))&255);if(alpha!=255)p.alpha=alpha;}
        p.age+=dt;
    }
    state->geometryParticles.erase(std::remove_if(state->geometryParticles.begin(),state->geometryParticles.end(),[&](const auto& p){return p.age>=p.lifetime&&p.bornGeneration!=state->renderGeneration;}),state->geometryParticles.end());
    state->ordinaryObjects->updateNormal(dt);
    // PhysicsNodeManager's mobile list is newest first; queue gravity after
    // the original four positional substeps. Drag is sampled at the same
    // pre-increment age as gravity in Particle::handleUpdate.
    for(auto i=state->geometryParticles.rbegin();i!=state->geometryParticles.rend();++i){auto& p=*i;if(p.attachment)continue;
        originalPointPhysicsStep(p.body,dt,worldGravity,p.stepGravity,wind,p.stepDrag,1,p.pointRadius,0);
        if(p.floats){p.body.position.y=state->waterAt(p.body.position)+.2f;p.body.velocity.y=0;} // as placed, 0.2 m above the surface
        p.world.columns[3]={p.body.position.x,p.body.position.y,p.body.position.z,1};
    }
}
void ParticleScene::integrateObjects(float seconds,float gravity,V3 wind){state->ordinaryObjects->integrate(seconds,gravity,wind);}
size_t ParticleScene::activeObjects()const{return state->ordinaryObjects->size();}
std::weak_ptr<EmittedObjectWorld> ParticleScene::emittedObjectWorld()const{return state->ordinaryObjects;}
std::array<V2,4> originalParticleUV(unsigned frames,float frame) {
    unsigned grid=frames?unsigned(std::sqrt(double(frames))):1;if(frames&&frames%grid)++grid;
    unsigned tile=frames?unsigned(std::max(0.f,frame*float(grid)))%(grid*grid):0;
    float scale=1.f/grid,u=float(tile%grid)*scale,v=float(tile/grid)*scale;
    return {V2{u,v},V2{u+scale,v},V2{u+scale,v+scale},V2{u,v+scale}};
}
std::vector<ParticleSprite> ParticleScene::sprites(M4 camera){std::vector<ParticleSprite> output;for(auto& p:state->particles){const auto& s=*p.definition;float depth=simd::dot(p.position-camera.columns[3].xyz,camera.columns[2].xyz);float age=float(p.age/p.lifetime);float alpha=s.color[3].at(age);if(depth<=0||alpha<=8){p.renderStep=0;continue;}
        ParticleSprite sprite;sprite.texture=s.texture;sprite.center=p.position;sprite.additive=s.additive;sprite.inverseSourceAlpha=s.inverseSourceAlpha;sprite.viewDepth=depth;sprite.destinationAlpha=s.destinationAlpha;
        for(size_t n=0;n<3;++n){float color=s.color[n].at(s.staticColor?p.damage:age);if(!s.staticColor)color+=p.colorOffset;sprite.color[n]=float(int(std::min(color,255.f))&255)/255.f;}sprite.color.w=float(int(std::min(alpha,255.f))&255)/255.f;
        p.rotation+=.01745329238474369f*(p.rotationSpeed*p.renderStep*s.rotationCurve.at(age));if(s.frames)p.frame+=(p.animationSpeed*p.renderStep*s.animationCurve.at(age))/float(s.frames);p.renderStep=0;
        float y=p.size*s.sizeCurve.at(age),x=y*p.aspect*s.aspectCurve.at(age),sin=std::sin(std::clamp(p.rotation,-1000.f,1000.f)),cos=std::cos(std::clamp(p.rotation,-1000.f,1000.f));
        std::array<V2,4> corners={V2{-x,y},V2{x,y},V2{x,-y},V2{-x,-y}};for(size_t n=0;n<4;++n)sprite.offsets[n]={std::fma(corners[n].x,cos,-corners[n].y*sin),std::fma(corners[n].x,sin,corners[n].y*cos)};
        sprite.uv=originalParticleUV(s.frames,p.frame);output.push_back(sprite);
    }std::stable_sort(output.begin(),output.end(),[](const auto& a,const auto& b){return a.viewDepth>b.viewDepth;});++state->renderGeneration;return output;}
std::vector<ParticleMeshVisual> ParticleScene::meshes()const{std::vector<ParticleMeshVisual> out;out.reserve(state->geometryParticles.size());
    for(const auto& particle:state->geometryParticles)out.push_back({particle.definition->mesh,particle.world,particle.scale,particle.alpha,particle.firstPersonFov});
    for(const auto& object:state->ordinaryObjects->visuals())out.push_back({object.mesh,object.world,object.scale,object.alpha});return out;}
void ParticleScene::reset(){state->rigidSources.clear();state->ordinaryObjects->clear();state->emitters.clear();state->particles.clear();state->geometryParticles.clear();state->gates.clear();}size_t ParticleScene::activeParticles()const{return state->particles.size()+state->geometryParticles.size();}size_t ParticleScene::activeEmitters()const{return state->emitters.size();}
}
