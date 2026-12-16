// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "conquest.hpp"
#include "vehicle_model.hpp"
#include <functional>

namespace bf {
class CaptureTheFlag {
public:
    struct Actor {
        int id,team;
        bool alive,onFoot;
        M4 pose;
    };
    enum class Action {Stole,Captured,Returned,Dropped};
    struct Event {Action action;int player,team;};
    struct Base {
        enum class State {Home,Carried,Dropped};
        std::string name,flag;
        int team=0,carrier=-1;
        float radius=0,flagRadius=0,returnDelay=0,remaining=0;
        M4 pole,home,world;
        State state=State::Home;
        void restore();
    };
    CaptureTheFlag(const ConquestCatalog&,const VehicleModels&);
    const std::vector<Base>& bases() const{return bases_;}
    int carriedBy(int id)const;
    std::vector<Event> update(float seconds,const std::vector<Actor>&,
                              const std::function<float(float,float)>& ground);
private:
    std::vector<Base> bases_;
};
}
