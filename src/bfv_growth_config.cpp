// SPDX-License-Identifier: GPL-3.0-or-later
#include "bfv_growth_config.hpp"
#include "binary.hpp"
#include <expat.h>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <exception>
#include <string_view>
#include <vector>
#include <memory>
#include <sstream>

namespace bf {
namespace {
using Attributes=std::map<std::string,std::string>;
// The game reads numbers as atof does: leading digits count and anything after them is ignored
// (Hue's minRadiusDistToOthers="0`", Flaming Dart's probability="0.2 "). No digits at all is refused.
float numberValue(const std::string& source) {
    char* end=nullptr;
    const float result=std::strtof(source.c_str(),&end);
    demand(end!=source.c_str()&&std::isfinite(result),"Invalid BFV growth number");
    return result;
}
std::string trimmed(const std::string& text) {
    const auto first=text.find_first_not_of(" \t\r\n");
    if(first==std::string::npos)return {};
    return text.substr(first,text.find_last_not_of(" \t\r\n")-first+1);
}
float numberOr(const Attributes& attrs,const std::string& key,float fallback) {
    auto it=attrs.find(canonical(key));
    return it==attrs.end()?fallback:numberValue(it->second);
}
void distribution(const Attributes& attrs,const char* key,float& lo,float& hi,bool& uniform,bool& sign) {
    auto it=attrs.find(canonical(key));
    if(it==attrs.end())return;
    // Fields are split as strtok does, so an empty field is skipped: Flaming Dart's "CRDUniform//.8/1.2/false".
    std::istringstream fields(it->second);
    std::vector<std::string> parts;
    for(std::string part;std::getline(fields,part,'/');)if(!trimmed(part).empty())parts.push_back(trimmed(part));
    demand(parts.size()>=4,"Incomplete BFV growth distribution");
    demand(parts.size()==4,"Trailing BFV growth distribution field");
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
// The game's reader takes any closing tag as closing the element that is open: Khe Sanh, Lang Vei and Cedar
// Falls close <wetDirt> with </juicyGrass>. Expat refuses that, so each closing tag is rewritten to name the
// open element. Everything else, comments, CDATA and quoted values included, is copied as it is; a closing
// tag with nothing open is left for the parser to refuse.
static std::string closeAsOpened(const char* data,size_t size) {
    std::string out;out.reserve(size);std::vector<std::string> open;size_t i=0;
    auto starts=[&](size_t at,const char* text){const size_t n=std::strlen(text);return at+n<=size&&std::memcmp(data+at,text,n)==0;};
    auto copyThrough=[&](const char* end){
        const std::string_view rest(data+i,size-i);const auto found=rest.find(end);
        const size_t stop=found==std::string_view::npos?size:i+found+std::strlen(end);
        out.append(data+i,stop-i);i=stop;
    };
    while(i<size){
        if(data[i]!='<'){out+=data[i++];continue;}
        if(starts(i,"<!--")){copyThrough("-->");continue;}
        if(starts(i,"<![CDATA[")){copyThrough("]]>");continue;}
        size_t j=i+1;char quote=0;
        for(;j<size;++j){const char c=data[j];if(quote){if(c==quote)quote=0;}else if(c=='"'||c=='\'')quote=c;else if(c=='>')break;}
        if(j>=size){out.append(data+i,size-i);break;} // unterminated: the parser reports it
        if(i+1<size&&data[i+1]=='/'&&!open.empty()){out+="</"+open.back()+">";open.pop_back();}
        else{
            if(i+1<size&&data[i+1]!='/'&&data[i+1]!='?'&&data[i+1]!='!'&&data[j-1]!='/'){
                size_t k=i+1;while(k<j&&!std::isspace(static_cast<unsigned char>(data[k]))&&data[k]!='/'&&data[k]!='>')++k;
                open.emplace_back(data+i+1,k-i-1);
            }
            out.append(data+i,j-i+1);
        }
        i=j+1;
    }
    return out;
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
    // Battlefield Vietnam's own reader accepts a byte-order mark and blank space before the declaration
    // (Operation Irving's overGrowth.wst starts with a space); expat does not, so skip them.
    size_t start=0;
    if(bytes.size()>=3&&bytes[0]==0xEF&&bytes[1]==0xBB&&bytes[2]==0xBF)start=3;
    while(start<bytes.size()&&(bytes[start]==' '||bytes[start]=='\t'||bytes[start]=='\r'||bytes[start]=='\n'))++start;
    const auto text=closeAsOpened(reinterpret_cast<const char*>(bytes.data()+start),bytes.size()-start);
    const auto status=XML_Parse(parser.get(),text.data(),int(text.size()),XML_TRUE);
    if(reader.failed)std::rethrow_exception(reader.failed);
    if(status!=XML_STATUS_OK)
        throw std::runtime_error("Invalid BFV "+layer+" XML at line "+std::to_string(XML_GetCurrentLineNumber(parser.get()))+
                                 ": "+XML_ErrorString(XML_GetErrorCode(parser.get())));
    demand(reader.found,"Missing BFV growth layer");
    return std::move(reader.config);
}
}
