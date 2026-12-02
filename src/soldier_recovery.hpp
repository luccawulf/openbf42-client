// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace bf {
struct SpawnMenuView;
struct RecoveryHudView {
    int kind=0; // ShowRecover: hidden 0, healing 1, repair 2, worn equipment 3, engine colors 4–6.
    float fraction=0;
};
// BFSoldier's feedback state, distinct from Armor/resource healing. Producers
// pass the original post-operation fractions; this state never changes health.
class SoldierRecoveryState {
    float healed_=-1,repaired_=-1,previousRepair_=-1,repairTime_=0;
public:
    // handleMessage resets these two values only after its original outer
    // message gates. Do not call once per input poll or clear previousRepair_.
    void beginMessage(){healed_=repaired_=-1;}
    void healed(float fraction){healed_=fraction;}
    void repaired(float fraction){repaired_=fraction;}
    // handleUpdate's unparented branch, after ordinary input/messages.
    void update(float seconds,bool parented);
    // The caller supplies the cached special-item identity comparison from
    // menu::Soldier::update; ordinary HandFireArms hide recovery feedback.
    RecoveryHudView view(bool specialItem) const;
    float healedFraction() const{return healed_;}
    float repairedFraction() const{return repaired_;}
    float previousRepairFraction() const{return previousRepair_;}
    float repairTime() const{return repairTime_;}
};
void bindRecoveryHud(SpawnMenuView&,const RecoveryHudView&);
}
