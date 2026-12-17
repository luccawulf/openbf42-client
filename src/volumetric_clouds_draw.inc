// SPDX-License-Identifier: GPL-3.0-or-later
// The map's clouds on iOS: which clouds the map gets, the game's own flat layer (Original), and
// the volumetric clouds that replace it (Volumetric). Part of @implementation Renderer.
// docs/superpowers/specs/2026-12-04-ios-volumetric-clouds-design.md
// Reads the map's sky file once the sky is set up. Desert Combat Neo's clouds (cloudTexture) are
// already loaded by then, and night is known.
- (void)loadMapClouds:(bf::Vfs&)assets prefix:(const std::string&)prefix level:(const std::string&)level
               upload:(const std::function<id<MTLTexture>(const std::string&)>&)upload {
    mapCloudDrawing=bf::CloudDrawing::None;mapCloudTexture=nil;mapCloudLayer={};cleanSky=false;cleanSkyBands.clear();
    std::vector<bf::MapCloudLayer> layers;
    const std::string sky=prefix+"/init/skyandsun.con";
    try{if(assets.contains(sky))layers=bf::readMapCloudLayers(assets.text(sky));}
    catch(const std::exception& e){std::cerr<<"[clouds] "<<level<<": "<<e.what()<<std::endl;}
    const bool layer=!layers.empty()&&layers.front().height>0&&layers.front().tiling>0;
    // Every map: Wake's layer where a map has none; rain and storms bring the clouds to every map too.
    const bool volumetric=openbf42VolumetricClouds(),everyMap=openbf42CloudsOnEveryMap()||weatherLook.cloudCover>=0;
    mapCloudLayer=layer?layers.front():bf::defaultCloudLayer();
    const auto picture=layer||everyMap?bf::cloudPicturePath(mapCloudLayer,[&](const std::string& path){return assets.contains(path);}):std::string();
    const bool off=openbf42CloudsOff();
    // Desert Combat Neo can give its clouds a base and a top (OpenBF42 248): Volumetric draws that layer in the round.
    if(cloudTexture&&modSky.cloudAltitude&&volumetric&&!off&&!night&&[self loadModVolumetricClouds:level]){
        mapCloudDrawing=bf::CloudDrawing::Volumetric;
        std::cout<<"[clouds] "<<level<<": volumetric, the mod's own layer "<<std::lround(cloudField.bottom())<<"-"<<std::lround(cloudField.top())<<" m"<<std::endl;
        return;
    }
    mapCloudDrawing=bf::cloudDrawing(volumetric,everyMap,layer,!picture.empty(),night.has_value(),cloudTexture!=nil,off);
    if(off)cloudTexture=nil; // a mod's own layer too
    const char* why=off?"none (Clouds: Off)":cloudTexture?"the mod's own":night?"none (night map)":!layer&&!(volumetric&&everyMap)?"none (no cloud layer)":picture.empty()?"none (no cloud picture)":nullptr;
    if(mapCloudDrawing==bf::CloudDrawing::Original){
        try{mapCloudTexture=upload(picture);}
        catch(const std::exception& e){mapCloudDrawing=bf::CloudDrawing::None;std::cerr<<"[clouds] "<<level<<": "<<picture<<": "<<e.what()<<std::endl;return;}
    }
    if(mapCloudDrawing==bf::CloudDrawing::Volumetric){
        // Under the map's flight ceiling: the game's airDensityZeroAtHeight, 1,000 m unless its files say otherwise.
        std::string init;
        for(const char* file:{"/init.con","/init/terrain.con","/init/skyandsun.con","/init/physics.con"})
            try{if(assets.contains(prefix+file))init+=assets.text(prefix+file)+"\n";}catch(const std::exception&){}
        float ceiling=bf::mapFlightCeiling(init);
        if(assets.levelScriptMode.royale){ // the plane flies under them, or there is no ground to choose from
            float highest=0;for(const float h:terrain.heights)highest=std::max(highest,h);
            ceiling=std::max(ceiling,(highest+bf::RoyaleHost::planeHeight+120)/bf::VolumetricCloudLook::ceilingBase);
        }
        bf::CloudAmount amount;
        if(openbf42CleanCloudSky())amount=[self readCleanSky:assets level:level];
        if(weatherLook.cloudCover>=0)amount=bf::cloudAmount(weatherLook.cloudCover); // the weather's cover
        if(![self loadVolumetricClouds:assets picture:picture level:level ceiling:ceiling amount:amount]){mapCloudDrawing=bf::CloudDrawing::None;cleanSky=false;return;}
        std::cout<<"[clouds] "<<level<<": ceiling "<<std::lround(ceiling)<<" m, layer "<<std::lround(cloudField.bottom())<<"-"<<std::lround(cloudField.top())
                 <<" m, "<<(cleanSky?"clean sky":"painted sky")<<(layer?"":", Every map")<<std::endl;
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
- (simd::float3)cloudAmbient {
    return (((cleanSky?cleanZenith:skyZenith)*.6f+fog.color*.4f)*.9f+standardMeshLighting.ambient*.3f)*bf::weatherLight(weatherLook).shade
        *(airLook.skyAmount>0?.8f:1.f); // greyer under the weather, dimmer at dawn
}
// Volumetric sky: Clean: reads the painted sky box (its faces decoded here) for the clean sky's
// colours and how much of it is painted cloud, which sets the cloud amount. A sky it can't read
// keeps the painted one and the approved amount.
// The painted sky box as triangles around the eye and their pictures, for reading its colours (Clean
// sky) and for the Enhanced water's sky picture. A picture needs no more than 512 pixels a side here.
- (bf::PaintedSky)paintedSky:(bf::Vfs&)assets {
    std::vector<bf::SkyTriangle> tris;std::vector<bf::Image> images;
    const auto world=bf::transform(bf::V3{0,skyAppearance.heightOffset,0},bf::V3{skyAppearance.rotationDegrees,0,0});
    std::map<std::string,int> decoded;
    for(const auto& part:skyAppearance.mesh.parts){
        auto known=decoded.find(part.texture);
        if(known==decoded.end()){
            const auto bytes=assets.read(part.texture);const bool tga=part.texture.size()>=4&&bf::canonical(part.texture).substr(part.texture.size()-4)==".tga";
            images.push_back(tga?bf::decodeMenuTGA(bytes):bf::decodeDDS(bytes,512));known=decoded.emplace(part.texture,int(images.size())-1).first;
        }
        const int image=known->second;
        auto at=[&](uint32_t i){const auto p=part.vertices.at(i).position;const simd::float4 w=world*simd::float4{p.x,p.y,p.z,1};return simd::float3{w.x,w.y,w.z};};
        for(size_t i=0;i+2<part.indices.size();i+=3){
            const auto ia=part.indices[i],ib=part.indices[i+1],ic=part.indices[i+2];
            tris.push_back({at(ia),at(ib),at(ic),part.vertices.at(ia).uv,part.vertices.at(ib).uv,part.vertices.at(ic).uv,image});
        }
    }
    return bf::PaintedSky::from(std::move(tris),std::move(images));
}
// Enhanced water (0.12.0): the map's sky all round (water_sky.hpp), from the painted sky box or the
// Clean sky drawn instead of it, which the water reflects. None at night: the water keeps its blend.
- (void)makeWaterSky:(bf::Vfs&)assets level:(const std::string&)level {
    waterSkyTexture=nil;
    if(!enhancedWater||night)return;
    const auto started=std::chrono::steady_clock::now();
    try{
        const bool clean=cleanSky&&mapCloudDrawing==bf::CloudDrawing::Volumetric&&cleanSkyBands.size()==90;
        if(!clean&&skyAppearance.mesh.parts.empty())return;
        bf::PaintedSky painted;if(!clean)painted=[self paintedSky:assets];
        simd::float3 sun=standardMeshLighting.sunDirection;sun=simd_length(sun)>1e-4f?simd_normalize(sun):simd::float3{0,1,0};if(sun.y<0)sun=-sun;
        const auto bands=cleanSkyBands;const simd::float3 light=[self cloudSunColour],fallback=fog.color;
        const auto picture=bf::makeWaterSkyPicture(bf::waterSkyWidth,bf::waterSkyHeight,[&](simd::float3 d)->simd::float3{
            if(!clean){simd::float3 c=fallback;return painted.look(d,c)?c:fallback;}
            const float x=std::clamp(std::asin(std::clamp(d.y,-1.f,1.f))*57.2957795f-.5f,0.f,89.f);const int i=int(x);
            const simd::float4 c=bands[size_t(i)]+(bands[size_t(std::min(i+1,89))]-bands[size_t(i)])*(x-float(i));
            const float s=std::max(0.f,simd::dot(d,sun));return c.xyz+light*(std::pow(s,16.f)*.1f); // the clean sky's own glow round the sun
        },[](int count,const std::function<void(int)>& work){
            dispatch_apply(size_t(count),dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t row){work(int(row));});
        });
        auto description=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:bf::waterSkyWidth height:bf::waterSkyHeight mipmapped:YES];
        description.usage=MTLTextureUsageShaderRead;
        id<MTLTexture> texture=[device newTextureWithDescriptor:description];if(!texture)throw std::runtime_error("cannot allocate the sky picture");
        [texture replaceRegion:MTLRegionMake2D(0,0,bf::waterSkyWidth,bf::waterSkyHeight) mipmapLevel:0 withBytes:picture.data() bytesPerRow:bf::waterSkyWidth*4];
        auto command=[queue commandBuffer];auto blit=[command blitCommandEncoder];[blit generateMipmapsForTexture:texture];[blit endEncoding];[command commit];
        waterSkyTexture=texture;
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
        std::cout<<"[water] "<<level<<": reflects the "<<(clean?"clean":"painted")<<" sky, picture made in "<<std::lround(ms)<<" ms"<<std::endl;
    }catch(const std::exception& e){waterSkyTexture=nil;std::cerr<<"[water] "<<level<<": the sky picture can't be made ("<<e.what()<<"), keeping the blend"<<std::endl;}
}
- (bf::CloudAmount)readCleanSky:(bf::Vfs&)assets level:(const std::string&)level {
    try{
        simd::float3 sun=standardMeshLighting.sunDirection;sun=simd_length(sun)>1e-4f?simd_normalize(sun):simd::float3{0,1,0};if(sun.y<0)sun=-sun;
        const auto reading=bf::SkyReading::of([self paintedSky:assets],sun,fog.color);
        cleanSkyBands.clear();for(const auto& c:reading.clear)cleanSkyBands.push_back(simd::float4{c.x,c.y,c.z,1});
        if(cleanSkyBands.size()!=90)return {};
        cleanZenith=reading.clear[85];cleanSky=true;
        std::cout<<"[clouds] "<<level<<": clean sky, painted cover "<<std::lround(reading.cover*100)<<"%"<<std::endl;
        return bf::cloudAmount(reading.cover);
    }catch(const std::exception& e){std::cerr<<"[clouds] "<<level<<": the sky box can't be read ("<<e.what()<<"), keeping it"<<std::endl;}
    cleanSky=false;return {};
}
- (void)drawCleanSky:(id<MTLRenderCommandEncoder>)enc camera:(const bf::M4&)camera projection:(const bf::M4&)proj {
    struct {simd::float4 right,up,forward,sun,sunColour,below;simd::float4 bands[90];} frame;
    static_assert(sizeof(frame)==96*16,"CleanSkyFrame");
    simd::float3 sun=standardMeshLighting.sunDirection;sun=simd_length(sun)>1e-4f?simd_normalize(sun):simd::float3{0,1,0};if(sun.y<0)sun=-sun;
    const simd::float3 light=[self cloudSunColour];
    frame.right=camera.columns[0]/proj.columns[0].x;frame.up=camera.columns[1]/proj.columns[1].y;frame.forward=camera.columns[2];
    frame.sun={sun.x,sun.y,sun.z,0};frame.sunColour={light.x,light.y,light.z,0};frame.below={fog.color.x,fog.color.y,fog.color.z,1};
    for(size_t i=0;i<90;++i)frame.bands[i]=cleanSkyBands[i];
    [enc setRenderPipelineState:cleanSkyPipeline];[enc setDepthStencilState:skyDepthState];
    [enc setVertexBytes:&frame length:sizeof(frame) atIndex:0];[enc setFragmentBytes:&frame length:sizeof(frame) atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}
// A mod's own clouds drawn as a volume, not as its flat layer.
- (BOOL)modCloudsAreVolumetric { return cloudTexture!=nil&&mapCloudDrawing==bf::CloudDrawing::Volumetric; }
- (simd::float3)cloudSunColour { return standardMeshLighting.diffuse*airLook.sunTint*(1.15f*bf::weatherLight(weatherLook).sun); } // less sun through rain and storm, warm at dawn
static void cloudRows(int count,const std::function<void(int)>& work){
    dispatch_apply(size_t(count),dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t z){work(int(z));});
}
// Volumetric: the field from the map's picture (hills and noise, made here once), as GPU textures.
- (BOOL)loadVolumetricClouds:(bf::Vfs&)assets picture:(const std::string&)path level:(const std::string&)level
                      ceiling:(float)ceiling amount:(const bf::CloudAmount&)amount {
    const auto started=std::chrono::steady_clock::now();
    try{
        const auto image=bf::decodeDDS(assets.read(path));
        if(image.width!=image.height||image.width==0){std::cout<<"[clouds] "<<level<<": none (the cloud picture isn't square)"<<std::endl;return NO;}
        cloudField=bf::CloudField::make([self cloudPictureAlpha:image],int(image.width),mapCloudLayer,ceiling,amount,bf::VolumetricCloudLook::noiseSize,cloudRows);
        [self uploadCloudField];
    }catch(const std::exception& e){std::cerr<<"[clouds] "<<level<<": "<<path<<": "<<e.what()<<std::endl;return NO;}
    [self startCloudField:level since:started];return YES;
}
// The same from Desert Combat Neo's picture, between the base and top its sky names (0.23.0).
- (BOOL)loadModVolumetricClouds:(const std::string&)level {
    const auto started=std::chrono::steady_clock::now();
    try{
        const auto& art=modExtensions->hudImages();const auto found=art.find(modSky.cloudImage);if(found==art.end())return NO;
        const auto image=bf::decodeDDS(found->second);if(image.width!=image.height||image.width==0)return NO;
        cloudField=bf::CloudField::between([self cloudPictureAlpha:image],int(image.width),modSky.cloud.tiling,{modSky.cloud.speed.x,modSky.cloud.speed.y},
            modSky.cloudAltitude->x,modSky.cloudAltitude->y,{},bf::VolumetricCloudLook::noiseSize,cloudRows);
        if(cloudField.hills.empty())return NO;
        cloudField.extinction*=modSky.opacity;
        [self uploadCloudField];
    }catch(const std::exception& e){std::cerr<<"[clouds] "<<level<<": the mod's layer: "<<e.what()<<std::endl;return NO;}
    [self startCloudField:level since:started];return YES;
}
- (std::vector<float>)cloudPictureAlpha:(const bf::Image&)image {
    std::vector<float> alpha(size_t(image.width)*image.height);
    for(size_t i=0;i<alpha.size();++i)alpha[i]=image.rgba[i*4+3]/255.f;
    return alpha;
}
- (void)uploadCloudField {
        const int size=cloudField.hillsSize,n=cloudField.noiseSize; // the picture laid out over several, so it doesn't repeat tile after tile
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
}
- (void)startCloudField:(const std::string&)level since:(std::chrono::steady_clock::time_point)started {
    cloudTargets[0]=cloudTargets[1]=nil;cloudHistoryValid=false;cloudInside=0;
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    std::cout<<"[clouds] "<<level<<": volumetric field made in "<<std::lround(ms)<<" ms (scale "<<cloudField.scale<<", one picture covers "
             <<std::lround(cloudField.tile)<<" m)"<<std::endl;
}
// Volumetric, each frame, after the solid world and the water: march the clouds into the reduced-size
// buffers on their own command buffer (committed now, so the GPU runs it before this frame's), then
// lay the result over the picture with the depth test (cloudCompositeFragment).
- (void)drawVolumetricClouds:(id<MTLRenderCommandEncoder>)enc camera:(const bf::M4&)camera projection:(const bf::M4&)proj width:(float)w height:(float)h {
    id<MTLCommandQueue> frameQueue=cloudQueue?:queue;cloudQueue=nil; // handed over for this one draw only
    if(!cloudHillsTexture||!cloudNoiseTexture||!cloudMarchPipeline||!cloudResolvePipeline||!cloudCompositePipeline)return;
    const float lastMs=cloudPassMs?cloudPassMs->exchange(-1.f):-1.f;
    cloudPace.after(cloudSteps<=0?32:cloudSteps,lastMs,32);
    const auto size=bf::cloudBuffer(int(w),int(h),cloudPace.divisor); // the lighter clouds on every device (0.19.0)
    if(!cloudTargets[0]||cloudTargets[0].width!=NSUInteger(size.width)||cloudTargets[0].height!=NSUInteger(size.height)){
        auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:size.width height:size.height mipmapped:NO];
        td.storageMode=MTLStorageModePrivate;td.usage=MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget;
        cloudTargets[0]=[device newTextureWithDescriptor:td];cloudTargets[1]=[device newTextureWithDescriptor:td];
        td.pixelFormat=MTLPixelFormatR16Float; // how far along each ray the cloud starts
        cloudDistances[0]=[device newTextureWithDescriptor:td];cloudDistances[1]=[device newTextureWithDescriptor:td];
        cloudCurrentDistance=[device newTextureWithDescriptor:td];td.pixelFormat=MTLPixelFormatRGBA16Float;cloudCurrent=[device newTextureWithDescriptor:td]; // this frame's raw clouds
        if(!cloudTargets[0]||!cloudTargets[1]||!cloudDistances[0]||!cloudDistances[1]||!cloudCurrent||!cloudCurrentDistance){cloudTargets[0]=cloudTargets[1]=nil;return;}
        cloudTarget=0;cloudHistoryValid=false; // a new size starts afresh, never stretched
        std::cout<<"[clouds] buffer "<<size.width<<"x"<<size.height<<" (1/"<<cloudPace.divisor<<" size), up to "<<size.steps<<" steps"<<std::endl;
    }
    const simd::float3 eye=camera.columns[3].xyz;
    simd::float3 sun=standardMeshLighting.sunDirection;sun=simd_length(sun)>1e-4f?simd_normalize(sun):simd::float3{0,1,0};
    if(sun.y<0)sun=-sun; // lit from where the sun is drawn
    const simd::float3 ambient=[self cloudAmbient]+simd::float3{.8f,.85f,1}*(weatherFlash*1.5f),sunColour=[self cloudSunColour]; // lightning lights them from inside
    simd::float4 frame[17];
    frame[0]=camera.columns[0]/proj.columns[0].x;frame[1]=camera.columns[1]/proj.columns[1].y;
    if(!cloudPassMs)cloudPassMs=std::make_shared<std::atomic<float>>(-1.f);
    cloudSteps=cloudSteps<=0?size.steps:bf::cloudStepsAfter(cloudSteps,lastMs,size.steps); // fewer while the pass is slow
    frame[2]=camera.columns[2];frame[2].w=float(cloudSteps);
    frame[3]={eye.x,eye.y,eye.z,surfaceState.x};
    frame[4]=cloudPrevBasis[0];frame[5]=cloudPrevBasis[1];frame[6]=cloudPrevBasis[2];
    using Look=bf::VolumetricCloudLook;
    const float elapsed=surfaceState.x-cloudPrevTime;cloudPrevTime=surfaceState.x; // how far the wind has carried them since (OpenBF42 248)
    const bool fresh=!cloudHistoryValid||elapsed<0||elapsed>1||bf::cloudCameraJumped(simd_distance(eye,cloudPrevEye)); // a reset, a rewind, or a respawn
    frame[6].w=fresh?1.f:Look::historyShare; // all of this frame when fresh
    frame[15]={cloudPrevEye.x,cloudPrevEye.y,cloudPrevEye.z,fresh?0.f:elapsed};cloudPrevEye=eye;
    float ownFarSide=0; // the player's vehicle, from its cockpit or from behind: the clouds stay behind all of it
    if(!snapshotCamera&&demoTarget.empty()&&jeepWorld&&jeepWorld->driving())if(const auto model=jeepWorld->drivenModel()){
        auto& graph=jeepWorld->dynamics(*model).graph;auto& root=graph.nodes.front()->object;
        ownFarSide=simd_distance(eye,root.worldPosition())+root.boundingRadius(graph.context)+2; // + 2 m, as for the player's ride
    }
    frame[7]={sun.x,sun.y,sun.z,cloudField.extinction};
    const auto offset=bf::cloudSubPixelOffset(cloudFrame); // the rays' move within their pixel this frame
    frame[16]={offset[0]*2/float(size.width),offset[1]*2/float(size.height),0,0};
    frame[8]={sunColour.x,sunColour.y,sunColour.z,float(cloudFrame++%4096)};
    frame[9]={ambient.x,ambient.y,ambient.z,0};
    frame[10]={cloudField.bottom(),cloudField.top(),cloudField.fadeStart,cloudField.fadeEnd};
    frame[11]={cloudField.hillsPeriod,cloudField.driftX,cloudField.driftZ,cloudField.clearShare};
    frame[12]={cloudField.shapePeriod,cloudField.detailPeriod,cloudField.clearPeriod,cloudField.thickness()};
    frame[13]={cloudField.fill,cloudField.fillPeriod,cloudInside,bf::cloudClearAround(ownFarSide)};
    const float n=sceneDepthNear,m=1-n; // the clouds' depth goes straight into the buffer, past the viewport's range
    frame[14]={n*proj.columns[2].w+m*proj.columns[2].z,proj.columns[2].w,n*proj.columns[3].w+m*proj.columns[3].z,proj.columns[3].w};
    cloudPrevBasis[0]=camera.columns[0]*proj.columns[0].x;cloudPrevBasis[1]=camera.columns[1]*proj.columns[1].y;cloudPrevBasis[2]=camera.columns[2];
    const int write=cloudTarget^1; // the other buffer holds last frame's clouds
    auto into=[](id<MTLTexture> light,id<MTLTexture> distance){
        auto pass=[MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture=light;pass.colorAttachments[0].loadAction=MTLLoadActionDontCare;pass.colorAttachments[0].storeAction=MTLStoreActionStore;
        pass.colorAttachments[1].texture=distance;pass.colorAttachments[1].loadAction=MTLLoadActionDontCare;pass.colorAttachments[1].storeAction=MTLStoreActionStore;
        return pass;
    };
    auto command=[frameQueue commandBuffer];command.label=@"Volumetric clouds";
    auto march=[command renderCommandEncoderWithDescriptor:into(cloudCurrent,cloudCurrentDistance)]; // this frame's raw clouds
    [march setRenderPipelineState:cloudMarchPipeline];
    [march setVertexBytes:frame length:sizeof(frame) atIndex:0];[march setFragmentBytes:frame length:sizeof(frame) atIndex:0];
    [march setFragmentTexture:cloudHillsTexture atIndex:0];[march setFragmentTexture:cloudNoiseTexture atIndex:1];
    { // the planes' holes: every aircraft's path (bots' and the player's), the pieces nearest the eye
        const double now=CACurrentMediaTime();
        if(jeepWorld){for(size_t model=0;model<jeepWorld->modelCount();++model)
            if(!jeepWorld->modelRemoved(model)&&jeepWorld->modelIsAircraft(model))cloudWakes.add(model,jeepWorld->modelWorld(model,0).columns[3].xyz,now);}
        else if(remoteLevel&&remoteLevel->remoteWorld()) // online: the same world places, by registry number
            for(const auto& [id,at]:remoteLevel->remoteWorld()->aircraftPositions())cloudWakes.add(id,at,now);
        if(cloudWakes.trails()!=cloudWakeTrailsLogged){cloudWakeTrailsLogged=cloudWakes.trails();std::cout<<"[clouds] planes' holes: "<<cloudWakeTrailsLogged<<" aircraft"<<std::endl;}
        cloudWakes.forget(now);
        struct {simd::float4 count,a[16],b[16];} wakes{};
        const auto pieces=!bf::clientSwitches().cloudHoles?std::vector<bf::CloudWakeSegment>{}:cloudWakes.segments(now,cloudField.bottom(),cloudField.top(),eye,8); // the march looks at 8 at most
        wakes.count.x=float(pieces.size());
        for(size_t i=0;i<pieces.size();++i){
            const auto& w=pieces[i];wakes.a[i]={w.a.x,w.a.y,w.a.z,w.radius};wakes.b[i]={w.b.x,w.b.y,w.b.z,w.strength};
        }
        [march setFragmentBytes:&wakes length:sizeof(wakes) atIndex:1];
    }
    [march drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[march endEncoding];
    auto resolve=[command renderCommandEncoderWithDescriptor:into(cloudTargets[write],cloudDistances[write])]; // over the last frames', steadied
    [resolve setRenderPipelineState:cloudResolvePipeline];
    [resolve setVertexBytes:frame length:sizeof(frame) atIndex:0];[resolve setFragmentBytes:frame length:sizeof(frame) atIndex:0];
    [resolve setFragmentTexture:cloudCurrent atIndex:0];[resolve setFragmentTexture:cloudCurrentDistance atIndex:1];
    [resolve setFragmentTexture:cloudTargets[cloudTarget] atIndex:2];[resolve setFragmentTexture:cloudDistances[cloudTarget] atIndex:3];
    [resolve drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[resolve endEncoding];
    const auto passMs=cloudPassMs;const int steps=cloudSteps;
    [command addCompletedHandler:^(id<MTLCommandBuffer> done){const double s=done.GPUEndTime-done.GPUStartTime;passMs->store(float(s*1000));openbf42CloudGpu(done.GPUStartTime,done.GPUEndTime,steps);}];
    cloudFrameCommand=command;
    [command commit];
    cloudTarget=write;cloudHistoryValid=true;
    [enc setRenderPipelineState:cloudCompositePipeline];[enc setDepthStencilState:transparentDepthState];[enc setCullMode:MTLCullModeNone];
    [enc setVertexBytes:frame length:sizeof(frame) atIndex:0];[enc setFragmentBytes:frame length:sizeof(frame) atIndex:20];
    [enc setFragmentTexture:cloudTargets[write] atIndex:20];[enc setFragmentTexture:cloudDistances[write] atIndex:21]; // slots nothing else uses
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}
