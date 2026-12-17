// SPDX-License-Identifier: GPL-3.0-or-later
// The weather each frame (weather.hpp), after the clouds and before the see-through world: the rain
// round the eye, a lightning bolt and its flash, and the sounds. Part of @implementation Renderer.
// After ThatZaliaSGuy's (ZaliaS's) weather for Battlefield 1943 Reborn, used with his permission.
// When the map loads: which weather, and its fog.
// A replay's Random goes by its file (replayWeatherSeed), as a rewind loads the map again.
- (void)chooseWeatherFor:(const bf::Terrain&)map assets:(bf::Vfs&)assets {
    const int choice=openbf42WeatherChoice();
    const bool winter=(choice==3||choice==4)&&map.winterGround(assets); // Random and Changing bring snow to a snowy map
    weatherPlan=replayWeather?bf::WeatherPlan{bf::Weather(replayWeather->weather),replayWeather->changing,replayWeather->seed}
                             :bf::planWeather(choice,replayWeatherSeed.value_or(arc4random()),winter);
    weather=weatherPlan.weather;weatherSeconds=replayWeather?replayWeather->seconds:0;weatherLook=bf::weatherLookAt(weatherPlan,weatherSeconds);lightningStrength={};
    groundWet=replayWeather?replayWeather->wet:weatherLook.rain;snowCover=replayWeather?replayWeather->snow:bf::snowCoverStart(weatherPlan);
    timeOfDay=bf::chooseTimeOfDay(openbf42TimeOfDayChoice(),replayWeatherSeed?*replayWeatherSeed/7:arc4random(),bool(night));airLook=bf::atmosphereLook(timeOfDay,weatherLook,groundWet);mistFloor=NAN;
    weatherStart=CACurrentMediaTime();weatherFlash=0;thunderAnnounced=-1;boltSeed=0;boltPoints={};
    cloudWakes={}; // a new map's planes
    weatherBaseFog=fog;[self applyWeatherFog];
    seaBase=map.waterLevel;seaMotion={};seaMeasured=seaShown=false;seaLimit=0;demoWeather=false;
    if(replayWeather){ // a match recorded here: its own weather from where it was, the sea with it
        const auto& w=*replayWeather;demoWeather=true;demoSea=w.sea;surfaceState.x=w.clock;seaMotion.rise=w.rise;seaMotion.swell=w.swell;
        if(w.rise>0||w.swell>0)terrain.raiseSea(w.rise,w.swell,w.clock);
    }
    std::cout<<"[weather] "<<map.name<<": "<<(weatherPlan.changing?"changing, up to ":"")<<bf::weatherName(weather)<<(winter?" (a snowy map)":"")<<", "<<bf::timeOfDayName(timeOfDay)<<std::endl;
}
// Each step of the game's clock (0.24.0): the weather as it is by now, and what it leaves behind.
- (void)advanceWeather:(double)dt {
    const float seconds=float(std::clamp(dt,0.,.25));weatherSeconds+=seconds;
    if(royale&&weatherPlan.changing){ // it builds with the circle, not with the clock
        const float to=royale->match().storm();auto& held=weatherPlan.held;held=std::max(held,0.f);
        held=to>held?std::min(to,held+seconds/45):std::max(to,held-seconds/45);
    }
    const auto before=weatherLook;weatherLook=bf::weatherLookAt(weatherPlan,weatherSeconds);
    lightningStrength.update(CACurrentMediaTime()-weatherStart,weatherLook.lightning);
    groundWet=bf::groundWetStep(groundWet,weatherLook.rain,seconds);snowCover=bf::snowCoverStep(snowCover,weatherLook,seconds);
    airLook=bf::atmosphereLook(timeOfDay,weatherLook,groundWet);
    if(weatherLook.overcast!=before.overcast||weatherLook.snow!=before.snow)[self applyWeatherFog];
    if(weatherLook.cloudNow>=0&&!cloudTexture&&mapCloudDrawing==bf::CloudDrawing::Volumetric){ // made for its height: thinner until then
        const auto amount=bf::cloudAmount(weatherLook.cloudNow);cloudField.clearShare=amount.clearShare;cloudField.fill=amount.fill;
    }
    [self moveSea:seconds];
}
// The sea under it (sea_state.hpp). In a game made here the water itself moves: the terrain's own level,
// which boats, swimmers, shots and bots all read, and its swell. Online the server has the water: only a
// lower swell is drawn. Off: the map's own. A match being recorded keeps the setting it began with, and its
// playback has that too, so the same inputs meet the same water.
- (void)moveSea:(float)seconds {
    if(!waterSurface.side()||terrain.finiteWater||seaBase==0)return;
    const bool wanted=demoReader?demoWeather&&demoSea:demoWriter&&!remoteWorld&&weather!=bf::Weather::Clear?demoSea:openbf42RisingSea();
    const bool own=jeepWorld&&!remoteWorld&&!remoteLevel;
    if(own&&!seaMeasured){
        seaMeasured=true;seaLimit=bf::seaRiseLimit(bf::seaDryHeights(terrain,spawnCatalog,&conquestCatalog,vehicleModels));
        if(weather!=bf::Weather::Clear)std::cout<<"[sea] "<<terrain.name<<": may rise "<<std::lround(seaLimit*100)<<" cm"<<(wanted?"":" (Rising sea: Off)")<<std::endl;
    }
    seaMotion.limit=own&&wanted?seaLimit:0;seaMotion.drawnOnly=!own&&wanted;seaMotion.step(weatherLook,seconds);
    surfaceState.w=!bf::clientSwitches().swell?0:own?seaMotion.swell:.5f*seaMotion.swell;
    if(!own)return;
    if(seaMotion.rise<=0&&seaMotion.swell<=0&&!terrain.seaMoves)return;
    terrain.raiseSea(seaMotion.rise,seaMotion.swell,surfaceState.x);
    sea=terrain.waterLevel;
    if(particles){
        particles->setWaterLevel(terrain.waterLevel);
        if(!seaShown){seaShown=true;const bf::Terrain* water=&terrain;particles->setWaterSurface([water](bf::V3 p){return water->waterLevelAt(p.x,p.z);});} // splashes and torpedo tracks ride it
    }
}
// How rough the air is for the player's plane (rough_air.hpp); 0 out of one.
- (float)airRoughness {
    const bool flying=jeepWorld?jeepWorld->driving()&&jeepWorld->occupiedControlMap()==bf::VehicleControlMap::Air
                               :remoteLevel&&remoteLevel->remoteWorld()&&remoteLevel->remoteWorld()->controlMap()==bf::RemoteControlMap::Air;
    return flying?bf::airRoughness(cloudInside,weatherLook):0;
}
// The snow's unevenness (snow_tile.hpp), once.
- (void)makeSnowPatches {
    constexpr int side=256;const auto tile=bf::snowTile(side);
    auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRG8Unorm width:side height:side mipmapped:YES];td.usage=MTLTextureUsageShaderRead;
    id<MTLTexture> made=[device newTextureWithDescriptor:td];if(!made)return;
    [made replaceRegion:MTLRegionMake2D(0,0,side,side) mipmapLevel:0 withBytes:tile.data() bytesPerRow:side*2];
    auto command=[queue commandBuffer];auto blit=[command blitCommandEncoder];[blit generateMipmapsForTexture:made];[blit endEncoding];[command commit];
    snowPatches=made;
}
// The roofs round the player (shelter_map.hpp): made on another thread when the last are too far behind.
- (void)keepShelterRound:(simd::float3)at {
    if(!(weatherLook.rain>0||weatherLook.snow>0||groundWet>0||snowCover>0)||shelterMaking||shelterNow.near(at.x,at.z))return;
    if(!shelterRoofs)shelterRoofs=std::make_shared<const bf::ShelterRoofs>(bf::sceneRoofs(scene,terrain));
    if(shelterRoofs->roofs.empty())return;
    shelterMaking=true;const auto roofs=shelterRoofs;const float x=at.x,z=at.z;__weak Renderer* weak=self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
        const auto made=std::make_shared<const bf::ShelterWindow>(bf::ShelterWindow::round(*roofs,x,z));
        dispatch_async(dispatch_get_main_queue(),^{
            Renderer* r=weak;if(!r)return;r->shelterMaking=false;if(r->shelterRoofs!=roofs)return; // another map's
            auto td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR16Unorm width:bf::ShelterWindow::side height:bf::ShelterWindow::side mipmapped:NO];
            td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageShaderRead;
            id<MTLTexture> texture=[r->device newTextureWithDescriptor:td];if(!texture)return; // a new one each time: the last may still be drawing
            [texture replaceRegion:MTLRegionMake2D(0,0,bf::ShelterWindow::side,bf::ShelterWindow::side) mipmapLevel:0 withBytes:made->tops.data() bytesPerRow:bf::ShelterWindow::side*2];
            r->shelterNow=*made;r->shelterTexture=texture;
        });
    });
}
// The map's fog under the weather: nearer and greyer, from weatherBaseFog, the map's own. Again after an
// online level's own settings are laid over that (client_remote_join.inc). The rest of the world is dimmed as it is drawn
// (weatherDim, in worldFog), so lightmaps, the terrain's own light and soldiers darken too.
- (void)applyWeatherFog {
    fog=weatherBaseFog; // from the map's own each time: applied twice it would scale twice
    const auto light=bf::weatherLight(weatherLook);
    fog.start*=light.fogStart;fog.end*=light.fogEnd;fog.color=bf::greyed(fog.color,light.fogGrey);
    if(weatherLook.snow>0){ // snow in the air: paler
        const float bright=std::clamp(1.25f*(.2126f*fog.color.x+.7152f*fog.color.y+.0722f*fog.color.z),.05f,.88f);
        fog.color=simd_mix(fog.color,simd::float3{.95f,.98f,1}*bright,simd::float3(.7f*std::min(weatherLook.snow,1.f)));
    }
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
        simd::float3 a=p.a,b=p.b;a.y=b.y=sea;const simd::float3 d=b-a; // flat for its sides, then on the swell
        if(terrain.seaSwell>0){a.y=terrain.waterLevelAt(a.x,a.z)+.05f;b.y=terrain.waterLevelAt(b.x,b.z)+.05f;}
        const simd::float3 side=simd_normalize(simd::float3{-d.z,0,d.x})*(p.width*.5f);
        quad(a-side,a+side,b+side,b-side,simd::float4{.92f*level,.94f*level,.96f*level,p.alpha});
    }
    const float base=mapCloudDrawing==bf::CloudDrawing::Volumetric?cloudField.bottom():400.f;
    if(weatherLook.rain>0&&bf::clientSwitches().rain&&eye.y<base){ // little bursts on the ground round the eye
        const auto camera=bf::originalRigidInverse(view);const simd::float3 right=simd_normalize(camera.columns[0].xyz);
        for(const auto& s:bf::rainSplashes(eye+half,now-weatherStart,weatherLook.rain,320,[&](float x,float z){return terrain.heightAt(x,z);},terrain.waterLevel)){
            const float size=.06f+.18f*s.life,alpha=.55f*(1-s.life);
            if(shelterNow.covers(s.at))continue; // dry under a roof (0.24.0)
            const simd::float3 at=s.at,r=right*size,up={0,size*1.3f,0};
            quad(at-r,at+r,at+r+up,at-r+up,simd::float4{.85f*level,.88f*level,.92f*level,alpha});
        }
    }
    if(tris.empty())return;
    id<MTLBuffer> buffer=[device newBufferWithBytes:tris.data() length:tris.size()*sizeof(HudVertex) options:MTLResourceStorageModeShared];
    [enc setRenderPipelineState:crosshairPipeline];[enc setDepthStencilState:transparentDepthState];[enc setCullMode:MTLCullModeNone];
    [enc setVertexBuffer:buffer offset:0 atIndex:0];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:tris.size()];
}
// Battle Royale's wall (royale_screen.hpp), drawn as the splashes are.
- (void)drawRoyaleWall:(id<MTLRenderCommandEncoder>)enc view:(const float4x4&)view projection:(const float4x4&)projection eye:(simd::float3)eye {
    if(!royale||royale->view().phase==bf::RoyalePhase::Drop)return;
    const simd::float3 half={extent/2,0,extent/2};const float4x4 viewProjection=projection*view;
    const auto wall=bf::royaleWall(royale->view().circle,eye+half,fog.viewDistance,CACurrentMediaTime()-weatherStart,
        [&](float x,float z){return x<0||z<0||x>=terrain.worldSize||z>=terrain.worldSize?terrain.waterLevel:std::max(terrain.heightAt(x,z),terrain.waterLevel);});
    if(wall.empty())return;
    std::vector<HudVertex> points;points.reserve(wall.size());
    for(const auto& p:wall){const simd::float3 r=p.at-half;points.push_back({viewProjection*simd::float4{r.x,r.y,r.z,1},simd::float4{.22f,.5f,1,p.strength}});}
    id<MTLBuffer> buffer=[device newBufferWithBytes:points.data() length:points.size()*sizeof(HudVertex) options:MTLResourceStorageModeShared];
    [enc setRenderPipelineState:crosshairPipeline];[enc setDepthStencilState:transparentDepthState];[enc setCullMode:MTLCullModeNone];
    [enc setVertexBuffer:buffer offset:0 atIndex:0];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:points.size()];
}
- (void)drawWeather:(id<MTLRenderCommandEncoder>)enc view:(const float4x4&)view projection:(const float4x4&)projection eye:(simd::float3)eye active:(bool)active {
    const double clock=CACurrentMediaTime()-weatherStart;
    const auto strike=active?bf::lightningNear(clock,lightningStrength):bf::LightningStrike{};
    const simd::float3 half={extent/2,0,extent/2},mapEye=eye+half;if(active)[self keepShelterRound:mapEye];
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
    const bool roofed=!covered&&shelterNow.covers(mapEye); // under a roof: duller, less of it
    openbf42WeatherAudio(active?weatherLook.rain:0,active?weatherLook.lightning:0,active?weatherLook.wind:0,covered?1.f:roofed?.8f:0.f);
    const float base=mapCloudDrawing==bf::CloudDrawing::Volumetric?cloudField.bottom():400.f; // no rain above the clouds
    if(!active)return;
    const float4x4 viewProjection=projection*view;
    const bool raining=weatherLook.rain>0&&rainPipeline,snowing=weatherLook.snow>0&&snowPipeline;
    if((raining||snowing)&&eye.y<base&&bf::clientSwitches().rain){
        simd::float2 wind={cloudField.driftX,cloudField.driftZ};wind=simd_length(wind)>1e-4f?simd_normalize(wind):simd::float2{.8f,.6f};
        const float lean=.1f+.45f*weatherLook.wind;
        const simd::float3 fall=simd_normalize(simd::float3{wind.x*lean,-1,wind.y*lean});
        // As light as the map is (dim at night), and lit by the lightning.
        const simd::float3 shade=standardMeshLighting.globalAmbient+standardMeshLighting.ambient+standardMeshLighting.diffuse*.6f;
        const float level=std::clamp(.2126f*shade.x+.7152f*shade.y+.0722f*shade.z,.12f,1.f)*bf::weatherDim(weatherLook);
        struct {float4x4 viewProjection;simd::float4 eye,fall,colour,box,shelter;} frame={viewProjection,{eye.x,eye.y,eye.z,float(clock)},{},{},{},{}};
        if(shelterTexture&&shelterNow.made())frame.shelter={shelterNow.corner.x-half.x,shelterNow.corner.y-half.z,1/bf::ShelterWindow::size,shelterNow.low};
        [enc setDepthStencilState:transparentDepthState];[enc setCullMode:MTLCullModeNone];[enc setVertexTexture:(shelterTexture?:whiteTexture) atIndex:0];
        if(raining){
            const simd::float3 lit=(simd::float3{.55f,.57f,.6f}+fog.color*.45f)*level+simd::float3{.6f,.65f,.8f}*weatherFlash;
            frame.fall={fall.x,fall.y,fall.z,.5f};frame.colour={lit.x,lit.y,lit.z,.2f+.2f*weatherLook.rain};frame.box={18,12,weatherLook.rain,1.2f};
            [enc setRenderPipelineState:rainPipeline];
            [enc setVertexBytes:&frame length:sizeof(frame) atIndex:0];[enc setFragmentBytes:&frame length:sizeof(frame) atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:6000];
        }
        if(snowing){ // 0.24.0: from a drift of flakes to the wind driving them past
            const simd::float3 lit=simd::float3{.95f,.97f,1}*std::min(1.f,(night?.35f:1.f)*level*1.15f);const float blow=.5f+9*std::pow(weatherLook.wind,1.5f);
            frame.fall={wind.x*blow,-(1.2f+.7f*weatherLook.wind),wind.y*blow,.011f};frame.colour={lit.x,lit.y,lit.z,.6f+.3f*weatherLook.snow};
            frame.box={15,9,.2f+.8f*weatherLook.snow,1.2f};
            [enc setRenderPipelineState:snowPipeline];
            [enc setVertexBytes:&frame length:sizeof(frame) atIndex:0];[enc setFragmentBytes:&frame length:sizeof(frame) atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:9000];
        }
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
