// SPDX-License-Identifier: GPL-3.0-or-later
#include "bfv_growth_config.hpp"
#include "binary.hpp"
#include <expat.h>
#include <exception>
#include <memory>
#include <sstream>

namespace bf {
namespace {
using Attributes=std::map<std::string,std::string>;
float numberValue(const std::string& source) {
    size_t end=0;
    const float result=std::stof(source,&end);
    demand(end==source.size()&&std::isfinite(result),"Invalid BFV growth number");
    return result;
}
float numberOr(const Attributes& attrs,const std::string& key,float fallback) {
    auto it=attrs.find(canonical(key));
    return it==attrs.end()?fallback:numberValue(it->second);
}
void distribution(const Attributes& attrs,const char* key,float& lo,float& hi,bool& uniform,bool& sign) {
    auto it=attrs.find(canonical(key));
    if(it==attrs.end())return;
    std::istringstream fields(it->second);
    std::array<std::string,4> parts;
    for(auto& part:parts)
        demand(bool(std::getline(fields,part,'/'))&&!part.empty(),"Incomplete BFV growth distribution");
    demand(fields.eof(),"Trailing BFV growth distribution field");
    const auto name=canonical(parts[0]),signedValue=canonical(parts[3]);
    demand(name=="crduniform"||name=="crdnone","Unsupported BFV growth distribution");
    demand(signedValue=="true"||signedValue=="false","Invalid BFV growth distribution sign");
    lo=numberValue(parts[1]);hi=numberValue(parts[2]);
    uniform=name=="crduniform";sign=signedValue=="true";
}
struct WstReader {
    XML_Parser parser;
    const std::string& layer;
    BfvGrowthConfig config;
    std::vector<std::string> path;
    std::exception_ptr failed;
    bool found=false;
    void start(const char* name,const char** values) {
        demand(path.size()<40,"Excessive BFV growth XML nesting");
        path.emplace_back(name);
        if(path.size()<2||path[0]!="WRAPPER_TREE"||path[1]!=layer)return;
        Attributes attrs;
        // BFV looks up wrapper properties without case. Operation Irving's
        // underGrowth uses lowercase viewdistance while other maps use viewDistance.
        for(;*values;values+=2)attrs.insert_or_assign(canonical(values[0]),values[1]);
        if(path.size()==2) {
            demand(!found,"Repeated BFV growth layer");found=true;
            config.properties=std::move(attrs);
        }
        if(path.size()!=6||path[2]!="materials"||path[4]!="types")return;
        const auto& names=bfvGrowthMaterialNames;
        auto slot=std::find(names.begin(),names.end(),path[3]);
        if(slot==names.end())return;
        BfvGrowthType type;
        type.name=canonical(attrs.at("geometryname"));
        demand(!type.name.empty(),"Empty BFV growth geometry name");
        type.probability=numberOr(attrs,"probability",type.probability);
        type.normalScale=numberOr(attrs,"normalScale",type.normalScale);
        type.minRadiusDistToEquals=numberOr(attrs,"minRadiusDistToEquals",type.minRadiusDistToEquals);
        type.minRadiusDistToOthers=numberOr(attrs,"minRadiusDistToOthers",type.minRadiusDistToOthers);
        distribution(attrs,"scale",type.minScale,type.maxScale,type.uniformScale,type.signedScale);
        distribution(attrs,"rotation",type.minRotation,type.maxRotation,type.uniformRotation,type.signedRotation);
        config.materials[size_t(slot-names.begin())].push_back(std::move(type));
    }
};
}
float BfvGrowthConfig::number(const std::string& key,float fallback) const {
    return numberOr(properties,key,fallback);
}
std::string BfvGrowthConfig::materialMapPath(const std::string& level,const std::string& defaultStem) const {
    std::string result=level+"/growth/"+defaultStem;
    if(const auto it=properties.find("materialmapfilename");it!=properties.end()) {
        result=canonical(it->second);
        if(result.rfind("level/",0)==0)result=level+result.substr(5);
    }
    if(std::filesystem::path(result).extension().empty())result+=".raw";
    return result;
}
BfvGrowthConfig readBfvGrowthConfig(const Bytes& bytes,const std::string& layer) {
    demand(bytes.size()<=4*1024*1024,"Oversized BFV growth description");
    using Parser=std::unique_ptr<std::remove_pointer_t<XML_Parser>,decltype(&XML_ParserFree)>;
    Parser parser(XML_ParserCreate(nullptr),&XML_ParserFree);
    demand(bool(parser),"Cannot create BFV growth XML reader");
    WstReader reader{parser.get(),layer,{}, {},{},false};
    XML_SetUserData(parser.get(),&reader);
    XML_SetElementHandler(parser.get(),[](void* user,const char* name,const char** values){
        auto& r=*static_cast<WstReader*>(user);
        try { r.start(name,values); }
        catch(...) {r.failed=std::current_exception();XML_StopParser(r.parser,XML_FALSE);}
    },[](void* user,const char*) {
        auto& r=*static_cast<WstReader*>(user);
        if(!r.failed)r.path.pop_back();
    });
    XML_SetStartDoctypeDeclHandler(parser.get(),[](void* user,const char*,const char*,const char*,int) {
        XML_StopParser(static_cast<WstReader*>(user)->parser,XML_FALSE);
    });
    const auto status=XML_Parse(parser.get(),reinterpret_cast<const char*>(bytes.data()),int(bytes.size()),XML_TRUE);
    if(reader.failed)std::rethrow_exception(reader.failed);
    if(status!=XML_STATUS_OK)
        throw std::runtime_error("Invalid BFV "+layer+" XML at line "+std::to_string(XML_GetCurrentLineNumber(parser.get()))+
                                 ": "+XML_ErrorString(XML_GetErrorCode(parser.get())));
    demand(reader.found,"Missing BFV growth layer");
    return std::move(reader.config);
}
}
