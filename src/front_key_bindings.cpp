// SPDX-License-Identifier: GPL-3.0-or-later
#include "front_key_bindings.hpp"
#include "front_controls.hpp"
#include "ai_startup.hpp"
#include "front_profiles.hpp"
#include "game_mods.hpp"
#include "vehicle_turret.hpp"
#include <charconv>
#include <fstream>
#include <set>
namespace bf {
namespace {
FrontKeySlot normalized(FrontKeySlot slot){
    slot.action=canonical(slot.action);return slot;
}
std::string pairedAction(std::string action){
    if(action.compare(0,4,"c_gi")==0)action[2]='p';
    else if(action.compare(0,4,"c_pi")==0)action[2]='g';
    return action;
}
}
FrontKeyBindings FrontKeyBindings::load(const GameModActivation& mod,const std::string& profile){
    FrontKeyBindings out;
    auto read=[&](const std::string& path)->std::optional<std::string>{
        // Profiles saved by the Windows game end with "run User.con", an optional file.
        const auto file=mod.resolveFile(path);if(file.empty()&&canonical(path)=="user.con")return std::string();
        if(file.empty())return {};
        std::ifstream in(file);if(!in)return {};return std::string(std::istreambuf_iterator<char>(in),{});
    };
    const std::set<std::string> commands={"controlmap.addkeytotriggermapping","controlmap.addbuttontotriggermapping",
        "controlmap.addkeystoaxismapping","controlmap.addaxistoaxismapping","controlmap.addaxistotriggermapping"};
    for(const std::string context:{"Common","Infantry","LandSea","Air"}){
        const auto file=(context=="LandSea"?"Land":context)+".con";
        AiStartupConsole console(read,[&](const AiStartupCommand& command)->AiStartupCommandResult{
            const auto& a=command.args;
            if(a.size()<4||a.size()>5)return {AiStartupCommandStatus::Rejected,"Invalid control mapping arguments"};
            unsigned slot=0;
            if(a.size()==5){
                auto end=a.back().data()+a.back().size();
                auto parsed=std::from_chars(a.back().data(),end,slot);
                if(parsed.ec!=std::errc{}||parsed.ptr!=end)return {AiStartupCommandStatus::Rejected,"Invalid control mapping slot"};
            }
            auto put=[&](const std::string& action,int dir,const std::string& token){
                out.authored_[normalized({context,action,dir,slot})]=token;
            };
            const auto key=canonical(command.name);
            const bool wheel=key=="controlmap.addaxistotriggermapping";
            const auto& device=a[wheel?2:1];
            auto inputToken=[&](const std::string& input){
                const auto prefix=canonical(device);
                return prefix=="idfkeyboard"||prefix=="idfmouse"?input:device+"/"+input;
            };
            if(key=="controlmap.addkeystoaxismapping"){put(a[0],1,inputToken(a[2]));put(a[0],-1,inputToken(a[3]));}
            else if(key=="controlmap.addaxistotriggermapping"){
                put(a[0],0,inputToken(a[3])+"+");put(a[1],0,inputToken(a[3])+"-");
                for(auto i:{0,1})out.pulse_[normalized({context,a[i],0,slot})]=true;
            }
            else if(key=="controlmap.addaxistoaxismapping"){
                const bool reversed=a[3]=="1";put(a[0],1,inputToken(a[2])+(reversed?"-":"+"));put(a[0],-1,inputToken(a[2])+(reversed?"+":"-"));
            }else {
                put(a[0],0,inputToken(a[2]));
                out.pulse_[normalized({context,a[0],0,slot})]=canonical(a[3])=="c_cmnonrepetive";
            }
            return {AiStartupCommandStatus::Applied,{}};
        });
        console.projectCommand=[&](const std::string& n){return commands.count(n)!=0;};
        console.constant=[](const std::string& word)->std::optional<std::string>{
            const auto n=canonical(word);if(n.rfind("c_pi",0)==0||n.rfind("c_gi",0)==0||n.rfind("c_cm",0)==0)return word;return {};
        };
        const auto base="Settings/Profiles/Default/Controls/"+file;
        console.run({read(base)?base:"Settings/Default/Controls/"+file,{}});
        for(const auto& item:out.authored_)if(item.first.context==context)out.defaults_.insert(item);
        if(profile!="Default"&&profile.find_first_of("/\\")==std::string::npos&&profile!=".."&&profile!="."&&!profile.empty()){
            const auto user="Settings/Profiles/"+FrontProfiles::folderName(profile)+"/Controls/"+file;
            if(read(user))console.run({user,{}});
        }
        if(!console.diagnostics.empty()){
            auto& d=console.diagnostics.front();throw std::runtime_error(d.source.file+":"+std::to_string(d.source.line)+": "+d.message);
        }
    }
    return out;
}
void FrontKeyBindings::reset(){
    overrides_.clear();reverse_.clear();
    for(const auto& [slot,value]:authored_){
        auto i=defaults_.find(slot);
        if(i==defaults_.end())overrides_[slot].clear();
        else if(value!=i->second)overrides_[slot]=i->second;
    }
}
std::string FrontKeyBindings::input(FrontKeySlot slot)const{
    slot=normalized(slot);
    if(auto i=overrides_.find(slot);i!=overrides_.end())return i->second;
    if(slot.context=="Common"){
        auto counterpart=slot;counterpart.action=pairedAction(slot.action);
        if(auto i=overrides_.find(counterpart);i!=overrides_.end())return i->second;
    }
    if(slot.context!="Common"){
        auto common=slot;common.context="Common";
        for(const auto& action:{slot.action,pairedAction(slot.action)}){
            common.action=action;if(auto i=overrides_.find(common);i!=overrides_.end())return i->second;
        }
    }
    if(auto i=authored_.find(slot);i!=authored_.end())return i->second;
    if(slot.context=="Common"){
        auto other=slot;other.context="Infantry";
        if(auto i=authored_.find(other);i!=authored_.end())return i->second;
        other.action=pairedAction(slot.action);
        if(auto i=authored_.find(other);i!=authored_.end())return i->second;
    }
    return {};
}
void FrontKeyBindings::assign(FrontKeySlot slot,const std::string& token){
    slot=normalized(slot);
    if(!token.empty()){
        // A Common binding is active alongside each of the three player maps.
        // Infantry, land/sea and air can reuse the same physical input.
        for(const std::string context:{"Common","Infantry","LandSea","Air"}){
            if(slot.context!="Common"&&context!="Common"&&context!=slot.context)continue;
            for(int row=0;row<83;++row)for(unsigned alternate=0;alternate<2;++alternate){
                auto candidate=frontControlSlot(context,row,alternate);if(!candidate)continue;
                const auto other=normalized(*candidate);
                if(!(slot<other)&&!(other<slot))continue;
                if(canonical(input(other))==canonical(token))overrides_[other].clear();
            }
        }
    }
    restore(std::move(slot),token);
}
void FrontKeyBindings::restore(FrontKeySlot slot,const std::string& token){
    reverse_.clear();
    overrides_[normalized(std::move(slot))]=token;
}
std::vector<FrontKeySlot> FrontKeyBindings::pressed(const std::string& context,const std::string& token)const{
    if(token.empty())return {};
    auto existing=reverse_.find(context);
    if(existing!=reverse_.end()){
        auto i=existing->second.find(canonical(token));
        return i==existing->second.end()?std::vector<FrontKeySlot>{}:i->second;
    }
    std::set<FrontKeySlot> candidates;
    auto consider=[&](const Mapping& map){
        for(const auto& entry:map){
            auto slot=entry.first;
            if(slot.context=="Common"&&context!="Common"){
                if(slot.action.rfind("c_gi",0)==0)slot.action=pairedAction(slot.action);
                slot.context=context;
                // Only player-input commands shared by the authored contexts.
                if(!authored_.count(slot)&&!authored_.count({context,slot.action,slot.direction,0}))continue;
            }
            if(slot.context==context)candidates.insert(std::move(slot));
        }
    };
    consider(authored_);consider(overrides_);
    auto& lookup=reverse_[context];
    for(const auto& slot:candidates){
        auto resolved=input(slot);if(!resolved.empty())lookup[canonical(resolved)].push_back(slot);
    }
    return pressed(context,token);
}
AiPlayerInput FrontKeyBindings::sample(const std::string& context,const std::set<std::string>& held,
                                      const std::set<std::string>& edges,float mouseX,float mouseY)const{
    AiPlayerInput result;
    std::map<std::pair<unsigned,unsigned>,float> mapped;
    auto write=[&](const FrontKeySlot& slot,float magnitude){
        const auto id=VehicleTurretInput::namedChannel(slot.action);
        if(!id||*id>=result.values.size())return;
        const float value=slot.direction<0?-magnitude:magnitude;
        auto& current=mapped[{*id,slot.alternate}];
        if(std::abs(current)<std::abs(value)||(std::abs(current)==std::abs(value)&&value>current))current=value;
    };
    auto digital=[&](const std::set<std::string>& tokens,bool edge){
        for(const auto& token:tokens)for(const auto& slot:pressed(context,token)){
            auto mode=pulse_.find(slot);
            if(mode==pulse_.end())mode=pulse_.find({context,slot.action,slot.direction,0});
            if((mode!=pulse_.end()&&mode->second)==edge)write(slot,1);
        }
    };
    digital(held,false);digital(edges,true);
    auto axis=[&](const std::string& name,float value){
        if(value!=0)for(const auto& slot:pressed(context,name+(value>0?"+":"-")))write(slot,std::abs(value));
    };
    axis("IDAxis_0",mouseX);axis("IDAxis_1",mouseY);
    for(const auto& [binding,value]:mapped){
        const auto channel=binding.first;
        if(std::abs(value)>std::abs(result.values[channel]))result.values[channel]=value;
        result.enabled|=uint64_t(1)<<channel;
    }
    return result;
}
std::string frontMacKey(unsigned short code){
    // macOS physical virtual-key positions. BF control files retain their
    // symbolic key identifiers regardless of the active text input language.
    static const std::map<unsigned short,std::string> names={
        {0,"A"},{1,"S"},{2,"D"},{3,"F"},{4,"H"},{5,"G"},{6,"Z"},{7,"X"},{8,"C"},{9,"V"},
        {11,"B"},{12,"Q"},{13,"W"},{14,"E"},{15,"R"},{16,"Y"},{17,"T"},{18,"1"},{19,"2"},
        {20,"3"},{21,"4"},{22,"6"},{23,"5"},{24,"Equals"},{25,"9"},{26,"7"},{27,"Minus"},
        {28,"8"},{29,"0"},{30,"RightBracket"},{31,"O"},{32,"U"},{33,"LeftBracket"},{34,"I"},
        {35,"P"},{36,"Enter"},{37,"L"},{38,"J"},{39,"Apostrophe"},{40,"K"},{41,"Semicolon"},
        {42,"Backslash"},{43,"Comma"},{44,"Slash"},{45,"N"},{46,"M"},{47,"Period"},{48,"Tab"},
        {49,"Space"},{50,"Grave"},{51,"Backspace"},{53,"Escape"},{56,"LeftShift"},{57,"Capital"},
        {58,"LeftAlt"},{59,"LeftCtrl"},{60,"RightShift"},{61,"RightAlt"},{62,"RightCtrl"},
        {65,"Decimal"},{67,"Multiply"},{69,"Add"},{75,"Divide"},{76,"NumpadEnter"},{78,"Subtract"},
        {82,"Numpad0"},{83,"Numpad1"},{84,"Numpad2"},{85,"Numpad3"},{86,"Numpad4"},{87,"Numpad5"},
        {88,"Numpad6"},{89,"Numpad7"},{91,"Numpad8"},{92,"Numpad9"},{96,"F5"},{97,"F6"},
        {98,"F7"},{99,"F3"},{100,"F8"},{101,"F9"},{103,"F11"},{109,"F10"},{111,"F12"},
        {114,"Insert"},{115,"Home"},{116,"PageUp"},{117,"Delete"},{118,"F4"},{119,"End"},
        {120,"F2"},{121,"PageDown"},{122,"F1"},{123,"ArrowLeft"},{124,"ArrowRight"},{125,"ArrowDown"},{126,"ArrowUp"}
    };
    auto found=names.find(code);return found==names.end()?std::string{}:"IDKey_"+found->second;
}
}
