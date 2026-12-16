// SPDX-License-Identifier: GPL-3.0-or-later
#include "standard_mesh_material.hpp"
#include <cmath>
#include <cstdio>
#include <algorithm>
namespace bf {
std::vector<ShaderScriptToken> originalShaderScriptTokens(const std::string& source){
    std::vector<ShaderScriptToken> out;std::string word;bool quoted=false;size_t line=1;
    auto flush=[&]{if(!word.empty()){out.push_back({std::move(word),line});word.clear();}};
    for(size_t i=0;i<source.size();++i){const char c=source[i],next=i+1<source.size()?source[i+1]:0;
        if(c=='"')quoted=!quoted;
        else if(c=='\t'||c==' '){if(quoted)word+=c;else flush();}
        else if(c==';'||c=='{'||c=='|'||c=='}'){flush();out.push_back({std::string(1,c),line});}
        else if(c=='\n'||c=='\r'){flush();quoted=false;if(c=='\n')++line;}
        else if(c=='/'&&next=='/'){
            while(i<source.size()&&source[i]!='\n'&&source[i]!='\r')++i;
            ++line; // Original consumes the newline in this branch.
        }else if(c=='/'&&next=='*'){
            ++i;while(i<source.size()){
                if(source[i-1]=='*'&&source[i]=='/')break;
                if(source[i-1]=='\n')++line;++i;
            }
        }else word+=c;
    }
    // The original ends at the byte count without flushing an unfinished word.
    return out;
}
namespace {
struct Property {enum Kind{String,Boolean,Number,Vector}kind=String;std::string text;float number=0;bool boolean=false;simd::float3 vector={0,0,0};};
using Properties=std::map<std::string,Property>;
// Some normal-mapped BFV meshes carry only positions, normals and UV0.
// Keep distinct UV orientations on a seam instead of averaging the basis of
// a mirrored island with the neighboring ordinary island.
void deriveTangentFrame(MeshPart& part){
    const auto count=part.vertices.size();
    std::vector<int8_t> orientation(count);
    std::vector<uint32_t> alternate(count,UINT32_MAX);
    part.tangentFrame.resize(count);
    auto unit=[](V3 axis)->V3{
        const float length=simd_length_squared(axis);
        return std::isfinite(length)&&length>0?axis/std::sqrt(length):V3{};
    };
    for(size_t i=0;i+2<part.indices.size();i+=3){
        const auto& a=part.vertices[part.indices[i]];
        const auto& b=part.vertices[part.indices[i+1]];
        const auto& c=part.vertices[part.indices[i+2]];
        const V2 uv1=b.uv-a.uv,uv2=c.uv-a.uv;
        const float area=uv1.x*uv2.y-uv1.y*uv2.x;
        if(!std::isfinite(area)||area==0)continue;
        const V3 ab=b.position-a.position,ac=c.position-a.position;
        const int8_t sign=area<0?-1:1;
        const V3 t=unit((ab*uv2.y-ac*uv1.y)*float(sign));
        const V3 bt=unit((ac*uv1.x-ab*uv2.x)*float(sign));
        for(size_t j=i;j<i+3;++j){
            auto& index=part.indices[j];
            if(!orientation[index])orientation[index]=sign;
            if(orientation[index]!=sign){
                auto& split=alternate[index];
                if(split==UINT32_MAX){
                    split=uint32_t(part.vertices.size());
                    const auto vertex=part.vertices[index];
                    part.vertices.push_back(vertex);
                    part.tangentFrame.emplace_back();
                }
                index=split;
            }
            part.tangentFrame[index].tangent+=t;part.tangentFrame[index].bitangent+=bt;
        }
    }
    for(size_t i=0;i<part.tangentFrame.size();++i){
        auto& frame=part.tangentFrame[i];const V3 n=unit(part.vertices[i].normal);
        frame.tangent=unit(frame.tangent-n*simd_dot(n,frame.tangent));
        frame.bitangent=unit(frame.bitangent-n*simd_dot(n,frame.bitangent));
    }
}
std::map<std::string,Properties> parse(const std::string& text,std::vector<OriginalStandardMeshShaderDeclaration>* declarations=nullptr){
    const auto tokens=originalShaderScriptTokens(text);size_t at=0;std::map<std::string,Properties> shaders;
    auto take=[&]()->const ShaderScriptToken&{demand(at<tokens.size(),"Incomplete StandardMesh shader script");return tokens[at++];};
    auto expect=[&](const std::string& wanted){const auto& token=take();demand(token.text==wanted,
        ("Shader script line "+std::to_string(token.line)+": expected "+wanted+", got "+token.text).c_str());};
    while(at<tokens.size()){
        expect("subshader");const auto name=canonical(take().text),type=canonical(take().text);expect("{");
        const bool patch=type=="patchterrain/mask"||type=="patchterrain/single"||type=="patchterrain/water";
        demand(type=="standardmesh/default"||(patch&&declarations),("Unsupported mesh subshader builder: "+type).c_str());Properties properties;
        while(at<tokens.size()&&tokens[at].text!="}"){
            const auto key=canonical(take().text);Property p;p.text=take().text;const auto lowered=canonical(p.text);
            if(lowered=="true"||lowered=="false"){p.kind=Property::Boolean;p.boolean=lowered=="true";}
            else if(std::sscanf(p.text.c_str(),"%f",&p.number)==1){
                p.kind=Property::Number;
                if(at<tokens.size()&&tokens[at].text!=";"){
                    p.kind=Property::Vector;p.vector.x=p.number;float component;
                    for(unsigned n=0;n<2;++n){const auto& token=take();demand(std::sscanf(token.text.c_str(),"%f",&component)==1,"Unwritten original shader vector component");p.vector[n+1]=component;}
                    if(at<tokens.size()&&tokens[at].text!=";"){const auto& token=take();demand(std::sscanf(token.text.c_str(),"%f",&component)==1,"Unwritten original shader vector component");}
                }
            }
            expect(";");properties[key]=std::move(p);
        }
        expect("}");
        if(declarations){
            OriginalStandardMeshShaderDeclaration declaration;declaration.name=name;
            const auto texture=properties.find("texture");
            // PatchShaderBuilder::endShader registers the shader but its
            // constructor takes only the builder reference. No texture load.
            if(!patch&&texture!=properties.end()&&texture->second.kind==Property::String&&!texture->second.text.empty())
                declaration.texture=texture->second.text;
            declarations->push_back(std::move(declaration));
        }
        shaders[name]=std::move(properties);
    }
    return shaders;
}
}
std::vector<std::string> originalStandardMeshTextureRequests(const std::string& text){
    std::vector<std::string> requests;
    for(auto& declaration:originalStandardMeshShaderDeclarations(text))
        if(!declaration.texture.empty())requests.push_back(std::move(declaration.texture));
    return requests;
}
std::vector<OriginalStandardMeshShaderDeclaration> originalStandardMeshShaderDeclarations(const std::string& text){
    std::vector<OriginalStandardMeshShaderDeclaration> declarations;parse(text,&declarations);return declarations;
}
std::string standardMeshMaterialPath(const Vfs& assets,const std::string& levelPrefix,const std::string& scriptPath){
    if(levelPrefix.empty())return scriptPath;
    const auto path=canonical(scriptPath),prefix=canonical(levelPrefix)+"/";
    const auto relative=path.rfind(prefix,0)==0?path.substr(prefix.size()):path;
    const std::string folder="standardmesh/";
    if(relative.rfind(folder,0)!=0)return scriptPath;
    const auto candidate=prefix+"openbf42/materials/"+relative.substr(folder.size());
    return assets.contains(candidate)?candidate:scriptPath;
}
void applyStandardMeshMaterialScript(Mesh& mesh,Vfs& assets,const LevelTexturePaths& paths,const std::string& script){
    const auto shaders=parse(script);
    for(auto& part:mesh.parts){
        const auto shader=shaders.find(canonical(part.material));part.texture.clear();part.normalMap.clear();part.glossMap.clear();
        part.worldSpaceNormal=false;part.normalMapXSign=1;
        if(shader==shaders.end()){
            // ShaderManager::load0x23100c returns DefaultShader for absent names.
            part.defaultShader=true;part.standardMaterial=false;part.transparent=false;part.depthWrite=true;part.lighting=false;part.twoSided=true;part.environmentMap=false;part.alphaTest=false;part.alphaTestRef=0;continue;
        }
        const auto& p=shader->second;part.defaultShader=false;part.standardMaterial=true;
        auto flag=[&](const std::string& name,bool fallback){const auto found=p.find(name);return found!=p.end()&&found->second.kind==Property::Boolean?found->second.boolean:fallback;};
        part.transparent=flag("transparent",false);part.lighting=flag("lighting",true);part.twoSided=flag("twosided",false);part.depthWrite=flag("depthwrite",true);
        part.environmentMap=flag("envmap",false);
        // Script names are canonicalized; original typed getters leave the
        // constructor defaults intact for a wrong-type/absent property.
        part.lightingSpecular=flag("lightingspecular",false);
        auto materialVector=[&](const char* key,simd::float3 fallback=simd::float3{1,1,1}){const auto value=p.find(key);return value!=p.end()&&value->second.kind==Property::Vector?value->second.vector:fallback;};
        const auto texturePath=[&](const char* key){
            const auto it=p.find(key);
            if(it==p.end()||it->second.kind!=Property::String||it->second.text.empty())return std::string{};
            const auto path=paths.resolve(assets,it->second.text);
            return assets.contains(path)?path:std::string{};
        };
        part.normalMap=texturePath("normalmap");
        if(!part.normalMap.empty()){
            const auto world=p.find("worldspacenormal");
            part.worldSpaceNormal=flag("worldspacenormal",false)||(world!=p.end()&&world->second.kind==Property::Number&&world->second.number==1.f);
            if(part.worldSpaceNormal){
                // BFV's object-space vertex shader negates the light's X,
                // then reflects it for reverse-mapped material groups.
                auto mirror=materialVector("worldspacenormalmirrorvector",simd::float3{0,0,0});
                part.normalMapXSign=mirror.x==1.f?1.f:-1.f;
            }else if(part.tangentFrame.empty())deriveTangentFrame(part);
        }
        if(flag("glossmapinalphadiffuse",false)){
            // The opaque BC3 colour view and gloss source have separate
            // alpha semantics. Gloss-only cockpit materials also use this.
            part.glossMap=texturePath(p.count("openbf42glossmap")?"openbf42glossmap":"texture");
        }
        part.materialDiffuse=materialVector("materialdiffuse");part.materialSpecular=materialVector("materialspecular");
        // BFV material constructor 0x730cdd..730d21 initializes ambient
        // and specular RGB to one, emissive and specular power to zero.
        const bool bfvNormal=p.count("normalmap")!=0;
        part.materialAmbient=materialVector("materialambient",bfvNormal?V3{1,1,1}:V3{0,0,0});
        part.selfIllum=materialVector("selfillum",simd::float3{0,0,0});
        const auto power=p.find("materialspecularpower");part.materialSpecularPower=power!=p.end()&&power->second.kind==Property::Number?power->second.number:(bfvNormal?0.f:20.f);
        part.alphaTest=true;part.alphaTestRef=0;
        if(const auto ref=p.find("alphatestref");ref!=p.end()&&ref->second.kind==Property::Number){
            const float scaled=ref->second.number*255.f;demand(std::isfinite(scaled)&&double(scaled)>=INT32_MIN&&double(scaled)<=INT32_MAX,"Shader alpha reference outside original integer conversion");
            const float rounded=float(int(scaled))+.5f;
            demand(double(rounded)>=INT32_MIN&&double(rounded)<=INT32_MAX,"Shader alpha reference outside second original integer conversion");
            // Mac SetRenderState case0x19ce8 converts the stored DWORD as unsigned,
            // divides by255, then glAlphaFunc clamps the effective reference.
            part.alphaTestRef=std::clamp(float(uint32_t(int(rounded)))/255.f,0.f,1.f);
        }
        if(const auto texture=p.find("texture");texture!=p.end()&&texture->second.kind==Property::String&&!texture->second.text.empty()){
            part.texture=paths.resolve(assets,texture->second.text);
            if(!assets.contains(part.texture)){
                const auto missing=part.texture;part.texture=paths.resolve(assets,"texture/defaulttexture");
                demand(assets.contains(part.texture),("Vehicle texture and original fallback missing: "+missing).c_str());
            }
        }
        // StandardMeshShaderBuilder::endShader0x329688 binds texture handle0
        // when the typed string property is absent; it does not load a default.
    }
}
}
