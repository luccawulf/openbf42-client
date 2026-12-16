// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_console_enums.hpp"
#include "land_sea_controls.hpp"
#include "soldier_look.hpp"
#pragma STDC FP_CONTRACT OFF
namespace bf {
int vehicleCategory(const VehicleNode& pco) {
    demand(pco.type=="playercontrolobject","Input map requires the selected PlayerControlObject");
    // Template constructor 0x15923c..159260 initializes category+0x23c to0.
    auto found=pco.properties.find("setvehiclecategory");
    if(found==pco.properties.end())return 0;
    return originalVehicleCategoryValue(found->second);
}
std::optional<VehicleControlMap> vehicleControlMap(const VehicleNode& pco) {
    const int category=vehicleCategory(pco);
    if(category<=1)return VehicleControlMap::LandSea;
    if(category==2)return VehicleControlMap::Air;
    // BFV 0x617158..0x61718e accepts Passenger with or without VC.
    // 0x4f59a6..0x4f59b7 selects defaultPlayerInputControlMap for this seat.
    static constexpr std::string_view passengers[]={"Passenger"};
    if(originalVehicleEnumValue(pco.properties.at("setvehiclecategory"),"VC",passengers)==0)return {};
    // Unrecognized BF1942 tokens also yield 3, but have no map name.
    throw std::runtime_error("Unsupported original vehicle category: "+pco.properties.at("setvehiclecategory"));
}
VehicleTurretInput sampleLandSeaControls(const LandSeaControlKeys& keys,float dx,float dy,
    float dt,float sensitivity,bool invert) {
    // ControlMap::buttonsToAxis 0x29f91c: positive key wins. Constructor
    // rise/fall .001s reaches the target in one original 30 Hz sample.
    demand(dt==1.f/30,"LandSea key helper requires original fixed 30 Hz input interval");
    auto axis=[](bool positive,bool negative){return positive?1.f:(negative?-1.f:0.f);};
    return {axis(keys.forward,keys.back),axis(keys.right,keys.left),axis(keys.arrowUp,keys.arrowDown),0,
        soldierMouseAxis(dx,dt,sensitivity,false),soldierMouseAxis(dy,dt,sensitivity,invert)};
}
VehicleControlSample sampleVehicleControls(VehicleControlMap map,const AircraftControlKeys& keys,
    float dx,float dy,float dt,float sensitivity,bool invert) {
    if(map==VehicleControlMap::Air) {
        auto air=sampleAircraftControls(keys,dx,dy,dt,sensitivity,invert);
        return {{air.flight.throttle,air.flight.yaw,air.flight.pitch,air.flight.roll,air.lookX,air.lookY},air.freeLook};
    }
    return {sampleLandSeaControls({keys.forward,keys.back,keys.right,keys.left,keys.arrowUp,keys.arrowDown},
        dx,dy,dt,sensitivity,invert),false};
}
}
