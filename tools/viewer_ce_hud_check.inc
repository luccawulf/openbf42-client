// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_CE_HUD")){
    bf::demand(active->eagleHud&&active->collectibles,"Missing locally imported CE map or pickups");
    auto& world=*active->jeepWorld;
    auto* inventory=world.soldierInventory();
    bf::demand(inventory&&inventory->acquiredEagleWeapons()==std::set<int>{2,3,7,9,10},
        "Unexpected multiplayer starting inventory");
    bf::demand(!inventory->select(6,0,0),"Uncollected rocket launcher was selectable");
    active->spawnMenu.close();[active updateSpawnMenu:0];
    const auto key=[&](NSEventType type,unsigned short code,NSString* chars){
        return [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
            windowNumber:self.window.windowNumber context:nil characters:chars charactersIgnoringModifiers:chars isARepeat:NO keyCode:code];
    };
    active->radioWheel.enabled=true;
    bf::demand(![active canUseRadioWheel],"CE admitted the BF radio wheel");
    [self keyDown:key(NSEventTypeKeyDown,12,@"q")];[self keyUp:key(NSEventTypeKeyUp,12,@"q")];
    bf::demand(!active->radioWheel.open&&active->eagleItemMenuUntil>CACurrentMediaTime(),"Empty Q did not open the CE item selector");
    auto& supplies=*active->collectibles;
    for(const auto& def:supplies.definitions)if(def.vehicleSupply())supplies.carry(def);
    const auto* was=supplies.selectedSupply();
    bf::demand(was&&supplies.carriedSupplies().size()>=2,"Need at least two carried original items");
    [self keyDown:key(NSEventTypeKeyDown,12,@"q")];[self keyUp:key(NSEventTypeKeyUp,12,@"q")];
    bf::demand(was!=supplies.selectedSupply()&&!active->radioWheel.open,"Q failed to change carried item");
    auto snapshot=[&](NSString* suffix){
        [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:suffix] width:960 height:640];
    };
    active->eagleItemMenuUntil=CACurrentMediaTime()+4;
    snapshot(@"-ce-items.png");
    [self keyDown:key(NSEventTypeKeyDown,48,@"\t")];
    bf::demand(active->eagleMapHeld&&!active->scoreboardHeld,"Tab did not open the original paper map");
    snapshot(@"-ce-map.png");
    const auto imageFile=[&](NSString* suffix){
        auto path=[output.stringByDeletingPathExtension stringByAppendingString:suffix];
        return [[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:path]];
    };
    const auto differences=[&](NSString* first,NSString* second,bf::V2 p,int radius){
        auto a=imageFile(first),b=imageFile(second);
        bf::demand(a&&b&&a.bitsPerPixel==32&&b.bitsPerPixel==32,"Missing CE HUD comparison");
        int changed=0;
        for(int y=std::max(0,int(p.y)-radius);y<std::min(int(a.pixelsHigh),int(p.y)+radius);++y)
            for(int x=std::max(0,int(p.x)-radius);x<std::min(int(a.pixelsWide),int(p.x)+radius);++x){
                auto* ap=a.bitmapData+y*a.bytesPerRow+x*4;auto* bp=b.bitmapData+y*b.bytesPerRow+x*4;
                if(std::memcmp(ap,bp,3))++changed;
            }
        return changed;
    };
    const auto& local=world.playerState();
    auto selfPoint=active->eagleHud->mapPoint(world.controlledObjectWorld(*active->physicsPreview).columns[3].xyz);
    bf::ObjectNode* controlled=nullptr;bf::V2 vehiclePoint{};
    for(size_t i=0;i<world.modelCount();++i){
        auto* model=&world.dynamics(i).graph.nodes.front()->object;
        auto p=active->eagleHud->mapPoint(model->worldPosition());
        if(p.x>80&&p.x<560&&p.y>20&&p.y<460&&simd_length(p-selfPoint)>25){
            controlled=model;vehiclePoint=bf::UiViewport(960,640).project(p*1.25f);break;
        }
    }
    bf::demand(controlled,"Missing distinct vehicle position for teammate marker");
    bf::RespawnPlayer friendly{};friendly.team=local.team;friendly.id=local.id+100;
    bf::SoldierPlayerOwner ally(friendly,true);ally.bindCanonicalControl(controlled);ally.player.alive=true;
    auto priorOwners=world.hostedDamagePlayers;world.hostedDamagePlayers={&world.localPlayerOwner(),&ally};
    snapshot(@"-ce-friendly-vehicle.png");
    ally.player.team^=1;
    snapshot(@"-ce-enemy-vehicle.png");
    world.hostedDamagePlayers=std::move(priorOwners);
    bf::demand(differences(@"-ce-map.png",@"-ce-friendly-vehicle.png",vehiclePoint,12)>5&&
        differences(@"-ce-map.png",@"-ce-enemy-vehicle.png",vehiclePoint,12)==0,
        "CE map did not distinguish friendly occupied vehicle from opponent");
    [self keyUp:key(NSEventTypeKeyUp,48,@"\t")];
    bf::demand(!active->eagleMapHeld&&!active->scoreboardHeld,"CE paper map stuck after key release");
    active->eagleItemMenuUntil=0;
    snapshot(@"-ce-hud.png");
    const auto press=[&](unsigned short code,NSString* chars){
        [self keyDown:key(NSEventTypeKeyDown,code,chars)];[self keyUp:key(NSEventTypeKeyUp,code,chars)];
    };
    press(40,@"k");press(0,@"a");
    bf::demand(active->ingameChat.channel()==bf::ChatChannel::Team&&active->ingameChat.text()=="a","CE K team chat entry failed");
    snapshot(@"-ce-team-edit.png");
    press(36,@"\r");bf::demand(!active->ingameChat.active()&&active->conquestMessages.radioMessages().back().text.find("member ")!=std::string::npos,"CE team message failed to publish");
    press(38,@"j");press(11,@"b");
    bf::demand(active->ingameChat.channel()==bf::ChatChannel::All,"CE J global chat entry failed");
    press(36,@"\r");snapshot(@"-ce-chat-sent.png");
    auto viewport=bf::UiViewport(960,640);
    bf::demand(differences(@"-ce-hud.png",@"-ce-team-edit.png",viewport.project({40,480}),24)>5&&
        differences(@"-ce-hud.png",@"-ce-chat-sent.png",viewport.project({40,50}),24)>5,
        "CE editor or published chat text was invisible");
    std::cout<<"PASS CE starting equipment, Tab paper map, two-player vehicle marker, Q inventory, J/K chat and native HUD"<<std::endl;
}
