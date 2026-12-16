// SPDX-License-Identifier: GPL-3.0-or-later
// Both mod HUD hooks draw into the normal local HUD pass in menu coordinates.
auto paintModCommands=[&](const std::vector<bf::ModExtensionEvent>& commands){
    for(const auto& item:commands){
        auto op=item.strings.find("op");if(op==item.strings.end())continue;
        const auto value=[&](const char* key,float missing){
            auto it=item.numbers.find(key);return it==item.numbers.end()?missing:float(it->second);
        };
        if(op->second=="text"){
            const auto label=item.strings.find("text");const auto font=menuFonts.find(modHudTextFont);
            if(label==item.strings.end()||label->second.empty()||label->second.size()>256||font==menuFonts.end())continue;
            const float x=value("x",NAN),y=value("y",NAN),w=value("width",NAN),h=value("height",NAN);
            if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(w)||!std::isfinite(h)||w<=0||h<=0)continue;
            bf::SpawnMenuDraw draw;draw.kind=bf::SpawnMenuDraw::Kind::Text;draw.font=modHudTextFont;
            draw.rectangle={x,y,w,h};draw.rgba={value("r",1),value("g",1),value("b",1),value("a",1)};
            draw.style="CenterAlignedStyle";draw.textOutline=true;draw.text=label->second;
            bf::SpawnMenuFrame frame;frame.draws.push_back(std::move(draw));paintFrame(frame);
            continue;
        }
        if(op->second=="image"){
            const auto handle=item.strings.find("handle");if(handle==item.strings.end())continue;
            auto found=modHudImages.find(handle->second);if(found==modHudImages.end()||!found->second)continue;
            const float x=value("x",NAN),y=value("y",NAN),w=value("width",NAN),h=value("height",NAN),angle=value("angle",0);
            if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(w)||!std::isfinite(h)||!std::isfinite(angle)||w<=0||h<=0)continue;
            const bf::V2 center{x+w*.5f,y+h*.5f};
            std::array<bf::V2,4> corners={bf::V2{x,y},bf::V2{x+w,y},bf::V2{x+w,y+h},bf::V2{x,y+h}};
            const float c=std::cos(angle),s=std::sin(angle);
            for(auto& point:corners){auto d=point-center;point=center+bf::V2{c*d.x+s*d.y,-s*d.x+c*d.y};}
            const bool clipped=item.numbers.count("clipX");
            if(clipped){
                const float cx=value("clipX",NAN),cy=value("clipY",NAN),cw=value("clipWidth",NAN),ch=value("clipHeight",NAN);
                if(!std::isfinite(cx)||!std::isfinite(cy)||!std::isfinite(cw)||!std::isfinite(ch)||cw<=0||ch<=0)continue;
                const auto a=ui.project({cx,cy}),b=ui.project({cx+cw,cy+ch});
                const NSUInteger left=NSUInteger(std::clamp(std::floor(a.x),0.f,width)),top=NSUInteger(std::clamp(std::floor(a.y),0.f,height));
                const NSUInteger right=NSUInteger(std::clamp(std::ceil(b.x),0.f,width)),bottom=NSUInteger(std::clamp(std::ceil(b.y),0.f,height));
                if(right<=left||bottom<=top)continue;
                [enc setScissorRect:MTLScissorRect{left,top,right-left,bottom-top}];
            }
            quadPaint(corners,{value("r",1),value("g",1),value("b",1),value("a",1)},
                {bf::V2{0,0},bf::V2{1,0},bf::V2{1,1},bf::V2{0,1}},found->second);
            if(clipped)[enc setScissorRect:MTLScissorRect{0,0,NSUInteger(width),NSUInteger(height)}];
            continue;
        }
        if(op->second=="quad"){
            std::array<bf::V2,4> points={bf::V2{value("x1",NAN),value("y1",NAN)},
                bf::V2{value("x2",NAN),value("y2",NAN)},bf::V2{value("x3",NAN),value("y3",NAN)},
                bf::V2{value("x4",NAN),value("y4",NAN)}};
            if(std::all_of(points.begin(),points.end(),[](bf::V2 p){return std::isfinite(p.x)&&std::isfinite(p.y);}))
                quadPaint(points,{value("r",1),value("g",1),value("b",1),value("a",1)}, {},whiteTexture);
            continue;
        }
        if(op->second!="line")continue;
        const bf::V2 a{value("x1",NAN),value("y1",NAN)},b{value("x2",NAN),value("y2",NAN)};
        const auto d=b-a;const float length=simd_length(d),width=value("width",1);
        if(!std::isfinite(length)||length<=0||!std::isfinite(width)||width<=0)continue;
        const bf::V2 n=bf::V2{-d.y,d.x}*(.5f*std::min(width,64.f)/length);
        quadPaint({a+n,b+n,b-n,a-n},{value("r",1),value("g",1),value("b",1),value("a",1)},
            {bf::V2{},bf::V2{},bf::V2{},bf::V2{}},whiteTexture);
    }
};
if(modExtensions&&health.alive&&!health.spawnMenu&&modExtensions->handles("hudDraw")){
    bf::ModExtensionEvent event;
    event.numbers={{"onFoot",local.onFoot?1.:0.},{"team",double(health.team)},{"kit",double(health.kit)},
        {"soldierHitPoints",health.soldierHitPoints},{"soldierMaxHitPoints",health.soldierMaxHitPoints},
        {"designWidth",800},{"designHeight",600},{"rightGutter",ui.rightGutter()}};
    if(!gameplayMap.fullscreen){
        const auto& lock=jeepWorld->modWeaponLock();
        bf::writeModLockHud(lock,event);
        if(lock.targetId){
            auto p=lock.targetPosition;
            const auto clip=modHudWorldToClip*float4{p.x-extent*.5f,p.y,p.z-extent*.5f,1};
            // The seeker owns its acquisition range. A distant target can project
            // into the HUD beyond the far plane used to draw world geometry.
            if(clip.w>0&&std::abs(clip.x)<=clip.w&&std::abs(clip.y)<=clip.w){
                const auto hudPoint=ui.unproject({(.5f+.5f*clip.x/clip.w)*width,(.5f-.5f*clip.y/clip.w)*height});
                event.numbers["lockX"]=hudPoint.x;
                event.numbers["lockY"]=hudPoint.y;
            }
        }
    }
    for(const auto& [handle,texture]:modHudImages)if(texture)event.numbers["image_"+handle]=1;
    paintModCommands(modExtensions->dispatch("hudDraw",event));
}
