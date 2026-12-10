// SPDX-License-Identifier: GPL-3.0-or-later
// Ray-traced water reflections on iOS (0.19.0): the static world (terrain and the buildings that never move)
// built once per map for the GPU's ray tracing, and each frame a quarter-size picture of what the sea mirrors.
// Only where the GPU traces rays in hardware (Apple family 9) and Reflections is Ray-traced with Enhanced water.
// Part of @implementation Renderer. docs/superpowers/specs/2026-12-06-ios-raytraced-water-reflections-design.md
#include "water_reflection.hpp"
#include "water_reflection_shader.hpp"

// Each frame, before the water is drawn: the quarter-size picture of what the sea mirrors, with its mips,
// in its own command buffer on the frame's queue (as the clouds' passes). NO when there is nothing to trace.
- (BOOL)traceWaterReflections:(const bf::M4&)camera projection:(const bf::M4&)proj width:(float)w height:(float)h
                     fogRange:(simd::float4)fogRange fogColor:(simd::float4)fogColor {
    if(!reflectionWorld||!bf::clientSwitches().reflections)return NO;
    if(!reflectionTracePipeline){ // the Metal 3.1 library, made on the first frame that needs it
        if(@available(iOS 17.0,*)){
            NSError* error=nil;auto options=[MTLCompileOptions new];options.languageVersion=MTLLanguageVersion3_1;
            id<MTLLibrary> library=[device newLibraryWithSource:@(bf::waterReflectionShader) options:options error:&error];
            id<MTLFunction> kernel=library?[library newFunctionWithName:@"waterReflectionKernel"]:nil;
            if(kernel)reflectionTracePipeline=[device newComputePipelineStateWithFunction:kernel error:&error];
            if(!reflectionTracePipeline){
                std::cout<<"[reflections] trace kernel: "<<(error?error.localizedDescription.UTF8String:"missing")<<std::endl;
                reflectionWorld=nil;return NO; // never tried again on this map
            }
        }else{reflectionWorld=nil;return NO;}
    }
    const auto size=bf::reflectionPicture(int(w),int(h));
    if(!reflectionPicture||reflectionPicture.width!=NSUInteger(size.width)||reflectionPicture.height!=NSUInteger(size.height)){
        auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:size.width height:size.height mipmapped:YES];
        td.storageMode=MTLStorageModePrivate;td.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite;
        reflectionPicture=[device newTextureWithDescriptor:td];
        if(!reflectionPicture)return NO;
    }
    struct {simd::float4 right,up,forward,eye,fogRange,fogColor,tint,info;} frame;
    const simd::float3 eye=camera.columns[3].xyz;
    frame.right=camera.columns[0]/proj.columns[0].x;frame.up=camera.columns[1]/proj.columns[1].y;frame.forward=camera.columns[2];
    frame.eye={eye.x,eye.y,eye.z,sea};frame.fogRange=fogRange;frame.fogColor=fogColor;frame.tint={1,1,1,1};
    frame.info={fog.viewDistance>0?fog.viewDistance:extent*1.5f,float(reflectionTerrainGeometry),extent,0};
    id<MTLCommandQueue> frameQueue=cloudQueue?:queue; // a backdrop's frame comes from the handed-over queue (left for the clouds)
    id<MTLCommandBuffer> command=[frameQueue commandBuffer];command.label=@"Water reflections";
    id<MTLComputeCommandEncoder> trace=[command computeCommandEncoder];[trace setComputePipelineState:reflectionTracePipeline];
    [trace setBytes:&frame length:sizeof(frame) atIndex:0];[trace setAccelerationStructure:reflectionWorld atBufferIndex:1];
    [trace setBuffer:reflectionColours offset:0 atIndex:2];[trace setBuffer:reflectionFirstTriangle offset:0 atIndex:3];
    [trace setTexture:terrainTexture?:whiteTexture atIndex:0];[trace setTexture:reflectionPicture atIndex:1];
    [trace dispatchThreadgroups:MTLSizeMake((size.width+7)/8,(size.height+7)/8,1) threadsPerThreadgroup:MTLSizeMake(8,8,1)];
    [trace endEncoding];
    id<MTLBlitCommandEncoder> mips=[command blitCommandEncoder];if(reflectionPicture.mipmapLevelCount>1)[mips generateMipmapsForTexture:reflectionPicture];[mips endEncoding];
    [command addCompletedHandler:^(id<MTLCommandBuffer> done){openbf42ReflectionGpu(done.GPUEndTime-done.GPUStartTime);}];
    [command commit];
    return YES;
}
// At map load: one compacted acceleration structure, and each building triangle's colour as the world draws it.
// Any failure leaves every reflection ivar nil, and the map plays with the sky reflection.
- (void)buildWaterReflections:(const bf::Terrain&)t {
    reflectionWorld=nil;reflectionColours=reflectionFirstTriangle=nil;reflectionTerrainGeometry=-1;
    const bool sea=!t.finiteWater&&bf::WaterSurface::hasVisibleCells(t);
    const auto state=bf::reflectionState(openbf42RayTracedReflectionsAvailable(),openbf42ReflectionChoice(),openbf42EnhancedWater(),sea);
    if(state!=bf::ReflectionState::On){std::cout<<"[reflections] "<<t.name<<": "<<bf::reflectionOffReason(state)<<std::endl;return;}
    auto fail=[&](const std::string& why){
        reflectionWorld=nil;reflectionColours=reflectionFirstTriangle=nil;reflectionTerrainGeometry=-1;
        std::cout<<"[reflections] "<<t.name<<": "<<why<<std::endl;
    };
    if(!reflectionColourPipeline){fail("no colour pipeline");return;}
    const CFAbsoluteTime started=CFAbsoluteTimeGetCurrent();
    NSMutableArray<MTLAccelerationStructureTriangleGeometryDescriptor*>* geometries=[NSMutableArray array];
    struct Coloured {const DrawBatch* batch;NSUInteger triangles;bool indexed,lightmapped;uint32_t first;};
    std::vector<Coloured> coloured; // the geometries that take their colour from reflectionColourKernel
    std::vector<uint32_t> firsts;uint32_t entries=0;uint64_t terrainTriangles=0,buildingTriangles=0;
    auto add=[&](id<MTLBuffer> vertices,NSUInteger stride,id<MTLBuffer> indices,NSUInteger triangles){
        auto g=[MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
        g.vertexBuffer=vertices;g.vertexStride=stride;g.indexBuffer=indices;g.indexType=MTLIndexTypeUInt32;
        g.triangleCount=triangles;g.opaque=YES;[geometries addObject:g];
    };
    if(!t.landscape){ // the heightmap: the map's own tile, at most 512 x 512 cells
        const uint32_t step=bf::reflectionTerrainStep(t.side),cells=t.side/step;const float cell=t.worldSize/t.side*step;
        std::vector<float> positions;positions.reserve(size_t(cells+1)*(cells+1)*3);
        for(uint32_t z=0;z<=cells;++z)for(uint32_t x=0;x<=cells;++x)
            positions.insert(positions.end(),{x*cell-t.worldSize/2,t.renderHeight(int(x*step),int(z*step)),z*cell-t.worldSize/2});
        std::vector<uint32_t> indices;indices.reserve(size_t(cells)*cells*6);
        for(uint32_t z=0;z<cells;++z)for(uint32_t x=0;x<cells;++x){ // the drawn terrain's diagonals
            const uint32_t a=z*(cells+1)+x,b=a+1,c=a+cells+1,d=c+1;
            if((x+z)%2==0)indices.insert(indices.end(),{a,c,d,a,d,b});else indices.insert(indices.end(),{a,c,b,b,c,d});
        }
        id<MTLBuffer> v=[device newBufferWithBytes:positions.data() length:positions.size()*sizeof(float) options:MTLResourceStorageModeShared];
        id<MTLBuffer> i=[device newBufferWithBytes:indices.data() length:indices.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
        if(!v||!i){fail("cannot allocate the terrain");return;}
        reflectionTerrainGeometry=int(geometries.count);terrainTriangles=indices.size()/3;
        add(v,3*sizeof(float),i,indices.size()/3);firsts.push_back(0);
    }
    auto addColoured=[&](const DrawBatch& batch,bool indexed,bool lightmapped){
        const NSUInteger triangles=batch.count/3;if(!triangles||!batch.vertices||(indexed&&!batch.indices))return;
        add(batch.vertices,sizeof(Vertex),indexed?batch.indices:nil,triangles);
        coloured.push_back({&batch,triangles,indexed,lightmapped,entries});firsts.push_back(entries);
        entries+=uint32_t(triangles);buildingTriangles+=triangles;
    };
    for(const auto& part:landscapeBatches)addColoured(part,false,false); // a mesh landscape stands in for the heightmap
    // Every StandardMesh part alpha-tests at 0 (scene.cpp), which only drops clear texels: those count as solid.
    for(const auto& batch:batches)if(!batch.transparent&&!(batch.alphaTest&&batch.alphaTestRef>0)&&!batch.treeSway)addColoured(batch,true,objectLightmaps!=nil);
    if(!geometries.count){fail("nothing to reflect");return;}
    auto descriptor=[MTLPrimitiveAccelerationStructureDescriptor descriptor];descriptor.geometryDescriptors=geometries;
    const MTLAccelerationStructureSizes sizes=[device accelerationStructureSizesWithDescriptor:descriptor];
    id<MTLAccelerationStructure> built=[device newAccelerationStructureWithSize:sizes.accelerationStructureSize];
    id<MTLBuffer> scratch=[device newBufferWithLength:std::max<NSUInteger>(sizes.buildScratchBufferSize,16) options:MTLResourceStorageModePrivate];
    id<MTLBuffer> compactedSize=[device newBufferWithLength:sizeof(uint32_t) options:MTLResourceStorageModeShared];
    reflectionColours=[device newBufferWithLength:std::max<NSUInteger>(entries,1)*sizeof(uint32_t) options:MTLResourceStorageModePrivate];
    reflectionFirstTriangle=[device newBufferWithBytes:firsts.data() length:firsts.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
    if(!built||!scratch||!compactedSize||!reflectionColours||!reflectionFirstTriangle){fail("out of memory for "+std::to_string(sizes.accelerationStructureSize>>20)+" MB");return;}
    id<MTLCommandBuffer> command=[queue commandBuffer];command.label=@"Reflections: build";
    id<MTLAccelerationStructureCommandEncoder> building=[command accelerationStructureCommandEncoder];
    [building buildAccelerationStructure:built descriptor:descriptor scratchBuffer:scratch scratchBufferOffset:0];
    [building writeCompactedAccelerationStructureSize:built toBuffer:compactedSize offset:0];[building endEncoding];
    // Each building triangle's colour: its texture and its light, as lightmapFragment draws it.
    id<MTLComputeCommandEncoder> colours=[command computeCommandEncoder];[colours setComputePipelineState:reflectionColourPipeline];
    [colours setBuffer:reflectionColours offset:0 atIndex:3];
    [colours setTexture:objectLightmaps?:emptyLayers atIndex:2];[colours setTexture:lightmapPalette?:whiteTexture atIndex:3];
    const NSUInteger width=reflectionColourPipeline.threadExecutionWidth;
    for(const auto& c:coloured){
        const simd::uint4 info={c.first,c.indexed?1u:0u,uint32_t(c.triangles),c.lightmapped?1u:0u};
        [colours setBuffer:c.batch->vertices offset:0 atIndex:0];[colours setBuffer:c.indexed?c.batch->indices:c.batch->vertices offset:0 atIndex:1];
        [colours setBytes:&info length:sizeof(info) atIndex:2];[colours setTexture:c.batch->texture?:whiteTexture atIndex:0];
        [colours dispatchThreadgroups:MTLSizeMake((c.triangles+width-1)/width,1,1) threadsPerThreadgroup:MTLSizeMake(width,1,1)];
    }
    [colours endEncoding];[command commit];[command waitUntilCompleted];
    if(command.status!=MTLCommandBufferStatusCompleted){fail(std::string("build failed: ")+(command.error?command.error.localizedDescription.UTF8String:"unknown"));return;}
    const uint32_t compact=*static_cast<const uint32_t*>(compactedSize.contents);
    id<MTLAccelerationStructure> small=[device newAccelerationStructureWithSize:compact];
    if(!small){fail("out of memory for the compacted structure");return;}
    command=[queue commandBuffer];command.label=@"Reflections: compact";building=[command accelerationStructureCommandEncoder];
    [building copyAndCompactAccelerationStructure:built toAccelerationStructure:small];[building endEncoding];
    [command commit];[command waitUntilCompleted];
    if(command.status!=MTLCommandBufferStatusCompleted){fail(std::string("compaction failed: ")+(command.error?command.error.localizedDescription.UTF8String:"unknown"));return;}
    reflectionWorld=small;
    std::cout<<"[reflections] "<<t.name<<": "<<terrainTriangles<<" terrain + "<<buildingTriangles<<" building triangles, "
             <<std::lround(compact/1048576.)<<" MB, built in "<<std::lround((CFAbsoluteTimeGetCurrent()-started)*1000)<<" ms"<<std::endl;
}
