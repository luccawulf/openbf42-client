// SPDX-License-Identifier: GPL-3.0-or-later
if(const char* map=std::getenv("OPENBF42_AUDIT_CTF")){
    if(const char* mod=std::getenv("OPENBF42_AUDIT_FRONT_MOD"))selectMod(mod);
    click("MainNavigationMultiplayer");click("CreateGameNavigation");
    listRow("Host/Create/GameTypeList",2);
    chooseLevel("Host/Create/LevelsList",bf::canonical(map));
    edit("Host/Create/ScoreLimit",@"1");edit("Host/Create/GameStartDelay",@"0");
    click("Host/Create/AddLevel");capture(@"ctf-create");click("Host/Lan/HostLanGame");
    bf::demand(frontLevelReady&&frontNext,("CTF map failed to load: "+frontError).c_str());
    click("InfoMenu/DeActivateInfoMenu");auto active=self.renderer;
    bf::demand(!frontMenu&&active->localCtf&&active->spawnMenu.visible&&active->frontMatchSettings->scoreLimit==1,
               "CTF game settings or deployment unavailable");
    auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
    const auto& player=world.playerState();auto groups=world.spawnMenuGroups();
    const auto spawn=std::find_if(groups.begin(),groups.end(),[&](const auto& g){return g.active&&g.team==player.team;});
    bf::demand(spawn!=groups.end()&&world.chooseSpawnGroup(spawn->id),"CTF lacks active deployment");
    const auto tick=[&]{
        world.step(soldier,{});[active updateSpawnMenu:1.f/30];[active finishMenuFrame];
        world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
        [active updateConquestFlags:1.f/30];
    };
    for(unsigned i=0;i<2000&&(!player.alive||world.serverGameStatus()!=1);++i)tick();
    bf::demand(player.alive&&world.serverGameStatus()==1,"CTF never reached live play");
    if(active->spawnMenu.visible)[active menuEnter];
    for(unsigned i=0;i<24;++i)tick();
    bf::demand(!active->spawnMenu.visible,"Deployment screen did not close");
    const auto& flags=active->localCtf->bases();
    bf::demand(active->ctfDraws.size()==flags.size()*2,"Missing CTF pole or banner");
    for(const auto& draw:active->ctfDraws)bf::demand(!draw.parts.empty(),"CTF object has no drawable mesh");
    auto visit=[&](int team){
        auto base=std::find_if(flags.begin(),flags.end(),[&](const auto& b){return b.team==team;});
        bf::demand(base!=flags.end(),"Missing CTF flag placement");
        auto pose=base->pole;auto& point=pose.columns[3];point.z-=1.75f;
        point.y=active->terrain.facetedCollisionSurfaceAt(point.x,point.z).height+1;
        soldier.relocateLiving(pose);tick();
    };
    active->gameplayMap.fullscreen=true;[active updateSpawnMenu:1];[active updateRadioMenu:0];
    capture(@"ctf-map");
    active->gameplayMap.fullscreen=false;[active updateSpawnMenu:1];[active updateRadioMenu:0];
    const auto target=flags.front().pole.columns[3].xyz;
    active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(target+bf::V3{7,6,-11},target+bf::V3{0,5,0}));
    capture(@"ctf-home");active->snapshotCamera.reset();
    visit(3-player.team);
    bf::demand(active->localCtf->carriedBy(player.id)==3-player.team,"CTF soldier did not take enemy flag");
    capture(@"ctf-carrier");visit(player.team);
    const auto& team=active->personalScores.teamCurrent()[player.team];
    bf::demand(active->localCtf->carriedBy(player.id)==0&&team.count[bf::PlayerScoreTotals::FlagCaptures]==1&&
               world.conquestState()->winner()==player.team,"CTF capture did not award the winning point");
    tick();
    std::cout<<"PASS "<<map<<" CTF host selection, placement, deployment, rendered poles and banners, steal, capture and round end"<<std::endl;
    return;
}
