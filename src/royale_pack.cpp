// SPDX-License-Identifier: GPL-3.0-or-later
#include "royale_pack.hpp"
namespace bf {
std::string royaleArmTitle(const std::string& name){
    static const std::map<std::string,const char*> known={
        {"bar1918","BAR"},{"no4","Lee-Enfield"},{"no4sniper","Lee-Enfield scoped"},{"no4bayonet","Lee-Enfield bayonet"},{"k98","K98"},{"k98sniper","K98 scoped"},
        {"k98bayonet","K98 bayonet"},{"k98riflegrenade","K98 rifle grenade"},{"no4riflegrenade","Lee-Enfield rifle grenade"},{"sg44","StG 44"},{"mp40","MP 40"},{"mp18","MP 18"},
        {"walterp38","Walther P38"},{"colt","Colt .45"},{"panzershreck","Panzerschreck"},{"dp","DP machine gun"},{"brenlmg","Bren"},{"stengun","Sten"},{"stengunsilenced","Sten silenced"},
        {"grenadeallies","Grenades"},{"grenadeaxis","Grenades"},{"exppack","Explosives"},{"landmine","Land mines"},{"gewehr42","FG 42"},{"gewehr43_zf4","Gewehr 43 scoped"},
        {"type5","Type 5"},{"type99","Type 99"},{"m1garand","M1 Garand"},{"piat","PIAT"},{"carcano","Carcano"},{"modelloautomatico42","MAB 38"},
        {"ak47","AK-47"},{"sks56","SKS"},{"svd","SVD"},{"rpk","RPK"},{"rpd","RPD"},{"rpg7v","RPG-7"},{"rpg2","RPG-2"},{"tt33","TT-33"},{"m19","Colt .45"},{"m1911","Colt .45"},
        {"car15","CAR-15"},{"m16","M16"},{"m16s","M16 scoped"},{"m21","M21"},{"m14","M14"},{"m60","M60"},{"m79","M79"},{"m72","LAW"},{"law","LAW"},{"mac10","MAC-10"},{"mosinnagant","Mosin-Nagant"},
        {"sgrenade","Smoke grenades"},{"xm148","XM148"},{"ppsh","PPSh"},{"akms","AKMS"},{"m40","M40"},{"m91","Mosin-Nagant scoped"},{"mat49","MAT-49"},{"dpm","DPM"},{"mberg500","Mossberg 500"},
        {"44magnum",".44 Magnum"},{"c4","C4"},{"claymore","Claymores"},{"avmine","Vehicle mines"},{"bouncingbetty","Bouncing Betties"},{"caltrops","Caltrops"},{"pungistick","Punji sticks"},
        {"uslandmine","Land mines"},{"timebomb","Time bombs"},{"shotgun","Shotgun"},{"johnsonlmg","Johnson LMG"},{"breda","Breda 30"}};
    std::string key=name;for(char& c:key)if(c>='A'&&c<='Z')c=char(c+32);
    if(const auto i=known.find(key);i!=known.end())return i->second;
    // The same thing in another of a kit's places, in the imported kits: bfv_grenadeaxis_5.
    if(key.rfind("bfv_",0)==0){
        auto inner=key.substr(4);if(inner.size()>2&&inner[inner.size()-2]=='_'&&inner.back()>='0'&&inner.back()<='9')inner.resize(inner.size()-2);
        if(const auto i=known.find(inner);i!=known.end())return i->second;
    }
    std::string out=name;for(char& c:out)if(c=='_')c=' ';
    if(!out.empty()&&out[0]>='a'&&out[0]<='z')out[0]=char(out[0]-32);
    return out;
}
}
