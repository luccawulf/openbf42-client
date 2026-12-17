// SPDX-License-Identifier: GPL-3.0-or-later
// The in-game console (0.15.0, game_console.hpp): ~ opens and closes it, as the original's. Included
// within TerrainView's implementation, beside the chat. Its commands act on the running game: the ones
// the original's players reach for (the frame rate, the field of view, the view distance, the light
// and fog, the mouse, restarting and changing the map), each showing its value when given none.
- (void)setUpConsole {
    static bool done=false;if(done)return;done=true;
    __weak TerrainView* weakSelf=self;
    { // what was typed and what's bound, kept between sessions (0.18.0)
        auto& console=bf::theGameConsole();NSUserDefaults* defaults=NSUserDefaults.standardUserDefaults;
        std::vector<std::string> lines;
        for(id line in [defaults arrayForKey:@"OpenBF42ConsoleHistory"])if([line isKindOfClass:NSString.class])lines.push_back([line UTF8String]);
        console.setHistory(lines);
        NSDictionary* binds=[defaults dictionaryForKey:@"OpenBF42ConsoleBinds"];
        if(!binds)console.binds["F11"]="openbf42.photo"; // photo mode's key until the binds are first changed
        for(id key in binds)if([key isKindOfClass:NSString.class]&&[binds[key] isKindOfClass:NSString.class])console.binds[[key UTF8String]]=[binds[key] UTF8String];
        console.changed=[]{
            auto& c=bf::theGameConsole();NSMutableArray* history=[NSMutableArray array];NSMutableDictionary* keys=[NSMutableDictionary dictionary];
            for(const auto& line:c.history())[history addObject:[NSString stringWithUTF8String:line.c_str()]];
            for(const auto& [key,line]:c.binds)keys[[NSString stringWithUTF8String:key.c_str()]]=[NSString stringWithUTF8String:line.c_str()];
            [NSUserDefaults.standardUserDefaults setObject:history forKey:@"OpenBF42ConsoleHistory"];
            [NSUserDefaults.standardUserDefaults setObject:keys forKey:@"OpenBF42ConsoleBinds"];
        };
    }
    bf::gameConsoleFiles()=[weakSelf](const std::string& name)->std::optional<std::string>{ // run and include: the active mod's files
        TerrainView* view=weakSelf;auto* r=view?view.renderer:nil;
        if(!r||!r->gameMod)return {};
        for(const auto& path:{name,name+".con"}){
            const auto file=r->gameMod->resolveFile(path);if(file.empty())continue;
            std::ifstream input(file);if(input)return std::string(std::istreambuf_iterator<char>(input),{});
        }
        return {};
    };
    using Args=std::vector<std::string>;using Result=bf::AiStartupCommandResult;
    auto ok=[](std::string shown){return Result{bf::AiStartupCommandStatus::Applied,std::move(shown)};};
    auto bad=[](std::string why){return Result{bf::AiStartupCommandStatus::Rejected,std::move(why)};};
    auto number=[](const std::string& text,float& out){
        std::istringstream input(text);float value;std::string extra;
        if(!(input>>value)||(input>>extra)||!std::isfinite(value))return false;
        out=value;return true;
    };
    auto value=[](float v){char text[32];std::snprintf(text,sizeof(text),"%g",double(v));return std::string(text);};
    auto& c=bf::theGameConsole();
    // The frame rate in the corner, and the frame timings' graph.
    c.add({"console.showFPS","<0|1>",[ok,bad](const Args& a)->Result{
        auto& console=bf::theGameConsole();
        if(a.empty())return ok("console.showFPS "+std::string(console.showFps?"1":"0"));
        if(a[0]!="0"&&a[0]!="1")return bad("console.showFPS takes 0 or 1");
        console.showFps=a[0]=="1";return ok({});
    }});
    c.alias("fps","console.showFPS");
    c.add({"console.showStats","<0|1>",[weakSelf,ok,bad](const Args& a)->Result{
        TerrainView* view=weakSelf;auto* r=view?view.renderer:nil;if(!r)return bad("No game running");
        if(a.empty())return ok("console.showStats "+std::string(r->frameMonitor?"1":"0"));
        if(a[0]!="0"&&a[0]!="1")return bad("console.showStats takes 0 or 1");
        if(a[0]=="0")r->frameMonitor=nullptr;else if(!r->frameMonitor)r->frameMonitor=std::make_shared<bf::FrameMonitor>();
        return ok({});
    }});
    // The view: its width (radians, as renderer.fieldOfView in the game's scripts) and how far it reaches.
    c.add({"renderer.fieldOfView","<radians>",[weakSelf,ok,bad,number,value](const Args& a)->Result{
        TerrainView* view=weakSelf;auto* r=view?view.renderer:nil;if(!r)return bad("No game running");
        if(a.empty())return ok("renderer.fieldOfView "+value(r->startupWorldFieldOfView));
        float v=0;if(a.size()!=1||!number(a[0],v)||v<.2f||v>2.8f)return bad("renderer.fieldOfView takes radians, 0.2 to 2.8");
        r->startupWorldFieldOfView=v;r->vehicleViewSettings.fieldOfView=v;
        if(r->jeepWorld)r->jeepWorld->configureSoldierView(v);
        return ok({});
    }});
    c.add({"game.setViewDistance","<metres>",[weakSelf,ok,bad,number,value](const Args& a)->Result{
        TerrainView* view=weakSelf;auto* r=view?view.renderer:nil;if(!r)return bad("No game running");
        if(a.empty())return ok("game.setViewDistance "+value(r->fog.viewDistance));
        float v=0;if(a.size()!=1||!number(a[0],v)||v<10||v>5000)return bad("game.setViewDistance takes metres, 10 to 5000");
#if TARGET_OS_IPHONE
        r->weatherBaseFog.setViewDistance(v);[r applyWeatherFog]; // the weather's and the dawn's over it again
#else
        r->fog.setViewDistance(v);
#endif
        if(r->remoteView)r->remoteView->setViewDistance(r->fog.viewDistance);
        return ok({});
    }});
    // The map's light and fog, as its Init.con sets them (LevelRenderSettings). Lightmapped buildings keep
    // what they were lit with when the map loaded.
    for(const char* name:{"renderer.globalAmbientColor","renderer.ambientColor","renderer.diffuseColor","renderer.specularColor",
                          "renderer.fogColorVec","renderer.fogStart","renderer.fogEnd","renderer.vertexFogEnable"}){
        const std::string command=name;const bool colour=command.find("Color")!=std::string::npos;
        c.add({command,colour?"<r/g/b>":"<value>",[weakSelf,bad,command](const Args& a)->Result{
            TerrainView* view=weakSelf;auto* r=view?view.renderer:nil;if(!r)return bad("No game running");
#if TARGET_OS_IPHONE
            bf::WorldFog& base=r->weatherBaseFog;
#else
            bf::WorldFog& base=r->fog;
#endif
            bf::LevelRenderSettings settings;settings.fog=base;settings.lighting=r->standardMeshLighting;
            const auto result=settings.command({{"console",0},command,a},false);
            if(result.status!=bf::AiStartupCommandStatus::Applied)return result;
            settings.applyTo(base,r->standardMeshLighting);
#if TARGET_OS_IPHONE
            [r applyWeatherFog];
#endif
            return Result{bf::AiStartupCommandStatus::Applied,{}};
        }});
    }
    // The mouse, as the Controls profiles set it.
    struct Mouse {const char* sensitivity;const char* invert;int which;};
    for(const Mouse m:{Mouse{"game.setInfMouseSensitivity","game.setInfMouseInvert",0},Mouse{"game.setAirMouseSensitivity","game.setAirMouseInvert",1},
                       Mouse{"game.setLandSeaMouseSensitivity","game.setLandSeaMouseInvert",2}}){
        const int which=m.which;const std::string sensitivityName=m.sensitivity,invertName=m.invert;
        c.add({sensitivityName,"<value>",[weakSelf,ok,bad,number,value,which,sensitivityName](const Args& a)->Result{
            TerrainView* view=weakSelf;auto* r=view?view.renderer:nil;if(!r)return bad("No game running");
            float& s=which==0?r->mouseSettings.sensitivity:which==1?r->airViewSettings.mouseSensitivity:r->vehicleViewSettings.mouseSensitivity;
            if(a.empty())return ok(sensitivityName+" "+value(s));
            float v=0;if(a.size()!=1||!number(a[0],v)||v<0||v>100)return bad(sensitivityName+" takes a value from 0 to 100");
            s=v;return ok({});
        }});
        c.add({invertName,"<0|1>",[weakSelf,ok,bad,which,invertName](const Args& a)->Result{
            TerrainView* view=weakSelf;auto* r=view?view.renderer:nil;if(!r)return bad("No game running");
            bool& i=which==0?r->mouseSettings.invert:which==1?r->airViewSettings.invert:r->vehicleViewSettings.invert;
            if(a.empty())return ok(invertName+" "+std::string(i?"1":"0"));
            if(a.size()!=1||(a[0]!="0"&&a[0]!="1"))return bad(invertName+" takes 0 or 1");
            i=a[0]=="1";return ok({});
        }});
    }
    // The map: restart it, change it, or go on to the next.
    c.add({"admin.restartMap","",[weakSelf,ok,bad](const Args&)->Result{
        TerrainView* view=weakSelf;auto* r=view?view.renderer:nil;if(!r)return bad("No game running");
        if(!r->jeepWorld)return bad("Online, only the server restarts the map");
        r->pendingRoundAction=bf::ConquestRoundAction::Replay;r->restartsSameMap=true;bf::theGameConsole().open=false;return ok("Restarting the map");
    }});
    c.add({"admin.changeMap","<map> [gameMode] [mod]",[weakSelf,bad](const Args& a)->Result{
        TerrainView* view=weakSelf;if(!view)return bad("No game running");
        if(a.empty())return bad("admin.changeMap takes a map's name, as admin.changeMap El_Alamein");
        return [view consoleLoadMap:a[0] next:NO];
    }});
    c.add({"admin.runNextLevel","",[weakSelf,bad](const Args&)->Result{
        TerrainView* view=weakSelf;if(!view)return bad("No game running");
        return [view consoleLoadMap:std::string() next:YES];
    }});
    // The test switches (0.18.0): the client's own effects off and on while playing, for measuring.
    for(const auto& sw:bf::clientSwitches().all()){
        const std::string name=std::string("openbf42.")+sw.name;bool* flag=sw.value;
        c.add({name,"<0|1>",[ok,bad,name,flag](const Args& a)->Result{
            if(a.empty())return ok(name+" "+std::string(*flag?"1":"0"));
            if(a.size()!=1||(a[0]!="0"&&a[0]!="1"))return bad(name+" takes 0 or 1");
            *flag=a[0]=="1";return ok({});
        }});
    }
#if TARGET_OS_IPHONE
    c.add({"openbf42.profile","",[weakSelf,ok,bad](const Args&)->Result{
        TerrainView* view=weakSelf;auto* r=view?view.renderer:nil;if(!r||(!r->jeepWorld&&!r->remoteLevel))return bad("No round running");
        openbf42StartProfile();return ok("Measuring what each effect costs: stand still and look the same way for a minute");
    }});
#endif
    c.add({"openbf42.hud","<0|1>",[weakSelf,ok,bad](const Args& a)->Result{
        TerrainView* view=weakSelf;auto* r=view?view.renderer:nil;if(!r)return bad("No game running");
        if(a.empty())return ok("openbf42.hud "+std::string(r->hudHidden?"0":"1"));
        if(a.size()!=1||(a[0]!="0"&&a[0]!="1"))return bad("openbf42.hud takes 0 or 1");
        r->hudHidden=a[0]=="0";return ok({});
    }});
    c.add({"game.listPlayers","",[weakSelf,ok,bad](const Args&)->Result{
        TerrainView* view=weakSelf;auto* r=view?view.renderer:nil;if(!r||(!r->jeepWorld&&!r->remoteLevel))return bad("No round running");
        const auto state=[r scoreboardState];std::string out;
        for(const auto& [list,team]:{std::pair<const char*,const char*>{"Scoreboard/AxisScoreboardList","Axis"},{"Scoreboard/AlliedScoreboardList","Allies"}}){
            const auto found=state.lists.find(list);if(found==state.lists.end())continue;
            out+=(out.empty()?"":"\n")+std::string(team)+":";
            for(const auto& row:found->second.rows){
                std::string line;for(const auto& cell:row)if(!cell.text.empty())line+=(line.empty()?"":"  ")+cell.text;
                if(!line.empty())out+="\n  "+line;
            }
        }
        return ok(out.empty()?"No players":out);
    }});
    // Photo mode: the game paused, the HUD hidden, a free camera; Return saves to Photos, Escape leaves.
    c.add({"openbf42.photo","<0|1>",[weakSelf,ok,bad](const Args& a)->Result{
        TerrainView* view=weakSelf;auto* r=view?view.renderer:nil;if(!r||(!r->jeepWorld&&!r->remoteLevel))return bad("No round running");
        const bool on=a.empty()?!r->photo.active:a[0]=="1";
        [view setPhotoMode:on];
        return ok(on?"Photo mode: WASD, Q and E fly (Shift faster), the mouse turns; Return saves to Photos; Escape leaves":"");
    }});
    c.print("OpenBF42 console. Tab completes a command, Tab twice lists them; ~ or Escape closes it.");
}
// Photo mode (0.18.0) on or off: a local game paused while it's on.
- (void)setPhotoMode:(BOOL)on {
    auto* r=self.renderer;if(!r||on==r->photo.active)return;
    if(on){
        [self clearHeldInput]; // nothing held carries on (running, firing) while the camera flies (the controller's: app.mm)
        r->photo=bf::PhotoMode{};r->photo.start(r->lastCamera);r->photoClock=0;bf::theGameConsole().open=false;
        r->photoPaused=r->jeepWorld&&!r->gamePaused;if(r->photoPaused)[r togglePause];
    }else{
        r->photo.active=false;r->snapshotCamera.reset();[self clearHeldInput]; // the photo keys still down don't move the soldier
        if(r->photoPaused&&r->gamePaused)[r togglePause];
        r->photoPaused=false;
    }
}
- (void)photoSave {
    auto* r=self.renderer;if(!r||!r->photo.active)return;
    const CGSize size=self.drawableSize;
    try{
#if TARGET_OS_IPHONE
        [r snapshot:@"photos" width:NSUInteger(size.width) height:NSUInteger(size.height) worldOnly:YES];
        bf::theGameConsole().print("Saved to Photos");
#else
        NSString* path=[NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"OpenBF42-%.0f.png",CFAbsoluteTimeGetCurrent()]];
        [r snapshot:path width:NSUInteger(size.width) height:NSUInteger(size.height) worldOnly:YES];
        bf::theGameConsole().print(std::string("Saved ")+path.UTF8String);
#endif
        std::cout<<"[photo] saved "<<size.width<<"x"<<size.height<<std::endl;
    }catch(const std::exception& e){std::cout<<"[photo] "<<e.what()<<std::endl;}
}
// Photo mode's keys: W, A, S, D (or the arrows) fly, E and Space rise, Q and C sink, Shift is faster; Return
// saves; Escape leaves. Every other key is kept from the paused game (~ still opens the console).
- (BOOL)handlePhotoKey:(NSEvent*)e down:(BOOL)down {
    auto* r=self.renderer;if(!r||!r->photo.active||e.keyCode==50||e.keyCode==10||bf::theGameConsole().open)return NO; // the console types while open
    auto& p=r->photo;p.fast=(e.modifierFlags&NSEventModifierFlagShift)!=0;
    switch(e.keyCode){
    case 13:case 126:p.forward=down;break;
    case 1:case 125:p.back=down;break;
    case 0:case 123:p.left=down;break;
    case 2:case 124:p.right=down;break;
    case 14:case 49:p.up=down;break;
    case 12:case 8:p.down=down;break;
    case 36:case 76:if(down&&!e.isARepeat)[self photoSave];break;
    case 53:case 103:if(down)[self setPhotoMode:NO];break; // Escape or F11
    default:break;
    }
    return YES;
}
// A local game's map changed from the console, as Instant Battle starts one, with as many bots.
- (bf::AiStartupCommandResult)consoleLoadMap:(const std::string&)wanted next:(BOOL)next {
    using Result=bf::AiStartupCommandResult;
    auto* r=self.renderer;
    if(!r||!r->jeepWorld)return Result{bf::AiStartupCommandStatus::Rejected,"Online, only the server changes the map"};
    if(frontLevels.empty()||!frontSettings)return Result{bf::AiStartupCommandStatus::Rejected,"No map list here: start a game from Instant Battle first"};
    auto key=[](std::string s){for(auto& ch:s)ch=ch==' '?'_':char(std::tolower(static_cast<unsigned char>(ch)));return s;};
    size_t found=frontLevels.size();
    if(next){
        found=0;
        for(size_t i=0;i<frontLevels.size();++i)if(frontLevels[i].archive==r->levelArchive){found=(i+1)%frontLevels.size();break;}
    }else for(size_t i=0;i<frontLevels.size();++i)if(key(frontLevels[i].name)==key(wanted)){found=i;break;}
    if(found>=frontLevels.size()){
        std::string names;for(const auto& level:frontLevels)names+=" "+level.name;
        return Result{bf::AiStartupCommandStatus::Rejected,"No map called "+wanted+". The maps:"+names};
    }
    const auto& level=frontLevels[found];
    if(!level.playerLimit[frontTeam])return Result{bf::AiStartupCommandStatus::Rejected,level.name+" has no singleplayer setup"};
    const unsigned bots=frontSettings->match(*level.playerLimit[frontTeam],frontTeam).players-1;
    const std::string name=level.name;
    bf::theGameConsole().open=false;
    dispatch_async(dispatch_get_main_queue(),^{ // after this key's handling: the round it came from is let go
        [self showFrontMenu:nil];[self goFront:bf::RetailFrontPage::InstantBattle];
        if(found<frontLevels.size()){frontSelection=found;[self beginFrontLoadWithBots:bots];}
    });
    return Result{bf::AiStartupCommandStatus::Applied,"Loading "+name};
}
// The console's keys: ~ (or the key left of 1 on other keyboards) opens it in a round; while it's
// open it takes every key, so nothing reaches the game.
- (BOOL)handleConsoleKey:(NSEvent*)e {
    auto* r=self.renderer;if(!r)return NO;
    [self setUpConsole]; // the keys bound in an earlier session work before the console is ever opened
    auto& c=bf::theGameConsole();
    const bool consoleKey=e.keyCode==50||e.keyCode==10;
    if(!c.open&&!consoleKey&&!e.isARepeat&&(r->jeepWorld||r->remoteLevel)&&!(e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption))){
        const auto bound=c.binds.find(bf::consoleKeyName(e.keyCode));
        if(bound!=c.binds.end()&&bf::bindableKey(bound->first)&&playKeys.pressed([self playingKeyContext],bf::frontMacKey(e.keyCode)).empty()){c.run(bound->second);return YES;}
    }
    if(!c.open){
        if(!consoleKey||e.isARepeat||(e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption)))return NO;
        if(!r->jeepWorld&&!r->remoteLevel)return NO;
        [self setUpConsole];c.toggle();
        r->keys.clear();r->radioKeys.clear();r->pendingSeat=0;r->pendingItemScroll=0;r->pendingReload=false;r->jumpRequested=false;
        r->primaryMouseHeld=false;r->alternateMouseHeld=false;r->pendingControls.jump=false;r->pendingControls.prone=false;
        r->pendingControls.parachute=false;r->scoreboardHeld=false;heldBindings.clear(); // the player stops, as for chat
        return YES;
    }
    switch(e.keyCode){
    case 50:case 10:if(!e.isARepeat)c.toggle();return YES;
    case 53:c.toggle();return YES; // Escape: closed, without the game's menu
    case 36:case 76:c.submit();return YES;
    case 48:c.complete();return YES;
    case 51:c.backspace();return YES;
    case 117:c.erase();return YES;
    case 123:c.left();return YES;
    case 124:c.right();return YES;
    case 126:c.previous();return YES;
    case 125:c.next();return YES;
    case 115:c.home();return YES;
    case 119:c.end();return YES;
    case 116:c.scroll(8);return YES;
    case 121:c.scroll(-8);return YES;
    default:break;
    }
    NSString* text=e.characters;
    if(e.modifierFlags&NSEventModifierFlagCommand){
        if([[e.charactersIgnoringModifiers lowercaseString] isEqualToString:@"v"])text=[NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
        else return YES;
    }
    if(text.length)c.insert(text.UTF8String);
    return YES;
}
