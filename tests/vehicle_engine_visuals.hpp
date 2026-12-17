// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../src/vehicle_engine_visuals.hpp"
#include "vehicle_seat.hpp"
#include "soldier_look.hpp"
#include <cstring>
static void vehicleEngineVisualTests(const std::function<void(const char*,const std::function<void()>&)>& test) {
    using namespace bf;
    auto definition=[] {
        VehicleEngineRender d;d.engineNode=2;d.lodNode=3;d.comparisons={.25f};
        VehicleNode a,b;a.relative.columns[3].xyz={1,2,3};b.relative.columns[3].xyz={4,5,6};d.levels={{a},{b}};return d;
    };
    auto same=[](M4 a,M4 b){return std::memcmp(&a,&b,sizeof(a))==0;};
    test("Propeller uses the squared authored comparison and distinct speed threshold",[=]{
        // CompareLodSelector::init squares what addLodComparison declares (BF1942 Linux 0x8212d2c,
        // Vietnam 0x82c0632); the revs it is asked about are not squared.
        auto d=definition();d.comparisons={.07f};const float threshold=.07f*.07f;
        VehicleEngineVisual s(d);s.update(threshold);check(s.selected==0);
        s.update(std::nextafter(threshold,1.f));check(s.selected==1);
        s.update(-threshold);check(s.selected==0);
        // A hovering Huey's tail rotor settles at .572 of its revs under an authored .6: a blurred disc.
        d.comparisons={.6f};VehicleEngineVisual tail(d);tail.update(.572f);check(tail.selected==1,"The Huey's tail rotor kept its still blades");
        tail.update(.35f);check(tail.selected==0);
        check(VehicleEngineVisual::increment(.08f)==.08f*400.f,"Float .08 lies below original double threshold");
        float next=std::nextafter(.08f,1.f);check(VehicleEngineVisual::increment(next)==next*20.f);
        check(VehicleEngineVisual::increment(-next)==-next*20.f);
    });
    test("Propeller retained levels keep separate matrix history",[=]{
        VehicleEngineVisual s(definition());auto untouched=s.relative[1];s.update(.05f);auto low=s.relative[0];
        check(same(s.relative[1],untouched)&&!same(low,definition().levels[0][0].relative));
        s.update(.5f);auto high=s.relative[1];check(same(s.relative[0],low)&&!same(high,untouched));
        s.update(0);check(s.selected==0&&same(s.relative[0],low)&&same(s.relative[1],high)&&s.updates==3);
        check(s.relative[0].columns[3].x==1&&s.relative[1].columns[3].z==6,"Roll moved authored child position");
    });
    test("Propeller roll keeps original direction and does not scale by render time",[=]{
        VehicleEngineVisual s(definition());s.update(.05f);
        check(s.relative[0].columns[0].y>0&&s.relative[0].columns[1].x<0);
        auto expected=originalRotateAboutAxis(matrix_identity_float3x3,V3{0,0,1},20.f);
        check(simd::length(s.relative[0].columns[0].xyz-expected.columns[0])==0);
        s.update(-.05f);check(simd::length(s.relative[0].columns[0].xyz-V3{1,0,0})<1e-6f);
    });
    test("Engine visuals dispatch per component with independent instances",[=]{
        VehicleModel model;model.engineRender={definition(),definition()};model.engineRender[1].engineNode=7;
        VehicleEngineVisuals a(model),b(model);a.update(2,.5f);
        check(a.engines[0].updates==1&&a.engines[1].updates==0&&b.engines[0].updates==0);
        a.update(99,.5f);check(a.engines[0].updates==1);a.update(7,-.5f);check(a.engines[1].selected==1);
    });
    test("Engine effect transforms follow the retained selected level and authored parent chain",[=]{
        auto d=definition();VehicleNode effect;effect.type="effectbundle";effect.parent=0;effect.relative.columns[3].xyz={0,0,2};
        d.levels[1].push_back(effect);VehicleEngineVisual state(d);state.update(.5f);
        M4 root=matrix_identity_float4x4;root.columns[3].xyz={10,20,30};
        auto poses=vehicleEngineLevelWorld(d,state,1,root);
        check(poses.size()==2&&same(poses[0],originalMatrixMultiply(state.relative[1],root)));
        check(same(poses[1],originalMatrixMultiply(effect.relative,poses[0])));
        state.update(.02f);check(same(vehicleEngineLevelWorld(d,state,1,root)[1],poses[1]),"Inactive level changed rotation phase");
    });
    auto camera=[](bool offset) {
        VehicleNode n;n.relative=placementTransform(V3{.028f,1.202f,.04f},V3{20,5,0});
        n.properties={{"setminrotation","-70/-40/0"},{"setmaxrotation","70/5/0"},{"setmaxspeed","90/90/0"},
            {"setacceleration","5000/-5000/0"},{"setinputtoyaw","c_PIMouseLookX"},{"setinputtopitch","c_PIMouseLookY"},{"togglemouselook","1"}};
        if(offset)n.properties["outsidehudoffset"]="0/-0.4/4.45";return VehicleSeatCamera(n);
    };
    test("F9 preserves view rotation and applies authored local camera offset",[=]{
        auto c=camera(true);c.update(.2f,-.3f,true);auto before=c.relative();c.toggleOutsideHud();auto after=c.applyViewOffset(c.relative());
        check(c.usesOutsideHud());
        for(unsigned i=0;i<3;++i)check(simd::length(after.columns[i].xyz-before.columns[i].xyz)==0);
        auto expected=originalTransformPoint(before,V3{0,-.4f,4.45f});check(simd::length(after.columns[3].xyz-expected)==0);
        c.toggleOutsideHud();check(same(before,c.applyViewOffset(c.relative())));c.toggleOutsideHud();c.resetView();check(!c.usesOutsideHud()&&same(before,c.applyViewOffset(c.relative())));
    });
    test("F9 absent offset has no displacement or free-look side effects",[=]{
        auto c=camera(false);auto before=c.relative();c.toggleOutsideHud();check(same(before,c.applyViewOffset(c.relative())));
        c.update(.2f,0,true);auto looking=c.relative();c.resetView();check(same(looking,c.applyViewOffset(c.relative())));
    });
}
