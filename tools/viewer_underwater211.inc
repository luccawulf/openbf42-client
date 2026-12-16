// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_UNDERWATER")){
    const auto& t=active->terrain;
    bf::demand(active->underwater.has_value(),"Active mod has no underwater profile");
    const auto mods=active->gameMod->mod().directory.parent_path();
    bf::demand(!bf::UnderwaterView::load(mods/"BF1942")&&!bf::UnderwaterView::load(mods/"DesertCombat"),
               "Unmodified game or mod acquired an underwater profile");
    auto depthAt=[&](bf::V3 eye){return bf::cameraWaterDepth(t,active->waterSurface,active->surfaceState,eye);};
    auto ground=[&](float x,float z){return t.facetedCollisionSurfaceAt(x,z).height;};
    if(t.finiteWater)t.finiteWater->setWaveTime(active->surfaceState.x);
    float best=-INFINITY;
    bf::V3 water{},heading{};
    bool dry=false;
    for(float z=8;z<t.worldSize;z+=12)for(float x=8;x<t.worldSize;x+=12){
        const auto h=t.finiteWater?t.finiteWater->height(x,z):std::optional<float>(t.waterLevel);
        if(!h||(!t.finiteWater&&ground(x,z)>*h+.7f)){
            if(!dry){bf::demand(depthAt(bf::V3{x,h.value_or(0.f)-2.f,z})==0,"Dry land triggered underwater fog");dry=true;}
            continue;
        }
        const float floor=ground(x,z),column=*h-floor;
        if(column<3||column>11)continue;
        for(const auto dir:{bf::V3{1,0,0},bf::V3{0,0,1},bf::V3{-1,0,0},bf::V3{0,0,-1}}){
            const float near=ground(x+dir.x*12,z+dir.z*12)-floor;
            const float coast=ground(x+dir.x*40,z+dir.z*40)-*h;
            const float score=-std::abs(column-5.f)-std::abs(near-2.f)-.25f*std::abs(coast-2.f);
            if(score>best){water={x,*h,z};heading=dir;best=score;}
        }
    }
    bf::demand(dry&&std::isfinite(best),"Missing dry land or swimmable shore in fixture map");
    // Query the displayed wave, including the +128 periodic cell origin.
    const float measured=depthAt(water-bf::V3{0,2,0});
    bf::demand(measured>1&&measured<3,"Expected a submerged camera below the local surface");
    water.y+=measured-2;
    bf::demand(depthAt(water+bf::V3{0,.01f,0})==0&&
               std::abs(depthAt(water-bf::V3{0,.16f,0})-.16f)<.005f,"Waterline transition misplaced");
    if(!t.finiteWater){
        const bf::V3 offset={t.worldSize,0,-t.worldSize};
        auto sea=active->surfaceState;sea.y=sea.z=0;
        bf::demand(std::abs(bf::cameraWaterDepth(t,active->waterSurface,sea,water+offset-bf::V3{0,1,0})-
                            bf::cameraWaterDepth(t,active->waterSurface,sea,water-bf::V3{0,1,0}))<.01f,"Water tile seam broke camera depth");
    }
    auto picture=[&](float height,bf::V3 direction,NSString* suffix){
        const auto eye=water+bf::V3{0,height,0};
        active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,eye+direction));
        auto file=[output.stringByDeletingPathExtension stringByAppendingString:suffix];
        [active snapshot:file width:960 height:640 worldOnly:YES];
        return file;
    };
    active->hidePrecipitationForAudit=true; // Each pair must sample the same world.
    // Compare identical consecutive views. Visiting the seabed in between
    // can select other LODs on actors and emitters in the background.
    auto profile=active->underwater;
    picture(1.3f,heading,@"-air-warm.png");
    auto air=picture(1.3f,heading,@"-air.png");
    active->underwater.reset();
    auto airControl=picture(1.3f,heading,@"-air-control.png");
    active->underwater=profile;
    auto submerged=picture(-2,heading+bf::V3{0,-.17f,0},@"-submerged.png");
    auto up=picture(-2,heading+bf::V3{0,.66f,0},@"-surface.png");
    if(active->bubbleStrength>0){
        const float strength=active->bubbleStrength;
        active->bubbleStrength=0;
        auto plain=picture(-2,heading+bf::V3{0,-.17f,0},@"-no-bubbles.png");
        const auto bubbles=presentationPixelDifference(submerged,plain,2);
        bf::demand(bubbles>4&&bubbles<12000,"Bubbles were absent or covered too much of the underwater view");
        active->bubbleStrength=strength;
        std::cout<<"PASS underwater bubbles changed "<<bubbles<<" pixels at 960x640"<<std::endl;
    }
    active->underwater.reset();
    auto control=picture(-2,heading+bf::V3{0,-.17f,0},@"-untreated.png");
    auto upControl=picture(-2,heading+bf::V3{0,.66f,0},@"-surface-control.png");
    const auto changed=presentationPixelDifference(submerged,control,5);
    const auto surfaceChanged=presentationPixelDifference(up,upControl,5);
    bf::demand(changed>100000&&surfaceChanged>100000,"Underwater floor or surface did not visibly change");
    bf::demand(presentationPixelDifference(air,airControl,0)==0,"Opt-in fog changed the view above water");
    active->underwater=profile;active->snapshotCamera.reset();
    std::cout<<"PASS "<<map<<" above, below, underside and dry land; underwater pixels "<<changed<<" / "<<surfaceChanged<<" at "
             <<water.x<<","<<water.y<<","<<water.z<<std::endl;
    return;
}
