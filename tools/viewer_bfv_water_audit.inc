// SPDX-License-Identifier: GPL-3.0-or-later
static void auditBfvWater(Renderer* r,NSString* prefix){
    auto& water=*r->waterAppearance.bfv;
    const auto& t=r->terrain;
    // Select open water using the actual terrain around the observation point.
    float best=-INFINITY;bf::V3 eye{};
    for(float z=64;z<t.worldSize-64;z+=16)for(float x=64;x<t.worldSize-64;x+=16){
        float shallowest=INFINITY;
        for(float dz:{-12.f,0.f,12.f})for(float dx:{-12.f,0.f,12.f})
            shallowest=std::min(shallowest,t.waterLevel-t.heightAt(x+dx,z+dz));
        if(shallowest>best){best=shallowest;eye={x,t.waterLevel+4,z};}
    }
    bf::demand(best>0,"No submerged terrain for BFV water audit");
    r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,eye+bf::V3{0,-3,5}));
    auto capture=[&](NSString* name){
        NSString* path=[prefix stringByAppendingString:name];[r snapshot:path width:640 height:480];
        return [[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:path]];
    };
    r->normalMapping=true;
    const float opacity=water.opacity;
    water.opacity=0;auto off=capture(@"-bed.png");water.opacity=opacity;
    auto on=capture(@"-surface.png");
    auto difference=[&](NSBitmapImageRep* first,NSBitmapImageRep* second){
        bf::demand(first&&second&&first.bitsPerPixel==32&&second.bitsPerPixel==32,"Invalid water audit capture");
        size_t changed=0;
        for(int y=0;y<first.pixelsHigh;y++){
            const auto* a=first.bitmapData+y*first.bytesPerRow;
            const auto* b=second.bitmapData+y*second.bytesPerRow;
            for(int x=0;x<first.pixelsWide;x++)if(std::memcmp(a+x*4,b+x*4,3))++changed;
        }
        return changed;
    };
    const auto surface=difference(off,on);
    bf::demand(r->waterCellsDrawn&&surface>2048,"BFV water made no visible surface");
    size_t animation=0;
    if(water.frames.size()>1){
        // Change only the selected normal frame. Keep the scene, camera,
        // shader time, animated foliage and sky identical between captures.
        const auto current=water.frameAt(r->surfaceState.x),next=(current+water.frames.size()/2)%water.frames.size();
        std::swap(r->bfvWaterTextures.frames[current],r->bfvWaterTextures.frames[next]);auto changed=capture(@"-sequence.png");
        std::swap(r->bfvWaterTextures.frames[current],r->bfvWaterTextures.frames[next]);animation=difference(on,changed);
        bf::demand(animation>128,"BFV sequence did not affect reflected water");
    }
    r->normalMapping=false;auto flat=capture(@"-flat.png");r->normalMapping=true;
    bf::demand(difference(flat,off)>2048,"Disabling normal maps hid the water");
    if(water.reflectivity>0)bf::demand(difference(flat,on)>128,"Normal mapping did not change the water reflection");

    // Capture the shoreline at eye level as well as the fixed comparison.
    float nearest=INFINITY;bf::V3 bank{};
    for(float z=16;z<t.worldSize-16;z+=16)for(float x=16;x<t.worldSize-16;x+=16){
        if(t.heightAt(x,z)<t.waterLevel+1)continue;
        const auto distance=(x-eye.x)*(x-eye.x)+(z-eye.z)*(z-eye.z);
        if(distance<nearest){nearest=distance;bank={x,t.waterLevel+1,z};}
    }
    if(std::isfinite(nearest)&&nearest>0){
        const auto look=simd_normalize(bf::V3{bank.x-eye.x,0,bank.z-eye.z});
        const auto camera=bank-look*std::min(60.f,std::sqrt(nearest)*.5f)+bf::V3{0,2,0};
        r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(camera,bank));capture(@"-shore.png");
    }
    if(r->belowWaterSurface.side()){
        auto& lower=*r->waterAppearance.bfvBelow;
        // Under the heightfield, above the authored second plane, facing down.
        const bf::V3 below={eye.x,t.waterBelowLevel+2.f,eye.z};r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(below,below+bf::V3{0,-3,2}));
        bf::demand(t.waterLevelAt(below)==t.waterBelowLevel,"Underground soldier selected upper water");
        const float opacity=lower.opacity;
        lower.opacity=0;auto bed=capture(@"-lower-bed.png");lower.opacity=opacity;auto surface=capture(@"-lower-surface.png");
        const auto changed=difference(bed,surface);bf::demand(changed>2048,"BFV underground water made no visible surface");
        std::cout<<"PASS BFV lower water height="<<t.waterBelowLevel<<" opacity="<<opacity<<" reflection="<<lower.reflectivity
            <<" surface_pixels="<<changed<<"\n";
    }
    std::cout<<"PASS BFV water frames="<<water.frames.size()<<" visible_cells="<<r->waterCellsDrawn
        <<" surface_pixels="<<surface<<" animation_pixels="<<animation<<" depth="<<best<<"\n";
}
