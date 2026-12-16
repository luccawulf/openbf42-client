// SPDX-License-Identifier: GPL-3.0-or-later
// Inside the active local vehicle HUD pass. Positions are in the menu's 800x600 units.
if(health.alive&&!health.spawnMenu&&modExtensions&&jeepWorld->piloting()&&modExtensions->handles("aircraftHud")){
    const auto model=*jeepWorld->drivenModel(),station=*jeepWorld->occupiedControlNode();
    const auto& graph=jeepWorld->dynamics(model).graph;
    const auto& pose=graph.nodes.front()->object.worldTransform();
    bf::ModExtensionEvent event;
    event.strings={{"root",graph.model.name},{"station",graph.model.nodes[station].name}};
    event.numbers={{"aircraft",1},{"pilot",station==0?1.:0.},{"guided",jeepWorld->isGuidedVehicle(model)?1.:0.},
        {"rightY",pose.columns[0].y},{"upY",pose.columns[1].y},{"forwardY",pose.columns[2].y}};
    if(auto* plane=dynamic_cast<bf::PassiveVehiclePhysics*>(&jeepWorld->dynamics(model)))
        event.numbers["hover"]=plane->hoverMode;
    if(const auto notice=jeepWorld->pilotGearNotice())event.strings["gearNotice"]=notice;
    for(const auto& [handle,texture]:modHudImages)if(texture)event.numbers["image_"+handle]=1;
    auto [band,firstView]=aircraftHudClearanceBands.try_emplace(std::make_pair(graph.model.name,graph.model.nodes[station].name));
    if(firstView){
        event.strings["phase"]="layout";
        for(const auto& item:modExtensions->dispatch("aircraftHud",event)){
            const auto op=item.strings.find("op");const auto y1=item.numbers.find("y1"),y2=item.numbers.find("y2");
            if(op!=item.strings.end()&&op->second=="avoidVehicleIcon"&&y1!=item.numbers.end()&&y2!=item.numbers.end()&&
               y1->second<=y2->second)band->second=bf::V2{float(y1->second),float(y2->second)};
        }
    }
    event.strings["phase"]="draw";
    // Vehicle icons have transparent padding. Capture visible row extents once
    // from the shared immutable menu texture and preserve the authored draw rect.
    if(band->second&&!health.vehicleIcon.empty())for(const auto& draw:hud.draws){
        if(draw.kind!=bf::SpawnMenuDraw::Kind::Texture||draw.texture!=health.vehicleIcon||draw.corners)continue;
        id<MTLTexture> texture=[self ensureMenuTexture:draw.texture];
        if(!texture||texture.pixelFormat!=MTLPixelFormatRGBA8Unorm||texture.storageMode!=MTLStorageModeShared)continue;
        auto [it,added]=aircraftHudIconRows.try_emplace(draw.texture);
        auto& ink=it->second;
        if(added){
            const size_t w=texture.width,h=texture.height;
            std::vector<uint8_t> rgba(w*h*4);ink.assign(h,0);
            [texture getBytes:rgba.data() bytesPerRow:w*4 fromRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0];
            for(size_t y=0;y<h;++y)for(size_t x=w;x>0;--x)if(rgba[(y*w+x-1)*4+3]){
                ink[y]=float(x)/float(w);break;
            }
        }
        const auto& rect=draw.rectangle;const auto& uv=draw.uv;
        if(ink.empty()||rect[2]<=0||rect[3]<=0||uv[2]<=uv[0]||uv[3]<=uv[1])continue;
        float right=0;
        for(size_t row=0;row<ink.size();++row){
            const float top=rect[1]+rect[3]*(float(row)/ink.size()-uv[1])/(uv[3]-uv[1]);
            const float bottom=top+rect[3]/((uv[3]-uv[1])*ink.size());
            if(bottom<band->second->x||top>band->second->y||ink[row]<=uv[0])continue;
            const float edge=rect[0]+rect[2]*std::min(1.f,(ink[row]-uv[0])/(uv[2]-uv[0]));
            right=std::max(right,edge);
        }
        event.numbers["vehicleIconRight"]=right;
    }
    paintModCommands(modExtensions->dispatch("aircraftHud",event));
}
