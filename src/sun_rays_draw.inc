// SPDX-License-Identifier: GPL-3.0-or-later
// Sun rays (0.15.0, sun_rays.hpp): through gaps in the clouds, trees and buildings. Part of
// @implementation Renderer (iOS). Each frame: the sun's place is worked out; while the world is drawn
// the sky's pixels are marked (sunRayMaskFragment, where the depth test leaves only the sky); after
// the frame a quarter-size pass walks from each pixel toward the sun through that mark and the
// volumetric clouds' light (sunRayFragment); the next frame lays those rays over the world, moved
// with the sun (sunRayCompositeFragment). Nothing of it runs while the sun is out of sight.
- (void)makeSunRayPipelines:(id<MTLLibrary>)lib {
    NSError* error=nil;
    auto mark=[MTLRenderPipelineDescriptor new];mark.rasterSampleCount=worldSamples;
    mark.vertexFunction=[lib newFunctionWithName:@"sunRayVertex"];mark.fragmentFunction=[lib newFunctionWithName:@"sunRayMaskFragment"];
    mark.colorAttachments[0].pixelFormat=clientColorFormat;mark.colorAttachments[0].writeMask=MTLColorWriteMaskNone;
    mark.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
    sunRayMaskPipeline=[device newRenderPipelineStateWithDescriptor:mark error:&error];
    auto walk=[MTLRenderPipelineDescriptor new];
    walk.vertexFunction=mark.vertexFunction;walk.fragmentFunction=[lib newFunctionWithName:@"sunRayFragment"];
    walk.colorAttachments[0].pixelFormat=MTLPixelFormatR16Float;
    NSError* markError=error;error=nil; // without the mark, the rays through cloud gaps still need the rest
    sunRayPipeline=[device newRenderPipelineStateWithDescriptor:walk error:&error];
    auto lay=[MTLRenderPipelineDescriptor new];lay.rasterSampleCount=worldSamples;
    lay.vertexFunction=mark.vertexFunction;lay.fragmentFunction=[lib newFunctionWithName:@"sunRayCompositeFragment"];
    lay.colorAttachments[0].pixelFormat=clientColorFormat;lay.colorAttachments[0].blendingEnabled=YES;
    lay.colorAttachments[0].sourceRGBBlendFactor=MTLBlendFactorOne;lay.colorAttachments[0].destinationRGBBlendFactor=MTLBlendFactorOne;
    lay.colorAttachments[0].writeMask=MTLColorWriteMaskRed|MTLColorWriteMaskGreen|MTLColorWriteMaskBlue;
    lay.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
    if(sunRayPipeline)sunRayCompositePipeline=[device newRenderPipelineStateWithDescriptor:lay error:&error];
    auto marking=[MTLDepthStencilDescriptor new];marking.depthCompareFunction=MTLCompareFunctionGreaterEqual;marking.depthWriteEnabled=NO;
    sunRayMaskDepthState=[device newDepthStencilStateWithDescriptor:marking];
    if(!sunRayPipeline||!sunRayCompositePipeline||!sunRayMaskDepthState){ // no rays at all, the rest as ever
        sunRayMaskPipeline=sunRayPipeline=sunRayCompositePipeline=nil;
        std::cout<<"[sun rays] not available: "<<(error?error.localizedDescription.UTF8String:"no depth state")<<std::endl;
    }else if(!sunRayMaskPipeline)std::cout<<"[sun rays] through cloud gaps only (the sky can't be marked: "
        <<(markError?markError.localizedDescription.UTF8String:"no pipeline")<<")"<<std::endl;
}
// Before the frame's main pass: the sky's mark cleared, when the rays are wanted (as last frame found).
- (void)prepareSunRays:(id<MTLCommandBuffer>)command width:(NSUInteger)width height:(NSUInteger)height {
    sunRaysMasking=sunRaysMasked=NO;
    if(!sunRaysWanted||!sunRayCompositePipeline||width<32||height<32){sunRaysReady=NO;return;}
    const bool full=sunRayMaskPipeline!=nil; // else through the cloud gaps only: no mark
    if(!sunRayLight||sunRayLight.width!=width/4||sunRayLight.height!=height/4){
        auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR16Float width:width/4 height:height/4 mipmapped:NO];
        td.storageMode=MTLStorageModePrivate;td.usage=MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget;
        sunRayLight=[device newTextureWithDescriptor:td];sunRaysReady=NO;
        if(!sunRayLight)return;
    }
    const NSUInteger mw=(width+1)/2,mh=(height+1)/2;
    if(full&&(!sunRayMask||sunRayMask.width!=mw||sunRayMask.height!=mh)){
        auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm width:mw height:mh mipmapped:NO];
        td.storageMode=MTLStorageModePrivate;td.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite|MTLTextureUsageRenderTarget;
        sunRayMask=[device newTextureWithDescriptor:td];sunRaysReady=NO;
        if(!sunRayMask)return;
    }
    sunRayAspect=float(width)/float(height);
    if(!full){sunRaysMasking=YES;return;} // nothing to clear
    auto pass=[MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture=sunRayMask;pass.colorAttachments[0].loadAction=MTLLoadActionClear;
    pass.colorAttachments[0].clearColor=MTLClearColorMake(0,0,0,0);pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    auto clear=[command renderCommandEncoderWithDescriptor:pass];clear.label=@"Sun rays: the sky's mark cleared";[clear endEncoding];
    sunRaysMasking=YES;
}
// This frame's sun on the screen and how much of the rays show; marks the sky when they're wanted.
- (void)markSunRaySky:(id<MTLRenderCommandEncoder>)enc camera:(const bf::M4&)camera projection:(const bf::M4&)proj active:(bool)active {
    sunRayShow=0;
    const bf::SunRayKind kind=bf::sunRayKind(sunRayMaskPipeline!=nil,mapCloudDrawing==bf::CloudDrawing::Volumetric);
    if(active&&kind!=bf::SunRayKind::None&&openbf42SunRays()&&bf::clientSwitches().sunRays&&!modSky.flareImage.empty()&&modSky.sun.y>0){ // a sun to look at (the flare's: the painted one)
        const float z=simd_dot(camera.columns[2].xyz,modSky.sun);
        if(z>.05f){
            const simd::float2 ndc={simd_dot(camera.columns[0].xyz,modSky.sun)*proj.columns[0].x/z,simd_dot(camera.columns[1].xyz,modSky.sun)*proj.columns[1].y/z};
            sunRayShow=bf::sunRayReach(ndc,z)*(1-std::clamp(weatherLook.overcast,0.f,1.f));sunRayNow=bf::sunRayScreen(ndc);
            if(kind==bf::SunRayKind::CloudGaps&&completedSunSequence)sunRayShow*=sunVisible; // a hill or a roof in front hides them (no mark to)
        }
    }
    sunRaysWanted=sunRayShow>0;
    if(!sunRaysMasking||!sunRaysWanted)return;
    if(kind==bf::SunRayKind::CloudGaps){sunRaysMasked=YES;return;} // the open sky is found when they're laid over it
    [enc setRenderPipelineState:sunRayMaskPipeline];[enc setDepthStencilState:sunRayMaskDepthState];[enc setCullMode:MTLCullModeNone];
    [enc setFragmentTexture:sunRayMask atIndex:0];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    sunRaysMasked=YES;
}
// Last frame's rays over this one, moved with the sun; warm at dawn.
- (void)laySunRays:(id<MTLRenderCommandEncoder>)enc {
    if(!sunRaysReady||!(sunRayShow>0)||!sunRayCompositePipeline)return;
    const simd::float3 c=simd::float3{1,.93f,.8f}*airLook.sunTint*(.5f*sunRayShow);
    const struct {simd::float4 colour,shift;} lay={{c.x,c.y,c.z,1},{sunRayThen.x-sunRayNow.x,sunRayThen.y-sunRayNow.y,0,0}};
    const bool gaps=!sunRayMaskPipeline; // over the open sky between the clouds alone, where nothing was drawn
    [enc setRenderPipelineState:sunRayCompositePipeline];[enc setDepthStencilState:gaps?sunRayMaskDepthState:skyDepthState];[enc setCullMode:MTLCullModeNone];
    [enc setFragmentBytes:&lay length:sizeof(lay) atIndex:0];[enc setFragmentTexture:sunRayLight atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}
// After the frame's main pass: the walk toward the sun, for the next frame.
- (void)finishSunRays:(id<MTLCommandBuffer>)command {
    if(!sunRaysMasked){sunRaysReady=NO;return;}
    sunRaysMasked=sunRaysMasking=NO;
    const bool clouds=mapCloudDrawing==bf::CloudDrawing::Volumetric&&cloudHistoryValid&&cloudTargets[cloudTarget];
    auto pass=[MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture=sunRayLight;pass.colorAttachments[0].loadAction=MTLLoadActionDontCare;pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    auto enc=[command renderCommandEncoderWithDescriptor:pass];enc.label=@"Sun rays";
    const struct {simd::float4 sun,march;} frame={{sunRayNow.x,sunRayNow.y,sunRayAspect,sunRayMaskPipeline?0.f:1.f},{24,.75f,.96f,clouds?1.f:0.f}};
    [enc setRenderPipelineState:sunRayPipeline];[enc setFragmentBytes:&frame length:sizeof(frame) atIndex:0];
    [enc setFragmentTexture:(sunRayMaskPipeline?sunRayMask:whiteTexture) atIndex:0];[enc setFragmentTexture:(clouds?cloudTargets[cloudTarget]:whiteTexture) atIndex:1];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[enc endEncoding];
    sunRayThen=sunRayNow;sunRaysReady=YES;
}
