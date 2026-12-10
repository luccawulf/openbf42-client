// SPDX-License-Identifier: GPL-3.0-or-later
// BFV port, phase 1: loads a level the way the renderer's explore mode will, without drawing it, and
// reports what each stage found. Each stage runs on its own, so one failure doesn't hide the next.
// Desktop only (reads your installed game files; nothing is copied anywhere). Build with OPENBF42_BFV for
// Battlefield Vietnam, against the engine sources and a simd stand-in off Apple.
// Usage: bfv_level_check <level archive .rfa>
#include "dds.hpp"
#include "environment.hpp"
#include "game_profile.hpp"
#include "scene.hpp"
#include "terrain.hpp"
#include "vfs.hpp"
#include <functional>
#include <iostream>
#include <map>
#include <set>

static int failures=0;
static void stage(const char* name,const std::function<void()>& run){
    try{run();std::cout<<"ok    "<<name<<"\n";}
    catch(const std::exception& e){++failures;std::cout<<"FAIL  "<<name<<": "<<e.what()<<"\n";}
}

int main(int argc,char** argv){
    if(argc!=2){std::cerr<<"Usage: bfv_level_check <level archive .rfa>\n";return 2;}
    const std::filesystem::path path=argv[1];
    std::cout<<"game folder: "<<bf::gameFolder()<<"\n";
    bf::Vfs assets;bf::Terrain terrain;bf::Scene scene;bool haveTerrain=false,haveScene=false;
    stage("mount the level and the game's shared archives",[&]{assets.mountLevel(path);std::cout<<"      level prefix "<<assets.levelPrefix()<<"\n";});
    stage("terrain",[&]{
        terrain=bf::Terrain::load(assets,path.stem().string());haveTerrain=true;
        std::cout<<"      "<<terrain.prefix<<": world "<<terrain.worldSize<<" m, "<<terrain.side<<" samples a side, water "<<terrain.waterLevel
            <<", yScale "<<terrain.yScale<<", textures "<<terrain.textureBase<<"\n";
    });
    if(haveTerrain)stage("scene (static objects and their meshes)",[&]{
        scene=bf::Scene::load(assets,terrain.prefix,&terrain);haveScene=true;
        size_t parts=0,vertices=0;for(const auto& [name,mesh]:scene.meshes){parts+=mesh.parts.size();for(const auto& p:mesh.parts)vertices+=p.vertices.size();}
        std::cout<<"      "<<scene.meshes.size()<<" meshes ("<<parts<<" parts, "<<vertices<<" vertices), "<<scene.instances.size()<<" instances, "
            <<scene.placementCount<<" placements, forest "<<(scene.bfvForest?"yes":"no")<<"\n";
        for(const auto& [why,count]:scene.skipped)std::cout<<"      skipped "<<count<<": "<<why<<"\n";
        size_t shown=0;for(const auto& d:scene.scriptDiagnostics)if(shown++<25)std::cout<<"      script: "<<d<<"\n";
        if(scene.scriptDiagnostics.size()>25)std::cout<<"      ... "<<scene.scriptDiagnostics.size()<<" script messages in all\n";
    });
    if(haveScene)stage("scenery textures exist and decode",[&]{
        std::set<std::string> names;for(const auto& [n,mesh]:scene.meshes)for(const auto& p:mesh.parts)if(!p.texture.empty())names.insert(p.texture);
        size_t missing=0,bad=0,decoded=0;std::map<std::string,size_t> missingByFolder;
        for(const auto& name:names){
            if(!assets.contains(name)){++missing;missingByFolder[name.substr(0,name.rfind('/'))]++;continue;}
            if(name.size()>4&&name.substr(name.size()-4)==".dds"){
                try{(void)bf::decodeDDS(assets.read(name));++decoded;}catch(const std::exception& e){if(bad++<5)std::cout<<"      bad "<<name<<": "<<e.what()<<"\n";}
            }
        }
        std::cout<<"      "<<names.size()<<" textures: "<<decoded<<" DDS decoded, "<<missing<<" missing, "<<bad<<" failed to decode\n";
        for(const auto& [folder,count]:missingByFolder)std::cout<<"      missing "<<count<<" in "<<folder<<"\n";
        if(missing||bad)throw std::runtime_error("some scenery textures can't be drawn");
    });
    if(haveTerrain){
        const auto init=terrain.prefix+"/init.con";
        stage("fog",[&]{(void)bf::WorldFog::load(assets.text(init));});
        stage("water",[&]{(void)bf::WaterAppearance::load(assets.text(init));});
        stage("sky",[&]{(void)bf::SkyAppearance::load(assets,terrain.prefix);});
        stage("object lighting",[&]{(void)bf::StandardMeshLighting::load(assets,terrain.prefix);});
    }
    std::cout<<(failures?"FAILED stages: ":"all stages passed")<<(failures?std::to_string(failures):"")<<"\n";
    return failures?1:0;
}
