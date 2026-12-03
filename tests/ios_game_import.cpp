// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Iios tests/ios_game_import.cpp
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
static void game(const fs::path& at){
    put(at/"BF1942.EXE");put(at/"mods"/"Bf1942"/"init.con");put(at/"mods"/"Bf1942"/"Archives"/"texture.rfa",100);
    put(at/"mods"/"Bf1942"/"Archives"/"bf1942"/"levels"/"Wake.rfa");
}
static void findsAGameInAnyLetterCase(){
    game("game");const auto plan=planImport(root/"game");
    CHECK(plan.kind==ImportKind::Game);CHECK(plan.problem.empty());
    CHECK(targets(plan).count("BF1942.exe"));
    CHECK(targets(plan).count("Mods/BF1942/Archives/texture.rfa"));CHECK(plan.bytes==130);
}
static void findsAGameOneFolderDown(){
    game(fs::path("EA GAMES")/"Battlefield 1942");const auto plan=planImport(root/"EA GAMES");
    CHECK(plan.kind==ImportKind::Game);CHECK(plan.source.filename()=="Battlefield 1942");
}
// An install can hold hundreds of gigabytes of mods; those are added one at a time.
static void takesTheExpansionsButLeavesModsForLater(){
    game("modded");put("modded/Mods/DesertCombat/init.con");put("modded/Mods/xpack1/init.con");put("modded/Mods/XPack2/Archives/objects.rfa");
    const auto plan=planImport(root/"modded");
    CHECK(targets(plan).count("Mods/XPack1/init.con"));CHECK(targets(plan).count("Mods/XPack2/Archives/objects.rfa"));
    CHECK(!targets(plan).count("Mods/DesertCombat/init.con"));
}
static void keepsMusicAndMoviesButSkipsWhatTheAppCannotUse(){
    game("skip");for(const auto* name:{"Movies/intro.bik","Music/Menu.bik","Mod.dll","logs/a.log","run.exe","readme.txt"})put(fs::path("skip/Mods/bf1942")/name);
    const auto names=targets(planImport(root/"skip"));
    CHECK(names.count("Mods/BF1942/Music/Menu.bik")); // the engine decodes menu music itself
    CHECK(names.count("Mods/BF1942/Movies/intro.bik")); // joining a server needs the movie sizes
    CHECK(names.count("Mods/BF1942/readme.txt"));
    for(const auto* name:{"Mod.dll","logs/a.log","run.exe"})CHECK(!names.count(std::string("Mods/BF1942/")+name));
}
static void saysWhatIsMissing(){
    put("noexe/Mods/bf1942/init.con");put("noexe/Mods/bf1942/Archives/texture.rfa");
    auto plan=planImport(root/"noexe");CHECK(plan.kind==ImportKind::Unknown);CHECK(plan.problem.find("BF1942.exe")!=std::string::npos);
    put("nomaps/BF1942.exe");put("nomaps/Mods/bf1942/init.con");
    plan=planImport(root/"nomaps");CHECK(plan.kind==ImportKind::Unknown);CHECK(plan.problem.find("Wake.rfa")!=std::string::npos);
    CHECK(plan.files.empty());
}
static void recognizesAMod(){
    put("DesertCombat/init.con");put("DesertCombat/Archives/objects.rfa");put("DesertCombat/Movies/x.bik");
    const auto plan=planImport(root/"DesertCombat");
    CHECK(plan.kind==ImportKind::Mod);CHECK(plan.modName=="DesertCombat");
    CHECK(targets(plan)==(std::set<std::string>{"Mods/DesertCombat/init.con","Mods/DesertCombat/Archives/objects.rfa","Mods/DesertCombat/Movies/x.bik"}));
}
static void refusesUnrelatedFolders(){
    put("photos/cat.jpg");auto plan=planImport(root/"photos");
    CHECK(plan.kind==ImportKind::Unknown);CHECK(!plan.problem.empty());CHECK(plan.files.empty());
    plan=planImport(root/"does-not-exist");CHECK(plan.kind==ImportKind::Unknown);CHECK(!plan.problem.empty());
}
static void theBaseGameFolderAloneIsNotAMod(){
    put("bf1942/init.con");const auto plan=planImport(root/"bf1942");
    CHECK(plan.kind==ImportKind::Unknown);CHECK(plan.problem.find("BF1942.exe")!=std::string::npos);
}

// iOS storage is case-sensitive, so a second spelling would become a second game.
static void reusesTheSpellingAlreadyOnTheDevice(){
    put("Data/Mods/bf1942/init.con");put("Data/Mods/bf1942/archives/texture.rfa");
    CHECK(resolveTarget(root/"Data","Mods/BF1942/Archives/texture.rfa")==root/"Data"/"Mods"/"bf1942"/"archives"/"texture.rfa");
    CHECK(resolveTarget(root/"Data","Mods/BF1942/Archives/new.rfa")==root/"Data"/"Mods"/"bf1942"/"archives"/"new.rfa");
    CHECK(resolveTarget(root/"Empty","Mods/BF1942/init.con")==root/"Empty"/"Mods"/"BF1942"/"init.con");
}

static std::set<std::string> names(const std::vector<InstalledMod>& mods){
    std::set<std::string> result;for(const auto& mod:mods)result.insert(mod.name);return result;
}
static void listsModsButNotTheGameItself(){
    for(const auto* base:{"bf1942","XPack1","xpack2"})put(fs::path("List/Mods")/base/"init.con");
    put("List/mods.txt");put("List/Mods/notes/readme.txt");
    put("List/Mods/Zombies/INIT.CON");put("List/Mods/DesertCombat/init.con",10);put("List/Mods/DesertCombat/Archives/objects.rfa",500);
    const auto mods=removableMods(root/"List");
    CHECK(names(mods)==(std::set<std::string>{"DesertCombat","Zombies"}));
    CHECK(mods.front().name=="DesertCombat");CHECK(mods.front().bytes==510);
    CHECK(removableMods(root/"nothing-here").empty());
}
static void removesOnlyTheChosenMod(){
    put("Gone/Mods/bf1942/init.con");put("Gone/Mods/Keep/init.con");put("Gone/Mods/Drop/init.con");put("Gone/Mods/Drop/Archives/a.rfa");
    std::string problem;CHECK(removeMod(root/"Gone","Drop",problem));CHECK(problem.empty());
    CHECK(!fs::exists(root/"Gone/Mods/Drop"));CHECK(fs::exists(root/"Gone/Mods/Keep/init.con"));CHECK(fs::exists(root/"Gone/Mods/bf1942/init.con"));
}
static void neverRemovesTheGameOrAnythingElse(){
    put("Safe/BF1942.exe");put("Safe/Mods/bf1942/init.con");put("Safe/Mods/XPack1/init.con");put("Safe/Mods/notes/readme.txt");put("outside/init.con");
    for(const auto* name:{"bf1942","BF1942","XPack1","notes","",".","..","../../outside","missing"}){
        std::string problem;CHECK(!removeMod(root/"Safe",name,problem));CHECK(!problem.empty());
    }
    for(const auto* file:{"Safe/BF1942.exe","Safe/Mods/bf1942/init.con","Safe/Mods/XPack1/init.con","Safe/Mods/notes/readme.txt","outside/init.con"})CHECK(fs::exists(root/file));
}

int main(){
    root=fs::temp_directory_path()/("openbf42-import-"+std::to_string(std::rand())+"-"+std::to_string(size_t(&root)));
    fs::remove_all(root);fs::create_directories(root);
#define RUN(test) current=#test;test()
    RUN(findsAGameInAnyLetterCase);
    RUN(findsAGameOneFolderDown);
    RUN(takesTheExpansionsButLeavesModsForLater);
    RUN(keepsMusicAndMoviesButSkipsWhatTheAppCannotUse);
    RUN(saysWhatIsMissing);
    RUN(recognizesAMod);
    RUN(refusesUnrelatedFolders);
    RUN(theBaseGameFolderAloneIsNotAMod);
    RUN(reusesTheSpellingAlreadyOnTheDevice);
    RUN(listsModsButNotTheGameItself);
    RUN(removesOnlyTheChosenMod);
    RUN(neverRemovesTheGameOrAnythingElse);
    fs::remove_all(root);
    std::cout<<"12 import tests passed\n";
}
