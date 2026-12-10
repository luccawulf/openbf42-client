// SPDX-License-Identifier: GPL-3.0-or-later
// The Battlefield Vietnam app's game profile and its import (BFV port, phase 0).
// Runs on any machine: g++ -std=c++17 -Isrc -Iios tests/bfv_game.cpp
#include "game_profile.hpp"
#include "game_import.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>

using namespace bf::ios;
namespace fs=std::filesystem;
static const char* current="";
static fs::path root;
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";fs::remove_all(root);std::exit(1);}}while(0)

static void put(const fs::path& file,size_t size=10){
    fs::create_directories((root/file).parent_path());std::ofstream(root/file,std::ios::binary)<<std::string(size,'x');
}
static std::set<std::string> targets(const ImportPlan& plan){
    std::set<std::string> result;for(const auto& file:plan.files)result.insert(file.second.generic_string());return result;
}
// The retail layout: BfVietnam.exe beside Mods, the levels under Archives/BfVietnam/Levels.
static void vietnam(const fs::path& at){
    put(at/"BfVietnam.exe");put(at/"Mods"/"BfVietnam"/"init.con");put(at/"Mods"/"BfVietnam"/"Archives"/"objects.rfa",100);
    put(at/"Mods"/"BfVietnam"/"Archives"/"BfVietnam"/"Levels"/"Operation_Irving.rfa");
}

static void theProfilesNameEachGamesFolders(){
    current="profiles";
    CHECK(std::string(bf::vietnamProfile.program)=="BfVietnam.exe");
    CHECK(bf::levelsFolder(bf::vietnamProfile).generic_string()=="Mods/BfVietnam/Archives/BfVietnam/Levels");
    CHECK(bf::levelsFolder(bf::bf1942Profile).generic_string()=="Mods/BF1942/Archives/bf1942/levels");
    CHECK(std::string(bf::bf1942Profile.firstLevel)=="Wake.rfa");
}
// Patches ship as Level_001.rfa beside Level.rfa; the "alt" layouts are levels of their own.
static void levelsMergeTheirPatchArchives(){
    current="level names";
    for(const auto* name:{"Hue.rfa","Hue_001.rfa","Hue_alt.rfa","Hue_alt_001.rfa","Saigon68.rfa","Fall_of_Saigon.RFA","readme.txt"})
        put(fs::path("levels")/name);
    fs::create_directories(root/"levels"/"Folder.rfa");
    const auto names=bf::levelNames(root/"levels");
    CHECK((names==std::vector<std::string>{"Fall_of_Saigon","Hue","Hue_alt","Saigon68"}));
    CHECK(bf::levelTitle("Operation_Flaming_Dart")=="Operation Flaming Dart");
    CHECK(bf::levelTitle("Hue_alt")=="Hue (alternative)");
    CHECK(bf::levelNames(root/"missing").empty());
}
static void findsAVietnamInstall(){
    current="finds BFV";
    vietnam("bfv");put("bfv/Mods/BfVietnam/Music/music1.bik");put("bfv/Mods/BfVietnam/Logs/a.log");
    const auto plan=planImport(root/"bfv",{},{},nullptr,bf::vietnamProfile);
    CHECK(plan.kind==ImportKind::Game);CHECK(plan.problem.empty());
    CHECK(targets(plan).count("Mods/BfVietnam/Archives/BfVietnam/Levels/Operation_Irving.rfa"));
    CHECK(targets(plan).count("Mods/BfVietnam/Music/music1.bik"));
    CHECK(!targets(plan).count("Mods/BfVietnam/Logs/a.log"));
    CHECK(!targets(plan).count("BfVietnam.exe")); // the app never needs the program
}
static void findsItOneFolderDownAndTakesNoOtherMods(){
    current="one folder down";
    vietnam(fs::path("EA GAMES")/"Battlefield Vietnam");put("EA GAMES/Battlefield Vietnam/Mods/EoD/init.con");
    const auto plan=planImport(root/"EA GAMES",{},{},nullptr,bf::vietnamProfile);
    CHECK(plan.kind==ImportKind::Game);CHECK(plan.source.filename()=="Battlefield Vietnam");
    CHECK(!targets(plan).count("Mods/EoD/init.con"));
}
static void saysWhatIsMissingForVietnam(){
    current="BFV missing";
    put("noexe/Mods/BfVietnam/init.con");
    auto plan=planImport(root/"noexe",{},{},nullptr,bf::vietnamProfile);
    CHECK(plan.kind==ImportKind::Unknown);CHECK(plan.problem.find("BfVietnam.exe")!=std::string::npos);
    put("nomaps/BfVietnam.exe");put("nomaps/Mods/BfVietnam/init.con");
    plan=planImport(root/"nomaps",{},{},nullptr,bf::vietnamProfile);
    CHECK(plan.problem.find("Operation_Irving.rfa")!=std::string::npos);CHECK(plan.files.empty());
}
// Each app takes only its own game: BF1942 in OpenBF42, Battlefield Vietnam here.
static void eachAppRefusesTheOtherGame(){
    current="other game";
    vietnam("v");put("w/BF1942.exe");put("w/Mods/bf1942/init.con");put("w/Mods/bf1942/Archives/bf1942/levels/Wake.rfa");
    auto plan=planImport(root/"w",{},{},nullptr,bf::vietnamProfile);
    CHECK(plan.kind==ImportKind::Unknown);CHECK(plan.problem.find("Battlefield Vietnam")!=std::string::npos);
    plan=planImport(root/"v");
    CHECK(plan.kind==ImportKind::Unknown);
}
static void aVietnamModIsAddedLikeAnyMod(){
    current="BFV mod";
    put("EoD/init.con");put("EoD/Archives/objects.rfa");
    const auto plan=planImport(root/"EoD",{},{},nullptr,bf::vietnamProfile);
    CHECK(plan.kind==ImportKind::Mod);CHECK(plan.modName=="EoD");
    put("data/Mods/BfVietnam/init.con");put("data/Mods/EoD/init.con");
    const auto mods=removableMods(root/"data");
    CHECK(mods.size()==1);CHECK(mods.front().name=="EoD"); // the game itself is never offered for removal
}

int main(){
    root=fs::temp_directory_path()/"bfv_game_test";fs::remove_all(root);fs::create_directories(root);
    theProfilesNameEachGamesFolders();
    levelsMergeTheirPatchArchives();
    findsAVietnamInstall();
    findsItOneFolderDownAndTakesNoOtherMods();
    saysWhatIsMissingForVietnam();
    eachAppRefusesTheOtherGame();
    aVietnamModIsAddedLikeAnyMod();
    fs::remove_all(root);
    std::cout<<"7 BF Vietnam game tests passed\n";
}
