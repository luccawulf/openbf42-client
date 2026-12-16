// SPDX-License-Identifier: GPL-3.0-or-later
R"METAL(
struct NightLight {float4 positionRadius,colorCone,directionGlow;float4 roomAxes[3];};
struct NightFrame {float4 screen,ambientCount;uint4 tiles;};
float4 nightShade(float4 base,float4 pixel,float depth,device const NightFrame& frame,float3 groundNormal=float3(0)){
#ifdef OPENBF42_DAY
    return base;
#else
    if(frame.screen.x==0)return base;
    float3 p=float3(pixel.xy*frame.screen.xy+frame.screen.zw,1)*depth;
    // A face derivative makes a whole ground triangle cross the light's
    // facing threshold at once. Interpolate the shared height gradients
    // instead. Keep camera-facing geometric normals on the rigid meshes.
    float3 face=cross(dfdx(p),dfdy(p));
    if(dot(face,p)>0)face=-face;
    float3 normal=dot(groundNormal,groundNormal)>1e-12f?groundNormal:face;
    normal*=rsqrt(max(dot(normal,normal),1e-12f));
    float3 light=frame.ambientCount.xyz,exterior=0;
    device const NightLight* lights=reinterpret_cast<device const NightLight*>(&frame+1);
    device const uint* ranges=reinterpret_cast<device const uint*>(lights+frame.tiles.w);
    const uint2 tile=min(uint2(pixel.xy)/frame.tiles.x,frame.tiles.yz-1u);
    const uint cell=tile.y*frame.tiles.y+tile.x;
    device const uint* indices=ranges+frame.tiles.y*frame.tiles.z+1;
    for(uint i=ranges[cell];i<ranges[cell+1];++i){
        NightLight s=lights[indices[i]];
        float3 delta=p-s.positionRadius.xyz;
        float d2=dot(delta,delta),r=s.positionRadius.w;
        if(d2>=r*r)continue;
        float d=sqrt(max(d2,.0001f)),f=1-d/r;
        float cone=s.colorCone.w<0?1:smoothstep(s.colorCone.w,.98f,dot(delta/d,s.directionGlow.xyz));
        if(s.colorCone.w==-2.f){
            cone=smoothstep(.008f,.26f,dot(delta/d,s.directionGlow.xyz))*smoothstep(-.02f,.14f,dot(normal,-delta/d));
        }
        if(any(s.roomAxes[0].xyz!=0)){
            const float y=dot(delta,s.roomAxes[1].xyz);
            float3 local=abs(float3(dot(delta,s.roomAxes[0].xyz)+s.roomAxes[0].w,
                y>0?y/s.roomAxes[1].w:y,dot(delta,s.roomAxes[2].xyz)+s.roomAxes[2].w));
            cone*=smoothstep(-.01f,.25f,dot(normal,-delta/d));
            f*=1-smoothstep(.94f,1.f,max(local.x,max(local.y,local.z)));
        }
        if(s.colorCone.w==-2.f)exterior+=s.colorCone.rgb*(f*f*cone);
        else light+=s.colorCone.rgb*(f*f*cone);
    }
    light+=exterior/(1.f+.88f*max(exterior.x,max(exterior.y,exterior.z)));
    base.rgb*=light;return base;
#endif
}
)METAL"
