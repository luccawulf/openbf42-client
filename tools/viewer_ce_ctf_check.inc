// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_CE_CTF")){
    bf::demand(active->eagleCtf&&active->eagleCtf->playing&&active->frontMatchSettings->eagleCaptureTheFlag,
        "Host did not start the authored Capture the Flag mode");
    bf::demand(frontLevels.size()==7,"Host must list the seven multiplayer levels in capture mode");
    for(const auto& level:frontLevels)bf::demand(bf::canonical(level.archive.stem().string()).rfind("ce_",0)==0,
        "Non-CE level appeared in the map selector");
    auto& flags=*active->eagleCtf;auto& own=flags.flags[team];auto& enemy=flags.flags[3-team];
    const auto score=[&]{return active->personalScores.player(world.playerState().id)->current.total;};
    const auto startPose=soldier.state().object.worldTransform();
    const auto visit=[&](const bf::GeometryBounds& bounds){
        auto pose=startPose;pose.columns[3].xyz=(bounds.minimum+bounds.maximum)*.5f;soldier.relocateLiving(pose);advance();
    };
    for(int side:{1,2}){
        const auto& flag=flags.flags[side];const auto* wave=flags.wave(flag.instance);
        bf::demand(wave&&wave->frames.size()==10&&wave->seconds==1.5f,"Missing installed FLAG.ANM range");
        const auto& mesh=active->scene.meshes.at(active->scene.instances[flag.instance].mesh);
        auto initialWave=*wave;initialWave.reset(0);auto nextWave=initialWave;nextWave.advance(17);
        bool changed=false;
        for(size_t i=0;i<mesh.parts.size();++i){
            auto a=mesh.parts[i],b=a;initialWave.sample(a,i);nextWave.sample(b,i);
            for(size_t row=0;row<a.vertices.size();++row)
                changed|=simd_distance(a.vertices[row].position,b.vertices[row].position)>.02f;
        }
        bf::demand(changed,"Flag cloth did not move through its authored poses");
    }
    const int initial=score();const auto initialTickets=world.conquestState()->tickets();
    visit(own.base);bf::demand(score()==initial&&!flags.hidden(own.instance),"Friendly flag granted pickup");
    visit(enemy.trigger);
    bf::demand(enemy.carrier==world.playerState().id&&flags.hidden(enemy.instance)&&score()==initial+5,
        "Flag pickup did not transfer the world object or award five points");
    const auto allIcons=flags.mapIcons;
    std::set<std::pair<int,bool>> iconStates;
    for(const auto& icon:allIcons){
        bf::demand(icon.sprite[4]>0&&icon.sprite[5]>0,"Missing flag marker sprite dimensions");
        iconStates.emplace(icon.team,icon.followsFlag);
    }
    bf::demand(iconStates.size()==4&&allIcons.size()==4,"Expected both bases and both carried flags from MOBJS");
    auto midway=startPose;midway.columns[3].xyz=(own.base.minimum+enemy.base.maximum)*.5f;
    soldier.relocateLiving(midway);advance();
    const auto mapPicture=[&](NSString* suffix){
        active->eagleMapHeld=true;NSString* file=[output.stringByDeletingPathExtension stringByAppendingString:suffix];
        [active snapshot:file width:960 height:640];active->eagleMapHeld=false;
        return [[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:file]];
    };
    const auto all=mapPicture(@"-ce-carried-flag.png");
    flags.mapIcons.erase(std::remove_if(flags.mapIcons.begin(),flags.mapIcons.end(),[&](const auto& icon){
        return icon.followsFlag&&icon.team!=team;
    }),flags.mapIcons.end());
    const auto noCarrier=mapPicture(@"-ce-fixed-flags.png");flags.mapIcons=allIcons;
    const auto spot=bf::UiViewport(960,640).project(active->eagleHud->mapPoint(world.controlledObjectWorld(soldier).columns[3].xyz)*1.25f);
    unsigned changed=0;
    for(int y=std::max(0,int(spot.y)-38);y<std::min(640,int(spot.y)+38);++y)
        for(int x=std::max(0,int(spot.x)-38);x<std::min(960,int(spot.x)+38);++x)
            changed+=std::memcmp(all.bitmapData+y*all.bytesPerRow+x*4,noCarrier.bitmapData+y*noCarrier.bytesPerRow+x*4,3)!=0;
    bf::demand(changed>4,"Carried flag did not visibly follow the player on the Tab map");
    const int rival=world.playerState().id+100;
    const auto stolen=flags.update(rival,3-team,true,true,own.trigger);bf::demand(bool(stolen),"Rival failed to take flag");
    visit(own.base);bf::demand(enemy.carrier==world.playerState().id&&score()==initial+5,"Scored while own flag was absent");
    const auto returned=flags.update(rival,3-team,false,true,{});bf::demand(returned&&returned->action==bf::EagleCtf::Action::Return,"Rival death failed to return the flag");
    visit(own.base);
    if(enemy.carrier>=0||flags.hidden(enemy.instance)||score()!=initial+enemy.takeScore+enemy.captureScore){
        const auto pos=soldier.state().object.worldPosition();
        std::ostringstream error;error<<"CE home capture failed on "<<map<<", carrier "<<enemy.carrier<<", score "<<score()
            <<", soldier "<<pos.x<<','<<pos.y<<','<<pos.z<<", base Y "<<own.base.minimum.y<<".."<<own.base.maximum.y
            <<", ground "<<active->terrain.heightAt(pos.x,pos.z);
        throw std::runtime_error(error.str());
    }
    visit(enemy.trigger);bf::demand(enemy.carrier==world.playerState().id,"Second enemy flag pickup failed");
    bf::demand(world.suicide(soldier),"Flag carrier could not be killed");advance();
    bf::demand(enemy.carrier<0&&!flags.hidden(enemy.instance)&&world.conquestState()->tickets()==initialTickets,
        "Carrier death did not restore the original flag or consumed a conquest ticket");
    for(unsigned i=0;i<75&&!world.playerState().alive;++i)advance();
    bf::demand(world.playerState().alive,"Flag carrier did not respawn");
    if(std::getenv("OPENBF42_AUDIT_CE_CAPPED_ROUND")){
        auto limits=flags;limits.objectivePoints={};limits.fragLimit=0;limits.scoreLimit=0;limits.timeLimitMinutes=1;
        std::array<bf::PlayerScoreTotals,3> totals{};
        bf::demand(!limits.roundResult(totals,2183)&&limits.roundResult(totals,2184)==0,"CE timer failed at a tied score");
        totals[team].count[bf::PlayerScoreTotals::Kills]=2;
        limits.fragLimit=2;
        bf::demand(limits.roundResult(totals,0)==team,"CE team frag limit failed");
        limits.fragLimit=0;totals[team].count[bf::PlayerScoreTotals::Deaths]=7;
        bf::demand(limits.roundResult(totals,2184)==3-team,"CE timed result missed three points per frag minus deaths");
        const auto originalScore=flags.scoreLimit;
        flags.scoreLimit=1;advance();flags.scoreLimit=originalScore;
        bf::demand(world.conquestState()->winner()==team,"CE score limit did not end hosted round for flag carrier's team");
        std::cout<<"PASS CE team score limit ended the hosted round"<<std::endl;
    }
    std::cout<<"PASS CE Capture the Flag: seven authored matches, team selection, take +5, friendly flag gate, capture +20, death and return"<<std::endl;
}
