// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_CE_FORTRESS")){
    std::vector<bf::V3> buildings;
    for(size_t i=0;i<active->scene.instances.size();++i){
        const auto& instance=active->scene.instances[i];
        if(bf::canonical(instance.object)!="ceo_fact")continue;
        const auto& colliders=active->scene.colliders;
        bf::demand(std::any_of(colliders.begin(),colliders.end(),[i](const bf::Collider& c){
            return c.sceneInstance==i&&!c.triangles.empty();
        }),"Restored factory has no solid collision");
        buildings.push_back(instance.matrix.columns[3].xyz);
    }
    bf::demand(buildings.size()==4&&active->fog.viewDistance==1000,"Fortress lacks its four factories or requested sight distance");
    for(size_t i:{size_t(0),size_t(2)}){
        auto at=(buildings[i]+buildings[i+1])*.5f+bf::V3{0,8,0};
        active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(at+bf::V3{75,45,-90},at));
        auto suffix=i==0?@"-factories-west.png":@"-factories-east.png";
        [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:suffix] width:960 height:640 worldOnly:YES];
    }
    active->snapshotCamera.reset();
    std::cout<<"PASS four Fortress factory meshes with collision and 1,000 m view distance"<<std::endl;
    if(!std::getenv("OPENBF42_AUDIT_CE_WATER_FADE"))return;
}
if(std::getenv("OPENBF42_AUDIT_CE_WATER_FADE")){
    auto& water=active->terrain.finiteWater;
    bf::demand(water&&!active->finiteWaterDraws.empty(),"Water fade test needs original wet landscape faces");
    bf::V3 center{};float biggest=0;
    for(const auto& part:water->parts)for(size_t i=0;i+2<part.corners.size();i+=3){
        const auto a=part.corners[i].position,b=part.corners[i+1].position,c=part.corners[i+2].position;
        const float area=std::abs(simd_cross(b-a,c-a).y);
        if(area>biggest){biggest=area;center=(a+b+c)/3;}
    }
    auto capture=[&](float height,NSString* label){
        auto eye=center+bf::V3{0,height,-.01f*height};
        active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,center));
        auto prefix=[output.stringByDeletingPathExtension stringByAppendingString:label];
        auto scene=[&](NSString* suffix){
            auto path=[prefix stringByAppendingString:suffix];
            [active snapshot:path width:480 height:320 worldOnly:YES];
            return [[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:path]];
        };
        auto with=scene(@"-water.png");
        auto batches=std::move(active->finiteWaterDraws);active->finiteWaterDraws.clear();
        auto without=scene(@"-bed.png");active->finiteWaterDraws=std::move(batches);
        double sum=0;
        for(int y=155;y<165;++y)for(int x=235;x<245;++x){
            NSUInteger a[4]{},b[4]{};[with getPixel:a atX:x y:y];[without getPixel:b atX:x y:y];
            for(int i=0;i<3;++i)sum+=std::abs(int(a[i])-int(b[i]));
        }
        return sum/300.;
    };
    auto range=active->fog.viewDistance;
    auto near=capture(range*.20f,@"-close"),far=capture(range*.88f,@"-far");
    active->snapshotCamera.reset();
    std::cout<<"CE water contribution at near/far distances: "<<near<<"/"<<far<<std::endl;
    bf::demand(near>1&&far<.25,"Finite water did not fade with the original landscape horizon");
    return;
}
if(const char* expected=std::getenv("OPENBF42_AUDIT_PRECIPITATION201")){
    if(std::string(expected)=="dry"){
        bf::demand(!active->precipitation,"Dry map activated precipitation");
        std::cout<<"PASS dry map "<<map<<std::endl;
        return;
    }
    bf::demand(active->precipitation&&active->precipitationTexture,"Weather description or texture is absent");
    auto base=output.stringByDeletingPathExtension;
    auto picture=[&](NSString* suffix){
        [active snapshot:[base stringByAppendingString:suffix] width:960 height:640 worldOnly:YES];
    };
    for(unsigned i=0;i<4;++i){
        active->surfaceState.x+=1.f/30;
        picture(@"-precipitation.png");
    }
    bf::demand(active->precipitationVertices>0,"No weather geometry reached the scene");
    active->hidePrecipitationForAudit=true;
    picture(@"-without-precipitation.png");
    active->hidePrecipitationForAudit=false;
    std::cout<<"PASS "<<map<<" drew "<<active->precipitationVertices<<" precipitation vertices"<<std::endl;
    return;
}
