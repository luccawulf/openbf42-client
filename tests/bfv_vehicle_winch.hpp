// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../src/vehicle_winch.hpp"
static void bfvVehicleWinchTests(const std::function<void(const char*,const std::function<void()>&)>& test){
    using namespace bf;
    test("BFV pays links out from the drum and retracts past the preceding threshold",[]{
        VehicleWinch winch;winch.maximum=1.5f;
        const V3 zero={0,0,0},anchor={2,4,6},velocity={1,0,0};
        auto reel=[&](float amount,bool extend){winch.reel(anchor,velocity,zero,1,amount,.5f,3,extend);};
        reel(.5f,true);check(winch.wire.empty());
        reel(.0625f,true);check(winch.wire.size()==1&&winch.wire.front().linear.position.y==3.75f);
        winch.wire.front().linear.velocity.x=3;
        reel(.5f,true);
        check(winch.wire.size()==2&&winch.wire.front().linear.velocity.x==3&&winch.wire.back().linear.velocity.x==1);
        reel(.5f,true);check(winch.wire.size()==3&&winch.length==1.5f);
        reel(.5f,false);check(winch.wire.size()==3);
        reel(.0625f,false);check(winch.wire.size()==2);
        reel(.5f,false);reel(.5f,false);check(winch.wire.empty()&&winch.length==0);
    });
    const VehicleWinchLink link{"",{1,1,1},.5f,.41f,.29f};
    const GeometryBounds bounds{{-.04f,-.25f,-.04f},{.04f,.25f,.04f}};
    const auto ground=[](V3){return -100.f;};
    test("BFV overload releases strictly above maxTension and skips cargo forces", [&]{
        auto run=[&](float threshold,bool breaks){
            VehicleWinch winch;winch.maximum=.5f;winch.wire.emplace_back().linear.position={0,-.5f,0};
            VehicleRootPhysics helicopter,tank;M4 root=matrix_identity_float4x4;root.columns[3].y=-2.5f;
            WinchLoad load{tank,root,{0,-1.5f,0},1,3,3,2000};
            winch.updateCable({0,0,0},helicopter,7000,link,bounds,700,threshold,0,.125f,&load,{},ground);
            check(winch.overloaded==breaks);
            check(breaks?simd_length_squared(tank.linear.acceleration)==0:tank.linear.acceleration.y>0);
        };
        run(32,false);run(31.99f,true);
    });
    test("BFV hauling uses effective towing mass, mount torque and separate hull sling points",[&]{
        auto run=[&](float maximum,float width,float length){
            VehicleWinch winch;winch.maximum=maximum;winch.wire.emplace_back().linear.position={1,-.6f,0};
            VehicleRootPhysics helicopter,tank;M4 root=matrix_identity_float4x4;root.columns[3]={1.2f,-2.2f,.1f,1};
            WinchLoad load{tank,root,{1.3f,-1.2f,.05f},1,width,length,2000};
            winch.updateCable({1,0,0},helicopter,7000,link,bounds,700,1100,0,.1f,&load,{},ground);
            check(!winch.overloaded);
            if(maximum==2){
                check(simd_length_squared(helicopter.linear.acceleration)==0);
                check(simd_length_squared(tank.linear.acceleration)==0);
            }else{
                const float expected=-10.f*.29f*2000.f/7000.f;
                check(std::abs(helicopter.linear.acceleration.y-expected)<.00001f);
                check(std::abs(helicopter.angular.acceleration.z-expected)<.00001f);
                check(tank.linear.acceleration.y>0&&simd_length(tank.angular.acceleration)>.1f);
            }
            return tank.angular.acceleration;
        };
        run(2,3,3);
        const auto wide=run(.5f,3,3),narrow=run(.5f,1,.75f);
        check(simd_distance(wide,narrow)>.1f);
    });
}
