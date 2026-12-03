// SPDX-License-Identifier: GPL-3.0-or-later
#include "dds.hpp"
#include "binary.hpp"
#include <array>
#include <algorithm>
#include <tuple>
namespace bf {
Image decodeDDS(const Bytes& bytes) {
    Reader r{bytes};demand(r.u32()==0x20534444 && r.u32()==124,"Not a DDS texture");
    auto headerFlags=r.u32();auto h=r.u32(),w=r.u32();auto pitch=r.u32();r.skip(52);
    demand(r.u32()==32,"Invalid DDS pixel format");auto flags=r.u32(),fourcc=r.u32(),bits=r.u32();
    uint32_t masks[4];for(auto& m:masks)m=r.u32();r.skip(20);
    demand(w>0 && h>0 && w<=8192 && h<=8192 && uint64_t(w)*h<=16777216,"DDS dimensions exceed limit");
    Image image{w,h,Bytes(size_t(w)*h*4)};
    if(!(flags&4)) {
        demand((flags&64) && (bits==16 || bits==24 || bits==32),"Unsupported uncompressed DDS format");
        size_t stride=(headerFlags&8)&&pitch ? pitch : size_t(w)*(bits/8);demand(stride>=size_t(w)*(bits/8),"Invalid DDS pitch");
        demand(stride<=bytes.size()/h && 128+stride*h<=bytes.size(),"Truncated DDS pixels");
        for(uint32_t y=0;y<h;++y)for(uint32_t x=0;x<w;++x) {
            size_t at=128+y*stride+x*(bits/8);uint32_t pixel=0;for(uint32_t i=0;i<bits/8;++i)pixel|=uint32_t(bytes[at+i])<<(i*8);
            for(int c=0;c<4;++c) {uint32_t mask=masks[c];uint8_t v=c==3?255:0;
                if(mask) {unsigned shift=0;while(!(mask&1)){mask>>=1;++shift;}demand((mask&(mask+1))==0,"Noncontiguous DDS mask");v=uint8_t(uint64_t((pixel>>shift)&mask)*255/mask);}
                image.rgba[(size_t(y)*w+x)*4+c]=v;
            }
        }
        return image;
    }
    bool dxt1=fourcc==0x31545844,dxt3=fourcc==0x33545844,dxt5=fourcc==0x35545844;
    demand(dxt1||dxt3||dxt5,"Unsupported DDS FourCC (supports DXT1/3/5)");
    size_t blockBytes=dxt1?8:16;r.need(size_t((w+3)/4)*((h+3)/4)*blockBytes);
    for(uint32_t by=0;by<h;by+=4)for(uint32_t bx=0;bx<w;bx+=4) {
        std::array<uint8_t,16> alpha;alpha.fill(255);
        if(dxt3)for(int i=0;i<8;++i){auto a=r.u8();alpha[i*2]=(a&15)*17;alpha[i*2+1]=(a>>4)*17;}
        if(dxt5) {
            uint8_t a[8];a[0]=r.u8();a[1]=r.u8();
            if(a[0]>a[1])for(int i=2;i<8;++i)a[i]=uint8_t(((8-i)*a[0]+(i-1)*a[1])/7);
            else {for(int i=2;i<6;++i)a[i]=uint8_t(((6-i)*a[0]+(i-1)*a[1])/5);a[6]=0;a[7]=255;}
            uint64_t codes=0;for(int i=0;i<6;++i)codes|=uint64_t(r.u8())<<(i*8);
            for(int i=0;i<16;++i)alpha[i]=a[(codes>>(i*3))&7];
        }
        uint16_t c0=r.u16(),c1=r.u16();uint8_t colors[4][4]={{0}};
        for(int i=0;i<2;++i){auto c=i?c1:c0;colors[i][0]=uint8_t(((c>>11)*255+15)/31);colors[i][1]=uint8_t((((c>>5)&63)*255+31)/63);colors[i][2]=uint8_t(((c&31)*255+15)/31);colors[i][3]=255;}
        for(int c=0;c<3;++c) {
            colors[2][c]=dxt1&&c0<=c1 ? (colors[0][c]+colors[1][c])/2 : (2*colors[0][c]+colors[1][c])/3;
            colors[3][c]=dxt1&&c0<=c1 ? 0 : (colors[0][c]+2*colors[1][c])/3;
        }
        colors[2][3]=255;colors[3][3]=dxt1&&c0<=c1?0:255;
        auto codes=r.u32();
        for(uint32_t y=0;y<4;++y)for(uint32_t x=0;x<4;++x) {
            if(bx+x>=w||by+y>=h)continue;
            auto i=y*4+x,code=(codes>>(i*2))&3;size_t at=(size_t(by+y)*w+bx+x)*4;
            for(int c=0;c<3;++c)image.rgba[at+c]=colors[code][c];image.rgba[at+3]=dxt1?colors[code][3]:alpha[i];
        }
    }
    return image;
}
namespace {
uint32_t at32(const Bytes& bytes,size_t at){Reader r{bytes};r.skip(at);return r.u32();}
// Where each mip level sits in the file, and its size.
struct Layout {
    bool compressed=false;uint32_t code=0,bits=0;
    std::vector<size_t> offsets,lengths;std::vector<std::pair<uint32_t,uint32_t>> sizes;
};
Layout layoutOf(const Bytes& bytes){
    demand(at32(bytes,0)==0x20534444&&at32(bytes,4)==124,"Not a DDS texture");
    const uint32_t flags=at32(bytes,8),count=flags&0x20000?at32(bytes,28):1;
    demand(count>=1&&count<=14,"Invalid DDS mip count");
    uint32_t w=at32(bytes,16),h=at32(bytes,12);
    demand(w>0&&h>0&&w<=8192&&h<=8192&&uint64_t(w)*h<=16777216,"DDS dimensions exceed limit");
    Layout layout;layout.compressed=at32(bytes,80)&4;layout.code=at32(bytes,84);layout.bits=at32(bytes,88);
    auto size=[&](uint32_t width,uint32_t height,bool base) -> size_t {
        if(layout.compressed)return size_t((width+3)/4)*((height+3)/4)*(layout.code==0x31545844?8:16);
        size_t stride=base&&(flags&8)&&at32(bytes,20)?at32(bytes,20):size_t(width)*(layout.bits/8);
        return stride*height;
    };
    size_t offset=128;
    for(uint32_t level=0;level<count;++level) {
        if(level){demand(w>1||h>1,"DDS mip chain extends beyond one pixel");w=std::max(w/2,1u);h=std::max(h/2,1u);}
        const size_t length=size(w,h,level==0);
        layout.offsets.push_back(offset);layout.lengths.push_back(length);layout.sizes.push_back({w,h});offset+=length;
    }
    return layout;
}
// One level as a DDS file of its own; level 0 is the file itself.
Image decodeLevel(const Bytes& bytes,const Layout& layout,size_t level){
    if(level==0)return decodeDDS(bytes);
    const size_t offset=layout.offsets[level],length=layout.lengths[level];const auto [w,h]=layout.sizes[level];
    demand(offset<=bytes.size()&&length<=bytes.size()-offset,"Truncated DDS mip level");
    Bytes image(bytes.begin(),bytes.begin()+128);
    auto put=[&](size_t at,uint32_t value){for(unsigned i=0;i<4;++i)image[at+i]=uint8_t(value>>(8*i));};
    put(12,h);put(16,w);put(20,layout.compressed?uint32_t(length):w*(layout.bits/8));put(28,1);
    image.insert(image.end(),bytes.begin()+offset,bytes.begin()+offset+length);
    return decodeDDS(image);
}
// The first level whose longer side is within the limit, or the last level.
size_t firstWithin(const Layout& layout,uint32_t largestSide){
    size_t first=0;
    while(largestSide&&first+1<layout.sizes.size()&&std::max(layout.sizes[first].first,layout.sizes[first].second)>largestSide)++first;
    return first;
}
// 2x2 box filter; an odd last row or column is averaged with itself.
Image halved(const Image& image){
    Image half{std::max(image.width/2,1u),std::max(image.height/2,1u),{}};half.rgba.resize(size_t(half.width)*half.height*4);
    for(uint32_t y=0;y<half.height;++y)for(uint32_t x=0;x<half.width;++x)for(int c=0;c<4;++c){
        const uint32_t x0=std::min(2*x,image.width-1),x1=std::min(2*x+1,image.width-1),y0=std::min(2*y,image.height-1),y1=std::min(2*y+1,image.height-1);
        auto at=[&](uint32_t px,uint32_t py){return unsigned(image.rgba[(size_t(py)*image.width+px)*4+c]);};
        half.rgba[(size_t(y)*half.width+x)*4+c]=uint8_t((at(x0,y0)+at(x1,y0)+at(x0,y1)+at(x1,y1)+2)/4);
    }
    return half;
}
Image fitted(Image image,uint32_t largestSide){
    while(largestSide&&std::max(image.width,image.height)>largestSide)image=halved(image);
    return image;
}
}
std::vector<Image> decodeDDSMipmaps(const Bytes& bytes) {return decodeDDSMipmaps(bytes,0);}
std::vector<Image> decodeDDSMipmaps(const Bytes& bytes,uint32_t largestSide) {
    const auto layout=layoutOf(bytes);std::vector<Image> images;
    for(size_t level=firstWithin(layout,largestSide);level<layout.sizes.size();++level)images.push_back(decodeLevel(bytes,layout,level));
    images.front()=fitted(std::move(images.front()),largestSide); // only a chain that stops above the limit needs this
    return images;
}
Image decodeDDS(const Bytes& bytes,uint32_t largestSide) {
    if(!largestSide)return decodeDDS(bytes);
    try{
        const auto layout=layoutOf(bytes);
        return fitted(decodeLevel(bytes,layout,firstWithin(layout,largestSide)),largestSide);
    }catch(const std::exception&){ // a mip chain the old path never read: decode the first level, as before
        return fitted(decodeDDS(bytes),largestSide);
    }
}
std::optional<CompressedImage> compressedDDS(const Bytes& bytes,uint32_t largestSide) {
    Layout layout;
    try{layout=layoutOf(bytes);}catch(const std::exception&){return std::nullopt;} // the decoding path reports it
    if(!layout.compressed||layout.sizes.size()<2)return std::nullopt;
    CompressedImage image;
    if(layout.code==0x31545844)image.format=BlockFormat::BC1;
    else if(layout.code==0x33545844)image.format=BlockFormat::BC2;
    else if(layout.code==0x35545844)image.format=BlockFormat::BC3;
    else return std::nullopt;
    const size_t first=firstWithin(layout,largestSide);
    std::tie(image.width,image.height)=layout.sizes[first];
    if(image.width%4||image.height%4)return std::nullopt;
    if(largestSide&&std::max(image.width,image.height)>largestSide)return std::nullopt; // a short chain: decoded and halved instead
    for(size_t level=first;level<layout.sizes.size();++level){
        const size_t offset=layout.offsets[level],length=layout.lengths[level];
        if(offset>bytes.size()||length>bytes.size()-offset)return std::nullopt; // cut short: decoded instead
        image.levels.emplace_back(bytes.begin()+offset,bytes.begin()+offset+length);
    }
    return image;
}
}
