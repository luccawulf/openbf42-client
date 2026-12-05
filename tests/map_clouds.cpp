// SPDX-License-Identifier: GPL-3.0-or-later
// Which cloud layers a map's sky file sets up, which picture they use, and who draws them.
// clang++ -std=c++17 -Isrc tests/map_clouds.cpp
#include "map_clouds.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <set>

static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-4f){return std::fabs(a-b)<by;}

static const char* wake="GeometryTemplate.create StandardMesh SkyBox\nSky.initSky\nSky.addCloud\nCloud.setName cloud_0\n"
    "Cloud.setSrcBlend BMSourceAlpha\nCloud.setDstBlend BMInvSourceAlpha\nCloud.setTexScale 8\nCloud.setSpeed -0.03 0.015\n"
    "Cloud.setHeight 3500\nSky.changeOfsCloudHeight 2500\nSky.setCloudFog 0\n";
static void readsWakesLayer(){auto l=bf::readMapCloudLayers(wake);CHECK(l.size()==1);CHECK(l[0].height==3500);CHECK(l[0].tiling==8);
    CHECK(near(l[0].speed[0],-.03f));CHECK(near(l[0].speed[1],.015f));CHECK(l[0].texture.empty());}
static void settingsWithoutAddCloudAreIgnored(){CHECK(bf::readMapCloudLayers("Sky.initSky\nCloud.setHeight 3500\n").empty());}
static void commandsAreCaseInsensitive(){auto l=bf::readMapCloudLayers("sky.ADDCLOUD\ncloud.setheight 2000\nrem Cloud.setHeight 9\n");
    CHECK(l.size()==1&&l[0].height==2000);}
static void eachAddCloudStartsALayer(){auto l=bf::readMapCloudLayers("Sky.addCloud\nCloud.setHeight 1000\nSky.addCloud\nCloud.setHeight 2000\n");
    CHECK(l.size()==2&&l[0].height==1000&&l[1].height==2000);}
static void theTextureNameGetsDds(){CHECK(bf::readMapCloudLayers("Sky.addCloud\nCloud.setTexture Texture/Clouds_Desert\n")[0].texture=="texture/clouds_desert.dds");}
static void aMissingPictureFallsBack(){
    bf::MapCloudLayer l;l.texture="texture/mine.dds";
    auto only=[](std::set<std::string> s){return [s](const std::string& p){return s.count(p)>0;};};
    CHECK(bf::cloudPicturePath(l,only({"texture/mine.dds","texture/cloud1.dds"}))=="texture/mine.dds");
    CHECK(bf::cloudPicturePath(l,only({"texture/cloud1.dds"}))=="texture/cloud1.dds");
    CHECK(bf::cloudPicturePath(l,only({})).empty());
}
// cloudDrawing(volumetric chosen, every map, map has a layer, picture found, night, mod's own)
static void whoDrawsTheClouds(){using D=bf::CloudDrawing;
    CHECK(bf::cloudDrawing(true,false,true,true,false,false)==D::Volumetric);
    CHECK(bf::cloudDrawing(false,false,true,true,false,false)==D::Original);
    CHECK(bf::cloudDrawing(true,false,false,true,false,false)==D::None);   // the map has no cloud layer
    CHECK(bf::cloudDrawing(true,false,true,false,false,false)==D::None);   // no picture to read
    CHECK(bf::cloudDrawing(true,false,true,true,true,false)==D::None);     // night map
    CHECK(bf::cloudDrawing(true,false,true,true,false,true)==D::ModOwn);   // Desert Combat Neo, both modes
    CHECK(bf::cloudDrawing(false,false,false,false,false,true)==D::ModOwn);
}
static void aMapCanSetItsOwnCeiling(){
    CHECK(bf::mapFlightCeiling("game.setGameMode 1\n")==1000);                          // the game's own
    CHECK(bf::mapFlightCeiling("physics.airDensityZeroAtHeight 600\n")==600);
    CHECK(bf::mapFlightCeiling("rem physics.airDensityZeroAtHeight 300\n")==1000);      // a comment
    CHECK(bf::mapFlightCeiling("Physics.AirDensityZeroAtHeight 0\n")==1000);            // nonsense keeps the game's
    CHECK(bf::mapFlightCeiling("physics.airDensityZeroAtHeight abc\n")==1000);
    CHECK(bf::mapFlightCeiling("x.airdensityzeroatheight 1500\nx.airdensityzeroatheight 1800\n")==1800); // the last one counts
}
static void everyMapGivesVolumetricToMapsWithoutALayer(){using D=bf::CloudDrawing;
    CHECK(bf::cloudDrawing(true,true,false,true,false,false)==D::Volumetric);
    CHECK(bf::cloudDrawing(true,true,false,true,true,false)==D::None);     // still never at night
    CHECK(bf::cloudDrawing(true,true,false,true,false,true)==D::ModOwn);   // nor over Desert Combat Neo's own
}
static void everyMapNeedsAPicture(){CHECK(bf::cloudDrawing(true,true,false,false,false,false)==bf::CloudDrawing::None);}
static void originalStaysWithCloudMaps(){
    CHECK(bf::cloudDrawing(false,true,false,true,false,false)==bf::CloudDrawing::None);
    CHECK(bf::cloudDrawing(false,true,true,true,false,false)==bf::CloudDrawing::Original);
}
static void theDefaultLayerIsWakes(){
    const auto l=bf::defaultCloudLayer();
    CHECK(l.height==3500&&l.tiling==8&&near(l.speed[0],-.03f)&&near(l.speed[1],.015f)&&l.texture=="texture/cloud1.dds");
}
// Clouds: Off (0.15.0, the user's lowest settings): none at all, not the map's flat layer, nor the
// volumetric ones, nor a mod's own.
static void offDrawsNoClouds(){
    using D=bf::CloudDrawing;
    CHECK(bf::cloudDrawing(false,false,true,true,false,false,true)==D::None);  // El Alamein's flat layer
    CHECK(bf::cloudDrawing(true,true,true,true,false,false,true)==D::None);
    CHECK(bf::cloudDrawing(false,false,true,true,false,true,true)==D::None);   // a mod's own too
    CHECK(bf::cloudDrawing(false,false,true,true,false,false,false)==D::Original); // as before when not off
}
int main(){
#define RUN(test) current=#test;test()
    RUN(readsWakesLayer);
    RUN(settingsWithoutAddCloudAreIgnored);
    RUN(commandsAreCaseInsensitive);
    RUN(eachAddCloudStartsALayer);
    RUN(theTextureNameGetsDds);
    RUN(aMissingPictureFallsBack);
    RUN(whoDrawsTheClouds);
    RUN(aMapCanSetItsOwnCeiling);
    RUN(everyMapGivesVolumetricToMapsWithoutALayer);
    RUN(everyMapNeedsAPicture);
    RUN(originalStaysWithCloudMaps);
    RUN(theDefaultLayerIsWakes);
    RUN(offDrawsNoClouds);
    std::cout<<"map cloud tests passed"<<std::endl;
}
