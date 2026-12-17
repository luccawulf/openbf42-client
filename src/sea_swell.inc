// SPDX-License-Identifier: GPL-3.0-or-later
// The storm's swell (0.24.0, sea_state.hpp): two long waves crossing, 77 and 60 metres long at the pace
// such waves have in deep water, dying out in the shallows. Compiled into the Metal shader text (the drawn
// sea) and, as plain C++, for the boats and swimmers, so both have the same sea at the same moment.
// The drawn sea's corners are 16 m apart (4 m near land). The height is worked out on those 16 m corners
// and drawn straight between them, so cells of either kind meet without a gap.
OPENBF42_SEA_SWELL(
inline float seaSwellWave(float x,float z,float time){
    return .6f*sin(x*.073f+z*.036f+time*.893f)+.4f*sin(z*.097f-x*.041f-time*1.016f);
}
// x, z: the place on the map. -1 to 1.
inline float seaSwellAt(float x,float z,float time){
    float gx=floor(x*.0625f);
    float gz=floor(z*.0625f);
    float u=x*.0625f-gx;
    float v=z*.0625f-gz;
    float x0=gx*16.f;
    float z0=gz*16.f;
    float near0=seaSwellWave(x0,z0,time);
    if(u>0.f)near0+=(seaSwellWave(x0+16.f,z0,time)-near0)*u;
    if(v<=0.f)return near0;
    float far0=seaSwellWave(x0,z0+16.f,time);
    if(u>0.f)far0+=(seaSwellWave(x0+16.f,z0+16.f,time)-far0)*u;
    return near0+(far0-near0)*v;
}
// None where the water is under 30 cm deep, all of it from 4 m.
inline float seaSwellDepth(float depth){
    float t=(depth-.3f)/3.7f;
    t=t<0.f?0.f:(t>1.f?1.f:t);
    return t*t*(3.f-2.f*t);
}
// The swell's slope along x and z (for how it catches the light), from the two waves themselves.
inline float2 seaSwellSlope(float2 xz,float time){
    float a=.6f*cos(xz.x*.073f+xz.y*.036f+time*.893f);
    float b=.4f*cos(xz.y*.097f-xz.x*.041f-time*1.016f);
    float2 s;
    s.x=a*.073f-b*.041f;
    s.y=a*.036f+b*.097f;
    return s;
}
)
