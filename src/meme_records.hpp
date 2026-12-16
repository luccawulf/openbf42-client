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
    std::string type(const Record& n) const {if(!n.type)return {};const auto& s=names[n.type];const auto p=s.rfind("::");return p==std::string::npos?s:s.substr(p+2);}
    std::string binding(const Record& n) const {return n.name?names[n.name]:"";}
    size_t afterNext(const Record& n) const {const auto next=record(n.at+8);demand(next.size<=n.size-8,"Menu next node escapes parent");return next.at+next.size;}
    struct LocaleButton {
        size_t press,selected,offset,file,directory;
        float start,over,width,height;
    };
    LocaleButton localeButton(const Record& node)const{
        size_t p=afterNext(node);
        (void)shortString(p);(void)shortString(p);
        LocaleButton out{};out.press=p;
        Reader fields{b,p+record(p).size,node.at+node.size};
        out.start=fields.f32();out.over=fields.f32();out.width=fields.f32();out.height=fields.f32();
        out.selected=fields.p;out.offset=out.selected+record(out.selected).size;
        out.file=out.offset+record(out.offset).size;out.directory=out.file+record(out.file).size;
        demand(out.directory+record(out.directory).size==node.at+node.size,"Invalid BFV localized button");
        return out;
    }
    std::string shortString(size_t& p) const {Reader r{b,p};auto n=r.u8();r.need(n);std::string s(b.begin()+r.p,b.begin()+r.p+n);r.skip(n);p=r.p;return s;}
};
}
