// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../src/environment.hpp"
#include "../src/aircraft_surface_wash.hpp"
template<class Test> void waterExtentTests(Test&& test) {
    using namespace bf;
    test("Authored water directions use original console extraction and normalization",[]{
        const auto water=WaterAppearance::load(
            "water.texLayer1 a\nwater.texLayer2 b\nwater.normalMap n\n"
            "water.specularColor 1\nwater.lightDirection 0/1/0\n"
            "water.scrollDirection1 1/-1`\nwater.scrollDirection2 0/0\nwater.scrollDirectionNormalMap 0/1\n"
            "water.tileLayer1 1\nwater.tileLayer2 1\nwater.tileNormalMap 1\n"
            "water.scrollLayer1 1\nwater.scrollLayer2 1\nwater.scrollNormalMap 1\n"
            "water.specularStreakFactor 1\nwater.specularEnable 1\n");
        check(water.direction1.x==1.f/std::sqrt(2.f)&&water.direction1.y==-water.direction1.x);
        check(simd::all(water.direction2==simd::float2{0,0}));
        check(simd::all(water.normalDirection==simd::float2{0,1}));
    });
    test("Authored zero alpha depth has distinct shoreline and underwater values",[]{
        WaterAppearance w{};w.deep=w.shallow={1,1,1};w.alphaDepth=0;w.colorDepth=5;w.shallowAlpha=.5f;
        check(w.vertexColor(10,10).w==0&&w.vertexColor(10,9.99f).w==1);
        check(w.vertexColor(10,10.01f).w==127.f/255.f);
        w.shallowAlpha=3.95f;
        check(w.vertexColor(10,10.01f).w==239.f/255.f&&w.vertexColor(10,9.99f).w==1);
        w.shallowAlpha=-.5f;
        check(w.vertexColor(10,10.01f).w==129.f/255.f);
    });
    test("Original view-distance setter determines Wake fog range and byte color",[]{
        auto fog=WorldFog::load("renderer.vertexFogEnable 1\nrenderer.fogColorVec 0.71/0.74/0.79\nGame.setViewDistance 500\n");
        check(fog.enabled&&fog.start==75&&fog.end==450&&fog.viewDistance==500);
        check(fog.color.x==181.f/255&&fog.color.y==188.f/255&&fog.color.z==201.f/255);
        check(fog.visibility(75)==1&&fog.visibility(450)==0&&fog.visibility(-450)==0);
        check(fog.visibility(262.5f)==.5f);
        fog.setViewDistance(200);check(fog.start==50&&fog.end==200);
        fog.setViewDistance(201);check(fog.start==.25f&&fog.end==151);
    });
    test("Console property set alias applies Midway's authored fog color",[]{
        auto fog=WorldFog::load("renderer.vertexFogEnable 1\nGame.setViewDistance 500\nrenderer.fogColorVec 1/1/1\nrenderer.setFogColorVec 0.812/0.832/0.921\n");
        check(fog.color.x==207.f/255&&fog.color.y==212.f/255&&fog.color.z==234.f/255);
        fog=WorldFog::load("renderer.vertexFogEnable 1\nGame.setViewDistance 500\nrenderer.setFogColorVec 0.812/0.832/0.921\nrenderer.fogColorVec 1/1/1\n");
        check(fog.color.x==1&&fog.color.y==1&&fog.color.z==1);
    });
    test("Original fog setters preserve script order and enable state",[]{
        auto fog=WorldFog::load("renderer.vertexFogEnable 0\nGame.setViewDistance 1000\nrenderer.fogStart 300\nrenderer.fogEnd 900\n");
        check(fog.start==300&&fog.end==900&&fog.visibility(10000)==1);
        fog=WorldFog::load("renderer.vertexFogEnable 1\nrenderer.fogStart 20\nGame.setViewDistance 500\nrenderer.fogEnd 600\n");
        check(fog.start==75&&fog.end==450);
    });
    test("Original two-pass water fog halves packed RGB before both passes",[]{
        auto fog=WorldFog::load("renderer.vertexFogEnable 1\nrenderer.fogColorVec 0.71/0.74/0.79\nGame.setViewDistance 500\n");
        auto water=fog.waterColor(true),single=fog.waterColor(false);
        check(water.x==90.f/255&&water.y==94.f/255&&water.z==100.f/255);
        check(single.x==181.f/255&&single.y==188.f/255&&single.z==201.f/255);
        // Full-fog opaque water: SRCALPHA/INVSRCALPHA base then
        // SRCALPHA/ONE specular converge to twice the half-color.
        // Odd source bytes lose one unit; replacing either pass with
        // full-color or black fog gives a different original result.
        auto horizon=water+water;
        check(horizon.x==180.f/255&&horizon.y==188.f/255&&horizon.z==200.f/255);
        check(fog.color.x==181.f/255&&fog.color.y==188.f/255&&fog.color.z==201.f/255);
    });
    test("Original water fog byte repacking truncates every odd channel",[]{
        WorldFog fog;
        for(unsigned byte=0;byte<256;++byte) {
            float source=float(byte)/255.f;fog.color={source,source,source};
            auto water=fog.waterColor(true),single=fog.waterColor(false);
            check(water.x==float(byte/2)/255.f&&single.x==source);
        }
    });
    test("Original water camera range raises near far-plane and spans beyond terrain",[]{
        float a=WaterSurface::visibleRadius(.65f,1,100),b=WaterSurface::visibleRadius(.65f,1,200);
        check(a==b&&a>200&&a<230);check(WaterSurface::visibleRadius(.65f,1,500)==b*2.5f);
    });
    auto terrain=[](bool land=false){Terrain t;t.worldSize=512;t.side=128;t.yScale=1;t.waterLevel=6;t.seaFloorLevel=5;
        t.heightSamples.assign(128*128,land?2560:0);t.heights.assign(128*128,land?10.f:0.f);return t;};
    auto appearance=[](){WaterAppearance w{};w.shallow={1,1,1};w.deep={.5f,.5f,.5f};w.alphaDepth=3;w.colorDepth=6;w.shallowAlpha=.1f;return w;};
    test("A storm's sea rises, swells and settles where the map has it",[=]{
        auto t=terrain();const float own=t.waterLevel;check(t.waterLevelAt(200,200)==own);
        for(int i=1;i<=1000;++i)t.raiseSea(1.5f*float(i)/1000,0,i);check(t.waterLevel==own+1.5f&&t.waterLevelAt(200,200)==own+1.5f);
        t.raiseSea(1.5f,.5f,12);float low=1e9f,high=-1e9f,small=0; // 7.5 m deep: the whole swell
        for(float x=8;x<500;x+=7){const float h=t.waterLevelAt(x,100)-t.waterLevel;low=std::min(low,h);high=std::max(high,h);small=std::max(small,std::fabs(t.waterLevelAt(x,100,.1f)-t.waterLevel));}
        check(low<-.2f&&low>=-.5f&&high>.2f&&high<=.5f);check(small>0&&small<=.051f); // a big ship's share
        auto copy=t;copy.settleSea();check(copy.waterLevel==own&&copy.waterLevelAt(200,200)==own&&t.waterLevel==own+1.5f);
        auto dry=terrain(true);dry.raiseSea(1,.5f,12);check(dry.waterLevelAt(200,200)==own+1); // nothing swells under the ground
    });
    test("The drawn sea has the cells a storm can reach, and shows them once it does",[=]{
        auto t=terrain();for(int z=0;z<128;++z)for(int x=0;x<128;++x)if(x>=32&&x<96&&z>=32&&z<96){t.heights[size_t(z)*128+size_t(x)]=7;t.heightSamples[size_t(z)*128+size_t(x)]=7*256;}
        const auto as=WaterSurface::load(t,appearance(),true),may=WaterSurface::load(t,appearance(),true,false,1.5f);
        size_t shown=0,made=0,reached=0;for(const auto& c:as.cells)shown+=c.visible;
        for(const auto& c:may.cells){made+=!c.vertices.empty();check(may.shows(c,0)==c.visible);reached+=may.shows(c,1.2f);}
        check(shown==size_t(std::count_if(may.cells.begin(),may.cells.end(),[](const auto& c){return c.visible;})));check(reached==made&&made>=shown);
        const auto up=may.instances({128,10,128},.65f,1,500,1.2f);check(!up.empty()&&up.front().origin.y==may.level()+1.2f);
        check(may.instances({128,10,128},.65f,1,500).front().origin.y==t.waterLevel);
    });
    test("Widescreen water and terrain range covers the projected far corners", [=]{
        const float fov=1.5707963f, distance=500;
        const auto water=WaterSurface::load(terrain(),appearance());
        // At 2:1 a 90 degree vertical field of view still has a finite far rectangle.
        for(float aspect:{2.f, 2.4f}){
            const auto radius=WaterSurface::visibleRadius(fov,aspect,distance);
            const float corner=distance*std::sqrt(2.f+aspect*aspect);
            check(std::abs(radius-corner)<.001f);
            check(!water.instances({128,10,128},fov,aspect,distance).empty());
        }
    });
    test("Original water source cells retain local vertex and texture grid",[=]{
        auto water=WaterSurface::load(terrain(),appearance());check(water.side()==2&&water.cells.size()==4);
        const auto& c=water.cells[0];check(c.visible&&c.vertices.size()==289);
        check(c.vertices.front().position.x==0&&c.vertices.back().position.x==256&&c.vertices.back().position.z==256);
        check(c.vertices.front().uv.x==0&&c.vertices.back().uv.x==16&&c.vertices.back().uv.y==16);
        check(c.vertices.front().color.w==85.f/255);
    });
    test("Original water colors use positive half-cell origins and wrapped raw heights",[=]{
        auto t=terrain();t.waterLevel=3;
        // World spacing4, raw scale1/256: X=128 gives height1, X=384
        // gives height3, and X=640 wraps back to height1. A centered or
        // edge-clamped substitute changes these independently known alphas.
        for(unsigned z=0;z<t.side;++z)for(unsigned x=0;x<t.side;++x)t.heightSamples[z*t.side+x]=uint16_t(x*8);
        auto water=WaterSurface::load(t,appearance());
        check(water.cells[0].vertices.front().color.w==170.f/255);
        check(water.cells[0].vertices.back().color.w==0);
        check(water.cells[1].vertices.front().color.w==0);
        check(water.cells[1].vertices.back().color.w==170.f/255);
    });
    test("Optional surf uses distance to real land across a wrapped cell boundary",[=]{
        auto t=terrain();t.waterLevel=6;
        for(unsigned z=0;z<t.side;++z)for(unsigned x=95;x<101;++x)t.heightSamples[z*t.side+x]=2560;
        auto water=WaterSurface::load(t,appearance(),true);
        const auto& a=water.cells.at(0);const auto& b=water.cells.at(1);
        check(a.divisions==64&&b.divisions==64);
        check(a.vertices[64].shoreDistance==b.vertices[0].shoreDistance);
        check(a.vertices[64].shoreDistance==0&&a.vertices[61].shoreDistance>0&&a.vertices[61].shoreDistance<16);
        check(a.vertices[0].shoreDistance==32);
        auto open=WaterSurface::load(terrain(),appearance(),true);
        check(open.cells[0].divisions==16&&open.cells[0].vertices[0].shoreDistance==32);
    });
    test("Powered low aircraft emit dust on land and spray over water; detached puffs expire",[=]{
        SurfaceWashProfile profile{20,4,0};AircraftSurfaceWash wash;
        auto camera=matrix_identity_float4x4,plane=matrix_identity_float4x4;
        plane.columns[3]=simd::float4{0,12,50,1};auto wet=terrain(),dry=terrain(true);
        auto sprites=[&](){std::vector<ParticleSprite> s;wash.appendSprites(s,camera);return s;};
        wash.emit(0,profile,plane,V3{},0,1.f/30,wet);
        auto high=plane;high.columns[3].y=33;wash.emit(1,profile,high,V3{},1,1.f/30,wet);
        check(sprites().empty());
        for(int i=0;i<30;++i){wash.advance(1.f/30);wash.emit(1,profile,plane,V3{},1,1.f/30,wet);}
        auto spray=sprites();check(!spray.empty()&&spray.front().color.z>spray.front().color.x);
        wash.clear();
        for(int i=0;i<30;++i){wash.advance(1.f/30);wash.emit(2,profile,plane,V3{},1,1.f/30,dry);}
        auto dust=sprites();check(!dust.empty()&&dust.front().color.x>dust.front().color.z);
        for(int i=0;i<120;++i)wash.advance(1.f/30);
        check(sprites().empty());
    });
    test("Original water instances wrap negative and positive source cells without edge clamp",[=]{
        auto water=WaterSurface::load(terrain(),appearance());auto instances=water.instances({0,10,0},.65f,1,200);
        check(instances.size()==4);check(instances[0].sourceCell==3&&instances[0].origin.x==-128&&instances[0].origin.z==-128);
        check(instances[3].sourceCell==0&&instances[3].origin.x==128&&instances[3].origin.z==128);
        auto far=water.instances({512,10,512},.65f,1,200);check(far.size()==4&&far[0].sourceCell==3&&far[3].sourceCell==0);
        check(far[3].origin.x==640&&far[3].origin.z==640);
    });
    test("Original fully dry water source cells and zero water level are suppressed",[=]{
        auto water=WaterSurface::load(terrain(true),appearance());check(water.instances({0,0,0},.65f,1,500).empty());
        auto t=terrain();t.waterLevel=0;water=WaterSurface::load(t,appearance());check(water.instances({0,0,0},.65f,1,500).empty());
    });
}
