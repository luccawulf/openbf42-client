// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <simd/simd.h>
#include <cmath>
#include <optional>
namespace bf {
// A pose whose position is kept in double precision, for drawing only (the game's own maths stay as
// the original's floats). A float position moves in 2 mm steps past 16 km from the map's corner, and
// taking one such position from another in float loses more: on the largest maps the hands, weapon
// and cockpit shook in the original game. Built from the game's float poses and their small offsets,
// these poses are taken relative to the camera without ever rounding to a map-sized float.
struct PrecisePose {
    simd::float3x3 axes=matrix_identity_float3x3; // the pose's axes, in its parent's frame
    double x=0,y=0,z=0;
    PrecisePose()=default;
    PrecisePose(const simd::float4x4& m) // a float pose, exactly as it is
        :axes(simd::float3x3{m.columns[0].xyz,m.columns[1].xyz,m.columns[2].xyz}),x(m.columns[3].x),y(m.columns[3].y),z(m.columns[3].z){}
    // Back to float. Only small poses (relative to the camera, or to a nearby frame) survive this intact.
    simd::float4x4 matrix() const {
        const auto& a=axes.columns;
        return simd::float4x4{simd::float4{a[0].x,a[0].y,a[0].z,0},simd::float4{a[1].x,a[1].y,a[1].z,0},
            simd::float4{a[2].x,a[2].y,a[2].z,0},simd::float4{float(x),float(y),float(z),1}};
    }
    // This pose placed in the parent's frame: the original's mult(this,parent), parent*this in column notation.
    PrecisePose on(const PrecisePose& parent) const {
        PrecisePose placed;placed.axes=simd_mul(parent.axes,axes);
        parent.turn(x,y,z,placed.x,placed.y,placed.z);
        placed.x+=parent.x;placed.y+=parent.y;placed.z+=parent.z;
        return placed;
    }
    // The rigid inverse (the axes transposed), as originalRigidInverse takes it.
    PrecisePose inverse() const {
        PrecisePose undone;undone.axes=simd_transpose(axes);
        undone.turn(-x,-y,-z,undone.x,undone.y,undone.z);
        return undone;
    }
    // This pose in frame's terms, mult(this,inverse(frame)): the positions are differenced in double first.
    simd::float4x4 relativeTo(const PrecisePose& frame) const {
        PrecisePose seen;const auto back=simd_transpose(frame.axes);seen.axes=simd_mul(back,axes);
        PrecisePose turner;turner.axes=back;turner.turn(x-frame.x,y-frame.y,z-frame.z,seen.x,seen.y,seen.z);
        return seen.matrix();
    }
    // Whether a rigid float pose is this one, give or take its rounding: within `distance` metres and
    // with every axis within `turn` (about the sine of the angle) of this pose's.
    bool agrees(const simd::float4x4& other,float distance=.02f,float turn=1e-3f) const {
        const auto off=relativeTo(PrecisePose(other));
        if(!(off.columns[3].x*off.columns[3].x+off.columns[3].y*off.columns[3].y+off.columns[3].z*off.columns[3].z<=distance*distance))return false;
        for(int c=0;c<3;++c)for(int r=0;r<3;++r)if(!(std::fabs(off.columns[c][r]-(c==r?1.f:0.f))<=turn))return false;
        return true;
    }
private:
    void turn(double vx,double vy,double vz,double& ox,double& oy,double& oz) const {
        const auto& a=axes.columns;
        ox=double(a[0].x)*vx+double(a[1].x)*vy+double(a[2].x)*vz;
        oy=double(a[0].y)*vx+double(a[1].y)*vy+double(a[2].y)*vz;
        oz=double(a[0].z)*vx+double(a[1].z)*vy+double(a[2].z)*vz;
    }
};
// The node's pose in an ancestor's frame, from the relative poses between them only: small numbers,
// the same wherever the ancestor stands on the map. Empty when the node isn't below the ancestor.
template<class Node> std::optional<simd::float4x4> poseInAncestor(Node& node,const Node& ancestor){
    simd::float4x4 pose=matrix_identity_float4x4;
    for(Node* at=&node;at!=&ancestor;at=at->parent){
        if(!at)return std::nullopt;
        pose=at->relativeTransform()*pose;
    }
    return pose;
}
}
