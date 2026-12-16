// SPDX-License-Identifier: GPL-3.0-or-later
- (void)presentFlagAction:(bf::CaptureTheFlag::Action)action playerName:(const std::string&)name
    team:(int)team localTeam:(int)localTeam {
    if(team!=1&&team!=2)return;
    // GamePlay::captureTheFlag (0x447ae4) addresses paired team patches
    // in ctf.ssc. Dropping a flag sends only a text message.
    using Action=bf::CaptureTheFlag::Action;
    const char* text=action==Action::Stole?"STOLE_THE_FLAG":action==Action::Captured?"CAPTURED_THE_FLAG":
        action==Action::Returned?"RETURNED_THE_FLAG":"DROPPED_THE_FLAG";
    conquestMessages.gameInfo("["+bf::menuUTF8(lexicon.at(team==1?"TEAM_CHAT_AXIS":"TEAM_CHAT_ALLIES"))+"] "+
        name+" "+bf::menuUTF8(lexicon.at(text)),team);
    const auto performance=ctfSounds.find(localTeam);
    if(action!=Action::Dropped&&performance!=ctfSounds.end()&&vehicleAudio){
        bf::GameplaySoundEvent sound;sound.owner=(uint64_t(4)<<60)+7;
        sound.performance=performance->second;sound.attachToListener=true;
        sound.patches={unsigned(action)*2+unsigned(team-1)};
        vehicleAudio->sound(sound);
    }
}
- (void)configureCaptureTheFlag {
    ctfDraws.clear();localCtf.reset();
    if(!conquestCatalog.captureTheFlag)return;
    localCtf.emplace(conquestCatalog,vehicleModels);
    for(const auto& base:localCtf->bases())for(const auto& name:{base.name,base.flag}){
        ConquestFlagDraw draw;
        draw.model=std::make_unique<bf::ConquestFlagModel>(*modelAssets,vehicleModels,name,landAnimations.definitions);
        ctfDraws.push_back(std::move(draw));
    }
    // Run once per game step in the host's existing pickup phase. The
    // pregame, post-round and paused clocks never advance a dropped flag.
    jeepWorld->updateMapCollectibles=[owner=(__bridge void*)self,prior=std::move(jeepWorld->updateMapCollectibles),
        lastTime=0.,actors=std::vector<bf::CaptureTheFlag::Actor>{}](bf::SoldierPreview& soldier,double time)mutable{
        if(prior)prior(soldier,time);
        Renderer* r=(__bridge Renderer*)owner;
        auto& world=*r->jeepWorld;const auto& local=world.playerState();
        const bool alive=local.alive&&!soldier.dead()&&!soldier.removed();
        actors.clear();
        actors.push_back({local.id,local.team,alive,!world.driving()&&!soldier.seated(),
            alive&&world.driving()?world.controlledObjectWorld(soldier):soldier.state().object.worldTransform()});
        for(const auto* owner:world.hostedDamagePlayers){
            if(!owner||owner->player.id==local.id)continue;
            auto* body=owner->soldier();if(!body)continue;
            auto* object=owner->controlledObject();if(!object)object=&body->state().object;
            actors.push_back({owner->player.id,owner->player.team,owner->player.alive&&!body->dead()&&!body->removed(),
                object==&body->state().object&&!body->seated(),object->worldTransform()});
        }
        auto events=r->localCtf->update(float(time-lastTime),actors,[r](float x,float z){
            return r->terrain.facetedCollisionSurfaceAt(x,z).height;
        });
        lastTime=time;
        for(const auto& event:events){
            using Action=bf::CaptureTheFlag::Action;
            auto* record=r->personalScores.player(event.player);
            if(!record)continue;
            if(event.action!=Action::Dropped)
                r->personalScores.event(event.player,event.action==Action::Captured?bf::PlayerScoreEvent::FlagCapture:
                    event.action==Action::Stole?bf::PlayerScoreEvent::Attack:bf::PlayerScoreEvent::Defence,1);
            [r presentFlagAction:event.action playerName:record->name team:event.team localTeam:local.team];
        }
        const auto& team=r->personalScores.teamCurrent();
        std::array<int,3> captures{},points{};
        for(int t:{1,2}){
            captures[t]=team[t].count[bf::PlayerScoreTotals::FlagCaptures];
            points[t]=team[t].total;
        }
        world.conquestState()->updateCaptureScore(captures,points,r->frontMatchSettings->scoreLimit,time);
    };
}
