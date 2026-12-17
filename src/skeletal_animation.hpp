// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scene.hpp"
#include "vehicle_tracks.hpp"
#include <array>
namespace bf {
// Original SKE/BAF/SKN animation components. Object-specific IK, visibility,
// bone bindings and state-machine update order belong to the caller.
struct SkeletonBone {
    std::string name;
    int parent=-1;
    M4 local=matrix_identity_float4x4;
    unsigned depth=0;
    // Skeleton::Bone +88 and +dc. Modifiers follow absolute composition;
    // disabled descendants copy their selected subtree root's absolute pose.
    std::optional<M4> postAbsolute;
    int disabledRoot=-1;
};
struct SkeletalPose {
    std::vector<SkeletonBone> bones;
    std::vector<M4> world;
    int disabledTree=-1;
    struct IkTarget {V3 position;M4 orientation;};
    // Skeleton::applyIk retains one handle per end bone until clearAllIk.
    // A visual callback updates it; transform consumes it without clearing.
    std::map<size_t,IkTarget> ikTargets;
    int find(const std::string&) const;
    void transform(std::optional<M4> root={},int maxDepth=-1);
    void removePostAbsoluteTransforms();
    void disableBoneTree(const std::string& bone);
    void resetDisabledBoneTree();
    void applyIk(size_t bone,V3 position,const M4& orientation);
    void clearAllIk();
    // Original numeric bone-2/bone-1 chain, called within transform after
    // disabled/depth gates and before end-bone composition.
    void applyIkTwoBoneSolver(size_t bone,V3 target);
};
SkeletalPose decodeSkeleton(const Bytes&);
M4 skeletonQuaternionMatrix(simd::float4 quaternion);
simd::float4 skeletonMatrixQuaternion(const M4&);
simd::float4 skeletonSlerp(simd::float4 a,simd::float4 b,float fraction);
struct BoneAnimationChannel {
    std::string bone;
    std::array<std::vector<uint16_t>,7> values;
};
struct BoneAnimation {
    unsigned frameCount=0,precisionBits=0;
    std::vector<BoneAnimationChannel> channels;
    float value(size_t bone,unsigned frame,unsigned channel) const;
    // maxDepth bit 0x10000 is the original no-interpolation flag. Missing
    // named bones are skipped. This does not run Skeleton's IK solvers.
    void apply(SkeletalPose&,float phase,float weight,bool loop,int maxDepth=-1) const;
};
BoneAnimation decodeBoneAnimation(const Bytes&);
class SkinnedMesh {
    TrackSkin skin;
    std::vector<std::vector<int>> matches;
    std::vector<M4> lastWorld_;
    bool lastFirstInfluenceOnly_=false;
    uint64_t revision_=0;
    struct Bent {V3 position;uint32_t pass=0;};
    std::vector<Bent> bent_;uint32_t pass_=0; // this pose's skin vertices
public:
    Mesh mesh;
    size_t matchedVertices=0,unmatchedVertices=0;
    uint64_t revision()const{return revision_;}
    SkinnedMesh()=default;
    SkinnedMesh(const Mesh&,TrackSkin,const SkeletalPose&);
    // Original Skin::getBlendedVertices software positions. Normals retain
    // the source values; the separate animated shader normal path is not
    // claimed by this component.
    void update(const SkeletalPose&,bool firstInfluenceOnly=false);
};
}
