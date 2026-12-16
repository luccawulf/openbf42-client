// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scene.hpp"
#include <optional>

namespace bf {
struct CombatAreaSettings;
// BFSpawnGroup::getPos averages every point whose ancestor Armor is not
// critical. active is getActive(false), a separate eligibility calculation.
struct SpawnMenuGroup {
    int id=0,team=-1;
    bool active=false;
    V3 position={0,0,0};
};
struct SpawnMenuCentroidPoint { V3 position={0,0,0}; bool armorCritical=false; };
V3 originalSpawnMenuCentroid(const std::vector<SpawnMenuCentroidPoint>&);

// MenuMapNode coordinates are expressed in the original 800 x 600 UI space.
// worldToMap preserves the original wrap at integral map coordinates.
struct SpawnMenuMap {
    int mapSize=2048;
    bool battleArea=false;
    V2 areaMinimum={0,0},areaSize={2048,2048};
    float expansion=0,zoomExponent=0,mapAngle=0;
    V2 mapCenter={0,0};
    V2 compactPosition={620,30};
    float compactSide=175;
    float compactRightOffset=0; // Additional horizontal room in 800x600 HUD coordinates.
    float horizontalOffset() const {return compactRightOffset*(1.f-expansion);}
    void configureWorld(int worldSize,const CombatAreaSettings&);
    void updateExpansion(float dt,bool fullscreen);
    void updateAngle(V3 viewForward,bool playerAlive,bool staticMap=true);
    void updateZoom(float dt,float zoomLevel=1);
    void setCameraCenter(V3 cameraPosition);
    bool panelReady() const {return expansion>.8f;}
    V2 position() const;
    V2 size() const;
    V2 worldToMap(V3) const;
    V2 mapToScreen(V2) const;
    // Full-screen getIconPos clamp then paintObject wrapping. Unlike click
    // coordinates, edge markers are held one percent inside the map.
    V2 fullMapMarkerScreen(V3) const;
    // Texture coordinates at any UI point, including rectangle corners.
    // Original map painting repeats the image over a 3 by 3 tile grid.
    V2 screenToMapUnclipped(V2) const;
    std::optional<V2> screenToMap(V2) const;
};
struct SpawnMenuPlayerView {
    bool alive=false;
    int team=2,requestedGroup=0,gameState=1;
    float remaining=-1;
};

// SpawnInterface + MenuMapNode local selection state. Choosing on the map
// does not submit Game::setSpawnGroup; Done (or Enter while dead) does.
struct SpawnMenuState {
    bool visible=false,scoreboard=false,mapVote=false;
    bool lostSpawnPoint=false,manuallyClosed=false;
    bool autoOpenPending=false,showSpawnText=true,wasAlive=false;
    float autoOpenDelay=0;
    float lostPointElapsed=0;
    int chosenGroup=0,candidateGroup=0,submittedGroup=0;
    int selectedKit=1,gameKit=1,playerKit=1;
    int teamChanges=0;
    // SpawnInterface::changeTeam clears submitted/candidate, retaining the
    // displayed choice. The authored menu supplies the allowed-count gate.
    bool requestTeam(int newTeam,int currentTeam);
    bool activate(bool);
    bool click(V2 screen,int button,const SpawnMenuPlayerView&,
        const std::vector<SpawnMenuGroup>&,const SpawnMenuMap&);
    std::optional<int> confirm(bool alive);
    void close();
    std::optional<int> enter(bool alive);
    void update(float dt,const SpawnMenuPlayerView&,const std::vector<SpawnMenuGroup>&);
    // Authored root HUD action graph: runs independently of menu visibility.
    void updateLostPointTimeout(float dt);
    const char* spawnTextKey(const SpawnMenuPlayerView&) const;
    static const char* countdownKey(int gameState);
    static int countdown(float remaining);
};
}
