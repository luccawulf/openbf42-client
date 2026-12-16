// SPDX-License-Identifier: GPL-3.0-or-later
// Five far-depth samples around the solar disc use the scene's real depth
// buffer (including visible cutout geometry). Only consume completed GPU
// results; never stall the game thread to read a query.
- (void)prepareSunQuery:(MTLRenderPassDescriptor*)pass command:(id<MTLCommandBuffer>)command {
    activeSunQuery=-1;
    if(!opticsTexture&&(!night||![self gogglesActive]))return;
    for(int i=0;i<3;++i){
        auto& slot=sunQueries[i];
        if(!slot.command)continue;
        if(slot.command.status==MTLCommandBufferStatusCompleted){
            if(slot.issued&&slot.sequence>completedSunSequence){
                const auto* samples=static_cast<const uint64_t*>(slot.buffer.contents);
                unsigned visible=0;
                for(unsigned j=0;j<5;++j)visible+=samples[j]!=0;
                if(slot.goggles){
                    goggleGlare=0;
                    for(unsigned j=0;j<slot.exposure.size();++j)
                        if(samples[j])goggleGlare=std::max(goggleGlare,slot.exposure[j]);
                    glareForward=slot.forward;
                }
                else sunVisible=float(visible)/5;
                lastSunEye=slot.eye;completedSunSequence=slot.sequence;
            }
            slot.command=nil;
        }else if(slot.command.status==MTLCommandBufferStatusError)slot.command=nil;
    }
    for(int i=0;i<3;++i){
        auto& slot=sunQueries[i];
        if(slot.command)continue;
        if(!slot.buffer)slot.buffer=[device newBufferWithLength:std::max<size_t>(5,bf::goggleExposureBands)*sizeof(uint64_t) options:MTLResourceStorageModeShared];
        if(!slot.buffer)return;
        memset(slot.buffer.contents,0,std::max<size_t>(5,bf::goggleExposureBands)*sizeof(uint64_t));
        slot.sequence=++sunSequence;slot.command=command;slot.issued=false;slot.goggles=false;
        activeSunQuery=i;pass.visibilityResultBuffer=slot.buffer;return;
    }
}
- (simd::float4)skyLayerAt:(bf::V3)eye {
    const auto& c=modSky.cloud;
    if(!cloudTexture)return {0,0,0,0};
    const float frequency=c.tiling/(12*c.height);
    return {std::remainder(eye.x*frequency+c.speed.x*surfaceState.x,1.f),
            std::remainder(eye.z*frequency+c.speed.y*surfaceState.x,1.f),(c.height-eye.y)*frequency,modSky.opacity};
}
- (void)drawModClouds:(id<MTLRenderCommandEncoder>)enc camera:(const bf::M4&)camera projection:(const bf::M4&)proj {
    if(!cloudTexture)return;
    const simd::float4 frame[]={camera.columns[0]/proj.columns[0].x,camera.columns[1]/proj.columns[1].y,
                               camera.columns[2],[self skyLayerAt:camera.columns[3].xyz]};
    [enc setRenderPipelineState:cloudPipeline];[enc setDepthStencilState:skyDepthState];
    [enc setVertexBytes:frame length:sizeof(frame) atIndex:0];[enc setFragmentBytes:frame length:sizeof(frame) atIndex:0];
    [enc setFragmentTexture:cloudTexture atIndex:0];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}
- (void)drawModFlare:(id<MTLRenderCommandEncoder>)enc camera:(const bf::M4&)camera
          projection:(const bf::M4&)proj width:(float)width height:(float)height opacity:(float)opacity {
    if(!opticsTexture)return;
    const bf::V3 eye=camera.columns[3].xyz;
    const float z=simd_dot(camera.columns[2].xyz,modSky.sun);
    if(z<=0)return;
    const bf::V2 sun={simd_dot(camera.columns[0].xyz,modSky.sun)*proj.columns[0].x/z,
                      simd_dot(camera.columns[1].xyz,modSky.sun)*proj.columns[1].y/z};
    const float edge=std::max(std::abs(sun.x),std::abs(sun.y));
    if(edge>=1)return;
    if(activeSunQuery>=0){
        auto& slot=sunQueries[activeSunQuery];slot.eye=eye;slot.issued=true;
        const bf::V2 solarRadius={.003f*proj.columns[0].x,.003f*proj.columns[1].y};
        const bf::V2 pixel={2/width,2/height};
        [enc setTriangleFillMode:MTLTriangleFillModeFill];[enc setCullMode:MTLCullModeNone];
        [enc setRenderPipelineState:clearDepthPipeline];[enc setDepthStencilState:transparentDepthState];
        const bf::V2 taps[]={{0,0},{1,0},{-1,0},{0,1},{0,-1}};
        for(unsigned i=0;i<5;++i){
            const auto p=sun+taps[i]*solarRadius;
            HudVertex tri[3]={};
            tri[0].position={p.x-pixel.x,p.y-pixel.y,1e-10f,1};
            tri[1].position={p.x+pixel.x,p.y-pixel.y,1e-10f,1};
            tri[2].position={p.x,p.y+pixel.y,1e-10f,1};
            [enc setVisibilityResultMode:MTLVisibilityResultModeBoolean offset:i*sizeof(uint64_t)];
            [enc setVertexBytes:tri length:sizeof(tri) atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        }
        [enc setVisibilityResultMode:MTLVisibilityResultModeDisabled offset:0];
    }
    if(opacity<=0)return; // the probes only (the sun rays use them)
    if(sunVisible<=0||!completedSunSequence||simd_distance_squared(eye,lastSunEye)>625)return;
    const auto layer=[self skyLayerAt:eye];
    struct {simd::float2 cloudUV;float cloudOpacity,volumetric;simd::float2 sunUV,unused;} sample={};
    if(cloudTexture&&![self modCloudsAreVolumetric]&&layer.z>0){
        sample.cloudUV=layer.xy+modSky.sun.xz*(layer.z/modSky.sun.y);
        sample.cloudOpacity=layer.w*simd_smoothstep(.12f,.38f,modSky.sun.y);
    }
    id<MTLTexture> volumetric=whiteTexture;simd::float3 tint={1,1,1};float clearSky=1;
#if TARGET_OS_IPHONE
    // 0.15.0: behind the volumetric clouds (their light's transmittance where the sun is), none in rain
    // or storms (their grey sky), warm at dawn.
    if(mapCloudDrawing==bf::CloudDrawing::Volumetric&&cloudHistoryValid&&cloudTargets[cloudTarget]){
        volumetric=cloudTargets[cloudTarget];sample.volumetric=1;sample.sunUV={sun.x*.5f+.5f,.5f-sun.y*.5f};
    }
    clearSky=1-std::clamp(weatherLook.overcast,0.f,1.f);tint=airLook.sunTint;
#endif
    if(clearSky<=0)return;
    [enc setRenderPipelineState:opticsPipeline];[enc setDepthStencilState:skyDepthState];[enc setCullMode:MTLCullModeNone];
    [enc setFragmentBytes:&sample length:sizeof(sample) atIndex:0];
    [enc setFragmentTexture:opticsTexture atIndex:0];[enc setFragmentTexture:(cloudTexture?:whiteTexture) atIndex:1];[enc setFragmentTexture:volumetric atIndex:2];
    const float alpha=opacity*modSky.intensity*sunVisible*std::min(1.f,(1-edge)/.15f)*clearSky;
    for(const auto& element:modSky.elements){
        // Radii are proportions of viewport height. The same circular image
        // stays round in narrow and ultrawide windows.
        const bf::V2 center=sun*element.position;
        const bf::V2 radius=element.size*bf::V2{height/width,1}*.055f;
        const float u=float(element.cell%modSky.columns),v=float(element.cell/modSky.columns);
        MenuVertex vertices[6];unsigned ix=0;
        for(const auto corner:{bf::V2{0,0},bf::V2{1,0},bf::V2{1,1},bf::V2{0,0},bf::V2{1,1},bf::V2{0,1}}){
            auto& vert=vertices[ix++];const auto p=center+radius*bf::V2{corner.x*2-1,1-corner.y*2};
            vert.position={p.x,p.y,0,1};vert.color=element.color;vert.color.xyz*=tint;vert.color.w*=alpha;
            vert.uv={(u+corner.x)/modSky.columns,(v+corner.y)/modSky.rows,0,0};
        }
        [enc setVertexBytes:vertices length:sizeof(vertices) atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    }
}
