// SPDX-License-Identifier: GPL-3.0-or-later
// A state selection with a stray word is reported and skipped, as the original console does,
// in all three readers of the animation scripts. BF1918 3.4b's AnimationStatesCameraShakesDrunk.con
// line 202 reads "AnimationStateMachine.setactiveState Ub_LieBottleHeal ." and stopped Broodseinde loading.
// Run (Linux; the readers need parts of the engine they never call here):
//   g++ -std=c++17 -I<simd stand-in> -Isrc -Ivendor/minilzo -ffunction-sections -Wl,--gc-sections
//     -Wl,--unresolved-symbols=ignore-in-object-files tests/animation_argument_count.cpp src/animation_script.cpp
//     src/animation_profile.cpp src/camera_shake.cpp src/animation_state.cpp src/vfs.cpp src/rfa.cpp
//     src/collision_transform.cpp src/vehicle_turret.cpp src/collision_mesh.cpp src/game_mods.cpp vendor/minilzo/minilzo.c
#include "../src/animation_script.hpp"
#include "../src/animation_profile.hpp"
#include "../src/camera_shake.hpp"
#include "../src/animation_script_syntax.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)

static const std::string source=
    "AnimationStateMachine.init\n"
    "AnimationStateMachine.createState Stand\n"
    "AnimationStateMachine.createState A\n"
    "AnimationStateMachine.createState B\n"
    "AnimationStateMachine.setactiveState A\n"
    "AnimationStateMachine.setCameraShakePitch 0 2 3\n"
    "AnimationStateMachine.setCameraShakeTimeToShake 0 1\n"
    "AnimationStateMachine.setactiveState B .\n"            // line 8: one word too many
    "AnimationStateMachine.setCameraShakePitch 0 5 3\n"     // so this still goes to A
    "AnimationStateMachine.createState C extra\n"            // line 10: likewise for a creation
    "AnimationStateMachine.createState D\n";

static void theFullReaderReportsAndCarriesOn(){
    current="full reader";
    const auto full=loadAnimationScript([](const auto&)->std::optional<std::string>{return source;},
        [](const auto&){return true;},"fixture.con");
    CHECK((full.diagnostics==std::vector<std::string>{
        "fixture.con:8: Too many arguments, the max no of arguments is 1!",
        "fixture.con:10: Too many arguments, the max no of arguments is 1!"}));
    CHECK(full.definitions.states.size()==4); // Stand, A, B, D: C was never created
    CHECK(full.definitions.states.at(1).cameraShake[0].at("pitch").at(0)==5); // still A's
}
static void theSelectedReaderCarriesOn(){
    current="selected reader";
    const auto projection=loadAnimationProjection([](const std::string&){return source;},"fixture.con",{"A","B","D"});
    CHECK(projection.definitions.states.size()==3);
}
static void theCameraShakeReaderCarriesOn(){
    current="camera shake reader";
    const auto camera=CameraShakeDefinitions::load([](const std::string&){return source;},"fixture.con",{"A"});
    CHECK(camera.issues.empty());
    CHECK(camera.find("A")&&camera.find("A")->pitch.amplitude==5);
}

// BF1918 3.4b's 1panimationstweaking.con:1918 is "rem-------": not the rem keyword, and with no dot
// it is reported as Wrong syntax and skipped, so the next line still sets the speed.
static const std::string remSource=
    "AnimationStateMachine.init\n"
    "AnimationStateMachine.createState A\n"
    "AnimationStateMachine.addAnimation A.baf 3 1\n"
    "rem Axe\n"
    "rem-------\n"
    "AnimationStateMachine.set3pAnimationSpeed A 1.25\n";
static void remRunIntoDashesIsReportedAndSkipped(){
    current="rem run into dashes";
    const auto full=loadAnimationScript([](const auto&)->std::optional<std::string>{return remSource;},
        [](const auto&){return true;},"fixture.con");
    CHECK((full.diagnostics==std::vector<std::string>{"fixture.con:5: Wrong syntax! (rem run into punctuation)"}));
    CHECK(full.definitions.states.at(0).clips.at(0).speed==1.25f);
    const auto projection=loadAnimationProjection([](const std::string&){return remSource;},"fixture.con",{"A"});
    CHECK(projection.definitions.states.at(0).clips.at(0).speed==1.25f);
    const auto camera=CameraShakeDefinitions::load([](const std::string&){return remSource;},"fixture.con",{"A"});
    (void)camera; // reads past the line without stopping
    // A real comment, and a dotted command that happens to start with "rem", are not this.
    CHECK(animationScriptSeparator({"rem"})==AnimationScriptSeparator::None);
    CHECK(animationScriptSeparator({"remove.thing"})==AnimationScriptSeparator::None);
    CHECK(animationScriptSeparator({"remote"})==AnimationScriptSeparator::None);
}

int main(){
    theFullReaderReportsAndCarriesOn();
    theSelectedReaderCarriesOn();
    theCameraShakeReaderCarriesOn();
    remRunIntoDashesIsReportedAndSkipped();
    std::cout<<"4 animation script typo tests passed\n";
}
