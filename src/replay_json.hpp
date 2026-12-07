// SPDX-License-Identifier: GPL-3.0-or-later
// A small JSON reader for the Replay Table: one record of a BattleView recording per line.
// Bad input returns false; it never throws and never reads past the text.
#pragma once
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bf::replay {
struct JsonValue {
    enum class Type {Null,Bool,Number,String,Array,Object};
    Type type=Type::Null;
    bool boolean=false;
    double number=0;
    std::string text;
    std::vector<JsonValue> items;
    std::vector<std::pair<std::string,JsonValue>> fields;

    const JsonValue* get(std::string_view key) const {
        if(type!=Type::Object)return nullptr;
        for(const auto& f:fields)if(f.first==key)return &f.second;
        return nullptr;
    }
    bool isNumber() const {return type==Type::Number;}
    // The field as a finite number, else fallback.
    double num(std::string_view key,double fallback=0) const {
        const auto* v=get(key);
        return v&&v->type==Type::Number&&std::isfinite(v->number)?v->number:fallback;
    }
    std::string str(std::string_view key) const {
        const auto* v=get(key);
        return v&&v->type==Type::String?v->text:std::string();
    }
};

namespace json_detail {
struct Reader {
    std::string_view s;size_t i=0;int depth=0;
    void space(){while(i<s.size()&&(s[i]==' '||s[i]=='\t'||s[i]=='\r'||s[i]=='\n'))++i;}
    bool literal(std::string_view word){
        if(s.substr(i,word.size())!=word)return false;
        i+=word.size();return true;
    }
    static void utf8(std::string& out,uint32_t c){
        if(c<0x80)out+=char(c);
        else if(c<0x800){out+=char(0xc0|(c>>6));out+=char(0x80|(c&0x3f));}
        else if(c<0x10000){out+=char(0xe0|(c>>12));out+=char(0x80|((c>>6)&0x3f));out+=char(0x80|(c&0x3f));}
        else{out+=char(0xf0|(c>>18));out+=char(0x80|((c>>12)&0x3f));out+=char(0x80|((c>>6)&0x3f));out+=char(0x80|(c&0x3f));}
    }
    bool hex4(uint32_t& c){
        if(i+4>s.size())return false;
        c=0;
        for(int k=0;k<4;++k){
            const char h=s[i++];c<<=4;
            if(h>='0'&&h<='9')c|=uint32_t(h-'0');
            else if(h>='a'&&h<='f')c|=uint32_t(h-'a'+10);
            else if(h>='A'&&h<='F')c|=uint32_t(h-'A'+10);
            else return false;
        }
        return true;
    }
    bool string(std::string& out){
        if(i>=s.size()||s[i]!='"')return false;
        ++i;
        while(i<s.size()){
            const char c=s[i++];
            if(c=='"')return true;
            if(c!='\\'){out+=c;continue;}
            if(i>=s.size())return false;
            const char e=s[i++];
            switch(e){
            case '"':out+='"';break;
            case '\\':out+='\\';break;
            case '/':out+='/';break;
            case 'b':out+='\b';break;
            case 'f':out+='\f';break;
            case 'n':out+='\n';break;
            case 'r':out+='\r';break;
            case 't':out+='\t';break;
            case 'u':{
                uint32_t code;if(!hex4(code))return false;
                if(code>=0xd800&&code<0xdc00&&i+6<=s.size()&&s[i]=='\\'&&s[i+1]=='u'){
                    const size_t back=i;i+=2;uint32_t low;
                    if(hex4(low)&&low>=0xdc00&&low<0xe000)code=0x10000+((code-0xd800)<<10)+(low-0xdc00);
                    else i=back;
                }
                utf8(out,code);break;
            }
            default:return false;
            }
        }
        return false;
    }
    bool number(double& out){
        const size_t start=i;
        while(i<s.size()&&(std::isdigit(static_cast<unsigned char>(s[i]))||s[i]=='-'||s[i]=='+'||s[i]=='.'||s[i]=='e'||s[i]=='E'))++i;
        const size_t length=i-start;
        if(length==0||length>63)return false;
        char buffer[64];
        for(size_t k=0;k<length;++k)buffer[k]=s[start+k];
        buffer[length]=0;
        char* end=nullptr;out=std::strtod(buffer,&end);
        return end==buffer+length;
    }
    bool value(JsonValue& v){
        if(++depth>64)return false;
        space();
        if(i>=s.size())return false;
        bool ok=false;
        const char c=s[i];
        if(c=='{'){
            v.type=JsonValue::Type::Object;++i;space();
            if(i<s.size()&&s[i]=='}'){++i;ok=true;}
            else while(true){
                space();std::string key;
                if(!string(key))break;
                space();
                if(i>=s.size()||s[i]!=':')break;
                ++i;
                JsonValue item;if(!value(item))break;
                v.fields.emplace_back(std::move(key),std::move(item));
                space();
                if(i<s.size()&&s[i]==','){++i;continue;}
                if(i<s.size()&&s[i]=='}'){++i;ok=true;}
                break;
            }
        }else if(c=='['){
            v.type=JsonValue::Type::Array;++i;space();
            if(i<s.size()&&s[i]==']'){++i;ok=true;}
            else while(true){
                JsonValue item;if(!value(item))break;
                v.items.push_back(std::move(item));
                space();
                if(i<s.size()&&s[i]==','){++i;continue;}
                if(i<s.size()&&s[i]==']'){++i;ok=true;}
                break;
            }
        }else if(c=='"'){v.type=JsonValue::Type::String;ok=string(v.text);}
        else if(literal("true")){v.type=JsonValue::Type::Bool;v.boolean=true;ok=true;}
        else if(literal("false")){v.type=JsonValue::Type::Bool;ok=true;}
        else if(literal("null")){ok=true;}
        else{v.type=JsonValue::Type::Number;ok=number(v.number);}
        --depth;return ok;
    }
};
}

// The whole text must be one JSON value (surrounding white space allowed).
inline bool parseJson(std::string_view text,JsonValue& out){
    json_detail::Reader r{text};
    out=JsonValue{};
    if(!r.value(out))return false;
    r.space();
    return r.i==text.size();
}
}
