// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "soldier_response.hpp"
#include "game_profile.hpp"
#include "vfs.hpp"
#include <array>
#include <optional>

namespace bf {
// Contact properties only. Damage groups/cells/effects are separate systems.
class ContactMaterials {
public:
    enum class Property { Friction, Elasticity, Resistance };
    struct Definition {
        ContactMaterial values;
        std::string createdAt;
        std::array<std::string,3> writtenAt;
    };
    struct Lookup {
        ContactMaterial values;
        std::optional<uint32_t> resolvedId; // absent: manager's hard-coded fallback
    };
    void select(uint32_t id,const std::string& source);
    void assign(Property,float,const std::string& source);
    Lookup lookup(uint32_t id) const;
    const std::map<uint32_t,Definition>& definitions() const {return definitions_;}
private:
    std::map<uint32_t,Definition> definitions_;
    std::optional<uint32_t> selected_;
};

struct ContactMaterialLoad {
    ContactMaterials materials;
    std::vector<std::string> scripts; // execution order; includes repeated runs
    std::vector<std::string> issues;
    size_t propertyWrites=0,nonContactCommands=0;
    bool complete() const {return issues.empty();}
};
// Bounded projection of literal material CON scripts; never a general console.
// Unresolved run targets/commands are reported, never silently called complete.
// Native numeric validation and resource limits are not retail parser behavior.
ContactMaterialLoad loadContactMaterials(Vfs&,
    const std::string& entry=bf::gamePath("game/materialmanagersettings.con"));
}
