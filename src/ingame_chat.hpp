// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_player_input.hpp"
#include "menu_edit.hpp"
#include "spawn_menu.hpp"
#include <functional>
namespace bf {
class GameModActivation;
// ChatMessage+0: the original message kind is Team=0, All=1. The server's
// send method takes a separate team-only boolean; do not confuse the two.
enum class ChatChannel {Team=0,All=1};
enum class ChatControlContext {Game,Infantry,LandSea,Air};
// Names are already in the UI's UTF8 representation (local profiles use
// UTF8; a future retail-byte transport converts once at its receive boundary).
struct ChatSender {int playerId=-1,team=0;std::string name;};
struct ChatMessage {ChatChannel channel=ChatChannel::All;ChatSender sender;std::string text;};
using ChatMessageSink=std::function<void(const ChatMessage&)>;
bool originalChatVisibleTo(const ChatMessage&,int recipientTeam);
std::string originalChatText(const ChatMessage&,const MenuLexicon&);
// Narrow keyboard projection of the selected profile's original control maps.
// Key identifiers remain symbolic until the native event adapter resolves them.
class ChatControls {
    std::map<std::pair<ChatControlContext,ChatChannel>,std::map<unsigned,std::string>> keys_;
public:
    static ChatControls load(const GameModActivation&,const std::string& profile);
    std::optional<ChatChannel> pressed(const std::string& originalKey,ChatControlContext)const;
};
// Setup::clearAllInputExceptMotion preserves the mask, current channels4..7,
// and channel3 captured when chat opened. All other55 values are cleared.
void originalChatInput(AiPlayerInput&,float openingThrottle);
struct JeepLiveInput;
void originalChatLiveInput(JeepLiveInput&,float openingThrottle);
enum class ChatEditKey {Left,Right,Backspace,Delete};
class IngameChat {
    std::array<SpawnMenuProfile,2> profiles_;
    std::array<MenuEditState,2> editors_;
    std::array<int,2> limits_{};
    std::optional<ChatChannel> channel_;
    std::string text_; // Original narrow string; UTF8 conversion is paint-only.
    float throttle_=0;
public:
    static IngameChat load(const Bytes& originalMenu);
    bool active()const{return channel_.has_value();}
    std::optional<ChatChannel> channel()const{return channel_;}
    float openingThrottle()const{return throttle_;}
    const std::string& text()const{return text_;}
    size_t cursor()const{return active()?editors_[size_t(*channel_)].cursor:0;}
    void begin(ChatChannel,float sampledThrottle);
    void cancel();
    void insert(const std::u32string&); // Original onUnicodePress admits one byte (<=255).
    void key(ChatEditKey);
    bool submit(const ChatSender&,const ChatMessageSink&);
    void advance(float seconds);
    SpawnMenuFrame paint(SpawnMenuView,const std::map<std::string,MenuFont>&);
    const std::array<SpawnMenuProfile,2>& profiles()const{return profiles_;}
    int maximumCharacters(ChatChannel c)const{return limits_.at(size_t(c));}
};
}
