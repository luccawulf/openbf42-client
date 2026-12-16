// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_turret.hpp"
#include "aircraft_controls.hpp"
namespace bf {
enum class VehicleControlMap {LandSea,Air};
int vehicleCategory(const VehicleNode& occupiedPco);
// menu::Vehicle::enterVehicle selects the map from the occupied PCO template,
// including a nested gunner PCO; physical propulsion type does not select it.
// An empty result selects the default infantry input map.
std::optional<VehicleControlMap> vehicleControlMap(const VehicleNode& occupiedPco);
struct LandSeaControlKeys {
    bool forward=false,back=false,right=false,left=false,arrowUp=false,arrowDown=false;
};
// Installed Land.con's six continuous channels at the established 30 Hz
// input interval. Mouse deltas are raw accumulated platform deltas. Keyboard
// sensitivity is not a multiplier in the recovered ControlMap sample path.
VehicleTurretInput sampleLandSeaControls(const LandSeaControlKeys&,float mouseX,float mouseY,
    float seconds,float mouseSensitivity,bool mouseInvert);
struct VehicleControlSample {VehicleTurretInput channels;bool freeLook=false;};
// Shared Cocoa/headless adapter. Pitch and free look use the selected
// control map's configured mouse inversion without a vehicle-specific override.
VehicleControlSample sampleVehicleControls(VehicleControlMap,const AircraftControlKeys&,
    float mouseX,float mouseY,float seconds,float mouseSensitivity,bool mouseInvert);
}
