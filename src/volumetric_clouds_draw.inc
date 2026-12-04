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
    mapCloudDrawing=bf::cloudDrawing(openbf42VolumetricClouds(),layer,!picture.empty(),night.has_value(),cloudTexture!=nil);
    const char* why=cloudTexture?"the mod's own":!layer?"none (no cloud layer)":night?"none (night map)":picture.empty()?"none (no cloud picture)":nullptr;
    if(mapCloudDrawing==bf::CloudDrawing::Original){
        try{mapCloudTexture=upload(picture);}
        catch(const std::exception& e){mapCloudDrawing=bf::CloudDrawing::None;std::cerr<<"[clouds] "<<level<<": "<<picture<<": "<<e.what()<<std::endl;return;}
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
