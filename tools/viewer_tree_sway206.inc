// SPDX-License-Identifier: GPL-3.0-or-later
if(const char* target=std::getenv("OPENBF42_AUDIT_TREE_SWAY")){
    if(std::string(target)=="none"){
        bf::demand(active->treeSwayInstances.empty(),"Static vegetation entered the sway draw list");
        std::cout<<"PASS "<<map<<" has no animated tree placements"<<std::endl;return;
    }
    auto tree=std::find_if(active->scene.instances.begin(),active->scene.instances.end(),[&](const auto& item){
        return item.treeSway&&bf::canonical(item.object)==bf::canonical(target);
    });
    bf::demand(tree!=active->scene.instances.end(),"Selected tree has no enabled sway");
    const auto& mesh=active->scene.meshes.at(tree->mesh);
    bf::V3 low={INFINITY,INFINITY,INFINITY},high=-low;
    for(const auto& part:mesh.parts)for(const auto& vertex:part.vertices){
        auto p=simd_mul(tree->matrix,simd_make_float4(vertex.position,1.f)).xyz;
        low=simd_min(low,p);high=simd_max(high,p);
    }
    const float height=high.y-low.y;
    const auto top=(low+high)*.5f+bf::V3{0,height*.22f,0};
    auto aim=[&](bf::V3 eye){
        active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,top));
    };
    auto shot=[&](float time,NSString* suffix){
        active->auditTreeSwayTime=time;
        auto file=[output.stringByDeletingPathExtension stringByAppendingString:suffix];
        [active snapshot:file width:960 height:640 worldOnly:YES];
        return file;
    };
    const bf::V3 nearEye=top+bf::V3{.25f,-.27f,-.85f}*height;
    aim(nearEye);
    shot(0,@"-tree-warm.png");
    auto still=shot(0,@"-tree.png");
    auto later=shot(.75f,@"-tree-later.png");
    auto repeat=shot(0,@"-tree-repeat.png");
    const auto movingPixels=presentationPixelDifference(still,later,2);
    bf::demand(movingPixels>50&&presentationPixelDifference(still,repeat,2)==0,
        "Nearby tree did not move visibly and repeat at the same time");
    aim(top+bf::V3{0,600,-200});
    shot(0,@"-far-warm.png");
    auto far=shot(0,@"-far.png"),farLater=shot(.75f,@"-far-later.png");
    bf::demand(presentationPixelDifference(far,farLater,2)==0,"Foliage swayed beyond the distance limit");
    if(std::getenv("OPENBF42_AUDIT_TREE_CLIP")){
        aim(nearEye);
        for(unsigned frame=0;frame<60;++frame)shot(float(frame)/15,[NSString stringWithFormat:@"-motion-%03u.png",frame]);
    }
    active->auditTreeSwayTime.reset();active->snapshotCamera.reset();
    std::cout<<"PASS "<<map<<" "<<target<<": "<<active->treeSwayInstances.size()
             <<" animated placements, "<<movingPixels<<" near pixels changed, far view and repeat stable"<<std::endl;
    return;
}
