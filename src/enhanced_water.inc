// SPDX-License-Identifier: GPL-3.0-or-later
// The Enhanced water's maths: travelling waves, reflection and shore foam. Written for
// this client, not taken from any other game. Compiled into the Metal shader text and,
// as plain C++, into tests/enhanced_water.cpp. Each side supplies waterVec2/waterVec3,
// so nothing in here needs a vector constructor.
OPENBF42_ENHANCED_WATER(
inline float waterSaturate(float x){return x<0.f?0.f:(x>1.f?1.f:x);}
inline float waterWaveNumber(float wavelength){return 6.2831853f/wavelength;}
// Deep-water waves: a wave of number k runs at sqrt(g/k) metres a second.
inline float waterWavePhase(float2 xz,float time,float2 direction,float wavelength){
    float k=waterWaveNumber(wavelength);
    return k*(xz.x*direction.x+xz.y*direction.y)-sqrt(9.81f*k)*time;
}
// Waves shorter than about four pixels would only flicker, so they fade out.
inline float waterWaveFade(float wavelength,float footprint){return waterSaturate(wavelength/(4.f*footprint)-1.f);}
// steepness is the height times the wave number: 0.1 is a gentle sea.
inline float waterWaveHeight(float2 xz,float time,float2 direction,float wavelength,float steepness,float footprint){
    return steepness/waterWaveNumber(wavelength)*sin(waterWavePhase(xz,time,direction,wavelength))*waterWaveFade(wavelength,footprint);
}
inline float2 waterWaveSlope(float2 xz,float time,float2 direction,float wavelength,float steepness,float footprint){
    return direction*(steepness*cos(waterWavePhase(xz,time,direction,wavelength))*waterWaveFade(wavelength,footprint));
}
inline float2 waterTurn(float2 v,float angle){float c=cos(angle),s=sin(angle);return waterVec2(v.x*c-v.y*s,v.x*s+v.y*c);}
// One wave's height and slope from one phase: x height, y and z slope along x and z.
inline float3 waterWave(float2 xz,float time,float2 direction,float wavelength,float steepness,float footprint){
    float phase=waterWavePhase(xz,time,direction,wavelength),fade=waterWaveFade(wavelength,footprint);
    float slope=steepness*cos(phase)*fade;
    return waterVec3(steepness/waterWaveNumber(wavelength)*sin(phase)*fade,direction.x*slope,direction.y*slope);
}
inline float2 waterTurnBy(float2 v,float c,float s){return waterVec2(v.x*c-v.y*s,v.x*s+v.y*c);}
// Six waves spread around the wind, from long, gentle swells to short ripples. The turns are
// 0.5, -0.6, 1.1, -1.3 and 0.25 radians, written as their cosines and sines.
inline float3 waterSurfaceWaves(float2 xz,float time,float2 wind,float footprint,float strength){
    float3 w=waterWave(xz,time,wind,38.f,.05f,footprint)
        +waterWave(xz,time,waterTurnBy(wind,.87758f,.47943f),21.f,.07f,footprint)
        +waterWave(xz,time,waterTurnBy(wind,.82534f,-.56464f),12.5f,.09f,footprint)
        +waterWave(xz,time,waterTurnBy(wind,.45360f,.89121f),7.3f,.1f,footprint)
        +waterWave(xz,time,waterTurnBy(wind,.26750f,-.96356f),4.1f,.07f,footprint)
        +waterWave(xz,time,waterTurnBy(wind,.96891f,.24740f),2.3f,.05f,footprint);
    return w*strength;
}
inline float waterSurfaceHeight(float2 xz,float time,float2 wind,float footprint,float strength){
    return waterSurfaceWaves(xz,time,wind,footprint,strength).x;
}
inline float2 waterSurfaceSlope(float2 xz,float time,float2 wind,float footprint,float strength){
    float3 w=waterSurfaceWaves(xz,time,wind,footprint,strength);return waterVec2(w.y,w.z);
}
inline float3 waterSurfaceNormal(float2 xz,float time,float2 wind,float footprint,float strength){
    float2 s=waterSurfaceSlope(xz,time,wind,footprint,strength);
    return normalize(waterVec3(-s.x,1.f,-s.y));
}
// How much of the sky the water reflects: 2% looking straight down, all of it at the horizon.
inline float waterFresnel(float cosine){float m=1.f-waterSaturate(cosine);float m2=m*m;return .02f+.98f*m2*m2*m;}
// Foam within 16 m of land and less than 3 m deep, strongest at the edge, with bands
// running in towards the beach. pattern (0 to 1) comes from the map's own water texture.
inline float waterFoam(float shore,float depth,float pattern,float time){
    float nearShore=(1.f-waterSaturate(shore/16.f))*(1.f-waterSaturate(depth/3.f));
    float edge=1.f-waterSaturate(depth/.5f);
    float rolling=.5f+.5f*sin(shore*.8f-time*1.4f);
    float amount=nearShore*(.45f*edge+.55f*rolling*rolling);
    return waterSaturate(amount*(.35f+.9f*pattern)*1.4f);
}

// The water's own detail, in place of the map's water texture.
inline float waterMax(float a,float b){return a>b?a:b;}
inline float waterFract(float x){return x-floor(x);}
// A repeatable random number from 0 to 1 for each whole-numbered cell, without sine.
inline float waterHash(float x,float y){
    float a=waterFract(x*.1031f),b=waterFract(y*.1031f);
    float d=a*(b+33.33f)+b*(a+33.33f)+a*(a+33.33f);
    return waterFract((a+b+2.f*d)*(a+d));
}
// Smooth noise from 0 to 1, with its slope: x is the value, y and z its rate of change along x and z.
inline float3 waterNoise(float2 p){
    float ix=floor(p.x),iz=floor(p.y),fx=p.x-ix,fz=p.y-iz;
    float ux=fx*fx*fx*(fx*(fx*6.f-15.f)+10.f),uz=fz*fz*fz*(fz*(fz*6.f-15.f)+10.f);
    float dux=30.f*fx*fx*(fx*(fx-2.f)+1.f),duz=30.f*fz*fz*(fz*(fz-2.f)+1.f);
    float a=waterHash(ix,iz),b=waterHash(ix+1.f,iz),c=waterHash(ix,iz+1.f),d=waterHash(ix+1.f,iz+1.f);
    float k=a-b-c+d;
    return waterVec3(a+(b-a)*ux+(c-a)*uz+k*ux*uz,dux*((b-a)+k*uz),duz*((c-a)+k*ux));
}
// Small drifting ripples, 1.6 m and 0.6 m across, that break up the regular waves close by.
inline float2 waterRippleSlope(float2 xz,float time,float footprint){
    float3 a=waterNoise(waterVec2(xz.x/1.6f+time*.21f,xz.y/1.6f-time*.13f));
    float3 b=waterNoise(waterVec2(xz.x/.6f-time*.31f,xz.y/.6f+time*.27f));
    return waterVec2(a.y,a.z)*(.1f/1.6f*waterWaveFade(3.2f,footprint))+waterVec2(b.y,b.z)*(.04f/.6f*waterWaveFade(1.2f,footprint));
}
// The map's water colour: the hue of its textures times its tint, shallow to deep over its colour
// depth, brighter in the shallows where sunlight comes back up from the bottom, then darker and
// richer further down, where light is lost in the water.
inline float3 waterBodyColour(float3 hue,float3 shallowTint,float3 deepTint,float colorDepth,float depth){
    float down=waterSaturate(depth/waterMax(colorDepth,.01f));
    float3 colour=hue*(shallowTint+(deepTint-shallowTint)*down)*(1.6f-.6f*down);
    float luma=colour.x*.3f+colour.y*.59f+colour.z*.11f;
    float3 rich=(colour-waterVec3(luma,luma,luma))*1.7f+waterVec3(luma,luma,luma)*.85f;
    rich=waterVec3(waterMax(rich.x,0.f),waterMax(rich.y,0.f),waterMax(rich.z,0.f));
    return colour+(rich-colour)*waterSaturate((depth-colorDepth)/(3.f*colorDepth+6.f));
}
// How solid the water is, as the original's corners have it: the map's value above dry ground,
// otherwise clear at the edge and solid at the map's alpha depth.
inline float waterAlpha(float depth,float alphaDepth,float shallowAlpha){
    if(depth<0.f)return shallowAlpha;
    if(alphaDepth<=0.f)return depth>0.f?1.f:0.f;
    return waterSaturate(depth/alphaDepth);
}
// The whole surface. view points from the water to the eye; sun towards the sun. Colours are the
// map's: glint its water highlight, light and ambient its sunlight, horizon its fog, zenith its sky.
inline float4 waterShade(float3 hue,float3 shallowTint,float3 deepTint,float colorDepth,float alphaDepth,float shallowAlpha,
    float depth,float shore,float2 xz,float3 view,float footprint,float time,float2 wind,float strength,
    float3 sun,float3 glint,float3 light,float3 ambient,float3 horizon,float3 zenith){
    float wet=waterMax(depth,0.f);
    float calm=waterSaturate(footprint/1.5f); // far away the water settles into a mirror
    float patches=waterNoise(waterVec2(xz.x/45.f+time*.01f,xz.y/45.f-time*.007f)).x;
    float gusts=.55f+.9f*waterNoise(waterVec2(xz.x/90.f-time*.02f,xz.y/90.f+time*.015f)).x; // rougher and calmer stretches
    float3 waves=waterSurfaceWaves(xz,time,wind,footprint,strength*gusts*(.35f+.65f*waterSaturate(wet/6.f)));
    float2 slope=waterVec2(waves.y,waves.z)+waterRippleSlope(xz,time,footprint)*(1.f-.7f*calm);
    float3 normal=normalize(waterVec3(-slope.x,1.f,-slope.y));
    float facing=dot(normal,view);
    float fresnel=waterFresnel(facing);
    float3 mirrored=normal*(2.f*facing)-view;
    mirrored.y=mirrored.y<0.f?-mirrored.y:mirrored.y;
    float towardSun=waterSaturate(dot(mirrored,sun));
    float toward2=towardSun*towardSun,toward4=toward2*toward2;
    float3 sky=horizon+(zenith-horizon)*sqrt(waterSaturate(mirrored.y))+glint*(toward4*toward4*.2f);
    float3 body=waterBodyColour(hue,shallowTint,deepTint,colorDepth,wet)*(.9f+.2f*patches);
    // The original water ignores the map's light, so only the change across the waves is applied.
    float3 daylight=ambient+light*waterSaturate(sun.y);
    float brightness=waterMax(daylight.x*.3f+daylight.y*.59f+daylight.z*.11f,.3f); // a dim map gives at most a little over 3 times
    float3 lit=body*((ambient+light*waterSaturate(dot(normal,sun)))/brightness);
    // Light that shines through a wave: a lighter, greener glow on the side facing the viewer when the sun is behind it.
    float behind=waterSaturate(-(view.x*sun.x+view.z*sun.z)/waterMax(sqrt(view.x*view.x+view.z*view.z),.001f));
    float crest=waterSaturate(.5f+waves.x*1.2f);
    lit=lit+hue*shallowTint*(light/brightness)*(behind*behind*behind*crest*.35f*(1.f-calm));
    // The sun's highlight: a sharp core and a softer edge, wider far away.
    float3 halfway=normalize(view+sun+waterVec3(0.f,1e-4f,0.f)); // "half" is a type in Metal; never zero
    float nh=waterSaturate(dot(normal,halfway));
    float rough=.22f+.22f*calm;float a2=rough*rough*rough*rough;
    float denominator=nh*nh*(a2-1.f)+1.f;
    float highlight=a2/(3.14159f*denominator*denominator)*waterFresnel(dot(halfway,view))*.25f/waterMax(facing,.05f);
    // Foam at the shore, and a few whitecaps on steep crests in deep open water.
    float pattern=waterNoise(waterVec2(xz.x/2.3f-time*.05f,xz.y/2.3f+time*.04f)).x;
    pattern=.5f+(pattern-.5f)*waterWaveFade(4.6f,footprint); // evens out far away instead of flickering
    float slopeSize=sqrt(slope.x*slope.x+slope.y*slope.y);
    float caps=waterSaturate((slopeSize-.32f)*6.f)*waterSaturate((pattern-.62f)*5.f)*waterSaturate((wet-3.f)/6.f)*strength*(1.f-calm);
    float foam=waterMax(waterFoam(shore,depth,pattern,time),caps);
    float3 colour=lit+(sky-lit)*fresnel+glint*(highlight<1.4f?highlight:1.4f)*(1.f-foam);
    colour=colour+((daylight/brightness)*waterVec3(.84f,.88f,.86f)-colour)*foam;
    // Even clear water shows its colour once it is a little deep; the map's own value takes over beyond.
    // Above dry ground the map's own value decides, as in the original.
    float wetEdge=waterSaturate(depth*4.f+1.f);
    float alpha=waterMax(waterMax(waterAlpha(depth,alphaDepth,shallowAlpha),.38f*waterSaturate(wet/.8f)),fresnel*.9f*wetEdge);
    return waterVec4(colour,alpha+(1.f-alpha)*foam*.8f*wetEdge);
}
)
