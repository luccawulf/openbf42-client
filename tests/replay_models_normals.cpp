// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's model keys and the normals made again for a posed (CPU-skinned) soldier.
#include "../ios/replay_models.h"
#include <cmath>
#include <cstdio>

static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-4){return std::fabs(a-b)<e;}
static bool normalIs(const std::vector<float>& n,size_t v,double x,double y,double z){
    return near(n[v*3],x)&&near(n[v*3+1],y)&&near(n[v*3+2],z);
}

using namespace bf::replay;

int main(){
    { // keys
        auto v=parseModelKey("vehicle:sherman");
        check(v.kind==ModelKey::Kind::Vehicle&&v.name=="sherman"&&v.kit.empty(),"vehicle key");
        auto s=parseModelKey("soldier:BritishSoldier:GB_Assault");
        check(s.kind==ModelKey::Kind::Soldier&&s.name=="britishsoldier"&&s.kit=="gb_assault","soldier key, lower-cased");
        auto bare=parseModelKey("soldier:germansoldier:");
        check(bare.kind==ModelKey::Kind::Soldier&&bare.name=="germansoldier"&&bare.kit.empty(),"soldier with an empty kit");
        auto noKit=parseModelKey("soldier:germansoldier");
        check(noKit.kind==ModelKey::Kind::Soldier&&noKit.name=="germansoldier"&&noKit.kit.empty(),"soldier without a kit part");
        check(parseModelKey("flag:x").kind==ModelKey::Kind::Unknown,"other keys are unknown");
    }
    // A flat square on the ground (y 0): two triangles whose right-hand-rule normal is +y.
    const std::vector<float> square={0,0,0, 0,0,1, 1,0,1, 1,0,0};
    const std::vector<uint32_t> squareTriangles={0,1,2, 0,2,3};
    const std::vector<float> up={0,1,0, 0,1,0, 0,1,0, 0,1,0};
    { // up_by_the_right_hand_rule
        const auto n=posedNormals(square,up,squareTriangles);
        check(n.size()==12&&normalIs(n,0,0,1,0)&&normalIs(n,2,0,1,0),"flat square points up");
        const auto flipped=posedNormals(square,up,squareTriangles,true);
        check(normalIs(flipped,1,0,-1,0),"flip turns it down");
    }
    { // facing_follows_the_original_normals
        check(trianglesFollowNormals(square,up,squareTriangles),"triangles agree with upward normals");
        const std::vector<float> down={0,-1,0, 0,-1,0, 0,-1,0, 0,-1,0};
        check(!trianglesFollowNormals(square,down,squareTriangles),"triangles disagree with downward normals");
        check(trianglesFollowNormals(square,{},squareTriangles),"no normals: take the triangles as they are");
    }
    { // moved_positions_new_normals
        // The same square stood up on its edge (posed): the normals follow the pose, not the originals.
        const std::vector<float> standing={0,0,0, 0,1,0, 1,1,0, 1,0,0};
        const auto n=posedNormals(standing,up,squareTriangles);
        check(normalIs(n,0,0,0,-1)&&normalIs(n,3,0,0,-1),"posed normal faces the posed way");
    }
    { // big_triangles_count_most
        // Vertex 0 is shared by a big triangle facing +y and a small one facing +x.
        const std::vector<float> p={0,0,0, 0,0,10, 10,0,0, 0,0.1f,0, 0,0,0.1f};
        const std::vector<uint32_t> t={0,1,2, 0,3,4};
        const auto n=posedNormals(p,{},t);
        check(n[1]>0.99&&n[0]>0&&n[0]<0.01,"area weighting leans to the big face");
    }
    { // seam_shared_hard_edge_kept
        // Two triangles meeting at a fold, each with its own copies of the shared corner (as a mesh
        // split for its texture coordinates or for a hard edge).
        const std::vector<float> p={0,0,0, 0,0,1, 1,0,0,   0,0,0, 0,1,0, 0,0,1};
        const std::vector<uint32_t> t={0,1,2, 3,4,5};
        const std::vector<float> smooth={0,1,0, 0,1,0, 0,1,0, 0,1,0, 0,1,0, 0,1,0};
        const auto shared=posedNormals(p,smooth,t);
        const double s=1/std::sqrt(2.0);
        check(normalIs(shared,0,s,s,0)&&normalIs(shared,3,s,s,0),"a seam on one smooth surface shares its normal");
        check(normalIs(shared,2,0,1,0),"a vertex alone at its place keeps its own");
        const std::vector<float> hard={0,1,0, 0,1,0, 0,1,0, 1,0,0, 1,0,0, 1,0,0};
        const auto kept=posedNormals(p,hard,t);
        check(normalIs(kept,0,0,1,0)&&normalIs(kept,3,1,0,0),"a hard edge keeps both sides apart");
    }
    { // nothing_to_go_on
        const std::vector<float> p={0,0,0, 1,0,0, 2,0,0}; // a line: no area
        const std::vector<float> n0={0,0,2, 0,0,1, 0,0,1};
        const auto n=posedNormals(p,n0,{0,1,2});
        check(normalIs(n,0,0,0,1),"degenerate: the original normal, unit length");
        const auto bare=posedNormals(p,{},{0,1,2});
        check(normalIs(bare,1,0,1,0),"degenerate without originals points up");
        const auto skipped=posedNormals(square,up,{0,1,9});
        check(normalIs(skipped,0,0,1,0)&&skipped.size()==12,"an out-of-range triangle is skipped");
    }
    { // signed_zero_is_one_place
        const std::vector<float> p={0,0,0, 0,0,1, 1,0,0,   -0.0f,0,0, 0,1,0, 0,0,1};
        const std::vector<float> smooth={0,1,0, 0,1,0, 0,1,0, 0,1,0, 0,1,0, 0,1,0};
        const auto n=posedNormals(p,smooth,{0,1,2, 3,4,5});
        check(near(n[0],n[9])&&near(n[1],n[10]),"-0 and +0 share a place");
    }
    if(failures==0)std::printf("replay_models_normals: all passed\n");
    return failures?1:0;
}
