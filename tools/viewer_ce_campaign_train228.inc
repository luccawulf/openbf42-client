// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_CE_CAMPAIGN_TRAIN")){
    auto& scene=active->scene;auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
    const auto& routes=active->vehicleModels.importedActorRoutes.at("cet18_train");
    bf::demand(routes.size()==1&&routes[0].mode=='g'&&routes[0].points.size()==26,"Original guard route lost");
    auto it=std::find_if(scene.objects.begin(),scene.objects.end(),[](const auto& o){return o.name=="cet18_train";});
    bf::demand(it!=scene.objects.end(),"Missing type-18 locomotive");
    const auto root=it->world;
    auto bearing=routes[0].points[1]-routes[0].points[0];bearing.y=0;
    bf::demand(simd_distance(root.columns[3].xyz,routes[0].points[0])<.001f&&
               simd_dot(root.columns[2].xyz,simd_normalize(bearing))>.99999f,"Incorrect type-18 route placement");
    std::map<std::string,unsigned> counts;
    float top=-INFINITY;bf::V3 roof{};
    uint64_t coachId=0;
    for(const auto& shape:scene.colliders){
        if(shape.sceneInstance==SIZE_MAX)continue;
        const auto& instance=scene.instances.at(shape.sceneInstance);
        const auto& owner=scene.objects.at(instance.sceneObject);
        if(owner.rootId!=it->objectId)continue;
        ++counts[owner.name];
        if(owner.name=="cet18_car2whe")
            bf::demand(scene.meshes.at(instance.mesh).parts.empty(),"Hidden train spring has a visible wheel");
        if(owner.name!="cet18_gwagon")continue;
        for(const auto& t:shape.triangles){
            const auto n=simd_cross(t.b-t.a,t.c-t.a);
            const auto c=(t.a+t.b+t.c)/3.f;
            if(c.y>top&&std::abs(n.y)>.95f*simd_length(n)){top=c.y;roof=c;coachId=owner.objectId;}
        }
    }
    bf::demand(counts==std::map<std::string,unsigned>{{"cet18_train",1},{"cet18_cwagon",1},{"cet18_gwagon",2},{"cet18_car2whe",16}}&&coachId,
               "Incorrect type-18 rolling stock or wheel collision count");
    auto start=soldier.state().object.worldTransform();auto pose=start;
    pose.columns[3].xyz=roof+bf::V3{0,1.07f,0};
    soldier.relocateLiving(pose);
    unsigned hits=0;
    soldier.observeSceneryContact([&](uint64_t id){if(id==coachId)++hits;});
    for(unsigned tick=0;tick<30;++tick)world.step(soldier,{});
    soldier.observeSceneryContact({});
    bf::demand(hits&&std::abs(soldier.state().object.worldPosition().y-roof.y)<1.5f,"Soldier fell through the freight car");
    bf::JeepLiveInput enter{};enter.use=true;world.step(soldier,enter);
    bf::demand(!world.driving()&&!soldier.seated(),"Freight car incorrectly offered a seat");
    auto camera=start;
    camera.columns[3].xyz=root.columns[3].xyz+root.columns[0].xyz*12.f+bf::V3{0,2,0};
    soldier.relocateLiving(camera);
    [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-rail.png"] width:960 height:640];
    soldier.relocateLiving(start);
    std::cout<<"PASS "<<map<<" campaign locomotive, tender, two freight cars, sixteen hidden supports, 26-point heading, "<<hits<<" soldier contacts and no driver seat"<<std::endl;
}
