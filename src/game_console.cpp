// SPDX-License-Identifier: GPL-3.0-or-later
#include "game_console.hpp"
#include "client_switches.hpp"
#include <algorithm>
#include <cctype>
#include <set>
#include <stdexcept>

namespace bf {
namespace {
std::string lowered(std::string s){for(auto& c:s)c=char(std::tolower(static_cast<unsigned char>(c)));return s;}
// Families that only mean something while a map loads: the objects and templates it builds.
bool loadTimeOnly(const std::string& name){
    static const char* families[]={"objecttemplate.","object.","geometrytemplate.","networkableinfo.","soldiersound.",
        "objectivemanager.","materialmanager.","sky.","cloud.","texturemanager.","shadermanager.","treerenderer.",
        "lodselectortemplate.","aitemplate.","aitemplateplugin.","weaponstemplate.","kittemplate.","spawnpoint.",
        "controlpoint.","scoremanager.","physics.","soundmanager.","decalmanager.","terrain.","waterrenderer."};
    for(const char* f:families)if(name.rfind(f,0)==0)return true;
    return false;
}
}
GameConsole::GameConsole(AiStartupConsole::Reader read)
    :console_(std::move(read),[this](const AiStartupCommand& c){return dispatch(c);}){
    console_.echoed=[this](const std::string& text){print(text);};
    // bind <key> <line>: the key runs the line in a round; bind <key> shows it; unbind <key> forgets it.
    add({"bind","<key> <command line>",[this](const std::vector<std::string>& a)->AiStartupCommandResult{
        if(a.empty()){std::string all;for(const auto& bound:binds)all+=(all.empty()?"":"\n")+bound.first+": "+bound.second;return {AiStartupCommandStatus::Applied,all.empty()?"Nothing bound":all};}
        if(!consoleKeyCode(a[0]))return {AiStartupCommandStatus::Rejected,"No key called "+a[0]+" (F9 to F12, KP0 to KP9)"};
        if(!bindableKey(a[0]))return {AiStartupCommandStatus::Rejected,a[0]+" is the game's; bind F9 to F12 or KP0 to KP9"};
        std::string key=a[0];for(auto& ch:key)ch=char(std::toupper(static_cast<unsigned char>(ch)));
        if(a.size()==1){const auto i=binds.find(key);return {AiStartupCommandStatus::Applied,i==binds.end()?key+": nothing":key+": "+i->second};}
        std::string line;for(size_t i=1;i<a.size();++i)line+=(i>1?" ":"")+a[i];
        binds[key]=line;if(changed)changed();return {AiStartupCommandStatus::Applied,{}};
    }});
    add({"unbind","<key>",[this](const std::vector<std::string>& a)->AiStartupCommandResult{
        if(a.size()!=1)return {AiStartupCommandStatus::Rejected,"unbind takes a key"};
        std::string key=a[0];for(auto& ch:key)ch=char(std::toupper(static_cast<unsigned char>(ch)));
        binds.erase(key);if(changed)changed();return {AiStartupCommandStatus::Applied,{}};
    }});
}
void GameConsole::setHistory(std::vector<std::string> lines){
    if(lines.size()>remembered)lines.erase(lines.begin(),lines.end()-long(remembered));
    history_=std::move(lines);historyAt_=history_.size();
}
void GameConsole::run(const std::string& line){execute(line);}
void GameConsole::toggle(){open=!open;tabbed_=false;scroll_=0;}
void GameConsole::insert(const std::string& text){
    for(char c:text){
        if(c<32||c>126)continue;
        line_.insert(line_.begin()+long(cursor_),c);++cursor_;
    }
    tabbed_=false;
}
void GameConsole::backspace(){if(cursor_>0){line_.erase(cursor_-1,1);--cursor_;}tabbed_=false;}
void GameConsole::erase(){if(cursor_<line_.size())line_.erase(cursor_,1);tabbed_=false;}
void GameConsole::left(){if(cursor_>0)--cursor_;}
void GameConsole::right(){if(cursor_<line_.size())++cursor_;}
void GameConsole::home(){cursor_=0;}
void GameConsole::end(){cursor_=line_.size();}
void GameConsole::previous(){
    if(history_.empty())return;
    if(historyAt_>0)--historyAt_;
    line_=history_[historyAt_];cursor_=line_.size();tabbed_=false;
}
void GameConsole::next(){
    if(historyAt_>=history_.size())return;
    ++historyAt_;line_=historyAt_<history_.size()?history_[historyAt_]:std::string{};cursor_=line_.size();tabbed_=false;
}
std::vector<std::string> GameConsole::matches(const std::string& prefix) const{
    const auto want=lowered(prefix);std::vector<std::string> out;
    for(const auto& [key,command]:commands_)if(key.rfind(want,0)==0)out.push_back(command.name);
    for(const auto& [key,full]:console_.aliases)if(key.rfind(want,0)==0&&!commands_.count(key))out.push_back(key);
    std::sort(out.begin(),out.end(),[](const std::string& a,const std::string& b){return lowered(a)<lowered(b);});
    return out;
}
void GameConsole::complete(){
    if(line_.find(' ')!=std::string::npos){tabbed_=false;return;} // the command word only
    const auto found=matches(line_);
    if(tabbed_){ // twice: list them (on an empty line, the objects)
        tabbed_=false;
        if(line_.empty()){
            std::set<std::string> objects;
            for(const auto& name:found){const auto dot=name.find('.');objects.insert(dot==std::string::npos?name:name.substr(0,dot));}
            for(const auto& o:objects)print("  "+o);
        }else for(const auto& name:found){const auto i=commands_.find(lowered(name));print("  "+name+(i!=commands_.end()&&!i->second.usage.empty()?" "+i->second.usage:""));}
        return;
    }
    tabbed_=true;
    if(found.size()==1){line_=found.front()+" ";cursor_=line_.size();tabbed_=false;return;}
    if(found.size()>1){ // as far as they all agree
        std::string common=found.front();
        for(const auto& name:found){
            size_t n=0;while(n<common.size()&&n<name.size()&&std::tolower(static_cast<unsigned char>(common[n]))==std::tolower(static_cast<unsigned char>(name[n])))++n;
            common.resize(n);
        }
        if(common.size()>line_.size()){line_=common;cursor_=line_.size();}
    }
}
void GameConsole::scroll(int lines){
    const long most=long(output_.size())>0?long(output_.size())-1:0;
    scroll_=size_t(std::clamp(long(scroll_)+lines,0L,most));
}
void GameConsole::print(const std::string& text){
    size_t start=0;
    while(true){ // a line each
        const auto end=text.find('\n',start);
        output_.push_back(text.substr(start,end==std::string::npos?std::string::npos:end-start));
        if(output_.size()>kept)output_.pop_front();
        if(end==std::string::npos)break;
        start=end+1;
    }
    scroll_=0;
}
std::vector<std::string> GameConsole::visible(size_t rows) const{
    const size_t last=output_.size()>scroll_?output_.size()-scroll_:0,first=last>rows?last-rows:0;
    return {output_.begin()+long(first),output_.begin()+long(last)};
}
void GameConsole::add(GameConsoleCommand command){
    auto key=lowered(command.name);commands_[key]=std::move(command);
}
void GameConsole::alias(const std::string& shortName,const std::string& command){console_.aliases[lowered(shortName)]=command;}
AiStartupCommandResult GameConsole::dispatch(const AiStartupCommand& c){
    const auto key=lowered(c.name);
    if(const auto i=commands_.find(key);i!=commands_.end()){
        auto result=i->second.run(c.args);
        if(result.status==AiStartupCommandStatus::Applied&&!result.diagnostic.empty()){print(result.diagnostic);result.diagnostic.clear();}
        return result;
    }
    if(loadTimeOnly(key))return {AiStartupCommandStatus::Rejected,c.name+": this works while a map loads (in its .con scripts), not in a running round"};
    return {AiStartupCommandStatus::Unsupported,"Unknown object or method: "+c.name};
}
void GameConsole::submit(){
    tabbed_=false;scroll_=0;
    if(line_.find_first_not_of(' ')==std::string::npos){line_.clear();cursor_=0;return;}
    const std::string typed=line_;line_.clear();cursor_=0;
    print("> "+typed);
    if(history_.empty()||history_.back()!=typed)history_.push_back(typed);
    if(history_.size()>remembered)history_.erase(history_.begin());
    historyAt_=history_.size();
    execute(typed);
    if(changed)changed();
}
void GameConsole::execute(const std::string& line){
    const size_t before=console_.diagnostics.size();
    try{console_.executeLine({"console",history_.size()},line);}
    catch(const std::exception& e){print(e.what());}
    for(size_t i=before;i<console_.diagnostics.size();++i)print(console_.diagnostics[i].message);
    console_.diagnostics.clear();
}
std::function<std::optional<std::string>(const std::string&)>& gameConsoleFiles(){
    static std::function<std::optional<std::string>(const std::string&)> files;return files;
}
GameConsole& theGameConsole(){
    static GameConsole console([](const std::string& path)->std::optional<std::string>{
        if(auto& files=gameConsoleFiles())return files(path);
        return {};
    });
    return console;
}
}
