// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_steering.hpp"
#include <cmath>
#include "retail_ai_curves.hpp"
#include <stdexcept>
namespace bf {
namespace {
constexpr float pi=0x1.921fb6p+1f,halfPi=0x1.921fb6p+0f,twoPi=0x1.921fb6p+2f;
float sign(float v){return v>0?1.f:(v<0?-1.f:0.f);}
float clampUnit(float v){return v<-1.f?-1.f:(v>1.f?1.f:v);}
float dot(const AiDirection& a,const AiDirection& b){return std::fma(a[2],b[2],std::fma(a[0],b[0],a[1]*b[1]));}
void set(AiPlayerInput& in,unsigned id,float v){if(in.admits(id))in.values[id]=v;}
void requireFinite(float value,const char* diagnostic){
    if(!std::isfinite(value))throw std::invalid_argument(diagnostic);
}
void validate(const AiDirection& d,const AiCameraBasis& b,const AiInfantryControl& c,float yaw){
    for(float v:d)requireFinite(v,"Non-finite AI steering direction");
    for(const auto& axis:{b.right,b.up,b.forward})
        for(float v:axis)requireFinite(v,"Non-finite AI steering camera basis");
    for(float v:{c.throttleSensitivity,c.pitchSensitivity,c.rollSensitivity,c.pitchScale,c.rollScale,c.cameraMinYaw,c.cameraMaxYaw})
        requireFinite(v,"Non-finite AI steering control parameter");
    requireFinite(yaw,"Non-finite AI steering camera yaw");
}
void normalizeXZ(float& x,float& z){
    const float length2=std::fma(x,x,z*z);
    if(std::fabs(length2-1.f)>=0x1p-23f){
        if(std::fabs(length2)<0x1p-46f){x=z=0;}
        else {const float inv=1.f/float(std::sqrt(double(length2)));x*=inv;z*=inv;}
    }
}
float logarithmicError(float dotValue){
    const float mapped=sign(dotValue)*float(std::log10(double(std::fma(9.f,std::fabs(dotValue),1.f))));
    return float(std::acos(double(clampUnit(mapped))))-halfPi;
}
float mouseValue(float angle,float sensitivity,float scale){
    float value=sign(angle)*originalAiSCurve(std::fabs(angle));
    value=sign(sensitivity)*value;value=scale*value;
    return value>4.f?4.f:(value<-4.f?-4.f:value);
}
}
std::array<float,101> originalAiSCurveValues(){
    return retailGameplayTables().steering;
}
float originalAiSCurve(float magnitude){
    // The PPC endpoint branches precede the table lookup, including for signed infinity.
    if(magnitude>=1.f)return 1.f;
    if(magnitude<0.f)return 0.f;
    // With an unordered input, PPC fctiwz writes INT_MIN. Scaling that word
    // by four at 0x60aa90 wraps to byte offset zero. Both table accesses are
    // valid, and the floating-point interpolation returns a quiet NaN.
    if(std::isnan(magnitude))return magnitude+magnitude;
    const float scaled=100.f*magnitude;const unsigned i=unsigned(scaled);
    const float fraction=scaled-float(i);
    const auto& curve=retailGameplayTables().steering;
    return std::fma(1.f-fraction,curve[i],fraction*curve[i+1]);
}
void originalAiMouseLookForMovement(const AiDirection& direction,const AiCameraBasis& camera,
    float relativeYaw,const AiInfantryControl& c,float tolerance,AiMouseLookErrors& errors,AiPlayerInput& in){
    validate(direction,camera,c,relativeYaw);requireFinite(tolerance,"Non-finite AI look tolerance");errors.cameraLimitBlocked=false;
    const float vertical=clampUnit(dot(camera.up,direction));
    float horizontal=clampUnit(dot(camera.right,direction));
    const float forward=clampUnit(dot(direction,camera.forward));
    if(c.cameraMinYaw>-pi||c.cameraMaxYaw<pi){
        float angle=-(float(std::acos(double(horizontal)))-halfPi);
        if(forward<0)angle=std::fma(pi,sign(angle),-angle);
        const float target=angle+relativeYaw;
        bool blocked=false;
        if(target<c.cameraMinYaw-.001f){
            blocked=(twoPi+relativeYaw)-angle>c.cameraMaxYaw;
            if(!blocked)horizontal=1.f;
        }else if(target>c.cameraMaxYaw+.001f){
            blocked=angle+(relativeYaw-twoPi)<c.cameraMinYaw;
            if(!blocked)horizontal=-1.f;
        }
        if(blocked){set(in,c.lookVerticalControl,0);set(in,c.lookHorizontalControl,0);errors.cameraLimitBlocked=true;return;}
    }
    errors.pitch=logarithmicError(vertical);errors.yaw=logarithmicError(horizontal);
    if(std::fabs(errors.pitch)<=tolerance&&std::fabs(errors.yaw)<=tolerance){
        set(in,c.lookHorizontalControl,0);set(in,c.lookVerticalControl,0);return;
    }
    if(forward<0)errors.yaw=halfPi*sign(errors.yaw);
    set(in,c.lookVerticalControl,mouseValue(errors.pitch,c.pitchSensitivity,c.pitchScale));
    set(in,c.lookHorizontalControl,mouseValue(errors.yaw,c.rollSensitivity,c.rollScale));
}
AiInfantrySteering originalAiInfantryControlTowardsDirection(const AiDirection& direction,
    const AiCameraBasis& camera,float relativeYaw,const AiInfantryControl& c,float speed,AiPlayerInput& in){
    validate(direction,camera,c,relativeYaw);requireFinite(speed,"Non-finite AI movement speed");
    float x=direction[0],z=direction[2];normalizeXZ(x,z);
    float rightX=camera.forward[2],rightZ=-camera.forward[0];normalizeXZ(rightX,rightZ);
    const bool zero=std::fma(x,x,z*z)==0.f;
    AiInfantrySteering result;float forward=1.f;
    if(!zero){result.look.yaw=float(std::acos(double(clampUnit(std::fma(rightX,x,rightZ*z)))))-halfPi;
        forward=std::fma(camera.forward[0],x,camera.forward[2]*z);}
    if(forward<0.f||std::fabs(result.look.yaw)>0x1.197c98p-1f){
        if(forward<0.f)result.look.yaw=halfPi*sign(result.look.yaw);
        speed=0.f;result.turnBeforeMoving=true;
    }
    originalAiMouseLookForMovement(zero?camera.forward:direction,camera,relativeYaw,c,0.f,result.look,in);
    set(in,3,std::fabs(speed)>=c.throttleSensitivity?sign(speed):speed/c.throttleSensitivity);
    return result;
}
AiInfantryMoveToPointResult originalAiInfantryMoveToPoint(std::array<float,2> position,std::array<float,2> point,
    float stopDistance,float speed,const AiCameraBasis& camera,float relativeYaw,const AiInfantryControl& c,AiPlayerInput& in){
    for(float v:position)requireFinite(v,"Non-finite AI MoveTo current position");
    for(float v:point)requireFinite(v,"Non-finite AI MoveTo destination");
    requireFinite(stopDistance,"Non-finite AI MoveTo stopping distance");
    requireFinite(speed,"Non-finite AI movement speed");
    float x=point[0]-position[0],z=point[1]-position[1];
    AiInfantryMoveToPointResult out;out.distance=float(std::sqrt(double(std::fma(x,x,z*z))));
    if(out.distance<stopDistance){out.withinStopDistance=true;originalAiInfantryResetControls(in,true,false,false);return out;}
    // A coincident point with a non-positive stop radius would divide by zero
    // in the original. Reject this invalid native call rather than invent a move.
    if(out.distance==0)throw std::invalid_argument("AI MoveTo coincident point has non-positive stop distance");
    const float inverse=1.f/out.distance;
    out.steering=originalAiInfantryControlTowardsDirection({x*inverse,0,z*inverse},camera,relativeYaw,c,speed,in);
    return out;
}
}
