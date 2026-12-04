// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Isrc tests/texture_archives.cpp
// The Original/HD switch: docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md
#include "texture_archives.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static const std::filesystem::path original="Data/Mods/bf1942/Archives/texture.rfa",hd="HD Textures/Mods/bf1942/Archives/texture.rfa";

static void hdWinsWhenOnAndPresent(){CHECK(chosenTextureArchive(original,hd,true)==hd);}
static void originalWinsWhenOff(){CHECK(chosenTextureArchive(original,hd,false)==original);}
static void aMissingHdCopyKeepsTheOriginal(){CHECK(chosenTextureArchive(original,{},true)==original);}
static void aMissingOriginalFallsBackToHd(){CHECK(chosenTextureArchive({},hd,false)==hd);CHECK(chosenTextureArchive({},hd,true)==hd);}
static void bothMissingMountsNothing(){CHECK(chosenTextureArchive({},{},true).empty());CHECK(chosenTextureArchive({},{},false).empty());}
static void onlyTextureArchivesAreSwapped(){
    CHECK(isTextureArchive("texture.rfa"));CHECK(isTextureArchive("Texture_001.RFA"));
    CHECK(!isTextureArchive("texture_002.rfa"));CHECK(!isTextureArchive("standardMesh.rfa"));CHECK(!isTextureArchive("menu_001.rfa"));
    CHECK(!isTextureArchive("Bf1942/game.rfa"));
}
static void theChoiceIsKeptForTheNextMount(){
    CHECK(!textureArchiveChoice().useHd);CHECK(textureArchiveChoice().hdRoot.empty()); // the Mac never sets it
    setTextureArchiveChoice({"HD Textures",true});
    CHECK(textureArchiveChoice().useHd);CHECK(textureArchiveChoice().hdRoot=="HD Textures");
}
int main(){
#define RUN(test) current=#test;test()
    RUN(hdWinsWhenOnAndPresent);
    RUN(originalWinsWhenOff);
    RUN(aMissingHdCopyKeepsTheOriginal);
    RUN(aMissingOriginalFallsBackToHd);
    RUN(bothMissingMountsNothing);
    RUN(onlyTextureArchivesAreSwapped);
    RUN(theChoiceIsKeptForTheNextMount);
    std::cout<<"texture archive tests passed"<<std::endl;
}
