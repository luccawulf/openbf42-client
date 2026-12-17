// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "spawn_map.hpp"
#include "spawn_menu_state.hpp"
#include "artillery_hud.hpp"
#include "vehicle_sonar.hpp"
#include <array>
#include <map>

namespace bf {
struct GameplayMapProfile;
class GameplayMapRadioState {
    std::map<int,float> cyclesRemaining_;
    float elapsed_=0;
    bool lit_=false;
public:
    void receive(const GameplayMapProfile&,int sender);
    void advance(const GameplayMapProfile&,float seconds);
    bool flashes(int sender) const {return lit_&&cyclesRemaining_.count(sender);}
};
// BfMenu's M/N toggles are independent of the spawn interface. The latter
// temporarily forces expansion; it does not replace the persistent map flag.
struct GameplayMapState {
    bool fullscreen=false;
    int zoomLevel=1;
    GameplayMapRadioState radio;
    void toggleFullscreen(bool modalMapLock=false);
    void toggleZoom();
    bool expanded(bool spawnInterface) const {return fullscreen||spawnInterface;}
    void update(SpawnMenuMap&,float dt,V3 cameraPosition,V3 cameraForward,
                bool alive,bool spawnInterface,bool staticMap=true) const;
};
struct GameplayMapDraw {
    // Clockwise top-left, top-right, bottom-right, bottom-left; original UI units.
    std::array<V2,4> corners,uv;
    std::array<float,4> rgba={1,1,1,1};
    std::string texture;
    bool repeat=false;
    bool solid=false; // no picture, just the colour
};
struct GameplayMapFrame {
    std::array<float,4> clip={0,0,0,0};
    std::vector<GameplayMapDraw> draws;
};
struct GameplayMapPlayer {
    bool hasControlObject=false,alive=false,onFoot=true;
    int team=2;
    // Original current PCO matrix, not the offset view-camera matrix.
    M4 pose=matrix_identity_float4x4;
    // Seated path accepts original PCO template getMinimapIcon/getMinimapIconSize.
    std::string vehicleIcon;
    int vehicleIconSize=16; // PCO template constructor 0x159270..0x159274.
    bool submarinePosition=false; // Current PCO getSubPos, not a server team lock.
    // Host/singleplayer onPaint compares the current PCO distance to this
    // RenderView value. Network-client admission supplies no distance gate.
    std::optional<float> vehicleViewDistance;
    // The root vehicle draws the occupied icon. The local ring and map center
    // still track the player's current PCO, which may be a passenger station.
    std::optional<M4> vehicleIconPose;
    int vehicleIconPlayer=-1;
    int carriedFlagTeam=0;
    int kitType=-1;
    std::vector<V3> friendlyMines;
    std::vector<std::pair<int,V3>> requests; // Qualified sender ID and current station position.
    bool nearFriendlyMine() const;
};
struct GameplayMapVehicle {
    M4 pose=matrix_identity_float4x4;
    std::string icon;
    int iconSize=16,team=0,menuVisibleForTeam=0;
    uint32_t flags=0;
    bool root=true,destroyed=false,occupied=false;
    std::optional<float> hitPoints; // Candidate's OWN Armor component.
    std::optional<int> remoteOccupantTeam; // A player whose current control is a station on this vehicle.
    int iconPlayer=-1;
};
struct GameplayMapInfantry {
    int team;
    M4 pose;
    int playerId=-1;
    int carriedFlagTeam=0;
};
// PCO template ctor0x159250..0x159274 supplies this even without an authored
// setter. Explicitly empty/transparent icons remain authored choices.
std::string originalVehicleMinimapIcon(const VehicleNode&);
bool originalEmptyVehicleMapAdmission(const GameplayMapPlayer&,const GameplayMapVehicle&);
struct GameplayMapProfile {
    std::string border,soldier,localRing,scoutCamera,sonarSweep,sonarDot,mine,medic,engineer;
    struct Diamond {V2 position;float side,textureSide;std::string frame;};
    std::optional<Diamond> diamond;
    // Set by Game.setCameraBlink; the constructor does not invent defaults.
    std::optional<std::array<float,2>> cameraBlink;
    std::optional<float> sonarRotationSpeed;
    std::optional<std::array<float,2>> playerBlink;
    std::optional<float> radioFlashCycles;
    static GameplayMapProfile load(Vfs&,const std::string& levelPrefix={});
    std::vector<std::string> textures() const;
};
struct GameplayMapScoutIcon {
    V3 position={0,0,0},forward={0,0,0};
    float alpha=1;
};
class GameplayMapScoutState {
    float clock_=0;
public:
    void advance(float seconds);
    // Once per paint preparation, even when the spawn interface suppresses
    // drawing. Returned values can be reused by read-only snapshots.
    std::vector<GameplayMapScoutIcon> prepare(const GameplayMapProfile&,
        bool artilleryPosition,const std::vector<ArtilleryMapMarker>&);
    float clock()const{return clock_;}
};
struct GameplayMapRadarIcon {V3 position{};float alpha=1;};
struct GameplayMapRadarFrame {
    bool enabled=false;
    V3 position{};
    float angle=0;
    std::vector<GameplayMapRadarIcon> contacts;
};
class GameplayMapRadarState {
    float angle_=0;
    struct Contact {uint32_t id;float alpha;};
    std::vector<Contact> contacts_;
public:
    // MenuMapNode::onPaint559a88..55a2d8 is paint-count driven, not dt driven.
    // Prepare once per actual paint; snapshots render the returned value.
    GameplayMapRadarFrame prepare(const GameplayMapProfile&,const VehicleRadarInput&);
    float angle()const{return angle_;}
};
// Center clamps are changed immediately by N; magnification interpolates.
V2 originalGameplayMapCenter(const SpawnMenuMap&,const GameplayMapState&,bool expanded);
V2 originalGameplayMapMarker(const SpawnMenuMap&,const GameplayMapState&,V3,
                            bool expanded,bool localPlayer=false);
GameplayMapFrame paintGameplayMap(const GameplayMapProfile&,const SpawnMapProfile&,
    const SpawnMenuMap&,const GameplayMapState&,const GameplayMapPlayer&,
    bool spawnInterface,const std::vector<SpawnMenuGroup>& groups={},int chosenGroup=0,
    const std::vector<GameplayMapVehicle>& vehicles={},
    const std::vector<GameplayMapScoutIcon>& scouts={},
    const std::vector<GameplayMapInfantry>& otherInfantry={},
    const GameplayMapRadarFrame& radar={});
}
