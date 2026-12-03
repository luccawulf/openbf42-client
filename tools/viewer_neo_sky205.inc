// SPDX-License-Identifier: GPL-3.0-or-later
if(const char* expected=std::getenv("OPENBF42_AUDIT_NEO_SKY")){
    if(std::string(expected)=="off"){
        bf::demand(!active->cloudTexture&&!active->opticsTexture,"Opt-in sky appeared on another map or mod");
        std::cout<<"PASS unmodified sky "<<map<<std::endl;return;
    }
    bf::demand(active->cloudTexture&&active->opticsTexture,"Neo sky art/level selection failed");
    const auto& sky=active->modSky;
    bf::demand(sky.elements.size()==6&&sky.cloud.height==3500&&sky.cloud.speed.x==-.03f,"Wrong authored Wake sun or cloud controls");
    const auto base=output.stringByDeletingPathExtension;
    auto picture=[&](NSString* suffix){auto file=[base stringByAppendingString:suffix];
        [active snapshot:file width:960 height:640 worldOnly:YES];return file;};
    auto aim=[&](bf::V3 eye,bf::V3 direction){active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,eye+direction));};
    const float middle=active->extent/2;
    const bf::V3 openEye={middle,250,middle};
    auto heading=simd_normalize(sky.sun+bf::cameraRight(sky.sun)*.16f);
    aim(openEye,heading);picture(@"-warm.png");
    const auto clear=picture(@"-sky.png");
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
    const auto flarePixels=presentationPixelDifference(clear,clouds,2);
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
    active->snapshotCamera.reset();
    std::cout<<"PASS wake sky, cloud pixels="<<cloudPixels<<", drift="<<driftPixels<<", flare="<<flarePixels<<", hangar blocked all five samples"<<std::endl;
    return;
}
