// SPDX-License-Identifier: GPL-3.0-or-later
// The extended local grid is mostly open ocean. Retain every sample in
// nonuniform blocks, including their periodic border and normal stencil.
// A constant block plus halo is the same plane and lighting with two faces.
{
    constexpr uint32_t edge=64;
    const float step=extent/t.side;
    const auto height=[&](int x,int z){return t.renderHeight(x,z);};
    const auto point=[&](int x,int z){
        return float3{x*step-extent/2,height(x,z),z*step-extent/2};
    };
    for(int bz=0;bz<int(t.side);bz+=edge)for(int bx=0;bx<int(t.side);bx+=edge){
        const auto origin=point(bx,bz);
        bool flat=true;
        for(int z=bz-1;flat&&z<=bz+int(edge)+1;++z)
            for(int x=bx-1;x<=bx+int(edge)+1;++x)
                if(height(x,z)!=origin.y){flat=false;break;}
        const uint32_t stride=flat?edge:1,width=edge/stride+1;
        const uint32_t base=uint32_t(verts.size());
        bf::demand(verts.size()+width*width<=8u*1024*1024,"Extended terrain exceeds the detailed block budget");
        const auto first=inds.size();
        bf::GeometryBounds box{origin,origin};
        for(uint32_t row=0;row<width;++row)for(uint32_t col=0;col<width;++col){
            const int x=bx+col*stride,z=bz+row*stride;
            const auto p=point(x,z);
            box.minimum=simd_min(box.minimum,p);box.maximum=simd_max(box.maximum,p);
            const auto normal=normalize(float3{height(x-1,z)-height(x+1,z),2*step,height(x,z-1)-height(x,z+1)});
            const float l=.4f+.6f*std::max(0.f,dot(normal,normalize(float3{-.5f,1,.4f})));
            verts.push_back({{p.x,p.y,p.z,1},{normal.x,normal.y,normal.z,l},{float(col)/(width-1),float(row)/(width-1),1,step*edge/16},{0,0,0,0}});
            if(row+1==width||col+1==width)continue;
            const auto a=base+row*width+col,b=a+1,c=a+width,d=c+1;
            if((x+z)%2==0)inds.insert(inds.end(),{a,c,d,a,d,b});
            else inds.insert(inds.end(),{a,c,b,b,c,d});
        }
        terrainCells.push_back({box,first,inds.size()-first});
        terrainBlocks.push_back({box,terrainCells.size()-1,terrainCells.size()});
    }
}
