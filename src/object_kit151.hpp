// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "object_template_registry.hpp"
#include "active_kit_part.hpp"
namespace bf {
struct ObjectItemTemplate151 {
    int itemType=-1,itemIndex=-1,itemTeam=-1;
    // Retail leaves this byte unwritten. Only an explicit 1 enables subsequent team changes.
    std::optional<bool> teamChange;
};
struct ObjectFlagTemplate237: ObjectItemTemplate151 {
    ObjectFlagTemplate237(){itemIndex=7;}
    std::optional<float> radius; // FlagTemplate 0xf0234 leaves +0x1ac unwritten.
    float timeToRespawn=-1;
};
struct ObjectKitTemplate151: ObjectItemTemplate151 {
    int type=6,kitTeam=0;
    float timeToLiveAfterDeath=30;
    std::string healthBarIcon,healthBarFullIcon;
    std::vector<std::string> weaponIcons;
    std::map<int,std::string> icons,names,activeNames;
    mutable std::vector<int> priority; // Kit constructor fills the empty template vector.
};
struct ObjectKitPartTemplate151 {
    // The original bone-manager ordinal resolves to this case-insensitive
    // name. No session-independent numeric ordinal can be inferred from it.
    std::optional<std::string> bone;
    std::optional<int> copyLinksCount; // The template ctor does not initialize this word.
    std::map<int,std::string> teamGeometry;
    bool overrideAirMovementInhibitations=false; // ActiveKitPartTemplate +1c8.
    using ActiveProperties=ActiveKitProperties;
    std::shared_ptr<ActiveProperties> active;
};
struct ObjectKitItem151 {
    int team=-1,ownerId=-1,type=-1,index=-1;
    bool enabled=true;
};
bool applyActiveKitProperty(ActiveKitProperties&,const std::string&,const std::vector<std::string>&,std::map<std::string,std::string>&);
bool applyOriginalKitProperty151(ObjectTemplateDeclaration&,const std::string&,const AiStartupCommand&,
    std::map<std::string,std::string>& retained,OriginalConsoleBoolArgument&);
void originalConstructKit151(ObjectNode&,const ObjectKitTemplate151&,ObjectKitItem151&,
    const std::function<std::optional<int>(ObjectNode&)>& itemIndex,
    const std::function<void(const std::string&)>& report);
}
