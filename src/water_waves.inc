// SPDX-License-Identifier: GPL-3.0-or-later
// Compiled for both the Metal surface and the CPU camera waterline query.
OPENBF42_WATER_WAVES(
inline float waterRamp(float low,float high,float value){
    float t=clamp((value-low)/(high-low),0.f,1.f);
    return t*t*(3.f-2.f*t);
}
inline float shoreBand(float distance,float depth){
    return (1.f-waterRamp(6.f,28.f,distance))*waterRamp(0.f,1.1f,depth);
}
inline float surfPhase(float2 xz,float distance,float time){
    return distance*.49f+time*1.65f+.38f*sin(xz.x*.062f-xz.y*.048f);
}
inline float waterWaveOffset(float2 xz,float shore,float depth,float4 state){
    float chop=.62f*sin(xz.x*.073f+xz.y*.036f+state.x*.93f)
              +.38f*sin(-xz.x*.029f+xz.y*.088f-state.x*1.12f);
    return state.y*chop*waterRamp(0.f,1.3f,depth)
          +state.z*shoreBand(shore,depth)*sin(surfPhase(xz,shore,state.x));
}
)
