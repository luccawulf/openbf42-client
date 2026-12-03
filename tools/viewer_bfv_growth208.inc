// SPDX-License-Identifier: GPL-3.0-or-later
if(const char* run=std::getenv("OPENBF42_AUDIT_BFV_GROWTH")){
    if(std::string(run)=="off"){
        bf::demand(!active->scene.bfvForest&&!active->undergrowth&&active->forestDraw.patches.empty(),
            "Unmodified level loaded BFV vegetation");
    }else{
        bf::demand(active->scene.bfvForest&&active->undergrowth&&!active->forestDraw.patches.empty(),
            "Expected both BFV vegetation layers on the selected map");
        const auto& terrain=active->terrain;
        const auto base=output.stringByDeletingPathExtension;
        auto shot=[&](NSString* name){
            auto path=[base stringByAppendingFormat:@"-%@.png",name];
            [active snapshot:path width:1280 height:800 worldOnly:YES];
            return path;
        };
        // Ordinary ground-level view from the jungle near the bunker control point.
        // Use an actual generated tree so the audit exercises the input WST and masks.
        const bf::V3 landmark={2222,0,1634};
        const bf::Instance* selected=nullptr;
        float closest=INFINITY;
        for(const auto& i:active->scene.instances){
            if(!i.bfvForest)continue;
            const float d=simd_distance_squared(i.matrix.columns[3].xz,landmark.xz);
            if(d<closest){closest=d;selected=&i;}
        }
        bf::demand(selected,"No canopy placement near the test area");
        auto pos=selected->matrix.columns[3].xyz;
        bf::V3 eye=pos+bf::V3{-8,0,-6};
        eye.y=terrain.heightAt(eye.x,eye.z)+1.75f;
        auto look=pos+bf::V3{6,0,4};look.y=terrain.heightAt(look.x,look.z)+2.7f;
        active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,look));
        active->auditTreeSwayTime=0;
        shot(@"warm");auto full=shot(@"jungle");
        const size_t near=active->forestDraw.nearCount,far=active->forestDraw.farCount;
        const bool resident=active->residentGrass.has_value();
        const size_t tufts=resident?active->residentGrass->drawn:active->undergrowth->visiblePlants;
        active->auditHideUndergrowth=true;auto canopy=shot(@"canopy");
        active->forestDraw.hidden=true;auto bare=shot(@"baseline");
        const size_t coverPixels=presentationPixelDifference(full,canopy,2),forestPixels=presentationPixelDifference(canopy,bare,2);
        std::cout<<"BFV undergrowth: "<<tufts<<" visible; "<<coverPixels<<" changed pixels. Canopy: "<<near
            <<" near, "<<far<<" far; "<<forestPixels<<" changed pixels. Camera "<<eye.x<<","<<eye.y<<","<<eye.z<<std::endl;
        bf::demand(tufts&&coverPixels>100&&near&&(resident?far==0:far>0)&&forestPixels>100,"BFV growth missing in composed Metal frame");
        active->forestDraw.hidden=false;active->auditHideUndergrowth=false;
        // Move the camera and return; cache eviction must not move any plants.
        auto distant=eye+bf::V3{-86,0,-52};distant.y=terrain.heightAt(distant.x,distant.z)+14;
        active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(distant,look));
        shot(@"distant");
        active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,look));
        auto back=shot(@"returned");
        bf::demand(presentationPixelDifference(full,back,2)==0,"Vegetation moved after returning to the original camera");
        if(std::string(run)=="resident"){
            bf::demand(resident&&active->forestDraw.resident&&active->undergrowth->cache.empty(),
                "Travel triggered grass streaming in the whole-map variant");
            auto camera=[&](float x,float z,float height,float dx,float dz,float targetHeight){
                bf::V3 from={x,terrain.heightAt(x,z)+height,z};
                bf::V3 to={x+dx,terrain.heightAt(x+dx,z+dz)+targetHeight,z+dz};
                active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(from,to));
            };
            camera(2058,1730,2.2f,-45,32,2);shot(@"valley");
            camera(1270,2232,5,38,-22,3);shot(@"coast");
            camera(1742,1730,2,35,-15,2);shot(@"road");
            auto timing=[&](const char* name){
                std::array<double,7> gpu,encode;
                for(size_t frame=0;frame<=gpu.size();++frame){
                    [active snapshot:nil width:1280 height:800 worldOnly:YES];
                    if(frame){gpu[frame-1]=active->snapshotGpuSeconds*1000;encode[frame-1]=active->snapshotEncodeSeconds*1000;}
                }
                std::sort(gpu.begin(),gpu.end());std::sort(encode.begin(),encode.end());
                std::cout<<name<<" median GPU "<<gpu[3]<<" ms, command encoding "<<encode[3]<<" ms"<<std::endl;
            };
            auto ground=[&]{camera(2058,1730,2.2f,-45,32,2);};
            auto air=[&]{camera(1980,1590,310,100,180,0);};
            ground();timing("whole map / valley");air();timing("whole map / air");
            auto airFull=shot(@"air");
            const auto drawn=active->residentGrass->drawn;
            std::cout<<active->residentGrass->total<<" resident tufts, "<<active->residentGrass->blocks.size()
                <<" blocks, "<<drawn<<" tufts and "<<active->forestDraw.nearCount<<" canopy clusters submitted from air"<<std::endl;
            active->auditHideUndergrowth=true;auto airNoGrass=shot(@"air-canopy");
            const auto pixels=presentationPixelDifference(airFull,airNoGrass,2);
            active->auditHideUndergrowth=false;
            auto saved=std::move(active->residentGrass);active->residentGrass.reset();
            active->forestDraw.resident=false;
            air();timing("streamed / air");const auto airStreamed=active->undergrowth->visiblePlants;
            ground();timing("streamed / valley");
            active->residentGrass=std::move(saved);active->forestDraw.resident=true;
            std::cout<<"Distant grass changed "<<pixels<<" aerial pixels; streamed grass submitted "<<airStreamed<<std::endl;
            bf::demand(drawn>0&&airStreamed==0&&pixels>100,"Distant grass missing from the aerial frame");
        }
        active->auditTreeSwayTime.reset();active->snapshotCamera.reset();
        std::cout<<"PASS both BFV vegetation layers rendered and stayed in place on "<<map<<std::endl;
    }
}
