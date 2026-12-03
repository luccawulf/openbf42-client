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
// Six waves spread around the wind, from long swells to short ripples.
inline float waterSurfaceHeight(float2 xz,float time,float2 wind,float footprint,float strength){
    float h=waterWaveHeight(xz,time,wind,38.f,.1f,footprint)
        +waterWaveHeight(xz,time,waterTurn(wind,.5f),21.f,.1f,footprint)
        +waterWaveHeight(xz,time,waterTurn(wind,-.6f),12.5f,.1f,footprint)
        +waterWaveHeight(xz,time,waterTurn(wind,1.1f),7.3f,.1f,footprint)
        +waterWaveHeight(xz,time,waterTurn(wind,-1.3f),4.1f,.1f,footprint)
        +waterWaveHeight(xz,time,waterTurn(wind,.25f),2.3f,.1f,footprint);
    return h*strength;
}
inline float2 waterSurfaceSlope(float2 xz,float time,float2 wind,float footprint,float strength){
    float2 s=waterWaveSlope(xz,time,wind,38.f,.1f,footprint)
        +waterWaveSlope(xz,time,waterTurn(wind,.5f),21.f,.1f,footprint)
        +waterWaveSlope(xz,time,waterTurn(wind,-.6f),12.5f,.1f,footprint)
        +waterWaveSlope(xz,time,waterTurn(wind,1.1f),7.3f,.1f,footprint)
        +waterWaveSlope(xz,time,waterTurn(wind,-1.3f),4.1f,.1f,footprint)
        +waterWaveSlope(xz,time,waterTurn(wind,.25f),2.3f,.1f,footprint);
    return s*strength;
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
)
