// SPDX-License-Identifier: GPL-3.0-or-later
#include "retail_ai_curves.hpp"
#include <CommonCrypto/CommonDigest.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace bf {
namespace {
namespace fs=std::filesystem;
using Byte=unsigned char;
constexpr size_t wordCount=101*3+21+9;
using Words=std::array<uint32_t,wordCount>;

uint32_t word(const Byte* p,bool big){
    if(big)return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];
    return uint32_t(p[3])<<24|uint32_t(p[2])<<16|uint32_t(p[1])<<8|p[0];
}
bool readAt(std::ifstream& in,uint32_t offset,Byte* out,size_t size){
    in.clear();in.seekg(offset);
    return bool(in.read(reinterpret_cast<char*>(out),std::streamsize(size)));
}
bool readWords(std::ifstream& in,uint32_t offset,size_t count,bool big,uint32_t* out){
    std::array<Byte,404> data;
    if(count>data.size()/4||!readAt(in,offset,data.data(),count*4))return false;
    for(size_t i=0;i<count;++i)out[i]=word(data.data()+4*i,big);
    return true;
}

// Retail PowerPC initializers reuse several constants from elsewhere in the image.
bool macWords(std::ifstream& in,Words& out){
    struct Span{uint32_t offset;unsigned start,count;};
    static constexpr Span spans[]={
        {0x8eeebc,0,1},{0x8efcc0,1,49},{0x8eeeb0,50,1},{0x8efd84,51,49},{0x8eeea8,100,1},
        {0x8eeebc,101,1},{0x8efb38,102,9},{0x8ef98c,111,1},{0x8efb5c,112,89},{0x8eeea8,201,1},
        {0x8eeebc,202,1},{0x8ef9ac,203,99},{0x8eeea8,302,1},
        {0x8faa7c,303,21},{0x8faad0,324,9}
    };
    for(const auto& span:spans)
        if(!readWords(in,span.offset,span.count,true,out.data()+span.start))return false;
    return true;
}

// Each x86 initializer stores 101 float immediates. Check every destination
// displacement before reading the word. Windows reloads the table register
// between stores and can clean up the allocation argument mid-initializer.
bool x86Curve(std::ifstream& in,uint32_t offset,uint32_t* out){
    std::array<Byte,1536> b;
    if(!readAt(in,offset,b.data(),b.size()))return false;
    size_t p=0;
    for(unsigned i=0;i<101;++i){
        if(p+24>b.size())return false;
        if(b[p]==0xa1)p+=5;
        else if(b[p]==0x8b&&(b[p+1]==0x0d||b[p+1]==0x15))p+=6;
        if(b[p]==0x83&&b[p+1]==0xc4&&b[p+2]==4)p+=3;
        if(b[p++]!=0xc7)return false;
        const unsigned modrm=b[p++],mode=modrm>>6;
        if((modrm&0x38)!=0||(modrm&7)>2||mode==3)return false;
        uint32_t displacement=0;
        if(mode==1)displacement=b[p++];
        else if(mode==2){displacement=word(b.data()+p,false);p+=4;}
        if(displacement!=4*i)return false;
        out[i]=word(b.data()+p,false);p+=4;
    }
    return true;
}

bool verified(const Words& values){
    // Hash canonical big-endian words. A file layout alone never identifies a supported version.
    std::array<Byte,wordCount*4> bytes;
    for(size_t i=0;i<values.size();++i)
        for(unsigned n=0;n<4;++n)bytes[i*4+n]=Byte(values[i]>>(24-8*n));
    std::array<Byte,CC_SHA256_DIGEST_LENGTH> result;
    CC_SHA256(bytes.data(),CC_LONG(bytes.size()),result.data());
    static constexpr Byte expected[]={
        0xf6,0x04,0xbb,0x75,0x4c,0x2d,0x27,0x99,0xbe,0x1e,0x68,0x87,0xd7,0x09,0xfe,0x3a,
        0x80,0x1c,0x77,0x68,0x1e,0x93,0x20,0x58,0xa2,0x9f,0xab,0x1b,0x72,0x4c,0xe6,0xb1
    };
    return std::equal(result.begin(),result.end(),expected);
}

bool readTables(const fs::path& path,Words& values){
    std::ifstream in(path,std::ios::binary);Byte header[4];
    if(!in||!readAt(in,0,header,sizeof(header)))return false;
    if(word(header,true)==0xfeedface)return macWords(in,values)&&verified(values);
    const bool windows=header[0]=='M'&&header[1]=='Z';
    if(!windows&&word(header,true)!=0x7f454c46)return false;
    struct Layout {bool windows;uint32_t s,j,d,recoilReturn,recoilClimb;};
    static constexpr Layout layouts[]={
        {true,0x3a0e4f,0x3a07df,0x3a018f,0x5581e8,0x55823c},
        {true,0x3a0c2f,0x3a05bf,0x39ff6f,0x5581e8,0x55823c},
        {true,0x269bff,0x26958f,0x268f3f,0x3377e8,0x33783c},
        {true,0x269adf,0x26946f,0x268e1f,0x3377e8,0x33783c},
        {false,0x6170b8,0x614698,0x6141f8,0x694920,0x694980},
        {false,0x610048,0x60d628,0x60d188,0x6e5e20,0x6e5e80},
        // Battlefield Vietnam keeps BF1942's curves and recoil tables (same values, same hash) at its own offsets.
        {true,0x5d622f,0x5d5bbf,0x5d556f,0x8d5708,0x8d575c},   // ECHO BFVietnam.exe
        {true,0x5d592f,0x5d52bf,0x5d4c6f,0x8d5508,0x8d555c}    // retail BfVietnam.exe 1.2x
    };
    for(const auto& l:layouts){
        if(windows!=l.windows)continue;
        if(x86Curve(in,l.s,values.data())&&x86Curve(in,l.j,values.data()+101)&&
           x86Curve(in,l.d,values.data()+202)&&readWords(in,l.recoilReturn,21,false,values.data()+303)&&
           readWords(in,l.recoilClimb,9,false,values.data()+324)&&verified(values))return true;
    }
    return false;
}

RetailGameplayTables load(const fs::path& data){
    static const fs::path macBinary="Battlefield 1942.app/Contents/MacOS/Battlefield 1942";
    std::vector<fs::path> paths;
    const char* override=std::getenv("OPENBF42_RETAIL_EXECUTABLE");
    if(override&&*override){
        fs::path supplied=override;
        if(supplied.extension()==".app")supplied/="Contents/MacOS/Battlefield 1942";
        paths.push_back(supplied);
    }else{
        fs::path root=data;
        if(root.empty())if(const char* configured=std::getenv("OPENBF42_DATA_DIR"))root=configured;
        if(root.empty())root=fs::current_path().parent_path()/"Data";
        root=fs::absolute(root).lexically_normal();
        for(const auto& directory:{root.parent_path(),root}){
#ifdef OPENBF42_BFV
            // BfVietnam.exe in any capitalisation (iOS file names are case-sensitive), also ECHO's renamed copy.
            std::error_code error;
            for(const auto& entry:fs::directory_iterator(directory,error)){
                std::string name=entry.path().filename().string();
                std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return char(std::tolower(c));});
                if(name=="bfvietnam.exe"||name=="echo bfvietnam.exe")paths.push_back(entry.path());
            }
#else
            paths.push_back(directory/macBinary);
            for(const auto* name:{"BF1942.exe","bf1942.exe","BF1942_w32ded.exe","bf1942_lnxded.static","bf1942_lnxded.dynamic"})
                paths.push_back(directory/name);
#endif
        }
    }
    Words raw{};
    for(const auto& path:paths){
        if(!readTables(path,raw))continue;
        RetailGameplayTables tables;
        static_assert(sizeof(float)==sizeof(uint32_t));
        std::memcpy(tables.steering.data(),raw.data(),101*sizeof(float));
        std::memcpy(tables.preparation.data(),raw.data()+101,101*sizeof(float));
        std::memcpy(tables.declining.data(),raw.data()+202,101*sizeof(float));
        std::memcpy(tables.recoilReturn.data(),raw.data()+303,21*sizeof(float));
        std::memcpy(tables.recoilClimb.data(),raw.data()+324,9*sizeof(float));
        return tables;
    }
    if(override&&*override)
        throw std::runtime_error("Cannot read verified AI and recoil data from OPENBF42_RETAIL_EXECUTABLE. Select a supported original game executable.");
#ifdef OPENBF42_BFV
    throw std::runtime_error("To load original AI and recoil data, put your BfVietnam.exe (the retail 1.2 or ECHO version) in the Data folder, then reopen OpenBFV.");
#else
    throw std::runtime_error("To load original AI and recoil data, put your original Battlefield 1942.app or BF1942.exe beside the Data folder, then reopen OpenBF42. See the installation guide for supported versions.");
#endif
}

const RetailGameplayTables& tablesFor(const fs::path& data){
    static std::once_flag once;
    static RetailGameplayTables tables;
    std::call_once(once,[&]{tables=load(data);});
    return tables;
}
}
void initializeRetailValuesForLevel(const fs::path& level){
    auto dir=fs::absolute(level).lexically_normal().parent_path();
    while(!dir.empty()){
        std::string name=dir.filename().string();
        std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return char(std::tolower(c));});
        if(name=="mods"){tablesFor(dir.parent_path());return;}
        if(dir==dir.root_path())break;
        dir=dir.parent_path();
    }
    tablesFor({});
}
const RetailGameplayTables& retailGameplayTables(){
    static const RetailGameplayTables& tables=tablesFor({});
    return tables;
}
const float* retailRecoilValues(bool returns){
    const auto& tables=retailGameplayTables();
    return returns?tables.recoilReturn.data():tables.recoilClimb.data();
}
}
