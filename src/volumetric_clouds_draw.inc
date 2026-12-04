// SPDX-License-Identifier: GPL-3.0-or-later
// The map's clouds on iOS: which clouds the map gets, the game's own flat layer (Original), and
// the volumetric clouds that replace it (Volumetric). Part of @implementation Renderer.
// docs/superpowers/specs/2026-12-04-ios-volumetric-clouds-design.md
// Reads the map's sky file once the sky is set up. Desert Combat Neo's clouds (cloudTexture) are
// already loaded by then, and night is known.
- (void)loadMapClouds:(bf::Vfs&)assets prefix:(const std::string&)prefix level:(const std::string&)level
               upload:(const std::function<id<MTLTexture>(const std::string&)>&)upload {
    mapCloudDrawing=bf::CloudDrawing::None;mapCloudTexture=nil;mapCloudLayer={};
    std::vector<bf::MapCloudLayer> layers;
    const std::string sky=prefix+"/init/skyandsun.con";
    try{if(assets.contains(sky))layers=bf::readMapCloudLayers(assets.text(sky));}
    catch(const std::exception& e){std::cerr<<"[clouds] "<<level<<": "<<e.what()<<std::endl;}
    const bool layer=!layers.empty()&&layers.front().height>0&&layers.front().tiling>0;
    if(layer)mapCloudLayer=layers.front();
    const auto picture=layer?bf::cloudPicturePath(mapCloudLayer,[&](const std::string& path){return assets.contains(path);}):std::string();
    mapCloudDrawing=bf::cloudDrawing(openbf42VolumetricClouds(),false,layer,!picture.empty(),night.has_value(),cloudTexture!=nil);
    const char* why=cloudTexture?"the mod's own":!layer?"none (no cloud layer)":night?"none (night map)":picture.empty()?"none (no cloud picture)":nullptr;
    if(mapCloudDrawing==bf::CloudDrawing::Original){
        try{mapCloudTexture=upload(picture);}
        catch(const std::exception& e){mapCloudDrawing=bf::CloudDrawing::None;std::cerr<<"[clouds] "<<level<<": "<<picture<<": "<<e.what()<<std::endl;return;}
    }
    if(mapCloudDrawing==bf::CloudDrawing::Volumetric&&![self loadVolumetricClouds:assets picture:picture level:level]){
        mapCloudDrawing=bf::CloudDrawing::None;return;
    }
    if(why)std::cout<<"[clouds] "<<level<<": "<<why<<std::endl;
    else std::cout<<"[clouds] "<<level<<": "<<(mapCloudDrawing==bf::CloudDrawing::Volumetric?"volumetric ":"original ")<<picture<<std::endl;
}
// Original: the map's picture on a flat layer at the cloud height, drifting and tiled as the map
// says, with the same frame maths and shader as Desert Combat Neo's layer (mod_sky_draw.inc).
- (void)drawMapClouds:(id<MTLRenderCommandEncoder>)enc camera:(const bf::M4&)camera projection:(const bf::M4&)proj {
    if(!mapCloudTexture)return;
    const auto& c=mapCloudLayer;const bf::V3 eye=camera.columns[3].xyz;const float frequency=c.tiling/(12*c.height);
    const simd::float4 layer={std::remainder(eye.x*frequency+c.speed[0]*surfaceState.x,1.f),
                              std::remainder(eye.z*frequency+c.speed[1]*surfaceState.x,1.f),(c.height-eye.y)*frequency,1.f};
    const simd::float4 frame[]={camera.columns[0]/proj.columns[0].x,camera.columns[1]/proj.columns[1].y,camera.columns[2],layer};
    [enc setRenderPipelineState:cloudPipeline];[enc setDepthStencilState:skyDepthState];
    [enc setVertexBytes:frame length:sizeof(frame) atIndex:0];[enc setFragmentBytes:frame length:sizeof(frame) atIndex:0];
    [enc setFragmentTexture:mapCloudTexture atIndex:0];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}
// The light on the clouds: the sky and fog colours around them, and the map's sun.
- (simd::float3)cloudAmbient { return (skyZenith*.6f+fog.color*.4f)*.9f+standardMeshLighting.ambient*.3f; }
- (simd::float3)cloudSunColour { return standardMeshLighting.diffuse*1.15f; }
// Volumetric: the field from the map's picture (hills and noise, made here once), as GPU textures.
- (BOOL)loadVolumetricClouds:(bf::Vfs&)assets picture:(const std::string&)path level:(const std::string&)level {
    const auto started=std::chrono::steady_clock::now();
    try{
        const auto image=bf::decodeDDS(assets.read(path));
        if(image.width!=image.height||image.width==0){std::cout<<"[clouds] "<<level<<": none (the cloud picture isn't square)"<<std::endl;return NO;}
        std::vector<float> alpha(size_t(image.width)*image.height);
        for(size_t i=0;i<alpha.size();++i)alpha[i]=image.rgba[i*4+3]/255.f;
        cloudField=bf::CloudField::make(alpha,int(image.width),mapCloudLayer,bf::VolumetricCloudLook::defaultCeiling,{},bf::VolumetricCloudLook::noiseSize,
            [](int count,const std::function<void(int)>& work){
                dispatch_apply(size_t(count),dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t z){work(int(z));});
            });
        const int size=cloudField.pictureSize,n=cloudField.noiseSize;
        auto hills=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR16Float width:size height:size mipmapped:NO];
        hills.storageMode=MTLStorageModeShared;hills.usage=MTLTextureUsageShaderRead;
        cloudHillsTexture=[device newTextureWithDescriptor:hills];
        std::vector<__fp16> half(cloudField.hills.begin(),cloudField.hills.end());
        [cloudHillsTexture replaceRegion:MTLRegionMake2D(0,0,size,size) mipmapLevel:0 withBytes:half.data() bytesPerRow:size*sizeof(__fp16)];
        auto noise=[MTLTextureDescriptor new];noise.textureType=MTLTextureType3D;noise.pixelFormat=MTLPixelFormatR8Unorm;
        noise.width=noise.height=noise.depth=n;noise.storageMode=MTLStorageModeShared;noise.usage=MTLTextureUsageShaderRead;
        cloudNoiseTexture=[device newTextureWithDescriptor:noise];
        std::vector<uint8_t> bytes(cloudField.noise.size());
        for(size_t i=0;i<bytes.size();++i)bytes[i]=uint8_t(std::lround(std::clamp(cloudField.noise[i],0.f,1.f)*255));
        [cloudNoiseTexture replaceRegion:MTLRegionMake3D(0,0,0,n,n,n) mipmapLevel:0 slice:0 withBytes:bytes.data() bytesPerRow:n bytesPerImage:size_t(n)*n];
        if(!cloudHillsTexture||!cloudNoiseTexture)throw std::runtime_error("cannot allocate the cloud textures");
    }catch(const std::exception& e){std::cerr<<"[clouds] "<<level<<": "<<path<<": "<<e.what()<<std::endl;return NO;}
    cloudTargets[0]=cloudTargets[1]=nil;cloudHistoryValid=false;cloudInside=0;
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    std::cout<<"[clouds] "<<level<<": volumetric field made in "<<std::lround(ms)<<" ms (height "<<cloudField.height<<" m, one picture covers "
             <<std::lround(cloudField.tile)<<" m)"<<std::endl;
    return YES;
}
// Volumetric, each frame: march the clouds into the reduced-size buffer on their own command buffer
// (committed now, so the GPU runs it before this frame's), then lay the result over the sky.
- (void)drawVolumetricClouds:(id<MTLRenderCommandEncoder>)enc camera:(const bf::M4&)camera projection:(const bf::M4&)proj width:(float)w height:(float)h {
    using Look=bf::VolumetricCloudLook;
    id<MTLCommandQueue> frameQueue=cloudQueue?:queue;cloudQueue=nil; // handed over for this one draw only
    if(!cloudHillsTexture||!cloudNoiseTexture||!cloudMarchPipeline||!cloudCompositePipeline)return;
    const bool strong=[device supportsFamily:MTLGPUFamilyApple7]&&NSProcessInfo.processInfo.physicalMemory>=bf::ios::sixGigabytes; // device_graphics.hpp's strong class
    const auto size=bf::cloudBuffer(int(w),int(h),strong);
    if(!cloudTargets[0]||cloudTargets[0].width!=NSUInteger(size.width)||cloudTargets[0].height!=NSUInteger(size.height)){
        auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:size.width height:size.height mipmapped:NO];
        td.storageMode=MTLStorageModePrivate;td.usage=MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget;
        cloudTargets[0]=[device newTextureWithDescriptor:td];cloudTargets[1]=[device newTextureWithDescriptor:td];
        if(!cloudTargets[0]||!cloudTargets[1]){cloudTargets[0]=cloudTargets[1]=nil;return;}
        cloudTarget=0;cloudHistoryValid=false; // a new size starts afresh, never stretched
        std::cout<<"[clouds] buffer "<<size.width<<"x"<<size.height<<" ("<<(strong?"half":"quarter")<<" size), "<<size.steps<<" steps"<<std::endl;
    }
    const simd::float3 eye=camera.columns[3].xyz;
    const bool inside=eye.y>cloudField.bottom()&&eye.y<cloudField.top();
    simd::float3 sun=standardMeshLighting.sunDirection;sun=simd_length(sun)>1e-4f?simd_normalize(sun):simd::float3{0,1,0};
    if(sun.y<0)sun=-sun; // lit from where the sun is drawn
    const simd::float3 ambient=[self cloudAmbient],sunColour=[self cloudSunColour];
    simd::float4 frame[13];
    frame[0]=camera.columns[0]/proj.columns[0].x;frame[1]=camera.columns[1]/proj.columns[1].y;
    frame[2]=camera.columns[2];frame[2].w=float(size.steps);
    frame[3]={eye.x,eye.y,eye.z,surfaceState.x};
    frame[4]=cloudPrevBasis[0];frame[5]=cloudPrevBasis[1];frame[6]=cloudPrevBasis[2];
    frame[6].w=!cloudHistoryValid?1.f:inside?.5f:.15f; // this frame's share: all of it after a reset, more while inside
    frame[7]={sun.x,sun.y,sun.z,Look::extinction};
    frame[8]={sunColour.x,sunColour.y,sunColour.z,float(cloudFrame++%4096)};
    frame[9]={ambient.x,ambient.y,ambient.z,0};
    frame[10]={cloudField.bottom(),cloudField.top(),Look::fadeStart,Look::fadeEnd};
    frame[11]={cloudField.tile,cloudField.driftX,cloudField.driftZ,cloudField.clearShare};
    frame[12]={Look::shapePeriod,Look::detailPeriod,Look::clearPeriod,Look::thickness};
    cloudPrevBasis[0]=camera.columns[0]*proj.columns[0].x;cloudPrevBasis[1]=camera.columns[1]*proj.columns[1].y;cloudPrevBasis[2]=camera.columns[2];
    const int write=cloudTarget^1; // the other buffer holds last frame's clouds
    auto pass=[MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture=cloudTargets[write];pass.colorAttachments[0].loadAction=MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    auto command=[frameQueue commandBuffer];command.label=@"Volumetric clouds";
    auto march=[command renderCommandEncoderWithDescriptor:pass];
    [march setRenderPipelineState:cloudMarchPipeline];
    [march setVertexBytes:frame length:sizeof(frame) atIndex:0];[march setFragmentBytes:frame length:sizeof(frame) atIndex:0];
    [march setFragmentTexture:cloudHillsTexture atIndex:0];[march setFragmentTexture:cloudNoiseTexture atIndex:1];
    [march setFragmentTexture:cloudTargets[cloudTarget] atIndex:2];
    [march drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[march endEncoding];
    [command addCompletedHandler:^(id<MTLCommandBuffer> done){openbf42CloudGpu(done.GPUEndTime-done.GPUStartTime);}];
    [command commit];
    cloudTarget=write;cloudHistoryValid=true;
    [enc setRenderPipelineState:cloudCompositePipeline];[enc setDepthStencilState:skyDepthState];
    [enc setVertexBytes:frame length:sizeof(frame) atIndex:0];[enc setFragmentTexture:cloudTargets[write] atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}
