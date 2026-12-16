// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ce_rigid_body.hpp"
#include "ce_vehicle_sound_state.hpp"
#include "ce_campaign_route.hpp"
#include <algorithm>

namespace bf::ce {
// PC 1.43 fixed-wing controllers for the SE5 (0/57) and twin-engine bomber (40/58).
class FighterPhysics : private RigidBodySolver {
public:
    using RigidBodySolver::hullContact;
    static constexpr double frequency=36.4;
    struct Input {
        float throttle=0, pitch=0, roll=0, yaw=0, damageFraction=0;
        bool occupied=false, autonomous=false;
    };
private:
    struct Airframe {
        std::array<V,3> anchors;
        V angularResponse;
        float lift, rudderForce, wingCouple, driveFactor, flightDrag, shutdownStep, damagedRoll;
    };
    // The constructor sets initial drag/thrust. The first pilot-control tick
    // replaces them for ordinary flight, independently of engine ignition.
    static constexpr Airframe scout{{{{0,0,-40},{-7,-10.5f,5.5f},{7,-10.5f,5.5f}}},
        {1.5f,-1.2f,10},4.5f,.05f,.013736264f,.42f,.0003f,.0027472528f,-1};
    static constexpr Airframe bomber{{{{0,0,-63},{-18.5f,-16,8},{18.5f,-16,8}}},
        {1.f,-.7f,5},3.f,.065f,.027472528f,.38f,.00033f,.006868132f,1};
    const Airframe& airframe;
    static constexpr float lateral=.0024f;
    float axial=.0003f, power;
    std::array<Part,4> parts;
    M root{};
    std::array<M,2> wheels{};
    VehicleIgnition ignition;
    unsigned starterDelay;
    uint64_t tick=0;
    float command=0, engine=0, remainingFuel=1, prop=0, secondProp=0;
    float pitch=0, roll=0, yaw=0, steerScale=.01f;
    void publish() {
        root=pose(parts.front());
        for(size_t i=0;i<wheels.size();++i)wheels[i]=pose(parts[i+2]);
    }
    // Contact bits 0x14 propagate from the three wheels. Freely rolling wheels
    // remove the forward component from friction (0x467a20) and permit steering.
    void contactGrip(Part& p,bool onWheels,bool steer) {
        const V n=normalOf(p);
        if(!p.contacts||n.y<=0)return;
        const V forward=p.basis.columns[2], up=p.basis.columns[1];
        const float vertical=n.y*n.y*n.y, grip=vertical*.1f;
        V tangent=p.speed-project(p.speed,n);
        V delta=onWheels?project(tangent,forward)-tangent:-tangent;
        V friction=limited(delta,grip);
        float yawLimit=grip*vertical;
        if(simd_length(delta)>grip||!p.staticGrip) {
            V force=p.acceleration-project(p.acceleration,n);
            p.staticGrip=simd_length(force)>grip;
            V trim=limited(force,grip);
            if(onWheels)trim-=project(trim,forward);
            friction-=trim;
            yawLimit=2*grip;
        }
        p.force(project(-p.radius*n/6.f,up),friction);
        // CE's angular vector reflects world Y with the rest of its basis.
        const V down=-up;
        const float target=steer?simd_dot(p.speed,forward)*steerScale*yaw:0;
        p.angular+=down*std::min(yawLimit,target-simd_dot(p.angular,down));
    }
    void angularDrag(Part& body) {
        const V forward=body.basis.columns[2];
        const float radius2=body.radius*body.radius;
        const V align=simd_cross(forward,body.speed);
        body.torque+=align*(simd_length(align)*(lateral-axial)*radius2*.025f);
        const V desired=simd_mul(body.basis,V{pitch,yaw,roll}*airframe.angularResponse)*.011f;
        const float speed=simd_dot(forward,body.speed);
        body.torque-=(body.angular-desired)*(speed*std::abs(speed)*radius2*lateral*.06f);
        body.torque-=body.angular*(radius2*lateral);
    }
    static float liftCoefficient(float angle) {
        const float magnitude=std::abs(angle);
        if(magnitude<.3f)return angle;
        if(magnitude>=.4f)return 0;
        return std::copysign(.3f-(magnitude-.3f)*3.f,angle);
    }
    void controller(const Input& input) {
        Part& body=parts[0];
        axial=airframe.flightDrag;
        power=gravity*airframe.driveFactor;
        const V right=body.basis.columns[0],down=-body.basis.columns[1],forward=body.basis.columns[2];
        const float speed=simd_length(body.speed), forwardSpeed=simd_dot(forward,body.speed);
        const float square=std::abs(forwardSpeed)*forwardSpeed;
        const V wingForce=down*(simd_dot(body.angular,down)*forwardSpeed*airframe.wingCouple);
        body.force(-right*body.radius,wingForce);
        body.force(right*body.radius,-wingForce);
        const float angle=speed>0?simd_dot(body.speed,down)/speed+.05f:0;
        body.acceleration-=down*(square*axial*airframe.lift/power*liftCoefficient(angle));
        body.acceleration-=right*(square*axial*yaw*airframe.rudderForce/power);
        steerScale=speed>0?std::min(.01f,.02f/(speed*speed)):.01f;

        remainingFuel-=std::abs(engine)*.0001f;
        if(remainingFuel<=.0001f){remainingFuel=0;engine=0;}
        const auto silent=[](unsigned){};
        ignition.sample({input.occupied,tick++,engine,soundSpeedContribution(),remainingFuel,input.damageFraction},
                        starterDelay,silent,silent);
        if((ignition.engineRunning()||input.autonomous)&&remainingFuel>0&&input.damageFraction<.8f) {
            if((command<1&&input.throttle>0)||(command>-.5f&&input.throttle<0))
                command+=input.throttle*.006868132f;
        }else if(input.occupied&&remainingFuel>0&&!ignition.engineRunning()) {
            // 44b1d2 sets the starter bit. 40d766 holds the lever at
            // quarter throttle until the delayed ignition callback runs.
            command=.25f;
        }else if(std::abs(command)<.005f) {
            command=0;
        }else if(std::abs(command)>.005f) {
            command-=std::copysign(airframe.shutdownStep,command);
        }
        engine=std::clamp(command,-1.f,1.f)+forwardSpeed*.015f;
        prop=std::fmod(prop+std::abs(engine)*40.f/float(frequency),6.283185307f);
        if(&airframe==&bomber)
            secondProp=std::fmod(secondProp+std::abs(engine)*44.f/float(frequency),6.283185307f);
        body.acceleration+=forward*(power*engine);
    }
public:
    FighterPhysics(const M& spawn,const std::array<std::vector<V>,2>& vertices,
                   const std::array<float,2>& radii,unsigned delay,bool twinEngine=false):
        airframe(twinEngine?bomber:scout),power(gravity*(twinEngine?.55f:.42f)),starterDelay(delay) {
        origin=spawn.columns[3].xyz;
        for(size_t i=0;i<parts.size();++i) {
            auto& p=parts[i];
            for(int j=0;j<3;++j)p.basis.columns[j]=spawn.columns[j].xyz;
            if(i)p.position=simd_mul(p.basis,airframe.anchors[i-1]);
            p.previousCenter=p.position;
            const size_t mesh=i?1:0;
            if(vertices[mesh].empty())throw std::runtime_error("Missing CE fighter contact mesh");
            p.radius=radii[mesh]/scale;
            for(const auto v:vertices[mesh]) {
                p.points.push_back(v/scale);
                p.radius=std::max(p.radius,simd_length(v)/scale);
            }
            p.radius*=1.01f;
            if(!(p.radius>0))throw std::runtime_error("Invalid CE fighter model radius");
        }
        publish();
    }
    void startCampaignFlight() {
        // 42a5fb seeds the fuselage alone. Its sprung wheels catch up on
        // the first constraint update. Speed is in source units per tick.
        command=engine=1;
        parts[0].speed=parts[0].basis.columns[2]*10.f;
    }
    Input campaignInput(const CampaignRoute& route,size_t& segment,const GroundQuery& ground) const {
        // 428d50 selects the path even for an aircraft guard. 4270f0
        // gives the guard zero throttle and couples rudder to bank at altitude.
        const auto position=root.columns[3].xyz;
        auto target=campaignPathTarget(route,segment,position);
        const auto surface=ground(position.x,position.z);
        if(surface&&target.y>surface->height)target.y=std::max(target.y,surface->height+10.f);
        const float clearance=surface?position.y-surface->height:INFINITY;
        const auto forward=root.columns[2].xyz,right=root.columns[0].xyz;
        const auto delta=position-target;
        Input axis;axis.autonomous=axis.occupied=true;
        if(simd_length_squared(delta)>0){
            const auto away=simd_normalize(delta);
            axis.pitch=std::clamp(simd_dot(away,root.columns[1].xyz),-1.f,1.f);
            float side=simd_dot(away,right);
            const bool clockwise=forward.z*away.x-forward.x*away.z>=0;
            if(clockwise?side<=0:side>=0)side=side==0?1.f:-side;
            axis.yaw=side*(clearance>=20.f?.8f:1.f);
            axis.roll=std::clamp(side*(clearance>=20.f?1.f:.1f)-
                .6f*(right.y+simd_dot(parts[0].angular,forward)),-1.f,1.f);
        }
        if(route.mode=='g')return axis;
        axis.throttle=1.f;
        const auto& next=route.points[(segment+1)%route.points.size()];
        if(position.y+parts[0].radius*scale>next.y){
            if(clearance>=20.f&&engine>.8f)axis.throttle=-.5f;
            if(clearance>=5.f&&clearance<20.f&&route.points[segment].y>next.y)axis.throttle=-1.f;
            if(clearance<5.f&&simd_length(parts[0].speed)>2.5f-std::abs(axis.yaw)&&engine>.1f)axis.throttle=-1.f;
        }
        return axis;
    }
    void step(const Input& input,const GroundQuery& ground,const GroundRay& ray={}) {
        if(!activatePlacedAircraft(input.occupied))return;
        auto& body=parts[0];
        pitch=input.occupied?input.pitch:0;
        roll=input.damageFraction>=.8f?airframe.damagedRoll:(input.occupied?input.roll:0.f);
        yaw=input.occupied?input.yaw:0;
        bool onWheels=false;
        for(size_t i=1;i<parts.size();++i)if(parts[i].contacts) {
            onWheels=true;
            body.normal+=parts[i].normal;
            ++body.contacts;
        }
        for(size_t i=0;i<parts.size();++i) {
            auto& p=parts[i];
            p.acceleration.y-=gravity;
            drag(p,i?lateral:axial,lateral);
            if(i==0)angularDrag(p);
            contactGrip(p,i!=0||onWheels,i==0&&onWheels);
            integrateBody(p,0.f);
        }
        controller(input);
        for(size_t i=0;i<airframe.anchors.size();++i) {
            parts[i+1].basis=body.basis;
            applyBumperSpring(body,parts[i+1],airframe.anchors[i],i==0?.04f:.15f,1.f);
        }
        for(auto& p:parts)gather(p,ground,ray,&p==&parts.front());
        publish();
    }
    const M& rootPose() const {return root;}
    const std::array<M,2>& wheelPoses() const {return wheels;}
    V velocity() const {return parts[0].speed*float(scale*frequency);}
    void applyWorldCorrection(V translation,V velocityDelta) {
        origin+=translation;
        for(auto& p:parts)p.speed+=velocityDelta/float(scale*frequency);
        publish();
    }
    float propAngle() const {return prop;}
    float secondPropAngle() const {return secondProp;}
    float rudderAngle() const {return yaw*.5494506f;}
    float leftAileronAngle() const {return roll*.5494506f;}
    float rightAileronAngle() const {return -roll*.5494506f;}
    V projectileAngularInput() const {return V{pitch,yaw,roll}*airframe.angularResponse;}
    float elevatorAngle() const {return -pitch*.5494506f;}
    float engineDrive() const {return engine;}
    float soundSpeedContribution() const {return std::min(1.f,simd_length(parts[0].speed)/power*axial);}
    float& fuelLevel(){return remainingFuel;}
    float fuel() const {return remainingFuel;}
};
}
