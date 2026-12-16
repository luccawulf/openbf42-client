// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "mod_extension.hpp"
#include "ai_plane_control.hpp"
#include "passive_vehicle_physics.hpp"
#include "vehicle_turret.hpp"

namespace bf {
inline AiPilotRouteHandler localBotPilotRoute(ModExtensionRuntime* runtime,const std::string& root){
    if(!runtime||!runtime->handles("botAircraftRoute"))return {};
    ModExtensionEvent select;
    select.strings={{"phase","select"},{"root",root}};
    const auto selection=runtime->dispatch("botAircraftRoute",select);
    if(selection.size()!=1||selection.front().strings.count("op")==0||
        selection.front().strings.at("op")!="controlBotAircraft")return {};
    std::array<float,3> lookAhead{};
    for(size_t i=0;i<lookAhead.size();++i){
        const auto sample=selection.front().numbers.find("lookAhead"+std::to_string(i+1));
        if(sample==selection.front().numbers.end())continue;
        if(!std::isfinite(sample->second)||sample->second<0||sample->second>60)return {};
        lookAhead[i]=float(sample->second);
    }
    return [runtime,root,lookAhead](const AiPilotRoute& route)->std::optional<AiPilotRouteInput>{
        const auto& f=route.frame;
        const auto right=f.pose.columns[0].xyz,up=f.pose.columns[1].xyz,forward=f.pose.columns[2].xyz;
        const auto position=f.pose.columns[3].xyz;
        ModExtensionEvent event;
        event.strings={{"phase",route.aiming?"aim":"waypoint"},{"root",root}};
        event.numbers={{"clearance",route.heightAboveSurface},{"airborne",route.airborne},
            {"x",position.x},{"y",position.y},{"z",position.z},
            {"targetX",route.destination.x},{"targetY",route.destination.y},{"targetZ",route.destination.z},
            {"speed",f.speed},{"spinX",f.angularVelocity.x},{"spinY",f.angularVelocity.y},{"spinZ",f.angularVelocity.z},
            {"vx",f.velocity.x},{"vy",f.velocity.y},{"vz",f.velocity.z},
            {"upX",up.x},{"upY",up.y},{"upZ",up.z},
            {"rightX",right.x},{"rightY",right.y},{"rightZ",right.z},
            {"forwardX",forward.x},{"forwardY",forward.y},{"forwardZ",forward.z}};
        {
            const float square=simd_length_squared(f.velocity);
            V3 direction{};
            if(square>=std::numeric_limits<float>::epsilon())
                direction=std::abs(square-1)<std::numeric_limits<float>::epsilon()?f.velocity:simd_normalize(f.velocity);
            for(size_t i=0;i<lookAhead.size();++i)if(lookAhead[i]>0){
                const V3 sample=position+(direction+forward)*lookAhead[i]*f.speed;
                event.numbers["clearanceAhead"+std::to_string(i+1)]=originalAiPilotAltitude(sample,route.terrain);
            }
        }
        const auto commands=runtime->dispatch("botAircraftRoute",event);
        if(commands.size()!=1)return {};
        const auto& command=commands.front();
        const auto op=command.strings.find("op");
        if(op==command.strings.end())return {};
        const auto& n=command.numbers;
        auto airborne=n.find("airborne");
        if(airborne==n.end()||(airborne->second!=0&&airborne->second!=1))return {};
        if(op->second=="routeWaypoint"){
            for(const auto* key:{"x","y","z"}){
                const auto i=n.find(key);
                if(i==n.end()||!std::isfinite(float(i->second)))return {};
            }
            AiPilotRouteInput result;
            result.airborne=bool(airborne->second);
            result.waypoint=V3{float(n.at("x")),float(n.at("y")),float(n.at("z"))};
            return result;
        }
        if(op->second!="pilotAxes")return {};
        for(const auto* key:{"throttle","pitch","roll","yaw"}){
            const auto value=n.find(key);
            const double limit=route.aiming?16:1;
            if(value==n.end()||!std::isfinite(value->second)||std::abs(value->second)>limit)return {};
        }
        return AiPilotRouteInput{float(n.at("throttle")),float(n.at("pitch")),float(n.at("roll")),
            float(n.at("yaw")),bool(n.at("airborne")),{}};
    };
}

inline void applyLocalAircraftControlExtension(ModExtensionRuntime* runtime,const VehicleDynamics& vehicle,
        VehicleTurretInput& input,uint8_t enabled,float seconds){
    if(!runtime||!runtime->handles("vehicleForces")||!enabled)return;
    const auto& body=vehicle.body;
    const auto& axes=vehicle.graph.nodes.front()->object.worldTransform().columns;
    const auto spin=body.angular.velocity;
    bf::ModExtensionEvent sample;
    sample.strings["phase"]="control";
    sample.strings["root"]=vehicle.graph.model.nodes.front().name;
    const auto* aircraft=dynamic_cast<const PassiveVehiclePhysics*>(&vehicle);
    sample.numbers={{"hover",aircraft&&aircraft->hoverMode?1.:0.},{"pilot",1},{"seconds",seconds},{"pitch",input.pitch},{"roll",input.roll},{"yaw",input.yaw},
        {"throttle",input.throttle},{"spinRight",simd_dot(spin,axes[0].xyz)},{"spinUp",simd_dot(spin,axes[1].xyz)},
        {"spinForward",simd_dot(spin,axes[2].xyz)},{"upY",axes[1].y},{"verticalSpeed",body.linear.velocity.y},
        {"verticalAcceleration",body.linear.acceleration.y},{"gravity",vehicle.parameters.gravity},
        {"gravityModifier",vehicle.parameters.gravityModifier}};
    for(const auto& command:runtime->dispatch("vehicleForces",sample)){
        auto op=command.strings.find("op");
        if(op==command.strings.end()||op->second!="aircraftInput")continue;
        const auto copy=[&](unsigned bit,const char* key,float& dest){
            const auto it=command.numbers.find(key);
            if((enabled&(1u<<bit))&&it!=command.numbers.end()&&std::isfinite(it->second)&&std::abs(it->second)<=1)
                dest=float(it->second);
        };
        copy(0,"yaw",input.yaw);copy(1,"pitch",input.pitch);copy(2,"roll",input.roll);copy(3,"throttle",input.throttle);
    }
}

inline PassiveVehiclePhysics::PropellerFactory localPropellerFactory(ModExtensionRuntime* runtime){
    if(!runtime||!runtime->handles("vehicleForces"))return {};
    return [runtime](PassiveVehiclePhysics& aircraft)->PassiveVehiclePhysics::PropellerStep{
        const auto& model=aircraft.graph.model;
        auto& visuals=aircraft.engineVisuals;
        ModExtensionEvent equipment;
        equipment.strings={{"phase","equipment"},{"root",model.nodes.front().name}};
        for(const auto& cmd:runtime->dispatch("vehicleForces",equipment)){
            auto op=cmd.strings.find("op");
            if(op==cmd.strings.end()||op->second!="pilotSystems")continue;
            auto& systems=aircraft.pilotSystems;
            systems.ejectionSeat=cmd.numbers.count("ejectionSeat")&&cmd.numbers.at("ejectionSeat")==1;
            if(auto h=cmd.numbers.find("warningHeight");h!=cmd.numbers.end()&&h->second>0&&h->second<=500)
                systems.warningHeight=float(h->second);
            auto descent=cmd.numbers.find("wreckDescent"),rate=cmd.numbers.find("wreckTurnRate");
            if(descent!=cmd.numbers.end()&&rate!=cmd.numbers.end()&&descent->second>0&&descent->second<90&&rate->second>0&&rate->second<=90){
                systems.wreckDescent=float(descent->second);systems.wreckTurnRate=float(rate->second);
            }
            if(auto e=cmd.strings.find("exhaustEffect");e!=cmd.strings.end())systems.exhaustEffect=canonical(e->second);
            if(auto e=cmd.strings.find("cruiseEngine");e!=cmd.strings.end())
                for(size_t i=0;i<model.nodes.size();++i)
                    if(model.nodes[i].type=="engine"&&model.nodes[i].name==canonical(e->second))systems.cruiseEngine=i;
        }
        ModExtensionEvent request;
        request.strings={{"phase","selectPropellers"},{"root",model.nodes.front().name}};
        request.numbers["canBindPropellerVisual"]=1;
        const auto selected=runtime->dispatch("vehicleForces",request);
        if(selected.empty()||selected.front().strings.find("op")==selected.front().strings.end()||
            selected.front().strings.at("op")!="replacePropellers")return {};
        struct RotorBinding {VehicleEngineVisual* visual;std::string rpm,degrees;};
        std::vector<RotorBinding> bindings;
        std::set<std::string> boundEngines;
        for(size_t i=1;i<selected.size();++i){
            const auto& fields=selected[i].strings;
            const auto op=fields.find("op"),engine=fields.find("engine"),rpm=fields.find("rpm"),degrees=fields.find("degrees");
            if(op==fields.end()||op->second!="bindPropellerVisual"||engine==fields.end()||rpm==fields.end()||degrees==fields.end())return {};
            const auto name=canonical(engine->second);
            if(!boundEngines.insert(name).second)return {};
            const auto start=bindings.size();
            for(auto& visual:visuals.engines)if(model.nodes.at(visual.engineNode).name==name)
                bindings.push_back({&visual,rpm->second,degrees->second});
            if(bindings.size()==start)return {};
        }
        for(const auto& binding:bindings)binding.visual->modDriven=true;
        return [runtime,bindings=std::move(bindings),state=ModExtensionEvent{},generation=uint64_t(0)](const PassiveVehiclePhysics& flight,const VehicleTurretInput& pilot,
                bool running,float water,float seconds) mutable -> std::optional<std::vector<PassiveVehicleForce>> {
            const auto& pose=flight.graph.nodes.front()->object.worldTransform();
            const V3 origin=pose.columns[3].xyz;
            const bool switching=generation!=flight.hoverGeneration;
            generation=flight.hoverGeneration;
            ModExtensionEvent event=switching?ModExtensionEvent{}:state;
            if(switching&&flight.pilotSystems.cruiseEngine)
                event.numbers["initialPower"]=std::clamp(double(flight.engineState(*flight.pilotSystems.cruiseEngine).rpm),0.,1.);
            event.strings={{"phase","propellers"},{"root",flight.graph.model.nodes.front().name}};
            auto& n=event.numbers;
            n["seconds"]=seconds;n["running"]=running;n["water"]=water;n["height"]=origin.y;
            n["pitch"]=pilot.pitch;n["yaw"]=pilot.yaw;n["roll"]=pilot.roll;n["throttle"]=pilot.throttle;
            n["verticalSpeed"]=flight.body.linear.velocity.y;
            const V3 velocity=flight.body.linear.velocity,spin=flight.body.angular.velocity;
            for(unsigned i=0;i<3;++i){
                const std::string suffix(1,"XYZ"[i]);const V3 axis=pose.columns[i].xyz;
                n["vel"+suffix]=simd_dot(velocity,axis);n["spin"+suffix]=simd_dot(spin,axis);
                n["up"+suffix]=axis.y;
            }
            const auto commands=runtime->dispatch("vehicleForces",event);
            std::vector<PassiveVehicleForce> forces;
            std::optional<ModExtensionEvent> next;
            for(const auto& command:commands){
                const auto kind=command.strings.find("op");if(kind==command.strings.end())return {};
                if(kind->second=="propellerState"){if(next)return {};next=command;continue;}
                if(kind->second!="forceAtPoint")return {};
                const auto value=[&](const char* key){
                    auto it=command.numbers.find(key);return it!=command.numbers.end()?float(it->second):NAN;
                };
                const V3 arm{value("x"),value("y"),value("z")},force{value("fx"),value("fy"),value("fz")};
                if(!simd::all(simd::isfinite(arm))||!simd::all(simd::isfinite(force)))return {};
                const auto transform=[&](V3 v){return pose.columns[0].xyz*v.x+pose.columns[1].xyz*v.y+pose.columns[2].xyz*v.z;};
                forces.push_back({origin+transform(arm),transform(force),true,false});
            }
            if(!next)return {};
            // Validate the complete frame before changing any retained blade phases.
            for(const auto& binding:bindings){
                const auto rpm=next->numbers.find(binding.rpm),degrees=next->numbers.find(binding.degrees);
                if(rpm==next->numbers.end()||degrees==next->numbers.end()||
                   !std::isfinite(float(rpm->second))||!std::isfinite(float(degrees->second)))return {};
            }
            for(const auto& binding:bindings)
                binding.visual->update(float(next->numbers.at(binding.rpm)),float(next->numbers.at(binding.degrees)));
            state.numbers=std::move(next->numbers);return forces;
        };
    };
}
}
