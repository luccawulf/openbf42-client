// SPDX-License-Identifier: GPL-3.0-or-later
// Large local terrains have a sparse grid of 64-sample patches. Each texture
// covers one block, so an empty ocean needs only the fallback, at any distance.
{
    constexpr uint32_t cells=8192/64;
    terrainTexture=texture(bf::Image{1,1,bf::Bytes{93,108,74,255}});
    terrainPages.resize(cells*cells);
    const auto metadata=t.prefix+"/openbf42/terrain-detail";
    bf::Bytes detailIds(cells*cells,0);
    if(assets.contains(metadata)){
        detailIds=assets.read(metadata);
        bf::demand(detailIds.size()==terrainPages.size(),"Wrong extended terrain detail grid dimensions");
    }
    std::map<unsigned,id<MTLTexture>> details{{0,detailTexture}};
    auto loadPage=[&](const std::string& path)->id<MTLTexture>{
        // These are original DDS blocks. Keep the mip chain compressed on
        // hardware with BC1 support (about 107 MiB for the six Pacific maps).
#if TARGET_OS_IPHONE
        if(!compressedTextures)return retailTexture(path); // BC formats: some iPads and iPhones, from iOS 16.4
#else
        if(!device.supportsBCTextureCompression)return retailTexture(path);
#endif
        const auto bytes=assets.read(path);
        auto field=[&](size_t offset){bf::Reader r{bytes};r.skip(offset);return r.u32();};
        if(bytes.size()<128||field(0)!=0x20534444||field(4)!=124||field(76)!=32||
           !(field(80)&4)||field(84)!=0x31545844||field(12)!=1024||field(16)!=1024)
            return retailTexture(path);
        const unsigned levels=field(8)&0x20000?field(28):1;
        bf::demand(levels&&levels<=11,"Invalid terrain page mip count");
#if TARGET_OS_IPHONE
        MTLPixelFormat blocksFormat;if(@available(iOS 16.4,*))blocksFormat=MTLPixelFormatBC1_RGBA;else return retailTexture(path);
#else
        const auto blocksFormat=MTLPixelFormatBC1_RGBA;
#endif
        auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:blocksFormat width:1024 height:1024 mipmapped:levels>1];
        td.mipmapLevelCount=levels;td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead;
        id<MTLTexture> page=[device newTextureWithDescriptor:td];
        if(!page)throw std::runtime_error("Cannot allocate terrain page");
        size_t offset=128;
        for(unsigned level=0;level<levels;++level){
            const unsigned width=1024>>level,blocks=(width+3)/4;
            const size_t size=blocks*blocks*8;
            bf::demand(size<=bytes.size()-offset,"Truncated terrain page");
            [page replaceRegion:MTLRegionMake2D(0,0,width,width) mipmapLevel:level withBytes:bytes.data()+offset bytesPerRow:blocks*8];
            offset+=size;
        }
        return page;
    };
    size_t count=0;
    bf::visitTerrainPatchTextures(cells,bf::terrainTextureOffset(t.texOffsetX),bf::terrainTextureOffset(t.texOffsetY),
        t.textureBase,[&](unsigned x,unsigned z,const std::string& name){
            const auto path=name+".dds";
            if(!assets.contains(path))return;
            const auto index=z*cells+x;
            const unsigned idNumber=detailIds[index];
            auto& overlay=details[idNumber];
            if(!overlay)overlay=retailTexture(t.prefix+"/textures/detail"+std::to_string(idNumber)+".dds");
            terrainPages[index]={loadPage(path),overlay};
            ++count;
        });
    std::cout<<"Extended terrain: "<<count<<" original texture pages, "<<details.size()-1<<" regional detail overlays\n";
}
