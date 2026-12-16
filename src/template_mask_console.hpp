// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_startup.hpp"
#include "console_arguments.hpp"
#include "vfs.hpp"
#include <sstream>

namespace bf {
inline uint32_t originalTemplateMaskBits(const std::string& key,const std::string& value){
    std::istringstream in(value);uint64_t number=0;std::string extra;
    if(value.empty()||value.front()=='-'||!(in>>number)||(in>>extra)||number>UINT32_MAX)
        throw std::runtime_error("Unresolved "+key+" numeric argument: "+value);
    return uint32_t(number);
}
// The vehicle and scenery projections execute these setters in their source
// scope so a mod can use either an engine constant or its own declared mask.
class TemplateMaskConsole {
    std::vector<std::string> arguments;
    AiStartupConsole console;
public:
    explicit TemplateMaskConsole(Vfs& assets):console([&assets](const std::string& file)->std::optional<std::string>{
        if(assets.contains(file))return assets.text(file);
        return {};
    },[this](const AiStartupCommand& command){
        arguments=command.args;
        return AiStartupCommandResult{AiStartupCommandStatus::Applied,{}};
    }){
        console.constant=originalAiStartupConstant;
        console.knownMissingConstant=[](const std::string& name){
            const auto key=canonical(name);
            return key.rfind("c_seat",0)==0||key.rfind("c_cg",0)==0;
        };
        console.projectCommand=[](const std::string& key){
            return key=="objecttemplate.seatflags"||key=="objecttemplate.addtocollisiongroup";
        };
    }
    struct Mask {std::string text;uint32_t bits;};
    std::optional<Mask> execute(const AiStartupSource& source,const std::string& key,
        const std::string& args,bool hasSelection,std::vector<std::string>& warnings){
        const auto before=console.diagnostics.size();
        arguments.clear();
        console.executeLine(source,key+" "+args);
        for(size_t i=before;i<console.diagnostics.size();++i){
            const auto& d=console.diagnostics[i];
            if(!d.originalError)throw std::runtime_error(d.message);
            warnings.push_back(source.file+":"+std::to_string(source.line)+": "+d.message);
        }
        if(console.diagnostics.size()!=before||key=="const")return {};
        originalConsoleArgumentCount(arguments.size(),1,1);
        if(!hasSelection)return {};
        const auto& value=arguments.front();
        return Mask{value,originalTemplateMaskBits(key,value)};
    }
    class Scope {
        AiStartupConsole& console;
        size_t previous;
    public:
        explicit Scope(TemplateMaskConsole& owner):console(owner.console),previous(console.pushSourceScope()){}
        Scope(const Scope&)=delete;
        ~Scope(){console.popSourceScope(previous);}
    };
};
}
