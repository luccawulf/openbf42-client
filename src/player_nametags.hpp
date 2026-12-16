// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "binary.hpp"
#include <string_view>
#include <simd/simd.h>
#include <array>
#include <map>
namespace bf {
struct ObjectNode;
struct PlayerNameTagSubject {
    int id,team;
    ObjectNode* controlled;
    simd::float3 offset;
    std::string name;
    bool carryingFlag=false;
    int conditionPercent=-1;
};
// BFPlayer+194/+198. These belong to the player, and survive soldier respawn.
struct PlayerNameTagState {
    float hold=0,exposure=0;
    double medic=-1,engineer=-1;
    bool requesting(int kit)const{return kit==3?medic>=0:kit==4&&engineer>=0;}
};
int originalTagCondition(int observerKit,bool friendly,bool soldier,float hp,float maximum,float critical=0);
class PlayerNameTags {
    float elapsed_=0;
    bool drawn_=true;
public:
    std::map<int,PlayerNameTagState> players;
    // Nametags::Update coalesces updates until a draw has completed. The
    // returned interval is the exposure increment for each actually aimed-at
    // player (including the occupied positions of an aimed-at vehicle).
    float update(float dt,int localPlayer);
    void expose(int player,float seconds);
    void request(int player,unsigned message,int observerKit,bool friendly);
    void drew(){drawn_=true;}
};
// Normal Setup preferences are75/300, capped by Game's server limits.
struct NameTagRanges {float normal=50,aim=300;};
NameTagRanges originalNameTagRanges(float normalLimit,float aimLimit,
    float preferredNormal=75,float preferredAim=300);
NameTagRanges originalNameTagSettings(const std::string& serverSettings);
int originalNameTagAlpha(PlayerNameTagState&,float distance,bool friendly,NameTagRanges,bool forceVisible=false);
uint32_t originalNameTagTeamColor(unsigned team);

// NewRendFont is the original narrow-byte world font, distinct from DifFont.
// Preserve atlas declarations and absent-glyph behavior; this is not a system
// font or a replacement for the retail glyphs.
struct RenderFontGlyph {float u=0,v=0,width=0;};
struct RenderFontQuad {float x,y,width,height;std::array<float,4> uv;};
struct RenderFont {
    std::string texture;
    int atlasWidth=0,atlasHeight=0,between=0,space=0,height=0;
    bool alphaTest=false,alphaBlend=false;
    std::array<RenderFontGlyph,256> glyphs{};
    static RenderFont parse(const std::string&);
    int width(std::string_view)const;
    std::vector<RenderFontQuad> layout(std::string_view,float x,float y)const;
};
}
