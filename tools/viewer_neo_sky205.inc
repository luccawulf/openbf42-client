// SPDX-License-Identifier: GPL-3.0-or-later
if(const char* expected=std::getenv("OPENBF42_AUDIT_NEO_SKY")){
    if(std::string(expected)=="off"){
        bf::demand(!active->cloudTexture&&!active->opticsTexture,"Opt-in sky appeared on another map or mod");
        std::cout<<"PASS unmodified sky "<<map<<std::endl;return;
    }
    bf::demand(active->cloudTexture&&active->opticsTexture,"Neo sky art/level selection failed");
    const auto& sky=active->modSky;
    bf::demand(sky.cloudAltitude&&active->cloudHillsTexture&&active->cloudNoiseTexture,"Wake did not load a cloud volume");
    bf::demand(sky.elements.size()==6&&sky.cloud.height==3500&&sky.cloud.speed.x==-.03f,"Wrong authored Wake sun or cloud controls");
    const auto base=output.stringByDeletingPathExtension;
    auto picture=[&](NSString* suffix){auto file=[base stringByAppendingString:suffix];
        active->cloudHistoryValid=false;active->cloudFrame=0;
        [active snapshot:file width:960 height:640 worldOnly:YES];return file;};
    auto aim=[&](bf::V3 eye,bf::V3 direction){active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,eye+direction));};
    const float middle=active->extent/2;
    const bf::V3 openEye={middle,250,middle};
    auto heading=simd_normalize(sky.sun+bf::cameraRight(sky.sun)*.16f);
    aim(openEye,heading);picture(@"-warm.png");
    picture(@"-sky.png");
    bf::demand(active->sunVisible==1,"Sun occlusion probe did not see open sky");
    const auto atlas=active->opticsTexture;
    active->opticsTexture=nil;
    auto clouds=picture(@"-clouds.png");
    auto layer=active->cloudTexture;active->cloudTexture=nil;
    auto original=picture(@"-retail.png");
    active->cloudTexture=layer;
    active->surfaceState.x+=6;
    auto moving=picture(@"-drift.png");
    active->surfaceState.x-=6;
    active->opticsTexture=atlas;
    // Check the previously restored flare with a clear line to the sun.
    aim(bf::V3{middle,sky.cloudAltitude->y+75,middle},heading);
    picture(@"-clear-warm.png");
    const auto clear=picture(@"-clear-sun.png");
    active->opticsTexture=nil;
    const auto noFlare=picture(@"-clear-control.png");
    active->opticsTexture=atlas;
    const auto flarePixels=presentationPixelDifference(clear,noFlare,2);
    const auto cloudPixels=presentationPixelDifference(clouds,original,2);
    const auto driftPixels=presentationPixelDifference(clouds,moving,2);
    bf::demand(flarePixels>200&&cloudPixels>1000&&driftPixels>1000,"Sky layers did not visibly animate and composite");
    bool blocked=false;
    for(const auto& item:active->scene.instances){
        if(item.mesh.find("airrep1")==std::string::npos&&item.object.find("airrep1")==std::string::npos)continue;
        const auto m=active->scene.meshes.find(item.mesh);if(m==active->scene.meshes.end())continue;
        bf::V3 low={INFINITY,INFINITY,INFINITY},high=-low;
        for(const auto& part:m->second.parts)for(const auto& v:part.vertices){
            const auto p=simd_mul(item.matrix,simd::float4{v.position.x,v.position.y,v.position.z,1}).xyz;
            low=simd_min(low,p);high=simd_max(high,p);
        }
        if(!std::isfinite(low.x))continue;
        const auto center=(low+high)*.5f;
        for(float offset:{-.23f,.23f,0.f}){
            auto eye=center;eye.x+=offset*(high.x-low.x);eye.y=low.y+2.f;
            eye.z+=offset*(high.z-low.z);
            if(eye.y<=active->terrain.facetedCollisionSurfaceAt(eye.x,eye.z).height)continue;
            aim(eye,heading);picture(@"-sheltered-warm.png");
            auto under=picture(@"-sheltered.png");
            if(active->sunVisible!=0)continue;
            active->opticsTexture=nil;auto control=picture(@"-sheltered-control.png");active->opticsTexture=atlas;
            bf::demand(presentationPixelDifference(under,control,1)==0,"Hidden sun still drew a lens flare");
            blocked=true;break;
        }
        if(blocked)break;
    }
    bf::demand(blocked,"No hangar roof occluded the solar disc");
    // Exercise the normal pilot camera and cockpit, with deterministic positions on a climb.
    active->snapshotCamera.reset();
    auto& world=*active->jeepWorld;
    auto& soldier=*active->physicsPreview;
    bf::demand(!world.planes.empty(),"No aircraft to check on Wake");
    const auto& aircraft=*world.planes.front();
    auto& flight=aircraft.physics;
    const auto entry=bf::vehicleEntryPoint(flight.graph,0);
    bf::demand(bool(entry),"Missing aircraft pilot entry");
    soldier.state().object.setPhysicsPosition(flight.graph.nodes[*entry]->object.worldPosition());
    auto step=[&](const bf::JeepLiveInput& input){
        world.step(soldier,input);world.finishCameraFrame(1.f/30);
        soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    bf::JeepLiveInput use;use.use=true;step(use);
    bf::demand(world.drivenModel()==aircraft.modelIndex&&world.piloting(),"Cloud flight check could not occupy the pilot seat");
    const auto& field=active->cloudField;
    bf::V3 dense={middle,(field.top()+field.bottom())*.5f,middle};
    float peak=0;
    for(float y=field.bottom()+30;y<field.top();y+=30)
        for(float x=middle-520;x<=middle+520;x+=40)
            for(float z=middle-520;z<=middle+520;z+=40){
                const float density=field.densityAt(x,y,z,active->surfaceState.x);
                if(density>peak){peak=density;dense={x,y,z};}
            }
    bf::demand(peak>.15f,"No reachable dense cloud over the island");
    auto pose=[&](float y,NSString* label){
        auto position=dense;position.y=y;
        flight.body.linear.position=position;
        flight.graph.nodes.front()->object.setPhysicsPosition(position);step({});
        picture(label);
        const auto eye=world.playerCamera(soldier).columns[3].xyz;
        bf::demand(std::abs(eye.y-y)<20,"Pilot camera did not follow aircraft altitude");
        return active->cloudInside;
    };
    const float below=pose(field.bottom()-50,@"-cockpit-below.png");
    const float inside=pose(dense.y,@"-cockpit-inside.png");
    const float above=pose(field.top()+50,@"-cockpit-above.png");
    bf::demand(below==0&&inside>.2f&&above==0,"Cockpit mist failed the below / inside / above crossing");
    const float time=active->surfaceState.x;
    const auto advected=dense+bf::V3{field.driftX*6,0,field.driftZ*6};
    bf::demand(std::abs(field.densityAt(advected.x,dense.y,advected.z,time+6)-field.densityAt(dense.x,dense.y,dense.z,time))<.0001f,
        "Cloud shape failed to follow the authored moving layer");
    std::cout<<"PASS "<<world.modelDefinition(aircraft.modelIndex).name<<" pilot camera at "<<field.bottom()-50<<", "<<dense.y<<", "<<field.top()+50
        <<" m, in-cloud visibility weights "<<below<<", "<<inside<<", "<<above<<std::endl;
    std::cout<<"PASS wake sky, cloud pixels="<<cloudPixels<<", drift="<<driftPixels<<", flare="<<flarePixels<<", hangar blocked all five samples"<<std::endl;
    return;
}
