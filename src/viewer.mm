// SPDX-License-Identifier: GPL-3.0-or-later
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#import "../ios/platform.h"
#include "../ios/pad_layout.hpp"
#else
#import <Cocoa/Cocoa.h>
#endif
#include "proving_ground.hpp"
#include "terrain_patch_textures.hpp"
#include "ce_handheld_pose.hpp"
#include "binary.hpp"
#import <os/log.h>
#import <MetalKit/MetalKit.h>
#import <CoreGraphics/CoreGraphics.h>
#include <simd/simd.h>
#include <ctime>
#include "aircraft_surface_wash.hpp"
#include "game_mode_names.hpp"
#include "system_exact_time.hpp"
static bf::SystemExactTime clientSystemClock(bf::nativeAiPerformanceCounter());
#include <mach-o/dyld.h>
#include "client_data.hpp"
#include "frame_buffers.hpp"
#include "view_smoothing.hpp"
#include "precise_pose.hpp"
#include "map_clouds.hpp"
#include "cloud_field.hpp"
#include "sky_reading.hpp"
#include "water_sky.hpp"
#include "weather.hpp"
#include "time_of_day.hpp"
#include "sun_rays.hpp"
#include "game_console.hpp"
#include "client_switches.hpp"
#include "photo_mode.hpp"
#include "explosion_flash.hpp"
#include "splashes.hpp"
#include "sea_dry_places.hpp"
#include "shelter_roofs.hpp"
#include "snow_tile.hpp"
#include "rough_air.hpp"
#include "texture_budget.hpp"
#include "player_feedback.hpp"
#include "dds.hpp"
#include "object_lightmaps.hpp"
#include "sun_shadow.hpp"
#include "front_device_settings.hpp"
#include "front_list_click.hpp"
#include "setup_bridge.inc"
#include "retail_ai_curves.hpp"
#include "ai_infantry_encounter.hpp"
#include "ai_hosted_round.hpp"
#include "retail_front_menu.hpp"
#include "more_video_page.hpp"
#include "server_discovery.hpp"
#include "game_connection.hpp"
#include "game_session.hpp"
#include "network_client_level143.hpp"
#include "online_movement_log.hpp"
#include "projectile_damage.hpp"
#include "object_soldier151.hpp"
#include "object_firearms151.hpp"
#include "object_network_components143.hpp"
#include "kit_networkable152.hpp"
#include "../tools/remote_track_sample173.hpp"
#include "../tools/probe_remote_canopy180.hpp"
#include "../tools/remote_scout_marker180.hpp"
#include "../tools/remote_station_turn_sample174.hpp"
#include "../tools/remote_flight_traffic176.hpp"
#include "free_camera_networkable.hpp"
#include "connection_diagnostics.hpp"
#include "server_browser.hpp"
#include "network_auth_local.hpp"
#include "native_credentials.hpp"
#include "network_join_content.hpp"
#include <future>
#include <thread>
#include "loading_progress.hpp"
#include "front_levels.hpp"
#include "front_profiles.hpp"
#include "menu_edit.hpp"
#include "ingame_chat.hpp"
#include "front_music.hpp"
#include "vehicle_music_player.hpp"
#include "game_mods.hpp"
#include "mod_extension.hpp"
#include "mod_sky_effects.hpp"
#include "cloud_field.hpp"
#include "underwater_view.hpp"
#include "water_look.hpp"
#include "water_tile.hpp"
#include "match_demo.hpp"
#include "match_replay_camera.hpp"
#include "ai_object_declarations.hpp"
#include "night_lighting.hpp"
#include "tree_sway.hpp"
#include "player_render_view.hpp"
#include "mod_lock_feedback.hpp"
#include "mod_body_step.hpp"
#include "mod_gameplay.hpp"
#include "mod_extension_flight.hpp"
#include "local_walker.hpp"
#include "map_precipitation.hpp"
#include "map_collectibles.hpp"
#include "eagle_hud.hpp"
#include "eagle_ctf.hpp"
#include "level_textures.hpp"
#include "front_feedback.hpp"
#include "front_skirmish.hpp"
#include "front_controls.hpp"
#include "front_key_bindings.hpp"
#if !TARGET_OS_IPHONE
#include <IOKit/hidsystem/IOLLEvent.h>
#endif
#include "respawn_settings.hpp"
#include "front_movie.hpp"
#include "object_identity_registry.hpp"
#include "object_distance_lod.hpp"
#include "ai_spawn_selection.hpp"
#include "player_ownership.hpp"
#include "terrain.hpp"
#include "finite_water_surface.hpp"
#include "mesh_landscape.hpp"
#include "scene.hpp"
#include "scene_animation.hpp"
#include "vehicle_model.hpp"
#include "vehicle_tracks.hpp"
#include "jeep_live.hpp"
#include "land_sea_controls.hpp"
#include "native_vehicle_audio.hpp"
#include "jeep_terrain_trial.hpp"
#include "player.hpp"
#include "camera.hpp"
#include "stereo_view.hpp"
#include "environment.hpp"
#include "soldier_preview.hpp"
#include "animation_profile.hpp"
#include "animation_script.hpp"
#include "animated_bundle_model.hpp"
#include "soldier_model.hpp"
#include "soldier_inventory_hud.hpp"
#include "soldier_body_presentation.hpp"
#include "soldier_mounted_ik.hpp"
#include "soldier_kit_model.hpp"
#include "soldier_kit_world.hpp"
#include "handheld_model.hpp"
#include "collision_transform.hpp"
#include "crosshair.hpp"
#include "spawn_menu.hpp"
#include "spawn_menu_state.hpp"
#include "menu_font.hpp"
#include "player_nametags.hpp"
#include "royale_host.hpp"
#include "royale_screen.hpp"
#include "royale_inventory_screen.hpp"
#include "royale_plane.hpp"
#include "spawn_map.hpp"
#include "ui_viewport.hpp"
#include "gameplay_hud_layout.hpp"
#include "gameplay_map.hpp"
#include "conquest_flag.hpp"
#include "capture_the_flag.hpp"
#include "conquest_object.hpp"
#include "conquest_round.hpp"
#include "player_profile.hpp"
#include "player_score.hpp"
#include "radio_message.hpp"
#include "remote_vote164.hpp"
#include "artillery_hud.hpp"
#include "conquest_feedback.hpp"
#include "hud_profile.hpp"
#include "frame_monitor.hpp"
#include "radio_controls.hpp"
#include "radio_wheel.hpp"
#include "vehicle_console_enums.hpp"
#include "soldier_radio_animation.hpp"
#include "particle_effects.hpp"
#include "remote_vehicle_effects180.hpp"
#include "remote_naval_instruments180.hpp"
#include "vehicle_weapons.hpp"
#include "vehicle_weapon_presentation.hpp"
#include "soldier_geometry151.hpp"
#include <fstream>
#include <chrono>
#include <set>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <sstream>
#include <tuple>
#include <atomic>
#include <mutex>
#include <memory>

using namespace simd;
// Setup::Setup calls srand(time(nullptr)) at 0x5cee74. Keep the C random
// stream across hosted rounds, including Replay, for the life of the client.
static uint32_t hostedSpawnRandomState=uint32_t(std::time(nullptr));
#if TARGET_OS_IPHONE
static std::optional<uint32_t> replayWeatherSeed; // while a replay's map loads (weather_draw.inc)
static std::optional<bf::demo::WeatherStart> replayWeather; // and the weather it was recorded under, if it has any (0.24.0)
#endif
struct Vertex { float4 position, color, uv, sprite; };
#include "bfv_undergrowth_render.inc"
#include "soldier_skin_pace.hpp"
// What the Enhanced water reads (iOS): the map's sun, light, sky and water colours.
// depths: colour depth, alpha depth, alpha above dry ground. wind: direction, wave strength.
// reflect: x 1 with the sky's picture, y 1 with the 3D clouds' last picture, z the sky picture's width,
// w the rain (rings on the water);
// prevRight/prevUp/prevForward: the camera the clouds' last picture was drawn from (axes times the
// projection's scale).
// traced (0.19.0): x 1 when the ray-traced picture is bound, y the bend, zw one over the drawable's size.
struct WaterLook { float4 sunDirection,glint,light,ambient,horizon,zenith,hue,shallowTint,deepTint,depths,wind,reflect,prevRight,prevUp,prevForward,traced; };
struct HudVertex { float4 position,color; };
static const HudVertex depthClearTriangle[]={
    {{-1,-1,bf::metalDepthClearValue,1},{0,0,0,0}},
    {{3,-1,bf::metalDepthClearValue,1},{0,0,0,0}},
    {{-1,3,bf::metalDepthClearValue,1},{0,0,0,0}}};
struct MenuVertex { float4 position,color,uv; };
struct ParticleVertex { float4 position,color,uvOffset; };
struct PosedNormalCache;
struct DrawBatch { id<MTLBuffer> vertices,indices,normals,normalFrame; id<MTLTexture> texture,landscapeDetail,normalTexture,glossTexture; float3 normalAmbient={},normalEmissive={}; NSUInteger count; bool transparent=false,depthWrite=true,twoSided=false,alphaTest=true,environmentMap=false; bool particleMesh=false,additive=false,treeSway=false,canopyGlass=false,trackBelt=false;float alphaTestRef=0; bool originalTransparentLighting=false,directionalLighting=false,lightingSpecular=false;float3 materialDiffuse={1,1,1},materialSpecular={1,1,1};float materialSpecularPower=20; bf::GeometryBounds rigidBounds{}; std::shared_ptr<PosedNormalCache> posedNormals; };
#include "viewer_normal_maps.hpp"
#include "viewer_ce_soldier.inc"
struct TerrainDrawCell {
    bf::GeometryBounds bounds;
    NSUInteger firstIndex,indexCount;
};
struct TerrainDrawBlock {
    bf::GeometryBounds bounds;
    size_t firstCell,endCell;
};
static bool boundsOutsideClip(const bf::GeometryBounds& box,const float4x4& clip) {
    // Bound the exact vertices sent to Metal in homogeneous space. Using the
    // maximum possible W on each plane also retains boxes crossing the eye.
    float4 lo=clip.columns[3],hi=lo,magnitude=simd_abs(lo);
    for(unsigned axis=0;axis<3;++axis){
        const auto a=clip.columns[axis]*box.minimum[axis],b=clip.columns[axis]*box.maximum[axis];
        lo+=simd_min(a,b);hi+=simd_max(a,b);
        magnitude+=simd_max(simd_abs(a),simd_abs(b));
    }
    // Allow for rounding on both CPU and GPU, including cancellation near a
    // plane. Nonfinite arithmetic cannot establish a safe rejection.
    const auto error=8.f*std::numeric_limits<float>::epsilon()*magnitude;
    lo-=error;hi+=error;
    return hi.x< -hi.w||lo.x>hi.w||hi.y< -hi.w||lo.y>hi.w||hi.z<0||lo.z>hi.w;
}
#include "bfv_forest_draw.hpp"
#include "bfv_resident_grass.inc"
struct MovingSceneDraw {
    size_t instance;uint64_t revision=~uint64_t(0),waveTick=~uint64_t(0);uint32_t treeSlot=0;
    std::vector<DrawBatch> batches;std::vector<size_t> parts;
};
// Contact shading for large animated scenery. Sample the two soles from the
// currently rendered pose, so a raised foot loses its contact independently.
static DrawBatch walkerContact(id<MTLDevice> device,id<MTLTexture> white,const bf::LocalWalker& w,
                               const bf::Terrain& terrain,const bf::MeshPart& part){
    std::vector<Vertex> vertices;
    std::vector<uint32_t> triangles;
    const auto transform=w.matrix();
    const auto half=terrain.worldSize*.5f;
    const auto scale=w.height/46.f;
    auto shade=[&](float3 center,float across,float along,float opacity){
        if(opacity<.005f)return;
        constexpr int segments=22;
        const uint32_t offset=uint32_t(vertices.size());
        for(int ring=0;ring<4;ring++){
            const float r=ring/3.f;
            for(int j=0;j<segments;j++){
                const float a=j*(6.2831853f/segments);
                auto p=center+transform.columns[0].xyz*(across*r*std::cos(a))
                             +transform.columns[2].xyz*(along*r*std::sin(a));
                const auto y=terrain.heightAt(p.x,p.z);
                float alpha=opacity*(1.f-r*r)*(1.f-r*r)*std::clamp(1.f-std::abs(y-w.root.y)*.4f,0.f,1.f);
                vertices.push_back({{p.x-half,y+.255f,p.z-half,1},{.036f,.04f,.084f,alpha},{},{}});
                if(!ring)continue;
                auto b=offset+(ring-1)*segments+j,c=offset+(ring-1)*segments+(j+1)%segments;
                triangles.insert(triangles.end(),{b,c,b+segments,c,c+segments,b+segments});
            }
        }
    };
    shade(w.root+float3{2.6f*scale,0,-1.8f*scale},13.f*scale,16.f*scale,.30f/(1.f+w.air*.14f));
    for(float side:{-1.f,1.f}){
        float bottom=w.height;
        for(auto& v:part.vertices)if(v.position.x*side>0)bottom=std::min(bottom,v.position.y);
        float3 sum{};int n=0;
        for(auto& v:part.vertices)if(v.position.x*side>0&&v.position.y<bottom+scale*1.1f){
            sum+=v.position;n++;
        }
        if(!n)continue;
        float3 at=(transform*simd_make_float4(sum/float(n),1.f)).xyz;
        shade(at,3.4f*scale,5.7f*scale,.61f/(1+std::max(0.f,w.air+bottom)*1.2f));
    }
    DrawBatch batch{};
    batch.transparent=true;batch.depthWrite=false;batch.twoSided=true;batch.alphaTest=false;
    batch.texture=white;batch.count=triangles.size();
    if(batch.count){
        batch.vertices=[device newBufferWithBytes:vertices.data() length:vertices.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
        batch.indices=[device newBufferWithBytes:triangles.data() length:triangles.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
        bf::demand(batch.vertices&&batch.indices,"Cannot upload walker contact");
    }
    return batch;
}
static std::vector<Vertex> sceneryVertices(const bf::MeshPart& part,bf::M4 m,float extent,bf::V3 defaultColor, const bf::StandardMeshLighting* worldLight,uint32_t treeSlot=0,int lightmap=-1) {
    float3x3 linear{m.columns[0].xyz,m.columns[1].xyz,m.columns[2].xyz};
    auto normals=transpose(inverse(linear));std::vector<Vertex> out;out.reserve(part.vertices.size());
    for(const auto& v:part.vertices){
        auto pos=m*float4{v.position.x,v.position.y,v.position.z,1};pos.x-=extent/2;pos.z-=extent/2;
        float3 n=normals*v.normal;float len=length(n);n=len>0.0001f?n/len:float3{0,1,0};
        float light=part.lighting?0.50f+0.50f*std::max(0.0f,dot(n,normalize(float3{-0.5f,1,0.4f}))):1.f;
        auto color=part.defaultShader?float4{defaultColor.x,defaultColor.y,defaultColor.z,1}:float4{light,light,light,1};
        if(worldLight&&part.lighting&&!part.defaultShader) {
            const float incidence=std::max(0.f,dot(n,worldLight->sunDirection));
            for(unsigned channel=0;channel<3;++channel) {
                const float ambient=std::round(worldLight->ambient[channel]*255.f);
                const float diffuse=std::floor(worldLight->diffuse[channel]*255.f*incidence);
                color[channel]=std::clamp(ambient+diffuse,0.f,255.f)/255.f;
            }
        }
        // Animated trees keep local positions. Their shared per-frame transform
        // already includes the authored scale and centering used by static scenery.
        if(treeSlot)pos=simd_make_float4(v.position,1.f);
        out.push_back({pos,color,{v.uv.x,v.uv.y,bf::packLightmap(lightmap,v.lightmapUv.x),bf::lightmapRow(lightmap,v.lightmapUv.y)},{v.spriteOffset.x*length(linear.columns[0]),v.spriteOffset.y*length(linear.columns[1]),float(treeSlot),0}});
    }return out;
}
#include "viewer_posed_normals.inc"
struct TrackDraw {
    std::unique_ptr<bf::VehicleTrackMesh> animation;
    std::vector<DrawBatch> batches;
    std::vector<size_t> parts;
    std::vector<std::vector<Vertex>> vertices;
};
struct AnimatedBundleDraw {
    std::unique_ptr<bf::AnimatedBundleModel> model;
    std::vector<DrawBatch> batches;
    std::vector<size_t> parts;
    std::vector<std::vector<Vertex>> vertices;
    const bf::SoldierPreview* soldier=nullptr;
    size_t life=0;
    uint64_t visualFrame=~uint64_t(0);
    bool active=false;
};
// How what rides along moves from where the game's step left its frame to where that frame is drawn
// (the hands with the view, a vehicle's crew with its hull), worked in double so a large map adds no shake.
struct DrawRide {bf::PrecisePose from,to;bf::PrecisePose carry(const bf::PrecisePose& p)const{return p.on(from.inverse()).on(to);}};
#if TARGET_OS_IPHONE
// Something drawn in the last frame that casts a shadow in this one.
struct ShadowCaster {id<MTLBuffer> vertices,indices;NSUInteger count;float4x4 world;bool near,far;}; // into the near map, the long one
struct ShadowView {float4x4 fromScreen,farFromScreen,cloudFromScreen;float4 screen,viewRay,sunView,offsets,cloud;};
static bf::ViewPose viewPose(const bf::M4& m){
    bf::ViewPose pose;for(int c=0;c<3;++c)for(int r=0;r<3;++r)pose.rotation[c*3+r]=m.columns[c][r];
    pose.position={m.columns[3].x,m.columns[3].y,m.columns[3].z};return pose;
}
static bf::M4 viewMatrix4(const bf::ViewPose& pose){
    bf::M4 m=matrix_identity_float4x4;for(int c=0;c<3;++c)for(int r=0;r<3;++r)m.columns[c][r]=pose.rotation[c*3+r];
    m.columns[3]={pose.position[0],pose.position[1],pose.position[2],1};return m;
}
#endif
// "El_Alamein" as "El Alamein".
static NSString* mapTitle(const std::string& name){
    NSString* text=[NSString stringWithUTF8String:name.c_str()]?:@"";
    return [text stringByReplacingOccurrencesOfString:@"_" withString:@" "];
}
// Every frame this client sends to the GPU, whichever Renderer draws it.
// Never destroyed: the GPU can report a frame while the app is closing.
static bf::FrameClock& gpuFrameClock=*new bf::FrameClock;
struct SoldierPartDraw {
    std::vector<DrawBatch> batches;
    std::vector<size_t> parts;
    std::vector<std::vector<Vertex>> vertices;
    std::vector<bf::FrameRing<id<MTLBuffer>>> buffers;
};
struct RemoteSkinDraw {
    SoldierPartDraw draw;
    uint64_t revision=0;
    float offsetU=0;
};
struct SoldierModelDraw {
    std::unique_ptr<bf::SoldierFirstPersonModel> model;
    std::vector<SoldierPartDraw> parts;
    const bf::SoldierPreview* soldier=nullptr;
    size_t life=0;
    uint64_t visualFrame=~uint64_t(0);
    bool active=false,renderEnabled=true;
};
struct SoldierBodyDraw {
    std::unique_ptr<bf::SoldierBodyVisualModel> model;
    std::vector<SoldierPartDraw> parts;
    SoldierPartDraw face;
    const bf::SoldierPreview* soldier=nullptr;
    size_t life=0;
    uint64_t resetSerial=0,seatSerial=0,ikClearSerial=0,visualFrame=~uint64_t(0);
    bool active=false,renderEnabled=true;
};
// The server owns the animated body and hit skeleton. Only GPU uploads and
// per-actor attachments belong to the renderer.
struct EncounterSoldierDraw {
    std::vector<SoldierPartDraw> parts,hands;
    SoldierPartDraw face;
    std::unique_ptr<bf::SoldierKitVisualModel> kit;
    std::string kitName;
    uint64_t visualFrame=~uint64_t(0);
};
struct RosterSoldierDraw : EncounterSoldierDraw {
    bf::AiHostedRound::SoldierLife life{};
    bool submitted=false;
    unsigned bends=~0u; // the body's bends last copied to the GPU (0.28.1)
    std::string itemName;
    std::unique_ptr<bf::HandheldModel> weapon;
    std::unique_ptr<bf::AnimatedBundleModel> canopy;
    SoldierPartDraw canopyBuffers;
};
template<class Draw>
static bool drawSoldierBody(const bf::SoldierBodyVisualModel& model,const std::vector<SoldierPartDraw>& parts,
        const SoldierPartDraw& face,const bf::SoldierPreview& soldier,uint8_t opacity,const Draw& draw) {
    // PCO::enter 154c20 disables the attached soldier when no SeatObject
    // exists. Original descendant collection skips that complete subtree.
    if(soldier.state().object.flags&1)return false;
    const auto world=soldier.state().object.worldTransform();
    bool submitted=false;
    auto part=[&](const bf::SoldierVisualPart& def,const SoldierPartDraw& buffers){
        if(!buffers.batches.empty()&&bf::soldierVisualPartVisible(def,false,soldier.seated(),0)){
            draw(def.mesh,def.scale,world,opacity,&buffers.batches);
            submitted=true;
        }
    };
    for(size_t i=0;i<parts.size();++i)part(model.parts[i].definition,parts[i]);
    if(model.face)part(model.face->definition,face);
    return submitted;
}
struct ConquestFlagDraw {
    std::unique_ptr<bf::ConquestFlagModel> model;
    std::vector<SoldierPartDraw> parts;
    int team=INT32_MIN;
};
struct RetainedSoldierDraw {
    bf::SoldierPreview* soldier=nullptr;
    std::unique_ptr<bf::RetainedSoldierVisual> visual;
    std::vector<SoldierPartDraw> parts;
    SoldierPartDraw face;
    bool renderEnabled=true;
    int team=0;uint32_t retainedAt=0;
};
// Presentation IDs are independent from simulation owner IDs. In particular,
// an impact remains alive when its projectile immediately resets.
struct WeaponPresentedEffect {
    uint64_t particle=0;
    std::string name;
    std::vector<uint64_t> sounds;
};
static const char* shader=R"METAL(
#include <metal_stdlib>
using namespace metal;
struct Vertex { float4 position; float4 color; float4 uv; float4 sprite; };
)METAL"
#include "night_world_shaders.inc"
R"METAL(
struct Out { float4 position [[position]]; float4 color; float4 uv; float fogDepth; float eagleVisibility [[center_no_perspective]]; };
)METAL"
#define OPENBF42_ATMOSPHERE(...) #__VA_ARGS__
#include "atmosphere.inc"
#undef OPENBF42_ATMOSPHERE
R"METAL(
// The air this frame (0.15.0, time_of_day.hpp), bound once at buffer 17 for the world's shaders.
// screen: from the pixel to its place in view space (as the night's lights have it); up: the world's
// up in view space, w the eye's height; mist: its lowest height, density per metre, falloff, 0;
// mistColour; wet: how wet, how much sky the upward faces show; sky: the sky they show; tint: the lit
// world's colour (dawn's warmth); east, north: the world's x and z in view space; ground: the eye's place
// on the map (x, z), 1 over the map's size, half a slope texel (0.16.0; z 0: no slopes). All neutral on a
// dry day.
// flash: up to four explosions' flashes (view-space place, reach), flashPower their strengths (0.18.0).
// snow (0.24.0): how deep it lies, how light it is in the darkest shade, the sea's height (none under it),
// and how far under the sea its bed is drawn plainly (0: never);
// snowColour; shelter: the roofs' corner on the map (x, z), 1 over their size (0: none made), the height
// their texture starts at.
struct AtmosphereFrame {float4 screen,up,mist,mistColour,wet,sky,tint,east,north,ground;float4 flash[4];float4 flashPower;float4 snow,snowColour,shelter;};
float3 airPlace(float4 pixel,float depth,constant AtmosphereFrame& air){return float3(pixel.xy*air.screen.xy+air.screen.zw,1)*depth;}
float3 airFlash(float3 c,float4 pixel,float depth,constant AtmosphereFrame& air){ // the explosions' warm light on what's near them
    if(air.flashPower.x<=0)return c;
    const float3 p=airPlace(pixel,depth,air);float glow=0;
    for(int i=0;i<4;++i){const float3 d=p-air.flash[i].xyz;const float f=saturate(1-dot(d,d)/(air.flash[i].w*air.flash[i].w));glow+=air.flashPower[i]*f*f;}
    return c*(1+glow*float3(1.6f,1.15f,.65f));
}
// The surface's own change: dawn's light, and in rain darker, the faces turned up showing the sky.
float3 airWet(float3 c,float3 p,float3 n,constant AtmosphereFrame& air){
    const float facing=saturate(dot(n,-p*rsqrt(max(dot(p,p),1e-6f))));
    return mix(c*airDarken(air.wet.x),air.sky.rgb,airSheen(dot(n,air.up.xyz),facing,air.wet.x,air.wet.y));
}
float3 airSurface(float3 c,float4 pixel,float depth,constant AtmosphereFrame& air,bool wet){
    c=airFlash(c*air.tint.rgb,pixel,depth,air);
    if(wet&&air.wet.x>0){
        const float3 p=airPlace(pixel,depth,air);float3 n=cross(dfdx(p),dfdy(p));
        n*=rsqrt(max(dot(n,n),1e-12f));if(dot(n,p)>0)n=-n;
        c=airWet(c,p,n,air);
    }
    return c;
}
// The ground's (terrain shaders, 0.16.0): its smooth slope from the map's slope texture (groundNormals),
// so the shine follows the hills rather than each triangle.
float3 airWeathered(float3 c,float3 p,float3 n,constant AtmosphereFrame& air,texture2d<float> roofs,texture2d<float> patches);
float3 airSurfaceStatic(float3 c,float4 pixel,float depth,constant AtmosphereFrame& air,texture2d<float> roofs,texture2d<float> patches);
float3 airSurfaceGround(float3 c,float4 pixel,float depth,constant AtmosphereFrame& air,texture2d<float> slopes,texture2d<float> roofs,texture2d<float> patches){
    if(air.ground.z<=0)return airSurfaceStatic(c,pixel,depth,air,roofs,patches);
    c=airFlash(c*air.tint.rgb,pixel,depth,air);
    if(air.wet.x>0||air.snow.x>0){
        constexpr sampler smooth(coord::normalized,address::repeat,filter::linear,mip_filter::linear); // the ground repeats past the edge
        const float3 p=airPlace(pixel,depth,air);
        const float2 at=float2(air.ground.x+dot(p,air.east.xyz),air.ground.y+dot(p,air.north.xyz))*air.ground.z+air.ground.w;
        const float3 w=slopes.sample(smooth,at).xyz*2-1;
        c=airWeathered(c,p,normalize(w.x*air.east.xyz+w.y*air.up.xyz+w.z*air.north.xyz),air,roofs,patches);
    }
    return c;
}
// How much of a place lies under a roof (0.24.0, shelter_map.hpp), 0 open sky to 1, smooth across its edge.
float airSheltered(float3 world,constant AtmosphereFrame& air,texture2d<float> roofs){
    if(air.shelter.z<=0)return 0;
    const float2 uv=(world.xz-air.shelter.xy)*air.shelter.z;
    if(any(uv<=0)||any(uv>=1))return 0;
    constexpr sampler cells(coord::normalized,address::clamp_to_edge,filter::linear);
    const float4 over=step(float4(world.y+1.1f),roofs.gather(cells,uv)*1023.f+air.shelter.w); // shelterClearance, shelterRange
    const float2 f=fract(uv*float(roofs.get_width())-.5f);
    return mix(mix(over.w,over.z,f.x),mix(over.x,over.y,f.x),f.y);
}
// What never moves, in rain and snow: wet, or under lying snow, but not under a roof. n: its normal in
// view space. patches: the snow's unevenness, its fine channel every 19 m and its broad one every 83 m.
float3 airWeathered(float3 c,float3 p,float3 n,constant AtmosphereFrame& air,texture2d<float> roofs,texture2d<float> patches){
    const float3 world=float3(air.ground.x+dot(p,air.east.xyz),air.up.w+dot(p,air.up.xyz),air.ground.y+dot(p,air.north.xyz));
    float uneven=0,far=0;
    if(air.snow.x>0){ // read before anything that differs from pixel to pixel: the mipmaps need their neighbours
        constexpr sampler tiled(coord::normalized,address::repeat,filter::linear,mip_filter::linear);
        const float2 turned=float2(world.x*.8f-world.z*.6f,world.x*.6f+world.z*.8f); // so the two never repeat together
        uneven=.45f*patches.sample(tiled,world.xz*.0527f).r+.55f*patches.sample(tiled,turned*.01203f).g;
        far=saturate(length(fwidth(world.xz))*.5f);
    }
    const float open=1-airSheltered(world,air,roofs);if(open<=0)return c;
    if(air.wet.x>0)c=mix(c,airWet(c,p,n,air),open);
    if(air.snow.x>0&&world.y>air.snow.z){
        const float lies=airSnowLies(air.snow.x,dot(n,air.up.xyz),uneven,far)*open*saturate((world.y-air.snow.z)*4);
        c=mix(c,air.snowColour.rgb*airSnowLight(dot(c,float3(.30f,.59f,.11f)),air.snow.y),lies*.95f);
    }
    return c;
}
float3 airSurfaceStatic(float3 c,float4 pixel,float depth,constant AtmosphereFrame& air,texture2d<float> roofs,texture2d<float> patches){
    c=airFlash(c*air.tint.rgb,pixel,depth,air);
    if(air.wet.x>0||air.snow.x>0){
        const float3 p=airPlace(pixel,depth,air);float3 n=cross(dfdx(p),dfdy(p));
        n*=rsqrt(max(dot(n,n),1e-12f));if(dot(n,p)>0)n=-n;
        c=airWeathered(c,p,n,air,roofs,patches);
    }
    return c;
}
// Grass and leaves under snow: dusted, whichever way they face.
float3 airDusted(float3 c,constant AtmosphereFrame& air){
    if(air.snow.x<=0)return c;
    return mix(c,air.snowColour.rgb*airSnowLight(dot(c,float3(.30f,.59f,.11f)),air.snow.y),.55f*saturate(air.snow.x*1.2f));
}
// The ground mist between the eye and the pixel.
float3 airMist(float3 c,float4 pixel,float depth,constant AtmosphereFrame& air){
    if(air.mist.y<=0)return c;
    const float3 p=airPlace(pixel,depth,air);const float height=air.up.w+dot(p,air.up.xyz);
    if(min(air.up.w,height)>air.mist.x+8*air.mist.z)return c; // high above it: under a percent even over kilometres
    const float through=airMistDepth(air.up.w,height,length(p),air.mist.x,air.mist.y,air.mist.z);
    return mix(air.mistColour.rgb,c,exp(-through));
}
float4 worldFogAfter(float4 color,float4 pixel,float depth,float4 range,float4 fogColor,constant AtmosphereFrame& air) {
    float visibility=range.z>0?saturate((range.y-abs(depth))/(range.y-range.x)):1.0f;
    if(range.w>0){
        float brightest=max(max(fogColor.r,fogColor.g),max(fogColor.b,.001f));
        color.rgb*=fogColor.w*mix(float3(1),fogColor.rgb/brightest,.36f*range.w);
    }else color.rgb*=fogColor.w; // the weather's dimming (1 on a clear day)
    color.rgb=mix(fogColor.rgb,color.rgb,visibility);
    color.rgb=airMist(color.rgb,pixel,depth,air);return color;
}
float4 worldFogWith(float4 color,float4 pixel,float depth,float4 range,float4 fogColor,constant AtmosphereFrame& air,bool wet) {
    color.rgb=airSurface(color.rgb,pixel,depth,air,wet);return worldFogAfter(color,pixel,depth,range,fogColor,air);
}
float4 worldFog(float4 color,float4 pixel,float depth,float4 range,float4 fogColor,constant AtmosphereFrame& air){return worldFogWith(color,pixel,depth,range,fogColor,air,true);}
float4 worldFogGround(float4 color,float4 pixel,float depth,float4 range,float4 fogColor,constant AtmosphereFrame& air,texture2d<float> slopes,texture2d<float> roofs,texture2d<float> patches){
    color.rgb=airSurfaceGround(color.rgb,pixel,depth,air,slopes,roofs,patches);return worldFogAfter(color,pixel,depth,range,fogColor,air);
}
// Buildings and trees (0.24.0): what never moves, so snow lies on it and roofs keep it dry.
float4 worldFogStatic(float4 color,float4 pixel,float depth,float4 range,float4 fogColor,constant AtmosphereFrame& air,texture2d<float> roofs,texture2d<float> patches){
    color.rgb=airSurfaceStatic(color.rgb,pixel,depth,air,roofs,patches);return worldFogAfter(color,pixel,depth,range,fogColor,air);
}
// Light added onto the picture (a water highlight, a glowing particle): the mist only dims it.
float4 worldFogAdditive(float4 color,float4 pixel,float depth,float4 range,float4 fogColor,constant AtmosphereFrame& air){
    color.rgb*=air.tint.rgb;
    float visibility=range.z>0?saturate((range.y-abs(depth))/(range.y-range.x)):1.0f;
    color.rgb=mix(fogColor.rgb,color.rgb*fogColor.w,visibility);
    if(air.mist.y>0){
        const float3 p=airPlace(pixel,depth,air);
        color.rgb*=exp(-airMistDepth(air.up.w,air.up.w+dot(p,air.up.xyz),length(p),air.mist.x,air.mist.y,air.mist.z));
    }
    return color;
}
// The sea (0.24.1): its mist comes from its corners (kept: how much shows through).
float4 worldFogSea(float4 color,float4 pixel,float depth,float4 range,float4 fogColor,constant AtmosphereFrame& air,float kept){
    color.rgb=airFlash(color.rgb*air.tint.rgb,pixel,depth,air);
    float visibility=range.z>0?saturate((range.y-abs(depth))/(range.y-range.x)):1.0f;
    if(range.w>0){
        float brightest=max(max(fogColor.r,fogColor.g),max(fogColor.b,.001f));
        color.rgb*=fogColor.w*mix(float3(1),fogColor.rgb/brightest,.36f*range.w);
    }else color.rgb*=fogColor.w;
    color.rgb=mix(fogColor.rgb,color.rgb,visibility);
    if(air.mist.y>0)color.rgb=mix(air.mistColour.rgb,color.rgb,kept);
    return color;
}
// Water has its own shine: the air's light and mist, but not the wet ground's.
float4 worldFogDry(float4 color,float4 pixel,float depth,float4 range,float4 fogColor,constant AtmosphereFrame& air){return worldFogWith(color,pixel,depth,range,fogColor,air,false);}
// CE.EXE 0x45db76..0x45dbcc and 0x45ec9c..0x45ed1c. The legacy
// hardware renderer interpolates a byte of visibility at each vertex.
float landscapeVisibility(float3 eye,float viewDistance,float faceAlpha=1) {
    if(viewDistance<=0)return faceAlpha;
    const float outer=viewDistance*.8f;
    const float distance2=dot(eye.xz,eye.xz);
    return floor(saturate((1-distance2/(outer*outer))*5)*faceAlpha*255)/255;
}
vertex Out landscapeVertex(uint id [[vertex_id]],const device Vertex* vertices [[buffer(0)]],
    constant float4x4& mvp [[buffer(1)]],constant float4x4& modelView [[buffer(6)]],
    constant float& viewDistance [[buffer(10)]]) {
    const auto v=vertices[id];const float3 eye=(modelView*v.position).xyz;
    Out o;o.position=mvp*v.position;o.uv=v.uv;o.fogDepth=eye.z;o.color=v.color;
    o.eagleVisibility=landscapeVisibility(eye,viewDistance);return o;
}
fragment float4 landscapeFragment(Out in [[stage_in]],texture2d<float> tex [[texture(0)]],texture2d<float> detail [[texture(1)]],
    constant float& reference [[buffer(5)]],constant float4& fogRange [[buffer(3)]],
    constant float4& fogColor [[buffer(4)]],sampler filter [[sampler(0)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    float4 c=tex.sample(filter,in.uv.xy);
    if(c.a<=reference||in.eagleVisibility<=0)discard_fragment();
    float3 base=c.rgb*in.color.rgb;
    if(in.uv.w>0)base=saturate(base+detail.sample(filter,in.uv.xy*in.uv.z).rgb);
    float4 color=float4(base,c.a*in.eagleVisibility);
    color=nightShade(color,in.position,in.fogDepth,night);
    return fogRange.w>0 ? worldFog(color,in.position,in.fogDepth,fogRange,fogColor,air) : float4(airMist(airSurface(color.rgb,in.position,in.fogDepth,air,true)*fogColor.w,in.position,in.fogDepth,air),color.a); // the weather's dimming and the air too
}
vertex Out terrainVertex(uint id [[vertex_id]], const device Vertex* vertices [[buffer(0)]],
                        constant float4x4& mvp [[buffer(1)]], constant float4& cameraRight [[buffer(2)]],
                        constant float4& cameraUp [[buffer(5)]],constant float4x4& modelView [[buffer(6)]]) {
    // Retail shaders/tree/sprite.vso offsets view-space X AND Y before
    // projection (byte offsets 0x36c..0x3a4). Both sprite axes follow the camera.
    float4 p=vertices[id].position; p.xyz+=cameraRight.xyz*vertices[id].sprite.x+cameraUp.xyz*vertices[id].sprite.y;
    Out o; o.position=mvp*p; o.color=vertices[id].color; o.uv=vertices[id].uv;o.fogDepth=(modelView*p).z;
    // PatchTerrain uses the colour varying for a smooth normal and the
    // original scalar daylight. Scenery retains its per-vertex RGBA.
    // (The ground has 1 in uv.z; a building part with a lightmap has 2.5 or more, packLightmap.)
    if(o.uv.z>0.5f&&o.uv.z<2.f)o.color.xyz=(modelView*float4(o.color.xyz,0)).xyz;
    return o;
}
vertex Out treeSceneryVertex(uint id [[vertex_id]],const device Vertex* vertices [[buffer(0)]],
    constant float4x4& mvp [[buffer(1)]],constant float4& cameraRight [[buffer(2)]],
    constant float4& cameraUp [[buffer(5)]],constant float4x4& modelView [[buffer(6)]],
    constant float& landscapeDistance [[buffer(10)]],const device float4x4* trees [[buffer(11)]]) {
    const Vertex v=vertices[id];
    const uint slot=uint(v.sprite.z);
    float4 p=slot?trees[slot-1]*v.position:v.position;
    p.xyz+=cameraRight.xyz*v.sprite.x+cameraUp.xyz*v.sprite.y;
    const float3 eye=(modelView*p).xyz;
    Out o;o.position=mvp*p;o.uv=v.uv;o.color=v.color;o.fogDepth=eye.z;
    o.eagleVisibility=landscapeVisibility(eye,landscapeDistance);
    return o;
}
fragment float4 terrainFragment(Out in [[stage_in]], texture2d<float> tex [[texture(0)]], texture2d<float> detail [[texture(1)]], constant float& objectOpacity [[buffer(2)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]], sampler sampleFilter [[sampler(0)]],sampler repeatFilter [[sampler(1)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {

    float4 color=tex.sample(sampleFilter,in.uv.xy);
    const bool ground=in.uv.z>0.5f;
    if(ground){
        color.rgb*=in.color.w;
        color.rgb*=detail.sample(repeatFilter,in.uv.xy*in.uv.w).rgb*2;
    }else color*=in.color;
    if(color.a<0.45) discard_fragment();
    color.a*=objectOpacity;
    color=nightShade(color,in.position,in.fogDepth,night,ground?in.color.xyz:float3(0));
    return worldFog(color,in.position,in.fogDepth,fogRange,fogColor,air);
}
// The ground itself (0.16.0): as terrainFragment, with its smooth slope for the wet look.
fragment float4 groundFragment(Out in [[stage_in]], texture2d<float> tex [[texture(0)]], texture2d<float> detail [[texture(1)]], constant float& objectOpacity [[buffer(2)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]], sampler sampleFilter [[sampler(0)]],sampler repeatFilter [[sampler(1)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]],texture2d<float> groundSlopes [[texture(10)]],texture2d<float> roofs [[texture(12)]],texture2d<float> patches [[texture(13)]]) {

    float4 color=tex.sample(sampleFilter,in.uv.xy);
    const bool ground=in.uv.z>0.5f;
    if(ground){
        color.rgb*=in.color.w;
        color.rgb*=detail.sample(repeatFilter,in.uv.xy*in.uv.w).rgb*2;
    }else color*=in.color;
    if(color.a<0.45) discard_fragment();
    color.a*=objectOpacity;
    color=nightShade(color,in.position,in.fogDepth,night,ground?in.color.xyz:float3(0));
    return worldFogGround(color,in.position,in.fogDepth,fogRange,fogColor,air,groundSlopes,roofs,patches);
}
// The active BFV undergrowth pass uses the terrain color map in a Modulate4x
// stage. Its opacity and alpha-test reference both come from the patch.
struct GrassPose {float4 x,y,z;};
struct GrassVertex {packed_float3 position;packed_float2 uv;};
vertex Out residentGrassVertex(uint id [[vertex_id]],uint instance [[instance_id]],device const GrassVertex* mesh [[buffer(0)]],
    constant float4x4& mvp [[buffer(1)]],constant float4x4& view [[buffer(6)]],
    device const GrassPose* poses [[buffer(7)]],constant float& inverseWorld [[buffer(8)]]) {
    const auto p=poses[instance];const float3 v=mesh[id].position;
    const float4 pos=float4(p.x.xyz*v.x+p.y.xyz*v.y+p.z.xyz*v.z+float3(p.x.w,p.y.w,p.z.w),1);
    Out out;out.position=mvp*pos;out.color=1;out.uv=float4(float2(mesh[id].uv),pos.xz*inverseWorld+.5f);
    out.fogDepth=(view*pos).z;return out;
}
fragment float4 undergrowthFragment(Out in [[stage_in]],texture2d<float> atlas [[texture(0)]],
    texture2d<float> terrain [[texture(1)]],constant float2& coverage [[buffer(2)]],
    constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    constexpr sampler leaves(coord::normalized,s_address::clamp_to_edge,t_address::repeat,
                             min_filter::linear,mag_filter::linear,mip_filter::linear);
    constexpr sampler ground(coord::normalized,address::clamp_to_edge,min_filter::nearest,
                             mag_filter::linear,mip_filter::nearest);
    float4 c=atlas.sample(leaves,in.uv.xy);
    c.a*=coverage.x;
    if(c.a<=coverage.y)discard_fragment();
    c.rgb=airDusted(saturate(c.rgb*terrain.sample(ground,in.uv.zw).rgb*4.f),air);
    return worldFog(nightShade(c,in.position,in.fogDepth,night),in.position,in.fogDepth,fogRange,fogColor,air);
}
fragment float4 solidSceneryFragment(Out in [[stage_in]], texture2d<float> tex [[texture(0)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]], sampler sampleFilter [[sampler(0)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {

    // TreeMesh's solid group has no texture-alpha coverage test or blending.
    // PALMSHORT uses the same DDS for cutout fronds and an opaque trunk.
    float4 color=tex.sample(sampleFilter,in.uv.xy)*in.color;
    color.a=1; // Opaque coverage, including the offscreen PNG target.
    return worldFog(nightShade(color,in.position,in.fogDepth,night),in.position,in.fogDepth,fogRange,fogColor,air);
}
// Buildings with baked light: uv.z holds the layer and the horizontal coordinate
// (packLightmap), uv.w the vertical one. Everything else keeps its vertex colour.
float3 bakedLight(Out in,texture2d_array<float> lightmaps,texture2d<float> palette) {
    constexpr sampler bakedSampler(filter::linear,address::clamp_to_edge);
    if(in.uv.z<2)return in.color.rgb;
    const float layer=floor(in.uv.z*.5f);
    const float shade=lightmaps.sample(bakedSampler,float2(in.uv.z-layer*2-.5f,in.uv.w),uint(layer)-1).r;
    return 2*palette.sample(bakedSampler,float2((shade*255+.5f)/256,.5f)).rgb; // stored at half, so sunlight can brighten a texture
}
// Ray-traced water reflections (0.19.0): once per map, each building triangle's colour as the world draws it
// (its texture, blurred, times bakedLight at its middle), packed into one uint for the trace kernel.
// info: x the first entry, y 1 when indexed, z the triangles, w 1 when uv.z may hold a lightmap.
kernel void reflectionColourKernel(const device Vertex* vertices [[buffer(0)]],const device uint* indices [[buffer(1)]],
    constant uint4& info [[buffer(2)]],device uint* colours [[buffer(3)]],texture2d<float> tex [[texture(0)]],
    texture2d_array<float> lightmaps [[texture(2)]],texture2d<float> palette [[texture(3)]],uint t [[thread_position_in_grid]]) {
    if(t>=info.z)return;
    constexpr sampler blurred(filter::linear,mip_filter::linear,address::repeat);
    Out o;o.position=0;o.color=0;o.uv=0;o.fogDepth=0;
    for(uint k=0;k<3;++k){const Vertex v=vertices[info.y?indices[t*3+k]:t*3+k];o.position+=v.position/3;o.color+=v.color/3;o.uv+=v.uv/3;}
    if(info.w==0)o.uv.z=0; // a landscape part: its uv.z is a detail repeat, not a lightmap
    const float3 c=tex.sample(blurred,o.uv.xy,level(3)).rgb*bakedLight(o,lightmaps,palette);
    colours[info.x+t]=pack_float_to_unorm4x8(float4(saturate(c),1));
}
// screen: one over the size in pixels, then what is left of the light in a shadow, then the one shade of a full storm (0: none).
// viewRay turns a pixel and its view depth into a view-space point, as nightShade does; sunView points at the sun.
// farFromScreen: the same for the long shadows' map; offsets: the near and long maps' depth offsets
// (against speckles on surfaces that also cast), and 1 when there are long shadows.
// cloudFromScreen: the screen to where the volumetric clouds' picture is over each point, looking up
// towards the sun through the middle of their layer; cloud: how much sun a full cloud takes (0: no
// cloud shadows), the picture's period over the clear stretches' noise period, the clear share, the fill;
// offsets.w: the picture's period over the fill's.
struct ShadowView { float4x4 fromScreen,farFromScreen,cloudFromScreen; float4 screen,viewRay,sunView,offsets,cloud; };
// How lit a point is on one map: four taps a texel apart, each compared over 2 x 2 texels.
float shadowTaps(float4 p,depth2d<float> map,float offset) {
    constexpr sampler nearer(coord::normalized,filter::linear,address::clamp_to_edge,compare_func::less_equal);
    const float2 uv=float2(p.x*.5f+.5f,.5f-p.y*.5f);const float texel=1.f/map.get_width();const float z=p.z-offset;
    return .25f*(map.sample_compare(nearer,uv+float2(-texel,-texel),z)+map.sample_compare(nearer,uv+float2(texel,-texel),z)
        +map.sample_compare(nearer,uv+float2(-texel,texel),z)+map.sample_compare(nearer,uv+float2(texel,texel),z));
}
)METAL"
#define OPENBF42_SHADOW_LIGHT(...) #__VA_ARGS__
#include "shadow_light.inc"
#undef OPENBF42_SHADOW_LIGHT
R"METAL(
float sunlight(float4 at,float depth,constant ShadowView& view,depth2d<float> map,depth2d<float> farMap,
               texture2d<float> cloudHills,texture3d<float> cloudNoise) {
    if(view.screen.w>0)return shadowLightShare(true,1,1-view.screen.w,view.screen.z); // a full storm: one shade under a closed sky (0.24.1)
    const float4 screen=float4(at.x*view.screen.x*2-1,1-at.y*view.screen.y*2,at.z,1);
    float overhead=1; // the volumetric clouds' shadows: their picture where the sun's ray to here crosses their layer
    if(view.cloud.x>0){
        constexpr sampler around(coord::normalized,address::repeat,filter::linear);
        float4 c=view.cloudFromScreen*screen;c/=c.w;
        float cover=cloudHills.sample(around,c.xy).r;
        if(view.cloud.w>0){ // a cloudier sky's fill too (cloudFill): its noise every fill period
            const float2 r=c.xy*view.offsets.w;const float n=cloudNoise.sample(around,float3(r.x,.61f,r.y)).r;
            cover=max(cover,view.cloud.w*smoothstep(0.f,1.f,saturate((n-.55f)/.2f)));
        }
        if(cover>0){
            const float2 q=c.xy*view.cloud.y;const float noise=cloudNoise.sample(around,float3(q.x,.37f,q.y)).r;
            const float clearing=smoothstep(0.f,1.f,saturate((noise-(view.cloud.z-.12f))/.24f)); // as cloudClearMask
            overhead=1-view.cloud.x*smoothstep(.08f,.35f,cover*clearing);
        }
    }
    // A face turned away from the sun already has its shade: things' shadows skip it, the clouds' don't (shadowLightShare).
    const float3 q=float3(at.xy*view.viewRay.xy+view.viewRay.zw,1)*depth;float3 normal=cross(dfdx(q),dfdy(q));
    if(dot(normal,q)>0)normal=-normal;
    if(dot(normal,view.sunView.xyz)<=0)return shadowLightShare(false,1,overhead,view.screen.z);
    float4 p=view.fromScreen*screen;p/=p.w;
    const float rim=max(abs(p.x),abs(p.y));
    const float nearShare=rim<1&&p.z>0&&p.z<1?saturate((1-rim)*8):0.f; // the near map, fading out at its edge
    const float lit=nearShare>0?mix(1.f,shadowTaps(p,map,view.offsets.x),nearShare):1.f;
    float beyond=1; // the long shadows' map (when on): all that isn't in the near one, planes overhead too, under it as well
    if(view.offsets.z>0){
        float4 f=view.farFromScreen*screen;f/=f.w;const float farRim=max(abs(f.x),abs(f.y));
        if(farRim<1&&f.z>0&&f.z<1)beyond=mix(1.f,shadowTaps(f,farMap,view.offsets.y),saturate((1-farRim)*8));
    }
    return shadowLightShare(true,min(lit,beyond),overhead,view.screen.z);
}
fragment float4 lightmapFragment(Out in [[stage_in]], texture2d<float> tex [[texture(0)]],texture2d_array<float> lightmaps [[texture(2)]],
    texture2d<float> palette [[texture(3)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],
    constant float& alphaReference [[buffer(5)]], sampler sampleFilter [[sampler(0)]],constant AtmosphereFrame& air [[buffer(17)]],
    texture2d<float> roofs [[texture(12)]],texture2d<float> patches [[texture(13)]]) {
    float4 color=tex.sample(sampleFilter,in.uv.xy);
    if(color.a<=alphaReference)discard_fragment();
    return worldFogStatic(float4(color.rgb*bakedLight(in,lightmaps,palette),1),in.position,in.fogDepth,fogRange,fogColor,air,roofs,patches);
}
fragment float4 lightmapShadowFragment(Out in [[stage_in]], texture2d<float> tex [[texture(0)]],texture2d_array<float> lightmaps [[texture(2)]],
    texture2d<float> palette [[texture(3)]],depth2d<float> shadows [[texture(4)]],depth2d<float> farShadows [[texture(5)]],
    texture2d<float> cloudHills [[texture(8)]],texture3d<float> cloudNoise [[texture(9)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],
    constant float& alphaReference [[buffer(5)]],constant ShadowView& shadowView [[buffer(15)]], sampler sampleFilter [[sampler(0)]],constant AtmosphereFrame& air [[buffer(17)]],
    texture2d<float> roofs [[texture(12)]],texture2d<float> patches [[texture(13)]]) {
    float4 color=tex.sample(sampleFilter,in.uv.xy);
    if(color.a<=alphaReference)discard_fragment();
    return worldFogStatic(float4(color.rgb*bakedLight(in,lightmaps,palette)*sunlight(in.position,in.fogDepth,shadowView,shadows,farShadows,cloudHills,cloudNoise),1),in.position,in.fogDepth,fogRange,fogColor,air,roofs,patches);
}
fragment float4 terrainShadowFragment(Out in [[stage_in]], texture2d<float> tex [[texture(0)]], texture2d<float> detail [[texture(1)]],depth2d<float> shadows [[texture(4)]],depth2d<float> farShadows [[texture(5)]],
    texture2d<float> cloudHills [[texture(8)]],texture3d<float> cloudNoise [[texture(9)]],
    constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],constant ShadowView& shadowView [[buffer(15)]], sampler sampleFilter [[sampler(0)]],sampler repeatFilter [[sampler(1)]],constant AtmosphereFrame& air [[buffer(17)]],texture2d<float> groundSlopes [[texture(10)]],texture2d<float> roofs [[texture(12)]],texture2d<float> patches [[texture(13)]]) {
    float4 color=tex.sample(sampleFilter,in.uv.xy);
    if(in.uv.z>0.5f){ // the ground's colour holds its normal and, in w, its daylight (terrainVertex)
        color.rgb*=in.color.w;
        color.rgb*=detail.sample(repeatFilter,in.uv.xy*in.uv.w).rgb*2;
    }else color*=in.color;
    if(air.snow.w>0&&air.up.w+dot(airPlace(in.position,in.fogDepth,air),air.up.xyz)<air.snow.z-air.snow.w)
        return float4(mix(fogColor.rgb,color.rgb*air.tint.rgb*fogColor.w*.75f,fogRange.z>0?saturate((fogRange.y-abs(in.fogDepth))/(fogRange.y-fogRange.x)):1.f),1);
        // ^ the sea bed, well under the water (0.24.1): no shadows, wet or mist, which nobody could tell
    color.rgb*=sunlight(in.position,in.fogDepth,shadowView,shadows,farShadows,cloudHills,cloudNoise);
    return worldFogGround(float4(color.rgb,1),in.position,in.fogDepth,fogRange,fogColor,air,groundSlopes,roofs,patches);
}
fragment float4 solidShadowFragment(Out in [[stage_in]], texture2d<float> tex [[texture(0)]],depth2d<float> shadows [[texture(4)]],depth2d<float> farShadows [[texture(5)]],
    texture2d<float> cloudHills [[texture(8)]],texture3d<float> cloudNoise [[texture(9)]],
    constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],constant float& alphaReference [[buffer(5)]],
    constant ShadowView& shadowView [[buffer(15)]], sampler sampleFilter [[sampler(0)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    float4 color=tex.sample(sampleFilter,in.uv.xy)*in.color;
    if(color.a<=alphaReference)discard_fragment();
    return worldFog(float4(color.rgb*sunlight(in.position,in.fogDepth,shadowView,shadows,farShadows,cloudHills,cloudNoise),1),in.position,in.fogDepth,fogRange,fogColor,air);
}
vertex float4 shadowVertex(uint id [[vertex_id]],const device Vertex* vertices [[buffer(0)]],constant float4x4& mvp [[buffer(1)]]) {
    return mvp*float4(vertices[id].position.xyz,1);
}
fragment float4 vehicleTransparentFragment(Out in [[stage_in]], texture2d<float> tex [[texture(0)]],constant float& objectOpacity [[buffer(2)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]], sampler filter [[sampler(0)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {

    float4 color=tex.sample(filter,in.uv.xy)*in.color;
    // StandardMesh/Default transparent pass uses the original texture alpha,
    // source-alpha blending and alpha reference zero (including propeller blur).
    if(color.a<=0)discard_fragment();color.a*=objectOpacity;return worldFog(nightShade(color,in.position,in.fogDepth,night),in.position,in.fogDepth,fogRange,fogColor,air);
}
struct EnvironmentOut { float4 position [[position]];float4 color;float2 uv;float fogDepth;float3 reflection;float lit;float eagleVisibility [[center_no_perspective]]; };
vertex EnvironmentOut environmentVertex(uint id [[vertex_id]],const device Vertex* vertices [[buffer(0)]],
    constant float4x4& mvp [[buffer(1)]],constant float4x4& environmentRotation [[buffer(3)]],
    constant float4x4& normalMatrix [[buffer(4)]],constant float4x4& modelView [[buffer(6)]],const device float4* normals [[buffer(8)]],constant float4* lighting [[buffer(9)]]) {
    const Vertex v=vertices[id];float3 eye=(modelView*v.position).xyz;
    float3 normal=(normalMatrix*normals[id]).xyz;const float normalLength=length(normal);
    normal=normalLength>0?normal/normalLength:float3(0);
    const float eyeLength=length(eye);const float3 eyeDirection=eyeLength>0?eye/eyeLength:float3(0);
    EnvironmentOut o;o.position=mvp*v.position;o.color=v.color;o.uv=v.uv.xy;o.fogDepth=eye.z;o.lit=lighting[6].x;
    o.uv.y+=lighting[6].z;
    o.eagleVisibility=o.lit==2?landscapeVisibility(eye,lighting[6].y):1;
    if(o.lit>0){
        const float lightLength=length(lighting[0].xyz);
        const float3 light=lightLength>0?lighting[0].xyz/lightLength:float3(0);
        const float nDotL=max(0.f,dot(normal,light));
        float3 color=lighting[1].xyz+lighting[4].xyz*lighting[2].xyz*nDotL;
        if(o.lit==2)color=(round(lighting[1].xyz*255)+floor(lighting[2].xyz*(255*nDotL)))/255;
        else if(lighting[5].w>0&&nDotL>0){
            const float3 halfVector=light-eyeDirection;const float lengthHalf=length(halfVector);
            const float spec=lengthHalf>0?pow(max(0.f,dot(normal,halfVector/lengthHalf)),lighting[5].w):0;
            color+=lighting[5].xyz*lighting[3].xyz*spec;
        }
        // GL_LIGHT_MODEL_TWO_SIDE remains false: disabling culling does not
        // flip a glass back-face normal. Primary color includes specular.
        o.color=float4(saturate(color),1);
    }
    // GL_REFLECTION_MAP is generated at vertices. The original stage matrix
    // removes the view rotation and applies its authored 180-degree Y turn.
    o.reflection=(environmentRotation*float4(reflect(eyeDirection,normal),0)).xyz;return o;
}
float4 environmentColor(EnvironmentOut in,float4 base,float3 reflection,float objectOpacity,float4 fogRange,float4 fogColor,float alphaReference,device const NightFrame& night,constant AtmosphereFrame& air) {
    float4 color=base*in.color;color.a*=in.eagleVisibility;
    if(in.lit>0)color.rgb=saturate(color.rgb*2); // Original stage0 MODULATE2X.
    color.rgb=saturate(color.rgb+reflection*(1-color.a));
    if(color.a<=alphaReference)discard_fragment();color.a*=objectOpacity;
    return worldFog(nightShade(color,in.position,in.fogDepth,night),in.position,in.fogDepth,fogRange,fogColor,air);
}
fragment float4 environmentFragment(EnvironmentOut in [[stage_in]],texture2d<float> tex [[texture(0)]],texturecube<float> environment [[texture(2)]],
    constant float& objectOpacity [[buffer(2)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],constant float& alphaReference [[buffer(5)]],sampler filter [[sampler(0)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    constexpr sampler cubeFilter(coord::normalized,address::clamp_to_edge,filter::linear);
    return environmentColor(in,tex.sample(filter,in.uv),environment.sample(cubeFilter,in.reflection).rgb,objectOpacity,fogRange,fogColor,alphaReference,night,air);
}
fragment float4 environment2DFragment(EnvironmentOut in [[stage_in]],texture2d<float> tex [[texture(0)]],texture2d<float> environment [[texture(2)]],
    constant float& objectOpacity [[buffer(2)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],constant float& alphaReference [[buffer(5)]],sampler filter [[sampler(0)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    return environmentColor(in,tex.sample(filter,in.uv),environment.sample(filter,in.reflection.xy).rgb,objectOpacity,fogRange,fogColor,alphaReference,night,air);
}
fragment float4 directionalMeshFragment(EnvironmentOut in [[stage_in]],texture2d<float> tex [[texture(0)]],
    constant float& opacity [[buffer(2)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],
    constant float& alphaReference [[buffer(5)]],sampler filter [[sampler(0)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    float4 color=tex.sample(filter,in.uv);
    if(color.a<=alphaReference||in.eagleVisibility<=0)discard_fragment();
    color.rgb*=in.color.rgb;color.a=opacity*in.eagleVisibility;
    return worldFog(nightShade(color,in.position,in.fogDepth,night),in.position,in.fogDepth,fogRange,fogColor,air);
}
fragment float4 litTransparentFragment(EnvironmentOut in [[stage_in]],texture2d<float> tex [[texture(0)]],
    constant float& objectOpacity [[buffer(2)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],sampler filter [[sampler(0)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    float4 color=tex.sample(filter,in.uv)*in.color;color.rgb=saturate(color.rgb*2);
    if(color.a<=0)discard_fragment();color.a*=objectOpacity;return worldFog(nightShade(color,in.position,in.fogDepth,night),in.position,in.fogDepth,fogRange,fogColor,air);
}
fragment float4 meshParticleFragment(Out in [[stage_in]],texture2d<float> tex [[texture(0)]],constant float& objectOpacity [[buffer(2)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],constant float& alphaReference [[buffer(5)]], sampler filter [[sampler(0)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {

    float4 color=tex.sample(filter,in.uv.xy)*in.color;color.a*=objectOpacity;
    if(color.a<=alphaReference)discard_fragment();return worldFog(nightShade(color,in.position,in.fogDepth,night),in.position,in.fogDepth,fogRange,fogColor,air);
}
// The same, added onto the picture: the mist dims it.
fragment float4 meshParticleAdditiveFragment(Out in [[stage_in]],texture2d<float> tex [[texture(0)]],constant float& objectOpacity [[buffer(2)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],constant float& alphaReference [[buffer(5)]], sampler filter [[sampler(0)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {

    float4 color=tex.sample(filter,in.uv.xy)*in.color;color.a*=objectOpacity;
    if(color.a<=alphaReference)discard_fragment();return worldFogAdditive(nightShade(color,in.position,in.fogDepth,night),in.position,in.fogDepth,fogRange,fogColor,air);
}
fragment float4 skyFragment(Out in [[stage_in]], texture2d<float> tex [[texture(0)]], sampler skySampler [[sampler(0)]]) {

    return tex.sample(skySampler,in.uv.xy);
}
struct ParticleVertex { float4 position,color,uvOffset; };
struct ParticleOut { float4 position [[position]]; float4 color; float2 uv; float fog; float depth; };
vertex ParticleOut particleVertex(uint id [[vertex_id]], const device ParticleVertex* vertices [[buffer(0)]],
    constant float4x4& view [[buffer(1)]], constant float4x4& projection [[buffer(2)]],constant float4& fogRange [[buffer(8)]]) {
    ParticleVertex v=vertices[id];float4 p=view*v.position;p.xy+=v.uvOffset.zw;
    ParticleOut out;out.position=projection*p;out.color=v.color;out.uv=v.uvOffset.xy;
    // Retail SpriteFog.vso writes radial corner fog, independently of the
    // Mac fixed-function eye-depth fog used by world geometry.
    out.depth=p.z;out.fog=fogRange.z>0?(fogRange.y-length(p.xyz))/(fogRange.y-fogRange.x):1.f;return out;
}
fragment float4 particleFragment(ParticleOut in [[stage_in]],texture2d<float> tex [[texture(0)]],constant float4& fogColor [[buffer(4)]],device const NightFrame& night [[buffer(12)]],constant uint& emissive [[buffer(13)]]) {
    constexpr sampler filter(coord::normalized,address::clamp_to_edge,filter::linear);
    float4 color=tex.sample(filter,in.uv)*in.color;
    // ParticleSystem::renderParticles: alpha GREATER than reference zero.
    if(color.a<=0)discard_fragment();
    if(!emissive)color=nightShade(color,in.position,in.depth,night);
    color.rgb=mix(fogColor.rgb,color.rgb*fogColor.w,saturate(in.fog));return color;
}
// swell: a storm's swell here (its slope along x and z, its wave from -1 to 1), mist: how much shows through
// the ground mist. Both from the corners (0.24.1): each sine and exponent for every pixel of a sea that
// fills the view cost the iPad Pro 10.5 about a millisecond a frame.
struct WaterOut { float4 position [[position]]; float4 color,uv; float3 world; float fogDepth; float eagleVisibility [[center_no_perspective]]; float3 swell; float mist; };
vertex WaterOut finiteWaterVertex(uint id [[vertex_id]],const device Vertex* vertices [[buffer(0)]],
    constant float4x4& clip [[buffer(1)]],constant float4x4& view [[buffer(6)]],constant uint& tick [[buffer(8)]],constant float& mapDistance [[buffer(10)]]) {
    Vertex v=vertices[id];float4 p=v.position;
    if(v.uv.z>=0) p.y-=v.uv.w*sin(float((uint(v.uv.z)+tick)&255u)*0.0245436926f);
    const float3 eye=(view*p).xyz;
    WaterOut out;out.position=clip*p;out.color=v.color;out.uv=v.uv;out.world=p.xyz;out.fogDepth=eye.z;
    out.eagleVisibility=landscapeVisibility(eye,mapDistance,140.f/255.f);out.swell=0;out.mist=1;return out;
}
// Give the underside of each existing animated water material diffuse light.
float4 waterUnderside(float4 surface,float4 fogColor,float immersion,float3 position,float4 eyeTime){
    if(immersion<=0)return surface;
    float3 ray=position-eyeTime.xyz;
    float upward=saturate(ray.y/max(length(ray),.001f));
    float light=dot(surface.rgb,float3(.30f,.59f,.11f));
    // Broad skylight and two drifting wave bands give the underside the look
    // of animated texture lighting. Filter the bands at grazing angles.
    float2 phase=float2(dot(position.xz,float2(.61f,.37f)),dot(position.xz,float2(-.29f,.83f)))
                +eyeTime.w*float2(.83f,-.64f);
    float filtered=1.f-smoothstep(.35f,2.4f,max(fwidth(phase.x),fwidth(phase.y)));
    float band=smoothstep(.66f,.98f,.5f+.25f*(sin(phase.x)+sin(phase.y)))*filtered;
    float3 skylight=float3(.34f,.42f,.35f)*(.28f+.85f*light+.34f*band);
    float3 underside=fogColor.rgb+skylight*smoothstep(.01f,.82f,upward);
    return mix(surface,float4(underside,.86f),immersion);
}
fragment float4 finiteWaterFragment(WaterOut in [[stage_in]],texture2d<float> base [[texture(0)]],
    texture2d<float> detail [[texture(1)]],constant float4& fogRange [[buffer(3)]],
    constant float4& fogColor [[buffer(4)]],constant float4& eyeTime [[buffer(6)]],sampler filter [[sampler(0)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    float3 color=base.sample(filter,in.uv.xy).rgb*in.color.rgb+detail.sample(filter,in.uv.xy*16.f).rgb;
    return worldFogDry(waterUnderside(float4(saturate(color),in.eagleVisibility),fogColor,fogRange.w,in.world,eyeTime),in.position,in.fogDepth,fogRange,fogColor,air);
}
)METAL"
#define OPENBF42_WATER_WAVES(...) #__VA_ARGS__
#include "water_waves.inc"
#undef OPENBF42_WATER_WAVES
#define OPENBF42_SEA_SWELL(...) #__VA_ARGS__
#include "sea_swell.inc"
#undef OPENBF42_SEA_SWELL
R"METAL(
inline float2 waterVec2(float x,float y){return float2(x,y);}
inline float3 waterVec3(float x,float y,float z){return float3(x,y,z);}
inline float4 waterVec4(float3 c,float w){return float4(c,w);}
)METAL"
#define OPENBF42_ENHANCED_WATER(...) #__VA_ARGS__
#include "enhanced_water.inc"
#undef OPENBF42_ENHANCED_WATER
R"METAL(
inline float2 cloudVec2(float x,float y){return float2(x,y);}
inline float3 cloudVec3(float x,float y,float z){return float3(x,y,z);}
)METAL"
#define OPENBF42_VOLUMETRIC_CLOUDS(...) #__VA_ARGS__
#include "volumetric_clouds.inc"
#undef OPENBF42_VOLUMETRIC_CLOUDS
R"METAL(
// A storm's sea (0.24.0, sea_state.hpp). shallow: the map's shallow colour, w how far the sea has risen
// above where the corners' colours and depths were worked out; deep: its deep colour, w its colour depth;
// info: its alpha depth, its shallow alpha, 1 when clear water starts at that alpha (Battlefield Vietnam's),
// w the swell's height. All zero: the sea as the map has it.
// mist: the ground mist's lowest height, its density and falloff, and the eye's height.
struct SeaRise {float4 shallow,deep,info,mist;};
float seaMistKept(float height,float distance,constant SeaRise& sea){
    return sea.mist.y<=0?1.f:exp(-airMistDepth(sea.mist.w,height,distance,sea.mist.x,sea.mist.y,sea.mist.z));
}
float3 seaSwellHere(float2 xz,float depth,float time,constant SeaRise& sea){
    const float strong=sea.info.w>0?sea.info.w*seaSwellDepth(depth):0.f;
    return strong>0?float3(seaSwellSlope(xz,time)*strong,seaSwellWave(xz.x,xz.y,time)):float3(0);
}
Vertex seaRisen(Vertex v,constant SeaRise& sea){ // WaterAppearance::vertexColor at the new depth
    if(sea.shallow.w<=0)return v;
    v.uv.w+=sea.shallow.w;const float depth=v.uv.w;
    if(depth<0){v.color=float4(sea.shallow.rgb,sea.info.y);return v;}
    const float share=sea.info.x<=0?(depth>0?1.f:0.f):min(depth/sea.info.x,1.f);
    v.color=float4(mix(sea.shallow.rgb,sea.deep.rgb,min(depth/max(sea.deep.w,.01f),1.f)),sea.info.z>0?mix(sea.info.y,1.f,share):share);
    return v;
}
float3 surfacePoint(Vertex v,float4x4 world,float4 seaState,constant SeaRise& sea){
    float3 p=v.position.xyz;
    if(seaState.y>0||seaState.z>0)
        p.y+=waterWaveOffset((world*v.position).xz,v.uv.z,v.uv.w,seaState);
    const float deep=sea.info.w>0?seaSwellDepth(v.uv.w):0.f;
    if(deep>0){
        const float2 at=(world*v.position).xz;
        p.y+=sea.info.w*deep*seaSwellAt(at.x,at.y,seaState.x);
    }
    return p;
}
vertex WaterOut waterVertex(uint id [[vertex_id]],const device Vertex* vertices [[buffer(0)]],
    constant float4x4& mvp [[buffer(1)]],constant float4x4& modelView [[buffer(6)]],
    constant float4x4& world [[buffer(7)]],constant float4& seaState [[buffer(8)]],constant SeaRise& sea [[buffer(13)]]){
    Vertex v=seaRisen(vertices[id],sea);float4 p=float4(surfacePoint(v,world,seaState,sea),1);
    WaterOut out;out.position=mvp*p;out.color=v.color;out.uv=v.uv;out.world=(world*p).xyz;out.eagleVisibility=1;
    const float3 eye=(modelView*p).xyz;out.fogDepth=eye.z;out.mist=seaMistKept(out.world.y,length(eye),sea);
    out.swell=seaSwellHere(out.world.xz,v.uv.w,seaState.x,sea);return out;
}
struct BfvWaterOut {float4 position [[position]],color;float2 uv;float3 eyeDirection;float fogDepth;float mist;};
vertex BfvWaterOut bfvWaterVertex(uint id [[vertex_id]],const device Vertex* vertices [[buffer(0)]],
    constant float4x4& mvp [[buffer(1)]],constant float4& eye [[buffer(3)]],constant float4& material [[buffer(4)]],
    constant float4& scroll [[buffer(5)]],constant float4x4& modelView [[buffer(6)]],constant float4x4& world [[buffer(7)]],
    constant float4& seaState [[buffer(8)]],constant SeaRise& sea [[buffer(13)]]) {
    Vertex v=seaRisen(vertices[id],sea);if(sea.info.w>0)v.position.xyz=surfacePoint(v,world,float4(seaState.x,0,0,0),sea);
    BfvWaterOut out;out.position=mvp*v.position;
    float3 p=(world*v.position).xyz;float3 toEye=eye.xyz-p;float distanceToEye=max(length(toEye),1e-6f);
    out.eyeDirection=toEye/distanceToEye;
    out.uv=(p.xz+eye.w)/material.x+scroll.xy*scroll.w;
    // BFV's rashaderwater.fx uses UVWSpeed.z as the incidence exponent.
    // The shipped maps disable distance fade with zero (a clamped +infinity).
    float distanceFade=material.y>0?clamp(distanceToEye/material.y,0.f,4.f):4.f;
    out.color=v.color;out.color.a=saturate(pow(max(0.f,1.f-out.eyeDirection.y),scroll.z)*material.z*distanceFade*v.color.a);
    const float3 fromEye=(modelView*v.position).xyz;out.fogDepth=fromEye.z;out.mist=seaMistKept(p.y,length(fromEye),sea);return out;
}
fragment float4 bfvWaterFragment(BfvWaterOut in [[stage_in]],texture2d<float> normals [[texture(0)]],
    texturecube<float> sky [[texture(1)]],sampler filter [[sampler(0)]],constant float4& material [[buffer(0)]],
    constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    constexpr sampler cubeFilter(coord::normalized,address::clamp_to_edge,filter::linear);
    float3 direction=normals.sample(filter,in.uv).rgb*in.eyeDirection;
    float3 reflected=sky.sample(cubeFilter,direction).rgb;
    return worldFogSea(nightShade(float4(mix(in.color.rgb,reflected,material.w),in.color.a),in.position,in.fogDepth,night),in.position,in.fogDepth,fogRange,fogColor,air,in.mist);
}
fragment float4 waterFragment(WaterOut in [[stage_in]], texture2d<float> layer1 [[texture(0)]], texture2d<float> layer2 [[texture(1)]],
    constant float4& settings [[buffer(0)]], constant float4& offset [[buffer(1)]],constant float4& seaState [[buffer(2)]],
    constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],constant float4& eyeTime [[buffer(6)]],constant float4& waterOptics [[buffer(7)]],device const NightFrame& night [[buffer(12)]], sampler waterSampler [[sampler(0)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    float2 uv=in.uv.xy;
    float ripples=0;
    if(seaState.y>0){
        float2 phase=float2(dot(in.world.xz,float2(.55f,.81f)),dot(in.world.xz,float2(-.87f,.28f)))+seaState.x*float2(1.5f,-1.12f);
        // Suppress detail below a pixel at grazing angles.
        float2 detail=1.f-smoothstep(.4f,2.8f,fwidth(phase));
        float2 perturb=sin(phase)*detail;
        uv+=seaState.y*.09f*perturb;ripples=seaState.y*.21f*(perturb.x+perturb.y);
    }
    float4 c=in.color*layer1.sample(waterSampler,uv*settings.x+offset.xy)*layer2.sample(waterSampler,uv*settings.y+offset.zw);
    c.rgb*=1.f+ripples;
    if(seaState.w>0){ // a storm's swell: the side turned to the light brighter, foam breaking on the highest crests
        c.rgb*=1.f+clamp(dot(in.swell.xy,float2(.8f,.6f))*6.f,-.3f,.3f);
        const float crest=smoothstep(.72f,1.f,in.swell.z)*saturate((in.uv.w-1)*.5f)*saturate(seaState.w*2.f);
        c.rgb=mix(c.rgb,float3(.72f,.77f,.76f),.4f*crest*saturate(dot(c.rgb,float3(1.2f)))); // brighter where its own pattern is
    }
    if(seaState.z>0){
        float phase=surfPhase(in.world.xz,in.uv.z,seaState.x);
        float crest=smoothstep(.58f,.98f,sin(phase))*(1.f-smoothstep(.6f,2.5f,fwidth(phase)));
        float broken=.62f+.20f*sin(dot(in.world.xz,float2(.34f,-.21f)))+.15f*sin(dot(in.world.xz,float2(.18f,.64f))+seaState.x*.4f);
        float foam=saturate(1.9f*seaState.z)*shoreBand(in.uv.z,in.uv.w)*crest*broken;
        c.rgb=mix(c.rgb,float3(.79f,.85f,.80f),foam);c.a=mix(c.a,1.f,foam*.7f);
    }
    c=nightShade(c,in.position,in.fogDepth,night);
    // A rising face can pass between the near plane and the eye while the
    // eye itself is still in air. Shade the wet side using its triangle plane.
    if(waterOptics.w>0 && fogRange.w<1){
        float3 n=cross(dfdx(in.world),dfdy(in.world));
        float across=dot(in.world-eyeTime.xyz,n)*sign(n.y)/max(length(n),1e-8f);
        // The triangle plane is infinite. A distant crest can put the eye
        // on its negative side even when every nearby wave is below the eye.
        // Only the water crossing the camera near plane can supply this cue.
        float nearEye=1.f-smoothstep(.10f,.50f,length(in.world-eyeTime.xyz));
        float wet=nearEye*smoothstep(0.f,.02f,across);
        if(wet>fogRange.w){
            float4 medium=mix(waterOptics,fogColor,fogRange.w);
            c=waterUnderside(c,medium,wet,in.world,eyeTime);
            return worldFogSea(c,in.position,in.fogDepth,fogRange,fogColor,air,in.mist);
        }
    }
    return worldFogSea(waterUnderside(c,fogColor,fogRange.w,in.world,eyeTime),in.position,in.fogDepth,fogRange,fogColor,air,in.mist);
}
// Enhanced water, coloured by waterShade (enhanced_water.inc) from the map's palette instead of
// its water textures. The waves are four reads of the wave tile (water_tile.hpp), the rough and
// calm stretches one read of the weather tile. The original highlight pass is left out.
struct WaterLook { float4 sunDirection,glint,light,ambient,horizon,zenith,hue,shallowTint,deepTint,depths,wind,reflect,prevRight,prevUp,prevForward,traced; };
// The sky the water reflects (0.12.0): the map's own sky from its picture (water_sky.hpp) where the
// mirrored view points, blurred as much as the unseen ripples blur it, and the 3D clouds' last
// picture over it where that view was on the screen (clouds are far enough away to be taken as
// endlessly far); near the screen's edges they fade out to the sky alone.
float4 waterSkyReflection(float3 mirrored,float spread,constant WaterLook& look,texture2d<float> skyPicture,texture2d<float> clouds) {
    if(look.reflect.x<=0)return float4(0);
    constexpr sampler around(s_address::repeat,t_address::clamp_to_edge,filter::linear,mip_filter::linear);
    float3 sky=skyPicture.sample(around,waterSkyPictureUV(mirrored),level(log2(max(spread*look.reflect.z*.15915494f,1.f)))).rgb;
    const float z=dot(mirrored,look.prevForward.xyz);
    if(look.reflect.y>0&&z>1e-3){
        const float2 ndc=float2(dot(mirrored,look.prevRight.xyz),dot(mirrored,look.prevUp.xyz))/z,uv=float2(ndc.x*.5f+.5f,.5f-ndc.y*.5f);
        const float edge=saturate(min(min(uv.x,1-uv.x),min(uv.y,1-uv.y))*10);
        if(edge>0){
            constexpr sampler clamped(address::clamp_to_edge,filter::linear);
            const float4 cloud=clouds.sample(clamped,uv);sky=mix(sky,cloud.rgb+sky*cloud.a,edge);
        }
    }
    return float4(sky,1);
}
fragment float4 enhancedWaterFragment(WaterOut in [[stage_in]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],
    constant float4& eyeTime [[buffer(6)]],constant WaterLook& look [[buffer(16)]],
    texture2d<float> waveTile [[texture(2)]],texture2d<float> weatherTile [[texture(3)]],
    texture2d<float> skyPicture [[texture(6)]],texture2d<float> clouds [[texture(7)]],constant AtmosphereFrame& air [[buffer(17)]],
    texture2d<float> traced [[texture(8)]]) {
    constexpr sampler tileSampler(address::repeat,filter::linear,mip_filter::linear);
    const float2 xz=in.world.xz,wind=look.wind.xy;
    const float footprint=max(max(length(dfdx(xz)),length(dfdy(xz))),.001f);
    const float4 t0=waveTile.sample(tileSampler,waterLayerUV(xz,eyeTime.w,wind,0),bias(waterTileBias()));
    const float4 t1=waveTile.sample(tileSampler,waterLayerUV(xz,eyeTime.w,wind,1),bias(waterTileBias()));
    const float4 t2=waveTile.sample(tileSampler,waterLayerUV(xz,eyeTime.w,wind,2),bias(waterTileBias()));
    const float4 t3=waveTile.sample(tileSampler,waterLayerUV(xz,eyeTime.w,wind,3),bias(waterTileBias()));
    const float2 weather=weatherTile.sample(tileSampler,waterWeatherUV(xz)).xy;
    float4 surface=waterSurfaceFrom(t0,t1,t2,t3,wind);const float3 view=normalize(eyeTime.xyz-in.world);
    if(look.wind.w>0){ // a storm's swell under the small waves
        surface.y+=in.swell.x;surface.z+=in.swell.y;surface.x+=look.wind.w*.6f*in.swell.z;
    }
    if(look.reflect.w>0&&footprint<.015f){ // rain: rings where the drops land, near enough to see (and worked out only there, 0.24.1)
        const float2 rings=waterRainRings(xz,eyeTime.w,look.reflect.w)*(1-smoothstep(.006f,.015f,footprint)); // gone before they would shimmer
        surface.y+=rings.x;surface.z+=rings.y;
    }
    const float4 normalSea=waterNormalAndSea(in.uv.w,surface,weather,look.wind.z);
    const float4 mirror=waterReflection(normalSea,surface,view);
    float4 reflected=waterSkyReflection(mirror.xyz,mirror.w,look,skyPicture,clouds);
    if(look.traced.x>0){ // 0.19.0: the hills and buildings the rays found, bent by the waves and blurred as the sky is
        constexpr sampler pictured(address::clamp_to_edge,filter::linear,mip_filter::linear);
        const float bend=look.traced.y/(1+abs(in.fogDepth)/100);
        const float2 uv=in.position.xy*look.traced.zw+normalSea.xz*bend*float2(look.traced.z/look.traced.w,1);
        const float4 land=traced.sample(pictured,uv,level(log2(max(mirror.w*look.reflect.z*.15915494f,1.f))));
        reflected.rgb=reflected.rgb*(1-land.a)+land.rgb; // water_reflection.hpp's reflectionOverSky: already multiplied by its cover
    }
    const float4 colour=waterShade(look.hue.rgb,look.shallowTint.rgb,look.deepTint.rgb,look.depths.x,look.depths.y,look.depths.z,
        in.uv.w,in.uv.z,surface,weather,waterFoamPattern(t2,t3),view,footprint,eyeTime.w,look.wind.z,
        look.sunDirection.xyz,look.glint.rgb,look.light.rgb,look.ambient.rgb,look.horizon.rgb,look.zenith.rgb,
        reflected);
    return worldFogSea(colour,in.position,in.fogDepth,fogRange,fogColor,air,in.mist);
}
struct WaterHighlight { float4 position [[position]]; float4 color; float2 uv; float3 lookup; float fogDepth; };
vertex WaterHighlight waterHighlightVertex(uint id [[vertex_id]], const device Vertex* vertices [[buffer(0)]],
    constant float4x4& mvp [[buffer(1)]], constant float4& eye [[buffer(3)]], constant float4x4& lookupRotation [[buffer(4)]],
    constant float4x4& modelView [[buffer(6)]],constant float4x4& world [[buffer(7)]],constant float4& seaState [[buffer(8)]],constant SeaRise& sea [[buffer(13)]]) {
    Vertex v=seaRisen(vertices[id],sea);v.position.xyz=surfacePoint(v,world,seaState,sea);WaterHighlight out;out.position=mvp*v.position;out.color=v.color;out.uv=v.uv.xy;
    // Zero-wave water: camera-space reflection, inverse view rotation, then
    // retail Y rotation 180 degrees. Compute at vertices, as fixed-function did.
    float3 incident=normalize((world*v.position).xyz-eye.xyz);out.fogDepth=(modelView*v.position).z;
    out.lookup=(lookupRotation*float4(reflect(incident,float3(0,1,0)),0)).xyz;
    return out;
}
fragment float4 waterHighlightFragment(WaterHighlight in [[stage_in]], texturecube<float> halfVectors [[texture(0)]],
    texture2d<float> normalMap [[texture(1)]], constant float4& settings [[buffer(0)]], constant float4& color [[buffer(1)]],constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]], sampler normalSampler [[sampler(0)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    constexpr sampler cubeSampler(coord::normalized,address::clamp_to_edge,filter::linear);

    float3 halfVector=halfVectors.sample(cubeSampler,in.lookup).rgb;
    float3 normal=normalMap.sample(normalSampler,in.uv*settings.x+settings.yz,bias(settings.w)).rgb;
    // SELECT texture; DOTPRODUCT3(texture,current); MODULATE(factor,current).
    // Each alpha stage selects the original diffuse alpha, not normal-map alpha.
    float shine=saturate(4.0f*dot(halfVector-0.5f,normal-0.5f));
    return worldFogAdditive(float4(color.rgb*shine,in.color.a),in.position,in.fogDepth,fogRange,fogColor,air);
}
struct HudVertex { float4 position; float4 color; };
struct HudOut { float4 position [[position]]; float4 color; };
vertex HudOut crosshairVertex(uint id [[vertex_id]],const device HudVertex* vertices [[buffer(0)]]) {
    HudOut out;out.position=vertices[id].position;out.color=vertices[id].color;return out;
}
fragment float4 crosshairFragment(HudOut in [[stage_in]]) {return in.color;}
struct MenuVertex { float4 position; float4 color; float4 uv; };
struct MenuOut { float4 position [[position]]; float4 color; float2 uv; };
vertex MenuOut menuVertex(uint id [[vertex_id]],const device MenuVertex* vertices [[buffer(0)]]) {
    MenuOut out;out.position=vertices[id].position;out.color=vertices[id].color;out.uv=vertices[id].uv.xy;return out;
}
fragment float4 menuFragment(MenuOut in [[stage_in]],texture2d<float> tex [[texture(0)]],constant uint2& mode [[buffer(0)]]) {
    constexpr sampler linearSampler(coord::normalized,address::clamp_to_edge,filter::linear);
    constexpr sampler pointSampler(coord::normalized,address::clamp_to_edge,filter::nearest);
    constexpr sampler repeatLinear(coord::normalized,address::repeat,filter::linear);
    constexpr sampler repeatPoint(coord::normalized,address::repeat,filter::nearest);
    float4 pixel=(mode.y&2)?(mode.x?tex.sample(repeatLinear,in.uv):tex.sample(repeatPoint,in.uv)):
                              (mode.x?tex.sample(linearSampler,in.uv):tex.sample(pointSampler,in.uv));
    // Texture+0x3e: the retail font combiner whitens RGB, preserving the
    // L8 -> ARGB32 fallback's luminance alpha, then modulates PaintData.
    if(mode.y&1)pixel.rgb=1;
    float4 result=pixel*in.color;
    // Original Chat BfListBoxData: alpha function6 (GREATER), reference0;
    // BfNewListBoxNode disables blending for both glyph and edge passes.
    if((mode.y&4)&&!(result.a>0))discard_fragment();
    if((mode.y&8)&&!(result.a>127.f/255.f))discard_fragment();
    return result;
}
)METAL"
#include "mod_sky_shaders.inc"
#include "volumetric_clouds_shaders.inc"
#include "weather_shaders.inc"
#include "sun_rays_shaders.inc"
#include "night_sky_shaders.inc"
#include "normal_map_shaders.inc"
#include "bfv_forest_shaders.inc"
;


static constexpr unsigned defaultWakeBotCount=63;
#if TARGET_OS_IPHONE
static constexpr MTLPixelFormat clientColorFormat=MTLPixelFormatBGRA8Unorm; // CAMetalLayer on iOS rejects RGBA8.
#else
static constexpr MTLPixelFormat clientColorFormat=MTLPixelFormatRGBA8Unorm;
#endif
static uint64_t engineParticleOwnerId(size_t model,size_t visual,size_t level,size_t node) {
    bf::demand(model<65535&&visual<4095&&level<255&&node<1048575,"Engine particle identity overflow");
    return (uint64_t(3)<<60)|(uint64_t(model+1)<<40)|(uint64_t(visual+1)<<28)|(uint64_t(level+1)<<20)|uint64_t(node+1);
}
static NSURL* roundStopLogURL(){
    NSURL* library=[NSFileManager.defaultManager URLsForDirectory:NSLibraryDirectory inDomains:NSUserDomainMask].firstObject;
    return [library URLByAppendingPathComponent:@"Logs/OpenBF42/round-stops.log"];
}
static NSUserDefaults* clientPreferences=NSUserDefaults.standardUserDefaults;
#if TARGET_OS_IPHONE
static bool eventModifierDown(NSEvent* event){return event.keyIsDown;}
#else
static bool eventModifierDown(NSEvent* event){
    const auto flags=event.modifierFlags;
    auto pressed=[&](NSUInteger family,NSUInteger pair,NSUInteger side){
        return (flags&pair)?bool(flags&side):bool(flags&family);
    };
    switch(event.keyCode){
        case 56:case 60:return pressed(NSEventModifierFlagShift,NX_DEVICELSHIFTKEYMASK|NX_DEVICERSHIFTKEYMASK,
            event.keyCode==56?NX_DEVICELSHIFTKEYMASK:NX_DEVICERSHIFTKEYMASK);
        case 59:case 62:return pressed(NSEventModifierFlagControl,NX_DEVICELCTLKEYMASK|NX_DEVICERCTLKEYMASK,
            event.keyCode==59?NX_DEVICELCTLKEYMASK:NX_DEVICERCTLKEYMASK);
        case 58:case 61:return pressed(NSEventModifierFlagOption,NX_DEVICELALTKEYMASK|NX_DEVICERALTKEYMASK,
            event.keyCode==58?NX_DEVICELALTKEYMASK:NX_DEVICERALTKEYMASK);
        case 57:return flags&NSEventModifierFlagCapsLock;
        default:return false;
    }
}
#endif
static NSString* frontKeySettingsName(const bf::GameModActivation& mod){
    NSString* profile=[clientPreferences stringForKey:@"OpenBF42Profile"];if(!profile)profile=@"Custom";
    return [NSString stringWithFormat:@"OpenBF42KeyBindings.%s.%@",mod.mod().id.c_str(),profile];
}
static bf::FrontKeyBindings savedFrontKeys(const bf::GameModActivation& mod){
    NSString* profile=[clientPreferences stringForKey:@"OpenBF42Profile"];if(!profile)profile=@"Custom";
    auto result=bf::FrontKeyBindings::load(mod,profile.UTF8String);
    for(id row in [clientPreferences arrayForKey:frontKeySettingsName(mod)]){
        if(![row isKindOfClass:NSArray.class]||[row count]!=5||![row[0] isKindOfClass:NSString.class]||
           ![row[1] isKindOfClass:NSString.class]||![row[2] isKindOfClass:NSNumber.class]||
           ![row[3] isKindOfClass:NSNumber.class]||![row[4] isKindOfClass:NSString.class])continue;
        result.restore({[row[0] UTF8String],[row[1] UTF8String],[row[2] intValue],[row[3] unsignedIntValue]},[row[4] UTF8String]);
    }
    return result;
}
static NSString* airSettingsPreferenceKey(const bf::GameModActivation& mod){
    NSString* profile=[clientPreferences stringForKey:@"OpenBF42Profile"];if(!profile)profile=@"Custom";
    return [NSString stringWithFormat:@"OpenBF42AirControls.%s.%@",mod.mod().id.c_str(),profile];
}
static bf::FrontAirSettings savedAirSettings(const bf::GameModActivation& mod){
    NSString* profile=[clientPreferences stringForKey:@"OpenBF42Profile"];if(!profile)profile=@"Custom";
    auto settings=bf::FrontAirSettings::load(mod,profile.UTF8String);
    NSDictionary* saved=[clientPreferences dictionaryForKey:airSettingsPreferenceKey(mod)];
    for(NSString* key in saved)if([saved[key] isKindOfClass:NSNumber.class])settings.set(key.UTF8String,[saved[key] floatValue]);
    return settings;
}


// One headset eye being drawn (Vision Pro surround, 0.21.0): the head and eye relative to where
// the surround began (game axes), and the eye's projection as the headset gives it (right-handed).
struct StereoEyePass{bool active=false;simd::float4x4 headEye=matrix_identity_float4x4,projection=matrix_identity_float4x4;};
@interface Renderer : NSObject<MTKViewDelegate> {
@public
    std::shared_ptr<bf::Vfs> levelAssetsOwner; // Selected levels outlive all lazy readers.
    std::optional<bf::GameModActivation> gameMod;
    std::unique_ptr<bf::ModExtensionRuntime> modExtensions;
    bf::ModVehiclePresentation modVehiclePresentation;
    bf::VehicleMusicPlayer vehicleMusic;
    bf::ModLockFeedback lockFeedback;
    float yaw, pitch, distance, extent, sea;
    bool walking;
    bf::Terrain terrain;
    bf::ObjectIdentityRegistry hostedIdentities; // Outlives camera, player and projectile owners.
    bool rosterMode;
    bool remoteWorld; // Server-created actors only; never start a local hosted match.
    std::shared_ptr<bf::net::NetworkClientLevel143> remoteLevel;
    std::shared_ptr<bf::OnlineMovementLog> movementLog;
    std::shared_ptr<bf::ObjectGameplaySound> remoteSounds;
    std::shared_ptr<bf::net::NetworkClientBridge143> remoteBridge;
    uint64_t remoteGeneration;
    bf::FrontKeyBindings gameplayBindings;
    std::set<std::string> deviceHeld,devicePresses;
    bool hardwareInputs;
    bf::V2 remoteMouseDelta;
    bf::PlayerRenderViewSharedState remoteViewShared;
    std::unique_ptr<bf::PlayerRenderView> remoteView;
    uint32_t remoteRenderFrame;
    std::optional<uint64_t> preparedRemoteGeometryRevision;
    bool menuOnly; // Front-end presentation owns no world until a map is selected.
    std::filesystem::path demoOutput;
    std::unique_ptr<bf::demo::Writer> demoWriter;
    std::unique_ptr<bf::demo::Reader> demoReader;
    bf::demo::Frame demoFrame;
    std::optional<bf::demo::Frame> nextDemoFrame;
    bf::MatchOrbit demoOrbit;
    std::string demoTarget,demoError;
    std::set<unsigned short> demoFreeKeys;
    std::function<void()> demoReceive;
    bf::M4 demoOriginalCamera,demoFreeCamera;
    bf::V3 demoLastTarget;
    bool demoInsideReceive,demoPaused,demoEnded,demoApplying,demoHaveCamera,demoHaveTarget;
    double demoSeconds,demoBudget;
    unsigned demoSpeed;
    bool demoFreeBoost;
    std::optional<double> demoSeekTarget;
    bool demoPauseAfterSeek,demoMuteAfterSeek;
    std::chrono::steady_clock::time_point demoPrevious;
    size_t demoInput,demoBudgetSample,demoWeaponTime,demoHit;
    bool demoDeliveringHit,demoLegacyDiverged;
    double demoCameraMismatchTime;
    unsigned wakeBotCount;
    std::optional<bf::FrontMatchSettings> frontMatchSettings;
    uint32_t wakeStartSeed;
    std::filesystem::path levelArchive;
    bf::Scene scene;
    BfvForestDraw forestDraw;
    bf::V3 objectManagerCameraPosition;
    std::unique_ptr<bf::SceneAnimation> sceneAnimation;
    std::vector<MovingSceneDraw> movingScenery;
    std::unique_ptr<bf::LocalWalker> walker;
    DrawBatch walkerShade;
    bf::VehicleModels vehicleModels;
    std::vector<bf::VehicleModelIndex> vehicleModelIndices;
    bf::VehicleWeaponCatalog weaponCatalog;
    std::vector<bf::MountedSoldierIkBindings> mountedSoldierIk;
    bf::SoldierInventoryCatalog soldierInventoryCatalog;
    int equippedKitIndex;
    struct Appearance {int body=1,head=1;int slot()const{return (body-1)*2+head;}};
    std::map<int,Appearance> selectedAppearances;
    int equippedAppearance;
    std::unique_ptr<EagleSoldierDraw> eagleSoldier;
    unsigned eagleFootCamera;
    std::optional<bf::ProvingGround> provingGround;
    double rangeSelectedUntil;

    std::vector<std::string> eagleCanopyFrames;
    uint32_t eagleCanopyOpened;
    std::optional<uint32_t> eagleSoldierDeathFrame;
    std::map<std::string,std::vector<DrawBatch>> vehicleBatches;
    std::map<std::string,std::vector<DrawBatch>> particleMeshBatches;
    std::map<std::pair<size_t,size_t>,TrackDraw> vehicleTracks;
    std::map<int,AnimatedBundleDraw> canopyModels;
    std::map<int,SoldierModelDraw> soldierModels;
    bf::ViewSmoother footView,vehicleView,seatView; // the player's own vehicle, and the view from its seat (iOS)
    int64_t vehicleViewSeat;
    // Every part of the player's vehicle (turrets, guns, camera mounts) relative to its body, smoothed
    // like the body. docs/superpowers/specs/2026-12-04-ios-rumble-gyro-design.md
    std::vector<bf::ViewSmoother> partViews;std::vector<bf::ViewPose> shownParts;int64_t partModel;bool partsSmoothed;
    // Every other vehicle's hull in a local game (bots' planes, tanks, ships), and this frame's shift
    // from where the step left each one to where it is drawn; what rides on them moves with it (iOS).
    bf::FleetSmoother fleetView;std::vector<float4x4> fleetShift;std::vector<DrawRide> fleetCarry; // fleetShift as rides, for drawing
    std::vector<std::pair<float3,float>> feedbackBlasts; // where and how big, since rumble last asked (iOS)
    std::array<float,4> spawnHover; // the spawn menu button under the pointer, for its hover tick (iOS)
    float2 padMove; // the controller's left stick as a share of full, in a local game (iOS); 0 otherwise
    bool gamePaused; // P in a local round, as in the original (c_GITogglePause)
    std::chrono::steady_clock::time_point pauseStarted;
    bf::RemoteInfantryView remoteInfantryView;
    float remoteFrameSeconds,remoteSubmarineFrameSeconds;
    bf::HudView remoteHud;
    bool remoteResultsActive,remoteResultsScoreboard,remoteResultsToggled,remoteResultMusicPlayed;
    float remoteResultsClock;
    std::function<void(bf::FrontMusicTrack)> remoteResultMusic;
    // Retail excludes the sender from the relay. Track recent local output so
    // servers which reflect it cannot play the same call a second time.
    struct SubmittedRadio {bf::net::ServerRadioMessageEvent event;std::chrono::steady_clock::time_point expires;};
    std::deque<SubmittedRadio> submittedRadio;
    bf::net::NetworkChatInbox remoteChatInbox;
    bf::net::NetworkChatOutbox remoteChatOutbox;
    std::string remoteServerMessage;
    bf::SpawnMenuProfile remoteBannerProfile,remoteVoteProfile;
    bf::RemoteVote164 remoteVotes;
    std::map<std::string,float> remoteBannerNumbers;
    std::map<std::weak_ptr<bf::SkinnedMesh>,RemoteSkinDraw,std::owner_less<>> remoteSkinDraws;
    size_t lastRemoteSkinCount;
    SoldierBodyDraw soldierBody;
    std::array<EncounterSoldierDraw,2> encounterDraws;
    std::map<uint64_t,uint64_t> encounterEffectOwners;
    size_t encounterDrawnBodies,encounterDrawnWeapons,encounterDrawnHands,firstPersonParticleMeshes;
    std::vector<std::unique_ptr<RetainedSoldierDraw>> retainedSoldierDraws;
    unsigned soldierVariantOrdinal;
    bf::Vfs* modelAssets;
    std::string selectedLevelScript;
    std::map<std::string,id<MTLTexture>> vehicleTextures;
    // World textures within the device's size limit, compressed where the GPU samples DXT directly.
    // Set on iOS when a map loads; the Mac keeps no limit. docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md
    uint32_t textureLimit;bool compressedTextures;std::optional<bf::TextureBudget> textureBudget;
    uint64_t textureBytes;size_t worldTextureCount;
    bf::V3 defaultModelColor;
    bool samplingSoldierVisual;
    float soldierVisualSeconds;
    std::map<std::string,std::unique_ptr<bf::HandheldModel>> handheldModels;
    std::map<std::string,std::string> eagleFirstPersonProjects;
    std::map<std::string,bf::ce::HandheldPose> eagleEquipmentPoses;
    double eagleEquipmentWalkPhase;
    uint64_t eagleEquipmentLastFrame;
    std::map<std::string,std::unique_ptr<bf::SoldierKitVisualModel>> soldierKitModels;
    const bf::SoldierPreview* handheldSoldier;
    size_t handheldLife;
    std::string handheldKit;
    bf::Player player;
    bf::ContactMaterialLoad contactProfile;
    bf::DamageMaterials damageProfile;

    std::unique_ptr<bf::VehicleProjectileWorld> remoteProjectiles;
    std::string soldierScript;
    bf::SoldierPreviewSettings previewSettings;
    bf::AnimationScriptProfile landAnimations;
    bf::CameraShakeDefinitions cameraShakes;
    float cameraFrameSeconds;
    size_t cockpitOpaqueBatches,cockpitTransparentBatches;
    size_t rigidBatchesDrawn,rigidBatchesCulled;bool auditDisableRigidCulling;
    std::function<void()> auditRemoteMeshSelection;
    size_t environmentDrawBatches,environmentViewMatrixBuilds;
    bf::SoldierLookLimits lookLimits;
    bf::SoldierMouseSettings mouseSettings;
    bf::VehicleViewSettings vehicleViewSettings,airViewSettings;
    float renderViewFieldOfView; // Last value applied to this render view.
    float startupWorldFieldOfView; // Original executed VideoDefault, before runtime camera/zoom changes.
    bf::CrosshairProfile crosshair;
    std::map<std::pair<size_t,size_t>,bf::MountedCrosshairDefinition> mountedCrosshairs;
    std::map<std::string,bf::MountedCrosshairDefinition> handCrosshairs;
    std::map<std::string,bf::SoldierAmmoHudDefinition> handHudDefinitions;
    std::map<std::pair<size_t,size_t>,bf::VehicleHudDefinition> vehicleHudDefinitions;
    bf::SoldierPreviewControls pendingControls;
    int pendingSeat;
    bool pendingReload;
    int pendingItemScroll;
    bf::SoldierSpawnCatalog spawnCatalog;
    int deploymentTeam;
    bf::ConquestCatalog conquestCatalog;
    std::vector<ConquestFlagDraw> conquestFlags;
    std::optional<bf::CaptureTheFlag> localCtf;
    std::vector<ConquestFlagDraw> ctfDraws;
    std::map<int,std::string> ctfSounds;
    bf::ConquestFeedback conquestFeedback;
    std::map<std::string,float> conquestHudNumbers,debriefingNumbers,artilleryNumbers;
    bf::ConquestRoundText conquestRoundText;
    bf::ConquestCaptureMessages conquestMessages;
    bf::ConquestRoundAction pendingRoundAction;
    bf::PlayerScoreState personalScores;
    bf::VehicleHudCrewState vehicleCrewHud;
    bf::SpawnMenuProfile damageHudProfile;
    std::map<std::string,float> damageHudNumbers;
    bf::IngameChat ingameChat;
    bf::ChatControls chatControls;
    bf::ChatMessageSink chatMessagePublished;
    bf::SubmarineHud submarineHud;
    bf::SpawnMenuProfile submarineHudProfile,submarineBeforeMapProfile;
    std::map<std::string,float> submarineHudNumbers;
    std::string localPlayerName;
    bool committedMapFullscreen,scoreHudFullscreen,scoreboardHeld;
    std::array<int,3> scoreboardOffset;
    bool artilleryFovSaved;float artillerySavedFov;
    bf::CombatAreaSettings combatAreaSettings;
    bf::SoldierSoundProfile soldierSounds;
    std::map<int,bf::SoldierSoundProfile> teamSoldierSounds;
    std::map<int,std::string> radioPerformances;
    std::map<int,std::string> teamOutsidePerformances;
    int soldierVisualTeam;
    std::string outsideSoundPerformance;
    bool outsideWarningArmed;
    bf::CombatAreaWarning remoteCombatWarning;
    bf::VehicleEffectSounds effectSounds;
    bf::ParticleEffects particleEffects;
    bf::RemoteVehicleEffects180 remoteVehicleEffects;
    bf::ParticleRandom effectRandom;
    std::unique_ptr<bf::ParticleScene> particles;
    std::map<std::string,id<MTLTexture>> particleTextures;
    std::string particleProblem;
    std::map<uint64_t,std::pair<size_t,size_t>> particleOwners;
    struct AttachedParticleOwner {size_t model,node;bf::M4 relative;};
    std::map<uint64_t,AttachedParticleOwner> attachedParticleOwners;
    bf::M4 modHudWorldToClip;
    struct EngineParticleOwner {size_t model,visual,level,node;};
    std::map<uint64_t,EngineParticleOwner> engineParticleOwners;
    std::map<uint64_t,bf::V3> weaponParticleVelocities;
    std::map<uint64_t,bf::WeaponEffectParent> muzzleParticleParents;
    std::map<uint64_t,WeaponPresentedEffect> projectileEffects,muzzleEffects,remoteArmorSounds;
    uint64_t weaponEffectSerial;
    bf::AnimationRandomStream soundRandom;
    uint64_t soldierSoundOwner,collisionSoundOwner;
    bf::SpawnMenuProfile spawnMenuProfile;
    bf::SpawnMenuProfile combatWarningProfile,hitIndicationProfile;
    bf::SpawnMenuProfile conquestHudProfile,scoreboardProfile,debriefingHeadingProfile,debriefingProfile,messageProfile,artilleryProfile;
    bf::SpawnMenuProfile roundClockProfile,winchHudProfile;
    bf::SpawnMenuProfile radioMenuProfile;
    bf::RadioControls radioControls;
    bf::RadioWheel radioWheel;
    std::optional<bf::M4> radioCamera;
    float radioProjectionY;
    std::chrono::steady_clock::time_point nextRadioSpot;
    bf::RadioKeyState radioKeyState;
    std::set<unsigned short> radioKeys;
    float radioInputTime;
    std::map<std::string,float> radioMenuNumbers;
    bf::SpawnMenuState spawnMenu;
    bf::SpawnMenuMap spawnMap;
    bf::SpawnMapProfile spawnMapProfile;
    std::optional<bf::SpawnMapProfile> objectiveMapProfile;
    bf::GameplayMapState objectiveMap;
    bf::GameplayMapProfile gameplayMapProfile;
    bf::GameplayMapState gameplayMap;
    bf::GameplayMapScoutState scoutMapState;
    std::vector<bf::GameplayMapScoutIcon> scoutMapIcons;
    bf::GameplayMapRadarState radarMapState;
    bf::GameplayMapRadarFrame radarMapFrame;
    bf::KitMenuProfile kitProfile;
    bf::HudProfile hudProfile;
    bf::KitMenuInteraction kitInteraction;
    bool staticMinimap;
    bf::MenuLexicon lexicon;
    std::map<std::string,bf::MenuFont> menuFonts;
    std::map<std::string,id<MTLTexture>> menuTextures,fontTextures;
    std::map<std::string,id<MTLTexture>> modHudImages;
    std::string modHudTextFont,radioWheelFont;
    std::shared_ptr<bf::FrameMonitor> frameMonitor;
    bool hudHidden; // openbf42.hud 0 (0.18.0)
    float soldierSight,soldierSightCosine; // how far and how wide the last frame looked
    float soldierHeightShare;uint64_t skinFrame;unsigned soldiersBent; // a soldier's share of the picture one metre away (0.28.1)
    bf::PhotoMode photo;double photoClock;bool photoPaused;bf::M4 lastCamera; // photo mode (0.18.0), and the camera the last frame had, in map space
    id<MTLTexture> groundSlopes; // the terrain's slopes for the wet look (0.16.0), made once a map
    id<MTLRenderPipelineState> groundPipeline; // the terrain's draw without sun shadows, reading them
    int consoleFpsFrames;double consoleFpsSince;float consoleFps; // console.showFPS (client_console_draw.inc)
    std::map<std::string,std::vector<float>> aircraftHudIconRows;
    std::map<std::pair<std::string,std::string>,std::optional<bf::V2>> aircraftHudClearanceBands;
    bf::RenderFont nameTagFont;id<MTLTexture> nameTagTexture;bf::PlayerNameTags nameTags;
    bf::NameTagRanges nameTagRanges;float nameTagElapsed;size_t nameTagDrawCount;
    std::optional<bf::SpawnMenuFrame> frontFrame;
    bool menuPointerVisible;
    size_t menuPointerDraws;
    StereoEyePass stereoEye; // set only while a headset eye is drawn
    float stereoFar;         // the far plane of the last frame drawn in the window, for the headset's depth range
    Renderer* frontBackdrop; // Selected loaded world behind the original Ready panel.
    std::function<void()> prepareRemoteBriefing;
    std::vector<std::shared_ptr<bf::MenuEditState>> frontEditors;
    std::shared_ptr<bf::MenuEditState> frontFocusedEditor;
    std::optional<bf::SpawnMenuDraw> frontCaret;
    std::chrono::steady_clock::time_point frontEditPrevious;
    bf::FrontMovie frontMovie;
    bool frontPlayingIntro;
    std::string frontMovieName;
    std::string levelMusic;
    std::chrono::steady_clock::time_point frontMovieStart;
    uint64_t frontMovieFrames;
    std::map<size_t,std::string> vehicleMapIcons;
    bf::V2 menuMouse;
    std::unique_ptr<bf::AiInfantryEncounter> infantryEncounter;
    size_t encounterCameraActor;
    double encounterAccumulator;
    float encounterFrameSeconds;
    bool encounterPaused;
    std::optional<bf::M4> snapshotCamera; // Deterministic render fixtures only.
    std::function<void(bool)> menuVisibilityChanged;
    std::function<void(std::string_view)> spawnButtonSound;
    std::function<void()> roundFinished;
    std::function<bool()> advanceHostedRound;bool restartsSameMap; // admin.restartMap: not a finished round
    std::function<void()> encounterPlayerDied;
    bf::SoldierPoseCameras poseCameras;
    std::unique_ptr<bf::SoldierPreview> physicsPreview;
    std::unique_ptr<bf::JeepLiveWorld> jeepWorld;
    std::unique_ptr<bf::AiHostedRound> wakeRoster;
    std::unique_ptr<bf::RoyaleHost> royale; // Battle Royale: goes before the world and the bots it runs
    std::vector<bf::RoyalePlanePart> royalePlaneParts;
    bool royalePack,royaleUsed;bf::RoyaleAsk royaleAsk; // the inventory is open; the use key has taken something; a button pressed in it
    std::map<uint32_t,RosterSoldierDraw> rosterDraws;
    size_t rosterDrawnBodies;
    std::unique_ptr<bf::NativeVehicleAudio> vehicleAudio;
    std::string audioProblem;
    std::string previewProblem;
    bool focused,mouseCaptured;
    std::string reportedProblem;
    bool hostedFrameStopped;
    bool jumpRequested;
    bool primaryMouseHeld,alternateMouseHeld;
    std::set<unsigned short> keys;
    std::chrono::steady_clock::time_point previous;
    std::vector<DrawBatch> batches,skyBatches,landscapeBatches;
    std::optional<BfvUndergrowthDraw> undergrowth;
    std::optional<BfvResidentGrass> residentGrass;
    bool auditHideUndergrowth;
    id<MTLRenderPipelineState> undergrowthPipeline,residentGrassPipeline;
    std::vector<size_t> treeSwayInstances;
    std::optional<float> auditTreeSwayTime;
    id<MTLRenderPipelineState> treeSolidPipeline,treeCutoutPipeline,treeTransparentPipeline,treeLandscapePipeline;
    std::optional<bf::NightLighting> night;
    id<MTLRenderPipelineState> nightSkyPipeline,nightGlowPipeline,nightGogglePipeline,nightCockpitPipeline,nightCockpitSpillPipeline;
    bf::ObjectNode* pendingTorchOwner;
    double torchDeadline;
    std::array<std::vector<bf::V3>,bf::goggleExposureBands> nightProbes;
    std::array<float,bf::goggleExposureBands> nightExposure;
    float goggleGlare;
    bf::V3 glareForward;
    std::optional<bf::UnderwaterView> underwater;
    bf::WaterAppearance waterAppearance;
    id<MTLRenderPipelineState> bfvWaterPipeline;
    struct WaterTextures {id<MTLTexture> cube;std::vector<id<MTLTexture>> frames;};
    WaterTextures bfvWaterTextures,belowWaterTextures;
    bf::WaterSurface belowWaterSurface;
    std::vector<id<MTLBuffer>> belowWaterCells;
    bf::WaterSurface waterSurface;
    std::vector<DrawBatch> finiteWaterDraws;
    id<MTLRenderPipelineState> finiteWaterPipeline;
    id<MTLTexture> finiteWaterDetail;
    bf::WorldFog fog;
    std::vector<id<MTLBuffer>> waterCells;
    id<MTLBuffer> waterIndices,shoreIndices;
    float4 surfaceState;
    float bubbleStrength,waterMuffle;
    id<MTLRenderPipelineState> bubblePipeline;
    bf::AircraftSurfaceWash aircraftWash;
    bool hasAircraftWash;
    std::map<std::string,bf::SurfaceWashProfile> washProfiles;
    bf::WaterScroll waterScroll;
    bf::SkyAppearance skyAppearance;
    bf::ModSkyEffects modSky;
    id<MTLCommandBuffer> cloudFrameCommand; // this frame's cloud pass, for the frame monitor's GPU time
    id<MTLTexture> cloudTexture,opticsTexture;
    id<MTLRenderPipelineState> cloudPipeline,opticsPipeline;
    // The volumetric clouds' field, how far inside a cloud the camera is, and the queue of the command buffer
    // this renderer is drawn into when that isn't its own (the briefing screen's backdrop): the cloud pass must
    // run on it, before that buffer. Only iOS fills the field (volumetric_clouds_draw.inc).
    bf::CloudField cloudField;id<MTLTexture> cloudHillsTexture,cloudNoiseTexture;float cloudInside,sceneDepthNear;bool cloudHistoryValid;uint32_t cloudFrame;id<MTLCommandQueue> cloudQueue;
#if TARGET_OS_IPHONE
    // The map's own clouds (volumetric_clouds_draw.inc): who draws them, its layer, Original's picture.
    bf::CloudDrawing mapCloudDrawing;bf::MapCloudLayer mapCloudLayer;id<MTLTexture> mapCloudTexture;
    // Volumetric: the field (kept for the camera's fog), its textures, the two buffers the pass
    // takes turns writing (one is the history), and last frame's view for reprojection.
    id<MTLTexture> cloudTargets[2],cloudDistances[2],cloudCurrent,cloudCurrentDistance;simd::float3 cloudPrevEye;
    id<MTLRenderPipelineState> cloudMarchPipeline,cloudResolvePipeline,cloudCompositePipeline;
    int cloudTarget;simd::float4 cloudPrevBasis[3];float cloudPrevTime;double cloudFogClock;size_t cloudWakeTrailsLogged;
    bf::CloudWakes cloudWakes; // the planes' paths through the clouds
    // Volumetric sky: Clean: the clean sky's colour per degree above the horizon, read from the sky
    // box when the map loads, drawn instead of it; and its colour overhead, which lights the clouds.
    bool cleanSky;std::vector<simd::float4> cleanSkyBands;simd::float3 cleanZenith;id<MTLRenderPipelineState> cleanSkyPipeline;
    // The weather (weather.hpp, weather_draw.inc), chosen when the map loads; the lightning's flash this
    // frame, the strike whose thunder was sent, and the bolt drawn.
    bf::Weather weather;bf::WeatherLook weatherLook;double weatherStart,thunderAnnounced;float weatherFlash;
    // 0.24.0: the map's plan, and the game's clock it runs by (paused with it); the lightning's strength by slot;
    // how wet the ground is and how deep the snow lies; the sea under it all, the map's own level and whether its
    // limit is worked out; the roofs, those round the player, and the snow's unevenness.
    bf::WeatherPlan weatherPlan;double weatherSeconds;bf::LightningStrength lightningStrength;float groundWet,snowCover,lowestGround,stormShade;
    bf::SeaState seaMotion;float seaBase,seaLimit;bool seaMeasured,seaShown,demoWeather,demoSea; // demo...: a replay that has its weather; its sea, or the recording's
    std::shared_ptr<const bf::ShelterRoofs> shelterRoofs;bf::ShelterWindow shelterNow;id<MTLTexture> shelterTexture,snowPatches;bool shelterMaking;
    id<MTLRenderPipelineState> snowPipeline;
    bf::TimeOfDay timeOfDay;bf::AtmosphereLook airLook;float mistFloor;bf::WorldFog weatherBaseFog;bf::BoatWakes boatWakes;id<MTLRenderPipelineState> dawnSkyPipeline; // dawn and the wet (0.15.0) (and 0.18.0: the boats' wakes)
    // Sun rays (0.15.0, sun_rays_draw.inc): the pipelines, the sky's mark and the rays, this frame's state.
    id<MTLRenderPipelineState> sunRayMaskPipeline,sunRayPipeline,sunRayCompositePipeline;id<MTLDepthStencilState> sunRayMaskDepthState;
    id<MTLTexture> sunRayMask,sunRayLight;bool sunRaysWanted,sunRaysMasking,sunRaysMasked,sunRaysReady;float sunRayShow,sunRayAspect;simd::float2 sunRayNow,sunRayThen;
    uint32_t boltSeed;bf::BoltPath boltPoints;id<MTLRenderPipelineState> rainPipeline;id<MTLDepthStencilState> flashDepthState;
    id<MTLTexture> emptyVolume; // stands in for the clouds' noise where there are no cloud shadows
    // The clouds' steps now (0: not yet chosen) and the last pass's GPU time in ms, written when it finishes
    // (-1 once read): fewer steps while the pass is slow (bf::cloudStepsAfter, 0.19.1).
    int cloudSteps;std::shared_ptr<std::atomic<float>> cloudPassMs;
    bf::CloudPace cloudPace; // and how coarse a picture they are drawn into
#endif
    struct SunQuery {id<MTLBuffer> buffer;id<MTLCommandBuffer> command;bf::V3 eye;uint64_t sequence;bool issued;bf::V3 forward;bool goggles;std::array<float,bf::goggleExposureBands> exposure;};
    std::array<SunQuery,3> sunQueries;
    int activeSunQuery;
    uint64_t sunSequence,completedSunSequence;
    float sunVisible;
    bf::V3 lastSunEye;
    bf::AuthoredEnvironmentMap authoredEnvironment;
    id<MTLTexture> environmentTexture;
    bf::StandardMeshLighting standardMeshLighting;
    bool directionalMeshLighting,normalMapping;
    size_t mappedDrawCalls;
    id<MTLRenderPipelineState> mappedOpaque,mappedBlended;
    std::map<std::string,id<MTLTexture>> materialTextures;
    id<MTLRenderPipelineState> litTransparentPipeline,directionalFadePipeline,meshLandscapePipeline;
    std::chrono::steady_clock::time_point environmentStart;
    id<MTLTexture> terrainTexture,whiteTexture,detailTexture,waterTexture1,waterTexture2,waterNormal,waterHalfVectors;
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    NSUInteger worldSamples,worldAnisotropy;
    std::optional<bf::MapPrecipitation> precipitation;
    std::optional<bf::MapCollectibles> collectibles;
    std::optional<bf::EagleCtf> eagleCtf;
    std::optional<bf::EagleHud> eagleHud;
    bool eagleMapHeld,hasEagleFootsteps,hasEagleMovementSounds;
    double eagleHudHurtUntil,eagleChatUntil;
    int eagleHudPriorHealth,eagleHudPriorSlot;
    double eagleItemMenuUntil,eagleWeaponMenuUntil;
    id<MTLTexture> precipitationTexture;
    size_t precipitationVertices;
    bool hidePrecipitationForAudit;
    id<MTLSamplerState> worldSampler,terrainPageSampler;
    struct TerrainPage {id<MTLTexture> base=nil,detail=nil;};
    std::vector<TerrainPage> terrainPages;
    id<MTLRenderPipelineState> pipeline,vehicleFadePipeline,waterPipeline,skyPipeline,waterHighlightPipeline,crosshairPipeline,menuPipeline,menuChatPipeline,clearDepthPipeline;
    id<MTLRenderPipelineState> enhancedWaterPipeline; // iOS, when chosen on the first screen
    bool enhancedWater; // read when the map loaded
    id<MTLTexture> waterWaveTexture,waterWeatherTexture; // the Enhanced water's tiles, made once when first needed
    id<MTLTexture> waterSkyTexture; // the map's sky all round, which the Enhanced water reflects (water_sky.hpp)
#if TARGET_OS_IPHONE
    // Ray-traced water reflections (0.19.0, water_reflection_draw.inc): the static world, built once per map, and
    // each triangle's colour (reflectionFirstTriangle per geometry; the terrain's, if any, reads its colour map).
    id<MTLAccelerationStructure> reflectionWorld;id<MTLBuffer> reflectionColours,reflectionFirstTriangle;int reflectionTerrainGeometry;
    id<MTLComputePipelineState> reflectionColourPipeline,reflectionTracePipeline;id<MTLTexture> reflectionPicture;
#endif
    float3 skyZenith;   // the sky texture's average colour, which the water reflects overhead
    float3 waterHue;    // the map's water textures' average colour, made richer
    id<MTLRenderPipelineState> particlePipeline,particleAdditivePipeline,particleInversePipeline,particleInverseAdditivePipeline;
    id<MTLRenderPipelineState> particleDestAlphaPipeline,particleInverseDestAlphaPipeline;
    id<MTLRenderPipelineState> vehicleTransparentPipeline,solidSceneryPipeline,lightmapPipeline;
    id<MTLTexture> objectLightmaps,lightmapPalette; // nil when the level has none or they are off
#if TARGET_OS_IPHONE
    id<MTLRenderPipelineState> lightmapShadowPipeline,terrainShadowPipeline,shadowPipeline,treeLightmapPipeline,treeLightmapShadowPipeline,vehicleShadowPipeline;
    id<MTLDepthStencilState> shadowDepthState;
    id<MTLTexture> shadowMap,farShadowMap,emptyLayers;
    std::vector<ShadowCaster> shadowCasters;
    float3 shadowEye;float4x4 shadowMatrix,farShadowMatrix;float farShadowSpan;size_t nearCasterCount,farCasterCount;
    BOOL shadowMapReady,farShadowReady; // hold this frame's shadows, near and long
#endif
    id<MTLRenderPipelineState> environmentOpaquePipeline,environmentTransparentPipeline;
    id<MTLRenderPipelineState> environment2DOpaquePipeline,environment2DTransparentPipeline;
    id<MTLRenderPipelineState> meshParticleOpaquePipeline,meshParticlePipeline,meshParticleAdditivePipeline;
    id<MTLDepthStencilState> depthState,transparentDepthState,skyDepthState,clearDepthState,cockpitPaintDepth;
    id<MTLBuffer> vertices, indices;
    NSUInteger indexCount;
    std::vector<TerrainDrawCell> terrainCells;
    std::vector<TerrainDrawBlock> terrainBlocks;
    bool auditDisableSurfaceCulling;
    size_t terrainTrianglesDrawn,terrainTrianglesAvailable,waterCellsDrawn,waterCellsAvailable;
    double snapshotGpuSeconds,snapshotEncodeSeconds;
}
- (void)initializeGraphicsWithForest:(BOOL)hasForest undergrowth:(BOOL)hasUndergrowth;
- (void)togglePause;
- (instancetype)initForMenu:(bf::Vfs&)assets level:(const std::filesystem::path&)path game:(const bf::GameModActivation&)game;
- (instancetype)initWithTerrain:(const bf::Terrain&)terrain assets:(bf::Vfs&)assets rosterMode:(BOOL)hosted singleplayer:(BOOL)singleplayer levelScript:(const std::string&)levelScript remoteJoin:(BOOL)remote activeGame:(const bf::GameModActivation&)mod;
- (void)configureWakeRoster;
- (void)clearWakeRoster;
- (void)updateWakeRosterVisuals;
- (void)toggleWalking;
- (void)togglePhysicsPreview;
- (bf::RespawnClock)configuredRespawnClock;
- (void)createPhysicsWorldAwaitingSpawn:(BOOL)awaitingSpawn;
- (void)visitJeep;
- (void)visitVehicle:(const std::string&)name;
- (void)unloadLocalRound;
- (void)resetVehicleAudio;
- (void)configureSoldierSounds;
- (void)configureEncounterVisuals;
- (void)clearEncounterVisuals;
- (void)updateEncounterVisuals;
- (bf::ObjectNode*)nightLampVehicle;
- (bf::ObjectNode*)nightSoldier;
- (BOOL)nightTap:(double)time;
- (void)settleNightTap:(double)time;
- (BOOL)gogglesActive;
- (void)presentWeaponEvent:(const bf::VehicleWeaponEvent&)event encounter:(BOOL)encounter;
- (void)configureRetainedSoldiers;
- (void)updateRetainedSoldiers:(float)seconds;
- (void)configureWorldSounds;
- (void)playVehicleContact:(const bf::ObjectContact&)contact;
- (void)configureWorldSoundsFrom:(size_t)first;
- (void)configureWorldParticlesFrom:(size_t)first;
- (void)registerVehiclePresentation:(size_t)model;
- (void)configureFlagModels:(const bf::VehicleModels&)models catalog:(const bf::ConquestCatalog&)catalog;
- (void)updateConquestFlags:(float)seconds;
- (bf::ConquestFeedbackContext)conquestFeedbackContext;
- (void)sendConquestFeedback:(const bf::ConquestFeedbackOutput&)output;
- (void)presentCapture:(const bf::ConquestControlPointDefinition&)point event:(const bf::ConquestControlEvent&)event;
- (void)playGameplayPatch:(unsigned)patch;
- (BOOL)showingRemoteResults;
- (bf::SpawnMenuFrame)roundClockFrame;
- (bf::SpawnMenuFrame)remoteResultsFrame;
- (void)presentChatText:(const std::string&)text team:(int)team;
- (void)configureWorldLifecycle;
- (BOOL)useCarriedVehicleSupply:(BOOL)cycle;
- (void)configureWorldParticles;
- (void)configureWorldWeapons;
- (void)updateStatus;
- (void)startInfantryEncounter:(bf::AiEncounterMode)mode;
- (void)stopInfantryEncounter;
- (void)stepInfantryEncounter;
- (bf::M4)infantryCamera;
- (void)updateMovement;
- (void)updateVehicleMusicOwner;
- (void)sampleRadioInput;
- (void)deliverRadioMessage:(unsigned)message;
- (void)submitRemoteRadio:(const bf::net::ServerRadioMessageEvent&)event;
- (void)receiveRemoteRadio:(const bf::net::ServerRadioMessageEvent&)event;
- (void)presentFlagAction:(bf::CaptureTheFlag::Action)action playerName:(const std::string&)name
    team:(int)team localTeam:(int)localTeam;
- (void)presentRemoteRadio:(const bf::net::ServerRadioMessageEvent&)event;
- (bf::RadioContext)radioContext;
- (void)dispatchRadio:(const bf::RadioCommand&)command context:(const bf::RadioContext&)context;
- (BOOL)canUseRadioWheel;
- (unsigned)spottedRadioCall;
- (void)presentRadioBroadcast:(unsigned)message input:(const bf::RadioMessageInput&)input;
- (bf::HudView)healthHudWithForward:(bf::V3)forward;
- (void)updateRadioMenu:(float)seconds;
- (bf::SpawnMenuView)radioMenuView;
- (void)updateVehicleTracks;
- (void)visitRangeSelection;
- (void)updateSoldierModels;
- (void)finishSoldierModelFrame;
- (void)finishMenuFrame;
- (void)updateArtilleryPresentation;
- (void)updateSubmarineMenu:(float)dt crosshair:(bool)show;
- (void)updateCombatWarningVoice:(bf::CombatAreaWarning)warning listener:(bf::M4)camera team:(int)team;
- (bf::SpawnMenuFrame)combatWarningFrame:(int)countdown alive:(bool)alive;
- (void)processRoundAction;
- (bf::SpawnMenuView)scoreboardState;
- (void)stopHostedFrame:(Renderer*)world stage:(const char*)stage error:(const char*)message view:(MTKView*)view;
- (void)configureSoldierModels;
- (void)prepareHandheldModels;
- (bf::ScopeHudView)scopeHud;
- (bf::CrosshairState)remoteCrosshairState;
- (void)prepareSoldierBody;
- (id<MTLTexture>)materialTexture:(const std::string&)path;
- (void)configureNormalMaterial:(DrawBatch&)draw part:(const bf::MeshPart&)part;
- (void)loadMeshBatches:(const std::map<std::string,bf::Mesh>&)meshes;
- (id<MTLTexture>)worldTexture:(const bf::Bytes&)bytes fileMipmaps:(BOOL)fileMipmaps;
#if TARGET_OS_IPHONE
- (void)resetVehicleParts;
- (void)recordShownVehicle:(bf::ViewPose&)vehicle seat:(bf::ViewPose&)seat;
- (void)stepVehicleParts:(const bf::ViewPose&)root;
#endif
- (bf::M4)partWorld:(size_t)model node:(size_t)node;
- (bf::PrecisePose)precisePartWorld:(size_t)model node:(size_t)node;
#if TARGET_OS_IPHONE
- (bf::PlayerFeedback)playerFeedback;
#endif
- (SoldierPartDraw)soldierBuffers:(const bf::Mesh&)mesh name:(const std::string&)name;
- (void)updateSoldierBuffers:(SoldierPartDraw&)draw mesh:(const bf::Mesh&)mesh;
- (void)updateSoldierBuffers:(SoldierPartDraw&)draw mesh:(const bf::Mesh&)mesh textureOffsetU:(float)offset;
- (void)startDeployment;
- (void)startDeploymentWithGroup:(std::optional<int>)group;
- (void)recordMatchHeader:(bf::demo::Header)head;
- (std::vector<std::pair<std::string,std::string>>)replayTargets;
- (BOOL)replayPosition:(const std::string&)key at:(bf::V3*)position;
- (void)advanceReplay:(double)elapsed;
- (bf::M4)replayCameraPose;
- (float)replayTargetRadius:(const std::string&)key;
- (void)changeVehicleCamera:(bf::VehicleCameraCommand)command;
- (double)worldSeconds;
- (void)applyReplayAction:(const bf::demo::Action&)action;
- (void)updateSpawnMenu:(float)dt;
- (bf::SpawnMenuPlayerView)menuPlayer;
- (bf::SpawnMenuFrame)hitIndicationFrame:(float)seconds showCrosshair:(bool)showCrosshair periscope:(bool)periscope;
- (bf::SpawnMenuFrame)menuFrame;
#if TARGET_OS_IPHONE
- (void)spawnMenuHover:(bf::V2)point;
#endif
- (void)menuClick:(bf::V2)point button:(int)button;
- (void)menuEnter;
- (bool)mayOpenRoyalePack;
- (void)showRoyalePack:(bool)shown;
- (void)royalePackClick:(bf::V2)point;
- (void)syncMenuVisibility:(bool)previouslyVisible;
- (void)encodeMenu:(id<MTLRenderCommandEncoder>)encoder width:(float)width height:(float)height forward:(bf::V3)forward;
- (void)setFrontFrame:(bf::SpawnMenuFrame)frame;
- (void)prepareMenuFrameResources:(const bf::SpawnMenuFrame&)frame;
- (id<MTLTexture>)ensureMenuTexture:(const std::string&)name;
- (void)bindFrontMovies:(bf::RetailFrontFrame&)frame game:(const bf::GameModActivation*)active;
- (std::vector<bf::GameplayMapVehicle>)mapVehicles;
- (void)encodeParticles:(id<MTLRenderCommandEncoder>)encoder view:(bf::M4)view projection:(bf::M4)projection camera:(bf::M4)camera;
- (void)encode:(id<MTLRenderCommandEncoder>)encoder width:(float)width height:(float)height;
- (void)encodeWorld:(id<MTLRenderCommandEncoder>)encoder width:(float)width height:(float)height hud:(BOOL)hud;
- (void)snapshot:(NSString*)path;
- (void)snapshot:(NSString*)path width:(NSUInteger)width height:(NSUInteger)height;
- (void)snapshot:(NSString*)path width:(NSUInteger)width height:(NSUInteger)height worldOnly:(BOOL)worldOnly;
@end

#if TARGET_OS_VISION
static void openbf42SurroundFrame(Renderer* world,id<MTLCommandBuffer> command); // ios/vision_surround.mm
#endif
@implementation Renderer
- (void)uploadFrontMovie {
    if(frontMovieName.empty())return;
    auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-frontMovieStart).count();
    if(frontPlayingIntro&&seconds>=frontMovie.duration())return;
    if(const auto* image=frontMovie.frame(seconds)){
        menuTextures[frontMovieName]=[self uiTexture:*image];++frontMovieFrames;
    }
}
- (void)bindFrontMovies:(bf::RetailFrontFrame&)frame game:(const bf::GameModActivation*)active {
    if(frame.movies.empty()){frontMovie.close();frontMovieName.clear();return;}
    const auto& stem=frame.movies.begin()->second;
    const auto key="movie:"+(active?active->mod().id:std::string{})+":"+stem;
    if(frontMovieName!=key){
        frontMovie.close();frontMovieName=key;menuTextures.erase(key);
        auto root=levelArchive.parent_path().parent_path().parent_path().parent_path();
        const auto filename=std::filesystem::path(stem).has_extension()?stem:stem+".bik";
        // BfBinkNode plays "../../mods/<active mod>/<stem>": a mod without its own movie shows the node's picture.
        const auto path=active?bf::gameModFile(active->mod().directory,filename):gameMod?bf::gameModFile(gameMod->mod().directory,filename):bf::fileWithinMod(root,filename);
        frontMovieStart=std::chrono::steady_clock::now();
        if(!path.empty()&&frontMovie.open(path))[self uploadFrontMovie];
    }
    for(const auto& [index,name]:frame.movies)if(name==stem){
        auto& draw=frame.draws.at(index);
        if(menuTextures.count(key))draw.texture=key;
        else if(draw.texture.empty())draw.rgba[3]=0;
    }
}
- (id<MTLTexture>)uiTexture:(const bf::Image&)image {
    auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:image.width height:image.height mipmapped:NO];
    td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead;
    id<MTLTexture> result=[device newTextureWithDescriptor:td];bf::demand(result!=nil,"Cannot allocate original menu texture");
    [result replaceRegion:MTLRegionMake2D(0,0,image.width,image.height) mipmapLevel:0 withBytes:image.rgba.data() bytesPerRow:image.width*4];
    return result;
}
- (id<MTLTexture>)ensureMenuTexture:(const std::string&)name {
    const auto found=menuTextures.find(name);
    if(found!=menuTextures.end())return found->second;
    auto path=modelAssets->contains(name)?bf::canonical(name):
        bf::SpawnMenuProfile::textureAsset(*modelAssets,name,terrain.prefix,false);
    if(path.empty())return nil;
    const auto bytes=modelAssets->read(path);
    return menuTextures[name]=[self uiTexture:bf::canonical(path).substr(path.size()-4)==".dds"?bf::decodeDDS(bytes):bf::decodeMenuTGA(bytes)];
}
- (void)prepareMenuFrameResources:(const bf::SpawnMenuFrame&)frame {
    for(const auto& draw:frame.draws){
        if(!draw.texture.empty())[self ensureMenuTexture:draw.texture];
        if(!draw.font.empty()&&!menuFonts.count(draw.font)){
            auto font=bf::MenuFont::load(*modelAssets,draw.font);
            fontTextures[draw.font]=[self uiTexture:font.atlas];menuFonts.emplace(draw.font,std::move(font));
        }
    }
}
- (void)setFrontFrame:(bf::SpawnMenuFrame)frame {
    // BFV paints padded 1024-pixel artwork into its 800-pixel menu.
    // Clip authored pictures and list scissors at the edge of that canvas.
    for(auto& draw:frame.draws){
        const auto c=draw.clip.value_or(std::array<float,4>{0,0,800,600});
        const float x=std::max(0.f,c[0]),y=std::max(0.f,c[1]);
        draw.clip=std::array<float,4>{x,y,std::max(0.f,std::min(800.f,c[0]+c[2])-x),
                                         std::max(0.f,std::min(600.f,c[1]+c[3])-y)};
    }
    [self prepareMenuFrameResources:frame];frontFrame=std::move(frame);
}
- (void)initializeGraphicsWithForest:(BOOL)hasForest undergrowth:(BOOL)hasUndergrowth {
    normalMapping=![clientPreferences objectForKey:@"OpenBF42NormalMapping"]||[clientPreferences boolForKey:@"OpenBF42NormalMapping"];
    radioWheel.enabled=[clientPreferences boolForKey:@"OpenBF42RadioWheel"];
    device=MTLCreateSystemDefaultDevice();
    if (!device) throw std::runtime_error("No Metal device available");
    queue=[device newCommandQueue];
    NSInteger requested=[clientPreferences integerForKey:@"OpenBF42Samples"];
    if(requested!=1&&requested!=2&&requested!=4)requested=4;
    worldSamples=requested>=4&&[device supportsTextureSampleCount:4]?4:(requested>=2&&[device supportsTextureSampleCount:2]?2:1);
    NSInteger filtering=[clientPreferences integerForKey:@"OpenBF42Anisotropy"];
    worldAnisotropy=filtering==1||filtering==4||filtering==8?NSUInteger(filtering):16;
    auto sampling=[MTLSamplerDescriptor new];
    sampling.minFilter=sampling.magFilter=MTLSamplerMinMagFilterLinear;
    sampling.mipFilter=MTLSamplerMipFilterLinear;sampling.maxAnisotropy=worldAnisotropy;
    sampling.sAddressMode=sampling.tAddressMode=MTLSamplerAddressModeRepeat;
    worldSampler=[device newSamplerStateWithDescriptor:sampling];
    sampling.sAddressMode=sampling.tAddressMode=MTLSamplerAddressModeClampToEdge;
    terrainPageSampler=[device newSamplerStateWithDescriptor:sampling];
    if(!worldSampler||!terrainPageSampler)throw std::runtime_error("Cannot create world texture sampler");
    NSError* error=nil;
    auto compile=[MTLCompileOptions new];if(!night)compile.preprocessorMacros=@{@"OPENBF42_DAY":@1};
    compile.languageVersion=MTLLanguageVersion2_4; // the newest iOS 15 knows, on every device alike
    id<MTLLibrary> lib=[device newLibraryWithSource:[NSString stringWithUTF8String:shader] options:compile error:&error];
    if (!lib) throw std::runtime_error(error.localizedDescription.UTF8String);
    auto descriptor=[MTLRenderPipelineDescriptor new];
    descriptor.rasterSampleCount=worldSamples;
    descriptor.vertexFunction=[lib newFunctionWithName:@"terrainVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"terrainFragment"];
    descriptor.colorAttachments[0].pixelFormat=clientColorFormat;
    descriptor.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
    pipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!pipeline) throw std::runtime_error(error.localizedDescription.UTF8String);
    descriptor.fragmentFunction=[lib newFunctionWithName:@"groundFragment"]; // the terrain's own draw: its smooth slopes
    groundPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!groundPipeline) throw std::runtime_error(error.localizedDescription.UTF8String);
    descriptor.fragmentFunction=[lib newFunctionWithName:@"terrainFragment"];
    auto makeMappedPipeline=[&]{
        MTLRenderPipelineDescriptor* mapped=[descriptor copy];
        mapped.vertexFunction=[lib newFunctionWithName:@"mappedMeshVertex"];
        mapped.fragmentFunction=[lib newFunctionWithName:@"mappedMeshFragment"];
        auto state=[device newRenderPipelineStateWithDescriptor:mapped error:&error];
        if(!state)throw std::runtime_error(error.localizedDescription.UTF8String);
        return state;
    };
    mappedOpaque=makeMappedPipeline();
    if(hasForest)forestDraw.preparePipelines(device,lib,descriptor);
    // Preserve the exact fragment, blend and sampling setup for each scenery
    // material. Only tree batches need the palette-aware vertex function.
    const auto treeVertex=[lib newFunctionWithName:@"treeSceneryVertex"];
    auto treeVariant=[&]() -> id<MTLRenderPipelineState> {
        MTLRenderPipelineDescriptor* state=[descriptor copy];state.vertexFunction=treeVertex;
        NSError* failure=nil;
        auto result=[device newRenderPipelineStateWithDescriptor:state error:&failure];
        if(!result)throw std::runtime_error(failure.localizedDescription.UTF8String);
        return result;
    };
    descriptor.fragmentFunction=[lib newFunctionWithName:@"solidSceneryFragment"];
    solidSceneryPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    treeSolidPipeline=treeVariant();
    if(!solidSceneryPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
#if TARGET_OS_IPHONE
    descriptor.fragmentFunction=[lib newFunctionWithName:@"lightmapFragment"];
    lightmapPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    treeLightmapPipeline=treeVariant();
    if(!lightmapPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    descriptor.fragmentFunction=[lib newFunctionWithName:@"lightmapShadowFragment"];
    lightmapShadowPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"solidShadowFragment"];
    vehicleShadowPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!vehicleShadowPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    descriptor.fragmentFunction=[lib newFunctionWithName:@"lightmapShadowFragment"];
    treeLightmapShadowPipeline=treeVariant();
    descriptor.fragmentFunction=[lib newFunctionWithName:@"terrainShadowFragment"];
    if(lightmapShadowPipeline)terrainShadowPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    auto casting=[MTLRenderPipelineDescriptor new];casting.vertexFunction=[lib newFunctionWithName:@"shadowVertex"];
    casting.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
    if(terrainShadowPipeline)shadowPipeline=[device newRenderPipelineStateWithDescriptor:casting error:&error];
    if(!shadowPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    auto casterDepth=[MTLDepthStencilDescriptor new];casterDepth.depthCompareFunction=MTLCompareFunctionLess;casterDepth.depthWriteEnabled=YES;
    shadowDepthState=[device newDepthStencilStateWithDescriptor:casterDepth];
    auto layers=[MTLTextureDescriptor new];layers.textureType=MTLTextureType2DArray;layers.pixelFormat=MTLPixelFormatR8Unorm;layers.width=layers.height=1;
    emptyLayers=[device newTextureWithDescriptor:layers];
    if(openbf42ReflectionChoice()==1&&openbf42EnhancedWater()) // 0.19.0: only where the reflections may be built
        reflectionColourPipeline=[device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"reflectionColourKernel"] error:&error];
#endif
    descriptor.fragmentFunction=[lib newFunctionWithName:@"skyFragment"];
    skyPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"waterFragment"];
    auto colorAttachment=descriptor.colorAttachments[0];colorAttachment.blendingEnabled=YES;
    colorAttachment.sourceRGBBlendFactor=MTLBlendFactorSourceAlpha;colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    colorAttachment.sourceAlphaBlendFactor=MTLBlendFactorOne;colorAttachment.destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    descriptor.fragmentFunction=[lib newFunctionWithName:@"terrainFragment"];
    vehicleFadePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"vehicleTransparentFragment"];
    colorAttachment.sourceAlphaBlendFactor=MTLBlendFactorSourceAlpha;
    mappedBlended=makeMappedPipeline();
    vehicleTransparentPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    treeTransparentPipeline=treeVariant();
    if(!vehicleTransparentPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    descriptor.vertexFunction=[lib newFunctionWithName:@"environmentVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"environmentFragment"];
    environmentTransparentPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"environment2DFragment"];
    environment2DTransparentPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"litTransparentFragment"];
    litTransparentPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!litTransparentPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    descriptor.fragmentFunction=[lib newFunctionWithName:@"directionalMeshFragment"];
    directionalFadePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    descriptor.vertexFunction=[lib newFunctionWithName:@"landscapeVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"landscapeFragment"];
    meshLandscapePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    treeLandscapePipeline=treeVariant();
    if(!directionalFadePipeline||!meshLandscapePipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    descriptor.vertexFunction=[lib newFunctionWithName:@"environmentVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"environmentFragment"];
    colorAttachment.blendingEnabled=NO;
    environmentOpaquePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"environment2DFragment"];
    environment2DOpaquePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!environmentTransparentPipeline||!environmentOpaquePipeline||!environment2DTransparentPipeline||!environment2DOpaquePipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    colorAttachment.blendingEnabled=YES;
    descriptor.vertexFunction=[lib newFunctionWithName:@"terrainVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"meshParticleFragment"];
    meshParticlePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(hasUndergrowth){
        descriptor.fragmentFunction=[lib newFunctionWithName:@"undergrowthFragment"];
        undergrowthPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if(!undergrowthPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
        if(forestDraw.resident){
            descriptor.vertexFunction=[lib newFunctionWithName:@"residentGrassVertex"];
            residentGrassPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
            if(!residentGrassPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
            descriptor.vertexFunction=[lib newFunctionWithName:@"terrainVertex"];
        }
        descriptor.fragmentFunction=[lib newFunctionWithName:@"meshParticleFragment"];
    }
    colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOne;colorAttachment.destinationAlphaBlendFactor=MTLBlendFactorOne;
    id<MTLFunction> particleFragment=descriptor.fragmentFunction; // the additive one: the mist dims, never adds
    descriptor.fragmentFunction=[lib newFunctionWithName:@"meshParticleAdditiveFragment"];
    meshParticleAdditivePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    descriptor.fragmentFunction=particleFragment;
    colorAttachment.blendingEnabled=NO;
    meshParticleOpaquePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    treeCutoutPipeline=treeVariant();
    if(!meshParticlePipeline||!meshParticleAdditivePipeline||!meshParticleOpaquePipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    colorAttachment.blendingEnabled=YES;
    colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;colorAttachment.destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    colorAttachment.sourceAlphaBlendFactor=MTLBlendFactorOne;
    descriptor.fragmentFunction=[lib newFunctionWithName:@"waterFragment"];
    descriptor.vertexFunction=[lib newFunctionWithName:@"waterVertex"];
    waterPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
#if TARGET_OS_IPHONE
    descriptor.fragmentFunction=[lib newFunctionWithName:@"enhancedWaterFragment"];
    enhancedWaterPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!enhancedWaterPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
#endif
    descriptor.vertexFunction=[lib newFunctionWithName:@"bfvWaterVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"bfvWaterFragment"];
    bfvWaterPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!bfvWaterPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    descriptor.vertexFunction=[lib newFunctionWithName:@"finiteWaterVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"finiteWaterFragment"];
    finiteWaterPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!finiteWaterPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    if(!waterPipeline||!skyPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    descriptor.vertexFunction=[lib newFunctionWithName:@"waterHighlightVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"waterHighlightFragment"];
    colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOne;
    colorAttachment.sourceAlphaBlendFactor=MTLBlendFactorZero;colorAttachment.destinationAlphaBlendFactor=MTLBlendFactorOne;
    waterHighlightPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!waterHighlightPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    descriptor.vertexFunction=[lib newFunctionWithName:@"crosshairVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"crosshairFragment"];
    colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    colorAttachment.sourceAlphaBlendFactor=MTLBlendFactorOne;colorAttachment.destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    crosshairPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!crosshairPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    // RenderSetup clears only world depth before the original drawFov phase.
    colorAttachment.writeMask=MTLColorWriteMaskNone;
    clearDepthPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!clearDepthPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    colorAttachment.writeMask=MTLColorWriteMaskAll;
    descriptor.vertexFunction=[lib newFunctionWithName:@"menuVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"menuFragment"];
    menuPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!menuPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    descriptor.fragmentFunction=[lib newFunctionWithName:@"opticsFragment"];
    colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOne;
    opticsPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    descriptor.vertexFunction=[lib newFunctionWithName:@"cloudVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"cloudFragment"];
    colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    cloudPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
#if TARGET_OS_IPHONE
    descriptor.fragmentFunction=[lib newFunctionWithName:@"dawnSkyFragment"]; // the same blending, over the painted sky
    dawnSkyPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!dawnSkyPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    [self makeSunRayPipelines:lib]; // not fatal: without them, no rays
#endif
#if TARGET_OS_IPHONE
    { // Volumetric clouds: the composite after the sky (light added, the sky kept where the cloud is thin)
        descriptor.vertexFunction=[lib newFunctionWithName:@"cloudScreenVertex"];
        descriptor.fragmentFunction=[lib newFunctionWithName:@"cloudCompositeFragment"];
        colorAttachment.sourceRGBBlendFactor=MTLBlendFactorOne;colorAttachment.destinationRGBBlendFactor=MTLBlendFactorSourceAlpha;
        colorAttachment.sourceAlphaBlendFactor=MTLBlendFactorZero;colorAttachment.destinationAlphaBlendFactor=MTLBlendFactorOne;
        cloudCompositePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        colorAttachment.sourceRGBBlendFactor=MTLBlendFactorSourceAlpha;colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
        colorAttachment.sourceAlphaBlendFactor=MTLBlendFactorOne;colorAttachment.destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
        auto march=[MTLRenderPipelineDescriptor new]; // and the reduced-size pass: its own buffer, no depth, no blending
        march.vertexFunction=[lib newFunctionWithName:@"cloudScreenVertex"];march.fragmentFunction=[lib newFunctionWithName:@"cloudMarchFragment"];
        march.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA16Float;march.colorAttachments[1].pixelFormat=MTLPixelFormatR16Float;
        cloudMarchPipeline=[device newRenderPipelineStateWithDescriptor:march error:&error];
        march.fragmentFunction=[lib newFunctionWithName:@"cloudResolveFragment"]; // the smoothing pass, into the same two formats
        if(cloudMarchPipeline)cloudResolvePipeline=[device newRenderPipelineStateWithDescriptor:march error:&error];
        if(!cloudCompositePipeline||!cloudMarchPipeline||!cloudResolvePipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
        descriptor.vertexFunction=[lib newFunctionWithName:@"rainVertex"];descriptor.fragmentFunction=[lib newFunctionWithName:@"rainFragment"]; // the weather's rain
        rainPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if(!rainPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
        descriptor.vertexFunction=[lib newFunctionWithName:@"snowVertex"];descriptor.fragmentFunction=[lib newFunctionWithName:@"snowFragment"]; // and its snow (0.24.0)
        snowPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if(!snowPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
        auto always=[MTLDepthStencilDescriptor new];always.depthCompareFunction=MTLCompareFunctionAlways;always.depthWriteEnabled=NO;
        flashDepthState=[device newDepthStencilStateWithDescriptor:always]; // the lightning's flash over everything
        auto volume=[MTLTextureDescriptor new];volume.textureType=MTLTextureType3D;volume.pixelFormat=MTLPixelFormatR8Unorm;volume.width=volume.height=volume.depth=1;
        volume.usage=MTLTextureUsageShaderRead;emptyVolume=[device newTextureWithDescriptor:volume];
        descriptor.vertexFunction=[lib newFunctionWithName:@"cloudVertex"]; // as the night sky below expects
        descriptor.fragmentFunction=[lib newFunctionWithName:@"cleanSkyFragment"]; // Clean: drawn instead of the sky box
        colorAttachment.blendingEnabled=NO;
        cleanSkyPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        colorAttachment.blendingEnabled=YES;
        if(!cleanSkyPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    }
#endif
    if(night){
        descriptor.fragmentFunction=[lib newFunctionWithName:@"nightSkyFragment"];
        nightSkyPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        descriptor.vertexFunction=[lib newFunctionWithName:@"nightGlowVertex"];
        descriptor.fragmentFunction=[lib newFunctionWithName:@"nightGlowFragment"];
        colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOne;
        nightGlowPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
        descriptor.vertexFunction=[lib newFunctionWithName:@"goggleVertex"];
        descriptor.fragmentFunction=[lib newFunctionWithName:@"goggleFragment"];
        colorAttachment.blendingEnabled=NO;
        nightGogglePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if(!nightGogglePipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
        descriptor.vertexFunction=[lib newFunctionWithName:@"terrainVertex"];
        descriptor.fragmentFunction=[lib newFunctionWithName:@"cockpitNightFragment"];
        nightCockpitPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        colorAttachment.blendingEnabled=YES;
        colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOne;
        nightCockpitSpillPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
        if(!nightCockpitSpillPipeline||!nightCockpitPipeline||!nightSkyPipeline||!nightGlowPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    }
    descriptor.vertexFunction=[lib newFunctionWithName:@"nightGlowVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"bubbleFragment"];
    bubblePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!bubblePipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    if(!cloudPipeline||!opticsPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    descriptor.vertexFunction=[lib newFunctionWithName:@"menuVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"menuFragment"];
    colorAttachment.blendingEnabled=NO;
    menuChatPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!menuChatPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    colorAttachment.blendingEnabled=YES;
    descriptor.vertexFunction=[lib newFunctionWithName:@"particleVertex"];
    descriptor.fragmentFunction=[lib newFunctionWithName:@"particleFragment"];
    colorAttachment.sourceAlphaBlendFactor=MTLBlendFactorSourceAlpha;
    particlePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOne;
    colorAttachment.destinationAlphaBlendFactor=MTLBlendFactorOne;
    particleAdditivePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    colorAttachment.sourceRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    colorAttachment.sourceAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    particleInverseAdditivePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    colorAttachment.destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    colorAttachment.destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
    particleInversePipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    // Original BMDestAlpha maps to GL_DST_ALPHA for both output channels.
    colorAttachment.destinationRGBBlendFactor=MTLBlendFactorDestinationAlpha;
    colorAttachment.destinationAlphaBlendFactor=MTLBlendFactorDestinationAlpha;
    particleInverseDestAlphaPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    colorAttachment.sourceRGBBlendFactor=MTLBlendFactorSourceAlpha;
    colorAttachment.sourceAlphaBlendFactor=MTLBlendFactorSourceAlpha;
    particleDestAlphaPipeline=[device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if(!particlePipeline||!particleAdditivePipeline||!particleInversePipeline||!particleInverseAdditivePipeline||!particleDestAlphaPipeline||!particleInverseDestAlphaPipeline)throw std::runtime_error(error.localizedDescription.UTF8String);
    // Reversed float depth retains precision in distant geometry without
    // moving the camera's near/far planes or changing visibility ordering.
    auto dd=[MTLDepthStencilDescriptor new]; dd.depthCompareFunction=MTLCompareFunctionGreater; dd.depthWriteEnabled=YES;
    depthState=[device newDepthStencilStateWithDescriptor:dd];
    dd.depthWriteEnabled=NO;transparentDepthState=[device newDepthStencilStateWithDescriptor:dd];
    dd.depthCompareFunction=MTLCompareFunctionGreaterEqual;cockpitPaintDepth=[device newDepthStencilStateWithDescriptor:dd];
    dd.depthCompareFunction=MTLCompareFunctionAlways;skyDepthState=[device newDepthStencilStateWithDescriptor:dd];
    dd.depthWriteEnabled=YES;clearDepthState=[device newDepthStencilStateWithDescriptor:dd];
}
- (instancetype)initForMenu:(bf::Vfs&)assets level:(const std::filesystem::path&)path game:(const bf::GameModActivation&)game {
    self=[super init];if(!self)return nil;
    menuOnly=true;modelAssets=&assets;levelArchive=path;gameMod=game;
    terrain.name=path.stem().string(); // Menu shortcut target only; no terrain was loaded.
    wakeBotCount=defaultWakeBotCount;deploymentTeam=2;staticMinimap=true;focused=true;
    previous=std::chrono::steady_clock::now();menuMouse={-1,-1};
    [self initializeGraphicsWithForest:NO undergrowth:NO];whiteTexture=[self uiTexture:bf::Image{1,1,{255,255,255,255}}];
    menuTextures["mouse_s2.tga"]=[self uiTexture:bf::decodeMenuTGA(assets.read(bf::SpawnMenuProfile::textureAsset(assets,"mouse_s2.tga")))];
    lexicon=bf::MenuLexicon::load(assets);
    NSString* name=[clientPreferences stringForKey:@"OpenBF42PlayerName"];
    localPlayerName=bf::originalCreatedPlayerName(bf::originalValidPlayerName(name?name.UTF8String:"",
        bf::menuUTF8(lexicon.at("DEFAULT_PLAYER_NAME"))),0,[](const auto&){return false;});
    return self;
}
- (instancetype)initWithTerrain:(const bf::Terrain&)t assets:(bf::Vfs&)assets rosterMode:(BOOL)hosted singleplayer:(BOOL)singleplayer levelScript:(const std::string&)levelScript remoteJoin:(BOOL)remote activeGame:(const bf::GameModActivation&)mod {
    selectedLevelScript=levelScript;
    self=[super init]; if (!self) return nil;
#if TARGET_OS_IPHONE
    textureLimit=openbf42TextureLimit();compressedTextures=openbf42CompressedTextures();
    if(textureLimit)textureBudget.emplace(textureLimit);
#endif
    eagleHudPriorHealth=eagleHudPriorSlot=-1;
    soldierVariantOrdinal=bf::originalInitialBundleVariantOrdinal;
    vehicleView=seatView=bf::ViewSmoother(bf::ViewSmoother::vehicleReach);vehicleViewSeat=-1;partModel=-1;
    modelAssets=&assets;rosterMode=hosted;remoteWorld=remote;wakeBotCount=defaultWakeBotCount;
    const auto lightProfile=t.prefix+"/openbf42/night.lights";
    if(assets.contains(lightProfile))night=bf::NightLighting::load(assets.text(lightProfile));
    underwater=bf::UnderwaterView::load(mod.mod().directory);
    modExtensions=bf::ModExtensionRuntime::load(mod.mod().directory,remoteWorld);
    if(modExtensions)for(const auto& archive:modExtensions->localArchives())assets.mount(archive);
    if(modExtensions&&modExtensions->handles("skyEffects")){
        bf::ModExtensionEvent event;event.strings["level"]=t.name;
        modSky=bf::ModSkyEffects::load(assets,t.prefix,modExtensions->dispatch("skyEffects",event));
    }
    staticMinimap=true;
    const auto vegetationMode=t.prefix+"/openbf42/vegetation.mode";
    if(assets.contains(vegetationMode)){
        std::istringstream content(assets.text(vegetationMode));std::string mode,extra;
        bf::demand(bool(content>>mode)&&mode=="resident"&&!(content>>extra),"Unknown level vegetation mode");
        forestDraw.resident=true;
    }
    [self initializeGraphicsWithForest:assets.contains(t.prefix+"/growth/overgrowth.wst")
                         undergrowth:assets.contains(t.prefix+"/growth/undergrowth.wst")];
    if(modExtensions)for(const auto& [handle,bytes]:modExtensions->hudImages()){
        try{modHudImages[handle]=[self uiTexture:bf::decodeDDS(bytes)];}
        catch(const std::exception& error){std::clog<<"Optional HUD image "<<handle<<": "<<error.what()<<'\n';}
    }
    objectManagerCameraPosition={0,0,0};
    soundRandom.seed=1;equippedKitIndex=1;
    soldierScript=assets.text("objects/soldiers/common/commonsoldierdata.inc");
    player.loadPoseCameras(soldierScript);previewSettings=bf::SoldierPreviewSettings::load(soldierScript);
    {auto armed=bf::loadArmedAnimations(assets);
        for(const auto& issue:armed.diagnostics)std::cout<<"Armed animation import: "<<issue<<'\n';
        landAnimations=std::move(armed);}
    lookLimits=bf::SoldierLookLimits::load(soldierScript);
    poseCameras=bf::SoldierPoseCameras::load(assets.text("objects/soldiers/common/commonsoldierdata.inc"));
    // Explicit definitions-only material stage. General console startup remains
    // unresolved; this is a visible integration preview, not a complete port.
    contactProfile=bf::loadContactMaterials(assets,"bf1942/game/materialmanagerdefine.con");
    if(!contactProfile.complete())previewProblem="Material definitions are incomplete; physics preview unavailable.";
    terrain=t;scene=bf::Scene::load(assets,t.prefix,&t);
    if(night)night->placeInteriors(scene,terrain);
    const auto pickupsFile=t.prefix+"/openbf42/pickups.bin";
    const auto directory=t.prefix+"/openbf42/range.tsv";
    if(!remoteWorld&&assets.contains(directory)){
        provingGround=bf::ProvingGround::read(assets.text(directory),t);
        // Display static exhibits without activating a supply operation whose
        // destructible parent has no live world object in the scenery pass.
        scene.supplies.erase(std::remove_if(scene.supplies.begin(),scene.supplies.end(),[](const auto& p){
            if(p.ancestorHasArmor)std::clog<<"Range scenery only, no live supply parent: "<<p.source<<'\n';
            return p.ancestorHasArmor;
        }),scene.supplies.end());
    }
    const auto ctfFile=t.prefix+"/openbf42/ce-ctf";
    if(!remoteWorld&&assets.contains(ctfFile)){
        eagleCtf.emplace(assets.text(ctfFile),scene);
        if(assets.contains("menu/ce/server-limits.txt")){
            std::istringstream limits(assets.text("menu/ce/server-limits.txt"));
            bf::demand(bool(limits>>eagleCtf->fragLimit>>eagleCtf->scoreLimit>>eagleCtf->timeLimitMinutes),
                       "Invalid CE round limits");
        }
        for(int team:{1,2}){
            const auto path=ctfFile+"-wave-"+std::to_string(team);
            if(assets.contains(path)){
                auto& flag=eagleCtf->flags[team];
                flag.wave.emplace().load(assets.read(path),scene.meshes.at(scene.instances.at(flag.instance).mesh));
            }
        }
        if(assets.contains(ctfFile+"-map"))eagleCtf->loadMapIcons(assets.text(ctfFile+"-map"));
        if(assets.contains("menu/ce/ctf-dialogue.txt")){
            std::istringstream input(assets.text("menu/ce/ctf-dialogue.txt"));std::string key,line;
            while(input>>key&&std::getline(input,line))eagleCtf->dialogue.emplace(key,line.substr(1));
        }
    }
    if(!remoteWorld&&assets.contains(pickupsFile))collectibles.emplace(assets.read(pickupsFile),scene,t.prefix);
    const auto lightingPath=t.prefix+"/openbf42/mesh-lighting";
    if(assets.contains(lightingPath)){
        bf::demand(assets.text(lightingPath)=="directional-rgb-v1\n","Unsupported mesh lighting profile");
        directionalMeshLighting=true;
    }
    for(const auto& issue:scene.scriptDiagnostics)std::cerr<<"Scene script: "<<issue<<'\n';
    std::optional<bf::EagleTrainRoute> trainRoute;
    const auto trainFile=t.prefix+"/openbf42/train.bin";
    if(!remoteWorld&&assets.contains(trainFile))trainRoute=bf::EagleTrainRoute::read(assets.read(trainFile),t.prefix);
    sceneAnimation=std::make_unique<bf::SceneAnimation>(scene,std::move(trainRoute));
    const auto walkerPath=t.prefix+"/openbf42/walker.bin";
    if(!remoteWorld&&assets.contains(walkerPath)){
        walker=std::make_unique<bf::LocalWalker>(scene,t,assets.read(walkerPath));
        walker->effect=[owner=(__bridge void*)self](unsigned patch){
            auto* r=(__bridge Renderer*)owner;
            if(!r->vehicleAudio||!r->walker)return;
            bf::GameplaySoundEvent event;event.owner=(uint64_t(6)<<60)+patch;
            event.performance=r->walker->performance;event.patches={patch};event.attachToListener=true;
            try{r->vehicleAudio->sound(event);}
            catch(const std::exception& e){r->audioProblem=e.what();r->vehicleAudio.reset();}
        };
    }
    for(const auto& [id,issue]:sceneAnimation->unsupported)std::cerr<<"Scenery animation "<<id<<": "<<issue<<'\n';
    conquestCatalog=bf::ConquestCatalog::loadScript(assets,t.prefix,levelScript,!remoteWorld);
    if(assets.levelScriptMode.royale)bf::RoyaleHost::prepare(conquestCatalog);
    const std::string placementMode=conquestCatalog.captureTheFlag?"Ctf":singleplayer?"SinglePlayer":remoteWorld?bf::onlineModeDirectory(levelScript):"Conquest"; // online CTF has its own layout too (0.20.0)
    vehicleModels=bf::VehicleModels::load(assets,t.prefix,placementMode,conquestCatalog,!remoteWorld);
    for(const auto& warning:vehicleModels.consoleWarnings)std::clog<<"Vehicle console: "<<warning<<'\n';
    if(hosted)std::stable_partition(vehicleModels.vehicles.begin(),vehicleModels.vehicles.end(),
        [](const auto& model){return !model.spawnPlacement||!model.spawnPlacement->parent;});
    for(const auto& model:vehicleModels.vehicles)vehicleModelIndices.emplace_back(model);
    royalePlaneParts=vehicleModels.carrier?bf::royalePlane(*vehicleModels.carrier):std::vector<bf::RoyalePlanePart>{};
    auto presentationModels=vehicleModels;
    for(const auto& entry:vehicleModels.spawnTemplates)
        if(std::none_of(vehicleModels.vehicles.begin(),vehicleModels.vehicles.end(),[&](const auto& original){return original.name==entry.first;}))
            presentationModels.vehicles.push_back(entry.second);
    // PCO weapon targets use the same runtime vehicle factory. Preload their
    // authored HUD, effects, audio and camera resources before a shot creates
    // one; this does not instantiate it or advance construction variants.
    for(const auto& target:vehicleModels.weaponTargets)
        if(std::none_of(presentationModels.vehicles.begin(),presentationModels.vehicles.end(),[&](const auto& original){return original.name==target.first;}))
            presentationModels.vehicles.push_back(target.second);
    // Meshes, sounds, HUD icons and weapons can differ between numbered
    // bundles. Preload their resources without constructing another object.
    std::set<std::string> loadedVariants;
    const auto presentationCount=presentationModels.vehicles.size();
    for(size_t i=0;i<presentationCount;++i) {
        const auto variants=presentationModels.vehicles[i].variantTrees;
        if(!variants||!loadedVariants.insert(presentationModels.vehicles[i].name).second)continue;
        for(size_t branch=1;branch<variants->outcomes.size();++branch)
            presentationModels.vehicles.push_back(variants->outcomes[branch].model);
    }
    cameraShakes=bf::CameraShakeDefinitions::forVehicles(assets,presentationModels);
    for(const auto& issue:cameraShakes.issues)std::cout<<"Camera shake import: "<<issue<<'\n';
    kitProfile=bf::KitMenuProfile::load(assets,t.prefix);
    std::vector<std::string> kitNames;for(const auto& [team,kits]:kitProfile.teams){(void)team;for(const auto& [index,kit]:kits){(void)index;kitNames.push_back(kit.objectTemplate);}}
    for(const auto& [name,object]:vehicleModels.spawnTemplates)
        if(!object.nodes.empty()&&object.nodes.front().type=="kit"&&std::find(kitNames.begin(),kitNames.end(),name)==kitNames.end())
            kitNames.push_back(name);
    if(assets.levelScriptMode.royale)for(size_t i=0,whole=kitNames.size();i<whole;++i)kitNames.push_back(kitNames[i]+bf::SoldierInventoryCatalog::lightKit);
    soldierInventoryCatalog=bf::SoldierInventoryCatalog::load(assets,kitNames);
    for(const auto& warning:soldierInventoryCatalog.consoleWarnings)std::clog<<"Kit console: "<<warning<<'\n';
    for(const auto& issue:soldierInventoryCatalog.issues)std::cout<<"Kit import: "<<issue<<'\n';
    auto weaponModels=presentationModels;auto handWeapons=soldierInventoryCatalog.weaponProjection();
    weaponModels.vehicles.insert(weaponModels.vehicles.end(),handWeapons.vehicles.begin(),handWeapons.vehicles.end());
    weaponCatalog=bf::VehicleWeaponCatalog::load(assets,weaponModels,[&](const std::string& name){return cameraShakes.find(name)!=nullptr;},nullptr,remoteWorld);
    bf::applyLocalModEquipment(modExtensions.get(),weaponCatalog);
    for(const auto& model:vehicleModels.vehicles){
        mountedSoldierIk.emplace_back(model,weaponCatalog);
        for(const auto& issue:mountedSoldierIk.back().issues)std::cerr<<"Mounted soldier IK: "<<issue<<'\n';
    }
    for(const auto& issue:weaponCatalog.issues)std::cout<<"Weapon import: "<<issue<<'\n';
    std::vector<std::string> weaponEffects(vehicleModels.spawnerEffectResources.begin(),vehicleModels.spawnerEffectResources.end());
    modVehiclePresentation={};
    if(modExtensions&&modExtensions->handles("vehiclePresentation")){
        for(const auto& command:modExtensions->dispatch("vehiclePresentation",{})){
            const auto op=command.strings.find("op"),fx=command.strings.find("effect");
            if(op==command.strings.end()||fx==command.strings.end()||fx->second.empty())continue;
            const auto effect=bf::canonical(fx->second);
            if(op->second=="wreckFire")modVehiclePresentation.wreckEffect=effect;
            else if(op->second=="seatLaunch"){
                auto value=[&](const char* key){auto it=command.numbers.find(key);return it==command.numbers.end()?0.:it->second;};
                const double a=value("acceleration"),burn=value("burnSeconds"),open=value("openBy");
                if(!(a>0&&a<=240&&burn>0&&burn<=1&&open>=burn&&open<=3))continue;
                modVehiclePresentation.launchAcceleration=float(a);modVehiclePresentation.burnSeconds=float(burn);
                modVehiclePresentation.openBy=float(open);modVehiclePresentation.launchEffect=effect;
            }else continue;
            weaponEffects.push_back(effect);
        }
    }
    std::vector<uint32_t> projectileMaterials;
    for(const auto& [name,weapon]:weaponCatalog.weapons){(void)name;if(!weapon.barrelEffect.empty())weaponEffects.push_back(weapon.barrelEffect);for(const auto& child:weapon.childEffects)weaponEffects.push_back(child.effect);}
    for(const auto& [name,projectile]:weaponCatalog.projectiles){(void)name;
        projectileMaterials.push_back(uint32_t(projectile.material));
        // Projectile::startEndEffect selects a separate MM attack material.
        // Load that graph and its sounds before the timed effect can dispatch.
        if(projectile.useMMOnEndEffect)projectileMaterials.push_back(uint32_t(projectile.secondaryMaterial));
        if(!projectile.startEffect.empty())weaponEffects.push_back(projectile.startEffect);
        if(!projectile.endEffect.empty())weaponEffects.push_back(projectile.endEffect);
        for(const auto& child:projectile.childEffects)weaponEffects.push_back(child.effect);
    }
    bf::GameplaySoundBank bank;
    // Online vehicles arrive after level load. Their declared effect graphs
    // must be in both the audio bank and the particle catalogue by then.
    weaponEffects.insert(weaponEffects.end(),vehicleModels.vehicleEffectResources.begin(),vehicleModels.vehicleEffectResources.end());
    effectSounds=bf::VehicleEffectSounds::load(assets,presentationModels,bank,projectileMaterials,weaponEffects);
    for(auto material:projectileMaterials){auto names=effectSounds.collisionTemplateNames(material);weaponEffects.insert(weaponEffects.end(),names.begin(),names.end());}
    particleEffects=bf::ParticleEffects::load(assets,presentationModels,weaponEffects,textureLimit);
    for(const auto& issue:particleEffects.issues)std::cout<<"Particle import: "<<issue<<'\n';
    particles=std::make_unique<bf::ParticleScene>(particleEffects,effectRandom);particles->setWaterLevel(t.waterLevel);
    if(t.finiteWater)particles->setWaterSurface([water=t.finiteWater](bf::V3 p){return water->height(p.x,p.z).value_or(-1.f);});
#if TARGET_OS_IPHONE
    particles->setSurfaceParticlesFloat(true); // a torpedo's streaks stay on the sea, as in the original
#endif
    damageProfile=bf::DamageMaterials::load(assets);
    spawnCatalog=bf::SoldierSpawnCatalog::load(assets,t.prefix,vehicleModels,placementMode);
    if(assets.levelScriptMode.royale)bf::RoyaleHost::prepare(spawnCatalog);
    // Temporary Wake playtest setting, shared by deployment, HUD and Replay.
    if(!remoteWorld&&!conquestCatalog.captureTheFlag&&bf::canonical(t.name)=="wake")conquestCatalog.settings.authoredTickets={0,300,300};
    conquestRoundText=bf::ConquestRoundText::load(assets,t.prefix);deploymentTeam=2;
    combatAreaSettings=remoteWorld?bf::CombatAreaSettings::load(assets,t.prefix,bf::onlineModeScriptName(selectedLevelScript)):bf::CombatAreaSettings::load(assets,t.prefix);
    try {
        auto engines=bf::VehicleEngineSounds::load(assets,vehicleModels,bank);
        std::cout<<"Engine audio: "<<engines.bindings.size()<<" template sound bindings\n";
        for(const auto& note:engines.notes)std::cout<<"Engine audio retail data: "<<note<<'\n';
        for(const auto& issue:engines.issues){std::cout<<"Engine audio issue: "<<issue<<'\n';audioProblem+=issue+"; ";}
        auto rotations=bf::VehicleRotationSounds::load(assets,vehicleModels,bank);
        std::cout<<"Rotation audio: "<<rotations.bindings.size()<<" template sound bindings\n";
        for(const auto& note:rotations.notes)std::cout<<"Rotation audio retail data: "<<note<<'\n';
        for(const auto& issue:rotations.issues){std::cout<<"Rotation audio issue: "<<issue<<'\n';audioProblem+=issue+"; ";}
        auto random=[owner=(__bridge void*)self]{return ((__bridge Renderer*)owner)->soundRandom.next();};
        vehicleAudio=std::make_unique<bf::NativeVehicleAudio>(std::move(engines),random,std::move(rotations));
        vehicleAudio->configureImported(assets,vehicleModels);
        if(assets.contains("animations/ce/player.bin"))
            for(auto* family:{"grhit","grdies"})for(int n=1;n<=3;++n)
                bank.load(assets,"objects/ce/player/"+std::string(family)+std::to_string(n)+".ssc","");
        soldierSounds=bf::SoldierSoundProfile::load(assets);
        bank.loadSoldier(assets,soldierSounds,"USEnglish");
        // RadioVoice addresses an individual patch of soldier performance23.
        // Preserve the authored soldier language independently of lip-sync's
        // Game::getTeamSkin string. Cache aliases avoid first-language wins.
        for(const auto& [team,name]:spawnCatalog.soldierTemplates) {
            auto definition=bf::SoldierVisualDefinition::load(assets,name);
            bf::demand(!definition.radioLanguage.empty(),"Missing authored soldier radio language");
            auto key=soldierSounds.performances[23]+"@"+bf::canonical(definition.radioLanguage);
            bank.load(assets,soldierSounds.performances[23],definition.radioLanguage,key);
            radioPerformances[team]=key;
            auto profile=soldierSounds;
            for(size_t index=0;index<profile.performances.size();++index) {
                if(index>=23&&index!=25)continue;
                auto& script=profile.performances[index];
                if(script.empty()||!assets.contains(script)||bf::canonical(assets.text(script)).find("@language")==std::string::npos)continue;
                const auto alias=script+"@"+bf::canonical(definition.radioLanguage);
                bank.load(assets,script,definition.radioLanguage,alias);script=alias;
            }
            teamSoldierSounds[team]=std::move(profile);
            const std::string gameplay="bf1942/game/gameplay.ssc";
            const auto alias=gameplay+"@"+bf::canonical(definition.radioLanguage);
            bank.load(assets,gameplay,definition.radioLanguage,alias);teamOutsidePerformances[team]=alias;
            const std::string ctfScript="bf1942/game/ctf.ssc";
            if((conquestCatalog.captureTheFlag||(remoteWorld&&assets.levelScriptMode.gameplay==1))&&assets.contains(ctfScript)){
                const auto key=ctfScript+"@"+bf::canonical(definition.radioLanguage);
                bank.load(assets,ctfScript,definition.radioLanguage,key);ctfSounds[team]=key;
            }
        }
        outsideSoundPerformance="bf1942/game/gameplay.ssc";outsideWarningArmed=true;
        bank.load(assets,outsideSoundPerformance,"USEnglish");
        if(const auto* train=sceneAnimation->trainRoute())for(const auto& sound:train->sounds)bank.load(assets,sound,"");
        hasEagleMovementSounds=assets.contains("objects/ce/player/cswim.ssc");
        if(hasEagleMovementSounds)for(const char* name:{"cswim","grfall","pust"})
            bank.load(assets,"objects/ce/player/"+std::string(name)+".ssc","");
        hasEagleFootsteps=assets.contains(t.prefix+"/openbf42/steps/terrain.ssc");
        if(hasEagleFootsteps)for(auto* surface:{"terrain","solid"})
            bank.load(assets,t.prefix+"/openbf42/steps/"+surface+".ssc","");
        if(eagleCtf)for(const auto& entry:eagleCtf->dialogue)bank.load(assets,"sound/ce/ctf/"+entry.first+".ssc","");
        if(collectibles)for(const auto& item:collectibles->definitions){
            if(!item.performance.empty())bank.load(assets,item.performance,"");
            if(!item.vehiclePerformance.empty())bank.load(assets,item.vehiclePerformance,"");
        }
        bank.load(assets,"bf1942/game/heartbeats.ssc","");
        if(walker)bank.load(assets,walker->performance,"");
        // BfMenu getDefaultLanguage maps the current English UI to UsEnglish,
        // independently of the occupied soldier team/language.
        bank.load(assets,"menu/menuradiosound.ssc","UsEnglish");
        for(const auto& [name,weapon]:weaponCatalog.weapons){(void)name;for(const auto& script:weapon.soundScripts)bank.load(assets,script,"");}
        for(const auto& [name,projectile]:weaponCatalog.projectiles){(void)name;
            for(const auto& node:projectile.model.nodes)for(const auto& script:node.soundScripts)bank.load(assets,script,"");
        }
        for(const auto& model:presentationModels.vehicles)for(const auto& node:model.nodes)
            if(node.type=="sonarobject"||node.winchLink)for(const auto& script:node.soundScripts)bank.load(assets,script,"");
        auto ambient=bf::AmbientSoundCatalog::load(assets,scene,bank,&presentationModels);
        for(const auto& issue:ambient.issues){std::cerr<<"Ambient audio: "<<issue<<'\n';audioProblem+=issue+"; ";}
        std::cout<<"Ambient audio: "<<ambient.objects.size()<<" scenery bindings, environment="<<ambient.environment<<'\n';
        auto flags=bf::ConquestFlagSoundCatalog::load(assets,vehicleModels,conquestCatalog,bank);
        for(const auto& issue:flags.issues){std::cerr<<"Flag audio: "<<issue<<'\n';audioProblem+=issue+"; ";}
        for(const auto& note:bank.missingIncludes)std::cerr<<"Sound script: "<<note<<'\n';
        lockFeedback.configure(modExtensions.get(),assets,bank);
        vehicleAudio->configureGameplay(std::move(bank),random);
        if(vehicleModels.carrier)vehicleAudio->configureCarrier(assets,*vehicleModels.carrier);
        vehicleAudio->configureFlags(std::move(flags));
        vehicleAudio->configureAmbient(std::move(ambient),scene);
        if(const char* log=std::getenv("BF1942_AUDIO_SOURCE_LOG"))if(*log)try{vehicleAudio->enableSourceDiagnostics(log);}
            catch(const std::exception& error){std::cerr<<"Optional audio source log: "<<error.what()<<'\n';}
    }catch(const std::exception& e){audioProblem=e.what();}
    std::cout << "Mounted " << assets.archiveCount() << " archives; " << scene.placementCount << " placements; " << scene.instances.size() << " mesh instances; " << scene.meshes.size() << " unique meshes; " << scene.colliders.size() << " colliders\n";
    for(auto& [why,count]:scene.skipped)std::cout << "Skipped " << count << " " << why << '\n';
    auto texture=[&](const bf::Image& image) {
        auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:image.width height:image.height mipmapped:YES];
        td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead;
        id<MTLTexture> tex=[device newTextureWithDescriptor:td];
        if(!tex)throw std::runtime_error("Cannot allocate texture");
        [tex replaceRegion:MTLRegionMake2D(0,0,image.width,image.height) mipmapLevel:0 withBytes:image.rgba.data() bytesPerRow:image.width*4];
        auto cb=[queue commandBuffer];auto blit=[cb blitCommandEncoder];[blit generateMipmapsForTexture:tex];[blit endEncoding];[cb commit];[cb waitUntilCompleted];
        if(cb.status==MTLCommandBufferStatusError)throw std::runtime_error("Texture mip generation failed");
        return tex;
    };
    auto retailTexture=[&](const std::string& path) {
        if(path.size()>=4&&bf::canonical(path).substr(path.size()-4)==".tga")return texture(bf::decodeMenuTGA(assets.read(path)));
        // Sky, water, growth and effect textures: the same size limit as the world's (iOS; none on the Mac).
        auto levels=bf::decodeDDSMipmaps(assets.read(path),textureLimit);const auto& first=levels.front();
        auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:first.width height:first.height mipmapped:levels.size()>1];
        td.mipmapLevelCount=levels.size();td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead;
        id<MTLTexture> tex=[device newTextureWithDescriptor:td];if(!tex)throw std::runtime_error("Cannot allocate retail environment texture");
        for(size_t i=0;i<levels.size();++i){const auto& level=levels[i];[tex replaceRegion:MTLRegionMake2D(0,0,level.width,level.height) mipmapLevel:i withBytes:level.rgba.data() bytesPerRow:level.width*4];}
        textureBytes+=tex.allocatedSize;
        return tex;
    };
    if(assets.contains("animations/ce/player.bin"))
        eagleSoldier=std::make_unique<EagleSoldierDraw>(device,assets.read("animations/ce/player.bin"),retailTexture);
    if(assets.contains(t.prefix+"/growth/undergrowth.wst")){
        undergrowth.emplace(assets,t.prefix);
        undergrowth->atlas=retailTexture(undergrowth->texturePath);
        if(forestDraw.resident)residentGrass.emplace(*undergrowth,t,device);
    }
    const auto precipitationFile=t.prefix+"/openbf42/precipitation.bin";
    if(assets.contains(precipitationFile)){
        precipitation.emplace(assets.read(precipitationFile));
        precipitationTexture=retailTexture(t.prefix+"/openbf42/precipitation.dds");
    }
    whiteTexture=texture(bf::Image{1,1,{255,255,255,255}});
    for(const std::string name:{"ceblast_flash","ceblast_smoke","cetrail_smoke","ceripple"}){
        const auto path=t.prefix+"/openbf42/"+name+".dds";
        if(assets.contains(path))particleTextures[name]=retailTexture(path);
        else if(const auto shared="texture/ce/"+name+".dds";assets.contains(shared))particleTextures[name]=retailTexture(shared);
    }
    hasAircraftWash=modExtensions&&modExtensions->handles("aircraftWash");
    if(hasAircraftWash)particleTextures[bf::AircraftSurfaceWash::textureKey]=texture(bf::AircraftSurfaceWash::texture());
    for(const auto& [name,image]:particleEffects.textures)particleTextures[name]=texture(image);
    spawnMenuProfile=bf::SpawnMenuProfile::load(assets);
    conquestHudProfile=bf::SpawnMenuProfile::conquestFromMenu(assets.read("menu/ingame"));
    debriefingHeadingProfile=bf::SpawnMenuProfile::debriefingHeadingFromMenu(assets.read("menu/loadmenu"));
    debriefingProfile=bf::SpawnMenuProfile::debriefingFromMenu(assets.read("menu/loadmenu"));
    scoreboardProfile=bf::SpawnMenuProfile::scoreboardFromMenu(assets.read("menu/ingame"));
    const auto originalMenu=assets.read("menu/ingame");
    roundClockProfile=bf::SpawnMenuProfile::roundClockFromMenu(originalMenu);
    messageProfile=bf::SpawnMenuProfile::messagesFromMenu(originalMenu);
    if(remoteWorld){
        remoteBannerProfile=bf::SpawnMenuProfile::serverMessageFromMenu(originalMenu);
        remoteVoteProfile=bf::SpawnMenuProfile::voteFeedbackFromMenu(originalMenu);
        remoteBannerNumbers=remoteBannerProfile.numericDefaults();
    }
    ingameChat=bf::IngameChat::load(originalMenu);
    artilleryProfile=bf::SpawnMenuProfile::artilleryFromMenu(assets.read("menu/ingame"));
    artilleryNumbers=artilleryProfile.numericDefaults();
    hitIndicationProfile=bf::SpawnMenuProfile::hitIndicationFromMenu(assets.read("menu/ingame"));
    combatWarningProfile=bf::SpawnMenuProfile::combatAreaFromMenu(assets.read("menu/ingame"));
    damageHudProfile=bf::SpawnMenuProfile::damageFromMenu(assets.read("menu/ingame"));
    damageHudNumbers=damageHudProfile.numericDefaults();
    submarineHudProfile=bf::SpawnMenuProfile::submarineFromMenu(assets.read("menu/ingame"));
    submarineBeforeMapProfile=bf::SpawnMenuProfile::submarineFromMenu(assets.read("menu/ingame"),true);
    submarineHudNumbers=submarineHudProfile.numericDefaults();
    for(const auto& entry:submarineBeforeMapProfile.numericDefaults())submarineHudNumbers.insert(entry);
    radioMenuProfile=bf::SpawnMenuProfile::radioFromMenu(assets.read("menu/radiomenu"));
    if(assets.contains("menu/bfv/winch"))winchHudProfile=bf::SpawnMenuProfile::radioFromMenu(assets.read("menu/bfv/winch"));
    radioInputTime=0;radioMenuNumbers=radioMenuProfile.numericDefaults();
    lexicon=bf::MenuLexicon::load(assets);spawnMap.configureWorld(int(terrain.worldSize),combatAreaSettings);menuMouse={-1,-1};
    // Explicit native writable-profile adapter. The retail media selects a
    // missing Custom profile; do not silently claim its Default was loaded.
    NSString* nativeName=[clientPreferences stringForKey:@"OpenBF42PlayerName"];
    localPlayerName=bf::originalCreatedPlayerName(bf::originalValidPlayerName(nativeName?nativeName.UTF8String:"",
        bf::menuUTF8(lexicon.at("DEFAULT_PLAYER_NAME"))),0,[](const auto&){return false;});
    personalScores.weights=bf::PlayerScoreWeights::load(assets,conquestCatalog.captureTheFlag?1:2);
    auto uiTexture=[&](const bf::Image& image){return [self uiTexture:image];};
    hudProfile=bf::HudProfile::load(assets);kitInteraction={};
    auto uiNames=spawnMenuProfile.textures();
    for(const auto& name:winchHudProfile.textures())uiNames.push_back(name);
    for(size_t model=0;model<vehicleModels.vehicles.size();++model) {
        const auto& nodes=vehicleModels.vehicles[model].nodes;
        for(size_t node=0;node<nodes.size();++node)if(nodes[node].type=="playercontrolobject") {
            auto definition=bf::MountedCrosshairDefinition::fromProperties(nodes[node].properties);
            if(definition.type==bf::CrosshairType::Icon)uiNames.push_back(definition.icon);
            mountedCrosshairs[{model,node}]=std::move(definition);
            auto hud=bf::VehicleHudDefinition::fromProperties(nodes[node].properties);
            for(const auto& icon:{hud.icon,hud.primaryAmmoIcon,hud.secondaryAmmoIcon})if(!icon.empty())uiNames.push_back(icon);
            vehicleHudDefinitions[{model,node}]=std::move(hud);
        }
    }
    for(const auto& model:presentationModels.vehicles)for(const auto& node:model.nodes) {
        if(node.type!="playercontrolobject")continue;
        auto reticle=bf::MountedCrosshairDefinition::fromProperties(node.properties);
        if(reticle.type==bf::CrosshairType::Icon)uiNames.push_back(reticle.icon);
        auto hud=bf::VehicleHudDefinition::fromProperties(node.properties);
        for(const auto& name:{hud.icon,hud.primaryAmmoIcon,hud.secondaryAmmoIcon})if(!name.empty())uiNames.push_back(name);
        if(auto icon=bf::originalVehicleMinimapIcon(node);!icon.empty())uiNames.push_back(icon);
    }
    for(const auto& [name,item]:soldierInventoryCatalog.items) {
        auto reticle=bf::MountedCrosshairDefinition::fromProperties(item.properties);
        if(reticle.type==bf::CrosshairType::Icon)uiNames.push_back(reticle.icon);handCrosshairs[name]=std::move(reticle);
        auto hud=bf::SoldierAmmoHudDefinition::fromProperties(item.properties);
        for(const auto& icon:{hud.bar,hud.fill,hud.icon})if(!icon.empty())uiNames.push_back(icon);
        handHudDefinitions[name]=std::move(hud);
        if(item.zoom.useScope) {
            uiNames.push_back(item.zoom.scopeIcon);
            uiNames.push_back(item.zoom.sightIcon);
        }
    }
    for(const auto& [name,kit]:soldierInventoryCatalog.kits){(void)name;uiNames.insert(uiNames.end(),kit.weaponIcons.begin(),kit.weaponIcons.end());}
    for(const auto& name:roundClockProfile.textures())uiNames.push_back(name);
    for(bool bot:{false,true}){
        uiNames.push_back(bf::scoreboardKitPicture(0,bot,false));
        for(const auto& [_,kit]:soldierInventoryCatalog.kits)
            uiNames.push_back(bf::scoreboardKitPicture(bf::originalAiKitType(kit.type),bot,true));
    }
    for(const auto& list:{hitIndicationProfile.textures(),remoteBannerProfile.textures(),remoteVoteProfile.textures(),scoreboardProfile.textures(),kitProfile.textures(),hudProfile.textures(),damageHudProfile.textures(),submarineHudProfile.textures(),submarineBeforeMapProfile.textures(),combatWarningProfile.textures(),radioMenuProfile.textures(),conquestHudProfile.textures(),debriefingHeadingProfile.textures(),debriefingProfile.textures(),messageProfile.textures(),ingameChat.profiles()[0].textures(),ingameChat.profiles()[1].textures(),artilleryProfile.textures(),bf::personalDebriefingTextures()})uiNames.insert(uiNames.end(),list.begin(),list.end());
    for(const auto& name:uiNames)[self ensureMenuTexture:name];
    auto fontNames=spawnMenuProfile.fonts();for(const auto& name:hudProfile.fonts())fontNames.push_back(name);
    for(const auto& name:combatWarningProfile.fonts())fontNames.push_back(name);
    for(const auto& name:roundClockProfile.fonts())fontNames.push_back(name);
    for(const auto& name:radioMenuProfile.fonts())fontNames.push_back(name);
    for(const auto& name:conquestHudProfile.fonts())fontNames.push_back(name);
    for(const auto& profile:{remoteBannerProfile,remoteVoteProfile,scoreboardProfile,debriefingHeadingProfile,debriefingProfile,messageProfile,ingameChat.profiles()[0],ingameChat.profiles()[1],artilleryProfile,submarineHudProfile,submarineBeforeMapProfile})for(const auto& name:profile.fonts())fontNames.push_back(name);
    const auto statusFonts=messageProfile.fonts();
    if(!statusFonts.empty())modHudTextFont=statusFonts.front();
    for(const auto& name:fontNames) {
        auto font=bf::MenuFont::load(assets,name);fontTextures[name]=uiTexture(font.atlas);menuFonts.emplace(name,std::move(font));
    }
    // Reuse the prepared retail menu typefaces; the six-point status face is too small for a command wheel.
    for(const auto& [name,font]:menuFonts)
        if(radioWheelFont.empty()||std::abs(font.height-15.f)<std::abs(menuFonts.at(radioWheelFont).height-15.f))radioWheelFont=name;
    nameTagFont=bf::RenderFont::parse(assets.text("font/BF1942.font"));
    nameTagTexture=uiTexture(bf::decodeMenuTGA(assets.read(nameTagFont.texture)));
    spawnMapProfile=bf::SpawnMapProfile::load(assets,terrain.prefix,conquestCatalog);
    gameplayMapProfile=bf::GameplayMapProfile::load(assets,terrain.prefix);
    const auto eagleUiPath=terrain.prefix+"/openbf42/ce-hud/";
    if(assets.contains(eagleUiPath+"map-v1")){
        eagleHud.emplace(assets.read(eagleUiPath+"map-v1"),assets.text(eagleUiPath+"items"),eagleUiPath);
        for(const char* asset:{"map0","map1","map2","map3","mapmark","target","interfc1","interfc2"}){
            const auto key=eagleUiPath+asset+".dds";
            menuTextures[key]=uiTexture(bf::decodeDDS(assets.read(key)));
        }
        const std::string chatFont="menu/ce/chat-font.dds";
        if(assets.contains(chatFont))menuTextures[chatFont]=uiTexture(bf::decodeDDS(assets.read(chatFont)));
    }
    auto mapNames=spawnMapProfile.textures();for(const auto& name:gameplayMapProfile.textures())mapNames.push_back(name);
    for(const auto& name:mapNames)menuTextures[name]=uiTexture(bf::decodeDDS(assets.read(name)));
    for(size_t i=0;i<vehicleModels.vehicles.size();++i){
        if(auto icon=bf::originalVehicleMinimapIcon(vehicleModels.vehicles[i].nodes.front());!icon.empty()){
            auto name=bf::SpawnMenuProfile::textureAsset(assets,icon,terrain.prefix);vehicleMapIcons[i]=name;
            if(!menuTextures.count(name))menuTextures[name]=menuTextures.at(icon);
        }}
    menuTextures["mouse_s2.tga"]=uiTexture(bf::decodeMenuTGA(assets.read(bf::SpawnMenuProfile::textureAsset(assets,"mouse_s2.tga",terrain.prefix))));
    menuTextures["Minimap/Icon_mapbar_small.tga"]=uiTexture(bf::decodeDDS(assets.read(bf::SpawnMenuProfile::textureAsset(assets,"Minimap/Icon_mapbar_small.tga",terrain.prefix))));
    defaultModelColor=bf::defaultShaderSolidColor(assets.text(terrain.prefix+"/init.con"));
    auto loadMeshBatches=[&](const std::map<std::string,bf::Mesh>& meshes){[self loadMeshBatches:meshes];};
    if(eagleSoldier)for(const auto& [slot,path]:eagleSoldier->handMeshes)loadMeshBatches({{path,bf::loadVehicleMesh(assets,path)}});
    if(eagleSoldier)for(unsigned i=0;i<256;++i){
        auto path="standardmesh/ce/parachute_"+std::to_string(i)+".sm";
        if(!assets.contains(path))break;
        loadMeshBatches({{path,bf::loadVehicleMesh(assets,path)}});
        eagleCanopyFrames.push_back(std::move(path));
    }
    auto loadEagleFirstPerson=[&](const std::string& path){
        constexpr std::string_view prefix="standardmesh/ce/";
        if(!eagleSoldier||path.compare(0,prefix.size(),prefix)!=0||eagleFirstPersonProjects.count(path))return;
        auto project=std::string(prefix)+"first_"+path.substr(prefix.size());
        const auto pose=project.substr(0,project.size()-3)+".pose";
        if(!assets.contains(project)||!assets.contains(pose))return;
        eagleEquipmentPoses.try_emplace(project,assets.read(pose));
        loadMeshBatches({{project,bf::loadVehicleMesh(assets,project)}});
        eagleFirstPersonProjects.emplace(path,std::move(project));
    };
    const std::string throwCharge="standardmesh/ce/held_throw_charge.sm";
    loadEagleFirstPerson(throwCharge);
    if(assets.contains(throwCharge))loadMeshBatches({{throwCharge,bf::loadVehicleMesh(assets,throwCharge)}});
    loadMeshBatches(vehicleModels.meshes);loadMeshBatches(weaponCatalog.meshes);loadMeshBatches(particleEffects.meshes);
    for(const auto& [name,mesh]:particleEffects.meshes) {
        auto& meshBatches=particleMeshBatches[name];meshBatches=vehicleBatches.at(name);size_t index=0;
        for(size_t part=0;part<mesh.parts.size();++part)if(!mesh.parts[part].indices.empty()) {
            const auto& material=particleEffects.meshMaterials.at(name).at(part);auto& batch=meshBatches.at(index++);
            batch.particleMesh=true;batch.additive=material.additive;batch.alphaTestRef=material.alphaTestRef;
        }
    }
    handheldSoldier=nullptr;handheldLife=0;
    for(const auto& [name,item]:soldierInventoryCatalog.items)if(name.find('@')==std::string::npos)try { // not once more for a second place
        auto model=std::make_unique<bf::HandheldModel>(assets,
            bf::HandheldVisualDefinition::load(assets,item.name,item.source,soldierInventoryCatalog.geometryDeclarations),landAnimations.definitions);
        for(const auto& [node,mesh]:model->geometry){
            const auto& path=model->definition.nodes[node].mesh;
            loadMeshBatches(std::map<std::string,bf::Mesh>{{path,mesh}});
            loadEagleFirstPerson(path);
        }
        loadMeshBatches(model->childVariantMeshes());
        handheldModels[name]=std::move(model);
    }catch(const std::exception& e){std::cout<<"Handheld model boundary "<<name<<": "<<e.what()<<'\n';}
    for(const auto& [name,kit]:soldierInventoryCatalog.kits) {
        std::unique_ptr<bf::SoldierKitVisualModel> model;
        try{model=std::make_unique<bf::SoldierKitVisualModel>(assets,kit);}
        catch(const std::runtime_error& error){
            if(!provingGround)throw;
            std::clog<<"Range kit missing worn geometry: "<<name<<" / "<<error.what()<<'\n';
            auto withoutAccessories=kit;withoutAccessories.kitParts.clear();
            model=std::make_unique<bf::SoldierKitVisualModel>(assets,withoutAccessories);
        }
        for(const auto& part:model->parts)loadMeshBatches(std::map<std::string,bf::Mesh>{{part.mesh,part.geometry}});
        if(kit.worldGeometry)loadMeshBatches(std::map<std::string,bf::Mesh>{{kit.worldGeometry->mesh,kit.worldGeometry->geometry}});
        soldierKitModels[name]=std::move(model);
    }
    for(const auto& [team,soldierTemplate]:spawnCatalog.soldierTemplates) {
        SoldierModelDraw draw;
        draw.model=std::make_unique<bf::SoldierFirstPersonModel>(assets,bf::SoldierVisualDefinition::load(assets,soldierTemplate));
        for(const auto& part:draw.model->parts)
            draw.parts.push_back([self soldierBuffers:part.geometry.mesh name:part.definition.mesh]);
        soldierModels.emplace(team,std::move(draw));
    }
    for(const auto& [team,soldierTemplate]:spawnCatalog.soldierTemplates) {
        auto definition=bf::SoldierVisualDefinition::load(assets,soldierTemplate);
        // BFSoldier constructor 0xcc220 identifies its direct named child.
        auto child=std::find_if(definition.parts.begin(),definition.parts.end(),[](const auto& p){return p.name=="parachute";});
        if(child==definition.parts.end())continue;
        auto part=bf::resolveSoldierChildVisual(assets,*child);AnimatedBundleDraw draw;
        draw.model=std::make_unique<bf::AnimatedBundleModel>(assets,part);
        loadMeshBatches(std::map<std::string,bf::Mesh>{{part.mesh,draw.model->geometry.mesh}});
        draw.batches=vehicleBatches.at(part.mesh);
        for(auto& batch:draw.batches)batch.originalTransparentLighting=false;
        for(size_t p=0;p<draw.model->geometry.mesh.parts.size();++p) {
            const auto& mesh=draw.model->geometry.mesh.parts[p];if(mesh.indices.empty())continue;
            const auto* first=static_cast<const Vertex*>([draw.batches.at(draw.parts.size()).vertices contents]);
            PosedNormalCache::attach(draw.batches.at(draw.parts.size()),mesh);
            draw.parts.push_back(p);draw.vertices.emplace_back(first,first+mesh.vertices.size());
        }
        canopyModels.emplace(team,std::move(draw));
    }
    for(size_t model=0;model<vehicleModels.vehicles.size();++model) {
        const auto& vehicle=vehicleModels.vehicles[model];
        for(size_t node=0;node<vehicle.nodes.size();++node) {
            const auto& source=vehicle.nodes[node];
            if(source.animatedSkin.empty()||source.animationBoneNodes.empty()||source.mesh.empty())continue;
            TrackDraw track;track.animation=std::make_unique<bf::VehicleTrackMesh>(assets,vehicle,node,vehicleModels.meshes.at(source.mesh));
            // Reuse immutable indices/textures. Each instance gets separate
            // cached vertices and replaces only its own dynamic vertex buffer.
            track.batches=vehicleBatches.at(source.mesh);
            for(auto& batch:track.batches){batch.originalTransparentLighting=false;batch.directionalLighting=false;}
            for(size_t part=0;part<track.animation->mesh.parts.size();++part) {
                const auto& geometry=track.animation->mesh.parts[part];if(geometry.indices.empty())continue;
                auto& batch=track.batches.at(track.parts.size());
                PosedNormalCache::attach(batch,geometry);
                const auto* begin=static_cast<const Vertex*>([batch.vertices contents]);
                track.parts.push_back(part);track.vertices.emplace_back(begin,begin+geometry.vertices.size());
            }
            bf::demand(track.parts.size()==track.batches.size(),"Track render batch mismatch");
            vehicleTracks.emplace(std::make_pair(model,node),std::move(track));
        }
    }
    std::cout<<"Original skeletal track instances="<<vehicleTracks.size()<<" (live suspension and parent-engine differential UV phase)\n";
    std::cout<<"Original vehicle models="<<vehicleModels.vehicles.size()<<" unique meshes="<<vehicleModels.meshes.size()<<'\n';
    // PatchTerrain::drawWater returns immediately for maps with zero water level.
    const bool visibleWater=!t.finiteWater&&bf::WaterSurface::hasVisibleCells(t);
    waterAppearance=visibleWater?bf::WaterAppearance::load(assets,t.prefix):bf::WaterAppearance{};
    if(modExtensions&&modExtensions->handles("waterSurface")){
        bf::ModExtensionEvent event;event.strings["level"]=t.name;
        for(const auto& cmd:modExtensions->dispatch("waterSurface",event)){
            const auto op=cmd.strings.find("op");if(op==cmd.strings.end()||op->second!="seaState")continue;
            auto strength=[&](const char* key){auto found=cmd.numbers.find(key);
                return found==cmd.numbers.end()?0.f:float(std::clamp(found->second,0.,1.));};
            surfaceState.y=strength("chop");surfaceState.z=strength("surf");
            bubbleStrength=strength("bubbles");waterMuffle=strength("muffle");
        }
    }
#if TARGET_OS_IPHONE
    enhancedWater=visibleWater&&openbf42EnhancedWater();
    const float seaMayRise=visibleWater&&!remoteWorld?bf::seaHighestRise:0.f; // the cells a storm's sea can reach too (0.24.0)
#else
    const float seaMayRise=0;
#endif
    if(t.finiteWater) {
        if(!t.finiteWater->parts.empty())finiteWaterDetail=retailTexture(t.prefix+"/texture/ce_water/noise.dds");
        for(const auto& part:t.finiteWater->parts) {
            std::vector<Vertex> surface;
            surface.reserve(part.corners.size());
            for(const auto& v:part.corners) {
                const unsigned rgb=v.color;
                const float3 p=v.position-float3{t.worldSize*.5f,0,t.worldSize*.5f};
                surface.push_back({{p.x,p.y,p.z,1},
                    {float((rgb>>16)&255)/255.f,float((rgb>>8)&255)/255.f,float(rgb&255)/255.f,1},
                    {v.uv.x,v.uv.y,float(v.phase),t.finiteWater->amplitude},{}});
            }
            DrawBatch batch{};
            batch.vertices=[device newBufferWithBytes:surface.data() length:surface.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
            bf::demand(batch.vertices!=nil,"Cannot allocate finite water geometry");
            batch.texture=retailTexture(t.prefix+"/"+part.texture);batch.count=surface.size();
            finiteWaterDraws.push_back(batch);
        }
    } else waterSurface=bf::WaterSurface::load(terrain,waterAppearance,surfaceState.z>0||enhancedWater,false,seaMayRise); // the foam needs the distance to land
    fog=bf::WorldFog::load(assets.text(t.prefix+"/init.con"));
    authoredEnvironment=bf::AuthoredEnvironmentMap::load(assets,t.prefix);
    standardMeshLighting=bf::StandardMeshLighting::load(assets,t.prefix);
#if TARGET_OS_IPHONE
    [self chooseWeatherFor:t assets:assets]; // the map's light and fog under it
#endif
    if(!authoredEnvironment.texture2D.empty()){
        environmentTexture=retailTexture(authoredEnvironment.texture2D);
    }else if(!authoredEnvironment.source.empty()){
        auto descriptor=[MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm size:authoredEnvironment.faces[0].width mipmapped:NO];
        descriptor.storageMode=MTLStorageModeShared;descriptor.usage=MTLTextureUsageShaderRead;
        environmentTexture=[device newTextureWithDescriptor:descriptor];bf::demand(environmentTexture!=nil,"Cannot allocate original environment cube");
        for(size_t face=0;face<6;++face){
            const auto& image=authoredEnvironment.faces[face];
            [environmentTexture replaceRegion:MTLRegionMake2D(0,0,image.width,image.height) mipmapLevel:0 slice:face withBytes:image.rgba.data() bytesPerRow:image.width*4 bytesPerImage:image.rgba.size()];
        }
    }
    auto loadBfvTextures=[&](const bf::BfvWaterMaterial& material,WaterTextures& gpu){
        for(const auto& frame:material.frames)gpu.frames.push_back(retailTexture(frame));
        for(unsigned face=0;face<6;++face){
            const auto img=bf::decodeDDS(assets.read(material.cubeFaces[face]));
            if(!face){
                auto descriptor=[MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm size:img.width mipmapped:NO];
                descriptor.storageMode=MTLStorageModeShared;descriptor.usage=MTLTextureUsageShaderRead;
                gpu.cube=[device newTextureWithDescriptor:descriptor];
            }
            bf::demand(gpu.cube&&img.width==img.height&&gpu.cube.width==img.width,"Invalid BFV water reflection cube");
            [gpu.cube replaceRegion:MTLRegionMake2D(0,0,img.width,img.height) mipmapLevel:0 slice:face withBytes:img.rgba.data() bytesPerRow:img.width*4 bytesPerImage:img.rgba.size()];
        }
    };
    if(waterAppearance.bfv) {
        loadBfvTextures(*waterAppearance.bfv,bfvWaterTextures);
        if(std::isfinite(t.waterBelowLevel)){
            bf::demand(waterAppearance.bfvBelow.has_value(),"Missing BFV underground water material");
            const auto& below=*waterAppearance.bfvBelow;
            if(below.frames==waterAppearance.bfv->frames&&below.cubeFaces==waterAppearance.bfv->cubeFaces)
                belowWaterTextures=bfvWaterTextures;
            else loadBfvTextures(below,belowWaterTextures);
            belowWaterSurface=bf::WaterSurface::load(t,waterAppearance,false,true);
        }
    }else if(visibleWater){
        waterAppearance.resolveTextures(assets,t.prefix);
        waterTexture1=retailTexture(waterAppearance.layer1);
        waterTexture2=retailTexture(waterAppearance.layer2);
    }
    if(waterAppearance.specularEnabled) {
        waterNormal=retailTexture(waterAppearance.normalMap);
        auto faces=waterAppearance.halfVectorCube();
        auto td=[MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm size:64 mipmapped:NO];
        td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead;
        waterHalfVectors=[device newTextureWithDescriptor:td];if(!waterHalfVectors)throw std::runtime_error("Cannot allocate water light lookup");
        for(unsigned i=0;i<6;++i)[waterHalfVectors replaceRegion:MTLRegionMake2D(0,0,64,64) mipmapLevel:0 slice:i withBytes:faces[i].rgba.data() bytesPerRow:256 bytesPerImage:16384];
    }
    skyAppearance=bf::SkyAppearance::load(assets,t.prefix);
    if(modExtensions&&modExtensions->handles("skyEffects")){
        modSky.alignSunToSky(assets,skyAppearance);
        if(!modSky.cloudImage.empty()){
            const auto& art=modExtensions->hudImages();
            auto i=art.find(modSky.cloudImage);if(i!=art.end())cloudTexture=texture(bf::decodeDDS(i->second,textureLimit));
        }
        auto atlas=modHudImages.find(modSky.flareImage);if(atlas!=modHudImages.end())opticsTexture=atlas->second;
    }
#if TARGET_OS_IPHONE
    else{ // every other map (0.15.0): its own sun flare in the client's picture of the parts
        modSky=bf::ModSkyEffects::standard(assets,t.prefix);modSky.alignSunToSky(assets,skyAppearance);
        if(!modSky.flareImage.empty()){
            const auto atlas=bf::makeFlareAtlas();opticsTexture=[self uiTexture:bf::Image{atlas.width,atlas.height,atlas.rgba}];
            std::cout<<"[flare] "<<t.name<<": "<<modSky.elements.size()<<" parts"<<std::endl;
        }
    }
#endif
    for(auto& part:skyAppearance.mesh.parts) {
        std::vector<Vertex> skyVertices;
        for(auto& v:part.vertices)skyVertices.push_back({{v.position.x,v.position.y,v.position.z,1},{1,1,1,1},{v.uv.x,v.uv.y,0,0},{0,0,0,0}});
        DrawBatch draw;
        draw.vertices=[device newBufferWithBytes:skyVertices.data() length:skyVertices.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
        draw.indices=[device newBufferWithBytes:part.indices.data() length:part.indices.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
        draw.count=part.indices.size();draw.texture=retailTexture(part.texture);skyBatches.push_back(draw);
    }
#if TARGET_OS_IPHONE
    [self loadMapClouds:assets prefix:t.prefix level:t.name upload:[&](const std::string& path){return retailTexture(path);}];
#endif
    if(enhancedWater&&!waterWaveTexture)try{ // the same for every map, so made once
        auto tileTexture=[&](const std::vector<bf::Image>& levels){
            auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:levels.front().width height:levels.front().height mipmapped:YES];
            td.mipmapLevelCount=levels.size();td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead;
            id<MTLTexture> tex=[device newTextureWithDescriptor:td];if(!tex)throw std::runtime_error("Cannot allocate an Enhanced water tile");
            for(size_t i=0;i<levels.size();++i)[tex replaceRegion:MTLRegionMake2D(0,0,levels[i].width,levels[i].height) mipmapLevel:i withBytes:levels[i].rgba.data() bytesPerRow:levels[i].width*4];
            return tex;
        };
        waterWaveTexture=tileTexture(bf::waterWaveTile(256));waterWeatherTexture=tileTexture(bf::waterWeatherTile(128,16));
    }catch(const std::exception& e){std::cerr<<"Enhanced water tiles: "<<e.what()<<std::endl;}
    skyZenith=fog.color; // a map without a sky mesh reflects its fog overhead too
    waterHue=float3{.26f,.35f,.35f};
    if(enhancedWater)try{ // the colour of the map's water without its pattern
        auto average=[&](const std::string& path){
            return path.size()>=4&&bf::canonical(path).substr(path.size()-4)==".tga"?bf::averageColour(bf::decodeMenuTGA(assets.read(path))):
                bf::averageColour(bf::decodeDDSMipmaps(assets.read(path),textureLimit).back());
        };
        const auto hue=bf::waterHue(average(waterAppearance.layer1),average(waterAppearance.layer2));
        if(hue.x+hue.y+hue.z>.03f)waterHue=hue; // a texture that comes out black keeps the default
    }catch(const std::exception& e){std::cerr<<"Enhanced water colour: "<<e.what()<<std::endl;}
#if TARGET_OS_IPHONE
    const bool zenithWanted=enhancedWater||mapCloudDrawing==bf::CloudDrawing::Volumetric; // water reflects it, clouds are lit by it
#else
    const bool zenithWanted=enhancedWater;
#endif
    if(zenithWanted&&!skyAppearance.mesh.parts.empty())try{ // the smallest mipmap is already an average
        const auto& path=skyAppearance.mesh.parts.front().texture;
        skyZenith=path.size()>=4&&bf::canonical(path).substr(path.size()-4)==".tga"?bf::averageColour(bf::decodeMenuTGA(assets.read(path))):
            bf::averageColour(bf::decodeDDSMipmaps(assets.read(path),textureLimit).back());
    }catch(const std::exception& e){skyZenith=fog.color;std::cerr<<"Enhanced water sky: "<<e.what()<<std::endl;}
#if TARGET_OS_IPHONE
    [self makeWaterSky:assets level:t.name];
#endif
    std::cout<<"Sky: "<<skyAppearance.meshPath<<" ("<<skyBatches.size()<<" textured faces); water: "<<waterAppearance.layer1<<" + "<<waterAppearance.layer2<<"; alpha depth="<<waterAppearance.alphaDepth<<"m\n";
    environmentStart=std::chrono::steady_clock::now();
    if(t.landscape){
        std::map<std::string,id<MTLTexture>> landscapeTextures;
        auto landscapeTexture=[&](const std::string& path) {
            if(path.empty())return whiteTexture;
            auto& image=landscapeTextures[path];
            if(!image)image=retailTexture(t.prefix+"/"+path);
            return image;
        };
        for(const auto& part:t.landscape->parts){
            DrawBatch batch;batch.twoSided=true;batch.alphaTest=false;
            batch.texture=landscapeTexture(part.texture);
            batch.landscapeDetail=landscapeTexture(part.detailTexture);
            std::vector<Vertex> corners;corners.reserve(part.corners.size());
            for(const auto& c:part.corners){
                const auto p=t.landscape->points[c.point];
                const float4 color=__builtin_convertvector(c.color,float4)/255.f;
                corners.push_back({{p.x-t.worldSize*.5f,p.y,p.z-t.worldSize*.5f,1},color,
                    {c.uv.x,c.uv.y,part.detailRepeat,part.detailTexture.empty()?0.f:1.f},{0,0,0,0}});
            }
            batch.count=corners.size();batch.vertices=[device newBufferWithBytes:corners.data()
                length:corners.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
            bf::demand(batch.vertices!=nil,"Cannot allocate mesh landscape");
            landscapeBatches.push_back(batch);
        }
    }else{
        const auto detailPath=t.detailTextureAsset(assets);
        bf::demand(!detailPath.empty(),"Explicitly cleared terrain detail texture is not yet supported");
        detailTexture=retailTexture(detailPath);
        if(t.side==8192){
#include "viewer_terrain_pages.inc"
        }else terrainTexture=texture(t.textureAtlas(assets));
    }
    forestDraw.load(device,scene,t,retailTexture,[&](const std::string& path){return [self materialTexture:path];});
    struct CpuBatch {std::vector<Vertex> vertices;std::vector<uint32_t> indices;bool treeSway=false;
        const bf::MeshPart* material=nullptr;std::vector<NormalMapBasis> axes;};
    std::vector<uint32_t> treeSlots(scene.instances.size());
    for(size_t i=0;i<scene.instances.size();++i)if(scene.instances[i].treeSway){
        treeSwayInstances.push_back(i);
        treeSlots[i]=uint32_t(treeSwayInstances.size());
    }
    using SceneryMaterial=std::tuple<std::string,bool,bool,bool,bool,float,const bf::MeshPart*>;
    std::map<SceneryMaterial,CpuBatch> grouped;
    const auto lightmapLayers=[self loadObjectLightmaps:assets terrain:t];
    for(size_t i=0;i<scene.instances.size();++i) {
        const auto& instance=scene.instances[i];
        if(instance.moving||instance.bfvForest||(collectibles&&collectibles->owns(i))||(walker&&walker->instance==i))continue;
        for(const auto& part:scene.meshes.at(instance.mesh).parts) {
            const auto* mapped=hasMeshNormalFrame(part)&&!treeSlots[i]?&part:nullptr;
            auto& batch=grouped[{part.texture,part.transparent,part.depthWrite,part.twoSided,part.alphaTest,part.alphaTestRef,mapped}];
            if(mapped){batch.material=mapped;appendNormalFrames(batch.axes,part,instance.matrix);}
            auto base=uint32_t(batch.vertices.size());
            batch.treeSway|=treeSlots[i]!=0;
            const auto layer=lightmapLayers.find(i);
            auto sceneryData=sceneryVertices(part,instance.matrix,t.worldSize,defaultModelColor,directionalMeshLighting?&standardMeshLighting:nullptr,treeSlots[i],layer==lightmapLayers.end()?-1:layer->second);
            batch.vertices.insert(batch.vertices.end(),sceneryData.begin(),sceneryData.end());
            for(auto index:part.indices)batch.indices.push_back(base+index);
        }
    }
    size_t objectTriangles=0,texturesLoaded=0;
    std::map<std::string,id<MTLTexture>> sceneryTextures;
    for(auto& [material,batch]:grouped) {
        if(batch.indices.empty())continue;
        const auto& name=std::get<0>(material);
        id<MTLTexture> tex=whiteTexture;
        if(auto found=sceneryTextures.find(name);found!=sceneryTextures.end())tex=found->second;
        else {
            if(!name.empty())try {tex=[self worldTexture:assets.read(name) fileMipmaps:NO];++texturesLoaded;}catch(const std::exception& e){std::cout<<"Texture fallback "<<name<<": "<<e.what()<<'\n';}
            if(tex!=whiteTexture)tex.label=[NSString stringWithUTF8String:name.c_str()];
            sceneryTextures.emplace(name,tex);
        }
        DrawBatch draw;
        draw.transparent=std::get<1>(material);draw.depthWrite=std::get<2>(material);draw.twoSided=std::get<3>(material);
        draw.treeSway=batch.treeSway;draw.alphaTest=std::get<4>(material);draw.alphaTestRef=std::get<5>(material);
        draw.vertices=[device newBufferWithBytes:batch.vertices.data() length:batch.vertices.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
        draw.indices=[device newBufferWithBytes:batch.indices.data() length:batch.indices.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
        if(batch.material){
            [self configureNormalMaterial:draw part:*batch.material];
            draw.normalFrame=uploadNormalFrames(device,batch.axes);
        }
        draw.texture=tex;draw.count=batch.indices.size();objectTriangles+=draw.count/3;
        if(!draw.vertices||!draw.indices)throw std::runtime_error("Cannot allocate building geometry");
        batches.push_back(draw);
    }
    for(size_t i=0;i<scene.instances.size();++i) {
        const auto& instance=scene.instances[i];if(!instance.moving&&!(collectibles&&collectibles->owns(i))&&!(walker&&walker->instance==i))continue;
        MovingSceneDraw moving;moving.instance=i;moving.treeSlot=treeSlots[i];const auto& parts=scene.meshes.at(instance.mesh).parts;
        for(size_t p=0;p<parts.size();++p){
            const auto& part=parts[p];if(part.indices.empty())continue;auto sceneryData=sceneryVertices(part,instance.matrix,t.worldSize,defaultModelColor,directionalMeshLighting?&standardMeshLighting:nullptr,moving.treeSlot);
            DrawBatch draw;draw.treeSway=moving.treeSlot!=0;draw.alphaTest=part.alphaTest;draw.alphaTestRef=part.alphaTestRef;
            draw.transparent=part.transparent;draw.depthWrite=part.depthWrite;draw.twoSided=part.twoSided;

            draw.alphaTest=part.alphaTest;draw.alphaTestRef=part.alphaTestRef;
            if(!moving.treeSlot&&hasMeshNormalFrame(part)){
                [self configureNormalMaterial:draw part:part];
                std::vector<NormalMapBasis> axes;appendNormalFrames(axes,part,instance.matrix);
                draw.normalFrame=uploadNormalFrames(device,axes);
            }
            draw.count=part.indices.size();draw.texture=whiteTexture;
            if(!part.texture.empty()){
                auto found=sceneryTextures.find(part.texture);
                if(found!=sceneryTextures.end())draw.texture=found->second;
                else {draw.texture=[self worldTexture:assets.read(part.texture) fileMipmaps:NO];sceneryTextures.emplace(part.texture,draw.texture);++texturesLoaded;}
            }
            draw.vertices=[device newBufferWithBytes:sceneryData.data() length:sceneryData.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
            draw.indices=[device newBufferWithBytes:part.indices.data() length:part.indices.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
            bf::demand(draw.vertices&&draw.indices,"Cannot allocate moving scenery geometry");
            moving.parts.push_back(p);moving.batches.push_back(draw);objectTriangles+=draw.count/3;
        }
        moving.revision=instance.poseRevision;movingScenery.push_back(std::move(moving));
    }
    std::cout<<"Animated scenery components="<<sceneAnimation->componentCount()<<" moving meshes="<<movingScenery.size()<<'\n';
    std::cout<<"Static triangles="<<objectTriangles<<" loaded textures="<<texturesLoaded<<"\n";
#if TARGET_OS_IPHONE
    std::cout<<"[textures] "<<worldTextureCount<<" world textures, "<<(textureBytes>>20)<<" MB with sky and water, limit "
        <<(textureLimit?std::to_string(textureLimit):std::string("none"))<<", compressed "<<(compressedTextures?"yes":"no")
        <<", safety steps "<<(textureBudget?textureBudget->steps():0);
    if(textureBudget&&textureBudget->steps())std::cout<<" (now "<<textureBudget->limit()<<")";
    std::cout<<std::endl;
#endif
    extent=t.worldSize; sea=t.waterLevel; yaw=bf::mapOverviewYaw; pitch=0.95f; distance=extent*1.1f;
    if(!t.landscape){
    std::vector<Vertex> verts; std::vector<uint32_t> inds;
    // PatchTerrain wraps source samples and draws translated cells outside the map.
    // The edge vertex repeats sample zero; it is not a new authored sample.
    if(t.side==8192){
#include "viewer_large_terrain.inc"
    }else{
    verts.reserve(size_t(t.side+1)*(t.side+1));
    inds.reserve(size_t(t.side)*t.side*6);
    float step=extent/t.side;
    auto height=[&](int x,int z) {return t.renderHeight(x,z);};
    for (uint32_t z=0;z<=t.side;++z) for (uint32_t x=0;x<=t.side;++x) {
        float h=height(x,z);
        float3 normal=normalize(float3{height(int(x)-1,z)-height(int(x)+1,z),2*step,height(x,int(z)-1)-height(x,int(z)+1)});
        float light=0.40f+0.60f*std::max(0.0f,dot(normal,normalize(float3{-0.5f,1,0.4f})));
        verts.push_back({{x*step-extent/2,h,z*step-extent/2,1},{normal.x,normal.y,normal.z,light},{float(x)/t.side,float(z)/t.side,1,t.worldSize/16},{0,0,0,0}});
    }
    // PatchTerrain::getVisibleCells maps height samples to 16x16 cells
    // (0x8570ec..0x857158). Keep the exact uploaded vertices at shared edges.
    constexpr uint32_t cellSide=16,blockSide=64;
    for(uint32_t bz=0;bz<t.side;bz+=blockSide)for(uint32_t bx=0;bx<t.side;bx+=blockSide){
        const auto firstCell=terrainCells.size();
        const auto blockStart=verts[size_t(bz)*(t.side+1)+bx].position.xyz;
        bf::GeometryBounds blockBounds{blockStart,blockStart};
        const auto blockEndZ=std::min(bz+blockSide,t.side),blockEndX=std::min(bx+blockSide,t.side);
        for(uint32_t row=bz;row<blockEndZ;row+=cellSide)for(uint32_t col=bx;col<blockEndX;col+=cellSide){
            const auto rowEnd=std::min(row+cellSide,t.side),colEnd=std::min(col+cellSide,t.side);
            const auto start=verts[size_t(row)*(t.side+1)+col].position.xyz;
            bf::GeometryBounds box{start,start};
            const auto first=inds.size();
            for(uint32_t z=row;z<=rowEnd;++z)for(uint32_t x=col;x<=colEnd;++x){
                const uint32_t a=z*(t.side+1)+x;
                const auto pos=verts[a].position.xyz;
                box.minimum=simd_min(box.minimum,pos);box.maximum=simd_max(box.maximum,pos);
                if(x==colEnd||z==rowEnd)continue;
                const uint32_t b=a+1,c=a+t.side+1,d=c+1;
                if((x+z)%2==0)inds.insert(inds.end(),{a,c,d,a,d,b});
                else inds.insert(inds.end(),{a,c,b,b,c,d});
            }
            terrainCells.push_back({box,first,inds.size()-first});
            blockBounds.minimum=simd_min(blockBounds.minimum,box.minimum);
            blockBounds.maximum=simd_max(blockBounds.maximum,box.maximum);
        }
        terrainBlocks.push_back({blockBounds,firstCell,terrainCells.size()});
    }
    }
    indexCount=inds.size();
    vertices=[device newBufferWithBytes:verts.data() length:verts.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
    indices=[device newBufferWithBytes:inds.data() length:inds.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
    }
    // Reuse each original color/mask cell while placing water cells around
    // the camera, including beyond the terrain. No expanding CPU mesh.
    auto uploadWaterCells=[&](const bf::WaterSurface& surface,std::vector<id<MTLBuffer>>& buffers){
        for(const auto& cell:surface.cells) {
            std::vector<Vertex> data;data.reserve(cell.vertices.size());
            for(const auto& v:cell.vertices)data.push_back({{v.position.x,v.position.y,v.position.z,1},v.color,{v.uv.x,v.uv.y,v.shoreDistance,v.depth},{0,0,0,0}});
            buffers.push_back(data.empty()?nil:[device newBufferWithBytes:data.data() length:data.size()*sizeof(Vertex) options:MTLResourceStorageModeShared]);
        }
    };
    uploadWaterCells(waterSurface,waterCells);uploadWaterCells(belowWaterSurface,belowWaterCells);
    auto indicesForWater=[&](uint32_t n){
        std::vector<uint32_t> data;data.reserve(n*n*6);
        for(uint32_t z=0;z<n;++z)for(uint32_t x=0;x<n;++x){
            uint32_t a=z*(n+1)+x,b=a+1,c=a+n+1,d=c+1;data.insert(data.end(),{d,b,c,c,b,a});
        }
        return [device newBufferWithBytes:data.data() length:data.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
    };
    waterIndices=indicesForWater(16);if(surfaceState.z>0||enhancedWater)shoreIndices=indicesForWater(64);
    if (!queue || (!t.landscape && (!vertices || !indices)) || !waterIndices || !depthState) throw std::runtime_error("Metal resource allocation failed");
    size_t triangleCount=indexCount/3;
    for(const auto& part:landscapeBatches)triangleCount+=part.count/3;
    std::cout << t.name << ": " << t.side << "x" << t.side << " terrain, " << triangleCount << " triangles, GPU=" << device.name.UTF8String << '\n';
#if TARGET_OS_IPHONE
    [self buildWaterReflections:t];
#endif
    previous=std::chrono::steady_clock::now();
    focused=true;
    return self;
}
#include "viewer_ce_collectibles.inc"
#include "viewer_ctf.inc"
- (void)configureWorldLifecycle {
    if(walker)walker->reset(scene);
    if(sceneAnimation->hasStationTrigger()){
        constexpr uint64_t trainSoundOwner=(uint64_t(4)<<60)+5;
        auto* soldier=physicsPreview.get();
        soldier->observeSceneryContact([animation=sceneAnimation.get(),soldier](uint64_t object){
            animation->playerTouched(object,reinterpret_cast<uintptr_t>(&soldier->state().object));
        });
        sceneAnimation->carryTrainRider=[soldier](uintptr_t rider,bf::V3 delta){
            if(soldier->dead()||soldier->seated()||rider!=reinterpret_cast<uintptr_t>(&soldier->state().object))return;
            auto pose=soldier->state().object.worldTransform();pose.columns[3].xyz+=delta;
            soldier->relocateLiving(pose);
        };
        sceneAnimation->trainSound=[owner=(__bridge void*)self](const std::string& sound,bf::V3 position,bool stop){
            Renderer* r=(__bridge Renderer*)owner;if(!r->vehicleAudio)return;
            bf::GameplaySoundEvent e;e.owner=trainSoundOwner;e.performance=sound;e.position=position;e.stop=stop;
            r->vehicleAudio->sound(e);
        };
        sceneAnimation->moveTrainSounds=[owner=(__bridge void*)self](bf::V3 position){
            Renderer* r=(__bridge Renderer*)owner;if(r->vehicleAudio)r->vehicleAudio->moveSounds(trainSoundOwner,position);
        };
    }
    if(modExtensions&&modExtensions->handles("vehicleStep"))
        jeepWorld->setRootStepExtension([runtime=modExtensions.get()](size_t instance,bf::VehicleDynamics& vehicle,float dt){
            bf::applyModBodyStep(*runtime,instance,vehicle,dt);
        });
#include "client_extension_flight_controls.inc"
    // A restarted world may reuse the old SoldierPreview address and life0.
    // Explicitly invalidate presentation owners rather than infer a new life
    // from allocator identity; original models are new objects on restartMap.
    soldierBody=SoldierBodyDraw{};handheldSoldier=nullptr;handheldKit.clear();
    vehicleCrewHud={};damageHudNumbers=damageHudProfile.numericDefaults();
    nameTags=bf::PlayerNameTags{};nameTagElapsed=0;nameTagDrawCount=0;
    ingameChat.cancel();
    submarineHud={};submarineHudNumbers=submarineHudProfile.numericDefaults();
    for(const auto& entry:submarineBeforeMapProfile.numericDefaults())submarineHudNumbers.insert(entry);
    for(auto& [team,draw]:soldierModels){(void)team;draw.soldier=nullptr;draw.active=false;draw.visualFrame=~uint64_t(0);}
    for(auto& [team,draw]:canopyModels){(void)team;draw.soldier=nullptr;draw.active=false;draw.visualFrame=~uint64_t(0);}
    for(auto& [key,track]:vehicleTracks){const auto& model=jeepWorld->modelDefinition(key.first);
        track.animation=std::make_unique<bf::VehicleTrackMesh>(*modelAssets,model,key.second,vehicleModels.meshes.at(model.nodes.at(key.second).mesh));}
    conquestFeedback={};conquestHudNumbers=conquestHudProfile.numericDefaults();conquestFlags.clear();
    conquestMessages.clear();gameplayMap.radio={};scoutMapState={};scoutMapIcons.clear();radarMapState={};radarMapFrame={};debriefingNumbers=debriefingProfile.numericDefaults();
    scoreboardHeld=committedMapFullscreen=scoreHudFullscreen=false;scoreboardOffset={};
    const auto& local=jeepWorld->playerState();
    if(auto* record=personalScores.player(local.id)){record->team=local.team;record->name=localPlayerName;}
    else personalScores.addPlayer(local.id,localPlayerName,local.team,std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
    personalScores.resetRound();
    jeepWorld->playerDamageFeedback=[owner=(__bridge void*)self](int victim,const bf::DamageHudEvent& event){
        Renderer* r=(__bridge Renderer*)owner;
        if(victim==r->jeepWorld->playerState().id)bf::bindDamageHudEvent(r->damageHudNumbers,event);
    };
    jeepWorld->playerHitIndication=[owner=(__bridge void*)self](int shooter){
        auto* r=(__bridge Renderer*)owner;
        if(r->crosshair.hitIndication&&shooter==r->jeepWorld->playerState().id)r->jeepWorld->localHitIndicationTime=1.f;
    };
    jeepWorld->playerScored=[owner=(__bridge void*)self](int id,int team,unsigned event){auto* r=(__bridge Renderer*)owner;
        if(auto* record=r->personalScores.player(id))record->team=team;
        const auto* game=r->jeepWorld->conquestState();
        if(r->personalScores.event(id,bf::PlayerScoreEvent(event),game&&!game->playing()?2:1)&&event==unsigned(bf::PlayerScoreEvent::Death))
            r->conquestMessages.death(r->personalScores.player(id)->name,r->lexicon,id==r->jeepWorld->playerState().id);
    };
    jeepWorld->playerKilled=[owner=(__bridge void*)self](int attacker,int victim,bool friendly,const std::string& weapon){
        auto* r=(__bridge Renderer*)owner;
        const auto* killer=r->personalScores.player(attacker);const auto* dead=r->personalScores.player(victim);
        if(killer&&dead&&r->jeepWorld->conquestState()&&r->jeepWorld->conquestState()->playing())
            r->conquestMessages.kill(killer->name,dead->name,killer->team,friendly,weapon,r->lexicon,victim==r->jeepWorld->playerState().id);
    };
    pendingRoundAction=bf::ConquestRoundAction::None;restartsSameMap=false;artilleryNumbers=artilleryProfile.numericDefaults();artilleryFovSaved=false;
    if(vehicleAudio)vehicleAudio->initializeFlags();
    jeepWorld->scoutCameraPlaced=[owner=(__bridge void*)self]{auto* r=(__bridge Renderer*)owner;
        const int team=r->jeepWorld->playerState().team;
        r->conquestMessages.gameInfo(bf::menuUTF8(r->lexicon.at("PLAYER_CALLED_FOR_ARTILLERY")),team);
        if(auto command=r->radioControls.sendRadioMessage(59))[r deliverRadioMessage:command->message];
    };
    jeepWorld->artilleryAimRecorded=[owner=(__bridge void*)self]{auto* r=(__bridge Renderer*)owner;bf::rememberArtilleryDirectionHud(r->artilleryNumbers);};
    jeepWorld->artilleryScopeChanged=[owner=(__bridge void*)self](bool enabled){auto* r=(__bridge Renderer*)owner;
        if(enabled&&!r->artilleryFovSaved){r->artillerySavedFov=r->vehicleViewSettings.fieldOfView;r->artilleryFovSaved=true;}
        else if(!enabled&&r->artilleryFovSaved){r->vehicleViewSettings.fieldOfView=r->artillerySavedFov;r->artilleryFovSaved=false;}
    };
    [self configureFlagModels:vehicleModels catalog:conquestCatalog];
    if(frontMatchSettings){
        const auto& match=*frontMatchSettings;auto& settings=conquestCatalog.settings;
        jeepWorld->friendlyFire={match.friendlyFire,match.soldierSplashRatio,match.vehicleSplashRatio};
        settings.maxPlayers=int(match.players);settings.ticketRatio=match.ticketRatio;
        settings.ticketLossPerDeath=uint32_t(match.ticketLossPerDeath);settings.timeLimitSeconds=match.timeLimit;
    }else if(rosterMode&&wakeBotCount>=unsigned(conquestCatalog.settings.maxPlayers)){
        auto& settings=conquestCatalog.settings;settings.maxPlayers=64;
        // Wake's 300-ticket playtest override is the final ticket count.
        // Retail multiplies authored tickets and bleed by capacity/16.
        if(bf::canonical(terrain.name)=="wake")settings.authoredTickets={0,75,75};
    }
    jeepWorld->configureVehicleSpawners(conquestCatalog.settings.maxPlayers,1);
    jeepWorld->conquestSpawnerChanged=[owner=(__bridge void*)self](int group,int team,bool active){
        auto* r=(__bridge Renderer*)owner;r->jeepWorld->setVehicleSpawnerGroup(group,team,active);
    };
    jeepWorld->conquestControlChanged=[owner=(__bridge void*)self](const bf::ConquestControlPointDefinition& point,const bf::ConquestControlEvent& event){
        auto* r=(__bridge Renderer*)owner;
        if(r->wakeRoster)r->wakeRoster->applyControlEvent(event);
        [r presentCapture:point event:event];
    };
    const bool hosted=frontMatchSettings&&(frontMatchSettings->cooperative||!frontMatchSettings->versusAI);
    const std::optional<float> startDelay=hosted&&!spawnCatalog.teamDeployment?
        std::optional<float>(frontMatchSettings->royale?0.f:frontMatchSettings->startDelay):std::nullopt; // Battle Royale waits in the air, not on the ground
    jeepWorld->configureConquest(conquestCatalog,hosted,startDelay);
    [self configureCollectibles];
    [self configureCaptureTheFlag];
    [self updateConquestFlags:0];
    jeepWorld->vehicleSpawned=[owner=(__bridge void*)self](size_t model){
        auto* r=(__bridge Renderer*)owner;[r registerVehiclePresentation:model];
    };
}
- (bf::ConquestFeedbackContext)conquestFeedbackContext {
    bf::ConquestFeedbackContext context;context.localPlayer=bool(jeepWorld);context.audioEnabled=bool(vehicleAudio);
    if(jeepWorld){context.localTeam=jeepWorld->playerState().team;
        context.playing=jeepWorld->conquestState()&&jeepWorld->conquestState()->playing();}
    else if(remoteLevel){
        const auto* world=remoteLevel->remoteWorld();
        const auto* local=world?world->localPlayer():nullptr;
        context.localPlayer=local!=nullptr;
        context.localTeam=local?local->team():0;
        context.playing=world&&world->gameStatus()==1;
    }
    return context;
}
- (void)playGameplayPatch:(unsigned)patch {
    if(!vehicleAudio)return;
    bf::GameplaySoundEvent event;event.owner=(uint64_t(4)<<60)+1;
    auto team=jeepWorld?teamOutsidePerformances.find(jeepWorld->playerState().team):teamOutsidePerformances.end();
    event.performance=team==teamOutsidePerformances.end()?outsideSoundPerformance:team->second;
    event.patches={patch};event.attachToListener=true;vehicleAudio->sound(event);
}
- (void)presentCapture:(const bf::ConquestControlPointDefinition&)point event:(const bf::ConquestControlEvent&)event {
    const auto context=[self conquestFeedbackContext];
    conquestMessages.capture(point,event,context.playing,lexicon);
    if(auto patch=bf::conquestCaptureSound(event,context))[self playGameplayPatch:*patch];
}
- (void)presentChatText:(const std::string&)text team:(int)team {
    // outputChatMessage calls playSoundRadioCrackle before it appends text.
    if(eagleHud)eagleChatUntil=(demoReader?demoSeconds:CACurrentMediaTime())+3;
    else [self playGameplayPatch:5];
    conquestMessages.radio(text,team);
}
- (void)sendConquestFeedback:(const bf::ConquestFeedbackOutput&)output {
    if(!vehicleAudio)return;
    for(unsigned patch:output.gameplayPatches)[self playGameplayPatch:patch];
    if(output.heartbeat!=bf::ConquestFeedbackOutput::Heartbeat::Unchanged){
        bf::GameplaySoundEvent event;event.owner=(uint64_t(4)<<60)+2;
        event.performance="bf1942/game/heartbeats.ssc";event.attachToListener=true;
        event.stop=output.heartbeat==bf::ConquestFeedbackOutput::Heartbeat::Stop;
        event.controls.engine=output.heartbeatPitch;event.controls.external1=output.heartbeatVolume;
        vehicleAudio->sound(event);
        if(!event.stop)vehicleAudio->soundModifiers(event.owner,output.heartbeatPitch,output.heartbeatVolume);
    }
}
- (void)configureFlagModels:(const bf::VehicleModels&)models catalog:(const bf::ConquestCatalog&)catalog {
    conquestFlags.clear();
    for(const auto& point:catalog.points){
        ConquestFlagDraw draw;draw.model=std::make_unique<bf::ConquestFlagModel>(*modelAssets,models,point.name,landAnimations.definitions);
        conquestFlags.push_back(std::move(draw));
    }
}
- (void)updateConquestFlags:(float)seconds {
    const auto* game=infantryEncounter?infantryEncounter->objectiveGame():nullptr;
    if(!game&&jeepWorld)game=jeepWorld->conquestState();
    if(!game)return;
    const auto& points=game->points();
    for(size_t n=0;n<conquestFlags.size()+ctfDraws.size();++n){
        const bool ctf=n>=conquestFlags.size();
        const auto partIndex=ctf?n-conquestFlags.size():n;
        auto& flag=ctf?ctfDraws.at(partIndex):conquestFlags[n];
        const int team=ctf?localCtf->bases().at(partIndex/2).team:points.at(n).team;
        flag.model->updateVisual(seconds,team,[&]{return physicsPreview->nextAnimationRandom();});
        const auto& meshes=flag.model->draws();
        if(flag.team!=team){
            flag.parts.clear();flag.team=team;
            for(size_t part=0;part<meshes.size();++part){
                const auto key=std::string(infantryEncounter&&infantryEncounter->objectiveGame()?"coop-flag/":"conquest-flag/")+std::to_string(n)+"/"+std::to_string(team)+"/"+std::to_string(part);
                flag.parts.push_back([self soldierBuffers:*meshes[part].mesh name:key]);
            }
        }
        for(size_t part=0;part<meshes.size();++part)if(meshes[part].animated)
            [self updateSoldierBuffers:flag.parts.at(part) mesh:*meshes[part].mesh];
    }
}
- (void)registerVehiclePresentation:(size_t)model {
    const auto& vehicle=jeepWorld->modelDefinition(model);
    const bool initial=model<vehicleModels.vehicles.size();
    if(initial) {
        bf::demand(bool(vehicleModels.vehicles[model].variantTrees),"Initial vehicle presentation already bound");
        mountedSoldierIk.at(model)=bf::MountedSoldierIkBindings(vehicle,weaponCatalog);
        auto clearModel=[&](auto& bindings){
            bindings.erase(bindings.lower_bound({model,0}),bindings.lower_bound({model+1,0}));
        };
        clearModel(mountedCrosshairs);clearModel(vehicleHudDefinitions);clearModel(vehicleTracks);
    }else{
        bf::demand(model==mountedSoldierIk.size(),"Vehicle presentation registration order changed");
        mountedSoldierIk.emplace_back(vehicle,weaponCatalog);
    }
    for(size_t node=0;node<vehicle.nodes.size();++node) {
        const auto& source=vehicle.nodes[node];
        if(source.type=="playercontrolobject"){
            mountedCrosshairs[{model,node}]=bf::MountedCrosshairDefinition::fromProperties(source.properties);
            vehicleHudDefinitions[{model,node}]=bf::VehicleHudDefinition::fromProperties(source.properties);
        }
        if(source.animatedSkin.empty()||source.animationBoneNodes.empty()||source.mesh.empty())continue;
        TrackDraw track;track.animation=std::make_unique<bf::VehicleTrackMesh>(*modelAssets,vehicle,node,vehicleModels.meshes.at(source.mesh));
        track.batches=vehicleBatches.at(source.mesh);
            for(auto& batch:track.batches){batch.originalTransparentLighting=false;batch.directionalLighting=false;}
        for(size_t part=0;part<track.animation->mesh.parts.size();++part) {
            const auto& geometry=track.animation->mesh.parts[part];if(geometry.indices.empty())continue;
            const auto& batch=track.batches.at(track.parts.size());const auto* begin=static_cast<const Vertex*>([batch.vertices contents]);
            track.parts.push_back(part);track.vertices.emplace_back(begin,begin+geometry.vertices.size());
        }
        vehicleTracks.emplace(std::make_pair(model,node),std::move(track));
    }
    if(auto icon=bf::originalVehicleMinimapIcon(vehicle.nodes.front());!icon.empty()) {
        auto path=bf::SpawnMenuProfile::textureAsset(*modelAssets,icon,terrain.prefix);vehicleMapIcons[model]=path;
        if(!menuTextures.count(path))menuTextures[path]=menuTextures.at(icon);
    }
    if(vehicleAudio)for(const auto& issue:vehicleAudio->addVehicle(*modelAssets,vehicle,model)){
        std::cerr<<"Vehicle respawn audio: "<<issue<<'\n';audioProblem+=issue+"; ";
    }
    if(!initial){[self configureWorldSoundsFrom:model];[self configureWorldParticlesFrom:model];}
}
- (void)playVehicleContact:(const bf::ObjectContact&)contact {
    if(!vehicleAudio)return;
    auto controls=bf::collisionEffectControls(contact.velocity,contact.normal);
    auto world=bf::collisionEffectTransform(contact.worldPoint,contact.normal);
    for(const auto& sound:effectSounds.collision(contact.secondMaterial,contact.firstMaterial,controls.speed)){
        auto pose=bf::originalMatrixMultiply(sound.relative,world);bf::GameplaySoundEvent event;
        event.owner=(uint64_t(2)<<60)|++collisionSoundOwner;event.performance=sound.performance;event.position=pose.columns[3].xyz;
        event.pose=pose;event.controls=controls;vehicleAudio->sound(event);
    }
}
- (void)configureWorldSounds {[self configureWorldSoundsFrom:0];}
- (void)configureWorldSoundsFrom:(size_t)first {
    if(!jeepWorld||!vehicleAudio)return;
    jeepWorld->eagleHullSound=[renderer=(__bridge void*)self](size_t model,unsigned slot,bf::V3 position){
        auto* r=(__bridge Renderer*)renderer;
        if(r->vehicleAudio)r->vehicleAudio->eagleHullSound(model,slot,position);
    };
    jeepWorld->enginesUpdated=[renderer=(__bridge void*)self]{
        auto* r=(__bridge Renderer*)renderer;if(!r->vehicleAudio)return;
        try{
            r->vehicleAudio->sampleEngines(*r->jeepWorld);
            if(r->royale)r->vehicleAudio->sampleCarrier(r->royale->plane(1),r->royale->planeVelocity());
        }
        catch(const std::exception& e){r->audioProblem=e.what();r->vehicleAudio.reset();}
    };
    jeepWorld->projectileEnginesUpdated=[renderer=(__bridge void*)self]{
        auto* r=(__bridge Renderer*)renderer;if(!r->vehicleAudio)return;
        try{r->vehicleAudio->sampleProjectileEngines(*r->jeepWorld);}
        catch(const std::exception& e){r->audioProblem=e.what();r->vehicleAudio.reset();}
    };
    jeepWorld->obstacleSound=[renderer=(__bridge void*)self](uint64_t id,bf::M4 world){
        auto* r=(__bridge Renderer*)renderer;if(!r->vehicleAudio)return;size_t n=0;
        for(const auto& sound:r->effectSounds.effect("e_barbwire")){
            auto pose=bf::originalMatrixMultiply(sound.relative,world);bf::GameplaySoundEvent event;
            event.owner=(uint64_t(1)<<60)|(id<<8)|++n;event.performance=sound.performance;event.position=pose.columns[3].xyz;event.pose=pose;r->vehicleAudio->sound(event);
        }
    };
    for(size_t model=first;model<jeepWorld->modelCount();++model){auto* body=&jeepWorld->dynamics(model);
        body->collisionSound=[renderer=(__bridge void*)self](const bf::ObjectContact& contact){
            [(__bridge Renderer*)renderer playVehicleContact:contact];
        };
        for(auto& entry:body->armor){const auto index=entry.first;auto& armor=entry.second;
            armor.updateEffects=[renderer=(__bridge void*)self,body,index,model,priorEffect=bf::ArmorSoundSelection{},initialized=false,committed=false]() mutable {
                auto* r=(__bridge Renderer*)renderer;if(!r->vehicleAudio)return;
                auto& armor=body->armor.at(index);auto world=body->graph.nodes[index]->object.worldTransform();
                auto owner=[&](size_t n){return uint64_t((model+1)<<40)|uint64_t((index+1)<<20)|uint64_t(n+1);};
                auto send=[&](const bf::EffectSoundPlacement& sound,size_t n,bool stop){
                    auto pose=bf::originalMatrixMultiply(sound.relative,world);bf::GameplaySoundEvent event;
                    event.owner=owner(n);event.performance=sound.performance;event.position=pose.columns[3].xyz;event.pose=pose;event.stop=stop;r->vehicleAudio->sound(event);
                };
                if(!committed){
                    auto selected=r->effectSounds.select(body->graph.model.nodes[index],armor.hitpoints,armor.lastHitMaterial,armor.collisionWithWater);
                    if(!initialized||selected.key!=priorEffect.key){
                        for(size_t n=0;n<priorEffect.sounds.size();++n)send(priorEffect.sounds[n],n,true);
                        priorEffect=std::move(selected);initialized=true;
                        for(size_t n=0;n<priorEffect.sounds.size();++n)send(priorEffect.sounds[n],n,false);
                    }
                    committed=armor.destroyed;
                }
                for(size_t n=0;n<priorEffect.sounds.size();++n)r->vehicleAudio->moveSounds(owner(n),bf::originalMatrixMultiply(priorEffect.sounds[n].relative,world));
            };
        }
    }
}
- (void)configureSoldierSounds {
    if(jeepWorld){soldierVisualTeam=jeepWorld->playerState().team;
        if(auto found=teamSoldierSounds.find(soldierVisualTeam);found!=teamSoldierSounds.end())soldierSounds=found->second;}
    [self configureSoldierModels];
    ++soldierSoundOwner;auto owner=soldierSoundOwner;
    if(!physicsPreview)return;
    if(modelAssets&&modelAssets->contains("animations/ce/player.bin"))
        physicsPreview->configureEaglePlayer([renderer=(__bridge void*)self,owner](bool fatal){
            auto* r=(__bridge Renderer*)renderer;
            if(!r->vehicleAudio)return;
            const auto random=r->soundRandom.next()&32767;
            unsigned n=fatal?(random*3u)>>15:random%3u;
            bf::GameplaySoundEvent event;
            event.owner=owner;event.position=r->physicsPreview->state().object.worldPosition();
            event.performance="objects/ce/player/"+std::string(fatal?"grdies":"grhit")+std::to_string(n+1)+".ssc";
            r->vehicleAudio->sound(event);
        });
    if(!vehicleAudio)return;
    physicsPreview->observeObstacle([renderer=(__bridge void*)self](uint64_t id,bf::M4 world){
        auto* r=(__bridge Renderer*)renderer;if(!r->vehicleAudio)return;size_t n=0;
        for(const auto& sound:r->effectSounds.effect("e_barbwire")){
            auto pose=bf::originalMatrixMultiply(sound.relative,world);bf::GameplaySoundEvent event;
            event.owner=(uint64_t(1)<<60)|(id<<8)|++n;event.performance=sound.performance;event.position=pose.columns[3].xyz;event.pose=pose;r->vehicleAudio->sound(event);
        }
    });
    physicsPreview->configureSounds(soldierSounds,[renderer=(__bridge void*)self,owner](const bf::SoldierSoundSelection& selection){
        auto* r=(__bridge Renderer*)renderer;if(!r->vehicleAudio||!r->physicsPreview)return;
        if(r->hasEagleMovementSounds&&selection.trigger==17)return;
        if(r->hasEagleFootsteps&&(selection.trigger==1||selection.trigger==2||selection.trigger==3||selection.trigger==5))return;
        bf::GameplaySoundEvent event;event.owner=owner;event.performance=selection.performance;
        event.position=r->physicsPreview->state().object.worldPosition();event.patches=selection.patches;
        if(selection.stopFalling){auto stop=event;stop.performance=r->soldierSounds.performances[16];stop.patches.clear();stop.stop=true;r->vehicleAudio->sound(stop);}
        r->vehicleAudio->sound(event);
    });
}
- (void)configureRetainedSoldiers {
    jeepWorld->soldierRetained=[owner=(__bridge void*)self](bf::SoldierPreview& corpse){
        auto* r=(__bridge Renderer*)owner;
        auto draw=std::make_unique<RetainedSoldierDraw>();draw->soldier=&corpse;
        draw->team=r->jeepWorld->playerState().team;draw->retainedAt=r->eagleSoldierDeathFrame.value_or(r->jeepWorld->frames());
        draw->parts=std::move(r->soldierBody.parts);draw->face=std::move(r->soldierBody.face);
        draw->renderEnabled=r->soldierBody.renderEnabled;
        draw->visual=std::make_unique<bf::RetainedSoldierVisual>(corpse,std::move(r->soldierBody.model),nullptr,
            std::array<uint64_t,3>{r->soldierBody.resetSerial,r->soldierBody.seatSerial,r->soldierBody.ikClearSerial});
        // Sound clocks belong to the retained object; only replace its sink.
        const auto soundOwner=r->soldierSoundOwner;const auto falling=r->soldierSounds.performances[16];
        corpse.rebindSoundSink([owner,actor=&corpse,soundOwner,falling](const bf::SoldierSoundSelection& selection){
            auto* renderer=(__bridge Renderer*)owner;if(!renderer->vehicleAudio)return;
            bf::GameplaySoundEvent event;event.owner=soundOwner;event.performance=selection.performance;
            event.position=actor->state().object.worldPosition();event.patches=selection.patches;
            if(selection.stopFalling){auto stop=event;stop.performance=falling;stop.patches.clear();stop.stop=true;renderer->vehicleAudio->sound(stop);}
            renderer->vehicleAudio->sound(event);
        });
        r->soldierBody={};r->retainedSoldierDraws.push_back(std::move(draw));
    };
    jeepWorld->soldierRemoved=[owner=(__bridge void*)self](bf::SoldierPreview& corpse){
        auto* r=(__bridge Renderer*)owner;
        auto& draws=r->retainedSoldierDraws;
        draws.erase(std::remove_if(draws.begin(),draws.end(),[&](const auto& draw){return draw->soldier==&corpse;}),draws.end());
    };
}
- (void)updateRetainedSoldiers:(float)seconds {
    for(auto& draw:retainedSoldierDraws) {
        if(draw->soldier->removed())continue;
        draw->soldier->visualUpdate(seconds);
        for(size_t p=0;p<draw->parts.size();++p)
            [self updateSoldierBuffers:draw->parts[p] mesh:draw->visual->model->parts[p].geometry.mesh];
        if(draw->visual->model->face)
            [self updateSoldierBuffers:draw->face mesh:draw->visual->model->face->geometry.mesh];
    }
}
- (void)configureWorldParticles {
    if(particles&&jeepWorld)jeepWorld->configureParticleObjects(*particles);
    [self configureWorldParticlesFrom:0];
}
- (void)configureWorldParticlesFrom:(size_t)first {
    if(!jeepWorld||!particles)return;
    particles->setAngularVelocityProvider([renderer=(__bridge void*)self](uint64_t owner){
        auto* r=(__bridge Renderer*)renderer;if(!r->jeepWorld)return bf::V3{0,0,0};
        if(auto muzzle=r->muzzleParticleParents.find(owner);muzzle!=r->muzzleParticleParents.end()) {
            const auto& parent=muzzle->second;
            if(parent.kind==bf::WeaponEffectParent::Kind::Vehicle)return r->jeepWorld->dynamics(parent.model).body.angular.velocity;
        }
        if(auto attached=r->attachedParticleOwners.find(owner);attached!=r->attachedParticleOwners.end())
            return r->jeepWorld->dynamics(attached->second.model).body.angular.velocity;
        if(auto engine=r->engineParticleOwners.find(owner);engine!=r->engineParticleOwners.end())
            return r->jeepWorld->dynamics(engine->second.model).body.angular.velocity;
        if(auto armor=r->particleOwners.find(owner);armor!=r->particleOwners.end())
            return r->jeepWorld->dynamics(armor->second.first).body.angular.velocity;
        return bf::V3{0,0,0};
    });
    particles->setVelocityProvider([renderer=(__bridge void*)self](uint64_t owner,bf::V3 point){
        auto* r=(__bridge Renderer*)renderer;
        if(auto muzzle=r->muzzleParticleParents.find(owner);muzzle!=r->muzzleParticleParents.end()) {
            const auto& parent=muzzle->second;
            if(parent.kind==bf::WeaponEffectParent::Kind::Vehicle&&r->jeepWorld){
                const auto& body=r->jeepWorld->dynamics(parent.model);
                return bf::rootTangentSpeed(point,body.graph.nodes.front()->object.worldPosition(),body.body.linear.velocity,body.body.angular.velocity);
            }
            // The current soldier physical ancestor has linear motion only.
            // Query it at emission time, just as mounted emitters query theirs.
            if(parent.kind==bf::WeaponEffectParent::Kind::Soldier&&r->physicsPreview)
                return r->physicsPreview->state().physics.velocity;
        }
        if(auto weapon=r->weaponParticleVelocities.find(owner);weapon!=r->weaponParticleVelocities.end())return weapon->second;
        if(auto attached=r->attachedParticleOwners.find(owner);attached!=r->attachedParticleOwners.end()&&r->jeepWorld){
            const auto& body=r->jeepWorld->dynamics(attached->second.model);
            return bf::rootTangentSpeed(point,body.graph.nodes.front()->object.worldPosition(),body.body.linear.velocity,body.body.angular.velocity);
        }
        if(auto engine=r->engineParticleOwners.find(owner);engine!=r->engineParticleOwners.end()&&r->jeepWorld){
            const auto& body=r->jeepWorld->dynamics(engine->second.model);
            return bf::rootTangentSpeed(point,body.graph.nodes.front()->object.worldPosition(),body.body.linear.velocity,body.body.angular.velocity);
        }
        const auto found=r->particleOwners.find(owner);
        if(found==r->particleOwners.end()||!r->jeepWorld)return bf::V3{0,0,0};
        auto& body=r->jeepWorld->dynamics(found->second.first);
        return bf::rootTangentSpeed(point,body.graph.nodes.front()->object.worldPosition(),body.body.linear.velocity,body.body.angular.velocity);
    });
    jeepWorld->effectsUpdated=[renderer=(__bridge void*)self](float dt){
        auto* r=(__bridge Renderer*)renderer;if(!r->particles)return;
        try {
            for(auto i=r->attachedParticleOwners.begin();i!=r->attachedParticleOwners.end();) {
                const auto& parent=i->second;auto& body=r->jeepWorld->dynamics(parent.model);
                if(body.removed()){r->particles->stop(i->first);i=r->attachedParticleOwners.erase(i);continue;}
                r->particles->move(i->first,bf::originalMatrixMultiply(parent.relative,body.graph.nodes.at(parent.node)->object.worldTransform()),body.body.linear.velocity);
                ++i;
            }
            for(auto i=r->engineParticleOwners.begin();i!=r->engineParticleOwners.end();) {
                const auto& parent=i->second;auto& body=r->jeepWorld->dynamics(parent.model);
                if(body.removed()){r->particles->stop(i->first);i=r->engineParticleOwners.erase(i);continue;}
                const auto& definition=body.graph.model.engineRender.at(parent.visual);
                const auto poses=bf::vehicleEngineLevelWorld(definition,body.engineVisuals.engines.at(parent.visual),parent.level,
                    body.graph.nodes.at(definition.lodNode)->object.worldTransform());
                r->particles->move(i->first,poses.at(parent.node),body.body.linear.velocity);++i;
            }
            for(auto i=r->particleOwners.begin();i!=r->particleOwners.end();) {
                auto& body=r->jeepWorld->dynamics(i->second.first);
                if(body.armor.at(i->second.second).removed){r->particles->stop(i->first);i=r->particleOwners.erase(i);}else ++i;
            }
            // The existing world uses this recovered WorldPhysics gravity;
            // emitter inheritance consumes it, particle gravity is separate.
            float gravity=-14.729999542236328f;bf::V3 wind={0,0,0};
            if(!r->vehicleModels.vehicles.empty()){const auto& p=r->jeepWorld->dynamics(0).parameters;gravity=p.gravity;wind=p.wind;}
            if(r->hasAircraftWash){
                r->aircraftWash.advance(dt);
                for(size_t i=0;i<r->jeepWorld->modelCount();++i){
                    auto* body=dynamic_cast<bf::PassiveVehiclePhysics*>(&r->jeepWorld->dynamics(i));
                    if(!body||!body->aircraft()||body->removed()||body->destroyed())continue;
                    const auto& pose=body->graph.nodes.front()->object.worldTransform();
                    if(simd_distance_squared(pose.columns[3].xyz,r->objectManagerCameraPosition)>400.f*400.f)continue;
                    const auto& name=body->graph.model.name;
                    auto [profile,added]=r->washProfiles.try_emplace(name);
                    if(added){
                        bf::ModExtensionEvent event;event.strings["root"]=name;
                        for(const auto& cmd:r->modExtensions->dispatch("aircraftWash",event)){
                            auto op=cmd.strings.find("op");if(op==cmd.strings.end()||op->second!="surfaceWash")continue;
                            auto meters=[&](const char* k){auto v=cmd.numbers.find(k);
                                return v==cmd.numbers.end()?0.f:float(std::clamp(v->second,0.,64.));};
                            profile->second={meters("ceiling"),meters("radius"),meters("aft")};
                        }
                    }
                    if(profile->second.ceiling>0)r->aircraftWash.emit(i,profile->second,pose,body->body.linear.velocity,
                        std::abs(body->aircraftRPM()),dt,r->terrain);
                }
            }
            r->particles->update(dt,gravity,wind);
        }catch(const std::exception& e){r->particleProblem=e.what();r->particles.reset();}
    };
    jeepWorld->effectsIntegrated=[renderer=(__bridge void*)self](float dt){
        auto* r=(__bridge Renderer*)renderer;if(!r->particles)return;
        try {
            float gravity=-14.729999542236328f;bf::V3 wind={0,0,0};
            if(!r->vehicleModels.vehicles.empty()){const auto& p=r->jeepWorld->dynamics(0).parameters;gravity=p.gravity;wind=p.wind;}
            r->particles->integrateObjects(dt,gravity,wind);
        }catch(const std::exception& e){r->particleProblem=e.what();r->particles.reset();}
    };
    // Factory-created PCOs/spawner generations use the same retained effects
    // definitions and live component callbacks as the initial placements.
    for(size_t model=first;model<jeepWorld->modelCount();++model) {
        auto* body=&jeepWorld->dynamics(model);
        const auto initialEye=jeepWorld->playerCamera(*physicsPreview).columns[3].xyz;
        for(size_t visual=0;visual<body->graph.model.engineRender.size();++visual) {
            const auto& definition=body->graph.model.engineRender[visual];
            const auto& state=body->engineVisuals.engines.at(visual);
            for(size_t level=0;level<definition.levels.size();++level) {
                const auto poses=bf::vehicleEngineLevelWorld(definition,state,level,body->graph.nodes.at(definition.lodNode)->object.worldTransform());
                for(size_t node=0;node<definition.levels[level].size();++node) {
                    const auto& source=definition.levels[level][node];
                    if(source.type!="effectbundle"||!particleEffects.startsAtCreation(source.name))continue;
                    const auto owner=engineParticleOwnerId(model,visual,level,node);
                    engineParticleOwners[owner]={model,visual,level,node};
                    particles->start(owner,source.name,poses[node],body->body.linear.velocity);
                    particles->initializeRenderVisibility(owner,initialEye);
                }
            }
        }
        for(size_t node=0;node<body->graph.model.nodes.size();++node){
            const auto effects=particleEffects.attached(body->graph.model.nodes[node]);
            for(size_t n=0;n<effects.size();++n){
                const auto& effect=effects[n];
                const uint64_t owner=(uint64_t(2)<<60)|uint64_t((model+1)<<40)|uint64_t((node+1)<<20)|uint64_t(n+1);
                attachedParticleOwners[owner]={model,node,effect.relative};
                if(body->graph.model.nodes[node].type!="spring"||particleEffects.startsAtCreation(effect.effect))
                    particles->start(owner,effect.effect,bf::originalMatrixMultiply(effect.relative,body->graph.nodes[node]->object.worldTransform()),body->body.linear.velocity);
                // Spring::init stops every direct EffectBundle after child init.
                if(body->graph.model.nodes[node].type=="spring")particles->stop(owner);
            }
        }
        body->springEffectTransition=[renderer=(__bridge void*)self,body,model](size_t node,int previousMaterial,int material,bool absent){
            auto* r=(__bridge Renderer*)renderer;if(!r->particles)return;
            const auto effects=r->particleEffects.attached(body->graph.model.nodes.at(node));
            for(size_t n=0;n<effects.size();++n){
                const auto& effect=effects[n];
                const auto message=bf::originalSpringEffectMessage(previousMaterial,material,absent,r->particleEffects.workOnMaterials(effect.effect));
                if(!message)continue;
                const uint64_t owner=(uint64_t(2)<<60)|uint64_t((model+1)<<40)|uint64_t((node+1)<<20)|uint64_t(n+1);
                if(*message)r->particles->start(owner,effect.effect,bf::originalMatrixMultiply(effect.relative,body->graph.nodes.at(node)->object.worldTransform()),body->body.linear.velocity);
                else r->particles->stop(owner);
            }
        };
        for(auto& entry:body->armor) {
            const size_t index=entry.first;auto& armor=entry.second;
            armor.updateEffects=[renderer=(__bridge void*)self,body,index,model,audio=std::move(armor.updateEffects),
                prior=bf::ArmorParticleSelection{},initialized=false,committed=false,
                wreckFire=index==0&&body->graph.model.nodes.front().type=="playercontrolobject"&&!jeepWorld->isGuidedVehicle(model)?modVehiclePresentation.wreckEffect:std::string{},
                burning=false,fireOffset=bf::V3{}]() mutable {
                if(audio)audio();
                auto* r=(__bridge Renderer*)renderer;if(!r->particles)return;
                try {
                const auto& armor=body->armor.at(index);auto world=body->graph.nodes[index]->object.worldTransform();
                auto owner=[&](size_t n){return uint64_t((model+1)<<40)|uint64_t((index+1)<<20)|uint64_t(n+1);};
                if(!wreckFire.empty()){
                    const auto id=owner(0xffffe);
                    if(armor.destroyed){
                        if(!burning)if(auto bounds=body->graph.physicsBounds(index)){
                            fireOffset=(bounds->minimum+bounds->maximum)*.5f;
                            fireOffset.y+=.18f*(bounds->maximum.y-bounds->minimum.y);
                        }
                        auto pose=world;pose.columns[3].xyz=bf::originalTransformPoint(world,fireOffset);
                        if(burning)r->particles->move(id,pose,body->body.linear.velocity);
                        else{
                            r->particleOwners[id]={model,index};
                            r->particles->start(id,wreckFire,pose,body->body.linear.velocity);
                            burning=true;
                        }
                    }else if(burning){r->particles->stop(id);r->particleOwners.erase(id);burning=false;}
                }
                float damage=1.f-armor.hitpoints/armor.maxHitpoints;
                if(!committed) {
                    auto selected=r->particleEffects.select(body->graph.model.nodes[index],armor.hitpoints,armor.lastHitMaterial,armor.collisionWithWater);
                    if(!initialized||selected.key!=prior.key) {
                        for(size_t n=0;n<prior.effects.size();++n){r->particles->stop(owner(n));r->particleOwners.erase(owner(n));}
                        prior=std::move(selected);initialized=true;
                        for(size_t n=0;n<prior.effects.size();++n) {
                            const auto& effect=prior.effects[n];auto pose=bf::originalMatrixMultiply(effect.relative,world);
                            r->particleOwners[owner(n)]={model,index};
                            r->particles->start(owner(n),effect.effect,pose,body->body.linear.velocity,damage);
                        }
                    }
                    committed=armor.destroyed;
                }
                for(size_t n=0;n<prior.effects.size();++n)
                    r->particles->move(owner(n),bf::originalMatrixMultiply(prior.effects[n].relative,world),body->body.linear.velocity,damage);
                }catch(const std::exception& e){r->particleProblem=e.what();r->particles.reset();}
            };
        }
    }
}
- (void)configureWorldWeapons {
    if(jeepWorld)jeepWorld->configureCameraShakes(cameraShakes);
    if(!jeepWorld)return;
    jeepWorld->weaponEvent=[renderer=(__bridge void*)self](const bf::VehicleWeaponEvent& event){
        [(__bridge Renderer*)renderer presentWeaponEvent:event encounter:NO];
    };

    jeepWorld->configureWeapons(weaponCatalog,[renderer=(__bridge void*)self]{return ((__bridge Renderer*)renderer)->soundRandom.next();},
        [renderer=(__bridge void*)self]{return [(__bridge Renderer*)renderer worldSeconds];},&effectRandom,rosterMode?&hostedIdentities:nullptr);
    if(modExtensions&&modExtensions->handles("projectileSpawn")){
        jeepWorld->weaponProjectiles().modProjectileProfile=[runtime=modExtensions.get()](const std::string& projectile){
            return bf::localModProjectileProfile(*runtime,projectile);
        };
    }
    if(modExtensions&&modExtensions->handles("projectileImpact")){
        jeepWorld->weaponProjectiles().modDirectHitFraction=[runtime=modExtensions.get()](const std::string& profile,const bf::VehicleNode& root){
            return bf::localModDirectHitFraction(*runtime,profile,root);
        };
    }
    if(modExtensions&&modExtensions->handles("weaponLock")){
        jeepWorld->weaponProjectiles().modWeaponLockRules=[runtime=modExtensions.get()](const std::string& projectile,bf::ModWeaponStation station){
            return bf::localModWeaponLockRules(*runtime,projectile,station);
        };
    }
    if(modExtensions&&modExtensions->handles("itemDeploy")){
        jeepWorld->itemDeploy=[runtime=modExtensions.get()](const std::string& item,const std::string& projectile)
                ->std::optional<bf::ModItemPlacement>{
            bf::ModExtensionEvent event;
            event.strings={{"item",bf::canonical(item)},{"projectile",bf::canonical(projectile)}};
            for(const auto& command:runtime->dispatch("itemDeploy",event)){
                const auto op=command.strings.find("op"),vehicle=command.strings.find("vehicle");
                const auto x=command.numbers.find("x"),y=command.numbers.find("y"),z=command.numbers.find("z");
                if(op==command.strings.end()||op->second!="placeVehicle"||vehicle==command.strings.end()||
                   vehicle->second.empty()||x==command.numbers.end()||y==command.numbers.end()||z==command.numbers.end())continue;
                bf::V3 offset{float(x->second),float(y->second),float(z->second)};
                const auto depth=command.numbers.find("vehicleCheckDepth"),radius=command.numbers.find("pickupRadius");
                const float checkDepth=depth==command.numbers.end()?0.f:float(depth->second);
                const float pickupRadius=radius==command.numbers.end()?0.f:float(radius->second);
                const auto lift=command.numbers.find("worldHeightOffset");
                const float worldHeightOffset=lift==command.numbers.end()?0.f:float(lift->second);
                if(std::isfinite(worldHeightOffset)&&std::isfinite(simd_length(offset))&&std::isfinite(checkDepth)&&checkDepth>=0&&
                   std::isfinite(pickupRadius)&&pickupRadius>=0)
                    return bf::ModItemPlacement{vehicle->second,offset,checkDepth,pickupRadius,worldHeightOffset,
                        command.strings.count("supportMeshNode")?bf::canonical(command.strings.at("supportMeshNode")):std::string{}};
            }
            return {};
        };
    }
    jeepWorld->configureSoldierInventory(soldierInventoryCatalog,soldierScript);
    bf::demand(bool(physicsPreview),"Local Kit construction requires the actual soldier");
    jeepWorld->bindLocalSoldierObject(*physicsPreview);
    jeepWorld->configureSoldierView(startupWorldFieldOfView);
    equippedKitIndex=kitInteraction.selectedKit;
    if(jeepWorld->playerState().alive)
        jeepWorld->chooseSoldierKit(kitProfile.teams.at(jeepWorld->playerState().team).at(equippedKitIndex).objectTemplate);
    jeepWorld->weaponSound=[renderer=(__bridge void*)self](const bf::GameplaySoundEvent& event){
        auto* r=(__bridge Renderer*)renderer;if(!r->vehicleAudio)return;
        try{r->vehicleAudio->sound(event);}catch(const std::exception& e){r->audioProblem=e.what();r->vehicleAudio.reset();}
    };
}
- (void)startEffectSounds:(WeaponPresentedEffect&)effect at:(const bf::M4&)world controls:(bf::SoundControls)controls {
    if(!vehicleAudio)return;
    for(const auto& sound:effectSounds.effect(effect.name)){
        bf::GameplaySoundEvent send;
        send.owner=(uint64_t(3)<<60)|++weaponEffectSerial;
        send.performance=sound.performance;send.controls=controls;
        send.pose=bf::originalMatrixMultiply(sound.relative,world);
        send.position=send.pose->columns[3].xyz;
        vehicleAudio->sound(send);effect.sounds.push_back(send.owner);
    }
}
- (void)moveEffectSounds:(const WeaponPresentedEffect&)effect to:(const bf::M4&)world {
    if(!vehicleAudio)return;
    const auto& sounds=effectSounds.effect(effect.name);
    for(size_t i=0;i<effect.sounds.size();++i)
        vehicleAudio->moveSounds(effect.sounds[i],bf::originalMatrixMultiply(sounds.at(i).relative,world));
}
- (void)stopEffectSounds:(const WeaponPresentedEffect&)effect {
    if(!vehicleAudio)return;
    const auto& sounds=effectSounds.effect(effect.name);
    for(size_t i=0;i<effect.sounds.size();++i){
        bf::GameplaySoundEvent sound;
        sound.owner=effect.sounds[i];sound.performance=sounds.at(i).performance;sound.stop=true;
        vehicleAudio->sound(sound);
    }
}
- (void)presentWeaponEvent:(const bf::VehicleWeaponEvent&)event encounter:(BOOL)encounter {
        Renderer* r=self;
        auto nextOwner=[&]{return (uint64_t(3)<<60)|++r->weaponEffectSerial;};
        auto stop=[&](WeaponPresentedEffect& effect){
            if(r->particles)r->particles->stop(effect.particle);
            r->weaponParticleVelocities.erase(effect.particle);r->muzzleParticleParents.erase(effect.particle);
            [r stopEffectSounds:effect];
        };
        auto move=[&](WeaponPresentedEffect& effect){
            r->weaponParticleVelocities[effect.particle]=event.velocity;
            if(r->particles)r->particles->move(effect.particle,event.world,event.velocity);
            [r moveEffectSounds:effect to:event.world];
        };
        // Emitter starts at -1. BFSoldier 0xcd380 -> 0xcb678 propagates its
        // first-person FOV through its own weapon hierarchy, not the observer.
        auto setMuzzleView=[&](const WeaponPresentedEffect& effect){
            if(!r->particles||event.emitterParent.kind!=bf::WeaponEffectParent::Kind::Soldier)return;
            const bf::SoldierFirstPersonModel* hands=nullptr;
            const bf::SoldierPreview* actor=nullptr;
            if(encounter){
                const size_t i=event.emitterParent.model;
                if(r->infantryEncounter&&r->infantryEncounter->humanControlled()&&i==0){
                    actor=r->infantryEncounter->actor(i).soldier();hands=r->infantryEncounter->firstPerson(i);
                }
            }else if(r->physicsPreview){
                actor=r->physicsPreview.get();hands=r->soldierModels.at(r->soldierVisualTeam).model.get();
            }
            const float fov=actor&&actor->firstPersonAnimation()&&hands?hands->currentFieldOfView():-1.f;
            r->particles->setFirstPersonFov(effect.particle,fov);
        };
        auto start=[&](const std::string& name,bool attached,bool impact){
            WeaponPresentedEffect effect;effect.name=name;effect.particle=nextOwner();
            if(name.empty())return effect;
            if(attached)r->weaponParticleVelocities[effect.particle]=event.velocity;
            if(r->particles)r->particles->start(effect.particle,name,event.world,impact?bf::V3{0,0,0}:event.velocity);
            bf::SoundControls controls{};
            if(impact){controls.engine=event.speed;controls.speed=event.angle;controls.external1=event.angle;}
            [r startEffectSounds:effect at:event.world controls:controls];
            return effect;
        };
        try {
            using Kind=bf::VehicleWeaponEvent::Kind;
            switch(event.kind){
            case Kind::Blast:
                if(night)night->flash(event.world.columns[3].xyz,std::clamp(event.blastRadius*2.f,12.f,88.f),surfaceState.x,true);
#if TARGET_OS_IPHONE
                if(r->feedbackBlasts.size()<64)r->feedbackBlasts.push_back({event.world.columns[3].xyz,event.blastRadius}); // the player's and the bots' blasts, for rumble
#endif
                break;
            case Kind::Muzzle: {
                if(night&&!event.effect.empty())night->flash(event.world.columns[3].xyz,15.f,surfaceState.x,false);
                auto& effect=r->muzzleEffects[event.owner];if(effect.particle)stop(effect);
                effect=start(event.effect,true,false);setMuzzleView(effect);
                // The independent world's events carry their emitter's velocity.
                // A remote muzzle must never inherit the spectator soldier's motion.
                if(!encounter)r->muzzleParticleParents[effect.particle]=event.emitterParent;
                break;
            }
            case Kind::MuzzleMove:
                if(auto effect=r->muzzleEffects.find(event.owner);effect!=r->muzzleEffects.end()){
                    move(effect->second);setMuzzleView(effect->second);
                }
                break;
            case Kind::MuzzlePose:
                if(auto effect=r->muzzleEffects.find(event.owner);effect!=r->muzzleEffects.end()){
                    if(r->particles)r->particles->moveAttached(effect->second.particle,event.world);
                    setMuzzleView(effect->second);
                }
                break;
            case Kind::WeaponSoundMove:
                if(r->vehicleAudio)r->vehicleAudio->moveSounds(event.owner,event.world);
                break;
            case Kind::ProjectileStart: {
                auto& effect=r->projectileEffects[event.owner];if(effect.particle)stop(effect);
                effect=start(event.effect,true,false);
                if(event.pooledChild&&r->particles)
                    r->particles->initializeRenderVisibility(effect.particle,r->objectManagerCameraPosition);
                break;
            }
            case Kind::ProjectileMove:
                if(auto effect=r->projectileEffects.find(event.owner);effect!=r->projectileEffects.end())move(effect->second);
                // Root Sound performances are emitted by the projectile's
                // lifecycle, separately from its authored start-effect tree.
                if(r->vehicleAudio)r->vehicleAudio->moveSounds(event.owner,event.world);
                break;
            case Kind::MuzzleStop:
                if(auto effect=r->muzzleEffects.find(event.owner);effect!=r->muzzleEffects.end()){
                    stop(effect->second);r->muzzleEffects.erase(effect);
                }
                break;
            case Kind::ProjectileStop:
                if(auto effect=r->projectileEffects.find(event.owner);effect!=r->projectileEffects.end()){
                    stop(effect->second);r->projectileEffects.erase(effect);
                }
                if(!event.effect.empty())start(event.effect,false,false);
                break;
            case Kind::Impact: {
                const auto name=event.effect.empty()?r->effectSounds.collisionTemplate(event.attackerMaterial,event.targetMaterial,event.effectSelectionAngle):event.effect;
                start(name,false,true);break;
            }
            case Kind::EndEffect: {
                // Game::playEffect has default controls and zero inheritance;
                // Projectile's optional MaterialManager branch selects first.
                const auto name=(event.materialEffect||event.attackerMaterial!=UINT32_MAX)?
                    r->effectSounds.collisionTemplate(event.attackerMaterial,event.targetMaterial,event.effectSelectionAngle):event.effect;
                start(name,false,false);break;
            }
            }
        }catch(const std::exception& e){r->particleProblem=e.what();}
}
- (void)resetVehicleAudio {
    if(jeepWorld)jeepWorld->shutdownWeapons();
    const auto initialCount=vehicleModels.vehicles.size();
    if(mountedSoldierIk.size()>initialCount)mountedSoldierIk.erase(mountedSoldierIk.begin()+initialCount,mountedSoldierIk.end());
    auto eraseLater=[&](auto& map){for(auto i=map.begin();i!=map.end();)if(i->first.first>=initialCount)i=map.erase(i);else ++i;};
    eraseLater(vehicleTracks);eraseLater(mountedCrosshairs);eraseLater(vehicleHudDefinitions);
    for(auto i=vehicleMapIcons.begin();i!=vehicleMapIcons.end();)if(i->first>=initialCount)i=vehicleMapIcons.erase(i);else ++i;
    outsideWarningArmed=true;
    if(night)night->flashes.clear();
    if(particles)particles->reset();aircraftWash.clear();particleOwners.clear();attachedParticleOwners.clear();engineParticleOwners.clear();particleProblem.clear();
    weaponParticleVelocities.clear();muzzleParticleParents.clear();projectileEffects.clear();muzzleEffects.clear();remoteArmorSounds.clear();weaponEffectSerial=0;
    primaryMouseHeld=alternateMouseHeld=false;pendingReload=false;
    lockFeedback.reset();
    if(vehicleAudio)try{vehicleAudio->reset();}catch(const std::exception& e){audioProblem=e.what();vehicleAudio.reset();}
}
- (void)unloadLocalRound {
#if TARGET_OS_IPHONE
    cloudWakes={}; // the round's planes' paths: model numbers start again in the next
#endif
    demoWriter.reset();
    vehicleMusic.updateVehicle({});
    [self clearWakeRoster];
    [self resetVehicleAudio];
    retainedSoldierDraws.clear();
    walking=false;jeepWorld.reset();vehicleCrewHud={};physicsPreview.reset();previewProblem.clear();keys.clear();jumpRequested=false;pendingControls={};pendingSeat=0;pendingItemScroll=0;player.resetMotion();
    bool wasVisible=spawnMenu.visible;spawnMenu={};[self syncMenuVisibility:wasVisible];
    yaw=bf::mapOverviewYaw;pitch=.95f;distance=extent*1.1f;[self updateStatus];
}
- (void)togglePhysicsPreview {
    if(physicsPreview){[self unloadLocalRound];return;}
    [self createPhysicsWorldAwaitingSpawn:NO];
}
- (bf::RespawnClock)configuredRespawnClock {
    bf::RespawnClock initial;
    // Setup::startHostGame writes these before the map scripts. Singleplayer
    // leaves GameServer defaults until its selected mode script executes.
    if(frontMatchSettings&&(!frontMatchSettings->versusAI||frontMatchSettings->cooperative)){
        initial.waitInterval=frontMatchSettings->spawnTime;initial.fixedDelay=frontMatchSettings->spawnDelay;
    }
    return bf::loadRespawnSettings(*modelAssets,terrain.prefix,selectedLevelScript,initial);
}
- (void)createPhysicsWorldAwaitingSpawn:(BOOL)awaitingSpawn {
    walking=false;keys.clear();jumpRequested=false;pendingControls={};pendingSeat=0;pendingItemScroll=0;player.resetPose();
    if(!contactProfile.complete()){previewProblem="Material definitions are incomplete; physics preview unavailable.";[self updateStatus];return;}
    try {
        float3 origin={extent*.65f,0,extent*.60f};origin.y=terrain.facetedCollisionSurfaceAt(origin.x,origin.z).height+1;
        retainedSoldierDraws.clear();
        [self resetVehicleAudio]; // Release item parents before replacing their soldier.
        physicsPreview=std::make_unique<bf::SoldierPreview>(terrain,scene,contactProfile.materials,previewSettings.mass,previewSettings.drag,origin,&landAnimations.definitions,&poseCameras,-1.57f,&lookLimits,true);
        physicsPreview->configureHealth(soldierScript,damageProfile);
        physicsPreview->configureParachute(soldierScript);
        jeepWorld=std::make_unique<bf::JeepLiveWorld>(vehicleModels,terrain,scene,contactProfile.materials,&damageProfile,&soldierVariantOrdinal);
        for(size_t i=0;i<vehicleModels.vehicles.size();++i)if(vehicleModels.vehicles[i].variantTrees)[self registerVehiclePresentation:i];
        jeepWorld->configureSceneAnimation(*sceneAnimation);
        jeepWorld->sceneryUpdated=[owner=(__bridge void*)self]{auto* r=(__bridge Renderer*)owner;
            if(r->vehicleAudio)r->vehicleAudio->sampleScenerySounds(*r->sceneAnimation);};
        jeepWorld->configureLifecycle(spawnCatalog,deploymentTeam);jeepWorld->spawnClock()=[self configuredRespawnClock];jeepWorld->configureCombatArea(combatAreaSettings);spawnMenu={};spawnMenu.wasAlive=true;spawnMenu.showSpawnText=false;
        jeepWorld->soldierSpawned=[owner=(__bridge void*)self](bf::SoldierPreview&){
            auto* r=(__bridge Renderer*)owner;
            r->equippedAppearance=r->selectedAppearances[r->jeepWorld->playerState().team].slot();
            [r configureSoldierSounds];r->equippedKitIndex=r->kitInteraction.selectedKit;
            auto kit=r->kitProfile.teams.at(r->jeepWorld->playerState().team).at(r->equippedKitIndex).objectTemplate;
            if(r->modelAssets->levelScriptMode.royale)kit+=bf::SoldierInventoryCatalog::lightKit;
            r->jeepWorld->chooseSoldierKit(kit);
        };
        [self configureWorldLifecycle];
        [self configureRetainedSoldiers];
        [self configureSoldierSounds];[self configureWorldSounds];[self configureWorldParticles];
        if(awaitingSpawn)jeepWorld->beginInitialSpawn(*physicsPreview);
        [self configureWorldWeapons];
        previewProblem.clear();yaw=-1.57f;pitch=-.05f;previous=std::chrono::steady_clock::now();
    }catch(const std::exception& e){previewProblem=e.what();}
    [self updateStatus];
}
- (void)visitJeep {[self visitVehicle:std::string("willy")];}
- (void)visitVehicle:(const std::string&)name {
    auto vehicle=std::find_if(vehicleModels.vehicles.begin(),vehicleModels.vehicles.end(),[&](const auto& v){return v.name==name;});
    if(vehicle==vehicleModels.vehicles.end())return;
    const int team=jeepWorld?jeepWorld->playerState().team:2;
    walking=false;keys.clear();pendingControls={};pendingSeat=0;pendingItemScroll=0;jumpRequested=false;primaryMouseHeld=alternateMouseHeld=false;pendingReload=false;
    try {
        bf::demand(contactProfile.complete(),"Unresolved contact material definitions");
        auto origin=bf::originalTransformPoint(vehicle->world,{-4,0,-5});
        origin.y=terrain.facetedCollisionSurfaceAt(origin.x,origin.z).height+1;
        auto direction=vehicle->world.columns[3].xyz-origin;
        retainedSoldierDraws.clear();
        [self resetVehicleAudio]; // Release item parents before replacing their soldier.
        physicsPreview=std::make_unique<bf::SoldierPreview>(terrain,scene,contactProfile.materials,previewSettings.mass,previewSettings.drag,
            origin,&landAnimations.definitions,&poseCameras,std::atan2(direction.x,direction.z),&lookLimits,true);
        physicsPreview->configureHealth(soldierScript,damageProfile);
        physicsPreview->configureParachute(soldierScript);
        jeepWorld=std::make_unique<bf::JeepLiveWorld>(vehicleModels,terrain,scene,contactProfile.materials,&damageProfile,&soldierVariantOrdinal);
        for(size_t i=0;i<vehicleModels.vehicles.size();++i)if(vehicleModels.vehicles[i].variantTrees)[self registerVehiclePresentation:i];
        jeepWorld->configureSceneAnimation(*sceneAnimation);
        jeepWorld->sceneryUpdated=[owner=(__bridge void*)self]{auto* r=(__bridge Renderer*)owner;
            if(r->vehicleAudio)r->vehicleAudio->sampleScenerySounds(*r->sceneAnimation);};
        jeepWorld->configureLifecycle(spawnCatalog,team);jeepWorld->spawnClock()=[self configuredRespawnClock];jeepWorld->configureCombatArea(combatAreaSettings);spawnMenu={};spawnMenu.wasAlive=true;spawnMenu.showSpawnText=false;
        jeepWorld->soldierSpawned=[owner=(__bridge void*)self](bf::SoldierPreview&){
            auto* r=(__bridge Renderer*)owner;
            r->equippedAppearance=r->selectedAppearances[r->jeepWorld->playerState().team].slot();
            [r configureSoldierSounds];r->equippedKitIndex=r->kitInteraction.selectedKit;
            r->jeepWorld->chooseSoldierKit(r->kitProfile.teams.at(r->jeepWorld->playerState().team).at(r->equippedKitIndex).objectTemplate);
        };
        [self configureWorldLifecycle];
        [self configureRetainedSoldiers];
        [self configureSoldierSounds];[self configureWorldSounds];[self configureWorldParticles];[self configureWorldWeapons];
        previewProblem.clear();previous=std::chrono::steady_clock::now();
    }catch(const std::exception& e){previewProblem=e.what();}
    [self updateStatus];
}
- (void)updateStatus {
    if(menuOnly)return;
    // Development diagnostics belong in the log, not over the original game UI.
    std::string problem=previewProblem;
    if(!particleProblem.empty())problem+=" Particles: "+particleProblem;
    if(physicsPreview&&!physicsPreview->stoppedReason().empty())problem+=" "+physicsPreview->stoppedReason();
    if(!audioProblem.empty())problem+=" Audio: "+audioProblem;
    if(problem!=reportedProblem){reportedProblem=problem;if(!problem.empty())std::cerr<<problem<<'\n';}
}
#include "client_match_replay.inc"
- (void)startDeployment {[self startDeploymentWithGroup:std::nullopt];}
- (void)startDeploymentWithGroup:(std::optional<int>)group {
    if(physicsPreview)[self unloadLocalRound];
    if(!demoReader && gameMod && frontMatchSettings){
        bf::demo::Header h;h.mod=gameMod->mod().id;h.map=levelArchive.stem().string();
        h.playerName=localPlayerName;h.settings=*frontMatchSettings;h.settings.team=deploymentTeam;h.restartGroup=group;h.seed=hostedSpawnRandomState;h.bots=rosterMode?wakeBotCount:0;
        [self recordMatchHeader:std::move(h)];
    }
    [self createPhysicsWorldAwaitingSpawn:YES];bf::demand(physicsPreview&&jeepWorld&&previewProblem.empty(),previewProblem.c_str());
    if(demoWriter||(demoReader&&demoReader->version>=2))[self bindReplayDamage];
    spawnMenu={};spawnMenu.activate(true);
    if(spawnCatalog.teamDeployment&&!demoReader){
        bf::demand(jeepWorld->selectDeploymentTeam(*physicsPreview,deploymentTeam),"CE team has no authored deployment");
        // Replay readers still accept the former team buttons. Preserve that
        // first-frame event in new recordings so both formats deploy once.
        if(demoWriter)demoFrame.actions.push_back({bf::demo::Gesture::MenuClick,deploymentTeam==1?312.f:488.f,300.f,1});
        spawnMenu.close();eagleFootCamera=0;
    }
    spawnMap={};spawnMap.configureWorld(int(terrain.worldSize),combatAreaSettings);
    if(group&&jeepWorld->chooseSpawnGroup(*group)){spawnMenu.chosenGroup=*group;spawnMenu.submittedGroup=*group;}
    if(rosterMode)[self configureWakeRoster];
    if(modelAssets->levelScriptMode.royale&&wakeRoster){
        royale=std::make_unique<bf::RoyaleHost>(*jeepWorld,*wakeRoster,terrain,scene,combatAreaSettings,hostedSpawnRandomState);
        std::cout<<"[royale] "<<terrain.name<<": "<<wakeRoster->botCount()+1<<" players, "<<royale->landPlaces()<<" places to stand, "<<royale->housePlaces()<<" in "<<royale->houses()<<" buildings, "<<jeepWorld->retainedSoldierKits()<<" things laid"<<std::endl;
#if TARGET_OS_IPHONE
        if(weatherPlan.changing)weatherPlan.held=0; // it builds with the circle
#endif
        spawnMenu={};spawnMenu.wasAlive=true;spawnMenu.showSpawnText=false;
    }
    [self updateSpawnMenu:0];[self syncMenuVisibility:false];
    previous=std::chrono::steady_clock::now();
}
- (void)stopInfantryEncounter {
    if(!infantryEncounter)return;
    [self clearEncounterVisuals];
    conquestFlags.clear();objectiveMapProfile.reset();
    infantryEncounter.reset();
    encounterAccumulator=0;
    [self startDeployment];
}
- (void)startInfantryEncounter:(bf::AiEncounterMode)mode {
    bf::demand(bf::canonical(terrain.name)=="wake","The infantry encounter is available on Wake Island");
    auto next=std::make_unique<bf::AiInfantryEncounter>(*modelAssets,terrain,scene,mode);
    if(infantryEncounter)[self clearEncounterVisuals];
    conquestFlags.clear();objectiveMapProfile.reset();
    infantryEncounter.reset();
    [self startDeployment];
    infantryEncounter=std::move(next);
    if(const auto* game=infantryEncounter->objectiveGame()){
        objectiveMap={};objectiveMapProfile=spawnMapProfile;objectiveMapProfile->setControlPoints(game->catalog());
        [self configureFlagModels:*infantryEncounter->objectiveModels() catalog:game->catalog()];
        [self updateConquestFlags:0];
    }
    encounterCameraActor=0;encounterAccumulator=0;encounterPaused=infantryEncounter->humanControlled();
    spawnMenu.visible=false;
    [self configureEncounterVisuals];
    previous=std::chrono::steady_clock::now();
}
- (bf::M4)infantryCamera {
    const auto* local=infantryEncounter->actor(0).soldier();
    if(infantryEncounter->humanControlled()&&!local->dead())return local->cameraWorld();
    auto position=[&](size_t i){return infantryEncounter->actor(i).soldier()->state().object.worldPosition();};
    auto near=position(encounterCameraActor),far=position(1-encounterCameraActor);
    if(const auto* game=infantryEncounter->objectiveGame();game&&local->dead()){
        near=position(1);far=game->catalog().points.at(infantryEncounter->objectiveIndex()).position;
    }
    auto forward=far-near;forward.y=0;
    forward=simd_length_squared(forward)>.001f?simd_normalize(forward):bf::V3{0,0,1};
    bf::V3 side={forward.z,0,-forward.x};
    bf::V3 eye=near-forward*5.5f+side*2.f+bf::V3{0,1.f,0};
    eye.y=std::max(eye.y,terrain.heightAt(eye.x,eye.z)+.45f);
    // Bisect the two sightlines so a sloping runway still frames both soldiers.
    auto nearRay=simd_normalize(near-eye),farRay=simd_normalize(far-eye);
    return bf::originalRigidInverse(bf::viewMatrix(eye,eye+nearRay+farRay));
}
- (bf::SoldierPreviewInput)heldInfantryKeys {
    bf::SoldierPreviewInput input;
    input.forward=float(keys.count(13))-float(keys.count(1));
    input.strafe=float(keys.count(2))-float(keys.count(0));
    input.walk=keys.count(56)||keys.count(60);
    input.crouch=keys.count(59)!=0;
    return input;
}
- (void)stepInfantryEncounter {
    constexpr float dt=1.f/30;
    if(infantryEncounter->humanControlled()){
        auto held=[self heldInfantryKeys];held.fire=primaryMouseHeld;held.alternateFire=alternateMouseHeld;
        auto input=pendingControls.sample(held,mouseSettings.sensitivity,mouseSettings.invert);
        auto* local=infantryEncounter->actor(0).soldier();
        const bool wasAlive=!local->dead();
        infantryEncounter->step(input,pendingReload);
        pendingReload=false;
        if(wasAlive&&local->dead()&&encounterPlayerDied)encounterPlayerDied();
    }else infantryEncounter->step();
    if(jeepWorld->effectsUpdated)jeepWorld->effectsUpdated(dt);
    if(jeepWorld->effectsIntegrated)jeepWorld->effectsIntegrated(dt);
    if(focused&&vehicleAudio)try {
        auto listener=[self infantryCamera];
        vehicleAudio->updateAmbientFrame(listener.columns[3].xyz);
        vehicleAudio->update(dt,*jeepWorld,listener);
    }catch(const std::exception& e){audioProblem=e.what();vehicleAudio.reset();}
}
#include "client_remote_world143.inc"
- (bf::SpawnMenuPlayerView)menuPlayer {
    if(remoteLevel&&remoteLevel->menuStateReady())return remoteLevel->menuPlayer();
    if(!jeepWorld)return {};
    const auto& p=jeepWorld->playerState();
    return {p.alive,p.team,p.requestedGroup,jeepWorld->serverGameStatus(),p.remaining};
}
- (void)syncMenuVisibility:(bool)previouslyVisible {
    if(previouslyVisible==spawnMenu.visible)return;
    radioControls.activateSpawnMenu(spawnMenu.visible);
    keys.clear();pendingControls={};pendingSeat=0;pendingItemScroll=0;jumpRequested=false;primaryMouseHeld=alternateMouseHeld=false;pendingReload=false;
    if(menuVisibilityChanged)menuVisibilityChanged(spawnMenu.visible);
}
- (void)updateSpawnMenu:(float)dt {
    if(!jeepWorld)return;
    const auto crew=bf::vehicleHudSeatSnapshot(*jeepWorld,[&](int id){const auto* record=personalScores.player(id);return record?record->name:std::string{};});
    const void* crewControl=jeepWorld->driving()?&jeepWorld->dynamics(*jeepWorld->drivenModel()).graph.nodes.at(*jeepWorld->occupiedControlNode())->object:nullptr;
    vehicleCrewHud.observe(crewControl,crew);
    hudProfile.updateCrew(vehicleCrewHud,dt,jeepWorld->playerState().alive&&jeepWorld->driving()&&!(spawnMenu.visible&&spawnMap.panelReady()));
    if(jeepWorld->driving()&&dt>0)jeepWorld->cameraWorld(dt);
    bool wasVisible=spawnMenu.visible,wasAlive=spawnMenu.wasAlive;
    auto p=[self menuPlayer];radioControls.updatePlayerVisibility(p.alive);
    radioControls.updateSpawnMenuVisibility(spawnMenu.visible,spawnMap.expansion);
    if(spawnCatalog.teamDeployment||royale)spawnMenu.wasAlive=p.alive; // nobody comes back
    else spawnMenu.update(dt,p,jeepWorld->spawnMenuGroups());
    // Original BfMenu clears fullscreen map on the first alive-to-dead update.
    if(wasAlive&&!p.alive)gameplayMap.fullscreen=false;
    if(royalePack&&![self mayOpenRoyalePack])[self showRoyalePack:false]; // dead, aboard something, or over
    if(const auto* game=jeepWorld->conquestState())if(!game->playing()){scoreboardHeld=false;spawnMenu.activate(true);}
    auto camera=jeepWorld->playerCamera(*physicsPreview);
    if(walker&&walker->occupied)camera=walker->camera(terrain);
    const auto controlled=jeepWorld->controlledObjectWorld(*physicsPreview);
    bool submarineShown=false;
    if(p.alive&&jeepWorld->driving()){
        auto& body=jeepWorld->dynamics(*jeepWorld->drivenModel());const auto owner=*jeepWorld->occupiedControlNode();
        if(const auto* sub=body.submarineState(owner);sub&&sub->settings.position){
            submarineShown=true;
            const auto at=controlled.columns[3].xyz;
            if(submarineHud.update(*sub,body.submarineDepth(owner),body.submarineWantedDepth(owner),controlled,
                camera.columns[2].xyz,terrain.facetedCollisionSurfaceAt(at.x,at.z).height,terrain.waterLevel))gameplayMap.fullscreen=false;
        }
    }
    if(!submarineShown)submarineHud.hide();
    [self updateSubmarineMenu:dt crosshair:(p.alive&&jeepWorld->driving()&&
        (int(jeepWorld->vehicleCameraMode())==0||int(jeepWorld->vehicleCameraMode())==3))];
    gameplayMap.update(spawnMap,dt,controlled.columns[3].xyz,controlled.columns[2].xyz,p.alive,spawnMenu.visible,staticMinimap);
    gameplayMap.radio.advance(gameplayMapProfile,dt);
    scoutMapState.advance(dt);
    spawnMenu.updateLostPointTimeout(dt);[self syncMenuVisibility:wasVisible];
    if(const auto* game=jeepWorld->conquestState())
        [self sendConquestFeedback:conquestFeedback.updateScore(*game,[self conquestFeedbackContext])];
    if(p.alive&&!wasAlive&&!spawnMenu.visible&&menuVisibilityChanged)menuVisibilityChanged(false);
    const bf::CombatAreaWarning warning{int(jeepWorld->combatAreaState().elapsed()),jeepWorld->combatAreaSettings().timeAllowed};
    [self updateCombatWarningVoice:warning listener:camera team:p.team];
}
- (void)updateCombatWarningVoice:(bf::CombatAreaWarning)warning listener:(bf::M4)camera team:(int)team {
    if(!warning.takeVoice(outsideWarningArmed)||!vehicleAudio)return;
    bf::GameplaySoundEvent event;
    event.owner=uint64_t(4)<<60;event.patches={4};
    event.performance=remoteLevel?outsideSoundPerformance:teamOutsidePerformances.at(team);
    event.attachToListener=true;event.position=camera.columns[3].xyz;event.pose=camera;
    vehicleAudio->sound(event);
}
- (bf::SpawnMenuFrame)combatWarningFrame:(int)countdown alive:(bool)alive {
    if(countdown<=0)return {};
    bf::SpawnMenuView warning;warning.shown=false;warning.alive=alive;
    warning.numbers["Outside/OutsideTime"]=countdown;
    warning.strings["Outside/OutsideText"]=bf::menuUTF8(lexicon.at("DESSERTION_MESSAGE"));
    return combatWarningProfile.paint(warning);
}
- (void)updateSubmarineMenu:(float)dt crosshair:(bool)show {
    for(const auto& [key,value]:submarineHud.numbers())submarineHudNumbers[key]=value;
    submarineHudNumbers["CrossHair/ShowCrossHair"]=show;
    submarineHudNumbers["Kit/ShowKit"]=spawnMenu.visible;
    submarineHudProfile.updateNumbers(submarineHudNumbers,dt,[&](const std::string& action){
        if(action=="Submarine/ShowDepthHudDone")gameplayMap.fullscreen=true;
        else throw std::runtime_error("Unsupported submarine HUD action: "+action);
    });
}
- (void)updateArtilleryPresentation {
    if(remoteLevel){
        auto* world=remoteLevel->remoteWorld();
        if(world){
            bf::updateArtilleryDirectionHud(artilleryNumbers,world->artilleryHudInput());
            world->updateArtilleryTimer();
            const auto context=world->artilleryContext();
            if(context.artilleryPosition)scoutMapIcons=scoutMapState.prepare(gameplayMapProfile,true,
                bf::artilleryMapMarkers(world->scoutCameras(),context.team,world->artillerySelection().selected()));
            else scoutMapIcons.clear();
        }else scoutMapIcons.clear();
        radarMapFrame=world?radarMapState.prepare(gameplayMapProfile,bf::remoteVehicleRadarInput(*world,*remoteLevel)):bf::GameplayMapRadarFrame{};
        return;
    }
    if(!jeepWorld)return;
    bf::updateArtilleryDirectionHud(artilleryNumbers,jeepWorld->artilleryHudInput());
    jeepWorld->updateArtilleryHud();
    bool artilleryPosition=false;
    if(auto model=jeepWorld->drivenModel())if(auto control=jeepWorld->occupiedControlNode()){
        const auto& node=jeepWorld->modelDefinition(*model).nodes[*control];artilleryPosition=node.properties.count("artpos")&&node.scalar("artpos")!=0;
    }
    scoutMapIcons=scoutMapState.prepare(gameplayMapProfile,artilleryPosition,bf::artilleryMapMarkers(jeepWorld->scoutCameras(),jeepWorld->playerState().team,jeepWorld->artillerySelection().selected()));
    radarMapFrame=radarMapState.prepare(gameplayMapProfile,bf::vehicleRadarInput(*jeepWorld));
}
- (void)processRoundAction {
    const auto action=pendingRoundAction;pendingRoundAction=bf::ConquestRoundAction::None;
    const bool sameMap=restartsSameMap;restartsSameMap=false;
    if(action==bf::ConquestRoundAction::None||!jeepWorld)return;
    const int team=jeepWorld->playerState().team,group=spawnMenu.chosenGroup;
    if(action==bf::ConquestRoundAction::Done){
        if(roundFinished){auto finish=roundFinished;finish();}
        return;
    }
    if(action==bf::ConquestRoundAction::Replay&&!sameMap&&advanceHostedRound&&!demoReader){
        const auto advance=advanceHostedRound;
        if(advance())return;
    }
    // Native local adapter for restartMap. Rebuild only AFTER the menu
    // traversal returns, preserving no references into the disposed world.
    [self unloadLocalRound];
    if(action==bf::ConquestRoundAction::Replay){
        sceneAnimation->reset();
        deploymentTeam=team;[self startDeploymentWithGroup:group];
    }
}
- (void)finishMenuFrame {
    // BfMenu::paint0x53e250..280 updates/renders the menu before calling
    // SpawnInterface::update. Its settled-map radio hide affects the next
    // paint/input; read-only snapshots must not perform this mutation.
    radioControls.updateSpawnMenuVisibility(spawnMenu.visible,spawnMap.expansion);
    if(jeepWorld&&jeepWorld->conquestState())
        [self sendConquestFeedback:conquestFeedback.mapPaint(jeepWorld->conquestMapBlinkRequests(spawnMenu.visible),[self conquestFeedbackContext])];
}
// The scoreboard as the game fills it (online or local), before it is scrolled and drawn.
- (bf::SpawnMenuView)scoreboardState {
    bf::SpawnMenuView state;state.shown=false;state.numbers=scoreboardProfile.numericDefaults();
    state.strings["Scoreboard/MapName"]=levelArchive.stem().string();
    state.strings["AlliedTicketFlag"]=spawnMapProfile.teams.at(2).teamFlagIcon;
    state.strings["AxisTicketFlag"]=spawnMapProfile.teams.at(1).teamFlagIcon;
    if(remoteLevel&&remoteLevel->remoteWorld()){
        remoteLevel->remoteWorld()->bindScoreboard(state);
        if([self showingRemoteResults]){
            state.numbers["Scoreboard/GameStatusEndGame"]=1;
            state.numbers["Scoreboard/FromSpawnScoreboard"]=1;
        }
    }
    else bf::bindPlayerScoreboard(state,personalScores,[&](int id)->std::optional<bf::ScoreboardParticipant>{
        const auto* owner=&jeepWorld->localPlayerOwner();
        if(owner->player.id!=id){
            owner=nullptr;
            if(wakeRoster)for(size_t i=0;i<wakeRoster->botCount();++i)
                if(wakeRoster->bot(i).player.id==id){owner=&wakeRoster->bot(i);break;}
        }
        if(!owner)return {};
        const auto* kit=owner->hand.inventory?owner->hand.inventory->kit():nullptr;
        return bf::ScoreboardParticipant{owner->player.team,kit?bf::originalAiKitType(kit->type):0,owner->bot,owner->player.alive,owner==&jeepWorld->localPlayerOwner()};
    });
    return state;
}
- (bf::SpawnMenuFrame)scoreboardFrame {
    auto state=[self scoreboardState];
    for(int team:{1,2}){
        auto& list=state.lists.at(team==1?"Scoreboard/AxisScoreboardList":"Scoreboard/AlliedScoreboardList");
        int& offset=scoreboardOffset[team];
        offset=std::clamp(offset,0,std::max(0,int(list.rows.size())-int(list.visibleRows)));
        if(!offset)continue;
        list.rows.erase(list.rows.begin(),list.rows.begin()+offset);
        auto backgrounds=std::move(list.backgrounds);list.backgrounds.clear();
        for(const auto& [row,color]:backgrounds)if(row>=size_t(offset))list.backgrounds.emplace(row-offset,color);
    }
    return scoreboardProfile.paint(state);
}
- (bf::SpawnMenuFrame)remoteScoreFrame {
    auto* world=remoteLevel?remoteLevel->remoteWorld():nullptr;
    const auto* player=world?world->localPlayer():nullptr;
    if(!player)return {};
    bf::SpawnMenuView score;score.numbers=conquestHudNumbers;
    score.alive=player->alive();score.team=player->team();score.shown=spawnMenu.visible;
    if(!remoteLevel->scores().bindHud(score,remoteLevel->runtime().content().level.gamePlayMode,
        world->gameStatus()==1,spawnMapProfile,scoreHudFullscreen))return {};
    spawnMapProfile.bindTicketPictures(score);
    return conquestHudProfile.paint(score);
}
- (bf::SpawnMenuFrame)roundClockFrame {
    std::optional<std::string> text;
    bf::SpawnMenuView view;view.shown=spawnMenu.visible;
    if(remoteLevel){
        auto* world=remoteLevel->remoteWorld();
        auto* player=world?world->localPlayer():nullptr;
        if(!player||world->gameStatus()==2)return {};
        view.alive=player->alive();view.team=player->team();text=world->roundClockText();
    }else if(jeepWorld){
        auto* game=jeepWorld->conquestState();
        if(!game||!game->playing())return {};
        view.alive=jeepWorld->playerState().alive;view.team=jeepWorld->playerState().team;
        text=bf::originalRoundClockText(game->catalog().settings.timeLimitSeconds,jeepWorld->roundWorldSeconds());
    }
    if(!text)return {};
    view.numbers["Time/ShowTime"]=1;view.strings["Time/Time"]=*text;
    return roundClockProfile.paint(view);
}
- (bf::SpawnMenuFrame)hitIndicationFrame:(float)seconds showCrosshair:(bool)showCrosshair periscope:(bool)periscope {
    bf::SpawnMenuView hit;hit.alive=true;hit.shown=false;
    hit.numbers["CrossHair/HitIndicationTime"]=seconds;
    hit.numbers["CrossHair/ShowCrossHair"]=showCrosshair;
    hit.numbers["Submarine/ShowPeriscope"]=periscope;
    const std::array<const char*,3> colors={"CrossHair/CrossHairRed","CrossHair/CrossHairGreen","CrossHair/CrossHairBlue"};
    for(size_t i=0;i<colors.size();++i)hit.numbers[colors[i]]=crosshair.rgba[i]*crosshair.colorDivisor;
    hit.numbers["CrossHair/CrossHairAlpha"]=crosshair.rgba[3];
    return hitIndicationProfile.paint(hit);
}
// Battle Royale's words over the picture (royale_screen.hpp): how many are left, the circle's clock, and one line
// for what matters just now.
- (bf::RoyaleWords)royaleWords {
    std::string winner;const int id=royale->winner();
    if(id>=0)if(const auto* record=personalScores.player(id))winner=record->name;
    return bf::royaleWords(royale->view(),[self royaleMe],winner,id>=0&&id==jeepWorld->playerState().id,
        bf::menuByteStringUTF8(royale->watchedName()),royale->kitNear(),int(royale->mine().near.size()));
}
- (bf::RoyaleMe)royaleMe {
    const auto* record=personalScores.player(jeepWorld->playerState().id);
    return royale->me(record?record->current.count[bf::PlayerScoreTotals::Kills]:0);
}
- (void)addRoyaleWords:(bf::SpawnMenuFrame&)frame map:(const std::array<float,4>&)map {
    if(radioWheelFont.empty())return;
    if(royalePack&&map[2]<=300){ // over everything else
        const auto inventory=[self royaleInventoryFrame];frame.draws.insert(frame.draws.end(),inventory.draws.begin(),inventory.draws.end());return;
    }
    for(auto& d:bf::royalePanel(royale->view(),[self royaleMe],map,radioWheelFont))frame.draws.push_back(std::move(d));
    for(auto& d:bf::royaleWorn(royale->mine(),radioWheelFont,{12,470}))frame.draws.push_back(std::move(d));
    const auto words=[self royaleWords];
    auto line=[&](const std::string& text,float y,std::array<float,4> colour){
        if(text.empty())return;
        bf::SpawnMenuDraw d;d.kind=bf::SpawnMenuDraw::Kind::Text;d.rectangle={100,y,600,20};d.style="CenterAlignedStyle";
        d.font=radioWheelFont;d.textOutline=true;d.rgba=colour;d.text=text;frame.draws.push_back(std::move(d));
    };
    line(words.alive,10,{1,1,1,1});
    if(map[2]>300)return; // the open map has the rest
    line(words.hint,430,{1,1,1,1});
    line(words.notice,words.danger?150:120,words.danger?std::array<float,4>{1,.35f,.25f,1}:std::array<float,4>{1,.9f,.55f,1});
}
// Battle Royale's inventory (royale_inventory_screen.hpp). The match goes on while one looks into it.
- (bf::SpawnMenuFrame)royaleInventoryFrame {
    const auto* armor=physicsPreview?physicsPreview->obstacleArmor():nullptr;
    return bf::royaleInventory(royale->mine(),{radioWheelFont,menuMouse,armor?armor->hitpoints/std::max(1.f,armor->maxHitpoints):0});
}
- (bool)mayOpenRoyalePack {
    const auto* game=jeepWorld?jeepWorld->conquestState():nullptr;
    return royale&&royale->mine().open&&physicsPreview&&!physicsPreview->dead()&&!jeepWorld->driving()&&game&&game->playing()&&!spawnMenu.visible&&!ingameChat.active()&&!demoReader;
}
- (void)showRoyalePack:(bool)shown {
    if(shown==royalePack||(shown&&![self mayOpenRoyalePack]))return;
    royalePack=shown;scoreboardHeld=false;if(shown&&gameplayMap.fullscreen)gameplayMap.toggleFullscreen();
    keys.clear();pendingControls={};pendingSeat=0;pendingItemScroll=0;jumpRequested=false;primaryMouseHeld=alternateMouseHeld=false;pendingReload=false;
    if(menuVisibilityChanged)menuVisibilityChanged(shown);
}
- (void)royalePackClick:(bf::V2)point {
    menuMouse=point;
    for(const auto& control:[self royaleInventoryFrame].buttons)if(control.contains(point.x,point.y)){
        if(control.action==bf::royaleCloseAction){[self showRoyalePack:false];return;}
        if(const auto ask=bf::royaleAskOf(control.action))royaleAsk=*ask;
        return;
    }
}
- (bf::SpawnMenuFrame)menuFrame {
    if(remoteLevel)return [self remoteMenuFrame];
    if(!jeepWorld)return {};
    auto p=[self menuPlayer];
    if(const auto* game=jeepWorld->conquestState())if(!game->playing()){
        bf::SpawnMenuView result;result.numbers=debriefingNumbers;result.mouseX=menuMouse.x;result.mouseY=menuMouse.y;
        bf::bindConquestDebriefing(result,*game,p.team,lexicon,conquestRoundText,spawnMapProfile.teams.at(2).teamFlagIcon,spawnMapProfile.teams.at(1).teamFlagIcon);
        bf::bindLocalPlayerDebriefing(result,personalScores,jeepWorld->playerState().id,spawnMapProfile.teams.at(2).teamFlagIcon,spawnMapProfile.teams.at(1).teamFlagIcon);
        if(royale){ // no side won: one player did
            const auto words=[self royaleWords];
            for(auto& [key,text]:result.strings)if(key.find("Heading")!=std::string::npos&&!text.empty())text=words.notice;
            result.strings["Debriefing/DebriefingText"]=royale->myPlace()>1?"You came "+bf::royalePlace(royale->myPlace())+" of "+std::to_string(royale->view().players)+".":"";
            result.strings["AlliedTicket"]=result.strings["AxisTicket"]="";
        }
        return debriefingProfile.paint(result);
    }
    if(spawnCatalog.teamDeployment&&!demoReader)return {};
    if(spawnCatalog.teamDeployment){
        bf::SpawnMenuFrame frame;
        if(!spawnMenu.visible)return frame;
        for(int team:{1,2}){
            bf::SpawnMenuButton button;button.selectedTeam=team;
            button.rectangle={team==1?233.f:409.f,280,158,40};
            bf::SpawnMenuDraw background;background.rectangle=button.rectangle;
            background.rgba=team==1?std::array<float,4>{.40f,.12f,.10f,.95f}:std::array<float,4>{.11f,.23f,.39f,.95f};
            if(button.contains(menuMouse.x,menuMouse.y))for(int i=0;i<3;++i)background.rgba[i]+=.12f;
            frame.draws.push_back(background);
            bf::SpawnMenuDraw label;label.kind=bf::SpawnMenuDraw::Kind::Text;label.font=radioWheelFont;
            label.style="CenterAlignedStyle";label.text=team==1?"Red Team":"Blue Team";
            label.rectangle={button.rectangle[0],291,158,22};label.textOutline=true;
            frame.draws.push_back(std::move(label));frame.buttons.push_back(std::move(button));
        }
        return frame;
    }
    bf::SpawnMenuView state;state.shown=spawnMenu.visible&&spawnMap.panelReady();state.alive=p.alive;state.team=p.team;
    state.includeTeamSelection=true; // Local Conquest host, neither campaign nor skirmish.
    state.numbers["ChangeTeam/AllowTeamChange"]=float(spawnMenu.teamChanges);
    state.mouseX=menuMouse.x;state.mouseY=menuMouse.y;
    state.numbers["ShowSpawnText"]=spawnMenu.showSpawnText;
    state.numbers["ShowLostSpawnPoint"]=spawnMenu.lostSpawnPoint;
    state.numbers["Timer"]=p.alive?0:bf::SpawnMenuState::countdown(p.remaining);
    state.strings["SpawnText"]=bf::menuUTF8(lexicon.at(spawnMenu.spawnTextKey(p)));
    state.strings["TimerText"]=bf::menuUTF8(lexicon.at(bf::SpawnMenuState::countdownKey(p.gameState)));
    std::vector<const bf::SoldierPlayerOwner*> kitRoster=jeepWorld->hostedDamagePlayers;
    if(kitRoster.empty())for(const auto& owner:jeepWorld->playerOwners().records())kitRoster.push_back(owner.get());
    const auto appearance=selectedAppearances[p.team];
    state.numbers["Kit/SelectedSkin"]=appearance.body;state.numbers["Kit/SelectedHead"]=appearance.head;
    kitProfile.bind(state,kitInteraction.selectedKit,bf::originalKitClassCounts(jeepWorld->localPlayerOwner(),kitRoster));kitInteraction.bind(state);
    kitInteraction.move(spawnMenuProfile.paint(state),menuMouse.x,menuMouse.y);kitInteraction.bind(state);
    return spawnMenuProfile.paint(state);
}
#if TARGET_OS_IPHONE
// The original ticks when the pointer moves onto a kit, a team or a button of the spawn menu.
- (void)spawnMenuHover:(bf::V2)point {
    if(remoteLevel||scoreboardHeld||!jeepWorld||!spawnMenu.visible)return;
    std::array<float,4> over{0,0,0,0};
    for(const auto& control:[self menuFrame].buttons)if(control.contains(point.x,point.y)){over=control.rectangle;break;}
    if(over!=spawnHover&&over[2]>0&&spawnButtonSound)spawnButtonSound("Sound/PlayMenuHighLight");
    spawnHover=over;
}
#endif
- (void)menuClick:(bf::V2)point button:(int)button {
    if(demoWriter)demoFrame.actions.push_back({bf::demo::Gesture::MenuClick,point.x,point.y,button});
    if(remoteLevel){[self remoteMenuClick:point button:button];return;}
    menuMouse=point;if(scoreboardHeld||!jeepWorld||!spawnMenu.visible||button!=1)return;
    bool wasVisible=spawnMenu.visible;const auto p=[self menuPlayer];auto frame=[self menuFrame];
    for(const auto& control:frame.buttons)if(control.contains(point.x,point.y)) {
        if(const auto* game=jeepWorld->conquestState())if(!game->playing()){debriefingProfile.activateButton(control.action,debriefingNumbers);return;}
        if(control.numericWrites.count("Kit/SelectedSkin")||control.numericWrites.count("Kit/SelectedHead")){
            auto choice=selectedAppearances[p.team];
            if(auto it=control.numericWrites.find("Kit/SelectedSkin");it!=control.numericWrites.end())choice.body=int(it->second);
            if(auto it=control.numericWrites.find("Kit/SelectedHead");it!=control.numericWrites.end())choice.head=int(it->second);
            if(spawnCatalog.appearances.count({p.team,choice.slot()}))selectedAppearances[p.team]=choice;
        }else if(control.selectedKit>=0){if(kitProfile.hasKit(p.team,control.selectedKit))kitInteraction.select(control);}
        else if(control.selectedTeam>=0) {
            if(spawnCatalog.teamDeployment){
                if(jeepWorld->selectDeploymentTeam(*physicsPreview,control.selectedTeam)){
                    spawnMenu.close();[self syncMenuVisibility:wasVisible];
                }
                return;
            }
            if(spawnMenu.requestTeam(control.selectedTeam,p.team)) {
                bf::demand(jeepWorld->changeTeam(*physicsPreview,control.selectedTeam),"Authored team is unavailable");
                [self updateSpawnMenu:0];
            }
        }
        else if(control.action=="Kit/CloseSpawnInterface")spawnMenu.close();
        else if(control.action=="Kit/DoneSpawnInterface") {
            auto selected=spawnMenu.confirm(p.alive);if(selected)jeepWorld->chooseSpawnGroup(*selected);
        }
        else if(control.action=="Suicide/Suicide") {
            jeepWorld->suicide(*physicsPreview);[self updateSpawnMenu:0];
        }
        if(spawnButtonSound)spawnButtonSound(control.action);
        [self syncMenuVisibility:wasVisible];return;
    }
    if(!spawnCatalog.teamDeployment)spawnMenu.click(point,button,p,jeepWorld->spawnMenuGroups(),spawnMap);
}
- (void)menuEnter {
    if(demoWriter)demoFrame.actions.push_back({bf::demo::Gesture::MenuEnter});
    if(remoteLevel&&remoteBridge){if([self showingRemoteResults]||!remoteLevel->menuStateReady())return;const bool before=spawnMenu.visible;
        if(auto selected=spawnMenu.enter(remoteLevel->menuPlayer().alive))remoteLevel->requestSpawn(*remoteBridge,remoteGeneration,*selected,spawnMenu.playerKit);
        [self syncMenuVisibility:before];return;}
    if(scoreboardHeld||!jeepWorld||(jeepWorld->conquestState()&&!jeepWorld->conquestState()->playing()))return;bool wasVisible=spawnMenu.visible;
    if(spawnCatalog.teamDeployment){
        if(demoReader&&jeepWorld->deploymentTeamChosen())spawnMenu.activate(!wasVisible);
        [self syncMenuVisibility:wasVisible];return;
    }
    if(royale)return;
    auto selected=spawnMenu.enter(jeepWorld->playerState().alive);
    if(selected)jeepWorld->chooseSpawnGroup(*selected);
    [self syncMenuVisibility:wasVisible];
}
- (std::vector<bf::GameplayMapVehicle>)mapVehicles {
    std::vector<bf::GameplayMapVehicle> result;
    for(const auto& [index,texture]:vehicleMapIcons) {
        if(jeepWorld->modelRemoved(index))continue;
        auto& body=jeepWorld->dynamics(index);auto& node=body.graph.nodes.front()->object;
        const auto& model=jeepWorld->modelDefinition(index);const auto& definition=model.nodes.front();
        bf::GameplayMapVehicle marker;marker.pose=node.worldTransform();marker.icon=texture;
        marker.root=node.parent==nullptr;marker.flags=node.flags;marker.destroyed=node.destroyed;
        const bool localVehicle=jeepWorld->drivenModel()==index;
        marker.team=model.spawnPlacement&&model.spawnPlacement->teamOnVehicle?int(model.team):0;
        if(const auto* crew=jeepWorld->mapVehicleOccupant(index)){
            marker.occupied=true;marker.iconPlayer=crew->player.id;
            if(!localVehicle&&crew->player.side()==jeepWorld->playerState().side())marker.remoteOccupantTeam=crew->player.team; // Local root uses queue 11.
        }
        if(auto* armor=body.armorFor(0))marker.hitPoints=armor->hitpoints;
        if(definition.properties.count("setminimapiconsize"))marker.iconSize=int(definition.scalar("setminimapiconsize"));
        result.push_back(std::move(marker));
    }
    return result;
}
- (bf::HudView)healthHudWithForward:(bf::V3)forward {
    if(infantryEncounter&&infantryEncounter->humanControlled()){
        const auto& owner=infantryEncounter->actor(0);
        const auto& soldier=*owner.soldier();
        bf::HudView hud;hud.alive=owner.player.alive&&!soldier.dead();hud.team=owner.player.team;hud.pose=soldier.pose();
        hud.scope=[self scopeHud];
        if(const auto* game=infantryEncounter->objectiveGame()){
            bf::ConquestPlayer capturePlayer{owner.player.id,owner.player.team,owner.player.alive,soldier.state().object.worldPosition()};
            hud.nearCapturableFlag=bf::conquestNearbyCapturableFlag(*game,&capturePlayer);
        }
        if(auto* armor=soldier.obstacleArmor()){hud.soldierHitPoints=armor->hitpoints;hud.soldierMaxHitPoints=armor->maxHitpoints;}
        const auto* inventory=owner.hand.inventory.get();
        if(inventory&&inventory->kit())for(const auto& [index,kit]:kitProfile.teams.at(hud.team))
            if(kit.objectTemplate==bf::canonical(inventory->kit()->name)){hud.heldKit=&kit;break;}
        if(const auto* item=inventory?inventory->selectedItem():nullptr){
            hud.hasSoldierWeapon=true;hud.soldierWeapon=handHudDefinitions.at(bf::canonical(item->definition().name));
            hud.soldierAmmo=bf::soldierInventoryHudSample(inventory,weaponCatalog);
        }
        return hud;
    }
    if(!jeepWorld||!physicsPreview)return {};
    bf::GameplayMapPlayer local;local.alive=jeepWorld->playerState().alive;
    local.onFoot=!jeepWorld->driving();local.team=jeepWorld->playerState().team;
    local.pose=jeepWorld->controlledObjectWorld(*physicsPreview);
    bf::HudView health;health.alive=local.alive;health.occupied=!local.onFoot;health.spawnMenu=spawnMenu.visible;health.spawnPanelReady=spawnMap.panelReady();
    health.scope=[self scopeHud];
    health.recovery=jeepWorld->soldierRecoveryHud();
    health.team=local.team;health.kit=equippedKitIndex;health.pose=physicsPreview->pose();
    if(localCtf)health.carriedFlagTeam=localCtf->carriedBy(jeepWorld->playerState().id);
    const auto supply=jeepWorld->supplyHud();
    health.nearHealing=supply.heal;health.nearAmmunition=supply.ammo;health.nearRepair=supply.repair;
    if(const auto* game=jeepWorld->conquestState()){
        bf::ConquestPlayer localCapturePlayer{jeepWorld->playerState().id,local.team,local.alive,local.pose.columns[3].xyz};
        health.nearCapturableFlag=bf::conquestNearbyCapturableFlag(*game,&localCapturePlayer);
    }
    if(const auto* inventory=jeepWorld->soldierInventory())if(const auto* held=inventory->kit())
        for(const auto& [team,kits]:kitProfile.teams)for(const auto& [index,kit]:kits) {
            (void)team;if(kit.objectTemplate==bf::canonical(held->name))health.heldKit=&kit;
        }
    if(auto* armor=physicsPreview->obstacleArmor()){health.soldierHitPoints=armor->hitpoints;health.soldierMaxHitPoints=armor->maxHitpoints;}
    if(auto model=jeepWorld->drivenModel())if(auto* armor=jeepWorld->dynamics(*model).armorFor(0)){health.vehicleHitPoints=armor->hitpoints;health.vehicleMaxHitPoints=armor->maxHitpoints;health.vehicleCriticalDamage=armor->parameters.criticalDamage;}
    if(jeepWorld->driving()) {
        const auto model=*jeepWorld->drivenModel(),control=*jeepWorld->occupiedControlNode();
        health.vehicle=vehicleHudDefinitions.at({model,control});health.vehicleIcon=health.vehicle.icon;health.weapons=jeepWorld->weaponHudSamples();
        health.turret=bf::vehicleTurretHud(health.vehicle,int(jeepWorld->vehicleCameraMode()),local.pose,forward);
        health.seats=bf::vehicleHudSeatSnapshot(*jeepWorld,[&](int id){const auto* record=personalScores.player(id);return record?record->name:std::string{};});
        health.vehiclePlayersVisible=vehicleCrewHud.visible();
    }
    if(!jeepWorld->driving())if(auto* inventory=jeepWorld->soldierInventory())if(auto* item=inventory->selectedItem()) {
        health.hasSoldierWeapon=true;health.soldierWeapon=handHudDefinitions.at(bf::canonical(item->definition().name));
        health.soldierAmmo=jeepWorld->soldierWeaponHudSample();
    }
    if(auto* selection=jeepWorld->soldierWeaponSelection()){
        health.selectingWeapon=selection->visible;health.highlightedWeapon=selection->selected;health.activeWeapon=selection->current;
        health.weaponIcons=jeepWorld->soldierWeaponIcons();
    }
    return health;
}
#include "client_nametags140.inc"
- (void)encodeMenu:(id<MTLRenderCommandEncoder>)enc width:(float)width height:(float)height forward:(bf::V3)forward {
    [self encodeMenu:enc width:width height:height forward:forward monitorOnly:NO];
}
- (void)encodeMenu:(id<MTLRenderCommandEncoder>)enc width:(float)width height:(float)height forward:(bf::V3)forward monitorOnly:(BOOL)monitorOnly {
    if(!monitorOnly&&!jeepWorld&&!frontFrame&&!remoteLevel)return;
    auto textureFor=[&](const std::string& name)->id<MTLTexture>{
        return [self ensureMenuTexture:name];
    };
    [enc setRenderPipelineState:menuPipeline];[enc setDepthStencilState:skyDepthState];
    [enc setCullMode:MTLCullModeNone];[enc setTriangleFillMode:MTLTriangleFillModeFill];
    bf::UiViewport ui(width,height);bool linear=ui.scale!=1;
#if TARGET_OS_IPHONE
    ui.edgeInset=openbf42SafeEdgeShare()*width; // the HUD's sides stop short of a notch (0.18.0)
#endif
    auto quadPaint=[&](std::array<bf::V2,4> corners,std::array<float,4> rgba,std::array<bf::V2,4> uv,id<MTLTexture> tex,bool font=false,bool repeat=false,bool chat=false) {
        if(!tex)return;
        MenuVertex cornersOut[4];const float4 color={rgba[0],rgba[1],rgba[2],rgba[3]};
        for(unsigned i=0;i<4;++i){auto p=ui.project(corners[i]);if(!linear){p.x=std::round(p.x);p.y=std::round(p.y);}
            cornersOut[i]={{2*p.x/width-1,1-2*p.y/height,0,1},color,{uv[i].x,uv[i].y,0,0}};}
        MenuVertex quad[]={cornersOut[0],cornersOut[1],cornersOut[2],cornersOut[0],cornersOut[2],cornersOut[3]};
        simd::uint2 mode={uint32_t(linear),uint32_t(font)|(repeat?2u:0u)|(chat?4u:0u)};
        [enc setFragmentBytes:&mode length:sizeof(mode) atIndex:0];[enc setFragmentTexture:tex atIndex:0];
        [enc setVertexBytes:quad length:sizeof(quad) atIndex:0];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
    };
    auto paint=[&](std::array<float,4> r,std::array<float,4> rgba,std::array<float,4> uv,id<MTLTexture> tex,bool font=false,bool chat=false) {
        quadPaint({bf::V2{r[0],r[1]},bf::V2{r[0]+r[2],r[1]},bf::V2{r[0]+r[2],r[1]+r[3]},bf::V2{r[0],r[1]+r[3]}},rgba,
                  {bf::V2{uv[0],uv[1]},bf::V2{uv[2],uv[1]},bf::V2{uv[2],uv[3]},bf::V2{uv[0],uv[3]}},tex,font,false,chat);
    };
    auto paintFrame=[&](const bf::SpawnMenuFrame& frame){
        bool clipped=false;
        for(const auto& draw:frame.draws) {
            if(draw.clip){
                auto c=*draw.clip;auto a=ui.project({c[0],c[1]}),b=ui.project({c[0]+c[2],c[1]+c[3]});
                auto x=NSUInteger(std::clamp(std::floor(a.x),0.f,width)),y=NSUInteger(std::clamp(std::floor(a.y),0.f,height));
                auto right=NSUInteger(std::clamp(std::ceil(b.x),0.f,width)),bottom=NSUInteger(std::clamp(std::ceil(b.y),0.f,height));
                if(right<=x||bottom<=y)continue;
                [enc setScissorRect:MTLScissorRect{x,y,right-x,bottom-y}];clipped=true;
            }else if(clipped){[enc setScissorRect:MTLScissorRect{0,0,NSUInteger(width),NSUInteger(height)}];clipped=false;}
            if(draw.kind==bf::SpawnMenuDraw::Kind::Texture) {
                if(draw.corners){std::array<bf::V2,4> corners;for(unsigned i=0;i<4;++i)corners[i]={(*draw.corners)[i][0],(*draw.corners)[i][1]};
                    const auto& uv=draw.uv;quadPaint(corners,draw.rgba,{bf::V2{uv[0],uv[1]},bf::V2{uv[2],uv[1]},bf::V2{uv[2],uv[3]},bf::V2{uv[0],uv[3]}},draw.texture.empty()?whiteTexture:textureFor(draw.texture));
                }else paint(draw.rectangle,draw.rgba,draw.uv,draw.texture.empty()?whiteTexture:textureFor(draw.texture));
            }else {
                auto text=draw.localized?lexicon.at(draw.text):bf::menuUTF32(draw.text);
                auto r=draw.rectangle;if(!menuFonts.count(draw.font))throw std::runtime_error("Missing native menu font: "+draw.font);const auto& font=menuFonts.at(draw.font);
                const auto glyphs=font.layout(text,{r[0],r[1],r[2],r[3]},bf::menuTextAlignment(draw.style));
                const bool chat=draw.style=="BfChatListBox";
                if(chat)[enc setRenderPipelineState:menuChatPipeline];
                // Chat's original no-blend/alpha-test path is separate from the
                // ordinary BfTextNode outline. Keep each original offset kernel;
                // the existing flat UI projects depth priority as edge then fill.
                if(chat||draw.textOutline)for(const auto& offset:chat?bf::menuChatOutlineOffsets():bf::menuTextOutlineOffsets())for(const auto& glyph:glyphs) {
                    const auto& g=glyph.rectangle;paint({g.x+offset[0],g.y+offset[1],g.width,g.height},
                        {0,0,0,chat?draw.rgba[3]:1},glyph.uv,fontTextures.at(draw.font),font.luminanceAlpha,chat);
                }
                for(const auto& glyph:glyphs) {
                    const auto& g=glyph.rectangle;paint({g.x,g.y,g.width,g.height},draw.rgba,glyph.uv,fontTextures.at(draw.font),font.luminanceAlpha,chat);
                }
                if(chat)[enc setRenderPipelineState:menuPipeline];
            }
        }
        if(clipped)[enc setScissorRect:MTLScissorRect{0,0,NSUInteger(width),NSUInteger(height)}];
    };
    menuPointerDraws=0;
    const auto paintMenuPointer=[&]{
        if(menuPointerVisible&&ui.inViewport(menuMouse)){
            paint({menuMouse.x,menuMouse.y,20,20},{1,1,1,1},{0,0,1,1},textureFor("mouse_s2.tga"));++menuPointerDraws;
        }
    };
    if(monitorOnly){
        if(frameMonitor){
#include "client_frame_monitor.inc"
        }
#include "client_console_draw.inc"
        return;
    }
    if(frontFrame){
        const auto editNow=std::chrono::steady_clock::now();
        const float editDelta=std::chrono::duration<float>(editNow-frontEditPrevious).count();
        frontEditPrevious=editNow;
        for(auto& editor:frontEditors)editor->update(editDelta);
        paintFrame(*frontFrame);
        if(frontCaret&&frontFocusedEditor&&frontFocusedEditor->blink>=0&&focused){
            bf::SpawnMenuFrame caret;caret.draws.push_back(*frontCaret);paintFrame(caret);
        }
        if(!frontPlayingIntro)paintMenuPointer();
        return;
    }
    if(spawnCatalog.teamDeployment&&spawnMenu.visible&&jeepWorld&&
       jeepWorld->conquestState()&&jeepWorld->conquestState()->playing()){
        paintFrame([self menuFrame]);paintMenuPointer();return;
    }
    if(scoreboardHeld&&spawnMenu.visible&&jeepWorld&&jeepWorld->conquestState()&&jeepWorld->conquestState()->playing()){
        paintFrame([self scoreboardFrame]);return;
    }
    if([self showingRemoteResults]){
        auto result=remoteResultsScoreboard?[self scoreboardFrame]:[self remoteResultsFrame];
        [self prepareMenuFrameResources:result];paintFrame(result);
        return;
    }
    auto displayMap=spawnMap;
    displayMap.compactRightOffset=ui.rightGutter();
    auto alignMapScore=[&](bf::SpawnMenuFrame score){
        return bf::moveHudPanel(std::move(score),displayMap.horizontalOffset());
    };
    auto paintMap=[&](const bf::GameplayMapFrame& mapFrame){
        auto c=mapFrame.clip;auto a=ui.project({c[0],c[1]}),b=ui.project({c[0]+c[2],c[1]+c[3]});
        NSUInteger left=NSUInteger(std::clamp(std::floor(a.x),0.f,width)),top=NSUInteger(std::clamp(std::floor(a.y),0.f,height));
        NSUInteger right=NSUInteger(std::clamp(std::ceil(b.x),0.f,width)),bottom=NSUInteger(std::clamp(std::ceil(b.y),0.f,height));
        if(right>left&&bottom>top){[enc setScissorRect:MTLScissorRect{left,top,right-left,bottom-top}];
            for(const auto& draw:mapFrame.draws)quadPaint(draw.corners,draw.rgba,draw.uv,draw.solid?whiteTexture:[self ensureMenuTexture:draw.texture],false,draw.repeat);}
        [enc setScissorRect:MTLScissorRect{0,0,NSUInteger(width),NSUInteger(height)}];
    };
    auto shroudOutside=[&](const bf::SpawnMenuFrame& mask){
        if(mask.draws.empty())return;
        // Native widescreen policy: preserve the centered authored aperture's
        // aspect, extending its shroud with black outside the first mask.
        // Original picture painting keeps its UV extent; extrapolating it
        // with the clamp sampler repeats colored edge texels into long bands.
        const auto& r=mask.draws.front().rectangle;
        const auto topLeft=ui.unproject({0,0}),bottomRight=ui.unproject({width,height});
        const float left=std::max(topLeft.x,r[0]),top=std::max(topLeft.y,r[1]);
        const float right=std::min(bottomRight.x,r[0]+r[2]),bottom=std::min(bottomRight.y,r[1]+r[3]);
        auto black=[&](float x,float y,float w,float h){if(w>0&&h>0)paint({x,y,w,h},{0,0,0,1},{0,0,1,1},whiteTexture);};
        black(topLeft.x,topLeft.y,left-topLeft.x,bottomRight.y-topLeft.y);
        black(right,topLeft.y,bottomRight.x-right,bottomRight.y-topLeft.y);
        black(left,topLeft.y,right-left,top-topLeft.y);
        black(left,bottom,right-left,bottomRight.y-bottom);
    };
    auto damageFrame=[&](bool alive){
        bf::SpawnMenuView state;state.shown=spawnMenu.visible;state.alive=alive;state.numbers=damageHudNumbers;
        auto frame=damageHudProfile.paint(state);
        // A solid covering the authored canvas is a screen tint. The separate
        // directional pictures keep their menu transforms and proportions.
        const std::array<float,4> canvas{0,0,damageHudProfile.width,damageHudProfile.height};
        const auto topLeft=ui.unproject({0,0}),bottomRight=ui.unproject({width,height});
        for(auto& draw:frame.draws){
            if(draw.kind==bf::SpawnMenuDraw::Kind::Texture&&draw.texture.empty()&&!draw.clip&&!draw.corners&&draw.rectangle==canvas)
                draw.rectangle={topLeft.x,topLeft.y,bottomRight.x-topLeft.x,bottomRight.y-topLeft.y};
        }
        return frame;
    };
    auto paintScope=[&](const bf::ScopeHudView& scope){
        if(scope.eagleSniper){
            if(!scope.showCrossHair||scope.showPeriscope)return;
            auto picture=[&](float x,float y,float w,float h,std::array<float,4> uv,const std::string& name){
                const auto a=ui.unproject({x,y}),b=ui.unproject({x+w,y+h});
                paint({a.x,a.y,b.x-a.x,b.y-a.y},{1,1,1,1},uv,[self ensureMenuTexture:name]);
            };
            if(!scope.scopeIndex){
                picture(width*.5f-4,height*.5f-4,8,8,{0,1,1,0},scope.sightIcon);
            }else{
                // CE's HUD samples bottom-origin texture coordinates. The four
                // quads reflect a single authored mask around the physical viewport.
                const float w=width*.5f,h=height*.5f;
                picture(0,0,w,h,{0,1,1,0},scope.scopeIcon);
                picture(w,0,w,h,{1,1,0,0},scope.scopeIcon);
                picture(0,h,w,h,{0,0,1,1},scope.scopeIcon);
                picture(w,h,w,h,{1,0,0,1},scope.scopeIcon);
            }
            return;
        }
        const auto frame=hudProfile.paintScope(scope);shroudOutside(frame);
        for(const auto& draw:frame.draws)
            paint(draw.rectangle,draw.rgba,draw.uv,draw.texture.empty()?whiteTexture:[self ensureMenuTexture:draw.texture]);
    };
    auto paintArtillery=[&](const bf::SpawnMenuView& artillery){
        const auto artilleryFrame=artilleryProfile.paint(artillery);
        if(!artilleryFrame.draws.empty()){
            // The original direction bar paints its full-canvas binocular mask first.
            // Extend only a full-canvas backdrop into the native widescreen gutters.
            const auto& backdrop=artilleryFrame.draws.front();
            const auto& r=backdrop.rectangle;
            if(backdrop.kind==bf::SpawnMenuDraw::Kind::Texture&&!backdrop.corners&&
               r[0]<=0&&r[1]<=0&&r[0]+r[2]>=800&&r[1]+r[3]>=600)shroudOutside(artilleryFrame);
            paintFrame(artilleryFrame);
        }
    };
    if(remoteLevel){
        auto* world=remoteLevel->remoteWorld();auto* remotePlayer=world?world->localPlayer():nullptr;
        if(remotePlayer&&scoreboardHeld&&remoteLevel->menuStateReady()&&remoteLevel->menuPlayer().gameState==1){
            paintFrame([self scoreboardFrame]);return;
        }
        if(remotePlayer){auto local=world->localMapPlayer();
            remoteHud.nearFriendlyMine=local.nearFriendlyMine();
            if(local.kitType==3||local.kitType==4)for(const auto& [id,tag]:nameTags.players)if(tag.requesting(local.kitType)){
                const auto* caller=world->player(id);
                if(!caller||!caller->alive()||caller->team()!=local.team)continue;
                if(auto* object=caller->controlState().controlled;object&&!(object->flags&1))
                    local.requests.emplace_back(id,object->worldPosition());
            }
            bf::SpawnMenuView submarine;submarine.shown=spawnMenu.visible;submarine.alive=local.alive;submarine.numbers=submarineHudNumbers;
            const auto mask=submarineBeforeMapProfile.paint(submarine);shroudOutside(mask);paintFrame(mask);
            if(!spawnMenu.visible&&!remoteHud.occupied)paintScope(remoteHud.scope);
            if(world->scoutViewActive()&&!spawnMenu.visible){
                bf::SpawnMenuView artillery;artillery.numbers=artilleryNumbers;artillery.alive=remoteHud.alive;
                artillery.numbers["CrossHair/ScopeIndex"]=1;artillery.numbers["CrossHair/ShowCrossHair"]=artillery.alive;
                bf::bindArtilleryCameraHud(artillery,world->artillerySelection().timer(),bf::menuUTF8(lexicon.at("SCOUT")),world->selectedScoutName());
                paintArtillery(artillery);
            }
            if(auto icon=crosshair.paintMounted(remoteHud.crosshair,[self remoteCrosshairState],remoteHud.crosshairCameraMode))
                paint(icon->rectangle,icon->rgba,icon->uv,[self ensureMenuTexture:icon->texture]);
            paintMap(bf::paintGameplayMap(gameplayMapProfile,spawnMapProfile,displayMap,gameplayMap,local,spawnMenu.visible,
                remoteLevel->spawnGroups(),spawnMenu.chosenGroup,world->mapVehicles(local),scoutMapIcons,world->friendlyMapInfantry(),radarMapFrame));
            paintFrame(bf::alignHudEquipment(submarineHudProfile.paint(submarine),ui.rightGutter()));
            if(remoteHud.alive&&(remoteHud.occupied||remoteHud.heldKit||kitProfile.hasKit(remoteHud.team,remoteHud.kit))){
                // BfMenu::updateHud 0x41e3e0 uses the occupied station and the
                // direction actually rendered, including interpolated camera turns.
                remoteHud.turret=bf::vehicleTurretHud(remoteHud.vehicle,remoteHud.crosshairCameraMode,local.pose,forward);
                const auto frame=hudProfile.paint(remoteHud,kitProfile,false,ui.rightGutter());
                [self prepareMenuFrameResources:frame];paintFrame(frame);
            }
            if(!spawnMenu.visible){
                paintFrame(damageFrame(local.alive));
                if(local.alive&&remotePlayer->networkField19c()>0)
                    paintFrame([self hitIndicationFrame:remotePlayer->networkField19c() showCrosshair:world->localCameraShowsCrosshair() periscope:submarineHud.periscope]);
            }
            paintFrame([self combatWarningFrame:remoteCombatWarning.countdown() alive:local.alive]);
            paintFrame(bf::moveHudPanel(radioMenuProfile.paint([self radioMenuView]),-ui.rightGutter()));
            paintFrame([self remoteMenuFrame]);
            paintFrame(alignMapScore([self remoteScoreFrame]));
            paintFrame(alignMapScore([self roundClockFrame]));
            bf::SpawnMenuView messages;messages.numbers=messageProfile.numericDefaults();messages.alive=local.alive;
            messages.shown=spawnMenu.visible;messages.team=local.team;
            const auto flag=[&](int team){auto found=spawnMapProfile.teams.find(team);
                return found==spawnMapProfile.teams.end()?std::string{}:found->second.teamFlagIcon;};
            conquestMessages.bind(messages,conquestRoundText,flag(2),flag(1));
            messages.lists.at("Chat/ChatMessages").horizontalOffset=-ui.rightGutter();paintFrame(messageProfile.paint(messages));
            if(!remoteServerMessage.empty()){
                messages.numbers=remoteBannerNumbers;messages.strings["ServerMessage/ServerMessage"]=remoteServerMessage;
                paintFrame(bf::moveHudPanel(remoteBannerProfile.paint(messages),-ui.rightGutter()));
            }
            if(remoteVotes.active()){
                auto keyName=[&](const char* action){
                    return bf::frontControlKeyLabel(gameplayBindings.input({"Common",action,0,0}),&lexicon);
                };
                const auto text=remoteVotes.text(clientSystemClock.getExactTime(),lexicon,keyName("c_PIVoteYes"),keyName("c_PIVoteNo"),
                    [&](uint8_t id){auto* player=world->player(id);return player?player->identity().name():std::string{};});
                if(!text.empty()){
                    bf::SpawnMenuView vote;vote.shown=spawnMenu.visible;vote.team=local.team;vote.alive=local.alive;
                    vote.numbers=remoteVoteProfile.numericDefaults();vote.numbers["Scoreboard/ShowVoteMessageIngame"]=1;
                    vote.strings["Scoreboard/VoteMessageIngame"]=text;paintFrame(remoteVoteProfile.paint(vote));
                }
            }
            paintFrame(bf::moveHudPanel(ingameChat.paint(messages,menuFonts),-ui.rightGutter()));
            if(radioWheel.open)paintFrame(radioWheel.paint(radioControls,[self radioContext],radioWheelFont));
            if(spawnMenu.visible)paintMenuPointer();
        }return;
    }
    if(infantryEncounter){
        if(infantryEncounter->humanControlled()&&infantryEncounter->actor(0).player.alive){
            const auto health=[self healthHudWithForward:forward];
            const auto* item=infantryEncounter->actor(0).hand.inventory->selectedItem();
            if(item)if(auto icon=crosshair.paintMounted(handCrosshairs.at(bf::canonical(item->definition().name)),
                    bf::CrosshairState{bf::CrosshairType::None,true,false,true,health.scope.scopeIndex},0))
                paint(icon->rectangle,icon->rgba,icon->uv,textureFor(icon->texture));
            if(objectiveMapProfile){
                const auto& owner=infantryEncounter->actor(0);
                bf::GameplayMapPlayer local;local.hasControlObject=true;local.alive=owner.player.alive;
                local.onFoot=true;local.team=owner.player.team;local.pose=owner.soldier()->state().object.worldTransform();
                paintMap(bf::paintGameplayMap(gameplayMapProfile,objectiveMapProfile->withConquest(*infantryEncounter->objectiveGame()),
                    displayMap,objectiveMap,local,false));
            }
            paintFrame(hudProfile.paint(health,kitProfile,true,ui.rightGutter()));
        }
        return;
    }
    const auto scope=[self scopeHud];
    if(eagleHud&&jeepWorld&&physicsPreview&&(!jeepWorld->conquestState()||jeepWorld->conquestState()->playing())){
#include "viewer_eagle_hud.inc"
        return;
    }
    bf::SpawnMenuView submarine;submarine.shown=spawnMenu.visible;submarine.alive=physicsPreview&&!physicsPreview->dead();submarine.numbers=submarineHudNumbers;
    const auto submarineMask=submarineBeforeMapProfile.paint(submarine);
    shroudOutside(submarineMask);paintFrame(submarineMask);
    paintScope(scope);
    if(!jeepWorld->conquestState()||jeepWorld->conquestState()->playing()){
        bf::SpawnMenuView artillery;artillery.numbers=artilleryNumbers;artillery.shown=spawnMenu.visible;artillery.alive=jeepWorld->playerState().alive;
        artillery.numbers["CrossHair/ScopeIndex"]=jeepWorld->artilleryScopeActive()?1:0;
        artillery.numbers["CrossHair/ShowCrossHair"]=artillery.alive&&!spawnMenu.visible;
        std::string scoutName;
        for(const auto& camera:jeepWorld->scoutCameras())if(camera.identity==jeepWorld->artillerySelection().selected())
            if(const auto* record=personalScores.player(camera.player))scoutName=record->name;
        bf::bindArtilleryCameraHud(artillery,jeepWorld->artillerySelection().timer(),bf::menuUTF8(lexicon.at("SCOUT")),scoutName);
        paintArtillery(artillery);
    }
    if(physicsPreview&&!physicsPreview->dead()&&!spawnMenu.visible&&jeepWorld->driving()) {
        const auto& definition=mountedCrosshairs.at({*jeepWorld->drivenModel(),*jeepWorld->occupiedControlNode()});
        if(auto icon=crosshair.paintMounted(definition,{},int(jeepWorld->vehicleCameraMode())))
            paint(icon->rectangle,icon->rgba,icon->uv,textureFor(icon->texture));
    }
    if(physicsPreview&&!physicsPreview->dead()&&!spawnMenu.visible&&!jeepWorld->driving())
        if(auto* inventory=jeepWorld->soldierInventory())if(auto* item=inventory->selectedItem())
            if(auto icon=crosshair.paintMounted(handCrosshairs.at(bf::canonical(item->definition().name)),
                bf::CrosshairState{bf::CrosshairType::None,true,false,true,scope.scopeIndex},0))
                paint(icon->rectangle,icon->rgba,icon->uv,textureFor(icon->texture));
    bf::GameplayMapPlayer local;local.hasControlObject=true;local.alive=jeepWorld->playerState().alive;
    local.onFoot=!jeepWorld->driving();local.team=jeepWorld->playerState().team;
    local.pose=jeepWorld->controlledObjectWorld(*physicsPreview);
    if(auto model=jeepWorld->drivenModel()){
        if(vehicleMapIcons.count(*model))local.vehicleIcon=vehicleMapIcons.at(*model);
        if(const auto* crew=jeepWorld->mapVehicleOccupant(*model))local.vehicleIconPlayer=crew->player.id;
        local.vehicleIconPose=jeepWorld->dynamics(*model).graph.nodes.front()->object.worldTransform();
        const auto& root=jeepWorld->modelDefinition(*model).nodes.front();
        local.vehicleIconSize=root.properties.count("setminimapiconsize")?int(root.scalar("setminimapiconsize")):16;
    }
    if(const auto* inv=jeepWorld->soldierInventory();inv&&inv->kit()&&local.onFoot)local.kitType=bf::originalAiKitType(inv->kit()->type);
    local.friendlyMines=jeepWorld->friendlyMinePositions();
    local.vehicleViewDistance=fog.viewDistance; // Local-host RenderView admission.
    if(auto model=jeepWorld->drivenModel())if(auto control=jeepWorld->occupiedControlNode())
        if(const auto* sub=jeepWorld->dynamics(*model).submarineState(*control))local.submarinePosition=sub->settings.position;
    const auto mapVehicles=[self mapVehicles];
    const auto* game=jeepWorld->conquestState();
    auto currentMap=game?spawnMapProfile.withConquest(*game):spawnMapProfile;
    if(localCtf)for(const auto& base:localCtf->bases()){
        const auto& flagIcon=currentMap.teams.at(base.team).teamFlagIcon;
        const bool home=base.state==bf::CaptureTheFlag::Base::State::Home;
        currentMap.controlPoints.push_back({base.name,{},home?flagIcon:currentMap.controlPointIcon(base.team,false),
            base.pole.columns[3].xyz,base.team,-1,false});
        if(!home)
            currentMap.controlPoints.push_back({base.flag,{},flagIcon,
                base.world.columns[3].xyz,base.team});
    }
    if(royale)currentMap.controlPoints.clear();
    std::vector<bf::GameplayMapInfantry> otherInfantry;
    if(wakeRoster)for(size_t i=0;i<wakeRoster->botCount();++i){
        const auto& bot=wakeRoster->bot(i);
        const auto* actor=bot.soldier();
        if(!bot.player.alive||!actor||bot.controlledObject()!=&actor->state().object)continue;
        const auto* armor=actor->obstacleArmor();
        if(armor&&armor->hitpoints==0)continue;
        if(royale&&bot.player.side()!=jeepWorld->playerState().side())continue;
        otherInfantry.push_back({bot.player.team,actor->state().object.worldTransform(),bot.player.id});
    }
    auto mapFrame=bf::paintGameplayMap(gameplayMapProfile,currentMap,displayMap,gameplayMap,local,spawnMenu.visible,
        jeepWorld->spawnMenuGroups(),spawnMenu.chosenGroup,mapVehicles,scoutMapIcons,otherInfantry,radarMapFrame);
    if(royale){ // the circles, over the map and under nothing
        bf::royaleMapZone(mapFrame,displayMap,gameplayMap,gameplayMap.expanded(spawnMenu.visible),royale->view(),[self royaleMe]);
    }
    paintMap(mapFrame);
    auto health=[self healthHudWithForward:forward];
    health.nearFriendlyMine=local.nearFriendlyMine();
    auto frame=[self menuFrame];
    const auto submarineFrame=bf::alignHudEquipment(submarineHudProfile.paint(submarine),ui.rightGutter());
    frame.draws.insert(frame.draws.begin(),submarineFrame.draws.begin(),submarineFrame.draws.end());
    auto hurt=damageFrame(local.alive);frame.draws.insert(frame.draws.end(),hurt.draws.begin(),hurt.draws.end());
    if(jeepWorld->localHitIndicationTime>0&&local.alive&&!spawnMenu.visible){
        const bool showCrosshair=!(walker&&walker->occupied)&&(!jeepWorld->driving()||int(jeepWorld->vehicleCameraMode())==0||int(jeepWorld->vehicleCameraMode())==3);
        auto marks=[self hitIndicationFrame:jeepWorld->localHitIndicationTime showCrosshair:showCrosshair periscope:submarineHud.periscope];
        frame.draws.insert(frame.draws.end(),marks.draws.begin(),marks.draws.end());
    }
    health.showWinch=jeepWorld->controlledWinch()!=nullptr;
    auto hud=hudProfile.paint(health,kitProfile,false,ui.rightGutter());
    if(!(walker&&walker->occupied)){
        frame.draws.insert(frame.draws.end(),hud.draws.begin(),hud.draws.end());
    }
    if(gamePaused&&!radioWheelFont.empty()){ // the original's own word for it
        bf::SpawnMenuDraw notice;notice.kind=bf::SpawnMenuDraw::Kind::Text;notice.rectangle={0,280,800,30};notice.style="CenterAlignedStyle";
        notice.font=radioWheelFont;notice.textOutline=true;notice.rgba={1,1,1,1};
        if(auto word=lexicon.find("GAME_PAUSE"))notice.text=bf::menuUTF8(*word);else notice.text="PAUSE";
        frame.draws.push_back(std::move(notice));
    }
    if(local.alive&&!spawnMenu.visible)if(const auto* w=jeepWorld->controlledWinch()){
        const auto& node=jeepWorld->modelDefinition(w->model).nodes[w->node];
        // The retail HUD publishes visible link count and elapsed hookup time.
        const bool acquiring=w->timeLeft!=w->hookTime;
        const bool ready=w->timeLeft<=std::numeric_limits<float>::epsilon();
        bf::SpawnMenuView state;state.numbers={{"ShowWinch",1},{"ShowGreenWinchLight",acquiring&&ready},
            {"ShowRedWinchLight",acquiring&&!ready},{"WinchRopeLength",float(w->joints.empty()?0:w->joints.size()-1)},
            {"MaxWinchRopeLength",node.scalar("nbrlinks")},{"WinchTimeLeft",w->hookTime-w->timeLeft},
            {"MaxWinchTimeLeft",w->hookTime}};
        auto gauge=bf::moveHudPanel(winchHudProfile.paint(state),ui.rightGutter());
        frame.draws.insert(frame.draws.end(),gauge.draws.begin(),gauge.draws.end());
    }
#include "client_extension_hud.inc"
#include "client_extension_flight.inc"
    if(const auto* game=jeepWorld->conquestState()) {
        bf::SpawnMenuView score;score.numbers=conquestHudNumbers;score.alive=local.alive;score.team=local.team;score.shown=spawnMenu.visible;
        bf::bindConquestHud(score,*game,spawnMapProfile.teams.at(2).teamFlagIcon,spawnMapProfile.teams.at(1).teamFlagIcon,scoreHudFullscreen,conquestFeedback.blink());
        spawnMapProfile.bindTicketPictures(score);
        auto tickets=alignMapScore(conquestHudProfile.paint(score));if(!royale)frame.draws.insert(frame.draws.end(),tickets.draws.begin(),tickets.draws.end());
        auto clock=alignMapScore([self roundClockFrame]);
        frame.draws.insert(frame.draws.end(),clock.draws.begin(),clock.draws.end());
        bf::SpawnMenuView messages;messages.numbers=messageProfile.numericDefaults();messages.alive=local.alive;messages.shown=spawnMenu.visible;
        conquestMessages.bind(messages,conquestRoundText,spawnMapProfile.teams.at(2).teamFlagIcon,spawnMapProfile.teams.at(1).teamFlagIcon);
        messages.lists.at("Chat/ChatMessages").horizontalOffset=-ui.rightGutter();
        auto notices=messageProfile.paint(messages);frame.draws.insert(frame.draws.end(),notices.draws.begin(),notices.draws.end());
    }
    bf::SpawnMenuView chat;chat.shown=spawnMenu.visible;chat.alive=local.alive;chat.team=local.team;
    const auto chatFrame=bf::moveHudPanel(ingameChat.paint(chat,menuFonts),-ui.rightGutter());
    frame.draws.insert(frame.draws.end(),chatFrame.draws.begin(),chatFrame.draws.end());
    const auto warningFrame=[self combatWarningFrame:jeepWorld->combatAreaState().warningSeconds(jeepWorld->combatAreaSettings()) alive:local.alive];
    frame.draws.insert(frame.draws.end(),warningFrame.draws.begin(),warningFrame.draws.end());
    const bool instruments=walker&&walker->occupied&&modHudImages.count("PilotInstruments");
    if(!instruments||radioControls.category!=0){
        auto radioFrame=bf::moveHudPanel(radioMenuProfile.paint([self radioMenuView]),-ui.rightGutter());
        frame.draws.insert(frame.draws.end(),radioFrame.draws.begin(),radioFrame.draws.end());
    }
    if(royale&&(!game||game->playing()))[self addRoyaleWords:frame map:mapFrame.clip];
    if(const auto* game=jeepWorld->conquestState())if(!game->playing())frame=[self menuFrame];
    if(scoreboardHeld&&game&&game->playing()){
        auto board=[self scoreboardFrame];frame.draws.insert(frame.draws.end(),board.draws.begin(),board.draws.end());
    }
    if(collectibles&&local.alive&&!spawnMenu.visible&&!scoreboardHeld&&(!game||game->playing())){
        std::string label;
        if(const auto model=jeepWorld->drivenModel()){
            if(auto* mobile=dynamic_cast<bf::PassiveVehiclePhysics*>(&jeepWorld->dynamics(*model)))
                if(const auto fuel=mobile->importedFuel())label="Fuel "+std::to_string(std::lround(*fuel*100.f))+"%";
        }else if(const auto* supply=collectibles->selectedSupply()){
            label=supply->message.compare(0,10,"Picked up ")==0?supply->message.substr(10):supply->itemName;
            label+="  [Return]";
        }
        if(!label.empty()){
            bf::SpawnMenuDraw draw;
            draw.kind=bf::SpawnMenuDraw::Kind::Text;draw.text=std::move(label);draw.font=radioWheelFont;
            draw.style="Style";draw.textOutline=true;draw.rectangle={12-ui.rightGutter(),499,250,20};
            frame.draws.push_back(std::move(draw));
        }
    }
    paintFrame(frame);
    if(instruments&&!spawnMenu.visible&&!scoreboardHeld&&!gameplayMap.fullscreen&&(!game||game->playing())){
#include "client_pilot_hud.inc"
    }
    if(vehicleMusic.visible()&&modExtensions&&!spawnMenu.visible&&!scoreboardHeld){
        if(modHudImages.count("TapeFace")){
#include "client_tape_hud.inc"
        }else{
#include "client_vehicle_music_hud.inc"
        }
    }
    if(provingGround&&physicsPreview&&jeepWorld&&local.alive&&!spawnMenu.visible&&!scoreboardHeld&&!gameplayMap.fullscreen){
        auto& guide=*provingGround;
        if(!guide.searching&&!jeepWorld->driving()&&CACurrentMediaTime()>=rangeSelectedUntil)
            guide.selected=guide.nearest(physicsPreview->state().object.worldPosition());
        const auto& entry=guide.entries[guide.selected];
        const auto driven=jeepWorld->drivenModel();
        const auto* inventory=jeepWorld->soldierInventory();
        std::string title=driven?"Vehicle   "+jeepWorld->modelDefinition(*driven).name:
            entry.section+"   "+entry.name+"    "+std::to_string(guide.selected+1)+" / "+std::to_string(guide.entries.size());
        std::string sub;
        if(inventory&&inventory->kit()){
            sub=inventory->kit()->name;
            if(auto* item=inventory->selectedItem())sub+="  /  "+item->definition().name;
        }
        std::string hint=driven?"Leave vehicle to browse":"[  ]  Browse     Shift + [  ]  Section     /  Find";
        if(guide.searching){
            title="Find by name or number    "+guide.query+"_";
            auto match=guide.match();
            sub=match?std::to_string(*match+1)+"   "+guide.entries[*match].name:guide.query.empty()?"":"No match";
            hint="Return  Visit       Escape  Cancel";
        }
        bf::SpawnMenuFrame panel;
        bf::SpawnMenuDraw bg;bg.rectangle={120,512,560,65};bg.rgba={.045f,.06f,.035f,.81f};panel.draws.push_back(bg);
        for(int i=0;i<3;++i){
            bf::SpawnMenuDraw line;line.kind=bf::SpawnMenuDraw::Kind::Text;line.font=radioWheelFont;
            line.text=i==2?hint:i?sub:title;line.style="CenterAlignedStyle";line.textOutline=true;
            line.rectangle={120,516.f+19*i,560,20};panel.draws.push_back(line);
        }
        paintFrame(panel);
    }
    if(walker&&physicsPreview&&!spawnMenu.visible&&!ingameChat.active()&&!radioWheel.open&&
       ((walker->occupied&&!modHudImages.count("PilotInstruments"))||walker->nearby(*physicsPreview))){
        const bool pilot=walker->occupied;
        bf::SpawnMenuFrame panel;
        bf::SpawnMenuDraw bg;bg.rectangle={220,518,360,24};bg.rgba={.025f,.055f,.06f,.84f};panel.draws.push_back(bg);
        bg.rgba={1,.31f,.095f,1};bg.rectangle={220,518,4,24};panel.draws.push_back(bg);
        bf::SpawnMenuDraw line;line.kind=bf::SpawnMenuDraw::Kind::Text;line.font=radioWheelFont;
        line.style="CenterAlignedStyle";line.textOutline=true;line.rectangle={225,522,350,18};
        line.text=pilot?std::string(walker->blocked?"LIMIT   ":"SYNC   ")+
            std::to_string(int(simd_length(walker->velocity)*3.6f))+" km/h     C  View     E  Exit":"E    Enter "+walker->caption;
        panel.draws.push_back(line);paintFrame(panel);
    }
    if(radioWheel.open)paintFrame(radioWheel.paint(radioControls,[self radioContext],radioWheelFont));
    if(spawnMenu.visible)paintMenuPointer();
}
- (void)visitRangeSelection {
    if(!provingGround||demoReader||remoteWorld||!jeepWorld||!physicsPreview||
       !jeepWorld->playerState().alive||physicsPreview->seated())return;
    const auto& entry=provingGround->entries.at(provingGround->selected);
    auto p=entry.position;
    auto forward=physicsPreview->cameraWorld().columns[2].xyz;
    forward.y=0;
    const float distance=entry.section=="Scenery"?26:entry.section.find("Ships")!=std::string::npos?14:entry.section=="Kit"?.35f:8;
    p-=(simd_length_squared(forward)>.0001f?simd_normalize(forward):bf::V3{0,0,1})*distance;
    p.y=std::max(terrain.heightAt(p.x,p.z),terrain.waterLevel)+1.1f;
    auto pose=physicsPreview->state().object.worldTransform();pose.columns[3].xyz=p;
    physicsPreview->relocateLiving(pose);physicsPreview->resetServerVehicleExitPhysics();
    physicsPreview->setPhysicsAwake();
    rangeSelectedUntil=CACurrentMediaTime()+4;
}
- (void)toggleWalking {
    [self clearWakeRoster];
    [self resetVehicleAudio];
    physicsPreview.reset();jeepWorld.reset();previewProblem.clear();
    walking=!walking;keys.clear();jumpRequested=false;pendingControls={};pendingSeat=0;pendingItemScroll=0;player.resetMotion();previous=std::chrono::steady_clock::now();
    if(walking) {
        // Start beside the eastern village on Wake, avoiding the lagoon.
        player.resetPose();player.feet={extent*0.65f,0,extent*0.60f};player.feet.y=std::max(terrain.heightAt(player.feet.x,player.feet.z),sea);player.verticalSpeed=0;player.grounded=true;
        yaw=-1.57f;pitch=-0.05f;
    } else {yaw=bf::mapOverviewYaw;pitch=0.95f;distance=extent*1.1f;}
    [self updateStatus];
}
// A DDS texture of the world (objects, scenery, vehicles, soldiers) within the device's size limit,
// handed to the GPU as BC blocks where it samples them directly. Unpacked, fileMipmaps keeps each
// caller's old behaviour: the file's own mip levels, or the GPU's from the first level.
- (id<MTLTexture>)worldTexture:(const bf::Bytes&)bytes fileMipmaps:(BOOL)fileMipmaps {
    uint32_t limit=textureLimit;
#if TARGET_OS_IPHONE
    if(textureBudget)limit=textureBudget->limitFor(openbf42MemoryLeft());
#endif
    id<MTLTexture> texture=nil;
    if(compressedTextures)if(@available(iOS 16.4,*))if(const auto blocks=bf::compressedDDS(bytes,limit)) { // BC formats: iOS 16.4
        const MTLPixelFormat formats[]={MTLPixelFormatBC1_RGBA,MTLPixelFormatBC2_RGBA,MTLPixelFormatBC3_RGBA};
        const uint32_t blockBytes=blocks->format==bf::BlockFormat::BC1?8:16;
        auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:formats[int(blocks->format)] width:blocks->width height:blocks->height mipmapped:YES];
        td.mipmapLevelCount=blocks->levels.size();td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead;
        texture=[device newTextureWithDescriptor:td];bf::demand(texture!=nil,"Cannot allocate compressed texture");
        uint32_t w=blocks->width,h=blocks->height;
        for(size_t level=0;level<blocks->levels.size();++level,w=std::max(w/2,1u),h=std::max(h/2,1u))
            [texture replaceRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:level withBytes:blocks->levels[level].data() bytesPerRow:std::max(1u,(w+3)/4)*blockBytes];
    }
    if(!texture&&fileMipmaps) {
        const auto levels=bf::decodeDDSMipmaps(bytes,limit);
        if(levels.size()>1){ // a file with one level gets the GPU's below
        const auto& first=levels.front();
        auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:first.width height:first.height mipmapped:YES];
        td.mipmapLevelCount=levels.size();td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead;
        texture=[device newTextureWithDescriptor:td];bf::demand(texture!=nil,"Cannot allocate original model texture");
        for(size_t level=0;level<levels.size();++level)
            [texture replaceRegion:MTLRegionMake2D(0,0,levels[level].width,levels[level].height) mipmapLevel:level withBytes:levels[level].rgba.data() bytesPerRow:levels[level].width*4];
        }
    }
    if(!texture) {
        const auto image=bf::decodeDDS(bytes,limit);
        auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:image.width height:image.height mipmapped:YES];
        td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead;
        texture=[device newTextureWithDescriptor:td];if(!texture)throw std::runtime_error("Cannot allocate texture");
        [texture replaceRegion:MTLRegionMake2D(0,0,image.width,image.height) mipmapLevel:0 withBytes:image.rgba.data() bytesPerRow:image.width*4];
        auto command=[queue commandBuffer];auto blit=[command blitCommandEncoder];
        [blit generateMipmapsForTexture:texture];[blit endEncoding];[command commit];[command waitUntilCompleted];
        if(command.status==MTLCommandBufferStatusError)throw std::runtime_error("Texture mip generation failed");
    }
    textureBytes+=texture.allocatedSize;++worldTextureCount;
    return texture;
}
- (id<MTLTexture>)materialTexture:(const std::string&)path {
    if(auto it=materialTextures.find(path);it!=materialTextures.end())return it->second;
    const auto data=modelAssets->read(path);
    if(std::filesystem::path(bf::canonical(path)).extension()!=".tga"){ // within the device's texture limit
        auto texture=[self worldTexture:data fileMipmaps:YES];texture.label=[NSString stringWithUTF8String:path.c_str()];
        materialTextures.emplace(path,texture);return texture;
    }
    const std::vector<bf::Image> levels{bf::decodeMenuTGA(data)};
    const auto& first=levels.front();
    auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
        width:first.width height:first.height mipmapped:YES];
    if(levels.size()>1)td.mipmapLevelCount=levels.size();
    td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead;
    auto texture=[device newTextureWithDescriptor:td];
    bf::demand(texture!=nil,"Cannot allocate material texture");
    texture.label=[NSString stringWithUTF8String:path.c_str()];
    for(size_t i=0;i<levels.size();++i){
        const auto& level=levels[i];
        [texture replaceRegion:MTLRegionMake2D(0,0,level.width,level.height) mipmapLevel:i withBytes:level.rgba.data() bytesPerRow:level.width*4];
    }
    if(levels.size()==1 && td.mipmapLevelCount>1){
        auto command=[queue commandBuffer];auto blit=[command blitCommandEncoder];
        [blit generateMipmapsForTexture:texture];[blit endEncoding];[command commit];[command waitUntilCompleted];
        bf::demand(command.status!=MTLCommandBufferStatusError,"Material texture mip generation failed");
    }
    materialTextures.emplace(path,texture);return texture;
}
- (void)configureNormalMaterial:(DrawBatch&)draw part:(const bf::MeshPart&)part {
    draw.normalTexture=[self materialTexture:part.normalMap];
    if(!part.glossMap.empty())draw.glossTexture=[self materialTexture:part.glossMap];
    draw.materialDiffuse=part.materialDiffuse;draw.normalAmbient=part.materialAmbient;
    draw.normalEmissive=part.selfIllum;draw.materialSpecular=part.materialSpecular;
    draw.materialSpecularPower=part.materialSpecularPower;draw.lightingSpecular=part.lightingSpecular;
}
- (void)loadMeshBatches:(const std::map<std::string,bf::Mesh>&)meshes {
    for(const auto& [name,mesh]:meshes) {
        if(vehicleBatches.count(name))continue;
        // A loaded collision-only StandardMesh has zero render blocks. Retain
        // its empty batch list so drawing emits nothing while its geometry
        // remains available to the independent collision interface.
        vehicleBatches.emplace(name,std::vector<DrawBatch>{});
        for(const auto& part:mesh.parts) {
            if(part.indices.empty())continue;
            std::vector<Vertex> data;data.reserve(part.vertices.size());
            bf::demand(!part.vertices.empty(),"Indexed render part requires vertices");
            bf::GeometryBounds rigidBounds{part.vertices.front().position,part.vertices.front().position};
            for(const auto& vertex:part.vertices) {
                rigidBounds.minimum=simd_min(rigidBounds.minimum,vertex.position);
                rigidBounds.maximum=simd_max(rigidBounds.maximum,vertex.position);
                // Opaque/animated materials retain the earlier preview light.
                // The transparent material shader replaces this baked color.
                float light=part.lighting?.5f+.5f*std::max(0.f,dot(vertex.normal,normalize(float3{-.5f,1,.4f}))):1.f;
                const auto color=part.defaultShader?float4{defaultModelColor.x,defaultModelColor.y,defaultModelColor.z,1}:float4{light,light,light,1};
                data.push_back({{vertex.position.x,vertex.position.y,vertex.position.z,1},color,{vertex.uv.x,vertex.uv.y,0,0},{0,0,0,0}});
            }
            if(!part.defaultShader&&!part.texture.empty()&&!vehicleTextures.count(part.texture))
                vehicleTextures[part.texture]=[self materialTexture:part.texture];
            DrawBatch draw;draw.rigidBounds=rigidBounds;
            if(hasMeshNormalFrame(part)){
                [self configureNormalMaterial:draw part:part];
                std::vector<NormalMapBasis> axes;axes.reserve(data.size());
                appendNormalFrames(axes,part,matrix_identity_float4x4);
                draw.normalFrame=uploadNormalFrames(device,axes);
            }
            const auto paint=bf::canonical(part.texture);
            draw.trackBelt=std::filesystem::path(paint).filename()=="larvband.dds";
            draw.canopyGlass=paint.find("glass")!=std::string::npos||paint.find("window")!=std::string::npos||paint.find("canopy")!=std::string::npos;
            draw.texture=part.defaultShader||part.texture.empty()?whiteTexture:vehicleTextures.at(part.texture);draw.count=part.indices.size();
            draw.transparent=part.transparent;draw.depthWrite=part.depthWrite;draw.twoSided=part.twoSided;
            draw.alphaTest=part.alphaTest;draw.alphaTestRef=part.alphaTestRef;draw.environmentMap=part.environmentMap;
            draw.directionalLighting=directionalMeshLighting&&vehicleModels.meshes.count(name)&&part.lighting&&!part.defaultShader&&!part.transparent&&!part.environmentMap;
            draw.originalTransparentLighting=part.standardMaterial&&part.transparent&&part.lighting;
            draw.lightingSpecular=part.lightingSpecular;draw.materialDiffuse=part.materialDiffuse;
            draw.materialSpecular=part.materialSpecular;draw.materialSpecularPower=part.materialSpecularPower;
            if(part.environmentMap||draw.originalTransparentLighting||draw.directionalLighting){std::vector<float4> normals;normals.reserve(part.vertices.size());
                for(const auto& vertex:part.vertices)normals.push_back(float4{vertex.normal.x,vertex.normal.y,vertex.normal.z,0});
                draw.normals=[device newBufferWithBytes:normals.data() length:normals.size()*sizeof(float4) options:MTLResourceStorageModeShared];
                bf::demand(draw.normals!=nil,"Cannot allocate original environment normals");}
            draw.vertices=[device newBufferWithBytes:data.data() length:data.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
            draw.indices=[device newBufferWithBytes:part.indices.data() length:part.indices.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
            bf::demand(draw.vertices&&draw.indices,"Cannot allocate original model geometry");
            vehicleBatches[name].push_back(draw);
        }
    }
}
// One layer for each building that has baked light, by its place in the scene.
- (std::map<size_t,int>)loadObjectLightmaps:(bf::Vfs&)assets terrain:(const bf::Terrain&)t {
    std::map<size_t,int> layers;objectLightmaps=lightmapPalette=nil;
#if TARGET_OS_IPHONE
    if(!openbf42ObjectLightmaps()||directionalMeshLighting||night)return layers;
    auto prefix=bf::canonical(t.prefix);if(prefix.empty()||prefix.back()!='/')prefix+='/';
    const auto base=prefix+"objectlightmaps/palette";const bool pal=assets.contains(base+".pal");
    if(!pal&&!assets.contains(base+".act"))return layers;
    const auto colors=bf::decodeLightmapPalette(assets.read(base+(pal?".pal":".act")),pal);if(colors.empty())return layers;
    constexpr int size=256;constexpr size_t most=512;std::vector<std::vector<uint8_t>> maps;std::map<std::string,int> loaded;
    for(size_t i=0;i<scene.instances.size()&&maps.size()<most;++i){
        const auto& instance=scene.instances[i];if(instance.moving||!scene.meshes.at(instance.mesh).objectLightmap)continue;
        const auto at=instance.matrix.columns[3];const auto file=bf::objectLightmapFile(prefix,instance.geometry,at.x,at.y,at.z);
        if(const auto found=loaded.find(file);found!=loaded.end()){if(found->second>=0)layers[i]=found->second;continue;}
        loaded[file]=-1;if(!assets.contains(file))continue;
        auto map=bf::decodeObjectLightmap(assets.read(file),size);if(map.empty())continue;
        layers[i]=loaded[file]=int(maps.size());maps.push_back(std::move(map));
    }
    if(maps.empty())return layers;
    auto description=[MTLTextureDescriptor new];description.textureType=MTLTextureType2DArray;description.pixelFormat=MTLPixelFormatR8Unorm;
    description.width=description.height=size;description.arrayLength=maps.size();description.usage=MTLTextureUsageShaderRead;
    objectLightmaps=[device newTextureWithDescriptor:description];
    lightmapPalette=[device newTextureWithDescriptor:[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:256 height:1 mipmapped:NO]];
    if(!objectLightmaps||!lightmapPalette){objectLightmaps=lightmapPalette=nil;return {};} // light is optional, the map is not
    for(size_t n=0;n<maps.size();++n)
        [objectLightmaps replaceRegion:MTLRegionMake2D(0,0,size,size) mipmapLevel:0 slice:n withBytes:maps[n].data() bytesPerRow:size bytesPerImage:size*size];
    [lightmapPalette replaceRegion:MTLRegionMake2D(0,0,256,1) mipmapLevel:0 withBytes:colors.data() bytesPerRow:1024];
    std::cout<<"Object lightmaps: "<<maps.size()<<" layers for "<<layers.size()<<" buildings"<<std::endl;
#else
    (void)assets;(void)t;
#endif
    return layers;
}
- (SoldierPartDraw)soldierBuffers:(const bf::Mesh&)mesh name:(const std::string&)name {
    if(!vehicleBatches.count(name))[self loadMeshBatches:std::map<std::string,bf::Mesh>{{name,mesh}}];
    SoldierPartDraw draw;draw.batches=vehicleBatches.at(name);
    // The legacy transparent-lighting path still uses its unposed normals.
    // Normal-mapped materials have their own animated per-instance basis.
    for(auto& batch:draw.batches)batch.originalTransparentLighting=false;
    for(size_t p=0;p<mesh.parts.size();++p) {
        const auto& part=mesh.parts[p];if(part.indices.empty())continue;
        const auto* first=static_cast<const Vertex*>([draw.batches.at(draw.parts.size()).vertices contents]);
        PosedNormalCache::attach(draw.batches.at(draw.parts.size()),part);
        draw.parts.push_back(p);draw.vertices.emplace_back(first,first+part.vertices.size());
    }
    return draw;
}
- (void)updateSoldierBuffers:(SoldierPartDraw&)draw mesh:(const bf::Mesh&)mesh {
    [self updateSoldierBuffers:draw mesh:mesh textureOffsetU:0];
}
- (void)updateSoldierBuffers:(SoldierPartDraw&)draw mesh:(const bf::Mesh&)mesh textureOffsetU:(float)offset {
    if(draw.buffers.size()!=draw.parts.size())draw.buffers.resize(draw.parts.size());
    for(size_t b=0;b<draw.parts.size();++b) {
        const auto& part=mesh.parts[draw.parts[b]];auto& data=draw.vertices[b];
        bf::demand(data.size()==part.vertices.size(),"Soldier mesh topology changed during animation");
        for(size_t v=0;v<data.size();++v){
            data[v].position.xyz=part.vertices[v].position;
            data[v].uv.x=part.vertices[v].uv.x-offset;
        }
        const size_t length=data.size()*sizeof(Vertex);
        auto buffer=draw.buffers[b].next(gpuFrameClock,[&]{return [device newBufferWithLength:length options:MTLResourceStorageModeShared];});
        bf::demand(buffer!=nil,"Cannot allocate animated soldier vertices");
        std::memcpy([buffer contents],data.data(),length);draw.batches[b].vertices=buffer;
    }
}
#include "viewer_infantry_encounter.inc"
#include "viewer_wake_roster.inc"
- (void)prepareSoldierBody {
    if(!physicsPreview||!jeepWorld)return;
    if(soldierBody.soldier==physicsPreview.get()&&soldierBody.life==jeepWorld->respawns())return;
    SoldierBodyDraw fresh;
    const auto team=soldierVisualTeam;
    const auto skin=spawnCatalog.appearances.find({team,equippedAppearance?equippedAppearance:1});
    auto& first=soldierModels.at(team);
    if(skin!=spawnCatalog.appearances.end()&&bf::canonical(first.model->definition.name)!=bf::canonical(skin->second)){
        SoldierModelDraw next;
        next.model=std::make_unique<bf::SoldierFirstPersonModel>(*modelAssets,bf::SoldierVisualDefinition::load(*modelAssets,skin->second));
        for(const auto& part:next.model->parts)next.parts.push_back([self soldierBuffers:part.geometry.mesh name:part.definition.mesh]);
        first=std::move(next);
    }
    fresh.model=std::make_unique<bf::SoldierBodyVisualModel>(*modelAssets,
        soldierModels.at(team).model->definition,landAnimations.definitions,soldierVariantOrdinal);
    // Both views belong to the same Bundle instance. A first-person body
    // variant uses the choice already made in authored child order.
    const auto& authored=first.model->definition.parts;
    if(std::any_of(authored.begin(),authored.end(),[](const auto& part){return part.firstPerson==1&&part.randomVariants;})){
        first.model->setSpawnParts(fresh.model->definition);
        first.parts.clear();
        for(const auto& part:first.model->parts)
            first.parts.push_back([self soldierBuffers:part.geometry.mesh name:part.definition.mesh]);
    }
    fresh.soldier=physicsPreview.get();fresh.life=jeepWorld->respawns();
    for(const auto& part:fresh.model->parts)
        fresh.parts.push_back([self soldierBuffers:part.geometry.mesh name:part.definition.mesh]);
    if(fresh.model->face)
        fresh.face=[self soldierBuffers:fresh.model->face->geometry.mesh name:fresh.model->face->definition.mesh];
    soldierBody=std::move(fresh);
}
- (void)prepareHandheldModels {
    if(!physicsPreview||!jeepWorld)return;
    const auto* inventory=jeepWorld->soldierInventory();
    const auto* kit=inventory?inventory->kit():nullptr;
    const std::string name=kit?kit->name:std::string{};
    if(inventory)for(const auto& [slot,item]:inventory->items()){
        (void)slot;auto found=handheldModels.find(bf::canonical(item->definition().name));
        if(found!=handheldModels.end())found->second->selectChildVariants(item->childVariantNames());
    }
    if(handheldSoldier==physicsPreview.get()&&handheldLife==jeepWorld->respawns()&&handheldKit==name)return;
    for(auto& [item,model]:handheldModels){(void)item;model->reset();}
    handheldSoldier=physicsPreview.get();handheldLife=jeepWorld->respawns();handheldKit=name;
}
- (bf::ScopeHudView)scopeHud {
    bf::ScopeHudView scope;
    if(infantryEncounter&&infantryEncounter->humanControlled()){
        const auto& owner=infantryEncounter->actor(0);
        scope.showCrossHair=owner.player.alive&&!owner.soldier()->dead();scope.scopeIndex=owner.hand.zoom.scopeVisible?1:0;
        if(const auto* item=owner.hand.inventory->selectedItem()){
            const auto& zoom=item->definition().zoom;scope.sniperSight=zoom.sniperSight;
            scope.scopeIcon=zoom.scopeIcon;scope.sightIcon=zoom.sightIcon;
        }
        return scope;
    }
    if(!physicsPreview||!jeepWorld)return scope;
    scope.showCrossHair=!physicsPreview->dead()&&!spawnMenu.visible&&!jeepWorld->driving();
    scope.showPeriscope=submarineHud.periscope;
    if(const auto* view=jeepWorld->soldierZoomView())scope.scopeIndex=view->scopeVisible?1:0;
    if(const auto* inventory=jeepWorld->soldierInventory())if(const auto* item=inventory->selectedItem()) {
        const auto& zoom=item->definition().zoom;
        scope.sniperSight=zoom.sniperSight;scope.scopeIcon=zoom.scopeIcon;scope.sightIcon=zoom.sightIcon;
        scope.eagleSniper=zoom.eagleSniper;
    }
    return scope;
}
- (void)configureSoldierModels {
    if(!physicsPreview)return;
    [self prepareSoldierBody];
    if(jeepWorld&&soldierBody.model)
        physicsPreview->configureProjectileGeometry(*modelAssets,soldierBody.model->definition,
            [owner=(__bridge void*)self]() -> const bf::SkeletalPose& {
                auto* r=(__bridge Renderer*)owner;
                if(r->physicsPreview->firstPersonAnimation())
                    return r->soldierModels.at(r->soldierVisualTeam).model->skeleton();
                return r->soldierBody.model->body.skeleton();
            });
    physicsPreview->configureSpeechAnimations(landAnimations.speechConnections);
    physicsPreview->observeBodyVisual([owner=(__bridge void*)self](float dt,const bf::AnimationRandom&){
        auto* r=(__bridge Renderer*)owner;
        r->samplingSoldierVisual=true;r->soldierVisualSeconds=dt;
        [r updateSoldierModels];r->samplingSoldierVisual=false;
    });
    physicsPreview->observeBoundVisual([owner=(__bridge void*)self](float dt,const bf::AnimationRandom& random){
        auto* r=(__bridge Renderer*)owner;
        r->samplingSoldierVisual=true;[r updateSoldierModels];r->samplingSoldierVisual=false;
        auto& body=r->soldierBody;
        if(body.active||(r->demoReader&&!r->physicsPreview->removed())) {
            if(body.active)body.model->updateBound(dt,0,r->physicsPreview->seated(),random);
            else if(auto* face=body.model->face.get()){
                const auto& skeleton=body.model->body.skeleton();
                face->bindSoldierBones(skeleton,size_t(skeleton.find(face->definition.boundBone)),face->definition.boundBoneCount);
                face->update(body.model->faceState());
            }
            if(body.model->face)[r updateSoldierBuffers:body.face mesh:body.model->face->geometry.mesh];
            const auto* inventory=r->jeepWorld->soldierInventory();
            if(inventory&&inventory->kit())
                r->soldierKitModels.at(bf::canonical(inventory->kit()->name))->update(body.model->body.skeleton(),inventory);
        }
    });
    physicsPreview->observeFaceAnimation([owner=(__bridge void*)self](const std::string& state,const bf::AnimationRandom& random){
        auto* r=(__bridge Renderer*)owner;[r prepareSoldierBody];
        if(r->soldierBody.model)r->soldierBody.model->setFaceState(state,random);
    });
    physicsPreview->observeWeaponAnimation([owner=(__bridge void*)self](const std::string& item,const std::string& state,const bf::AnimationRandom& random){
        auto* r=(__bridge Renderer*)owner;[r prepareHandheldModels];
        auto found=r->handheldModels.find(bf::canonical(item));if(found==r->handheldModels.end())return;
        const int target=r->landAnimations.definitions.find(state);if(target>=0)found->second->setAnimationState(target,random);
    });
    physicsPreview->observeWeaponVisual([owner=(__bridge void*)self](const std::string& item,float dt,const bf::AnimationRandom& random){
        auto* r=(__bridge Renderer*)owner;[r prepareHandheldModels];
        auto found=r->handheldModels.find(bf::canonical(item));if(found!=r->handheldModels.end())found->second->advance(dt,random);
    });
}
- (void)updateSoldierModels {
    if(jeepWorld)jeepWorld->setSoldierWeaponWorld(std::nullopt);
    if(!physicsPreview||!jeepWorld)return;
    if(eagleSoldier){
        if(physicsPreview->dead()){
            if(!eagleSoldierDeathFrame)eagleSoldierDeathFrame=jeepWorld->frames();
        }else eagleSoldierDeathFrame.reset();
    }
    [self prepareHandheldModels];[self prepareSoldierBody];
    const auto frame=physicsPreview->visualFrames()+(samplingSoldierVisual?1:0);
    const auto* inventory=jeepWorld->soldierInventory();
    const auto* zoom=jeepWorld->soldierZoomView();
    const auto* lower=physicsPreview->lowerAnimation();const auto* upper=physicsPreview->upperAnimation();
    const bool firstPerson=physicsPreview->firstPersonAnimation();
    bool sampledIkFrame=false;
    auto mountedIk=[&](bf::MountedSoldierIkBindings::Phase phase){
        if(!samplingSoldierVisual||!physicsPreview->seated())return;
        const auto model=jeepWorld->drivenModel(),control=jeepWorld->occupiedControlNode();
        if(!model||!control)return; // A mounted corpse keeps its retained targets.
        auto& graph=jeepWorld->dynamics(*model).graph;
        const auto attachment=graph.index(*physicsPreview->state().object.parent);
        auto& first=*soldierModels.at(soldierVisualTeam).model;
        mountedSoldierIk.at(*model).update([&](const std::string& bone,const bf::SkeletalPose::IkTarget& target){
            const bool body=soldierBody.model->body.applyIk(bone,target);first.applyIk(bone,target);return body;
        },control,attachment,phase,physicsPreview->state().object.worldTransform(),
          [&](size_t node){return jeepWorld->modelWorld(*model,node);},
          [&](size_t node){
              // This viewer admits its local occupied model's highest-detail
              // visual graph. IK-enabled AnimatedBundles have0x2000 by their
              // constructor; collision nodes do not store render flags.
              for(auto* object=&graph.nodes[node]->object;object;object=object->parent)
                  if(object->flags&1)return false;
              return !jeepWorld->dynamics(*model).removed();
          });
    };
    const bf::SkeletalPose* skeleton=nullptr;
    for(auto& [team,draw]:soldierModels) {
        const bool selected=soldierVisualTeam==team;
        if(!selected){draw.active=false;continue;}
        bool reset=false;
        if(draw.soldier!=physicsPreview.get()||draw.life!=jeepWorld->respawns()) {
            draw.model->resetForSpawn();draw.soldier=physicsPreview.get();draw.life=jeepWorld->respawns();draw.renderEnabled=true;reset=true;
        }
        if(soldierBody.resetSerial!=physicsPreview->visualResetSerial()) {
            draw.model->reset();soldierBody.model->body.resetForViewChange();
            soldierBody.resetSerial=physicsPreview->visualResetSerial();
            if(!firstPerson)draw.renderEnabled=soldierBody.renderEnabled=true;
            reset=true;
        }
        if(soldierBody.seatSerial!=physicsPreview->seatAnimationSerial()) {
            soldierBody.model->body.setPelvisDisabled(physicsPreview->pelvisAnimationDisabled());
            soldierBody.seatSerial=physicsPreview->seatAnimationSerial();reset=true;
        }
        if(soldierBody.ikClearSerial!=physicsPreview->ikClearSerial()) {
            draw.model->clearAllIk();soldierBody.model->body.clearAllIk();
            soldierBody.ikClearSerial=physicsPreview->ikClearSerial();
        }
        draw.active=firstPerson&&!physicsPreview->removed();
        if(reset||draw.visualFrame!=frame) {
            mountedIk(bf::MountedSoldierIkBindings::Phase::BeforeBody);sampledIkFrame=true;
            draw.visualFrame=frame;
            draw.model->advanceHandOffset(zoom?zoom->handOffsetTarget:(inventory?inventory->handOffsetTarget():bf::V3{0,0,0}));
            draw.model->advanceFovModifier(zoom?zoom->soldierFieldOfViewModifier:1.f);
            if(firstPerson&&upper) {
                draw.model->update(*upper,physicsPreview->look().cameraRelative(physicsPreview->cameraOffset()),
                    physicsPreview->cameraShakeTransform(),draw.model->currentHandOffset(),physicsPreview->overlayAnimation());
                if(draw.model->hasSampledPose())for(size_t part=0;part<draw.parts.size();++part)
                    [self updateSoldierBuffers:draw.parts[part] mesh:draw.model->parts[part].geometry.mesh];
            }
        }
        if(draw.active&&draw.model->hasSampledPose())skeleton=&draw.model->skeleton();
    }
    soldierBody.active=!firstPerson&&!physicsPreview->removed();
    if((soldierBody.active||(demoReader&&!physicsPreview->removed()))&&lower&&upper) {
        if(soldierBody.visualFrame!=frame) {
            soldierBody.visualFrame=frame;
            const bf::SoldierBodyPoseInput pose{physicsPreview->look(),physicsPreview->state().support.flags,samplingSoldierVisual?soldierVisualSeconds:0.f,false};
            const auto* overlay=physicsPreview->overlayAnimation();
            if(demoReader&&firstPerson){
                const auto bodyOverlay=overlay?std::optional(overlay->thirdPersonPose()):std::nullopt;
                soldierBody.model->updateBody(lower->thirdPersonPose(),upper->thirdPersonPose(),pose,bodyOverlay?&*bodyOverlay:nullptr);
            }else soldierBody.model->updateBody(*lower,*upper,pose,overlay);
            for(size_t part=0;part<soldierBody.parts.size();++part)
                [self updateSoldierBuffers:soldierBody.parts[part] mesh:soldierBody.model->parts[part].geometry.mesh];
        }
        if(soldierBody.active)skeleton=&soldierBody.model->body.skeleton();
    }
    if(sampledIkFrame)mountedIk(bf::MountedSoldierIkBindings::Phase::AfterBody);
    // Called both before and after the selected AnimatedBundle's visual
    // update. The second binding sees its new local weapon-bone matrices.
    if(skeleton&&inventory)if(auto weapon=handheldModels.find(bf::canonical(inventory->itemName()));weapon!=handheldModels.end()) {
        const int hand=skeleton->find("Bip01 R Hand");bf::demand(hand>=0,"Original soldier right-hand bone is missing");
        weapon->second->update(skeleton->world.at(hand));
        jeepWorld->setSoldierWeaponRelative(weapon->second->root());
    }
}
- (void)finishSoldierModelFrame {
    if(!physicsPreview||!jeepWorld)return;
    const auto* inventory=jeepWorld->soldierInventory();
    const auto* lower=physicsPreview->lowerAnimation();
    if(!lower)return;
    auto found=soldierModels.find(soldierVisualTeam);
    if(found==soldierModels.end())return;
    auto& draw=found->second;
    // BFSoldier::handleFrameUpdate d4a28..d4aa0 owns root flag2. Latch
    // after the render, alongside the original upper-default frame refresh.
    // Retain the sampled pose: swimming/falling have no first-person clip.
    if(auto enabled=bf::soldierFirstPersonRenderEnabled(draw.active,
            inventory&&inventory->selectedItem(),lower->flags()))draw.renderEnabled=*enabled;
    // HideWeapon exits before the scope branch (d4a68 -> d4b70). All
    // subsequent scope root writes also require first-person +278.
    if(draw.active&&!(lower->flags()&2)&&inventory)if(const auto* item=inventory->selectedItem()) {
        const auto& zoom=item->zoom();
        if(zoom.zoomed()&&zoom.parameters().useScope)draw.renderEnabled=false;
    }
    physicsPreview->setAnimationRootVisible(physicsPreview->firstPersonAnimation()?draw.renderEnabled:soldierBody.renderEnabled);
}
- (void)recordWorldFailure:(const char*)failure {
    NSString* reason;
    if(remoteLevel){
        reason=[NSString stringWithFormat:@"Multiplayer %s: %s",levelArchive.stem().string().c_str(),failure];
    }else if(jeepWorld){
        const auto model=jeepWorld->drivenModel(),seat=jeepWorld->occupiedControlNode();
        const std::string controlled=model&&*model<jeepWorld->modelCount()?jeepWorld->modelDefinition(*model).name:"on foot";
        const auto* inventory=jeepWorld->soldierInventory();
        const std::string item=inventory?inventory->itemName():std::string{};
        reason=[NSString stringWithFormat:@"%s update %llu, player team %d, vehicle %s, seat %lld, held item %s, spawn seed %u: %s",
            levelArchive.stem().string().c_str(),static_cast<unsigned long long>(jeepWorld->frames()),
            jeepWorld->playerState().team,controlled.c_str(),seat?static_cast<long long>(*seat):-1,item.c_str(),wakeStartSeed,failure];
    }else return;
    NSString* build=[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"];
    reason=[NSString stringWithFormat:@"[%@ %s] %@",build?:@"dev",gameMod?gameMod->mod().id.c_str():"",reason];
    os_log_error(OS_LOG_DEFAULT,"OpenBF42 round stopped: %{public}@",reason);
    NSURL* path=roundStopLogURL();
    if(path&&[NSFileManager.defaultManager createDirectoryAtURL:path.URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil]){
        std::ofstream log(path.fileSystemRepresentation,std::ios::app);
        log<<NSDate.date.description.UTF8String<<" "<<reason.UTF8String<<"\n";
    }
    std::cerr<<reason.UTF8String<<std::endl;
}
- (void)updateVehicleMusicOwner {
    if(!modExtensions||(modExtensions->vehiclePlaylist().empty()&&!modHudImages.count("TapeFace")))return;
    std::optional<size_t> current;
    if(jeepWorld&&jeepWorld->playerState().alive&&!spawnMenu.visible&&
       (!jeepWorld->conquestState()||jeepWorld->conquestState()->playing())){
        current=jeepWorld->drivenModel();
        if(current&&jeepWorld->isGuidedVehicle(*current))current.reset();
        if(walker&&walker->occupied)current=SIZE_MAX-1;
    }
    vehicleMusic.updateVehicle(current);
}
- (void)updateMovement {
    [self updateVehicleMusicOwner];
    auto now=std::chrono::steady_clock::now();double dt=std::chrono::duration<double>(now-previous).count();previous=now;
    if(demoApplying){dt=demoFrame.seconds;}
    if(demoWriter){demoFrame.seconds=dt;demoFrame.focused=focused;demoFrame.menu=spawnMenu.visible;demoFrame.score=scoreboardHeld;demoFrame.map=eagleHud?eagleMapHeld:gameplayMap.fullscreen;}
    cameraFrameSeconds=0;
    if(gamePaused&&pendingRoundAction!=bf::ConquestRoundAction::None)[self togglePause]; // the round is over
    if(gamePaused&&jeepWorld&&!remoteWorld){ // the round, its bots and its effects stand still
        pendingControls={};pendingSeat=0;pendingItemScroll=0;jumpRequested=false;pendingReload=false;devicePresses.clear();
        if(vehicleAudio)try{vehicleAudio->enable(false);}catch(const std::exception& e){audioProblem=e.what();vehicleAudio.reset();}
        return;
    }
    waterScroll.advance(float(dt),waterAppearance);surfaceState.x+=float(dt);
    if(terrain.finiteWater)terrain.finiteWater->setWaveTime(surfaceState.x);
#if TARGET_OS_IPHONE
    [self advanceWeather:dt];
#endif
    if(remoteWorld){[self updateRemoteMenu:dt];return;}
    if(infantryEncounter) {
        encounterFrameSeconds=0;
        if(!encounterPaused&&previewProblem.empty())try {
            encounterFrameSeconds=float(std::min(dt,.25));
            encounterAccumulator+=std::min(dt,.25);
            while(encounterAccumulator>=1./30) {
                [self stepInfantryEncounter];
                encounterAccumulator-=1./30;
            }
        }catch(const std::exception& e){
            previewProblem=e.what();
#if !TARGET_OS_IPHONE
            NSApp.keyWindow.subtitle=[NSString stringWithUTF8String:e.what()];
#endif
            [self updateStatus];
        }
        if(objectiveMapProfile){
            const auto& owner=infantryEncounter->actor(0);
            const auto pose=owner.soldier()->cameraWorld();
            objectiveMap.update(spawnMap,encounterFrameSeconds,pose.columns[3].xyz,pose.columns[2].xyz,owner.player.alive,false,staticMinimap);
        }
        if((!focused||encounterPaused)&&vehicleAudio)try{vehicleAudio->enable(false);}
        catch(const std::exception& e){audioProblem=e.what();vehicleAudio.reset();}
        return;
    }
    if((!focused&&!jeepWorld)||(!walking&&!physicsPreview)){
        if(vehicleAudio)try{vehicleAudio->enable(false);}catch(const std::exception& e){audioProblem=e.what();vehicleAudio.reset();[self updateStatus];}
        return;
    }
    if(spawnMenu.visible){keys.clear();pendingControls={};pendingSeat=0;pendingItemScroll=0;jumpRequested=false;primaryMouseHeld=alternateMouseHeld=false;pendingReload=false;}
    [self updateRadioMenu:float(dt)];
    ingameChat.advance(float(dt));
    // Original mainLoop updates menu timers before simulating new damage.
    // Expiring them afterward can erase a late frame's hit before any paint.
    damageHudProfile.updateNumbers(damageHudNumbers,float(dt),{});
    if(!frontFrame&&!demoReader&&advanceHostedRound&&jeepWorld&&jeepWorld->hostedRotationDue()&&
        pendingRoundAction==bf::ConquestRoundAction::None)pendingRoundAction=bf::ConquestRoundAction::Replay;
    if(pendingRoundAction!=bf::ConquestRoundAction::None){[self processRoundAction];return;}
    if(!physicsPreview&&!walking)return;
    const auto held=[self heldInfantryKeys];
    bf::MoveInput input{held.forward,held.strafe,held.walk,jumpRequested};jumpRequested=false;
    if(physicsPreview) {
        if(previewProblem.empty())try {
            if(eagleFootCamera&&(physicsPreview->dead()||physicsPreview->seated()))eagleFootCamera=0;
            physicsPreview->setFirstPersonAnimation(!eagleFootCamera&&!snapshotCamera&&!physicsPreview->dead()&&
                (!jeepWorld||jeepWorld->firstPersonVehicleCamera()));
#if TARGET_OS_IPHONE
            // What the last frame's view would show now, before the next simulation step.
            const bool onFoot=[self smoothsFootView];const auto steps=physicsPreview->frames();bf::ViewPose shown;
            if(onFoot)shown=viewPose([self steppedFootCamera]);else footView.reset();
            const bool inVehicle=[self smoothsVehicleView];const auto ticks=jeepWorld?jeepWorld->frames():0;bf::ViewPose shownVehicle,shownSeat;
            if(inVehicle){
                const auto seat=[self vehicleSeat];if(seat!=vehicleViewSeat){vehicleView.reset();seatView.reset();[self resetVehicleParts];vehicleViewSeat=seat;} // also between steps
                [self recordShownVehicle:shownVehicle seat:shownSeat];
            }else{vehicleView.reset();seatView.reset();[self resetVehicleParts];vehicleViewSeat=-1;}
            const bool fleet=[self smoothsFleet];if(fleet)fleetView.record([self vehicleRoots]);else fleetView.clear();
#endif
            if(jeepWorld)jeepWorld->update(dt,*physicsPreview,[&](bool driving){
#if TARGET_OS_IPHONE
                if(onFoot&&[self smoothsFootView])shown=viewPose([self steppedFootCamera]); // a slow frame can run several steps
                if(inVehicle&&[self smoothsVehicleView])[self recordShownVehicle:shownVehicle seat:shownSeat];
                if(fleet)fleetView.record([self vehicleRoots]);
#endif
                if(demoApplying){
                    bf::demand(demoInput<demoFrame.hosted.size(),"Replay input tick differs from recorded match");
                    demoBudgetSample=demoWeaponTime=0;
                    auto recorded=demoFrame.hosted[demoInput++];
                    if(walker)walker->sample(scene,terrain,*physicsPreview,recorded);
                    return recorded;
                }
                if(!focused){
                    bf::JeepLiveInput idle;idle.cancelPilotUse=true;
                    if(demoWriter)demoFrame.hosted.push_back(idle);
                    if(walker)walker->sample(scene,terrain,*physicsPreview,idle);
                    return idle;
                }
                if(!ingameChat.active())[self sampleRadioInput];
                bf::JeepLiveInput sample;
                sample.seat=pendingSeat;pendingSeat=0;sample.reload=pendingReload;pendingReload=false;
                sample.nextItem=pendingItemScroll>0;sample.previousItem=pendingItemScroll<0;pendingItemScroll=0;
                sample.fire=primaryMouseHeld;sample.altFire=alternateMouseHeld;
                if(auto map=jeepWorld->occupiedControlMap()){
                    bf::AircraftControlKeys vehicleKeys{bool(keys.count(13)),bool(keys.count(1)),bool(keys.count(2)),bool(keys.count(0)),
                        bool(keys.count(126)),bool(keys.count(125)),bool(keys.count(124)),bool(keys.count(123)),input.walk};
                    const auto& settings=*map==bf::VehicleControlMap::Air?airViewSettings:vehicleViewSettings;
                    auto controls=bf::sampleVehicleControls(*map,vehicleKeys,pendingControls.mouseX,pendingControls.mouseY,
                        1.f/30,settings.mouseSensitivity,settings.invert);
                    if(hardwareInputs){
                        const bool aircraft=*map==bf::VehicleControlMap::Air;
                        auto raw=gameplayBindings.sample(aircraft?"Air":"LandSea",deviceHeld,devicePresses,
                            bf::soldierMouseAxis(pendingControls.mouseX,1.f/30,settings.mouseSensitivity,false),
                            bf::soldierMouseAxis(pendingControls.mouseY,1.f/30,settings.mouseSensitivity,settings.invert));
                        controls.channels=bf::VehicleTurretInput::sample(raw);
                        controls.freeLook=aircraft&&raw.test(11);
                        if(controls.freeLook)controls.channels.yaw=controls.channels.pitch=controls.channels.roll=0;
                        else if(aircraft)controls.channels.lookX=controls.channels.lookY=0;
                        sample.fire=raw.test(8);sample.altFire=raw.test(23);
                    }
                    const auto& channels=controls.channels;
                    sample.aircraft={channels.throttle,channels.yaw,channels.pitch,channels.roll};
#if TARGET_OS_IPHONE
                    if(*map==bf::VehicleControlMap::Air){ // rough air in clouds and storms (0.24.0)
                        const auto bump=bf::roughAirBump(weatherSeconds,[self airRoughness]);
                        sample.aircraft.pitch=std::clamp(sample.aircraft.pitch+bump.pitch,-1.f,1.f);sample.aircraft.roll=std::clamp(sample.aircraft.roll+bump.roll,-1.f,1.f);
                    }
#endif
                    sample.landSea=channels;sample.freeLook=controls.freeLook;
                    sample.soldier.forward=channels.throttle;sample.soldier.strafe=channels.yaw;
                    sample.soldier.mouseX=channels.lookX;sample.soldier.mouseY=channels.lookY;
#if TARGET_OS_IPHONE
                    // The stick's amount drives the vehicle: land vehicles read the soldier's axes, ships and planes
                    // their own. A step that gets out (Use) keeps whole values, which a soldier on foot needs.
                    if((padMove.x!=0||padMove.y!=0)&&!keys.count(14)){
                        const auto stronger=[](float key,float stick){return std::fabs(stick)>std::fabs(key)?stick:key;};
                        sample.soldier.forward=stronger(sample.soldier.forward,padMove.y);sample.soldier.strafe=stronger(sample.soldier.strafe,padMove.x);
                        sample.landSea.throttle=stronger(sample.landSea.throttle,padMove.y);sample.landSea.yaw=stronger(sample.landSea.yaw,padMove.x);
                        sample.aircraft.throttle=stronger(sample.aircraft.throttle,padMove.y);sample.aircraft.yaw=stronger(sample.aircraft.yaw,padMove.x);
                    }
#endif
                    // Installed Air.con: Mouse0/Space primary, Mouse1/Numpad0 alternate.
                    if(*map==bf::VehicleControlMap::Air){sample.fire=sample.fire||keys.count(49);sample.altFire=sample.altFire||keys.count(82);}
                    pendingControls={};
                }else {
                    sample.soldier=pendingControls.sample(held,driving?vehicleViewSettings.mouseSensitivity:mouseSettings.sensitivity,driving?vehicleViewSettings.invert:mouseSettings.invert);
#if TARGET_OS_IPHONE
                    if(padMove.x!=0||padMove.y!=0){ // on foot the game takes a direction: one of eight, walking when pushed lightly
                        const bf::ios::StickShare share{padMove.x,padMove.y};const auto way=bf::ios::stickDirection(share);
                        if(way.forward)sample.soldier.forward=float(way.forward);
                        if(way.strafe)sample.soldier.strafe=float(way.strafe);
                        if(bf::ios::stickWalks(share))sample.soldier.walk=true;
                    }
#endif
                    const auto* inventory=jeepWorld->soldierInventory();
                    if(hardwareInputs&&inventory&&inventory->hasActiveParts())
                        sample.soldier.equipmentActions=bf::activeKitActions(gameplayBindings.sample("Infantry",deviceHeld,devicePresses,0,0));
                    // User-requested swimming control restriction. Kept at
                    // the native input boundary: the inspected Mac simulation
                    // accepts side input, so do not relabel this as recovered.
                    if(physicsPreview->lowerAnimation()&&(physicsPreview->lowerAnimation()->flags()&8)){
                        sample.soldier.strafe=0;
                        // Requested swimming controls: Shift must not feed the
                        // standing walk-speed multiplier while swimming.
                        sample.soldier.walk=false;
                    }
                }
                sample.use=!vehicleMusic.visible()&&keys.count(14)!=0;sample.pickup=keys.count(5)!=0;
                if(royale){ // one key for getting in and for taking things: what it took with one press it doesn't also get into
                    sample.pickup=false;
                    if(!sample.use)royaleUsed=false;
                    else if(royaleUsed)sample.use=false;
                    else if(!jeepWorld->driving()&&!royale->kitNear().empty()){sample.use=false;royaleUsed=true;sample.royale.what=bf::RoyaleAsk::What::TakeNear;}
                    if(royaleAsk.what!=bf::RoyaleAsk::What::Nothing)sample.royale=std::exchange(royaleAsk,bf::RoyaleAsk{});
                    if(royale->mine().mending.going()){sample.soldier.walk=true;sample.soldier.jump=false;} // one bandages oneself at a walk
                }
                sample.cancelPilotUse=spawnMenu.visible||ingameChat.active()||vehicleMusic.visible()||!mouseCaptured;
                if(hardwareInputs&&driving&&!devicePresses.empty())
                    for(const auto& pressed:devicePresses)
                        for(const auto& binding:gameplayBindings.pressed("Air",pressed))
                            if(binding.action=="c_piuse")sample.usePressed=true;
                devicePresses.clear();
                if(ingameChat.active())bf::originalChatLiveInput(sample,ingameChat.openingThrottle());
                if(demoWriter)demoFrame.hosted.push_back(sample);
                if(walker)walker->sample(scene,terrain,*physicsPreview,sample);
                return sample;
            });
            else physicsPreview->updateInput(dt,[&]{return pendingControls.sample(held,mouseSettings.sensitivity,mouseSettings.invert);});
#if TARGET_OS_IPHONE
            if(onFoot&&physicsPreview->frames()!=steps){
                if([self smoothsFootView])footView.step(shown,viewPose([self steppedFootCamera]),!jeepWorld->onMovingVehicle(*physicsPreview));
                else footView.reset();
            }
            if(inVehicle&&jeepWorld->frames()!=ticks){ // a new seat or view starts unsmoothed
                if([self smoothsVehicleView]&&[self vehicleSeat]==vehicleViewSeat){
                    const auto root=viewPose([self steppedVehicleRoot]);vehicleView.step(shownVehicle,root);
                    if(jeepWorld->firstPersonVehicleCamera())seatView.step(shownSeat,bf::poseRelativeTo(viewPose(jeepWorld->playerCamera(*physicsPreview)),root));else seatView.reset();
                    [self stepVehicleParts:root];
                }else{vehicleView.reset();seatView.reset();[self resetVehicleParts];}
            }
            if(fleet&&jeepWorld->frames()!=ticks)fleetView.step([self vehicleRoots]);
#endif
            if(walker&&walker->occupied&&physicsPreview->dead()){
                walker->occupied=false;walker->air=0;++scene.instances[walker->instance].poseRevision;
            }
        }
        catch(const std::exception& e){
            previewProblem=e.what();
            [self recordWorldFailure:e.what()];
        }
        [self updateSpawnMenu:float(dt)];
        radioControls.updateMessageTime(float(dt));
        // The original selector timeout is an updating menu node beneath only
        // SelectingWeapon's CullNode; painting a snapshot must not tick it.
        if(jeepWorld)if(auto* selector=jeepWorld->soldierWeaponSelection())selector->update(float(dt));
        if(jeepWorld&&previewProblem.empty())cameraFrameSeconds=float(dt);
        if(vehicleAudio)try {
            if(focused&&jeepWorld&&previewProblem.empty()){
                lockFeedback.altitudeWarning(!spawnMenu.visible&&jeepWorld->pilotLowAltitudeWarning(),
                    [&](const auto& event){vehicleAudio->sound(event);});
                lockFeedback.present(jeepWorld->modWeaponLock(),jeepWorld->playerState().alive&&!spawnMenu.visible,
                    [&](const auto& event){vehicleAudio->sound(event);});
                vehicleAudio->moveSounds(soldierSoundOwner,physicsPreview->state().object.worldPosition());
                const auto listener=demoReader&&demoHaveCamera?[self replayCameraPose]:walker&&walker->occupied?walker->camera(terrain):jeepWorld->playerCamera(*physicsPreview);
                vehicleAudio->updateAmbientFrame(demoReader?listener.columns[3].xyz:objectManagerCameraPosition);
                vehicleAudio->update(float(dt),*jeepWorld,listener);
            }
            else vehicleAudio->enable(false);
        }catch(const std::exception& e){audioProblem=e.what();vehicleAudio.reset();}
        [self updateStatus];
    }else player.update(terrain,scene,input,yaw,float(std::min(.25,dt)));
}
- (void)updateRadioMenu:(float)seconds {
    // Score::outputScore runs before MenuMapNode::setFullscreen. Retain the
    // prior displayed update's effective target, including forced spawn-map
    // expansion. Repeated render snapshots do not advance either value.
    scoreHudFullscreen=committedMapFullscreen;
    committedMapFullscreen=gameplayMap.expanded(spawnMenu.visible);
    if(jeepWorld&&jeepWorld->conquestState()){
        if(auto* record=personalScores.player(jeepWorld->playerState().id))record->team=jeepWorld->playerState().team;
        bf::SpawnMenuView state;state.numbers=conquestHudNumbers;
        bf::bindConquestHud(state,*jeepWorld->conquestState(),spawnMapProfile.teams.at(2).teamFlagIcon,spawnMapProfile.teams.at(1).teamFlagIcon,scoreHudFullscreen,conquestFeedback.blink());
        conquestHudNumbers=std::move(state.numbers);conquestHudProfile.updateNumbers(conquestHudNumbers,seconds,{});
        bf::SpawnMenuView result;result.numbers=debriefingNumbers;
        bf::bindConquestDebriefing(result,*jeepWorld->conquestState(),jeepWorld->playerState().team,lexicon,conquestRoundText,spawnMapProfile.teams.at(2).teamFlagIcon,spawnMapProfile.teams.at(1).teamFlagIcon);
        debriefingNumbers=std::move(result.numbers);
        debriefingProfile.updateNumbers(debriefingNumbers,seconds,[&](const std::string& function){
            const auto action=bf::conquestRoundAction(function,!jeepWorld->conquestState()->playing());
            if(action!=bf::ConquestRoundAction::None)pendingRoundAction=action;
        });
        if(jeepWorld->playerState().alive)conquestMessages.clearLocalKill();
        conquestMessages.advance(seconds);
    }
    [self advanceRadioMenu:seconds];
}
- (void)advanceRadioMenu:(float)seconds {
    // mainLoop's updating menu graph precedes queued PlayerInput delivery.
    // Its serialized current/limit bindings are not Radio::currentTimeOut.
    radioMenuNumbers["Radio/RadioCategory"]=radioControls.category;
    radioMenuNumbers["Radio/RadioGameMode"]=radioControls.gameMode;
    radioMenuNumbers["Radio/ShowRadioIcons"]=radioControls.showIcons;
    radioMenuProfile.updateNumbers(radioMenuNumbers,seconds,[&](const std::string& action){
        bf::demand(action=="Radio/TimeOutCommandInterface","Unsupported original radio menu action");
        radioControls.timeOutCommandInterface();radioMenuNumbers["Radio/RadioCategory"]=radioControls.category;
    });
}
- (void)deliverRadioMessage:(unsigned)message {
    if(!jeepWorld||!physicsPreview)return;
    const auto& local=jeepWorld->playerState();
    if(wakeRoster)wakeRoster->sendPlayerRadio(message,true);
    bf::RadioMessageInput input;input.senderId=input.localId=local.id;input.senderTeam=local.team;
    input.senderExists=input.localExists=true;input.senderAlive=input.localAlive=local.alive;
    input.gameMode=radioControls.gameMode;input.senderName=localPlayerName;
    input.controlledPosition=jeepWorld->controlledObjectWorld(*physicsPreview).columns[3].xyz;
    if(message>=22&&message<=28)if(const auto* game=jeepWorld->conquestState()){
        const size_t index=message-22;
        if(index<game->catalog().points.size()){
            const auto& point=game->catalog().points[index];
            input.controlPoint=bf::RadioMessageInput::Point{point.position,game->points()[index].team,bf::menuUTF8(lexicon.at(point.label))};
        }
    }
    [self presentRadioBroadcast:message input:input];
}
- (void)presentRadioBroadcast:(unsigned)message input:(const bf::RadioMessageInput&)input {
    bf::RadioGridInput grid;grid.worldMapSize={terrain.worldSize,terrain.worldSize};grid.setupWorldSize=int(terrain.worldSize);
    grid.battleAreaEnabled=combatAreaSettings.useActiveArea;grid.battleAreaMinimum=combatAreaSettings.minimum;grid.battleAreaSize=combatAreaSettings.size;
    const auto output=bf::originalRadioMessage(message,input,grid,lexicon);if(!output)return;
    if(output->blinkPlayer)gameplayMap.radio.receive(gameplayMapProfile,*output->blinkPlayer);
    if(output->text)conquestMessages.radio(*output->text,output->team);
    if(output->soundPatch&&vehicleAudio)try{
        bf::GameplaySoundEvent event;event.owner=(uint64_t(4)<<60)+3;event.performance="menu/menuradiosound.ssc";
        event.patches={*output->soundPatch};event.attachToListener=true;vehicleAudio->sound(event);
    }catch(const std::exception& error){audioProblem=error.what();vehicleAudio.reset();}
}
- (void)sampleRadioInput {
    if(eagleHud||!jeepWorld||!physicsPreview)return;
    // Native keys are the installed Common/Air/Infantry F1..F8 bindings.
    // The shared component preserves original first-held-key priority and
    // once flags; Cocoa key repeat is not the original input clock.
    const unsigned short codes[]={122,120,99,118,96,97,98,100};
    bf::RadioKeySample input;
    input.showRadioIcons=radioControls.showIcons;
    for(unsigned i=0;i<8;++i)if(radioKeys.count(codes[i])){input.active|=1u<<i;input.values[i]=1;}
    const auto key=radioKeyState.sample(radioInputTime,input);radioInputTime+=1.f/30;
    if(!key)return;
    const auto context=[self radioContext];
    if(auto command=radioControls.press(*key,context);command&&context.alive)[self dispatchRadio:*command context:context];
}
#include "client_radio_wheel_world.inc"
#include "mod_sky_draw.inc"
#if TARGET_OS_IPHONE
#include "device_graphics.hpp"
#include "volumetric_clouds_draw.inc"
#include "water_reflection_draw.inc"
#include "weather_draw.inc"
#include "sun_rays_draw.inc"
#else
- (BOOL)modCloudsAreVolumetric { return NO; } // this fork's Mac build keeps the flat layer
#endif
#include "night_lighting_draw.inc"
- (void)dispatchRadio:(const bf::RadioCommand&)command context:(const bf::RadioContext&)context {
    if(remoteLevel){
        auto* world=remoteLevel->remoteWorld();auto* player=world?world->localPlayer():nullptr;
        if(player&&player->alive())
            [self submitRemoteRadio:bf::net::ServerRadioMessageEvent{uint16_t(command.message),command.radio,uint8_t(player->identity().id())}];
        return;
    }
    if(command.radio){[self deliverRadioMessage:command.message];return;}
    if(wakeRoster)wakeRoster->sendPlayerRadio(command.message,false);
    auto language=spawnCatalog.soldierTemplates.find(jeepWorld->playerState().team);
    if(language==spawnCatalog.soldierTemplates.end())return;
    auto animation=bf::soldierRadioAnimation(language->second,command.message);
    if(!animation)return;
    if(vehicleAudio)try {
        bf::GameplaySoundEvent event;event.owner=soldierSoundOwner;
        event.performance=radioPerformances.at(jeepWorld->playerState().team);event.patches={animation->voice};
        event.pose=physicsPreview->state().object.worldTransform();event.position=event.pose->columns[3].xyz;
        vehicleAudio->sound(event);
    }catch(const std::exception& error){audioProblem=error.what();vehicleAudio.reset();}
    // Original vehicle branch still plays the retained soldier's voice, but
    // does not queue facial symbols or a hand-sign on that soldier.
    if(context.controlledIsSoldier)physicsPreview->speakAnimation(animation->handSign,animation->symbols);
}
- (bf::SpawnMenuView)radioMenuView {
    bf::SpawnMenuView view;view.shown=false;
    view.numbers=radioMenuNumbers;
    view.numbers["Radio/RadioCategory"]=radioControls.category;
    view.numbers["Radio/RadioGameMode"]=radioControls.gameMode;
    view.numbers["Radio/ShowRadioIcons"]=radioControls.showIcons&&!radioWheel.enabled;
    view.numbers["Radio/NumberOfControlPoints"]=radioControls.numberOfControlPoints;
    for(unsigned i=1;i<=8;++i)view.strings["Radio/Key/RadioKey"+std::to_string(i)]="F"+std::to_string(i);
    return view;
}
- (void)updateVehicleTracks {
    if(!jeepWorld||!previewProblem.empty())return;
    // AnimatedBundle::handleVisualUpdate 0xc56e4 refreshes animation after
    // child transforms. This is one visual pass after simulation, not one
    // physics tick or one encode. Offscreen snapshots only refresh the pose.
    for(auto& [key,track]:vehicleTracks) {
        if(jeepWorld->modelRemoved(key.first))continue;
        auto& dynamics=jeepWorld->dynamics(key.first);
        const auto engine=dynamics.trackEngineState(key.second);
        track.animation->update([&](size_t child){return dynamics.graph.nodes.at(child)->object.relativeTransform();},
            engine.differentialRPM,engine.ratio);
    }
}
- (void)encodeParticles:(id<MTLRenderCommandEncoder>)enc view:(bf::M4)view projection:(bf::M4)projection camera:(bf::M4)camera {
    if(!particles)return;
    auto sprites=particles->sprites(camera);
    if(hasAircraftWash)aircraftWash.appendSprites(sprites,camera);
    if(jeepWorld)jeepWorld->appendImportedBlastSprites(sprites,camera);
    if(sprites.empty())return;
    struct Run {std::string texture;bool additive,inverseSourceAlpha,destinationAlpha;NSUInteger first,count;};
    std::vector<ParticleVertex> data;std::vector<Run> runs;data.reserve(sprites.size()*6);
    for(const auto& sprite:sprites) {
        bf::demand(particleTextures.count(sprite.texture)!=0,"Particle texture was not imported");
        if(runs.empty()||runs.back().texture!=sprite.texture||runs.back().additive!=sprite.additive||runs.back().inverseSourceAlpha!=sprite.inverseSourceAlpha||runs.back().destinationAlpha!=sprite.destinationAlpha)
            runs.push_back({sprite.texture,sprite.additive,sprite.inverseSourceAlpha,sprite.destinationAlpha,data.size(),0});
        auto center=sprite.center-float3{extent/2,0,extent/2};
        for(unsigned corner:{0u,1u,2u,0u,2u,3u}) {
            const auto uv=sprite.uv[corner],offset=sprite.offsets[corner];
            if(sprite.horizontal)
                data.push_back({{center.x+offset.x,center.y,center.z+offset.y,1},sprite.color,{uv.x,uv.y,0,0}});
            else
                data.push_back({{center.x,center.y,center.z,1},sprite.color,{uv.x,uv.y,offset.x,offset.y}});
        }
        runs.back().count+=6;
    }
    // Preserve the original sorted sprite sequence across material changes.
    auto buffer=[device newBufferWithBytes:data.data() length:data.size()*sizeof(ParticleVertex) options:MTLResourceStorageModeShared];
    bf::demand(buffer!=nil,"Cannot allocate particle vertices");
    [enc setDepthStencilState:transparentDepthState];[enc setCullMode:MTLCullModeNone];
    [enc setVertexBuffer:buffer offset:0 atIndex:0];
    [enc setVertexBytes:&view length:sizeof(view) atIndex:1];[enc setVertexBytes:&projection length:sizeof(projection) atIndex:2];
    for(const auto& run:runs) {
        auto selected=run.destinationAlpha?(run.inverseSourceAlpha?particleInverseDestAlphaPipeline:particleDestAlphaPipeline):run.inverseSourceAlpha?(run.additive?particleInverseAdditivePipeline:particleInversePipeline):
            (run.additive?particleAdditivePipeline:particlePipeline);
        [enc setRenderPipelineState:selected];
        const uint32_t emissive=run.additive||run.destinationAlpha;
        [enc setFragmentBytes:&emissive length:sizeof(emissive) atIndex:13];
        [enc setFragmentTexture:particleTextures.at(run.texture) atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:run.first vertexCount:run.count];
    }
}
- (void)updateCanopyModels {
    for(auto& [team,draw]:canopyModels) {
        const bool selected=physicsPreview&&jeepWorld&&soldierVisualTeam==team&&physicsPreview->parachuteOpen();
        if(!selected){draw.active=false;continue;}
        const auto* animation=physicsPreview->parachuteAnimation();if(!animation){draw.active=false;continue;}
        const bool reset=!draw.active||draw.soldier!=physicsPreview.get()||draw.life!=jeepWorld->respawns();
        if(reset){
            draw.model->reset();
            if(!eagleCanopyFrames.empty())eagleCanopyOpened=jeepWorld->frames();
        }
        draw.active=true;draw.soldier=physicsPreview.get();draw.life=jeepWorld->respawns();
        if(!reset&&draw.visualFrame==physicsPreview->visualFrames())continue;
        draw.visualFrame=physicsPreview->visualFrames();draw.model->update(*animation);
        for(size_t b=0;b<draw.parts.size();++b) {
            const auto& mesh=draw.model->geometry.mesh.parts[draw.parts[b]];auto& data=draw.vertices[b];
            for(size_t v=0;v<data.size();++v)data[v].position.xyz=mesh.vertices[v].position;
            auto buffer=[device newBufferWithBytes:data.data() length:data.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
            bf::demand(buffer!=nil,"Cannot allocate animated canopy vertices");draw.batches[b].vertices=buffer;
        }
    }
}
- (void)encode:(id<MTLRenderCommandEncoder>)enc width:(float)width height:(float)height {
#if TARGET_OS_IPHONE
    cloudQueue=nil; // this renderer draws the frame: its own queue (a backdrop's handed-over one is gone)
#endif
    if(frontFrame){
        // continueStartSkirmish clears Setup::isMainMenu after activating
        // the info panel. RenderSetup draws the loaded world before BfMenu.
        if(frontBackdrop){
            frontBackdrop->cloudQueue=queue;
            [frontBackdrop encodeWorld:enc width:width height:height hud:NO];
            frontBackdrop->cloudQueue=nil;
        }
        [self uploadFrontMovie];[self encodeMenu:enc width:width height:height forward:bf::V3{0,0,1}];return;
    }
    if([self showingRemoteResults]){
        // Keep the server-owned camera and scene behind both multiplayer panels.
        // The normal first-person weapon, name tags and reticle belong to the gameplay HUD pass.
        [self encodeWorld:enc width:width height:height hud:NO];
        [self encodeMenu:enc width:width height:height forward:bf::V3{0,0,1}];return;
    }
    [self encodeWorld:enc width:width height:height hud:!((hudHidden||photo.active)&&!spawnMenu.visible)]; // openbf42.hud 0 hides it, not the spawn menu
    if(frameMonitor||bf::theGameConsole().open||bf::theGameConsole().showFps)[self encodeMenu:enc width:width height:height forward:bf::V3{} monitorOnly:YES];
}
#if TARGET_OS_IPHONE
// Draws what the last frame showed near the viewer, as seen from the sun.
// Long shadows (0.11.2): a second map, 500 m across and reaching up to planes near the flight
// ceiling, for what is past the near one.
- (void)encodeShadowMap:(id<MTLCommandBuffer>)command {
    shadowMapReady=farShadowReady=NO;std::vector<ShadowCaster> casters;casters.swap(shadowCasters);
    if(!openbf42Shadows()||!bf::clientSwitches().shadows){shadowMap=farShadowMap=nil;return;}
    if(!openbf42LongShadows())farShadowMap=nil;
    if(casters.empty())return;
    if(stormShade>0)casters.clear(); // nothing would show
    const NSUInteger size=openbf42GraphicsQuality()>=3?2048:1024;id<MTLDevice> gpu=device;
    auto target=[&](id<MTLTexture> current)->id<MTLTexture>{
        if(current.width==size)return current;
        auto description=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:size height:size mipmapped:NO];
        description.storageMode=MTLStorageModePrivate;description.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;
        return [gpu newTextureWithDescriptor:description];
    };
    id<MTLRenderPipelineState> casting=shadowPipeline;id<MTLDepthStencilState> depthTest=shadowDepthState;
    auto draw=[&](id<MTLTexture> map,const float4x4& matrix,float slopeClamp,bool far)->BOOL{
        auto pass=[MTLRenderPassDescriptor renderPassDescriptor];pass.depthAttachment.texture=map;
        pass.depthAttachment.loadAction=MTLLoadActionClear;pass.depthAttachment.storeAction=MTLStoreActionStore;pass.depthAttachment.clearDepth=1;
        auto enc=[command renderCommandEncoderWithDescriptor:pass];if(!enc)return NO;
        [enc setRenderPipelineState:casting];[enc setDepthStencilState:depthTest];[enc setCullMode:MTLCullModeNone];
        [enc setDepthBias:0 slopeScale:2.f clamp:slopeClamp]; // more on slopes; the constant part is in sunlight()
        for(const auto& caster:casters){
            if(!(far?caster.far:caster.near))continue;
            const float4x4 mvp=matrix*caster.world;[enc setVertexBytes:&mvp length:sizeof(mvp) atIndex:1];[enc setVertexBuffer:caster.vertices offset:0 atIndex:0];
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:caster.count indexType:MTLIndexTypeUInt32 indexBuffer:caster.indices indexBufferOffset:0];
        }
        [enc endEncoding];return YES;
    };
    shadowMap=target(shadowMap);if(!shadowMap)return;
    shadowMatrix=bf::sunShadowMatrix(standardMeshLighting.sunDirection,shadowEye,45,150,int(size));
    shadowMapReady=draw(shadowMap,shadowMatrix,.004f,false); // 1.2 m in the 300 m deep map
    if(!openbf42LongShadows())return;
    farShadowMap=target(farShadowMap);if(!farShadowMap)return;
    const auto reach=bf::shadowReach(standardMeshLighting.sunDirection,shadowEye.y,bf::longShadowLowest,bf::longShadowHighest,bf::longShadowRadius);
    farShadowSpan=reach.towardSun+reach.awayFromSun;
    farShadowMatrix=bf::sunShadowMatrixReaching(standardMeshLighting.sunDirection,shadowEye,bf::longShadowRadius,reach.towardSun,reach.awayFromSun,int(size));
    farShadowReady=draw(farShadowMap,farShadowMatrix,bf::shadowDepthOffset(1.2f,farShadowSpan),true);
}
// Local rounds only: online play already smooths its own view.
// Local rounds in a vehicle. Online play already smooths its own view.
- (BOOL)smoothsVehicleView { return demoTarget.empty()&&physicsPreview&&jeepWorld&&!remoteWorld&&!infantryEncounter&&jeepWorld->driving()&&jeepWorld->playerState().alive; }
// Which vehicle, seat and kind of view the smoothing belongs to.
- (int64_t)vehicleSeat {
    return int64_t(*jeepWorld->drivenModel())*4096+int64_t(*jeepWorld->occupiedControlNode())*2+(jeepWorld->firstPersonVehicleCamera()?1:0);
}
// The vehicle as the last simulation step left it, without scale.
- (bf::M4)steppedVehicleRoot {
    auto root=jeepWorld->modelWorld(*jeepWorld->drivenModel(),0);
    for(int c=0;c<3;++c)root.columns[c].xyz=simd_normalize(root.columns[c].xyz);
    return root;
}
// Bots' vehicles are smoothed in local games; online vehicles arrive from the network on their own path.
- (BOOL)smoothsFleet { return demoTarget.empty()&&physicsPreview&&jeepWorld&&!remoteWorld&&!infantryEncounter&&!snapshotCamera; }
// Every vehicle's hull as the last step left it, without scale; the index is the model. Removed
// vehicles keep a placeholder.
- (std::vector<bf::ViewPose>)vehicleRoots {
    std::vector<bf::ViewPose> roots(jeepWorld->modelCount());
    for(size_t model=0;model<roots.size();++model){
        if(jeepWorld->modelRemoved(model))continue;
        auto root=jeepWorld->modelWorld(model,0);
        for(int c=0;c<3;++c)root.columns[c].xyz=simd_normalize(root.columns[c].xyz);
        roots[model]=viewPose(root);
    }
    return roots;
}
// This frame's shift for each vehicle from where the step left its hull to where it is drawn. The
// player's own vehicle keeps its identity here: vehicleToView covers it.
- (void)updateFleetShift {
    fleetShift.assign(jeepWorld?jeepWorld->modelCount():0,matrix_identity_float4x4);
    fleetCarry.assign(fleetShift.size(),DrawRide{});
    if(![self smoothsFleet])return;
    const float part=jeepWorld->stepPart();const auto driven=jeepWorld->drivenModel();
    const auto standing=jeepWorld->standingOnModel(*physicsPreview); // what the player walks on keeps stepping with him
    for(size_t model=0;model<fleetShift.size();++model){
        if((driven&&*driven==model)||jeepWorld->modelRemoved(model))continue;
        if(!bf::fleetSmooths(jeepWorld->modelIsShip(model),standing&&*standing==model))continue;
        auto root=jeepWorld->modelWorld(model,0);for(int c=0;c<3;++c)root.columns[c].xyz=simd_normalize(root.columns[c].xyz);
        const auto shown=viewMatrix4(fleetView.apply(model,viewPose(root),part));
        fleetShift[model]=bf::originalMatrixMultiply(bf::originalRigidInverse(root),shown);fleetCarry[model]={bf::PrecisePose(root),bf::PrecisePose(shown)};
    }
}
// Parts keep their scale apart from the blend, which works on rotations alone.
static bf::ViewPose unscaledPose(bf::M4 m,float3& scale){
    for(int c=0;c<3;++c){scale[c]=simd_length(m.columns[c].xyz);if(scale[c]>1e-6f)m.columns[c].xyz/=scale[c];}
    return viewPose(m);
}
- (void)resetVehicleParts { partViews.clear();shownParts.clear();partModel=-1; }
// What each part and the first-person view show now, before a step moves them. Outside views are
// not smoothed here: the game moves them every drawn frame (cameraWorld(dt) in updateSpawnMenu), so
// a step-to-step correction would fight it and shake the view whenever the vehicle turns (0.10.0).
- (void)recordShownVehicle:(bf::ViewPose&)vehicle seat:(bf::ViewPose&)seat {
    const auto rootPose=viewPose([self steppedVehicleRoot]);vehicle=rootPose;
    const auto camera=viewPose(jeepWorld->playerCamera(*physicsPreview));
    seat=bf::poseRelativeTo(camera,rootPose);
    const auto model=*jeepWorld->drivenModel();const size_t count=jeepWorld->dynamics(model).graph.nodes.size();
    shownParts.resize(count);float3 scale;
    for(size_t node=0;node<count;++node)shownParts[node]=bf::poseRelativeTo(unscaledPose(jeepWorld->modelWorld(model,node),scale),rootPose);
}
- (void)stepVehicleParts:(const bf::ViewPose&)root {
    const auto model=*jeepWorld->drivenModel();const size_t count=jeepWorld->dynamics(model).graph.nodes.size();
    // A new vehicle, or poses recorded for another one, start unsmoothed.
    if(partModel!=int64_t(model)||partViews.size()!=count||shownParts.size()!=count){
        partViews.assign(count,bf::ViewSmoother(bf::ViewSmoother::vehicleReach));partModel=int64_t(model);
        if(shownParts.size()!=count)return;
    }
    float3 scale;
    for(size_t node=0;node<count;++node)
        partViews[node].step(shownParts[node],bf::poseRelativeTo(unscaledPose(jeepWorld->modelWorld(model,node),scale),root));
}
// What the player feels this frame, for rumble. Call once a frame: it collects the blasts since the last call.
- (bf::PlayerFeedback)playerFeedback {
    bf::PlayerFeedback out;
    if(!jeepWorld||!physicsPreview)return out;
    out.playing=jeepWorld->playerState().alive&&!physicsPreview->dead()&&!spawnMenu.visible&&!gamePaused;
    if(auto* armor=physicsPreview->obstacleArmor();armor&&armor->maxHitpoints>0)
        out.soldierHealth=std::clamp(armor->hitpoints/armor->maxHitpoints,0.f,1.f);
    if(auto model=jeepWorld->drivenModel())if(auto* armor=jeepWorld->dynamics(*model).armorFor(0);armor&&armor->maxHitpoints>0)
        out.vehicleHealth=std::clamp(armor->hitpoints/armor->maxHitpoints,0.f,1.f);
    out.shots=physicsPreview->cameraShakeCount();out.shotKick=physicsPreview->cameraShakeKick();
    const float3 listener=jeepWorld->playerCamera(*physicsPreview).columns[3].xyz;
    for(const auto& [position,radius]:feedbackBlasts){
        out.explosionDistances.push_back(simd_distance(position,listener));out.explosionRadii.push_back(radius);
    }
    feedbackBlasts.clear();
    if(jeepWorld->inLandOrWaterVehicle())if(auto model=jeepWorld->drivenModel())
        out.engine=std::clamp(simd_length(jeepWorld->dynamics(*model).body.linear.velocity)/25.f,0.f,1.f);
    return out;
}
// Where a part of a vehicle is drawn: blended between steps for the player's own vehicle.
- (bf::M4)partWorld:(size_t)model node:(size_t)node {
    auto world=jeepWorld->modelWorld(model,node);
    if(!partsSmoothed||partModel!=int64_t(model)||node>=partViews.size())return world;
    float3 scale;const auto root=viewPose([self steppedVehicleRoot]);
    auto shown=viewMatrix4(bf::poseOn(partViews[node].apply(bf::poseRelativeTo(unscaledPose(world,scale),root),jeepWorld->stepPart()),root));
    for(int c=0;c<3;++c)shown.columns[c].xyz*=scale[c];
    return shown;
}
- (BOOL)smoothsFootView { return demoTarget.empty()&&physicsPreview&&jeepWorld&&!remoteWorld&&!infantryEncounter&&!jeepWorld->driving()&&jeepWorld->playerState().alive&&!physicsPreview->dead(); }
// The camera of the last simulation step, plus the mouse movement waiting for the next one.
- (bf::M4)steppedFootCamera {
    return physicsPreview->cameraWorldAfterMouse(bf::soldierMouseAxis(pendingControls.mouseX,1.f/30,mouseSettings.sensitivity,false),
        bf::soldierMouseAxis(pendingControls.mouseY,1.f/30,mouseSettings.sensitivity,mouseSettings.invert));
}
#else
- (bf::M4)partWorld:(size_t)model node:(size_t)node { return jeepWorld->modelWorld(model,node); } // the Mac draws each step as it is
#endif
// partWorld, but for the player's own vehicle built from the hull's pose and the part's place on the hull
// in double, so the cockpit stays put around a first-person camera far out on a large map.
- (bf::PrecisePose)precisePartWorld:(size_t)model node:(size_t)node {
    const auto driven=jeepWorld->drivenModel();
    if(!driven||*driven!=model)return bf::PrecisePose([self partWorld:model node:node]);
    auto& graph=jeepWorld->dynamics(model).graph;auto& hull=graph.nodes.front()->object;
    const auto onHull=bf::poseInAncestor(graph.nodes.at(node)->object,hull);
    if(!onHull)return bf::PrecisePose([self partWorld:model node:node]);
    const auto exact=bf::PrecisePose(*onHull).on(bf::PrecisePose(hull.worldTransform()));
#if TARGET_OS_IPHONE
    if(partsSmoothed&&partModel==int64_t(model)&&node<partViews.size()){ // blended on the stepped hull, as partWorld does
        float3 scale;const auto root=[self steppedVehicleRoot];
        auto blended=viewMatrix4(partViews[node].apply(unscaledPose(exact.relativeTo(bf::PrecisePose(root)),scale),jeepWorld->stepPart()));
        for(int c=0;c<3;++c)blended.columns[c].xyz*=scale[c];
        return bf::PrecisePose(blended).on(bf::PrecisePose(root));
    }
#endif
    return exact;
}
- (void)encodeWorld:(id<MTLRenderCommandEncoder>)enc width:(float)width height:(float)height hud:(BOOL)hud {
    const bool eyePass=stereoEye.active; // a headset eye: the window's frame already moved the clocks and ran the effects
    if(photo.active&&!eyePass){ // photo mode (0.18.0): the free camera, flown by the keys (TerrainView), the mouse or a stick
        const double now=CACurrentMediaTime();const float seconds=photoClock>0?float(std::min(now-photoClock,.1)):0;photoClock=now;
        photo.look(pendingControls.mouseX,pendingControls.mouseY,.003f);pendingControls.mouseX=pendingControls.mouseY=0;
        if(padMove.x!=0||padMove.y!=0){photo.stickX=padMove.x;photo.stickY=padMove.y;}
        photo.step(seconds);snapshotCamera=photo.camera();
    }
    [enc setFragmentSamplerState:worldSampler atIndex:0];
    [enc setFragmentSamplerState:worldSampler atIndex:1];
    if(remoteWorld&&!eyePass&&!demoReader)++remoteRenderFrame;
    const char* renderStage="scene";
    try {
    float3 target={0,sea,0};
    float3 eye=target+float3{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)}*distance;
    if(walking) {eye=player.feet+float3{-extent/2,player.eyeHeight(),-extent/2};target=eye+float3{sinf(yaw)*cosf(pitch),sinf(pitch),cosf(yaw)*cosf(pitch)};}
    float4x4 view=bf::viewMatrix(eye,target),vehicleToView=matrix_identity_float4x4;
    bool seatSmoothed=false; // the seat view and the cockpit around it have their own correction
    // The view's camera in double and unshifted, and the view relative to it (a head turn, the headset's
    // eye). Models are placed relative to this camera, so a large map's coarse floats never reach what is
    // close to it: the hands, the weapon and the cockpit stay put on a 32 km map as on a 2 km one.
    std::optional<bf::PrecisePose> viewCamera;float4x4 viewFromCamera=matrix_identity_float4x4;
    DrawRide handsCarry,vehicleCarry; // what follows the drawn view and the drawn hull between steps
    if(physicsPreview) {
        auto camera=jeepWorld?jeepWorld->playerCamera(*physicsPreview):physicsPreview->cameraWorld();
        // The same camera from what it hangs on (the soldier, or the hull under a first-person seat),
        // used only where it is the game's camera give or take the float's rounding.
        bf::PrecisePose steppedCamera(camera);
        {
            std::optional<std::pair<bf::M4,bf::M4>> anchor;
            if(jeepWorld&&jeepWorld->driving())anchor=jeepWorld->cameraAnchor();
            else if(!jeepWorld||!jeepWorld->deathCameraActive())anchor=std::pair<bf::M4,bf::M4>{physicsPreview->state().object.worldTransform(),physicsPreview->cameraInSoldier()};
            if(anchor){const auto hung=bf::PrecisePose(anchor->second).on(bf::PrecisePose(anchor->first));if(hung.agrees(camera))steppedCamera=hung;}
        }
        viewCamera=steppedCamera;
        if(royale&&!snapshotCamera)if(const auto watched=royale->shownCamera(jeepWorld->stepPart())){camera=*watched;viewCamera=bf::PrecisePose(camera);}
#if TARGET_OS_IPHONE
        if([self smoothsFootView]&&!snapshotCamera){
            camera=viewMatrix4(footView.apply(viewPose([self steppedFootCamera]),jeepWorld->stepPart()));
            viewCamera=bf::PrecisePose(camera);handsCarry={steppedCamera,*viewCamera}; // the hands and weapon follow the view
        }
        partsSmoothed=false;
        if([self smoothsVehicleView]&&!snapshotCamera){
            const auto root=[self steppedVehicleRoot];const auto rootPose=viewPose(root);const float part=jeepWorld->stepPart();
            const auto shownRoot=vehicleView.apply(rootPose,part);
            vehicleToView=bf::originalMatrixMultiply(bf::originalRigidInverse(root),viewMatrix4(shownRoot));
            vehicleCarry={bf::PrecisePose(root),bf::PrecisePose(viewMatrix4(shownRoot))};
            partsSmoothed=partModel==int64_t(*jeepWorld->drivenModel())&&!partViews.empty();
            if(jeepWorld->firstPersonVehicleCamera()){ // the view turns on the hull: blended there, then placed on the drawn hull
                const auto seat=seatView.apply(viewPose(steppedCamera.relativeTo(bf::PrecisePose(root))),part);
                const auto shown=viewMatrix4(bf::poseOn(seat,shownRoot));
                camera=shown;seatSmoothed=true;
                viewCamera=bf::PrecisePose(viewMatrix4(seat)).on(vehicleCarry.to);handsCarry={steppedCamera,*viewCamera};
            }else if(const auto mode=jeepWorld->vehicleCameraMode();mode!=bf::VehicleCameraMode::Target){
                // Outside views follow the vehicle as drawn but stay level: they don't share its turns, rolls and pitches.
                // Chase, front and trace views travel with it; the flyby camera stands and only aims.
                // The game already moves these cameras every drawn frame, so nothing else smooths them.
                const float3 target=jeepWorld->cameraObjectWorld().columns[3].xyz;
                const float3 shown=(vehicleToView*float4{target.x,target.y,target.z,1}).xyz;
                camera=viewMatrix4(bf::aimAtShown(viewPose(camera),{target.x,target.y,target.z},{shown.x,shown.y,shown.z},mode!=bf::VehicleCameraMode::Flyby));
                if(mode==bf::VehicleCameraMode::Chase||mode==bf::VehicleCameraMode::Front) // the original keeps them 1 m above the ground
                    camera.columns[3].y=std::max(camera.columns[3].y,1.f+terrain.facetedCollisionSurfaceAt(camera.columns[3].x,camera.columns[3].z).height);
                viewCamera=bf::PrecisePose(camera);
            }
        }
#endif
        if(walker&&walker->occupied){camera=walker->camera(terrain);viewCamera=bf::PrecisePose(camera);}
        if(eagleFootCamera&&eagleSoldier&&!physicsPreview->dead()&&!physicsPreview->seated()&&!demoReader){
            const auto forward=camera.columns[2].xyz;
            bf::MatchOrbit orbit;
            orbit.yaw=std::atan2(forward.x,forward.z)+(eagleFootCamera==1?float(M_PI):0.f);
            orbit.pitch=std::clamp(-std::asin(std::clamp(float(forward.y),-1.f,1.f))+.32f,-1.25f,1.25f);
            orbit.distance=std::hypot(6.f,1.98f);
            const float3 pivot=camera.columns[3].xyz;
            camera=orbit.camera(terrain,pivot);
            camera.columns[3].xyz=jeepWorld->clipFootCamera(pivot,camera.columns[3].xyz);viewCamera=bf::PrecisePose(camera);
        }
        camera.columns[3].xyz+=float3{-extent/2,0,-extent/2};
        eye=camera.columns[3].xyz;target=eye+camera.columns[2].xyz;
        view=bf::originalRigidInverse(camera);
    }
    if(infantryEncounter) {
        auto camera=[self infantryCamera];viewCamera=bf::PrecisePose(camera);camera.columns[3].xyz+=float3{-extent/2,0,-extent/2};
        eye=camera.columns[3].xyz;view=bf::originalRigidInverse(camera);
    }
    if(remoteLevel&&remoteLevel->remoteWorld()){
        bf::M4 camera;std::pair<bf::M4,bf::M4> hung{};
        if(remoteLevel->remoteWorld()->cameraTransform(camera,0,true,&hung)){
            viewCamera=bf::PrecisePose(camera);
            if(hung.first.columns[3].w==1){ // first person: the camera from what it hangs on
                const auto exact=bf::PrecisePose(hung.second).on(bf::PrecisePose(hung.first));if(exact.agrees(camera))viewCamera=exact;
            }
            camera.columns[3].xyz+=float3{-extent/2,0,-extent/2};eye=camera.columns[3].xyz;target=eye+camera.columns[2].xyz;
            view=bf::originalRigidInverse(camera);
        }
    }
    // A replayed local round shows this port's smoothed view while the round agrees with the recording.
    const bool replayedOwnView=demoReader&&demoHaveCamera&&demoTarget.empty()&&physicsPreview&&jeepWorld&&!remoteLevel&&
        bf::PrecisePose(jeepWorld->playerCamera(*physicsPreview)).agrees(demoOriginalCamera,.25f,.05f);
    if(demoReader&&demoHaveCamera&&!replayedOwnView){
        auto camera=[self replayCameraPose];viewCamera=bf::PrecisePose(camera);handsCarry={};vehicleCarry={};seatSmoothed=false;vehicleToView=matrix_identity_float4x4;
#if TARGET_OS_IPHONE
        partsSmoothed=false;
#endif
        camera.columns[3].xyz+=float3{-extent/2,0,-extent/2};eye=camera.columns[3].xyz;target=eye+camera.columns[2].xyz;
        view=bf::originalRigidInverse(camera);
        if(!demoTarget.empty())hud=NO;
    }
    if(snapshotCamera) {
        auto camera=*snapshotCamera;viewCamera=bf::PrecisePose(camera);camera.columns[3].xyz+=float3{-extent/2,0,-extent/2};
        eye=camera.columns[3].xyz;view=bf::originalRigidInverse(camera);
    }
    if(!viewCamera){ // the map overview and the walk: the camera the look-at view was made from
        auto camera=bf::originalRigidInverse(view);camera.columns[3]=float4{eye.x,eye.y,eye.z,1};
        bf::PrecisePose unshifted(camera);unshifted.x+=double(extent)/2;unshifted.z+=double(extent)/2;viewCamera=unshifted;
    }
    // renderer.fieldOfView is passed directly to RenderView::setFieldOfView
    // (console 0x5b8114..0x5b8134). Willy's zero vehicleFov leaves it intact.
    // Server-owned cameras and soldiers use the level's RenderSetup just as a
    // hosted camera does, including while the deployment menu is showing.
    const bool gameplay=remoteWorld||infantryEncounter||walking||physicsPreview;
    const auto* soldierZoom=infantryEncounter&&infantryEncounter->humanControlled()?&infantryEncounter->actor(0).hand.zoom:
        jeepWorld?jeepWorld->soldierZoomView():nullptr;
    if(jeepWorld&&!remoteWorld)jeepWorld->updateVehicleCameraFov(vehicleViewSettings.fieldOfView);
    [self settleNightTap:demoReader?demoSeconds:CACurrentMediaTime()];
    const bool detached=!demoTarget.empty();
    const bool goggles=!detached&&[self gogglesActive];
    const float baseFov=jeepWorld&&jeepWorld->driving()?vehicleViewSettings.fieldOfView:(remoteWorld?remoteInfantryView.worldFieldOfView.value_or(startupWorldFieldOfView):soldierZoom?soldierZoom->fieldOfView:startupWorldFieldOfView);
    const float fieldOfView=demoReader&&demoHaveCamera&&demoTarget.empty()?demoFrame.fov:goggles?baseFov*.72f:baseFov;
    // The render traversal evaluates LOD from the eye that sees the mesh.
    // Restore the recorded inputs before the next physics or network tick.
    struct ReplayDrawCamera {
        Renderer* renderer;
        bool restore;
        bf::V3 eye;
        float fov;
        ~ReplayDrawCamera(){
            if(restore){renderer->objectManagerCameraPosition=eye;renderer->renderViewFieldOfView=fov;}
        }
    } replayDrawCamera{self,bool(demoReader),objectManagerCameraPosition,renderViewFieldOfView};
    renderViewFieldOfView=fieldOfView;
    const bf::V3 cameraWorldPosition=eye+bf::V3{extent/2,0,extent/2};
    lastCamera=bf::originalRigidInverse(view);lastCamera.columns[3].xyz=cameraWorldPosition; // photo mode starts here
    // RenderSetup0x5c5f74..88 writes ObjectManagerCamera for the next
    // object-frame phase (AreaObject), independently of audio ListenerBF.
    objectManagerCameraPosition=cameraWorldPosition;
    if(remoteLevel)if(auto* camera=remoteLevel->cachedManagerCamera()){
        auto pose=bf::originalRigidInverse(view);pose.columns[3].xyz=cameraWorldPosition;
        camera->setRootAbsoluteTransformation(demoReader&&demoHaveCamera?demoOriginalCamera:pose);
    }
    const auto displayFog=[&]{
        const auto level=modSky.displayFog(fog);if(!royale||!gameplay)return level;
        const auto at=cameraWorldPosition;return bf::royaleSight(level,at.y-std::max(terrain.facetedCollisionSurfaceAt(at.x,at.z).height,terrain.waterLevel));
    }();
    constexpr float worldNear=.05f;
    const float worldFar=gameplay?displayFog.viewDistance:30000.f;
    const float waterFar=gameplay&&!terrain.finiteWater&&!eyePass?std::max(worldFar,200.f):worldFar; // a headset eye keeps its own viewport
    auto projection=bf::metalReversedProjectionMatrix(width/height,fieldOfView,worldNear,worldFar);
    // The original water pass can see farther than the map's object frustum.
    // Place both frusta on the same reversed depth scale while keeping their
    // independent clip planes. Otherwise deep water can pass in front of a
    // nearer street or vehicle when looking down from a short-range map camera.
    const MTLViewport fullDepth={0,0,width,height,0,1};
    auto sceneDepth=fullDepth;
    if(waterFar>worldFar){
        sceneDepth.znear=double(worldNear)*(waterFar-worldFar)/(double(worldFar)*(waterFar-worldNear));
        [enc setViewport:sceneDepth];
    }
    sceneDepthNear=float(sceneDepth.znear); // what reads or writes a pixel's depth itself allows for it (sun shadows, clouds)
#if TARGET_OS_IPHONE
    if(gameplay&&!snapshotCamera){ // close thunder shakes the view (only the picture: the game's camera stays put)
        const double now=CACurrentMediaTime();
        const float shake=std::max(bf::thunderShake(now-weatherStart,lightningStrength),bf::explosionFlashes().shake(bf::explosionClock(),cameraWorldPosition)); // thunder, or a close explosion
        const float rough=.4f*[self airRoughness]; // a plane in a cloud or a storm trembles (0.24.0)
        if(std::max(shake,rough)>0){
            const auto turn=bf::thunderShakeAngles(std::max(shake,rough),now);
            const auto turnView=simd_matrix4x4(simd_quaternion(turn.x,simd::float3{1,0,0}))*simd_matrix4x4(simd_quaternion(turn.y,simd::float3{0,1,0}));
            view=turnView*view;viewFromCamera=turnView*viewFromCamera;
        }
    }
#endif
    if(eyePass){ // the game's camera, kept level on foot, with the head and the eye on it
        const auto camera=bf::originalRigidInverse(view);
        const auto base=jeepWorld&&jeepWorld->driving()?camera:bf::stereo::levelCamera(camera);
        view=simd::inverse(base*stereoEye.headEye);
        // The same relative to the view's camera: its turn alone, levelled the same way and moved to the eye.
        auto cameraTurn=viewCamera->matrix();cameraTurn.columns[3]=float4{0,0,0,1};
        const auto turned=cameraTurn*simd::inverse(viewFromCamera);
        const auto baseTurn=jeepWorld&&jeepWorld->driving()?turned:bf::stereo::levelCamera(turned);
        viewFromCamera=simd::inverse(baseTurn*stereoEye.headEye)*cameraTurn;
    }
    if(eyePass)projection=bf::stereo::withReverseDepthRange(bf::stereo::leftHandedProjection(stereoEye.projection),worldNear,worldFar);
    else stereoFar=worldFar;
    soldierSight=worldFar;
    soldierSightCosine=eyePass?-1:std::cos(std::atan(std::hypot(1/projection.columns[0].x,1/projection.columns[1].y))+.25f);
    soldierHeightShare=eyePass?0:.9f*projection.columns[1].y; // 1.8 m tall, in a picture two units high
    float4x4 mvp=projection*view;
    modHudWorldToClip=mvp;
    std::vector<NightGlowDraw> nightGlows;
    [self bindNightLighting:enc view:view projection:projection eye:cameraWorldPosition viewDistance:displayFog.viewDistance
                      width:width height:height glows:nightGlows];
    float4 fogRange={displayFog.start,displayFog.end,gameplay&&displayFog.enabled?1.f:0.f,0};
    float4 fogColor={displayFog.color.x,displayFog.color.y,displayFog.color.z,1};
    const float waterDepth=underwater?bf::cameraWaterDepth(terrain,waterSurface,surfaceState,cameraWorldPosition):0;
    // A Wake breaker can clear the eye by just a few centimetres.
    const float immersion=simd_smoothstep(0.f,terrain.finiteWater?.32f:.02f,waterDepth);
    if(vehicleAudio)vehicleAudio->setImmersion(waterMuffle*immersion);
    if(immersion>0){
        const float daylight=std::exp2(-waterDepth/11.f);
        const float waterEnd=std::max(2.f,underwater->visibility*std::sqrt(daylight));
        const float waterStart=-.24f*waterEnd;
        // Interpolate extinction slopes. A linear blend of the distances
        // would keep the view nearly clear until the very end of the dip.
        const float airRate=fogRange.z>0&&displayFog.end>displayFog.start?(1-immersion)/(displayFog.end-displayFog.start):0;
        const float waterRate=immersion/(waterEnd-waterStart);
        const float rate=airRate+waterRate;
        const float start=(airRate*displayFog.start+waterRate*waterStart)/rate;
        fogRange={start,start+1/rate,1,immersion};
        fogColor.xyz=simd_mix(displayFog.color,underwater->color*daylight,airRate>0?immersion:1.f);
        fogColor.w=1.f+immersion*(daylight-1.f);
    }
#if TARGET_OS_IPHONE
    if(mapCloudDrawing==bf::CloudDrawing::Volumetric&&gameplay&&immersion<=0){ // flying into a cloud fills the view with it
        const float target=std::clamp(cloudField.densityAt(cameraWorldPosition.x,cameraWorldPosition.y,cameraWorldPosition.z,surfaceState.x)*2,0.f,1.f)
            *cloudWakes.cutAt(cameraWorldPosition,CACurrentMediaTime()); // a plane's hole is clear inside too
        const double now=CACurrentMediaTime();const float seconds=cloudFogClock>0?float(std::min(now-cloudFogClock,.25)):0;cloudFogClock=now; // online too
        cloudInside+=(target-cloudInside)*(1-std::exp(-seconds/.2f));
        if(cloudInside>.002f){
            const simd::float3 sunColour=[self cloudSunColour],lit=[self cloudAmbient]+sunColour*.45f;
            const float shouldered[3]={bf::clouds::cloudShoulder(lit.x),bf::clouds::cloudShoulder(lit.y),bf::clouds::cloudShoulder(lit.z)};
            const float sun[3]={sunColour.x,sunColour.y,sunColour.z};
            const auto cloud=bf::cloudInsideColour(shouldered,sun); // white inside, not the map's fog colour
            const bool mapFog=fogRange.z>0; // with the map's fog off, the cloud brings its own
            const auto f=bf::fogInsideCloud({mapFog?fogRange.x:1e5f,mapFog?fogRange.y:2e5f,fogColor.x,fogColor.y,fogColor.z},cloudInside,cloud.data());
            fogRange={f.start,f.end,1,fogRange.w};fogColor.xyz=simd::float3{f.r,f.g,f.b};
        }
    }else{cloudInside=0;cloudFogClock=0;}
    if(gameplay)fogColor.w*=bf::weatherDim(weatherLook); // the whole world dimmer under rain and storm (worldFog)
#endif
    [enc setFragmentBytes:&fogRange length:sizeof(fogRange) atIndex:3];[enc setFragmentBytes:&fogColor length:sizeof(fogColor) atIndex:4];
    { // the air (worldFog's buffer 17): dawn's light and mist, the wet look of rain; neutral otherwise
        struct {float4 screen,up,mist,mistColour,wet,sky,tint,east,north,ground;float4 flash[4];float4 flashPower;float4 snow,snowColour,shelter;} air={};
        for(auto& f:air.flash)f.w=1; // an empty slot's reach (its power is 0): never a division by 0 in the shader
        if(gameplay){ // the four nearest explosions' flashes (explosion_flash.hpp), in view space
            const auto lit=bf::explosionFlashes().lit(bf::explosionClock(),cameraWorldPosition);
            for(size_t i=0;i<lit.size();++i){
                const float3 at=lit[i].position-float3{extent/2,0,extent/2};const float4 v=view*float4{at.x,at.y,at.z,1};
                air.flash[i]={v.x,v.y,v.z,25};air.flashPower[int(i)]=1.2f*lit[i].strength;
            }
        }
        air.east={view.columns[0].x,view.columns[0].y,view.columns[0].z,0};air.north={view.columns[2].x,view.columns[2].y,view.columns[2].z,0};
        air.screen=bf::stereo::screenRays(projection,width,height); // also right for a lopsided eye
        air.up={view.columns[1].x,view.columns[1].y,view.columns[1].z,cameraWorldPosition.y};air.tint={1,1,1,1};
#if TARGET_OS_IPHONE
        if(gameplay){
            air.tint={airLook.tint.x,airLook.tint.y,airLook.tint.z,1};
            air.ground={cameraWorldPosition.x,cameraWorldPosition.z,0,0};
            air.snow.z=terrain.waterLevel==0?-1e6f:terrain.waterLevel+.1f;
            if(waterSurface.side()&&!terrain.finiteWater&&immersion<=0&&cameraWorldPosition.y>terrain.waterLevel&&bf::clientSwitches().plainSeaBed)air.snow.w=3; // 3 m down, seen from above
            const bool wetted=airLook.wet>0&&immersion<=0&&openbf42WetLook()&&bf::clientSwitches().wetLook,snowy=snowCover>0&&immersion<=0;
            if(wetted){air.wet={airLook.wet,airLook.sheen,0,0};air.sky={fogColor.x,fogColor.y,fogColor.z,1};}
            if(snowy){ // lying snow (0.24.0), as light as the map is
                const float3 shade=standardMeshLighting.globalAmbient+standardMeshLighting.ambient+standardMeshLighting.diffuse*.6f;
                const float light=(.45f+.55f*std::clamp(.2126f*shade.x+.7152f*shade.y+.0722f*shade.z,0.f,1.f))*(night?.15f:1.f); // the ground's own light is in its picture: half of this holds on a dim map
                const float3 white=airLook.tint*float3{.95f,.97f,1}*(night?.5f:1.f);
                air.snow.x=snowCover;air.snow.y=.74f*light;air.snowColour={white.x,white.y,white.z,1};
                if(!snowPatches)[self makeSnowPatches];
            }
            if(wetted||snowy){
                if(shelterTexture&&shelterNow.made()&&bf::clientSwitches().roofs)air.shelter={shelterNow.corner.x,shelterNow.corner.y,1/bf::ShelterWindow::size,shelterNow.low};
                if(!groundSlopes&&!terrain.landscape&&!terrain.heights.empty()&&terrain.side>1&&terrain.worldSize>0){ // once a map
                    const auto levels=bf::groundNormalLevels(terrain.heights,terrain.side,terrain.worldSize); // with a halving for each distance
                    const NSUInteger finest=bf::groundNormalSide(terrain.side);
                    auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:finest height:finest mipmapped:YES];
                    td.mipmapLevelCount=levels.size();td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead;
                    groundSlopes=levels.empty()?nil:[device newTextureWithDescriptor:td];
                    for(NSUInteger k=0;groundSlopes&&k<levels.size();++k){
                        const NSUInteger s=finest>>k;
                        [groundSlopes replaceRegion:MTLRegionMake2D(0,0,s,s) mipmapLevel:k withBytes:levels[k].data() bytesPerRow:s*4];
                    }
                }
                if(groundSlopes)air.ground={cameraWorldPosition.x,cameraWorldPosition.z,1/terrain.worldSize,.5f/float(terrain.side)};
            }
            if(airLook.mistDensity>0&&immersion<=0&&bf::clientSwitches().mist){
                if(!(mistFloor==mistFloor)){ // the lowest ground, once a map
                    lowestGround=terrain.waterLevel;if(!terrain.heights.empty())lowestGround=*std::min_element(terrain.heights.begin(),terrain.heights.end());
                }
                mistFloor=bf::mistBase(terrain.waterLevel,lowestGround); // it rises with a storm's sea (0.24.0)
                air.mist={mistFloor,airLook.mistDensity,airLook.mistFalloff,0};
                const auto mist=simd_min(fogColor.xyz*airLook.mistTint,simd::float3{1,1,1});air.mistColour={mist.x,mist.y,mist.z,1};
            }
        }
#endif
        [enc setFragmentBytes:&air length:sizeof(air) atIndex:17];[enc setFragmentTexture:(groundSlopes?:whiteTexture) atIndex:10]; // the ground's slopes
#if TARGET_OS_IPHONE
        [enc setFragmentTexture:(shelterTexture?:whiteTexture) atIndex:12];[enc setFragmentTexture:(snowPatches?:whiteTexture) atIndex:13]; // the roofs, the snow's unevenness
#endif
    }
    [enc setVertexBytes:&view length:sizeof(view) atIndex:6];
    float objectOpacity=1;[enc setFragmentBytes:&objectOpacity length:sizeof(objectOpacity) atIndex:2];
    [enc setRenderPipelineState:pipeline]; [enc setDepthStencilState:depthState];
    [enc setCullMode:MTLCullModeNone];
    [enc setVertexBytes:&mvp length:sizeof(mvp) atIndex:1];
    float4 right4={view.columns[0].x,view.columns[1].x,view.columns[2].x,0};
    float4 up4={view.columns[0].y,view.columns[1].y,view.columns[2].y,0};
    [enc setVertexBytes:&right4 length:sizeof(right4) atIndex:2];
    [enc setVertexBytes:&up4 length:sizeof(up4) atIndex:5];
    auto skyWorld=bf::transform(eye+float3{0,skyAppearance.heightOffset,0},float3{skyAppearance.rotationDegrees,0,0});
    auto skyMvp=(eyePass?bf::stereo::withReverseDepthRange(projection,.05f,30000.f):bf::metalReversedProjectionMatrix(width/height,fieldOfView))*view*skyWorld;
    [enc setRenderPipelineState:skyPipeline];[enc setDepthStencilState:skyDepthState];
    [enc setVertexBytes:&skyMvp length:sizeof(skyMvp) atIndex:1];
    if(night){
        const auto camera=bf::originalRigidInverse(view);const auto sky=bf::stereo::skyRays(camera,projection);
        const float4 rays[]={sky[0],sky[1],sky[2],{}};
        [enc setRenderPipelineState:nightSkyPipeline];
        [enc setVertexBytes:rays length:sizeof(rays) atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }
#if TARGET_OS_IPHONE
    else if(cleanSky&&mapCloudDrawing==bf::CloudDrawing::Volumetric&&gameplay&&!eyePass){ // the eyes: the painted sky for now // Volumetric sky: Clean, instead of the painted sky box
        auto camera=bf::originalRigidInverse(view);[self drawCleanSky:enc camera:camera projection:projection];
    }
#endif
    else for(auto& batch:skyBatches){[enc setVertexBuffer:batch.vertices offset:0 atIndex:0];[enc setFragmentTexture:batch.texture atIndex:0];[enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:batch.count indexType:MTLIndexTypeUInt32 indexBuffer:batch.indices indexBufferOffset:0];}
    [enc setRenderPipelineState:pipeline];[enc setDepthStencilState:depthState];
    [enc setVertexBytes:&mvp length:sizeof(mvp) atIndex:1];
    if(!night&&cloudTexture&&![self modCloudsAreVolumetric]&&immersion<1&&!eyePass){
        auto camera=bf::originalRigidInverse(view);camera.columns[3].xyz=cameraWorldPosition;
        [self drawModClouds:enc camera:camera projection:projection];
        [enc setRenderPipelineState:pipeline];[enc setDepthStencilState:depthState];
    }
#if TARGET_OS_IPHONE
    if(mapCloudDrawing==bf::CloudDrawing::Original&&immersion<1&&!eyePass){ // the map's own flat layer
        auto camera=bf::originalRigidInverse(view);camera.columns[3].xyz=cameraWorldPosition;
        [self drawMapClouds:enc camera:camera projection:projection];
        [enc setRenderPipelineState:pipeline];[enc setDepthStencilState:depthState];
    }
    if(gameplay&&immersion<1){ // the clouds themselves come after the world, below
        // The weather's grey veil over the sky, and inside a cloud the whole sky is cloud, past the reach of the march too.
        if(airLook.skyAmount>0&&dawnSkyPipeline){ // dawn over the painted sky, before the weather's grey
            auto camera=bf::originalRigidInverse(view);
            const auto sky=bf::stereo::skyRays(camera,projection);const simd::float4 frame[]={sky[0],sky[1],sky[2],{0,0,0,0}};
            simd::float3 sun=standardMeshLighting.sunDirection;sun=simd_length(sun)>1e-4f?simd_normalize(sun):simd::float3{0,1,0};if(sun.y<0)sun=-sun;
            const struct {simd::float4 horizon,zenith,sun;} dawn={{airLook.skyHorizon.x,airLook.skyHorizon.y,airLook.skyHorizon.z,airLook.skyAmount},
                {airLook.skyZenith.x,airLook.skyZenith.y,airLook.skyZenith.z,0},{sun.x,sun.y,sun.z,.8f}};
            [enc setRenderPipelineState:dawnSkyPipeline];[enc setDepthStencilState:skyDepthState];
            [enc setVertexBytes:frame length:sizeof(frame) atIndex:0];[enc setFragmentBytes:&dawn length:sizeof(dawn) atIndex:1];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        }
        const float veil=std::max(bf::weatherSkyVeil(weatherLook),mapCloudDrawing==bf::CloudDrawing::Volumetric?cloudInside:0.f);
        if(veil>.002f){
            const float4 color={fogColor.x,fogColor.y,fogColor.z,veil};
            const HudVertex cloudFill[]={{{-1,-1,0,1},color},{{3,-1,0,1},color},{{-1,3,0,1},color}};
            [enc setRenderPipelineState:crosshairPipeline];[enc setDepthStencilState:skyDepthState];
            [enc setVertexBytes:cloudFill length:sizeof(cloudFill) atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        }
        [enc setRenderPipelineState:pipeline];[enc setDepthStencilState:depthState];
    }
#endif
    if(immersion>0){
        const float4 color={fogColor.x,fogColor.y,fogColor.z,immersion};
        const HudVertex waterBackground[]={{{-1,-1,0,1},color},{{3,-1,0,1},color},{{-1,3,0,1},color}};
        [enc setRenderPipelineState:crosshairPipeline];[enc setDepthStencilState:skyDepthState];
        [enc setVertexBytes:waterBackground length:sizeof(waterBackground) atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc setRenderPipelineState:pipeline];[enc setDepthStencilState:depthState];
    }
#if TARGET_OS_IPHONE
    const bool casting=openbf42Shadows()&&bf::clientSwitches().shadows&&gameplay&&!night&&!directionalMeshLighting&&!terrain.landscape,shaded=shadowMapReady&&casting;
    const bool longCasting=casting&&openbf42LongShadows(),longShaded=shaded&&longCasting&&farShadowReady&&farShadowMap;
    shadowEye=eye;shadowCasters.clear();nearCasterCount=farCasterCount=0;
    if(shaded){
        const auto sun=bf::shadowSun(standardMeshLighting.sunDirection);const auto sunView=view*float4{sun.x,sun.y,sun.z,0};
        const float longTexel=2*bf::longShadowRadius/float(farShadowMap?farShadowMap.width:1); // an offset of 1.5 texels: low jeeps and prone soldiers still cast
        // The volumetric clouds' shadows (0.13.0): where each point's ray to the sun crosses the middle of
        // their layer, on their picture, drifting with them. The clouds are in the map's coordinates,
        // half the map further along than what is drawn.
        simd::float3 cloudSun=simd_length(standardMeshLighting.sunDirection)>1e-4f?simd_normalize(standardMeshLighting.sunDirection):simd::float3{0,1,0};
        if(cloudSun.y<0)cloudSun=-cloudSun;
        const bool cloudShadows=bf::clientSwitches().cloudShadows&&mapCloudDrawing==bf::CloudDrawing::Volumetric&&cloudHillsTexture&&cloudNoiseTexture&&emptyVolume&&cloudSun.y>.05f;
        // Under a storm's closed deck every place has the same shade and no thing throws a shadow: no lookups
        // for any pixel, and no shadow maps drawn (0.24.1).
        stormShade=cloudShadows&&weatherLook.overcast>=.97f&&!weatherLook.cold?.78f:0;
        float4x4 cloudMatrix=matrix_identity_float4x4;
        if(cloudShadows){
            const float period=cloudField.hillsPeriod,middle=(cloudField.bottom()+cloudField.top())*.5f,time=surfaceState.x;
            const float sx=cloudSun.x/cloudSun.y,sz=cloudSun.z/cloudSun.y,half=extent/2;
            cloudMatrix=float4x4{float4{1/period,0,0,0},float4{-sx/period,-sz/period,0,0},float4{0,1/period,0,0},
                float4{(half+sx*middle-cloudField.driftX*time)/period,(half+sz*middle-cloudField.driftZ*time)/period,0,1}};
        }
        const auto ownDepth=bf::screenDepthWithin(sceneDepthNear); // the scene's share of the depth range on maps with a short view
        const ShadowView shadowView{bf::screenToShadow(shadowMatrix,eye,projection,view)*ownDepth,
            longShaded?bf::screenToShadow(farShadowMatrix,eye,projection,view)*ownDepth:matrix_identity_float4x4,
            cloudShadows?bf::screenToShadow(cloudMatrix,eye,projection,view)*ownDepth:matrix_identity_float4x4,
            {1/width,1/height,bf::shadowStrength(standardMeshLighting.globalAmbient+standardMeshLighting.ambient,standardMeshLighting.diffuse),stormShade},
            bf::stereo::screenRays(projection,width,height),
            {sunView.x,sunView.y,sunView.z,0},
            {bf::shadowDepthOffset(.12f,300),longShaded?bf::shadowDepthOffset(1.5f*longTexel,farShadowSpan):0.f,longShaded?1.f:0.f,
             cloudField.hillsPeriod/std::max(cloudField.fillPeriod,1.f)},
            {cloudShadows?.85f:0.f,cloudField.hillsPeriod/std::max(cloudField.clearPeriod,1.f),cloudField.clearShare,cloudField.fill}};
        [enc setFragmentBytes:&shadowView length:sizeof(shadowView) atIndex:15];[enc setFragmentTexture:shadowMap atIndex:4];
        [enc setFragmentTexture:longShaded?farShadowMap:shadowMap atIndex:5]; // a map is always bound; the near one stands in when off
        [enc setFragmentTexture:cloudShadows?cloudHillsTexture:whiteTexture atIndex:8];[enc setFragmentTexture:cloudShadows?cloudNoiseTexture:emptyVolume atIndex:9];
    }
    [enc setRenderPipelineState:shaded?terrainShadowPipeline:groundPipeline];[enc setDepthStencilState:depthState];
#endif
    [enc setFragmentTexture:detailTexture atIndex:1];
    [enc setFragmentTexture:terrainTexture atIndex:0];
    [enc setVertexBuffer:vertices offset:0 atIndex:0];
    // Reuse the source cells at the original unwrapped tile offsets. Coalesce
    // adjacent visible cells from the shared index buffer into one submission.
    if(!terrainPages.empty())[enc setFragmentSamplerState:terrainPageSampler atIndex:0];
    terrainTrianglesAvailable=terrainTrianglesDrawn=0;
    float terrainRadius=bf::WaterSurface::visibleRadius(fieldOfView,width/height,gameplay?displayFog.viewDistance:extent*1.5f);
    if(!terrain.landscape)for(const auto offset:terrain.renderTileOffsets(eye+float3{extent/2,0,extent/2},terrainRadius)) {
        auto world=matrix_identity_float4x4;world.columns[3].xyz=offset;
        auto terrainView=view*world,terrainMvp=projection*terrainView;
        [enc setVertexBytes:&terrainMvp length:sizeof(terrainMvp) atIndex:1];
        [enc setVertexBytes:&terrainView length:sizeof(terrainView) atIndex:6];
        terrainTrianglesAvailable+=indexCount/3;
        const auto submit=[&](NSUInteger start,NSUInteger count){
            terrainTrianglesDrawn+=count/3;
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:count indexType:MTLIndexTypeUInt32
                indexBuffer:indices indexBufferOffset:start*sizeof(uint32_t)];
        };
        if(auditDisableSurfaceCulling&&terrainPages.empty()){submit(0,indexCount);continue;}
        NSUInteger first=0,count=0;
        id<MTLTexture> bound=nil;
        for(const auto& block:terrainBlocks){
            if(!auditDisableSurfaceCulling&&boundsOutsideClip(block.bounds,terrainMvp))continue;
            if(!terrainPages.empty()){
                const auto& page=terrainPages.at(block.firstCell);
                id<MTLTexture> base=page.base?page.base:terrainTexture;
                if(bound!=base){
                    if(count){submit(first,count);count=0;}
                    [enc setFragmentTexture:base atIndex:0];
                    [enc setFragmentTexture:(page.detail?page.detail:detailTexture) atIndex:1];
                    bound=base;
                }
            }
            for(size_t i=block.firstCell;i<block.endCell;++i){
                const auto& cell=terrainCells[i];
                if(!auditDisableSurfaceCulling&&boundsOutsideClip(cell.bounds,terrainMvp))continue;
                if(count&&first+count!=cell.firstIndex){submit(first,count);count=0;}
                if(!count)first=cell.firstIndex;
                count+=cell.indexCount;
            }
        }
        if(count)submit(first,count);
    }
    if(!terrainPages.empty()){
        [enc setFragmentSamplerState:worldSampler atIndex:0];
        [enc setFragmentTexture:detailTexture atIndex:1];
        [enc setFragmentTexture:terrainTexture atIndex:0];
    }
    [enc setVertexBytes:&mvp length:sizeof(mvp) atIndex:1];
    [enc setVertexBytes:&view length:sizeof(view) atIndex:6];
    const float meshViewDistance=gameplay?displayFog.viewDistance:0.f;
    if(directionalMeshLighting)[enc setVertexBytes:&meshViewDistance length:sizeof(meshViewDistance) atIndex:10];
    if(!landscapeBatches.empty()){
        const float reference=-1;
        [enc setFragmentBytes:&reference length:sizeof(reference) atIndex:5];
        [enc setRenderPipelineState:directionalMeshLighting?meshLandscapePipeline:solidSceneryPipeline];
        for(const auto& batch:landscapeBatches){
            if(directionalMeshLighting)[enc setFragmentTexture:batch.landscapeDetail atIndex:1];
            [enc setVertexBuffer:batch.vertices offset:0 atIndex:0];
            [enc setFragmentTexture:batch.texture atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:batch.count];
            terrainTrianglesDrawn+=batch.count/3;
        }
        terrainTrianglesAvailable=terrainTrianglesDrawn;
    }
    // One immutable pose per tree for this submission. Trunks, cutouts and
    // camera-facing leaves share it even when collected into different material batches.
    id<MTLBuffer> treeTransforms=nil;
    if(!treeSwayInstances.empty()){
        treeTransforms=[device newBufferWithLength:treeSwayInstances.size()*sizeof(float4x4)
            options:MTLResourceStorageModeShared|MTLResourceCPUCacheModeWriteCombined];
        bf::demand(treeTransforms!=nil,"Cannot allocate tree transforms");
        auto* matrices=static_cast<float4x4*>(treeTransforms.contents);
#if TARGET_OS_IPHONE
        const bf::WeatherLook gusts=weatherLook; // storms bend the trees further and faster
#else
        const bf::WeatherLook gusts{};
#endif
        const bool enabled=(remoteLevel?remoteLevel->renderSettings().treeSwayEnabled:scene.treeSwayEnabled)||bf::weatherGust(gusts)>.5f;
        const float seconds=auditTreeSwayTime.value_or(float(surfaceState.x));
        const float viewLodScale=fieldOfView==startupWorldFieldOfView?1.f:bf::originalRenderViewFovModifier(fieldOfView,startupWorldFieldOfView);
        for(size_t slot=0;slot<treeSwayInstances.size();++slot){
            const auto& tree=scene.instances[treeSwayInstances[slot]];
            const auto& sway=*tree.treeSway;
            auto world=tree.matrix;
            const float distance2=simd_distance_squared(cameraWorldPosition,world.columns[3].xyz);
            world.columns[3].xyz-=float3{extent/2,0,extent/2};
            matrices[slot]=enabled?world*bf::treeAmbientSway(sway.direction,sway.phasesAndSpeed,bf::weatherSwayRange(sway.rangeDegrees,gusts),
                seconds,distance2,viewLodScale,sway.primaryRate,sway.hasSecondaryRate?sway.windFactor:0.f,sway.secondaryRate):world;
        }
    }
    std::vector<const DrawBatch*> transparentScenery;
    mappedDrawCalls=0;
    const auto mappedSun=(view*simd_make_float4(standardMeshLighting.sunDirection,0)).xyz;
    const auto mappedSecondary=(view*simd_make_float4(standardMeshLighting.secondaryDirection,0)).xyz;
    auto bindNormalMapping=[&](const DrawBatch& batch,const float4x4& modelView,bool blend,float trackOffset){
        ++mappedDrawCalls;
        const auto material=makeNormalMapLight(standardMeshLighting,mappedSun,mappedSecondary,
            batch.materialDiffuse,batch.normalAmbient,batch.normalEmissive,batch.materialSpecular,
            batch.lightingSpecular?batch.materialSpecularPower:0.f);
        const auto normals=transpose(inverse(modelView));
        const float reference=batch.alphaTest?batch.alphaTestRef:batch.transparent?0.f:-1.f;
        const float2 options={batch.glossTexture?1.f:0.f,batch.transparent?1.f:0.f};
        [enc setRenderPipelineState:blend?mappedBlended:mappedOpaque];
        const auto normalFrame=batch.posedNormals?batch.posedNormals->frame(device,batch):batch.normalFrame;
        [enc setVertexBuffer:normalFrame offset:0 atIndex:8];
        [enc setVertexBytes:&normals length:sizeof(normals) atIndex:4];
        [enc setVertexBytes:&trackOffset length:sizeof(trackOffset) atIndex:16];
        [enc setFragmentBytes:&reference length:sizeof(reference) atIndex:5];
        [enc setFragmentBytes:&options length:sizeof(options) atIndex:6];
        [enc setFragmentBytes:&material length:sizeof(material) atIndex:9];
        [enc setFragmentTexture:batch.normalTexture atIndex:3];
        [enc setFragmentTexture:(batch.glossTexture?batch.glossTexture:batch.normalTexture) atIndex:11]; // 4 holds the sun shadows all frame
    };
    auto drawScenery=[&](const DrawBatch& batch){
        [enc setVertexBytes:&mvp length:sizeof(mvp) atIndex:1];
        [enc setVertexBytes:&view length:sizeof(view) atIndex:6];
        [enc setFrontFacingWinding:MTLWindingClockwise];
        [enc setCullMode:batch.twoSided?MTLCullModeNone:MTLCullModeBack];
        [enc setDepthStencilState:batch.depthWrite?depthState:transparentDepthState];
#if TARGET_OS_IPHONE
        const bool snowed=snowCover>0,baked=(objectLightmaps||shaded||snowed)&&!batch.transparent;const auto bakedPipeline=batch.treeSway?(shaded?treeLightmapShadowPipeline:treeLightmapPipeline):shaded?lightmapShadowPipeline:lightmapPipeline;
        const id<MTLTexture> bakedLayers=objectLightmaps?:emptyLayers,bakedPalette=lightmapPalette?:whiteTexture;
#else
        const bool snowed=false,baked=false;const id<MTLRenderPipelineState> bakedPipeline=nil;const id<MTLTexture> bakedLayers=nil,bakedPalette=nil;
#endif
        if(batch.treeSway){
            [enc setRenderPipelineState:baked?bakedPipeline:directionalMeshLighting?treeLandscapePipeline:batch.transparent?treeTransparentPipeline:batch.alphaTest?treeCutoutPipeline:treeSolidPipeline];
            const float landscapeDistance=directionalMeshLighting&&!forestDraw.resident?meshViewDistance:0.f;
            [enc setVertexBytes:&landscapeDistance length:sizeof(landscapeDistance) atIndex:10];
            [enc setVertexBuffer:treeTransforms offset:0 atIndex:11];
        }else [enc setRenderPipelineState:baked?bakedPipeline:directionalMeshLighting?meshLandscapePipeline:batch.transparent?vehicleTransparentPipeline:batch.alphaTest?meshParticleOpaquePipeline:solidSceneryPipeline];
        if(directionalMeshLighting)[enc setFragmentTexture:whiteTexture atIndex:1];
        if(baked){[enc setFragmentTexture:bakedLayers atIndex:2];[enc setFragmentTexture:bakedPalette atIndex:3];}
        const float opacity=1;[enc setFragmentBytes:&opacity length:sizeof(opacity) atIndex:2];
        const float reference=(directionalMeshLighting||baked)&&!batch.alphaTest?-1.f:batch.alphaTestRef;
        [enc setFragmentBytes:&reference length:sizeof(reference) atIndex:5];
        if(normalMapping&&batch.normalFrame&&!(baked&&snowed))bindNormalMapping(batch,view,batch.transparent,0); // snow lies on the plain shader's
        [enc setVertexBuffer:batch.vertices offset:0 atIndex:0];[enc setFragmentTexture:batch.texture atIndex:0];
        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:batch.count indexType:MTLIndexTypeUInt32 indexBuffer:batch.indices indexBufferOffset:0];
    };
    for(auto& moving:movingScenery) {
        if(eagleCtf&&eagleCtf->hidden(moving.instance))continue;
        if(collectibles&&collectibles->hidden(moving.instance))continue;
        const auto& instance=scene.instances[moving.instance];
        const bool articulated=walker&&walker->instance==moving.instance;
        if(articulated&&!snapshotCamera&&walker->hideBody(terrain))continue;
        const auto* wave=eagleCtf?eagleCtf->wave(moving.instance):nullptr;
        const uint64_t tick=wave&&jeepWorld?jeepWorld->eagleWorldTick():0;
        if(moving.revision!=instance.poseRevision||(wave&&moving.waveTick!=tick)){
            moving.waveTick=tick;
            const auto& parts=scene.meshes.at(instance.mesh).parts;
            for(size_t p=0;p<moving.parts.size();++p){
                const auto index=moving.parts[p];const auto* geometry=&parts[index];
                bf::MeshPart animated;
                if(wave){animated=*geometry;wave->sample(animated,index);geometry=&animated;}
                if(articulated){
                    animated=*geometry;walker->animate(animated);geometry=&animated;
                    if(!directionalMeshLighting)walkerShade=walkerContact(device,whiteTexture,*walker,terrain,animated);
                }
                auto sceneryData=sceneryVertices(*geometry,articulated?walker->matrix():instance.matrix,extent,defaultModelColor,directionalMeshLighting?&standardMeshLighting:nullptr,moving.treeSlot);
                if(moving.batches[p].normalTexture){
                    std::vector<NormalMapBasis> axes;
                    appendNormalFrames(axes,*geometry,articulated?walker->matrix():instance.matrix);
                    moving.batches[p].normalFrame=uploadNormalFrames(device,axes);
                }
                // Retain the previous upload for any in-flight Metal command.
                moving.batches[p].vertices=[device newBufferWithBytes:sceneryData.data() length:sceneryData.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
                bf::demand(moving.batches[p].vertices!=nil,"Cannot refresh animated scenery geometry");
            }
            moving.revision=instance.poseRevision;
        }
        if(articulated&&walkerShade.count)transparentScenery.push_back(&walkerShade);
        for(const auto& batch:moving.batches){
            if(batch.transparent)transparentScenery.push_back(&batch);else drawScenery(batch);
        }
    }
    for(auto& batch:batches) {
        if(batch.transparent)transparentScenery.push_back(&batch);else drawScenery(batch);
    }
    if(scene.bfvForest){
        const float zoom=fieldOfView==startupWorldFieldOfView?1.f:bf::originalRenderViewFovModifier(fieldOfView,startupWorldFieldOfView);
        forestDraw.draw(enc,device,depthState,transparentDepthState,*scene.bfvForest,cameraWorldPosition,extent,mvp,view,zoom,standardMeshLighting,normalMapping);
    }
    if(undergrowth){
        [enc setVertexBytes:&mvp length:sizeof(mvp) atIndex:1];
        [enc setVertexBytes:&view length:sizeof(view) atIndex:6];
        [enc setCullMode:MTLCullModeBack];[enc setFrontFacingWinding:MTLWindingClockwise];
        [enc setDepthStencilState:depthState];
        [enc setRenderPipelineState:residentGrass?residentGrassPipeline:undergrowthPipeline];
        [enc setFragmentTexture:undergrowth->atlas atIndex:0];
        [enc setFragmentTexture:terrainTexture atIndex:1];
        if(residentGrass){
            if(!auditHideUndergrowth)residentGrass->draw(enc,mvp,extent);
        }else if(!auditHideUndergrowth)for(const auto& draw:undergrowth->visible(terrain,cameraWorldPosition,device)){
            if(boundsOutsideClip(draw.patch->bounds,mvp))continue;
            const float2 coverage={draw.fade,std::min(100,int(draw.fade*255.f))/255.f};
            [enc setFragmentBytes:&coverage length:sizeof(coverage) atIndex:2];
            [enc setVertexBuffer:draw.patch->vertices offset:0 atIndex:0];
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:draw.patch->indexCount
                indexType:MTLIndexTypeUInt32 indexBuffer:draw.patch->indices indexBufferOffset:0];
        }
    }
    cockpitOpaqueBatches=cockpitTransparentBatches=rigidBatchesDrawn=rigidBatchesCulled=0;
    struct DeferredVehicleBatch { DrawBatch batch;float4x4 modelView,clip;uint8_t alpha;bool cockpit,cabinShell; };
    std::vector<DeferredVehicleBatch> transparentVehicles,firstPersonMeshes;
    environmentDrawBatches=environmentViewMatrixBuilds=0;
    // StandardMeshShaderBuilder::beginDrawMeshes0x329df0 computes this from
    // the render view, independently of each model/mesh. Retain it for both
    // geometry phases instead of rebuilding the identical matrix per draw.
    std::optional<float4x4> environmentRotation;
    if(environmentTexture){
        auto inverseView=bf::originalRigidInverse(view);inverseView.columns[3]={0,0,0,1};
        environmentRotation=bf::originalMatrixMultiply(inverseView,bf::transform(float3{0,0,0},float3{180,0,0}));
        ++environmentViewMatrixBuilds;
    }
    const auto lightEye=(view*float4{standardMeshLighting.sunDirection.x,standardMeshLighting.sunDirection.y,standardMeshLighting.sunDirection.z,0}).xyz;
    const auto lightAmbient=standardMeshLighting.globalAmbient+standardMeshLighting.ambient;
    const bf::NightLighting::Cockpit* cabin=nullptr;
    bf::ObjectNode* cabinRoot=nullptr;
    if(night&&!night->cockpits.empty()){
        std::string type;bool aircraft=false;
        if(!remoteWorld&&jeepWorld&&jeepWorld->drivenModel()){
            auto& body=jeepWorld->dynamics(*jeepWorld->drivenModel());
            auto* passive=dynamic_cast<bf::PassiveVehiclePhysics*>(&body);
            aircraft=passive&&passive->aircraft();type=bf::canonical(body.graph.model.name);cabinRoot=&body.graph.nodes[0]->object;
        }else if(remoteLevel&&remoteLevel->remoteWorld()){
            auto* w=remoteLevel->remoteWorld();auto* local=w->localPlayer();
            if(local&&local->controlState().controlled){
                cabinRoot=&local->controlState().controlled->root();
                if(auto* o=w->simpleOwner(*cabinRoot))type=bf::canonical(o->definition()->name);
                aircraft=w->controlMap()==bf::RemoteControlMap::Air;
            }
        }
        if(cabinRoot&&cabinRoot->vehicleLamps.value_or(false)&&!snapshotCamera&&!detached&&
            (remoteWorld?remoteLevel->remoteWorld()->localCrosshairCameraMode()==3:jeepWorld->firstPersonVehicleCamera()&&!jeepWorld->usesOutsideHud())){
            auto it=night->cockpits.find(type);if(it==night->cockpits.end()&&aircraft)it=night->cockpits.find("*");
            if(it!=night->cockpits.end())cabin=&it->second;
        }
    }
    // Several transports always display the same interior geometry in both
    // camera modes. Only illuminate its paint for the crew's internal camera.
    auto cabinMesh=[&](const std::string& name){
        if(!cabin)return false;
        const auto key=bf::canonical(name);
        return key.find("interior")!=std::string::npos||key.find("instrument")!=std::string::npos||
            key.find("cockpit")!=std::string::npos||key.find("_pilot")!=std::string::npos||key.find("_rio")!=std::string::npos;
    };
    auto cabinHull=[&](const std::string& name){
        if(!cabin)return false;
        const auto key=bf::canonical(name);return key.find("_fus")!=std::string::npos||key.find("_hull")!=std::string::npos||key.find("_body")!=std::string::npos;
    };
#if TARGET_OS_IPHONE
    bool vehiclesReceiveShadows=shaded; // not for the first-person pass, which has its own projection
#endif
    bool stillReceiver=false; // set for each local vehicle: casters are a frame old, so a moving one would catch its own shadow late
    auto drawVehicleBatch=[&](const DrawBatch& batch,const float4x4& vehicleView,const float4x4& vehicleMvp,uint8_t alpha,bool cockpit,bool cabinShell,float beltPhase=0) {
        if(cockpit){if(batch.transparent)++cockpitTransparentBatches;else ++cockpitOpaqueBatches;}
        // StandardMeshShader::beginPass 0x328834 retains the authored cull,
        // blend and depth-write states in both geometry phases.
        [enc setFrontFacingWinding:MTLWindingClockwise];
        float opacity=float(alpha)/255;[enc setFragmentBytes:&opacity length:sizeof(opacity) atIndex:2];
        [enc setVertexBytes:&vehicleMvp length:sizeof(vehicleMvp) atIndex:1];
        [enc setVertexBytes:&vehicleView length:sizeof(vehicleView) atIndex:6];
        [enc setCullMode:batch.twoSided?MTLCullModeNone:MTLCullModeBack];
        // StandardMesh opaque passes use their authored alpha reference,
        // not terrain's fixed 0.45 cutoff. Transparent StandardMesh retains
        // the original forced zero reference in vehicleTransparentFragment.
        [enc setRenderPipelineState:batch.particleMesh?(batch.transparent?(batch.additive?meshParticleAdditivePipeline:meshParticlePipeline):(alpha==255?meshParticleOpaquePipeline:meshParticlePipeline)):batch.transparent?vehicleTransparentPipeline:batch.alphaTest?(alpha==255?meshParticleOpaquePipeline:meshParticlePipeline):(alpha==255?solidSceneryPipeline:vehicleFadePipeline)];
        [enc setFragmentBytes:&batch.alphaTestRef length:sizeof(batch.alphaTestRef) atIndex:5];
#if TARGET_OS_IPHONE
        if(vehiclesReceiveShadows&&stillReceiver&&!batch.particleMesh&&!batch.transparent&&alpha==255&&!cockpit){ // decks and hulls catch shadows too
            const float reference=batch.alphaTest?batch.alphaTestRef:-1.f;
            [enc setRenderPipelineState:vehicleShadowPipeline];[enc setFragmentBytes:&reference length:sizeof(reference) atIndex:5];
        }
#endif
        const bool reflected=batch.environmentMap&&environmentTexture&&!batch.particleMesh;
        const bool lit=batch.originalTransparentLighting&&!batch.particleMesh;
        const bool directional=batch.directionalLighting&&!batch.particleMesh;
        if(normalMapping&&batch.normalFrame&&!batch.particleMesh)
            bindNormalMapping(batch,vehicleView,batch.transparent||alpha!=255,batch.trackBelt?beltPhase:0);
        else if(reflected||lit||directional){
            if(reflected)++environmentDrawBatches;
            auto normalMatrix=transpose(inverse(vehicleView));normalMatrix.columns[3]={0,0,0,0};
            const float reference=batch.transparent?0.f:batch.alphaTest?batch.alphaTestRef:-1.f;
            id<MTLRenderPipelineState> shading=directional?directionalFadePipeline:litTransparentPipeline;
            if(reflected){
                const bool blended=batch.transparent||alpha!=255;
                if(environmentTexture.textureType==MTLTextureTypeCube)shading=blended?environmentTransparentPipeline:environmentOpaquePipeline;
                else shading=blended?environment2DTransparentPipeline:environment2DOpaquePipeline;
            }
            [enc setRenderPipelineState:shading];
            [enc setVertexBuffer:batch.normals offset:0 atIndex:8];
            const auto reflectionRotation=environmentRotation.value_or(matrix_identity_float4x4);
            [enc setVertexBytes:&reflectionRotation length:sizeof(reflectionRotation) atIndex:3];
            const std::array<float4,7> lighting{{{lightEye.x,lightEye.y,lightEye.z,0},
                {lightAmbient.x,lightAmbient.y,lightAmbient.z,0},{standardMeshLighting.diffuse.x,standardMeshLighting.diffuse.y,standardMeshLighting.diffuse.z,0},
                {standardMeshLighting.specular.x,standardMeshLighting.specular.y,standardMeshLighting.specular.z,0},
                {batch.materialDiffuse.x,batch.materialDiffuse.y,batch.materialDiffuse.z,1},
                {batch.materialSpecular.x,batch.materialSpecular.y,batch.materialSpecular.z,batch.lightingSpecular?batch.materialSpecularPower:0},
                {directional?2.f:lit?1.f:0.f,meshViewDistance,batch.trackBelt?beltPhase:0,0}}};
            [enc setVertexBytes:lighting.data() length:sizeof(lighting) atIndex:9];
            [enc setVertexBytes:&normalMatrix length:sizeof(normalMatrix) atIndex:4];
            [enc setFragmentTexture:environmentTexture atIndex:2];[enc setFragmentBytes:&reference length:sizeof(reference) atIndex:5];
        }
        auto setCockpitPaint=[&](float cutoff){
            const float4 params[]={float4{cabin->tint.x,cabin->tint.y,cabin->tint.z,cabin->lettering},
                float4{cabin->wash,width,cabinShell?1.f:0.f,cutoff}};
            [enc setRenderPipelineState:cabinShell?nightCockpitSpillPipeline:nightCockpitPipeline];[enc setFragmentBytes:params length:sizeof(params) atIndex:14];
        };
        const bool lightPaint=cockpit&&cabin&&!batch.particleMesh&&!batch.canopyGlass&&!batch.environmentMap;
        if(lightPaint&&!batch.transparent)setCockpitPaint(batch.alphaTest?batch.alphaTestRef:0);
        [enc setDepthStencilState:batch.depthWrite?depthState:transparentDepthState];
        [enc setVertexBuffer:batch.vertices offset:0 atIndex:0];[enc setFragmentTexture:batch.texture atIndex:0];
        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:batch.count indexType:MTLIndexTypeUInt32 indexBuffer:batch.indices indexBufferOffset:0];
        if((lightPaint&&batch.transparent)||(cabinShell&&!batch.canopyGlass&&!batch.particleMesh&&!batch.environmentMap)){
            // Some original meshes put solid dials and cut-out glass on one
            // blended atlas. Only opaque painted texels take the backlight.
            // An opaque hull can store specular data in alpha (the Mi-8
            // does). Its original material decides coverage in that case.
            setCockpitPaint(batch.transparent?.985f:batch.alphaTest?batch.alphaTestRef:0.f);
            [enc setDepthStencilState:cockpitPaintDepth];
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:batch.count indexType:MTLIndexTypeUInt32 indexBuffer:batch.indices indexBufferOffset:0];
        }
    };
    const DrawRide* moveWith=nullptr; // set while drawing what rides in the player's vehicle
    const bf::PrecisePose drawCamera=*viewCamera;
    auto inPlayersVehicle=[&](const bf::ObjectNode& object){
        if(!jeepWorld||!jeepWorld->driving()||snapshotCamera)return false;
        const auto* top=&object;while(top->parent)top=top->parent;
        return top==&jeepWorld->dynamics(*jeepWorld->drivenModel()).graph.nodes.front()->object;
    };
#if TARGET_OS_IPHONE
    [self updateFleetShift];
#endif
    // A soldier in a seat moves with his vehicle as it is drawn: the player's, or a bot's (iOS).
    auto seatedShift=[&](const bf::ObjectNode& object)->const DrawRide*{
        if(inPlayersVehicle(object))return &vehicleCarry;
#if TARGET_OS_IPHONE
        if(jeepWorld&&!fleetShift.empty()){
            const auto* top=&object;while(top->parent)top=top->parent;
            for(size_t model=0;model<fleetShift.size();++model)
                if(!jeepWorld->modelRemoved(model)&&top==&jeepWorld->dynamics(model).graph.nodes.front()->object)return &fleetCarry[model];
        }
#endif
        return nullptr;
    };
    auto drawVehicle=[&](const std::string& mesh,float3 scale,const bf::PrecisePose& placed,uint8_t alpha,const std::vector<DrawBatch>* instanceBatches=nullptr,float fov=-1,bool cockpit=false,bool cabinShell=false,bool additiveFlash=false,float beltPhase=0) {
        if(mesh.empty()||alpha==0)return;
        if(!instanceBatches&&!vehicleBatches.count(mesh))throw std::runtime_error("Missing native mesh batches: "+mesh);
        const auto at=moveWith?(cockpit&&seatSmoothed&&!partsSmoothed?handsCarry:*moveWith).carry(placed):placed;
        auto shifted=at;shifted.x-=double(extent)/2;shifted.z-=double(extent)/2;
        // Placed relative to the camera in double: nothing near the camera goes through a map-sized float.
        auto world=shifted.matrix(),modelView=viewFromCamera*at.relativeTo(drawCamera);
        for(unsigned axis=0;axis<3;++axis){world.columns[axis].xyz*=scale[axis];modelView.columns[axis].xyz*=scale[axis];}
        const auto selectedProjection=fov!=-1&&!eyePass?bf::metalReversedProjectionMatrix(width/height,fov,.05f,gameplay?displayFog.viewDistance:30000.f):projection;
        const auto clip=selectedProjection*modelView;
#if TARGET_OS_IPHONE
        // With long shadows on, the near map takes only what casts wholly inside it and the long map the rest (planes
        // overhead too), so nothing is drawn twice; each has its own budget, so far things can't crowd out near ones.
        const bool counted=casting&&fov==-1&&!cockpit&&alpha==255;const float3 castFrom=world.columns[3].xyz;
        const bool nearCast=counted&&(longCasting?bf::castsIntoNearShadow(standardMeshLighting.sunDirection,eye,castFrom,30,140):simd_distance(castFrom,eye)<70);
        const bool farCast=counted&&longCasting&&!nearCast&&bf::castsIntoShadowSquare(standardMeshLighting.sunDirection,eye,castFrom,bf::longShadowRadius+30),casts=nearCast||farCast;
#endif
        for(const auto& batch:instanceBatches?*instanceBatches:vehicleBatches.at(mesh)) {
#if TARGET_OS_IPHONE
            if(casts&&!batch.transparent&&!batch.particleMesh&&(nearCast?nearCasterCount:farCasterCount)<1200){
                shadowCasters.push_back({batch.vertices,batch.indices,batch.count,world,nearCast,farCast});++(nearCast?nearCasterCount:farCasterCount);
            }
#endif
            // Posed vertices use independent buffers. Only the original rigid
            // vertex upload is guaranteed to be enclosed by this stored box.
            if(!instanceBatches){
                if(!auditDisableRigidCulling&&boundsOutsideClip(batch.rigidBounds,clip)){++rigidBatchesCulled;continue;}
                ++rigidBatchesDrawn;
            }
            // RenderSetup::renderWorld 0x5c6db0 draws water before the
            // transparent StandardMesh phase at 0x5c6dc8. Preserve the sampled
            // pose and Metal buffers; encoding a second phase must not advance
            // propeller selection, track animation or simulation state.
            if(fov!=-1)firstPersonMeshes.push_back({batch,modelView,clip,alpha,cockpit,cabinShell});
            else if(batch.transparent){
                transparentVehicles.push_back({batch,modelView,clip,alpha,cockpit,cabinShell});
                if(additiveFlash){
                    // CE material 0x845 uses SRCALPHA/ONE on the transient mesh.
                    auto& flash=transparentVehicles.back().batch;
                    flash.particleMesh=true;flash.additive=true;flash.alphaTestRef=0;
                }
            }
            else drawVehicleBatch(batch,modelView,clip,alpha,cockpit,cabinShell,beltPhase);
        }
    };
    if(jeepWorld)for(const auto& w:jeepWorld->winches()){
        if(w.joints.empty())continue;
        const auto& link=*jeepWorld->modelDefinition(w.model).nodes[w.node].winchLink;
        const auto right=jeepWorld->modelWorld(w.model,w.node).columns[0].xyz;
        for(const auto& part:w.linkPoses(right))drawVehicle(link.mesh,link.scale,part,255);
    }
    // First-person meshes are posed relative to the simulated eye. Express that
    // relationship in the recorded camera space before projecting the hands and weapon.
    auto firstPersonRoot=[&](bf::M4 root){
        if(!demoReader||!demoHaveCamera||detached||snapshotCamera)return root;
        bf::M4 eye;
        if(remoteLevel){if(!remoteLevel->remoteWorld()->cameraTransform(eye,0,true))return root;}
        else if(physicsPreview&&jeepWorld)eye=jeepWorld->playerCamera(*physicsPreview);
        else return root;
        return demoOriginalCamera*bf::originalRigidInverse(eye)*root;
    };
    if(auditRemoteMeshSelection)auditRemoteMeshSelection();
    if(remoteLevel&&remoteLevel->remoteWorld())remoteLevel->remoteWorld()->visitDisplayedMeshes([&](bf::ObjectNode& object,const bf::StandardMeshInstance& instance,const bf::M4& displayed){
        const auto key="remote:"+bf::canonical(instance.declaration().name);
        if(!vehicleBatches.count(key))return;
        auto drawSkin=[&](bf::M4 transform,float fov){
            const auto& mesh=instance.skinnedMesh->mesh;
            auto [it,created]=remoteSkinDraws.try_emplace(instance.skinnedMesh);
            auto& entry=it->second;
            if(created)entry.draw=[self soldierBuffers:mesh name:key];
            if(created||entry.revision!=instance.skinnedMesh->revision()||entry.offsetU!=instance.animatedTextureOffset.x){
                [self updateSoldierBuffers:entry.draw mesh:mesh textureOffsetU:instance.animatedTextureOffset.x];
                entry.revision=instance.skinnedMesh->revision();entry.offsetU=instance.animatedTextureOffset.x;
            }
            drawVehicle(key,instance.scale(),transform,255,&entry.draw.batches,fov);
        };
        if(!detached&&remoteInfantryView.soldier&&&object.root()==remoteInfantryView.soldier){
            if(instance.skinnedMesh&&object.parent==remoteInfantryView.soldier){
                if(!remoteInfantryView.sampled)return;
                drawSkin(firstPersonRoot(remoteInfantryView.renderRoot),remoteInfantryView.fov);
                return;
            }
            for(auto* part=&object;part&&part!=remoteInfantryView.soldier;part=part->parent)if(part==remoteInfantryView.weapon){
                if(remoteInfantryView.sampled){
                    // In the soldier's frame from the relative poses, so it stays on the hands however far out he is.
                    const auto relative=bf::poseInAncestor(object,*remoteInfantryView.soldier).value_or(
                        bf::originalMatrixMultiply(object.worldTransform(),bf::originalRigidInverse(remoteInfantryView.soldier->worldTransform())));
                    drawVehicle(key,instance.scale(),bf::PrecisePose(relative).on(firstPersonRoot(remoteInfantryView.renderRoot)),255,nullptr,remoteInfantryView.fov);
                }
                return;
            }
        }
        if(instance.skinnedMesh&&(instance.hasChildBonePose||instance.hasSampledAnimationPose||(object.parent&&object.parent->templateClass==0x9493))){
            drawSkin(displayed,-1);return;
        }
        const bool internal=cabin&&cabinRoot==&object.root()&&remoteLevel->remoteWorld()->localCrosshairCameraMode()==3;
        const bool cockpit=internal&&cabinMesh(key);
        bf::PrecisePose placed(displayed);
        if(internal){ // the cockpit around a first-person camera: from the hull's drawn pose and the part's place on it
            const auto hung=remoteLevel->remoteWorld()->displayAnchor(object);
            const auto exact=bf::PrecisePose(hung.second).on(bf::PrecisePose(hung.first));if(exact.agrees(displayed))placed=exact;
        }
        drawVehicle(key,instance.scale(),placed,255,nullptr,-1,cockpit,internal&&!cockpit&&cabinHull(key));
    },detached,demoReader&&demoHaveCamera&&!snapshotCamera?&demoOriginalCamera:nullptr);
    const auto* flagGame=infantryEncounter?infantryEncounter->objectiveGame():nullptr;
    const auto& flagCatalog=flagGame?flagGame->catalog():conquestCatalog;
    if(jeepWorld)for(size_t n=0;n<conquestFlags.size()+ctfDraws.size();++n){
        const bool ctf=n>=conquestFlags.size();const auto partIndex=ctf?n-conquestFlags.size():n;
        auto world=matrix_identity_float4x4;
        if(ctf){
            const auto& base=localCtf->bases().at(partIndex/2);
            world=partIndex%2?base.world:base.pole;
        }else world.columns[3].xyz=flagCatalog.points[n].position;
        const auto& flag=ctf?ctfDraws.at(partIndex):conquestFlags[n];const auto& meshes=flag.model->draws();
        for(size_t part=0;part<meshes.size();++part)
            drawVehicle("conquest-flag",meshes[part].scale,bf::originalMatrixMultiply(meshes[part].relative,world),255,&flag.parts.at(part).batches);
    }
    auto heldMesh=[&](const std::string& normal,const bf::SoldierInventory& inventory)->const std::string& {
        static const std::string charge="standardmesh/ce/held_throw_charge.sm";
        return inventory.hasEagleDetonatorSelected()&&!inventory.eaglePlunger()&&vehicleBatches.count(charge)?charge:normal;
    };
    for(const auto& [team,draw]:soldierModels) {
        if((walker&&walker->occupied)||!demoTarget.empty()||!draw.active||!draw.renderEnabled||!physicsPreview||!jeepWorld||soldierVisualTeam!=team||!draw.model->hasSampledPose())continue;
        if(physicsPreview->state().object.flags&1)continue;
        // CE's first-person equipment project is hidden in states 10–12.
        if(eagleSoldier&&!physicsPreview->seated()&&physicsPreview->eagleWaterOrFallPose())continue;
        const auto handWorld=firstPersonRoot(physicsPreview->state().object.worldTransform());
        const auto* inventory=jeepWorld->soldierInventory();
        const auto item=inventory&&inventory->selectedItem()?handheldModels.find(bf::canonical(inventory->itemName())):handheldModels.end();
        bool integratedGrip=false;
        if(eagleSoldier&&item!=handheldModels.end())for(const auto& [node,mesh]:item->second->geometry){
            if(eagleFirstPersonProjects.count(heldMesh(item->second->definition.nodes[node].mesh,*inventory))){integratedGrip=true;break;}
        }
        if(!integratedGrip)for(size_t p=0;p<draw.parts.size();++p) {
            const auto& part=draw.model->parts[p].definition;
            if(!bf::soldierVisualPartVisible(part,true,physicsPreview->seated()&&!jeepWorld->personalWeaponSeat(),0))continue;
            drawVehicle(part.mesh,part.scale,handsCarry.carry(handWorld),255,
                &draw.parts[p].batches,draw.model->currentFieldOfView());
        }
        if((!physicsPreview->seated()||jeepWorld->personalWeaponSeat())&&!(physicsPreview->lowerAnimation()->flags()&2)&&inventory&&inventory->selectedItem()&&inventory->selectedItem()->enabled()&&inventory->selectedItem()->firearms().hideRemaining()<=0)
            if(item!=handheldModels.end())
                for(const auto& [node,mesh]:item->second->geometry) {
                    if(!item->second->nodeVisible(node,handWorld,cameraWorldPosition,fieldOfView))continue;
                    (void)mesh;const auto& definition=item->second->definition.nodes[node];
                    const auto& held=heldMesh(definition.mesh,*inventory);
                    const auto project=eagleFirstPersonProjects.find(held);
                    if(project!=eagleFirstPersonProjects.end()){
                        // 414c93..414cbf advances the walking carrier by speed/72
                        // per CE tick, equivalent to distance in metres / 7.2.
                        const uint64_t tick=physicsPreview->frames();
                        if(tick!=eagleEquipmentLastFrame){
                            const auto speed=simd_length(physicsPreview->state().physics.velocity.xz);
                            if(eagleEquipmentLastFrame+1==tick)eagleEquipmentWalkPhase=std::fmod(eagleEquipmentWalkPhase+speed/(30.*7.2),1.);
                            else eagleEquipmentWalkPhase=0;
                            eagleEquipmentLastFrame=tick;
                        }
                        const auto& weapon=inventory->selectedItem()->firearms();
                        const bool firing=weapon.fireRemaining()>0&&weapon.fireSerial()>0;
                        const double phase=firing?1.-weapon.fireRemaining()*weapon.definition().roundsPerSecond:eagleEquipmentWalkPhase;
                        auto camera=bf::originalRigidInverse(view);camera.columns[3].xyz=cameraWorldPosition;
                        drawVehicle(project->second,float3{1,1,1},camera*eagleEquipmentPoses.at(project->second).at(firing,phase),
                            255,nullptr,fieldOfView);
                    }else drawVehicle(held,definition.scale,
                        handsCarry.carry(bf::PrecisePose(item->second->transforms[node]).on(handWorld)),
                        255,nullptr,draw.model->currentFieldOfView());
                }
    }
    if(!(walker&&walker->occupied)&&physicsPreview&&jeepWorld&&((soldierBody.active&&soldierBody.renderEnabled)||(!demoTarget.empty()&&!physicsPreview->removed()&&soldierBody.model))&&!(physicsPreview->state().object.flags&1)) {
        const auto world=physicsPreview->state().object.worldTransform();
        moveWith=physicsPreview->seated()&&inPlayersVehicle(physicsPreview->state().object)?&vehicleCarry:nullptr;
        auto itemWorld=world;
        if(detached&&physicsPreview->firstPersonAnimation()){
            const auto& hands=soldierModels.at(soldierVisualTeam).model->skeleton();
            const auto& body=soldierBody.model->body.skeleton();
            itemWorld=world*body.world.at(body.find("Bip01 R Hand"))*bf::originalRigidInverse(hands.world.at(hands.find("Bip01 R Hand")));
        }
        const auto* inventory=jeepWorld->soldierInventory();
        if(eagleSoldier&&(!physicsPreview->seated()||jeepWorld->personalWeaponSeat())){
            const auto* item=inventory?inventory->selectedItem():nullptr;
            const auto* gun=item?&item->firearms():nullptr;
            const double fireSeconds=gun&&gun->fireSerial()&&gun->fireRemaining()>0?
                std::max(0.f,1.f/gun->definition().roundsPerSecond-gun->fireRemaining()):-1.;
            const double seconds=eagleSoldierDeathFrame?double(jeepWorld->frames()-*eagleSoldierDeathFrame)/30.:double(physicsPreview->frames())/30.;
            eagleSoldier->submit(*physicsPreview,jeepWorld->playerState().team,item?inventory->selectedIndex():0,
                inventory&&inventory->eaglePlunger(),seconds,fireSeconds,255,drawVehicle);
        }
        else drawSoldierBody(*soldierBody.model,soldierBody.parts,soldierBody.face,*physicsPreview,255,drawVehicle);
        if(!eagleSoldier&&inventory&&inventory->kit())for(const auto& part:soldierKitModels.at(bf::canonical(inventory->kit()->name))->parts)if(part.visible)
            drawVehicle(part.mesh,part.scale,bf::originalMatrixMultiply(part.relative,world),255);
        if((!eagleSoldier||eagleSoldier->handMeshes.empty())&&!physicsPreview->seated()&&!(physicsPreview->lowerAnimation()->flags()&2)&&inventory&&inventory->selectedItem()&&inventory->selectedItem()->enabled()&&inventory->selectedItem()->firearms().hideRemaining()<=0)
            if(auto item=handheldModels.find(bf::canonical(inventory->itemName()));item!=handheldModels.end())
                for(const auto& [node,mesh]:item->second->geometry) {
                    if(!item->second->nodeVisible(node,itemWorld,cameraWorldPosition,fieldOfView))continue;
                    (void)mesh;const auto& part=item->second->definition.nodes[node];
                    drawVehicle(heldMesh(part.mesh,*inventory),part.scale,bf::originalMatrixMultiply(item->second->transforms[node],itemWorld),255);
                }
    }
    moveWith=nullptr;
    for(const auto& draw:retainedSoldierDraws) {
        if(!draw->renderEnabled||draw->soldier->removed())continue;
        const auto& corpse=*draw->soldier;const auto& model=*draw->visual->model;
        const uint8_t opacity=corpse.obstacleArmor()?corpse.obstacleArmor()->opacity:255;
        if(eagleSoldier)eagleSoldier->submit(corpse,draw->team,0,false,double(jeepWorld->frames()-draw->retainedAt)/30.,-1.,opacity,drawVehicle);
        else drawSoldierBody(model,draw->parts,draw->face,corpse,opacity,drawVehicle);
    }
    rosterDrawnBodies=0;
    const auto countScene=[&]{ // the [frame] line's counts (iOS)
#if TARGET_OS_IPHONE
        openbf42SceneCounts(unsigned(rosterDrawnBodies),wakeRoster?soldiersBent:0,unsigned(forestDraw.nearCount+forestDraw.farCount),unsigned(terrainTrianglesDrawn));
#endif
    };
    if(wakeRoster)for(auto& [id,draw]:rosterDraws){
        draw.submitted=false;
        const auto* actor=draw.life.actor;
        if(actor->state().object.flags&1||!draw.life.body->drawn)continue;
        moveWith=actor->seated()?seatedShift(actor->state().object):nullptr;
        const auto world=actor->state().object.worldTransform();
        const uint8_t opacity=actor->obstacleArmor()?actor->obstacleArmor()->opacity:255;
        draw.submitted=drawSoldierBody(*draw.life.body,draw.parts,draw.face,*actor,opacity,drawVehicle);
        if(draw.submitted)++rosterDrawnBodies;
        if(draw.canopy&&actor->parachuteOpen()){
            const auto& part=draw.canopy->definition;
            if(bf::soldierVisualPartVisible(part,false,actor->seated(),0))
                drawVehicle(part.mesh,part.scale,bf::originalMatrixMultiply(part.relative,world),opacity,&draw.canopyBuffers.batches);
        }
        if(draw.kit)for(const auto& part:draw.kit->parts)if(part.visible)
            drawVehicle(part.mesh,part.scale,bf::originalMatrixMultiply(part.relative,world),opacity);
        const auto* inventory=draw.life.owner?draw.life.owner->hand.inventory.get():nullptr;
        const auto* item=inventory?inventory->selectedItem():nullptr;
        if(!draw.weapon||!item||!item->enabled()||item->firearms().hideRemaining()>0||actor->seated()||
            !actor->lowerAnimation()||(actor->lowerAnimation()->flags()&2))continue;
        for(const auto& [node,mesh]:draw.weapon->geometry){
            if(!draw.weapon->nodeVisible(node,world,cameraWorldPosition,fieldOfView))continue;
            const auto& definition=draw.weapon->definition.nodes[node];
            drawVehicle(definition.mesh,definition.scale,bf::originalMatrixMultiply(draw.weapon->transforms[node],world),opacity);
        }
    }
    countScene();
    moveWith=nullptr;
    [self updateEncounterVisuals];
    encounterDrawnBodies=encounterDrawnWeapons=encounterDrawnHands=0;
    if(infantryEncounter)for(size_t i=0;i<encounterDraws.size();++i){
        const auto& owner=infantryEncounter->actor(i);
        auto* actor=owner.soldier();
        if(!actor||actor->removed())continue;
        const auto& draw=encounterDraws[i];
        const auto world=actor->state().object.worldTransform();
        const auto opacity=actor->obstacleArmor()?actor->obstacleArmor()->opacity:255;
        const auto* inventory=owner.hand.inventory.get();
        const auto* held=inventory?inventory->selectedItem():nullptr;
        const bool localFirstPerson=i==0&&infantryEncounter->humanControlled()&&!actor->dead();
        float weaponFov=-1;
        if(localFirstPerson){
            const auto* hands=infantryEncounter->firstPerson(i);
            if(!hands||!hands->hasSampledPose()||!actor->lowerAnimation()||
               !bf::soldierFirstPersonRenderEnabled(true,held,actor->lowerAnimation()->flags()).value_or(true)||
               (held&&held->zoom().zoomed()&&held->zoom().parameters().useScope))continue;
            weaponFov=hands->currentFieldOfView();
            for(size_t p=0;p<draw.hands.size();++p){
                const auto& part=hands->parts[p].definition;
                if(bf::soldierVisualPartVisible(part,true,actor->seated(),0)){
                    drawVehicle(part.mesh,part.scale,world,255,&draw.hands[p].batches,weaponFov);++encounterDrawnHands;
                }
            }
        }else{
            if(drawSoldierBody(infantryEncounter->body(i),draw.parts,draw.face,*actor,opacity,drawVehicle))++encounterDrawnBodies;
            if(draw.kit)for(const auto& part:draw.kit->parts)if(part.visible)
                drawVehicle(part.mesh,part.scale,bf::originalMatrixMultiply(part.relative,world),255);
        }
        if(!held||!held->enabled()||held->firearms().hideRemaining()>0||actor->seated()||
            !actor->lowerAnimation()||(actor->lowerAnimation()->flags()&2))continue;
        auto* weapon=infantryEncounter->heldModel(i);
        if(!weapon)continue;
        bool submitted=false;
        for(const auto& [node,mesh]:weapon->geometry){
            if(!weapon->nodeVisible(node,world,cameraWorldPosition,fieldOfView))continue;
            const auto& def=weapon->definition.nodes[node];
            drawVehicle(def.mesh,def.scale,bf::originalMatrixMultiply(weapon->transforms[node],world),255,nullptr,weaponFov);
            submitted=true;
        }
        if(submitted)++encounterDrawnWeapons;
    }
    if(jeepWorld)for(const auto& kit:jeepWorld->droppedSoldierKits()) {
        if(royale&&simd_distance_squared(kit.world.columns[3].xyz,cameraWorldPosition)>70*70)continue; // single things, and hundreds of them
        const auto& geometry=*kit.definition->worldGeometry;
        drawVehicle(geometry.mesh,geometry.scale,kit.world,255);
    }
    if(royale)if(const auto plane=royale->plane(jeepWorld->stepPart())){ // everybody's way in
        const float turned=float(std::fmod((jeepWorld->frames()+jeepWorld->stepPart())*.9f,6.2831853f));
        for(const auto& part:royalePlaneParts)drawVehicle(part.mesh,part.scale,bf::originalMatrixMultiply(part.pose(turned),*plane),255);
    }
    for(auto& [team,canopy]:canopyModels) {
        if(!canopy.active||!physicsPreview||!jeepWorld||soldierVisualTeam!=team)continue;
        if(physicsPreview->state().object.flags&1)continue;
        if(!eagleCanopyFrames.empty()){
            const auto elapsed=jeepWorld->frames()-eagleCanopyOpened;
            const double phase=1.-std::min(1.,elapsed/30.);
            const size_t index=std::lround((eagleCanopyFrames.size()-1)*phase);
            auto world=physicsPreview->state().object.worldTransform();
            world.columns[3].xyz+=world.columns[1].xyz*(physicsPreview->footOffsetY()+1.8f)-world.columns[2].xyz*.1f;
            drawVehicle(eagleCanopyFrames[index],float3{1,1,1},world,255);
            continue;
        }
        const bool firstPerson=!snapshotCamera&&!detached&&!physicsPreview->dead()&&
            !(jeepWorld->driving()&&!jeepWorld->firstPersonVehicleCamera());
        const auto& definition=canopy.model->definition;
        if(bf::soldierVisualPartVisible(definition,firstPerson,physicsPreview->seated(),0)) {
            auto world=bf::originalMatrixMultiply(definition.relative,physicsPreview->state().object.worldTransform());
            drawVehicle(definition.mesh,definition.scale,world,255,&canopy.batches);
        }
    }
    if(!flagGame&&!remoteWorld)for(size_t vi=0;vi<(jeepWorld?jeepWorld->modelCount():vehicleModels.vehicles.size());++vi) {
        if(jeepWorld&&jeepWorld->modelRemoved(vi))continue;
        moveWith=jeepWorld&&!snapshotCamera&&jeepWorld->drivenModel()==vi?&vehicleCarry:nullptr;
#if TARGET_OS_IPHONE
        if(!moveWith&&vi<fleetCarry.size())moveWith=&fleetCarry[vi]; // a bot's vehicle, drawn between steps
#endif
        stillReceiver=jeepWorld&&simd_length(jeepWorld->dynamics(vi).body.linear.velocity)<6; // a parked plane, a ship at anchor
        // Requested clean F9 presentation. Camera offset and mode math are
        // recovered separately; original final self-visibility is unresolved.
        if(!snapshotCamera&&!detached&&jeepWorld&&jeepWorld->drivenModel()==vi&&jeepWorld->firstPersonVehicleCamera()&&jeepWorld->usesOutsideHud())continue;
        const auto& vehicle=jeepWorld?jeepWorld->modelDefinition(vi):vehicleModels.vehicles[vi];
        const auto& modelIndex=jeepWorld?jeepWorld->dynamics(vi).graph.modelIndex:vehicleModelIndices[vi];
        const bool crewInterior=cabin&&!snapshotCamera&&!detached&&jeepWorld&&jeepWorld->drivenModel()==vi&&jeepWorld->firstPersonVehicleCamera()&&!jeepWorld->usesOutsideHud();
        for(size_t ni=0;ni<vehicle.nodes.size();++ni) {
            const auto& node=vehicle.nodes[ni];if(node.mesh.empty()&&node.seatedMesh.empty()&&!node.seatedAlternative)continue;
            if(jeepWorld){
                const auto flags=jeepWorld->dynamics(vi).graph.nodes.at(ni)->object.flags;
                if(!(flags&2)||(node.authoredChildIndex<0&&node.parent>=0&&
                        vehicle.nodes[size_t(node.parent)].type=="firearms"&&(flags&1)))continue;
            }else if(!node.initiallyVisible())continue;
            bool hidden=false;
            // PhysicsEngine selects and spins an authored comparison child.
            // Its render alternative is separate from the collision graph.
            for(const auto& visual:vehicle.engineRender)
                if(modelIndex.contains(visual.lodNode,ni))hidden=true;
            for(const auto& visual:vehicle.distanceRender)
                if(modelIndex.contains(visual.lodNode,ni))hidden=true;
            if(jeepWorld)for(const auto& alternate:vehicle.destroyedRender)if(jeepWorld->modelDestroyed(vi,alternate.armorNode))
                if(modelIndex.contains(alternate.lodNode,ni))hidden=true;
            // Cockpit LOD belongs to its nearest PCO. The Willy passenger
            // must not activate the driver's internal cockpit tree.
            auto cockpitOwner=modelIndex.controlOwner(ni);
            const bool occupied=!snapshotCamera&&!detached&&jeepWorld&&jeepWorld->drivenModel()==vi&&
                !jeepWorld->modelDestroyed(vi)&&cockpitOwner&&jeepWorld->occupiedControlNode()==cockpitOwner;
            const bool inside=occupied&&jeepWorld->firstPersonVehicleCamera();
            const bool useCockpit=occupied&&(inside||node.seatedUntilExit);
            if(occupied&&modelIndex.hasSeatedAncestor(ni,inside))hidden=true;
            if(hidden)continue;
            bf::PrecisePose world=jeepWorld?[self precisePartWorld:vi node:ni]:bf::PrecisePose(bf::originalMatrixMultiply(node.model,vehicle.world));
            auto mesh=node.mesh;auto scale=node.meshScale;
            if(useCockpit&&(node.seatedAlternative||!node.seatedMesh.empty())) {
                mesh=node.seatedMesh;scale=node.seatedScale;
                world=bf::PrecisePose(node.seatedRelative).on([self precisePartWorld:vi node:size_t(node.parent)]);
            }
            if(mesh.empty())continue; // The authored selected child may have no geometry.
            const std::vector<DrawBatch>* instanceBatches=nullptr;
            if(auto found=vehicleTracks.find({vi,ni});found!=vehicleTracks.end()&&mesh==node.mesh) {
                auto& track=found->second;
                if(jeepWorld) {
                    auto& graph=jeepWorld->dynamics(vi).graph;
                    track.animation->updatePose([&](size_t child){return graph.nodes.at(child)->object.relativeTransform();});
                }else track.animation->updatePose(vehicle);
                // Pose-only draw: repeated encodes and snapshots preserve the
                // phase already advanced by the separate visual update.
                for(size_t batch=0;batch<track.batches.size();++batch) {
                    const auto& geometry=track.animation->mesh.parts.at(track.parts[batch]);auto& data=track.vertices[batch];bool changed=false;
                    for(size_t vertex=0;vertex<data.size();++vertex) {
                        const auto& source=geometry.vertices[vertex];auto& target=data[vertex];
                        float4 position={source.position.x,source.position.y,source.position.z,1},uv={source.uv.x,source.uv.y,0,0};
                        if(simd::any(target.position!=position)||simd::any(target.uv!=uv)){target.position=position;target.uv=uv;changed=true;}
                    }
                    if(changed) {
                        // A submitted Metal command retains its old buffer.
                        // Do not overwrite memory that may still be on the GPU.
                        auto buffer=[device newBufferWithBytes:data.data() length:data.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
                        bf::demand(buffer!=nil,"Cannot allocate animated track vertices");track.batches[batch].vertices=buffer;
                    }
                }
                instanceBatches=&track.batches;
            }
            const bool cockpit=(useCockpit&&!node.seatedMesh.empty())||(crewInterior&&cabinMesh(mesh));
            const float beltPhase=jeepWorld?jeepWorld->dynamics(vi).graph.nodes[ni]->trackTextureV:0;
            drawVehicle(mesh,scale,world,jeepWorld?jeepWorld->modelOpacity(vi,ni):255,instanceBatches,-1,cockpit,crewInterior&&!cockpit&&cabinHull(mesh),false,beltPhase);
        }
        for(const auto& visual:vehicle.distanceRender) {
            bool hidden=false;
            if(jeepWorld)for(const auto& alternate:vehicle.destroyedRender)if(jeepWorld->modelDestroyed(vi,alternate.armorNode))
                if(modelIndex.contains(alternate.lodNode,visual.lodNode))hidden=true;
            if(hidden)continue;
            const auto root=jeepWorld?[self partWorld:vi node:visual.lodNode]:bf::originalMatrixMultiply(vehicle.nodes[visual.lodNode].model,vehicle.world);
            bf::ObjectNode projected;projected.world=root;projected.flags=bf::ObjectNode::rootFlag|bf::ObjectNode::boundsDirty;
            auto* object=&projected;bf::CollisionTraversalContext projectedContext;
            const bf::CollisionTraversalContext* context=&projectedContext;
            if(jeepWorld){auto& graph=jeepWorld->dynamics(vi).graph;object=&graph.nodes[visual.lodNode]->object;context=&graph.context;}
            // Original initialized global8f6a04 is1; this native renderer has
            // no VideoOptions quality override. Authored default quality3 also
            // writes1 in applyVideoOptions4a3988.
            bf::ObjectDistanceLodServices services;
            services.cameraPosition=[&]{return eye+float3{extent/2,0,extent/2};};services.distanceFactor=[]{return 1.f;};
            services.renderView=[&]{return std::function<float()>{[&]{return fieldOfView;}};};
            auto selected=bf::originalDistanceLodLevel(*object,visual.squaredDistances,services,*context);
            const auto& node=visual.levels.at(selected);
            if(!node.initiallyVisible())continue;
            const auto owner=modelIndex.controlOwner(visual.lodNode);
            // Near-only authored sight geometry uses DistanceSelector rather
            // than the occupied DistCompare cockpit selector. Its original
            // projection/UV/selection stay unchanged; count its actual batches
            // for the same native widescreen tank/APC shroud below.
            const bool interior=!snapshotCamera&&!detached&&jeepWorld&&jeepWorld->firstPersonVehicleCamera()&&
                jeepWorld->drivenModel()==vi&&!jeepWorld->modelDestroyed(vi)&&owner&&
                jeepWorld->occupiedControlNode()==owner&&bf::vehicleDistanceInteriorLeaf(visual,selected);
            const bool cockpit=interior||(crewInterior&&cabinMesh(node.mesh));
            drawVehicle(node.mesh,node.meshScale,bf::originalMatrixMultiply(node.relative,root),jeepWorld?jeepWorld->modelOpacity(vi,visual.lodNode):255,nullptr,-1,cockpit,crewInterior&&!cockpit&&cabinHull(node.mesh));
        }
        for(size_t ei=0;ei<vehicle.engineRender.size();++ei) {
            const auto& definition=vehicle.engineRender[ei];
            bool hidden=false;
            if(jeepWorld)for(const auto& alternate:vehicle.destroyedRender)if(jeepWorld->modelDestroyed(vi,alternate.armorNode))
                if(modelIndex.contains(alternate.lodNode,definition.lodNode))hidden=true;
            if(hidden)continue;
            const auto* state=jeepWorld?&jeepWorld->dynamics(vi).engineVisuals.engines.at(ei):nullptr;
            auto selected=state?state->selected:0;
            auto root=jeepWorld?[self partWorld:vi node:definition.lodNode]:bf::originalMatrixMultiply(vehicle.nodes[definition.lodNode].model,vehicle.world);
            auto alpha=jeepWorld?jeepWorld->modelOpacity(vi,definition.engineNode):255;
            std::vector<float4x4> poses;
            for(const auto& node:definition.levels.at(selected)) {
                auto relative=node.parent<0&&state?state->relative.at(selected):node.relative;
                poses.push_back(bf::originalMatrixMultiply(relative,node.parent<0?root:poses.at(size_t(node.parent))));
                if(node.type=="effectbundle"&&particles&&state) {
                    const auto owner=engineParticleOwnerId(vi,ei,selected,poses.size()-1);
                    if(engineParticleOwners.count(owner))particles->visualUpdate(owner,
                        simd_distance(poses.back().columns[3].xyz,eye+float3{extent/2,0,extent/2}));
                }
                if(node.initiallyVisible())drawVehicle(node.mesh,node.meshScale,poses.back(),alpha);
            }
        }
        if(jeepWorld)for(const auto& alternate:vehicle.destroyedRender)if(jeepWorld->modelDestroyed(vi,alternate.armorNode)) {
            std::vector<float4x4> poses;
            for(const auto& node:alternate.nodes) {
                auto parent=node.parent<0?[self partWorld:vi node:alternate.lodNode]:poses.at(size_t(node.parent));
                poses.push_back(bf::originalMatrixMultiply(node.relative,parent));
                if(node.initiallyVisible())drawVehicle(node.mesh,node.meshScale,poses.back(),jeepWorld->modelOpacity(vi,alternate.armorNode));
            }
        }
    }
    moveWith=nullptr;stillReceiver=false;
    auto drawProjectile=[&](const bf::VehicleProjectileVisual& visual){
        const auto& projectile=weaponCatalog.projectiles.at(visual.projectile);if(projectile.invisible)return;
        if(projectile.poolSpriteChildren&&particles){
            for(size_t n=0;n<projectile.creationEffects.size();++n){
                const auto owner=bf::projectileChildEffectOwner(visual.owner,n);
                const auto it=projectileEffects.find(owner);if(it==projectileEffects.end())continue;
                const auto pose=bf::originalMatrixMultiply(projectile.creationEffects[n].relative,visual.world);
                particles->visualUpdate(it->second.particle,simd::distance(pose.columns[3].xyz,cameraWorldPosition));
            }
        }
        auto root=visual.world;for(unsigned axis=0;axis<3;++axis)root.columns[axis].xyz*=visual.scale[axis];
        for(const auto& node:projectile.model.nodes)
            drawVehicle(node.mesh,node.meshScale,bf::originalMatrixMultiply(node.model,root),255);
    };
    if(remoteProjectiles)for(const auto& visual:remoteProjectiles->visuals())drawProjectile(visual);
    if(jeepWorld)for(const auto& visual:jeepWorld->projectileVisuals())drawProjectile(visual);
    if(wakeRoster)for(const auto& visual:wakeRoster->projectileVisuals())drawProjectile(visual);
    if(infantryEncounter)for(const auto& visual:infantryEncounter->projectileVisuals())drawProjectile(visual);
    float3 rideCentre=0;float rideRadius=-1; // bombs, rockets and flashes at the player's vehicle move with it
    if(jeepWorld&&jeepWorld->driving()&&!simd_equal(vehicleToView,matrix_identity_float4x4)){
        auto& graph=jeepWorld->dynamics(*jeepWorld->drivenModel()).graph;auto& root=graph.nodes.front()->object;
        rideCentre=root.worldPosition();rideRadius=root.boundingRadius(graph.context)+2;
    }
#if TARGET_OS_IPHONE
    struct FleetRide {float3 centre;float radius;size_t model;};std::vector<FleetRide> fleetRides; // bots' vehicles that are drawn shifted
    for(size_t model=0;model<fleetShift.size();++model)if(!simd_equal(fleetShift[model],matrix_identity_float4x4)){
        auto& graph=jeepWorld->dynamics(model).graph;auto& root=graph.nodes.front()->object;
        fleetRides.push_back({root.worldPosition(),root.boundingRadius(graph.context)+2,model});
    }
#endif
    auto riding=[&](const float4x4& world)->const DrawRide*{
        if(rideRadius>0&&simd_distance(world.columns[3].xyz,rideCentre)<rideRadius)return &vehicleCarry;
#if TARGET_OS_IPHONE
        for(const auto& ride:fleetRides)if(simd_distance(world.columns[3].xyz,ride.centre)<ride.radius)return &fleetCarry[ride.model];
#endif
        return nullptr;
    };
    if(jeepWorld)for(const auto& visual:jeepWorld->weaponDummyVisuals()) {
        bf::demand(visual.model,"Missing weapon dummy model");
        moveWith=riding(visual.world);
        for(const auto& node:visual.model->nodes)
            drawVehicle(node.mesh,node.meshScale,bf::originalMatrixMultiply(node.model,visual.world),255,nullptr,-1,false,false,visual.additive);
    }
    moveWith=nullptr;
    // Emitter::addChild creates a composite child. Its absolute transform is
    // resolved after the current skeleton/vehicle visual pose, not cached at
    // the previous normal update. Detached smoke keeps its simulated position.
    if(jeepWorld){
        jeepWorld->refreshWeaponVisualPoses();
        if(wakeRoster)wakeRoster->refreshWeaponVisualPoses();
    }
    if(infantryEncounter)infantryEncounter->refreshWeaponVisualPoses();
    firstPersonParticleMeshes=0;
    if(particles)for(const auto& visual:particles->meshes()) {
        if(!particleMeshBatches.count(visual.mesh))throw std::runtime_error("Missing native particle mesh batches: "+visual.mesh);
        moveWith=visual.firstPersonFov<=0?riding(visual.world):nullptr;
        // The flash at the muzzle follows the view like the weapon it belongs to.
        drawVehicle(visual.mesh,visual.scale,visual.firstPersonFov>0?handsCarry.carry(visual.world):bf::PrecisePose(visual.world),
            visual.alpha,&particleMeshBatches.at(visual.mesh),visual.firstPersonFov);
        if(visual.firstPersonFov>0)++firstPersonParticleMeshes;
    }
    moveWith=nullptr;
    [enc setCullMode:MTLCullModeNone];
    objectOpacity=1;[enc setFragmentBytes:&objectOpacity length:sizeof(objectOpacity) atIndex:2];
    const float seaRise=waterSurface.side()&&!terrain.finiteWater?terrain.waterLevel-waterSurface.level():0.f; // a storm's (0.24.0)
    auto waterInstances=[&](const bf::WaterSurface& surface){
        return surface.side()?surface.instances(eye+float3{extent/2,0,extent/2},fieldOfView,width/height,
            gameplay?displayFog.viewDistance:extent*1.5f,&surface==&waterSurface?seaRise:0.f):std::vector<bf::WaterSurfaceInstance>{};
    };
    // PatchTerrain::drawWater temporarily raises a shorter far plane to200.
    auto waterProjection=waterFar>worldFar?bf::metalReversedProjectionMatrix(width/height,fieldOfView,worldNear,waterFar):projection;
    if(waterFar>worldFar)[enc setViewport:fullDepth];
    // PatchShaderBuilder::beginDrawMesh halves and byte-packs fog RGB for
    // its two water passes; endDrawMesh restores the surrounding world state.
    // Enhanced water by day and from above; night and the view from below keep the original water.
    const bool enhanced=enhancedWater&&bf::clientSwitches().enhancedWater&&enhancedWaterPipeline&&waterWaveTexture&&waterWeatherTexture&&!night&&!waterAppearance.bfv&&immersion<=0&&eye.y>=(terrain.seaSwell>0?terrain.waterLevelAt(cameraWorldPosition.x,cameraWorldPosition.z):terrain.waterLevel);
    // The original fogs water to half the colour and its highlight pass adds the other half.
    // Enhanced water has no highlight pass, so it fogs to the whole colour.
    auto waterFog= displayFog.waterColor(waterAppearance.specularEnabled&&!enhanced);
    // From a cloud the ocean disappears at the same distance and into the
    // same colour as the island. Keep the map's own water fog in clear air.
    waterFog=simd_mix(waterFog,fogColor.xyz,std::max(immersion,cloudInside));
    float4 waterFogColor={waterFog.x,waterFog.y,waterFog.z,fogColor.w};
    [enc setFragmentBytes:&waterFogColor length:sizeof(waterFogColor) atIndex:4];
    struct WaterDraw { size_t sourceCell;float4x4 world,modelView,clip; };
    const float displacement=surfaceState.y+surfaceState.z+surfaceState.w;
    const bf::GeometryBounds waterBounds{{0,-displacement,0},{256,displacement,256}};
    waterCellsAvailable=waterCellsDrawn=0;
    auto visibleWaterCells=[&](const bf::WaterSurface& surface){
        const auto instances=waterInstances(surface);
        std::vector<WaterDraw> visible;visible.reserve(instances.size());
        for(const auto& instance:instances){
            auto world=matrix_identity_float4x4;world.columns[3].xyz=instance.origin-float3{extent/2,0,extent/2};
            const auto modelView=view*world,clip=waterProjection*modelView;
            if(auditDisableSurfaceCulling||!boundsOutsideClip(waterBounds,clip))
                visible.push_back({instance.sourceCell,world,modelView,clip});
        }
        waterCellsAvailable+=instances.size();waterCellsDrawn+=visible.size();
        return visible;
    };
    const auto visibleWater=visibleWaterCells(waterSurface);
    [enc setVertexBytes:&surfaceState length:sizeof(surfaceState) atIndex:8];
    [enc setFragmentBytes:&surfaceState length:sizeof(surfaceState) atIndex:2];
    const float4 waterEyeTime={eye.x,eye.y,eye.z,surfaceState.x};
    [enc setFragmentBytes:&waterEyeTime length:sizeof(waterEyeTime) atIndex:6];
    const auto waterTint=underwater?underwater->color:float3(0);
    const bool eyeWithinWaves=cameraWorldPosition.y<=terrain.waterLevel+displacement+.05f;
    const float4 waterOptics={waterTint.x,waterTint.y,waterTint.z,underwater&&surfaceState.z>0&&eyeWithinWaves?1.f:0.f};
    [enc setFragmentBytes:&waterOptics length:sizeof(waterOptics) atIndex:7];
    auto drawWater=[&](const auto& draws,const bf::WaterSurface& surface,const std::vector<id<MTLBuffer>>& buffers){
        for(const auto& [sourceCell,world,modelView,cellMvp]:draws) {
            [enc setVertexBytes:&cellMvp length:sizeof(cellMvp) atIndex:1];[enc setVertexBytes:&modelView length:sizeof(modelView) atIndex:6];
            [enc setVertexBytes:&world length:sizeof(world) atIndex:7];
            [enc setVertexBuffer:buffers.at(sourceCell) offset:0 atIndex:0];
            const auto n=surface.cells[sourceCell].divisions;
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:n*n*6 indexType:MTLIndexTypeUInt32 indexBuffer:(n==16?waterIndices:shoreIndices) indexBufferOffset:0];
        }
    };
    [enc setRenderPipelineState:enhanced?enhancedWaterPipeline:waterPipeline];[enc setDepthStencilState:transparentDepthState];
    if(enhanced){
        const auto light=standardMeshLighting.sunDirection; // a map may give none
        const auto sun=simd_length(light)>1e-4f?simd_normalize(light):float3{0,1,0};
        // The map's highlight colour; a map without highlights gets a softer glint.
        const float3 glint=waterAppearance.specularEnabled?simd_clamp(waterAppearance.specular,float3(0),float3(1)):float3(.5f);
        const auto wind=bf::waterWind(waterAppearance.direction1);
        const auto sunlight=standardMeshLighting.diffuse,ambient=standardMeshLighting.globalAmbient+standardMeshLighting.ambient;
        const auto shallow=waterAppearance.shallow,deep=waterAppearance.deep;
        WaterLook look{{sun.x,sun.y,sun.z,0},{glint.x,glint.y,glint.z,1},{sunlight.x,sunlight.y,sunlight.z,1},{ambient.x,ambient.y,ambient.z,1},
            {fog.color.x,fog.color.y,fog.color.z,1},{skyZenith.x,skyZenith.y,skyZenith.z,1},{waterHue.x,waterHue.y,waterHue.z,1},
            {shallow.x,shallow.y,shallow.z,1},{deep.x,deep.y,deep.z,1},
            {waterAppearance.colorDepth,waterAppearance.alphaDepth,waterAppearance.shallowAlpha,0},{wind.x,wind.y,1+1.6f*surfaceState.w,surfaceState.w}, // rougher in a storm
            {0,0,float(bf::waterSkyWidth),0},{},{},{}};
        id<MTLTexture> skyPicture=waterWaveTexture,cloudPicture=waterWaveTexture; // stand-ins where there is none
#if TARGET_OS_IPHONE
        if(waterSkyTexture){look.reflect.x=1;skyPicture=waterSkyTexture;}
        look.reflect.w=bf::clientSwitches().rainRings?weatherLook.rain:0; // rings where the rain lands
        if(waterSkyTexture&&mapCloudDrawing==bf::CloudDrawing::Volumetric&&cloudHistoryValid&&cloudTargets[cloudTarget]){
            // The clouds' last picture, from the camera it was drawn from: this frame's comes after the water.
            look.reflect.y=1;cloudPicture=cloudTargets[cloudTarget];
            look.prevRight=cloudPrevBasis[0];look.prevUp=cloudPrevBasis[1];look.prevForward=cloudPrevBasis[2];
        }
#endif
        id<MTLTexture> tracedPicture=waterWaveTexture; // a stand-in where there is none
#if TARGET_OS_IPHONE
        if(reflectionWorld&&!eyePass){ // 0.19.0: the ray-traced picture of the hills and buildings, made just before the water
            const auto camera=bf::originalRigidInverse(view); // the eye in drawing space, as the water and the built world
            if([self traceWaterReflections:camera projection:projection width:width height:height fogRange:fogRange fogColor:fogColor]){
                look.traced={1,.03f,1/width,1/height};tracedPicture=reflectionPicture;
            }
        }
#endif
        [enc setFragmentBytes:&look length:sizeof(look) atIndex:16];[enc setFragmentTexture:tracedPicture atIndex:8];
        [enc setFragmentTexture:waterWaveTexture atIndex:2];[enc setFragmentTexture:waterWeatherTexture atIndex:3];
        [enc setFragmentTexture:skyPicture atIndex:6];[enc setFragmentTexture:cloudPicture atIndex:7];
    }
    [enc setFragmentTexture:waterTexture1 atIndex:0];[enc setFragmentTexture:waterTexture2 atIndex:1];
    float4 settings={waterAppearance.tile1,waterAppearance.tile2,0,0};
    float4 offset=waterScroll.offsets(waterAppearance);
    [enc setFragmentBytes:&settings length:sizeof(settings) atIndex:0];[enc setFragmentBytes:&offset length:sizeof(offset) atIndex:1];
    auto bindBfvWater=[&](const bf::BfvWaterMaterial& m,const WaterTextures& gpu){
        float4 material={m.scale,m.fade,m.opacity,m.reflectivity},scroll={m.uvSpeed.x,m.uvSpeed.y,m.uvSpeed.z,surfaceState.x};
        float4 bfvEye={eye.x,eye.y,eye.z,extent*.5f};
        [enc setCullMode:MTLCullModeNone];[enc setRenderPipelineState:bfvWaterPipeline];
        [enc setVertexBytes:&bfvEye length:sizeof(bfvEye) atIndex:3];[enc setVertexBytes:&material length:sizeof(material) atIndex:4];
        [enc setVertexBytes:&scroll length:sizeof(scroll) atIndex:5];[enc setFragmentBytes:&material length:sizeof(material) atIndex:0];
        // The BFV shader multiplies the cube lookup direction by the sampled RGB.
        // White gives a flat reflection when the player disables normal mapping.
        const auto distortion=normalMapping?gpu.frames.at(m.frameAt(surfaceState.x)):whiteTexture;
        [enc setFragmentTexture:distortion atIndex:0];[enc setFragmentTexture:gpu.cube atIndex:1];
    };
    struct {float4 shallow,deep,info,mist;} risen={}; // SeaRise: the water under the ground never moves
#if TARGET_OS_IPHONE
    if(gameplay&&airLook.mistDensity>0&&immersion<=0&&bf::clientSwitches().mist)risen.mist={mistFloor,airLook.mistDensity,airLook.mistFalloff,cameraWorldPosition.y};
#endif
    [enc setVertexBytes:&risen length:sizeof(risen) atIndex:13];
    if(belowWaterSurface.side()){
        bindBfvWater(*waterAppearance.bfvBelow,belowWaterTextures);
        drawWater(visibleWaterCells(belowWaterSurface),belowWaterSurface,belowWaterCells);
    }
    if(seaRise>0||surfaceState.w>0){
        const auto& w=waterAppearance;
        const float clear=float(uint8_t(int(w.shallowAlpha*255.f)))/255.f; // the original keeps a byte of it
        risen.shallow={w.shallow.x,w.shallow.y,w.shallow.z,seaRise};risen.deep={w.deep.x,w.deep.y,w.deep.z,w.colorDepth};risen.info={w.alphaDepth,clear,w.bfv?1.f:0.f,surfaceState.w};
        [enc setVertexBytes:&risen length:sizeof(risen) atIndex:13];
    }
    if(waterAppearance.bfv)bindBfvWater(*waterAppearance.bfv,bfvWaterTextures);
    drawWater(visibleWater,waterSurface,waterCells);
    if(!enhanced&&waterAppearance.specularEnabled&&immersion<1&&cloudInside<1) {
        // The additive pass contributes reflected light. Fade its fog share
        // to black as the base pass supplies the cloud's scattered light.
        if(cloudInside>0){
            const auto rgb=displayFog.waterColor(true)*(1-cloudInside);
            const float4 highlightFog={rgb.x,rgb.y,rgb.z,waterFogColor.w};
            [enc setFragmentBytes:&highlightFog length:sizeof(highlightFog) atIndex:4];
        }
        [enc setRenderPipelineState:waterHighlightPipeline];[enc setDepthStencilState:depthState];
        float4 eye4={eye.x,eye.y,eye.z,1};auto rotation=bf::transform(float3{0,0,0},float3{180,0,0});
        [enc setVertexBytes:&eye4 length:sizeof(eye4) atIndex:3];[enc setVertexBytes:&rotation length:sizeof(rotation) atIndex:4];
        auto normalOffset=waterScroll.normalOffset(waterAppearance);auto specular=waterAppearance.specularColor()*(1.f-immersion);
        if(night)specular*=night->moonlight;
        float4 settings={waterAppearance.normalTile,normalOffset.x,normalOffset.y,bf::WaterAppearance::normalMipBias(eye.y,sea)};
        float4 color={specular.x,specular.y,specular.z,1};
        [enc setFragmentBytes:&settings length:sizeof(settings) atIndex:0];[enc setFragmentBytes:&color length:sizeof(color) atIndex:1];
        [enc setFragmentTexture:waterHalfVectors atIndex:0];[enc setFragmentTexture:waterNormal atIndex:1];
        drawWater(visibleWater,waterSurface,waterCells);
    }
    [enc setFragmentBytes:&fogColor length:sizeof(fogColor) atIndex:4];
    if(waterFar>worldFar)[enc setViewport:sceneDepth];
    float fullOpacity=1;[enc setFragmentBytes:&fullOpacity length:sizeof(fullOpacity) atIndex:2];
    if(!finiteWaterDraws.empty()){
        const uint32_t tick=terrain.finiteWater->waveTick();
        const auto clip=projection*view;
        [enc setRenderPipelineState:finiteWaterPipeline];[enc setDepthStencilState:transparentDepthState];
        [enc setVertexBytes:&clip length:sizeof(clip) atIndex:1];[enc setVertexBytes:&view length:sizeof(view) atIndex:6];
        [enc setVertexBytes:&meshViewDistance length:sizeof(meshViewDistance) atIndex:10];
        [enc setVertexBytes:&tick length:sizeof(tick) atIndex:8];[enc setFragmentTexture:finiteWaterDetail atIndex:1];
        for(const auto& batch:finiteWaterDraws){
            [enc setVertexBuffer:batch.vertices offset:0 atIndex:0];[enc setFragmentTexture:batch.texture atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:batch.count];
        }
    }
#if TARGET_OS_IPHONE
    // The sky's pixels marked for the sun rays (the solid world and the water drawn, the clouds not yet).
    [self markSunRaySky:enc camera:bf::originalRigidInverse(view) projection:projection active:gameplay&&(hud||hudHidden||photo.active)&&!night&&immersion<=0&&!eyePass]; // the HUD hidden or photo mode keep them
    if(mapCloudDrawing==bf::CloudDrawing::Volumetric&&gameplay&&immersion<1&&bf::clientSwitches().volumetricClouds&&!eyePass){ // the eyes: next slice // after the solid world and the water: depth-tested
        auto camera=bf::originalRigidInverse(view);camera.columns[3].xyz=cameraWorldPosition;
        [self drawVolumetricClouds:enc camera:camera projection:projection width:width height:height];
    }
    [self drawWeather:enc view:view projection:projection eye:eye active:gameplay&&immersion<=0&&!eyePass]; // rain, lightning, the weather's sounds
    if(!eyePass)[self laySunRays:enc]; // last frame's, moved with the sun
    [self drawSplashesAndWakes:enc view:view projection:projection eye:eye active:gameplay&&immersion<=0&&!eyePass]; // 0.18.0
    [self drawRoyaleWall:enc view:view projection:projection eye:eye];
#endif
    // StandardMeshRenderer's transparent world phase follows water for static
    // scenery as well as vehicles. Material state remains authored per batch.
    for(const auto* batch:transparentScenery)drawScenery(*batch);
    // The transparent propeller disk intentionally does not write depth. If
    // submitted before water, later water erases it even when the disk is in
    // front. Keep the recovered world phase order instead of altering its RS.
    for(const auto& draw:transparentVehicles)drawVehicleBatch(draw.batch,draw.modelView,draw.clip,draw.alpha,draw.cockpit,draw.cabinShell);
    auto particleCamera=bf::originalRigidInverse(view);particleCamera.columns[3].xyz+=float3{extent/2,0,extent/2};
    renderStage="sprite particles";
    // Environment-map meshes used vertex slot 8 for normals in the world pass.
    [enc setVertexBytes:&fogRange length:sizeof(fogRange) atIndex:8];
    if(!nightGlows.empty()){
        auto buffer=[device newBufferWithBytes:nightGlows.data() length:nightGlows.size()*sizeof(NightGlowDraw) options:MTLResourceStorageModeShared];
        bf::demand(buffer!=nil,"Cannot allocate night lamp sprites");
        [enc setRenderPipelineState:nightGlowPipeline];[enc setDepthStencilState:transparentDepthState];[enc setCullMode:MTLCullModeNone];
        [enc setVertexBuffer:buffer offset:0 atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6 instanceCount:nightGlows.size()];
    }
    [self encodeParticles:enc view:view projection:projection camera:particleCamera];
    if(immersion*bubbleStrength>0){
        // A small world-anchored volume follows the eye. Particles keep their
        // phase when the camera turns, and disappear at the local wave crest.
        constexpr float spacing=1.65f,reach=3.2f;
        const float rise=surfaceState.x*.36f;
        const simd_int3 cell=__builtin_convertvector(__builtin_elementwise_floor((cameraWorldPosition-float3{0,rise,0})/spacing),simd_int3);
        NightGlowDraw bubbles[125];unsigned count=0;
        for(int z=-2;z<=2;++z)for(int y=-2;y<=2;++y)for(int x=-2;x<=2;++x){
            const auto at=cell+simd_int3{x,y,z};
            uint32_t seed=uint32_t(at.x)*73856093u ^ uint32_t(at.y)*19349663u ^ uint32_t(at.z)*83492791u;
            auto random=[&]{seed=1664525u*seed+1013904223u;return float(seed>>8)/16777216.f;};
            const float3 offset={random(),random(),random()};
            float3 point=(__builtin_convertvector(at,float3)+offset)*spacing;
            point+=float3{.045f*std::sin(surfaceState.x*1.4f+offset.z*14.f),rise,0};
            const float range=simd_distance(point,cameraWorldPosition);
            if(range>=reach||range<.18f)continue;
            const auto clip=mvp*float4{point.x-extent/2,point.y,point.z-extent/2,1};
            if(clip.w<=0||std::abs(clip.x)>clip.w||std::abs(clip.y)>clip.w)continue;
            const float depth=bf::cameraWaterDepth(terrain,waterSurface,surfaceState,point);
            const float fade=immersion*bubbleStrength*simd_smoothstep(0.f,.12f,depth)*(1.f-simd_smoothstep(1.7f,reach,range))*fogColor.w;
            if(fade<=0)continue;
            const float radius=(.008f+.012f*offset.x)/clip.w;
            bubbles[count++]={clip,{fade,0,0,0},{radius*projection.columns[0].x,radius*projection.columns[1].y,0,0}};
        }
        if(count){
            auto buffer=[device newBufferWithBytes:bubbles length:count*sizeof(*bubbles) options:MTLResourceStorageModeShared];
            bf::demand(buffer!=nil,"Cannot allocate underwater bubbles");
            [enc setRenderPipelineState:bubblePipeline];[enc setDepthStencilState:transparentDepthState];[enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:buffer offset:0 atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6 instanceCount:count];
        }
    }
    if(precipitation&&!hidePrecipitationForAudit){
        const auto& verts=precipitation->frame(surfaceState.x,particleCamera,projection,width,height);
        precipitationVertices=verts.size();
        if(!verts.empty()&&immersion<1){
            auto buffer=[device newBufferWithBytes:verts.data() length:verts.size()*sizeof(verts.front()) options:MTLResourceStorageModeShared];
            bf::demand(buffer!=nil,"Cannot allocate precipitation geometry");
            if(immersion>0){
                auto* faded=static_cast<bf::MapPrecipitation::Vertex*>(buffer.contents);
                for(size_t i=0;i<verts.size();++i)faded[i].color.w*=1.f-immersion;
            }
            [enc setRenderPipelineState:menuPipeline];[enc setDepthStencilState:transparentDepthState];[enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:buffer offset:0 atIndex:0];
            [enc setFragmentTexture:precipitationTexture atIndex:0];
            const simd::uint2 filter={1,0};[enc setFragmentBytes:&filter length:sizeof(filter) atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:verts.size()];
        }
    }
#if TARGET_OS_IPHONE
    const bool flareOn=openbf42LensFlare()&&bf::clientSwitches().lensFlare,sunProbes=flareOn||openbf42SunRays(); // the rays use the probes too
#else
    const bool flareOn=true,sunProbes=true;
#endif
    if(!night&&opticsTexture&&immersion<1&&sunProbes&&!eyePass)[self drawModFlare:enc camera:particleCamera projection:projection width:width height:height opacity:flareOn?1.f-immersion:0.f];
    if(goggles&&!eyePass)[self probeNightLights:enc camera:particleCamera width:width height:height];
    if(waterFar>worldFar)[enc setViewport:fullDepth];
    if(!hud){if(goggles&&!eyePass)[self drawGoggles:enc width:width height:height];return;}
    radioCamera=particleCamera;radioProjectionY=std::abs(projection.columns[1].y);
    if(radioWheel.open){
        if(![self canUseRadioWheel])radioWheel.open=false;
        else if(std::chrono::steady_clock::now()>=nextRadioSpot){
            radioWheel.spot=[self spottedRadioCall];
            nextRadioSpot=std::chrono::steady_clock::now()+std::chrono::milliseconds(90);
        }
    }

    if(!goggles)[self encodePlayerNames:enc view:view projection:projection camera:particleCamera width:width height:height];
    if(!firstPersonMeshes.empty()) {
        // Original RenderSetup0x5c6f00..24 clears Z=1 (flag2), after
        // world/particles and before StandardMeshRenderer::drawFov0x3267b4.
        // Far depth is 0 in the native reversed representation. A fullscreen
        // depth-only triangle is Metal's in-pass equivalent;
        // retain color, then normal depth testing between hands and weapons.
        renderStage="first-person meshes";
        [enc setRenderPipelineState:clearDepthPipeline];[enc setDepthStencilState:clearDepthState];
        [enc setCullMode:MTLCullModeNone];[enc setTriangleFillMode:MTLTriangleFillModeFill];
        [enc setVertexBytes:depthClearTriangle length:sizeof(depthClearTriangle) atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc setFragmentBytes:&fogRange length:sizeof(fogRange) atIndex:3];
        [enc setFragmentBytes:&fogColor length:sizeof(fogColor) atIndex:4];
        [enc setVertexBytes:&right4 length:sizeof(right4) atIndex:2];
        [enc setVertexBytes:&up4 length:sizeof(up4) atIndex:5];
#if TARGET_OS_IPHONE
        vehiclesReceiveShadows=false;
#endif
        for(const auto& draw:firstPersonMeshes)drawVehicleBatch(draw.batch,draw.modelView,draw.clip,draw.alpha,draw.cockpit,draw.cabinShell);
    }
    if(goggles){[self drawGoggles:enc width:width height:height];
    [self encodePlayerNames:enc view:view projection:projection camera:particleCamera width:width height:height];}
    // Keep the authored tank/APC portal centered at its original proportions.
    // The added black side shroud is a native widescreen presentation policy;
    // eligibility follows original vehicle-type data and an actually rendered
    // cockpit, not a list of vehicle or mesh names. Open cars/aircraft and
    // external cameras retain the full native viewport.
    if(jeepWorld&&jeepWorld->drivenModel()&&(cockpitOpaqueBatches||cockpitTransparentBatches)) {
        const auto& root=jeepWorld->modelDefinition(*jeepWorld->drivenModel()).nodes.front();
        auto type=root.properties.find("setvehicletype");
        const auto category=type==root.properties.end()?std::string{}:bf::canonical(type->second);
        const float border=bf::cockpitSideShroudWidth(width,height);
        if(border>0&&(category=="vtlighttank"||category=="vtheavytank"||category=="vtapc")) {
            const float edge=1-2*border/width;const float4 black={0,0,0,1};
            const HudVertex shroud[]={{{-1,-1,0,1},black},{{-edge,-1,0,1},black},{{-edge,1,0,1},black},
                {{-1,-1,0,1},black},{{-edge,1,0,1},black},{{-1,1,0,1},black},
                {{edge,-1,0,1},black},{{1,-1,0,1},black},{{1,1,0,1},black},
                {{edge,-1,0,1},black},{{1,1,0,1},black},{{edge,1,0,1},black}};
            [enc setRenderPipelineState:crosshairPipeline];[enc setDepthStencilState:skyDepthState];
            [enc setCullMode:MTLCullModeNone];[enc setTriangleFillMode:MTLTriangleFillModeFill];
            [enc setVertexBytes:shroud length:sizeof(shroud) atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:12];
        }
    }
    const bool encounterHuman=infantryEncounter&&infantryEncounter->humanControlled();
    if(infantryEncounter&&(!encounterHuman||infantryEncounter->actor(0).soldier()->dead()))return;
    if(eagleHud){
        renderStage="CE interface";
        [self encodeMenu:enc width:width height:height forward:bf::V3{view.columns[0].z,view.columns[1].z,view.columns[2].z}];
        return;
    }
    renderStage="crosshairs";
    std::vector<bf::CrosshairQuad> quads;
    if(remoteLevel){
        if(remoteHud.crosshairDeviation)quads=crosshair.paintMountedQuads(remoteHud.crosshair,[self remoteCrosshairState],
            *remoteHud.crosshairDeviation,width,height,remoteHud.crosshairCameraMode);
    }else quads=crosshair.idleRiflePreview(width,height,bool(physicsPreview)&&!physicsPreview->dead()&&!spawnMenu.visible,jeepWorld&&jeepWorld->driving());
    if(!encounterHuman&&physicsPreview&&!physicsPreview->dead()&&!spawnMenu.visible&&jeepWorld&&jeepWorld->driving())
        if(auto deviation=jeepWorld->weaponHudDeviation()) {
            const auto& definition=mountedCrosshairs.at({*jeepWorld->drivenModel(),*jeepWorld->occupiedControlNode()});
            bf::CrosshairState state;state.centerPoint=crosshair.centerPoint;
            quads=crosshair.paintMountedQuads(definition,state,*deviation,width,height,int(jeepWorld->vehicleCameraMode()));
        }
    if(encounterHuman||(physicsPreview&&!physicsPreview->dead()&&!spawnMenu.visible&&jeepWorld&&!jeepWorld->driving()))
        if(auto* inventory=encounterHuman?infantryEncounter->actor(0).hand.inventory.get():jeepWorld->soldierInventory()) {
            quads.clear(); // Equipped item replaces the expressly requested old preview.
            if(auto* item=inventory->selectedItem()) {
                const auto& definition=handCrosshairs.at(bf::canonical(item->definition().name));
                bf::CrosshairState state;state.centerPoint=crosshair.centerPoint;
                state.scopeIndex=[self scopeHud].scopeIndex;
                quads=crosshair.paintMountedQuads(definition,state,item->firearms().deviation(),width,height,0);
            }
        }
    if(walker&&walker->occupied)quads.clear();
    if(!quads.empty()) {
        std::vector<HudVertex> hud;hud.reserve(quads.size()*6);
        for(const auto& q:quads) {
            const float4 color={q.rgba[0],q.rgba[1],q.rgba[2],q.rgba[3]};
            auto vertex=[&](float x,float y){hud.push_back({{2*x/width-1,1-2*y/height,0,1},color});};
            vertex(q.x0,q.y0);vertex(q.x1,q.y0);vertex(q.x1,q.y1);
            vertex(q.x0,q.y0);vertex(q.x1,q.y1);vertex(q.x0,q.y1);
        }
        [enc setRenderPipelineState:crosshairPipeline];[enc setDepthStencilState:skyDepthState];
        [enc setCullMode:MTLCullModeNone];[enc setTriangleFillMode:MTLTriangleFillModeFill];
        [enc setVertexBytes:hud.data() length:hud.size()*sizeof(HudVertex) atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:hud.size()];
    }
    renderStage="menu";
    [self encodeMenu:enc width:width height:height forward:bf::V3{view.columns[0].z,view.columns[1].z,view.columns[2].z}];
    }catch(const std::out_of_range& e){throw std::runtime_error(std::string("Missing renderer resource in ")+renderStage+": "+e.what());}
}
- (void)togglePause {
    const auto now=std::chrono::steady_clock::now();
    if(gamePaused)environmentStart+=now-pauseStarted; // the weapons' clock skips the pause, so tracers carry on where they were
    else pauseStarted=now;
    gamePaused=!gamePaused;
}
- (void)prepareWorldFrame {
    nameTagElapsed+=remoteWorld?remoteFrameSeconds:float(cameraFrameSeconds);
    if(cameraFrameSeconds>0){[self updateSoldierModels];[self updateRetainedSoldiers:cameraFrameSeconds];[self updateConquestFlags:cameraFrameSeconds];}
    if(wakeRoster){[self markSoldiersInSight];wakeRoster->updateDisplayFrame(cameraFrameSeconds);[self finishSoldierSkins];[self updateWakeRosterVisuals];}
    if(infantryEncounter&&infantryEncounter->objectiveGame()&&encounterFrameSeconds>0)[self updateConquestFlags:encounterFrameSeconds];
    if(!gamePaused)[self updateVehicleTracks]; // tracks move once per call
    [self updateCanopyModels];
    [self updateArtilleryPresentation];
}
// Who can be seen from where the last frame looked: not beyond the fog nor behind the camera, but everybody close by,
// whose shadow may fall into the picture. The rest keep the skin they had (SoldierBodyVisualModel::drawn).
- (void)markSoldiersInSight {
    const bf::V3 eye=lastCamera.columns[3].xyz,ahead=simd_normalize(bf::V3(lastCamera.columns[2].xyz));
    ++skinFrame;size_t who=0;
    for(const auto& life:wakeRoster->soldierLives()){
        const bf::V3 to=life.actor->state().object.worldPosition()-eye;const float far=simd_length(to);
        const bool was=life.body->drawn;
        life.body->drawn=soldierSight<=0||far<70||(far<soldierSight+30&&simd_dot(to,ahead)>far*soldierSightCosine);
        // 0.28.1: the skin of one small on the screen follows his skeleton every few frames, each soldier on his own
        // frame; one just come into sight at once. All are bent after every skeleton has moved (finishSoldierSkins).
        const unsigned every=soldierHeightShare>0?bf::soldierSkinInterval(soldierHeightShare/std::max(far,1.f)):1;
        life.body->skinNow=!was||bf::soldierSkinDue(every,skinFrame,who);++who;
        life.body->deferSkin=true;
    }
}
// The skins waiting for their skeletons (markSoldiersInSight), bent side by side on the processor's cores (0.28.1):
// each touches only its own soldier's vertices.
- (void)finishSoldierSkins {
    std::vector<bf::SoldierBodyVisualModel*> waiting;
    for(const auto& life:wakeRoster->soldierLives())
        if(life.body->skinPending)waiting.push_back(const_cast<bf::SoldierBodyVisualModel*>(life.body));
    std::sort(waiting.begin(),waiting.end());waiting.erase(std::unique(waiting.begin(),waiting.end()),waiting.end()); // never one body twice at once
    soldiersBent=unsigned(waiting.size());
    if(waiting.size()<3){for(auto* body:waiting)body->finishSkin();return;}
    bf::SoldierBodyVisualModel* const* list=waiting.data();
    std::string problem;std::mutex guard;std::string* problemOut=&problem;std::mutex* guardOut=&guard;
    dispatch_apply(waiting.size(),dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE,0),^(size_t i){
        try{list[i]->finishSkin();}
        catch(const std::exception& e){std::lock_guard<std::mutex> lock(*guardOut);if(problemOut->empty())*problemOut=e.what();}
    });
    if(!problem.empty())throw std::runtime_error(problem);
}
- (void)finishWorldFrame {
    if(demoWriter&&!(gamePaused&&jeepWorld&&!remoteWorld)){ // a paused round (P, photo mode) adds no frames
        try{
            auto& m=demoFrame.camera;
            if(jeepWorld&&physicsPreview){
                m=jeepWorld->playerCamera(*physicsPreview);
                if(!demoFrame.player)demoFrame.player.emplace();
                auto& player=*demoFrame.player;
                player.alive=jeepWorld->playerState().alive;player.independentRoot=!physicsPreview->state().object.parent;
                player.position=physicsPreview->state().object.worldPosition();
                if(auto* armor=physicsPreview->obstacleArmor())player.hitpoints=armor->hitpoints;
            }
            else if(remoteLevel&&remoteLevel->remoteWorld()){
                remoteLevel->remoteWorld()->cameraTransform(m,0,true);
                if(!demoFrame.remoteTicks)demoFrame.remoteTicks=0;
            }
            demoFrame.fov=renderViewFieldOfView>0?renderViewFieldOfView:startupWorldFieldOfView;
            demoWriter->append(demoFrame);demoFrame={};
        }catch(const std::exception& e){demoError=e.what();demoWriter.reset();NSApp.keyWindow.subtitle=[NSString stringWithUTF8String:demoError.c_str()];}
    }
    if(remoteLevel&&remoteLevel->remoteWorld())
        bf::finishRemoteSubmarineFrame(*remoteLevel->remoteWorld(),*remoteLevel,remoteSubmarineFrameSeconds);
    if(remoteLevel&&remoteLevel->remoteWorld()&&remoteFrameSeconds>0)remoteLevel->remoteWorld()->finishLocalInfantryFrame(remoteFrameSeconds);
    if(infantryEncounter&&encounterFrameSeconds>0)infantryEncounter->finishDisplayFrame(encounterFrameSeconds);
    if(wakeRoster&&cameraFrameSeconds>0)wakeRoster->finishDisplayFrame(cameraFrameSeconds);
    if(jeepWorld&&cameraFrameSeconds>0)jeepWorld->finishCameraFrame(cameraFrameSeconds);
    if(physicsPreview&&cameraFrameSeconds>0){physicsPreview->finishAnimationFrame();[self finishSoldierModelFrame];}
    if(cameraFrameSeconds>0)for(auto& draw:retainedSoldierDraws)draw->soldier->finishAnimationFrame();
    if(jeepWorld&&cameraFrameSeconds>0)jeepWorld->finishSoldierWeaponFrame(cameraFrameSeconds);
}
- (void)stopHostedFrame:(Renderer*)world stage:(const char*)stage error:(const char*)message view:(MTKView*)view {
    if(world->hostedFrameStopped)return;
    world->hostedFrameStopped=true;
    const std::string reason=std::string("Local round ")+stage+" failed: "+message;
    [world recordWorldFailure:reason.c_str()];
    // The visible renderer owns the menu transition even when the ready
    // briefing is still displaying another renderer's world.
    auto finish=roundFinished;
    if(finish)finish();
    view.window.subtitle=[NSString stringWithUTF8String:reason.c_str()];
}
- (void)drawInMTKView:(MTKView*)view {
    // The ready briefing overlays a loaded, running server. Its renderer owns
    // the world even before TerrainView transfers the visible delegate.
    if(frontBackdrop&&frontBackdrop->remoteBridge&&!frontBackdrop->remoteBridge->isOpen(frontBackdrop->remoteGeneration))frontBackdrop=nil;
    Renderer* frameWorld=frontBackdrop?frontBackdrop:self;
    if(frameWorld->hostedFrameStopped||(frameWorld->remoteBridge&&!frameWorld->remoteBridge->isOpen(frameWorld->remoteGeneration)))return;
    const char* stage="simulation";
    try {
    if(frameWorld==self&&menuOnly&&!frontBackdrop&&prepareRemoteBriefing){
        auto prepare=prepareRemoteBriefing;prepare();
    }
    // AppKit can run a display callback while attaching a sheet, even
    // before the first menu frame is published. A menu renderer has no
    // terrain or world camera to draw in the meantime.
    if(menuOnly&&!frontFrame)return;
    const bool driveWorld=!frameWorld->demoReader&&!frameWorld->menuOnly&&(frameWorld->focused||!frameWorld->jeepWorld);
    if(frameWorld->demoReader){
        const auto now=std::chrono::steady_clock::now();
        const double elapsed=std::chrono::duration<double>(now-frameWorld->demoPrevious).count();frameWorld->demoPrevious=now;
        if(frameWorld->demoSeekTarget)[frameWorld advanceReplaySeek];
        else [frameWorld advanceReplay:elapsed];
    }else if(driveWorld)[frameWorld updateMovement];
    if(view.drawableSize.width>0&&view.drawableSize.height>0)
        frameWorld->spawnMap.compactRightOffset=bf::UiViewport(view.drawableSize.width,view.drawableSize.height).rightGutter();
    if(view.delegate!=self)return; // A debriefing action replaced this round.
    if(wakeRoster&&!frontFrame&&!demoReader){
        NSString* title;
        if(!previewProblem.empty())title=[NSString stringWithFormat:@"Round stopped at update %llu · %s",static_cast<unsigned long long>(wakeRoster->ticks()),previewProblem.c_str()];
        else if(!jeepWorld->conquestState()->playing())title=[NSString stringWithFormat:@"%@ co-op · Round finished",mapTitle(terrain.name)];
        else if(spawnMenu.visible)title=@"Choose a team, kit and spawn point, then click Done.";
        else{
            size_t deployed=0;for(size_t i=0;i<wakeRoster->botCount();++i)if(wakeRoster->bot(i).player.alive)++deployed;
            title=[NSString stringWithFormat:@"%@ co-op · %zu of %zu bots deployed",mapTitle(terrain.name),deployed,wakeRoster->botCount()];
        }
        if(![view.window.subtitle isEqualToString:title])view.window.subtitle=title;
    }
    if(infantryEncounter&&previewProblem.empty()) {
        auto& encounter=*infantryEncounter;
        NSString* title=[NSString stringWithFormat:@"US Marine %@ · %llu shots     Japanese soldier %@ · %llu shots     |     Space %@ · C switches view · R replays · Esc exits",
            encounter.actor(0).soldier()->dead()?@"down":@"",static_cast<unsigned long long>(encounter.shots(0)),
            encounter.actor(1).soldier()->dead()?@"down":@"",static_cast<unsigned long long>(encounter.shots(1)),encounterPaused?@"resumes":@"pauses"];
        if(encounter.humanControlled()){
            if(const auto* game=encounter.objectiveGame();game&&encounter.actor(0).soldier()->dead()){
                auto index=encounter.objectiveIndex();auto name=bf::menuUTF8(lexicon.at(game->catalog().points.at(index).label));
                title=[NSString stringWithFormat:@"You were killed · %s %@ · Return to try again · Esc exits",name.c_str(),
                    game->points().at(index).team==1?@"captured by Japan":@"under attack"];
            }
            else if(encounter.actor(0).soldier()->dead())title=@"You were killed · Return to try again · Esc for deployment";
            else if(encounter.actor(1).soldier()->dead())title=@"Enemy down · Return to play again · Esc for deployment";
            else if(encounterPaused)title=encounter.objectiveGame()?@"Defend Landing Beach · Click to begin or resume · M shows map":
                @"You are the US Marine · Click to begin or resume · Esc for deployment";
            else if(const auto* game=encounter.objectiveGame()){
                const auto index=encounter.objectiveIndex();
                const auto& point=game->catalog().points.at(index);
                auto delta=point.position-encounter.actor(0).soldier()->state().object.worldPosition();delta.y=0;
                auto name=bf::menuUTF8(lexicon.at(point.label));
                title=[NSString stringWithFormat:@"%@ %s · %.0f m · M shows map · Return restarts · Esc exits",
                    game->points().at(index).team==encounter.actor(0).player.team?@"Defend":@"Recapture",name.c_str(),double(simd_length(delta))];
            }
            else title=@"US Marine · WASD moves · Mouse aims · Left-click fires · R reloads · Return restarts · Esc exits";
        }
        if(![view.window.subtitle isEqualToString:title])view.window.subtitle=title;
    }
    stage="frame preparation";
    if(driveWorld&&frameWorld->remoteLevel)[frameWorld prepareRemoteModels];
    auto pass=view.currentRenderPassDescriptor; auto drawable=view.currentDrawable;
    if(!pass||!drawable||view.drawableSize.width<1||view.drawableSize.height<1){
        if(driveWorld){
            [frameWorld prepareWorldFrame];
            stage="frame completion";
            [frameWorld finishWorldFrame];
        }
        return;
    }
    pass.depthAttachment.clearDepth=bf::metalDepthClearValue;
    if(driveWorld)[frameWorld prepareWorldFrame];
    stage="drawing";
    auto command=[queue commandBuffer];
    frameWorld->cloudFrameCommand=nil;
#if TARGET_OS_IPHONE
    [self encodeShadowMap:command];if(frontBackdrop)[frontBackdrop encodeShadowMap:command];
    [frameWorld prepareSunRays:command width:NSUInteger(view.drawableSize.width) height:NSUInteger(view.drawableSize.height)];
#endif
    [frameWorld prepareSunQuery:pass command:command];
    auto encoder=[command renderCommandEncoderWithDescriptor:pass];
    try{
        [self encode:encoder width:view.drawableSize.width height:view.drawableSize.height];
        if(!demoReader)[self finishMenuFrame];
    }catch(...){[encoder endEncoding];throw;}
    [encoder endEncoding];
#if TARGET_OS_IPHONE
    [frameWorld finishSunRays:command]; // the sun rays for the next frame
#endif
#if TARGET_OS_VISION
    openbf42SurroundFrame(frameWorld,command); // the headset's eyes, when the surround is open
#endif
    if(auto history=frameMonitor){
        history->submit(CACurrentMediaTime());
        [drawable addPresentedHandler:^(id<MTLDrawable> shown){history->present(shown.presentedTime);}];
        const auto clouds=frameWorld->cloudFrameCommand;
        [command addCompletedHandler:^(id<MTLCommandBuffer> done){
            const double cloudSeconds=clouds.GPUEndTime-clouds.GPUStartTime;
            history->complete(done.GPUStartTime-cloudSeconds,done.GPUEndTime);
        }];
    }
#if TARGET_OS_IPHONE
    [command addCompletedHandler:^(id<MTLCommandBuffer> done){openbf42GpuFrame(done.GPUStartTime,done.GPUEndTime);}];
#endif
    const uint64_t submitted=gpuFrameClock.submit();
    [command addCompletedHandler:^(id<MTLCommandBuffer> done){(void)done;gpuFrameClock.finish(submitted);}];
    [command presentDrawable:drawable]; [command commit];
    stage="frame completion";
    if(driveWorld)[frameWorld finishWorldFrame];
    }catch(const std::exception& error){
        if(frameWorld->remoteBridge){
            const std::string reason=std::string("Remote ")+stage+" failed: "+error.what();
            frameWorld->remoteBridge->close(frameWorld->remoteGeneration,reason);
            [frameWorld recordWorldFailure:reason.c_str()];
            return;
        }
        if(frameWorld->jeepWorld){[self stopHostedFrame:frameWorld stage:stage error:error.what() view:view];return;}
        throw;
    }
}

- (void)dealloc { remoteLevel.reset(); [self clearWakeRoster]; }
- (void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size { (void)view; (void)size; }
- (void)snapshot:(NSString*)path {
    [self snapshot:path width:1280 height:900];
}
- (void)snapshot:(NSString*)path width:(NSUInteger)width height:(NSUInteger)height {
    [self snapshot:path width:width height:height worldOnly:NO];
}
// Vision Pro surround (0.21.0): the world, without the HUD, for one headset eye. The window's
// frame has already moved the game on; this only draws.
- (BOOL)drawsGameplay { return remoteWorld||infantryEncounter||walking||physicsPreview; }
- (void)encodeEye:(MTLRenderPassDescriptor*)pass command:(id<MTLCommandBuffer>)command width:(float)width height:(float)height
          headEye:(simd::float4x4)headEye projection:(simd::float4x4)projection {
    pass.depthAttachment.clearDepth=bf::metalDepthClearValue;
    auto encoder=[command renderCommandEncoderWithDescriptor:pass];
    stereoEye.active=true;stereoEye.headEye=headEye;stereoEye.projection=projection;
    try{[self encodeWorld:encoder width:width height:height hud:NO];}
    catch(...){stereoEye.active=false;[encoder endEncoding];throw;}
    stereoEye.active=false;[encoder endEncoding];
}
- (void)snapshot:(NSString*)path width:(NSUInteger)width height:(NSUInteger)height worldOnly:(BOOL)worldOnly {
    if(!menuOnly){[self updateSoldierModels];[self updateCanopyModels];}
    auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:clientColorFormat width:width height:height mipmapped:NO]; // as the pipelines draw (BGRA on iOS)
    td.usage=MTLTextureUsageRenderTarget; td.storageMode=MTLStorageModeShared;
    id<MTLTexture> color=[device newTextureWithDescriptor:td];
    td.storageMode=MTLStorageModePrivate;td.sampleCount=worldSamples;
    if(worldSamples>1)td.textureType=MTLTextureType2DMultisample;
    id<MTLTexture> multisample=worldSamples>1?[device newTextureWithDescriptor:td]:nil;
    td.pixelFormat=MTLPixelFormatDepth32Float; td.storageMode=MTLStorageModePrivate;
    id<MTLTexture> depth=[device newTextureWithDescriptor:td];
    if (!color || !depth || (worldSamples>1&&!multisample)) throw std::runtime_error("Snapshot texture allocation failed");
    auto pass=[MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture=multisample?multisample:color;
    pass.colorAttachments[0].resolveTexture=multisample?color:nil;pass.colorAttachments[0].loadAction=MTLLoadActionClear;
    pass.colorAttachments[0].storeAction=multisample?MTLStoreActionMultisampleResolve:MTLStoreActionStore;
    pass.colorAttachments[0].clearColor=frontFrame?MTLClearColorMake(0,0,0,1):MTLClearColorMake(0.55,0.70,0.78,1);
    pass.depthAttachment.texture=depth; pass.depthAttachment.loadAction=MTLLoadActionClear;
    pass.depthAttachment.storeAction=MTLStoreActionDontCare; pass.depthAttachment.clearDepth=bf::metalDepthClearValue;
    auto begin=std::chrono::steady_clock::now();
    auto command=[queue commandBuffer];
    auto timingWorld=worldOnly?self:(frontBackdrop?:self);
    timingWorld->cloudFrameCommand=nil;
    [(frontBackdrop?:self) prepareSunQuery:pass command:command];
    auto encoder=[command renderCommandEncoderWithDescriptor:pass];
    try{
        if(worldOnly)[self encodeWorld:encoder width:width height:height hud:NO];
        else [self encode:encoder width:width height:height];
    }
    catch(...){[encoder endEncoding];throw;}
    [encoder endEncoding]; [command commit];
    snapshotEncodeSeconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-begin).count();
    [command waitUntilCompleted];
    const auto clouds=timingWorld->cloudFrameCommand;
    snapshotGpuSeconds=command.GPUEndTime-command.GPUStartTime+(clouds.GPUEndTime-clouds.GPUStartTime);
    if(clouds.status==MTLCommandBufferStatusError)throw std::runtime_error(clouds.error.localizedDescription.UTF8String);
    if (command.status==MTLCommandBufferStatusError) throw std::runtime_error(command.error.localizedDescription.UTF8String);
    if(!path)return; // Timing-only offscreen frame.
#if TARGET_OS_IPHONE
    { // photo mode (0.18.0): the picture to Photos when the path is "photos", else a PNG there
        std::vector<uint8_t> pixels(size_t(width)*height*4);
        [color getBytes:pixels.data() bytesPerRow:width*4 fromRegion:MTLRegionMake2D(0,0,width,height) mipmapLevel:0];
        for(size_t i=0;i<size_t(width)*height;++i)pixels[4*i+3]=255; // opaque, as the game shows it
        CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
        CGContextRef context=CGBitmapContextCreate(pixels.data(),width,height,8,width*4,space,kCGImageAlphaPremultipliedFirst|kCGBitmapByteOrder32Little); // BGRA
        CGImageRef image=context?CGBitmapContextCreateImage(context):nullptr;
        if(context)CGContextRelease(context);CGColorSpaceRelease(space);
        if(!image)throw std::runtime_error("Cannot make the picture");
        UIImage* picture=[UIImage imageWithCGImage:image];CGImageRelease(image);
        if([path isEqualToString:@"photos"])UIImageWriteToSavedPhotosAlbum(picture,nil,nil,nil);
        else if(![UIImagePNGRepresentation(picture) writeToFile:path atomically:YES])throw std::runtime_error("Cannot write the picture");
        return;
    }
#else
    auto bitmap=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:width pixelsHigh:height bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:width*4 bitsPerPixel:32];
    [color getBytes:bitmap.bitmapData bytesPerRow:width*4 fromRegion:MTLRegionMake2D(0,0,width,height) mipmapLevel:0];
    // A world capture represents the opaque game window. Some cutout and
    // blend passes use destination alpha as scratch. Preserve their final RGB
    // when the bitmap encoder converts premultiplied pixels to PNG.
    if(worldOnly||(walker&&walker->occupied)){
        auto* pixel=bitmap.bitmapData;
        for(NSUInteger i=0;i<width*height;++i)pixel[4*i+3]=255;
    }
    if (![[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES])
        throw std::runtime_error("Unable to save snapshot");
#endif
}
@end

#if !TARGET_OS_IPHONE
#include "../tools/viewer_terrain_draw_audit.inc"
#include "../tools/viewer_bfv_water_audit.inc"
#endif

static Renderer* loadMapRenderer(const bf::Terrain& terrain,bf::Vfs& assets,const std::filesystem::path& path,BOOL hosted,bool skirmish=false,const bf::GameModActivation* active=nullptr,const bf::FrontMatchSettings* match=nullptr,const bf::net::NetworkJoinContent* remote=nullptr) {
    auto inferred=active?std::optional<bf::GameModActivation>():std::optional<bf::GameModActivation>(
        bf::GameModCatalog::discover(path.parent_path().parent_path().parent_path().parent_path().parent_path().parent_path())
            .activate(path.parent_path().parent_path().parent_path().parent_path().filename().string()));
    const auto& mod=active?*active:*inferred;
    const auto levelScript=remote?remote->startupScript:match?match->levelScript():std::string(hosted||skirmish?"Coop.con":"Conquest.con");
    using Role=bf::LevelScriptMode::Role;
    if(remote)assets.levelScriptMode={Role::Client,remote->level.gamePlayMode};
    else if(match&&match->captureTheFlag)assets.levelScriptMode={Role::ClientServer,1};
    else if(match&&match->versusAI&&!match->cooperative)assets.levelScriptMode={Role::Single,2};
    else assets.levelScriptMode={Role::ClientServer,(match?match->cooperative:hosted||skirmish)?4u:2u};
    assets.levelScriptMode.royale=match&&match->royale&&hosted;
    Renderer* renderer=[[Renderer alloc] initWithTerrain:terrain assets:assets rosterMode:hosted singleplayer:hosted||skirmish levelScript:levelScript remoteJoin:remote!=nullptr activeGame:mod];
    renderer->remoteWorld=remote!=nullptr;
    if(match)renderer->frontMatchSettings=*match;
    renderer->levelArchive=path;renderer->gameMod=mod;
    NSString* profile=[clientPreferences stringForKey:@"OpenBF42Profile"];if(!profile)profile=@"Custom";
    renderer->chatControls=bf::ChatControls::load(mod,profile.UTF8String);
    auto settingsText=[&](const std::string& name){
        const auto file=mod.resolveFile(name);std::ifstream input(file);
        bf::demand(bool(input),("Missing installed default settings: "+name).c_str());
        return std::string(std::istreambuf_iterator<char>(input),{});
    };
    renderer->mouseSettings=bf::SoldierMouseSettings::load(settingsText("Settings/Default/Controls/Infantry.con"));
    const auto video=settingsText("Settings/VideoDefault.con");
    renderer->vehicleViewSettings=bf::VehicleViewSettings::load(settingsText("Settings/Default/Controls/Land.con"),video);
    // VideoOptions executes VideoDefault after the profile script.
    // Keep its world baseline separate from mutable artillery zoom.
    renderer->startupWorldFieldOfView=renderer->vehicleViewSettings.fieldOfView;
    renderer->renderViewFieldOfView=renderer->startupWorldFieldOfView;
    renderer->airViewSettings=bf::VehicleViewSettings::load(settingsText("Settings/Default/Controls/Air.con"),video,true);
    const auto air=savedAirSettings(mod);renderer->airViewSettings.mouseSensitivity=air.mouseSensitivity;renderer->airViewSettings.invert=air.invert;
    renderer->vehicleViewSettings.mouseSensitivity=air.landSeaSensitivity;renderer->vehicleViewSettings.invert=air.landSeaInvert;
    const auto generalText=settingsText("Settings/Profiles/Default/GeneralOptions.con");
    const auto serverText=settingsText("Settings/ServerSettings.con");
    renderer->crosshair=bf::CrosshairProfile::load(assets,generalText,serverText,remote==nullptr);
    if(remote&&remote->rules)renderer->crosshair.centerPoint=remote->rules->crosshairCenterPoint;
    renderer->nameTagRanges=remote?bf::originalNameTagRanges(remote->level.maxNameTagDistance,remote->level.maxNameTagDistanceScope):bf::originalNameTagSettings(serverText);
    std::istringstream optionLines(generalText);std::string optionLine;
    while(std::getline(optionLines,optionLine)){std::istringstream line(optionLine);std::string name;int value=0;line>>name;if(bf::canonical(name)=="game.setstaticminimap"&&line>>value)renderer->staticMinimap=value!=0;}
    return renderer;
}

// ios/app.mm hosts this view on iOS with stand-ins for AppKit; audits, menus and main() stay Mac-only.
#if !TARGET_OS_IPHONE
#include "../tools/viewer_hosted_guided_audit.inc"
#include "../tools/viewer_visual_components120_audit.inc"
#include "../tools/viewer_handheld121_audit.inc"
#include "../tools/viewer_bfv_passenger_audit.inc"
#include "../tools/viewer_bfv_turn_audit.inc"
#include "../tools/viewer_vehicle_components121_audit.inc"
#include "../tools/viewer_landing_gear186.inc"
#include "../tools/viewer_vehicle122_audit.inc"
#include "../tools/viewer_map_play_audit.inc"
#include "../tools/viewer_capture_label_audit.inc"
#include "../tools/viewer_scenery_materials120_audit.inc"
#include "../tools/viewer_hosted_b17_audit.inc"
#include "../tools/viewer_hosted_car_audit.inc"
#endif

// Snapshot the submitted queue. Opening Create Game during a match is free to
// change the menu's map list without changing the server that is running.
struct FrontHostedRotation {
    bf::FrontCreateSettings settings;
    std::vector<bf::FrontLevel> maps;
    size_t current=0;
    unsigned round=1;
};
struct FrontRemoteLoadResult {
    std::shared_ptr<bf::OnlineMovementLog> movementLog;
    std::atomic_bool done{false};
    bf::net::InternetJoinMenu menuRoute=bf::net::InternetJoinMenu::Browser;
    bf::net::ConnectionAttemptDiagnostic::ContentProblem browserProblem=bf::net::ConnectionAttemptDiagnostic::ContentProblem::None;
    std::map<std::string,float> loadMenuValues;
    std::string error;
    std::optional<uint32_t> contentChecksum;
    std::array<uint8_t,10> challenge{};
    std::string contentBoundary;
};
@interface TerrainView : MTKView <NSMenuItemValidation> {
    unsigned short monitorKeyToken,nightKeyToken;
    BOOL frontMenu,frontLevelReady,frontEditing,frontSelectAll,frontEagle;
    bf::RetailFrontPage frontPage;
    bf::RetailFrontFrame frontLayout;
    std::optional<bf::RetailFrontMenu> frontGraph;
    std::unique_ptr<bf::FrontMusic> frontMusic;
    bf::FrontDeviceSettings frontDevice;
    bf::FrontListClick frontListClick;
    NSTimer* frontCreditsTimer;
    std::chrono::steady_clock::time_point frontCreditsStart;
    NSTimer* frontIntroEnd;
    std::unique_ptr<bf::FrontFeedback> frontFeedback;
    BOOL frontAuditMuted,frontMenuMusicMuted,singleMatchCheck;
    dispatch_group_t frontConnectionWorker;
    std::vector<bf::FrontLevel> frontLevels;
    std::optional<bf::FrontSkirmishSettings> frontSettings;
    std::optional<bf::FrontCreateSettings> frontCreate;
    std::optional<bf::FrontAirSettings> frontAir;
    bf::FrontKeyBindings frontKeys,playKeys;
    std::map<std::string,std::vector<bf::FrontKeySlot>> heldBindings;
    std::optional<std::pair<std::string,int>> eagleScopeKey;
    std::string heldContext;
    std::string frontControlsLayer,frontControlsPage,frontSoundPage;
    std::optional<bf::GameModCatalog> frontMods;
    std::optional<bf::GameModActivation> frontMod;
    std::shared_ptr<bf::Vfs> frontResources;
    std::optional<bf::MenuLexicon> frontLexicon;
    std::vector<bf::FrontLevel> frontCatalog;
    std::vector<size_t> frontRotation,frontAvailable;
    size_t frontRotationSelection,frontRotationFirst,frontModSelection,frontModFirst,frontPreviewSelection;
    bool frontCreateLoading;
    bool frontLoadActive,frontLoadCancelled,frontLoadMoved,frontLoadMonotonic;
    unsigned frontLoadFrames;
    bf::NativeLoadProgress frontLoadStat;
    bf::OriginalLoadCallbackClock frontLoadClock;
    std::chrono::steady_clock::time_point frontLoadEpoch;
    std::map<std::string,std::string> frontNumericEdits;
    std::optional<bf::RetailFrontWidget> frontSlider,frontListDrag;
    float frontListDragY;
    float frontSliderGrip;
    std::map<std::string,float> frontNumbers;
    std::string frontEdit,frontProfile,frontError,frontEditBinding,frontHostedName;
    std::vector<bf::net::ServerInfo> frontServers;
    std::vector<bf::net::Endpoint> frontServerFavorites;
    std::shared_ptr<std::atomic_bool> frontServerCancel,frontDiscoveryCancel;
    uint64_t frontServerGeneration,frontDiscoveryGeneration;
    size_t frontServerFirst,frontServerSelection;
    size_t frontServerPlayerFirst,frontServerRuleFirst;
    std::vector<size_t> frontServerRows;
    bf::net::MainMenuListPictures frontListPictures;
    bool frontGameCreated;
    bf::net::ServerBrowserFilters frontServerFilters,frontServerAppliedFilters;
    bf::net::ServerBrowserSort frontServerSort;
    std::shared_ptr<bf::V3> frontPhysicsWind;
    std::shared_ptr<bf::ObjectGameContext::FreeCameraSpeeds> frontFreeCameraSpeeds;
    bool frontServerUpdating,frontServerConnecting,frontServerInitialized,frontServerRetryAddress;
    std::shared_ptr<const bf::net::SessionAuthCredentials> frontServerCredentials;
    int32_t frontCredentialLoadStatus; // Objective-C instance storage starts zeroed.
    std::optional<bf::net::NetworkJoinContent> frontRemoteContent;
    std::shared_ptr<FrontRemoteLoadResult> frontRemoteLoad;
    std::shared_ptr<bf::net::NetworkClientBridge143> frontRemoteBridge;
    std::string frontServerHost;
    uint32_t frontServerPort;
    std::string frontServerStatus,frontServerNotice,frontJoinAddress;
    std::map<std::pair<std::string,size_t>,std::shared_ptr<bf::MenuEditState>> frontEditors;
    size_t frontEditSource;
    std::optional<bf::FrontProfiles> frontProfiles,frontStartupProfiles;
    bool frontProfilePopup;
    size_t frontProfileFirst;
    size_t frontSelection,frontFirstRow;
    int frontTeam,frontEagleTeam;
    Renderer* frontNext;
    Renderer* replayReturn;
    std::filesystem::path replayFile;
#if TARGET_OS_IPHONE
    UIView* replayBar; // client_replay_controls_ios.inc
    UIButton *replaySubjects,*replayPause,*replaySpeed;
    UILabel* replayTime;
    UIPinchGestureRecognizer* replayPinch;
    std::set<int> replayPadKeys;bool replayPadFast; // what a controller holds in the free camera
#else
    NSStackView* replayBar;
    NSPopUpButton* replaySubjects;
    NSButton *replayPause,*replaySpeed;
    NSTextField* replayTime;
#endif
    NSTimer* replayRefresh;
    uint32_t replayPriorSeed;
    NSString* replayPriorTitle;
    BOOL mouseCaptureRequested,ignoreAcquireMotion;
    unsigned radioActivationKey;
    std::set<unsigned short> vehicleMusicKeys;
    BOOL menuCursorBlank;
    NSTrackingArea* menuCursorTracking;
    unsigned cursorAuditHiddenLoadFrames;
    NSTimer* hostedBackgroundTimer;
    id hostingActivity;
}
@property(nonatomic,strong) Renderer* renderer;
- (void)auditFrontMenu:(NSString*)output;
- (BOOL)handleChatKey:(NSEvent*)event;
- (void)showFrontMenu:(id)sender;
- (void)showStartupMenu;
- (void)joinWakeRound:(id)sender;
- (void)leaveWakeRound:(id)sender;
- (NSMenu*)gameMenu;
- (void)bindDeploymentControls;
- (void)setGameFocused:(BOOL)focused;
- (void)stopHostedTimer;
- (void)requestMouseCapture;
- (void)captureMouseIfRequested;
- (void)releaseMouseCapture;
- (void)recenterCapturedMouse;
- (void)updateCursorPresentation;
- (BOOL)menuCursorSurfaceActive;
- (NSCursor*)blankMenuCursor;
- (void)auditLoadingCursor176:(NSString*)output;
@end
static NSURL* onlineMovementDirectory();
#if !TARGET_OS_IPHONE
#include "../tools/viewer_neo_lock190.inc"
#endif
// Where the CD keys are kept, in words the player can act on.
#if TARGET_OS_IPHONE
static constexpr const char* cdKeyPlace="Keys are saved only on this device and used automatically.";
static constexpr const char* cdKeySaveProblem="The CD keys could not be saved or read. Enter them again with Multiplayer CD keys on the first screen of the app.";
static constexpr const char* cdKeyReadProblem="The saved CD keys could not be read. Enter them again with Multiplayer CD keys on the first screen of the app.";
#else
static constexpr const char* cdKeyPlace="Keys are saved in ~/Library/Application Support/OpenBF42/cdkeys.txt and used automatically.";
static constexpr const char* cdKeySaveProblem="The local CD-key file could not be saved or read. Check ~/Library/Application Support/OpenBF42/cdkeys.txt and try again.";
static constexpr const char* cdKeyReadProblem="The saved CD-key file could not be read. Check cdkeys.txt in Library/Application Support/OpenBF42, then try Join again.";
#endif
@implementation TerrainView
#include "client_key_bindings.inc"
#if !TARGET_OS_IPHONE
#include "client_change_log.inc"
#endif
#include "client_front_menu.inc"
#include "client_replay_controls.inc"
#include "client_cursor176.inc"
#if !TARGET_OS_IPHONE
#include "../tools/viewer_match_replay.inc"
#include "../tools/viewer_cursor176_audit.inc"
#endif
#include "client_chat126.inc"
#include "client_console.inc"
#include "client_radio_wheel_input.inc"
static NSURL* onlineMovementDirectory(){
    NSURL* library=[NSFileManager.defaultManager URLsForDirectory:NSLibraryDirectory inDomains:NSUserDomainMask].firstObject;
    return [library URLByAppendingPathComponent:@"Logs/OpenBF42/OnlineMovement" isDirectory:YES];
}
#if !TARGET_OS_IPHONE
- (void)showRoundStopLog:(id)sender {
    (void)sender;NSURL* file=roundStopLogURL();
    if(file)[NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[file]];
}
#endif
#if !TARGET_OS_IPHONE
- (void)showOnlineMovementLogs:(id)sender {
    (void)sender;NSURL* dir=onlineMovementDirectory();
    if(dir&&[NSFileManager.defaultManager fileExistsAtPath:dir.path])[NSWorkspace.sharedWorkspace openURL:dir];
}
#endif
- (void)markOnlineMovement:(id)sender {
    (void)sender;auto r=self.renderer;
    if(r->movementLog&&r->movementLog->recording())r->movementLog->mark();
}
#if !TARGET_OS_IPHONE
- (NSMenu*)gameMenu {
    NSMenu* game=[[NSMenu alloc] initWithTitle:@"Game"];
    [game addItemWithTitle:@"Change Log…" action:@selector(showChangeLog:) keyEquivalent:@""].target=self;
    [game addItemWithTitle:@"Main Menu…" action:@selector(showFrontMenu:) keyEquivalent:@""].target=self;
    [game addItemWithTitle:@"Mute Menu Music (M)" action:@selector(toggleMenuMusic:) keyEquivalent:@""].target=self;
    [game addItemWithTitle:@"Record Matches" action:@selector(toggleMatchRecording:) keyEquivalent:@""].target=self;
    [game addItemWithTitle:@"Open Match Replay…" action:@selector(openMatchReplay:) keyEquivalent:@""].target=self;
    [game addItemWithTitle:@"Master Server Address…" action:@selector(editMasterServer:) keyEquivalent:@""].target=self;
    [game addItemWithTitle:@"Multiplayer CD Key…" action:@selector(editNetworkKey:) keyEquivalent:@""].target=self;
    [game addItemWithTitle:@"Use Radio Wheel" action:@selector(toggleRadioWheel:) keyEquivalent:@""].target=self;
    [game addItemWithTitle:@"Set Radio Wheel Key…" action:@selector(setRadioWheelKey:) keyEquivalent:@""].target=self;
    auto marker=[game addItemWithTitle:@"Mark Online Movement Issue" action:@selector(markOnlineMovement:) keyEquivalent:@"j"];
    marker.keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagOption;marker.target=self;
    [game addItemWithTitle:@"Show Round Errors in Finder" action:@selector(showRoundStopLog:) keyEquivalent:@""].target=self;
    [game addItemWithTitle:@"Show Online Movement Logs in Finder" action:@selector(showOnlineMovementLogs:) keyEquivalent:@""].target=self;
    [game addItemWithTitle:@"Normal Mapping" action:@selector(toggleNormalMapping:) keyEquivalent:@""].target=self;
    NSMenu* graphics=[[NSMenu alloc] initWithTitle:@"Graphics"];
    [game addItemWithTitle:@"Graphics for Next Map" action:nil keyEquivalent:@""].submenu=graphics;
    for(NSString* key in @[@"OpenBF42Samples",@"OpenBF42Anisotropy"]){
        const bool aa=[key isEqual:@"OpenBF42Samples"];
        auto submenu=[[NSMenu alloc] initWithTitle:aa?@"Anti-aliasing":@"Texture Filtering"];
        [graphics addItemWithTitle:submenu.title action:nil keyEquivalent:@""].submenu=submenu;
        for(NSNumber* value in (aa?@[@1,@2,@4]:@[@1,@4,@8,@16])){
            NSInteger n=value.integerValue;
            if(aa&&![self.renderer->device supportsTextureSampleCount:n])continue;
            auto caption=n==1?@"Off":[NSString stringWithFormat:@"%ld× %@",(long)n,aa?@"MSAA":@"anisotropic"];
            auto option=[submenu addItemWithTitle:caption action:@selector(changeGraphics:) keyEquivalent:@""];
            option.target=self;option.tag=n;option.representedObject=key;
        }
    }
    return game;
}
#endif
- (void)stopHostedTimer {
    [hostedBackgroundTimer invalidate];hostedBackgroundTimer=nil;
    if(hostingActivity){[NSProcessInfo.processInfo endActivity:hostingActivity];hostingActivity=nil;}
}
- (void)setGameFocused:(BOOL)active {
    Renderer* renderer=self.renderer;if(!renderer)return;
    renderer=renderer->frontBackdrop?renderer->frontBackdrop:renderer;
    if(renderer->demoReader){renderer->focused=active;renderer->demoFreeKeys.clear();renderer->demoFreeBoost=active&&([NSEvent modifierFlags]&NSEventModifierFlagShift);[self stopHostedTimer];return;}
    const bool wasFocused=renderer->focused;
    self.renderer->focused=active;renderer->focused=active;
    if(active||!renderer->jeepWorld)[self stopHostedTimer];
    if(active){
        if(!wasFocused&&!renderer->jeepWorld)renderer->previous=std::chrono::steady_clock::now();
        [self captureMouseIfRequested];[self updateCursorPresentation];return;
    }
    renderer->eagleMapHeld=false;
    [self releaseMouseCapture];
    if(hostedBackgroundTimer||!renderer->jeepWorld)return;
    // Metal may stop requesting drawables when the window is covered or minimized.
    // One main-run-loop owner keeps the local server and its frame timers advancing.
    __weak TerrainView* weakView=self;
    hostedBackgroundTimer=[NSTimer timerWithTimeInterval:1./30 repeats:YES block:^(NSTimer* timer){
        TerrainView* current=weakView;
        if(!current){[timer invalidate];return;}
        Renderer* world=current.renderer;
        if(world)world=world->frontBackdrop?world->frontBackdrop:world;
        if(!world||world->focused||!world->jeepWorld){[current stopHostedTimer];return;}
        if(world->hostedFrameStopped){[current stopHostedTimer];return;}
        const char* stage="background simulation";
        try{
            [world updateMovement];
            if(!world->jeepWorld)return; // A round action can replace its renderer.
            stage="background frame preparation";[world prepareWorldFrame];
            stage="background frame completion";[world finishWorldFrame];
        }catch(const std::exception& error){
            [current.renderer stopHostedFrame:world stage:stage error:error.what() view:current];
        }
    }];
    hostingActivity=[NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
        reason:@"Hosting a local OpenBF42 round"];
    [NSRunLoop.mainRunLoop addTimer:hostedBackgroundTimer forMode:NSRunLoopCommonModes];
}
- (void)bindDeploymentControls {
    self.renderer->radioWheel.enabled=[clientPreferences boolForKey:@"OpenBF42RadioWheel"];
    if(self.renderer->gameMod){
        playKeys=savedFrontKeys(*self.renderer->gameMod);
        self.renderer->gameplayBindings=playKeys;
    }
    self.sampleCount=self.renderer->worldSamples;
    __weak TerrainView* weakView=self;
    self.renderer->remoteResultMusic=[weakView](bf::FrontMusicTrack track){[weakView playFrontMusic:track];};
    self.renderer->roundFinished=[weakView]{[weakView returnToFrontAfterRound];};
    self.renderer->encounterPlayerDied=[weakView]{[weakView releaseMouseCapture];};
    self.renderer->spawnButtonSound=[weakView](std::string_view action){
        TerrainView* current=weakView;
        if(current&&current->frontFeedback)current->frontFeedback->play(action);
    };
    self.renderer->menuVisibilityChanged=[weakView](bool shown){
        TerrainView* current=weakView;if(!current)return;
        if(shown){[current releaseMouseCapture];current.renderer->menuMouse=[current menuPoint:[current convertPoint:current.window.mouseLocationOutsideOfEventStream fromView:nil]];}
        else [current requestMouseCapture];
        current.window.acceptsMouseMovedEvents=YES;[current updateCursorPresentation];
    };
}
- (BOOL)startWakeRoundWithBots:(unsigned)count {
    const BOOL hosted=count!=0;
    if(!hosted&&!self.renderer->rosterMode&&!self.renderer->menuOnly)return YES;
    [self releaseMouseCapture];
    auto old=self.renderer;
    NSString* subtitle=self.window.subtitle;
    self.window.subtitle=@"Loading Wake Island…";
    [self.window displayIfNeeded];
    try {
        auto owner=old->levelAssetsOwner;auto* assets=old->modelAssets;auto terrain=old->terrain;terrain.settleSea(); // not where the last game's storm left it
        if(old->menuOnly){
            owner=std::make_shared<bf::Vfs>();old->gameMod->mountLevel(*owner,old->levelArchive);assets=owner.get();
            terrain=bf::Terrain::load(*assets,old->levelArchive.stem().string());
        }
        auto next=loadMapRenderer(terrain,*assets,old->levelArchive,hosted,false,old->gameMod?&*old->gameMod:nullptr);
        next->levelAssetsOwner=owner;
        next->wakeBotCount=count;
        if(old->jeepWorld)next->deploymentTeam=old->jeepWorld->playerState().team;
        [next startDeployment];
        next->focused=old->focused;
        old->menuVisibilityChanged={};old->roundFinished={};
        [old unloadLocalRound];
        self.renderer=next;self.delegate=next;
        [self bindDeploymentControls];[self setGameFocused:next->focused];
        [self.window makeFirstResponder:self];
        self.window.title=hosted?@"OpenBF42 Client — Wake bot round":@"OpenBF42 Client";
        self.window.subtitle=hosted?@"Choose a team, kit and spawn point, then click Done.":@"";
        return YES;
    }catch(const std::exception& e){
        old->previous=std::chrono::steady_clock::now();self.window.subtitle=subtitle;
        if(!NSApp.running)throw;
        NSAlert* alert=[NSAlert new];alert.messageText=@"Unable to open Wake Island";
        alert.informativeText=[NSString stringWithUTF8String:e.what()];[alert runModal];return NO;
    }
}
#if !TARGET_OS_IPHONE
- (void)toggleNormalMapping:(id)sender {
    const bool enabled=!self.renderer->normalMapping;
    [clientPreferences setBool:enabled forKey:@"OpenBF42NormalMapping"];
    self.renderer->normalMapping=enabled;
    if(frontNext)frontNext->normalMapping=enabled;
}
- (void)changeGraphics:(NSMenuItem*)item {[clientPreferences setInteger:item.tag forKey:item.representedObject];}
#endif
#if !TARGET_OS_IPHONE
- (BOOL)validateMenuItem:(NSMenuItem*)item {
    if(item.action==@selector(toggleNormalMapping:)){
        item.state=self.renderer&&self.renderer->normalMapping?NSControlStateValueOn:NSControlStateValueOff;
        return self.renderer&&!frontLoadActive;
    }
    if(item.action==@selector(showChangeLog:))return self.window&&!self.window.attachedSheet;
    if(item.action==@selector(toggleMatchRecording:)){
        item.state=[clientPreferences boolForKey:@"OpenBF42RecordMatches"]?NSControlStateValueOn:NSControlStateValueOff;
        return !replayReturn&&!frontLoadActive;
    }
    if(item.action==@selector(openMatchReplay:))return [self canOpenReplay];
    if(item.action==@selector(chooseReplaySubject:))return replayReturn&&item.menu==replaySubjects.menu;
    if(item.action==@selector(rewindMatchReplay:))return replayReturn&&!self.renderer->demoSeekTarget;
    if(replayReturn)return NO;
    if(item.action==@selector(toggleMenuMusic:)){
        item.state=frontMenuMusicMuted?NSControlStateValueOn:NSControlStateValueOff;
        return frontMenu&&!frontIntroEnd;
    }
    if(frontLoadActive)return NO;
    if(item.action==@selector(toggleRadioWheel:)){
        item.state=[clientPreferences boolForKey:@"OpenBF42RadioWheel"]?NSControlStateValueOn:NSControlStateValueOff;return YES;
    }
    if(item.action==@selector(setRadioWheelKey:))return [clientPreferences boolForKey:@"OpenBF42RadioWheel"];
    if(item.action==@selector(showRoundStopLog:))return [NSFileManager.defaultManager fileExistsAtPath:roundStopLogURL().path];
    if(item.action==@selector(showOnlineMovementLogs:))return [NSFileManager.defaultManager fileExistsAtPath:onlineMovementDirectory().path];
    if(item.action==@selector(markOnlineMovement:))return !frontMenu&&self.renderer->movementLog&&self.renderer->movementLog->recording();
    if(item.action==@selector(changeGraphics:)){
        NSInteger n=[clientPreferences integerForKey:item.representedObject];
        if(!n)n=[item.representedObject isEqual:@"OpenBF42Samples"]?self.renderer->worldSamples:self.renderer->worldAnisotropy;
        item.state=n==item.tag?NSControlStateValueOn:NSControlStateValueOff;return YES;
    }
    return [self respondsToSelector:item.action];
}
#endif
#if TARGET_OS_IPHONE
- (void)joinWakeRound:(id)sender {
    (void)sender;const unsigned count=self.renderer->rosterMode?self.renderer->wakeBotCount:defaultWakeBotCount;
    if([self startWakeRoundWithBots:count]&&frontMenu)[self closeFrontMenu:nil];
}
#else
- (void)joinWakeRound:(id)sender {
    unsigned count=self.renderer->rosterMode?self.renderer->wakeBotCount:defaultWakeBotCount;
    if([sender isKindOfClass:NSMenuItem.class]&&[sender tag]>0)count=unsigned([sender tag]);
    if(NSApp.running){
        [self showFrontMenu:nil];[self goFront:bf::RetailFrontPage::InstantBattle];
        for(size_t i=0;i<frontLevels.size();++i)if(frontLevels[i].archive==self.renderer->levelArchive){
            frontSelection=i;[self beginFrontLoadWithBots:count];return;
        }
    }
    if([self startWakeRoundWithBots:count]&&frontMenu)[self closeFrontMenu:nil];
}
#endif
- (void)leaveWakeRound:(id)sender {(void)sender;if(self.renderer->rosterMode)[self returnToFrontAfterRound];}
- (void)watchInfantry:(id)sender { (void)sender;[self enterInfantry:bf::AiEncounterMode::Spectator]; }
- (void)playObjective:(id)sender { (void)sender;[self enterInfantry:bf::AiEncounterMode::FlagObjective]; }
- (void)playInfantry:(id)sender { (void)sender;[self enterInfantry:bf::AiEncounterMode::PlayAllied]; }
- (void)enterInfantry:(bf::AiEncounterMode)mode {
    if((self.renderer->menuOnly||self.renderer->rosterMode)&&![self startWakeRoundWithBots:0])return;
    if(frontMenu)[self closeFrontMenu:nil];
    [self releaseMouseCapture];
    try {
        [self.renderer startInfantryEncounter:mode];
        self.window.title=mode==bf::AiEncounterMode::FlagObjective?@"OpenBF42 Client — Wake flag objective":@"OpenBF42 Client — Wake infantry encounter";
        self.window.subtitle=mode!=bf::AiEncounterMode::Spectator?@"Click to begin":@"C switches soldier · R restarts · Esc returns to deployment";
        [self.window invalidateCursorRectsForView:self];
    }catch(const std::exception& e){
        [self.renderer stopInfantryEncounter];
        NSAlert* alert=[NSAlert new];alert.messageText=@"Unable to start the infantry encounter";
        alert.informativeText=[NSString stringWithUTF8String:e.what()];[alert runModal];
    }
}
- (void)leaveInfantry:(id)sender {
    (void)sender;if(!self.renderer->infantryEncounter)return;
    [self releaseMouseCapture];[self.renderer stopInfantryEncounter];
    self.window.title=@"OpenBF42 Client";self.window.subtitle=@"";
}
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)resignFirstResponder { [self releaseMouseCapture];return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { (void)event;return YES; }
- (BOOL)isFirstPerson {
    if([self.renderer showingRemoteResults])return NO;
    if(frontMenu||!self.renderer||self.renderer->spawnMenu.visible)return NO;
    if(self.renderer->remoteWorld){
        auto* world=self.renderer->remoteLevel?self.renderer->remoteLevel->remoteWorld():nullptr;
        return world&&world->databaseReady()&&world->localPlayer()&&
            (world->localPlayer()->alive()||world->localFreeCameraEnabled())&&world->controlMap()!=bf::RemoteControlMap::None;
    }
    if(auto& encounter=self.renderer->infantryEncounter)return encounter->humanControlled()&&!encounter->actor(0).soldier()->dead();
    return self.renderer->walking||(self.renderer->physicsPreview&&!self.renderer->physicsPreview->dead());
}
- (bf::V2)menuPoint:(NSPoint)point {
    const bf::UiViewport ui(self.bounds.size.width,self.bounds.size.height);
    return ui.unproject({float(point.x),float(self.bounds.size.height-point.y)});
}
- (void)clearHeldInput {
    heldBindings.clear();heldContext.clear();eagleScopeKey.reset();
    if(!self.renderer)return;
    self.renderer->vehicleMusic.close();
    vehicleMusicKeys.clear();
    self.renderer->radioWheel.open=false;radioActivationKey=0;
    self.renderer->hardwareInputs=false;self.renderer->deviceHeld.clear();self.renderer->devicePresses.clear();self.renderer->remoteMouseDelta={};
    self.renderer->keys.clear();self.renderer->jumpRequested=false;self.renderer->pendingControls={};self.renderer->pendingSeat=0;self.renderer->pendingItemScroll=0;self.renderer->player.resetMotion();
    self.renderer->eagleMapHeld=false;self.renderer->scoreboardHeld=false;self.renderer->radioKeys.clear();
    self.renderer->primaryMouseHeld=self.renderer->alternateMouseHeld=false;
    self.renderer->pendingReload=false;
}
#if TARGET_OS_IPHONE
- (BOOL)centerMouse { return YES; } // iPadOS keeps a locked pointer still by itself
#else
- (BOOL)centerMouse {
    if(!self.window||NSIsEmptyRect(self.bounds))return NO;
    NSPoint point=[self convertPoint:NSMakePoint(NSMidX(self.bounds),NSMidY(self.bounds)) toView:nil];
    point=[self.window convertPointToScreen:point];
    // AppKit's screen Y increases upward from the primary display's bottom;
    // CoreGraphics global display Y increases downward from its top. Warping
    // generates no event (CGRemoteOperation.h), so does not feed look input.
    auto screen=NSScreen.screens.firstObject;if(!screen)return NO;
    return CGWarpMouseCursorPosition(CGPointMake(point.x,NSMaxY(screen.frame)-point.y))==kCGErrorSuccess;
}
#endif
- (void)requestMouseCapture {
    mouseCaptureRequested=[self isFirstPerson];[self captureMouseIfRequested];[self updateCursorPresentation];
}
#if TARGET_OS_IPHONE
- (void)captureMouseIfRequested {
    if(replayReturn)return; // a replay is watched with the pointer, also after coming back to the app
    if(frontMenu||!mouseCaptureRequested||self.renderer->royalePack||self.renderer->mouseCaptured||![self isFirstPerson]||!self.renderer->focused)return;
    [self clearHeldInput];self.renderer->mouseCaptured=true;ignoreAcquireMotion=NO;
    openbf42PointerCaptured=YES;if(openbf42PointerCaptureChanged)openbf42PointerCaptureChanged();
    [self updateCursorPresentation];[self.renderer updateStatus];
}
#else
- (void)captureMouseIfRequested {
    if(frontMenu||!mouseCaptureRequested||self.renderer->royalePack||self.renderer->mouseCaptured||![self isFirstPerson]||
       !self.window.isKeyWindow||!NSApp.isActive||!self.renderer->focused)return;
    if(![self centerMouse])return;
    // The native platform adapter keeps the cursor stationary and delivers
    // relative NSEvent deltas. Retail scaling remains in the existing input
    // tick; this does not claim parity with the original Mac device driver.
    auto error=CGAssociateMouseAndMouseCursorPosition(false);
    if(error!=kCGErrorSuccess){std::cerr<<"Mouse capture unavailable: "<<error<<'\n';return;}
    [self clearHeldInput];self.renderer->mouseCaptured=true;ignoreAcquireMotion=YES;
    self.window.acceptsMouseMovedEvents=YES;[NSCursor hide];[self updateCursorPresentation];[self.renderer updateStatus];
}
#endif
#if TARGET_OS_IPHONE
- (void)releaseMouseCapture {
    mouseCaptureRequested=NO;[self clearHeldInput];
    if(openbf42PointerCaptured){openbf42PointerCaptured=NO;if(openbf42PointerCaptureChanged)openbf42PointerCaptureChanged();}
    if(!self.renderer||!self.renderer->mouseCaptured){[self updateCursorPresentation];return;}
    self.renderer->mouseCaptured=false;[self updateCursorPresentation];[self.renderer updateStatus];
}
#else
- (void)releaseMouseCapture {
    mouseCaptureRequested=NO;[self clearHeldInput];
    if(!self.renderer||!self.renderer->mouseCaptured){[self updateCursorPresentation];return;}
    CGAssociateMouseAndMouseCursorPosition(true);
    [NSCursor unhide];[NSCursor.arrowCursor set];self.renderer->mouseCaptured=false;
    self.window.acceptsMouseMovedEvents=YES;[self updateCursorPresentation];[self.renderer updateStatus];
}
#endif
- (void)recenterCapturedMouse {
    if(self.renderer&&self.renderer->mouseCaptured&&![self centerMouse])[self releaseMouseCapture];
}
#if TARGET_OS_IPHONE
- (void)willMoveToWindow:(UIWindow*)window {
    if(self.window&&self.window!=window)[self releaseMouseCapture];
    [super willMoveToWindow:window];
}
#else
- (void)viewWillMoveToWindow:(NSWindow*)window {
    if(self.window&&self.window!=window)[self releaseMouseCapture];
    [super viewWillMoveToWindow:window];
}
#endif
- (void)dealloc { [replayRefresh invalidate];[frontIntroEnd invalidate];[self cancelFrontServerWork];[self stopHostedTimer];[self releaseMouseCapture]; }
- (void)mouseDown:(NSEvent*)e {
    if(replayReturn){
#if TARGET_OS_IPHONE
        if(replayBar.hidden&&e.clickCount>=2)replayBar.hidden=NO; // a double tap brings the controls back
#endif
        [self.window makeFirstResponder:self];return;
    }
    if(frontMenu){
        [self.window makeFirstResponder:self];
        if(frontPage==bf::RetailFrontPage::Controls&&frontNumbers["Options/Controls/WaitForKey"]!=0&&e.buttonNumber>=0&&e.buttonNumber<8)
            [self captureFrontControlInput:("IDButton_"+std::to_string(e.buttonNumber))];
        else if(e.buttonNumber==0)[self clickFront:[self menuPoint:[self convertPoint:e.locationInWindow fromView:nil]] clickCount:e.clickCount];
        return;
    }
    if(self.renderer->photo.active)return; // photo mode: the soldier doesn't fire
    if(self.renderer->radioWheel.open){
        if([self.renderer canUseRadioWheel]&&e.buttonNumber==0)[self clickRadioWheel];
        else self.renderer->radioWheel.open=false;
        return;
    }
    if(radioActivationKey||self.renderer->ingameChat.active())return;
    [self.window makeFirstResponder:self];
    if([self.renderer showingRemoteResults]&&!self.renderer->remoteResultsScoreboard)return;
    if(self.renderer->scoreboardHeld||self.renderer->remoteResultsScoreboard){
        if(!self.renderer->mouseCaptured&&e.buttonNumber==0){
            auto p=[self menuPoint:[self convertPoint:e.locationInWindow fromView:nil]];
            for(const auto& button:[self.renderer scoreboardFrame].buttons)if(button.contains(p.x,p.y)){
                const auto& action=button.action;
                if(action=="Scoreboard/ScrollDownAxis")++self.renderer->scoreboardOffset[1];
                else if(action=="Scoreboard/ScrollUpAxis")--self.renderer->scoreboardOffset[1];
                else if(action=="Scoreboard/ScrollDownAllied")++self.renderer->scoreboardOffset[2];
                else if(action=="Scoreboard/ScrollUpAllied")--self.renderer->scoreboardOffset[2];
                break;
            }
        }
        return;
    }
    if(self.renderer->infantryEncounter&&![self isFirstPerson])return;
    if(self.renderer->royalePack){if(e.buttonNumber==0)[self.renderer royalePackClick:[self menuPoint:[self convertPoint:e.locationInWindow fromView:nil]]];return;}
    if(self.renderer->spawnMenu.visible){[self.renderer menuClick:[self menuPoint:[self convertPoint:e.locationInWindow fromView:nil]] button:int(e.buttonNumber)+1];return;}
    if(!self.renderer->infantryEncounter&&self.renderer->physicsPreview&&self.renderer->physicsPreview->dead())return;
    if([self isFirstPerson]){
        [self requestMouseCapture];
        if(self.renderer->mouseCaptured&&self.renderer->infantryEncounter&&self.renderer->encounterPaused){
            self.renderer->encounterPaused=false;self.renderer->previous=std::chrono::steady_clock::now();
        }
        if(e.buttonNumber==1&&self.renderer->mouseCaptured&&self.renderer->collectibles&&
           self.renderer->collectibles->selectedSupply()&&self.renderer->jeepWorld&&
           !self.renderer->jeepWorld->driving()&&self.renderer->jeepWorld->playerState().alive){
            if([self.renderer useCarriedVehicleSupply:NO])return;
        }
        if(self.renderer->mouseCaptured){
            if(self.renderer->remoteWorld)[self recordDeviceInput:("IDButton_"+std::to_string(e.buttonNumber)) down:YES];
            else if(self.renderer->jeepWorld&&self.renderer->gameMod&&!self.renderer->infantryEncounter)
                [self boundInput:("IDButton_"+std::to_string(e.buttonNumber)) down:YES];
            else if(e.buttonNumber==0)self.renderer->primaryMouseHeld=true;else if(e.buttonNumber==1)self.renderer->alternateMouseHeld=true;
        }
        return;
    }
}
- (void)mouseMoved:(NSEvent*)e {
    if(replayReturn){return;}
    if(frontMenu){
        auto point=[self menuPoint:[self convertPoint:e.locationInWindow fromView:nil]];
        [self frontSound:bf::RetailFrontFrame::AudioEvent::Kind::Hover point:point];
        self.renderer->menuMouse=point;[self refreshFront];return;
    }
    if(self.renderer->radioWheel.open){
        const bf::UiViewport ui(self.bounds.size.width,self.bounds.size.height);
        self.renderer->radioWheel.move(bf::V2{float(e.deltaX),float(e.deltaY)}/ui.scale);return;
    }
    if(self.renderer->royalePack){self.renderer->menuMouse=[self menuPoint:[self convertPoint:e.locationInWindow fromView:nil]];return;}
    if(self.renderer->spawnMenu.visible){
        self.renderer->menuMouse=[self menuPoint:[self convertPoint:e.locationInWindow fromView:nil]];
#if TARGET_OS_IPHONE
        [self.renderer spawnMenuHover:self.renderer->menuMouse];
#endif
        return;
    }
    if(!self.renderer->mouseCaptured)return;
    // MacMouse::Acquire centers the pointer, clears its deltas and discards
    // the next motion report (0xe38c, 0xea28). Preserve that handoff to play.
    if(ignoreAcquireMotion){ignoreAcquireMotion=NO;return;}
    if(self.renderer->photo.active){self.renderer->pendingControls.mouseX+=float(e.deltaX);self.renderer->pendingControls.mouseY+=float(e.deltaY);return;} // photo mode turns its own camera, online too
    if(self.renderer->remoteWorld){
        // Mac_MouseEventHandler truncates each relative event before Mac_AddEvent accumulates it.
        self.renderer->remoteMouseDelta+=bf::V2{std::trunc(float(e.deltaX)),std::trunc(float(e.deltaY))};return;
    }
    if(self.renderer->physicsPreview) {
        if(self.renderer->jeepWorld&&self.renderer->gameMod&&!self.renderer->infantryEncounter)self.renderer->hardwareInputs=true;
        self.renderer->pendingControls.mouseX+=float(e.deltaX);
        self.renderer->pendingControls.mouseY+=float(e.deltaY);
    }else if(self.renderer->walking) {
        self.renderer->yaw+=float(e.deltaX)*0.006f;
        self.renderer->pitch=std::clamp(self.renderer->pitch-float(e.deltaY)*0.006f,-1.4f,1.4f);
    }
}
- (void)mouseDragged:(NSEvent*)e {
    if(replayReturn){[self dragReplayCamera:e];return;}
    if(frontMenu){[self dragFront:[self menuPoint:[self convertPoint:e.locationInWindow fromView:nil]]];return;}
    if(self.renderer->infantryEncounter){if([self isFirstPerson])[self mouseMoved:e];return;}
    if(self.renderer->spawnMenu.visible||self.renderer->royalePack){[self mouseMoved:e];return;}
    if([self isFirstPerson]){[self mouseMoved:e];return;}
}
- (void)mouseUp:(NSEvent*)e {
    if(replayReturn){return;}
    if(frontMenu){frontSlider.reset();frontListDrag.reset();[self saveFrontSettings];return;}
    if(self.renderer->remoteWorld){[self recordDeviceInput:("IDButton_"+std::to_string(e.buttonNumber)) down:NO];return;}
    if(self.renderer->jeepWorld&&self.renderer->gameMod&&!self.renderer->infantryEncounter){
        [self boundInput:("IDButton_"+std::to_string(e.buttonNumber)) down:NO];return;
    }
    if(e.buttonNumber==0)self.renderer->primaryMouseHeld=false;else if(e.buttonNumber==1)self.renderer->alternateMouseHeld=false;
}
- (void)rightMouseUp:(NSEvent*)e {[self mouseUp:e];}
- (void)otherMouseDown:(NSEvent*)e {[self mouseDown:e];}
- (void)otherMouseUp:(NSEvent*)e {[self mouseUp:e];}
- (void)rightMouseDown:(NSEvent*)e {[self mouseDown:e];}
- (void)rightMouseDragged:(NSEvent*)e {[self mouseDragged:e];}
- (void)otherMouseDragged:(NSEvent*)e {if(self.renderer->mouseCaptured)[self mouseMoved:e];}
- (void)scrollWheel:(NSEvent*)e {
    if(replayReturn){if(self.renderer->demoTarget!="free")self.renderer->demoOrbit.zoom(e.scrollingDeltaY);return;}
    if(self.renderer->radioWheel.open)return;
    if(frontMenu){if(e.scrollingDeltaY!=0){
        const auto point=[self menuPoint:[self convertPoint:e.locationInWindow fromView:nil]];
        for(const auto& w:frontLayout.widgets)if(w.kind==bf::RetailFrontWidget::Kind::List&&
            bf::SpawnMenuButton{{},w.rectangle}.contains(point.x,point.y)){
            [self scrollFrontList:w.binding rows:e.scrollingDeltaY>0?-1:1];return;}
        [self scrollFront:e.scrollingDeltaY>0?-1:1];}return;}
    if(self.renderer->ingameChat.active())return;
    if([self.renderer showingRemoteResults]&&!self.renderer->remoteResultsScoreboard)return;
    if(self.renderer->scoreboardHeld||self.renderer->remoteResultsScoreboard){
        const auto delta=e.scrollingDeltaY;if(!delta)return;
        const int rows=delta>0?-1:1;
        if(self.renderer->mouseCaptured){
            self.renderer->scoreboardOffset[1]+=rows;self.renderer->scoreboardOffset[2]+=rows;
        }else{
            const auto point=[self menuPoint:[self convertPoint:e.locationInWindow fromView:nil]];
            self.renderer->scoreboardOffset[point.x<400?1:2]+=rows;
        }
        [self.renderer scoreboardFrame];return;
    }
    if(self.renderer->infantryEncounter||self.renderer->spawnMenu.visible)return;
    if(self.renderer->remoteWorld&&self.renderer->mouseCaptured){
        auto delta=e.scrollingDeltaY;if(e.isDirectionInvertedFromDevice)delta=-delta;
        if(delta){const std::string token=delta>0?"IDAxis_2+":"IDAxis_2-";
            [self recordDeviceInput:token down:YES];[self recordDeviceInput:token down:NO];}
        return;
    }
    if(self.renderer->mouseCaptured&&self.renderer->jeepWorld&&
       self.renderer->physicsPreview&&!self.renderer->physicsPreview->dead()) {
        // Original Mac wheel events retain only their physical sign (0xeae4).
        // Cocoa natural scrolling is a platform preference, not the game's
        // authored NextItem/PrevItem axis direction.
        float delta=float(e.scrollingDeltaY);if(e.isDirectionInvertedFromDevice)delta=-delta;
        if(delta!=0){
            if(self.renderer->gameMod){const std::string wheel=delta>0?"IDAxis_2+":"IDAxis_2-";
                [self boundInput:wheel down:YES];[self boundInput:wheel down:NO];}
            else self.renderer->pendingItemScroll+=delta>0?1:-1;
        }
        return;
    }
}
- (BOOL)handleVehicleMusicKey:(NSEvent*)event {
    if(vehicleMusicKeys.count(event.keyCode))return YES;
    auto* r=self.renderer;
    if(!r->modExtensions||(r->modExtensions->vehiclePlaylist().empty()&&!r->modHudImages.count("TapeFace"))||r->radioWheel.open)return NO;
    auto& player=r->vehicleMusic;
    if(!player.visible()&&(event.keyCode!=29||
       (event.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption))))return NO;
    [r updateVehicleMusicOwner];
    if(!player.available())return NO;
    const auto token=bf::frontMacKey(event.keyCode);
    // A selector-owned key must also leave the held/pending simulation inputs.
    // The player may already be holding it when opening the list or changing focus.
    r->devicePresses.erase(token);
    r->deviceHeld.erase(token);
    if(heldBindings.erase(token))[self updateBoundHolds];
    vehicleMusicKeys.insert(event.keyCode);
    if(event.isARepeat)return YES;
    using G=bf::demo::Gesture;
    auto record=[&](G gesture,int value=0){if(r->demoWriter)r->demoFrame.actions.push_back({gesture,0,0,value});};
    if(event.keyCode==29){player.toggle();record(G::MusicToggle);} // The BFV Common control map binds the top-row zero.
    else if(event.keyCode==53){player.close();record(G::MusicClose);}
    else if(event.keyCode==51){player.stop();record(G::MusicStop);}
    else{
        NSString* letter=event.charactersIgnoringModifiers.uppercaseString;
        unichar c=letter.length==1?[letter characterAtIndex:0]:0;
        // An input method or a held flight modifier may deliver a non-letter.
        // Use the same physical letter as the control bindings in that case.
        if(c<'A'||c>'Z'){
            if(token.size()!=7||token.compare(0,6,"IDKey_")!=0||token[6]<'A'||token[6]>'Z')return YES;
            c=token[6];
        }
        const size_t index=c-'A';
        const auto& tracks=r->modExtensions->vehiclePlaylist();
        if(index<tracks.size()){
            player.setGain([self musicPlayer].configuredMusicVolume());
            if(player.play(index,tracks))record(G::MusicTrack,int(index));else self.window.subtitle=@"Could not play the selected vehicle radio track.";
        }
    }
    return YES;
}
- (void)keyUp:(NSEvent*)e {
    if(replayReturn){self.renderer->demoFreeKeys.erase(e.keyCode);return;}
    if(!frontMenu&&self.renderer->eagleHud&&(e.keyCode==48||e.keyCode==12)){if(e.keyCode==48)self.renderer->eagleMapHeld=false;return;}
    if(!frontMenu&&[self handlePhotoKey:e down:NO])return;
    if(nightKeyToken==e.keyCode+1){nightKeyToken=0;return;}
    if(monitorKeyToken==e.keyCode+1){monitorKeyToken=0;return;}
    if(vehicleMusicKeys.erase(e.keyCode))return;
    if(!frontMenu&&radioActivationKey&&e.keyCode+1==radioActivationKey){
        radioActivationKey=0;self.renderer->radioWheel.open=false;return;
    }
    if(!frontMenu&&self.renderer->remoteWorld){[self recordDeviceInput:bf::frontMacKey(e.keyCode) down:NO];return;}
    if(!frontMenu&&self.renderer->jeepWorld&&self.renderer->gameMod&&!self.renderer->infantryEncounter){
        [self boundInput:bf::frontMacKey(e.keyCode) down:NO];return;
    }
    if(e.keyCode==48)self.renderer->scoreboardHeld=false;self.renderer->keys.erase(e.keyCode);self.renderer->radioKeys.erase(e.keyCode);
}
- (void)flagsChanged:(NSEvent*)e {
    if(replayReturn){self.renderer->demoFreeBoost=(e.modifierFlags&NSEventModifierFlagShift)!=0;return;}
    if(frontMenu){
        if(frontPage==bf::RetailFrontPage::Controls&&frontNumbers["Options/Controls/WaitForKey"]!=0&&
           eventModifierDown(e))[self frontKey:e];
        return;
    }
    if(self.renderer->ingameChat.active()||!self.renderer->mouseCaptured)return;
    if(self.renderer->remoteWorld){[self recordDeviceInput:bf::frontMacKey(e.keyCode) down:eventModifierDown(e)];return;}
    if(self.renderer->jeepWorld&&self.renderer->gameMod&&!self.renderer->infantryEncounter){
        const auto token=bf::frontMacKey(e.keyCode);if(token.empty())return;
        [self boundInput:token down:eventModifierDown(e)];return;
    }
    if(e.modifierFlags&NSEventModifierFlagShift)self.renderer->keys.insert(56);else self.renderer->keys.erase(56);
    if(e.modifierFlags&NSEventModifierFlagControl)self.renderer->keys.insert(59);else self.renderer->keys.erase(59);
}
- (void)keyDown:(NSEvent*)e {
    if(replayReturn){
        if(e.keyCode==53)[self closeMatchReplay:nil];
        else if(e.keyCode==123&&(e.modifierFlags&NSEventModifierFlagCommand)){
            if(!e.isARepeat)[self chooseRewindDistance:nil];
        }else if(e.keyCode==123||e.keyCode==124){
            if(!e.isARepeat)[self stepReplaySpeed:e.keyCode==123?-1:1];
        }
        else if([e.charactersIgnoringModifiers.lowercaseString isEqualToString:@"h"]&&!(e.modifierFlags&NSEventModifierFlagCommand)){
            if(!e.isARepeat)[self toggleReplayControls:nil];
        }
        else if(e.keyCode==49){if(!e.isARepeat)[self pauseMatchReplay:nil];}
        else if((e.keyCode>=18&&e.keyCode<=20)||(e.keyCode>=83&&e.keyCode<=85)){
            if(!e.isARepeat)[self selectReplayCameraKey:e.keyCode];
        }
        else self.renderer->demoFreeKeys.insert(e.keyCode);
        return;
    }
#if TARGET_OS_IPHONE
    if(frontMenu&&e.keyCode==31&&(e.modifierFlags&NSEventModifierFlagCommand)){[self openMatchReplay:nil];return;} // Command-O: match replays
#endif
    if(frontMenu){[self frontKey:e];return;}
    if([self handlePhotoKey:e down:YES])return; // photo mode (0.18.0)
    if([self.renderer showingRemoteResults]){
        if(!e.isARepeat)[self recordDeviceInput:bf::frontMacKey(e.keyCode) down:YES];
        return;
    }
    if(self.renderer->provingGround&&!self.renderer->demoReader&&!self.renderer->remoteWorld){
        auto* r=self.renderer;auto& guide=*r->provingGround;
        if(!r->mouseCaptured||r->spawnMenu.visible||r->ingameChat.active()||r->radioWheel.open||
           !r->jeepWorld||!r->physicsPreview||!r->jeepWorld->playerState().alive||r->physicsPreview->seated())
            guide.searching=false;
        else if(!(e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption))){
            bool visit=false;
            if(guide.searching){
                if(e.keyCode==53){guide.searching=false;return;}
                if(e.keyCode==36||e.keyCode==76){
                    if(auto i=guide.match()){guide.selected=*i;guide.searching=false;visit=true;}
                }else if(e.keyCode==51){if(!guide.query.empty())guide.query.pop_back();}
                else if(e.characters.length==1&&guide.query.size()<48){
                    const auto c=[e.characters characterAtIndex:0];
                    if(c>=32&&c<=126)guide.query.push_back(char(c));
                }
                if(!visit)return;
            }else if(e.keyCode==44){guide.query.clear();guide.searching=true;return;}
            else if(e.keyCode==30||e.keyCode==33){
                guide.step(e.keyCode==30,e.modifierFlags&NSEventModifierFlagShift);visit=true;
            }
            if(visit){
                [r visitRangeSelection];
                return;
            }
        }
    }
    if(self.renderer->radioWheel.open&&e.keyCode==53){self.renderer->radioWheel.open=false;return;}
    if(self.renderer->royale&&!self.renderer->ingameChat.active()&&!(e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption))){
        // Tab, I and the pickup key G: the inventory. Escape closes it, and no other key reaches the game meanwhile.
        auto* r=self.renderer;const bool key=e.keyCode==48||e.keyCode==34||e.keyCode==5;
        if(r->royalePack){if(!e.isARepeat&&(key||e.keyCode==53))[r showRoyalePack:false];return;}
        else if(key&&[r mayOpenRoyalePack]){if(!e.isARepeat)[r showRoyalePack:true];return;}
    }
    if(!self.renderer->ingameChat.active()&&[self handleConsoleKey:e])return; // ~: the console, which then takes every key
    if(!self.renderer->ingameChat.active()&&[self handleVehicleMusicKey:e])return;
    if([self handleChatKey:e]){self.renderer->radioWheel.open=false;return;}
    if(nightKeyToken==e.keyCode+1)return;
    if(!self.renderer->ingameChat.active()&&!self.renderer->radioWheel.open&&[e.charactersIgnoringModifiers.lowercaseString isEqualToString:@"t"]&&
       !self.renderer->spawnMenu.visible&&!(e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption))&&
       (!e.isARepeat&&[self.renderer nightTap:CACurrentMediaTime()])){
        if(self.renderer->demoWriter)self.renderer->demoFrame.actions.push_back({bf::demo::Gesture::NightToggle});
        nightKeyToken=e.keyCode+1;return;
    }
    if(!self.renderer->ingameChat.active()&&[e.charactersIgnoringModifiers.lowercaseString isEqualToString:@"f"]&&
       playKeys.pressed([self playingKeyContext],bf::frontMacKey(e.keyCode)).empty()&& // the player's own use of F comes first
       !(e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption|NSEventModifierFlagShift))){
        if(!e.isARepeat){auto& monitor=self.renderer->frameMonitor;monitor=monitor?nullptr:std::make_shared<bf::FrameMonitor>();}
        monitorKeyToken=e.keyCode+1;return;
    }
    if(self.renderer->walker&&self.renderer->walker->occupied&&e.keyCode==8&&
       !self.renderer->ingameChat.active()&&!self.renderer->spawnMenu.visible&&
       !(e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagOption|NSEventModifierFlagControl))){
        if(!e.isARepeat)self.renderer->walker->inside=!self.renderer->walker->inside;
        return;
    }
    if(self.renderer->eagleHud&&!self.renderer->ingameChat.active()&&
       !(e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagOption|NSEventModifierFlagControl))){
        if(self.renderer->jeepWorld&&!self.renderer->jeepWorld->driving()&&self.renderer->physicsPreview&&
           !self.renderer->physicsPreview->dead()&&!self.renderer->spawnMenu.visible&&
           (e.keyCode==8||e.keyCode==101||e.keyCode==109||e.keyCode==103)){
            if(!e.isARepeat){
                auto& mode=self.renderer->eagleFootCamera;
                mode=e.keyCode==8?(mode+1)%3:e.keyCode==101?0:e.keyCode==109?1:2;
                self.renderer->physicsPreview->setFirstPersonAnimation(mode==0);
            }
            return;
        }
        if(e.keyCode==48){self.renderer->eagleMapHeld=!self.renderer->spawnMenu.visible;return;}
        if(e.keyCode==12){
            if(!e.isARepeat)[self.renderer useCarriedVehicleSupply:YES];
            return;
        }
    }
    if((e.keyCode==36||e.keyCode==76)&&self.renderer->collectibles&&
       self.renderer->collectibles->selectedSupply()&&!self.renderer->spawnMenu.visible&&self.renderer->jeepWorld&&
       self.renderer->jeepWorld->playerState().alive&&!self.renderer->jeepWorld->driving()&&!self.renderer->ingameChat.active()&&
       !(e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagOption|NSEventModifierFlagControl))){
        if(!e.isARepeat)[self.renderer useCarriedVehicleSupply:e.keyCode==12];
        return;
    }
    if(self.renderer->radioWheel.enabled&&e.keyCode==[self radioWheelKeyCode]&&
       !(e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption))&&
       [self.renderer canUseRadioWheel]){
        if(!e.isARepeat&&!radioActivationKey){
            radioActivationKey=e.keyCode+1;
            [self releaseRadioMouseInputs];self.renderer->radioWheel.begin();
            self.renderer->radioWheel.spot=[self.renderer spottedRadioCall];
        }
        return;
    }
    if(self.renderer->remoteWorld){
        if(e.keyCode==53){[self showFrontMenu:nil];return;}
        if(!e.isARepeat){
            auto token=bf::frontMacKey(e.keyCode);
            for(const auto& slot:playKeys.pressed("Common",token))
                if(slot.action=="c_giingamemenu"){[self.renderer menuEnter];return;}
            [self recordDeviceInput:token down:YES];
        }
        return;
    }
    if(self.renderer->jeepWorld&&self.renderer->gameMod&&!self.renderer->infantryEncounter){
        if(e.keyCode==53){[self showFrontMenu:nil];return;}
        if(e.isARepeat)return;
        auto token=bf::frontMacKey(e.keyCode);
        for(const auto& slot:playKeys.pressed("Common",token)){
            if(slot.action=="c_giingamemenu"){[self.renderer menuEnter];return;}
            if(slot.action=="c_gitogglepause"){[self.renderer togglePause];return;} // P; local rounds only
        }
        if(e.keyCode==38&&!self.renderer->rosterMode&&playKeys.pressed([self playingKeyContext],token).empty()){
            [self.renderer visitJeep];[self requestMouseCapture];return;
        }
        [self boundInput:token down:YES];return;
    }
    if(e.keyCode==48&&self.renderer->jeepWorld&&!self.renderer->infantryEncounter){
        auto* game=self.renderer->jeepWorld->conquestState();
        self.renderer->scoreboardHeld=game&&game->playing();return;
    }
    if(self.renderer->infantryEncounter) {
        if(e.isARepeat)return;
        if(self.renderer->infantryEncounter->humanControlled()){
            if(e.keyCode==53){[self leaveInfantry:nil];return;}
            if(e.keyCode==36){if(self.renderer->infantryEncounter->objectiveGame())[self playObjective:nil];else [self playInfantry:nil];return;}
            if(self.renderer->objectiveMapProfile){
                if(e.keyCode==46){self.renderer->objectiveMap.toggleFullscreen();return;}
                if(e.keyCode==45){self.renderer->objectiveMap.toggleZoom();return;}
            }
            if(!self.renderer->mouseCaptured||![self isFirstPerson])return;
            switch(e.keyCode){
                case 13: case 0: case 1: case 2:self.renderer->keys.insert(e.keyCode);break;
                case 15:self.renderer->pendingReload=true;break;
                case 49:self.renderer->pendingControls.jump=true;break;
                case 6:self.renderer->pendingControls.prone=true;break;
            }
            return;
        }
        if(e.keyCode==49)self.renderer->encounterPaused=!self.renderer->encounterPaused;
        else if(e.keyCode==53)[self leaveInfantry:nil];
        else if(e.keyCode==15)[self watchInfantry:nil];
        else if(e.keyCode==8)self.renderer->encounterCameraActor=1-self.renderer->encounterCameraActor;
        return;
    }
    if(e.keyCode==53){[self showFrontMenu:nil];return;}
    NSString* key=e.charactersIgnoringModifiers.lowercaseString;
    if(e.keyCode==36&&self.renderer->jeepWorld&&!e.isARepeat){[self.renderer menuEnter];return;}
    if(self.renderer->jeepWorld) {
        const unsigned short radioCodes[]={122,120,99,118,96,97,98,100};
        for(auto code:radioCodes)if(e.keyCode==code){self.renderer->radioKeys.insert(code);return;}
    }
    if(self.renderer->spawnMenu.visible)return;
    // Infantry binds1..6 to the same menu inputs that vehicles use for seats.
    // Key9 remains the on-foot parachute action below.
    if(self.renderer->jeepWorld&&self.renderer->physicsPreview&&!self.renderer->physicsPreview->dead()) {
        const unsigned short numberCodes[]={18,19,20,21,23,22,26,28,25};
        const unsigned count=self.renderer->jeepWorld->driving()?9:6;
        for(unsigned i=0;i<count;++i)if(e.keyCode==numberCodes[i]) {
            if(e.isARepeat)return;
            // Lowest flagged original menu-selection slot wins in one sample.
            auto& request=self.renderer->pendingSeat;
            request=request?std::min(request,int(i+1)):int(i+1);return;
        }
        if(e.keyCode==15){if(!e.isARepeat)self.renderer->pendingReload=true;return;}
    }
    // Installed Air/Common camera controls. F1-F4 remain radio bindings.
    if(!e.isARepeat&&self.renderer->jeepWorld&&self.renderer->jeepWorld->driving()) {
        std::optional<bf::VehicleCameraCommand> command;
        if(e.keyCode==101)command=bf::VehicleCameraCommand::Cockpit;
        else if(e.keyCode==109)command=bf::VehicleCameraCommand::Chase;
        else if(e.keyCode==103)command=bf::VehicleCameraCommand::Front;
        else if(e.keyCode==111)command=bf::VehicleCameraCommand::Flyby;
        else if([key isEqualToString:@"c"])command=bf::VehicleCameraCommand::Cycle;
        if(command){[self.renderer changeVehicleCamera:*command];return;}
    }
    if(e.keyCode==25&&!e.isARepeat&&self.renderer->mouseCaptured&&self.renderer->physicsPreview) {
        self.renderer->pendingControls.parachute=true;return;
    }
    if([key isEqualToString:@"m"]&&!e.isARepeat&&self.renderer->jeepWorld){self.renderer->gameplayMap.toggleFullscreen();return;}
    if([key isEqualToString:@"n"]&&!e.isARepeat&&self.renderer->jeepWorld){self.renderer->gameplayMap.toggleZoom();return;}
    // Retired prototype shortcuts must not reset or replace a live session.
    // Deterministic CLI fixtures retain their explicit inspection modes.
    if(e.keyCode==48||[key isEqualToString:@"v"]||[key isEqualToString:@"p"])return;
    if (self.renderer->mouseCaptured && self.renderer->jeepWorld&&self.renderer->jeepWorld->occupiedControlMap()==bf::VehicleControlMap::Air&&(e.keyCode==49||e.keyCode==82))self.renderer->keys.insert(e.keyCode);
    else if (self.renderer->mouseCaptured && (e.keyCode==13||e.keyCode==0||e.keyCode==1||e.keyCode==2||e.keyCode==5||e.keyCode==14||e.keyCode==123||e.keyCode==124||e.keyCode==125||e.keyCode==126))self.renderer->keys.insert(e.keyCode);
    else if ([key isEqualToString:@"j"]&&!e.isARepeat&&!self.renderer->rosterMode) {[self.renderer visitJeep];[self requestMouseCapture];}
    else if(self.renderer->mouseCaptured&&self.renderer->physicsPreview&&e.keyCode==49){if(!e.isARepeat)self.renderer->pendingControls.jump=true;}
    else if(self.renderer->mouseCaptured&&self.renderer->physicsPreview&&[key isEqualToString:@"z"]){if(!e.isARepeat)self.renderer->pendingControls.prone=true;}
#if !TARGET_OS_IPHONE
    else [super keyDown:e];
#endif
    if(![self isFirstPerson])[self releaseMouseCapture];
}
@end

#if !TARGET_OS_IPHONE // audits, AppDelegate and main()
#include "../tools/viewer_weapon_input_audit.inc"
#include "../tools/viewer_playable_infantry_audit.inc"
#include "../tools/viewer_damage126_audit.inc"
#include "../tools/viewer_submarine126_audit.inc"
#include "../tools/viewer_chat126_audit.inc"
#include "../tools/viewer_hosted_human_audit.inc"
#include "../tools/viewer_hosted_tank_audit.inc"
#include "../tools/viewer_hosted_pilot_audit.inc"
#include "../tools/viewer_hosted_air_hit_audit.inc"
#include "../tools/viewer_hosted_damage_audit.inc"
#include "../tools/viewer_hosted_antitank_audit.inc"
#include "../tools/viewer_hosted_grenade_audit.inc"
#include "../tools/viewer_hosted_ship_respawn_audit.inc"
#include "../tools/viewer_hosted_takeover_audit.inc"
#include "../tools/viewer_hosted_ship_yield_audit.inc"
#include "../tools/viewer_hosted_mounted_target_audit.inc"
#include "../tools/viewer_loading_text_audit.inc"
#include "../tools/viewer_hosted_round_audit.inc"
#include "../tools/viewer_hand_effects_audit.inc"
#include "../tools/viewer_hand_grenade_audit.inc"
#include "../tools/viewer_explosive_ground_audit.inc"
#include "../tools/viewer_frame_timing_audit.inc"
#include "../tools/viewer_naval_audit.inc"
#include "../tools/viewer_soldier_feedback_audit.inc"
#include "../tools/viewer_soldier_ik_audit.inc"
#include "../tools/viewer_view_fidelity_audit.inc"
#include "../tools/viewer_radio_audit.inc"
#include "../tools/viewer_team_audit.inc"
#include "../tools/viewer_aa_reload_audit.inc"
#include "../tools/viewer_round_artillery_audit.inc"
#include "../tools/viewer_projectile_effects122_audit.inc"
#include "../tools/viewer_cluster134_audit.inc"
#include "../tools/viewer_aircraft_wreck234_audit.inc"
#include "../tools/viewer_aircraft_glass123_audit.inc"
#include "../tools/viewer_conquest_hud_audit.inc"
#include "../tools/viewer_sandbag_audit.inc"
#include "../tools/viewer_menu_readability_audit.inc"
#include "../tools/viewer_projection_audit.inc"
#include "../tools/viewer_depth_audit.inc"

@interface AppDelegate : NSObject<NSApplicationDelegate,NSWindowDelegate>
@property(nonatomic,strong) NSWindow* window;
@property(nonatomic,copy) NSString* gameData;
@property(nonatomic,strong) NSTask* modTask;
@property(nonatomic,strong) NSTask* updateTask;
@end
@implementation AppDelegate
- (void)importGames:(id)sender {
    (void)sender;
    if(!self.modTask.running) self.modTask=startSetupTask(@[@"games",self.gameData]);
}
- (void)installMods:(id)sender {
    (void)sender;
    if(!self.modTask.running) self.modTask=startSetupTask(@[@"mods",self.gameData]);
}
- (void)checkUpdates:(id)sender {
    if(self.updateTask.running)return;
    self.updateTask=startSetupTask(@[@"updates",NSBundle.mainBundle.bundlePath,
        [@(NSProcessInfo.processInfo.processIdentifier) stringValue],sender?@"manual":@"auto"]);
}
- (void)windowDidResignKey:(NSNotification*)notification {
    (void)notification;TerrainView* view=(TerrainView*)self.window.contentView;[view setGameFocused:NO];
}
- (void)windowDidBecomeKey:(NSNotification*)notification {
    (void)notification;TerrainView* view=(TerrainView*)self.window.contentView;[view setGameFocused:YES];
}
- (void)applicationDidBecomeActive:(NSNotification*)notification {
    (void)notification;TerrainView* view=(TerrainView*)self.window.contentView;
    [view setGameFocused:self.window.isKeyWindow];
}
- (void)applicationWillResignActive:(NSNotification*)notification {
    (void)notification;TerrainView* view=(TerrainView*)self.window.contentView;[view setGameFocused:NO];
}
- (void)windowDidResize:(NSNotification*)notification { (void)notification;[(TerrainView*)self.window.contentView recenterCapturedMouse]; }
- (void)windowDidMove:(NSNotification*)notification { (void)notification;[(TerrainView*)self.window.contentView recenterCapturedMouse]; }
- (void)windowDidChangeScreen:(NSNotification*)notification { (void)notification;[(TerrainView*)self.window.contentView recenterCapturedMouse]; }
- (void)windowWillMiniaturize:(NSNotification*)notification { (void)notification;[(TerrainView*)self.window.contentView setGameFocused:NO]; }
- (void)windowWillEnterFullScreen:(NSNotification*)notification { (void)notification;[(TerrainView*)self.window.contentView releaseMouseCapture]; }
- (void)windowWillExitFullScreen:(NSNotification*)notification { (void)notification;[(TerrainView*)self.window.contentView releaseMouseCapture]; }
- (void)windowWillClose:(NSNotification*)notification { (void)notification;[(TerrainView*)self.window.contentView stopHostedTimer];[(TerrainView*)self.window.contentView releaseMouseCapture]; }
- (void)applicationWillTerminate:(NSNotification*)notification { (void)notification;[(TerrainView*)self.window.contentView releaseMouseCapture]; }
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender { (void)sender; return YES; }
@end

int main(int argc,char** argv) {
    @autoreleasepool {
        clientSystemClock.resetExactTime();
        if(argc==2&&std::string(argv[1])=="--store-cd-keys")return bf::importGameKeysFromStdin();
        if(argc==2&&std::string(argv[1])=="--check-saved-cd-keys")return bf::checkSavedGameKeys();
        try {
            if(argc==4&&std::string(argv[1])=="--read-archive-member"){
                bf::Archive source(argv[2]);const auto data=source.read(argv[3]);
                std::cout.write(reinterpret_cast<const char*>(data.data()),std::streamsize(data.size()));
                return std::cout?0:1;
            }
            if(argc==3&&std::string(argv[1])=="--verify-install-data"){
                const std::filesystem::path data=argv[2];
                const auto level=bf::gameModFile(data,"Mods/BF1942/Archives/bf1942/levels/Wake.rfa");
                bf::demand(!level.empty(),"Installed game is missing Wake");
                bf::initializeRetailValuesForLevel(level);
                bf::Vfs resources;
                bf::GameModCatalog::discover(data).activate("BF1942").mountShared(resources);
                bf::Archive map(level);
                std::cout<<"Verified original gameplay tables, shared archives and Wake.\n";
                return 0;
            }
            std::filesystem::path setupData;
            if(argc==1 && hasSetupHelper() && !std::getenv("OPENBF42_DATA_DIR")){
                std::vector<std::filesystem::path> candidates;
                try { candidates.push_back(bf::clientDataDirectory(NSBundle.mainBundle.executablePath.fileSystemRepresentation)); }
                catch(const std::exception&) { /* First launch without adjacent data. */ }
                candidates.emplace_back(managedGameData().fileSystemRepresentation);
                for(const auto& candidate:candidates){
                    try{
                        auto level=bf::gameModFile(candidate,"Mods/BF1942/Archives/bf1942/levels/Wake.rfa");
                        if(level.empty())continue;
                        bf::initializeRetailValuesForLevel(level);
                        setupData=candidate;
                        break;
                    }catch(const std::exception& e){std::clog<<e.what()<<'\n';}
                }
                if(setupData.empty()){
                    NSTask* setup=startSetupTask(@[@"setup",managedGameData().path,NSBundle.mainBundle.executablePath]);
                    if(!setup)return 1;
                    [setup waitUntilExit];
                    if(setup.terminationStatus!=0)return setup.terminationStatus==2?0:1;
                    setupData=managedGameData().fileSystemRepresentation;
                    const auto level=bf::gameModFile(setupData,"Mods/BF1942/Archives/bf1942/levels/Wake.rfa");
                    bf::demand(!level.empty(),"The installer closed before it finished copying Battlefield 1942. Reopen OpenBF42 to resume setup.");
                    bf::initializeRetailValuesForLevel(level);
                }
            }
            auto defaultLevel=[&setupData] {
                uint32_t size=0;_NSGetExecutablePath(nullptr,&size);
                std::vector<char> executable(size);
                bf::demand(_NSGetExecutablePath(executable.data(),&size)==0,"Cannot locate the native client executable");
                const char* configured=std::getenv("OPENBF42_DATA_DIR");
                const auto data=setupData.empty()?bf::clientDataDirectory(executable.data(),configured?configured:"",managedGameData().fileSystemRepresentation):setupData;
                const auto level=bf::gameModFile(data,"Mods/BF1942/Archives/bf1942/levels/Wake.rfa");
                bf::demand(!level.empty(),("Base game startup map missing from "+data.string()).c_str());
                std::cout<<"Game data: "<<data.string()<<std::endl;
                return level.string();
            };
            const std::string launchOption=(argc==2||argc==3)?argv[argc-1]:"";
            const bool rosterStart=launchOption=="--play-wake-round";
            const bool objectiveStart=launchOption=="--play-wake-objective";
            const bool playEncounter=objectiveStart||launchOption=="--play-infantry";
            const bool encounterStart=playEncounter||launchOption=="--infantry-encounter";
            const bool localFrontAudit=argc==3&&std::string(argv[1])=="--front-menu-check";
            const bool sessionCheck=argc==4&&std::string(argv[1])=="--check-infantry-session";
            std::string path=argc>1&&!localFrontAudit&&!sessionCheck&&!(argc==2&&(encounterStart||rosterStart))?argv[1]:defaultLevel();
            bf::initializeRetailValuesForLevel(path);
            const bool frontAudit=localFrontAudit||(argc==4&&std::string(argv[2])=="--front-menu-check");
            NSString* auditDomain=nil;
            if(frontAudit||sessionCheck){
                NSDictionary* selectedSettings=sessionCheck?clientPreferences.dictionaryRepresentation:nil;
                auditDomain=[@"org.openbf42.client-audit." stringByAppendingString:NSUUID.UUID.UUIDString];
                clientPreferences=[[NSUserDefaults alloc] initWithSuiteName:auditDomain];
                if(selectedSettings)[clientPreferences registerDefaults:selectedSettings];
                const char* seed=std::getenv("OPENBF42_AUDIT_SPAWN_SEED");
                hostedSpawnRandomState=seed?uint32_t(std::stoul(seed)):1;
            }
            const auto loadStarted=std::chrono::steady_clock::now();
            const bool menuStartup=argc==1||frontAudit||sessionCheck;
            bf::Vfs assets;bf::Terrain terrain;std::optional<bf::GameModActivation> menuGame;
            if(menuStartup){
                const auto mod=std::filesystem::path(path).parent_path().parent_path().parent_path().parent_path();
                menuGame=bf::GameModCatalog::discover(mod.parent_path().parent_path()).activate(mod.filename().string());
                menuGame->mountShared(assets);
            }else{assets.mountLevel(path);terrain=bf::Terrain::load(assets,std::filesystem::path(path).stem().string());}
            const bool mapAudit=argc==4&&std::string(argv[2])=="--hosted-map-check";
            const bool b17Audit=argc==4&&std::string(argv[2])=="--hosted-b17-bomb-check";
            const bool carAudit=argc==4&&std::string(argv[2])=="--hosted-car-check";
            const bool respawnAudit=argc==4&&std::string(argv[2])=="--vehicle-audio-respawn-check";
            Renderer* renderer=menuStartup?[[Renderer alloc] initForMenu:assets level:std::filesystem::path(path) game:*menuGame]:
                loadMapRenderer(terrain,assets,path,rosterStart||mapAudit||b17Audit||carAudit,respawnAudit);
            if(menuStartup)std::clog<<"Menu resources ready in "<<std::chrono::duration<double>(std::chrono::steady_clock::now()-loadStarted).count()
                <<"s; no terrain, vehicle, soldier or world audio loaded\n";
            if(argc==4&&std::string(argv[2])=="--loading-text-check"){
                auditLoadingText(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(b17Audit){[renderer startDeployment];auditHostedB17Bombing(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;}
            if(argc==4&&std::string(argv[2])=="--damage-hud-audit"){
                auditDamageHud(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--submarine-hud-audit"){
                auditSubmarineHud126(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--chat-hud-audit"){
                [NSApplication sharedApplication];
                auto view=[[TerrainView alloc] initWithFrame:NSMakeRect(0,0,960,640) device:renderer->device];
                view.colorPixelFormat=MTLPixelFormatRGBA8Unorm;view.depthStencilPixelFormat=MTLPixelFormatDepth32Float;
                auto window=[[NSWindow alloc] initWithContentRect:view.bounds styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
                window.contentView=view;view.paused=YES;view.renderer=renderer;view.delegate=renderer;
                window.releasedWhenClosed=NO; // ARC owns this fixture window through pool teardown.
                [window orderBack:nil];auditIngameChat126(view,[NSString stringWithUTF8String:argv[3]]);[window close];return 0;
            }
            if(carAudit){[renderer startDeployment];auditHostedCar(renderer);return 0;}
            if(mapAudit){
                [renderer startDeployment];
                NSString* screenshot=std::filesystem::path(argv[3]).extension()==".png"?[NSString stringWithUTF8String:argv[3]]:nil;
                auditHostedMap(renderer,screenshot);return 0;
            }
            if(respawnAudit){auditAircraftRespawn(renderer,bf::canonical(argv[3]));return 0;}
            if(frontAudit||sessionCheck){
                [NSApplication sharedApplication];
                auto view=[[TerrainView alloc] initWithFrame:NSMakeRect(0,0,960,640) device:renderer->device];
                view.colorPixelFormat=MTLPixelFormatRGBA8Unorm;view.depthStencilPixelFormat=MTLPixelFormatDepth32Float;
                auto window=[[NSWindow alloc] initWithContentRect:view.bounds styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
                window.contentView=view;view.paused=YES;view.renderer=renderer;view.delegate=renderer;
                [view bindDeploymentControls];[window orderBack:nil];
                if(sessionCheck){
                    window.releasedWhenClosed=NO;
                    char* end=nullptr;const long port=std::strtol(argv[3],&end,10);
                    bf::demand(argv[2][0]&&end!=argv[3]&&!*end&&port>0&&port<=65535,"Expected hostname and game port");
                    const bf::net::Endpoint target{argv[2],uint16_t(port)};
                    @try{[view checkInfantrySession:target];}
                    @finally{[clientPreferences removePersistentDomainForName:auditDomain];}
                    [window close];return 0;
                }
                @try{[view auditFrontMenu:[NSString stringWithUTF8String:argv[argc-1]]];}
                @finally{[clientPreferences removePersistentDomainForName:auditDomain];}
                return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--wake-round-check"||std::string(argv[2])=="--wake-round-join-check"||std::string(argv[2])=="--wake-round-human-check"||std::string(argv[2])=="--wake-round-life-check"||std::string(argv[2])=="--wake-round-tank-fire-check"||std::string(argv[2])=="--wake-round-aa-fire-check"||std::string(argv[2])=="--wake-round-pilot-check"||std::string(argv[2])=="--wake-round-air-hit-check"||std::string(argv[2])=="--wake-round-damage-check"||std::string(argv[2])=="--wake-round-antitank-check"||std::string(argv[2])=="--wake-round-ship-yield-check"||std::string(argv[2])=="--wake-round-mounted-target-check"||std::string(argv[2])=="--wake-round-takeover-check"||std::string(argv[2])=="--wake-round-grenade-check"||std::string(argv[2])=="--wake-round-tank-check"||std::string(argv[2])=="--wake-round-ship-crew-check"||std::string(argv[2])=="--wake-round-ship-respawn-check"||std::string(argv[2])=="--wake-round-respawn-check"||std::string(argv[2])=="--wake-round-crew-check"||std::string(argv[2])=="--wake-round-driver-check"||std::string(argv[2])=="--wake-round-driver-exit-check"||std::string(argv[2])=="--wake-round-vehicle-check"||std::string(argv[2])=="--wake-round-beach-check"||std::string(argv[2])=="--wake-round-hit-check"||std::string(argv[2])=="--wake-round-four-check"||std::string(argv[2])=="--wake-round-eight-check"||std::string(argv[2])=="--wake-round-twelve-check"||std::string(argv[2])=="--wake-round-full-check"||std::string(argv[2])=="--wake-round-full-axis-check"||std::string(argv[2])=="--wake-round-focus-check"||std::string(argv[2])=="--wake-round-spawn-check"||std::string(argv[2])=="--wake-round-radio-check"||std::string(argv[2])=="--wake-round-complete-check"||std::string(argv[2])=="--wake-round-scoreboard-check")){
                auditHostedRound(renderer,[NSString stringWithUTF8String:argv[3]],argv[2]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--play-wake-objective-check"){
                auditWakeObjective(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--play-infantry-check") {
                auditPlayableInfantry(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if((argc==4||argc==5)&&std::string(argv[2])=="--infantry-encounter-frames") {
                [renderer startInfantryEncounter:bf::AiEncounterMode::Spectator];
                if(argc==5) {
                    bf::demand(std::string(argv[4])=="japanese","Expected japanese for the opposite spectator view");
                    renderer->encounterCameraActor=1;
                }
                NSString* directory=[NSString stringWithUTF8String:argv[3]];
                auto& encounter=*renderer->infantryEncounter;
                bool bothWeaponsVisible=false;
                for(int frame=0;frame<=240;++frame)@autoreleasepool {
                    if(frame)[renderer stepInfantryEncounter];
                    if(frame%2==0) {
                        auto output=[directory stringByAppendingPathComponent:[NSString stringWithFormat:@"%04d.png",frame/2]];
                        [renderer snapshot:output width:960 height:540];
                        bf::demand(renderer->firstPersonParticleMeshes==0,"First-person muzzle mesh appeared in a spectator camera");
                        bothWeaponsVisible|=renderer->encounterDrawnWeapons==2;
                        if(!encounter.actor(0).soldier()->dead()&&!encounter.actor(1).soldier()->dead())
                            bf::demand(renderer->encounterDrawnBodies==2,"Encounter did not submit both live soldiers to Metal");
                    }
                    if(frame%30==0)std::cout<<"Encounter tick "<<frame<<" shots "<<encounter.shots(0)<<"/"<<encounter.shots(1)
                        <<" health "<<encounter.actor(0).soldier()->obstacleArmor()->hitpoints<<"/"<<encounter.actor(1).soldier()->obstacleArmor()->hitpoints
                        <<" drawn bodies/weapons "<<renderer->encounterDrawnBodies<<"/"<<renderer->encounterDrawnWeapons<<"\n";
                }
                bf::demand(bothWeaponsVisible,"The two equipped weapons were never drawn together");
                bf::demand(encounter.shots(0)+encounter.shots(1)>0,"Neither infantry weapon fired");
                bf::demand(renderer->particleProblem.empty(),renderer->particleProblem.c_str());
                [renderer startInfantryEncounter:bf::AiEncounterMode::Spectator];
                bf::demand(renderer->infantryEncounter->frames()==0&&renderer->infantryEncounter->shots(0)==0&&
                    renderer->infantryEncounter->shots(1)==0,"Replay kept the previous encounter's state");
                [renderer stepInfantryEncounter];
                [renderer stopInfantryEncounter];
                bf::demand(!renderer->infantryEncounter&&renderer->spawnMenu.visible&&renderer->jeepWorld,
                    "Leaving the encounter did not restore deployment");
                std::cout<<"Replay and return to human deployment passed\n";
                return 0;
            }
            if(argc==4&&std::string(argv[2])=="--conquest-lifecycle-audit") {
                [renderer visitJeep];bf::demand(renderer->previewProblem.empty()&&renderer->jeepWorld,"Conquest viewer initialization failed");
                auto& world=*renderer->jeepWorld;auto& soldier=*renderer->physicsPreview;
                NSString* prefix=[NSString stringWithUTF8String:argv[3]];
                auto tick=[&](bf::JeepLiveInput input={}){
                    soldier.setFirstPersonAnimation(!renderer->snapshotCamera&&!soldier.dead()&&(!world.driving()||world.firstPersonVehicleCamera()));
                    world.update(1.0/30,soldier,[&](bool){return input;});
                    [renderer updateSoldierModels];[renderer updateRetainedSoldiers:1.f/30];[renderer updateConquestFlags:1.f/30];
                    world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();[renderer finishSoldierModelFrame];
                    for(auto& draw:renderer->retainedSoldierDraws)draw->soldier->finishAnimationFrame();
                    world.finishSoldierWeaponFrame(1.f/30);
                    [renderer updateSpawnMenu:1.f/30];
                    renderer->vehicleAudio->update(1.f/30,world,world.playerCamera(soldier));
                    bf::demand(soldier.stoppedReason().empty(),soldier.stoppedReason().c_str());
                    bf::demand(renderer->audioProblem.empty()&&renderer->particleProblem.empty(),"Native lifecycle presentation failed");
                };
                auto capture=[&](const char* label){
                    [renderer updateSpawnMenu:1];
                    renderer->vehicleAudio->update(1.f/15,world,world.playerCamera(soldier));
                    [renderer snapshot:[prefix stringByAppendingFormat:@"-%s.png",label] width:1280 height:900];
                };
                for(unsigned n=0;n<30;++n)tick();
                const auto* oldModel=renderer->soldierBody.model.get();const auto oldOrdinal=renderer->soldierVariantOrdinal;
                bf::demand(world.suicide(soldier),"Native corpse fixture could not die");
                bf::demand(world.chooseSpawnGroup(1),"Native corpse fixture spawn rejected");
                for(unsigned n=0;n<120&&soldier.dead();++n)tick();
                bf::demand(!soldier.dead()&&renderer->retainedSoldierDraws.size()==1,"Old body disappeared at player respawn");
                auto& draw=*renderer->retainedSoldierDraws.front();
                bf::demand(draw.visual->model.get()==oldModel&&renderer->soldierVariantOrdinal==oldOrdinal+1,"Respawn reconstructed old corpse/head");
                const auto corpse=draw.soldier->state().object.worldPosition();
                renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(corpse+bf::V3{3,2,-4},corpse+bf::V3{0,.4f,0}));
                capture("corpse");const auto phase=draw.soldier->visualFrames();
                capture("corpse-repeat");bf::demand(draw.soldier->visualFrames()==phase,"Snapshot advanced retained animation");
                renderer->snapshotCamera.reset();
                const size_t jeep=world.jeeps.front()->modelIndex;auto entry=bf::vehicleEntryPoint(world.dynamics(jeep).graph,0);
                bf::demand(entry.has_value(),"Missing original Willy entry");soldier.respawn(world.modelWorld(jeep,*entry),{0,0,0});
                bf::JeepLiveInput enter;enter.use=true;tick(enter);bf::demand(world.drivenModel()==jeep,"Native seated look fixture failed entry");
                world.selectCamera(bf::VehicleCameraCommand::Chase);tick();const auto look=soldier.look();
                const auto headPose=renderer->soldierBody.model->body.skeleton().world;
                bf::JeepLiveInput input;input.soldier.mouseX=.4f;input.soldier.mouseY=.3f;
                for(unsigned n=0;n<10;++n)tick(input);
                bf::demand(soldier.look().yaw!=look.yaw||soldier.look().swayYaw!=look.swayYaw,"Mounted soldier did not receive view input");
                const auto& movedHead=renderer->soldierBody.model->body.skeleton().world;bool headMoved=false;
                for(size_t bone=0;bone<headPose.size();++bone)for(unsigned c=0;c<3;++c)
                    headMoved|=simd::length(headPose[bone].columns[c]-movedHead[bone].columns[c])>.001f;
                bf::demand(headMoved,"Mounted input did not reach visible skeletal pose");
                auto seat=soldier.state().object.worldPosition();
                renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(seat+bf::V3{2,1,3},seat+bf::V3{0,.7f,0}));capture("seated-look");
                renderer->snapshotCamera.reset();
                bf::demand(world.changeTeam(soldier,1),"Native Conquest Axis change rejected");
                bool selected=false;for(const auto& group:world.spawnMenuGroups())if(group.team==1&&group.active){selected=world.chooseSpawnGroup(group.id);if(selected)break;}
                bf::demand(selected,"No original Japanese spawn");for(unsigned n=0;n<120&&soldier.dead();++n)tick();
                bf::demand(!soldier.dead()&&world.playerState().team==1,"Native Japanese respawn failed");
                const auto& point=world.conquestState()->catalog().points.front();
                auto flagView=[&]{renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(point.position+bf::V3{7,6,-11},point.position+bf::V3{0,5,0}));};
                flagView();capture("flag-allied");renderer->snapshotCamera.reset();
                auto pose=matrix_identity_float4x4;pose.columns[3].xyz=point.position;pose.columns[3].y=renderer->terrain.facetedCollisionSurfaceAt(point.position.x,point.position.z).height+1;
                soldier.respawn(pose,{0,0,0});world.step(soldier,{});
                bool neutralSeen=false;
                for(unsigned n=0;n<620&&world.conquestState()->points().front().team!=1;++n){
                    world.finishCameraFrame(1.f/30);[renderer updateConquestFlags:1.f/30];
                    if(!neutralSeen&&world.conquestState()->points().front().team==0){neutralSeen=true;flagView();capture("flag-neutral");}
                }
                bf::demand(neutralSeen,"Control point skipped neutral phase");
                bf::demand(world.conquestState()->points().front().team==1,"Native control point did not transfer ownership");
                flagView();capture("captured");capture("captured-repeat");renderer->snapshotCamera.reset();
                const auto count=world.modelCount();size_t target=count;
                for(size_t i=0;i<count;++i)if(world.modelDefinition(i).name=="aa_allies"){target=i;break;}
                bf::demand(target<count,"No authored AA respawn target");auto& armor=*world.dynamics(target).armorFor(0);armor.damage(armor.hitpoints+1);
                for(unsigned n=0;n<2600&&world.modelCount()==count;++n)world.finishCameraFrame(1.f/30);
                bf::demand(world.modelCount()>count,"Native vehicle factory did not create replacement");
                bf::demand(renderer->mountedSoldierIk.size()==world.modelCount(),"New vehicle presentation registration missing");
                auto fresh=world.modelWorld(count,0).columns[3].xyz;renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(fresh+bf::V3{8,5,-9},fresh));
                capture("vehicle-respawn");
                for(unsigned n=0;n<100;++n)world.conquestPlayerDied();world.step(soldier,{});
                bf::demand(world.conquestState()->winner()==2&&[renderer menuPlayer].gameState==2,"Native round end state missing");
                capture("round-end");
                bf::demand(renderer->vehicleAudio->renderedFrames()>0,"Native audio queue did not render");
                std::cout<<"PASS native Conquest flags/capture/spawn/ticket/end HUD, retained original corpse/head, pure snapshots, mounted skeletal look and fresh vehicle presentation; audio_frames="<<renderer->vehicleAudio->renderedFrames()<<" models="<<world.modelCount()<<'\n';return 0;
            }
            if(argc==4&&std::string(argv[2])=="--soldier-body-scope-audit") {
                renderer->kitInteraction.selectedKit=0;[renderer togglePhysicsPreview];
                bf::demand(renderer->previewProblem.empty()&&renderer->physicsPreview&&renderer->jeepWorld,"Soldier presentation fixture did not initialize");
                auto& world=*renderer->jeepWorld;auto& soldier=*renderer->physicsPreview;
                // Keep the long presentation fixture off the development
                // shore teleport's damaging wire, as the input audit does.
                auto pose=soldier.state().object.worldTransform();
                bf::V3 origin={renderer->extent*.65f,0,renderer->extent*.59f};
                origin.y=renderer->terrain.facetedCollisionSurfaceAt(origin.x,origin.z).height+1;
                bf::demand(renderer->scene.canOccupy(origin,.35f,1.8f),"Presentation fixture inland point is obstructed");
                pose.columns[3].xyz=origin;soldier.respawn(pose,{0,0,0});
                NSString* prefix=[NSString stringWithUTF8String:argv[3]];
                auto tick=[&](bf::JeepLiveInput input={}) {
                    soldier.setFirstPersonAnimation(!renderer->snapshotCamera&&!soldier.dead()&&world.firstPersonVehicleCamera());
                    world.step(soldier,input);soldier.visualUpdate(1.f/30);[renderer updateSoldierModels];
                    if(auto* selector=world.soldierWeaponSelection())selector->update(1.f/30);
                    world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();[renderer finishSoldierModelFrame];
                    world.finishSoldierWeaponFrame(1.f/30);
                    bf::demand(soldier.stoppedReason().empty(),soldier.stoppedReason().c_str());
                    bf::demand(!soldier.dead(),"Presentation fixture soldier died before the render check");
                };
                for(unsigned n=0;n<90;++n)tick();
                [renderer updateSpawnMenu:1];
                auto capture=[&](const char* name) {
                    const auto serial=soldier.visualFrames();
                    const auto ordinal=renderer->soldierVariantOrdinal;
                    const auto lowerPhase=soldier.lowerAnimation()->phase,upperPhase=soldier.upperAnimation()->phase;
                    [renderer snapshot:[prefix stringByAppendingFormat:@"-%s.png",name] width:1280 height:900];
                    [renderer snapshot:[prefix stringByAppendingFormat:@"-%s-wide.png",name] width:1920 height:1080];
                    bf::demand(serial==soldier.visualFrames()&&ordinal==renderer->soldierVariantOrdinal&&
                        lowerPhase==soldier.lowerAnimation()->phase&&upperPhase==soldier.upperAnimation()->phase,
                        "Repeated render changed soldier animation or object construction");
                    std::cout<<"capture="<<name<<" lower="<<soldier.lowerAnimation()->name()<<" upper="<<soldier.upperAnimation()->name()
                        <<" visual="<<serial<<" head="<<renderer->soldierBody.model->face->definition.name
                        <<" fov="<<world.soldierZoomView()->fieldOfView<<" scope="<<[renderer scopeHud].scopeIndex<<'\n';
                };
                bf::JeepLiveInput aim;aim.altFire=true;
                for(unsigned n=0;n<20;++n)tick(aim);
                bf::demand([renderer scopeHud].scopeIndex==1&&!renderer->soldierModels.at(world.playerState().team).renderEnabled,
                    "Sniper scope failed original item/root visibility");
                capture("sniper");
                tick();tick();bf::JeepLiveInput select;select.seat=5;tick(select);
                for(unsigned n=0;n<40;++n)tick();
                std::cout<<"before_binocular_aim item="<<world.soldierInventory()->itemName()
                    <<" slot="<<world.soldierInventory()->selectedIndex()<<" chooser="<<world.soldierWeaponSelection()->visible
                    <<" direct="<<world.soldierWeaponSelection()->directSelection<<" highlighted="<<world.soldierWeaponSelection()->selected<<'\n';
                for(unsigned n=0;n<20;++n)tick(aim);
                std::cout<<"after_binocular_aim item="<<world.soldierInventory()->itemName()
                    <<" zoom="<<world.soldierInventory()->selectedItem()->zoom().zoomed()
                    <<" scope="<<[renderer scopeHud].scopeIndex<<" fov="<<world.soldierZoomView()->fieldOfView
                    <<" lower="<<soldier.lowerAnimation()->name()<<" flags="<<soldier.lowerAnimation()->flags()
                    <<" dead="<<soldier.dead()<<'\n';
                bf::demand([renderer scopeHud].scopeIndex==1&&!world.soldierInventory()->selectedItem()->definition().zoom.sniperSight,
                    "Binocular original sight branch was not selected");
                capture("binocular");
                world.chooseSoldierKit(renderer->kitProfile.teams.at(world.playerState().team).at(1).objectTemplate);
                renderer->equippedKitIndex=1;for(unsigned n=0;n<40;++n)tick();
                auto bodyCamera=[&]{
                    const auto target=soldier.state().object.worldPosition();
                    const auto eye=target+bf::V3{3,1,4};
                    renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,target));
                };
                bodyCamera();for(unsigned n=0;n<20;++n)tick();capture("body-idle");
                bf::demand(renderer->soldierBody.active&&renderer->soldierBody.model->faceState(),"Body and face did not reach the native renderer");
                bf::JeepLiveInput move;move.soldier.forward=1;move.soldier.strafe=1;
                for(unsigned n=0;n<10;++n)tick(move);bodyCamera();capture("body-run");
                bf::JeepLiveInput crouch;crouch.soldier.crouch=true;
                for(unsigned n=0;n<30;++n)tick(crouch);bodyCamera();capture("body-crouch");
                for(unsigned n=0;n<30;++n)tick();
                bf::JeepLiveInput prone;prone.soldier.prone=true;tick(prone);
                for(unsigned n=0;n<45;++n)tick();bodyCamera();capture("body-prone");
                std::cout<<"PASS native soldier body/scopes: original scope assets, root visibility, body/head animation, reusable buffers, repeat and widescreen renders\n";
                return 0;
            }
            if(argc==4&&std::string(argv[2])=="--weapon-input-audit") {
                auditWeaponInput(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--soldier-feedback-audit") {
                auditSoldierFeedback(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--view-fidelity-audit") {
                auditViewFidelity(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--radio-audit") {
                auditRadio(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--team-audit") {
                auditTeamSelection(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--flag-contact-presentation-audit"){auditFlagContactPresentation(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;}
            if(argc==4&&std::string(argv[2])=="--aircraft-glass-audit"){auditAircraftGlass123(renderer,"corsair",[NSString stringWithUTF8String:argv[3]]);return 0;}
            if(argc==4&&std::string(argv[2])=="--conquest-hud-presentation-audit"){auditConquestHudPresentation(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;}
            if(argc==4&&std::string(argv[2])=="--sandbag-presentation-audit"){auditSandbagPresentation(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;}
            if(argc==4&&std::string(argv[2])=="--menu-readability-audit"){auditMenuReadability(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;}
            if(argc==4&&std::string(argv[2])=="--world-projection-audit"){auditWorldProjection(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;}
            if(argc==4&&std::string(argv[2])=="--depth-precision-audit"){auditRendererDepth(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;}
            if(argc==4&&std::string(argv[2])=="--round-presentation-audit"){auditRoundPresentation(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;}
            if(argc==4&&std::string(argv[2])=="--cockpit-presentation-audit"){auditCockpitPresentation(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;}
            if(argc==4&&std::string(argv[2])=="--artillery-presentation-audit"){auditArtilleryPresentation(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;}
            if(argc==6&&std::string(argv[2])=="--projectile-effects-audit"){auditProjectileEffects122(renderer,bf::canonical(argv[3]),bf::canonical(argv[4]),[NSString stringWithUTF8String:argv[5]]);return 0;}
            if(argc==4&&std::string(argv[2])=="--cluster134-check"){auditCluster134(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;}
            if(argc==5&&std::string(argv[2])=="--aircraft-wreck-check"){
                auditAircraftWreck234(renderer,bf::canonical(argv[3]),[NSString stringWithUTF8String:argv[4]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--aa-reload-audit") {
                auditAaReload(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--soldier-ik-audit") {
                auditSoldierIk(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--naval-audit") {
                auditNaval(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--hand-effects-audit") {
                auditHandEffects(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--frame-timing-audit") {
                auditFrameTiming(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--explosive-ground-audit") {
                auditExplosiveGround(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--hand-grenade-audit") {
                auditHandGrenade(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--soldier-visibility-audit") {
                renderer->kitInteraction.selectedKit=3;
                [renderer togglePhysicsPreview];
                bf::demand(renderer->previewProblem.empty()&&renderer->physicsPreview&&renderer->jeepWorld,"Visibility fixture did not initialize");
                auto& world=*renderer->jeepWorld;auto& soldier=*renderer->physicsPreview;
                auto tick=[&](bf::JeepLiveInput input={}) {
                    world.update(1.0/30,soldier,[&](bool){return input;});[renderer updateSoldierModels];
                    world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();[renderer finishSoldierModelFrame];
                    bf::demand(soldier.stoppedReason().empty()&&!soldier.dead(),"Visibility fixture soldier stopped or died");
                };
                for(unsigned n=0;n<90;++n)tick();
                const auto* inventory=world.soldierInventory();
                bf::demand(inventory&&inventory->selectedItem(),"Visibility fixture needs an equipped original item");
                NSString* prefix=[NSString stringWithUTF8String:argv[3]];
                size_t leaking=0;
                auto capture=[&](const std::string& state,bool hidden) {
                    const auto serial=soldier.visualFrames();
                    const auto phase=soldier.upperAnimation()->phase;
                    [renderer updateSpawnMenu:1];
                    NSString* actual=[prefix stringByAppendingFormat:@"-%s.png",state.c_str()];
                    NSString* removed=[prefix stringByAppendingFormat:@"-%s-no-hands.png",state.c_str()];
                    [renderer snapshot:actual width:1280 height:900];
                    auto& draw=renderer->soldierModels.at(world.playerState().team);
                    std::vector<NSUInteger> counts;
                    for(auto& skin:draw.parts)for(auto& batch:skin.batches){counts.push_back(batch.count);batch.count=0;}
                    [renderer snapshot:removed width:1280 height:900];
                    size_t part=0;for(auto& skin:draw.parts)for(auto& batch:skin.batches)batch.count=counts.at(part++);
                    auto a=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:actual]];
                    auto b=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:removed]];
                    bf::demand(a&&b&&a.bitsPerPixel==32&&b.bitsPerPixel==32,"Invalid visibility audit images");
                    size_t pixels=0;
                    for(NSInteger y=0;y<a.pixelsHigh;++y)for(NSInteger x=0;x<a.pixelsWide;++x) {
                        auto p=a.bitmapData+y*a.bytesPerRow+x*4,q=b.bitmapData+y*b.bytesPerRow+x*4;
                        pixels+=p[0]!=q[0]||p[1]!=q[1]||p[2]!=q[2];
                    }
                    if(hidden)leaking+=pixels;else bf::demand(pixels>100,"Original armed hands failed to return");
                    bf::demand(soldier.visualFrames()==serial&&soldier.upperAnimation()->phase==phase,"Repeated visibility snapshots advanced animation");
                    std::cout<<"visibility="<<state<<" lower="<<soldier.lowerAnimation()->name()<<" upper="<<soldier.upperAnimation()->name()
                        <<" pitch="<<soldier.look().pitch<<" arm_pixels="<<pixels<<" expected_hidden="<<hidden<<'\n';
                };
                capture("armed",false);
                // Same clear authored shore as the real-asset swimming probe.
                bf::V3 shore={1464,0,576};shore.y=terrain.facetedCollisionSurfaceAt(shore.x,shore.z).height+1;
                soldier.respawn(bf::placementTransform(shore,{-90,0,0}),{0,0,0});
                soldier.setActiveItemAnimation(inventory->itemName());soldier.setItemReady(true);
                for(unsigned n=0;n<120;++n)tick();
                for(unsigned n=0;n<600;++n){bf::JeepLiveInput input;input.soldier.forward=n<492?1:0;tick(input);}
                bf::demand(soldier.lowerAnimation()->flags()&8,"Visibility fixture never entered swimming");
                capture("swim-level",true);
                // Exercise the viewer's deliberate no-strafe policy, leaving
                // original core swimming evidence and momentum unchanged.
                renderer->focused=true;renderer->mouseCaptured=true;renderer->keys.insert(2);
                for(unsigned n=0;n<4;++n) {
                    renderer->previous=std::chrono::steady_clock::now()-std::chrono::microseconds(33334);
                    [renderer updateMovement];
                }
                renderer->keys.clear();
                bf::demand((soldier.lowerAnimation()->flags()&8)&&simd::length(soldier.state().response.surfaceSpeed)<.0001f,
                    "Native swimming side input still requests lateral motion");
                renderer->keys.insert(13);
                auto sampleSwimming=[&](unsigned frames){
                    for(unsigned n=0;n<frames;++n){
                        renderer->previous=std::chrono::steady_clock::now()-std::chrono::microseconds(33334);
                        [renderer updateMovement];
                    }
                    bf::demand(soldier.lowerAnimation()->flags()&8,"Shift audit left swimming");
                    return simd::length(soldier.state().response.surfaceSpeed);
                };
                const float normalSwimRequest=sampleSwimming(10);
                renderer->keys.insert(56);const float shiftSwimRequest=sampleSwimming(4);
                bf::demand(normalSwimRequest>0&&shiftSwimRequest==normalSwimRequest,
                    "Shift reduces the native swimming movement request");
                renderer->keys.clear();
                bf::JeepLiveInput lookUp;lookUp.soldier.mouseY=-30;tick(lookUp);
                capture("swim-up",true);
                auto air=bf::placementTransform({terrain.worldSize*.65f,terrain.facetedCollisionSurfaceAt(terrain.worldSize*.65f,terrain.worldSize*.60f).height+120,terrain.worldSize*.60f},{-90,0,0});
                soldier.respawn(air,{0,-9,0});soldier.setActiveItemAnimation(inventory->itemName());soldier.setItemReady(true);
                for(unsigned n=0;n<12;++n)tick();
                bf::demand(soldier.lowerAnimation()->name()=="Lb_ParachuteFall","Visibility fixture never entered falling");
                capture("fall-level",true);tick(lookUp);capture("fall-up",true);
                // Return through an authored ground spawn and real upper-state input.
                auto land=air;land.columns[3].y=terrain.facetedCollisionSurfaceAt(land.columns[3].x,land.columns[3].z).height+1;
                soldier.respawn(land,{0,0,0});soldier.setActiveItemAnimation(inventory->itemName());soldier.setItemReady(true);
                for(unsigned n=0;n<90;++n)tick();capture("restored",false);
                bf::demand(leaking==0,"Hidden swimming/falling soldier still contributes arm pixels");
                std::cout<<"PASS original_soldier_visibility hidden_arm_pixels=0 repeated_render_clock_stable=1\n";return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--soldier-model-snapshot"||std::string(argv[2])=="--soldier-reload-snapshot")) {
                renderer->kitInteraction.selectedKit=3; // Authored Wake Allied medic fixture.
                [renderer togglePhysicsPreview];
                bf::demand(renderer->previewProblem.empty()&&renderer->physicsPreview&&renderer->jeepWorld,"Soldier model fixture did not initialize");
                auto& world=*renderer->jeepWorld;auto& soldier=*renderer->physicsPreview;
                auto tick=[&](bf::JeepLiveInput input={}){world.update(1.0/30,soldier,[&](bool){return input;});[renderer updateSoldierModels];world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();[renderer finishSoldierModelFrame];};
                for(unsigned n=0;n<90;++n)tick();
                const auto* inventory=world.soldierInventory();bf::demand(inventory&&inventory->selectedItem(),"Soldier model fixture has no authored item");
                auto found=renderer->handheldModels.find(bf::canonical(inventory->itemName()));bf::demand(found!=renderer->handheldModels.end(),"Selected item's original model failed to load");
                if(std::string(argv[2])=="--soldier-reload-snapshot") {
                    const auto shots=world.weaponShots();bf::JeepLiveInput input;input.fire=true;tick(input);
                    bf::demand(world.weaponShots()>shots,"Soldier reload fixture could not fire");
                    for(unsigned n=0;n<8;++n)tick();input={};input.reload=true;tick(input);
                    for(unsigned n=0;n<24;++n)tick();
                    bf::demand(found->second->animation()&&bf::canonical(found->second->animation()->name()).find("reload")!=std::string::npos,"Authored weapon reload animation was not dispatched");
                }
                const auto& draw=renderer->soldierModels.at(world.playerState().team);
                bf::demand(draw.active&&draw.model->hasSampledPose()&&soldier.stoppedReason().empty(),"Original first-person soldier pose was not sampled");
                [renderer updateSpawnMenu:1];[renderer snapshot:[NSString stringWithUTF8String:argv[3]] width:1920 height:1080];
                std::cout<<"PASS equipped_native_model item="<<inventory->itemName()<<" hands="<<draw.parts.size()
                    <<" weapon_parts="<<found->second->geometry.size()<<" upper="<<soldier.upperAnimation()->name()
                    <<" weapon_state="<<(found->second->animation()?found->second->animation()->name():"authored bind pose")<<'\n';return 0;
            }
            if(argc==4&&std::string(argv[2])=="--vegetation-alpha-audit") {
                // Actual Wake placements: hold scene/camera/time fixed and
                // compare the recovered material policy with the old cutoff.
                const auto& palm=renderer->scene.meshes.at("treemesh/palmshort_m1.tm");
                bf::demand(palm.parts.size()==3&&palm.parts[1].texture==palm.parts[2].texture&&
                    palm.parts[1].alphaTest&&!palm.parts[2].alphaTest&&palm.parts[2].indices.size()==108,
                    "Short-palm solid/foliage identity lost");
                DrawBatch *solid=nullptr,*foliage=nullptr;
                for(auto& batch:renderer->batches)if([batch.texture.label isEqualToString:@"texture/pashst_c.dds"])
                    (batch.alphaTest?foliage:solid)=&batch;
                bf::demand(solid&&foliage&&solid->texture==foliage->texture,"Shared palm texture merged across material groups");
                renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix({982,102,1157},{982,100.5f,1174}));
                NSString* prefix=[NSString stringWithUTF8String:argv[3]];
                NSString* fixed=[prefix stringByAppendingString:@"-fixed.png"];
                NSString* legacy=[prefix stringByAppendingString:@"-legacy.png"];
                NSString* background=[prefix stringByAppendingString:@"-without-trunk.png"];
                [renderer snapshot:fixed];
                solid->alphaTest=true;[renderer snapshot:legacy];solid->alphaTest=false;
                auto count=solid->count;solid->count=0;[renderer snapshot:background];solid->count=count;
                auto a=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:fixed]];
                auto b=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:legacy]];
                auto c=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:background]];
                bf::demand(a&&b&&c&&a.bitsPerPixel==32&&b.bitsPerPixel==32&&c.bitsPerPixel==32&&
                    a.pixelsWide==b.pixelsWide&&a.pixelsHigh==b.pixelsHigh&&
                    a.pixelsWide==c.pixelsWide&&a.pixelsHigh==c.pixelsHigh,"Invalid vegetation audit capture");
                size_t changed=0,restored=0,legacyVisible=0;
                for(NSInteger y=0;y<a.pixelsHigh;++y)for(NSInteger x=0;x<a.pixelsWide;++x) {
                    auto p=a.bitmapData+y*a.bytesPerRow+x*4,q=b.bitmapData+y*b.bytesPerRow+x*4,r=c.bitmapData+y*c.bytesPerRow+x*4;
                    bool different=false,oldTrunk=false;
                    for(unsigned ch=0;ch<3;++ch){different|=p[ch]!=q[ch];oldTrunk|=q[ch]!=r[ch];}
                    changed+=different;restored+=different&&!oldTrunk;legacyVisible+=oldTrunk;
                }
                std::cout<<"Vegetation alpha GPU audit: changed_pixels="<<changed<<" restored_trunk_pixels="<<restored
                    <<" legacy_trunk_pixels="<<legacyVisible<<" shared_texture_separate_materials=1\n";
                bf::demand(restored>100,"Opaque short-palm trunk still disappears");return 0;
            }
            if(argc==5&&(std::string(argv[2])=="--cockpit-snapshot"||std::string(argv[2])=="--weapon-cockpit-snapshot")) {
                const bool firing=std::string(argv[2])=="--weapon-cockpit-snapshot";
                const std::string name=bf::canonical(argv[3]);[renderer visitVehicle:name];
                bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                auto& world=*renderer->jeepWorld;
                auto model=std::find_if(renderer->vehicleModels.vehicles.begin(),renderer->vehicleModels.vehicles.end(),[&](const auto& m){return m.name==name;});
                bf::demand(model!=renderer->vehicleModels.vehicles.end(),"No cockpit fixture vehicle");
                size_t index=size_t(model-renderer->vehicleModels.vehicles.begin());auto& body=world.dynamics(index);
                for(unsigned i=0;i<90;++i)world.step(*renderer->physicsPreview,{});
                auto entry=bf::vehicleEntryPoint(body.graph,0);bf::demand(entry.has_value(),"Cockpit fixture has no root entry");
                renderer->physicsPreview->respawn(world.modelWorld(index,*entry),{0,0,0});
                bf::JeepLiveInput input;input.use=true;world.step(*renderer->physicsPreview,input);
                bf::demand(world.drivenModel()==index,"Cockpit fixture failed to enter");
                if(std::getenv("OPENBF42_AUDIT_RADAR")) {
                    // Test-only placement of an existing aircraft above the
                    // authored sensor; sensing, identity and painting are live.
                    auto sensor=bf::vehicleRadarInput(world);
                    bf::demand(sensor.enabled,"Radar fixture station has no authored sonar position");
                    size_t target=0;
                    for(;target<world.modelCount();++target){
                        const auto& nodes=world.modelDefinition(target).nodes;
                        if(target!=index&&std::any_of(nodes.begin(),nodes.end(),[](const auto& node){
                            auto engine=node.properties.find("setenginetype");return node.type=="engine"&&engine!=node.properties.end()&&bf::canonical(engine->second)=="c_etplane";}))break;
                    }
                    bf::demand(target<world.modelCount(),"Radar fixture has no actual aircraft");
                    auto& aircraft=world.dynamics(target);
                    const auto position=sensor.controlledPosition+bf::V3{70,100,70};
                    aircraft.graph.nodes.front()->object.setPhysicsPosition(position);aircraft.body.linear.position=position;aircraft.body.linear.velocity={0,0,0};
                    world.step(*renderer->physicsPreview,{});
                    sensor=bf::vehicleRadarInput(world);
                    bf::demand(!sensor.sensed.empty(),"Live radar did not detect the registered airborne root");
                    bool contact=false;
                    for(unsigned paint=0;paint<128&&!contact;++paint){[renderer updateArtilleryPresentation];contact=!renderer->radarMapFrame.contacts.empty();}
                    bf::demand(contact&&renderer->radarMapFrame.enabled,"Live radar sweep did not publish a persistent HUD contact");
                    std::cout<<"PASS live radar registered root sensing, original sweep and HUD contact\n";
                }
                if(firing){
                    const auto before=world.weaponShots();
                    for(unsigned i=0;i<12;++i){
                        input={};input.fire=true;world.step(*renderer->physicsPreview,input);
                        auto camera=world.cameraWorld(1.f/30);
                        if(i==0&&std::getenv("OPENBF42_AUDIT_BROWNING_PARTICLES")){
                            bf::demand(bool(renderer->particles),"Missing particle scene");
                            auto meshes=renderer->particles->meshes();
                            for(auto path:{"standardmesh/muzzheavy_m1.sm","standardmesh/shell1250mmhi_m1.sm"})
                                bf::demand(std::any_of(meshes.begin(),meshes.end(),[&](const auto& m){return m.mesh==path;}),
                                    "Mounted shot missing a Browning flash or case");
                            NSString* prefix=[[NSString stringWithUTF8String:argv[4]] stringByDeletingPathExtension];
                            [renderer snapshot:[prefix stringByAppendingString:@"-firing.png"]];
                            auto saved=std::move(renderer->particles);
                            [renderer snapshot:[prefix stringByAppendingString:@"-control.png"]];
                            renderer->particles=std::move(saved);
                        }
                        if(renderer->particles)renderer->particles->sprites(camera);
                        world.finishCameraFrame(1.f/30);
                    }
                    bf::demand(world.weaponShots()>before,"Occupied weapon did not fire");
                    bf::demand(renderer->audioProblem.empty()&&renderer->particleProblem.empty(),"Native weapon presentation failed");
                }
                [renderer updateSpawnMenu:1];[renderer snapshot:[NSString stringWithUTF8String:argv[4]] width:1920 height:1080];
                std::cout<<"PASS cockpit="<<name<<" model="<<index<<'\n';return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--spawn-menu-snapshot"||std::string(argv[2])=="--spawn-selected-snapshot"||std::string(argv[2])=="--spawn-native-snapshot"||std::string(argv[2])=="--spawn-wide-snapshot"||std::string(argv[2])=="--spawn-ultrawide-snapshot")) {
                [renderer startDeployment];
                for(unsigned i=0;i<30;++i){renderer->jeepWorld->step(*renderer->physicsPreview,{});[renderer updateSpawnMenu:1.f/30];}
                if(std::string(argv[2])=="--spawn-selected-snapshot") {
                    const auto groups=renderer->jeepWorld->spawnMenuGroups();
                    auto g=std::find_if(groups.begin(),groups.end(),[](const auto& g){return g.id==1;});bf::demand(g!=groups.end(),"Spawn fixture group missing");
                    auto point=renderer->spawnMap.mapToScreen(renderer->spawnMap.worldToMap(g->position));
                    [renderer menuClick:point button:1];
                    bf::demand(renderer->spawnMenu.chosenGroup==1&&renderer->jeepWorld->playerState().requestedGroup==0,"Map click submitted prematurely");
                }
                if(std::string(argv[2])=="--spawn-native-snapshot")[renderer snapshot:[NSString stringWithUTF8String:argv[3]] width:800 height:600];
                else if(std::string(argv[2])=="--spawn-wide-snapshot")[renderer snapshot:[NSString stringWithUTF8String:argv[3]] width:1920 height:1080];
                else if(std::string(argv[2])=="--spawn-ultrawide-snapshot")[renderer snapshot:[NSString stringWithUTF8String:argv[3]] width:2560 height:1080];
                else [renderer snapshot:[NSString stringWithUTF8String:argv[3]]];
                return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--plane-cockpit-snapshot"||std::string(argv[2])=="--plane-flight-snapshot"||std::string(argv[2])=="--plane-clean-snapshot"||std::string(argv[2])=="--plane-weapons-snapshot"||std::string(argv[2])=="--plane-chase-snapshot"||std::string(argv[2])=="--plane-front-snapshot"||std::string(argv[2])=="--plane-flyby-snapshot"||std::string(argv[2])=="--plane-clean-look-snapshot"||std::string(argv[2])=="--propeller-snapshot"||std::string(argv[2])=="--propeller-water-audit")) {
                [renderer visitVehicle:std::string("corsair")];bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                auto& world=*renderer->jeepWorld;
                if(std::string(argv[2])=="--plane-weapons-snapshot") {
                    // Replace the live clock only for this deterministic fixture.
                    world.shutdownWeapons();
                    world.configureWeapons(renderer->weaponCatalog,[renderer]{return renderer->soundRandom.next();},[&world]{return double(world.frames())/30;},&renderer->effectRandom);
                }
                auto& plane=*world.planes.front();auto entry=world.modelWorld(plane.modelIndex,plane.physics.graph.model.find("corsairentry"));
                renderer->physicsPreview->respawn(entry,{0,0,0});bf::JeepLiveInput in;in.use=true;world.step(*renderer->physicsPreview,in);
                bf::demand(world.piloting(),"Plane rendering fixture failed entry");
                for(unsigned i=0;i<90;++i)world.step(*renderer->physicsPreview,{});
                auto rest=plane.physics.body.linear.position;
                if(std::string(argv[2])=="--plane-flight-snapshot"||std::string(argv[2])=="--plane-weapons-snapshot"){
                    // Rendering fixture only: the same input-only test pilot as
                    // plane-live-trace taxis away from the parked-facing village.
                    in={};in.aircraft.throttle=1;
                    for(unsigned i=0;i<600&&!renderer->physicsPreview->dead();++i){
                        auto f=plane.physics.graph.nodes[0]->object.worldTransform().columns[2].xyz;
                        float error=std::remainder(-1.57079632679f-std::atan2(f.x,f.z),6.28318530718f);
                        in.aircraft.yaw=std::clamp(error*2.f-plane.physics.body.angular.velocity.y*5.f,-1.f,1.f);in.aircraft.pitch=i>=150?-1.f:0;
                        world.step(*renderer->physicsPreview,in);if(plane.physics.body.linear.position.y-rest.y>15)break;
                    }
                    bf::demand(world.piloting()&&plane.physics.body.linear.position.y-rest.y>10,"Native plane rendering fixture did not take off");
                }
                if(std::string(argv[2])=="--plane-weapons-snapshot") {
                    in={};in.aircraft.throttle=1;in.fire=in.altFire=true;
                    for(unsigned i=0;i<10&&!renderer->physicsPreview->dead();++i){
                        world.step(*renderer->physicsPreview,in);
                        if(renderer->particles)renderer->particles->sprites(world.playerCamera(*renderer->physicsPreview));
                    }
                    const auto root=world.modelWorld(plane.modelIndex,0);
                    auto eye=bf::originalTransformPoint(root,{12,4,-14}),target=bf::originalTransformPoint(root,{0,-1,12});
                    renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,target));
                    bf::demand(world.weaponShots()>0&&!world.projectileVisuals().empty(),"Native weapon fixture produced no shots/projectiles");
                    bf::demand(renderer->audioProblem.empty()&&renderer->particleProblem.empty(),"Native weapon presentation failed");
                    std::cout<<"weapon_shots="<<world.weaponShots()<<" projectiles="<<world.projectileVisuals().size()<<" impacts="<<world.projectileImpacts()
                             <<" particles="<<(renderer->particles?renderer->particles->activeParticles():0)<<'\n';
                }
                if(std::string(argv[2])=="--plane-chase-snapshot")world.selectCamera(bf::VehicleCameraCommand::Chase);
                if(std::string(argv[2])=="--plane-front-snapshot")world.selectCamera(bf::VehicleCameraCommand::Front);
                if(std::string(argv[2])=="--plane-flyby-snapshot")world.selectCamera(bf::VehicleCameraCommand::Flyby);
                if(std::string(argv[2])=="--plane-clean-snapshot"||std::string(argv[2])=="--plane-clean-look-snapshot")world.toggleOutsideHud();
                if(std::string(argv[2])=="--plane-clean-look-snapshot") {
                    bf::JeepLiveInput look;look.freeLook=true;look.soldier.mouseX=.15f;
                    for(unsigned i=0;i<10;++i){world.step(*renderer->physicsPreview,look);world.cameraWorld(1.f/30);}
                }
                // Advance the recovered external-camera smoothing through its
                // ordinary render callback; never override the tested camera.
                if(std::string(argv[2])=="--plane-chase-snapshot"||std::string(argv[2])=="--plane-front-snapshot"||std::string(argv[2])=="--plane-flyby-snapshot")
                    for(unsigned i=0;i<30;++i)world.cameraWorld(1.f/30);
                if(std::string(argv[2])=="--propeller-snapshot"||std::string(argv[2])=="--propeller-water-audit") {
                    bf::JeepLiveInput throttle;throttle.aircraft.throttle=1;
                    for(unsigned i=0;i<120&&plane.physics.engineVisuals.engines.front().selected==0;++i)world.step(*renderer->physicsPreview,throttle);
                    bf::demand(!renderer->physicsPreview->dead()&&plane.physics.engineVisuals.engines.front().selected==1,"Propeller fixture did not reach original blur threshold");
                    const auto root=world.modelWorld(plane.modelIndex,0);
                    auto eye=bf::originalTransformPoint(root,{6,2,10}),target=bf::originalTransformPoint(root,{0,1,1});
                    renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,target));
                }
                if(std::string(argv[2])=="--propeller-water-audit") {
                    // Rendering fixture only: hold the real selected/rotated
                    // Corsair over deep water. No further physics or animation
                    // steps occur between the paired native GPU captures.
                    bf::demand(terrain.facetedCollisionSurfaceAt(128,128).height<terrain.waterLevel-4,"Expected deep-water propeller audit point");
                    auto& root=plane.physics.graph.nodes[0]->object;
                    root.world=bf::placementTransform(float3{128,renderer->sea+40,128},float3{0,0,0});
                    root.setPhysicsPosition(root.world.columns[3].xyz);plane.physics.body.linear.position=root.world.columns[3].xyz;
                    auto eye=bf::originalTransformPoint(root.world,{6,7,10}),target=bf::originalTransformPoint(root.world,{0,1,1});
                    renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,target));
                    [renderer updateSpawnMenu:1];
                    const auto& definition=plane.physics.graph.model.engineRender.front();
                    auto& state=plane.physics.engineVisuals.engines.front();const auto updates=state.updates;
                    const auto& mesh=definition.levels.at(state.selected).front().mesh;
                    std::vector<std::pair<size_t,NSUInteger>> diskParts;
                    auto& drawParts=renderer->vehicleBatches.at(mesh);
                    for(size_t i=0;i<drawParts.size();++i)if(drawParts[i].transparent) {
                        bf::demand(!drawParts[i].depthWrite&&drawParts[i].twoSided,"Propeller audit lost original disk material");
                        diskParts.push_back({i,drawParts[i].count});
                    }
                    bf::demand(!diskParts.empty(),"No authored transparent propeller disk");
                    NSString* prefix=[NSString stringWithUTF8String:argv[3]];
                    NSString* visible=[prefix stringByAppendingString:@"-visible.png"],*background=[prefix stringByAppendingString:@"-without-disk.png"],*waterOnly=[prefix stringByAppendingString:@"-water-background.png"];
                    [renderer snapshot:visible width:1280 height:900];
                    for(auto [part,count]:diskParts)drawParts[part].count=0;
                    [renderer snapshot:background width:1280 height:900];
                    for(auto [part,count]:diskParts)drawParts[part].count=count;
                    // A third capture identifies background pixels, excluding
                    // the disk's overlap with solid aircraft geometry. Those
                    // solid surfaces could protect part of a wrongly ordered
                    // disk from water and otherwise make this check pass.
                    std::vector<std::pair<DrawBatch*,NSUInteger>> hiddenParts;
                    for(auto& [name,parts]:renderer->vehicleBatches)for(auto& part:parts){hiddenParts.push_back({&part,part.count});part.count=0;}
                    [renderer snapshot:waterOnly width:1280 height:900];
                    for(auto [part,count]:hiddenParts)part->count=count;
                    auto a=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:background]];
                    auto b=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:visible]];
                    auto water=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:waterOnly]];
                    bf::demand(a&&b&&water&&a.bitsPerPixel==32&&b.bitsPerPixel==32&&water.bitsPerPixel==32&&a.pixelsWide==b.pixelsWide&&a.pixelsHigh==b.pixelsHigh&&a.pixelsWide==water.pixelsWide&&a.pixelsHigh==water.pixelsHigh,"Invalid propeller audit capture");
                    size_t changed=0,overWater=0;unsigned maxChange=0;
                    for(NSInteger y=0;y<a.pixelsHigh;++y)for(NSInteger x=0;x<a.pixelsWide;++x) {
                        auto p=a.bitmapData+y*a.bytesPerRow+x*4,q=b.bitmapData+y*b.bytesPerRow+x*4,r=water.bitmapData+y*water.bytesPerRow+x*4;bool different=false,backgroundOnly=true;
                        for(unsigned c=0;c<3;++c){different|=p[c]!=q[c];backgroundOnly&=p[c]==r[c];maxChange=std::max(maxChange,unsigned(std::abs(int(q[c])-int(p[c]))));}
                        changed+=different;overWater+=different&&backgroundOnly;
                    }
                    bf::demand(state.updates==updates,"Native snapshots advanced the propeller simulation");
                    std::cout<<"Propeller over water GPU audit: changed_pixels="<<changed<<" water_background_pixels="<<overWater<<" max_channel_difference="<<maxChange<<" unchanged_updates="<<updates<<'\n';
                    bf::demand(overWater>100&&maxChange>2,"Water erased the authored transparent propeller disk");return 0;
                }
                std::cout<<"propeller_updates="<<plane.physics.engineVisuals.engines.front().updates<<" selected="<<plane.physics.engineVisuals.engines.front().selected<<" outside_hud="<<world.usesOutsideHud()<<'\n';
                [renderer updateSpawnMenu:1];[renderer snapshot:[NSString stringWithUTF8String:argv[3]] width:1920 height:1080];return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--water-edge-snapshot"||std::string(argv[2])=="--combat-warning-snapshot")) {
                [renderer togglePhysicsPreview];bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                if(std::string(argv[2])=="--water-edge-snapshot") {
                    bf::V3 eye={-100,renderer->sea+15,renderer->extent*.5f};
                    renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,eye+bf::V3{-100,-2,0}));
                }else {
                    auto settings=renderer->combatAreaSettings;settings.useActiveArea=true;settings.minimum={0,0};settings.size={1,1};
                    renderer->jeepWorld->configureCombatArea(settings);
                    for(unsigned i=0;i<65;++i)renderer->jeepWorld->step(*renderer->physicsPreview,{});
                }
                [renderer updateSpawnMenu:1.f/30];
                bf::demand(renderer->audioProblem.empty(),"Boundary warning audio load failed");
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]] width:1920 height:1080];return 0;
            }
            if(argc==4&&std::string(argv[2])=="--explosion-audit") {
                [renderer visitJeep];bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                auto& world=*renderer->jeepWorld;
                for(unsigned i=0;i<90;++i)world.step(*renderer->physicsPreview,{});
                auto& jeep=*world.jeeps.front();const auto root=world.modelWorld(jeep.modelIndex,0);
                auto eye=bf::originalTransformPoint(root,{-11,4,-14}),target=bf::originalTransformPoint(root,{0,1,0});
                renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,target));
                auto file=[&](const char* suffix){return [NSString stringWithUTF8String:(std::string(argv[3])+suffix).c_str()];};
                [renderer snapshot:file("-before.png") width:1920 height:1080];
                auto& armor=jeep.physics.armor.at(0);armor.damage(armor.hitpoints,true);
                const unsigned captures[]={3,9,30,90,180};unsigned last=0;
                for(unsigned tick:captures) {
                    for(;last<tick;++last){world.step(*renderer->physicsPreview,{});bf::demand(bool(renderer->particles),"Particle update failed");renderer->particles->sprites(*renderer->snapshotCamera);}
                    bf::demand(renderer->particles&&renderer->particleProblem.empty(),"Particle fixture failed");
                    std::cout<<"explosion_tick="<<tick<<" particles="<<renderer->particles->activeParticles()<<" emitters="<<renderer->particles->activeEmitters()<<'\n';
                    [renderer snapshot:file(("-"+std::to_string(tick)+".png").c_str()) width:1920 height:1080];
                }
                return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--hud-snapshot"||std::string(argv[2])=="--map-snapshot"||std::string(argv[2])=="--vehicle-hud-snapshot")) {
                [renderer togglePhysicsPreview];bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                if(std::string(argv[2])=="--vehicle-hud-snapshot"){
                    [renderer visitJeep];auto& world=*renderer->jeepWorld;auto& j=*world.jeeps.front();
                    renderer->physicsPreview->respawn(world.modelWorld(j.modelIndex,j.physics.graph.model.find("willyentry")),{0,0,0});
                    bf::JeepLiveInput in;in.use=true;world.step(*renderer->physicsPreview,in);bf::demand(world.driving(),"HUD fixture failed to enter jeep");
                    j.physics.armor.at(0).damage(5.f,true);
                }
                renderer->physicsPreview->damage(10.f);
                renderer->gameplayMap.fullscreen=std::string(argv[2])=="--map-snapshot";
                for(unsigned i=0;i<30;++i){renderer->jeepWorld->step(*renderer->physicsPreview,{});[renderer updateSpawnMenu:1.f/30];}
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]] width:1920 height:1080];return 0;
            }
            if(argc==5&&std::string(argv[2])=="--vehicle-damage-audit") {
                const std::string name=bf::canonical(argv[3]);[renderer visitVehicle:name];
                bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                auto& world=*renderer->jeepWorld;const auto& vehicles=renderer->vehicleModels.vehicles;
                auto it=std::find_if(vehicles.begin(),vehicles.end(),[&](const auto& v){return v.name==name;});
                bf::demand(it!=vehicles.end()&&!it->destroyedRender.empty(),"No authored destroyed render for selected vehicle");
                const auto model=size_t(it-vehicles.begin());const auto& alternate=it->destroyedRender.front();
                auto& armor=world.dynamics(model).armor.at(alternate.armorNode);
                const auto pose=world.modelWorld(model,alternate.lodNode);
                const auto eye=bf::originalTransformPoint(pose,{12,6,-13});
                renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,pose.columns[3].xyz));
                renderer->spawnMenu.visible=false;
                bf::demand(!world.modelDestroyed(model,alternate.armorNode),"Vehicle already destroyed");
                NSString* prefix=[NSString stringWithUTF8String:argv[4]];
                [renderer snapshot:[prefix stringByAppendingString:@"-intact.png"] width:1280 height:720];
                armor.damage(armor.hitpoints,true);
                bf::demand(world.modelDestroyed(model,alternate.armorNode)&&!world.modelRemoved(model),"Vehicle did not enter wreck state");
                [renderer snapshot:[prefix stringByAppendingString:@"-destroyed.png"] width:1280 height:720];
                for(const auto& node:alternate.nodes)if(!node.mesh.empty())std::cout<<"wreck_mesh="<<node.mesh<<'\n';
                std::cout<<"PASS "<<name<<" switched from intact to its authored destroyed render in Metal\n";return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--wreck-snapshot"||std::string(argv[2])=="--wreck-fade-snapshot")) {
                // Rendering fixture: collision and queued damage are tested by
                // the native world probes; this isolates zero-health LOD/fade.
                [renderer visitJeep];bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                auto& world=*renderer->jeepWorld;
                for(unsigned i=0;i<90;++i)world.step(*renderer->physicsPreview,{});
                auto& a=world.jeeps.front()->physics.armor.at(0);a.damage(a.hitpoints,true);
                bf::demand(a.destroyed,"Wreck rendering fixture remained intact");
                if(std::string(argv[2])=="--wreck-fade-snapshot")for(unsigned i=0;i<270;++i)world.step(*renderer->physicsPreview,{});
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]]];return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--death-snapshot"||std::string(argv[2])=="--respawn-snapshot")) {
                [renderer visitJeep];bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                auto& world=*renderer->jeepWorld;auto& soldier=*renderer->physicsPreview;
                for(unsigned i=0;i<60;++i){world.step(soldier,{});soldier.visualUpdate(1.f/30);}
                soldier.damage(soldier.obstacleArmor()->hitpoints);
                for(unsigned i=0;i<60;++i){world.step(soldier,{});soldier.visualUpdate(1.f/30);world.playerCamera(soldier);}
                bf::demand(soldier.dead()&&world.deathCameraActive()&&soldier.stoppedReason().empty(),"Death snapshot paused");
                if(std::string(argv[2])=="--respawn-snapshot") {
                    bf::demand(world.chooseSpawnGroup(1),"Snapshot spawn rejected");
                    for(unsigned i=0;i<1000&&soldier.dead();++i){world.step(soldier,{});soldier.visualUpdate(1.f/30);}
                    bf::demand(!soldier.dead()&&world.respawns()==1,"Snapshot failed to respawn");
                }
                std::cout<<"death="<<soldier.dead()<<" respawns="<<world.respawns()<<" world_frames="<<world.frames()<<" audio_problem="<<renderer->audioProblem<<'\n';
                bf::demand(renderer->audioProblem.empty(),"Gameplay audio load failed");
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]]];return 0;
            }
            if(argc==4&&std::string(argv[2])=="--crosshair-snapshot") {
                [renderer visitJeep];bf::demand(bool(renderer->physicsPreview),renderer->previewProblem.c_str());
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]]];return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--jeep-live-snapshot"||std::string(argv[2])=="--jeep-drive-snapshot"||std::string(argv[2])=="--jeep-passenger-snapshot"||std::string(argv[2])=="--jeep-dust-snapshot")) {
                [renderer visitJeep];bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                auto& world=*renderer->jeepWorld;auto& j=*world.jeeps.front();
                auto origin=bf::originalTransformPoint(j.physics.graph.nodes[0]->object.worldTransform(),bf::V3{-1.2f,0,-1});
                origin.y=renderer->terrain.facetedCollisionSurfaceAt(origin.x,origin.z).height+1;
                // Keep the living actor, its items and the world's already
                // bound identities; only relocate it beside the entry point.
                renderer->physicsPreview->relocateLiving(bf::placementTransform(origin,{0,0,0}));
                for(unsigned i=0;i<90;++i)world.step(*renderer->physicsPreview,{});
                bf::JeepLiveInput input;input.use=true;world.step(*renderer->physicsPreview,input);
                bf::demand(world.driving(),"Snapshot could not enter Willy");
                if(std::string(argv[2])=="--jeep-passenger-snapshot") {
                    input={};input.seat=2;world.step(*renderer->physicsPreview,input);
                    bf::demand(world.seatNumber()==2,"Snapshot could not switch to passenger");
                }
                const bool dustAudit=std::string(argv[2])=="--jeep-dust-snapshot";
                if(std::string(argv[2])=="--jeep-drive-snapshot"||dustAudit) {
                    // Reverse away from the sandbags at this authored spawn
                    // so the dust fixture can observe moving tyres.
                    input.use=false;input.soldier.forward=dustAudit?-1:1;
                    size_t sprites=0,nearby=0;
                    for(unsigned i=0;i<90;++i){
                        world.step(*renderer->physicsPreview,input);
                        if(dustAudit){
                            const auto root=j.physics.graph.nodes[0]->object.worldTransform();
                            auto eye=bf::originalTransformPoint(root,bf::V3{5,2.5f,-5});
                            auto target=bf::originalTransformPoint(root,bf::V3{0,.5f,-1});
                            renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,target));
                            bf::demand(bool(renderer->particles),renderer->particleProblem.c_str());
                            // Advance the same particle render generation as
                            // a presented frame, without writing90 screenshots.
                            const auto visible=renderer->particles->sprites(*renderer->snapshotCamera);
                            nearby=0;
                            for(const auto& sprite:visible)if(simd_length_squared(sprite.center-root.columns[3].xyz)<225)++nearby;
                            sprites+=nearby;
                            if(i>=30&&nearby>=8&&simd_length_squared(j.physics.body.linear.velocity)>.25f)break;
                        }
                    }
                    if(dustAudit){bf::demand(sprites>0&&nearby>0,"Live wheel contact path produced no nearby visible dust");std::cout<<"PASS live wheel dust sprites="<<sprites<<" final_nearby="<<nearby<<'\n';}
                }
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]]];return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--aa-airburst-snapshot"||std::string(argv[2])=="--sherman-fire-snapshot")) {
                const bool aa=std::string(argv[2])=="--aa-airburst-snapshot";
                const std::string name=aa?"aa_allies":"sherman",gun=aa?"aa_allies_gunbarrel":"shermangunbarrel";
                [renderer visitVehicle:name];bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                auto& world=*renderer->jeepWorld;
                auto model=std::find_if(renderer->vehicleModels.vehicles.begin(),renderer->vehicleModels.vehicles.end(),[&](const auto& m){return m.name==name;});
                bf::demand(model!=renderer->vehicleModels.vehicles.end(),"Missing weapon render fixture");
                if(!aa){auto second=std::find_if(model+1,renderer->vehicleModels.vehicles.end(),[&](const auto& m){return m.name==name;});if(second!=renderer->vehicleModels.vehicles.end())model=second;}
                size_t index=size_t(model-renderer->vehicleModels.vehicles.begin());auto& body=world.dynamics(index);
                for(unsigned i=0;i<90;++i)world.step(*renderer->physicsPreview,{});
                auto entry=bf::vehicleEntryPoint(body.graph,0);bf::demand(entry.has_value(),"Missing weapon fixture entry");
                renderer->physicsPreview->respawn(world.modelWorld(index,*entry),{0,0,0});
                bf::JeepLiveInput input;input.use=true;world.step(*renderer->physicsPreview,input);
                bf::demand(world.drivenModel()==index,"Weapon render fixture failed to enter");
                auto barrel=std::find_if(model->nodes.begin(),model->nodes.end(),[&](const auto& n){return n.name==gun;});
                bf::demand(barrel!=model->nodes.end(),"Weapon render fixture barrel missing");size_t barrelIndex=size_t(barrel-model->nodes.begin());
                if(aa)for(unsigned n=0;n<90&&world.modelWorld(index,barrelIndex).columns[2].y<.9f;++n){input={};input.soldier.mouseY=-1;world.step(*renderer->physicsPreview,input);}
                world.step(*renderer->physicsPreview,{});auto before=world.vehicleExplosions();
                std::optional<bf::V3> burstPosition;auto present=world.weaponEvent;
                if(aa)world.weaponEvent=[&](const bf::VehicleWeaponEvent& event){
                    if(event.kind==bf::VehicleWeaponEvent::Kind::EndEffect)burstPosition=event.world.columns[3].xyz;
                    if(present)present(event);
                };
                input={};input.fire=true;world.step(*renderer->physicsPreview,input);
                bf::demand(world.weaponShots()==1,"Weapon render fixture did not fire exactly once");
                if(aa){for(unsigned n=0;n<60&&world.vehicleExplosions()==before;++n)world.step(*renderer->physicsPreview,{});
                    world.weaponEvent=present;
                    bf::demand(world.vehicleExplosions()==before+1&&world.projectileImpacts()==0&&burstPosition,"AA render fixture failed timed airburst");
                    // Explicit observer fixture makes the actual distant burst
                    // inspectable; gameplay camera/aim remains untouched.
                    renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(*burstPosition+bf::V3{20,5,-40},*burstPosition));
                }else{
                    auto pose=world.modelWorld(index,barrelIndex);auto center=pose.columns[3].xyz;
                    auto eye=center+pose.columns[0].xyz*10+bf::V3{0,3,0}+pose.columns[2].xyz*8;
                    auto target=center+pose.columns[2].xyz*3;
                    renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,target));
                }
                // Authored flak smoke size remains zero until 7% of its
                // 1.5..1.8s life; capture after that stage, not only the flash.
                // Advance the established particle birth/render clock too;
                // simulation-only steps intentionally keep new particles age0.
                if(renderer->particles)renderer->particles->sprites(*renderer->snapshotCamera);
                for(unsigned n=0;n<(aa?10u:2u);++n){world.step(*renderer->physicsPreview,{});
                    if(renderer->particles)renderer->particles->sprites(*renderer->snapshotCamera);}
                bf::demand(renderer->particleProblem.empty()&&renderer->particles&&renderer->particles->activeParticles()>0,"Weapon particles missing from render fixture");
                [renderer updateSpawnMenu:1];[renderer snapshot:[NSString stringWithUTF8String:argv[3]] width:1920 height:1080];
                std::cout<<"PASS "<<name<<" native weapon particles="<<renderer->particles->activeParticles()<<" airbursts="<<world.vehicleExplosions()-before<<'\n';return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--defgun-snapshot"||std::string(argv[2])=="--defgun-aim-snapshot")) {
                const bool fire=std::string(argv[2])=="--defgun-snapshot";
                [renderer visitVehicle:std::string("defgun")];bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                auto& world=*renderer->jeepWorld;auto mount=std::find_if(world.mounts.begin(),world.mounts.end(),[](const auto& m){return m->physics.graph.model.name=="defgun";});
                bf::demand(mount!=world.mounts.end(),"No coastal gun fixture");auto& gun=**mount;
                auto entry=bf::vehicleEntryPoint(gun.physics.graph,0);bf::demand(entry.has_value(),"No coastal gun entry");
                renderer->physicsPreview->respawn(world.modelWorld(gun.modelIndex,*entry),{0,0,0});
                bf::JeepLiveInput input;input.use=true;world.step(*renderer->physicsPreview,input);
                bf::demand(world.drivenModel()==gun.modelIndex,"Coastal gun fixture failed to enter");
                input={};input.fire=fire;world.step(*renderer->physicsPreview,input);
                for(unsigned i=0;i<3;++i)world.step(*renderer->physicsPreview,{});
                bf::demand(world.weaponShots()==size_t(fire)&&renderer->particleProblem.empty(),"Coastal gun fire/effect fixture failed");
                std::cout<<"defgun_shots="<<world.weaponShots()<<" camera_seatless="<<gun.positions.front().definition.seatless<<'\n';
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]] width:1920 height:1080];return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--sherman-track-snapshot"||std::string(argv[2])=="--m3a1-track-snapshot")) {
                const std::string name=std::string(argv[2])=="--sherman-track-snapshot"?"sherman":"m3a1";
                [renderer visitVehicle:name];bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                auto vehicle=std::find_if(renderer->vehicleModels.vehicles.begin(),renderer->vehicleModels.vehicles.end(),[&](const auto& v){return v.name==name;});
                bf::demand(vehicle!=renderer->vehicleModels.vehicles.end(),"Map has no tracked vehicle fixture");
                // Wake's first Sherman is beside a building; use the second
                // instance with an opposite-side rear camera for clear belts.
                if(name=="sherman") {
                    auto next=std::find_if(std::next(vehicle),renderer->vehicleModels.vehicles.end(),[&](const auto& v){return v.name==name;});
                    if(next!=renderer->vehicleModels.vehicles.end())vehicle=next;
                }
                size_t model=size_t(vehicle-renderer->vehicleModels.vehicles.begin());
                for(unsigned tick=0;tick<240;++tick)renderer->jeepWorld->step(*renderer->physicsPreview,{});
                auto root=renderer->jeepWorld->modelWorld(model,0);
                auto eye=bf::originalTransformPoint(root,name=="sherman"?bf::V3{5,2.2f,-7}:bf::V3{-5,1.7f,-5});
                auto target=bf::originalTransformPoint(root,bf::V3{0,.3f,0});
                renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,target));
                size_t active=0;for(const auto& [key,track]:renderer->vehicleTracks)if(key.first==model){++active;bf::demand(track.animation->visualUpdates==0,"Track fixture advanced texture phase");}
                bf::demand(active>0,"Track render fixture has no skeletal batches");
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]] width:1920 height:1080];
                for(const auto& [key,track]:renderer->vehicleTracks)bf::demand(track.animation->visualUpdates==0,"Snapshot advanced track texture phase");
                std::cout<<"PASS "<<name<<" live suspension track snapshot instances="<<active<<" texture_phase_updates=0\n";return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--vehicle-snapshot"||std::string(argv[2])=="--jeep-suspension-snapshot")) {
                auto vehicle=std::find_if(renderer->vehicleModels.vehicles.begin(),renderer->vehicleModels.vehicles.end(),[](const auto& v){return v.name=="willy";});
                bf::demand(vehicle!=renderer->vehicleModels.vehicles.end(),"Map has no Willy model");
                if(std::string(argv[2])=="--jeep-suspension-snapshot") {
                    bf::JeepTerrainTrial trial(*vehicle,renderer->vehicleModels.meshes,renderer->terrain,renderer->contactProfile.materials);
                    for(unsigned i=0;i<900;++i)trial.step();
                    vehicle->world=trial.graph.nodes.front()->object.worldTransform();
                    for(size_t i=1;i<vehicle->nodes.size();++i)vehicle->nodes[i].relative=trial.graph.nodes[i]->object.relativeTransform();
                    vehicle->updateTransforms();
                }
                auto origin=bf::originalTransformPoint(vehicle->world,{-4,0,-5});
                renderer->walking=true;renderer->player.feet=origin;
                auto eye=origin+float3{0,renderer->player.eyeHeight(),0};
                auto target=vehicle->world.columns[3].xyz+float3{0,.4f,0},direction=target-eye;
                renderer->yaw=std::atan2(direction.x,direction.z);
                renderer->pitch=std::atan2(direction.y,std::hypot(direction.x,direction.z));
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]]];return 0;
            }
            if(argc==4&&std::string(argv[2])=="--parachute-snapshot") {
                [renderer togglePhysicsPreview];bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                auto& soldier=*renderer->physicsPreview;auto position=soldier.state().object.worldPosition()+bf::V3{0,100,0};
                soldier.respawn(bf::placementTransform(position,bf::V3{0,0,0}),bf::V3{0,-9,0});
                soldier.stepInput({});bf::SoldierPreviewInput open;open.parachute=true;soldier.stepInput(open);
                for(unsigned n=0;n<90;++n){soldier.stepInput({});soldier.visualUpdate(1.f/30);}
                bf::demand(soldier.parachuteOpen()&&!soldier.dead(),"Parachute snapshot did not deploy");
                auto target=soldier.state().object.worldPosition()+bf::V3{0,7,0};
                renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(target+bf::V3{18,4,-25},target));
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]] width:1280 height:900];
                std::cout<<"Parachute snapshot: authored AnimatedBundle/skin, external view, state="<<soldier.parachuteAnimation()->name()<<"\n";return 0;
            }
            if(argc==4&&std::string(argv[2])=="--boat-ladder-snapshot") {
                [renderer togglePhysicsPreview];bf::demand(bool(renderer->jeepWorld),renderer->previewProblem.c_str());
                auto& world=*renderer->jeepWorld;auto& soldier=*renderer->physicsPreview;
                std::optional<std::pair<size_t,size_t>> selected;
                for(size_t m=0;m<renderer->vehicleModels.vehicles.size()&&!selected;++m) {
                    const auto& model=renderer->vehicleModels.vehicles[m];
                    for(size_t n=0;n<model.nodes.size();++n) {
                        if(model.nodes[n].collisionGroups&4){selected={{m,n}};break;}
                    }
                }
                bf::demand(bool(selected),"Map has no retained vehicle ladder");
                auto& graph=world.dynamics(selected->first).graph;auto* mesh=graph.geometryMesh(selected->second);
                bf::demand(mesh,"Vehicle ladder fixture has no original bounds");
                auto start=world.modelWorld(selected->first,selected->second);
                start.columns[3].xyz=bf::originalTransformPoint(start,{(mesh->bounds.minimum.x+mesh->bounds.maximum.x)*.5f,mesh->bounds.minimum.y+1.3f,-1.1f});
                soldier.respawn(start,{0,0,0});unsigned climbingTicks=0;
                for(unsigned tick=0;tick<120&&climbingTicks<5;++tick) {
                    bf::JeepLiveInput input;input.soldier.forward=1;world.step(soldier,input);soldier.visualUpdate(1.f/30);
                    if(soldier.lowerAnimation()->flags()&16)++climbingTicks;
                    // Exercise the normal display phase while the full world
                    // and ship physics run; the offscreen encode is pose-only.
                    world.finishCameraFrame(1.f/30);
                }
                bf::demand(climbingTicks==5&&soldier.stoppedReason().empty()&&!soldier.dead(),"Live boat ladder fixture failed to climb");
                [renderer updateSpawnMenu:1];
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]] width:1920 height:1080];
                std::cout<<"PASS full-world boat ladder "<<graph.model.name<<'/'<<graph.model.nodes[selected->second].name
                    <<" climbing_ticks="<<climbingTicks<<" state="<<soldier.lowerAnimation()->name()<<'\n';return 0;
            }
            if((argc==4&&(std::string(argv[2])=="--ladder-preview-snapshot"||std::string(argv[2])=="--ladder-top-snapshot"))||
                (argc==3&&std::string(argv[2])=="--ladder-preview")) {
                auto i=std::find_if(renderer->scene.instances.begin(),renderer->scene.instances.end(),[](const auto& instance){return instance.ladder&&instance.object=="ladder_10m";});
                bf::demand(i!=renderer->scene.instances.end(),"Map has no supported tower ladder fixture");
                auto& mesh=renderer->scene.meshes.at(i->mesh);auto direction=i->matrix.columns[2].xyz;
                auto origin=bf::originalTransformPoint(i->matrix,{0,mesh.bounds.minimum.y+1.5f,-2});
                origin.y=std::max(origin.y,terrain.facetedCollisionSurfaceAt(origin.x,origin.z).height+1);
                renderer->physicsPreview=std::make_unique<bf::SoldierPreview>(renderer->terrain,renderer->scene,renderer->contactProfile.materials,
                    renderer->previewSettings.mass,renderer->previewSettings.drag,origin,&renderer->landAnimations.definitions,&renderer->poseCameras,std::atan2(direction.x,direction.z),&renderer->lookLimits,true);
                if(argc==4) {
                    auto& preview=*renderer->physicsPreview;bool top=std::string(argv[2])=="--ladder-top-snapshot",entered=false;unsigned climbingTicks=0;
                    for(unsigned tick=0;tick<400;++tick) {
                        bf::SoldierPreviewInput in;in.forward=tick<30?0:1;
                        preview.stepInput(in);preview.visualUpdate(1.0f/60);preview.visualUpdate(1.0f/60);
                        bool climbing=(preview.lowerAnimation()->flags()&16)!=0;entered|=climbing;if(climbing)++climbingTicks;
                        if((!top&&climbingTicks==25)||(top&&entered&&!climbing))break;
                    }
                    bf::demand(entered&&preview.stoppedReason().empty(),"Ladder snapshot failed to climb");
                    auto pos=preview.state().physics.position;std::cout<<"Ladder capture: position="<<pos.x<<'/'<<pos.y<<'/'<<pos.z<<" state="<<preview.lowerAnimation()->name()<<'\n';
                    [renderer snapshot:[NSString stringWithUTF8String:argv[3]]];return 0;
                }
            }
            if(argc==4&&std::string(argv[2])=="--sea-horizon-snapshot") {
                renderer->walking=true;
                renderer->yaw=3.14159265f;renderer->pitch=-.12f;
                NSString* prefix=[NSString stringWithUTF8String:argv[3]];
                for(int height:{2,100,220}) {
                    renderer->player.feet={terrain.worldSize*.5f,terrain.waterLevel+float(height)-renderer->player.eyeHeight(),32.f};
                    [renderer snapshot:[prefix stringByAppendingFormat:@"-%dm.png",height] width:1280 height:720];
                }
                return 0;
            }
            if(argc==4&&std::string(argv[2])=="--terrain-draw-check"){
                [renderer toggleWalking];
                auditTerrainDraws(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;
            }
            if(argc==4&&std::string(argv[2])=="--water-light-audit") {
                if(renderer->waterAppearance.bfv){auditBfvWater(renderer,[NSString stringWithUTF8String:argv[3]]);return 0;}
                // Same real-asset scene/camera/clock, with only the recovered
                // additive pass changed. This is a native GPU integration test.
                bf::demand(renderer->waterAppearance.specularEnabled,"Map does not request water sunlight");
                bf::demand(terrain.facetedCollisionSurfaceAt(128,128).height<terrain.waterLevel-4,"Expected deep-water audit point");
                renderer->walking=true;renderer->player.feet={128,terrain.waterLevel+1.5f-renderer->player.eyeHeight(),128};
                auto light=renderer->waterAppearance.light;renderer->yaw=std::atan2(light.x,light.z);renderer->pitch=-.12f;
                renderer->waterScroll.advance(5,renderer->waterAppearance);
                NSString* prefix=[NSString stringWithUTF8String:argv[3]];
                NSString* base=[prefix stringByAppendingString:@"-base.png"],*lit=[prefix stringByAppendingString:@"-sunlight.png"];
                renderer->waterAppearance.specularEnabled=false;[renderer snapshot:base];
                renderer->waterAppearance.specularEnabled=true;[renderer snapshot:lit];
                auto a=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:base]];
                auto b=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:lit]];
                bf::demand(a&&b&&a.bitsPerPixel==32&&b.bitsPerPixel==32&&a.pixelsWide==b.pixelsWide&&a.pixelsHigh==b.pixelsHigh,"Invalid water audit capture");
                size_t changed=0,darkened=0;unsigned maxChange=0;
                for(NSInteger y=0;y<a.pixelsHigh;++y)for(NSInteger x=0;x<a.pixelsWide;++x) {
                    auto p=a.bitmapData+y*a.bytesPerRow+x*4,q=b.bitmapData+y*b.bytesPerRow+x*4;bool different=false,lower=false;
                    for(unsigned c=0;c<3;++c){different|=p[c]!=q[c];lower|=q[c]<p[c];maxChange=std::max(maxChange,unsigned(std::abs(int(q[c])-int(p[c]))));}
                    changed+=different;darkened+=lower;
                }
                std::cout<<"Water sunlight GPU audit: changed_pixels="<<changed<<" darkened_pixels="<<darkened<<" max_channel_add="<<maxChange<<'\n';
                bf::demand(changed>100&&darkened==0,"Water sunlight pass did not add visible light");return 0;
            }
            if(argc==4&&(std::string(argv[2])=="--swim-preview-snapshot"||std::string(argv[2])=="--shore-preview-snapshot")) {
                // Fixed clear Wake shore used by the real-asset swim audit.
                bf::V3 origin={1464,0,576};origin.y=terrain.facetedCollisionSurfaceAt(origin.x,origin.z).height+1;
                renderer->physicsPreview=std::make_unique<bf::SoldierPreview>(renderer->terrain,renderer->scene,renderer->contactProfile.materials,
                    renderer->previewSettings.mass,renderer->previewSettings.drag,origin,&renderer->landAnimations.definitions,&renderer->poseCameras,-1.57f,&renderer->lookLimits,true);
                auto& preview=*renderer->physicsPreview;bool swim=std::string(argv[2])=="--swim-preview-snapshot";
                for(unsigned i=0;i<(swim?600u:180u);++i){bf::SoldierPreviewInput in;in.forward=i<(swim?492u:150u)?1:0;in.mouseY=i==(swim?599u:179u)?5:0;
                    preview.stepInput(in);preview.visualUpdate(1.0f/60);preview.visualUpdate(1.0f/60);renderer->waterScroll.advance(1.0f/30,renderer->waterAppearance);}
                bf::demand(preview.stoppedReason().empty(),"Water preview paused");if(swim)bf::demand(preview.lowerAnimation()->name()=="Lb_Floating","Swimming snapshot did not reach floating");
                auto p=preview.state().physics.position;std::cout<<"Water preview: frames="<<preview.frames()<<" position="<<p.x<<'/'<<p.y<<'/'<<p.z<<" state="<<preview.lowerAnimation()->name()<<" immersion="<<preview.state().underWater<<'\n';
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]]];return 0;
            }
            if (argc==4 && (std::string(argv[2])=="--snapshot" || std::string(argv[2])=="--ground-snapshot" || std::string(argv[2])=="--physics-preview-snapshot" || std::string(argv[2])=="--jump-preview-snapshot" || std::string(argv[2])=="--crouch-preview-snapshot"||std::string(argv[2])=="--prone-preview-snapshot")) {
                if(std::string(argv[2])=="--ground-snapshot")[renderer toggleWalking];
                if(std::string(argv[2])=="--physics-preview-snapshot"||std::string(argv[2])=="--jump-preview-snapshot"||std::string(argv[2])=="--crouch-preview-snapshot"||std::string(argv[2])=="--prone-preview-snapshot") {
                    [renderer togglePhysicsPreview];bf::demand(bool(renderer->physicsPreview),renderer->previewProblem.c_str());
                    auto& preview=*renderer->physicsPreview;
                    for(unsigned i=0;i<120;++i){bf::SoldierPreviewInput in;in.forward=i<90?1:0;preview.stepInput(in);preview.visualUpdate(1.0f/30);}
                    auto p=preview.state().physics.position;
                    std::cout<<"Standing integration preview: frames="<<preview.frames()<<" position="<<p.x<<'/'<<p.y<<'/'<<p.z
                        <<" object contacts="<<preview.objectContacts()<<" terrain contacts="<<preview.terrainContacts()<<" paused="<<preview.stoppedReason()<<'\n';
                    bf::demand(preview.frames()==120&&preview.stoppedReason().empty(),"Preview did not complete the requested frames");
                    if(std::string(argv[2])=="--crouch-preview-snapshot") {
                        for(unsigned i=0;i<30;++i){bf::SoldierPreviewInput in;in.crouch=true;preview.stepInput(in);preview.visualUpdate(1.0f/30);}
                        std::cout<<"Crouch preview: pose="<<preview.pose()<<" camera_y="<<preview.cameraOffset().y
                            <<" state="<<preview.lowerAnimation()->name()<<'\n';
                        bf::demand(preview.pose()==1&&std::fabs(preview.cameraOffset().y-.12f)<.00001f&&preview.stoppedReason().empty(),"Crouch preview did not settle");
                    }
                    if(std::string(argv[2])=="--prone-preview-snapshot") {
                        bool turnSeen=false;
                        for(unsigned i=0;i<150;++i) {
                            bf::SoldierPreviewInput in;in.prone=i==0;in.mouseX=i>=60&&i<100?1:0;in.mouseY=i==110?-2:0;
                            preview.stepInput(in);preview.visualUpdate(1.0f/30);
                            turnSeen|=preview.lowerAnimation()->name()=="Lb_LieTurnRight";
                        }
                        auto camera=preview.cameraWorld();
                        std::cout<<"Prone preview: pose="<<preview.pose()<<" turn_seen="<<turnSeen<<" head_yaw="<<preview.look().yaw
                            <<" pitch="<<preview.look().pitch<<" camera_y="<<camera.columns[3].y<<" up="<<camera.columns[1].x<<'/'<<camera.columns[1].y<<'/'<<camera.columns[1].z
                            <<" state="<<preview.lowerAnimation()->name()<<'\n';
                        bf::demand(preview.pose()==2&&turnSeen&&preview.stoppedReason().empty(),"Prone turning preview did not complete");
                    }
                    if(std::string(argv[2])=="--jump-preview-snapshot") {
                        float before=preview.state().physics.position.y;
                        for(unsigned i=0;i<8;++i){bf::SoldierPreviewInput in;in.jump=i==0;preview.stepInput(in);preview.visualUpdate(1.0f/30);}
                        float rise=preview.state().physics.position.y-before;
                        std::cout<<"Jump preview: jumps="<<preview.jumps()<<" rise="<<rise<<" state="<<preview.lowerAnimation()->name()<<'\n';
                        bf::demand(preview.jumps()==1&&rise>.5f&&preview.stoppedReason().empty(),"Jump preview did not take off");
                    }
                }
                [renderer snapshot:[NSString stringWithUTF8String:argv[3]]]; return 0;
            }
            bool previewStart=argc==3&&std::string(argv[2])=="--physics-preview";
            bool ladderStart=argc==3&&std::string(argv[2])=="--ladder-preview";
            bool vehicleStart=argc==3&&std::string(argv[2])=="--vehicle-preview";
            bool planeStart=argc==3&&std::string(argv[2])=="--plane-preview";
            if (argc!=1 && argc!=2&&!encounterStart&&!rosterStart&&!previewStart&&!ladderStart&&!vehicleStart&&!planeStart) throw std::runtime_error("Usage: bfview [LEVEL.rfa] [--play-wake-round | --play-wake-objective | --play-infantry | --infantry-encounter | --physics-preview | --ladder-preview | --vehicle-preview | --snapshot/--ground-snapshot/--physics-preview-snapshot/--jump-preview-snapshot/--crouch-preview-snapshot/--prone-preview-snapshot/--shore-preview-snapshot/--swim-preview-snapshot/--ladder-preview-snapshot/--ladder-top-snapshot/--vehicle-snapshot/--jeep-suspension-snapshot OUTPUT.png | --water-light-audit OUTPUT_PREFIX]");
            auto app=[NSApplication sharedApplication]; [app setActivationPolicy:NSApplicationActivationPolicyRegular];
            // Both AppKit delegate properties are weak. Focus notifications
            // must keep reaching the view for the entire application run.
            __attribute__((objc_precise_lifetime)) AppDelegate* delegate=[AppDelegate new]; app.delegate=delegate;
            auto menu=[NSMenu new]; auto item=[NSMenuItem new]; [menu addItem:item];
            auto submenu=[NSMenu new];
            if(argc==1 && hasSetupHelper()){
                const auto& data=menuGame->dataDirectory();
                delegate.gameData=[NSString stringWithUTF8String:data.c_str()];
                [submenu addItemWithTitle:@"Import Games…" action:@selector(importGames:) keyEquivalent:@""].target=delegate;
                [submenu addItemWithTitle:@"Install Mods…" action:@selector(installMods:) keyEquivalent:@""].target=delegate;
                [submenu addItemWithTitle:@"Check for Updates…" action:@selector(checkUpdates:) keyEquivalent:@""].target=delegate;
                [submenu addItem:[NSMenuItem separatorItem]];
            }
            [submenu addItemWithTitle:@"Quit OpenBF42 Client" action:@selector(terminate:) keyEquivalent:@"q"];
            item.submenu=submenu; app.mainMenu=menu;
            delegate.window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,1200,820) styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable|NSWindowStyleMaskMiniaturizable backing:NSBackingStoreBuffered defer:NO];
            delegate.window.collectionBehavior|=NSWindowCollectionBehaviorFullScreenPrimary;
            delegate.window.delegate=delegate;
            delegate.window.title=@"OpenBF42 Client";
            auto view=[[TerrainView alloc] initWithFrame:NSMakeRect(0,0,1200,820) device:renderer->device];
            view.colorPixelFormat=MTLPixelFormatRGBA8Unorm; view.depthStencilPixelFormat=MTLPixelFormatDepth32Float;
            view.clearColor=MTLClearColorMake(0.55,0.70,0.78,1); view.preferredFramesPerSecond=60;
            view.renderer=renderer; view.delegate=renderer; delegate.window.contentView=view;
            [menu addItemWithTitle:@"Game" action:nil keyEquivalent:@""].submenu=[view gameMenu];
            [view bindDeploymentControls];
            [delegate.window center]; [delegate.window makeKeyAndOrderFront:nil]; [delegate.window makeFirstResponder:view];
            delegate.window.acceptsMouseMovedEvents=YES;
            if(objectiveStart)[view playObjective:nil];else if(playEncounter)[view playInfantry:nil];else if(encounterStart)[view watchInfantry:nil];else if(previewStart)[renderer togglePhysicsPreview];else if(vehicleStart)[renderer visitJeep];else if(planeStart)[renderer visitVehicle:std::string("corsair")];else if(!ladderStart&&!menuStartup)[renderer startDeployment];
            if(rosterStart){
                delegate.window.title=@"OpenBF42 Client — Wake bot round";
                delegate.window.subtitle=@"Choose a team, kit and spawn point, then click Done.";
            }
            const BOOL existingProfile=[clientPreferences objectForKey:@"OpenBF42Profiles"]||
                [clientPreferences objectForKey:@"OpenBF42Profile"]||[clientPreferences objectForKey:@"OpenBF42PlayerName"];
            [renderer updateStatus];if(argc==1)[view showStartupMenu];else if(!playEncounter)[view requestMouseCapture];
            renderer=nil;
            std::clog<<"Startup window ready in "<<std::chrono::duration<double>(std::chrono::steady_clock::now()-loadStarted).count()<<"s\n";
            [app activateIgnoringOtherApps:YES];
            if(argc==2&&std::getenv("OPENBF42_AUDIT_WINDOW_FOCUS")){
                __block int result=1;
                [NSTimer scheduledTimerWithTimeInterval:.5 repeats:NO block:^(NSTimer*){
                    try{auditAppKitWindowFocus(view);result=0;}
                    catch(const std::exception& e){std::cerr<<"Error: "<<e.what()<<std::endl;}
                    [app stop:nil];
                    [app postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint
                        modifierFlags:0 timestamp:0 windowNumber:0 context:nil subtype:0 data1:0 data2:0] atStart:NO];
                }];
                [app run];return result;
            }
            if(argc==1 && !std::getenv("OPENBF42_TEST_SILENT")){
                [view checkChangeLogForBuild:[NSBundle.mainBundle.infoDictionary[@"CFBundleVersion"] integerValue] existingProfile:existingProfile];
                if(hasSetupHelper())[delegate checkUpdates:nil];
            }
            [app run];
        } catch (const std::exception& e) {
            std::cerr << "Error: " << e.what() << '\n';
            if (argc==1) { auto alert=[NSAlert new]; alert.messageText=@"Unable to start OpenBF42 Client";
                alert.informativeText=[NSString stringWithFormat:@"%s",e.what()]; [alert runModal]; }
            return 1;
        }
    }
}
#endif
