// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_physics.hpp"
#include "binary.hpp"
#include "vehicle_turret.hpp"
#include "soldier_look.hpp"
#include "console_reused_float.hpp"
#include "ai_startup.hpp"
#include <algorithm>
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
float dot(V3 a,V3 b){return std::fma(a.z,b.z,std::fma(a.x,b.x,a.y*b.y));}
V3 project(V3 a,V3 b){float nn=dot(b,b);return nn==0?V3{0,0,0}:b*(dot(a,b)/nn);}
bool finite(V3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
std::array<float,101> curve(std::initializer_list<std::pair<unsigned,float>> points) {
    std::array<float,101> out;out.fill(1);std::array<bool,101> assigned{};
    for(auto [index,value]:points) {
        out[index]=value;assigned[index]=true;
        // The constructor rebuilds after EACH knot assignment. Both endpoints
        // are rewritten, and following points read the rewritten first value.
        // These details change low bits compared with a one-pass linear curve.
        unsigned first=0;
        while(first<100) {
            unsigned next=first+1;while(next<101&&!assigned[next])++next;
            if(next==101){next=100;if(!assigned[next])out[next]=out[first];}
            for(unsigned i=first;i<=next;++i) {
                float tail=out[next]*float(i-first);
                out[i]=std::fma(out[first],float(next-i),tail)/float(next-first);
            }
            first=next;
        }
    }
    return out;
}
float lookup(const std::array<float,101>& values,float x) {
    unsigned i=unsigned(x);demand(i<=100,"Invalid vehicle curve input");
    float fraction=x-float(i),tail=fraction*(i<100?values[i+1]:0);
    return std::fma(1.0f-fraction,values[i],tail);
}
float calculateAxis(float input,float dt,bool resetting,float minimum,float maximum,float maxSpeed,
    float acceleration,float constant,bool remember,float& excess,float& angle,float& speed) {
    demand(std::isfinite(input)&&std::isfinite(dt)&&dt>=0,"Invalid vehicle control input");
    // RotationalBundle::calculateAndClipAngle 0x18fc0c..18fc28: this return
    // precedes remembered-input consumption, integration and limit clipping.
    if(acceleration==0&&constant==0)return angle;
    input=originalVehicleAxisInput(input,remember,excess);
    const float limit=resetting?maximum:maxSpeed;
    const float target=acceleration>0?input*limit:(acceleration<0?-input*limit:0);
    auto& value=resetting?angle:speed;
    if(value<target)value=std::min(std::fma(dt,std::fabs(acceleration),value),target);
    else if(value>target)value=std::max(std::fma(dt,-std::fabs(acceleration),value),target);
    if(!resetting){angle=std::fma(dt,speed,angle);angle=std::fma(dt,constant,angle);}
    const float unclipped=angle;
    if(minimum!=0||maximum!=0)angle=std::clamp(angle,minimum,maximum);
    else {if(angle>180)angle-=360;if(angle<-180)angle+=360;}
    return unclipped;
}
}
float originalLesserYawAtSpeed(const VehicleNode& node) {
    const char* key=node.properties.count("setlesseryawatspeed")?"setlesseryawatspeed":"lesseryawatspeed";
    const float value=node.properties.count(key)?node.scalar(key):0;
    return value>0?value:0;
}
void applyOriginalLesserYaw(float& yaw,float threshold,std::optional<V3> velocity) {
    if(threshold==0)return;
    demand(std::isfinite(threshold)&&threshold>0&&velocity&&finite(*velocity),
        "Speed-dependent rotation requires its actual root physics velocity");
    // 0x190ee0..0x190f40: strict squared-speed test, two double sqrt calls
    // rounded separately to float, then separate fdivs/fmuls/fmuls. This is
    // deliberately NOT the conventional threshold/speed attenuation.
    const float squared=dot(*velocity,*velocity);
    if(squared>threshold*threshold) {
        const float speed=float(std::sqrt(double(squared)));
        const float rootSpeed=float(std::sqrt(double(speed)));
        float factor=threshold/speed;factor*=rootSpeed;yaw*=factor;
    }
}
float originalVehicleAxisInput(float input,bool remember,float& excess) {
    if(remember&&excess*input>=0){
        excess=std::clamp(excess+input,-40.f,40.f);
        input=std::clamp(excess,-1.f,1.f);excess-=input;
    }else excess=0;
    return input;
}
RateVehicleAxis RateVehicleAxis::fromTemplate(const VehicleNode& node,unsigned axis) {
    demand(axis<3,"Invalid vehicle rotation axis");
    // RotationalBundleTemplate constructor 0x198cb8 also supplies Camera defaults.
    auto value=[&](const char* key,float fallback){return node.properties.count(key)?node.vector(key)[axis]:fallback;};
    const auto constant=node.properties.find("setcontinousrotationspeed");
    const float rotation=constant==node.properties.end()?value("setconstantrotation",0):
        originalConsoleReusedFloatComponents<3>(constant->second,"continousRotationSpeed")[axis];
    const char* remember=node.properties.count("rememberexcessinput")?"rememberexcessinput":"setrememberexcessinput";
    RateVehicleAxis out{value("setminrotation",0),value("setmaxrotation",0),value("setmaxspeed",1),
        value("setacceleration",.1f),rotation,0,0,node.properties.count(remember)&&node.scalar(remember)!=0,0};
    demand(out.minimum<=out.maximum,"Invalid original rotational limits");return out;
}
ResettingVehicleAxis ResettingVehicleAxis::fromTemplate(const VehicleNode& node,unsigned axis) {
    const auto a=RateVehicleAxis::fromTemplate(node,axis);
    return {a.minimum,a.maximum,a.acceleration,0,a.constantRotation,a.rememberExcessInput,0};
}
ResettingVehicleAxis ResettingVehicleAxis::load(const VehicleNode& node,unsigned axis) {
    demand(node.scalar("setautomaticreset")==1,"Unsupported vehicle axis branch");
    return fromTemplate(node,axis);
}
float ResettingVehicleAxis::update(float input,float dt) {
    float unusedSpeed=0;
    return calculateAxis(input,dt,true,minimum,maximum,0,acceleration,constantRotation,
        rememberExcessInput,excessInput,angle,unusedSpeed);
}
RateVehicleAxis RateVehicleAxis::load(const VehicleNode& node,unsigned axis) {
    demand(axis<3&&(!node.properties.count("setautomaticreset")||node.scalar("setautomaticreset")==0),"Expected non-resetting vehicle axis");
    return fromTemplate(node,axis);
}
float RateVehicleAxis::update(float input,float dt) {
    return calculateAxis(input,dt,false,minimum,maximum,maxSpeed,acceleration,constantRotation,
        rememberExcessInput,excessInput,angle,speed);
}
float RateVehicleAxis::updateResetting(float input,float dt) {
    return calculateAxis(input,dt,true,minimum,maximum,maxSpeed,acceleration,constantRotation,
        rememberExcessInput,excessInput,angle,speed);
}
unsigned CarEngineSettings::gearCount(const VehicleNode& node) {
    if(!node.properties.count("setnumberofgears"))return 1;
    const auto& text=node.properties.at("setnumberofgears");
    size_t used=0;
    const double count=std::stod(text,&used);
    demand(used==text.size()&&count==std::floor(count)&&count>=INT32_MIN&&count<=INT32_MAX,
        "Engine gear count requires an original signed integer");
    // EngineTemplate::setNumberOfGears 0x55ce4..55cfc bounds the argument.
    return unsigned(std::clamp(count,1.,5.));
}
CarEngineSettings CarEngineSettings::fromTemplate(const VehicleNode& node) {
    auto scalar=[&](const char* key,float fallback){
        return node.properties.count(key)?node.scalar(key):fallback;
    };
    demand(scalar("setheatgain",0)==0,"Unrecovered engine heat gain");
    for(const auto& [key,value]:node.properties)
        if(key.find("clutch")!=std::string::npos||key.find("torquecurve")!=std::string::npos||key.find("ratiocurve")!=std::string::npos)
            throw std::runtime_error("Unrecovered engine override: "+key);
    // EngineTemplate constructor 0x52030..52044. All EngineType flags share
    // these defaults, including gear count before the console setter runs.
    CarEngineSettings settings{RateVehicleAxis::fromTemplate(node,2),scalar("settorque",60),scalar("setdifferential",10),
        scalar("setgearup",.7f),scalar("setgeardown",.3f),scalar("setgearchangetime",1),gearCount(node)};
    // Engine::handleUpdate divides by the signed maximum roll at 0x412f4.
    // getCurrentRatio multiplies by the differential in its numerator. Zero
    // therefore disengages force/feedback without stopping the rotation.
    if(!(settings.throttle.maximum!=0&&settings.torque>0&&std::isfinite(settings.differential)&&settings.clutchTime>0))
        throw std::runtime_error(node.source+": "+node.name+": invalid throttle maximum "+
            std::to_string(settings.throttle.maximum)+", torque "+std::to_string(settings.torque)+
            ", differential "+std::to_string(settings.differential)+" or gear change time "+std::to_string(settings.clutchTime));
    return settings;
}
CarEngineSettings CarEngineSettings::load(const VehicleNode& node) {
    demand(node.type=="engine"&&canonical(node.properties.at("setenginetype"))=="c_etcar","Expected original car engine");
    return fromTemplate(node);
}
CarEngine::CarEngine(CarEngineSettings s):settings(s){}
void CarEngine::setOccupied(bool occupied,bool isDisabled){
    // The occupied-provider adapter supplies entry/exit edges, not a new
    // message4 every frame. In particular a heat stop persists while seated.
    const bool repaired=disabled&&!isDisabled;disabled=isDisabled;
    if(!occupied||disabled)running=false;
    else if(!inputOccupied||repaired)running=true;
    inputOccupied=occupied;
}
void CarEngine::configure(const VehicleNode& node){
    yaw=RateVehicleAxis::fromTemplate(node,0);
    pitch=RateVehicleAxis::fromTemplate(node,1);
    automaticReset=node.properties.count("setautomaticreset")&&node.scalar("setautomaticreset")!=0;
    const char* keys[]={"setinputtoyaw","setinputtopitch","setinputtoroll"};
    for(unsigned i=0;i<3;++i){
        auto it=node.properties.find(keys[i]);
        bindings[i]=it==node.properties.end()?55:VehicleTurretInput::channel(it->second);
    }
    heatIncrement=node.properties.count("heatincrement")?node.scalar("heatincrement"):-1;
    coolingFactor=node.properties.count("coolingfactor")?node.scalar("coolingfactor"):0;
    demand(std::isfinite(heatIncrement)&&std::isfinite(coolingFactor),"Non-finite engine heat settings");
}
float CarEngine::applyHeat(float nextRPM){
    // Engine::handleUpdate0x414ac..0x41520: one increment per ordinary
    // update (no dt multiplication), single-precision FMA then subtraction.
    if(heatIncrement>0){
        heat=std::fma(heatIncrement,std::fabs(nextRPM),heat);heat-=coolingFactor;
        if(heat>=1){running=false;heat=1;return 0;}
        if(heat<0)heat=0;
    }
    return nextRPM;
}
std::array<float,101> CarEngine::torqueCurve(){return curve({{0,.7f},{10,.8f},{30,.9f},{60,1.f},{85,.85f},{100,.7f}});}
std::array<float,101> CarEngine::ratioCurve(){return curve({{0,1.f},{20,3.5f},{40,2.2f},{60,1.5f},{80,1.1f},{100,.94f}});}
float CarEngine::currentRatio() const {
    // EngineNetworkable can predict gear zero from its first partial sample.
    // getCurrentRatio (0x4cf1c..0x4cf64) uses the curve's actual first entry.
    demand(settings.gears>0&&gear<=settings.gears,"Engine gear ratio outside the transmission curve");
    static const auto values=ratioCurve();float x=float(gear)/float(settings.gears);x*=100;
    return (3.5f*settings.differential)/lookup(values,x);
}
float CarEngine::currentTorque() const {
    static const auto values=torqueCurve();float x=std::min(std::fabs(rpm),1.0f)*100;
    return settings.torque*lookup(values,x);
}
void CarEngine::inputUpdate(float input,float dt) {
    // Input already resolved to the Engine roll channel by this caller.
    sampled={0,0,running&&!disabled?input:0};
    updateControls(dt);
}
void CarEngine::sampleInput(const VehicleTurretInput& input) {
    // Engine::handlePlayerInput 0x415e0..41758 samples all three bindings.
    for(unsigned i=0;i<3;++i)
        sampled[i]=running&&!disabled?input.value(bindings[i]):0;
}
void CarEngine::updateControls(float dt) {
    demand(finite(sampled)&&std::isfinite(dt)&&dt>0,"Invalid engine controls");
    // Engine::handleUpdate 0x41250..412c4. Engine never publishes these
    // angles as an object transform. Only the tank differential consumes yaw.
    if(feedbackType&16)sampled.z=1;
    RateVehicleAxis* axes[]={&yaw,&pitch,&settings.throttle};
    for(unsigned i=0;i<3;++i){
        auto& axis=*axes[i];
        if(axis.maxSpeed==0)continue;
        if(automaticReset)axis.updateResetting(sampled[i],dt);
        else axis.update(sampled[i],dt);
    }
    normalizedYaw=yaw.maximum>0?yaw.angle/yaw.maximum:0;
    const float input=sampled.z;
    if(clutch>0){clutch-=dt/settings.clutchTime;if(clutch<0)clutch=0;}
    braking=(double(input)<-.1&&rpm>0)||(double(input)>.1&&rpm<0);
    float request=settings.throttle.angle/settings.throttle.maximum;
    float change=std::fma(-.5f,rpm,request-feedback);
    float next=std::fma(.05f,change,rpm);
    if(!running)next=rpm=0;
    rpm=applyHeat(std::clamp(next,-1.0f,1.2f));
    if(rpm>settings.gearUp&&clutch==0&&gear<settings.gears)++gear;
    if(rpm<settings.gearDown&&gear>1)--gear;
    previousFeedback=feedback;feedback=0;feedbackCount=0;
}
float CarEngine::differentialRPM(float x) const {
    if(!(feedbackType&4))return rpm;
    demand(std::isfinite(x),"Invalid tracked wheel relative coordinate");
    if(x==0)return rpm;
    // PPC fmadds / fnmsubs followed by fmuls and two signed clamps.
    float factor=std::fma(x<0?1.5f:-1.5f,normalizedYaw,1.f);
    return std::clamp(rpm*factor,-1.f,1.f);
}
float CarEngine::wheelFeedback(V3 correction,V3 forward) {
    float value=dot(correction,forward);value*=currentRatio();value/=currentTorque();
    // feedbackLoop 0x4cc28 tests bit2 independently of bit4 at 0x4cc70.
    // The enum serializer's jump-table entry6 names c_ETTank, so tanks also
    // execute the clamp before selecting the signed extremum.
    if(feedbackType&2)value=std::clamp(value,-1.0f,1.0f);
    if(feedbackType&4){feedback=rpm<0?std::min(feedback,value):std::max(feedback,value);return value;}
    float sum=std::fma(feedback,feedbackCount,value);
    feedback=(.99f*sum)/(feedbackCount+1.0f);feedbackCount+=1.0f;return value;
}
ContactLimits vehicleContactLimits(float normalY,float friction,float fps) {
    demand(std::isfinite(fps)&&fps>0,"Invalid car contact frequency");
    float sticking=2.25f*friction;sticking=9.819999694824219f*sticking;sticking/=fps;sticking*=normalY;
    float sliding=1.5f*friction;sliding=9.819999694824219f*sliding;sliding/=fps;sliding*=normalY;
    return {sticking,sliding};
}
VehicleWheelRequest vehicleWheelRequest(uint8_t grip,V3 slip,V3 normal,V3 forward,V3 right,const CarEngine* engine,std::optional<float> differentialRPM) {
    if(grip==1)return {-slip,{0,0,0}};
    if(grip==2) {
        auto tangent=right-project(right,normal),lateral=project(slip,tangent);
        return {-lateral,slip-lateral};
    }
    demand(grip==4&&engine,"Unresolved vehicle grip branch");
    V3 desired={0,0,0};
    if(!engine->braking) {
        float speed=engine->currentRatio()*differentialRPM.value_or(engine->rpm);
        auto drive=forward*speed,roll=project(slip,forward);
        float clutch=.5f*engine->clutch;
        desired=drive*(1.0f-clutch)+roll*clutch;
        desired-=project(desired,normal);
    }
    return {desired-slip,desired};
}
float spinVehicleWheel(float angle,float speed,const GeometryBounds& bounds) {
    // ResponsePhysics::SpinWheel, 0x3d53c. Retail deliberately has no dt here.
    if(speed>10000||speed<-10000)speed=0;
    float radius=.5f*(bounds.maximum.y-bounds.minimum.y);if(radius<.05f)radius=.05f;
    angle+=speed/radius;
    if(angle>360)angle-=360;if(angle<-360)angle+=360;return angle;
}
uint8_t VehicleSpring::initialGrip(const VehicleNode& node) {
    const auto name=canonical(node.properties.at("grip"));
    const auto constant=originalAiStartupConstant(name);
    if(name.rfind("c_pgf",0)!=0||!constant)
        throw std::runtime_error(node.source+": "+node.name+": unresolved spring grip "+name);
    const auto grip=uint8_t(std::stoi(*constant));
    // PhysicsSpring::updatePhysics 0x4e038..0x4e090 starts an unoccupied
    // roll-when-occupied spring in contact mode. The other flags pass through.
    return grip==8?9:grip;
}
VehicleSpring::Result VehicleSpring::update(M4 parent,V3 root,V3 position,float gravity,float dt) {
    demand(std::isfinite(dt)&&dt>0,"Invalid spring timestep");
    V3 arm;
    for(unsigned i=0;i<3;++i) {
        float value=parent.columns[1][i]*rest.y;
        value=std::fma(parent.columns[0][i],rest.x,value);value=std::fma(parent.columns[2][i],rest.z,value);
        arm[i]=value+(parent.columns[3][i]-root[i]);
    }
    V3 error=(root+arm)-position,force;float reciprocal=1.0f/dt;
    for(unsigned i=0;i<3;++i) {
        float elastic=error[i]*gravity;elastic*=-.10183300077915192f;elastic*=strength;
        float rate=(error[i]-previousError[i])*reciprocal;
        float dampingForce=rate*damping;force[i]=-(elastic+dampingForce);
    }
    previousError=error;return {error,arm,force};
}
bool VehicleRotation::rotatesPose()const{return dot(velocity,velocity)>1.0000001111620804e-6f;}
void VehicleRotation::addAcceleration(PositionalPhysics& p,V3 arm,V3 force) {
    // PhysicsNode 0x37178..371f8 and 0x37294..37344 subtract the stored
    // components directly, including when the owning hull is rotated.
    p.acceleration+=force;arm-=centerOfMassOffset;
    V3 torque={std::fma(arm.y,force.z,-(arm.z*force.y)),
        std::fma(arm.z,force.x,-(arm.x*force.z)),std::fma(arm.x,force.y,-(arm.y*force.x))};
    acceleration+=torque;
}
void VehicleRotation::applyDrag(simd::float3x3 rotation,const GeometryBounds& bounds,float immersion,float drag,float mass) {
    auto size=bounds.maximum-bounds.minimum;
    demand(mass>0&&immersion>=0,"Invalid vehicle angular drag inputs");
    float fraction=std::min(immersion/size.y,1.0f),water=25.0f*fraction,air=1.0f-fraction,multiplier=water+air;
    float ax=3.140000104904175f*size.x;ax*=.25f;
    float ay=3.140000104904175f*size.y;ay*=.25f;
    float xy=ax*size.y,xz=ax*size.z,yz=ay*size.z;
    float coefficient=-multiplier*drag;coefficient*=float(std::sqrt(double(dot(velocity,velocity))));coefficient/=mass;
    V3 weights={xz+xy,xy+yz,xz+yz};
    for(unsigned i=0;i<3;++i)acceleration+=project(velocity,rotation.columns[i])*(coefficient*weights[i]);
}
simd::float3x3 VehicleRotation::integrate(PositionalPhysics& p,simd::float3x3 rotation,const std::optional<GeometryBounds>& bounds,V3 modifier,float dt) {
    demand(std::isfinite(dt)&&dt>=0&&finite(modifier),"Invalid vehicle rotational step");
    if(!finite(acceleration))acceleration={0,0,0};
    if(!finite(p.rotationalFriction))p.rotationalFriction={0,0,0};
    float squared=dot(acceleration,acceleration);
    if(squared>1000000)acceleration*=1000.0f/float(std::sqrt(double(squared)));
    if(!finite(acceleration))acceleration={0,0,0};
    V3 delta;
    if(bounds){
        auto size=bounds->maximum-bounds->minimum;V3 square=size*size;
        V3 inertia={.3333333432674408f*(square.y+square.z),.3333333432674408f*(square.x+square.z),.3333333432674408f*(square.x+square.y)};
        // Forward projection captures the old friction BEFORE the magnitude gate;
        // up/right read it after the gate. This asymmetry is present in retail.
        auto forward=project(acceleration+p.rotationalFriction,rotation.columns[2]);
        if(dot(p.rotationalFriction,p.rotationalFriction)>40000)p.rotationalFriction={0,0,0};
        delta=forward*(dt/(inertia.z*modifier.z));
        delta+=project(acceleration+p.rotationalFriction,rotation.columns[1])*(dt/(inertia.y*modifier.y));
        delta+=project(acceleration+p.rotationalFriction,rotation.columns[0])*(dt/(inertia.x*modifier.x));
    }else{
        // 0x35e40..35f10 uses a constant inertia for missing geometry or
        // a simple body, with a separate magnitude guard on the resulting step.
        delta=(acceleration+p.rotationalFriction)*(dt/0.03140000253915787f);
        if(dot(delta,delta)>1000000.f)delta={0,0,0};
    }
    if(!finite(delta))delta={0,0,0};
    velocity+=delta;
    squared=dot(velocity,velocity);
    if(rotatesPose()) {
        float length=float(std::sqrt(double(squared))),reciprocal=1.0f/length;
        float angle=57.2957763671875f*(dt*length);
        rotation=originalRotateAboutAxis(rotation,velocity*reciprocal,angle);
    }
    acceleration={0,0,0};p.finishRotationalFriction();return rotation;
}
VehicleResponse::VehicleResponse(uint8_t value):grip(value){}
void VehicleRootPhysics::engineWake(float rpm,uint8_t framesBeforeSleep) {
    // PhysicsEngine::updatePhysics 0x4d118..0x4d15c, c_ETCar branch.
    if(std::fabs(rpm)>=.05000000074505806f&&sleepiness>=0)sleepiness=framesBeforeSleep;
}
void VehicleRootPhysics::update(simd::float3x3 basis,const Parameters& p,float dt,
    const std::function<void(V3)>& setPosition,const std::function<void(simd::float3x3)>& setRotation,
    const std::function<std::optional<GeometryBounds>()>& currentBounds,bool simpleBody) {
    demand(std::isfinite(dt)&&dt>0&&std::isfinite(p.gravity)&&std::isfinite(p.gravityModifier)&&
        p.mass>0&&std::isfinite(p.mass)&&p.drag>=0&&std::isfinite(p.drag)&&p.immersion>=0&&
        finite(p.wind)&&finite(p.inertiaModifier)&&bool(setPosition)&&bool(setRotation),"Unresolved vehicle root inputs");
    // PhysicsNode::updatePhysics 0x360e4..0x361f8. Strict comparisons, before
    // drag/integration. A negative counter skips the counter update; the
    // subsequent virtual isSleeping still takes the accumulator-clear branch.
    if(sleepiness>=0) {
        if(dot(linear.acceleration,linear.acceleration)<2.5f&&dot(linear.velocity,linear.velocity)<.25f&&
            dot(angular.velocity,angular.velocity)<.25f){if(sleepiness>0)--sleepiness;}
        else sleepiness=p.framesBeforeSleep;
    }
    if(sleeping()) {
        linear.velocity=linear.acceleration=linear.friction={0,0,0};
        angular.velocity=angular.acceleration={0,0,0};linear.finishRotationalFriction();return;
    }
    auto bounds=[&]{return currentBounds?currentBounds():std::optional<GeometryBounds>(p.bounds);};
    if(p.drag>0) {
        if(simpleBody)linear.applySimpleDrag(p.wind,.1f,1.f,p.drag,p.mass);
        else if(const auto box=bounds()){
            linear.applyAdvancedDrag(p.wind,basis,box->minimum,box->maximum,p.immersion,p.drag,p.mass);
            angular.applyDrag(basis,*box,p.immersion,p.drag,p.mass);
        }
    }
    linear.updatePosition(dt,setPosition);
    // updateRotationalPhysics does not write a pose below its angular-speed
    // threshold. Preserve that observable distinction for graph invalidation.
    auto rotationBounds=bounds();
    if(simpleBody)rotationBounds.reset();
    auto rotated=angular.integrate(linear,basis,rotationBounds,p.inertiaModifier,dt);
    if(angular.rotatesPose())setRotation(rotated);
    linear.queueGravity(p.gravity,p.gravityModifier);
}
void VehicleResponse::accumulate(V3 point,V3 velocity,V3 normal,ContactMaterial a,ContactMaterial b,float penetration,const VehicleResponse* root) {
    contacts.accumulate(point,velocity,normal,a,b,penetration);
    contacts.flags=uint8_t((contacts.flags&0x80)|grip);
    if(root&&root!=this)secondaryCorrection=root->contacts.penetrationCorrection;
}
V3 VehicleResponse::springCorrection() {
    float magnitude=dot(contacts.penetrationCorrection,contacts.meanNormal)-dot(secondaryCorrection,contacts.meanNormal);
    auto delta=contacts.meanNormal*std::clamp(magnitude,0.0f,1.0f);
    contacts.penetrationCorrection=contacts.normalVelocityCorrection=secondaryCorrection={0,0,0};return delta;
}
VehicleResponse::Impulse VehicleResponse::bodyImpulse(float fps) {
    demand(std::isfinite(fps)&&fps>0,"Invalid vehicle impulse frequency");
    Impulse out{contacts.penetrationCorrection,{0,0,0}};
    if(simd::any(out.positionDelta!=V3{0,0,0})) {
        float restitution=1.0f+contacts.material.elasticity;
        out.acceleration=((contacts.normalVelocityCorrection*fps)*restitution)*.5f;
    }
    contacts.penetrationCorrection=contacts.normalVelocityCorrection=secondaryCorrection={0,0,0};return out;
}
void VehicleResponse::orientProjectile(M4 world,const std::function<void(const M4&)>& setTransform) {
    // ResponsePhysics::solveImpulse0x3b558..0x3b788. This is a gradual
    // contact-normal alignment, not Euler-angle extraction or a ground snap.
    demand(bool(setTransform)&&finite(contacts.meanNormal),"Unresolved projectile orientation inputs");
    auto turn=[&](unsigned axis,float degrees){
        auto basis=originalRotateAboutAxis({world.columns[0].xyz,world.columns[1].xyz,world.columns[2].xyz},world.columns[axis].xyz,degrees);
        for(unsigned i=0;i<3;++i)world.columns[i].xyz=basis.columns[i];
        setTransform(world);
    };
    turn(0,10.f*std::clamp(dot(world.columns[2].xyz,contacts.meanNormal),-1.f,1.f));
    turn(2,10.f*-std::clamp(dot(world.columns[0].xyz,contacts.meanNormal),-1.f,1.f));
    // This also supplies the following addFriction call: neither the normal
    // response nor friction applies an off-center torque to a root projectile.
    contacts.meanPoint={0,0,0};
}
void VehicleResponse::friction(float gravity,float fps,int sleepiness,V3 forward,V3 right,const GeometryBounds* bounds,CarEngine* engine,const Calls& calls,std::optional<float> differentialRPM) {
    // EngineDummyGrip returns before checking/clearing the contact accumulator.
    // It animates a wheel, but cannot apply another track's friction impulse.
    // Ordinary DummyGrip0x20 lacks engine bit4: 0x3d7a4 takes ordinary friction,
    // then 0x3dff8/0x3e1d0 selects contact cancellation, preserving flag0x20.
    if((grip&0x24)==0x24) {
        if(!calls.nodeSleeping&&engine&&!engine->braking&&bounds) {
            spin=spinVehicleWheel(spin,differentialRPM.value_or(engine->rpm)*engine->currentRatio(),*bounds);
            if(calls.spin)calls.spin(spin);
        }
        return;
    }
    auto& c=contacts;if(c.count==0||grip==0){c.flags=0;return;} // 0x3d88c..0x3d8bc
    auto slip=soldierContactSlip(c.meanVelocity,c.surfaceSpeed,c.meanNormal,gravity,fps);
    if(c.material.resistance>0&&calls.resistance)calls.resistance(-slip*c.material.resistance);
    uint8_t active=(grip&4)?4:(grip&2)?2:1;
    auto request=vehicleWheelRequest(active,slip,c.meanNormal,forward,right,engine,differentialRPM);
    if(bounds&&(grip&6)) { // SpinWheel checks permanent engine/roll grip before touching any pose.
        spin=spinVehicleWheel(spin,dot(request.rollingVelocity,forward),*bounds);
        if(calls.spin)calls.spin(spin);
    }
    auto correction=limitSoldierContact(request.correction,vehicleContactLimits(c.meanNormal.y,c.material.friction,fps),(c.flags&0x80)!=0);
    c.flags=uint8_t((c.flags&0x7f)|(correction.sticking?0x80:0));
    if(active==4)engine->wheelFeedback(correction.deltaVelocity,forward);
    if(calls.friction)calls.friction(correction.deltaVelocity*fps);
    if(dot(c.meanVelocity,c.meanVelocity)>.10000000149011612f&&sleepiness>=0&&calls.wake)calls.wake();
    c.count=0;c.surfaceSpeed=c.supportNormal=c.meanNormal=c.meanPoint=c.meanVelocity={0,0,0};
}
}
