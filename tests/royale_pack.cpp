// SPDX-License-Identifier: GPL-3.0-or-later
// What one carries in Battle Royale (royale_pack.hpp), without a world.
#include "../src/royale_pack.cpp"
#include "royale_inventory_screen.hpp"
#include <cmath>
#include <iostream>
using namespace bf;
static int failures=0;static const char* current="";
#define CHECK(x) do{if(!(x)){std::cout<<"FAIL "<<current<<": "<<#x<<" (line "<<__LINE__<<")\n";++failures;}}while(0)
static RoyaleArms arms(){
    using U=RoyaleArm::Use;RoyaleArms a;
    const auto add=[&](const char* id,U use,RoyaleAmmo ammo,int magazine){RoyaleArm arm;arm.use=use;arm.title=royaleArmTitle(id);arm.ammo=ammo;arm.magazine=magazine;a[id]=arm;};
    add("knife",U::Knife,RoyaleAmmo::None,1);add("colt",U::Pistol,RoyaleAmmo::Light,8);add("thompson",U::Gun,RoyaleAmmo::Light,30);add("k98",U::Gun,RoyaleAmmo::Rifle,5);
    add("bar",U::Gun,RoyaleAmmo::Rifle,20);add("nade",U::Throw,RoyaleAmmo::None,3);add("mine",U::Throw,RoyaleAmmo::None,2);return a;
}
static RoyaleThing supply(RoyaleSupply s,int n=1,float left=1){return {"",s,n,left};}
static void twoGunsThenTheOneInHandGivesWay(){
    const auto a=arms();RoyalePack p;CHECK(p.empty()&&!p.armed());
    auto t=p.take({"thompson",RoyaleSupply::None,30,1},a);CHECK(t.took==30&&t.rearmed&&t.back.empty()&&p.held[RoyalePack::First].arm=="thompson");
    t=p.take({"k98",RoyaleSupply::None,5,1},a);CHECK(t.back.empty()&&p.held[RoyalePack::Second].arm=="k98"&&p.armed());
    p.held[RoyalePack::Second].count=2;
    t=p.take({"bar",RoyaleSupply::None,20,1},a,RoyalePack::Second);
    CHECK(t.back.size()==1&&t.back[0].arm=="k98"&&t.back[0].count==2&&p.held[RoyalePack::Second].arm=="bar"&&p.held[RoyalePack::First].arm=="thompson");
    t=p.take({"k98",RoyaleSupply::None,5,1},a,RoyalePack::Pistol);CHECK(t.back[0].arm=="thompson"); // a pistol in hand: the first gives way
}
static void aPistolAndThingsToThrowHaveTheirOwnPlace(){
    const auto a=arms();RoyalePack p;p.take({"colt",RoyaleSupply::None,8,1},a);CHECK(p.held[RoyalePack::Pistol].count==8&&!p.armed());
    auto t=p.take({"nade",RoyaleSupply::None,3,1},a);CHECK(t.took==3&&t.rearmed);t=p.take({"nade",RoyaleSupply::None,3,1},a);CHECK(t.took==2&&p.held[RoyalePack::Throw].count==5);
    CHECK(p.room({"nade",RoyaleSupply::None,3,1},a)==0&&p.take({"nade",RoyaleSupply::None,3,1},a).took==0);
    t=p.take({"mine",RoyaleSupply::None,2,1},a);CHECK(t.back.size()==1&&t.back[0].arm=="nade"&&t.back[0].count==5&&p.held[RoyalePack::Throw].arm=="mine");
    CHECK(p.take({"knife",RoyaleSupply::None,1,1},a).took==0&&p.take({"unknown",RoyaleSupply::None,1,1},a).took==0);
}
static void suppliesHaveALimitAndTheRestStaysWhereItIs(){
    const auto a=arms();RoyalePack p;CHECK(p.take(supply(RoyaleSupply::Rifle,150),a).took==150);CHECK(p.take(supply(RoyaleSupply::Rifle,150),a).took==50);
    CHECK(p.rounds[1]==200&&p.take(supply(RoyaleSupply::Rifle,1),a).took==0);
    CHECK(p.take(supply(RoyaleSupply::Bandage,5),a).took==5&&p.bandages==5);auto back=p.put(RoyaleSupply::Bandage,3);CHECK(back.count==3&&p.bandages==2);
    CHECK(!p.shoots(RoyaleAmmo::Rifle,a));p.take({"k98",RoyaleSupply::None,5,1},a);CHECK(p.shoots(RoyaleAmmo::Rifle,a)&&!p.shoots(RoyaleAmmo::Light,a));
}
static void onlyABetterVestIsWorthTaking(){
    const auto a=arms();RoyalePack p;CHECK(p.take(supply(RoyaleSupply::Vest,1,.6f),a).took==1&&p.vest.level==1);
    CHECK(p.take(supply(RoyaleSupply::Vest,1,.6f),a).took==0);auto t=p.take(supply(RoyaleSupply::Vest,1,1),a);CHECK(t.took==1&&t.back.size()==1&&std::fabs(t.back[0].left-.6f)<1e-5f);
    t=p.take(supply(RoyaleSupply::HeavyVest,1,.3f),a);CHECK(t.took==1&&p.vest.level==2&&t.back[0].supply==RoyaleSupply::Vest);
    CHECK(p.take(supply(RoyaleSupply::Vest),a).took==0&&p.helmet.level==0);CHECK(p.take(supply(RoyaleSupply::HeavyHelmet),a).took==1&&p.helmet.level==2);
    const auto off=p.put(RoyaleSupply::HeavyVest,1);CHECK(off.supply==RoyaleSupply::HeavyVest&&p.vest.level==0);
}
static void aVestStopsAShareUntilItIsThrough(){
    RoyalePack p;CHECK(p.protect(.5f,false)==.5f);p.vest={1,1};p.helmet={2,1};
    CHECK(std::fabs(p.protect(.5f,false)-.35f)<1e-5f&&p.vest.left<1&&p.helmet.left==1);
    CHECK(std::fabs(p.protect(1.f,true)-.55f)<1e-5f&&p.helmet.left<1);
    float got=0;for(int i=0;i<40;++i)got+=.2f-p.protect(.2f,false);CHECK(p.vest.level==0);CHECK(std::fabs(got-(.7f-.15f))<.01f); // it stops so much and no more
    CHECK(p.protect(-1.f,false)==-1.f);
}
static void theDeadLeaveEverything(){
    const auto a=arms();RoyalePack p;p.take({"thompson",RoyaleSupply::None,12,1},a);p.take({"nade",RoyaleSupply::None,3,1},a);p.take(supply(RoyaleSupply::Light,60),a);p.take(supply(RoyaleSupply::FirstAid,1),a);p.take(supply(RoyaleSupply::Helmet,1,.4f),a);
    const auto all=p.spill();CHECK(all.size()==5&&p.empty());bool gun=false,hat=false;for(const auto& t:all){gun|=t.arm=="thompson"&&t.count==12;hat|=t.supply==RoyaleSupply::Helmet&&std::fabs(t.left-.4f)<1e-5f;}CHECK(gun&&hat);
    CHECK(p.spill().empty());
}
static void mendingHasItsLimits(){
    using H=RoyaleHealing;CHECK(H::helps(RoyaleSupply::Bandage,.5f)&&!H::helps(RoyaleSupply::Bandage,.75f)&&H::helps(RoyaleSupply::FirstAid,.9f)&&!H::helps(RoyaleSupply::FirstAid,1)&&!H::helps(RoyaleSupply::Vest,.1f));
    CHECK(std::fabs(H::after(RoyaleSupply::Bandage,.5f)-.65f)<1e-5f&&H::after(RoyaleSupply::Bandage,.7f)==.75f&&H::after(RoyaleSupply::FirstAid,.2f)==1.f&&H::after(RoyaleSupply::Bandage,.9f)==.9f);
}
static void weaponsHaveNames(){
    CHECK(royaleArmTitle("No4Sniper")=="Lee-Enfield scoped"&&royaleArmTitle("bfv_grenadeaxis_5")=="Grenades"&&royaleArmTitle("my_gun")=="My gun"&&royaleArmTitle("Thompson")=="Thompson");
    CHECK((royaleSupplyKey(RoyaleSupply::Vest)=="+6"&&RoyaleThing{"k98",RoyaleSupply::None,1,1}.key()=="k98"));
}
static void everyButtonAsksForWhatItSays(){
    using W=RoyaleAsk::What;const auto a=arms();RoyaleMine m;m.arms=&a;m.open=true;m.pack.held={{{"thompson",20},{"k98",5},{"colt",8},{"nade",2}}};m.pack.rounds={60,40,10,2};
    m.pack.bandages=4;m.pack.firstAid=1;m.pack.vest={2,.5f};m.pack.helmet={1,1};
    for(uint32_t i=0;i<14;++i)m.near.push_back({100+i,i%2?RoyaleThing{"bar",RoyaleSupply::None,20,1}:supply(RoyaleSupply::Light,60),1,i!=4});
    const auto f=royaleInventory(m,{"font",{0,0},.5f});int takes=0,puts=0,mends=0,closes=0;
    for(size_t i=0;i<f.buttons.size();++i){
        const auto& r=f.buttons[i].rectangle;CHECK(r[0]>=0&&r[1]>=0&&r[0]+r[2]<=800&&r[1]+r[3]<=600&&r[2]>=40&&r[3]>=25);
        for(size_t j=i+1;j<f.buttons.size();++j){const auto& o=f.buttons[j].rectangle;CHECK(r[0]+r[2]<=o[0]||o[0]+o[2]<=r[0]||r[1]+r[3]<=o[1]||o[1]+o[3]<=r[1]);}
        if(f.buttons[i].action==royaleCloseAction){++closes;CHECK(!royaleAskOf(f.buttons[i].action));continue;}
        const auto ask=royaleAskOf(f.buttons[i].action);CHECK(ask.has_value());if(!ask)continue;
        if(ask->what==W::Take){++takes;CHECK(ask->thing>=100&&ask->thing!=104);}else if(ask->what==W::Mend)++mends;else{++puts;CHECK(ask->what==W::Put?ask->which<RoyalePack::Places:ask->count>0);}
    }
    CHECK(takes==9&&puts==4+2+6&&mends==2&&closes==1); // ten rows, one of them does not fit him
    CHECK(royaleInventory(RoyaleMine{},{"font",{0,0},1}).buttons.size()==1);CHECK(!royaleAskOf("Royale/9/0/0/0")&&!royaleAskOf("Kit/Close"));
    m.open=false;CHECK(royaleWorn(m,"font",{0,0}).empty());
}
int main(){
#define RUN(t) current=#t;t()
    RUN(twoGunsThenTheOneInHandGivesWay);RUN(aPistolAndThingsToThrowHaveTheirOwnPlace);RUN(suppliesHaveALimitAndTheRestStaysWhereItIs);RUN(onlyABetterVestIsWorthTaking);
    RUN(aVestStopsAShareUntilItIsThrough);RUN(theDeadLeaveEverything);RUN(mendingHasItsLimits);RUN(weaponsHaveNames);RUN(everyButtonAsksForWhatItSays);
    std::cout<<(failures?"royale pack tests FAILED\n":"royale pack tests passed\n");return failures!=0;
}
