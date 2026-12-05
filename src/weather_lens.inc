// SPDX-License-Identifier: GPL-3.0-or-later
// Drops on the lens in the rain (0.14.0): the view in squares, each with now and then a drop that
// swells over half a second, sits 7 to 20 seconds and dries over one; and drops that run down in
// columns, wavering. After the lens rain of ZaliaS's weather for Battlefield 1943 Reborn
// (licenses/ZaliaS-BF1943-Reborn.txt), drawn over the view without bending it (the iPad keeps no copy
// of the frame to bend). Compiled into the Metal shader text and, as plain C++, into tests/weather.cpp.
// Each side supplies lensVec2, so nothing in here needs a vector constructor.
OPENBF42_WEATHER_LENS(
inline float lensFract(float x){return x-floor(x);}
inline float lensSaturate(float x){return x<0.f?0.f:(x>1.f?1.f:x);}
// A repeatable number from 0 to 1 for a square, a cycle and a salt.
inline float lensHash(float x,float y,float z){
    float a=lensFract(x*.1031f+z*.0977f),b=lensFract(y*.1030f+z*.1099f),c=lensFract((x+y)*.0973f+z*.13f);
    float d=a*(c+33.33f)+b*(a+33.33f)+c*(b+33.33f);a+=d;b+=d;c+=d;
    return lensFract((a+b)*c);
}
// How much of a drop a square of the view holds at `time` (0 to 1): each square starts its 14 second
// cycle at its own moment; a drop in it in that many of its cycles as the rain is strong.
inline float lensDropLife(float x,float y,float time,float rain){
    const float period=14.f,start=lensHash(x,y,1.f)*period,cycle=floor((time+start)/period),local=time+start-cycle*period;
    if(lensHash(x,y,cycle+7.f)>.25f+.5f*lensSaturate(rain))return 0.f;
    const float sits=7.f+13.f*lensHash(x,y,cycle+11.f);
    return lensSaturate(local/.5f)*lensSaturate(sits+1.f-local);
}
// Where in its square the drop sits (0.25 to 0.75 across and down), and how wide (0.15 to 0.32 of it).
inline float2 lensDropPlace(float x,float y,float time){
    const float start=lensHash(x,y,1.f)*14.f,cycle=floor((time+start)/14.f);
    return lensVec2(.25f+.5f*lensHash(x,y,cycle+3.f),.25f+.5f*lensHash(x,y,cycle+5.f));
}
inline float lensDropSize(float x,float y,float time){
    const float start=lensHash(x,y,1.f)*14.f,cycle=floor((time+start)/14.f);
    return .15f+.17f*lensHash(x,y,cycle+9.f);
}
// A running drop in a column: how far down the view it is (0 top to 1 bottom; outside when none),
// running down in 3 to 7 seconds and gone for as long again, in as many columns as the rain is strong.
inline float lensRunnerAt(float column,float time,float rain){
    if(lensHash(column,2.f,3.f)>.15f+.35f*lensSaturate(rain))return -1.f;
    const float takes=3.f+4.f*lensHash(column,5.f,1.f),phase=lensFract(time/(2.f*takes)+lensHash(column,7.f,2.f));
    return phase<.5f?phase*2.f:-1.f;
}
)
