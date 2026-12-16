// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../src/land_sea_controls.hpp"
static void landSeaControlTests(const std::function<void(const char*,const std::function<void()>&)>& test) {
 using namespace bf;
 test("LandSea keys preserve original channel routing and full keyboard amplitude",[]{
  LandSeaControlKeys k;k.forward=k.right=k.arrowUp=true;
  auto s=sampleLandSeaControls(k,0,0,1.f/30,.25f,false);
  check(s.throttle==1&&s.yaw==1&&s.pitch==1&&s.roll==0&&s.lookX==0&&s.lookY==0);
  k={};k.back=k.left=k.arrowDown=true;s=sampleLandSeaControls(k,0,0,1.f/30,.25f,false);
  check(s.throttle==-1&&s.yaw==-1&&s.pitch==-1);
 });
 test("LandSea simultaneous opposing keys keep original positive priority",[]{
  LandSeaControlKeys k;k.forward=k.back=k.right=k.left=k.arrowUp=k.arrowDown=true;
  auto s=sampleLandSeaControls(k,0,0,1.f/30,.25f,false);
  check(s.throttle==1&&s.yaw==1&&s.pitch==1);
  s=sampleLandSeaControls({},0,0,1.f/30,.25f,false);check(s.throttle==0&&s.yaw==0&&s.pitch==0);
 });
 test("LandSea mouse look remains independent from ramp pitch and steering",[]{
  LandSeaControlKeys k;k.arrowUp=true;
  auto normal=sampleLandSeaControls(k,100,50,1.f/30,.25f,false);
  auto inverted=sampleLandSeaControls(k,100,50,1.f/30,.25f,true);
  check(normal.lookX>1&&normal.lookY>1&&normal.pitch==1&&normal.yaw==0&&normal.roll==0);
  check(inverted.lookX==normal.lookX&&inverted.lookY==-normal.lookY&&inverted.pitch==normal.pitch);
 });
 test("LandSea fixed-step key shortcut rejects untraced sampling rates",[]{
  bool rejected=false;try{sampleLandSeaControls({},0,0,1.f/120,.25f,false);}catch(const std::runtime_error&){rejected=true;}
  check(rejected);
 });
 test("Vehicle map comes from selected PCO category and original Land default",[]{
  VehicleNode pco;pco.type="playercontrolobject";
  check(vehicleControlMap(pco)==VehicleControlMap::LandSea);
  for(auto value:{"VCLand","Land","VCSea","Sea"}){pco.properties["setvehiclecategory"]=value;check(vehicleControlMap(pco)==VehicleControlMap::LandSea);}
  for(auto value:{"VCPassenger","Passenger"}){pco.properties["setvehiclecategory"]=value;check(!vehicleControlMap(pco));}
  for(auto value:{"VCAir","Air"}){pco.properties["setvehiclecategory"]=value;check(vehicleControlMap(pco)==VehicleControlMap::Air);}
  for(auto value:{"VCSpace","2","vcair"}){pco.properties["setvehiclecategory"]=value;
   bool rejected=false;try{vehicleControlMap(pco);}catch(const std::runtime_error&){rejected=true;}check(rejected);}
 });
 test("Land gunner uses configured inversion independently of Shift",[]{
  AircraftControlKeys keys;keys.forward=keys.right=keys.arrowUp=keys.freeLook=true;
  auto normal=sampleVehicleControls(VehicleControlMap::LandSea,keys,20,-10,1.f/30,.25f,false);
  auto reversed=sampleVehicleControls(VehicleControlMap::LandSea,keys,20,-10,1.f/30,.25f,true);
  check(!normal.freeLook&&normal.channels.lookX>0&&normal.channels.lookY<0);
  check(normal.channels.throttle==1&&normal.channels.yaw==1&&normal.channels.pitch==1&&normal.channels.roll==0);
  check(normal.channels.lookX==reversed.channels.lookX&&normal.channels.lookY==-reversed.channels.lookY);
 });
 test("Shared Air adapter applies configured inversion to pitch and free look",[]{
  AircraftControlKeys keys;keys.forward=true;
  auto original=sampleVehicleControls(VehicleControlMap::Air,keys,20,10,1.f/30,.75f,false);
  auto reversed=sampleVehicleControls(VehicleControlMap::Air,keys,20,10,1.f/30,.75f,true);
  check(original.channels.pitch>0&&reversed.channels.pitch==-original.channels.pitch);
  check(original.channels.roll==reversed.channels.roll&&original.channels.throttle==1);
  check(original.channels.lookX==0&&original.channels.lookY==0&&!original.freeLook);
  keys.freeLook=true;
  auto look=sampleVehicleControls(VehicleControlMap::Air,keys,20,10,1.f/30,.75f,true);
  check(look.freeLook&&look.channels.throttle==1&&look.channels.pitch==0&&look.channels.roll==0);
  check(look.channels.lookX==original.channels.roll&&look.channels.lookY==-original.channels.pitch);
 });
}
