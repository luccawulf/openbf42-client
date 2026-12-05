// SPDX-License-Identifier: GPL-3.0-or-later
// The Enhanced water's maths: the waves read from a precomputed tile, reflection and shore foam.
// Written for this client, not taken from any other game. Compiled into the Metal shader text and,
// as plain C++, into tests/enhanced_water.cpp. Each side supplies waterVec2/waterVec3/waterVec4,
// so nothing in here needs a vector constructor.
//
// The waves cost almost nothing per pixel: water_tile.hpp sums 64 of them once into a small
// texture that repeats seamlessly, and the shader reads it four times, each copy turned from the
// wind and sized differently (waterLayerShape), and adds the four. No two copies share a size or a
// direction, so the sum never lines up into a pattern, near or far. The texture's mipmaps also say
// how much slope they smoothed away, which far away becomes roughness instead of vanishing.
OPENBF42_ENHANCED_WATER(
inline float waterSaturate(float x){return x<0.f?0.f:(x>1.f?1.f:x);}
inline float waterMax(float a,float b){return a>b?a:b;}
inline float2 waterTurnBy(float2 v,float c,float s){return waterVec2(v.x*c-v.y*s,v.x*s+v.y*c);}

// One texel of the wave tile, as water_tile.hpp stores it: x the height in tile lengths, y and z
// the slope along the tile's u and v, w the variance of the slope the mipmaps smoothed away.
inline float4 waterTileTexel(float4 texel){
    float u=(texel.x*2.f-1.f)*.4f,v=(texel.y*2.f-1.f)*.4f,rms=texel.w*.4f;
    return waterVec4(waterVec3((texel.z*2.f-1.f)*.01f,u,v),waterMax(rms*rms-u*u-v*v,0.f));
}
// The four copies of the tile: x and y the turn from the wind as its cosine and sine, z the size
// in metres, w how strong. Two broad ones for the swell, whose sizes don't divide into each other,
// one for the waves between and one for the ripples close by.
inline float4 waterLayerShape(int layer){
    if(layer==0)return waterVec4(waterVec3(.98007f,.19867f,253.f),.7f);  // 0.2 radians
    if(layer==1)return waterVec4(waterVec3(.93937f,-.34290f,173.f),.7f); // -0.35
    if(layer==2)return waterVec4(waterVec3(.85252f,.52269f,31.f),.9f);   // 0.55
    return waterVec4(waterVec3(.76484f,-.64422f,9.1f),.7f);              // -0.7
}
// Mipmaps blurrier than the GPU would pick: a wave shows fully only when it spans about eight
// pixels, so the finest waves never sparkle, and far away their slope turns into roughness.
inline float waterTileBias(){return 1.5f;}
// Where a point of the water reads a copy of the tile: u along the copy's direction, v across, in
// tile lengths. The copy drifts downwind at about the speed of its own waves.
inline float2 waterLayerUV(float2 xz,float time,float2 wind,int layer){
    float4 shape=waterLayerShape(layer);
    float2 d=waterTurnBy(wind,shape.x,shape.y);
    float drift=.35f*sqrt(shape.z)*time;
    return waterVec2(xz.x*d.x+xz.y*d.y-drift,xz.y*d.x-xz.x*d.y)/shape.z;
}
// One copy read from the tile, in metres along the map's x and z: x the height, y and z the slope,
// w the unseen slope's variance, all scaled by the copy's strength.
inline float4 waterLayer(float4 texel,float2 wind,int layer){
    float4 shape=waterLayerShape(layer);
    float2 d=waterTurnBy(wind,shape.x,shape.y);
    float4 t=waterTileTexel(texel);
    return waterVec4(waterVec3(t.x*shape.z,t.y*d.x-t.z*d.y,t.y*d.y+t.z*d.x)*shape.w,t.w*shape.w*shape.w);
}
inline float4 waterSurfaceFrom(float4 t0,float4 t1,float4 t2,float4 t3,float2 wind){
    return waterLayer(t0,wind,0)+waterLayer(t1,wind,1)+waterLayer(t2,wind,2)+waterLayer(t3,wind,3);
}
// Where foam gathers, 0 to 1: on the crests of the two smaller copies. Far away their mipmaps
// even it out to 0.5 instead of flickering.
inline float waterFoamPattern(float4 t2,float4 t3){return waterSaturate(.5f+(t2.z+t3.z-1.f)*2.4f);}
// Where the slow weather texture (water_tile.hpp, 16 random cells across) is read: 1500 m across, turned 36 degrees.
inline float2 waterWeatherUV(float2 xz){return waterVec2(xz.x*.80902f-xz.y*.58779f,xz.x*.58779f+xz.y*.80902f)/1500.f;}

// How much of the sky the water reflects: 2% looking straight down, all of it at the horizon.
inline float waterFresnel(float cosine){float m=1.f-waterSaturate(cosine);float m2=m*m;return .02f+.98f*m2*m2*m;}
// Foam within 16 m of land and less than 3 m deep, strongest at the edge, with bands
// running in towards the beach. pattern (0 to 1) says where it gathers.
inline float waterFoam(float shore,float depth,float pattern,float time){
    float nearShore=(1.f-waterSaturate(shore/16.f))*(1.f-waterSaturate(depth/3.f));
    float edge=1.f-waterSaturate(depth/.5f);
    float rolling=.5f+.5f*sin(shore*.8f-time*1.4f);
    float amount=nearShore*(.45f*edge+.55f*rolling*rolling);
    return waterSaturate(amount*(.35f+.9f*pattern)*1.4f);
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
// The water's normal where it is drawn (xyz), and how rough the sea is there (w): rougher and calmer
// stretches, calmer in the shallows.
inline float4 waterNormalAndSea(float depth,float4 surface,float2 weather,float strength){
    float wet=waterMax(depth,0.f);
    float sea=strength*(.55f+.9f*weather.x)*(.35f+.65f*waterSaturate(wet/6.f));
    float2 slope=waterVec2(surface.y,surface.z)*sea;
    return waterVec4(normalize(waterVec3(-slope.x,1.f,-slope.y)),sea);
}
// Where the water reflects the sky from (xyz): the eye's view mirrored in the surface, never below
// the horizon. w is how much the waves too small to draw blur the reflection: they tilt the water
// this way and that within the pixel. Ripples a few centimetres long, never drawn, are always there.
inline float4 waterReflection(float4 normalSea,float4 surface,float3 view){
    float3 normal=normalSea.xyz;float sea=normalSea.w;float facing=dot(normal,view);
    float unseen=.012f+surface.w*sea*sea;
    float spread=sqrt(unseen*.5f*waterSaturate(1.f-view.y*view.y));
    float3 mirrored=normal*(2.f*facing)-view;
    mirrored.y=mirrored.y<0.f?-mirrored.y:mirrored.y;
    return waterVec4(mirrored,spread);
}
// Where a direction above the horizon falls on the sky's picture (water_sky.hpp): x round the
// horizon from +z through +x, y from overhead (0) down to the horizon (1).
inline float2 waterSkyPictureUV(float3 d){
    float flat=sqrt(d.x*d.x+d.z*d.z);
    return waterVec2(atan2(d.x,d.z)*.15915494f+.5f,1.f-atan2(waterMax(d.y,0.f),flat)*.63661977f);
}
// Rain on the water (0.14.0): rings spreading where drops land, in 0.6 m squares, a drop in as many of
// them as the rain is strong, each ring growing to 0.14 m in 0.9 s (inside its square) and fading.
inline float waterFract(float x){return x-floor(x);}
inline float waterRingHash(float x,float y,float z){
    float a=waterFract(x*.1031f+z*.0977f),b=waterFract(y*.1030f+z*.1099f),c=waterFract((x+y)*.0973f+z*.13f);
    float d=a*(c+33.33f)+b*(a+33.33f)+c*(b+33.33f);a+=d;b+=d;c+=d;return waterFract((a+b)*c);
}
inline float2 waterRainRings(float2 xz,float time,float rain){
    if(rain<=0.f)return waterVec2(0.f,0.f);
    float cx=floor(xz.x/.6f),cz=floor(xz.y/.6f);
    float period=.9f,start=waterRingHash(cx,cz,1.f),cycle=floor(time/period+start),phase=time/period+start-cycle;
    if(waterRingHash(cx,cz,cycle+5.f)>rain*.6f)return waterVec2(0.f,0.f);
    float ox=(cx+.25f+.5f*waterRingHash(cx,cz,cycle+2.f))*.6f,oz=(cz+.25f+.5f*waterRingHash(cx,cz,cycle+3.f))*.6f;
    float dx=xz.x-ox,dz=xz.y-oz,d=sqrt(dx*dx+dz*dz),off=(d-phase*.14f)/.025f;
    float ring=exp(-off*off)*(1.f-phase)*.25f;
    return d>1e-4f?waterVec2(dx/d*ring,dz/d*ring):waterVec2(0.f,0.f);
}
// The whole surface. surface is the waves from waterSurfaceFrom; weather the slow random fields
// (x rougher or calmer, y darker or lighter patches); pattern where foam gathers. view points from
// the water to the eye; sun towards the sun. Colours are the map's: glint its water highlight,
// light and ambient its sunlight, horizon its fog, zenith its sky. skyPicture, when w is above 0,
// is what the water reflects in place of the blend from horizon to zenith: the map's own sky (and
// clouds) where the mirrored view points.
inline float4 waterShade(float3 hue,float3 shallowTint,float3 deepTint,float colorDepth,float alphaDepth,float shallowAlpha,
    float depth,float shore,float4 surface,float2 weather,float pattern,float3 view,float footprint,float time,float strength,
    float3 sun,float3 glint,float3 light,float3 ambient,float3 horizon,float3 zenith,float4 skyPicture){
    float wet=waterMax(depth,0.f);
    float calm=waterSaturate(footprint/1.5f); // far away the water settles into a mirror
    float4 normalSea=waterNormalAndSea(depth,surface,weather,strength);
    float sea=normalSea.w;float2 slope=waterVec2(surface.y,surface.z)*sea;float3 normal=normalSea.xyz;
    float facing=dot(normal,view);
    // The waves too small to draw blur the reflection: half the pixel tilted towards the eye by their
    // spread, half away. Far out over the sea, the longer waves that are drawn then show as soft
    // swell, not bright stripes.
    float4 reflection=waterReflection(normalSea,surface,view);
    float spread=reflection.w;float3 mirrored=reflection.xyz;
    float fresnel=.5f*(waterFresnel(facing+spread)+waterFresnel(facing-spread));
    float towardSun=waterSaturate(dot(mirrored,sun));
    float toward2=towardSun*towardSun,toward4=toward2*toward2;
    float skyUp=.5f*(sqrt(waterSaturate(mirrored.y+2.f*spread))+sqrt(waterSaturate(mirrored.y-2.f*spread)));
    float3 sky=(skyPicture.w>0.f?skyPicture.xyz:horizon+(zenith-horizon)*skyUp)+glint*(toward4*toward4*.2f);
    float3 body=waterBodyColour(hue,shallowTint,deepTint,colorDepth,wet)*(.9f+.2f*weather.y);
    // The original water ignores the map's light, so only the change across the waves is applied.
    float3 daylight=ambient+light*waterSaturate(sun.y);
    float brightness=waterMax(daylight.x*.3f+daylight.y*.59f+daylight.z*.11f,.3f); // a dim map gives at most a little over 3 times
    float3 lit=body*((ambient+light*waterSaturate(dot(normal,sun)))/brightness);
    // Light that shines through a wave: a lighter, greener glow on the side facing the viewer when the sun is behind it.
    float behind=waterSaturate(-(view.x*sun.x+view.z*sun.z)/waterMax(sqrt(view.x*view.x+view.z*view.z),.001f));
    float crest=waterSaturate(.5f+surface.x*sea*1.2f);
    lit=lit+hue*shallowTint*(light/brightness)*(behind*behind*behind*crest*.35f*(1.f-calm));
    // The sun's highlight: a sharp core and a softer edge, wider far away.
    float3 halfway=normalize(view+sun+waterVec3(0.f,1e-4f,0.f)); // "half" is a type in Metal; never zero
    float nh=waterSaturate(dot(normal,halfway));
    float rough=.22f+.22f*calm;float a2=rough*rough*rough*rough;
    float denominator=nh*nh*(a2-1.f)+1.f;
    float highlight=a2/(3.14159f*denominator*denominator)*waterFresnel(dot(halfway,view))*.25f/waterMax(facing,.05f);
    // Foam at the shore, and a few whitecaps on steep crests in deep open water.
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
