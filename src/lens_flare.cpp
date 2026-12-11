// SPDX-License-Identifier: GPL-3.0-or-later
#include "lens_flare.hpp"
#include "level_textures.hpp"
#include "menu_font.hpp"
#include "original_console_float.hpp"
#include <cmath>
#include <sstream>
#include <set>
namespace bf {
namespace {
float number(const std::string& text){std::istringstream input(text);float result=0;demand(readOriginalConsoleFloat(input,result)&&std::isfinite(result),"LensFlare requires a finite float");return result;}
int integer(const std::string& text){std::istringstream input(text);int result=0;demand(bool(input>>result),"LensFlare requires an integer");return result;}
template<size_t N> std::array<float,N> components(const std::string& text){
    // ConsoleClass217/220 reuse the same temporary for each extraction. A
    // scalar followed by EOF therefore repeats its last successfully read value.
    std::istringstream input(text);float value=0;char separator=0;std::array<float,N> result{};
    demand(readOriginalConsoleFloat(input,value)&&std::isfinite(value),"LensFlare vector requires a defined first component");result[0]=value;
    for(size_t i=1;i<N;++i){input>>separator;if(input){float next=value;if(readOriginalConsoleFloat(input,next)){demand(std::isfinite(next),"Nonfinite LensFlare component");value=next;}}result[i]=value;}return result;
}
}
AiStartupCommandResult applyLensFlareProperty(LensFlareDefinition& active,const AiStartupCommand& command,
    const std::function<std::string(const std::string&)>& loadTexture){
    const auto name=canonical(command.name);const auto& a=command.args;
    if(name.rfind("objecttemplate.",0)!=0)return {AiStartupCommandStatus::Unsupported,{}};
    auto count=[&](size_t expected){demand(a.size()==expected,"Wrong LensFlare command argument count");};
    // These retained legacy statements have no registration/literal in the
    // inspected original engine. Their authored values are not flare settings.
    static const std::set<std::string> legacy={"setbackflarecount","setvisibilityangledeg","setflaresrcblend","setflaredestblend","setflarescale","setflaredistfadescale","setcoronasrcblend","setcoronadestblend","setcoronascale","setflarefadeall","setcoronafadeall"};
    const auto property=name.substr(15);
    if(legacy.count(property))throw OriginalConsoleError("Unknown object or method!");
    if(property=="setlensflarecount"||property=="setcoronacount"){
        count(1);const auto n=integer(a[0]);demand(n>=0&&n<=4096,"Native LensFlare allocation bound");
        if(property=="setlensflarecount"){if(!active.flareCount)active.flareCount=n;}
        else if(active.coronaCount<=0)active.coronaCount=n;
        return {AiStartupCommandStatus::Applied,{}};
    }
    if(property=="initlensflares"){
        count(0);if(active.flareCount||active.coronaCount){
            demand(active.parts.size()+size_t(active.flareCount+active.coronaCount)<=8192,"Native LensFlare repeated allocation bound");
            active.scaleDistance=15;
            for(int i=0;i<active.flareCount+active.coronaCount;++i){LensFlarePart part;part.authoredTexture="flare"+std::to_string(i);part.corona=i>=active.flareCount;active.parts.push_back(std::move(part));}}
        return {AiStartupCommandStatus::Applied,{}};
    }
    if(property=="flarescaledistance"||property=="setflarescaledistance"){count(1);active.scaleDistance=number(a[0]);return {AiStartupCommandStatus::Applied,{}};}
    if(property=="getnumflares"||property=="getnumcoronas"){count(0);return {AiStartupCommandStatus::Applied,{}};}
    const bool corona=property.rfind("setcorona",0)==0,flare=property.rfind("setflare",0)==0;
    if(!corona&&!flare)return {AiStartupCommandStatus::Unsupported,"Unrecovered LensFlare property: "+command.name};
    const auto field=property.substr(corona?9:8);count(2);const auto index=integer(a[1]);
    if(index<0||index>=(corona?active.coronaCount:active.flareCount))return {AiStartupCommandStatus::Applied,{}};
    const size_t at=size_t(index+(corona?active.flareCount:0));
    // setFlareTexture has an additional original vector-size check; other
    // setters require an initialized authored part (invalid original access
    // becomes a native diagnostic rather than undefined host memory).
    if(field=="texture"&&!corona&&at>=active.parts.size())return {AiStartupCommandStatus::Applied,{}};
    demand(at<active.parts.size(),"LensFlare part setter precedes initLensFlares");auto& part=active.parts[at];
    if(field=="texture"){
        const auto authored=canonical(a[0]);if(canonical(part.authoredTexture)!=authored){demand(bool(loadTexture),"LensFlare texture loader missing");part.texture=loadTexture("texture/"+authored);part.authoredTexture=a[0];}
    }else if(field=="size"||field=="size2"){auto v=components<2>(a[0]);auto& size=field=="size"?part.size:part.size2;size={v[0],v[1]};}
    else if(field=="color"||field=="color2"){auto v=components<4>(a[0]);auto& color=field=="color"?part.color:part.color2;color={v[0],v[1],v[2],v[3]};}
    else if(field=="rot")part.rotation=number(a[0]);
    else if(field=="fadeanglefactor")part.fadeAngleFactor=number(a[0]);
    else return {AiStartupCommandStatus::Unsupported,"Unrecovered LensFlare property: "+command.name};
    return {AiStartupCommandStatus::Applied,{}};
}
LensFlareScene readLensFlareScene(const AiStartupConsole::Reader& read,const std::string& entry,
    const std::function<std::string(const std::string&)>& loadTexture,const SkyCommandObserver& observe){
    LensFlareScene result;std::map<std::string,std::shared_ptr<LensFlareDefinition>> definitions;
    std::shared_ptr<LensFlareDefinition> active;std::optional<size_t> object;
    AiStartupConsole console(read,[&](const AiStartupCommand& command)->AiStartupCommandResult{
        const auto name=canonical(command.name);const auto& a=command.args;
        if(observe)observe(command,active.get());
        auto count=[&](size_t expected){demand(a.size()==expected,"Wrong LensFlare command argument count");};
        if(name=="objecttemplate.create"){
            count(2);active.reset();if(canonical(a[0])=="lensflare"){
                const auto key=canonical(a[1]);if(!definitions.count(key)){active=std::make_shared<LensFlareDefinition>();active->name=a[1];definitions[key]=active;}}
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(name=="objecttemplate.active"||name=="objecttemplate.activetemplate"){
            count(1);const auto it=definitions.find(canonical(a[0]));active=it==definitions.end()?nullptr:it->second;return {AiStartupCommandStatus::Applied,{}};
        }
        if(name=="object.create"){
            object.reset();if(!a.empty()){auto it=definitions.find(canonical(a[0]));if(it!=definitions.end()){object=result.instances.size();result.instances.push_back({it->second,{},{0,0,0}});}}
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(name=="object.name"&&object){count(1);result.instances[*object].name=a[0];return {AiStartupCommandStatus::Applied,{}};}
        if((name=="object.absoluteposition"||name=="object.position")&&object){count(1);auto v=components<3>(a[0]);result.instances[*object].position={v[0],v[1],v[2]};return {AiStartupCommandStatus::Applied,{}};}
        if(name=="sky.setsun"){
            count(1);if(result.sunName.empty())for(const auto& value:result.instances)if(canonical(value.name)==canonical(a[0])){result.sunName=value.name;break;}
            return {AiStartupCommandStatus::Applied,{}};
        }
        if(name=="sky.sunlightdirectionvec"){count(1);auto v=components<3>(a[0]);result.sunDirection={v[0],v[1],v[2]};return {AiStartupCommandStatus::Applied,{}};}
        if(name.rfind("objecttemplate.",0)!=0||!active)return {AiStartupCommandStatus::Applied,{}};
        return applyLensFlareProperty(*active,command,loadTexture);
    });
    console.relativePaths=true;
    console.projectCommand=[&](const std::string& name){return (observe&&(name=="sky.addcloud"||name.rfind("cloud.",0)==0))||name.rfind("objecttemplate.",0)==0||name=="object.create"||name=="object.name"||name=="object.position"||name=="object.absoluteposition"||name=="sky.setsun"||name=="sky.sunlightdirectionvec";};
    console.run({entry});result.diagnostics=std::move(console.diagnostics);return result;
}
LensFlareScene LensFlareScene::load(Vfs& assets,const std::string& prefix){
    std::map<std::string,Image> images;std::vector<LensFlareTextureRequest> requests;const LevelTexturePaths paths(assets,prefix);
    auto result=readLensFlareScene([&](const std::string& requested)->std::optional<std::string>{const auto path=resolveLevelFile(assets,prefix,requested);if(assets.contains(path))return assets.text(path);return {};},
        canonical(prefix)+"/init.con",[&](const std::string& requested){
            const bool missing=!assets.contains(paths.resolve(assets,requested));
            const auto path=paths.resolveWithFallback(assets,requested);
            requests.push_back({requested,path,missing});
            if(!images.count(path)){auto bytes=assets.read(path);images[path]=std::filesystem::path(path).extension()==".tga"?decodeMenuTGA(bytes):decodeDDS(bytes);}return path;
        });
    result.textures=std::move(images);result.textureRequests=std::move(requests);return result;
}
}
