// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_winch.hpp"
#include <algorithm>
#include <cmath>
namespace bf {
namespace {
// BFV 0x6fd4b0, 0x6fd550. A link constrains the distance between centres.
// Relative velocity retains both lateral components so the load can swing.
V3 wireAcceleration(V3 from,V3 to,float rest,V3 relativeVelocity,float dt){
    V3 offset=to-from;
    const float distance=simd_length(offset);
    if(distance>0)offset-=offset*(rest/distance);
    return offset/(dt*dt)-relativeVelocity/dt;
}
}
void VehicleWinch::reel(V3 anchor,V3 velocity,V3 acceleration,float speed,float dt,float step,unsigned limit,bool extend){
    const size_t old=wire.size();
    if((extend&&old==limit)||(!extend&&!old)){length=extend?maximum:0;return;}
    length=extend?length+speed*dt:std::max(0.f,length-speed*dt);
    if(old){
        auto& top=wire.back();
        top.linear.position=anchor-top.basis.columns[1]*(step*.5f+length-float(old)*step);
    }
    if(extend&&length>float(old+1)*step){
        auto& link=wire.emplace_back();
        link.linear.position=anchor-V3{0,step*.5f,0};
        link.linear.velocity=velocity;link.linear.acceleration=acceleration;
        if(wire.size()==limit)length=maximum;
    }else if(!extend&&(length<=0||length<float(old-1)*step)){
        wire.pop_back();
        if(wire.empty())length=0;
    }
}
V3 VehicleWinch::tip(float step)const{
    const auto& bottom=wire.front();
    return bottom.linear.position-bottom.basis.columns[1]*(step*.5f);
}
void VehicleWinch::updateCable(V3 anchor,VehicleRootPhysics& carrier,float carrierMass,const VehicleWinchLink& link,
                               GeometryBounds bounds,float angularStiffness,float maxTension,float gravity,float dt,
                               WinchLoad* load,std::optional<V3> candidateHook,const std::function<float(V3)>& floor){
    joints.clear();
    if(wire.empty())return;
    const bool taut=load&&simd_distance(anchor,load->hook)>=maximum;
    for(size_t i=wire.size();i-->0;){
        auto& lower=wire[i];
        V3 upperPosition=anchor;
        if(i+1==wire.size()){
            const auto pull=wireAcceleration(anchor,lower.linear.position,link.length,carrier.linear.velocity-lower.linear.velocity,dt);
            if(taut){
                carrier.angular.addAcceleration(carrier.linear,anchor-carrier.linear.position,pull*(link.damping*load->towingMass/carrierMass));
                lower.linear.acceleration-=pull*link.stiffness;
            }else lower.linear.acceleration-=pull*(link.damping+link.stiffness);
        }else{
            auto& upper=wire[i+1].linear;
            // The upper link already received its parent reaction this frame (0x6fd5d0, 0x6fd640).
            upperPosition=upper.position+upper.acceleration*(dt*dt);
            const auto pull=wireAcceleration(upperPosition,lower.linear.position,link.length,
                                              upper.velocity+upper.acceleration*dt-lower.linear.velocity,dt);
            upper.acceleration+=pull*link.damping;
            lower.linear.acceleration-=pull*link.stiffness;
        }
        // 0x6fd6b0 resets link angular velocity, then applies equal and opposite
        // accelerations at its two ends, using the Winch template's stiffness.
        lower.angular.velocity=V3{0,0,0};
        const auto endArm=lower.basis.columns[1]*(link.length*.5f);
        const auto align=(upperPosition-lower.linear.position)*angularStiffness;
        lower.angular.acceleration+=2.f*simd_cross(endArm,align);
    }
    auto& bottom=wire.front().linear;
    if(candidateHook&&!load)
        bottom.acceleration+=((*candidateHook-tip(link.length))/(dt*dt)-bottom.velocity/dt)*.2f;
    if(load){
        const V3 position=bottom.position+bottom.acceleration*(dt*dt);
        const V3 velocity=bottom.velocity+bottom.acceleration*dt;
        const V3 pull=wireAcceleration(position,load->hook,link.length,velocity-load->body.linear.velocity,dt);
        // 0x6fddcd..0x6fde05 sets Hook's release flag before applying any load force.
        overloaded=simd_length(pull)>maxTension;
        if(!overloaded){
            bottom.acceleration+=pull*link.damping;
            if(taut){
                auto& body=load->body;
                const auto root=load->root.columns[3].xyz;
                body.angular.addAcceleration(body.linear,bottom.position-root,pull*(-.5f*link.stiffness));
                V3 separation=load->hook-position;
                if(simd_length_squared(separation)>0)separation-=simd_normalize(separation)*link.length;
                const float height=std::max(.1f,load->height);
                const V3 arms[]={load->root.columns[0].xyz*(.5f*load->width),load->root.columns[0].xyz*(-.5f*load->width),
                                 load->root.columns[2].xyz*(.5f*load->length),load->root.columns[2].xyz*(-.5f*load->length)};
                for(auto arm:arms){
                    const auto rest=std::sqrt(simd_length_squared(arm)+height*height);
                    // 0x6fe1cc..0x6fe368 reuses the separation vector after
                    // each corresponding sling correction, in X+, X-, Z+, Z- order.
                    const auto eye=position+separation*(.5f*link.length);
                    separation=root+arm-eye;
                    const auto distance=simd_length(separation);
                    const auto stretch=std::clamp(distance/rest-1.f,0.f,1.f);
                    if(stretch<=0)continue;
                    separation=simd_normalize(separation)*stretch;
                    const auto pointVelocity=rootTangentSpeed(root+arm,root,body.linear.velocity,body.angular.velocity);
                    const auto correction=separation/(dt*dt)-(velocity-pointVelocity)/dt;
                    body.angular.addAcceleration(body.linear,arm,correction*(-.5f*link.stiffness*rest/(4.f*height)));
                }
            }
        }
    }
    joints.push_back(anchor);
    for(size_t i=wire.size();i-->0;){
        auto& item=wire[i];
        item.linear.updatePosition(dt);
        item.basis=item.angular.integrate(item.linear,item.basis,bounds,{1,1,1},dt);
        item.linear.queueGravity(gravity,1);
        const auto ground=floor(item.linear.position);
        if(item.linear.position.y<ground){
            item.linear.position.y=ground;
            item.linear.velocity.y=std::max(0.f,item.linear.velocity.y);
        }
        joints.push_back(item.linear.position-item.basis.columns[1]*(link.length*.5f));
    }
}
std::vector<M4> VehicleWinch::linkPoses(V3)const{
    std::vector<M4> result;result.reserve(wire.size());
    for(const auto& link:wire)result.push_back({simd_make_float4(link.basis.columns[0],0),simd_make_float4(link.basis.columns[1],0),
                                                simd_make_float4(link.basis.columns[2],0),simd_make_float4(link.linear.position,1)});
    return result;
}
}
