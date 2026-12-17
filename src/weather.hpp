// SPDX-License-Identifier: GPL-3.0-or-later
// The weather (0.13.0): clear, rain or a storm, chosen for each map as it loads (Weather: Clear,
// Rain, Storm or Random). BF1942's maps have none, so it is this client's own and shows only on
// this screen. Since 0.24.0 it can also change during the match (calm, building to a storm, easing off
// again) or snow. After ThatZaliaSGuy's (ZaliaS's) weather for Battlefield 1943 Reborn, used with his
// permission: its lightning timed by the clock alone and its bolts (NativeXRenderer's sky.cpp, MIT)
// and its sounds (CC0), made far lighter for the iPad.
#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace bf {
enum class Weather {Clear,Rain,Storm,Snow,Blizzard};
inline uint32_t weatherHash(uint32_t x){x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;return x;}
// The setting: 0 Clear, 1 Rain, 2 Storm, 3 Random, which picks with `seed` (a new one for each map):
// about half clear, three in ten rain, the rest a storm.
inline Weather chooseWeather(int setting,uint32_t seed){
    if(setting==1)return Weather::Rain;
    if(setting==2)return Weather::Storm;
    if(setting!=3)return Weather::Clear;
    const uint32_t roll=weatherHash(seed*2654435761u+12345u)%100;
    return roll<50?Weather::Clear:roll<80?Weather::Rain:Weather::Storm;
}
inline const char* weatherName(Weather w){
    return w==Weather::Rain?"rain":w==Weather::Storm?"a storm":w==Weather::Snow?"snow":w==Weather::Blizzard?"a blizzard":"clear";
}
// What a map gets: its weather, and whether it comes and goes during the match. The setting as above,
// and 4 Changing (calm at first, building to a storm, a blizzard on a map that is snowy already), 5 Snow.
// Random's rain and storms come and go on about half the maps, and are snow and blizzards on a winter map.
// held: how strong it is now, where a match decides that (Battle Royale); below 0 it follows its own clock.
struct WeatherPlan {Weather weather=Weather::Clear;bool changing=false;uint32_t seed=0;float held=-1;};
inline WeatherPlan planWeather(int setting,uint32_t seed,bool winter){
    if(setting==4)return {winter?Weather::Blizzard:Weather::Storm,true,seed};
    if(setting==5)return {Weather::Snow,false,seed};
    WeatherPlan p{chooseWeather(setting,seed),false,seed};
    if(setting==3&&p.weather!=Weather::Clear){
        p.changing=(weatherHash(seed^0x2c1b3c6du)&1)!=0;
        if(winter)p.weather=p.weather==Weather::Storm||p.changing?Weather::Blizzard:Weather::Snow;
    }
    return p;
}
struct WeatherLook {
    float overcast=0;    // 0 to 1: how much sun the clouds take and how grey the sky goes
    float rain=0;        // 0 to 1: how much rain falls
    float wind=0;        // 0 to 1: how far the rain leans
    float lightning=0;   // 0 to 1: how often lightning strikes (0: never)
    float cloudCover=-1; // the cover the volumetric clouds are made for (cloudAmount); below 0, the map's own
    float snow=0;        // 0 to 1: how much snow falls
    bool cold=false;     // what falls is snow, and what lies stays
    float cloudNow=-1;   // in changing weather, the cover now (the clouds are made for its height); below 0, as made
};
inline WeatherLook weatherLook(Weather w){
    if(w==Weather::Rain)return {.6f,.6f,.3f,0,.75f};
    if(w==Weather::Storm)return {1,1,.8f,1,1};
    if(w==Weather::Snow)return {.5f,0,.2f,0,.7f,.35f,true};
    if(w==Weather::Blizzard)return {.95f,0,1,0,1,1,true};
    return {};
}
inline float weatherRamp(float low,float high,float x){const float t=std::clamp((x-low)/(high-low),0.f,1.f);return t*t*(3-2*t);}
// Changing weather (0.24.0, after the dynamic storm of ZaliaS's Battlefield 1943 Reborn): how much of its
// height it has `seconds` into the map, 0 to 1. Calm for one to two minutes, four and a half minutes to
// build, four to seven at its height, three and a half to ease off, then calm for two to four and round
// again, each round a little different, from the seed alone.
inline float weatherIntensity(const WeatherPlan& p,double seconds){
    if(!p.changing)return 1;
    if(p.held>=0)return p.held;
    double t=std::max(seconds,0.);
    for(uint32_t round=0;round<1000;++round){
        auto unit=[&](uint32_t salt){return double(weatherHash(p.seed*2654435761u^(round*7919u+salt)*747796405u)&0xffff)/65535.;};
        const double calm=round?120+120*unit(1):60+60*unit(1),build=270,hold=240+180*unit(2),ease=210;
        if(t<calm)return 0;t-=calm;
        if(t<build)return weatherRamp(0,1,float(t/build));t-=build;
        if(t<hold)return 1;t-=hold;
        if(t<ease)return 1-weatherRamp(0,1,float(t/ease));t-=ease;
    }
    return 0;
}
// The look then: the clouds and the wind first, the rain or the snow once it is a third of the way, the
// lightning last.
inline WeatherLook weatherLookAt(const WeatherPlan& p,double seconds){
    const WeatherLook full=weatherLook(p.weather);if(!p.changing)return full;
    const float s=weatherIntensity(p,seconds);WeatherLook l=full;
    l.overcast=full.overcast*s;l.wind=full.wind*s;l.lightning=full.lightning*weatherRamp(.7f,1,s);
    l.rain=full.rain*weatherRamp(.3f,1,s);l.snow=full.snow*weatherRamp(.2f,1,s);
    l.cloudNow=.35f+(full.cloudCover-.35f)*s;
    return l;
}
// How wet the ground is: soaked within a minute of the rain, dry some minutes after it.
inline float groundWetStep(float wet,float rain,float seconds){
    const float to=std::clamp(rain,0.f,1.f);
    return wet<to?std::min(to,wet+seconds/55):std::max(to,wet-seconds/200);
}
// How much snow lies: some from the start (the weather was there before the match), more the harder it
// falls, gone in a minute and a half of rain.
inline float snowCoverStart(const WeatherPlan& p){return p.weather==Weather::Snow?.6f:p.weather==Weather::Blizzard?(p.changing?.35f:.7f):0.f;}
inline float snowCoverStep(float cover,const WeatherLook& l,float seconds){
    if(l.snow>0)cover+=.0075f*l.snow*seconds;else if(!l.cold)cover-=seconds/90;
    return std::clamp(cover,0.f,1.f);
}
// The map's own light and fog under the weather: the sun dimmed, the shade a little, the fog nearer
// and greyer. Multipliers, 1 for a clear day.
struct WeatherLight {float sun=1,shade=1,fogStart=1,fogEnd=1,fogGrey=0;};
inline WeatherLight weatherLight(const WeatherLook& l){
    const float o=std::clamp(l.overcast,0.f,1.f);
    const float s=std::clamp(l.snow,0.f,1.f); // falling snow hides more than rain
    return {1-.65f*o,1-.3f*o,(1-.6f*o)*(1-.5f*s),(1-.45f*o)*(1-.4f*s),.7f*o};
}
// A colour moved towards a grey of its own brightness (a little darker), by `amount`.
inline simd::float3 greyed(simd::float3 c,float amount){
    const float luma=.2126f*c.x+.7152f*c.y+.0722f*c.z,g=luma*.85f;const float t=std::clamp(amount,0.f,1.f);
    return simd::float3{c.x+(g-c.x)*t,c.y+(g-c.y)*t,c.z+(g-c.z)*t};
}
// How bright the whole world is drawn under it (terrain, lightmapped buildings, soldiers, vehicles,
// water): a storm at 55%, rain about 73%, a blizzard (all that white) about 89%.
inline float weatherDim(const WeatherLook& l){return 1-(l.cold?.12f:.45f)*std::clamp(l.overcast,0.f,1.f);}
// Storm wind in the trees (0.14.0): their sway's angle as the map has it on a clear day, further as
// the wind and the cloud rise (a storm about 2.3 times). At the map's own pace: a faster clock would
// reach the game's sway clamp sooner and leave the trees frozen bent.
inline float weatherGust(const WeatherLook& l){return std::clamp(l.wind,0.f,1.f)*std::clamp(l.overcast,0.f,1.f);}
inline float weatherSwayRange(float degrees,const WeatherLook& l){return degrees*(1+1.6f*weatherGust(l));}
// How much of the painted sky a grey veil covers (its alpha).
inline float weatherSkyVeil(const WeatherLook& l){return .75f*std::clamp(l.overcast,0.f,1.f);}

// Lightning, from the clock alone: the clock in 8 second slots, each with at most one strike (nearly
// every slot in a full storm), somewhere 0.3 to 7 km off, of one to four strokes a tenth of a second
// apart, each a sharp light that dies away in about a tenth of a second. Seven in ten are bolts to the
// ground, the rest flashes inside the clouds.
struct LightningStrike {
    bool any=false,bolt=true;
    double start=0;           // seconds on the clock
    float distance=0,bearing=0; // metres from the player; radians round from +z towards +x
    int strokes=1;uint32_t seed=0;
};
inline constexpr double lightningSlot=8;
inline LightningStrike lightningInSlot(int64_t slot,float lightning){
    LightningStrike s;if(lightning<=0)return s;
    const uint32_t h=weatherHash(uint32_t(slot)*747796405u+2891336453u);
    auto unit=[&](uint32_t salt){return float(weatherHash(h^salt)&0xffffff)/16777216.f;};
    if(unit(1)>.55f+.4f*std::clamp(lightning,0.f,1.f))return s;
    s.any=true;s.seed=h;s.start=double(slot)*lightningSlot+double(unit(2))*(lightningSlot-1.5);
    s.distance=300+6700*std::pow(unit(3),1.5f);s.bearing=unit(4)*6.2831853f;
    s.strokes=1+int(unit(5)*3.999f);s.bolt=unit(6)<.7f;
    return s;
}
// In changing weather each slot keeps the strength it began with, so no strike starts or ends halfway.
struct LightningStrength {
    int64_t slot=INT64_MIN;float now=0,before=0;
    void update(double clock,float lightning){
        const int64_t s=int64_t(std::floor(clock/lightningSlot));
        if(s!=slot){before=slot==s-1?now:0;now=lightning;slot=s;}
    }
    float at(int64_t s) const{return s==slot?now:s==slot-1?before:0;}
    float operator()(int64_t s) const{return at(s);}
};
// The strike flashing now, or the last one within two seconds (its thunder still to come); none otherwise.
// strength: how strong the lightning is in a slot.
template<class Strength,class=decltype(std::declval<Strength>()(int64_t()))> LightningStrike lightningNear(double clock,const Strength& strength){
    const int64_t slot=int64_t(std::floor(clock/lightningSlot));
    for(int64_t at:{slot,slot-1}){const auto s=lightningInSlot(at,strength(at));if(s.any&&s.start<=clock&&clock-s.start<2)return s;}
    return {};
}
inline LightningStrike lightningNear(double clock,float lightning){return lightningNear(clock,[&](int64_t){return lightning;});}
// How bright the strike's flash is now, 0 to 1: its strokes, fainter far off (a third at 7 km).
inline float lightningFlash(const LightningStrike& s,double clock){
    if(!s.any)return 0;
    float light=0;
    for(int k=0;k<s.strokes;++k){const double since=clock-(s.start+.1*k);if(since>=0)light+=float(std::exp(-since/.07));}
    const float far=std::clamp((s.distance-1000)/6000,0.f,1.f);
    return std::min(light,1.f)*(1-.7f*far);
}
// The thunder: heard after the time sound takes to come, a close crack, a distant strike or the
// clouds' rumble.
enum class Thunder {Close,Distant,Cloud};
inline double thunderDelay(float distance){return double(distance)/343.0;}
inline Thunder thunderKind(const LightningStrike& s){return !s.bolt?Thunder::Cloud:s.distance<700?Thunder::Close:Thunder::Distant;}
// Close thunder shakes the view (0.15.0, after the storm shake of ZaliaS's Battlefield 1943 Reborn):
// when a strike's sound arrives, from within 1.5 km, stronger the nearer (a flash in the clouds half as
// much), dying away over 0.8 s. 0 to 1. A strike's thunder arrives within the slot after its own.
template<class Strength,class=decltype(std::declval<Strength>()(int64_t()))> float thunderShake(double clock,const Strength& strength){
    const int64_t slot=int64_t(std::floor(clock/lightningSlot));float most=0;
    for(int64_t at:{slot,slot-1}){
        const auto s=lightningInSlot(at,strength(at));if(!s.any||s.distance>=1500)continue;
        const double since=clock-s.start-thunderDelay(s.distance);if(since<0||since>.8)continue;
        most=std::max(most,(1-s.distance/1500)*(s.bolt?1.f:.5f)*float(1-since/.8));
    }
    return most;
}
inline float thunderShake(double clock,float lightning){return thunderShake(clock,[&](int64_t){return lightning;});}
// The shake: small uneven turns of the view, pitch and yaw in radians, at most about 1.2 degrees.
inline simd::float2 thunderShakeAngles(float shake,double clock){
    const float a=.02f*std::clamp(shake,0.f,1.f)*std::clamp(shake,0.f,1.f);
    simd::float2 r;r.x=a*float(.6*std::sin(clock*47)+.4*std::sin(clock*83+1.3));r.y=a*float(.6*std::sin(clock*39+.7)+.4*std::sin(clock*71+2.1));return r;
}

// A bolt's channel from the cloud base to the ground: 129 points jagged by midpoint displacement,
// and three to five branches that fork off downwards and end in the air. segments join points;
// widths: 1 for the main channel, less for the branches.
struct BoltPath {std::vector<simd::float3> points;std::vector<std::pair<uint32_t,uint32_t>> segments;std::vector<float> widths;};
inline BoltPath boltPath(simd::float3 top,simd::float3 bottom,uint32_t seed){
    struct Random{uint32_t s;float next(){s=s*1664525u+1013904223u;return float(s>>8)/16777216.f;}} random{seed|1u};
    auto jagged=[&](simd::float3 a,simd::float3 b,int levels,float rough,std::vector<simd::float3>& out){
        const int n=1<<levels;std::vector<simd::float3> p(size_t(n)+1);p[0]=a;p[size_t(n)]=b;
        for(int step=n/2;step>=1;step/=2)
            for(int i=step;i<n;i+=2*step){
                const simd::float3 l=p[size_t(i-step)],r=p[size_t(i+step)];const simd::float3 d=r-l;
                const float length=std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z),push=length*rough;
                p[size_t(i)]=simd::float3{(l.x+r.x)*.5f+(random.next()*2-1)*push,(l.y+r.y)*.5f+(random.next()*2-1)*push*.25f,(l.z+r.z)*.5f+(random.next()*2-1)*push};
            }
        out.insert(out.end(),p.begin(),p.end());
    };
    BoltPath bolt;jagged(top,bottom,7,.12f,bolt.points);
    for(uint32_t i=0;i+1<bolt.points.size();++i){bolt.segments.push_back({i,i+1});bolt.widths.push_back(1);}
    const int branches=3+int(random.next()*2.999f);
    for(int b=0;b<branches;++b){
        const uint32_t from=20+uint32_t(random.next()*80);const simd::float3 a=bolt.points[from];
        const float left=(top.y-bottom.y)*(1-float(from)/128)*(.3f+.25f*random.next()),turn=random.next()*6.2831853f;
        const simd::float3 end{a.x+std::sin(turn)*left*.6f,a.y-left,a.z+std::cos(turn)*left*.6f};
        const uint32_t first=uint32_t(bolt.points.size());jagged(a,end,5,.14f,bolt.points);
        for(uint32_t i=first;i+1<bolt.points.size();++i){bolt.segments.push_back({i,i+1});bolt.widths.push_back(.45f);}
    }
    return bolt;
}
}
