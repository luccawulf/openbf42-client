// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
namespace bf {
// The server's startup script names its mode (SetLevel gameStartup, e.g. "Ctf.con").
inline std::string onlineModeStem(const std::string& script){
    auto name=script.substr(script.find_last_of("/\\")==std::string::npos?0:script.find_last_of("/\\")+1);
    for(auto& c:name)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
    const auto dot=name.rfind('.');return dot==std::string::npos?name:name.substr(0,dot);
}
// Online levels used the Conquest layout for every mode before 0.20.0. Only CTF
// changes: it has its own folder (Ctf/) with flag-base spawns and vehicles.
inline std::string onlineModeDirectory(const std::string& script){return onlineModeStem(script)=="ctf"?"Ctf":"Conquest";}
// The level script the combat area is read from (conquest.con before 0.20.0).
inline std::string onlineModeScriptName(const std::string& script){return onlineModeStem(script)=="ctf"?"ctf.con":"conquest.con";}
// The lines a joining client runs from a level mode script: everything except
// the host branch of "if v_arg1 == host". In Ctf.con the join branch creates the
// FlagPole bases that the server never sends (0.20.1).
inline std::string levelScriptJoinBranch(const std::string& script){
    auto lower=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;};
    auto words=[](const std::string& s){std::string r;bool space=true;
        for(char c:s){const bool w=c==' '||c=='\t';if(w){if(!space)r+=' ';space=true;}else{r+=c;space=false;}}
        if(!r.empty()&&r.back()==' ')r.pop_back();
        return r;};
    enum {Outside,Host,Join} state=Outside;int nested=0;std::string result;size_t start=0;
    while(start<script.size()){
        auto end=script.find('\n',start);if(end==std::string::npos)end=script.size();
        auto line=script.substr(start,end-start);start=end+1;
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        const auto key=lower(words(line));
        if(state!=Outside){
            if(key.rfind("if ",0)==0){++nested;}
            else if(nested&&key=="endif"){--nested;}
            else if(!nested&&key=="else"){state=Join;continue;}
            else if(!nested&&key=="endif"){state=Outside;continue;}
        }else if(key=="if v_arg1 == host"){state=Host;continue;}
        if(state!=Host)result+=line+'\n';
    }
    return result;
}
// Lexicon key for game.gamePlayMode (1 CTF, 2 Conquest, 3 TDM, 4 Coop, 5 Objective).
inline const char* gameModeLexiconKey(int mode){
    switch(mode){case 1:return "CTF";case 3:return "TDM";case 4:return "COOP";case 5:return "OBJECTIVEMODE";default:return "CONQUEST";}
}
}
