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
// One wave's height and slope from one phase: x height, y and z slope along x and z, and w the
// variance of the slope that is too small to draw at this footprint. start is its phase at the
// map's corner, so the waves don't all rise together there.
inline float4 waterWave(float2 xz,float time,float2 direction,float wavelength,float steepness,float start,float footprint){
    float phase=waterWavePhase(xz,time,direction,wavelength)+start,fade=waterWaveFade(wavelength,footprint);
    float slope=steepness*cos(phase)*fade;
    return waterVec4(waterVec3(steepness/waterWaveNumber(wavelength)*sin(phase)*fade,direction.x*slope,direction.y*slope),
        steepness*steepness*.5f*(1.f-fade*fade));
}
inline float2 waterTurnBy(float2 v,float c,float s){return waterVec2(v.x*c-v.y*s,v.x*s+v.y*c);}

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
// The same noise in cells size metres across, on a grid turned by an angle (its cosine c and sine s)
// so the cells don't line up with the map. The slope is along the map's x and z.
inline float3 waterTurnedNoise(float2 xz,float c,float s,float size,float2 offset){
    float3 n=waterNoise(waterVec2((xz.x*c-xz.y*s)/size+offset.x,(xz.x*s+xz.y*c)/size+offset.y));
    return waterVec3(n.x,(n.y*c+n.z*s)/size,(n.z*c-n.y*s)/size);
}

// Thirty-two waves, 48 m down to 2 m, each about 0.9 times the one before, so no two line up and
// no handful of them can add up to a pattern: a sea is a sum of countless waves, and with only a
// few the crests line up into a lattice, over the whole sea or within a patch of it. Their
// directions and starting phases come from golden-ratio sequences, which spread them evenly
// without repeating. As on a real sea, the longer waves keep within 0.55 radians of the wind and
// the shorter ones spread to 1.4, and groups of higher and lower waves come from the waves
// themselves. Over a few hundred metres their lines also bend by up to 7 m, and 7 m chop sits on
// top. Far away the shorter blocks would be faded out entirely, so they're skipped and only their
// slope's variance is counted.
// x is the height, y and z the slope along x and z, w the variance of the slope too small to
// draw at this footprint. The turns are written as their cosines and sines.
inline float4 waterSurfaceWaves(float2 xz,float time,float2 wind,float footprint,float strength){
    float2 drift=wind*(time*.6f);
    float3 a=waterTurnedNoise(xz-drift,.80902f,.58779f,80.f,waterVec2(3.7f,1.3f));   // a grid turned 36 degrees
    float3 b=waterTurnedNoise(xz-drift,.30902f,-.95106f,80.f,waterVec2(-5.1f,8.9f)); // and -72
    float2 bent=waterVec2(xz.x+14.f*a.x-7.f,xz.y+14.f*b.x-7.f);
    const float s=0.0318f; // each wave's steepness; all 32 together make a gentle sea
    float4 w=waterVec4(waterVec3(0.f,0.f,0.f),0.f);
    // 48 to 23 m
    w=w+waterWave(bent,time,waterTurnBy(wind,0.97824f,-0.20748f),48.0f,s,0.82f,footprint);
    w=w+waterWave(bent,time,waterTurnBy(wind,0.88030f,0.47442f),43.3f,s,5.56f,footprint);
    w=w+waterWave(bent,time,waterTurnBy(wind,0.99845f,0.05570f),39.1f,s,4.02f,footprint);
    w=w+waterWave(bent,time,waterTurnBy(wind,0.91114f,-0.41209f),35.3f,s,2.48f,footprint);
    w=w+waterWave(bent,time,waterTurnBy(wind,0.93152f,0.36370f),31.9f,s,0.94f,footprint);
    w=w+waterWave(bent,time,waterTurnBy(wind,0.99060f,-0.13676f),28.7f,s,5.68f,footprint);
    w=w+waterWave(bent,time,waterTurnBy(wind,0.77220f,-0.63538f),25.9f,s,4.14f,footprint);
    w=w+waterWave(bent,time,waterTurnBy(wind,0.97964f,0.20079f),23.4f,s,2.60f,footprint);
    if(footprint<5.28f){ // 21.1 to 10.3 m, faded out entirely from a footprint of a quarter of the longest
        w=w+waterWave(bent,time,waterTurnBy(wind,0.92937f,-0.36916f),21.1f,s,1.06f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.82911f,0.55909f),19.1f,s,5.81f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.99987f,-0.01592f),17.2f,s,4.26f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.78566f,-0.61865f),15.5f,s,2.72f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.92182f,0.38761f),14.0f,s,1.18f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.96050f,-0.27829f),12.7f,s,5.93f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.64956f,0.76031f),11.4f,s,4.39f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.98804f,0.15417f),10.3f,s,2.85f,footprint);
    }else w.w=w.w+0.004050f;
    if(footprint<2.33f){ // 9.3 to 4.5 m, faded out entirely from a footprint of a quarter of the longest
        w=w+waterWave(bent,time,waterTurnBy(wind,0.82753f,-0.56142f),9.3f,s,1.31f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.80008f,0.59989f),8.4f,s,6.05f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.99070f,-0.13605f),7.6f,s,4.51f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.57499f,-0.81816f),6.8f,s,2.97f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.93053f,0.36622f),6.2f,s,1.43f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.88896f,-0.45799f),5.6f,s,6.17f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.59129f,0.80646f),5.0f,s,4.63f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.99829f,0.05848f),4.5f,s,3.09f,footprint);
    }else w.w=w.w+0.004050f;
    if(footprint<1.02f){ // 4.1 to 2.0 m, faded out entirely from a footprint of a quarter of the longest
        w=w+waterWave(bent,time,waterTurnBy(wind,0.65016f,-0.75980f),4.1f,s,1.55f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.79937f,0.60084f),3.7f,s,0.01f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.95357f,-0.30117f),3.3f,s,4.76f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.28445f,0.95869f),3.0f,s,3.22f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.95446f,0.29834f),2.7f,s,1.67f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.75289f,-0.65815f),2.5f,s,0.13f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.57056f,0.82125f),2.2f,s,4.88f,footprint);
        w=w+waterWave(bent,time,waterTurnBy(wind,0.99625f,-0.08654f),2.0f,s,3.34f,footprint);
    }else w.w=w.w+0.004050f;
    float2 slope=waterVec2(w.y*(1.f+14.f*a.y)+w.z*14.f*b.y,w.y*14.f*a.z+w.z*(1.f+14.f*b.z)); // back from the bent lines
    // Chop: irregular bumps about 7 m across, half a metre high, that no sum of waves can repeat.
    float3 chop=waterTurnedNoise(xz-wind*(time*1.5f),.54464f,.83867f,7.f,waterVec2(-7.7f,4.4f)); // a grid turned 57 degrees
    float chopFade=waterWaveFade(10.f,footprint);
    float height=w.x+.5f*(chop.x-.5f)*chopFade;
    slope=slope+waterVec2(chop.y,chop.z)*(.5f*chopFade);
    float unseen=w.w+.0025f*(1.f-chopFade*chopFade);
    return waterVec4(waterVec3(height,slope.x,slope.y)*strength,unseen*strength*strength);
}
inline float waterSurfaceHeight(float2 xz,float time,float2 wind,float footprint,float strength){
    return waterSurfaceWaves(xz,time,wind,footprint,strength).x;
}
inline float2 waterSurfaceSlope(float2 xz,float time,float2 wind,float footprint,float strength){
    float4 w=waterSurfaceWaves(xz,time,wind,footprint,strength);return waterVec2(w.y,w.z);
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
    float4 waves=waterSurfaceWaves(xz,time,wind,footprint,strength*gusts*(.35f+.65f*waterSaturate(wet/6.f)));
    float rippleA=(1.f-.7f*calm)*waterWaveFade(3.2f,footprint),rippleB=(1.f-.7f*calm)*waterWaveFade(1.2f,footprint);
    float2 slope=waterVec2(waves.y,waves.z)+waterRippleSlope(xz,time,footprint)*(1.f-.7f*calm);
    float3 normal=normalize(waterVec3(-slope.x,1.f,-slope.y));
    float facing=dot(normal,view);
    // The waves and ripples too small to draw still tilt the water this way and that within the pixel,
    // so they blur its reflection: half the pixel tilted towards the eye by their spread, half away.
    // Ripples a few centimetres long, never drawn, are always there. Far out over the sea, the longer
    // waves that are drawn then show as soft swell, not bright stripes. 0.0015 and 0.0017 are the
    // slope variances of waterRippleSlope's two layers, rippleA and rippleB how much of each is drawn.
    float unseen=.012f+waves.w+.0015f*(1.f-rippleA*rippleA)+.0017f*(1.f-rippleB*rippleB);
    float spread=sqrt(unseen*.5f*waterSaturate(1.f-view.y*view.y));
    float fresnel=.5f*(waterFresnel(facing+spread)+waterFresnel(facing-spread));
    float3 mirrored=normal*(2.f*facing)-view;
    mirrored.y=mirrored.y<0.f?-mirrored.y:mirrored.y;
    float towardSun=waterSaturate(dot(mirrored,sun));
    float toward2=towardSun*towardSun,toward4=toward2*toward2;
    float skyUp=.5f*(sqrt(waterSaturate(mirrored.y+2.f*spread))+sqrt(waterSaturate(mirrored.y-2.f*spread)));
    float3 sky=horizon+(zenith-horizon)*skyUp+glint*(toward4*toward4*.2f);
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
