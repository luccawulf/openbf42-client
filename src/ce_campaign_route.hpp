// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace bf::ce {
struct CampaignRoute {
    std::vector<simd::float3> points;
    char mode='g';
    float segmentSeconds=0;
};
using CampaignRoutes=std::map<std::string,std::vector<CampaignRoute>>;

inline const CampaignRoute* campaignRouteAt(const CampaignRoutes& routes,const std::string& name,simd::float3 position){
    const auto entry=routes.find(name);
    if(entry==routes.end())return nullptr;
    for(const auto& route:entry->second){
        // A route belongs to the original instance even when multiple AI
        // objects use the same template or even the same CE instance name.
        if(!route.points.empty()&&simd_distance_squared(route.points.front().xz,position.xz)<.01f)return &route;
    }
    return nullptr;
}

inline simd::float3 campaignPathTarget(const CampaignRoute& route,size_t& segment,simd::float3 position){
    const auto& points=route.points;
    auto progress=[&]{
        // 426a10: horizontal projection onto the current route segment.
        const auto line=points[(segment+1)%points.size()].xz-points[segment].xz;
        const float lengthSquared=simd_length_squared(line);
        return lengthSquared>0?simd_dot(position.xz-points[segment].xz,line)/lengthSquared:0.f;
    };
    float t=progress();
    if(t>1){
        segment=(segment+1)%points.size();
        t=progress();
    }
    const auto next=(segment+1)%points.size();
    return points[next]+(points[(next+1)%points.size()]-points[next])*(.25f*std::max(0.f,t));
}

inline simd::float3 campaignTarget(const CampaignRoute& route,size_t& segment,simd::float3 position){
    if(route.mode!='g')return campaignPathTarget(route,segment,position);
    // 4268a0. A guard without a target holds the original horizontal facing.
    const auto delta=route.points[1].xz-route.points[0].xz;
    const auto magnitude=simd_length(delta);
    if(magnitude>0)position.xz+=delta*(.1f/magnitude);
    return position;
}

struct VehicleCourseInput {float throttle=0,yaw=0;};
// The tank, car/truck and ship branches at 428ec2, 428f4a and 428f9b
// all dispatch the same throttle and steering calculation at 427690.
inline VehicleCourseInput campaignVehicleCourse(const CampaignRoute& route,size_t& segment,
                                         const simd::float4x4& hull,simd::float3 speed){
    const auto position=hull.columns[3].xyz;
    const auto target=campaignTarget(route,segment,position);
    simd::float3 away=position-target;
    away.y=0; // 427690 projects the target onto the hull's altitude.
    const float magnitude=simd_length(away);
    VehicleCourseInput axis;
    if(magnitude>0){
        away/=magnitude;
        const auto forward=hull.columns[2].xyz;
        // The CE side axis is right. 425350 supplies the signed heading
        // for 426f20's tie break. OpenBF42's driver yaw is positive right.
        float side=simd_dot(away,hull.columns[0].xyz);
        const bool clockwise=(forward.z*away.x-forward.x*away.z)>=0;
        if(clockwise?side<=0:side>=0)side=side==0?1.f:-side;
        axis.yaw=-std::clamp(side,-1.f,1.f);
    }
    if(route.mode!='g'){
        const auto line=route.points[(segment+1)%route.points.size()]-route.points[segment];
        const float length=simd_length(line);
        if(length>0&&route.segmentSeconds>0&&simd_dot(speed,line/length)<length/route.segmentSeconds)axis.throttle=.1f;
    }
    return axis;
}
}
