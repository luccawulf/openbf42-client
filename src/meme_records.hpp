// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "binary.hpp"
namespace bf {
// Data::stringCopy writes through a 256-byte buffer for each picture part.
// Its last byte is a terminator, including when the source is longer.
inline void appendMenuPicturePart(std::string& output,const std::string& value){
    output.append(value,0,std::min<size_t>(255,value.find('\0')));
}
struct MemeRecords {
    struct Record {size_t at,size;uint16_t name,type;};
    const Bytes& b;std::vector<std::string> names;size_t payload=0;
    static bool hasClassDictionary(const Bytes& bytes){
        constexpr char version[]="MemeFile 2.0";
        constexpr size_t length=sizeof(version)-1;
        return bytes.size()>length&&bytes.front()==length&&std::equal(bytes.begin()+1,bytes.begin()+1+length,version);
    }
    explicit MemeRecords(const Bytes& bytes):b(bytes) {
        Reader r{b};for(;;){auto n=r.u8();if(!n)break;r.need(n);names.emplace_back(b.begin()+r.p,b.begin()+r.p+n);r.skip(n);}
        demand(!names.empty()&&names[0]=="MemeFile 2.0","Unsupported MemeFile menu format");payload=r.p;
    }
    // loadNew reads one dictionary class index, then the root class's fields.
    // Nested Object::load records additionally carry a length and binding.
    Record root() const {
        Reader input{b,payload};
        const auto type=input.u16();
        demand(type!=0&&type<names.size(),"Invalid Meme root class");
        return {payload,b.size()-payload,0,type};
    }
    Record record(size_t p) const {Reader r{b,p};Record n{p,r.u32(),r.u16(),r.u16()};demand(n.size>=8&&n.size<=b.size()-p&&n.name<names.size()&&n.type<names.size(),"Malformed Meme menu record");return n;}
    // A byte scan finds records by their header alone, and Battlefield Vietnam's larger menus hold byte runs that pass it.
    // A real node also starts with its next-node record (null or not) inside its own size (RefractorForge, Meme_Format.md).
    bool shaped(size_t p) const {
        if(p+8>b.size())return false;Reader r{b,p};const auto size=r.u32();const auto name=r.u16(),kind=r.u16();
        if(size<8||size>b.size()-p||name>=names.size()||kind>=names.size())return false;
        const auto& cls=names[kind];if(cls.size()<4||cls.compare(cls.size()-4,4,"Node")!=0)return true;
        if(size<16)return false;Reader q{b,p+8};const auto nextSize=q.u32();const auto nextName=q.u16(),nextKind=q.u16();
        return nextSize>=8&&nextSize<=size-8&&nextName<names.size()&&nextKind<names.size();
    }
    std::string type(const Record& n) const {if(!n.type)return {};const auto& s=names[n.type];const auto p=s.rfind("::");return p==std::string::npos?s:s.substr(p+2);}
    std::string binding(const Record& n) const {return n.name?names[n.name]:"";}
    size_t afterNext(const Record& n) const {
        Record next;
        try{next=record(n.at+8);}catch(const std::exception& e){throw std::runtime_error(std::string(e.what())+" (the next node of a "+type(n)+")");}
        demand(next.size<=n.size-8,"Menu next node escapes parent");return next.at+next.size;}
    std::string shortString(size_t& p) const {Reader r{b,p};auto n=r.u8();r.need(n);std::string s(b.begin()+r.p,b.begin()+r.p+n);r.skip(n);p=r.p;return s;}
};
}
