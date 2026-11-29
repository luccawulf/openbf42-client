// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../src/gameplay_map.hpp"
#include <cmath>
static void gameplayMapTests(const std::function<void(const char*,const std::function<void()>&)>& test){
    using namespace bf;
    test("Gameplay M and N preserve independent map and three-level zoom state",[]{
        GameplayMapState s;check(!s.fullscreen&&s.zoomLevel==1);s.toggleZoom();check(s.zoomLevel==2);s.toggleZoom();check(s.zoomLevel==0);s.toggleZoom();check(s.zoomLevel==1);
        s.toggleFullscreen();check(s.fullscreen);s.toggleFullscreen();check(!s.fullscreen);s.toggleFullscreen(true);check(s.fullscreen);s.toggleFullscreen(true);check(s.fullscreen);
    });
    test("Spawn selection temporarily expands map without overwriting M state",[]{
        GameplayMapState s;SpawnMenuMap m;
        s.update(m,.1f,{1024,10,1024},{0,0,1},true,true);check(!s.fullscreen&&s.expanded(true)&&!s.expanded(false)&&m.expansion>0);
        float before=m.expansion;s.update(m,.1f,{1024,10,1024},{0,0,1},true,false);check(m.expansion<before);
    });
    test("Minimap center uses zoom-specific original asymmetric map limits",[]{
        SpawnMenuMap m;GameplayMapState s;m.mapCenter={0,0};auto p=originalGameplayMapCenter(m,s,false);check(p.x==.14f&&p.y==-.14f);
        m.mapCenter={1,-1};p=originalGameplayMapCenter(m,s,false);check(p.x==.86f&&p.y==-.85f);
        s.zoomLevel=0;p=originalGameplayMapCenter(m,s,false);check(p.x==.66f&&p.y==-.65f);
        s.zoomLevel=2;p=originalGameplayMapCenter(m,s,false);check(p.x==.93f&&p.y==-.91f);
    });
    test("Minimap edge limits change immediately while magnification interpolates",[]{
        SpawnMenuMap m;GameplayMapState s;m.zoomExponent=1.5f;m.mapCenter={0,0};s.toggleZoom();
        auto p=originalGameplayMapCenter(m,s,false);check(p.x==.07f&&p.y==-.07f&&m.zoomExponent==1.5f);
        s.update(m,.1f,{0,0,0},{0,0,1},true,false);check(m.zoomExponent>1.5f&&m.zoomExponent<2.5f);
    });
    test("Expanded map ignores minimap edge clamps and retains original spawn coordinates",[]{
        SpawnMenuMap m;GameplayMapState s;m.expansion=1;m.mapCenter={.1f,-.1f};auto p=originalGameplayMapCenter(m,s,true);check(p.x==.5f&&p.y==.5f);
        for(V3 point:{V3{0,0,0},V3{1024,10,1024},V3{2048,0,2048}}){auto a=originalGameplayMapMarker(m,s,point,true),b=m.fullMapMarkerScreen(point);check(std::fabs(a.x-b.x)<.0001f&&std::fabs(a.y-b.y)<.0001f);}
    });
    test("Local minimap marker clamps at recovered icon bounds while other markers clip",[]{
        SpawnMenuMap m;GameplayMapState s;m.zoomExponent=1.5f;m.mapCenter={.5f,-.5f};
        auto local=originalGameplayMapMarker(m,s,V3{1638.4f,0,1024},false,true),other=originalGameplayMapMarker(m,s,V3{1638.4f,0,1024},false,false);
        check(local.x<other.x&&local.x<m.position().x+m.size().x&&other.x>m.position().x+m.size().x);
    });
    test("Current local PCO stays at minimap center away from map edges",[]{
        SpawnMenuMap m;GameplayMapState s;m.setCameraCenter({1024,10,1024});m.zoomExponent=1.5f;
        auto p=originalGameplayMapMarker(m,s,V3{1024,10,1024},false,true);check(p.x==707.5f&&p.y==117.5f);
    });
    test("Battle-area minimap marker applies original authored offset and scale",[]{
        SpawnMenuMap m;GameplayMapState s;m.battleArea=true;m.areaMinimum={100,200};m.areaSize={400,800};m.setCameraCenter({300,0,600});m.zoomExponent=1.5f;
        auto p=originalGameplayMapMarker(m,s,V3{300,0,600},false,true);check(p.x==707.5f&&p.y==117.5f);
    });
    test("Map needs a current PCO but no live soldier for dead free-camera ring",[]{
        GameplayMapProfile p{"border","soldier","ring","",{}};SpawnMapProfile l;l.background="map";SpawnMenuMap m;GameplayMapState s;GameplayMapPlayer player;
        check(paintGameplayMap(p,l,m,s,player,false).draws.empty());player.hasControlObject=true;auto f=paintGameplayMap(p,l,m,s,player,false);check(f.draws.size()==3&&f.draws[1].texture=="ring");
    });
    test("Original gameplay map alpha border order and strict border transition are retained",[]{
        GameplayMapProfile p{"border","soldier","ring","",{}};SpawnMapProfile l;l.background="map";SpawnMenuMap m;GameplayMapState s;GameplayMapPlayer player;player.hasControlObject=true;
        auto f=paintGameplayMap(p,l,m,s,player,false);check(f.draws.front().rgba[3]==1&&f.draws.front().repeat&&f.draws.back().texture=="border"&&f.clip[0]==620&&f.clip[2]==175);
        m.expansion=.1f;s.fullscreen=true;f=paintGameplayMap(p,l,m,s,player,false);check(f.draws.front().rgba[3]==.8f&&f.draws.back().texture!="border");
    });
    test("Player map arrow uses body heading and recovered ally tint over the ring",[]{
        GameplayMapProfile p{"border","soldier","ring","",{}};SpawnMapProfile l;l.background="map";SpawnMenuMap m;m.expansion=1;GameplayMapState s;s.fullscreen=true;GameplayMapPlayer player;player.hasControlObject=player.alive=true;
        player.pose.columns[3]={1024,0,1024,1};auto f=paintGameplayMap(p,l,m,s,player,false);check(f.draws.size()==3&&f.draws[1].texture=="ring"&&f.draws[2].texture=="soldier");
        auto a=f.draws[2];check(a.rgba[0]==.296875f&&a.rgba[2]==.9960939884185791f&&a.rgba[3]==.9f&&a.corners[0].x==528&&a.corners[0].y==278);
        player.pose.columns[2]={1,0,0,0};f=paintGameplayMap(p,l,m,s,player,false);auto b=f.draws[2];check(std::fabs(b.corners[0].x-544)<.0001f&&std::fabs(b.corners[0].y-278)<.0001f);
    });
    test("Spawn mode dims soldier and flags while friendly groups alone get selection dots",[]{
        GameplayMapProfile p{"border","soldier","ring","",{}};SpawnMapProfile l;l.background="map";l.groupDot="dot";l.selectedGroupRing="chosen";l.controlPoints.push_back({"cp","","flag",{1024,0,1024},2,1,true});
        SpawnMenuMap m;m.expansion=1;GameplayMapState s;GameplayMapPlayer player;player.hasControlObject=player.alive=true;player.pose.columns[3]={1024,0,1024,1};
        auto f=paintGameplayMap(p,l,m,s,player,true,{{1,2,true,{1024,0,1024}},{2,1,true,{0,0,0}},{3,2,false,{0,0,0}}},1);
        check(f.draws.size()==6&&f.draws[1].rgba[3]==.5f&&f.draws[2].rgba[3]==.5f&&f.draws[3].rgba[3]==.45f&&f.draws[4].texture=="dot"&&f.draws[5].texture=="chosen");
        check(paintGameplayMap(p,l,m,s,player,false,{{1,2,true,{0,0,0}}},1).draws.size()==4);
    });
    test("Vehicle local marker uses authored icon integer size and original zoom exception",[]{
        GameplayMapProfile p{"border","soldier","ring","",{}};SpawnMapProfile l;l.background="map";SpawnMenuMap m;m.zoomExponent=1.5f;m.mapCenter={.5f,-.5f};GameplayMapState s;GameplayMapPlayer player;player.hasControlObject=player.alive=true;player.onFoot=false;player.pose.columns[3]={1024,0,1024,1};player.vehicleIcon="willy";player.vehicleIconSize=16;
        auto f=paintGameplayMap(p,l,m,s,player,false);auto a=f.draws[2];check(a.texture=="willy"&&a.corners[1].x-a.corners[0].x==16);
        s.zoomLevel=2;m.zoomExponent=1.6f;f=paintGameplayMap(p,l,m,s,player,false);a=f.draws[2];check(a.corners[1].x-a.corners[0].x==40);
        s.fullscreen=true;f=paintGameplayMap(p,l,m,s,player,false);a=f.draws[2];check(a.corners[1].x-a.corners[0].x==16);
    });
    test("Empty vehicle map admission retains own Armor root disabled destroyed and occupancy gates",[]{
        GameplayMapPlayer player;player.hasControlObject=true;GameplayMapVehicle v;v.hitPoints=100;
        check(originalEmptyVehicleMapAdmission(player,v));
        v.hitPoints.reset();check(!originalEmptyVehicleMapAdmission(player,v));v.hitPoints=0;check(!originalEmptyVehicleMapAdmission(player,v));v.hitPoints=100;
        v.root=false;check(!originalEmptyVehicleMapAdmission(player,v));v.root=true;
        v.flags=1;check(!originalEmptyVehicleMapAdmission(player,v));v.flags=0;
        v.destroyed=true;check(!originalEmptyVehicleMapAdmission(player,v));v.destroyed=false;
        v.occupied=true;check(!originalEmptyVehicleMapAdmission(player,v));v.occupied=false;
        player.hasControlObject=false;check(!originalEmptyVehicleMapAdmission(player,v));
    });
    test("Empty vehicle map range is inclusive 3D host distance and submarine team is separate",[]{
        GameplayMapPlayer p;p.hasControlObject=true;p.vehicleViewDistance=5;
        GameplayMapVehicle v;v.hitPoints=1;v.pose.columns[3]={3,4,0,1};
        check(originalEmptyVehicleMapAdmission(p,v));v.pose.columns[3].y=4.001f;check(!originalEmptyVehicleMapAdmission(p,v));
        p.vehicleViewDistance.reset();check(originalEmptyVehicleMapAdmission(p,v));
        v.team=1;check(originalEmptyVehicleMapAdmission(p,v));p.submarinePosition=true;check(!originalEmptyVehicleMapAdmission(p,v));
        v.team=p.team;check(originalEmptyVehicleMapAdmission(p,v));p.submarinePosition=false;
        v.menuVisibleForTeam=1;check(!originalEmptyVehicleMapAdmission(p,v));v.menuVisibleForTeam=p.team;check(originalEmptyVehicleMapAdmission(p,v));
    });
    test("Empty vehicle markers retain original gray queue and authored zoom sizing",[]{
        GameplayMapProfile p{"border","soldier","ring","",{}};SpawnMapProfile l;l.background="map";
        GameplayMapPlayer player;player.hasControlObject=player.alive=true;player.pose.columns[3]={1024,0,1024,1};
        GameplayMapVehicle v;v.hitPoints=100;v.icon="empty";v.pose=player.pose;
        SpawnMenuMap m;m.zoomExponent=1.5f;m.mapCenter={.5f,-.5f};GameplayMapState s;
        auto f=paintGameplayMap(p,l,m,s,player,false,{},0,{v});
        check(f.draws.size()==5&&f.draws[1].texture=="ring"&&f.draws[2].texture=="empty"&&f.draws[3].texture=="soldier");
        const auto& a=f.draws[2];check(a.rgba[0]==.5742189884185791f&&a.rgba[0]==a.rgba[1]&&a.rgba[3]==.9f&&a.corners[1].x-a.corners[0].x==16);
        s.zoomLevel=2;m.zoomExponent=1.6f;f=paintGameplayMap(p,l,m,s,player,false,{},0,{v});check(f.draws[2].corners[1].x-f.draws[2].corners[0].x==40);
        s.fullscreen=true;f=paintGameplayMap(p,l,m,s,player,true,{},0,{v});check(f.draws[2].rgba[3]==.9f&&f.draws[2].corners[1].x-f.draws[2].corners[0].x==16);
    });

    test("Hosted teammates retain the separate infantry and occupied-vehicle minimap rules",[]{
        GameplayMapProfile p{"border","soldier","ring","",{}};
        SpawnMapProfile level;level.background="map";SpawnMenuMap m;m.mapCenter={.5f,-.5f};
        GameplayMapState s;GameplayMapPlayer local;local.hasControlObject=true;local.team=2;
        local.pose.columns[3]={1024,0,1024,1};local.vehicleViewDistance=100;
        GameplayMapVehicle boat;boat.hitPoints=100;boat.icon="boat";boat.pose=local.pose;
        boat.pose.columns[3].x+=100;boat.occupied=true;boat.remoteOccupantTeam=2;
        GameplayMapInfantry ally{2,local.pose};ally.pose.columns[3].x+=150;
        GameplayMapInfantry enemy{1,local.pose};
        auto paint=[&](bool spawn){return paintGameplayMap(p,level,m,s,local,spawn,{},0,{boat},{},{ally,enemy});};
        auto f=paint(true);check(f.draws.size()==5&&f.draws[2].texture=="boat"&&f.draws[3].texture=="soldier");
        check(f.draws[2].rgba[3]==.9f&&f.draws[3].rgba[3]==.45f&&f.draws[2].rgba[0]==f.draws[3].rgba[0]);
        boat.pose.columns[3].x+=1;f=paint(false);check(f.draws.size()==4&&f.draws[2].texture=="soldier"&&f.draws[2].rgba[3]==.9f);
        boat.pose=local.pose;boat.remoteOccupantTeam=1;f=paint(false);check(f.draws.size()==4);
        ally.team=1;f=paint(false);check(f.draws.size()==3);
    });

    test("Radio flashes the speaking player's normal icon on the shared authored cycle",[]{
        GameplayMapProfile profile{"border","arrow","ring","",{}};
        profile.playerBlink=std::array<float,2>{1.f,2.f};profile.radioFlashCycles=2;
        SpawnMapProfile level;level.background="map";SpawnMenuMap map;GameplayMapState state;
        GameplayMapPlayer local;local.hasControlObject=local.alive=true;local.team=2;
        local.pose.columns[3]={1024,0,1024,1};map.setCameraCenter(local.pose.columns[3].xyz);
        GameplayMapInfantry sender{2,local.pose,7},observer{2,local.pose,8},enemy{1,local.pose,9};
        GameplayMapVehicle tank;tank.pose=local.pose;tank.icon="tank";tank.occupied=true;tank.remoteOccupantTeam=2;
        tank.hitPoints=100;tank.iconPlayer=10;
        auto paint=[&](bool spawn){return paintGameplayMap(profile,level,map,state,local,spawn,{},0,{tank},{},{sender,observer,enemy});};
        state.radio.receive(profile,7);state.radio.receive(profile,9);state.radio.receive(profile,10);
        auto initial=paint(false);state.radio.advance(profile,1.f);auto lit=paint(false);
        const std::array<float,4> yellow{1,1,0,1};
        check(lit.draws.size()==initial.draws.size()&&lit.draws.size()==7);
        check(lit.draws[2].texture=="tank"&&lit.draws[2].rgba==yellow&&lit.draws[3].texture=="arrow"&&lit.draws[3].rgba==yellow);
        check(lit.draws[4].rgba==initial.draws[4].rgba&&lit.draws[5].rgba==initial.draws[5].rgba);
        for(int i:{2,3})for(int j=0;j<4;++j)check(simd::length(lit.draws[i].corners[j]-initial.draws[i].corners[j])==0);
        state.fullscreen=true;map.expansion=1;
        check(paint(false).draws[3].rgba==yellow&&paint(true).draws[3].rgba==yellow);
        state.radio.advance(profile,1.f);check(!state.radio.flashes(7)); // 2.0 exactly: dark, no decrement.
        state.radio.advance(profile,.125f);check(!state.radio.flashes(7)); // Rollover frame stays dark.
        state.radio.advance(profile,.125f);check(state.radio.flashes(7));
        state.radio.receive(profile,10);state.radio.advance(profile,2.f);state.radio.advance(profile,0);
        check(!state.radio.flashes(7)&&state.radio.flashes(10));
        local.onFoot=false;local.vehicleIcon="localTank";local.vehicleIconPlayer=10;
        auto aboard=paint(false);check(aboard.draws.back().texture=="localTank"&&aboard.draws.back().rgba==yellow);
        state.radio.advance(profile,3.f);state.radio.advance(profile,0);check(!state.radio.flashes(10));
    });

}
