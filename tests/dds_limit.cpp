// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Isrc tests/dds_limit.cpp src/dds.cpp
// Textures within a size limit: docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md
#include "dds.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
constexpr uint32_t DXT1=0x31545844,DXT3=0x33545844,DXT5=0x35545844,RGBA=0;

static void put32(Bytes& b,size_t at,uint32_t v){for(int i=0;i<4;++i)b[at+i]=uint8_t(v>>(8*i));}
// Each level is one solid colour: red is level+1 (out of 31), so a test can tell the levels apart.
static uint8_t redOf(uint32_t level){return uint8_t(((level+1)*255+15)/31);}
static Bytes dds(uint32_t w,uint32_t h,uint32_t mips,uint32_t fourcc){
    Bytes b(128,0);put32(b,0,0x20534444);put32(b,4,124);put32(b,8,0x1007|(mips>1?0x20000:0));
    put32(b,12,h);put32(b,16,w);put32(b,28,mips);put32(b,76,32);
    if(fourcc){put32(b,80,4);put32(b,84,fourcc);}
    else {put32(b,80,0x41);put32(b,88,32);put32(b,92,0xff);put32(b,96,0xff00);put32(b,100,0xff0000);put32(b,104,0xff000000);}
    for(uint32_t level=0,lw=w,lh=h;level<mips;++level,lw=std::max(lw/2,1u),lh=std::max(lh/2,1u)){
        if(!fourcc){for(size_t i=0;i<size_t(lw)*lh;++i){b.push_back(redOf(level));b.push_back(0);b.push_back(0);b.push_back(255);}continue;}
        const uint16_t colour=uint16_t((level+1)<<11);
        for(size_t block=0;block<size_t((lw+3)/4)*((lh+3)/4);++block){
            if(fourcc==DXT5){b.push_back(255);b.push_back(255);for(int i=0;i<6;++i)b.push_back(0);}
            if(fourcc==DXT3)for(int i=0;i<8;++i)b.push_back(255);
            for(int i=0;i<2;++i){b.push_back(uint8_t(colour));b.push_back(uint8_t(colour>>8));}
            for(int i=0;i<4;++i)b.push_back(0);
        }
    }
    return b;
}
static bool solid(const Image& image,uint8_t red){
    for(size_t i=0;i<image.rgba.size();i+=4)if(image.rgba[i]!=red||image.rgba[i+3]!=255)return false;
    return !image.rgba.empty();
}

static void aLargeTextureStartsAtTheFirstLevelWithinTheLimit(){
    const auto levels=decodeDDSMipmaps(dds(4096,4096,13,DXT1),1024);
    CHECK(levels.size()==11);CHECK(levels[0].width==1024);CHECK(levels[0].height==1024);CHECK(solid(levels[0],redOf(2)));
    CHECK(levels.back().width==1);CHECK(solid(levels.back(),redOf(12)));
}
static void aSmallTextureIsUntouched(){
    const auto b=dds(512,512,10,DXT5);const auto limited=decodeDDSMipmaps(b,1024),plain=decodeDDSMipmaps(b);
    CHECK(limited.size()==plain.size());
    for(size_t i=0;i<plain.size();++i){CHECK(limited[i].width==plain[i].width);CHECK(limited[i].rgba==plain[i].rgba);}
}
static void noLimitMeansFullSize(){
    const auto levels=decodeDDSMipmaps(dds(4096,4096,13,DXT1),0);CHECK(levels.size()==13);CHECK(levels[0].width==4096);
}
static void aTextureWithoutMipmapsIsHalvedUntilItFits(){
    const auto levels=decodeDDSMipmaps(dds(2048,1024,1,DXT1),512);
    CHECK(levels.size()==1);CHECK(levels[0].width==512);CHECK(levels[0].height==256);CHECK(solid(levels[0],redOf(0)));
}
static void nonSquareUsesTheLongerSide(){
    const auto levels=decodeDDSMipmaps(dds(2048,512,12,DXT1),1024);
    CHECK(levels[0].width==1024);CHECK(levels[0].height==256);CHECK(solid(levels[0],redOf(1)));
}
static void decodeDDSMatchesTheFirstLevel(){
    const auto b=dds(2048,2048,12,DXT3);const auto image=decodeDDS(b,1024);
    CHECK(image.width==1024);CHECK(image.rgba==decodeDDSMipmaps(b,1024)[0].rgba);
}
static void uncompressedFilesFollowTheSameRule(){
    const auto levels=decodeDDSMipmaps(dds(1024,1024,11,RGBA),256);
    CHECK(levels[0].width==256);CHECK(levels.size()==9);CHECK(solid(levels[0],redOf(2)));
}
static void anOddSizeWithoutMipmapsHalvesSafely(){
    const auto image=decodeDDS(dds(1025,3,1,RGBA),512);
    CHECK(image.width==512);CHECK(image.height==1);CHECK(solid(image,redOf(0)));
}
// The bytes of one level, as the file stores them.
static Bytes levelBytes(const Bytes& file,uint32_t w,uint32_t h,uint32_t blockBytes,uint32_t level){
    size_t offset=128;
    for(uint32_t i=0;i<level;++i){offset+=size_t((w+3)/4)*((h+3)/4)*blockBytes;w=std::max(w/2,1u);h=std::max(h/2,1u);}
    const size_t length=size_t((w+3)/4)*((h+3)/4)*blockBytes;
    return Bytes(file.begin()+offset,file.begin()+offset+length);
}
static void keepsTheBlocksOfTheLevelsWithinTheLimit(){
    const auto file=dds(4096,4096,13,DXT5);const auto image=compressedDDS(file,1024);
    CHECK(image.has_value());CHECK(image->format==BlockFormat::BC3);CHECK(image->width==1024);CHECK(image->height==1024);
    CHECK(image->levels.size()==11);CHECK(image->levels[0]==levelBytes(file,4096,4096,16,2));
    CHECK(image->levels.back().size()==16);
}
static void dxt1AndDxt3MapToBc1AndBc2(){
    CHECK(compressedDDS(dds(256,256,9,DXT1),0)->format==BlockFormat::BC1);
    CHECK(compressedDDS(dds(256,256,9,DXT3),0)->format==BlockFormat::BC2);
    CHECK(compressedDDS(dds(256,256,9,DXT1),0)->levels[0].size()==size_t(64*64*8));
}
static void uncompressedFilesStayUncompressed(){CHECK(!compressedDDS(dds(256,256,9,RGBA),0));}
static void filesWithoutMipmapsAreDecodedInstead(){CHECK(!compressedDDS(dds(256,256,1,DXT1),0));}
static void aBaseThatIsNotAMultipleOfFourIsDecodedInstead(){
    CHECK(!compressedDDS(dds(6,6,3,DXT1),0));
    const auto wide=compressedDDS(dds(1024,512,11,DXT1),0);CHECK(wide.has_value());CHECK(wide->height==512);
    CHECK(compressedDDS(dds(4096,2048,13,DXT1),1024)->height==512);
}
static void aChainThatStopsAboveTheLimitIsDecodedInstead(){CHECK(!compressedDDS(dds(4096,4096,2,DXT1),1024));}
// A file whose mip chain is cut short still loads, as it did before the limit: its first level,
// decoded and halved. Only the GPU-compressed path gives up on it. (Review finding 3.)
static void aTruncatedChainIsDecodedInstead(){
    auto file=dds(256,256,9,DXT1);file.resize(file.size()-1);CHECK(!compressedDDS(file,0));
}
static void aBrokenMipChainStillGivesTheFirstLevel(){
    auto file=dds(2048,2048,12,DXT1);file.resize(128+size_t(512*512*8)); // level 0 only
    const auto image=decodeDDS(file,1024);CHECK(image.width==1024);CHECK(solid(image,redOf(0)));
    auto counted=dds(64,64,7,DXT1);counted[28]=40; // a mip count past what the format allows
    CHECK(decodeDDS(counted,32).width==32);CHECK(!compressedDDS(counted,0));
}
int main(){
#define RUN(test) current=#test;test()
    RUN(aLargeTextureStartsAtTheFirstLevelWithinTheLimit);
    RUN(aSmallTextureIsUntouched);
    RUN(noLimitMeansFullSize);
    RUN(aTextureWithoutMipmapsIsHalvedUntilItFits);
    RUN(nonSquareUsesTheLongerSide);
    RUN(decodeDDSMatchesTheFirstLevel);
    RUN(uncompressedFilesFollowTheSameRule);
    RUN(anOddSizeWithoutMipmapsHalvesSafely);
    RUN(keepsTheBlocksOfTheLevelsWithinTheLimit);
    RUN(dxt1AndDxt3MapToBc1AndBc2);
    RUN(uncompressedFilesStayUncompressed);
    RUN(filesWithoutMipmapsAreDecodedInstead);
    RUN(aBaseThatIsNotAMultipleOfFourIsDecodedInstead);
    RUN(aChainThatStopsAboveTheLimitIsDecodedInstead);
    RUN(aTruncatedChainIsDecodedInstead);
    RUN(aBrokenMipChainStillGivesTheFirstLevel);
    std::cout<<"dds limit tests passed\n";
}
