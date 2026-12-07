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
