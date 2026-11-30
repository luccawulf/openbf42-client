// SPDX-License-Identifier: GPL-3.0-or-later
static void auditAppKitWindowFocus(TerrainView* view) {
    auto* window = view.window;
    bf::demand(NSApp.delegate && window.delegate == (id)NSApp.delegate, "Startup lost its AppKit delegate");
    auto* r = view.renderer;
    bf::demand(bool(r->jeepWorld), "Window focus audit needs an active round");
    view.paused = YES;
    auto* other = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 150, 100)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    [window makeKeyAndOrderFront:nil];
    bf::demand(window.keyWindow && r->focused, "Game window did not gain focus");
    const auto start = r->jeepWorld->frames();
    r->keys.insert(13);
    [other makeKeyAndOrderFront:nil];
    bf::demand(other.keyWindow && !r->focused && r->keys.empty(), "Window switch did not release game input");
    auto* deadline = [NSDate dateWithTimeIntervalSinceNow:2];
    while (r->jeepWorld->frames() < start + 6 && deadline.timeIntervalSinceNow > 0)
        [NSRunLoop.mainRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.04]];
    bf::demand(r->jeepWorld->frames() >= start + 6 && r->previewProblem.empty(), "World stopped after window switch");
    [window makeKeyAndOrderFront:nil];
    [other orderOut:nil];
    bf::demand(window.keyWindow && r->focused, "Game did not receive the returning key-window notification");
    std::cout << "PASS AppKit key-window switch advanced the round with drawing paused and released held input" << std::endl;
}

static void auditRoundFocus(TerrainView* view, const char* mode) {
    Renderer* r = view.renderer;
    auto ticks = [&]() -> uint64_t {
        if (r->infantryEncounter) return r->infantryEncounter->frames();
        if (r->wakeRoster) return r->wakeRoster->ticks();
        return r->jeepWorld->frames();
    };
    r->keys.insert(13);
    r->primaryMouseHeld = true;
    r->previous = std::chrono::steady_clock::now();
    [view setGameFocused:NO];
    [view setGameFocused:NO];
    const auto before = ticks();
    NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:2];
    while (ticks() < before + 6 && deadline.timeIntervalSinceNow > 0)
        [NSRunLoop.mainRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.04]];
    const auto background = ticks();
    bf::demand(background >= before + 6 && r->keys.empty() && !r->primaryMouseHeld && r->previewProblem.empty(),
        "Unfocused round failed to advance without Metal or retained player input");
    r->previous = std::chrono::steady_clock::now() - std::chrono::milliseconds(100);
    [r drawInMTKView:view];
    bf::demand(ticks() == background, "Background draw advanced the world alongside its timer");
    [view setGameFocused:YES];
    [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.12]];
    bf::demand(ticks() == background, "Background driver continued after focus returned");
    [r drawInMTKView:view];
    bf::demand(ticks() > background && r->previewProblem.empty(), "Foreground driver failed to resume");
    std::cout << "PASS " << mode << " advanced " << background - before
              << " updates without drawing, released input and returned to the foreground clock" << std::endl;
}

static void auditHostedRound(Renderer* initial,NSString* prefix,const std::string& check){
    auto view=[[TerrainView alloc] initWithFrame:NSMakeRect(0,0,960,540) device:initial->device];
    view.paused=YES;view.renderer=initial;initial->focused=true;
    auto window=[[NSWindow alloc] initWithContentRect:view.bounds styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    window.contentView=view;
    [view bindDeploymentControls];[initial startDeployment];
    if(check=="--wake-round-focus-check"){
        bf::demand(!initial->wakeRoster, "Focus check must start in a botless round");
        auditRoundFocus(view, "Conquest");
    }
    NSMenu* gameMenu=[view gameMenu];
    auto joinItem=[gameMenu itemWithTitle:@"Join Wake Bot Round"];
    bf::demand(window.titlebarAccessoryViewControllers.count==0&&joinItem&&[view validateMenuItem:joinItem],
        "Wake deployment requires a menu launcher and a clear title bar");
    const bool checkRadio=check=="--wake-round-radio-check";
    const bool fullAxis=check=="--wake-round-full-axis-check";
    const bool full=check=="--wake-round-full-check"||fullAxis;
    if(fullAxis||check=="--wake-round-ship-yield-check")bf::demand(initial->jeepWorld->changeTeam(*initial->physicsPreview,1),"Axis selection before hosting failed");
    unsigned count=full?defaultWakeBotCount:2;
    if(check=="--wake-round-four-check")count=4;
    if(checkRadio||check=="--wake-round-eight-check")count=8;
    if(check=="--wake-round-twelve-check")count=12;
    const bool checkSpawns=check=="--wake-round-spawn-check";
    if(checkSpawns)count=8;
    // Seed overrides apply only to this command-line audit process.
    const char* seed=std::getenv("OPENBF42_AUDIT_SPAWN_SEED");
    hostedSpawnRandomState=seed?uint32_t(std::stoul(seed)):1;
    std::cout<<"Wake audit spawn seed "<<hostedSpawnRandomState<<std::endl;
    const bool larger=count>2;
    auto launchItem=count==defaultWakeBotCount?joinItem:[gameMenu itemWithTag:count];
    bf::demand(launchItem&&[view validateMenuItem:launchItem],"Missing Wake roster size in Game menu");
    [gameMenu performActionForItemAtIndex:[gameMenu indexOfItem:launchItem]];
    bf::demand([view validateMenuItem:joinItem]&&[joinItem.title isEqualToString:@"Restart Wake Bot Round"],"Game menu cannot restart the active round");
    Renderer* r=view.renderer;
    bf::demand(r!=initial&&r->rosterMode&&r->wakeRoster&&r->spawnMenu.visible,"Launcher failed to open hosted deployment");
    if(check=="--wake-round-complete-check"){
        // Wake permits a stalemate. Exercise the retail server's time-limit
        // result and Replay deterministically, without changing the playable map.
        r->conquestCatalog.settings.command("game.settimelimit","120");
        [r startDeployment];
    }
    auto& world=*r->jeepWorld;auto& human=*r->physicsPreview;auto& roster=*r->wakeRoster;
    bf::demand(roster.botCount()==count&&world.modelCount()==27,"Incorrect initial Wake co-op roster or placements");
    const int combatAuditTeam=check=="--wake-round-antitank-check"&&std::getenv("OPENBF42_AUDIT_CAPTURED_AXIS")?1:2;
    if(check=="--wake-round-antitank-check"||check=="--wake-round-grenade-check")for(size_t i=0;i<roster.botCount();++i)if(roster.bot(i).player.team==combatAuditTeam){
        for(const auto& group:world.spawnMenuGroups())if(group.active&&group.team==combatAuditTeam&&group.id>0){roster.bot(i).requestSpawn(group.id,check=="--wake-round-grenade-check"?0:2);break;}
    }
    std::array<unsigned,3> teamSizes{};
    for(size_t i=0;i<roster.botCount();++i)++teamSizes.at(roster.bot(i).player.team);
    if(full){
        bf::demand(world.playerState().team==(fullAxis?1:2),"Host discarded the selected team");
        ++teamSizes.at(world.playerState().team);
        bf::demand(teamSizes[1]==32&&teamSizes[2]==32,"Full Wake round must seat 32 players per side");
    }else bf::demand(teamSizes[1]==roster.botCount()/2&&teamSizes[2]==teamSizes[1],"Wake did not populate both bot teams evenly");
    auto checkTickets=[](const bf::JeepLiveWorld& active){
        const auto& tickets=active.conquestState()->tickets();
        bf::demand(tickets[1]==300&&tickets[2]==300,"Wake did not initialize both teams with 300 tickets");
    };
    checkTickets(world);
    for(auto* startingWorld:{initial->jeepWorld.get(),r->jeepWorld.get()})if(startingWorld)
        bf::demand(startingWorld->soldierInventory()&&!startingWorld->soldierInventory()->kit(),"Pre-spawn camera retained a temporary soldier kit");
    auto capture=[&](NSString* suffix){[r snapshot:[prefix stringByAppendingString:suffix] width:1280 height:720];};
    auto tab=[&](bool down){auto e=[NSEvent keyEventWithType:down?NSEventTypeKeyDown:NSEventTypeKeyUp location:NSZeroPoint
        modifierFlags:0 timestamp:0 windowNumber:window.windowNumber context:nil characters:@"\t" charactersIgnoringModifiers:@"\t" isARepeat:NO keyCode:48];
        [window sendEvent:e];};
    if(check=="--wake-round-scoreboard-check"){
        tab(true);[r menuEnter];bf::demand(r->scoreboardHeld&&r->spawnMenu.visible,"Tab dismissed deployment");
        tab(false);bf::demand(!r->scoreboardHeld&&r->spawnMenu.visible,"Deployment lost when Tab released");
    }
    auto deployAtBeach=[&](bool snapshot){
        [r updateSpawnMenu:1];
        const auto& points=r->conquestCatalog.points;
        auto beach=std::find_if(points.begin(),points.end(),[](const auto& p){return bf::canonical(p.name)=="the_beach";});
        bf::demand(beach!=points.end(),"Missing Wake co-op Landing Beach");
        auto groups=r->jeepWorld->spawnMenuGroups();
        auto group=std::find_if(groups.begin(),groups.end(),[&](const auto& g){return g.active&&(check=="--wake-round-ship-yield-check"||g.id==beach->spawnGroup)&&g.team==r->jeepWorld->playerState().team;});
        bf::demand(group!=groups.end(),"Friendly Landing Beach unavailable on deployment screen");
        [r menuClick:r->spawnMap.fullMapMarkerScreen(group->position) button:1];
        bf::demand(r->spawnMenu.chosenGroup==group->id,"Click did not select Landing Beach");
        if(snapshot)capture(@"-deploy.png");
        auto frame=[r menuFrame];
        auto done=std::find_if(frame.buttons.begin(),frame.buttons.end(),[](const auto& b){return b.action=="Kit/DoneSpawnInterface";});
        bf::demand(done!=frame.buttons.end(),"Missing Done control");
        auto rect=done->rectangle;
        [r menuClick:bf::V2{rect[0]+rect[2]*.5f,rect[1]+rect[3]*.5f} button:1];
        bf::demand(r->jeepWorld->playerState().requestedGroup==group->id&&!r->spawnMenu.visible,"Done failed to submit human spawn");
    };
    // Look up the active session each time; Replay replaces every world owner.
    auto step=[&](bf::JeepLiveInput input={}){
        auto& active=*r->jeepWorld;auto& soldier=*r->physicsPreview;auto& bots=*r->wakeRoster;
        try{active.step(soldier,input);}catch(const std::exception& e){throw std::runtime_error("Wake round tick "+std::to_string(bots.ticks()+1)+": "+e.what());}
        bots.updateDisplayFrame(1.f/30);
        bots.finishDisplayFrame(1.f/30);active.finishCameraFrame(1.f/30);
        soldier.finishAnimationFrame();active.finishSoldierWeaponFrame(1.f/30);
        [r updateSpawnMenu:1.f/30];
    };
    if(std::getenv("OPENBF42_AUDIT_NAMETAGS140")){
        deployAtBeach(false);
        auto playerFor=[&](int team)->const bf::SoldierPlayerOwner*{
            for(size_t i=0;i<roster.botCount();++i){
                if(roster.bot(i).player.team==team&&roster.bot(i).player.alive&&roster.bot(i).controlledObject())return &roster.bot(i);
            }
            return nullptr;
        };
        for(unsigned n=0;n<900&&(!playerFor(1)||!playerFor(2));++n)step();
        bf::demand(playerFor(1)&&playerFor(2),"Name-tag audit did not obtain two actual spawned bot owners");
        [r updateWakeRosterVisuals];[r updateSoldierModels];r->spawnMenu.visible=false;
        const auto* friendly=playerFor(world.playerState().team);const auto* enemy=playerFor(3-world.playerState().team);
        auto pointAt=[&](const bf::SoldierPlayerOwner& owner){
            const auto p=owner.controlledObject()->worldPosition();
            r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(p+bf::V3{4,2,-6},p+bf::V3{0,.8f,0}));
            r->nameTags=bf::PlayerNameTags{};r->nameTagElapsed=0;
        };
        pointAt(*friendly);capture(@"-friendly-name.png");bf::demand(r->nameTagDrawCount>0,"Friendly name absent without aim");
        pointAt(*enemy);capture(@"-enemy-hidden.png");const auto before=r->nameTagDrawCount;
        auto* hit=world.weaponProjectiles().nameTagTarget(*r->snapshotCamera,r->nameTagRanges.aim);
        bf::demand(hit&&&hit->root()==&enemy->controlledObject()->root(),"Enemy fixture did not intersect actual world collision target");
        r->nameTagElapsed=.1f;capture(@"-enemy-aimed.png");bf::demand(r->nameTagDrawCount>before,"Actual aimed enemy name did not appear");
        r->nameTags.update(.6f,world.playerState().id);capture(@"-enemy-faded.png");
        bf::demand(r->nameTagDrawCount==before,"Enemy name did not expire after aim retention");
        std::cout<<"PASS original name tags: spawned friendly, actual enemy collision ray, authored font and timed fade\n";
        r->snapshotCamera.reset();return;
    }
    if(full){
        std::set<int> ids{world.playerState().id};
        for(size_t i=0;i<count;++i)bf::demand(ids.insert(roster.bot(i).player.id).second,"Duplicate player ID in full roster");
        if(fullAxis){
            auto groups=world.spawnMenuGroups();
            auto group=std::find_if(groups.begin(),groups.end(),[](const auto& g){return g.active&&g.team==1;});
            bf::demand(group!=groups.end()&&world.chooseSpawnGroup(group->id),"No Axis deployment group");
        }else deployAtBeach(false);
        // The asset paints 21 rows per team. Collect both ends of the real
        // sorted lists to verify every connected bot can be seen on Tab.
        std::set<std::string> boardNames;
        tab(true);
        auto readNames=[&]{for(const auto& d:[r scoreboardFrame].draws)if(!d.text.empty())boardNames.insert(d.text);};
        readNames();r->scoreboardOffset={0,32,32};readNames();r->scoreboardOffset={};tab(false);
        for(size_t i=0;i<count;++i)bf::demand(boardNames.count(roster.botName(i)),"Full roster scoreboard cannot reach every bot");
        std::vector<bool> spawned(count);
        bool humanSpawned=false;
        std::set<std::string> vehicles;
        const auto initialModels=world.modelCount();
        std::map<const bf::ObjectNode*,size_t> modelByRoot;
        std::vector<std::optional<size_t>> previousHull(count);
        std::set<size_t> boardedBots,boardedHulls;
        unsigned entries=0,freshEntries=0;
        auto start=std::chrono::steady_clock::now();
        const char* ticks=std::getenv("OPENBF42_AUDIT_FULL_TICKS");
        const unsigned limit=ticks?unsigned(std::stoul(ticks)):1800;
        for(unsigned n=0;n<limit&&world.conquestState()->playing();++n){
            step();humanSpawned|=world.playerState().alive;
            for(size_t j=modelByRoot.size();j<world.modelCount();++j)
                modelByRoot.emplace(&world.dynamics(j).graph.nodes.front()->object,j);
            std::set<size_t> occupied;
            for(size_t i=0;i<count;++i){
                auto& bot=roster.bot(i);
                spawned[i]=spawned[i]||bot.player.alive;
                std::optional<size_t> hull;
                if(bot.player.alive&&bot.soldier()&&bot.soldier()->seated()&&bot.controlledObject()){
                    const auto found=modelByRoot.find(&bot.controlledObject()->root());
                    if(found!=modelByRoot.end()){
                        hull=found->second;occupied.insert(*hull);
                        vehicles.insert(world.modelDefinition(*hull).name);
                        if(hull!=previousHull[i]){
                            ++entries;if(*hull>=initialModels)++freshEntries;
                            boardedBots.insert(i);boardedHulls.insert(*hull);
                        }
                    }
                }
                previousHull[i]=hull;
            }
            if(limit>1800&&((n+1)%1800==0||n+1==limit||!world.conquestState()->playing())){
                std::cout<<"VEHICLE_WINDOW end="<<n+1<<" boardings="<<entries<<" bots="<<boardedBots.size()
                    <<" hulls="<<boardedHulls.size()<<" replacement_boardings="<<freshEntries
                    <<" occupied="<<occupied.size()<<" new_models="<<world.modelCount()-initialModels
                    <<" tickets="<<world.conquestState()->tickets()[1]<<","<<world.conquestState()->tickets()[2]<<std::endl;
                entries=freshEntries=0;boardedBots.clear();boardedHulls.clear();
            }
        }
        bf::demand(humanSpawned&&std::all_of(spawned.begin(),spawned.end(),[](bool seen){return seen;}),
            "Some members of the full round never deployed");
        bf::demand(roster.ticks()==limit||!world.conquestState()->playing(),"Full round stopped before completion");
        tab(true);capture(@"-scoreboard.png");tab(false);
        std::cout<<"PASS full round: "<<ids.size()<<" unique players, "<<teamSizes[1]<<" Axis, "<<teamSizes[2]
                 <<" Allies, all deployed; "<<roster.ticks()<<" updates in "
                 <<std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()<<"s; occupied";
        for(const auto& vehicle:vehicles)std::cout<<" "<<vehicle;
        std::cout<<std::endl;return;
    }
    if(check=="--wake-round-focus-check"){
        deployAtBeach(false);
        const auto spawnDeadline=roster.ticks()+uint64_t(std::ceil(std::max(0.f,world.playerState().remaining)*30.f))+90;
        while(!world.playerState().alive&&roster.ticks()<spawnDeadline)step();
        bf::demand(world.playerState().alive,"Background check requires a deployed player");
        auditRoundFocus(view, "co-op");
        view.renderer=initial;
        [view bindDeploymentControls];
        [initial startInfantryEncounter:bf::AiEncounterMode::PlayAllied];
        initial->encounterPaused=false;
        auditRoundFocus(view, "infantry encounter");
        return;
    }
    if(checkSpawns){
        auto firstWave=[&](bool joinNow){
            auto& active=*r->jeepWorld;auto& bots=*r->wakeRoster;
            if(joinNow)deployAtBeach(false);
            const auto delay=active.playerState().remaining;
            bf::demand(delay==1.f,"Playtest requires the selected one-second join delay");
            for(size_t i=0;i<bots.botCount();++i)
                bf::demand(bots.bot(i).player.remaining==delay,"Bot registered with a different join clock");
            std::vector<unsigned> arrivals(bots.botCount());
            std::vector<int> requested(bots.botCount());
            std::map<int,unsigned> deployments;
            unsigned humanAt=0,previousSpawn=0;
            while(bots.ticks()<180){
                for(size_t i=0;i<arrivals.size();++i)
                    if(!arrivals[i]&&bots.bot(i).player.requestedGroup>0)requested[i]=bots.bot(i).player.requestedGroup;
                step();
                auto record=[&](unsigned& arrival){
                    const auto tick=bots.ticks();
                    bf::demand(tick>=31&&tick%3==1&&(!previousSpawn||tick>=previousSpawn+3),
                        "Shared poll deployed players too early or too close together");
                    arrival=previousSpawn=tick;
                };
                if(!humanAt&&active.playerState().alive)record(humanAt);
                for(size_t i=0;i<arrivals.size();++i)
                    if(!arrivals[i]&&bots.bot(i).player.alive){
                        record(arrivals[i]);
                        if(requested[i]){
                            const auto& group=r->spawnCatalog.groups.at(requested[i]);
                            bf::demand(group.team==bots.bot(i).player.team&&!group.disableBots,"Opening bot chose an ineligible group");
                            ++deployments[group.id];
                        }
                    }
                if(std::all_of(arrivals.begin(),arrivals.end(),[](unsigned tick){return tick!=0;})){
                    if(humanAt)break;
                    if(active.playerState().requestedGroup==0)deployAtBeach(false);
                }
            }
            const auto [first,last]=std::minmax_element(arrivals.begin(),arrivals.end());
            std::cout<<"Bot spawn groups observed before deployment:";
            for(auto [group,number]:deployments)std::cout<<" "<<group<<" ("<<number<<")";
            std::cout<<std::endl;
            std::cout<<"Wake opening deployments: player "<<humanAt<<", bots "<<*first<<" through "<<*last<<std::endl;
            bf::demand(*first&&*last<=120&&humanAt&&(joinNow?humanAt==31:*last<humanAt),
                "Ready roster missed the shared opening polls or depended on human deployment");
        };
        firstWave(true);
        [view joinWakeRound:nil];r=view.renderer;
        firstWave(false);
        std::cout<<"PASS first deployments for immediate selection and selection after all bots spawn"<<std::endl;
        return;
    }
    deployAtBeach(true);
    if(checkRadio){
        for(unsigned n=0;n<900;++n)step();
        bf::demand(world.playerState().alive,"Radio check requires a deployed player");
        auto press=[&](unsigned short key){
            r->radioKeys.insert(key);[r sampleRadioInput];r->radioKeys.erase(key);[r sampleRadioInput];
        };
        // F3 F2: the command is broadcast to living teammates, including mounted ones.
        press(99);press(120);
        unsigned friendCount=0,enemyCount=0;
        bf::SoldierPreview* teammate=nullptr;
        for(size_t i=0;i<count;++i){
            const auto& bot=roster.bot(i);
            const bool friendAlive=bot.player.alive&&bot.player.team==world.playerState().team;
            bf::demand(roster.botRadioStrength(i,16)==(friendAlive?.8f:0.f),"Infantry spotted radio went to the wrong recipients");
            if(friendAlive){
                ++friendCount;
                if(!teammate&&bot.soldier()&&!bot.soldier()->seated())teammate=bot.soldier();
            }else if(bot.player.alive)++enemyCount;
        }
        bf::demand(teammate&&friendCount&&enemyCount,"Radio check lost its opposing teams");
        // Hold fire (F6 F3) is local speech. Place the sender near a live ally.
        const bf::V3 pos=teammate->state().object.worldPosition()+bf::V3{15,0,0};
        human.state().object.setPhysicsPosition(pos);
        press(97);press(99);
        unsigned nearby=0,outside=0;
        std::optional<size_t> recipient;
        for(size_t i=0;i<count;++i){
            const auto& bot=roster.bot(i);
            const bool friendly=bot.player.alive&&bot.player.team==world.playerState().team;
            auto* object=bot.controlledObject();
            const float distance=object?simd_distance(pos,object->worldPosition()):0.f;
            const float received=roster.botRadioStrength(i,38);
            if(friendly&&object&&distance<=70){
                bf::demand(distance>0&&std::abs(received-.8f*70.f/distance)<.001f,"Local Hold Fire strength or range changed");
                ++nearby;recipient=i;
            }else{
                bf::demand(received==0,"Local Hold Fire reached a distant or enemy bot");if(friendly)++outside;
            }
        }
        bf::demand(recipient.has_value(),"No nearby teammate heard local radio");
        const float heard=roster.botRadioStrength(*recipient,38);
        for(unsigned n=0;n<32;++n)step();
        bf::demand(roster.botRadioStrength(*recipient,38)<heard,"Radio strength failed to decay in the server update");
        std::cout<<"PASS player radio reached "<<friendCount<<" allies and zero enemies; local Hold Fire reached "
                 <<nearby<<" teammates within 70 m, "<<outside<<" out of range, and decayed"<<std::endl;return;
    }
    if(check=="--wake-round-complete-check"||larger){
        bool humanSpawn=false,driver=false;std::vector<bool> deployed(roster.botCount());
        // A defended beach can keep the initial flags. In that case run
        // through the ticket result rather than requiring a particular victor.
        constexpr unsigned sustained=36001;
        const unsigned roundLimit=larger?108000:3700;
        bool flagChanged=false;
        for(unsigned n=0;n<roundLimit&&world.conquestState()->playing();++n){
            step();humanSpawn|=world.playerState().alive;
            const auto& state=*world.conquestState();
            for(size_t i=0;i<state.points().size();++i)
                flagChanged|=state.points()[i].team!=state.catalog().points[i].team;
            if(larger&&n==800){
                tab(true);auto board=[r scoreboardFrame];
                for(size_t i=0;i<roster.botCount();++i)bf::demand(std::any_of(board.draws.begin(),board.draws.end(),[&](const auto& d){
                    return d.text==roster.botName(i)&&(d.rectangle[0]<400)==(roster.bot(i).player.team==1);
                }),"Larger round lost a player on the Tab scoreboard");
                capture(@"-scoreboard.png");tab(false);
            }
            for(size_t i=0;i<roster.botCount();++i){
                auto& bot=roster.bot(i);if(bot.player.alive)deployed[i]=true;
                if(bot.soldier()&&bot.soldier()->seated()&&bot.controlledObject()==&bot.controlledObject()->root())driver=true;
            }
            if(larger&&flagChanged&&roster.ticks()>=sustained)break;
        }
        // Report shots actually emitted by a participating bot from an installed
        // vehicle firearm. A weapon definition can occur on several placements.
        std::map<std::string,const bf::VehicleWeaponDefinition*> mountedGuns;
        for(size_t i=0;i<world.modelCount();++i){
            const auto& graph=world.dynamics(i).graph;
            for(size_t node=0;node<graph.nodes.size();++node)if(auto* gun=world.mountedFirearm(graph,node))
                mountedGuns.emplace(gun->definition().name,&gun->definition());
        }
        for(size_t i=0;i<roster.botCount();++i)for(const auto& [name,gun]:mountedGuns){
            const auto shots=roster.bot(i).shotsFired(*gun);
            if(shots)std::cout<<"Wake bot "<<roster.botName(i)<<" fired "<<shots<<" mounted "<<name<<" shot(s)"<<std::endl;
        }
        const auto& game=*world.conquestState();const auto ended=roster.ticks();
        bf::demand(humanSpawn&&std::all_of(deployed.begin(),deployed.end(),[](bool v){return v;})&&driver,
            "Wake did not deploy the human, roster and AI driver");
        if(larger&&game.playing()){
            // Capturing a flag can stop the attacker's ticket bleed indefinitely.
            bf::demand(ended>=sustained&&flagChanged&&game.tickets()[1]>0&&game.tickets()[2]>0,
                "Larger round did not reach its result or a live contested match");
            std::cout<<"PASS "<<count<<"-bot Wake continued after the flags changed, tickets "<<game.tickets()[1]
                     <<" / "<<game.tickets()[2]<<" at tick "<<ended<<std::endl;
            [view joinWakeRound:nil];r=view.renderer;
            deployAtBeach(false);
        }else{
            bf::demand(!game.playing(),"Wake round did not reach a ticket or time-limit result");
            step();bf::demand(roster.ticks()==ended&&!([r menuFrame].buttons.empty()),"Finished roster advanced or lost its debriefing");
            capture(@"-result.png");
            std::cout<<"PASS full Wake round, winner "<<game.winner()<<", tickets "<<game.tickets()[1]<<" / "<<game.tickets()[2]
                     <<", "<<roster.botCount()<<" bots deployed, AI driver, debriefing at tick "<<ended<<std::endl;
            [r updateRadioMenu:0];
            auto result=[r menuFrame];bool replay=false;
            for(const auto& button:result.buttons){
                auto numbers=r->debriefingNumbers;
                if(!r->debriefingProfile.activateButton(button.action,numbers))continue;
                r->debriefingProfile.updateNumbers(numbers,.2f,[&](const auto& command){
                    replay=bf::conquestRoundAction(command,true)==bf::ConquestRoundAction::Replay;});
                if(replay){
                    [r menuClick:bf::V2{button.rectangle[0]+5,button.rectangle[1]+5} button:1];break;
                }
            }
            [r updateRadioMenu:.1f];[r updateRadioMenu:.1f];
            bf::demand(replay&&r->pendingRoundAction==bf::ConquestRoundAction::Replay,"Debriefing failed to request Replay");
            [r processRoundAction];
        }
        bf::demand(r->wakeRoster&&r->wakeRoster->ticks()==0&&r->jeepWorld->conquestState()->playing(),"Replay failed to create fresh Wake round");
        bf::demand(r->wakeRoster->botCount()==deployed.size(),"Replay lost requested roster size");
        checkTickets(*r->jeepWorld);
        bool deployedAgain=false,walked=false;
        // The larger roster may split the flags and stop ticket bleed.
        // Its replay check exercises a second deployment and one minute in play.
        const unsigned replayLimit=larger?1800:roundLimit;
        for(unsigned n=0;n<replayLimit&&r->jeepWorld->conquestState()->playing();++n){
            bf::JeepLiveInput in;in.soldier.forward=n>=100&&n<130?1.f:0.f;in.fire=n>=140&&n<170;
            auto start=r->physicsPreview->state().object.worldPosition();step(in);
            if(in.soldier.forward>0&&simd_distance(start,r->physicsPreview->state().object.worldPosition())>.001f)walked=true;
            deployedAgain|=r->jeepWorld->playerState().alive&&r->wakeRoster->bot(0).player.alive&&r->wakeRoster->bot(1).player.alive;
        }
        bf::demand(walked&&deployedAgain&&r->jeepWorld->weaponShots(),"Replayed round failed to deploy, move or fire");
        if(larger)bf::demand(r->wakeRoster->ticks()==replayLimit,"Larger replay failed to advance one minute");
        else bf::demand(!r->jeepWorld->conquestState()->playing(),"Replayed round did not finish");
        std::cout<<"PASS Replay rebuilt "<<r->wakeRoster->botCount()<<" bots, player walked and fired, "
                 <<(larger?"continued play":"second debriefing")<<" at tick "<<r->wakeRoster->ticks()<<std::endl;return;
    }
    size_t attacker=roster.bot(0).player.team==1?0:1;
    auto& owner=roster.bot(attacker);bool humanSpawn=false,landed=false;
    unsigned boardedAt=0;
    bf::ObjectNode* hull=nullptr;bf::V3 origin={0,0,0},landing={0,0,0};
    for(unsigned tick=0;tick<18000&&!landed&&world.conquestState()->playing();++tick){
        step();
        if(check=="--wake-round-ship-crew-check"&&humanSpawn&&roster.ticks()>90&&owner.player.alive&&owner.soldier()){
            auditHostedShipCrew(r,attacker,step);return;
        }
        if(check=="--wake-round-pilot-check"&&humanSpawn&&roster.bot(1-attacker).player.alive){auditHostedPilot(r,step);return;}
        if(check=="--wake-round-takeover-check"&&humanSpawn&&roster.ticks()>90&&roster.bot(0).player.alive&&roster.bot(1).player.alive){auditHostedVehicleRequest(r,step);return;}
        if(check=="--wake-round-ship-yield-check"&&humanSpawn&&roster.ticks()>90&&roster.bot(0).player.alive&&roster.bot(1).player.alive){
            if(std::getenv("OPENBF42_AUDIT_CREW_HANDS198")){
                size_t slot=roster.bot(0).soldier()->seated()?1:0;
                auto& crew=roster.bot(slot);auto* soldier=crew.soldier();
                if(soldier->seated()){
                    for(unsigned n=0;n<90&&soldier->seated();++n){if(roster.auditBotVehicleExit(slot))break;step();}
                    bf::demand(!soldier->seated(),"Could not release the passenger's former seat");
                }
                size_t model=0;
                while(model<world.modelCount()&&world.modelDefinition(model).name!="daihatsu")++model;
                bf::demand(model<world.modelCount(),"Wake transport unavailable");
                auto& graph=world.dynamics(model).graph;
                const auto& grips=r->mountedSoldierIk.at(model).bindings;
                const auto grip=std::find_if(grips.begin(),grips.end(),[&](const auto& b){return graph.model.nodes[b.weaponNode].name=="daihatsuhanddummy";});
                bf::demand(grip!=grips.end(),"Boat lacks its passenger grip");
                soldier->state().object.setPhysicsPosition(graph.nodes[grip->controlNode]->object.worldPosition());
                bf::demand(roster.auditBotVehicleEntry(slot,model,grip->controlNode),"Could not occupy the passenger PCO");
                for(int i=0;i<5;++i)step();
                const auto& pose=roster.body(slot)->body.skeleton();bf::demand(pose.ikTargets.size()==2,"Co-op passenger lacks its two grips");
                for(const auto& [bone,goal]:pose.ikTargets){
                    const float error=simd_distance(pose.world[bone].columns[3].xyz,goal.position);
                    const float reach=simd_length(pose.bones[bone].local.columns[3].xyz)+simd_length(pose.bones[bone-1].local.columns[3].xyz);
                    const float distance=simd_distance(pose.world[bone-2].columns[3].xyz,goal.position);
                    bf::demand(std::abs(error-std::max(0.f,distance-reach))<.002f,"Co-op passenger's rendered hand misses a reachable grip");
                    std::cout<<"Co-op Daihatsu "<<pose.bones[bone].name<<" hand-to-grip="<<error<<'\n';
                }
                auto transform=soldier->state().object.worldTransform();
                auto center=bf::originalTransformPoint(transform,bf::V3{0,.5f,0});
                r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(bf::originalTransformPoint(transform,bf::V3{1.5f,1.2f,1.2f}),center));
                capture(@"-passenger.png");
                bf::demand(roster.auditBotVehicleExit(slot),"Could not dismount the passenger");
                step();bf::demand(pose.ikTargets.empty(),"Dismounted bot retained vehicle hand targets");
                std::cout<<"PASS co-op crew grips, skinned hand positions and dismount"<<std::endl;
            }else auditHostedShipYield(r,step);
            return;
        }
        if(check=="--wake-round-mounted-target-check"&&humanSpawn&&roster.ticks()>90&&roster.bot(0).player.alive&&roster.bot(1).player.alive){auditHostedMountedTarget(r,step);return;}
        if(check=="--wake-round-grenade-check"&&humanSpawn&&roster.ticks()>90&&roster.bot(1-attacker).player.alive){auditHostedGrenade(r,1-attacker,step);return;}
        if(check=="--wake-round-antitank-check"&&humanSpawn&&roster.ticks()>90&&roster.bot(combatAuditTeam==1?attacker:1-attacker).player.alive){auditHostedAntiTank(r,combatAuditTeam==1?attacker:1-attacker,step);return;}
        if(check=="--wake-round-damage-check"&&humanSpawn&&roster.ticks()>90&&owner.player.alive){auditHostedDamageCredit(r,attacker,step);return;}
        if(check=="--wake-round-air-hit-check"&&humanSpawn&&roster.ticks()>90&&owner.player.alive){auditHostedAirHits(r,attacker,step,capture);return;}
        if(check=="--wake-round-tank-check"&&humanSpawn&&roster.bot(1-attacker).player.alive){auditHostedTank(r,step);return;}
        if(check=="--wake-round-ship-respawn-check"&&humanSpawn){auditHostedShipRespawn(r,step);return;}
        if(check=="--wake-round-respawn-check"&&humanSpawn){
            size_t original=0;
            while(original<world.modelCount()&&world.modelDefinition(original).name!="m3a1")++original;
            bf::demand(original<world.modelCount(),"Missing Wake M3A1");
            const auto& definition=world.modelDefinition(original).spawnPlacement->definition;
            auto* originalBody=roster.vehicle(original);
            auto* armor=originalBody->armorFor(0);
            const size_t initialCount=world.modelCount();
            bf::demand(armor&&armor->damage(armor->hitpoints+1),"Could not destroy the hosted APC");
            unsigned frames=0;
            const auto timeout=unsigned(std::ceil(std::max(definition.maxDelay,definition.minDelay)*30))+5;
            std::optional<size_t> fresh;
            while(frames++<timeout){
                step();
                auto latest=world.latestVehicleForPlacement(original);
                if(latest&&*latest!=original){fresh=latest;break;}
            }
            bf::demand(fresh&&*fresh>=initialCount&&float(frames)/30>=std::min(definition.minDelay,definition.maxDelay),
                "APC failed its authored respawn delay");
            auto* replacement=roster.vehicle(*fresh);auto* freshArmor=replacement->armorFor(0);
            bf::demand(originalBody->removed()&&replacement==&world.dynamics(*fresh)&&replacement!=originalBody&&
                freshArmor&&!freshArmor->destroyed&&freshArmor->hitpoints==freshArmor->maxHitpoints,
                "Hosted generations shared a hull or armor state");
            auto entry=bf::vehicleEntryPoint(replacement->graph,0);
            bf::demand(bool(entry),"Replacement lost its root entry");
            human.state().object.setPhysicsPosition(replacement->graph.nodes[*entry]->object.worldPosition());
            bf::JeepLiveInput use;use.use=true;step(use);
            bf::demand(world.drivenModel()==fresh,"Human could not enter the replacement vehicle");
            const auto beforeDrive=replacement->body.linear.position;
            bf::JeepLiveInput forward;forward.soldier.forward=1;forward.landSea.throttle=1;
            for(unsigned i=0;i<45;++i)step(forward);
            bf::demand(world.drivenModel()==fresh&&simd_distance(beforeDrive,replacement->body.linear.position)>.1f&&
                *fresh<r->mountedSoldierIk.size()&&r->mountedCrosshairs.count({*fresh,0}),
                "Replacement did not move or lost its renderer/HUD registration");
            std::cout<<"PASS hosted APC "<<original<<" replaced by "<<*fresh<<" after "<<frames
                     <<" frames, new hull registered and driven during live bot updates"<<std::endl;
            return;
        }
        if((check=="--wake-round-aa-fire-check"&&roster.ticks()>=800)||
           (check=="--wake-round-tank-fire-check"&&roster.ticks()>=90)){
            const bool mobileGun=check=="--wake-round-tank-fire-check";
            const std::string name=mobileGun?"sherman":"aa_allies";
            const size_t slot=1-attacker;
            auto& gunner=roster.bot(slot);
            bf::demand(world.changeTeam(human,1),"Could not select opposing team for gunner audit");
            for(const auto& g:world.spawnMenuGroups())if(g.team==1&&g.active&&world.chooseSpawnGroup(g.id))break;
            for(unsigned n=0;n<240&&!world.playerState().alive;++n)step();
            // Some Wake AA guns overlook steep drops. Stage the opposing tank
            // on dry terrain inside a real gun's initial firing arc.
            size_t model=world.modelCount();
            bf::V3 target{};float best=std::numeric_limits<float>::infinity();
            for(size_t i=0;i<world.modelCount();++i)if(world.modelDefinition(i).name==name){
                auto& candidate=world.dynamics(i).graph;
                auto seats=bf::vehiclePositions(candidate);
                const auto& eye=candidate.nodes[seats.at(0).camera]->object.worldTransform();
                auto front=eye.columns[2].xyz;front.y=0;front=simd_normalize(front);
                for(float distance:{12.f,18.f,24.f,36.f})for(float offset:{0.f,2.f,-2.f}){
                    auto pos=eye.columns[3].xyz+front*distance+bf::V3{front.z,0,-front.x}*offset;
                    pos.y=r->terrain.facetedCollisionSurfaceAt(pos.x,pos.z).height+.8f;
                    const float rise=pos.y-eye.columns[3].y;
                    if(rise<-.034f*distance||pos.y<r->terrain.waterLevel)continue;
                    const float score=std::abs(rise-.05f*distance)+.005f*distance+.03f*std::abs(offset);
                    if(score<best){model=i;best=score;target=pos;}
                }
            }
            bf::demand(model<world.modelCount(),"No above-ground Wake AA engagement within its depression arc");
            auto& graph=world.dynamics(model).graph;auto& root=graph.nodes[0]->object;
            const auto entry=bf::vehicleEntryPoint(graph,0);
            bf::demand(entry&&gunner.soldier()&&gunner.player.alive&&!gunner.soldier()->seated(),"Missing available gunner or entry");
            gunner.soldier()->state().object.setPhysicsPosition(graph.nodes[*entry]->object.worldPosition());
            bf::demand(roster.auditBotVehicleEntry(slot,model),"Bot failed normal station control transfer");
            bf::VehicleWeaponState* firearm=nullptr;size_t gun=0;
            for(;gun<graph.nodes.size();++gun)if((firearm=world.mountedFirearm(graph,gun)))break;
            bf::demand(firearm,"Station has no mounted firearm");
            const std::string targetModel=mobileGun?"m3a1":"sherman";
            size_t tank=0;while(tank<world.modelCount()&&world.modelDefinition(tank).name!=targetModel)++tank;
            bf::demand(tank<world.modelCount(),"Missing authored mobile target for the AA gun");
            auto& vehicle=world.dynamics(tank);auto& hull=vehicle.graph.nodes[0]->object;
            const auto hatch=bf::vehicleEntryPoint(vehicle.graph,0);bf::demand(bool(hatch),"Tank has no accessible entry");
            human.state().object.setPhysicsPosition(vehicle.graph.nodes[*hatch]->object.worldPosition());
            bf::JeepLiveInput use;use.use=true;step(use);
            bf::demand(world.drivenModel()==tank,"Opposing player could not enter the target tank");
            hull.setPhysicsPosition(target);vehicle.body.linear.position=target;
            const auto initialShots=gunner.shotsFired(firearm->definition());
            const auto initialSerial=firearm->fireSerial();
            bool seen=false,trigger=false;
            unsigned attacking=0;
            unsigned projectiles=0;
            auto saved=world.weaponProjectiles().aiFired;
            world.weaponProjectiles().aiFired=[&](const auto& p){
                if(saved)saved(p);
                if(p.firingPlayer==gunner.player.id&&p.objectId&&p.firingWeapon&&p.firingWeapon->name==firearm->definition().name)++projectiles;
            };
            unsigned updates=0;
            for(;updates<1800&&gunner.player.alive&&world.playerState().alive&&gunner.controlledObject()==&root;++updates){
                step();
                const auto observation=roster.botObservation(slot);seen|=observation.seenLocalControlled;
                trigger|=gunner.aiInput.test(8);
                if(observation.planBehavior==3)++attacking;
                if(projectiles)break;
            }
            world.weaponProjectiles().aiFired=std::move(saved);
            std::cout<<"Wake "<<name<<" gunner saw occupied tank="<<seen<<" Fire updates="<<attacking
                     <<" trigger="<<trigger<<" shots="<<firearm->fireSerial()-initialSerial<<" owned projectiles="<<projectiles
                     <<" within "<<updates+1<<" updates"<<std::endl;
            bf::demand(seen&&attacking&&trigger&&projectiles&&firearm->fireSerial()>initialSerial&&
                gunner.shotsFired(firearm->definition())>initialShots,"Hosted gunner failed decision-to-projectile audit");
            std::cout<<"PASS bot chose to fire "<<name<<" at occupied enemy tank with registered weapon ownership"<<std::endl;return;
        }
        if(check=="--wake-round-hit-check"&&roster.ticks()>90&&roster.bot(1-attacker).player.alive){
            auto& defender=roster.bot(1-attacker);
            bf::demand(world.changeTeam(human,1),"Could not select opposing team for hit check");
            for(const auto& g:world.spawnMenuGroups())if(g.team==1&&g.active&&world.chooseSpawnGroup(g.id))break;
            for(unsigned n=0;n<240&&!world.playerState().alive;++n)step();
            for(unsigned n=0;n<120&&defender.player.alive&&defender.soldier()->seated();++n){
                if(roster.auditBotVehicleExit(1-attacker))break;step();
            }
            bf::demand(world.playerState().alive&&defender.player.alive&&!defender.soldier()->seated(),
                "Hit check needs deployed opposing soldiers on foot");
            auto* target=defender.soldier();
            auto behind=target->state().object.worldTransform().columns[2].xyz;behind.y=0;behind=simd_normalize(behind);
            auto start=target->state().object.worldPosition()-behind*3.f;
            start.y=r->terrain.facetedCollisionSurfaceAt(start.x,start.z).height+.8f;
            human.state().object.setPhysicsPosition(start);human.inheritVehicleExitVelocity(bf::V3{0,0,0});
            step();
            const auto& bones=target->projectileGeometry()->skeleton();
            const auto bone=bones.find("Bip01 Spine2");bf::demand(bone>=0,"Hit check requires the live soldier spine");
            const auto& held=world.localPlayerOwner().hand;
            const auto* item=held.inventory->selectedItem();bf::demand(item,"Missing deployed weapon");
            const auto& gun=item->firearms().definition();const auto& ammo=r->weaponCatalog.projectiles.at(bf::canonical(gun.projectile));
            const int humanId=world.playerState().id;
            bool sawHit=false;bf::PlayerScoreTotals beforeLethal;
            // Supply a repeatable firing line at the projectile-spawn boundary;
            // all projectile travel, soldier bone collision and damage run normally.
            for(unsigned n=0;n<40&&defender.player.alive;++n){
                const auto torso=bf::originalTransformPoint(target->state().object.worldTransform(),bones.world.at(bone).columns[3].xyz);
                auto direction=simd_normalize(torso-human.cameraWorld().columns[3].xyz);
                bf::VehicleWeaponShot shot;shot.weapon=gun.name;shot.projectile=gun.projectile;
                shot.world.columns[3].xyz=torso-direction*1.5f;shot.velocity=direction*gun.velocity;
                const double time=(double(world.frames())+1)/30.;
                world.weaponProjectiles().spawn(ammo,shot,&human.state().object,time,time,held.weaponOwners.at(held.inventory->selectedIndex()),humanId);
                beforeLethal=r->personalScores.player(humanId)->current;
                step();
                if(world.localHitIndicationTime>0&&!sawHit){sawHit=true;capture(@"-hit-indicator.png");}
            }
            bf::demand(!defender.player.alive&&world.playerState().alive,"Staged live rifle projectiles failed to kill the opposing soldier");
            const auto& scored=r->personalScores.player(humanId)->current;
            bf::demand(sawHit&&scored.total==beforeLethal.total+r->personalScores.weights.kill&&
                scored.count[bf::PlayerScoreTotals::Kills]==beforeLethal.count[bf::PlayerScoreTotals::Kills]+1,
                "Rifle kill failed to show the shooter's hit indication or award the mode's kill score");
            const auto* name=r->lexicon.find(gun.authoredName);
            const std::string expected=r->localPlayerName+" ["+(name?bf::menuUTF8(*name):gun.authoredName)+"] "+roster.botName(1-attacker);
            bf::SpawnMenuView messages;messages.numbers=r->messageProfile.numericDefaults();
            r->conquestMessages.bind(messages,r->conquestRoundText,r->spawnMapProfile.teams.at(2).teamFlagIcon,r->spawnMapProfile.teams.at(1).teamFlagIcon);
            const auto painted=r->messageProfile.paint(messages);
            bf::demand(std::count_if(painted.draws.begin(),painted.draws.end(),[&](const auto& d){return d.text==expected;})==1,
                "Credited rifle kill did not paint the localized weapon, attacker and victim in the original HUD");
            const auto duplicate=roster.botName(1-attacker)+" "+bf::menuUTF8(r->lexicon.at("DEATH"));
            bf::demand(std::none_of(painted.draws.begin(),painted.draws.end(),[&](const auto& d){return d.text==duplicate;}),
                "One enemy kill printed a duplicate unattributed death");
            std::cout<<"PASS rendered kill message: "<<expected<<std::endl;
            tab(true);auto board=[r scoreboardFrame];tab(false);
            auto localRow=std::find_if(board.draws.begin(),board.draws.end(),[&](const auto& d){return d.text==r->localPlayerName;});
            bf::demand(localRow!=board.draws.end()&&std::any_of(board.draws.begin(),board.draws.end(),[&](const auto& d){
                return d.rectangle[1]==localRow->rectangle[1]&&d.rectangle[0]>localRow->rectangle[0]&&d.text==std::to_string(scored.total);
            }),"Tab scoreboard did not paint the shooter's new score");
            std::cout<<"PASS local rifle hit indicator, "<<scored.count[bf::PlayerScoreTotals::Kills]<<" kill(s) and "<<scored.total<<" scoreboard points"<<std::endl;
            for(unsigned n=0;n<32;++n)step();
            bf::demand(world.localHitIndicationTime==0,"Hit indicator failed to expire");
            return;
        }
        if(check=="--wake-round-human-check"&&roster.ticks()>=800){auditHostedHuman(r,1-attacker,step);return;}
        if(check=="--wake-round-scoreboard-check"&&roster.ticks()>=800){
            tab(true);bf::demand(r->scoreboardHeld,"Tab press did not show the scoreboard");
            auto board=[r scoreboardFrame];
            bf::demand(std::any_of(board.draws.begin(),board.draws.end(),[&](const auto& d){return d.text==r->localPlayerName&&d.rectangle[1]>=100&&d.rgba[0]==.4f;}),"Missing highlighted local player row below the scoreboard header");
            for(unsigned i=0;i<roster.botCount();++i){
                auto& bot=roster.bot(i);
                bf::demand(bot.player.alive&&std::any_of(board.draws.begin(),board.draws.end(),[&](const auto& d){
                    return d.text==roster.botName(i)&&(d.rectangle[0]<400)==(bot.player.team==1);}),"Missing deployed bot on its team scoreboard");
            }
            for(unsigned i=0;i<roster.botCount();++i){
                const auto& actor=roster.bot(i);const auto* kit=actor.hand.inventory->kit();
                const auto picture=bf::scoreboardKitPicture(bf::originalAiKitType(kit->type),true,true);
                bf::demand(std::any_of(board.draws.begin(),board.draws.end(),[&](const auto& d){
                    return d.texture==picture&&(d.rectangle[0]<400)==(actor.player.team==1);}),"Missing original bot kit picture");
            }
            auto at=roster.ticks();capture(@"-scoreboard.png");step();tab(false);
            bf::demand(!r->scoreboardHeld,"Tab release did not close scoreboard");
            bf::demand(roster.ticks()==at+1,"Tab paused simulation");
            tab(true);[view clearHeldInput];bf::demand(!r->scoreboardHeld,"Focus loss retained scoreboard");
            std::cout<<"PASS held Tab showed both deployed bot names on the corresponding team and released without pausing"<<std::endl;return;
        }
        if((check=="--wake-round-driver-check"||check=="--wake-round-driver-exit-check")&&roster.ticks()>=800){
            const size_t slot=1-attacker;
            auto& ally=roster.bot(slot);
            bf::demand(ally.soldier()&&ally.player.alive&&!ally.soldier()->seated(),"APC audit needs a deployed infantry bot");
            size_t id=0;
            while(id<world.modelCount()&&world.modelDefinition(id).name!="m3a1")++id;
            bf::demand(id<world.modelCount(),"Missing Wake M3A1");
            auto& body=world.dynamics(id);auto& graph=body.graph;auto& root=graph.nodes[0]->object;
            auto entry=bf::vehicleEntryPoint(graph,0);
            bf::demand(entry.has_value(),"Missing Wake APC driver entry");
            // Give ordinary Change a chance to choose. If the soldier instead
            // ranks other hardware higher, isolate the driver via the real entry
            // path. Never supply a destination or movement/exit packet.
            ally.soldier()->state().object.setPhysicsPosition(graph.nodes[*entry]->object.worldPosition());
            unsigned waited=0;
            while(waited<120&&ally.player.alive&&!ally.soldier()->seated()&&world.conquestState()->playing()){
                step();
                ++waited;
            }
            if(ally.controlledObject()==&root)std::cout<<"Wake bot chose APC in "<<waited<<" updates"<<std::endl;
            else{
                bf::demand(ally.player.alive&&!ally.soldier()->seated(),"APC fixture requires an on-foot bot after its choices");
                ally.soldier()->state().object.setPhysicsPosition(graph.nodes[*entry]->object.worldPosition());
                bf::demand(roster.auditBotVehicleEntry(slot,id)&&ally.controlledObject()==&root,"Could not stage the driver via server entry");
                std::cout<<"Wake APC entry staged after a different hardware choice; verifying independent driver actions"<<std::endl;
            }
            const auto start=root.worldPosition();
            bool movementPlan=false,throttle=false,drove=false,changePlan=false;
            float mediumTravel=0;
            for(unsigned n=0;n<3600&&ally.controlledObject()==&root&&world.conquestState()->playing();++n){
                const auto before=root.worldPosition();const bool asleep=body.body.sleeping();
                step();
                const auto observation=roster.botObservation(slot);
                const int behavior=observation.planBehavior;
                changePlan|=observation.changingEquipment;
                const bool driving=behavior==1||observation.changingEquipment;
                movementPlan|=driving;
                if(driving){
                    throttle|=std::fabs(ally.aiInput.get(3))>.1f;
                    if(asleep&&body.body.sleeping()){
                        const auto step=root.worldPosition()-before;
                        mediumTravel+=std::hypot(float(step.x),float(step.z));
                    }
                }
                const auto delta=root.worldPosition()-start;
                const float distance=std::hypot(float(delta.x),float(delta.z));
                if(check=="--wake-round-driver-exit-check"&&changePlan&&ally.player.alive&&
                        !ally.soldier()->seated()&&ally.controlledObject()==&ally.soldier()->state().object){
                    std::cout<<"PASS hosted M3A1 chose Change and returned to infantry after "<<n+1<<" updates, displacement "<<distance<<" m"<<std::endl;
                    return;
                }
                if(!drove&&movementPlan&&(throttle||mediumTravel>5.f)&&distance>5){
                    drove=true;
                    std::cout<<"PASS hosted M3A1 driver "<<(throttle?"produced throttle":"advanced its Medium pose with physics asleep")<<" and drove "<<distance<<" m in "<<n+1<<" updates"<<std::endl;
                    if(check=="--wake-round-driver-check")return;
                }
            }
            throw std::runtime_error("APC drive audit ended: plan="+std::to_string(movementPlan)+
                " throttle="+std::to_string(throttle)+" medium="+std::to_string(mediumTravel)+" selected="+std::to_string(ally.controlledObject()==&root));
        }
        if(check=="--wake-round-vehicle-check"&&roster.ticks()>=800){
            bf::demand(humanSpawn&&owner.player.alive&&owner.soldier()->seated(),"Expected human and Japanese crew in the shared round");
            bf::JeepLiveInput use;use.use=true;
            auto placeAtEntry=[&](const char* name){
                size_t i=0;
                while(i<world.modelCount()&&world.modelDefinition(i).name!=name)++i;
                bf::demand(i<world.modelCount(),"Missing authored Wake vehicle fixture");
                auto& graph=world.dynamics(i).graph;
                auto entry=bf::vehicleEntryPoint(graph,0);
                bf::demand(bool(entry),"Vehicle fixture lacks a root entry");
                human.state().object.setPhysicsPosition(graph.nodes[*entry]->object.worldPosition());
                return i;
            };
            auto trial=[&](const char* name,bool armed){
                const auto id=placeAtEntry(name);auto first=roster.ticks();
                step(use);
                bf::demand(world.drivenModel()==id&&human.seated(),"Hosted Use did not board expected vehicle");
                const auto shots=world.weaponShots();
                for(unsigned n=0;n<45;++n){
                    bf::JeepLiveInput drive;
                    drive.landSea.throttle=1;drive.soldier.forward=1;drive.aircraft.throttle=1;drive.fire=armed&&n==10;
                    step(drive);
                    (void)world.cameraWorld(1.f/30);
                }
                bf::demand(roster.ticks()==first+46&&world.drivenModel()==id&&(!armed||world.weaponShots()>shots),
                    "Vehicle controls, shot or shared round stopped while boarded");
                if(std::string_view(name)=="m3a1"){
                    bf::JeepLiveInput passenger;passenger.seat=2;step(passenger);
                    bf::demand(world.seatNumber()==2,"Hosted passenger switch failed");
                    for(unsigned j=0;j<35;++j)step();
                }
                step(use);
                bf::demand(!human.seated()&&!world.driving(),"Hosted Use did not release seat");
                std::cout<<"PASS human entry/control/exit "<<name<<" at update "<<roster.ticks()<<std::endl;
                for(unsigned n=0;n<32;++n)step();
            };
            trial("aa_allies",true);trial("m3a1",false);trial("sherman",true);trial("corsair",true);
            placeAtEntry("hatsuzuki");step(use);
            bf::demand(!world.driving(),"Allied player stole a locked Japanese ship");
            bf::demand(world.changeTeam(human,1),"Could not select Japanese team");
            for(const auto& group:world.spawnMenuGroups())if(group.team==1&&group.active&&world.chooseSpawnGroup(group.id))break;
            for(unsigned n=0;n<120&&!world.playerState().alive;++n)step();
            bf::demand(world.playerState().alive&&world.playerState().team==1,"Japanese redeployment failed");
            trial("hatsuzuki",false);
            return;
        }
        if(check=="--wake-round-crew-check"&&roster.ticks()>=800){
            bf::demand(humanSpawn&&owner.player.alive&&owner.soldier()&&owner.soldier()->seated(),"Expected an occupied landing craft");
            const auto generation=owner.soldier()->worldGridObjectId();
            auto* ship=&owner.controlledObject()->root();
            size_t i=0;while(i<world.modelCount() && &world.dynamics(i).graph.nodes.front()->object!=ship)++i;
            bf::demand(i<world.modelCount(),"Bot hull missing from the shared world");
            auto* armor=world.dynamics(i).armorFor(0);
            const auto before=world.conquestState()->tickets()[owner.player.team];
            bf::demand(armor&&armor->damage(armor->hitpoints+1)&&!owner.player.alive&&world.conquestState()->tickets()[owner.player.team]==before-1,
                "Destroying the crewed hull did not release the bot and deduct one ticket");
            for(unsigned n=0;n<3000&&!owner.player.alive;++n)step();
            bf::demand(owner.player.alive&&owner.soldier()->worldGridObjectId()!=generation,"Destroyed craft's driver did not respawn");
            const auto respawn=roster.ticks();
            while(roster.ticks()<respawn+1800&&world.conquestState()->playing())step();
            bf::demand(roster.ticks()>=respawn+1800,"Round stalled after losing the bot's craft");
            std::cout<<"PASS bot survived as a player after craft destruction, respawned at "<<respawn<<" and continued to "<<roster.ticks()<<std::endl;return;
        }
        if(check=="--wake-round-life-check"&&roster.ticks()>=800){
            auto& ally=roster.bot(1-attacker);auto* first=ally.soldier();
            bf::demand(humanSpawn&&ally.player.alive&&first&&!first->seated(),"Expected the Allied infantry life");
            auto generation=first->worldGridObjectId();
            const auto kitId=ally.hand.kitOwner;
            auto* kitRoot=ally.hand.kitRoot;
            const auto* inventory=ally.hand.inventory.get();
            const auto pools=ally.hand.weaponOwners;
            const auto* held=inventory->selectedItem();
            const auto remaining=held->firearms().ammo();
            for(const auto& [slot,item]:inventory->items())item->firearms().setFakeFire(true);
            auto before=world.conquestState()->tickets().at(ally.player.team);
            const auto deaths=r->personalScores.player(ally.player.id)->current.count[bf::PlayerScoreTotals::Deaths];
            first->damageAt(first->obstacleArmor()->hitpoints+1,first->state().object.worldPosition());
            bf::demand(!ally.player.alive&&world.conquestState()->tickets().at(ally.player.team)==before-1,"Death did not release bot control and deduct one ticket");
            auto deadBoard=[r scoreboardFrame];
            bf::demand(r->personalScores.player(ally.player.id)->current.count[bf::PlayerScoreTotals::Deaths]==deaths+1&&
                std::any_of(deadBoard.draws.begin(),deadBoard.draws.end(),[](const auto& d){return d.texture==bf::scoreboardKitPicture(0,true,false);}),
                "Bot death did not update scoreboard death count and picture");
            const auto drops=world.droppedSoldierKits();
            bf::demand(std::any_of(drops.begin(),drops.end(),[&](const auto& drop){return drop.identity==kitId&&drop.definition==inventory->kit();}),
                "An on-foot bot death failed to publish the original ground Kit");
            for(unsigned n=0;n<2400&&!ally.player.alive;++n)step();
            bf::demand(ally.player.alive&&ally.soldier()->worldGridObjectId()!=generation&&ally.hand.inventory&&ally.hand.inventory->selectedItem(),"Respawn did not restore bot with its selected kit");
            for(unsigned n=0;n<15;++n)step();
            const auto ground=kitRoot->worldPosition();
            r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(ground+bf::V3{3,1.75f,3},ground+bf::V3{0,.4f,0}));
            capture(@"-corpse-and-kit.png");r->snapshotCamera.reset();
            const auto old=r->rosterDraws.find(*generation);
            bf::demand(old!=r->rosterDraws.end()&&old->second.submitted&&!old->second.life.owner&&old->second.life.actor->dead()&&
                r->rosterDraws.at(*ally.soldier()->worldGridObjectId()).submitted,"Metal did not submit the retained corpse and replacement life");
            human.state().object.setPhysicsPosition(kitRoot->worldPosition()+bf::V3{.25f,.2f,0});
            human.inheritVehicleExitVelocity({0,0,0});
            bf::JeepLiveInput pickup;pickup.pickup=true;
            step(pickup);
            const auto& hand=world.localPlayerOwner().hand;
            bf::demand(hand.kitRoot==kitRoot&&hand.kitOwner==kitId&&hand.inventory.get()==inventory&&hand.weaponOwners==pools&&
                held->firearms().ammo()==remaining&&(kitRoot->flags&1),"G failed to pick up the same bot Kit, weapons, pool owners and ammunition");
            for(const auto& [slot,item]:inventory->items())bf::demand(!item->firearms().fakeFire(),"Picked-up gun retained bot virtual fire");
            for(unsigned n=0;n<325;++n)step();
            [r updateWakeRosterVisuals];
            bf::demand(!r->rosterDraws.count(*generation),"Retired bot corpse survived its authored expiration");
            std::cout<<"PASS bot corpse and replacement both rendered, original Kit exchanged on G, corpse expired at tick "<<roster.ticks()<<std::endl;
            auto* fresh=ally.soldier();
            fresh->damageAt(fresh->obstacleArmor()->hitpoints+1,fresh->state().object.worldPosition());
            bf::demand(!ally.player.alive&&!ally.hand.kitRoot,"Bot's Kit did not leave its owner before round teardown");
            [view leaveWakeRound:nil];
            bf::demand(!view.renderer->rosterMode&&view.renderer->spawnMenu.visible,"Leaving with a dropped bot Kit failed");
            std::cout<<"PASS left hosted round with a dropped bot Kit and corpse"<<std::endl;return;
        }
        if(check=="--wake-round-join-check"&&roster.ticks()>=800){
            bf::demand(humanSpawn&&world.playerState().alive&&roster.bot(0).player.alive&&roster.bot(1).player.alive,"Expected the human and both bots on Wake");
            auto previous=human.state().object.worldPosition();r->mouseCaptured=true;
            auto key=[&](bool down){auto event=[NSEvent keyEventWithType:down?NSEventTypeKeyDown:NSEventTypeKeyUp location:NSZeroPoint
                modifierFlags:0 timestamp:0 windowNumber:0 context:nil characters:@"w" charactersIgnoringModifiers:@"w" isARepeat:NO keyCode:13];
                if(down)[view keyDown:event];else [view keyUp:event];};
            key(true);
            for(unsigned n=0;n<30;++n){
                r->previous=std::chrono::steady_clock::now()-std::chrono::microseconds(33334);
                [r updateMovement];bf::demand(r->previewProblem.empty(),r->previewProblem.c_str());
                world.finishCameraFrame(1.f/30);roster.finishDisplayFrame(1.f/30);human.finishAnimationFrame();
            }
            key(false);r->mouseCaptured=false;
            bf::demand(simd_distance(previous,human.state().object.worldPosition())>.25f,"Client W input did not move the deployed soldier");
            // Isolate a real pair above the terrain. Keep both player owners,
            // both collision registries and the normal hosted update intact.
            auto* ally=roster.bot(1-attacker).soldier();
            bf::demand(ally&&!ally->dead()&&!ally->seated(),"Hosted contact requires a deployed infantry bot");
            bf::V3 botStart{},humanStart{};
            // Stage the overlap after bot movement and integration, immediately
            // before the host updates the local grid. A live movement plan can
            // otherwise move a staged actor clear before collision is attempted.
            auto simulateBots=world.hostedVehicleStep;
            world.hostedVehicleStep=[&]{
                simulateBots();
                botStart=ally->state().object.worldPosition()+bf::V3{0,8,0};
                humanStart=botStart-bf::V3{.25f,0,0};
                ally->state().object.setPhysicsPosition(botStart);human.state().object.setPhysicsPosition(humanStart);
                ally->inheritVehicleExitVelocity(bf::V3{0,0,0});human.inheritVehicleExitVelocity(bf::V3{0,0,0});
            };
            step();world.hostedVehicleStep=std::move(simulateBots);
            const auto afterHuman=human.state().object.worldPosition(),afterBot=ally->state().object.worldPosition();
            std::cout<<"Hosted walking contact: player X displacement "<<afterHuman.x-humanStart.x
                     <<", bot X displacement "<<afterBot.x-botStart.x<<", final separation "
                     <<simd_distance(afterHuman,afterBot)<<", vertical offset "<<afterBot.y-afterHuman.y<<std::endl;
            bf::demand(afterHuman.x<humanStart.x-.15f&&afterBot.x>botStart.x+.15f&&simd_distance(afterHuman,afterBot)>.98f,
                "Walking contact failed across the live human and hosted bot worlds");
            std::cout<<"PASS deployed Wake human and bot separated from 0.25 to "<<simd_distance(afterHuman,afterBot)<<" units in one round update"<<std::endl;
            [view leaveWakeRound:nil];
            bf::demand(!view.renderer->rosterMode&&view.renderer->spawnMenu.visible,"Leaving hosted round did not restore deployment");
            std::cout<<"PASS join, deploy, move alongside both bots, leave and restore deployment"<<std::endl;return;
        }
        if(world.playerState().alive&&!humanSpawn){
            humanSpawn=true;bf::demand(world.localPlayerOwner().hand.inventory&&world.localPlayerOwner().hand.inventory->selectedItem(),"Deployed player lacks selected kit");
            auto p=human.state().object.worldPosition();
            std::cout<<"Human spawned at "<<p.x<<","<<p.z<<" (tick "<<roster.ticks()<<")"<<std::endl;
            capture(@"-player.png");
        }
        auto* bot=owner.soldier();if(!bot||bot->dead())continue;
        if(bot->seated()&&!hull){
            hull=&owner.controlledObject()->root();origin=hull->worldPosition();
            const bf::VehicleModel* craft=nullptr;
            for(size_t i=0;i<world.modelCount();++i)
                if(&world.dynamics(i).graph.nodes.front()->object==hull)craft=&world.modelDefinition(i);
            bf::demand(craft&&craft->spawnPlacement&&craft->spawnPlacement->parent,"Bot did not board a ship-launched craft");
            const auto& models=r->vehicleModels.vehicles;
            auto ship=std::find_if(models.begin(),models.end(),[&](const auto& m){return m.spawnPlacement==craft->spawnPlacement->parent;});
            bf::demand(ship!=models.end()&&std::any_of(r->spawnCatalog.points.begin(),r->spawnCatalog.points.end(),[&](const auto& p){
                return p.vehicle==int(ship-models.begin())&&p.aiEnterOnSpawn&&r->spawnCatalog.groups.at(p.group).team==owner.player.team;
            }),"Bot launch lacks an authored ship spawn for its team");
            boardedAt=roster.ticks();
            std::cout<<roster.botName(attacker)<<" boarded "<<craft->name<<" on "<<ship->name<<" at "<<origin.x<<","<<origin.z<<" on update "<<roster.ticks()<<std::endl;
        }
        if(hull&&!bot->seated()){
            landing=bot->state().object.worldPosition();
            bf::demand(simd_distance(origin,hull->worldPosition())>100,"Bot left craft before crossing water");
            landed=true;
        }
    }
    std::cout<<"Round update "<<roster.ticks()<<" hull offset "<<(hull?simd_distance(origin,hull->worldPosition()):0)<<" tickets "<<world.conquestState()->tickets()[1]<<","<<world.conquestState()->tickets()[2]<<std::endl;
    bf::demand(humanSpawn&&landed&&world.playerState().alive,"Human and bot landing did not coexist in the round");
    r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(landing+bf::V3{9,3,10},landing+bf::V3{0,1,0}));
    capture(@"-landing.png");r->snapshotCamera.reset();
    bf::demand(r->rosterDrawnBodies>0,"Metal did not draw a hosted infantry body at the landing");
    std::cout<<"PASS human deployment, shared hull travelled "<<simd_distance(origin,hull->worldPosition())<<" m, Japanese bot landed at "<<landing.x<<","<<landing.z<<" (tick "<<roster.ticks()<<", "<<(roster.ticks()-boardedAt)/30.f<<" simulated seconds after boarding)"<<std::endl;
    if(check=="--wake-round-beach-check"){
        const auto first=roster.ticks();const auto before=human.state().object.worldPosition();
        for(unsigned n=0;n<900&&world.conquestState()->playing();++n){
            bf::JeepLiveInput input;input.soldier.forward=n<30?1.f:0.f;
            step(input);
            if(n==29)bf::demand(simd_distance(before,human.state().object.worldPosition())>.25f,"Human input stopped after the landing");
        }
        bf::demand(roster.ticks()==first+900||!world.conquestState()->playing(),"Hosted updates stopped after disembarkation");
        if(world.conquestState()->playing()){
            size_t i=0;
            while(i<world.modelCount() && &world.dynamics(i).graph.nodes.front()->object!=hull)++i;
            bf::demand(i<world.modelCount(),"Landing lost the originating hull");
            auto& graph=world.dynamics(i).graph;
            const auto entry=bf::vehicleEntryPoint(graph,0);bf::demand(bool(entry),"Craft has no driver entry");
            // The landed opponent can now kill the waiting player. Exercise E
            // with a living soldier after the real respawn wave.
            if(!world.playerState().alive){
                auto groups=world.spawnMenuGroups();
                auto spawn=std::find_if(groups.begin(),groups.end(),[&](const auto& g){return g.active&&g.team==world.playerState().team;});
                bf::demand(spawn!=groups.end()&&world.chooseSpawnGroup(spawn->id),"No friendly spawn for craft takeover");
                for(unsigned n=0;n<300&&!world.playerState().alive;++n)step();
                bf::demand(world.playerState().alive,"Human failed to redeploy after the landing");
            }
            human.state().object.setPhysicsPosition(graph.nodes[*entry]->object.worldPosition());
            bf::JeepLiveInput use;use.use=true;step(use);
            bf::demand(world.drivenModel()==i&&world.occupiedControlNode()==0,"Could not take the released landing craft");
            for(unsigned n=0;n<40;++n)step();
            std::cout<<"PASS player boarded the bot's abandoned craft"<<std::endl;
        }
        std::cout<<"PASS live human movement and "<<roster.ticks()-first<<" world updates after landing"<<std::endl;
        return;
    }
    // Drive only the test player's ordinary controls. The enemy keeps the
    // roster's own position, health, decision loop and respawn providers.
    const auto firstLife=owner.soldier()->worldGridObjectId();
    int beforeDeath=0;size_t firedAt=world.weaponShots();bool sightPicture=false;
    for(unsigned n=0;n<1500&&owner.player.alive&&world.playerState().alive;++n){
        auto* enemy=owner.soldier();const auto& bones=enemy->projectileGeometry()->skeleton();
        auto spine=bones.find("Bip01 Spine2");if(spine<0)spine=bones.find("Bip01 Head");
        bf::demand(spine>=0,"Missing soldier target bone");
        auto target=bf::originalTransformPoint(enemy->state().object.worldTransform(),bones.world.at(spine).columns[3].xyz);
        auto camera=human.cameraWorld();auto delta=target-camera.columns[3].xyz;
        const float forward=simd_dot(delta,camera.columns[2].xyz);
        bf::JeepLiveInput input;
        input.soldier.mouseX=std::atan2(simd_dot(delta,camera.columns[0].xyz),forward)*(180.f/3.14159265f)/3.f;
        input.soldier.mouseY=-std::atan2(simd_dot(delta,camera.columns[1].xyz),forward)*(180.f/3.14159265f)/2.5f;
        const float range=std::hypot(delta.x,delta.z);
        input.soldier.forward=range>13.f?1.f:0.f;
        if(!sightPicture&&range<32.f&&forward>0){
            [r updateSoldierModels];capture(@"-approach.png");sightPicture=true;
        }
        input.fire=n>8&&range<45.f;input.reload=n%120==119;
        beforeDeath=world.conquestState()->tickets().at(owner.player.team);
        step(input);
    }
    bf::demand(!owner.player.alive&&world.playerState().alive,"Human could not shoot the landed soldier");
    bf::demand(world.conquestState()->tickets().at(owner.player.team)<beforeDeath,"Bot death did not cost its side a ticket");
    std::cout<<"Player killed landed soldier "<<roster.botName(attacker)<<"; tickets "<<beforeDeath<<" -> "
             <<world.conquestState()->tickets().at(owner.player.team)<<", weapon shots since landing "<<world.weaponShots()-firedAt<<std::endl;
    for(unsigned n=0;n<2400&&!owner.player.alive&&world.conquestState()->playing();++n)step();
    bf::demand(owner.player.alive&&owner.soldier()->worldGridObjectId()!=firstLife,"Dead bot did not respawn with a fresh soldier identity");
    std::cout<<"PASS human fire, shared tickets and bot respawn at tick "<<roster.ticks()<<std::endl;

}
