// SPDX-License-Identifier: GPL-3.0-or-later
// The weather each frame (weather.hpp), after the clouds and before the see-through world: the rain
// round the eye, a lightning bolt and its flash, and the sounds. Part of @implementation Renderer.
// After ThatZaliaSGuy's (ZaliaS's) weather for Battlefield 1943 Reborn, used with his permission.
// When the map loads: which weather, and its fog.
// A replay's Random goes by its file (replayWeatherSeed), as a rewind loads the map again.
- (void)chooseWeatherFor:(const std::string&)level {
    weather=bf::chooseWeather(openbf42WeatherChoice(),replayWeatherSeed.value_or(arc4random()));weatherLook=bf::weatherLook(weather);
    timeOfDay=bf::chooseTimeOfDay(openbf42TimeOfDayChoice(),replayWeatherSeed?*replayWeatherSeed/7:arc4random(),bool(night));airLook=bf::atmosphereLook(timeOfDay,weatherLook);mistFloor=NAN;
    weatherStart=CACurrentMediaTime();weatherFlash=0;thunderAnnounced=-1;boltSeed=0;boltPoints={};
    cloudWakes={}; // a new map's planes
    weatherBaseFog=fog;[self applyWeatherFog];
    std::cout<<"[weather] "<<level<<": "<<bf::weatherName(weather)<<", "<<bf::timeOfDayName(timeOfDay)<<std::endl;
}
// The map's fog under the weather: nearer and greyer, from weatherBaseFog, the map's own. Again after an
// online level's own settings are laid over that (client_remote_join.inc). The rest of the world is dimmed as it is drawn
// (weatherDim, in worldFog), so lightmaps, the terrain's own light and soldiers darken too.
- (void)applyWeatherFog {
    fog=weatherBaseFog; // from the map's own each time: applied twice it would scale twice
    const auto light=bf::weatherLight(weatherLook);
    fog.start*=light.fogStart;fog.end*=light.fogEnd;fog.color=bf::greyed(fog.color,light.fogGrey);
    if(airLook.fogTintAmount>0){ // dawn: nearer, and warm as bright as the map's
        fog.start*=airLook.fogNear;fog.end*=airLook.fogNear;
        const float bright=std::max({fog.color.x,fog.color.y,fog.color.z,.3f});
        fog.color=simd_mix(fog.color,airLook.fogTint*bright,simd::float3(airLook.fogTintAmount));
    }
}
// Rain splashes round the eye and the boats' wakes (0.18.0, splashes.hpp), drawn as the bolt is: lit as the
// rain, depth-tested, see-through.
- (void)drawSplashesAndWakes:(id<MTLRenderCommandEncoder>)enc view:(const float4x4&)view projection:(const float4x4&)projection eye:(simd::float3)eye active:(bool)active {
    if(!active)return;
    const double now=CACurrentMediaTime();const float4x4 viewProjection=projection*view;const simd::float3 half={extent/2,0,extent/2};
    if(jeepWorld){for(size_t m=0;m<jeepWorld->modelCount();++m)if(!jeepWorld->modelRemoved(m)&&jeepWorld->modelIsShip(m))boatWakes.add(m,jeepWorld->modelWorld(m,0).columns[3].xyz,now);}
    else if(remoteLevel&&remoteLevel->remoteWorld())for(const auto& [id,at]:remoteLevel->remoteWorld()->vehiclePositions(1))boatWakes.add(id,at,now);
    boatWakes.forget(now);
    const simd::float3 shade=standardMeshLighting.globalAmbient+standardMeshLighting.ambient+standardMeshLighting.diffuse*.6f;
    const float level=std::clamp(.2126f*shade.x+.7152f*shade.y+.0722f*shade.z,.12f,1.f)*bf::weatherDim(weatherLook);
    auto clip=[&](simd::float3 p){const simd::float3 r=p-half;return viewProjection*simd::float4{r.x,r.y,r.z,1};};
    std::vector<HudVertex> tris;
    auto quad=[&](simd::float3 a,simd::float3 b,simd::float3 c,simd::float3 d,simd::float4 colour){
        const HudVertex q[6]={{clip(a),colour},{clip(b),colour},{clip(c),colour},{clip(a),colour},{clip(c),colour},{clip(d),colour}};tris.insert(tris.end(),q,q+6);
    };
    const float sea=terrain.waterLevel+.05f;
    for(const auto& p:boatWakes.pieces(now)){ // foam flat on the water
        simd::float3 a=p.a,b=p.b;a.y=b.y=sea;const simd::float3 d=b-a;
        const simd::float3 side=simd_normalize(simd::float3{-d.z,0,d.x})*(p.width*.5f);
        quad(a-side,a+side,b+side,b-side,simd::float4{.92f*level,.94f*level,.96f*level,p.alpha});
    }
    const float base=mapCloudDrawing==bf::CloudDrawing::Volumetric?cloudField.bottom():400.f;
    if(weatherLook.rain>0&&bf::clientSwitches().rain&&eye.y<base){ // little bursts on the ground round the eye
        const auto camera=bf::originalRigidInverse(view);const simd::float3 right=simd_normalize(camera.columns[0].xyz);
        for(const auto& s:bf::rainSplashes(eye+half,now-weatherStart,weatherLook.rain,320,[&](float x,float z){return terrain.heightAt(x,z);},terrain.waterLevel)){
            const float size=.06f+.18f*s.life,alpha=.55f*(1-s.life);
            const simd::float3 at=s.at,r=right*size,up={0,size*1.3f,0};
            quad(at-r,at+r,at+r+up,at-r+up,simd::float4{.85f*level,.88f*level,.92f*level,alpha});
        }
    }
    if(tris.empty())return;
    id<MTLBuffer> buffer=[device newBufferWithBytes:tris.data() length:tris.size()*sizeof(HudVertex) options:MTLResourceStorageModeShared];
    [enc setRenderPipelineState:crosshairPipeline];[enc setDepthStencilState:transparentDepthState];[enc setCullMode:MTLCullModeNone];
    [enc setVertexBuffer:buffer offset:0 atIndex:0];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:tris.size()];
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
    // In a seat the game marks as inside (a cockpit, a tank's inside), seen from it: the rain muffled.
    const auto* remote=remoteLevel?remoteLevel->remoteWorld():nullptr;
    const bool covered=jeepWorld?jeepWorld->closedSeat()&&jeepWorld->firstPersonVehicleCamera()
                               :remote&&remote->closedSeat()&&remote->localCrosshairCameraMode()==3;
    openbf42WeatherAudio(active?weatherLook.rain:0,active?weatherLook.lightning:0,active?weatherLook.wind:0,covered?1.f:0.f);
    const float base=mapCloudDrawing==bf::CloudDrawing::Volumetric?cloudField.bottom():400.f; // no rain above the clouds
    if(!active)return;
    const float4x4 viewProjection=projection*view;
    if(weatherLook.rain>0&&rainPipeline&&eye.y<base&&bf::clientSwitches().rain){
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
