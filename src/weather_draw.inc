// SPDX-License-Identifier: GPL-3.0-or-later
// The weather each frame (weather.hpp), after the clouds and before the see-through world: the rain
// round the eye, a lightning bolt and its flash, and the sounds. Part of @implementation Renderer.
// After ThatZaliaSGuy's (ZaliaS's) weather for Battlefield 1943 Reborn, used with his permission.
// When the map loads: which weather, and its fog.
- (void)chooseWeatherFor:(const std::string&)level {
    weather=bf::chooseWeather(openbf42WeatherChoice(),arc4random());weatherLook=bf::weatherLook(weather);
    weatherStart=CACurrentMediaTime();weatherFlash=0;thunderAnnounced=-1;boltSeed=0;boltPoints={};lensWet=false;
    cloudWakes={}; // a new map's planes
    [self applyWeatherFog];
    std::cout<<"[weather] "<<level<<": "<<bf::weatherName(weather)<<std::endl;
}
// The map's fog under the weather: nearer and greyer. Again after an online level's own settings are
// laid over the renderer's (client_remote_join.inc). The rest of the world is dimmed as it is drawn
// (weatherDim, in worldFog), so lightmaps, the terrain's own light and soldiers darken too.
- (void)applyWeatherFog {
    const auto light=bf::weatherLight(weatherLook);
    fog.start*=light.fogStart;fog.end*=light.fogEnd;fog.color=bf::greyed(fog.color,light.fogGrey);
}
// The drops on the lens while out in the rain (weather_lens.hpp), gathering over 12 seconds from
// stepping out into it (out of the water, down through the clouds, a new life).
- (void)drawLens:(id<MTLRenderCommandEncoder>)enc width:(float)width height:(float)height {
    if(!lensPipeline||!lensWet)return;
    const double now=CACurrentMediaTime();const float aspect=width/std::max(height,1.f);
    const auto drops=bf::lensDropsNow(aspect,float(now-weatherStart),weatherLook.rain);if(drops.empty())return;
    const struct {simd::float4 size;} frame={{aspect,std::clamp(float((now-lensWetSince)/12),0.f,1.f),0,0}};
    id<MTLBuffer> buffer=[device newBufferWithBytes:drops.data() length:drops.size()*sizeof(simd::float4) options:MTLResourceStorageModeShared];
    [enc setRenderPipelineState:lensPipeline];[enc setDepthStencilState:flashDepthState];[enc setCullMode:MTLCullModeNone];
    [enc setVertexBytes:&frame length:sizeof(frame) atIndex:0];[enc setFragmentBytes:&frame length:sizeof(frame) atIndex:0];
    [enc setVertexBuffer:buffer offset:0 atIndex:1];
    [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:drops.size()];
}
- (void)drawWeather:(id<MTLRenderCommandEncoder>)enc view:(const float4x4&)view projection:(const float4x4&)projection eye:(simd::float3)eye active:(bool)active {
    const double clock=CACurrentMediaTime()-weatherStart;
    const auto strike=active?bf::lightningNear(clock,weatherLook.lightning):bf::LightningStrike{};
    weatherFlash=bf::lightningFlash(strike,clock); // the clouds take it next frame
    const auto camera=bf::originalRigidInverse(view);const simd::float3 right=simd_normalize(camera.columns[0].xyz);
    const simd::float3 toStrike={std::sin(strike.bearing),0,std::cos(strike.bearing)};
    if(strike.any&&strike.start!=thunderAnnounced){ // its thunder, once, after the time the sound takes to come
        thunderAnnounced=strike.start;
        const float far=std::clamp((strike.distance-1000)/6000,0.f,1.f),volume=strike.bolt?1-.55f*far:.6f-.25f*far;
        openbf42Thunder(int(bf::thunderKind(strike)),std::max(0.,bf::thunderDelay(strike.distance)-(clock-strike.start)),volume,simd_dot(toStrike,right));
    }
    const bool covered=jeepWorld&&jeepWorld->driving()&&jeepWorld->firstPersonVehicleCamera(); // in a cockpit or a tank: the rain muffled
    openbf42WeatherAudio(active?weatherLook.rain:0,active?weatherLook.lightning:0,active?weatherLook.wind:0,covered?1.f:0.f);
    const float base=mapCloudDrawing==bf::CloudDrawing::Volumetric?cloudField.bottom():400.f; // no rain above the clouds
    const bool wet=active&&weatherLook.rain>0&&eye.y<base;
    if(wet&&!lensWet)lensWetSince=CACurrentMediaTime(); // the lens starts dry each time
    lensWet=wet;
    if(!active)return;
    const float4x4 viewProjection=projection*view;
    if(weatherLook.rain>0&&rainPipeline&&eye.y<base){
        simd::float2 wind={cloudField.driftX,cloudField.driftZ};wind=simd_length(wind)>1e-4f?simd_normalize(wind):simd::float2{.8f,.6f};
        const float lean=.1f+.45f*weatherLook.wind;
        const simd::float3 fall=simd_normalize(simd::float3{wind.x*lean,-1,wind.y*lean});
        // As light as the map is (dim at night), and lit by the lightning.
        const simd::float3 shade=standardMeshLighting.globalAmbient+standardMeshLighting.ambient+standardMeshLighting.diffuse*.6f;
        const float level=std::clamp(.2126f*shade.x+.7152f*shade.y+.0722f*shade.z,.12f,1.f)*bf::weatherDim(weatherLook);
        const simd::float3 lit=(simd::float3{.55f,.57f,.6f}+fog.color*.45f)*level+simd::float3{.6f,.65f,.8f}*weatherFlash;
        struct {float4x4 viewProjection;simd::float4 eye,fall,colour,box;} frame={viewProjection,{eye.x,eye.y,eye.z,float(clock)},
            {fall.x,fall.y,fall.z,.5f},{lit.x,lit.y,lit.z,.2f+.2f*weatherLook.rain},{18,12,weatherLook.rain,1.2f}};
        [enc setRenderPipelineState:rainPipeline];[enc setDepthStencilState:transparentDepthState];[enc setCullMode:MTLCullModeNone];
        [enc setVertexBytes:&frame length:sizeof(frame) atIndex:0];[enc setFragmentBytes:&frame length:sizeof(frame) atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:6000];
    }
    if(strike.any&&strike.bolt&&weatherFlash>.02f){ // the bolt: a white core in a blue glow, from the cloud base into the ground
        if(boltSeed!=strike.seed){
            boltSeed=strike.seed;const simd::float3 at=eye+toStrike*strike.distance;
            const float lean=(float(strike.seed&255)/255-.5f)*120;
            boltPoints=bf::boltPath({at.x,base+30,at.z},{at.x+lean,terrain.waterLevel-60,at.z-lean*.5f},strike.seed);
        }
        // Past the view's far plane it would not be drawn: brought nearer, as large as it looks, within it.
        const float reach=std::max(1.f,strike.distance),pull=std::min(1.f,.92f*fog.viewDistance/reach);
        std::vector<HudVertex> ribbon;ribbon.reserve(boltPoints.segments.size()*12);
        auto band=[&](float wide,simd::float4 colour){
            for(size_t i=0;i<boltPoints.segments.size();++i){
                const auto [ia,ib]=boltPoints.segments[i];
                const simd::float3 a=eye+(boltPoints.points[ia]-eye)*pull,b=eye+(boltPoints.points[ib]-eye)*pull;
                simd::float3 side=simd_cross(b-a,eye-a);const float l=simd_length(side);if(l<1e-4f)continue;
                side*=wide*pull*boltPoints.widths[i]/l;
                auto clip=[&](simd::float3 p){return viewProjection*simd::float4{p.x,p.y,p.z,1};};
                const simd::float4 c=colour*simd::float4{1,1,1,boltPoints.widths[i]>.9f?1.f:.7f};
                const HudVertex q[6]={{clip(a-side),c},{clip(a+side),c},{clip(b+side),c},{clip(a-side),c},{clip(b+side),c},{clip(b-side),c}};
                ribbon.insert(ribbon.end(),q,q+6);
            }
        };
        band(std::max(3.f,reach*.004f),simd::float4{.62f,.72f,1,.35f*weatherFlash});band(std::max(.8f,reach*.0012f),simd::float4{1,1,1,.95f*weatherFlash});
        if(!ribbon.empty()){
            id<MTLBuffer> buffer=[device newBufferWithBytes:ribbon.data() length:ribbon.size()*sizeof(HudVertex) options:MTLResourceStorageModeShared];
            [enc setRenderPipelineState:crosshairPipeline];[enc setDepthStencilState:transparentDepthState];[enc setCullMode:MTLCullModeNone];
            [enc setVertexBuffer:buffer offset:0 atIndex:0];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:ribbon.size()];
        }
    }
    if(weatherFlash>.01f){ // the flash lights everything a little, blue-white
        const float4 colour={.78f,.84f,1,.3f*weatherFlash};
        const HudVertex flash[]={{{-1,-1,0,1},colour},{{3,-1,0,1},colour},{{-1,3,0,1},colour}};
        [enc setRenderPipelineState:crosshairPipeline];[enc setDepthStencilState:flashDepthState];
        [enc setVertexBytes:flash length:sizeof(flash) atIndex:0];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }
}
