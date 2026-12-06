// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "terrain.hpp"
namespace bf {
// GameServer::gameStatusPlaying 0x3f88a4..0x3f8af8. This region is
// independent of rendered water and may include deadly material inside it.
struct CombatAreaSettings {
    simd::float2 minimum={0,0},size={0,0};
    bool useActiveArea=false;
    uint8_t timeAllowed=10,deadlyMaterial=7;
    float damagePerSecond=5;
    void applyScript(const std::string&);
    static CombatAreaSettings load(Vfs&,const std::string& levelPrefix,const std::string& modeScript="conquest.con");
    bool outside(simd::float3 controlledPosition,unsigned material,
                 simd::float2 terrainSize) const;
};
// MenuMapNode consumes the whole seconds from BFPlayer and the Game grace byte.
struct CombatAreaWarning {
    int elapsed=0;uint8_t allowed=0;
    int countdown()const{return elapsed>0?int(allowed)-elapsed:0;}
    bool takeVoice(bool& armed)const{
        if(elapsed<=0){armed=true;return false;}
        if(!armed)return false;
        armed=false;return true;
    }
};
enum class CombatAreaDamageTarget {PrimarySoldier,ControlledObject};
struct CombatAreaUpdate {
    bool outside=false;
    float damage=0;
    CombatAreaDamageTarget target=CombatAreaDamageTarget::PrimarySoldier;
};
class CombatAreaState {
    float elapsed_=0;
public:
    float elapsed() const {return elapsed_;}
    // Dead players retain the value. The next living, inside-world check
    // resets it, including after respawn. BFPlayer+0x7c is the guided
    // weapon return-object ID, not ordinary vehicle occupancy.
    CombatAreaUpdate update(float seconds,const CombatAreaSettings&,bool alive,
        simd::float3 controlledPosition,unsigned material,simd::float2 terrainSize,
        uint32_t returnVehicleId=UINT32_MAX);
    // This is the MenuMapNode caller gate, including its one-shot sound.
    // The authored panel has the narrower Outside/OutsideTime > 0 gate,
    // and therefore disappears once the countdown reaches zero.
    bool warningVisible() const {return int(elapsed_)>0;}
    int warningSeconds(const CombatAreaSettings& s) const {
        return CombatAreaWarning{int(elapsed_),s.timeAllowed}.countdown();
    }
};
}
