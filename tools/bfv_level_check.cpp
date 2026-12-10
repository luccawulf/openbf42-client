// SPDX-License-Identifier: GPL-3.0-or-later
// BFV port, phase 1: loads a level the way the renderer's explore mode will, without drawing it, and
// reports what each stage found. Each stage runs on its own, so one failure doesn't hide the next.
// Desktop only (reads your installed game files; nothing is copied anywhere). Build with OPENBF42_BFV for
// Battlefield Vietnam, against the engine sources and a simd stand-in off Apple.
// Usage: bfv_level_check <level archive .rfa>
#include "bfv_undergrowth.hpp"
#include "dds.hpp"
#include "front_controls.hpp"
#include "game_mods.hpp"
#include "soldier_look.hpp"
#include "vehicle_seat.hpp"
#include <fstream>
#include "environment.hpp"
#include "game_profile.hpp"
#include "scene.hpp"
#include "terrain.hpp"
#include "vehicle_model.hpp"
#include "menu_font.hpp"
#include "mesh_landscape.hpp"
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
        // The rest of what the explore renderer reads before the first frame (viewer.mm initWithTerrain).
        const auto picture=[&](const std::string& path){ // as its retailTexture does
            if(path.size()>=4&&bf::canonical(path).substr(path.size()-4)==".tga")(void)bf::decodeMenuTGA(assets.read(path));
            else (void)bf::decodeDDSMipmaps(assets.read(path),1024);
        };
        stage("default object colour",[&]{(void)bf::defaultShaderSolidColor(assets.text(init));});
        stage("terrain textures",[&]{
            if(terrain.landscape){for(const auto& part:terrain.landscape->parts){
                if(!part.texture.empty())picture(terrain.prefix+"/"+part.texture);
                if(!part.detailTexture.empty())picture(terrain.prefix+"/"+part.detailTexture);}
            }else{
                const auto atlas=terrain.textureAtlas(assets);
                const auto detail=terrain.detailTextureAsset(assets);
                if(detail.empty())throw std::runtime_error("no terrain detail texture");
                picture(detail);
                std::cout<<"      atlas "<<atlas.width<<" x "<<atlas.height<<", detail "<<detail<<"\n";
            }
        });
        stage("sky textures",[&]{
            const auto sky=bf::SkyAppearance::load(assets,terrain.prefix);
            for(const auto& part:sky.mesh.parts)picture(part.texture);
            std::cout<<"      "<<sky.mesh.parts.size()<<" sky parts from "<<sky.meshPath<<"\n";
        });
        stage("environment map",[&]{
            const auto env=bf::AuthoredEnvironmentMap::load(assets,terrain.prefix);
            if(!env.texture2D.empty())picture(env.texture2D);
        });
        stage("water textures",[&]{
            auto water=bf::WaterAppearance::load(assets.text(init));
            if(water.authoredLayers){water.resolveTextures(assets,terrain.prefix);picture(water.layer1);picture(water.layer2);}
            if(water.specularEnabled)picture(water.normalMap);
            std::cout<<"      "<<(water.authoredLayers?"texture layers":"colours only")<<(water.specularEnabled?", specular":"")<<"\n";
        });
        // The camera settings the renderer loads after it (viewer.mm loadViewSettings). 0.2.1 skipped these in
        // explore mode; the field of view stayed 0 and the first frame stopped at "Invalid water view range".
        stage("camera settings (field of view, look, land and air views)",[&]{
            const auto root=path.parent_path().parent_path().parent_path().parent_path().parent_path().parent_path();
            const auto mod=bf::GameModCatalog::discover(root).activate(path.parent_path().parent_path().parent_path().parent_path().filename().string());
            const auto text=[&](const std::string& name){
                std::ifstream input(mod.resolveFile(name));
                if(!input)throw std::runtime_error("Missing installed default settings: "+name);
                return std::string(std::istreambuf_iterator<char>(input),{});
            };
            (void)bf::SoldierMouseSettings::load(text("Settings/Default/Controls/Infantry.con"));
            const auto video=text("Settings/VideoDefault.con");
            const auto land=bf::VehicleViewSettings::load(text("Settings/Default/Controls/Land.con"),video);
            (void)bf::VehicleViewSettings::load(text("Settings/Default/Controls/Air.con"),video,true);
            (void)bf::FrontAirSettings::load(mod,"Custom");
            const auto fog=bf::WorldFog::load(assets.text(init));
            (void)bf::WaterSurface::visibleRadius(land.fieldOfView,4.f/3.f,fog.viewDistance);
            std::cout<<"      field of view "<<land.fieldOfView<<" rad, view distance "<<fog.viewDistance<<" m\n";
        });
        if(assets.contains(terrain.prefix+"/growth/undergrowth.wst"))stage("undergrowth (plant meshes and atlas)",[&]{
            const auto u=bf::loadBfvUndergrowth(assets,terrain.prefix);
            (void)bf::decodeDDS(assets.read(u.texturePath));
            std::cout<<"      "<<u.meshes.size()<<" plant meshes, "<<u.side<<" map, view "<<u.viewDistance<<" m, atlas "<<u.texturePath<<"\n";
        });
    }
    std::cout<<(failures?"FAILED stages: ":"all stages passed")<<(failures?std::to_string(failures):"")<<"\n";
    return failures?1:0;
}
