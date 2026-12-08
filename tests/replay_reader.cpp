// SPDX-License-Identifier: GPL-3.0-or-later
// The Replay Table's reader of BattleView recordings (Skandia's bf42plus / server recorder format v5).
// The fixture below is written for this test; it is not taken from a recording.
#include "replay_recording.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>

static int failures=0;
static void check(bool ok,const char* what){if(!ok){std::printf("FAIL: %s\n",what);++failures;}}
static bool near(double a,double b,double e=1e-3){return std::fabs(a-b)<e;}

static const char* fixture=
R"({"k":"h","v":5,"plus":"2.0","hz":10}
{"k":"e","t":0.000,"e":"serverInfo","mapId":"BF1942","mod":"bf1942","gameId":"BF1942"}
{"k":"e","t":0.200,"e":"setLevel","level":"bf1942/levels/gazala/","mode":"conquest.con"}
{"k":"e","t":0.500,"e":"createPlayer","pid":1,"name":"Alpha Å","team":1,"ai":1}
{"k":"e","t":0.500,"e":"createPlayer","pid":2,"name":"Bravo","team":2,"ai":0}
{"k":"cp","t":0.500,"id":900,"name":"Base","tmpl":"AXIS_BASE","pos":[100,10,200],"team":1}
{"k":"cp","t":0.500,"id":901,"name":"Village","tmpl":"village","pos":[300,12,400],"team":-1}
{"k":"o","t":1.000,"id":10,"gid":1,"tmpl":"GermanSoldier","tid":5,"team":1}
{"k":"o","t":1.000,"id":20,"gid":2,"tmpl":"Willy","tid":6,"team":0,"maxhp":50.0}
{"k":"s","t":1.000,"o":[[10,0,5,0,0,0,0,1],[20,50,5,50,0,0,0,1]]}
{"k":"p","t":1.000,"p":[[1,1,10,10,0,0],[2,2,21,20,1,0]]}
{"k":"tk","t":1.000,"v":[150,140]}
{"k":"s","t":1.100,"o":[[10,10,5,0,0,0,0,1]]}
{"k":"f","t":1.200,"id":10,"pid":1,"w":"Kar98","p":[10,6,0],"d":[1,0,0]}
this line is not json
{"k":"s","t":5.000,"o":[[20,90,5,50,0,0,0,1]]}
{"k":"p","t":5.500,"p":[[2,2,30,30,0,0]]}
{"k":"cp","t":5.500,"id":901,"team":2}
{"k":"tk","t":5.500,"v":[120,139]}
{"k":"d","t":6.000,"id":10}
{"k":"o","t":6.000,"id":10,"gid":3,"tmpl":"BritishSoldier","tid":7,"team":2}
{"k":"s","t":6.000,"o":[[10,500,5,500,0,0,0,1]]}
{"k":"s","t":6.100,"o":[[10,510,5,500,0,0,0,1]]}
{"k":"o","t":6.200,"id":40,"gid":4,"tmpl":"PanzerIV","tid":8,"team":1}
{"k":"s","t":6.200,"o":[[40,700,5,700,0,0,0,1]]}
{"k":"e","t":6.300,"e":"enterVehicle","pid":3,"netId":40}
{"k":"p","t":6.300,"p":[[3,1,40,40,0,0]]}
{"k":"p","t":6.500,"p":[[3,1,41,41,0,0]]}
{"k":"s","t":7.000,"o":[[10,52)";

using namespace bf::replay;

static std::optional<Marker> markerFor(const std::vector<Marker>& markers,uint32_t object){
    for(const auto& m:markers)if(m.object==object)return m;
    return std::nullopt;
}

int main(){
    const auto rec=Recording::parse(fixture);
    { // header_level_mod_duration
        const auto& h=rec.header();
        check(h.version==5,"header version");check(near(h.hz,10),"header hz");
        check(h.level=="gazala","header level");check(h.mod=="bf1942","header mod");check(h.game=="bf1942","header game");
        check(h.mode=="conquest.con","header mode");check(near(h.duration,6.5),"header duration");
        check(rec.playerName(1)=="Alpha \xc3\x85","player name with escape");check(rec.playerName(7).empty(),"unknown player name");
    }
    { // lerp_between_samples
        const auto markers=rec.markersAt(1.05);const auto soldier=markerFor(markers,10);
        check(soldier&&near(soldier->pose.x,5),"lerp between samples");
        check(soldier&&soldier->team==1&&soldier->pid==1&&soldier->occupied&&soldier->kind==Kind::Soldier,"soldier marker fields");
        check(rec.markersAt(0.9).empty(),"nothing before the first sample");
    }
    { // gap_holds_then_moves
        const auto atThree=markerFor(rec.markersAt(3.0),20);check(atThree&&near(atThree->pose.x,50),"gap holds the last pose");
        const auto late=markerFor(rec.markersAt(4.95),20);check(late&&near(late->pose.x,70),"gap moves in the last period");
    }
    { // player_in_vehicle_uses_root
        const auto jeep=markerFor(rec.markersAt(2.0),20);
        check(jeep&&jeep->occupied&&jeep->team==2&&jeep->pid==2&&jeep->kind==Kind::Ground,"player in a vehicle is drawn at its root");
        check(!markerFor(rec.markersAt(2.0),21),"the unseen seat is not drawn");
    }
    { // unseen_object_not_drawn + empty_vehicle_grey
        const auto markers=rec.markersAt(5.6);
        check(markers.size()==2,"unseen on-foot object is not drawn");
        const auto jeep=markerFor(markers,20);
        check(jeep&&!jeep->occupied&&jeep->team==0&&jeep->pid==-1&&near(jeep->pose.x,90),"an empty vehicle is grey");
    }
    { // reused_id_new_life
        const auto old=markerFor(rec.markersAt(5.95),10);check(old&&near(old->pose.x,10),"old life holds until destroyed");
        const auto fresh=markerFor(rec.markersAt(6.05),10);check(fresh&&near(fresh->pose.x,505),"new life interpolates on its own");
    }
    { // driver_drives_tank: a driver's row has vehicle == root, like a soldier on foot
        const auto driving=rec.markersAt(6.4);const auto tank=markerFor(driving,40);
        check(tank&&tank->kind==Kind::Ground&&tank->occupied&&tank->pid==3&&tank->team==1,"a driven tank is a vehicle");
        const auto left=rec.markersAt(6.6);const auto empty=markerFor(left,40);
        check(empty&&!empty->occupied&&empty->team==0,"the tank is grey once the driver leaves");
    }
    { // riders_at: each present player, the object they are drawn on, and their place among its crew
        const auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":4,\"name\":\"Gunner\",\"team\":2}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":2,\"name\":\"Driver\",\"team\":2}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":50,\"tmpl\":\"Sherman\"}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[50,1,2,3,0,0,0,1]]}\n"
            "{\"k\":\"p\",\"t\":0,\"p\":[[2,2,50,50,0,0],[4,2,51,50,1,0],[9,1,77,77,0,0]]}");
        const auto riders=r.ridersAt(0.5);
        check(riders.size()==2,"two riders drawn; the unseen one is left out");
        check(riders.size()==2&&riders[0].pid==2&&riders[0].object==50&&riders[0].order==0,"driver first");
        check(riders.size()==2&&riders[1].pid==4&&riders[1].object==50&&riders[1].order==1,"gunner second in the same hull");
        const auto players=r.players();
        check(players.size()==2&&players[0].first==2&&players[0].second=="Driver"&&players[1].first==4,"players by pid");
    }
    { // scoreboard, battle log, radio and effects (0.22.5)
        auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":1,\"name\":\"Alpha\",\"team\":1}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":2,\"name\":\"Bravo\",\"team\":2}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"gameStatus\",\"status\":1}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":40,\"tmpl\":\"Sherman\",\"maxhp\":100.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[40,50,1,60,0,0,0,1]]}\n"
            "{\"k\":\"a\",\"t\":0,\"a\":[[40,100.0,-1]]}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"enterVehicle\",\"pid\":2,\"netId\":40}\n"
            "{\"k\":\"p\",\"t\":0,\"p\":[[1,1,10,10,0,0],[2,2,40,40,0,0]]}\n"
            "{\"k\":\"e\",\"t\":1,\"e\":\"score\",\"kind\":7,\"pid\":1,\"victim\":14,\"weapon\":1,\"bodypart\":0}\n"
            "{\"k\":\"e\",\"t\":2,\"e\":\"score\",\"kind\":3,\"pid\":1,\"victim\":2,\"weapon\":5,\"bodypart\":0,\"weaponName\":\"K98\"}\n"
            "{\"k\":\"e\",\"t\":2,\"e\":\"score\",\"kind\":4,\"pid\":2,\"victim\":2,\"weapon\":5,\"bodypart\":0}\n"
            "{\"k\":\"chat\",\"t\":3,\"pid\":2,\"team\":2,\"text\":\"Bravo: hello\"}\n"
            "{\"k\":\"e\",\"t\":4,\"e\":\"score\",\"kind\":0,\"pid\":2,\"victim\":0,\"weapon\":0,\"bodypart\":0}\n"
            "{\"k\":\"e\",\"t\":5,\"e\":\"radio\",\"pid\":2,\"msg\":15,\"global\":1}\n"
            "{\"k\":\"e\",\"t\":6,\"e\":\"score\",\"kind\":6,\"pid\":1,\"victim\":3,\"weapon\":5,\"bodypart\":0}\n"
            "{\"k\":\"o\",\"t\":6,\"id\":60,\"tmpl\":\"GrenadeAlliesProjectile\"}\n"
            "{\"k\":\"s\",\"t\":6,\"o\":[[60,10,2,10,0,0,0,1]]}\n"
            "{\"k\":\"o\",\"t\":6,\"id\":61,\"tmpl\":\"BinocularsProjectile\"}\n"
            "{\"k\":\"s\",\"t\":6,\"o\":[[61,5,2,5,0,0,0,1]]}\n"
            "{\"k\":\"s\",\"t\":6.1,\"o\":[[60,12,2,10,0,0,0,1]]}\n"
            "{\"k\":\"d\",\"t\":6.5,\"id\":60}\n"
            "{\"k\":\"d\",\"t\":6.5,\"id\":61}\n"
            "{\"k\":\"f\",\"t\":7,\"id\":40,\"pid\":2,\"w\":\"ShermanGunBarrel\",\"p\":[50,3,62],\"d\":[0,0,1]}\n"
            "{\"k\":\"f\",\"t\":7,\"id\":40,\"pid\":2,\"w\":\"Coaxial_browning\",\"p\":[50,3,62],\"d\":[0,0,1]}\n"
            "{\"k\":\"a\",\"t\":7.5,\"a\":[[40,25.0,1]]}\n"
            "{\"k\":\"pn\",\"t\":8,\"o\":[[900,\"PanzerIVShell\"],[901,\"Mp40Bullet\"]]}\n"
            "{\"k\":\"pj\",\"t\":8,\"o\":[[900,100,5,100],[901,1,1,1]]}\n"
            "{\"k\":\"pj\",\"t\":8.1,\"o\":[[900,110,4,100]]}\n"
            "{\"k\":\"pd\",\"t\":8.2,\"o\":[900,901]}\n"
            "{\"k\":\"a\",\"t\":9,\"a\":[[40,0.0,1]]}\n"
            "{\"k\":\"e\",\"t\":10,\"e\":\"gameStatus\",\"status\":2}\n"
            "{\"k\":\"e\",\"t\":11,\"e\":\"score\",\"kind\":3,\"pid\":1,\"victim\":2,\"weapon\":5,\"bodypart\":0}");
        r.setRadioText(0,"Armor spotted!");
        const ScoreWeights weights; // the game's defaults: kill 3, death -1, team kill -3, capture 20
        const auto board=r.scoreboardAt(12,weights);
        check(board.players.size()==2,"two players on the board");
        check(board.players.size()==2&&board.players[0].pid==2&&board.players[0].total==19&&board.players[0].captures==1&&board.players[0].deaths==1,
              "Bravo first: a capture and a death");
        check(board.players.size()==2&&board.players[1].pid==1&&board.players[1].kills==1&&board.players[1].teamKills==1&&board.players[1].total==0,
              "Alpha: a kill and a team kill, spawns and the after-round kill not counted");
        check(board.teams[1].total==0&&board.teams[2].total==19&&board.teams[1].kills==1,"team totals");
        check(r.scoreboardAt(2.5,weights).players[0].pid==1,"at 2.5 s Alpha leads");
        const auto log=r.logAt(12,10);
        check(log.size()==5,"kill, chat, capture, radio and team kill lines (not the after-round kill)");
        check(log.size()==5&&log[0].text=="Alpha killed Bravo (K98)"&&log[0].kind==LogKind::Kill,"kill line names the weapon");
        check(log.size()==5&&log[1].text=="Bravo: hello"&&log[1].kind==LogKind::Chat&&log[1].team==2,"chat line");
        check(log.size()==5&&log[2].kind==LogKind::Capture&&log[2].text=="Bravo captured a flag","capture line");
        check(log.size()==5&&log[3].kind==LogKind::Radio&&log[3].text=="Bravo: Armor spotted!","radio line with its text");
        check(r.logAt(12,2).size()==2&&r.logAt(12,2)[1].kind==LogKind::TeamKill,"the last lines only");
        const auto said=r.radioSaidAt(6,3);
        check(said.size()==1&&said[0].first==2&&said[0].second=="Armor spotted!","radio said in the last 3 s");
        check(r.radioSaidAt(9,3).empty(),"and then gone");
        const auto effects=r.effectsBetween(0,12);
        int explosions=0,big=0,muzzles=0;
        for(const auto& e:effects){
            if(e.kind==EffectKind::Explosion){++explosions;}
            if(e.kind==EffectKind::BigExplosion){++big;check(near(e.x,50)&&near(e.z,60),"the tank blows up where it is");}
            if(e.kind==EffectKind::Muzzle){++muzzles;check(near(e.x,50)&&near(e.dz,1),"cannon smoke at the muzzle");}
        }
        check(explosions==2,"the grenade and the shell explode; binoculars and bullets do not");
        bool grenadeAtLastPose=false,shellAtLastPlace=false;
        for(const auto& e:effects)if(e.kind==EffectKind::Explosion){
            if(near(e.t,6.5)&&near(e.x,12))grenadeAtLastPose=true;
            if(near(e.t,8.2)&&near(e.x,110))shellAtLastPlace=true;
        }
        check(grenadeAtLastPose&&shellAtLastPlace,"explosions where the grenade and shell ended");
        check(big==1,"one destroyed vehicle");
        check(muzzles==1,"the cannon smokes, the coaxial MG does not");
        const auto damaged=markerFor(r.markersAt(8),40);
        check(damaged&&near(damaged->health,0.25f),"the tank's health is a quarter");
    }
    { // leavers_and_recycled_ids: a player who left is off the board; a new player on a freed pid starts at zero
        const auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":5,\"name\":\"Old\",\"team\":1}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":6,\"name\":\"Stays\",\"team\":2}\n"
            "{\"k\":\"e\",\"t\":1,\"e\":\"score\",\"kind\":3,\"pid\":5,\"victim\":6,\"weapon\":1}\n"
            "{\"k\":\"e\",\"t\":1,\"e\":\"score\",\"kind\":8,\"pid\":6,\"victim\":0,\"weapon\":0}\n"
            "{\"k\":\"e\",\"t\":1,\"e\":\"score\",\"kind\":9,\"pid\":6,\"victim\":0,\"weapon\":0}\n"
            "{\"k\":\"e\",\"t\":2,\"e\":\"destroyPlayer\",\"pid\":5}\n"
            "{\"k\":\"e\",\"t\":4,\"e\":\"createPlayer\",\"pid\":5,\"name\":\"New\",\"team\":2}\n"
            "{\"k\":\"e\",\"t\":5,\"e\":\"score\",\"kind\":4,\"pid\":5,\"victim\":5,\"weapon\":1}");
        const ScoreWeights w;
        const auto during=r.scoreboardAt(1.5,w);
        check(during.players.size()==2,"both on the board while playing");
        const auto gone=r.scoreboardAt(3,w);
        check(gone.players.size()==1&&gone.players[0].pid==6,"the leaver is off the board");
        check(gone.teams[1].kills==1&&gone.teams[1].players==0,"the team keeps the leaver's kill but not the player");
        check(gone.players.size()==1&&gone.players[0].objectives==1&&gone.players[0].teamKills==0&&gone.players[0].total==5-15,
              "an objective team kill is not an ordinary team kill");
        const auto later=r.scoreboardAt(6,w);
        bool fresh=false;
        for(const auto& p:later.players)if(p.pid==5)fresh=p.name=="New"&&p.kills==0&&p.deaths==1&&p.team==2;
        check(later.players.size()==2&&fresh,"the new player on pid 5 starts from zero under their own name");
        const auto log=r.logAt(6,10);
        check(!log.empty()&&log[0].text.rfind("Old killed",0)==0,"old log lines keep the old name");
    }
    { // model_keys: which model each marker shows (0.22.6): vehicles by template, soldiers by template and kit
        const auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":1,\"name\":\"A\",\"team\":2}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":10,\"tmpl\":\"BritishSoldier\"}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[10,1,0,1,0,0,0,1]]}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":11,\"tmpl\":\"GB_Assault\"}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":40,\"tmpl\":\"Sherman\"}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[40,9,0,9,0,0,0,1]]}\n"
            "{\"k\":\"p\",\"t\":0,\"p\":[[1,2,10,10,0,0]]}\n"
            "{\"k\":\"e\",\"t\":1,\"e\":\"pickupKit\",\"pid\":1,\"netId\":11}\n"
            "{\"k\":\"e\",\"t\":2,\"e\":\"enterVehicle\",\"pid\":1,\"netId\":40}\n"
            "{\"k\":\"p\",\"t\":2,\"p\":[[1,2,40,40,0,0]]}\n"
            "{\"k\":\"p\",\"t\":3,\"p\":[[1,2,10,10,0,0]]}");
        check(r.kitAt(1,0.5).empty()&&r.kitAt(1,1.5)=="GB_Assault","the kit from pickupKit");
        const auto keys=r.modelKeys();
        bool vehicle=false,soldierBare=false,soldierKit=false;
        for(const auto& k:keys){vehicle|=k=="vehicle:sherman";soldierBare|=k=="soldier:britishsoldier:";soldierKit|=k=="soldier:britishsoldier:gb_assault";}
        check(vehicle&&soldierBare&&soldierKit,"keys for the tank, the soldier without a kit and with it");
        const auto index=[&](const std::string& key){for(size_t i=0;i<keys.size();++i)if(keys[i]==key)return int(i);return -1;};
        const auto early=markerFor(r.markersAt(0.5),10),armed=markerFor(r.markersAt(1.5),10);
        check(early&&early->model==index("soldier:britishsoldier:"),"no kit yet");
        check(armed&&armed->model==index("soldier:britishsoldier:gb_assault"),"with the kit");
        const auto driving=markerFor(r.markersAt(2.5),40);
        check(driving&&driving->model==index("vehicle:sherman"),"the tank's model");
        const auto empty=markerFor(r.markersAt(3.5),40);
        check(empty&&empty->model==index("vehicle:sherman"),"an empty tank keeps its model");
    }
    { // kit_before_body: the kit is picked up before the new soldier's first sample (as at a spawn)
        const auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":1,\"name\":\"A\",\"team\":2}\n"
            "{\"k\":\"o\",\"t\":0.4,\"id\":11,\"tmpl\":\"GB_Assault\"}\n"
            "{\"k\":\"e\",\"t\":0.5,\"e\":\"pickupKit\",\"pid\":1,\"netId\":11}\n"
            "{\"k\":\"o\",\"t\":1,\"id\":10,\"tmpl\":\"BritishSoldier\"}\n"
            "{\"k\":\"s\",\"t\":1,\"o\":[[10,1,0,1,0,0,0,1]]}\n"
            "{\"k\":\"p\",\"t\":1,\"p\":[[1,2,10,10,0,0]]}");
        const auto& keys=r.modelKeys();
        int armed=-1;for(size_t i=0;i<keys.size();++i)if(keys[i]=="soldier:britishsoldier:gb_assault")armed=int(i);
        check(armed>=0,"the key exists although the kit came first");
        const auto m=markerFor(r.markersAt(1.5),10);
        check(m&&m->model==armed,"the soldier carries it");
    }
    { // shooter_and_velocity (0.22.7): a shot knows its firing object and weapon; objects have a velocity
        const auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":7,\"tmpl\":\"BF109\"}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[7,0,100,0,0,0,0,1]]}\n"
            "{\"k\":\"s\",\"t\":0.1,\"o\":[[7,8,100,0,0,0,0,1]]}\n"
            "{\"k\":\"f\",\"t\":0.1,\"id\":7,\"pid\":2,\"w\":\"BF109BombRack\",\"p\":[8,99,0],\"d\":[1,0,0]}");
        check(r.shots().size()==1&&r.shots()[0].object==7&&r.shots()[0].weapon=="BF109BombRack","the shot's firer and weapon");
        float vx=0,vy=0,vz=0;
        check(r.objectVelocityAt(7,0.1,vx,vy,vz)&&near(vx,80)&&near(vy,0),"80 m/s along x");
        Pose p;check(r.objectPoseAt(7,0.05,p)&&near(p.x,4),"the pose between samples");
    }
    { // moving_parts (0.22.7): jn names a part and places it on its root, j turns it, g gives the engine's revs
        const auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":40,\"tmpl\":\"PanzerIV\",\"maxhp\":100.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[40,100,5,100,0,0,0,1]]}\n"
            "{\"k\":\"jn\",\"t\":0,\"o\":[[40,7,\"PanzerIV_Turret\",0,1.5,-0.2],[40,8,\"PanzerIV_Gun\"]]}\n"
            "{\"k\":\"j\",\"t\":0,\"o\":[[40,7,0,0,0,1]]}\n"
            "{\"k\":\"j\",\"t\":0.1,\"o\":[[40,7,0,0.7071068,0,0.7071068]]}\n"
            "{\"k\":\"g\",\"t\":0,\"o\":[[40,0.5,0.4,1,1,9]]}\n"
            "{\"k\":\"g\",\"t\":1,\"o\":[[40,-1.1,1,1,2,9],[40,0.2,1,1,2,10]]}\n"
            "{\"k\":\"d\",\"t\":2,\"id\":40}\n"
            "{\"k\":\"jn\",\"t\":3,\"o\":[[40,20,\"Sherman_Turret\",0,1,0]]}\n"
            "{\"k\":\"o\",\"t\":3,\"id\":40,\"tmpl\":\"Sherman\",\"maxhp\":100.0}\n"
            "{\"k\":\"s\",\"t\":3,\"o\":[[40,0,0,0,0,0,0,1]]}");
        const auto early=r.partsAt(40,0.05);
        const PartPose* turret=nullptr;const PartPose* gun=nullptr;
        for(const auto& p:early){if(p.id==7)turret=&p;if(p.id==8)gun=&p;}
        check(early.size()==2&&turret&&gun,"two parts on the tank");
        check(turret&&turret->name=="PanzerIV_Turret"&&turret->placed&&near(turret->y,1.5)&&near(turret->z,-0.2),"the turret named and placed");
        check(turret&&turret->valid&&near(turret->qy,0.3826834)&&near(turret->qw,0.9238795),"the turret halfway round between samples");
        check(gun&&!gun->valid&&!gun->placed,"the gun named without a place or rotation");
        const auto later=r.partsAt(40,0.5);
        bool held=false;for(const auto& p:later)if(p.id==7)held=p.valid&&near(p.qy,0.7071068);
        check(held,"the turret holds its last rotation");
        check(near(r.revsAt(40,0.5),0.5)&&near(r.revsAt(40,1.5),-1.1),"revs: the fastest engine, with its sign");
        check(std::isnan(r.revsAt(40,3.5))&&std::isnan(r.revsAt(41,0.5)),"no revs for a new life or an unknown object");
        check(r.partsAt(40,2.5).empty(),"no parts while the object is gone");
        const auto sherman=r.partsAt(40,3.5);
        check(sherman.size()==1&&sherman[0].name=="Sherman_Turret"&&!sherman[0].valid,"a reused id brings its own parts");
        const auto quick=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":5,\"tmpl\":\"Tiger\"}\n{\"k\":\"s\",\"t\":0,\"o\":[[5,0,0,0,0,0,0,1]]}\n"
            "{\"k\":\"jn\",\"t\":0.8,\"o\":[[5,1,\"Tiger_Turret\"]]}\n{\"k\":\"d\",\"t\":1,\"id\":5}\n"
            "{\"k\":\"o\",\"t\":1.5,\"id\":5,\"tmpl\":\"Tiger\"}\n{\"k\":\"s\",\"t\":1.5,\"o\":[[5,9,0,9,0,0,0,1]]}");
        check(quick.partsAt(5,0.9).size()==1&&quick.partsAt(5,1.6).empty(),"a part of the life before a quick respawn stays with it");
        const auto tank=markerFor(r.markersAt(0.5),40);
        bool keyed=false;for(const auto& k:r.modelKeys())keyed|=k=="vehicle:panzeriv";
        check(tank&&!tank->occupied&&!tank->entered&&tank->kind==Kind::Ground&&keyed,"an unentered tank with parts is drawn with its model");
    }
    { // parked_and_single_seat (0.22.7): a server recording (st) with parked vehicles, kits, a lone pilot and gunner
        const auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":30}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":1,\"name\":\"A\",\"team\":1}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":2,\"name\":\"B\",\"team\":2}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":3,\"name\":\"C\",\"team\":1}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":1,\"tmpl\":\"USArmyA2\",\"maxhp\":100.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[1,0,0,0,0,0,0,1]]}\n"
            "{\"k\":\"st\",\"t\":0,\"o\":[[1,3,4,0,0,0,0]]}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":2,\"tmpl\":\"USArmyA2\",\"maxhp\":100.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[2,5,0,5,0,0,0,1]]}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":3,\"tmpl\":\"Wespe\",\"maxhp\":200.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[3,50,0,50,0,0,0,1]]}\n"
            "{\"k\":\"a\",\"t\":0,\"a\":[[3,200.0,-1]]}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":4,\"tmpl\":\"GB_Assault\",\"maxhp\":10.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[4,6,0,6,0,0,0,1]]}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":5,\"tmpl\":\"GrenadeProjectile\",\"maxhp\":1.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[5,7,0,7,0,0,0,1]]}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":6,\"tmpl\":\"Bf109\",\"maxhp\":80.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[6,100,50,100,0,0,0,1]]}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":7,\"tmpl\":\"Flak38\",\"maxhp\":60.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[7,30,0,30,0,0,0,1]]}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":8,\"tmpl\":\"Bridge_Wood\",\"maxhp\":500.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[8,70,0,70,0,0,0,1]]}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":9,\"tmpl\":\"Camera\",\"maxhp\":1.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[9,1,1,1,0,0,0,1]]}\n"
            "{\"k\":\"p\",\"t\":0,\"p\":[[1,1,1,1,0,0],[2,2,6,6,0,0],[3,1,7,7,0,0]]}\n"
            "{\"k\":\"e\",\"t\":1,\"e\":\"pickupKit\",\"pid\":1,\"netId\":4}\n"
            "{\"k\":\"a\",\"t\":2,\"a\":[[3,0.0,1]]}");
        const auto& keys=r.modelKeys();
        const auto index=[&](const std::string& key){for(size_t i=0;i<keys.size();++i)if(keys[i]==key)return int(i);return -1;};
        const auto markers=r.markersAt(0.5);
        const auto soldier=markerFor(markers,1);
        check(soldier&&soldier->kind==Kind::Soldier&&soldier->occupied&&soldier->entered&&soldier->model==index("soldier:usarmya2:"),"the soldier");
        check(!markerFor(markers,2),"a soldier body nobody is in is not drawn");
        const auto parked=markerFor(markers,3);
        check(parked&&!parked->occupied&&!parked->entered&&parked->team==0&&parked->kind==Kind::Ground&&parked->model==index("vehicle:wespe")&&parked->model>=0,
              "a parked vehicle is drawn unoccupied with its model");
        check(!markerFor(markers,4)&&!markerFor(markers,5)&&!markerFor(markers,9),"kits, projectiles and cameras are not vehicles");
        const auto plane=markerFor(markers,6);
        check(plane&&plane->kind==Kind::Air&&plane->occupied&&plane->pid==2&&plane->entered&&plane->model==index("vehicle:bf109")&&plane->model>=0,
              "a lone pilot without enterVehicle flies a plane");
        const auto gun=markerFor(markers,7);
        check(gun&&gun->kind==Kind::Ground&&gun->occupied&&gun->pid==3&&gun->model==index("vehicle:flak38")&&gun->model>=0,
              "a lone gunner mans a gun, not a soldier: a server recording gives soldiers st");
        const auto bridge=markerFor(markers,8);
        check(bridge&&!bridge->entered,"a bridge with hit points is an unentered marker (no model: the table leaves it off)");
        check(index("vehicle:usarmya2")<0&&index("vehicle:gb_assault")<0&&index("vehicle:grenadeprojectile")<0&&index("soldier:flak38:")<0,
              "no vehicle keys for soldiers, kits or projectiles; no soldier key for the gun");
        int big=0;for(const auto& e:r.effectsBetween(0,3))if(e.kind==EffectKind::BigExplosion&&near(e.x,50))++big;
        check(big==1,"a parked vehicle destroyed blows up");
    }
    { // driven_and_back (0.22.7): a client recording (no st): a player leaves his body for a gun and comes back
        const auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":1,\"name\":\"A\",\"team\":1}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":10,\"tmpl\":\"USArmyA2\",\"maxhp\":100.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[10,0,0,0,0,0,0,1]]}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":11,\"tmpl\":\"M2_Static\",\"maxhp\":50.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[11,1,0,1,0,0,0,1]]}\n"
            "{\"k\":\"p\",\"t\":0,\"p\":[[1,1,10,10,0,0]]}\n"
            "{\"k\":\"p\",\"t\":1,\"p\":[[1,1,11,11,0,0]]}\n"
            "{\"k\":\"p\",\"t\":2,\"p\":[[1,1,10,10,0,0]]}");
        const auto& keys=r.modelKeys();
        bool gunKey=false,bodyKey=false,wrong=false;
        for(const auto& k:keys){gunKey|=k=="vehicle:m2_static";bodyKey|=k=="soldier:usarmya2:";wrong|=k=="soldier:m2_static:"||k=="vehicle:usarmya2";}
        check(gunKey&&bodyKey&&!wrong,"the gun is a vehicle, the body a soldier");
        const auto manned=markerFor(r.markersAt(1.5),11);
        check(manned&&manned->kind==Kind::Ground&&manned->occupied,"the gun manned");
        const auto after=r.markersAt(2.5);
        const auto body=markerFor(after,10),gun=markerFor(after,11);
        check(body&&body->kind==Kind::Soldier&&gun&&!gun->occupied&&gun->entered,"back on foot; the gun stays, entered");
    }
    { // seat_of_root (0.22.7): a seat object is drawn as part of its root's model, not again on its own
        const auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":1,\"name\":\"A\",\"team\":1}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":50,\"tmpl\":\"Bismarck\",\"maxhp\":1000.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[50,0,0,0,0,0,0,1]]}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":51,\"tmpl\":\"Bismarck_AAGun\",\"maxhp\":100.0}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[51,0,10,5,0,0,0,1]]}\n"
            "{\"k\":\"p\",\"t\":0,\"p\":[[1,1,51,50,2,0]]}\n"
            "{\"k\":\"e\",\"t\":1,\"e\":\"destroyPlayer\",\"pid\":1}");
        const auto crewed=r.markersAt(0.5);
        check(crewed.size()==1&&crewed[0].object==50&&crewed[0].occupied&&crewed[0].kind==Kind::Sea,"the gunner is drawn on the ship");
        const auto empty=r.markersAt(1.5);
        check(empty.size()==1&&empty[0].object==50&&!empty[0].occupied&&empty[0].entered,"the empty ship alone, its seat not again");
    }
    { // flags_change_team
        const auto before=rec.flagsAt(1.0),after=rec.flagsAt(5.6);
        check(before.size()==2&&after.size()==2,"two flags");
        bool ok=false;for(const auto& f:before)if(f.id==901)ok=f.team==-1&&near(f.x,300)&&near(f.z,400)&&f.name=="Village";check(ok,"flag before capture");
        ok=false;for(const auto& f:after)if(f.id==901)ok=f.team==2;check(ok,"flag after capture");
        check(rec.flagsAt(0.1).empty(),"no flags before they are known");
    }
    { // tickets_at
        check(rec.ticketsAt(0.5)==std::make_pair(-1,-1),"no tickets yet");
        check(rec.ticketsAt(1.0)==std::make_pair(150,140),"first tickets");
        check(rec.ticketsAt(6.0)==std::make_pair(120,139),"later tickets");
    }
    { // shots_between
        const auto shots=rec.shotsBetween(1.0,1.3);
        check(shots.size()==1&&shots[0].pid==1&&near(shots[0].x,10)&&near(shots[0].dx,1)&&near(shots[0].t,1.2),"one shot");
        check(rec.shotsBetween(1.3,9).empty(),"no later shots");
    }
    { // spectator_camera (0.22.9): a player's MultiPlayerFreeCamera shows only while they are in it, as a camera
        const char* lines=
            "{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":512,\"tmpl\":\"MultiPlayerFreeCamera\"}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":255,\"name\":\"Gruber\",\"team\":1,\"vehNetId\":512,\"camNetId\":512}\n"
            "{\"k\":\"p\",\"t\":0,\"p\":[[255,1,512,512,0,0]]}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[512,0,1,0,0,0,0,1]]}\n"
            "{\"k\":\"s\",\"t\":1,\"o\":[[512,100,40,100,0,0,0,1]]}\n"
            "{\"k\":\"o\",\"t\":2,\"id\":511,\"tmpl\":\"GermanSoldier\"}\n"
            "{\"k\":\"p\",\"t\":2,\"p\":[[255,1,511,511,0,0]]}\n"
            "{\"k\":\"s\",\"t\":2,\"o\":[[511,100,30,100,0,0,0,1],[512,100,40,100,0,0,0,1]]}\n"
            "{\"k\":\"s\",\"t\":3,\"o\":[[511,101,30,100,0,0,0,1],[512,100,40,100,0,0,0,1]]}\n"
            "{\"k\":\"p\",\"t\":4,\"p\":[[255,1,512,512,0,0]]}\n"
            "{\"k\":\"s\",\"t\":4,\"o\":[[512,101,45,100,0,0,0,1]]}\n"
            "{\"k\":\"s\",\"t\":5,\"o\":[[512,101,46,100,0,0,0,1]]}\n";
        const auto r=Recording::parse(lines);
        check(!markerFor(r.markersAt(0.05),512),"a camera not yet placed (the map's corner) is not drawn");
        const auto watching=markerFor(r.markersAt(1.0),512);
        check(watching&&watching->camera&&watching->occupied&&watching->pid==255&&watching->team==1&&watching->model<0,
              "while the player looks through it: a camera in their team's colour, never a model");
        check(watching&&watching->kind!=Kind::Soldier,"a camera is not a soldier");
        const auto alive=r.markersAt(3.0);
        check(!markerFor(alive,512),"once the player spawns their camera is gone (it used to stay in the air as a grey box)");
        const auto body=markerFor(alive,511);check(body&&!body->camera&&body->pid==255,"and the player is their body");
        const auto dead=markerFor(r.markersAt(4.5),512);check(dead&&dead->camera&&dead->pid==255,"after a death the camera shows again");
        bool vehicleKey=false;for(const auto& key:r.modelKeys())vehicleKey|=key.find("camera")!=std::string::npos;
        check(!vehicleKey,"no model is looked for for a camera");
        // By the createPlayer's camNetId too, whatever the mod calls its camera.
        const auto named=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"o\",\"t\":0,\"id\":20,\"tmpl\":\"SpecView\"}\n"
            "{\"k\":\"e\",\"t\":0,\"e\":\"createPlayer\",\"pid\":3,\"name\":\"A\",\"team\":2,\"vehNetId\":20,\"camNetId\":20}\n"
            "{\"k\":\"p\",\"t\":0,\"p\":[[3,2,20,20,0,0]]}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[20,300,50,300,0,0,0,1]]}\n");
        const auto spec=markerFor(named.markersAt(0.5),20);check(spec&&spec->camera,"a camera known by camNetId");
        check(!detail::cameraName("yamatomediumturretwithcamera")&&detail::cameraName("multiplayerfreecamera"),
              "a gun \"WithCamera\" is not a player's camera");
    }
    { // flags_restarted (0.22.9 review): a point sent again by a restarted round is one flag, the latest
        const auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n"
            "{\"k\":\"cp\",\"t\":0,\"id\":7,\"name\":\"Mill\",\"team\":1,\"pos\":[100,10,200]}\n"
            "{\"k\":\"cp\",\"t\":50,\"id\":7,\"team\":2}\n"
            "{\"k\":\"cp\",\"t\":100,\"id\":7,\"name\":\"Mill\",\"team\":1,\"pos\":[100,10,200]}\n");
        const auto before=r.flagsAt(60);check(before.size()==1&&before[0].team==2,"before the restart: one flag, taken by team 2");
        const auto after=r.flagsAt(120);check(after.size()==1&&after[0].team==1,"after it: still one flag, back with team 1");
    }
    { // bad_lines_skipped
        check(rec.skippedLines()==2,"garbage and truncated lines are skipped");
        check(Recording::parse("").markersAt(0).empty(),"empty input");
        check(Recording::parse("{\"k\":\"s\",\"t\":1,\"o\":[[5,1,2]]}\n{\"k\":\"s\",\"t\":1,\"o\":[[5,1,2,3,0,0,0,1e999]]}").skippedLines()==0,"short or non-finite samples are dropped without failing");
    }
    { // kind_for_template
        check(kindForTemplate("Spitfire",false)==Kind::Air,"plane");check(kindForTemplate("Bf109",false)==Kind::Air,"bf109");
        check(kindForTemplate("Carrier",false)==Kind::Sea,"carrier");check(kindForTemplate("LCVP",false)==Kind::Sea,"lcvp");
        check(kindForTemplate("Sherman",false)==Kind::Ground,"tank");check(kindForTemplate("Valentine",false)==Kind::Ground,"valentine is a tank");
        check(kindForTemplate("USArmyA2",true)==Kind::Soldier,"on-foot object");check(kindForTemplate("GermanSoldier",false)==Kind::Soldier,"soldier name");
    }
    { // rotation slerp stays normalized
        const auto r=Recording::parse("{\"k\":\"h\",\"v\":5,\"hz\":10}\n{\"k\":\"o\",\"t\":0,\"id\":1,\"tmpl\":\"Sherman\"}\n"
            "{\"k\":\"s\",\"t\":0,\"o\":[[1,0,0,0,0,0,0,1]]}\n{\"k\":\"s\",\"t\":0.1,\"o\":[[1,0,0,0,0,1,0,0]]}\n{\"k\":\"p\",\"t\":0,\"p\":[[3,1,1,1,0,0]]}");
        const auto m=markerFor(r.markersAt(0.05),1);
        check(m&&near(m->pose.qy,std::sqrt(0.5))&&near(m->pose.qw,std::sqrt(0.5)),"slerp halfway");
    }
    if(failures){std::printf("replay_reader: %d failed\n",failures);return 1;}
    std::printf("replay_reader: all passed\n");return 0;
}
