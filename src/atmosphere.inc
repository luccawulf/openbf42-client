// SPDX-License-Identifier: GPL-3.0-or-later
// The air between the eye and the world (0.15.0): ground mist at dawn and the wet look in rain.
// Written for this client. Compiled into the Metal shader text (worldFog in viewer.mm) and, as plain
// C++, into time_of_day.hpp and tests/atmosphere.cpp. Scalars only, so each side needs nothing else.
// docs/superpowers/specs/2026-12-05-ios-weather-design.md (0.15.0)
OPENBF42_ATMOSPHERE(
inline float airSaturate(float x){return x<0.f?0.f:(x>1.f?1.f:x);}
inline float airMax(float a,float b){return a>b?a:b;}
inline float airSmooth(float a,float b,float x){float t=airSaturate((x-a)/(b-a));return t*t*(3.f-2.f*t);}

// Ground mist: how much of it a line of sight `distance` long passes through, from the eye at
// eyeHeight to a point at pointHeight. The mist is `density` per metre at `base` (the water, or the
// map's lowest ground) and below it, thinning by e every `falloff` metres above it.
inline float airMistDepth(float eyeHeight,float pointHeight,float distance,float base,float density,float falloff){
    if(density<=0.f||distance<=0.f)return 0.f;
    float a=airMax(eyeHeight-base,0.f)/falloff,b=airMax(pointHeight-base,0.f)/falloff;
    float ea=exp(-a),eb=exp(-b),d=b-a;
    float mean=fabs(d)<1e-3f?ea:(ea-eb)/d; // exp(-height) averaged along the line
    return density*distance*mean;
}
// How much of the sky a wet surface shows: facing up (up: its normal's upward part, -1 to 1), most at
// a grazing look (facing: its normal toward the eye, 0 to 1) as water's Fresnel has it, a little head on.
inline float airSheen(float up,float facing,float wet,float strength){
    float f=airSaturate(1.f-facing),f5=f*f*f*f*f;
    return airSaturate(wet*strength*airSmooth(.35f,.85f,up)*(.15f+.85f*f5));
}
// Lying snow (0.24.0): how much of a place it covers. cover: how deep it lies by now, 0 to 1; up: the
// upward part of the surface's normal; uneven: the ground's own unevenness there, 0 to 1, which it fills
// from the hollows up, so it spreads in patches and is whole at the end. None on walls. far: 1 where the
// patches are too small to see, which then take their average, so far ground is as white as near.
inline float airSnowLies(float cover,float up,float uneven,float far){
    if(cover<=0.f)return 0.f;
    float patches=airSaturate((cover*1.5f-uneven)*3.f);
    float average=airSmooth(.08f,.8f,cover);
    return (patches+(average-patches)*far)*airSmooth(.42f,.78f,up);
}
// How bright the snow is where the surface under it was drawn this bright: it keeps the shade of things
// and the slopes' light. least: how light it is in the darkest shade.
inline float airSnowLight(float bright,float least){float l=least+bright;return l<1.f?l:1.f;}
// Soaked surfaces are darker.
inline float airDarken(float wet){return 1.f-.3f*airSaturate(wet);}
)
