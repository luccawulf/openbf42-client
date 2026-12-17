// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_object_declarations.hpp"
#include "binary.hpp"
#include "level_object_scripts.hpp"
namespace bf {
bool isAiDeclarationFile(const std::string& path){
    static const std::string vietnam="/aitemplates.con";
    return path.rfind("objects/",0)==0&&(path.find("/ai/")!=std::string::npos||
        (path.size()>vietnam.size()&&path.compare(path.size()-vietnam.size(),vietnam.size(),vietnam)==0));
}
std::vector<AiStartupDiagnostic> loadAiObjectDeclarations(Vfs& assets,AiTemplateRegistry& objects,AiWeaponTemplateRegistry* weapons){
    std::vector<AiObjectConEntry> files;
    for(const auto& path:assets.names()){
        if(isAiDeclarationFile(path))files.push_back({path,true});
    }
    AiStartupConsole console([&](const std::string& file)->std::optional<std::string>{
        if(!assets.contains(file))return {};
        return assets.text(file);
    },[&](const AiStartupCommand& command)->AiStartupCommandResult{
        const auto name=canonical(command.name);
        AiDeclarationSource source{command.source.file,command.source.line};
        AiCommandResult result;
        if(name.rfind("aitemplate",0)==0)result=objects.command(command.name,command.args,source);
        else if(weapons&&name.rfind("weapontemplate.",0)==0)result=weapons->command(command.name,command.args,source);
        else return {AiStartupCommandStatus::Applied,{}};
        if(result.status==AiCommandStatus::Applied)return {AiStartupCommandStatus::Applied,{}};
        return {AiStartupCommandStatus::Rejected,result.diagnostic};
    });
    console.projectCommand=[](const std::string& key){return key.rfind("aitemplate",0)==0||key.rfind("weapontemplate.",0)==0;};
    console.relativePaths=true;console.constant=originalAiStartupConstant;
    console.readProperty=[&](const std::string& key){return assets.levelScriptMode.readProperty(key);};
    runLevelObjectScripts(assets,assets.levelPrefix(),console);
    for(const auto& file:originalAiObjectConOrder("",files,true))
        demand(console.run({file}),("Cannot read AI declarations in "+file).c_str());
    // A hosted mod can refine inherited AI templates after the mounted map
    // and object declarations have supplied their owners.
    const std::string overlay="openbf42/ai-overrides.con";
    if(assets.contains(overlay))demand(console.run({overlay}),"Cannot read mod AI overrides");
    return std::move(console.diagnostics);
}
}
