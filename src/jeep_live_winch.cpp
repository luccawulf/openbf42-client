// SPDX-License-Identifier: GPL-3.0-or-later
#include "jeep_live.hpp"
#include "gameplay_audio.hpp"
#include <cmath>
namespace bf {
namespace {
bool ownsWinch(const JeepLiveWorld& world,const VehicleWinch& w){
    return world.drivenModel()==w.model&&world.occupiedControlNode()==world.dynamics(w.model).graph.modelIndex.controlOwner(w.node);
}
bool isHook(const VehicleNode& n){
    // Imported BFV hooks retain their three authored properties on a
    // SimpleObject for compatibility with legacy hosted vehicle controllers.
    return n.type=="hook"||(n.type=="simpleobject"&&n.properties.count("hookwidth")&&
        n.properties.count("hooklength")&&n.properties.count("inputtorelease"));
}
}
const VehicleWinch* JeepLiveWorld::controlledWinch() const {
    for(const auto& w:winches_)if(ownsWinch(*this,w))return &w;
    return nullptr;
}
void JeepLiveWorld::updateWinches(const JeepLiveInput& in){
    constexpr float dt=1.f/30.f;
    while(winchModelsScanned<modelCount()){
        const auto model=winchModelsScanned++;
        const auto& nodes=modelDefinition(model).nodes;
        for(size_t n=0;n<nodes.size();++n){
            const auto& node=nodes[n];
            if(node.winchLink){
                VehicleWinch w;w.model=model;w.node=n;w.hookTime=node.scalar("hookuptime");
                w.maximum=node.scalar("nbrlinks")*node.winchLink->length;w.timeLeft=w.hookTime;
                if(w.maximum>0&&w.hookTime>0)winches_.push_back(std::move(w));
            }
            if(isHook(node))cargoHooks.push_back({model,n});
        }
    }
    for(auto& w:winches_){
        const auto& node=modelDefinition(w.model).nodes[w.node];const auto& link=*node.winchLink;
        const auto pose=modelWorld(w.model,w.node);
        const V3 anchor=pose.columns[3].xyz;
        auto sound=[&](unsigned patch,bool stop=false){
            if(!weaponSound||node.soundScripts.empty())return;
            GameplaySoundEvent event;event.owner=(uint64_t(13)<<60)|(uint64_t(w.model)<<16)|w.node;
            event.performance=node.soundScripts.front();event.pose=pose;event.position=anchor;
            event.patches={patch};event.stop=stop;weaponSound(event);
        };
        const bool carrierLive=!modelRemoved(w.model)&&!modelDestroyed(w.model);
        const bool controlled=carrierLive&&ownsWinch(*this,w);
        const bool pressed=controlled&&in.altFire;
        const bool extended=w.cargo?carrierLive&&!(pressed&&w.releasedSinceAttach):pressed;
        if(w.cargo){
            const auto cargo=*w.cargo;
            const bool cargoThrottle=drivenModel()==cargo.model&&occupiedControlNode()==0&&
                (in.soldier.forward!=0||in.landSea.throttle!=0);
            if(!extended||modelRemoved(cargo.model)||modelDestroyed(cargo.model)||cargoThrottle||w.overloaded){
                w.cargo.reset();w.overloaded=false;w.rehook=node.scalar("timebeforerehook");w.timeLeft=w.hookTime;
                sound(1);
            }
            w.releasedSinceAttach=!pressed;
        }
        w.rehook=std::max(0.f,w.rehook-dt);
        auto& carrier=dynamics(w.model);
        const auto prior=w.length;
        if(carrierLive){
            w.reel(anchor,carrier.body.linear.velocity,carrier.body.linear.acceleration,
                   node.scalar(extended?"dropspeed":"raisespeed"),dt,link.length,
                   unsigned(node.scalar("nbrlinks")),extended);
        }else{
            w.length=0;w.wire.clear();w.candidate.reset();
        }
        const bool moving=prior!=w.length;
        if(w.motor!=moving){sound(0,!moving);w.motor=moving;}
        const auto cargoAt=[&](WinchCargo c){return V3(modelWorld(c.model,c.node).columns[3].xyz);};
        auto ground=[&](V3 p){return terrain.facetedCollisionSurfaceAt(p.x,p.z).height;};
        std::optional<WinchLoad> load;
        if(w.cargo){
            const auto cargo=*w.cargo;
            auto& vehicle=dynamics(cargo.model);
            const auto& hook=modelDefinition(cargo.model).nodes[cargo.node];
            load.emplace(WinchLoad{vehicle.body,modelWorld(cargo.model,0),cargoAt(cargo),hook.relative.columns[3].y,
                                   hook.scalar("hookwidth"),hook.scalar("hooklength"),
                                   hook.properties.count("towingmass")?hook.scalar("towingmass"):vehicle.parameters.mass});
            vehicle.body.sleepiness=vehicle.parameters.framesBeforeSleep;
        }
        std::optional<WinchCargo> nearby;
        if(!load&&extended&&w.rehook==0&&!w.wire.empty()&&
           (node.scalar("hookupatfulllength")==0||w.wire.size()==unsigned(node.scalar("nbrlinks")))){
            for(const auto& hook:cargoHooks){
                if(hook.model==w.model||modelRemoved(hook.model)||modelDestroyed(hook.model))continue;
                bool used=false;
                for(const auto& other:winches_)if(other.cargo&&other.cargo->model==hook.model)used=true;
                if(used)continue;
                const auto& target=modelDefinition(hook.model).nodes[hook.node];
                if(simd_distance(cargoAt(hook),w.tip(link.length))<node.scalar("attachradius")+target.scalar("attachradius"))nearby=hook;
            }
        }
        if(!load){
            if(nearby&&w.candidate&&*nearby==*w.candidate){
                w.timeLeft=std::max(0.f,w.timeLeft-dt);
                if(w.timeLeft==0){
                    w.cargo=nearby;w.candidate.reset();w.releasedSinceAttach=false;
                    w.wire.front().linear.velocity=V3{0,0,0};sound(2);
                }
            }else{w.candidate=nearby;w.timeLeft=w.hookTime;}
        }
        const auto& mesh=vehicleCatalog.meshes.at(link.mesh);
        w.updateCable(anchor,carrier.body,carrier.parameters.mass,link,mesh.bounds.rescaled({1,1,1},link.scale),
                      node.scalar("stiffness"),node.scalar("maxtension"),carrier.parameters.gravity,dt,
                      load?&*load:nullptr,w.candidate?std::optional<V3>{cargoAt(*w.candidate)}:std::nullopt,ground);
    }
}
}
