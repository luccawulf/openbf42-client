// SPDX-License-Identifier: GPL-3.0-or-later
R"METAL(
fragment float4 nightSkyFragment(CloudOut in [[stage_in]]){
    float3 dir=normalize(in.ray);
    float3 sky=mix(float3(.022,.031,.055),float3(.006,.010,.027),smoothstep(0.f,.78f,dir.y));
    // Cube-face star field fixed to the world. Resolve each point over its
    // pixel footprint to keep distant stars steady when the camera turns.
    float3 a=abs(dir);float2 uv;float seed;
    if(a.x>=max(a.y,a.z)){uv=dir.zy/a.x;seed=dir.x>0?11:29;}
    else if(a.y>=a.z){uv=dir.xz/a.y;seed=dir.y>0?47:61;}
    else{uv=dir.xy/a.z;seed=dir.z>0?73:97;}
    float2 grid=uv*105,cell=floor(grid);
    float3 h=fract(float3(cell.x,cell.y,seed)*float3(.1031,.1030,.0973));
    h+=dot(h,h.yzx+33.33f);h=fract((h.xxy+h.yzz)*h.zyx);
    float dist=length(fract(grid)-(.2f+.6f*h.xy));
    float foot=clamp(length(fwidth(grid))*.42f,.05f,.40f);
    float star=(1-smoothstep(.09f,.09f+foot,dist))*.09f/(.09f+foot);
    sky+=step(.915f,h.z)*smoothstep(.025f,.32f,dir.y)*star*float3(.72,.78,.88);
    float moon=length(dir-normalize(float3(-.55,.39,.73)));
    sky+=float3(.085,.10,.15)*exp(-moon*26.f);
    sky+=float3(.68,.74,.82)*(1-smoothstep(.016f,.016f+max(.0005f,fwidth(moon)),moon));
    return float4(sky,1);
}
struct NightGlow {float4 clip,color,size;};
struct GlowOut {float4 position [[position]];float2 uv;float3 color;};
vertex GlowOut nightGlowVertex(uint id [[vertex_id]],uint instance [[instance_id]],const device NightGlow* glows [[buffer(0)]]){
    const float2 corners[6]={float2(-1,-1),float2(1,-1),float2(-1,1),float2(-1,1),float2(1,-1),float2(1,1)};
    NightGlow g=glows[instance];float2 uv=corners[id];
    return {g.clip+float4(uv*g.size.xy*g.clip.w,0,0),uv,g.color.rgb};
}
fragment float4 nightGlowFragment(GlowOut in [[stage_in]]){
    float d=dot(in.uv,in.uv);
    if(d>=1)discard_fragment();
    return float4(in.color,.80f*exp(-d*13.f)+.18f*(1-d)*(1-d));
}
fragment float4 bubbleFragment(GlowOut in [[stage_in]]){
    float radius=length(in.uv);
    float rim=1.f-smoothstep(.03f,.24f,abs(radius-.75f));
    float highlight=1.f-smoothstep(.08f,.31f,length(in.uv-float2(-.38f,.46f)));
    return float4(.68f,.84f,.82f,in.color.r*(rim*.58f+highlight));
}
struct GoggleOut {float4 position [[position]];};
vertex GoggleOut goggleVertex(uint id [[vertex_id]]){
    const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)};
    return {float4(p[id],0,1)};
}
// Framebuffer fetch keeps the intensifier on the same MSAA colour attachment.
// HUD text is composited afterwards and stays legible.
fragment float4 goggleFragment(GoggleOut in [[stage_in]],float4 scene [[color(0)]],constant float4& frame [[buffer(14)]]){
    float2 offset=(in.position.xy-.5f*frame.xy)/frame.y;
    float tube=1-smoothstep(.405f,.475f,length(offset));
    float luma=dot(scene.rgb,float3(.25,.56,.19));
    float signal=1-exp(-max(0.f,luma)*12);
    float grain=fract(sin(dot(floor(in.position.xy)+frame.w,float2(12.9898,78.233)))*43758.5453f)-.5f;
    float3 phosphor=float3(.19,.94,.36)*(signal+.022f+.026f*grain);
    // Reflected light bleaches the brightest surfaces while leaving shadows
    // readable. The depth-tested direct beam controls whole-tube exposure.
    phosphor=mix(phosphor,float3(.73,.94,.76),.38f*smoothstep(.18f,.65f,luma));
    return float4(mix(phosphor,float3(.99,1,.99),frame.z*.985f)*tube,1);
}
fragment float4 cockpitNightFragment(Out in [[stage_in]],texture2d<float> tex [[texture(0)]],sampler samp [[sampler(0)]],constant float4* setup [[buffer(14)]]){
    float4 paint=tex.sample(samp,in.uv.xy);if(paint.a<setup[1].w)discard_fragment();
    float3 rgb=paint.rgb;float luma=dot(rgb,float3(.28,.55,.17));
    if(setup[1].z>0){
        // A few transports model the dashboard directly in the fuselage.
        // Add a local spill to the original shading on nearby painted metal.
        float reach=1-smoothstep(.65f,2.65f,abs(in.fogDepth));
        if(reach<=0)discard_fragment();
        return float4(setup[0].rgb*(.024f+.20f*luma)*(.55f+3*setup[1].x)*reach,1);
    }
    float bright=smoothstep(.26f,.85f,luma);
    float screen=max(0.f,rgb.g-max(rgb.r,rgb.b));
    float side=smoothstep(.18f,.95f,abs(2*in.position.x/setup[1].y-1));
    float3 panel=rgb*(float3(.049,.060,.076)+setup[0].rgb*setup[1].x*(.32f+side));
    return float4(panel+setup[0].rgb*(bright*luma+screen*.7f)*setup[0].w,paint.a);
}
)METAL"
