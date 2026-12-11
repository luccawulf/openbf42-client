// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_console_enums.hpp"
#include "game_profile.hpp"
#include "crosshair.hpp"
#include "binary.hpp"
#include "ui_viewport.hpp"
#include <sstream>
namespace bf {
namespace {
struct Menu {
    struct Record {size_t at=0,size=0;uint16_t name=0,type=0;};
    const Bytes& b;std::vector<std::string> strings;size_t payload=0;
    explicit Menu(const Bytes& bytes):b(bytes) {
        Reader r{b};while(r.p<b.size()) {auto length=r.u8();if(!length)break;r.need(length);strings.emplace_back(b.begin()+r.p,b.begin()+r.p+length);r.skip(length);}
        demand(!strings.empty()&&strings.front()=="MemeFile 2.0","Unsupported crosshair menu format");payload=r.p;
    }
    uint16_t id(const char* name) const {auto i=std::find(strings.begin(),strings.end(),name);demand(i!=strings.end(),"Crosshair menu binding missing");return uint16_t(i-strings.begin());}
    Record record(size_t p) const {Reader r{b,p};Record a{p,r.u32(),r.u16(),r.u16()};demand(a.size>=8&&a.size<=b.size()-p&&a.name<strings.size()&&a.type<strings.size(),"Malformed crosshair menu record");return a;}
    std::vector<Record> records(const char* type) const {
        std::vector<Record> out;const auto wanted=id(type);
        for(size_t p=payload;p+8<=b.size();++p) {
            Reader r{b,p};const auto size=r.u32();const auto name=r.u16(),kind=r.u16();
            if(kind==wanted&&name<strings.size()&&size>=8&&size<=b.size()-p)out.push_back({p,size,name,kind});
        }return out;
    }
    float data(size_t& p,const char* name=nullptr) const {
        auto r=record(p);demand(r.type==id("dice::meme::FloatData")&&r.size==12&&r.name==(name?id(name):0),"Unsupported crosshair float binding");
        Reader value{b,p+8};p+=r.size;return value.f32();
    }
    std::array<float,4> rectangle(size_t p) const {Reader r{b,p};return {r.f32(),r.f32(),r.f32(),r.f32()};}
    size_t afterNext(const Record& r) const {auto next=record(r.at+8);demand(next.size<=r.size-8,"Crosshair next node escapes record");return next.at+next.size;}
};
std::string propertyText(std::string text) {
    const auto first=text.find_first_not_of(" \t\r\n"),last=text.find_last_not_of(" \t\r\n");
    if(first==std::string::npos)return {};
    text=text.substr(first,last-first+1);
    if(text.size()>=2&&text.front()=='"'&&text.back()=='"')text=text.substr(1,text.size()-2);
    return text;
}
std::vector<float> numbers(const std::string& script,const std::string& requested,unsigned count,std::vector<float> result={}) {
    std::istringstream lines(script);std::string line;bool comment=false;
    while(std::getline(lines,line)) {
        std::istringstream tokens(line);std::string key;tokens>>key;key=canonical(key);
        if(key=="beginrem"){comment=true;continue;}if(key=="endrem"){comment=false;continue;}
        if(comment||key!=requested)continue;
        result.clear();float f;while(tokens>>f){demand(std::isfinite(f),"Invalid crosshair script value");result.push_back(f);}
        demand(result.size()==count,"Unsupported crosshair script parameters");
    }demand(result.size()==count,"Missing crosshair script parameters");return result;
}
}
MountedCrosshairDefinition MountedCrosshairDefinition::fromProperties(const std::map<std::string,std::string>& properties) {
    MountedCrosshairDefinition out;
    if(auto i=properties.find("setcrosshairtype");i!=properties.end()) {
        const auto name=propertyText(i->second);
        out.type=static_cast<CrosshairType>(originalCrosshairTypeValue(name));
    }
    if(auto i=properties.find("setcrosshairicon");i!=properties.end())out.icon=propertyText(i->second);
    return out;
}
std::optional<float> originalMountedCrosshairDeviation(const std::vector<VehicleWeaponHudSample>& weapons) {
    std::optional<float> out;std::string previous;unsigned accepted=0;
    for(const auto& weapon:weapons) {
        if(weapon.templateName==previous)continue;
        out=weapon.available?std::optional<float>{weapon.deviation}:std::nullopt;previous=weapon.templateName;
        if(++accepted==2)break; // Vehicle::update0x46ae14 / 0x46af08..0x46af88.
    }
    return out;
}
CrosshairProfile CrosshairProfile::fromAssets(const Bytes& bytes,const std::string& menuInit,
    const std::string& rifle,const std::string& generalOptions,const std::string& serverSettings) {
    Menu m(bytes);CrosshairProfile out;
    const auto nodes=m.records("dice::meme::BfCrosshairNode");demand(nodes.size()==1,"Expected one original crosshair node");const auto n=nodes.front();
    const auto transforms=m.records("dice::meme::TransformNode");demand(!transforms.empty(),"Original menu viewport missing");
    auto root=m.rectangle(m.afterNext(transforms.front()));out.menuWidth=root[2];out.menuHeight=root[3];
    demand(root[0]==0&&root[1]==0&&out.menuWidth>0&&out.menuHeight>0,"Unsupported original menu viewport");
    size_t nearest=bytes.size();
    for(const auto& t:transforms)if(t.at<n.at&&t.at+t.size>=n.at+n.size) {
        const size_t rect=m.afterNext(t);
        if(rect+16<=n.at&&t.size<nearest){out.rectangle=m.rectangle(rect);nearest=t.size;}
    }
    demand(nearest<bytes.size()&&out.rectangle[2]>0&&out.rectangle[3]>0,"Crosshair placement missing");
    const auto center=m.record(n.at+8);demand(center.type==m.id("dice::meme::TransformNode"),"Unsupported crosshair center node");
    out.centerRectangle=m.rectangle(m.afterNext(center));
    size_t p=m.afterNext(n);(void)m.data(p,"CrossHair/Radius");out.thickness=m.data(p);out.outlineThickness=m.data(p);(void)m.data(p,"CrossHair/Deviation");
    // These node colors are replaced by VariableColorEffect::picturePaint,
    // 0x344ca0. The .9/.1 raw alpha values must not be multiplied into the HUD.
    for(unsigned i=0;i<2;++i){const auto c=m.record(p);demand(c.type==m.id("dice::meme::BfColorData")&&c.size==24,"Unsupported crosshair color record");p+=c.size;}
    demand(p==n.at+n.size,"Unexpected crosshair node payload");
    const auto effect=m.record(p);demand(effect.type==m.id("dice::meme::VariableColorEffect"),"Crosshair color effect missing");p+=8;
    static const char* names[]={"CrossHair/CrossHairRed","CrossHair/CrossHairGreen","CrossHair/CrossHairBlue"};
    for(unsigned i=0;i<3;++i) {
        const auto division=m.record(p);demand(division.type==m.id("dice::meme::DivData")&&division.size==32,"Unsupported crosshair color division");p+=8;
        (void)m.data(p,names[i]);const float divisor=m.data(p);demand(divisor>0&&(i==0||divisor==out.colorDivisor),"Inconsistent crosshair color divisor");out.colorDivisor=divisor;
    }
    out.rgba[3]=m.data(p,"CrossHair/CrossHairAlpha");demand(p==effect.at+effect.size,"Unexpected crosshair color payload");
    // VariablePictureNode 0x345084 uses the inherited rectangle directly;
    // it does not use the bitmap's native dimensions (retail hk is 32x32).
    std::optional<Menu::Record> icon;
    for(const auto& picture:m.records("dice::meme::VariablePictureNode")) {
        if(picture.name!=0||picture.size<32)continue;
        const auto value=m.record(m.afterNext(picture));
        if(value.type==m.id("dice::meme::StringData")&&value.name==m.id("CrossHair/CrossHairIcon")) {
            demand(!icon,"Multiple mounted crosshair icons");icon=picture;
            Reader r{bytes,value.at+8,value.at+value.size};out.defaultIcon=r.string();
        }
    }
    demand(icon.has_value(),"Mounted crosshair icon missing");nearest=bytes.size();
    for(const auto& t:transforms)if(t.at<icon->at&&t.at+t.size>=icon->at+icon->size) {
        const auto rect=m.afterNext(t);
        if(rect+16<=icon->at&&t.size<nearest){out.iconRectangle=m.rectangle(rect);nearest=t.size;}
    }
    demand(nearest<bytes.size()&&out.iconRectangle[2]>0&&out.iconRectangle[3]>0,"Mounted crosshair placement missing");
    bool iconEffect=false;
    for(const auto& e:m.records("dice::meme::EffectNode")) {
        if(e.name!=0||e.at>icon->at||e.at+e.size<icon->at+icon->size)continue;
        const auto next=m.record(e.at+8);
        if(next.at<=icon->at&&icon->at+icon->size<=next.at+next.size) {
            const auto color=m.record(m.afterNext(e));
            if(color.type==effect.type&&color.size==effect.size&&
               std::equal(bytes.begin()+color.at+8,bytes.begin()+color.at+color.size,bytes.begin()+effect.at+8))iconEffect=true;
        }
    }
    demand(iconEffect,"Mounted crosshair color effect differs from rifle");
    const auto rgb=numbers(generalOptions,"game.setcrosshaircolor",3);
    for(unsigned i=0;i<3;++i)out.rgba[i]=float(int(std::clamp(rgb[i],0.f,255.f)))/out.colorDivisor;
    // 0xf1824..0xf1858: settled move, turn, fire, misc and AI terms are zero.
    // Both menu getters read +0x190 (0xeb68c and 0xeb694).
    const auto minimum=rifle.empty()?0.f:numbers(rifle,"objecttemplate.setmindev",1)[0];
    // Battlefield Vietnam's init/menu.con writes Game.CrossHairRadius and Game.CrossHairSize, without "set".
    const auto spelled=[&](const char* bf1942,const char* vietnam){return canonical(menuInit).find(bf1942)!=std::string::npos?bf1942:vietnam;};
    out.radiusMultiplier=numbers(menuInit,spelled("game.setcrosshairradius","game.crosshairradius"),1)[0];
    out.sizeMultiplier=numbers(menuInit,spelled("game.setcrosshairsize","game.crosshairsize"),1)[0];
    out.idleRadius=minimum*out.radiusMultiplier;
    out.idleDeviation=minimum*out.sizeMultiplier;
    out.hitIndication=numbers(serverSettings,"game.serverhitindication",1,{0})[0]!=0;
#ifdef OPENBF42_BFV
    out.centerPoint=numbers(serverSettings,"game.servercrosshaircenterpoint",1,{1})[0]!=0; // BFV ships no server settings: on, BF1942's default
#else
    out.centerPoint=numbers(serverSettings,"game.servercrosshaircenterpoint",1)[0]!=0;
#endif
    demand(out.thickness>=0&&out.outlineThickness>=0&&out.idleRadius>=0&&out.idleDeviation>=0,"Invalid crosshair dimensions");
    return out;
}
CrosshairProfile CrosshairProfile::load(Vfs& v,const std::string& generalOptions,const std::string& serverSettings,bool riflePreview) {
    // The preview rifle sizes the crosshair before a weapon is chosen: BF1942's M1 Garand, or Battlefield Vietnam's M16.
    std::string rifle;
    if(riflePreview)for(const char* file:{"objects/handweapons/m1garand/objects.con","objects/handweapons/m16/objects.con"})
        if(v.contains(file)){rifle=v.text(file);break;}
    return fromAssets(v.read("menu/ingame"),v.text(bf::gamePath("game/init/menu.con")),rifle,generalOptions,serverSettings);
}
std::vector<CrosshairQuad> CrosshairProfile::paint(const CrosshairState& s,float width,float height) const {
    std::vector<CrosshairQuad> out;
    if(!s.shown||s.periscope||s.scopeIndex!=0||s.type!=CrosshairType::Crosshair)return out;
    demand(menuWidth>0&&menuHeight>0&&width>0&&height>0&&std::isfinite(width)&&std::isfinite(height)&&std::isfinite(s.radius)&&std::isfinite(s.deviation),"Invalid crosshair paint input");
    const float x=rectangle[0],y=rectangle[1],w=rectangle[2],h=rectangle[3];
    const float halfW=.5f*w,halfH=.5f*h,cx=x+halfW,cy=y+halfH;
    const float left=x-s.deviation,leftInner=cx-s.radius,right=s.deviation+(x+w),rightInner=s.radius+((x+w)-halfW);
    const float downInner=s.radius+cy,down=s.deviation+(y+h),upInner=cy-s.radius,up=y-s.deviation;
    const float bottom=thickness+cy,side=thickness+cx,bottomOutline=outlineThickness+bottom,sideOutline=outlineThickness+side;
    auto emit=[&](float x0,float y0,float x1,float y1){out.push_back({x0,y0,x1,y1,rgba});};
    // BfCrosshairNode::onPaint 0x5ef800..0x5efb38. Preserve arithmetic/order;
    // the original submits four main quads followed by four outline strips.
    emit(left,cy,leftInner,bottom);emit(right,cy,rightInner,bottom);
    emit(cx,downInner,side,down);emit(cx,upInner,side,up);
    emit(left,bottom,leftInner,bottomOutline);emit(right,bottom,rightInner,bottomOutline);
    emit(side,downInner,sideOutline,down);emit(side,upInner,sideOutline,up);
    if(s.centerPoint)emit(x+centerRectangle[0],y+centerRectangle[1],(x+centerRectangle[0])+centerRectangle[2],(y+centerRectangle[1])+centerRectangle[3]);
    // Native presentation adapter maps the authored 800x600 canvas to viewport.
    // Menu-space geometry above is the recovered path; exact legacy rasterization
    // and full menu mode/effect traversal remain outside this component.
    const UiViewport viewport(width,height,menuWidth,menuHeight);
    for(auto& q:out){auto a=viewport.project({q.x0,q.y0}),b=viewport.project({q.x1,q.y1});q.x0=a.x;q.y0=a.y;q.x1=b.x;q.y1=b.y;}return out;
}
std::vector<CrosshairQuad> CrosshairProfile::idleRiflePreview(float width,float height,bool shown,bool occupied) const {
    CrosshairState s;s.type=occupied?CrosshairType::None:CrosshairType::Crosshair;s.shown=shown;s.centerPoint=centerPoint;s.radius=idleRadius;s.deviation=idleDeviation;
    return paint(s,width,height);
}
std::optional<CrosshairIconDraw> CrosshairProfile::paintMounted(const MountedCrosshairDefinition& definition,
    const CrosshairState& s,int cameraMode) const {
    // BfMenu::updateHud 0x41dee8..0x41df18 and menu/ingame's nested CullNodes.
    if((cameraMode!=0&&cameraMode!=3)||!s.shown||s.periscope||s.scopeIndex!=0||definition.type!=CrosshairType::Icon)return {};
    return CrosshairIconDraw{iconRectangle,rgba,{0,0,1,1},definition.icon};
}
std::vector<CrosshairQuad> CrosshairProfile::paintMountedQuads(const MountedCrosshairDefinition& definition,
    CrosshairState state,float weaponDeviation,float width,float height,int cameraMode) const {
    if((cameraMode!=0&&cameraMode!=3)||definition.type!=CrosshairType::Crosshair)return {};
    state.type=definition.type;
    // Both original FireArms menu getters read +0x190; Vehicle::update uses
    // separate single-precision multiplies for the two UI scale properties.
    state.radius=weaponDeviation*radiusMultiplier;
    state.deviation=weaponDeviation*sizeMultiplier;
    return paint(state,width,height);
}
}
