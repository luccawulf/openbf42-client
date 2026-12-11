// SPDX-License-Identifier: GPL-3.0-or-later
#include "game_profile.hpp"
#include <cstdlib>
#include "ai_startup.hpp"
#include "vehicle_turret.hpp"
#include "console_arguments.hpp"
#include "binary.hpp"
#include <algorithm>
#include <cctype>
#include <sstream>
namespace bf {
namespace {
std::string lower(std::string s){for(char& c:s)c=char(std::tolower(static_cast<unsigned char>(c)));return s;}
bool aiPath(const std::string& p){return p.find("/ai/")!=std::string::npos||p.find("\\ai\\")!=std::string::npos;}
template<class T>void required(const T& p){demand(bool(p),"Missing original AI startup provider");}
}
std::vector<std::string> originalConsoleArguments(const std::string& text){
    std::vector<std::string> out;size_t i=0;
    while(i<text.size()){
        while(i<text.size()&&(text[i]==' '||text[i]=='\t'))++i;if(i==text.size())break;
        bool quoted=false,closed=false;std::string word;
        while(i<text.size()) {char c=text[i++];if(c=='"'){if(quoted){closed=true;break;}quoted=true;}
            else if(!quoted&&(c==' '||c=='\t'))break;else word+=c;}
        demand(!quoted||closed,"No closing quote in console argument");out.push_back(std::move(word));
    }return out;
}
std::optional<std::string> originalAiStartupConstant(const std::string& name){
    // io::Module::init0x2a50e8..0x2a5104 -> addConstantFloatHelper. The
    // original float is -1.0 (0x8efecc), formatted by a default stringstream.
    // OldConsole constant lookup uses NoCaseStringCompare.
    // ObjTemplBFModule::init 0xf4c08..0xf4d2c registers these names.
    // SittingSoldier and SeatHalfBodySoldier (without Show) are not aliases.
    static const std::map<std::string,std::string> values{
        // ObjTemplBFModule::init0xf46c0..0xf4704, integer helper0xf409c.
        {"c_true","1"},{"c_false","0"},
        // ObjTemplVehicleModule::init0x42d3c registers these six integer flags.
        {"c_etplane","1"},{"c_etcar","2"},{"c_ettank","6"},{"c_etship","9"},{"c_etrocket","17"},{"c_ettorpedo","25"},
        // Physics module 0x34314..0x343fc registers the authored grip byte before spring occupancy is applied.
        {"c_pgfnogrip","0"},{"c_pgfcontactgrip","1"},{"c_pgfrollgrip","2"},{"c_pgfenginegrip","4"},
        {"c_pgfrollgripwhenoccupied","8"},{"c_pgfdummygrip","32"},{"c_pgfenginedummygrip","36"},
        {"c_nighostalways","-1"},
        {"c_seatshowhalfbodysoldier","1"},{"c_seatshowfullbodysoldier","2"},
        {"c_seatshowheadofsoldier","4"},{"c_seatshowstandingsoldier","16"},{"c_seatisoutside","8"},
        {"c_cglandscape","1"},{"c_cgstaticobjects","2"},{"c_cgladders","4"},{"c_cgprojectiles","8"},
#ifdef OPENBF42_BFV
        // Battlefield Vietnam's additions. c_final and c_blood are the retail build's switches (on); the poses follow
        // the soldier pose order (standing, crouching, lying). The helicopter engine type and the three new seat flags
        // aren't recovered from BfVietnam.exe: unused values here, matched by name where they matter.
        {"c_final","1"},{"c_blood","1"},
        {"c_bfsoldierstanding","0"},{"c_bfsoldiercrouching","1"},{"c_bfsoldierlying","2"},
        {"c_ethelicopter","33"},
        {"c_seatshowweapons","32"},{"c_seatforcesittingsoldier","64"},{"c_onlyai","128"},
#endif
    };
    const auto key=lower(name);
    if(key.rfind("c_pi",0)==0)if(auto id=VehicleTurretInput::namedChannel(key))return std::to_string(*id);
    const auto i=values.find(key);return i==values.end()?std::nullopt:std::optional<std::string>{i->second};
}
void originalAiConfigureMode(bool single,int mode,int side,const AiStartupModeProviders& p){
    required(p.setModeScript);required(p.setGameMode);
    if(single||mode==4){required(p.run);p.run({archiveFolder()+"/Game/AIDefault.con"});p.run({archiveFolder()+"/Game/AIBehaviours.con"});}
    if(single){p.setGameMode(2);p.setModeScript(side==1?"SinglePlayerAxis.con":"SinglePlayerAllied.con");return;}
    const char* script=nullptr;switch(mode){case 1:script="ctf.con";break;case 2:script="conquest.con";break;case 3:script="tdm.con";break;case 4:script="coop.con";break;case 5:script="ObjectiveMode.con";break;default:demand(false,"Original Setup game type is not defined");}
    p.setModeScript(script);p.setGameMode(mode);
}
std::vector<std::string> originalAiObjectConOrder(const std::string& prefix,const std::vector<AiObjectConEntry>& input,bool ai){
    std::map<std::string,std::string> ordered;
    for(const auto& item:input)if(item.isFile&&item.relativeName.find(".con")!=std::string::npos){
        const auto name=lower(item.relativeName);if(!ai&&aiPath(name))continue;
        const auto path=prefix+name;ordered.emplace(lower(path),path);
    }
    std::vector<std::string> result;for(const auto& x:ordered)result.push_back(x.second);return result;
}
void originalAiRunObjectDeclarations(const std::vector<std::string>& ordered,const std::function<bool()>& get,const std::function<void(bool)>& set,const std::function<void(const AiStartupInvocation&)>& run){
    required(run);for(const auto& path:ordered){bool restore=false;if(aiPath(path)){required(get);restore=get();if(restore){required(set);set(false);}}
        run({path});if(restore)set(true);}
}
AiStartupConsole::AiStartupConsole(Reader r,Dispatcher d):read_(std::move(r)),dispatch_(std::move(d)){required(read_);required(dispatch_);}
std::string AiStartupConsole::resolveRunPath(const std::string& name,bool relative,const std::string& working,bool included){
    std::string path=name;if(path.find('.')==std::string::npos)path+=included?".inc":".con";
    if(relative&&!path.empty()){
        if(path.front()!='/'&&path.front()!='\\')path=working+path;
        else if(included||(path.find("Settings/")==std::string::npos&&path.find("save/")==std::string::npos))path.erase(path.begin());
    }
    std::replace(path.begin(),path.end(),'\\','/');return path;
}
std::string AiStartupConsole::substitute(const std::string& word,bool retainExternal)const{
    const auto key=lower(word);
    if(key.substr(0,2)=="v_"){
        for(auto i=scopes_.rbegin();i!=scopes_.rend();++i){const auto found=i->variables.find(key);if(found!=i->variables.end())return found->second;}
        throw OriginalConsoleError("Unknown variable "+word+"!");
    }
    for(auto i=scopes_.rbegin();i!=scopes_.rend();++i){const auto found=i->constants.find(key);if(found!=i->constants.end())return found->second;}
    if(retainExternal&&key.rfind("c_",0)==0)return word;
    if(constant)if(const auto value=constant(word))return *value;
    if(key.substr(0,2)=="c_"){
        if(knownMissingConstant&&knownMissingConstant(word))throw OriginalConsoleError("Unknown constant "+word+"!");
        throw std::runtime_error("Unrecovered original console constant "+word);
    }
    return word;
}
bool AiStartupConsole::expression(const std::vector<std::string>& a)const{
#ifdef OPENBF42_BFV
    // Battlefield Vietnam tests a value on its own ("if c_final" in objects/common/objects.con): true unless it reads 0.
    if(a.size()==1){char* end=nullptr;const double value=std::strtod(a[0].c_str(),&end);return end!=a[0].c_str()?value!=0:!a[0].empty();}
#endif
    demand(a.size()==3,"Unsupported console expression (admitted: string equality/inequality)");
    if(a[0].empty()||a[2].empty())throw OriginalConsoleError("Error: Syntax error in expression!");
    if(a[1]=="="||a[1]=="=="||a[1]=="equals")return a[0]==a[2];
    if(a[1]=="!="||a[1]=="notEquals")return a[0]!=a[2];
    throw std::runtime_error("Unsupported console boolean operator "+a[1]);
}
bool AiStartupConsole::setVariable(const std::string& key,const std::string& value){
    for(auto i=scopes_.rbegin();i!=scopes_.rend();++i){
        auto found=i->variables.find(key);
        if(found!=i->variables.end()){found->second=value;return true;}
    }
    return false;
}
bool AiStartupConsole::run(const AiStartupInvocation& invocation){return executeFile(invocation,false);}
bool AiStartupConsole::include(const AiStartupInvocation& invocation){return executeFile(invocation,true);}
void AiStartupConsole::executeLine(AiStartupSource source,const std::string& text){line(std::move(source),text);}
size_t AiStartupConsole::pushSourceScope(){
    demand(scopes_.size()<10,"Native guard: original console depth9 exceeded");
    const auto depth=scopes_.size();scopes_.emplace_back();return depth;
}
void AiStartupConsole::popSourceScope(size_t depth){
    demand(depth>0&&depth<scopes_.size(),"Invalid native console source-scope unwind");scopes_.resize(depth);
}
bool AiStartupConsole::executeFile(const AiStartupInvocation& invocation,bool included){
    const auto path=resolveRunPath(invocation.file,relativePaths,workingPath,included);auto content=read_(path);
    if(!content){diagnostics.push_back({{path,0},"Could not open file: "+path,true});return false;}
    opened.push_back({path,invocation.args});
    if(sourceOpened)sourceOpened(path,*content,included);
    if(content->empty())return true;
    const auto depth=included?scopes_.size():pushSourceScope();const auto oldPath=workingPath;
    if(relativePaths){auto pos=path.find_last_of('/');workingPath=pos==std::string::npos?std::string():path.substr(0,pos+1);}
    auto& vars=scopes_.back().variables;unsigned count=0;
    // addVariable assigns an existing entry before returning false (2926e4..2926f4).
    // An include therefore updates these names in its caller, including empty arguments.
    for(unsigned n=0;n<8;++n){vars["v_arg"+std::to_string(n+1)]=invocation.args[n];if(!invocation.args[n].empty())count=n+1;}
    vars["v_noarg"]=std::to_string(count);vars["v_result"]="";
    // OldConsole hashes the complete file first, then constructs the command
    // string from a NUL-terminated buffer (run 0x29bc24, include 0x29c564).
    if(const auto end=content->find('\0');end!=std::string::npos)content->resize(end);
    std::istringstream lines(*content);std::string text;size_t number=0;
    while(std::getline(lines,text)){++number;if(!text.empty()&&text.back()=='\r')text.pop_back();line({path,number},text);}
    if(!included)popSourceScope(depth);workingPath=oldPath;return true;
}
void AiStartupConsole::line(AiStartupSource source,const std::string& text){
    bool structural=false;
    try{
        // rem's remainder is never parsed as quoted arguments.
        std::istringstream head(text);std::string command;head>>command;const auto name=lower(command);
        if(name.empty()||scopes_.back().returned)return;
        if(auto alias=aliases.find(name);alias!=aliases.end()){
            if(expandingAlias_){
                expandingAlias_=false;
                throw OriginalConsoleError("Alias Error: Max alias depth has been reached!");
            }
            std::string expanded=alias->second;
            // handleCommand copies the raw tail, including its quoting, before
            // it recursively dispatches the expanded line. The limit is bytes.
            const auto end=text.find(command)+command.size();
            if(end<text.size())expanded+=" "+text.substr(end+1,256);
            expandingAlias_=true;
            line(std::move(source),expanded);
            expandingAlias_=false;
            return;
        }
        structural=name=="if"||name=="elseif"||name=="else"||name=="endif"||name=="while"||name=="endwhile"||name=="include"||name=="beginnoexecution"||name=="endnoexecution";
        if(name=="rem")return;
        auto& current=scopes_.back();
        if(name=="beginrem"){
            if(current.remDepth==10)throw OriginalConsoleError("\"beginRem\" max depth has been reached!");
            ++current.remDepth;
            return;
        }
        if(name=="endrem"){
            if(current.remDepth==0)throw OriginalConsoleError("Can not have a \"endRem\" without a \"beginRem\"!");
            --current.remDepth;
            return;
        }
        if(current.remDepth)return;
        // Preserve the original skipped nested-if counter, including its
        // decrement for nested else/elseIf tokens (not a cleaned-up parser).
        if(current.condition&&!current.execute){
            if(name=="if"){++current.skippedIf;return;}
            if(name!="else"&&name!="elseif"&&name!="endif")return;
            if(current.skippedIf){--current.skippedIf;return;}
        }
        const bool internal=structural||name=="run"||name=="const"||name=="var"||name=="echo"||name=="return"||
            name=="alias"||name=="unalias"||name=="listalias"||name=="console.userelativepaths"||name.substr(0,2)=="v_";
        const bool excluded=!internal&&projectCommand&&!projectCommand(name);
        if(excluded&&text.find("->")==std::string::npos)return;
        auto words=originalConsoleArguments(text);words.erase(words.begin());
        const auto arrow=std::find(words.begin(),words.end(),"->");
        if(excluded&&arrow==words.end())return;
        std::optional<std::string> target;
        if(arrow!=words.end()){
            if(arrow+1==words.end())throw OriginalConsoleError("A variable is required after \"->\"!");
            if(arrow+2!=words.end())throw OriginalConsoleError("There can only be one variable after \"->\"!");
            target=lower(arrow[1]);
            if(target->rfind("v_",0)!=0)throw OriginalConsoleError("The variable after \"->\" must begin with \"v_\"!");
            words.erase(arrow,words.end());
            if(name!="echo"&&!words.empty())throw std::runtime_error("Unrecovered redirected console output for "+command);
        }
        if(name=="const"||name=="var"){
            // getArgs rejects quotes anywhere in its exempt declaration name.
            size_t pos=text.find(command)+command.size();
            while(pos<text.size()&&(text[pos]==' '||text[pos]=='\t'))++pos;
            while(pos<text.size()&&text[pos]!=' '&&text[pos]!='\t'){
                if(text[pos++]=='"')throw OriginalConsoleError("'\"' not allowed in arg 0!");
            }
        }
        // getArgs 0x29282c exempts the first declaration argument; RHS remains
        // normally expanded, including a quoted constant or variable token.
        for(size_t i=name=="const"||name=="var"?1:0;i<words.size();++i)words[i]=substitute(words[i],retainExternalConstantNames&&!internal&&!target);
        if(name=="echo"||target){
            std::string output;
            if(name=="echo"){
                for(const auto& word:words)output+=word;
            }else{
                const auto value=readProperty?readProperty(name):std::nullopt;
                if(!value)throw std::runtime_error("No result provider for redirected console property "+command);
                output=*value;
            }
            if(!target&&echoed)echoed(output);
            if(target&&!setVariable(*target,output))current.variables.emplace(*target,std::move(output));
            return;
        }
        if(name=="var"){
            if(words.size()!=1&&(words.size()!=3||words[1]!="="))throw OriginalConsoleError("Invalid variable declaration");
            const auto key=lower(words[0]);
            if(key.rfind("v_",0)!=0)throw OriginalConsoleError("The variable name must begin with \"v_\"!");
            const auto assigned=current.variables.insert_or_assign(key,words.size()==3?words[2]:std::string{});
            if(!assigned.second)throw OriginalConsoleError("Variable redefinition \""+words[0]+"\"!");
            return;
        }
        if(name.rfind("v_",0)==0){
            if(words.empty()){(void)substitute(name);return;}
            if(words.size()!=2||words[0]!="=")throw OriginalConsoleError("Wrong syntax!");
            if(!setVariable(name,words[1]))throw OriginalConsoleError("Unknown variable "+command+"!");
            return;
        }
        if(name=="alias"){
            if(words.size()==1)return; // Console text query, no script-state change.
            if(words.size()!=2)throw OriginalConsoleError("Wrong syntax!: most have 2 arg.");
            auto key=lower(words.front());
            const bool allowed=std::all_of(key.begin(),key.end(),[](char c){
                return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_';
            });
            if(!allowed||key=="run"||key=="include"||key=="alias"||key=="unalias"||key=="listalias"||key=="exit"||key=="quit"){
                if(key=="quit")key="exit";
                if(key=="listalias")key="unalias";
                throw OriginalConsoleError("Wrong syntax!: \""+key+"\" not allowed as alias.");
            }
            aliases.emplace(std::move(key),words[1]);
            return;
        }
        if(name=="unalias"){
            if(words.size()!=1)throw OriginalConsoleError("Wrong syntax!: most have 1 arg.");
            aliases.erase(lower(words.front()));return;
        }
        if(name=="listalias"){
            if(!words.empty())throw OriginalConsoleError("Wrong syntax!");
            return;
        }
        if(name=="const"){
            if(words.size()!=3||words[1]!="=")throw OriginalConsoleError("\"const\" syntax: (constName = value)!");
            const auto key=lower(words[0]);
            if(key.substr(0,2)!="c_")throw OriginalConsoleError("The constant name must begin with \"c_\"!");
            if((scopes_.size()==1&&constant&&constant(words[0]))||!current.constants.emplace(key,words[2]).second)
                throw OriginalConsoleError("Constant redefinition \""+words[0]+"\"!");
            return;
        }
        if(name=="if"){
            const bool yes=expression(words);demand(scopes_.size()<10,"Native guard: original console depth9 exceeded");
            Scope s;s.condition=true;s.execute=s.matched=yes;scopes_.push_back(std::move(s));return;
        }
        if(name=="else"||name=="elseif"){
            if(!current.condition||current.hadElse)throw OriginalConsoleError("else/elseIf without if or after else");
            if(name=="else"){demand(words.empty(),"else takes no arguments");current.execute=!current.matched;current.hadElse=true;}
            else {const bool yes=!current.matched&&expression(words);current.execute=yes;current.matched|=yes;}return;
        }
        if(name=="endif"){if(!words.empty()||!current.condition)throw OriginalConsoleError("endIf without if or with arguments");scopes_.pop_back();return;}
        if(name=="return"){demand(words.empty(),"Unsupported return arguments");current.returned=true;return;}
        if(name=="run"||name=="include"){
            demand(!words.empty()&&words.size()<=5,"Unsupported run/include argument count (admitted: file plus up to four arguments)");
            AiStartupInvocation nested;nested.file=words.front();for(size_t n=1;n<words.size();++n)nested.args[n-1]=words[n];
            if(name=="run")run(nested);else include(nested);return;
        }
        if(name=="console.userelativepaths"){
            demand(words.size()==1&&(words[0]=="0"||words[0]=="1"),"Unsupported useRelativePaths argument");relativePaths=words[0]=="1";return;
        }
        demand(name!="while"&&name!="endwhile"&&name!="beginnoexecution"&&name!="endnoexecution",("Unsupported original console control/assignment command "+command).c_str());
        const auto result=dispatch_({source,command,std::move(words)});
        if(result.status!=AiStartupCommandStatus::Applied)diagnostics.push_back({source,result.diagnostic.empty()?"Unsupported or rejected command: "+command:result.diagnostic});
    }catch(const OriginalConsoleError& e){diagnostics.push_back({source,e.what(),true});
    }catch(const std::exception& e){diagnostics.push_back({source,e.what()});if(structural)scopes_.back().returned=true; // Native admission guard: never execute an unresolved branch body.
    }
}
}
