// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <vector>
namespace bf {
struct WeaponSelectionInput {
    int number=0;
    bool next=false,previous=false,fire=false,alternate=false;
};
// Original local Weapon menu state. Browsing highlights authored icon indices;
// it does not search for another implemented/loaded inventory object.
struct WeaponSelection {
    int selected=1,current=2,count=0;
    bool visible=false,directSelection=false,enabled=false;
    float elapsed=0,timeout=0;
    // The item each picture stands for, where they are not simply 1, 2, 3: Battle Royale shows only what one has.
    std::vector<int> items;
    void setCount(int);
    void selectItem(int); // Successful BFSoldier::enableItem notification.
    void stopSelecting();
    // Menu update, once per displayed frame; never from paint/encode.
    void update(float seconds);
    WeaponSelectionInput process(WeaponSelectionInput);
};
}
