// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Table (0.22.7): the game's own effects and its projectiles in flight. See replay_effects.h and
// docs/superpowers/specs/2026-12-07-replay-table-0227-design.md ("The game's effects and projectiles").
// Loaded as viewer.mm loads them (vehicles, kits, weapon catalogue, then the effects their names reach); every
// recorded shot is flown once here with its weapon's own projectile in the engine's 1/30 s point-physics steps
// until the terrain ray, a vehicle's box, a soldier (0.22.8) or its lifetime ends it, and the material manager
// picks the effect. A body that bounces (a grenade) bounces as the engine's response would (0.22.8); a path the
// recording keeps (a player's file's networked projectiles, the server recorder's pn/pj/pd) is used as it is,
// and flown on from its last place only to find what it struck (0.22.8).
#import <Foundation/Foundation.h>
#include "replay_effects.h"
#include "replay_effects_math.hpp"
#include "replay_models.h"
#include "armor_effect_selection.hpp"
#include "collision_transform.hpp"
#include "conquest.hpp"
#include "dds.hpp"
#include "game_mods.hpp"
#include "gameplay_audio.hpp"
#include "hud_profile.hpp"
#include "materials.hpp"
#include "menu_font.hpp"
#include "particle_effects.hpp"
#include "positional_physics.hpp"
#include "projectile_contacts.hpp"
#include "replay_statics.hpp"
#include "soldier_inventory.hpp"
#include "terrain.hpp"
#include "texture_archives.hpp"
#include "vehicle_damage.hpp"
#include "vehicle_model.hpp"
#include "vehicle_weapons.hpp"
#include <algorithm>
#include <chrono>
#include <climits>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>

namespace fx=bf::replay::fx;

struct OBREffects {
    struct Effect {std::string name;std::vector<OBREmitter> emitters;};
    std::vector<Effect> effects;
    std::vector<bf::Image> textures;      // the sprites' textures, made ready for RealityKit (fx::prepareSpriteTexture)
    std::vector<int32_t> premultiplied;   // per texture: 1 premultiplied with its alpha, 0 opaque (0.22.8)
    std::vector<OBREffectEvent> events;   // in time order
    struct ProjectileType {
        std::string name;bool drawn=false,tracer=false;float tracerScale=0,radius=.3f;
        std::vector<OBRAttachedEffect> attached;              // its start effect and creation children
        std::vector<bf::replay::StaticBatch> batches;std::vector<int> batchTextures;
    };
    std::vector<ProjectileType> types;
    std::vector<bf::Image> meshTextures;std::vector<bf::Bytes> meshMasks;
    // A kept flight: `count` positions a step apart from t0 (samples, 3 floats each); after the last it lies
    // still until `end` (a grenade on the ground).
    struct Flight {double t0=0,end=0;int32_t type=0;uint32_t first=0,count=0;};
    std::vector<Flight> flights;          // by t0
    std::vector<float> samples;
    double longest=0;                     // the longest flight but the lasting ones
    std::vector<uint32_t> lasting;        // flights longer than lastingSeconds (a mine lying for minutes, 0.22.8), by index
    std::vector<std::map<int,std::vector<OBRAttachedEffect>>> armor; // per model key: threshold → effects
    // Per model key, the effects its springs carry (0.22.8): where each sits on its root and the materials it plays on.
    struct Wheel {OBRAttachedEffect at;std::vector<int> materials;};
    std::vector<std::vector<Wheel>> wheels;
    // The ground, for them: heights and materials on a grid over the map, and the water.
    uint32_t groundSide=0;float worldSize=0;std::vector<float> groundHeights;std::vector<uint8_t> groundMaterials,groundWet;
};

namespace {
constexpr float stepSeconds=1.f/30;                    // VehicleProjectileWorld::integrate
constexpr float worldGravity=-14.729999542236328f;
constexpr double lastingSeconds=30;                  // flights longer than this are looked up on their own (0.22.8)

std::filesystem::path documentsPath(){
    NSURL* documents=[NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    return std::filesystem::path(documents.fileSystemRepresentation);
}
void copyError(const std::string& message,char* error,int errorSize){
    if(!error||errorSize<=0)return;
    const size_t n=std::min(message.size(),size_t(errorSize-1));
    std::memcpy(error,message.data(),n);error[n]=0;
}
// As replay_bridge.mm: BattleView spells mods and levels in lower case.
const bf::GameModDescriptor* findMod(const bf::GameModCatalog& catalog,const std::string& wanted){
    const auto key=bf::canonical(wanted.empty()?std::string("bf1942"):wanted);
    for(const auto& mod:catalog.mods())if(bf::canonical(mod.id)==key)return &mod;
    return nullptr;
}
std::filesystem::path findLevel(const bf::GameModActivation& active,const std::string& level){
    const auto key=bf::canonical(level);
    for(const auto& archive:active.levelArchives())if(bf::canonical(archive.stem().string())==key)return archive;
    return {};
}
// "conquest", "Ctf", "objectivemode.con" or a path: the mode's folder name, lower case (as replay_models.mm).
std::string modeFolder(const char* raw){
    auto mode=bf::canonical(raw?raw:"");
    if(const auto slash=mode.find_last_of('/');slash!=std::string::npos)mode=mode.substr(slash+1);
    if(mode.size()>4&&mode.compare(mode.size()-4,4,".con")==0)mode.resize(mode.size()-4);
    return mode.empty()?std::string("conquest"):mode;
}
// The replay's Original/HD choice while its archives mount; the game's own choice is put back straight after.
class TextureChoiceWhileMounting {
    bf::TextureArchiveChoice previous=bf::textureArchiveChoice();
public:
    explicit TextureChoiceWhileMounting(bool hd){bf::setTextureArchiveChoice({documentsPath()/"HD Textures",hd});}
    ~TextureChoiceWhileMounting(){bf::setTextureArchiveChoice(previous);}
    TextureChoiceWhileMounting(const TextureChoiceWhileMounting&)=delete;
    TextureChoiceWhileMounting& operator=(const TextureChoiceWhileMounting&)=delete;
};
// Halved by box filter until it fits (a TGA comes at its full size).
bf::Image fitImage(bf::Image image,uint32_t largestSide){
    while(image.width>largestSide&&image.width%2==0&&image.height%2==0&&image.rgba.size()==size_t(image.width)*image.height*4){
        bf::Image half{image.width/2,image.height/2,bf::Bytes(size_t(image.width/2)*(image.height/2)*4)};
        for(uint32_t y=0;y<half.height;++y)for(uint32_t x=0;x<half.width;++x)for(int c=0;c<4;++c){
            const auto at=[&](uint32_t px,uint32_t py){return unsigned(image.rgba[(size_t(py)*image.width+px)*4+c]);};
            half.rgba[(size_t(y)*half.width+x)*4+c]=uint8_t((at(x*2,y*2)+at(x*2+1,y*2)+at(x*2,y*2+1)+at(x*2+1,y*2+1)+2)/4);
        }
        image=std::move(half);
    }
    return image;
}
bf::Image decodeTexture(bf::Vfs& assets,const std::string& path,uint32_t largestSide){
    const auto bytes=assets.read(path);
    if(path.size()>=4&&bf::canonical(path.substr(path.size()-4))==".tga")return fitImage(bf::decodeMenuTGA(bytes),largestSide);
    return bf::decodeDDS(bytes,largestSide);
}
float finite(float x){return std::isfinite(x)?x:0.f;}
fx::Distribution plain(const bf::ParticleDistribution& d){return {int(d.kind),d.first,d.second,d.signedValue};}
fx::Curve plain(const bf::ParticleCurve& c){fx::Curve out;std::copy(c.samples.begin(),c.samples.end(),out.begin());return out;}
fx::Vec3 v3(bf::V3 v){return {v.x,v.y,v.z};}
bf::V3 simd3(const fx::Vec3& v){return bf::V3{v[0],v[1],v[2]};}

// The template among a level's vehicles (as replay_models.mm): spawn templates, placed objects, weapon targets.
const bf::VehicleModel* findVehicle(const bf::VehicleModels& all,const std::string& name){
    if(const auto found=all.spawnTemplates.find(name);found!=all.spawnTemplates.end())return &found->second;
    for(const auto& model:all.vehicles)if(model.name==name)return &model;
    if(const auto found=all.weaponTargets.find(name);found!=all.weaponTargets.end())return &found->second;
    return nullptr;
}

// Effect names as indices into OBREffects::effects.
struct Registry {
    std::map<std::string,int> index;std::vector<std::string> names;
    int intern(const std::string& raw){
        if(raw.empty())return -1;
        const auto name=bf::canonical(raw);
        if(const auto found=index.find(name);found!=index.end())return found->second;
        index.emplace(name,int(names.size()));names.push_back(name);
        return int(names.size())-1;
    }
};

// A vehicle a shot can strike: its box (its meshes' bounds about its root) and the material it is made of.
struct VehicleShape {bool known=false;fx::Vec3 lo{0,0,0},hi{0,0,0};uint32_t material=0;float radius=0;};
struct Candidate {
    uint32_t object=0;fx::Vec3 centre{0,0,0};std::array<float,4> q{0,0,0,1};const VehicleShape* shape=nullptr;
    mutable bool asked=false;mutable bf::V3 velocity{0,0,0};
};
// A soldier a shot can strike (0.22.8): where his feet are, his heading, and (asked only when a shot comes near)
// his velocity and posture.
struct SoldierCandidate {
    uint32_t object=0;fx::Vec3 feet{0,0,0},forward{0,0,1};
    mutable bool asked=false,posed=false;mutable bf::V3 velocity{0,0,0};mutable fx::Posture posture=fx::Posture::Standing;
};
// The vehicles and soldiers on the map around a shot's moment (one read per 1/20 s of the round), moved on by
// their velocity.
class Targets {
    const OBRReplay* replay;const std::vector<VehicleShape>& shapes;
    std::vector<OBRMarker> buffer=std::vector<OBRMarker>(2048);
    long long bucket=LLONG_MIN;
    mutable std::map<int32_t,fx::Posture> postures; // by the recording's lower-body state number
public:
    double t=0;std::vector<Candidate> list;std::vector<SoldierCandidate> soldiers;
    Targets(const OBRReplay* r,const std::vector<VehicleShape>& s):replay(r),shapes(s){}
    void at(double when){
        const auto b=(long long)std::floor(when*20);
        if(b==bucket)return;
        bucket=b;t=when;list.clear();soldiers.clear();
        const int n=openbf42ReplayMarkers(replay,when,buffer.data(),int(buffer.size()));
        for(int i=0;i<n;++i){
            const auto& m=buffer[size_t(i)];
            if(!std::isfinite(m.x)||!std::isfinite(m.y)||!std::isfinite(m.z))continue;
            if(m.kind==0){
                SoldierCandidate s;s.object=m.object;s.feet={m.x,m.y,m.z};s.forward=fx::rotate({m.qx,m.qy,m.qz,m.qw},{0,0,1});
                soldiers.push_back(s);continue;
            }
            if(m.model<0||size_t(m.model)>=shapes.size()||!shapes[size_t(m.model)].known)continue;
            Candidate c;c.object=m.object;c.centre={m.x,m.y,m.z};c.q={m.qx,m.qy,m.qz,m.qw};c.shape=&shapes[size_t(m.model)];
            list.push_back(c);
        }
    }
    bf::V3 velocity(uint32_t object,bool& asked,bf::V3& cached) const {
        if(!asked){asked=true;float x=0,y=0,z=0;if(openbf42ReplayObjectVelocity(replay,object,t,&x,&y,&z)&&std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z))cached=bf::V3{x,y,z};}
        return cached;
    }
    bf::V3 velocity(const Candidate& c) const {return velocity(c.object,c.asked,c.velocity);}
    bf::V3 velocity(const SoldierCandidate& s) const {return velocity(s.object,s.asked,s.velocity);}
    // His posture from his lower body's animation state (`st`); standing when the recording has none.
    fx::Posture posture(const SoldierCandidate& s) const {
        if(s.posed)return s.posture;
        s.posed=true;
        OBRSoldierState state{};
        if(!openbf42ReplaySoldierStateAt(replay,s.object,t,&state)||state.lower<0)return s.posture;
        auto known=postures.find(state.lower);
        if(known==postures.end()){
            const char* name=openbf42ReplayAnimationStateName(replay,state.lower);
            known=postures.emplace(state.lower,fx::postureOf(bf::canonical(name?name:""))).first;
        }
        s.posture=known->second;
        return s.posture;
    }
};

class Loader {
    bf::Vfs& assets;const bf::Terrain& terrain;const OBRReplay* replay;OBREffects& out;
    Registry registry;
    bf::VehicleModels models; // the level's vehicles with their spawn templates, weapon targets and variants
    std::unique_ptr<bf::SoldierInventoryCatalog> kits;
    std::unique_ptr<bf::VehicleWeaponCatalog> weapons;
    fx::MaterialMatrix matrix;
    std::unique_ptr<bf::ParticleEffects> particles;
    std::vector<std::string> modelKeys;
    std::vector<VehicleShape> shapes;                  // per model key
    std::map<std::string,int> typeIndex;               // projectile template → type
    std::vector<const bf::VehicleProjectileDefinition*> typeDefinitions;
    float highestGround=INFINITY;bool skyIsClear=false; // above every height and the water: no ground ray needed
    float lowestGround=-INFINITY;
    bf::ContactMaterials contactMaterials;bool contactKnown=false; // friction, elasticity, resistance (0.22.8)
    std::string recordingPath;std::unique_ptr<fx::RecordedFlights> recorded; // the paths the recording keeps (0.22.8)
    // The load's time for projectiles (0.22.8): reading the recording's paths and flying the shots share 12 s.
    std::chrono::steady_clock::time_point budgetStart=std::chrono::steady_clock::now();

    void readModelKeys();
    void loadVehicles(const std::string& mode);
    void loadKits();
    void loadWeapons();
    void loadMaterials();
    void loadParticles();
    void readRecording();
    void measureVehicles();
    void readArmor();
    void readWheels();
    void prepareTerrain();
    void simulate();
    int projectileType(const bf::VehicleProjectileDefinition&,bool tracer);
    struct Counts {size_t fired=0,flights=0,impacts=0,vehicleHits=0,soldierHits=0,detonations=0,kept=0,failed=0,recorded=0,bounced=0;
                   std::map<std::string,size_t> unknown;};
    void fly(const OBRShotInfo&,const bf::VehicleWeaponDefinition&,const bf::VehicleProjectileDefinition&,bool tracer,Targets&,Counts&,
             const fx::RecordedFlight* path);
    fx::SurfaceMaterial surface(uint32_t material) const {
        const auto m=contactMaterials.lookup(material).values;return {m.friction,m.elasticity,m.resistance};
    }
    void describeEffects();
    void buildProjectileMeshes();
    void addEvent(double t,int effect,int priority,uint32_t owner,bf::V3 p,bf::V3 r,bf::V3 u,bf::V3 f){
        if(effect<0||!std::isfinite(t)||!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))return;
        out.events.push_back({t,effect,priority,owner,p.x,p.y,p.z,r.x,r.y,r.z,u.x,u.y,u.z,f.x,f.y,f.z});
    }
public:
    Loader(bf::Vfs& a,const bf::Terrain& t,const OBRReplay* r,OBREffects& o,std::string path):
        assets(a),terrain(t),replay(r),out(o),recordingPath(std::move(path)){}
    void run(const std::string& mode);
};

void Loader::run(const std::string& mode){
    using clock=std::chrono::steady_clock;const auto began=clock::now();
    const auto seconds=[&]{return std::chrono::duration<double>(clock::now()-began).count();};
    readModelKeys();
    loadVehicles(mode);
    loadKits();
    loadWeapons();
    loadMaterials();
    loadParticles();
    std::cout<<"[replay] effects: the game's catalogue read in "<<seconds()<<" s"<<std::endl;
    budgetStart=clock::now();
    readRecording();
    measureVehicles();
    readArmor();
    readWheels();
    prepareTerrain();
    simulate();
    describeEffects();
    buildProjectileMeshes();
    std::cout<<"[replay] effects ready in "<<seconds()<<" s: "<<out.effects.size()<<" effects, "<<out.textures.size()<<" sprite textures, "
        <<out.events.size()<<" effect starts, "<<out.flights.size()<<" flights drawn ("<<out.samples.size()*sizeof(float)/1024<<" KB), "
        <<out.types.size()<<" projectile kinds"<<std::endl;
}

void Loader::readModelKeys(){
    const int count=std::max(0,openbf42ReplayModelKeyCount(replay));
    for(int i=0;i<count;++i)modelKeys.push_back(bf::canonical(openbf42ReplayModelKey(replay,i)));
}

// The level's vehicles as replay_models.mm reads them (the round's mode's spawners, Conquest's when the mode has
// no spawn files, and every vehicle template the recording names), plus what viewer.mm adds for presentation:
// both teams' spawn templates, weapon-made vehicles and the numbered variants' other outcomes.
void Loader::loadVehicles(const std::string& mode){
    std::set<std::string> named;
    for(const auto& key:modelKeys)if(key.rfind("vehicle:",0)==0&&key.size()>8)named.insert(key.substr(8));
    const auto spawns=[&](const std::string& folder){
        const auto directory=(std::filesystem::path(assets.levelPrefix())/folder).generic_string();
        return assets.contains(directory+"/objectspawntemplates.con")&&assets.contains(directory+"/objectspawns.con");
    };
    std::string folder=mode;
    if(!spawns(folder)&&folder!="conquest"&&spawns("conquest"))folder="conquest";
    try{models=bf::VehicleModels::load(assets,assets.levelPrefix(),folder,bf::ConquestCatalog{},true,named);}
    catch(const std::exception& e){std::cout<<"[replay] effects: the "<<folder<<" vehicles could not be read: "<<e.what()<<std::endl;}
    const auto has=[&](const std::string& name){
        return std::any_of(models.vehicles.begin(),models.vehicles.end(),[&](const auto& v){return v.name==name;});};
    for(const auto& entry:models.spawnTemplates)if(!has(entry.first))models.vehicles.push_back(entry.second);
    for(const auto& entry:models.weaponTargets)if(!has(entry.first))models.vehicles.push_back(entry.second);
    std::set<std::string> varied;const size_t count=models.vehicles.size();
    for(size_t i=0;i<count;++i){
        const auto trees=models.vehicles[i].variantTrees;
        if(!trees||!varied.insert(models.vehicles[i].name).second)continue;
        for(size_t branch=1;branch<trees->outcomes.size();++branch)models.vehicles.push_back(trees->outcomes[branch].model);
    }
}

// The kits (for the hand weapons): the level's kit menu, kit spawn templates, and every kit the recording names.
void Loader::loadKits(){
    std::vector<std::string> names;
    const auto add=[&](const std::string& name){if(!name.empty()&&std::find(names.begin(),names.end(),name)==names.end())names.push_back(name);};
    try{
        const auto profile=bf::KitMenuProfile::load(assets,terrain.prefix);
        for(const auto& team:profile.teams)for(const auto& kit:team.second)add(kit.second.objectTemplate);
    }catch(const std::exception& e){std::cout<<"[replay] effects: no kit menu: "<<e.what()<<std::endl;}
    for(const auto& entry:models.spawnTemplates)if(!entry.second.nodes.empty()&&entry.second.nodes.front().type=="kit")add(entry.first);
    for(const auto& key:modelKeys)if(key.rfind("soldier:",0)==0){
        const auto rest=key.substr(8);const auto colon=rest.find(':');
        if(colon!=std::string::npos)add(rest.substr(colon+1));
    }
    if(names.empty())return;
    try{kits=std::make_unique<bf::SoldierInventoryCatalog>(bf::SoldierInventoryCatalog::load(assets,names));}
    catch(const std::exception& e){std::cout<<"[replay] effects: the kits could not be read: "<<e.what()<<std::endl;}
}

// VehicleWeaponCatalog::load over the vehicles and the kits' hand weapons (viewer.mm). The hand weapons are
// taken off again: the game's effects are loaded for the vehicles only.
void Loader::loadWeapons(){
    const size_t vehicles=models.vehicles.size();
    if(kits)try{
        auto hand=kits->weaponProjection();
        for(auto& model:hand.vehicles)models.vehicles.push_back(std::move(model));
        for(auto& entry:hand.meshes)models.meshes.emplace(entry.first,std::move(entry.second));
    }catch(const std::exception& e){std::cout<<"[replay] effects: hand weapons left out: "<<e.what()<<std::endl;}
    try{
        weapons=std::make_unique<bf::VehicleWeaponCatalog>(bf::VehicleWeaponCatalog::load(assets,models,[](const std::string&){return true;},nullptr,true));
        std::cout<<"[replay] effects: "<<weapons->weapons.size()<<" weapons, "<<weapons->projectiles.size()<<" projectiles ("
            <<weapons->issues.size()<<" left out)"<<std::endl;
    }catch(const std::exception& e){std::cout<<"[replay] effects: the weapons could not be read: "<<e.what()<<std::endl;}
    models.vehicles.erase(models.vehicles.begin()+std::ptrdiff_t(vehicles),models.vehicles.end());
}

// The material manager's effect matrix, read as VehicleEffectSounds::load reads it but without its sounds.
void Loader::loadMaterials(){
    try{
        const auto materials=bf::DamageMaterials::load(assets);
        for(const auto& entry:materials.materials)matrix.groups[entry.first]={entry.second.attack,entry.second.defense};
    }catch(const std::exception& e){std::cout<<"[replay] effects: no material groups: "<<e.what()<<std::endl;}
    std::set<std::string> templates; // every effect template the game declares, as the matrix requires
    for(const auto& file:assets.names()){
        if(file.rfind("objects/effects/",0)!=0||file.size()<12||file.substr(file.size()-12)!="/effects.con")continue;
        try{fx::conCommands(assets.text(file),[&](const std::string& key,const std::string& args){
            if(key!="objecttemplate.create")return;
            std::istringstream in(args);std::string type,name;in>>type>>name;
            if(!name.empty())templates.insert(bf::canonical(name));
        });}catch(const std::exception&){}
    }
    try{
        matrix.read([&](const std::string& path)->std::optional<std::string>{
                if(!assets.contains(path))return std::nullopt;
                return assets.text(path);},
            [&](const std::string& name){return templates.count(name)!=0;});
    }catch(const std::exception& e){std::cout<<"[replay] effects: the material effects could not be read: "<<e.what()<<std::endl;}
    size_t cells=0;for(const auto& cell:matrix.cells)cells+=cell.second.size();
    // How surfaces touch (0.22.8): friction, elasticity and resistance for a body's bounce, as viewer.mm reads them.
    try{
        auto contact=bf::loadContactMaterials(assets,"bf1942/game/materialmanagerdefine.con");
        contactMaterials=std::move(contact.materials);contactKnown=!contactMaterials.definitions().empty();
    }catch(const std::exception& e){std::cout<<"[replay] effects: no contact materials (grenades will not bounce): "<<e.what()<<std::endl;}
    std::cout<<"[replay] effects: "<<matrix.groups.size()<<" materials, "<<cells<<" material effects, "
        <<contactMaterials.definitions().size()<<" contact materials"<<std::endl;
}

// The projectile paths the recording keeps (0.22.8), read from its file line by line: only the templates the
// round's weapons fire, and a pose line only while one of them is in the air.
void Loader::readRecording(){
    if(recordingPath.empty())return;
    using clock=std::chrono::steady_clock;const auto began=clock::now();
    // Only what a recorded path changes (0.22.8): bodies that bounce, explosives (shells, rockets, bombs, grenades,
    // mines, charges) and anything that lasts; a bullet's own flight finds what it strikes well enough.
    std::set<std::string> names;
    if(weapons)for(const auto& [key,d]:weapons->projectiles){
        const float life=fx::spreadOf(plain(d.lifetime)).mean;
        if(!d.pointPhysics||d.damageType==1||d.damageType==4||life>float(lastingSeconds))names.insert(bf::canonical(key));
    }
    if(names.empty())return;
    recorded=std::make_unique<fx::RecordedFlights>([names](const std::string& name){return names.count(name)!=0;});
    std::ifstream file(recordingPath,std::ios::binary);
    if(!file){std::cout<<"[replay] effects: the recording's projectile paths could not be read"<<std::endl;recorded.reset();return;}
    std::string line;size_t lines=0;
    while(std::getline(file,line)){
        while(!line.empty()&&(line.back()=='\r'||line.back()==' '))line.pop_back();
        if(!line.empty())recorded->line(line);
        // Half the projectiles' time at most: the rest is the shots'.
        if((++lines&4095)==0&&clock::now()-budgetStart>std::chrono::seconds(6)){
            recorded->cut();
            std::cerr<<"[replay] effects: the recording's projectile paths read for its first "<<lines<<" lines only (over 6 s)"<<std::endl;
            break;
        }
    }
    recorded->finish();
    size_t paths=0,points=0,server=0;
    for(const auto& f:recorded->flights)if(!f.path.empty()){++paths;points+=f.path.size();if(f.server)++server;}
    std::cout<<"[replay] effects: "<<paths<<" projectile paths in the recording ("<<server<<" the server recorder's, "<<points
        <<" places) read in "<<std::chrono::duration<double>(clock::now()-began).count()<<" s"<<std::endl;
    if(paths==0)recorded.reset();
}

// ParticleEffects::load with the names viewer.mm gives it: the weapons' barrel and child effects, the projectiles'
// start, end and child effects, every effect their materials can make, the vehicles' own (armor effects come
// from the vehicles' scripts).
void Loader::loadParticles(){
    std::vector<std::string> roots(models.spawnerEffectResources.begin(),models.spawnerEffectResources.end());
    std::vector<uint32_t> attackers{0};
    if(weapons){
        for(const auto& entry:weapons->weapons){
            const auto& w=entry.second;
            if(!w.barrelEffect.empty())roots.push_back(w.barrelEffect);
            for(const auto& child:w.childEffects)roots.push_back(child.effect);
        }
        for(const auto& entry:weapons->projectiles){
            const auto& p=entry.second;
            attackers.push_back(uint32_t(p.material));
            if(p.useMMOnEndEffect)attackers.push_back(uint32_t(p.secondaryMaterial));
            if(!p.startEffect.empty())roots.push_back(p.startEffect);
            if(!p.endEffect.empty())roots.push_back(p.endEffect);
            for(const auto& child:p.childEffects)roots.push_back(child.effect);
        }
    }
    for(const auto material:attackers)for(const auto& name:matrix.names(material))roots.push_back(name);
    roots.insert(roots.end(),models.vehicleEffectResources.begin(),models.vehicleEffectResources.end());
    try{
        particles=std::make_unique<bf::ParticleEffects>(bf::ParticleEffects::load(assets,models,roots,256));
        std::cout<<"[replay] effects: "<<particles->emitterDefinitions()<<" emitters, "<<particles->spriteDefinitions()<<" sprites, "
            <<particles->textures.size()<<" textures ("<<particles->issues.size()<<" notes)"<<std::endl;
    }catch(const std::exception& e){std::cout<<"[replay] effects: the game's effects could not be read: "<<e.what()<<std::endl;}
}

// Each vehicle model key's box about its root, from its meshes' bounds, and its most common collision material.
void Loader::measureVehicles(){
    shapes.assign(modelKeys.size(),VehicleShape{});
    for(size_t i=0;i<modelKeys.size();++i){
        if(modelKeys[i].rfind("vehicle:",0)!=0)continue;
        const auto* model=findVehicle(models,modelKeys[i].substr(8));
        if(!model)continue;
        fx::Vec3 lo{INFINITY,INFINITY,INFINITY},hi{-INFINITY,-INFINITY,-INFINITY};
        std::map<uint32_t,size_t> materials;
        for(const auto& node:model->nodes){
            if(node.mesh.empty()||!node.initiallyVisible())continue;
            const auto mesh=models.meshes.find(node.mesh);
            if(mesh==models.meshes.end())continue;
            const auto& b=mesh->second.bounds;
            for(int corner=0;corner<8;++corner){
                const bf::V3 local{(corner&1?b.maximum.x:b.minimum.x)*node.meshScale.x,(corner&2?b.maximum.y:b.minimum.y)*node.meshScale.y,
                                   (corner&4?b.maximum.z:b.minimum.z)*node.meshScale.z};
                const auto p=bf::originalTransformPoint(node.model,local);
                for(size_t k=0;k<3;++k){lo[k]=std::min(lo[k],p[k]);hi[k]=std::max(hi[k],p[k]);}
            }
            for(const auto& triangle:mesh->second.collision)++materials[triangle.material];
        }
        bool sane=true;float radius=0;
        for(size_t k=0;k<3;++k){const float size=hi[k]-lo[k];if(!std::isfinite(size)||size<.2f||size>400)sane=false;radius=std::max({radius,std::fabs(lo[k]),std::fabs(hi[k])});}
        if(!sane)continue;
        auto& shape=shapes[i];shape.known=true;shape.lo=lo;shape.hi=hi;shape.radius=radius*1.7321f;
        if(!materials.empty())shape.material=std::max_element(materials.begin(),materials.end(),[](const auto& a,const auto& b){return a.second<b.second;})->first;
        else if(!model->nodes.empty()&&model->nodes.front().properties.count("material"))shape.material=uint32_t(model->nodes.front().scalar("material"));
    }
}

// Each vehicle model key's addArmorEffect stages, silent stages kept (they choose nothing over a lower one).
void Loader::readArmor(){
    out.armor.assign(modelKeys.size(),{});
    if(!particles)return;
    for(size_t i=0;i<modelKeys.size();++i){
        if(modelKeys[i].rfind("vehicle:",0)!=0)continue;
        for(const auto& [threshold,placements]:particles->armorStages(modelKeys[i].substr(8))){
            auto& stage=out.armor[i][threshold];
            for(const auto& placement:placements){
                const int effect=registry.intern(placement.effect);if(effect<0)continue;
                const auto at=placement.relative.columns[3];
                stage.push_back({effect,at.x,at.y,at.z});
            }
        }
    }
}

// Each vehicle model key's spring effects (0.22.8): ParticleEffects::attached on each Spring, placed on the root
// as viewer.mm starts them (the placement on the spring's model pose). One with no material to work on never plays
// (Spring::init stops it; no contact starts it again).
void Loader::readWheels(){
    out.wheels.assign(modelKeys.size(),{});
    if(!particles)return;
    size_t count=0;
    for(size_t i=0;i<modelKeys.size();++i){
        if(modelKeys[i].rfind("vehicle:",0)!=0)continue;
        const auto* model=findVehicle(models,modelKeys[i].substr(8));
        if(!model)continue;
        for(const auto& node:model->nodes){
            if(node.type!="spring")continue;
            for(const auto& placement:particles->attached(node)){
                const auto& materials=particles->workOnMaterials(placement.effect);
                if(materials.empty())continue;
                const int effect=registry.intern(placement.effect);if(effect<0)continue;
                const auto at=bf::originalMatrixMultiply(placement.relative,node.model).columns[3];
                out.wheels[i].push_back({OBRAttachedEffect{effect,at.x,at.y,at.z},materials});++count;
            }
        }
    }
    std::cout<<"[replay] effects: "<<count<<" spring effects on the round's vehicles (wheel dust and the like)"<<std::endl;
}

// The highest ground and water: a sweep entirely above it needs no terrain ray. And (0.22.8) the ground on a grid,
// for the springs' effects while the replay plays.
void Loader::prepareTerrain(){
    try{
        const uint32_t side=256;const float cell=terrain.worldSize/float(side);
        out.groundSide=side;out.worldSize=terrain.worldSize;
        out.groundHeights.resize(size_t(side)*side);out.groundMaterials.resize(size_t(side)*side);out.groundWet.resize(size_t(side)*side);
        for(uint32_t z=0;z<side;++z)for(uint32_t x=0;x<side;++x){
            const float wx=(float(x)+.5f)*cell,wz=(float(z)+.5f)*cell;const size_t at=size_t(z)*side+x;
            const float h=terrain.heightAt(wx,wz);
            out.groundHeights[at]=std::isfinite(h)?h:0.f;
            out.groundMaterials[at]=uint8_t(std::min(terrain.materialAt(wx,wz),255u));
            out.groundWet[at]=terrain.waterLevelAt(wx,wz)>out.groundHeights[at]?1:0;
        }
    }catch(const std::exception& e){out.groundSide=0;std::cout<<"[replay] effects: no ground for the springs' effects: "<<e.what()<<std::endl;}
    try{
        float high=-INFINITY,low=INFINITY;
        for(const float h:terrain.heights)if(std::isfinite(h)){high=std::max(high,h);low=std::min(low,h);}
        const int n=128;
        for(int z=0;z<=n;++z)for(int x=0;x<=n;++x){
            const float h=terrain.heightAt(terrain.worldSize*float(x)/n,terrain.worldSize*float(z)/n);
            if(std::isfinite(h)){high=std::max(high,h);low=std::min(low,h);}
        }
        if(std::isfinite(low))lowestGround=std::min(low,terrain.waterLevel);
        if(!terrain.landscape&&!terrain.finiteWater&&std::isfinite(high)){highestGround=std::max(high,terrain.waterLevel)+2;skyIsClear=true;}
    }catch(const std::exception& e){std::cout<<"[replay] effects: every projectile step rays the ground: "<<e.what()<<std::endl;}
}

// A projectile template as a drawable kind: its meshes, whether the game draws it, the effects riding on it.
int Loader::projectileType(const bf::VehicleProjectileDefinition& d,bool tracer){
    const auto key=d.name+(tracer?"#tracer":"");
    if(const auto found=typeIndex.find(key);found!=typeIndex.end())return found->second;
    OBREffects::ProjectileType type;type.name=d.name;type.tracer=tracer||d.tracerScale>0;type.tracerScale=d.tracerScale;
    bool parts=false;float radius=0;
    for(const auto& node:d.model.nodes){
        if(node.mesh.empty())continue;
        const auto mesh=weapons->meshes.find(node.mesh);
        if(mesh==weapons->meshes.end())continue;
        if(!mesh->second.parts.empty())parts=true;
        const float scale=std::max({std::fabs(node.meshScale.x),std::fabs(node.meshScale.y),std::fabs(node.meshScale.z)});
        const float r=mesh->second.bounds.originRadius()*scale;
        if(std::isfinite(r))radius=std::max(radius,r);
    }
    // The game draws what is not invisible and has a mesh to draw. A plain round (no blast, a bullet-sized mesh)
    // is not drawn unless it is the weapon's tracer; a shell, bomb or rocket without a mesh gets a stand-in.
    const bool explosive=d.damageType==1||d.damageType==4;
    type.drawn=!d.invisible&&(type.tracer||(parts&&(radius>=.12f||explosive))||(!parts&&explosive));
    type.radius=radius>0?std::min(radius,5.f):.3f;
    if(!d.startEffect.empty()){const int e=registry.intern(d.startEffect);if(e>=0)type.attached.push_back({e,0,0,0});}
    for(const auto& child:d.creationEffects){
        const int e=registry.intern(child.effect);if(e<0)continue;
        const auto at=child.relative.columns[3];type.attached.push_back({e,at.x,at.y,at.z});
    }
    const int index=int(out.types.size());
    out.types.push_back(std::move(type));typeDefinitions.push_back(&d);typeIndex.emplace(key,index);
    return index;
}

// Every recorded shot: its barrel and child effects, then its projectile flown in the engine's steps.
void Loader::simulate(){
    if(!weapons)return;
    const int count=openbf42ReplayShotCount(replay);
    Counts counts;
    Targets targets(replay,shapes);
    std::map<std::pair<uint32_t,std::string>,unsigned> rounds; // per firing object and weapon: rounds since its last tracer
    std::map<std::pair<uint32_t,std::string>,uint32_t> slots;  // muzzle effect slots
    // A long, busy round must not hold the map's loading for minutes: 12 s after reading the recording's paths
    // began, the rest only gets its muzzle effects.
    const auto began=budgetStart;bool late=false;
    for(int i=0;i<count;++i){
        OBRShotInfo shot{};openbf42ReplayShotAt(replay,i,&shot);
        const std::string name=bf::canonical(openbf42ReplayShotWeapon(replay,i));
        const auto found=weapons->weapons.find(name);
        if(found==weapons->weapons.end()){if(!name.empty())++counts.unknown[name];continue;}
        if(!std::isfinite(shot.t)||!std::isfinite(shot.x)||!std::isfinite(shot.y)||!std::isfinite(shot.z))continue;
        const auto& weapon=found->second;++counts.fired;
        const auto axes=fx::basisFromForward({shot.dx,shot.dy,shot.dz});
        const bf::V3 right=simd3(axes[0]),up=simd3(axes[1]),forward=simd3(axes[2]);
        const auto along=[&](bf::V3 local){return right*local.x+up*local.y+forward*local.z;};
        // The weapon's own place: the shot leaves its projectile position (and its first muzzle's) on it.
        bf::V3 offset=weapon.projectilePosition;if(!weapon.muzzles.empty())offset+=weapon.muzzles.front().position;
        const bf::V3 origin=bf::V3{shot.x,shot.y,shot.z}-along(offset);
        auto& slot=slots[{shot.object,name}];if(!slot)slot=uint32_t(slots.size());
        if(!weapon.barrelEffect.empty()) // fireBarrel: at the muzzle, in the weapon's axes
            addEvent(shot.t,registry.intern(weapon.barrelEffect),0,slot,origin+(weapon.muzzles.empty()?bf::V3{0,0,0}:along(weapon.muzzles.front().position)),right,up,forward);
        for(const auto& child:weapon.childEffects){ // fireChildren: each child effect where it sits on the weapon
            const auto& m=child.relative;
            addEvent(shot.t,registry.intern(child.effect),0,slot,origin+along(m.columns[3].xyz),along(m.columns[0].xyz),along(m.columns[1].xyz),along(m.columns[2].xyz));
        }
        if(weapon.guidedControlTarget||weapon.projectile.empty())continue; // a guided vehicle is not a projectile
        std::string projectile=weapon.projectile;bool tracer=false;
        if(!weapon.tracer.empty()){ // every tracerInterval-th round is the tracer
            const auto every=unsigned(std::max(1.f,std::round(fx::magnitudeOf(plain(weapon.tracerInterval)))));
            auto& since=rounds[{shot.object,name}];
            if(++since>=every){since=0;projectile=weapon.tracer;tracer=true;}
        }
        auto definition=weapons->projectiles.find(projectile);
        if(definition==weapons->projectiles.end())continue;
        // The path the recording keeps for this shot's projectile (0.22.8): its own round, else the other one
        // (the server counts its tracers itself).
        const fx::RecordedFlight* path=nullptr;
        if(recorded){
            const fx::Vec3 muzzle{shot.x,shot.y,shot.z};
            path=recorded->match(definition->second.name.empty()?projectile:definition->second.name,shot.t,muzzle,weapon.velocity);
            const std::string other=tracer?weapon.projectile:weapon.tracer;
            if(!path&&!other.empty())
                if(const auto alternative=weapons->projectiles.find(other);alternative!=weapons->projectiles.end())
                    if((path=recorded->match(alternative->second.name.empty()?other:alternative->second.name,shot.t,muzzle,weapon.velocity))){
                        definition=alternative;tracer=!tracer;
                    }
        }
        if(!late&&(i&255)==0&&std::chrono::steady_clock::now()-began>std::chrono::seconds(12)){
            late=true;std::cerr<<"[replay] effects: projectiles flown for the first "<<i<<" of "<<count<<" shots only (over 12 s)"<<std::endl;
        }
        if(late)continue;
        targets.at(shot.t);
        fly(shot,weapon,definition->second,tracer,targets,counts,path);
    }
    std::stable_sort(out.events.begin(),out.events.end(),[](const OBREffectEvent& a,const OBREffectEvent& b){return a.t<b.t;});
    std::stable_sort(out.flights.begin(),out.flights.end(),[](const auto& a,const auto& b){return a.t0<b.t0;});
    for(size_t i=0;i<out.flights.size();++i)if(out.flights[i].end-out.flights[i].t0>lastingSeconds)out.lasting.push_back(uint32_t(i));
    std::cout<<"[replay] effects: "<<counts.fired<<" of "<<count<<" shots with a known weapon, "<<counts.flights<<" projectiles flown ("
        <<counts.kept<<" drawn, "<<counts.recorded<<" on their recorded paths, "<<counts.bounced<<" bounced), "<<counts.impacts<<" impacts ("
        <<counts.vehicleHits<<" on vehicles, "<<counts.soldierHits<<" on soldiers), "<<counts.detonations<<" detonations"
        <<(counts.failed?", "+std::to_string(counts.failed)+" not flown":"")<<std::endl;
    if(!counts.unknown.empty()){
        std::vector<std::pair<size_t,std::string>> worst;for(const auto& u:counts.unknown)worst.push_back({u.second,u.first});
        std::sort(worst.rbegin(),worst.rend());
        std::string line;for(size_t i=0;i<worst.size()&&i<6;++i)line+=(i?", ":"")+worst[i].second+" ("+std::to_string(worst[i].first)+")";
        std::cout<<"[replay] effects: weapons not in the game's catalogue: "<<line<<std::endl;
    }
}

void Loader::fly(const OBRShotInfo& shot,const bf::VehicleWeaponDefinition& weapon,const bf::VehicleProjectileDefinition& d,bool tracer,
                 Targets& targets,Counts& counts,const fx::RecordedFlight* path){
    ++counts.flights;
    float root[3]={0,0,0};
    if(weapon.addRootSpeed&&!openbf42ReplayObjectVelocity(replay,shot.object,shot.t,&root[0],&root[1],&root[2]))root[0]=root[1]=root[2]=0;
    for(auto& x:root)x=finite(x);
    const fx::Vec3 v0=fx::launchVelocity({shot.dx,shot.dy,shot.dz},weapon.velocity,{root[0],root[1],root[2]},weapon.addRootSpeed,worldGravity);
    const float lifetime=fx::spreadOf(plain(d.lifetime)).mean;
    const int kind=projectileType(d,tracer);
    const auto& type=out.types[size_t(kind)];
    const bool keep=type.drawn||!type.attached.empty();
    const bf::V3 muzzle{shot.x,shot.y,shot.z};

    // Where it is flown from: the muzzle at the shot, or (0.22.8) where the path the recording keeps leaves off.
    // A recorded flight that ended before its lifetime while still moving struck something after its last place:
    // it is flown on from there only to find what (a moment, fx::flyOnSeconds). One that ran its time, or lay
    // still before its end (a mine, a charge: a player's file writes nothing while it lies), is not flown on.
    fx::Vec3 origin=v3(muzzle),launch=v0;double start=shot.t;float flyFor=lifetime;
    std::vector<fx::Vec3> before;double beforeStart=shot.t,recordedEnd=-1;bool early=false,moving=false;
    if(path&&!path->path.empty()){
        ++counts.recorded;
        const auto& p=path->path;
        const auto ending=fx::recordedEnding(*path,shot.t+double(lifetime));
        recordedEnd=ending.end;early=ending.early;moving=ending.moving;
        beforeStart=p.front().t;
        before=fx::resampled(p,stepSeconds,recordedEnd); // to its last movement
        start=beforeStart+double(before.size()-1)*stepSeconds;origin=before.back();
        if(ending.known)launch=ending.velocity;
        else launch[1]+=worldGravity*d.gravityModifier*float(std::max(0.0,start-shot.t));
        if(!moving)launch={0,0,0};
        flyFor=fx::flyOnSeconds(ending,start,stepSeconds);
        before.pop_back(); // the flight below starts with this place
    }

    // The vehicles it could strike: not the one firing, nor any the muzzle is in (a metre round its box).
    std::vector<const Candidate*> vehicleTargets;
    for(const auto& c:targets.list){
        if(c.object==shot.object)continue;
        const auto& shape=*c.shape;
        if(fx::segmentBox(v3(muzzle),v3(muzzle),c.centre,c.q,{shape.lo[0]-1,shape.lo[1]-1,shape.lo[2]-1},{shape.hi[0]+1,shape.hi[1]+1,shape.hi[2]+1}))continue;
        vehicleTargets.push_back(&c);
    }
    // The soldiers it could strike (0.22.8), when a soldier stops it (Projectile::handleCollision: a grenade passes
    // through): not the one firing, nor one the muzzle is in.
    bool soldiersStop=false;
    try{soldiersStop=bf::originalProjectileCollision(d,true,true,true,false,41).reset;}catch(const std::exception&){}
    std::vector<const SoldierCandidate*> soldierTargets;
    if(soldiersStop&&flyFor>0){
        // Only those near its line (load time: most shots pass far from most soldiers): within its drop under
        // gravity by the time it gets there, and how far he can have run by then, of the straight line it starts on.
        const float pace=std::sqrt(launch[0]*launch[0]+launch[1]*launch[1]+launch[2]*launch[2]);
        const fx::Vec3 ahead=pace>1e-3f?fx::Vec3{launch[0]/pace,launch[1]/pace,launch[2]/pace}:fx::Vec3{0,0,1};
        for(const auto& s:targets.soldiers){
            if(s.object==shot.object)continue;
            auto capsule=fx::soldierCapsule(s.feet,fx::Posture::Standing,s.forward);capsule.radius+=.3f;
            if(fx::pointSegmentDistance(v3(muzzle),capsule.a,capsule.b)<=capsule.radius)continue;
            const fx::Vec3 rel{s.feet[0]-origin[0],s.feet[1]+.9f-origin[1],s.feet[2]-origin[2]};
            const float along=rel[0]*ahead[0]+rel[1]*ahead[1]+rel[2]*ahead[2];
            if(along<-3)continue; // behind it
            const fx::Vec3 off{rel[0]-ahead[0]*along,rel[1]-ahead[1]*along,rel[2]-ahead[2]*along};
            const float when=pace>1e-3f?std::max(along,0.f)/pace:float(flyFor);
            const float drop=.5f*std::fabs(worldGravity*d.gravityModifier)*when*when;
            if(std::sqrt(off[0]*off[0]+off[1]*off[1]+off[2]*off[2])>drop+12*(when+float(std::fabs(shot.t-targets.t)))+3)continue;
            soldierTargets.push_back(&s);
        }
    }

    // VehicleProjectileWorld::integrate: the point body's four quarter-steps, its drag when it has one.
    bf::PositionalPhysics body;body.position=simd3(origin);body.velocity=simd3(launch);body.acceleration=bf::V3{0,0,0};
    float immersion=0;
    const bool drag=d.pointPhysics&&d.drag>0&&d.mass>1e-5f;
    const auto step=[&]{
        if(drag)bf::originalPointPhysicsStep(body,stepSeconds,worldGravity,d.gravityModifier,bf::V3{0,0,0},d.drag,d.mass,type.radius,immersion);
        else bf::originalPointPhysicsStep(body,stepSeconds,worldGravity,d.gravityModifier);
        return std::array<float,6>{body.position.x,body.position.y,body.position.z,body.velocity.x,body.velocity.y,body.velocity.z};
    };
    // Each step sweeps back over its own path: the vehicles' boxes, the soldiers, then the terrain ray and water.
    const auto hit=[&](const std::array<float,6>& s,double t)->std::optional<fx::Contact>{
        const bf::V3 p{s[0],s[1],s[2]},v{s[3],s[4],s[5]};
        if(p.x<-200||p.z<-200||p.x>terrain.worldSize+200||p.z>terrain.worldSize+200||p.y<lowestGround-200){
            fx::Contact gone;gone.silent=true;return gone; // off the map
        }
        const bf::V3 from=p-v*stepSeconds,sweep=p-from;
        const float sweep2=simd_dot(sweep,sweep);
        std::optional<fx::Contact> best;float nearest=2;
        const float ahead=float(t-targets.t);
        const float speed=simd_length(v);
        const auto cosine=[&](fx::Vec3 n){return speed>0?std::fabs(simd_dot(v/speed,simd3(n))):1.f;}; // the absolute contact cosine
        for(const auto* c:vehicleTargets){
            const auto& shape=*c->shape;
            // a cheap look first: the sweep near its sphere, wherever it can have driven to since
            bf::V3 centre=simd3(c->centre);
            const float slack=shape.radius+2+60*std::fabs(ahead);
            const float u=sweep2>0?std::clamp(simd_dot(centre-from,sweep)/sweep2,0.f,1.f):0.f;
            if(simd_length(from+sweep*u-centre)>slack)continue;
            centre+=targets.velocity(*c)*ahead;
            const auto box=fx::segmentBox(v3(from),v3(p),v3(centre),c->q,shape.lo,shape.hi);
            if(!box||box->fraction>=nearest)continue;
            nearest=box->fraction;
            fx::Contact contact;contact.object=true;contact.material=shape.material;contact.target=c->object;
            contact.point=v3(from+sweep*box->fraction);contact.normal=box->normal;contact.cosine=cosine(box->normal);
            best=contact;
        }
        for(const auto* man:soldierTargets){
            bf::V3 feet=simd3(man->feet);
            const float slack=2.5f+12*std::fabs(ahead); // he runs no faster than this
            const bf::V3 middle=feet+bf::V3{0,.9f,0};
            const float u=sweep2>0?std::clamp(simd_dot(middle-from,sweep)/sweep2,0.f,1.f):0.f;
            if(simd_length(from+sweep*u-middle)>slack)continue;
            feet+=targets.velocity(*man)*ahead;
            const auto posture=targets.posture(*man);
            if(posture==fx::Posture::Dead)continue;
            const auto struck=fx::segmentCapsule(v3(from),v3(p),fx::soldierCapsule(v3(feet),posture,man->forward));
            if(!struck||struck->fraction>=nearest)continue;
            nearest=struck->fraction;
            fx::Contact contact;contact.object=true;contact.soldier=true;contact.target=man->object;
            contact.material=fx::soldierMaterial(posture,struck->point[1]-feet.y);
            contact.point=struck->point;contact.normal=struck->normal;contact.cosine=cosine(struck->normal);
            best=contact;
        }
        if(!skyIsClear||std::min(from.y,p.y)<=highestGround){
            bf::PointProjectileContacts contacts;
            const bf::PointProjectileFrame frame{p,p,v,stepSeconds};
            if(const auto wet=contacts.considerTerrain(frame,terrain,d.collisionGroups))immersion=*wet;
            if(const auto ground=contacts.take()){
                // Projectile::handleCollision: water is passed through unless the projectile goes off on it.
                const bool water=ground->targetMaterial==1;
                const float fraction=sweep2>0?simd_dot(ground->point-from,sweep)/sweep2:0.f;
                if(!(water&&!d.detonateOnWater)&&fraction<nearest){
                    fx::Contact contact;contact.point=v3(ground->point);contact.normal=v3(ground->normal);contact.material=ground->targetMaterial;
                    best=contact;
                }
            }
        }
        return best;
    };
    // The material manager's effect where it strikes (VehicleEffectSounds::collisionTemplate).
    const auto impact=[&](const fx::Contact& c,double t){
        const uint32_t source=d.material!=-1?uint32_t(d.material):0u; // handleCollision's: the template's own unless -1
        if(source==37||c.material==37)return;
        const auto name=matrix.effect(source,c.material,c.object?c.cosine:1.f);
        if(name.empty())return;
        const auto m=bf::collisionEffectTransform(simd3(c.point),simd3(c.normal));
        addEvent(t,registry.intern(name),1,0,m.columns[3].xyz,m.columns[0].xyz,m.columns[1].xyz,m.columns[2].xyz);
        ++counts.impacts;if(c.soldier)++counts.soldierHits;else if(c.object)++counts.vehicleHits;
    };
    uint32_t lastHit=UINT32_MAX; // the material it last touched (none: material 0's row)
    // A body of its own bounces (0.22.8): what it struck decides (originalProjectileCollision); a contact that does
    // not end it makes its collision effect, then the engine's response sends it on (fx::bounceVelocity), unless
    // it does not respond to it at all (water it sinks into).
    const bool bounces=!d.pointPhysics&&contactKnown;
    const fx::SurfaceMaterial own=surface(d.material!=-1?uint32_t(d.material):0u);
    bool sticking=false;int bounced=0;
    std::set<uint32_t> struck; // its Armor's collision ring: each thing makes its effect once (handleUpdate never ages it)
    const auto respond=[&](const fx::Contact& c,std::array<float,6>& s,double t)->bool{
        bf::VehicleProjectileCollisionAction action;
        try{action=bf::originalProjectileCollision(d,true,c.object,c.soldier,false,int(c.material));}catch(const std::exception&){return false;}
        if(action.reset)return false; // it ends here
        if(action.notify){lastHit=c.material;if(struck.insert(c.target).second)impact(c,t);}
        if(!action.continueResponse)return true; // on through it
        const auto v=fx::bounceVelocity({s[3],s[4],s[5]},c.normal,own,surface(c.material),1/stepSeconds,worldGravity,sticking);
        body.position=simd3(c.point)+simd3(c.normal)*.03f;body.velocity=simd3(v);body.acceleration=bf::V3{0,0,0};
        s={body.position.x,body.position.y,body.position.z,body.velocity.x,body.velocity.y,body.velocity.z};
        return true;
    };
    // At rest when it sticks and no longer slides (its speed into the surface a low elasticity leaves it is not motion).
    const auto rest=[&](const fx::Contact& c,const std::array<float,6>& s){return sticking&&fx::slideSpeed({s[3],s[4],s[5]},c.normal)<.05f;};
    fx::Flight flight;
    try{
        if(bounces)flight=fx::flyBouncing(origin,launch,start,flyFor,stepSeconds,step,hit,respond,rest,keep,bounced);
        else flight=fx::fly(origin,launch,start,flyFor,stepSeconds,step,hit,keep);
    }catch(const std::exception&){++counts.failed;return;}
    if(bounced>0)++counts.bounced;

    bool gone=flight.end==fx::Flight::End::Lost;
    if(flight.end==fx::Flight::End::Hit){
        const auto& c=flight.contact;
        bf::VehicleProjectileCollisionAction action;bool stuck=false;
        try{action=bf::originalProjectileCollision(d,true,c.object,c.soldier,false,int(c.material));}
        catch(const std::exception&){stuck=true;} // a sticky projectile stays where it struck
        if(action.notify&&struck.count(c.target)==0)impact(c,flight.t);
        lastHit=c.material;
        gone=action.reset&&!stuck; // otherwise it lies where it struck until its time runs out
    }
    double end=flight.t;
    if(path&&early&&flight.end!=fx::Flight::End::Hit){
        // The recording ended it early where the table knows nothing it could strike (a building, a wall) or by
        // something it does not see (a mine's trigger, a charge's detonator): it ends there as the game ends it. A
        // moving one that a collision resets makes the collision's effect (material 0's row: the surface is not
        // known); otherwise its end effect, if it has one.
        end=recordedEnd;gone=true;
        const fx::Vec3 heading=launch;
        // where it was at its end: a moment along its last motion (never more than the fly-on's moment), or where it lay
        fx::Vec3 at=origin;
        const float ahead=moving?float(std::clamp(recordedEnd-start-double(stepSeconds)/2,0.0,double(flyFor))):0.f;
        for(size_t k=0;k<3;++k)at[k]+=launch[k]*ahead;
        bool resets=false;
        try{resets=bf::originalProjectileCollision(d,true,true,false,false,0).reset;}catch(const std::exception&){}
        flight.samples.erase(std::remove_if(flight.samples.begin(),flight.samples.end(),[&](const fx::FlightSample& s){return s.t>recordedEnd;}),flight.samples.end());
        if(keep&&!flight.samples.empty()&&ahead>0)flight.samples.push_back({recordedEnd,at});
        if(resets&&(moving||d.endEffect.empty())){
            fx::Contact c;c.point=at;c.material=0;
            const float l=std::sqrt(heading[0]*heading[0]+heading[1]*heading[1]+heading[2]*heading[2]);
            c.normal=l>1e-4f?fx::Vec3{-heading[0]/l,-heading[1]/l,-heading[2]/l}:fx::Vec3{0,1,0};
            impact(c,recordedEnd);
        }else if(!d.endEffect.empty()){
            std::string name=d.endEffect;
            if(d.useMMOnEndEffect)name=matrix.effect(uint32_t(d.secondaryMaterial),at[1]<terrain.waterLevelAt(at[0],at[2])?1u:terrain.materialAt(at[0],at[2]),1);
            if(!name.empty()){addEvent(recordedEnd,registry.intern(name),2,0,simd3(at),bf::V3{1,0,0},bf::V3{0,1,0},bf::V3{0,0,1});++counts.detonations;}
        }
    }else if(!gone){
        // Its lifetime's message: onTimeEffect detonates (Projectile::startEndEffect), else it is simply gone. A
        // recorded flight ends when the recording says, but no later than its fuse: a pooled networked projectile
        // (a grenade) is removed 0.2 s after it went off.
        const double fuse=shot.t+double(std::max(lifetime,0.f));
        end=path?std::min(std::max(recordedEnd,flight.t),fuse):fuse;
        if(d.onTimeEffect){
            bf::V3 at=simd3(flight.last);
            if(path&&end<start){ // where its recorded path was at the fuse
                const auto& p=path->path;
                const auto after=std::upper_bound(p.begin(),p.end(),end,[](double t,const fx::RecordedPoint& q){return t<q.t;});
                if(after==p.begin())at=simd3(p.front().p);
                else if(after==p.end())at=simd3(p.back().p);
                else{const auto& a=*(after-1);const float f=float((end-a.t)/std::max(1e-6,after->t-a.t));at=simd3(a.p)+(simd3(after->p)-simd3(a.p))*f;}
            }
            std::string name=d.endEffect;
            if(d.useMMOnEndEffect&&!d.pointPhysics){ // the material manager's branch, for a body that keeps what it touched
                uint32_t touched=lastHit;
                // what it lies on when the table never saw it touch anything (a recorded path): the ground under it
                if(touched==UINT32_MAX&&at.y<=terrain.heightAt(at.x,at.z)+1.5f)touched=terrain.materialAt(at.x,at.z);
                if(at.y<terrain.waterLevelAt(at))touched=1;
                name=matrix.effect(uint32_t(d.secondaryMaterial),touched,1);
            }
            if(!name.empty()){addEvent(end,registry.intern(name),2,0,at,bf::V3{1,0,0},bf::V3{0,1,0},bf::V3{0,0,1});++counts.detonations;}
        }
    }
    if(keep&&(!before.empty()||!flight.samples.empty())){
        OBREffects::Flight kept;kept.t0=path?beforeStart:shot.t;kept.type=kind;
        kept.first=uint32_t(out.samples.size()/3);
        for(const auto& p:before)out.samples.insert(out.samples.end(),{p[0],p[1],p[2]});
        for(const auto& sample:flight.samples)out.samples.insert(out.samples.end(),{sample.position[0],sample.position[1],sample.position[2]});
        kept.count=uint32_t(out.samples.size()/3)-kept.first;
        const double flown=kept.t0+double(kept.count-1)*stepSeconds;
        kept.end=gone&&!path?flown:std::max(flown,end); // a recorded one is there until the recording ends it (a mine lies still)
        if(!gone&&d.onTimeEffect&&d.invisibleAtEndEffect)kept.end=std::min(kept.end,end); // gone with its blast
        if(kept.end-kept.t0<=lastingSeconds)out.longest=std::max(out.longest,kept.end-kept.t0);
        out.flights.push_back(kept);++counts.kept;
    }
}

// Every effect the round can start, flattened to its sprite emitters and mapped for RealityKit.
void Loader::describeEffects(){
    out.effects.assign(registry.names.size(),{});
    std::map<std::string,int> textureIndex;
    size_t emitters=0,meshes=0,firstPerson=0,unseen=0;
    for(size_t i=0;i<registry.names.size();++i){
        auto& effect=out.effects[i];effect.name=registry.names[i];
        if(!particles)continue;
        for(const auto& s:particles->describe(effect.name)){
            if(!s.sprite){++meshes;continue;}               // mesh particles and thrown objects are not drawn here
            if(s.showInFirstPerson){++firstPerson;continue;} // originalEmitterVisible: hidden in a third-person view
            fx::EmitterSource source;
            for(int c=0;c<4;++c)for(int r=0;r<3;++r)source.relative[size_t(c*3+r)]=s.relative.columns[c][r];
            for(const auto& life:s.bundleLifetimes)source.bundleLifetimes.push_back(plain(life));
            source.delay=plain(s.delay);source.lifetime=plain(s.lifetime);source.intensity=plain(s.intensity);
            source.intensityCurve=plain(s.intensityCurve);
            for(size_t k=0;k<3;++k){source.position[k]=plain(s.position[k]);source.speed[k]=plain(s.speed[k]);}
            source.startProbability=s.startProbability;source.looping=s.looping;source.overDamage=s.overDamage;
            source.particleLifetime=plain(s.particleLifetime);source.gravity=plain(s.gravity);source.drag=plain(s.drag);
            source.size=plain(s.size);source.rotation=plain(s.rotation);source.rotationSpeed=plain(s.rotationSpeed);
            source.frame=plain(s.frame);source.animationSpeed=plain(s.animationSpeed);source.colorOffset=plain(s.colorOffset);
            source.sizeCurve=plain(s.sizeCurve);source.gravityCurve=plain(s.gravityCurve);source.dragCurve=plain(s.dragCurve);
            source.rotationCurve=plain(s.rotationCurve);source.animationCurve=plain(s.animationCurve);
            for(size_t k=0;k<4;++k)source.color[k]=plain(s.color[k]);
            source.frames=s.frames;source.additive=s.additive;source.staticColor=s.staticColor;
            source.inverseSourceAlpha=s.inverseSourceAlpha;source.destinationAlpha=s.destinationAlpha;source.intensityAtSpeed=s.intensityAtSpeed;
            const auto n=fx::mapEmitter(source);
            if(!n.visible){++unseen;continue;}
            // Its texture as its blend needs it (0.22.8): premultiplied, or its alpha worked into an opaque colour.
            int texture=-1;
            const auto key=s.texture+"#"+std::to_string(int(n.texture));
            if(const auto known=textureIndex.find(key);known!=textureIndex.end())texture=known->second;
            else{
                const auto image=particles->textures.find(s.texture);
                if(image!=particles->textures.end()&&image->second.width&&image->second.height&&
                   image->second.rgba.size()==size_t(image->second.width)*image->second.height*4){
                    auto ready=fitImage(image->second,256);
                    fx::prepareSpriteTexture(ready.rgba,n.texture);
                    out.textures.push_back(std::move(ready));out.premultiplied.push_back(n.texture==fx::SpriteTexture::Premultiplied?1:0);
                    texture=int(out.textures.size())-1;
                }else std::cout<<"[replay] effects: "<<effect.name<<": the texture "<<s.texture<<" could not be used"<<std::endl;
                textureIndex.emplace(key,texture);
            }
            OBREmitter e{};
            e.x=n.origin[0];e.y=n.origin[1];e.z=n.origin[2];
            e.dx=n.direction[0];e.dy=n.direction[1];e.dz=n.direction[2];
            e.boxX=n.box[0];e.boxY=n.box[1];e.boxZ=n.box[2];
            e.speed=n.speed;e.speedVariation=n.speedVariation;e.spreadingAngle=n.spreadingAngle;
            e.birthRate=n.birthRate;e.delay=n.delay;e.emitDuration=n.emitDuration;e.idle=n.idle;e.stopAfter=n.stopAfter;e.probability=n.probability;
            e.lifeSpan=n.lifeSpan;e.lifeSpanVariation=n.lifeSpanVariation;
            e.size=n.size;e.sizeVariation=n.sizeVariation;e.sizeEnd=n.sizeEnd;e.sizePower=n.sizePower;
            e.accelerationY=n.accelerationY;e.damping=n.damping;
            e.angle=n.angle;e.angleVariation=n.angleVariation;e.angularSpeed=n.angularSpeed;e.angularSpeedVariation=n.angularSpeedVariation;
            e.startR=n.start[0];e.startG=n.start[1];e.startB=n.start[2];e.endR=n.end[0];e.endG=n.end[1];e.endB=n.end[2];
            e.damagedR=n.damaged[0];e.damagedG=n.damaged[1];e.damagedB=n.damaged[2];
            e.alpha=n.alpha;e.colourVariation=n.colourVariation;e.opacity=int32_t(n.opacity);
            e.looping=n.looping?1:0;e.additive=n.additive?1:0;e.damageColour=n.damageColour?1:0;e.texture=texture;
            e.gridSide=n.grid.side;e.frameRate=n.grid.frameRate;e.frameRateVariation=n.grid.frameRateVariation;
            e.initialFrame=n.grid.initialFrame;e.initialFrameVariation=n.grid.initialFrameVariation;e.intensityAtSpeed=n.intensityAtSpeed;
            effect.emitters.push_back(e);++emitters;
        }
    }
    // What shows nothing, and why (0.22.8): each effect the round uses with no emitter to draw, by how often it
    // starts, said as not described (ParticleEffects::describe knows no emitter of it: the notes on reading the
    // game's effects say why) or as having only what the table does not draw (meshes, first-person emitters, alpha
    // too low to see). Then the notes themselves, by reason.
    std::vector<size_t> starts(out.effects.size(),0);
    for(const auto& e:out.events)if(e.effect>=0&&size_t(e.effect)<starts.size())++starts[size_t(e.effect)];
    std::vector<std::pair<size_t,std::string>> missing;
    for(size_t i=0;i<out.effects.size();++i){
        if(!out.effects[i].emitters.empty())continue;
        const bool described=particles&&!particles->describe(out.effects[i].name).empty();
        missing.push_back({starts[i],out.effects[i].name+(described?" (nothing the table draws)":" (not described)")});
    }
    std::sort(missing.begin(),missing.end(),[](const auto& a,const auto& b){return a.first>b.first;});
    if(!missing.empty()){
        std::string line;
        for(size_t i=0;i<missing.size()&&i<24;++i)line+=(i?", ":"")+missing[i].second+" x"+std::to_string(missing[i].first);
        std::cout<<"[replay] effects: "<<missing.size()<<" of the round's effects show nothing: "<<line<<(missing.size()>24?", ...":"")<<std::endl;
    }
    if(particles&&!particles->issues.empty()){
        std::map<std::string,std::vector<std::string>> reasons; // reason → what
        for(const auto& issue:particles->issues){
            std::string reason=issue,what;
            for(const char* prefix:{"Missing original visual effect: ","Unported original visual component: "})
                if(issue.rfind(prefix,0)==0){reason=std::string(prefix).substr(0,std::strlen(prefix)-2);what=issue.substr(std::strlen(prefix));}
            if(what.empty())if(const auto colon=issue.rfind(": ");colon!=std::string::npos){reason=issue.substr(colon+2);what=issue.substr(0,colon);}
            if(const auto colon=what.rfind(": ");colon!=std::string::npos)what=what.substr(colon+2); // file:line: name
            reasons[reason].push_back(what);
        }
        for(const auto& [reason,list]:reasons){
            std::string names;
            for(size_t i=0;i<list.size()&&i<8;++i)names+=(i?", ":"")+list[i];
            std::cout<<"[replay] effects: left out of the game's effects ("<<list.size()<<"): "<<reason<<": "<<names<<(list.size()>8?", ...":"")<<std::endl;
        }
    }
    // Starts of effects that show nothing are dropped.
    out.events.erase(std::remove_if(out.events.begin(),out.events.end(),[&](const OBREffectEvent& e){
        return e.effect<0||size_t(e.effect)>=out.effects.size()||out.effects[size_t(e.effect)].emitters.empty();}),out.events.end());
    std::cout<<"[replay] effects: "<<emitters<<" sprite emitters in "<<out.effects.size()<<" effects ("<<meshes<<" mesh emitters, "
        <<firstPerson<<" first-person and "<<unseen<<" invisible left out), "<<out.textures.size()<<" textures"<<std::endl;
}

// The drawn projectiles' meshes, as the models' (replay_models.mm addMesh): batches in the table's handedness.
void Loader::buildProjectileMeshes(){
    if(!weapons)return;
    std::map<std::string,int> textureIndex;
    for(size_t i=0;i<out.types.size();++i){
        auto& type=out.types[i];
        if(!type.drawn)continue;
        std::map<bf::replay::BatchKey,bf::replay::StaticBatch> batches;
        std::vector<bf::replay::VertexIn> vertices;
        for(const auto& node:typeDefinitions[i]->model.nodes){
            if(node.mesh.empty()||!node.initiallyVisible())continue;
            const auto mesh=weapons->meshes.find(node.mesh);
            if(mesh==weapons->meshes.end())continue;
            float m[16];
            for(int c=0;c<4;++c)for(int r=0;r<4;++r)m[c*4+r]=node.model.columns[c][r]*(c<3?node.meshScale[c]:1.f);
            for(const auto& part:mesh->second.parts){
                if(part.indices.empty()||part.vertices.empty())continue;
                vertices.clear();vertices.reserve(part.vertices.size());
                for(const auto& v:part.vertices)
                    vertices.push_back({v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z,finite(v.uv.x),finite(v.uv.y)});
                bf::replay::BatchKey key;key.texture=part.texture;key.alphaTest=part.alphaTest&&!part.texture.empty();
                key.alphaRef=part.alphaTestRef;key.twoSided=part.twoSided;key.transparent=part.transparent;
                bf::replay::addStaticPart(batches,key,vertices,part.indices,m,bf::replay::TableFrame{0,0});
            }
        }
        for(auto& [key,batch]:batches){
            if(batch.indices.empty())continue;
            int index=-1;
            if(!key.texture.empty()){
                if(const auto known=textureIndex.find(key.texture);known!=textureIndex.end())index=known->second;
                else{
                    try{
                        auto image=decodeTexture(assets,key.texture,256);
                        if(image.width&&image.height&&image.rgba.size()==size_t(image.width)*image.height*4){
                            out.meshMasks.push_back(bf::replay::alphaMask(image.rgba));
                            out.meshTextures.push_back(std::move(image));index=int(out.meshTextures.size())-1;
                        }
                    }catch(const std::exception& e){std::cout<<"[replay] effects: texture "<<key.texture<<": "<<e.what()<<std::endl;}
                    textureIndex.emplace(key.texture,index);
                }
            }
            type.batchTextures.push_back(index);type.batches.push_back(std::move(batch));
        }
    }
}
}

OBREffects* openbf42ReplayLoadEffects(const char* mod,const char* level,const char* modeDirectory,const OBRReplay* replay,int hd,char* error,int errorSize){
    return openbf42ReplayLoadEffectsFrom(mod,level,modeDirectory,replay,nullptr,hd,error,errorSize);
}
OBREffects* openbf42ReplayLoadEffectsFrom(const char* mod,const char* level,const char* modeDirectory,const OBRReplay* replay,
                                          const char* recordingPath,int hd,char* error,int errorSize){
    auto out=std::make_unique<OBREffects>();
    bf::Vfs assets;
    std::optional<bf::Terrain> terrain;
    try{
        const auto catalog=bf::GameModCatalog::discover(documentsPath()/"Data");
        const auto* found=findMod(catalog,mod?mod:"");
        if(!found)throw std::runtime_error(std::string("The mod ")+(mod?mod:"")+" is not installed on this device");
        const auto active=catalog.activate(found->id);
        const auto archive=findLevel(active,level?level:"");
        if(archive.empty())throw std::runtime_error(std::string("The map ")+(level?level:"")+" is not installed on this device");
        {TextureChoiceWhileMounting choice(hd!=0);active.mountLevel(assets,archive);}
        terrain.emplace(bf::Terrain::load(assets,archive.stem().string()));
    }catch(const std::exception& e){
        std::cerr<<"[replay] the effects could not be loaded: "<<e.what()<<std::endl;
        copyError(e.what(),error,errorSize);return nullptr;
    }catch(...){
        std::cerr<<"[replay] the effects could not be loaded"<<std::endl;
        copyError("The effects could not be loaded",error,errorSize);return nullptr;
    }
    // From here on a failure leaves what was made: the round still plays with fewer effects.
    try{Loader loader(assets,*terrain,replay,*out,recordingPath?recordingPath:"");loader.run(modeFolder(modeDirectory));}
    catch(const std::exception& e){std::cerr<<"[replay] effects: stopped early: "<<e.what()<<std::endl;}
    catch(...){std::cerr<<"[replay] effects: stopped early"<<std::endl;}
    // A failure part-way may leave events naming effects that were never described.
    out->events.erase(std::remove_if(out->events.begin(),out->events.end(),[&](const OBREffectEvent& e){
        return e.effect<0||size_t(e.effect)>=out->effects.size()||out->effects[size_t(e.effect)].emitters.empty();}),out->events.end());
    return out.release();
}
void openbf42ReplayFreeEffects(OBREffects* effects){delete effects;}

int openbf42ReplayEffectCount(const OBREffects* e){return e?int(e->effects.size()):0;}
const char* openbf42ReplayEffectName(const OBREffects* e,int effect){
    return e&&effect>=0&&effect<int(e->effects.size())?e->effects[size_t(effect)].name.c_str():"";
}
int openbf42ReplayEffectEmitterCount(const OBREffects* e,int effect){
    return e&&effect>=0&&effect<int(e->effects.size())?int(e->effects[size_t(effect)].emitters.size()):0;
}
void openbf42ReplayEffectEmitter(const OBREffects* e,int effect,int emitter,OBREmitter* out){
    if(!e||!out||effect<0||effect>=int(e->effects.size()))return;
    const auto& list=e->effects[size_t(effect)].emitters;
    if(emitter>=0&&emitter<int(list.size()))*out=list[size_t(emitter)];
}
int openbf42ReplayEffectTextureCount(const OBREffects* e){return e?int(e->textures.size()):0;}
int openbf42ReplayEffectTexturePremultiplied(const OBREffects* e,int texture){
    return e&&texture>=0&&size_t(texture)<e->premultiplied.size()?e->premultiplied[size_t(texture)]:1;
}
const uint8_t* openbf42ReplayEffectTexture(const OBREffects* e,int texture,uint32_t* width,uint32_t* height){
    if(!e||texture<0||texture>=int(e->textures.size()))return nullptr;
    const auto& image=e->textures[size_t(texture)];
    if(width)*width=image.width;
    if(height)*height=image.height;
    return image.rgba.data();
}
int openbf42ReplayEffectEvents(const OBREffects* e,double t0,double t1,OBREffectEvent* out,int max){
    if(!e||!out||max<=0||!(t1>t0))return 0;
    auto at=std::lower_bound(e->events.begin(),e->events.end(),t0,[](const OBREffectEvent& event,double t){return event.t<t;});
    int n=0;
    for(;at!=e->events.end()&&at->t<t1&&n<max;++at)out[n++]=*at;
    return n;
}
int openbf42ReplayProjectilesAt(const OBREffects* e,double t,OBRProjectile* out,int max){
    if(!e||!out||max<=0||!std::isfinite(t))return 0;
    int n=0;
    const auto add=[&](const OBREffects::Flight& f){
        if(t<f.t0||t>f.end||f.count==0)return;
        const double last=f.t0+double(f.count-1)*stepSeconds;
        const auto point=fx::flightAt(&e->samples[size_t(f.first)*3],f.count,f.t0,stepSeconds,std::min(t,last));
        if(!point)return;
        const auto& type=e->types[size_t(f.type)];
        const float length=type.tracer?(t>last?0.f:fx::tracerLength(point->speed,t-f.t0,type.tracerScale)):1.f;
        out[n++]={uint32_t(&f-e->flights.data()),f.type,point->position[0],point->position[1],point->position[2],
                  point->direction[0],point->direction[1],point->direction[2],length};
    };
    auto at=std::lower_bound(e->flights.begin(),e->flights.end(),t-e->longest-1e-6,[](const OBREffects::Flight& f,double v){return f.t0<v;});
    for(;at!=e->flights.end()&&at->t0<=t&&n<max;++at)if(at->end-at->t0<=lastingSeconds)add(*at);
    for(const uint32_t i:e->lasting){if(n>=max)break;add(e->flights[i]);}
    return n;
}
int openbf42ReplayProjectileTypeCount(const OBREffects* e){return e?int(e->types.size()):0;}
void openbf42ReplayProjectileTypeInfo(const OBREffects* e,int type,OBRProjectileType* info){
    if(!e||!info||type<0||type>=int(e->types.size()))return;
    const auto& t=e->types[size_t(type)];
    *info={t.drawn?1:0,t.tracer?1:0,t.radius};
}
int openbf42ReplayProjectileTypeEffects(const OBREffects* e,int type,OBRAttachedEffect* out,int max){
    if(!e||!out||max<=0||type<0||type>=int(e->types.size()))return 0;
    int n=0;
    for(const auto& a:e->types[size_t(type)].attached){
        if(n==max)break;
        if(a.effect>=0&&size_t(a.effect)<e->effects.size()&&!e->effects[size_t(a.effect)].emitters.empty())out[n++]=a;
    }
    return n;
}
static const bf::replay::StaticBatch* projectileBatch(const OBREffects* e,int type,int batch){
    if(!e||type<0||type>=int(e->types.size()))return nullptr;
    const auto& t=e->types[size_t(type)];
    return batch>=0&&batch<int(t.batches.size())?&t.batches[size_t(batch)]:nullptr;
}
int openbf42ReplayProjectileBatchCount(const OBREffects* e,int type){
    return e&&type>=0&&type<int(e->types.size())?int(e->types[size_t(type)].batches.size()):0;
}
void openbf42ReplayProjectileBatchInfo(const OBREffects* e,int type,int batch,OBRBatchInfo* info){
    const auto* b=projectileBatch(e,type,batch);
    if(!b||!info)return;
    *info={uint32_t(b->positions.size()/3),uint32_t(b->indices.size()),e->types[size_t(type)].batchTextures[size_t(batch)],
        b->key.alphaTest?1:0,b->key.twoSided?1:0,b->key.transparent?1:0,b->key.alphaRef};
}
const float* openbf42ReplayProjectileBatchPositions(const OBREffects* e,int type,int batch){const auto* b=projectileBatch(e,type,batch);return b?b->positions.data():nullptr;}
const float* openbf42ReplayProjectileBatchNormals(const OBREffects* e,int type,int batch){const auto* b=projectileBatch(e,type,batch);return b?b->normals.data():nullptr;}
const float* openbf42ReplayProjectileBatchUVs(const OBREffects* e,int type,int batch){const auto* b=projectileBatch(e,type,batch);return b?b->uvs.data():nullptr;}
const uint32_t* openbf42ReplayProjectileBatchIndices(const OBREffects* e,int type,int batch){const auto* b=projectileBatch(e,type,batch);return b?b->indices.data():nullptr;}
int openbf42ReplayProjectileTextureCount(const OBREffects* e){return e?int(e->meshTextures.size()):0;}
const uint8_t* openbf42ReplayProjectileTexture(const OBREffects* e,int texture,uint32_t* width,uint32_t* height){
    if(!e||texture<0||texture>=int(e->meshTextures.size()))return nullptr;
    const auto& image=e->meshTextures[size_t(texture)];
    if(width)*width=image.width;
    if(height)*height=image.height;
    return image.rgba.data();
}
const uint8_t* openbf42ReplayProjectileTextureMask(const OBREffects* e,int texture,uint32_t* width,uint32_t* height){
    if(!e||texture<0||texture>=int(e->meshMasks.size())||e->meshMasks[size_t(texture)].empty())return nullptr;
    const auto& image=e->meshTextures[size_t(texture)];
    if(width)*width=image.width;
    if(height)*height=image.height;
    return e->meshMasks[size_t(texture)].data();
}
static const OBREffects::Wheel* wheelEffect(const OBREffects* e,int32_t model,int index){
    if(!e||model<0||size_t(model)>=e->wheels.size()||index<0||size_t(index)>=e->wheels[size_t(model)].size())return nullptr;
    const auto& wheel=e->wheels[size_t(model)][size_t(index)];
    return wheel.at.effect>=0&&size_t(wheel.at.effect)<e->effects.size()?&wheel:nullptr;
}
int openbf42ReplayWheelEffectCount(const OBREffects* e,int32_t model){
    return e&&model>=0&&size_t(model)<e->wheels.size()?int(e->wheels[size_t(model)].size()):0;
}
void openbf42ReplayWheelEffect(const OBREffects* e,int32_t model,int index,OBRAttachedEffect* out){
    if(!out)return;
    if(const auto* wheel=wheelEffect(e,model,index))*out=wheel->at;else *out=OBRAttachedEffect{-1,0,0,0};
}
int openbf42ReplayWheelEffectWorksOn(const OBREffects* e,int32_t model,int index,int32_t material){
    const auto* wheel=wheelEffect(e,model,index);
    return wheel&&std::find(wheel->materials.begin(),wheel->materials.end(),int(material))!=wheel->materials.end()?1:0;
}
int openbf42ReplayGroundAt(const OBREffects* e,float x,float z,float* height,int32_t* material){
    if(!e||e->groundSide==0||!(e->worldSize>0)||!std::isfinite(x)||!std::isfinite(z))return 0;
    const float cell=e->worldSize/float(e->groundSide);
    const long gx=long(std::floor(x/cell)),gz=long(std::floor(z/cell));
    if(gx<0||gz<0||gx>=long(e->groundSide)||gz>=long(e->groundSide))return 0;
    const size_t at=size_t(gz)*e->groundSide+size_t(gx);
    if(height)*height=e->groundHeights[at];
    if(material)*material=e->groundWet[at]?1:int32_t(e->groundMaterials[at]);
    return 1;
}
int openbf42ReplayArmorEffects(const OBREffects* e,int32_t model,float hp,int32_t* stage,OBRAttachedEffect* out,int max){
    if(stage)*stage=INT32_MIN;
    if(!e||model<0||size_t(model)>=e->armor.size()||!std::isfinite(hp))return 0;
    const auto& stages=e->armor[size_t(model)];
    if(stages.empty())return 0;
    // Armor::playEffect: above 0.001 hit points the lowest threshold at or above them; destroyed, stage 0
    // (no hit material known: material -1 looks up 0).
    const auto chosen=bf::originalArmorEffectStage(stages,hp,-1,false);
    if(chosen==stages.end())return 0;
    if(stage)*stage=chosen->first;
    int n=0;
    if(out)for(const auto& a:chosen->second){
        if(n>=max)break;
        if(a.effect>=0&&size_t(a.effect)<e->effects.size()&&!e->effects[size_t(a.effect)].emitters.empty())out[n++]=a;
    }
    return n;
}
