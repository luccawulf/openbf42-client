// SPDX-License-Identifier: GPL-3.0-or-later
#include "conquest_feedback.hpp"
#include <cmath>
namespace bf {
std::array<bool,3> conquestMapTicketBlink(const ConquestState& state,
    const std::vector<ConquestPlayer>& players,const std::vector<ConquestSpawnGroupInput>& groups,
    bool spawnInterface) {
    std::array<uint32_t,3> area={0,0,0};
    for(size_t n=0;n<state.points().size();++n) {
        const auto& p=state.points()[n];
        if(p.enabled&&(p.team==1||p.team==2))area[p.team]+=state.catalog().points[n].areaValue[p.team];
    }
    std::array<bool,3> result={false,int32_t(area[2])>=100,int32_t(area[1])>=100};
    if(spawnInterface) {
        std::array<bool,3> alive={false,false,false};
        for(const auto& p:players)if(p.alive&&!alive[1]&&!alive[2]&&(p.team==1||p.team==2))alive[p.team]=true;
        const auto available=conquestAvailability(groups,{});
        for(int t:{1,2})if(!alive[t]&&!available[t].groups)result[t]=true;
    }
    return result;
}
bool conquestNearControlPoint(const ConquestPlayer& player,const ConquestControlPointDefinition& definition,
                             int currentTeam,simd::float3 pointPosition) {
    if(!player.alive||player.team==currentTeam||definition.unableToChangeTeam)return false;
    const auto d=player.controlledPosition-pointPosition;
    // Vec3 distance 0x8c33d8: rounded Y square, fused X/Z and an inclusive radius.
    const float squared=std::fma(d.z,d.z,std::fma(d.x,d.x,d.y*d.y));
    return float(std::sqrt(double(squared)))<=definition.radius;
}
bool conquestNearbyCapturableFlag(const ConquestState& state,const ConquestPlayer* player) {
    if(!player||!player->alive)return false;
    for(size_t n=0;n<state.points().size();++n) {
        const auto& definition=state.catalog().points[n];
        if(conquestNearControlPoint(*player,definition,state.points()[n].team,definition.position))return true;
    }
    return false;
}
std::optional<unsigned> conquestCaptureSound(const ConquestControlEvent& event,
    const ConquestFeedbackContext& c) {
    if(!event.teamChanged||event.previousTeam==-1||!c.playing||!c.localPlayer||!c.audioEnabled)return {};
    if(event.team==c.localTeam)return 0;
    if(event.previousTeam==c.localTeam)return 1;
    return {};
}
void ConquestFeedback::setBlink(int team,bool value,const ConquestFeedbackContext& c,ConquestFeedbackOutput& out) {
    if(c.menuSuppressed){blink_[team]=false;return;}
    if(!c.localPlayer)return;
    // This component is Conquest (game mode2); original also admits4/5.
    blink_[team]=value;
    if(c.localTeam!=team)return;
    if(!value){casualtiesAnnounced=false;return;}
    if(!casualtiesAnnounced&&c.audioEnabled){out.gameplayPatches.push_back(2);casualtiesAnnounced=true;}
}
ConquestFeedbackOutput ConquestFeedback::mapPaint(const std::array<bool,3>& values,const ConquestFeedbackContext& c) {
    ConquestFeedbackOutput out;setBlink(1,values[1],c,out);setBlink(2,values[2],c,out);return out;
}
ConquestFeedbackOutput ConquestFeedback::updateScore(const ConquestState& state,const ConquestFeedbackContext& c) {
    ConquestFeedbackOutput out;
    if(state.catalog().captureTheFlag)return out;
    if(c.menuSuppressed){out.heartbeat=ConquestFeedbackOutput::Heartbeat::Stop;return out;}
    if(!c.playing||!c.localPlayer||(c.localTeam!=1&&c.localTeam!=2))return out;
    // Game::getNumberOfTickets returns the authored unsigned total, not the
    // capacity/ratio-scaled restart score. Original converts both to float.
    const float ratio=float(state.tickets()[c.localTeam])/float(state.catalog().settings.authoredTickets[c.localTeam]);
    const double r=ratio;
    if(r<=.2&&r>.05) {
        if(!lowTicketsAnnounced&&c.audioEnabled){out.gameplayPatches.push_back(3);lowTicketsAnnounced=true;}
        out.heartbeat=ConquestFeedbackOutput::Heartbeat::Stop;
    } else if(r<=.05) {
        // The duplicate .05/.04 branch in the binary makes its .5 branch
        // unreachable. Preserve actual reachable .4,.6,.7,.8,1 values.
        float value=0;
        if(r<.05&&r>=.04)value=.4f;
        else if(r<.04&&r>=.03)value=.6f;
        else if(r<.03&&r>=.02)value=.7f;
        else if(r<.02&&r>=.01)value=.8f;
        else if(r<.01&&r>0)value=1;
        else {
            out.heartbeat=ConquestFeedbackOutput::Heartbeat::Stop;
            setBlink(2,false,c,out);setBlink(1,false,c,out);return out;
        }
        out.heartbeat=ConquestFeedbackOutput::Heartbeat::Play;
        out.heartbeatPitch=out.heartbeatVolume=value;
    } else {
        lowTicketsAnnounced=false;out.heartbeat=ConquestFeedbackOutput::Heartbeat::Stop;
    }
    return out;
}
}
