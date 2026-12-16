// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scene.hpp"
#include "conquest.hpp"
#include <map>
namespace bf {
struct SpawnMenuView;
struct SpawnMapControlPoint {
    std::string name,label,icon;
    V3 position={0,0,0};
    int team=0,group=-1;
    bool takeable=true;
    size_t controlPointIndex=0; // Stable original Conquest placement order.
};
struct SpawnMapTeam {
    std::string soldierTemplate,controlPointIcon,baseControlPointIcon,minimapIcon,teamFlagIcon,ticketIcon,ticketBleedIcon;
};
struct SpawnMapProfile {
    std::string background;
    std::string groupDot,selectedGroupRing,neutralIcon;
    std::vector<SpawnMapControlPoint> controlPoints;
    std::map<int,SpawnMapTeam> teams;
    static SpawnMapProfile load(Vfs&,const std::string& levelPrefix);
    static SpawnMapProfile load(Vfs&,const std::string& levelPrefix,const ConquestCatalog&);
    // Runtime ownership is read by MenuMapNode on each paint. The profile
    // holds resources/identities; this creates a read-only current projection.
    void bindTicketPictures(SpawnMenuView&)const;
    void setControlPoints(const ConquestCatalog&);
    std::string controlPointIcon(int team,bool takeable)const;
    SpawnMapProfile withConquest(const ConquestState&) const;
    std::vector<std::string> textures() const;
};
}
