// SPDX-License-Identifier: GPL-3.0-or-later
#include "ingame_chat.hpp"
#include "ai_startup.hpp"
#include "front_profiles.hpp"
#include "game_mods.hpp"
#include "meme_records.hpp"
#include "jeep_live.hpp"
#include <fstream>
#include <sstream>
namespace bf {
bool originalChatVisibleTo(const ChatMessage& m,int recipientTeam){
    return m.channel==ChatChannel::All||m.sender.team==recipientTeam;
}
std::string originalChatText(const ChatMessage& m,const MenuLexicon& lexicon){
    auto result=m.sender.name;
    if(m.channel==ChatChannel::Team)result+=" ["+menuUTF8(lexicon.at(m.sender.team==1?"TEAM_CHAT_AXIS":"TEAM_CHAT_ALLIES"))+"]: ";
    else result+=": ";
    return result+menuByteStringUTF8(m.text);
}
ChatControls ChatControls::load(const GameModActivation& mod,const std::string& profile){
    ChatControls result;
    auto read=[&](const std::string& path)->std::optional<std::string>{
        // Profiles saved by the Windows game end with "run User.con", an optional file.
        const auto file=mod.resolveFile(path);if(file.empty()&&canonical(path)=="user.con")return std::string();
        if(file.empty())return {};
        std::ifstream input(file);if(!input)return {};return std::string(std::istreambuf_iterator<char>(input),{});
    };
    const std::array<std::pair<ChatControlContext,std::string>,4> contexts={{{ChatControlContext::Game,"Common"},
        {ChatControlContext::Infantry,"Infantry"},{ChatControlContext::LandSea,"Land"},{ChatControlContext::Air,"Air"}}};
    for(const auto& entry:contexts){
        const auto context=entry.first;const auto& file=entry.second;
        AiStartupConsole console(read,[&](const AiStartupCommand& command)->AiStartupCommandResult{
            const auto& a=command.args;
            if(a.empty())return {AiStartupCommandStatus::Rejected,"Missing original control mapping"};
            const auto action=canonical(a[0]);const std::string prefix=context==ChatControlContext::Game?"c_gisay":"c_pisay";
            if(action!=prefix+"all"&&action!=prefix+"team")return {AiStartupCommandStatus::Applied,{}};
            if(a.size()<4||a.size()>5||canonical(a[1])!="idfkeyboard"||canonical(a[2]).rfind("idkey_",0)!=0||canonical(a[3])!="c_cmnonrepetive")
                return {AiStartupCommandStatus::Rejected,"Chat requires its original keyboard/non-repetitive trigger mapping"};
            unsigned slot=0;if(a.size()==5){std::istringstream in(a[4]);std::string extra;if(!(in>>slot)||(in>>extra)||slot>255)return {AiStartupCommandStatus::Rejected,"Invalid chat mapping slot"};}
            result.keys_[{context,action==prefix+"all"?ChatChannel::All:ChatChannel::Team}][slot]=canonical(a[2]);
            return {AiStartupCommandStatus::Applied,{}};
        });
        console.projectCommand=[](const std::string& n){return n=="controlmap.addkeytotriggermapping";};
        // This projection retains the registration's symbolic enum identity;
        // it does not manufacture numeric PlayerInput/ControlMap enum values.
        console.constant=[](const std::string& word)->std::optional<std::string>{
            auto n=canonical(word);if(n.rfind("c_pi",0)==0||n.rfind("c_gi",0)==0||n.rfind("c_cm",0)==0)return word;return {};
        };
        const auto baseline="Settings/Profiles/Default/Controls/"+file+".con";
        demand(console.run({read(baseline)?baseline:"Settings/Default/Controls/"+file+".con",{}}),"Missing original default chat controls");
        if(profile!="Default"&&FrontProfiles::validName(profile)){
            const auto selected="Settings/Profiles/"+FrontProfiles::folderName(profile)+"/Controls/"+file+".con";
            if(read(selected))console.run({selected,{}});
        }
        if(!console.diagnostics.empty()){const auto& d=console.diagnostics.front();throw std::runtime_error(d.source.file+":"+std::to_string(d.source.line)+": "+d.message);}
    }
    return result;
}
std::optional<ChatChannel> ChatControls::pressed(const std::string& key,ChatControlContext context)const{
    for(auto channel:{ChatChannel::All,ChatChannel::Team})if(auto found=keys_.find({context,channel});found!=keys_.end())
        for(const auto& [slot,identifier]:found->second)if(identifier==canonical(key))return channel;
    return {};
}
void originalChatInput(AiPlayerInput& input,float throttle){
    demand(std::isfinite(throttle),"Invalid captured chat throttle");
    const std::array<float,4> rotation={input.get(4),input.get(5),input.get(6),input.get(7)};
    input.values.fill(0);
    if(input.admits(3))input.values[3]=throttle;
    for(unsigned n=0;n<4;++n)if(input.admits(n+4))input.values[n+4]=rotation[n];
}
void originalChatLiveInput(JeepLiveInput& input,float throttle){
    // Adapt only represented original channels; cameras6/7 have no native
    // input slots in this carrier. Simulation/recoil are not menu clocks.
    const float x=input.soldier.mouseX,y=input.soldier.mouseY;
    const float landX=input.landSea.lookX,landY=input.landSea.lookY;
    input={};input.soldier.forward=throttle;input.soldier.mouseX=x;input.soldier.mouseY=y;
    input.aircraft.throttle=throttle;input.landSea.throttle=throttle;input.landSea.lookX=landX;input.landSea.lookY=landY;
}
IngameChat IngameChat::load(const Bytes& bytes){
    IngameChat out;MemeRecords m(bytes);unsigned found=0;
    for(size_t p=m.payload;p+8<=bytes.size();++p){Reader scan{bytes,p};const auto size=scan.u32();const auto name=scan.u16(),type=scan.u16();
        if(size<8||size>bytes.size()-p||name>=m.names.size()||type>=m.names.size()||m.names[type]!="dice::meme::BfEditNode"||!m.shaped(p))continue;
        const auto node=m.record(p);size_t q=m.afterNext(node);(void)m.shortString(q);const auto data=m.record(q);
        if(m.binding(data)!="Chat/ChatBox")continue;
        Reader tail{bytes,q+data.size,p+size};const int maximum=int32_t(tail.u32());const auto action=m.record(tail.p);
        const auto fn=m.record(action.at+8);const auto binding=m.binding(fn);ChatChannel channel;
        if(binding=="Chat/SayAll")channel=ChatChannel::All;else if(binding=="Chat/SayTeam")channel=ChatChannel::Team;else throw std::runtime_error("Unknown original chat edit action");
        const unsigned bit=1u<<unsigned(channel);demand(!(found&bit),"Duplicate original chat edit");found|=bit;
        out.limits_[size_t(channel)]=maximum;
    }
    demand(found==3,"Original global/team chat edits missing");
    out.profiles_[0]=SpawnMenuProfile::chatFromMenu(bytes,true);out.profiles_[1]=SpawnMenuProfile::chatFromMenu(bytes,false);return out;
}
void IngameChat::begin(ChatChannel channel,float throttle){
    demand(std::isfinite(throttle),"Invalid chat opening throttle");if(active())return;
    channel_=channel;throttle_=throttle;
}
void IngameChat::cancel(){channel_.reset();text_.clear();for(auto& e:editors_){e.cursor=0;e.first=0;}throttle_=0;}
void IngameChat::insert(const std::u32string& text){
    if(!active())return;auto& editor=editors_[size_t(*channel_)];const auto limit=limits_[size_t(*channel_)];
    editor.cursor=std::min(editor.cursor,text_.size());
    for(auto c:text){if(c<32||c>255||c==127)continue;
        if(limit>0&&text_.size()>=size_t(limit))break;
        text_.insert(editor.cursor++,1,char(c));
    }
}
void IngameChat::key(ChatEditKey key){
    if(!active())return;auto& e=editors_[size_t(*channel_)];e.cursor=std::min(e.cursor,text_.size());
    switch(key){
    case ChatEditKey::Left:if(e.cursor)--e.cursor;break;
    case ChatEditKey::Right:if(e.cursor<text_.size())++e.cursor;break;
    case ChatEditKey::Backspace:if(e.cursor)text_.erase(--e.cursor,1);break;
    case ChatEditKey::Delete:if(e.cursor<text_.size())text_.erase(e.cursor,1);break;
    }
}
bool IngameChat::submit(const ChatSender& sender,const ChatMessageSink& sink){
    if(!active())return false;
    const bool send=!text_.empty()&&(*channel_==ChatChannel::All||sender.playerId!=-1);
    if(send){demand(bool(sink),"Chat message has no local server/transport consumer");sink(ChatMessage{*channel_,sender,text_});}
    cancel();return send;
}
void IngameChat::advance(float seconds){
    demand(std::isfinite(seconds)&&seconds>=0,"Invalid chat menu interval");if(active())editors_[size_t(*channel_)].update(seconds);
}
SpawnMenuFrame IngameChat::paint(SpawnMenuView view,const std::map<std::string,MenuFont>& fonts){
    if(!active())return {};const auto index=size_t(*channel_);const auto& profile=profiles_[index];
    auto numbers=profile.numericDefaults();for(const auto& [key,value]:view.numbers)numbers[key]=value;view.numbers=std::move(numbers);
    view.numbers["Chat/ChatBoxSayAll"]=*channel_==ChatChannel::All;view.numbers["Chat/ChatBoxSayTeam"]=*channel_==ChatChannel::Team;
    view.strings["Chat/ChatBox"]=menuByteStringUTF8(text_);
    auto frame=profile.paint(view);
    for(auto& d:frame.draws)if(d.style=="BfEdit"){
        auto text=menuUTF32(d.text);auto& editor=editors_[index];const auto& font=fonts.at(d.font);editor.scroll(font,text,d.rectangle[2]);
        d.style="Style";d.clip=d.rectangle;
        const auto box=editor.caret(font,text,{d.rectangle[0],d.rectangle[1],d.rectangle[2],d.rectangle[3]});
        // BfMenu::registerMenuData42d0fc..42d110 sets notPaint(true) on
        // both chat edits. Their following authored BfTextNode paints the
        // same bound string; the editor itself contributes only its caret.
        d.text.clear();
        if(editor.blink>=0){SpawnMenuDraw caret;caret.rectangle={box.x,box.y,box.width,box.height};caret.rgba=d.rgba;caret.clip=d.rectangle;frame.draws.push_back(std::move(caret));}
        break;
    }
    return frame;
}
}
