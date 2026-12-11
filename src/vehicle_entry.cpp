// SPDX-License-Identifier: GPL-3.0-or-later
#include <iostream>
#include "vehicle_entry.hpp"
#include "soldier_preview.hpp"
#include <deque>
#include <cmath>
#include <set>
#pragma STDC FP_CONTRACT OFF
namespace bf {
void applySoldierSeatAnimation(SoldierPreview& soldier,const VehicleCollisionGraph& graph,const VehiclePosition& position) {
    if(position.seatless)return;
    const auto& seat=graph.model.nodes.at(position.seat);
    auto property=[&](const char* key){auto i=seat.properties.find(key);return i==seat.properties.end()?std::string{}:i->second;};
    soldier.setSeatAnimation(seat.seatFlags,property("seatanimationlowerbody"),property("seatanimationupperbody"));
}

bool vehicleEntryTeamPermits(int playerTeam,int rootControlTeam) {
    return playerTeam==rootControlTeam||rootControlTeam==0;
}
std::vector<std::pair<int,size_t>> vehicleControlObjectIds(VehicleCollisionGraph& graph) {
    std::vector<size_t> owners;
    std::deque<ObjectNode*> queue{&graph.nodes.front()->object};
    while(!queue.empty()) {
        auto* node=queue.front();queue.pop_front();
        if(node->templateClass==0x9493){demand(!node->firstChild,"Unbound soldier entry hierarchy");continue;}
        auto index=graph.index(*node);
        if(graph.model.nodes[index].type=="playercontrolobject")owners.push_back(index);
        for(auto* child=node->child(graph.context);child;child=child->sibling)queue.push_back(child);
    }
    std::set<int> used;std::map<size_t,int> ids;
    for(auto owner:owners) {
        const auto& n=graph.model.nodes[owner];int id=-1;
        if(n.properties.count("pcoid"))id=int(n.scalar("pcoid"));
        // postInitPcoId inserts explicit IDs in its occupancy map, ignoring
        // the returned insertion bit (0x153bf4, 0x153cc4). Both PCO objects
        // retain their authored IDs when a mod repeats one.
        if(id>=0)used.insert(id);
        ids.emplace(owner,id);
    }
    for(auto owner:owners)if(ids.at(owner)<0){int id=0;while(used.count(id))++id;ids[owner]=id;used.insert(id);}
    // findPlayerControlObjects (0x81ad14) projects a std::map and keeps
    // the first breadth-first PCO at each ID for camera/position lookup.
    std::vector<std::pair<int,size_t>> out;
    used.clear();
    for(auto owner:owners)if(used.insert(ids.at(owner)).second)out.emplace_back(ids.at(owner),owner);
    return out;
}
std::vector<VehiclePosition> vehiclePositions(VehicleCollisionGraph& graph,bool rootOnly) {
    const auto owners=vehicleControlObjectIds(graph);std::map<size_t,int> ids;
    for(const auto& [id,owner]:owners)ids.emplace(owner,id);
    std::vector<VehiclePosition> out;std::deque<ObjectNode*> queue;
    for(const auto& [assigned,owner]:owners) {
        (void)assigned;
        if(rootOnly&&owner!=0)continue;
        const auto& n=graph.model.nodes[owner];const int id=ids.at(owner);
        VehiclePosition position;position.id=id;position.owner=owner;
        position.allowedPositionIds=n.pcoPositionIds;
        // findCameras 0x81a964 visits the complete subtree, filters getPcoId,
        // then inserts before the first STRICTLY greater camera ID. Equal IDs
        // therefore preserve breadth-first authored sibling order.
        queue={&graph.nodes[owner]->object};
        while(!queue.empty()) {
            auto* node=queue.front();queue.pop_front();
            if(node->templateClass==0x9493){demand(!node->firstChild,"Unbound soldier entry hierarchy");continue;}
            auto index=graph.index(*node);
            const auto& source=graph.model.nodes[index];
            if(source.type=="camera") {
                int pco=source.properties.count("pcoid")?int(source.scalar("pcoid")):-1;
                if(pco==-1){
                    auto inherited=graph.modelIndex.controlOwner(index);pco=0;
                    if(inherited){
                        const auto& parent=graph.model.nodes[*inherited];
                        pco=parent.properties.count("pcoid")?int(parent.scalar("pcoid")):-1;
                        if(pco<0)pco=ids.at(*inherited);
                    }
                }
                if(pco==id)position.cameras.push_back(index);
            }
            for(auto* child=node->child(graph.context);child;child=child->sibling)queue.push_back(child);
        }
        auto cameraId=[&](size_t i){const auto& source=graph.model.nodes[i];return source.properties.count("cameraid")?int(source.scalar("cameraid")):0;};
        std::stable_sort(position.cameras.begin(),position.cameras.end(),[&](size_t a,size_t b){return cameraId(a)<cameraId(b);});
        // enter calls internalFindFirstChildOfCID(first child,SeatObject,PCO).
        // 0x8082fc checks this node, then recursively its sibling, then child;
        // an enabled excluded PCO returns immediately, including its siblings.
        std::function<std::optional<size_t>(ObjectNode*)> findSeat=[&](ObjectNode* node)->std::optional<size_t>{
            if(!node)return {};
            if(node->templateClass==0x9493){demand(!node->firstChild,"Unbound soldier seat hierarchy");return findSeat(node->sibling);}
            auto index=graph.index(*node);const auto& type=graph.model.nodes[index].type;
            if(!(node->flags&1)){
                if(type=="playercontrolobject")return {};
                if(type=="seatobject")return index;
            }
            if(auto found=findSeat(node->sibling))return found;
            return node->flags&1?std::nullopt:findSeat(node->child(graph.context));
        };
        auto seat=findSeat(graph.nodes[owner]->object.child(graph.context));
        if(position.cameras.empty()) {
            // PCO init permits an empty camera list; getActiveCamera0x158038
            // returns null. Camera-less destructible map PCOs remain in the
            // graph/ID map, but have no enterable position to present.
            if(!vehicleEntryPoint(graph,owner))continue;
#ifdef OPENBF42_BFV
            // Some of Battlefield Vietnam's seats (the transport Huey's passengers) find no camera this way yet:
            // skipped, noted once, rather than leave the whole vehicle out.
            {static std::set<std::string> noted;if(noted.insert(graph.model.name+"/"+n.name).second)
                std::clog<<"Vehicle seat without a camera, not enterable yet: "<<graph.model.name<<"/"<<n.name<<'\n';}
            continue;
#endif
            throw std::runtime_error("Vehicle position lacks its original camera: "+graph.model.name+"/"+n.name);
        }
        position.camera=position.cameras.front();position.seat=seat.value_or(owner);position.seatless=!seat;out.push_back(position);
    }
    return out;
}
std::optional<size_t> vehicleEntryPoint(VehicleCollisionGraph& graph,size_t owner) {
    demand(graph.model.nodes.at(owner).type=="playercontrolobject","Entry owner is not a PlayerControlObject");
    std::deque<ObjectNode*> pending;
    if(auto* first=graph.nodes.at(owner)->object.child(graph.context))pending.push_back(first);
    // 0x15a83c..0x15a910: siblings before queued child lists, pruning nested
    // player owners. A depth-first search can choose a different entry.
    while(!pending.empty()) {
        auto* node=pending.front();pending.pop_front();
        for(;node;node=node->sibling) {
            if(node->templateClass==0x9493){demand(!node->firstChild,"Unbound soldier entry hierarchy");continue;}
            auto i=graph.index(*node);auto& type=graph.model.nodes[i].type;
            if(type=="entrypoint")return i;
            if(type!="playercontrolobject")if(auto* child=node->child(graph.context))pending.push_back(child);
        }
    }
    return {};
}
std::optional<size_t> validateVehicleEntry(VehicleCollisionGraph& graph,size_t candidate,V3 position,
    float radius,bool useEntryRadius,const VehicleEntryCalls& calls) {
    if(calls.editorActive)return {};
    demand(candidate<graph.nodes.size(),"Unknown entry candidate");
    demand(std::isfinite(radius)&&std::isfinite(position.x)&&std::isfinite(position.y)&&std::isfinite(position.z),"Invalid entry query");
    auto owner=graph.modelIndex.controlOwner(candidate);
    if(!owner)return {};
    demand(bool(calls.occupied),"Entry query lacks player occupancy");
    if(calls.occupied(*owner))return {};
    demand(bool(calls.armorDestroyed),"Entry query lacks Armor state");
    std::optional<bool> destroyed;
    for(int i=int(candidate);i>=0;i=graph.model.nodes[i].parent)if((destroyed=calls.armorDestroyed(size_t(i))))break;
    if(!destroyed||*destroyed)return {};
    auto entry=vehicleEntryPoint(graph,*owner);if(!entry)return {};
    if(useEntryRadius)radius=graph.model.nodes[*entry].scalar("setentryradius");
    // 0x15ab68: the supplied candidate position is used, NOT the position of
    // the first entry found above. Keep the inclusive full 3D distance gate.
    auto d=graph.nodes[candidate]->object.worldPosition()-position;
    auto squared=std::fma(d.z,d.z,std::fma(d.x,d.x,d.y*d.y));
    return squared<=radius*radius?owner:std::optional<size_t>{};
}
}
