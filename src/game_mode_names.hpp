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
// The level script the combat area is read from (conquest.con before 0.20.0). The join branch of that script,
// with the flag poles, is run and drawn by the engine since build 248 (RemoteGameWorld::visitModeScenery).
inline std::string onlineModeScriptName(const std::string& script){return onlineModeStem(script)=="ctf"?"ctf.con":"conquest.con";}
}
