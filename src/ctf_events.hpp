// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
// Online Capture the Flag messages, from BF1942.exe 1.61 (Windows; the Mac
// addresses the rest of the project cites are not known for these).
namespace bf {
namespace net {
// GameEvent 0x1e: a flag was taken (true) or dropped (false) by a player.
struct ServerFlagEvent { bool taken{}; uint8_t playerId{}; };
// Read 0x4a4770: one bool, then the 8-bit player id.
template<class Reader> ServerFlagEvent readServerFlagEvent(Reader& bits){
    ServerFlagEvent event;event.taken=bits.readBool();event.playerId=uint8_t(bits.readUnsigned(8));return event;
}
}
enum class CtfAnnouncement { Stole, Captured, Returned, Dropped };
// The CTF.ssc patch the original plays (switch at 0x6e4393). Callers pass the
// team of the player the message names: team 1 gets the first patch of each
// pair, except a drop, where 0x493f62 passes 7 for team 1 and 6 otherwise.
inline int ctfSoundPatch(CtfAnnouncement what,int playerTeam){
    const bool first=playerTeam==1;
    switch(what){
    case CtfAnnouncement::Stole:return first?0:1;
    case CtfAnnouncement::Captured:return first?2:3;
    case CtfAnnouncement::Returned:return first?4:5;
    case CtfAnnouncement::Dropped:return first?7:6;
    }
    return 0;
}
inline const char* ctfLexiconKey(CtfAnnouncement what){
    switch(what){
    case CtfAnnouncement::Stole:return "STOLE_THE_FLAG";
    case CtfAnnouncement::Captured:return "CAPTURED_THE_FLAG";
    case CtfAnnouncement::Returned:return "RETURNED_THE_FLAG";
    case CtfAnnouncement::Dropped:return "DROPPED_THE_FLAG";
    }
    return "";
}
// Event 0x1e handler 0x493ef7.
inline CtfAnnouncement ctfFlagAnnouncement(bool taken){return taken?CtfAnnouncement::Stole:CtfAnnouncement::Dropped;}
// Score messages 0x4ad8b2: reason 0 announces a capture and 2 a return. Only a
// CTF game (mode 1) announces them; other modes keep their score messages as before.
inline std::optional<CtfAnnouncement> ctfScoreAnnouncement(int reason,int gameMode){
    if(gameMode!=1)return {};
    if(reason==0)return CtfAnnouncement::Captured;
    if(reason==2)return CtfAnnouncement::Returned;
    return {};
}
}
