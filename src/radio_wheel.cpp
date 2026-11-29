// SPDX-License-Identifier: GPL-3.0-or-later
#include "radio_wheel.hpp"
#include <cmath>

namespace bf {
namespace {
constexpr float pi=3.14159265f,outer=168,inner=55;
constexpr int indexPage=8;
const char* const categories[]={"Replies","Support","Sightings","Objectives","Status","Warnings","Orders"};
const char* callLabel(unsigned id){
    static const char* const labels[]={"","Roger","Negative","","","","","","Pick me up","Send backup","Anti-tank","Naval support","Air support","Artillery ready","APC support","Armor","Infantry","Enemy unit","Ship","Submarine","Aircraft","Scout",
        "Flag 1","Flag 2","Flag 3","Flag 4","Flag 5","Flag 6","Flag 7","Defending","Attacking","Roger","Negative","","","","Wait","Fire","Hold fire","Fire in the hole","Medic","Take cover","Bail out",
        "Cover me","Hold position","Attack flag","Fall back","Stick together","Follow me","Go","Nearest flag","Get in","Check your six","Abandon ship","Repairs","Attack flag","Protect flag","Recover flag","Protect carrier"};
    return id<std::size(labels)?labels[id]:"";
}
simd::float2 radial(float angle,float radius){return {400+std::sin(angle)*radius,300-std::cos(angle)*radius};}
}
unsigned vehicleSpottedCall(int type,int category){
    switch(type){
    case 0:case 1:case 3:case 17:case 18:return 15;
    case 5:case 6:case 7:case 16:return 20;
    case 10:case 11:case 12:case 14:return 18;
    case 13:return 19;
    default:return category==2?20:category==1?18:17;
    }
}
int RadioWheel::sector()const{
    if(simd_length(cursor)<inner)return -1;
    const float turns=std::atan2(cursor.x,-cursor.y)/(2*pi);
    return (int(std::floor(turns*8+.5f))+8)%8;
}
void RadioWheel::move(simd::float2 delta){
    cursor+=delta;
    const float length=simd_length(cursor);
    if(length>outer-5)cursor*=((outer-5)/length);
}
std::array<RadioWheelChoice,8> RadioWheel::choices(const RadioControls& controls,const RadioContext& context)const{
    std::array<RadioWheelChoice,8> choices{};
    auto command=[&](int i,unsigned group,unsigned key){
        if(auto selected=controls.resolve(group,key,context))choices[i]={callLabel(selected->message),group,key};
    };
    if(page==0){
        command(0,1,1);command(1,2,1);command(2,6,5);command(3,7,6);
        command(4,1,2);command(5,7,1);command(6,2,2);
        choices[7]={"All calls",0,0,indexPage};
    }else{
        for(unsigned i=0;i<7;++i){
            if(page==indexPage)choices[i]={categories[i],0,0,int(i+1)};
            else command(i,page,i+1);
        }
        choices[7]={"Back",0,0,page==indexPage?0:indexPage};
    }
    return choices;
}
SpawnMenuFrame RadioWheel::paint(const RadioControls& controls,const RadioContext& context,const std::string& font)const{
    SpawnMenuFrame frame;
    if(!open||font.empty())return frame;
    using Color=std::array<float,4>;
    const Color metal{.18f,.185f,.13f,.95f},field{.085f,.115f,.082f,.9f},brass{.78f,.67f,.40f,.97f};
    const Color selected{.25f,.29f,.175f,.96f},ink{.93f,.91f,.79f,1},gold{1,.86f,.47f,1};
    auto quad=[&](simd::float2 a,simd::float2 b,simd::float2 c,simd::float2 d,Color color){
        SpawnMenuDraw draw;draw.rgba=color;draw.corners=std::array<std::array<float,2>,4>{{{a.x,a.y},{b.x,b.y},{c.x,c.y},{d.x,d.y}}};
        frame.draws.push_back(std::move(draw));
    };
    auto arc=[&](float start,float end,float r0,float r1,int pieces,Color color){
        for(int n=0;n<pieces;n++){
            const float a=start+(end-start)*n/pieces,b=start+(end-start)*(n+1)/pieces;
            quad(radial(a,r0),radial(a,r1),radial(b,r1),radial(b,r0),color);
        }
    };
    auto label=[&](simd::float2 at,const std::string& title,Color color){
        SpawnMenuDraw text;text.kind=SpawnMenuDraw::Kind::Text;text.font=font;text.text=title;
        text.style="CenterAlignedStyle";text.rectangle={at.x-59,at.y-8,118,20};text.rgba=color;text.textOutline=true;
        frame.draws.push_back(std::move(text));
    };
    // The wheel uses continuous strokes at HUD resolution, including its target reticle.
    auto stroke=[&](simd::float2 a,simd::float2 b,float width,Color color){
        const auto v=simd_normalize(b-a);
        const auto edge=simd::float2{-v.y,v.x}*(width*.5f);
        quad(a+edge,b+edge,b-edge,a-edge,color);
    };
    auto mark=[&](simd::float2 center,int symbol,Color color){
        auto line=[&](float x,float y,float u,float v){
            stroke(center+simd::float2{x,y},center+simd::float2{u,v},2.25f,color);
        };
        switch(symbol){
        case 0: line(-8,0,-3,5);line(-3,5,8,-6);break;        // Acknowledge
        case 1: line(-7,4,7,4);line(0,-7,0,4);line(-5,-2,0,-7);line(0,-7,5,-2);break;
        case 2: line(-8,0,8,0);line(0,-8,0,8);break;          // Medic
        case 3: line(-6,6,0,0);line(0,0,6,6);line(-6,0,0,-6);line(0,-6,6,0);break;
        case 4: line(-6,-6,6,6);line(-6,6,6,-6);break;
        case 5: line(-7,-6,0,-8);line(0,-8,7,-6);line(7,-6,6,2);line(6,2,0,8);line(0,8,-6,2);line(-6,2,-7,-6);break;
        case 6: line(-8,5,0,-3);line(0,-3,8,5);line(-5,8,0,3);line(0,3,5,8);break;
        case 7: for(float y:{-5.f,0.f,5.f})line(-7,y,7,y);break;
        case 8: line(6,0,-6,0);line(-6,0,0,-6);line(-6,0,0,6);break;
        default:
            for(float x:{-1.f,1.f})for(float y:{-1.f,1.f}){
                line(9*x,8*y,4*x,8*y);line(9*x,8*y,9*x,3*y);
            }
            line(-2,0,2,0);break;
        }
    };
    const auto entries=choices(controls,context);const int hot=sector();
    for(int i=0;i<8;++i){
        const float mid=i*pi/4,start=mid-pi/8+.007f,end=mid+pi/8-.007f;
        const bool available=!entries[i].label.empty(),on=i==hot&&available;
        arc(start,end,inner+3,outer,8,available?(on?selected:field):metal);
        arc(start,end,on?outer-4:outer-1,outer,8,on?gold:brass);
        const float seam=mid-pi/8;
        quad(radial(seam-.008f,inner+3),radial(seam-.004f,outer-2),
             radial(seam+.004f,outer-2),radial(seam+.008f,inner+3),{.39f,.38f,.25f,.85f});
        if(!available)continue;
        auto position=radial(mid,115);
        if(page==0||entries[i].label=="Back"){
            mark(position-simd::float2{0,9},page==0?i:8,on?gold:brass);
            position.y+=12;
        }
        label(position,entries[i].label,on?gold:ink);
    }
    arc(0,pi*2,0,inner-1,40,field);
    arc(0,pi*2,inner-2,inner,40,hot<0?gold:brass);
    mark(simd::float2{400,spot?277.f:288.f},9,hot<0?gold:brass);
    label(simd::float2{400,spot?300.f:311.f},"Spotted",hot<0?gold:ink);
    if(spot)label(simd::float2{400,320},callLabel(spot),ink);
    // A compact pointer uses the same warm stock HUD colors and leaves the center label legible.
    const auto p=simd::float2{400,300}+cursor;
    if(simd_length(cursor)>4){
        quad(p,p+simd::float2{4,5},p+simd::float2{0,10},p+simd::float2{-4,5},{.075f,.08f,.055f,1});
        quad(p+simd::float2{0,1},p+simd::float2{2.5f,5},p+simd::float2{0,8},p+simd::float2{-2.5f,5},gold);
    }
    return frame;
}
}
