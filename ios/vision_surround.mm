// SPDX-License-Identifier: GPL-3.0-or-later
// Vision Pro surround mode, first slice (0.21.0, design docs/superpowers/specs/2026-12-06-visionos-native-design.md):
// the battlefield all around, one picture per eye, the head looking around freely while the
// stick still aims; menus and the HUD stay in the window. Included by app.mm on visionOS only.
// A thread of its own waits for each headset frame (as Apple's samples do; 0.21.1 waited on the
// main thread and hung there), then has the main thread draw both eyes between the game's frames:
// the world at a reduced size with the game's own antialiasing, copied into the layer's textures
// with its depth, so the headset can re-project it to the latest head pose.
#import <ARKit/ARKit.h>
#import "vision_bridge.h"

extern "C" void openbf42OpenSurround(void); // vision_surround.swift

namespace {
struct Surround {
    cp_layer_renderer_t layer=nil;
    ar_session_t session=nil;ar_world_tracking_provider_t tracking=nil;
    bool haveStart=false;simd_float4x4 start=matrix_identity_float4x4,head=matrix_identity_float4x4;
    id<MTLTexture> color,depth,multiColor,multiDepth; // one eye's picture, reused for the second
    NSUInteger samples=0;
    id<MTLRenderPipelineState> eyeCopy,voidCopy;MTLPixelFormat copyFormat=MTLPixelFormatInvalid;
    id<MTLDepthStencilState> always;
    uint64_t frames=0;double since=0;
    bool wanted=false; // opening or open: the window's scene then loses "active", but the game must run on
    __weak Renderer* world=nil; // the world the window drew last (Renderer drawInMTKView)
    id<MTLCommandQueue> queue;
    uint64_t loop=0; // which frame loop is current; an older one stops
    float scale=.75f; // of the headset's own resolution: phase 4 measures and tunes this
};
Surround surround;

const char* surroundShaders=R"(
#include <metal_stdlib>
using namespace metal;
struct Out{float4 position [[position]];float2 uv;};
vertex Out surroundVertex(uint id [[vertex_id]]){
    const float2 p=float2((id<<1)&2,id&2);Out o;o.position=float4(p*2-1,0,1);o.uv=float2(p.x,1-p.y);return o;
}
struct Pixel{float4 colour [[color(0)]];float depth [[depth(any)]];};
// The game writes display values; the layer is sRGB, so hand it linear ones.
static float3 linearFromDisplay(float3 c){return select(pow((c+0.055)/1.055,2.4),c/12.92,c<=0.04045);}
fragment Pixel surroundEye(Out in [[stage_in]],texture2d<float> colour [[texture(0)]],depth2d<float> depth [[texture(1)]]){
    constexpr sampler smooth(filter::linear,address::clamp_to_edge);
    Pixel p;p.colour=float4(linearFromDisplay(colour.sample(smooth,in.uv).rgb),1);
    const uint2 size=uint2(depth.get_width(),depth.get_height());
    p.depth=depth.read(min(uint2(in.uv*float2(size)),size-1));return p;
}
fragment Pixel surroundVoid(Out in [[stage_in]]){Pixel p;p.colour=float4(.015,.016,.02,1);p.depth=0;return p;}
)";

void surroundPipelines(id<MTLDevice> device,MTLPixelFormat format){
    if(surround.eyeCopy&&surround.copyFormat==format)return;
    NSError* error=nil;
    id<MTLLibrary> library=[device newLibraryWithSource:@(surroundShaders) options:nil error:&error];
    if(!library)throw std::runtime_error(std::string("Surround shaders: ")+error.localizedDescription.UTF8String);
    auto pipeline=[&](NSString* fragment){
        MTLRenderPipelineDescriptor* d=[MTLRenderPipelineDescriptor new];
        d.vertexFunction=[library newFunctionWithName:@"surroundVertex"];d.fragmentFunction=[library newFunctionWithName:fragment];
        d.colorAttachments[0].pixelFormat=format;d.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
        NSError* failed=nil;id<MTLRenderPipelineState> state=[device newRenderPipelineStateWithDescriptor:d error:&failed];
        if(!state)throw std::runtime_error(std::string("Surround pipeline: ")+failed.localizedDescription.UTF8String);
        return state;
    };
    surround.eyeCopy=pipeline(@"surroundEye");surround.voidCopy=pipeline(@"surroundVoid");surround.copyFormat=format;
    MTLDepthStencilDescriptor* always=[MTLDepthStencilDescriptor new];
    always.depthCompareFunction=MTLCompareFunctionAlways;always.depthWriteEnabled=YES;
    surround.always=[device newDepthStencilStateWithDescriptor:always];
}

// One eye's picture: drawn multisampled in tile memory, kept resolved for the copy.
void surroundTargets(id<MTLDevice> device,NSUInteger width,NSUInteger height,NSUInteger samples){
    if(surround.color&&surround.color.width==width&&surround.color.height==height&&surround.samples==samples)return;
    MTLTextureDescriptor* d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:clientColorFormat width:width height:height mipmapped:NO];
    d.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;d.storageMode=MTLStorageModePrivate;
    surround.color=[device newTextureWithDescriptor:d];
    d.pixelFormat=MTLPixelFormatDepth32Float;surround.depth=[device newTextureWithDescriptor:d];
    surround.multiColor=surround.multiDepth=nil;
    if(samples>1){
        d.textureType=MTLTextureType2DMultisample;d.sampleCount=samples;d.usage=MTLTextureUsageRenderTarget;
        d.storageMode=MTLStorageModeMemoryless;
        d.pixelFormat=clientColorFormat;surround.multiColor=[device newTextureWithDescriptor:d];
        d.pixelFormat=MTLPixelFormatDepth32Float;surround.multiDepth=[device newTextureWithDescriptor:d];
    }
    surround.samples=samples;
    std::cout<<"[surround] eye picture "<<width<<"x"<<height<<", "<<samples<<"x antialiasing"<<std::endl;
}

void surroundStopTracking(){
    if(surround.session)ar_session_stop(surround.session);
    surround.session=nil;surround.tracking=nil;surround.layer=nil;surround.haveStart=false;surround.wanted=false;++surround.loop; // the frame loop stops
}
}

static void surroundFrameLoop(cp_layer_renderer_t layer,uint64_t loop);
static void openbf42CloseSurround();
void openbf42SurroundStarted(cp_layer_renderer_t layer){
    // The game's Quit while it was opening (0.22.9 review): nobody wants it any more, so it closes at once.
    if(!surround.wanted){std::cout<<"[surround] opened after the game was left: closing it"<<std::endl;dispatch_async(dispatch_get_main_queue(),^{openbf42CloseSurround();});return;}
    surround.layer=layer;surround.haveStart=false;surround.frames=0;surround.since=CACurrentMediaTime();
    if(!surround.session){
        surround.session=ar_session_create();
        surround.tracking=ar_world_tracking_provider_create(ar_world_tracking_configuration_create());
        ar_data_providers_t providers=ar_data_providers_create();
        ar_data_providers_add_data_provider(providers,surround.tracking);
        ar_session_run(surround.session,providers);
    }
    std::cout<<"[surround] open: look around; click both sticks or press the Digital Crown to leave"<<std::endl;
    if(!surround.queue)surround.queue=[cp_layer_renderer_get_device(layer) newCommandQueue];
    const uint64_t loop=++surround.loop;
    NSThread* thread=[[NSThread alloc] initWithBlock:^{surroundFrameLoop(layer,loop);}];
    thread.name=@"OpenBF42 surround frames";thread.qualityOfService=NSQualityOfServiceUserInteractive;[thread start];
}

// Both sticks clicked together: open the surround, or close it.
static void openbf42ToggleSurround(){
    bool closed=false;
    for(UISceneSession* session in UIApplication.sharedApplication.openSessions)
        if([session.role isEqualToString:UISceneSessionRoleImmersiveSpaceApplication]){
            [UIApplication.sharedApplication requestSceneSessionDestruction:session options:nil errorHandler:nil];closed=true;
        }
    if(closed){std::cout<<"[surround] closed"<<std::endl;surroundStopTracking();return;}
    std::cout<<"[surround] opening"<<std::endl;surround.wanted=true;openbf42OpenSurround();
}
// The game's Quit (0.22.9): the surround closes with the game.
static void openbf42CloseSurround(){
    surround.wanted=false;
    for(UISceneSession* session in UIApplication.sharedApplication.openSessions)
        if([session.role isEqualToString:UISceneSessionRoleImmersiveSpaceApplication]){
            [UIApplication.sharedApplication requestSceneSessionDestruction:session options:nil errorHandler:nil];
            std::cout<<"[surround] closed"<<std::endl;surroundStopTracking();
        }
}
// While the surround is open the window is no longer the active scene (0.21.0 paused there and drew nothing).
static bool openbf42SurroundKeepsRunning(){
    if(surround.wanted)return true;
    for(UISceneSession* session in UIApplication.sharedApplication.openSessions)
        if([session.role isEqualToString:UISceneSessionRoleImmersiveSpaceApplication])return true;
    return false;
}

// The window's frame: remember its world for the eyes (the frame loop below asks for them).
static void openbf42SurroundFrame(Renderer* world,id<MTLCommandBuffer> command){(void)command;surround.world=world;}

// On the main thread, between the game's frames: both eyes into one headset drawable, presented.
static void surroundDraw(cp_drawable_t drawable){
    auto& s=surround;if(!s.layer||!s.queue)return;
    Renderer* world=s.world;
    id<MTLCommandBuffer> command=[s.queue commandBuffer];
    const CFTimeInterval shown=cp_time_to_cf_time_interval(cp_frame_timing_get_presentation_time(cp_drawable_get_frame_timing(drawable)));
    ar_device_anchor_t anchor=ar_device_anchor_create();
    if(s.tracking&&ar_world_tracking_provider_query_device_anchor_at_timestamp(s.tracking,shown,anchor)==ar_device_anchor_query_status_success){
        cp_drawable_set_device_anchor(drawable,anchor);
        s.head=ar_device_anchor_get_origin_from_anchor_transform(anchor);
        if(!s.haveStart){s.start=s.head;s.haveStart=true;} // the surround's forward is where the head looked first
    }
    const float far=world&&world->stereoFar>1?world->stereoFar:30000.f;
    cp_drawable_set_depth_range(drawable,simd_make_float2(far,.05f)); // reverse Z, as the game draws
    id<MTLDevice> device=cp_layer_renderer_get_device(s.layer);
    const bool gameplay=world&&[world drawsGameplay];
    try{
        surroundPipelines(device,cp_layer_renderer_configuration_get_color_format(cp_layer_renderer_get_configuration(s.layer)));
        for(size_t i=0;i<cp_drawable_get_view_count(drawable);++i){
            cp_view_t view=cp_drawable_get_view(drawable,i);
            cp_view_texture_map_t map=cp_view_get_view_texture_map(view);
            const MTLViewport place=cp_view_texture_map_get_viewport(map);
            const size_t texture=cp_view_texture_map_get_texture_index(map);
            id<MTLTexture> layerColor=cp_drawable_get_color_texture(drawable,texture),layerDepth=cp_drawable_get_depth_texture(drawable,texture);
            if(gameplay){
                const NSUInteger width=std::max<NSUInteger>(64,NSUInteger(place.width*s.scale)),height=std::max<NSUInteger>(64,NSUInteger(place.height*s.scale));
                surroundTargets(device,width,height,NSUInteger(world->worldSamples));
                MTLRenderPassDescriptor* pass=[MTLRenderPassDescriptor renderPassDescriptor];
                const bool multi=s.multiColor!=nil;
                pass.colorAttachments[0].texture=multi?s.multiColor:s.color;pass.colorAttachments[0].resolveTexture=multi?s.color:nil;
                pass.colorAttachments[0].loadAction=MTLLoadActionClear;pass.colorAttachments[0].clearColor=MTLClearColorMake(.55,.70,.78,1);
                pass.colorAttachments[0].storeAction=multi?MTLStoreActionMultisampleResolve:MTLStoreActionStore;
                pass.depthAttachment.texture=multi?s.multiDepth:s.depth;pass.depthAttachment.resolveTexture=multi?s.depth:nil;
                pass.depthAttachment.loadAction=MTLLoadActionClear;
                pass.depthAttachment.storeAction=multi?MTLStoreActionMultisampleResolve:MTLStoreActionStore;
                if(multi)pass.depthAttachment.depthResolveFilter=MTLMultisampleDepthResolveFilterMax; // the nearest, in reverse Z
                const auto headEye=bf::stereo::headRelativeEye(s.start,s.head,cp_view_get_transform(view));
                [world encodeEye:pass command:command width:float(width) height:float(height) headEye:headEye
                      projection:cp_drawable_compute_projection(drawable,cp_axis_direction_convention_right_up_back,i)];
            }
            // Into the layer: the eye's picture and depth, or a dark room while there is no battlefield.
            const bool whole=place.originX==0&&place.originY==0&&NSUInteger(place.width)==layerColor.width&&NSUInteger(place.height)==layerColor.height;
            MTLRenderPassDescriptor* copy=[MTLRenderPassDescriptor renderPassDescriptor];
            copy.colorAttachments[0].texture=layerColor;copy.colorAttachments[0].slice=cp_view_texture_map_get_slice_index(map);
            copy.colorAttachments[0].loadAction=whole?MTLLoadActionDontCare:MTLLoadActionLoad;copy.colorAttachments[0].storeAction=MTLStoreActionStore;
            copy.depthAttachment.texture=layerDepth;copy.depthAttachment.slice=cp_view_texture_map_get_slice_index(map);
            copy.depthAttachment.loadAction=whole?MTLLoadActionDontCare:MTLLoadActionLoad;copy.depthAttachment.storeAction=MTLStoreActionStore;
            id<MTLRenderCommandEncoder> encoder=[command renderCommandEncoderWithDescriptor:copy];
            [encoder setViewport:place];[encoder setDepthStencilState:s.always];
            [encoder setRenderPipelineState:gameplay?s.eyeCopy:s.voidCopy];
            if(gameplay){[encoder setFragmentTexture:s.color atIndex:0];[encoder setFragmentTexture:s.depth atIndex:1];}
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [encoder endEncoding];
        }
    }catch(const std::exception& e){
        std::cout<<"[surround] "<<e.what()<<"; closing it"<<std::endl;
        cp_drawable_encode_present(drawable,command);[command commit];
        dispatch_async(dispatch_get_main_queue(),^{openbf42ToggleSurround();});return;
    }
    cp_drawable_encode_present(drawable,command);[command commit];
    ++s.frames;const double now=CACurrentMediaTime();
    if(now-s.since>=5){
        std::cout<<"[surround] "<<int(s.frames/(now-s.since)+.5)<<" fps to the headset"<<(gameplay?"":" (no battlefield: dark room)")<<std::endl;
        s.frames=0;s.since=now;
    }
}

// The headset's frame loop, on its own thread: wait for each frame, let the main thread draw it, hand it back.
static void surroundFrameLoop(cp_layer_renderer_t layer,uint64_t loop){
    std::cout<<"[surround] frame loop started"<<std::endl;
    bool first=true;
    while(surround.loop==loop){
        @autoreleasepool{
            const auto state=cp_layer_renderer_get_state(layer);
            if(state==cp_layer_renderer_state_invalidated)break;
            if(state==cp_layer_renderer_state_paused){cp_layer_renderer_wait_until_running(layer);continue;}
            cp_frame_t frame=cp_layer_renderer_query_next_frame(layer);if(!frame)continue;
            cp_frame_start_update(frame);cp_frame_end_update(frame); // the game moves on in the window's own frames
            if(cp_frame_timing_t timing=cp_frame_predict_timing(frame))cp_time_wait_until(cp_frame_timing_get_optimal_input_time(timing));
            cp_frame_start_submission(frame);
            cp_drawable_array_t drawables=cp_frame_query_drawables(frame);
            if(drawables&&cp_drawable_array_get_count(drawables)>0){
                cp_drawable_t drawable=cp_drawable_array_get_drawable(drawables,0);
                if(first){std::cout<<"[surround] first headset frame"<<std::endl;first=false;}
                dispatch_sync(dispatch_get_main_queue(),^{if(surround.layer==layer)surroundDraw(drawable);});
            }
            cp_frame_end_submission(frame);
        }
    }
    std::cout<<"[surround] frame loop ended"<<std::endl;
    dispatch_async(dispatch_get_main_queue(),^{
        if(surround.layer==layer){std::cout<<"[surround] closed by the headset"<<std::endl;surroundStopTracking();}
    });
}
