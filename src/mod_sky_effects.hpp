// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "lens_flare.hpp"
#include "sun_flare.hpp"
#include "environment.hpp"
#include "menu_font.hpp"
#include <algorithm>
#include <cmath>
#include "mod_extension.hpp"
#include <sstream>

namespace bf {
// A local mod supplies its own display art. Read inert map settings only for
// this opt-in presentation, outside original object construction and checksums.
struct ModSkyEffects {
    struct Cloud {std::string name;float height=0,tiling=0;V2 speed={0,0};};
    struct Element {V2 size;simd::float4 color;float position;unsigned cell;};
    Cloud cloud;
    std::string cloudImage,flareImage;
    float viewDistanceScale=1;
    WorldFog displayFog(WorldFog fog) const {
        fog.viewDistance*=viewDistanceScale;fog.start*=viewDistanceScale;fog.end*=viewDistanceScale;
        return fog;
    }
    float opacity=0,intensity=0;
    std::optional<V2> cloudAltitude; // World-space base and top in metres.
    unsigned columns=1,rows=1;
    bool alignToSky=false;
    V3 sun={0,0,0};
    std::vector<Element> elements;

    // A painted sky can place the visible solar disc several degrees away
    // from the lighting vector. Find its bright core near that authored
    // direction, once at load time, using the same UVs and sky orientation.
    void alignSunToSky(Vfs& assets,const SkyAppearance& sky){
        if(!alignToSky||flareImage.empty())return;
        const M4 world=transform(V3{0,sky.heightOffset,0},V3{sky.rotationDegrees,0,0});
        V3 weighted={0,0,0};float total=0,darkest=255;
        for(const auto& part:sky.mesh.parts){
            std::optional<Image> image;
            for(size_t i=0;i+2<part.indices.size();i+=3){
                const auto& a=part.vertices.at(part.indices[i]);
                const auto& b=part.vertices.at(part.indices[i+1]);
                const auto& c=part.vertices.at(part.indices[i+2]);
                const V3 pa=simd_mul(world,simd_make_float4(a.position,1.f)).xyz;
                const V3 pb=simd_mul(world,simd_make_float4(b.position,1.f)).xyz;
                const V3 pc=simd_mul(world,simd_make_float4(c.position,1.f)).xyz;
                const V3 normal=simd_cross(pb-pa,pc-pa);
                constexpr int divisions=96;
                for(int j=0;j<divisions;++j)for(int k=0;k<divisions-j;++k){
                    const float u=(j+1.f/3)/divisions,v=(k+1.f/3)/divisions;
                    const V3 point=pa+u*(pb-pa)+v*(pc-pa);
                    const float radius2=simd_length_squared(point);if(radius2<1e-8f)continue;
                    const V3 ray=point/std::sqrt(radius2);
                    if(simd_dot(ray,sun)<.9703f)continue; // 14-degree cone around the map's light
                    if(!image){
                        auto bytes=assets.read(part.texture);
                        image=std::filesystem::path(part.texture).extension()==".tga"?decodeMenuTGA(bytes):decodeDDS(bytes);
                    }
                    auto uv=a.uv+u*(b.uv-a.uv)+v*(c.uv-a.uv);
                    uv=simd_clamp(uv,V2{0,0},V2{1,1});
                    const auto x=unsigned(uv.x*(image->width-1)),y=unsigned(uv.y*(image->height-1));
                    const auto* rgb=image->rgba.data()+4*(y*image->width+x);
                    const float light=std::min({rgb[0],rgb[1],rgb[2]});
                    darkest=std::min(darkest,light);
                    if(light<=245)continue;
                    const float w=(light-245)*(light-245)*std::abs(simd_dot(normal,ray))/radius2;
                    weighted+=w*ray;total+=w;
                }
            }
        }
        if(total>0&&darkest<225)sun=simd_normalize(weighted);
    }

    // Every map without a mod's own (0.15.0): its sun LensFlare drawn with the client's picture of the
    // parts (sun_flare.hpp), or the standard flare where it has none; on the painted sun.
    static ModSkyEffects standard(Vfs& assets,const std::string& prefix){
        ModSkyEffects out;std::map<std::pair<std::string,int>,float> scales;
        auto observe=[&](const AiStartupCommand& c,const LensFlareDefinition* tmpl){
            const auto& a=c.args;
            if(!tmpl||canonical(c.name)!="objecttemplate.setflarescale"||a.size()!=2)return;
            std::istringstream index(a[1]),value(a[0]);int i;float v;
            if(index>>i&&index.eof()&&i>=0&&i<tmpl->flareCount&&value>>v&&value.eof()&&std::isfinite(v))scales[{tmpl->name,i}]=v;
        };
        std::vector<FlarePart> parts;
        try{
            const auto scene=readLensFlareScene([&](const std::string& requested)->std::optional<std::string>{
                const auto path=resolveLevelFile(assets,prefix,requested);
                if(assets.contains(path))return assets.text(path);
                return {};
            },canonical(prefix)+"/init.con",[](const std::string& name){return name;},observe);
            if(simd_length_squared(scene.sunDirection)>0)out.sun=simd_normalize(scene.sunDirection);
            for(const auto& sun:scene.instances){
                if(scene.sunName.empty()||canonical(sun.name)!=canonical(scene.sunName))continue;
                const auto& d=*sun.definition;
                for(size_t i=0;i<d.parts.size();++i){
                    const auto& p=d.parts[i];const auto s=scales.find({d.name,int(i)});
                    parts.push_back({p.authoredTexture,p.corona,p.size,p.color,s==scales.end()?1.f:s->second,s!=scales.end()});
                }
                break;
            }
        }catch(const std::exception&){parts.clear();} // a sky this can't read: the standard flare, if there is a sun
        for(const auto& e:sunFlareElements(parts))out.elements.push_back({e.size,e.color,e.position,e.cell});
        out.flareImage="openbf42:sun-flare";out.columns=4;out.rows=2;out.intensity=1;out.alignToSky=true;
        if(out.sun.y<=0)out.flareImage.clear();
        return out;
    }
    static ModSkyEffects load(Vfs& assets,const std::string& prefix,const std::vector<ModExtensionEvent>& commands){
        ModSkyEffects out;
        if(commands.empty())return out;
        std::map<std::string,unsigned> sprites;
        std::string cloudName;
        for(const auto& cmd:commands){
            auto str=[&](const char* name){auto it=cmd.strings.find(name);return it!=cmd.strings.end()?it->second:std::string{};};
            auto num=[&](const char* name,double defaultValue){auto it=cmd.numbers.find(name);return it==cmd.numbers.end()?defaultValue:it->second;};
            const auto op=str("op");
            if(op=="viewDistance"){
                out.viewDistanceScale=float(std::clamp(num("scale",1),.25,4.));
            }else if(op=="cloudLayer"){
                cloudName=canonical(str("name"));out.cloudImage=str("image");out.opacity=std::clamp(num("opacity",1),0.,1.);
                const double base=num("baseHeight",-1),top=num("topHeight",-1);
                out.cloudAltitude.reset();
                if(base>=0&&top>base&&top<=100000)out.cloudAltitude=V2{float(base),float(top)};
            }else if(op=="sunFlare"){
                out.alignToSky=num("alignToSky",0)==1;out.flareImage=str("image");out.intensity=std::clamp(num("intensity",1),0.,1.);
                out.columns=unsigned(std::clamp(num("columns",1),1.,16.));out.rows=unsigned(std::clamp(num("rows",1),1.,16.));
            }else if(op=="flareSprite"){
                const double cell=num("cell",-1);
                if(cell>=0&&cell<256&&cell==std::floor(cell))sprites[canonical(str("texture"))]=unsigned(cell);
            }
        }
        if(out.cloudImage.empty()&&out.flareImage.empty())return out;
        std::vector<Cloud> layers;
        std::map<std::pair<std::string,int>,float> scales;
        auto readFloat=[](const std::string& word,float& value){
            std::istringstream in(word);float parsed;
            if(in>>parsed&&in.eof()&&std::isfinite(parsed))value=parsed;
        };
        auto observe=[&](const AiStartupCommand& c,const LensFlareDefinition* tmpl){
            const auto key=canonical(c.name);const auto& a=c.args;
            if(key=="sky.addcloud"){layers.emplace_back();return;}
            if(!layers.empty()){
                auto& layer=layers.back();
                if(key=="cloud.setname"&&a.size()==1)layer.name=canonical(a[0]);
                if(key=="cloud.setheight"&&a.size()==1)readFloat(a[0],layer.height);
                if(key=="cloud.settexscale"&&a.size()==1)readFloat(a[0],layer.tiling);
                if(key=="cloud.setspeed"&&a.size()==2){
                    float x=0,y=0;readFloat(a[0],x);readFloat(a[1],y);layer.speed={x,y};
                }
            }
            if(tmpl&&key=="objecttemplate.setflarescale"&&a.size()==2){
                std::istringstream index(a[1]);int i;
                if(index>>i&&index.eof()&&i>=0&&i<tmpl->flareCount)
                    readFloat(a[0],scales[{tmpl->name,i}]);
            }
        };
        const auto scene=readLensFlareScene([&](const std::string& requested)->std::optional<std::string>{
            const auto path=resolveLevelFile(assets,prefix,requested);
            if(assets.contains(path))return assets.text(path);
            return {};
        },canonical(prefix)+"/init.con",[](const std::string& name){return name;},observe);
        for(const auto& layer:layers)if(layer.name==cloudName){out.cloud=layer;break;}
        if(out.cloud.height<=0||out.cloud.tiling<=0)out.cloudImage.clear();
        if(simd_length_squared(scene.sunDirection)>0)out.sun=simd_normalize(scene.sunDirection);
        for(const auto& sun:scene.instances){
            if(scene.sunName.empty()||canonical(sun.name)!=canonical(scene.sunName))continue;
            const auto& definition=*sun.definition;
            for(size_t i=0;i<definition.parts.size();++i){
                const auto& part=definition.parts[i];
                const auto tile=sprites.find(canonical(part.authoredTexture));
                if(tile==sprites.end()||tile->second>=out.columns*out.rows||part.size.x<=0||part.size.y<=0)continue;
                auto scale=scales.find({definition.name,int(i)});
                out.elements.push_back({part.size,part.color/255.f,
                    part.corona||scale==scales.end()?1.f:scale->second,tile->second});
            }
            break;
        }
        if(out.elements.empty()||out.sun.y<=0)out.flareImage.clear();
        return out;
    }
};
}
