// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_navigation.hpp"
#include "binary.hpp"
#include <algorithm>

namespace bf { namespace {
uint32_t power(uint32_t n) {demand(n<31,"AI map shift outside native range");return 1u<<n;}
// A level whose cells are larger than its world holds none of them. XPack2's
// Hellendoorn ships one (boats, level 5), with -1 for both header counts. The
// original reader's loop bound (1<<xCells)<<zCells (1942 server 0x85f8822) is
// then never positive: it reads no reference and returns success.
bool empty(const AiCellMapLayout& p) {return p.cellBits>p.worldXBits||p.cellBits>p.worldZBits;}
uint32_t cellTableSize(const AiCellMapLayout& p) {return empty(p)?0:power(p.worldXBits+p.worldZBits-2*p.cellBits);}
void validate(const AiCellMapLayout& p) {
    demand(p.logPixelBits<=5 && p.level<=p.cellBits,"Invalid AI CellMap layout");
    demand(p.worldXBits<=20 && p.worldZBits<=20,"AI map dimensions exceed native allocation limit");
    demand(empty(p)||p.worldXBits+p.worldZBits-2*p.cellBits<=24,"AI cell table exceeds native allocation limit");
    demand(p.logPixelBits+2*(p.cellBits-p.level)<=29,"AI cell storage exceeds native allocation limit");
}
std::string directory(const std::string& p) {return p.empty()||p.back()=='/'?p:p+'/';}
}
AiCellMapLayout AiCellMapLayout::local(uint32_t l,uint32_t x,uint32_t z) {
    demand(l<=24,"AI local level out of range");return {l,0,l+6,x,z};
}
AiCellMapLayout AiCellMapLayout::strategicInfo(uint32_t l,uint32_t x,uint32_t z) {
    demand(l<6,"AI strategic vehicle level out of range");return {l+1,1,6,x,z};
}
AiCellMap AiCellMap::constructed(const AiCellMapLayout& p){
    validate(p);AiCellMap out;out.layout_=p;
    // CellMap ctor0x64d034 registers all-zero and all-one special cells, then
    // assigns every cell reference to the former (0x64d13c..0x64d1ac).
    const size_t words=power(std::max(1,int(p.logPixelBits+2*(p.cellBits-p.level))-5));
    out.cells_={std::vector<uint32_t>(words,0),std::vector<uint32_t>(words,UINT32_MAX)};
    out.references_.assign(cellTableSize(p),0);return out;
}
AiCellMap AiCellMap::decode(const Bytes& bytes,const AiCellMapLayout& p) {
    validate(p);Reader r{bytes};AiCellMap out;out.layout_=p;
    const auto xCells=p.worldXBits-p.cellBits,zCells=p.worldZBits-p.cellBits;
    const std::array<uint32_t,5> expected{xCells,zCells,p.cellBits,p.level,p.logPixelBits};
    for(auto v:expected)demand(r.u32()==v,"AI CellMap header disagrees with authored layout");
    const uint32_t wordBits=std::max(1,int(p.logPixelBits+2*(p.cellBits-p.level))-5);
    const size_t words=power(wordBits),count=cellTableSize(p);
    const uint32_t special=r.u32();
    demand(special<=(bytes.size()-r.p)/4,"Truncated AI special cell table");
    for(uint32_t i=0;i<special;++i) {
        const uint32_t value=r.u32();
        // addSpecialCell checks pointer identity, not value equality. Retain
        // repeated values as distinct entries because file indices address them.
        demand(out.cells_.size()<(1u<<26)/words,"AI decoded cells exceed native allocation limit");
        out.cells_.emplace_back(words,value);
    }
    const size_t specialCount=out.cells_.size();
    demand(count<=(bytes.size()-r.p)/4,"Truncated AI cell reference table");
    out.references_.reserve(count);
    for(size_t i=0;i<count;++i) {
        const uint32_t reference=r.u32();
        if(reference&0x80000000u) {
            demand(out.cells_.size()<(1u<<26)/words,"AI decoded cells exceed native allocation limit");
            r.need(words*4);out.references_.push_back(uint32_t(out.cells_.size()));
            auto& cell=out.cells_.emplace_back();cell.reserve(words);
            for(size_t j=0;j<words;++j)cell.push_back(r.u32());
        } else {
            demand(reference<specialCount,"AI CellMap invalid special cell index");
            out.references_.push_back(reference);
        }
    }
    // Original closes at this point; trailing bytes are likewise ignored.
    return out;
}
AiCellMap AiCellMap::load(Vfs& v,const std::string& path,const AiCellMapLayout& p) {
    try{return decode(v.read(path),p);}catch(const std::exception& e){throw std::runtime_error(path+": "+e.what());}
}
uint32_t AiCellMap::pixel(uint32_t x,uint32_t z) const {
    const auto& p=layout_;validate(p);
    demand(x<power(p.worldXBits)&&z<power(p.worldZBits),"AI map query outside bounds");
    if(empty(p))return 1; // Blocked. The original would read past its empty table.
    const uint32_t mask=power(p.cellBits)-1;
    const uint32_t localX=(x&mask)>>p.level,localZ=(z&mask)>>p.level;
    const uint32_t linear=localX+(localZ<<(p.cellBits-p.level));
    // Retail getPixel shifts the Z cell by worldZBits-cellBits (not X).
    // Preserve that instruction even though the shipped Wake maps are square.
    const size_t index=((z>>p.cellBits)<<(p.worldZBits-p.cellBits))+(x>>p.cellBits);
    demand(index<references_.size(),"AI map rectangular stride outside cell table");
    const auto& cell=cells_.at(references_[index]);
    const uint32_t bits=power(p.logPixelBits),word=linear>>(5-p.logPixelBits);
    const uint32_t shift=(linear&((1u<<(5-p.logPixelBits))-1))*bits;
    demand(word<cell.size(),"AI map pixel outside packed cell");
    const uint32_t valueMask=bits==32?0xffffffffu:(1u<<bits)-1;
    return (cell[word]>>shift)&valueMask;
}
AiStrategicMap AiStrategicMap::constructed(uint32_t l,uint32_t x,uint32_t z){
    demand(x>=6&&z>=6&&x<=20&&z<=20,"Invalid AI strategic map dimensions");
    AiStrategicMap out;out.xBits_=x-6;out.zBits_=z-6;
    // StrategicCell ctor0x8db580 clears all interpreted packed fields. Padding
    // is not consulted. A missing .raw file returns false without altering it.
    out.cells_.resize(size_t(out.width())*out.height());
    out.info_=AiCellMap::constructed(AiCellMapLayout::strategicInfo(l,x,z));return out;
}
AiStrategicMap AiStrategicMap::decode(const Bytes& bytes,const Bytes& info,uint32_t l,uint32_t x,uint32_t z) {
    demand(x>=6&&z>=6&&x<=20&&z<=20,"Invalid AI strategic map dimensions");
    Reader r{bytes};AiStrategicMap out;out.xBits_=x-6;out.zBits_=z-6;
    demand(r.u32()==out.width()&&r.u32()==out.height(),"AI strategic map header disagrees with authored layout");
    const size_t count=size_t(out.width())*out.height();r.need(count*16);out.cells_.reserve(count);
    for(size_t i=0;i<count;++i) {
        AiStrategicCell c;c.word=r.u32();for(auto& b:c.packed)b=r.u8();out.cells_.push_back(c);
    }
    out.info_=AiCellMap::decode(info,AiCellMapLayout::strategicInfo(l,x,z));return out;
}
AiStrategicMap AiStrategicMap::load(Vfs& v,const std::string& prefix,const std::string& name,uint32_t l,uint32_t x,uint32_t z) {
    auto file=directory(prefix)+name;
    try{auto cells=v.read(file+".raw");auto info=v.read(file+"Info.raw");return decode(cells,info,l,x,z);}
    catch(const std::exception& e){throw std::runtime_error(file+": "+e.what());}
}
const AiStrategicCell& AiStrategicMap::cell(uint32_t x,uint32_t z) const {
    demand(x<(width()<<6)&&z<(height()<<6),"AI strategic query outside bounds");
    return cells_.at(((z>>6)<<xBits_)+(x>>6));
}
unsigned AiStrategicMap::positionCount(uint32_t x,uint32_t z,bool* flag) const {
    const auto& c=cell(x,z);if(flag)*flag=(c.packed[0]&0x40)!=0;
    const unsigned b=c.packed[8];return ((b>>4)&1)+((b>>5)&1)+((b>>6)&1)+(b>>7);
}
AiMapPosition AiStrategicMap::position(uint32_t x,uint32_t z,unsigned index) const {
    demand(index<4,"AI strategic position index outside packed record");
    const auto& c=cell(x,z);return {(x&~63u)+(c.packed[index*2]&63u),index,(z&~63u)+(c.packed[index*2+1]&63u)};
}
const AiCellMap& AiLocalMap::level(uint32_t l) const {
    demand(l>=definition.firstLevel&&l<=definition.lastLevel,"AI local map level not loaded");
    return levels.at(l-definition.firstLevel);
}
AiNavigationMaps AiNavigationMaps::load(Vfs& v,const std::string& prefix,uint32_t x,uint32_t z,
    const std::vector<AiLocalMapDefinition>& maps,const std::vector<AiSearchTypeDefinition>& types,
    std::string* missingStrategicFile) {
    const auto path=directory(prefix)+"Pathfinding/";AiNavigationMaps out;
    if(missingStrategicFile)missingStrategicFile->clear();
    // AIPathfinding::loadMaps short-circuits: every local map in registration
    // order, then every unique search type in registration order.
    for(const auto& d:maps) {
        demand(d.firstLevel<=d.lastLevel&&d.lastLevel<25,"Invalid AI map level interval");
        AiLocalMap m;m.definition=d;
        for(uint32_t l=d.firstLevel;l<=d.lastLevel;++l)
            m.levels.push_back(AiCellMap::load(v,path+d.name+"Level"+std::to_string(l)+"Map.raw",AiCellMapLayout::local(l,x,z)));
        out.local.push_back(std::move(m));
    }
    for(const auto& t:types) {
        demand(t.map<out.local.size()&&t.level>=maps[t.map].firstLevel,"AI search type references unadmitted map level");
        out.strategic.push_back(AiStrategicMap::constructed(t.level,x,z));
    }
    for(size_t i=0;i<types.size();++i){
        const auto& t=types[i];const auto file=path+t.name+".raw";
        // AIPathfinding::loadMaps leaves earlier loads and constructed later
        // maps intact when file open fails. It does not disable the local maps.
        // Malformed/partially read files still fail explicitly in this port.
        if(missingStrategicFile&&!v.contains(file)){
            *missingStrategicFile="Asset not found: "+file;break;
        }
        out.strategic[i]=AiStrategicMap::load(v,path,t.name,t.level,x,z);
    }
    return out;
}
}
