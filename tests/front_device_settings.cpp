// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Isrc tests/front_device_settings.cpp
#include "front_credits.hpp"
#include "front_device_settings.hpp"
#include "front_list_click.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <vector>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b){return std::fabs(a-b)<.001f;}
struct View {std::map<std::string,float> numbers;};

static void everySliderOnThePagesHasAValue(){ // a missing one would stop the menu with an error
    FrontDeviceSettings settings;View view;settings.bind(view);
    for(const auto* name:{"Options/Sound/MasterVolume","Options/Sound/MusicVolume","Options/Sound/SoundDetail","Options/Video/GraphicsQuality",
        "Options/Video/EffectsQuality","Options/Video/DetailTexture","Options/Video/Viewdistance"})CHECK(view.numbers.count(name)==1);
}
static void onlyWhatWorksCanBeChanged(){
    FrontDeviceSettings settings;
    CHECK(settings.set("Options/Sound/MasterVolume",40));CHECK(!settings.set("Options/Video/Viewdistance",60));CHECK(!settings.set("Something/Else",1));
    View view;settings.bind(view);CHECK(view.numbers["Options/Sound/MasterVolume"]==40);CHECK(view.numbers["Options/Video/Viewdistance"]==100);
    CHECK(FrontDeviceSettings::adjustable("Options/Sound/MusicOnOff"));CHECK(!FrontDeviceSettings::adjustable("Options/Sound/Channel"));
}
static void shadowsAndLightmapsAreRealSwitches(){
    FrontDeviceSettings settings;CHECK(settings.shadows());CHECK(settings.lightmaps());
    CHECK(settings.set("Options/Video/Shadows",0));CHECK(!settings.shadows());CHECK(settings.set("Options/Video/Lightmaps",0));CHECK(!settings.lightmaps());
}
static void valuesStayInRange(){
    FrontDeviceSettings settings;settings.set("Options/Sound/MasterVolume",400);CHECK(near(settings.effectsGain(),1));
    settings.set("Options/Sound/MasterVolume",-3);CHECK(settings.effectsGain()==0);settings.set("Options/Sound/MasterVolume",NAN);CHECK(settings.effectsGain()==0);
    settings.set("Options/Video/GraphicsQuality",9);CHECK(settings.graphicsQuality()==3);settings.set("Options/Video/GraphicsQuality",1.6f);CHECK(settings.graphicsQuality()==2);
}
static void volumesCombineLikeTheOriginal(){
    FrontDeviceSettings settings;settings.set("Options/Sound/MasterVolume",50);settings.set("Options/Sound/MusicVolume",50);
    CHECK(near(settings.effectsGain(),.5f));CHECK(near(settings.musicGain(),.25f));
    settings.set("Options/Sound/MusicOnOff",0);CHECK(settings.musicGain()==0);CHECK(near(settings.effectsGain(),.5f));
    settings.set("Options/Sound/MusicOnOff",1);settings.set("Options/Sound/DisableSound",1);CHECK(settings.musicGain()==0);CHECK(settings.effectsGain()==0);
}

struct Text {std::array<float,4> rectangle,rgba;std::optional<std::array<float,4>> clip;};
static std::vector<Text> page(){return {{{0,10,800,20},{1,1,1,1},{}},{{40,515,350,20},{1,1,1,.5f},{}},{{40,6660,350,20},{1,1,1,.5f},{}},{{0,85,800,20},{1,1,1,1},{}}};}
static void creditsStartAtTheBottomAndMoveUp(){
    auto draws=page();scrollCredits(draws,1,3,0);CHECK(draws.size()==3);CHECK(draws[1].rectangle[1]==515);CHECK(draws[1].rgba[3]==1);CHECK(draws[1].clip.has_value());
    draws=page();scrollCredits(draws,1,3,100);CHECK(draws[1].rectangle[1]==415);
    CHECK(draws[0].rectangle[1]==10);CHECK(!draws[0].clip);CHECK(draws.back().rectangle[1]==85);CHECK(!draws.back().clip); // the rest of the page stays put
}
static void creditsEndWithTheLastLineAndStartAgain(){
    auto draws=page();scrollCredits(draws,1,3,6300);CHECK(draws.size()==3);CHECK(draws[1].rectangle[1]==360); // only the last line is left
    draws=page();scrollCredits(draws,1,3,creditsLength(page(),1,3)+100);CHECK(draws[1].rectangle[1]==415);
}

static void theSlidersStartAtWhatIsHeardNow(){ // the game mixes world sounds at 75 percent
    FrontDeviceSettings settings;settings.startFrom(.3f);CHECK(near(settings.musicGain(),.3f));CHECK(near(settings.effectsGain(),.75f));CHECK(near(settings.worldGain(),1));
    settings.startFrom(0);CHECK(settings.musicGain()==0);settings.set("Options/Sound/MusicOnOff",1);CHECK(near(settings.musicGain(),.75f));
    settings.set("Options/Sound/MasterVolume",100);CHECK(near(settings.worldGain(),4/3.f));settings.set("Options/Sound/DisableSound",1);CHECK(settings.worldGain()==0);
}
static bool click(FrontListClick& clicks,const char* list,size_t row,bool quick){clicks.begin();return clicks.second(list,row,quick);}
static void onlyTwoQuickClicksOnOneRowActivateIt(){
    FrontListClick clicks;CHECK(!click(clicks,"maps",3,false));CHECK(click(clicks,"maps",3,true));
    CHECK(!click(clicks,"maps",3,true));CHECK(click(clicks,"maps",3,true)); // clicks 3 and 4 are a second double-click
    CHECK(!click(clicks,"maps",4,false));CHECK(!click(clicks,"maps",5,true));CHECK(!click(clicks,"chosen",5,true));
    CHECK(!click(clicks,"chosen",5,false)); // too slow
}
static void aClickElsewhereStartsOver(){
    FrontListClick clicks;CHECK(!click(clicks,"maps",3,false));clicks.begin();CHECK(!click(clicks,"maps",3,true));
}

int main(){
#define RUN(test) current=#test;test()
    RUN(everySliderOnThePagesHasAValue);
    RUN(onlyWhatWorksCanBeChanged);
    RUN(shadowsAndLightmapsAreRealSwitches);
    RUN(valuesStayInRange);
    RUN(volumesCombineLikeTheOriginal);
    RUN(creditsStartAtTheBottomAndMoveUp);
    RUN(creditsEndWithTheLastLineAndStartAgain);
    RUN(theSlidersStartAtWhatIsHeardNow);
    RUN(onlyTwoQuickClicksOnOneRowActivateIt);
    RUN(aClickElsewhereStartsOver);
    std::cout<<"10 menu page tests passed"<<std::endl;
}
