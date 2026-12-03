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

// HD Remaster textures and files already on the device: docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md
static bool stubHd(const fs::path& file){std::error_code error;return fs::file_size(file,error)==999;} // stands in for reading the headers
static ImportPlan planWith(const fs::path& picked,const fs::path& data,const fs::path& hd="HD"){return planImport(root/picked,root/data,root/hd,stubHd);}
static std::set<std::string> hdTargets(const ImportPlan& plan){
    std::set<std::string> result;for(const auto& file:plan.hdFiles)result.insert(file.second.generic_string());return result;
}
static void putText(const fs::path& file,const std::string& text){
    fs::create_directories((root/file).parent_path());std::ofstream(root/file,std::ios::binary)<<text;
}
// The same game, as an earlier import left it in Data.
static void installed(const fs::path& data,size_t texture=100){
    put(data/"BF1942.exe");put(data/"Mods"/"BF1942"/"init.con");put(data/"Mods"/"BF1942"/"Archives"/"texture.rfa",texture);
    put(data/"Mods"/"BF1942"/"Archives"/"bf1942"/"levels"/"Wake.rfa");
}
static void skipsFilesAlreadyOnTheDevice(){
    game("again");installed("againData");const auto plan=planWith("again","againData");
    CHECK(plan.kind==ImportKind::Game);CHECK(plan.files.empty());CHECK(plan.hdFiles.empty());CHECK(plan.bytes==0);CHECK(plan.unchanged==4);
}
static void copiesAFileThatChangedInItsLastMegabyte(){
    game("changed");installed("changedData");putText("changedData/Mods/BF1942/Archives/bf1942/levels/Wake.rfa","xxxxxxxxxy");
    const auto plan=planWith("changed","changedData");
    CHECK(targets(plan)==(std::set<std::string>{"Mods/BF1942/Archives/bf1942/levels/Wake.rfa"}));CHECK(plan.bytes==10);CHECK(plan.unchanged==3);
}
static void hdTextureArchivesGoToTheHdFolder(){
    game("hd");put("hd/mods/Bf1942/Archives/texture.rfa",999);const auto plan=planWith("hd","hdData","hdHD");
    CHECK(plan.kind==ImportKind::Game);
    CHECK(hdTargets(plan)==(std::set<std::string>{"Mods/BF1942/Archives/texture.rfa"}));
    CHECK(!targets(plan).count("Mods/BF1942/Archives/texture.rfa"));CHECK(targets(plan).count("BF1942.exe"));
    CHECK(plan.bytes==999+30);
}
static void originalTextureArchivesStayInData(){
    game("orig");const auto plan=planWith("orig","origData");
    CHECK(targets(plan).count("Mods/BF1942/Archives/texture.rfa"));CHECK(plan.hdFiles.empty());
}
static void importingTheSameHdFilesTwiceCopiesNothing(){
    game("twice");put("twice/mods/Bf1942/Archives/texture.rfa",999);
    installed("twiceData");put("twiceHD/Mods/bf1942/Archives/texture.rfa",999);
    const auto plan=planWith("twice","twiceData","twiceHD");
    CHECK(plan.files.empty());CHECK(plan.hdFiles.empty());CHECK(plan.bytes==0);CHECK(plan.unchanged==4);
}
static void aFolderWithOnlyHdArchivesIsAccepted(){
    put("hdonly/Mods/XPack1/Archives/Texture.rfa",999);put("hdonly/Mods/XPack1/Archives/objects.rfa",999);put("hdonly/readme.txt");
    const auto plan=planWith("hdonly","hdonlyData");
    CHECK(plan.kind==ImportKind::HdTextures);CHECK(plan.problem.empty());CHECK(plan.files.empty());
    CHECK(hdTargets(plan)==(std::set<std::string>{"Mods/XPack1/Archives/Texture.rfa"}));CHECK(plan.bytes==999);
}
static void aFolderWithOnlyOriginalArchivesSaysWhatIsMissing(){
    put("plain/Mods/bf1942/Archives/texture.rfa",100);const auto plan=planWith("plain","plainData");
    CHECK(plan.kind==ImportKind::Unknown);CHECK(plan.problem.find("BF1942.exe")!=std::string::npos);
    CHECK(plan.problem.find("HD Remaster")!=std::string::npos);CHECK(plan.files.empty());CHECK(plan.hdFiles.empty());
}
static void onlyTextureArchivesAreCheckedForHd(){
    game("objs");put("objs/mods/Bf1942/Archives/objects.rfa",999);const auto plan=planWith("objs","objsData");
    CHECK(targets(plan).count("Mods/BF1942/Archives/objects.rfa"));CHECK(plan.hdFiles.empty());
}
static void removesTheHdFolderAndReportsItsSize(){
    put("HDrm/Mods/bf1942/Archives/texture.rfa",999);put("HDrm/Mods/XPack1/Archives/Texture.rfa",1);
    CHECK(hdTextureBytes(root/"HDrm")==1000);CHECK(hdTextureBytes(root/"HDnone")==0);
    std::string problem;CHECK(removeHdTextures(root/"HDrm",problem));CHECK(problem.empty());CHECK(!fs::exists(root/"HDrm"));
    CHECK(!removeHdTextures(root/"HDnone",problem));CHECK(!problem.empty());
}
static void sameFileComparesSizeAndBothEnds(){
    putText("same/a","hello world");putText("same/b","hello world");putText("same/c","hello worlD");putText("same/d","hello");
    CHECK(sameFile(root/"same/a",root/"same/b"));CHECK(!sameFile(root/"same/a",root/"same/c"));CHECK(!sameFile(root/"same/a",root/"same/d"));
    CHECK(!sameFile(root/"same/a",root/"same/missing"));
}

// The switch greys out a set that isn't on the device.
static void findsTextureArchivesInEitherFolder(){
    put("SetA/Mods/XPack2/Archives/TEXTURE_001.RFA");CHECK(holdsTextureArchives(root/"SetA"));
    put("SetB/Mods/bf1942/Archives/objects.rfa");put("SetB/Mods/DesertCombat/Archives/texture.rfa");CHECK(!holdsTextureArchives(root/"SetB"));
    CHECK(!holdsTextureArchives(root/"SetMissing"));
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
    RUN(skipsFilesAlreadyOnTheDevice);
    RUN(copiesAFileThatChangedInItsLastMegabyte);
    RUN(hdTextureArchivesGoToTheHdFolder);
    RUN(originalTextureArchivesStayInData);
    RUN(importingTheSameHdFilesTwiceCopiesNothing);
    RUN(aFolderWithOnlyHdArchivesIsAccepted);
    RUN(aFolderWithOnlyOriginalArchivesSaysWhatIsMissing);
    RUN(onlyTextureArchivesAreCheckedForHd);
    RUN(removesTheHdFolderAndReportsItsSize);
    RUN(sameFileComparesSizeAndBothEnds);
    RUN(findsTextureArchivesInEitherFolder);
    fs::remove_all(root);
    std::cout<<"23 import tests passed\n";
}
