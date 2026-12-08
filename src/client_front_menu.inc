// SPDX-License-Identifier: GPL-3.0-or-later
// Draws and hit targets come from the same installed MemeFile graph.
// The menu can select another installed game without replacing the running
// world's borrowed VFS. Its art/font cache keys retain their mod provenance.
#include "client_remote_join.inc"
#include "client_server_menu.inc"
- (void)loadFrontCatalog {
    if(frontMods)return;
    const auto mod=self.renderer->levelArchive.parent_path().parent_path().parent_path().parent_path();
    frontMods=bf::GameModCatalog::discover(mod.parent_path().parent_path());
    frontMod=frontMods->activate(mod.filename().string());
    for(size_t i=0;i<frontMods->mods().size();++i)if(bf::canonical(frontMods->mods()[i].id)==bf::canonical(frontMod->mod().id))frontModSelection=i;
    frontResources=std::make_shared<bf::Vfs>();frontMod->mountShared(*frontResources);
    frontLexicon=bf::MenuLexicon::load(*frontResources);
}
- (void)loadFrontSettings {
    if(frontControlsLayer.empty()){frontControlsLayer="CommonControlsMenu";frontControlsPage="CommonControlsPage1";frontNumbers["Options/Controls/Tab"]=1;}
    if(!frontAir){
        frontAir=savedAirSettings(*frontMod);
        [self loadFrontKeyBindings];
    }
    if(frontSettings&&frontCreate)return;
    frontSettings=bf::FrontSkirmishSettings::load(*frontMod);
    frontCreate=bf::FrontCreateSettings::load(*frontMod);
    NSString* key=[NSString stringWithFormat:@"OpenBF42MatchSettings.%s",frontMod->mod().id.c_str()];
    NSDictionary* saved=[clientPreferences dictionaryForKey:key];
    for(NSString* k in saved){id v=saved[k];const std::string binding=k.UTF8String;
        if([v isKindOfClass:NSNumber.class]){
            if(!frontSettings->set(binding,[v floatValue])&&bf::FrontCreateSettings::editable(binding)&&frontCreate->numbers.count(binding))
                frontCreate->numbers[binding]=[v floatValue];
        }else if([v isKindOfClass:NSString.class]&&frontCreate->strings.count(binding))frontCreate->strings[binding]=[v UTF8String];
    }
}
- (void)saveFrontSettings {
    if(!frontMod||!frontSettings||!frontCreate)return;
    bf::SpawnMenuView data;frontSettings->bind(data);frontCreate->bind(data);
    NSMutableDictionary* values=[NSMutableDictionary dictionary];
    for(const auto& [key,value]:data.numbers)values[[NSString stringWithUTF8String:key.c_str()]]=@(value);
    for(const auto& [key,value]:data.strings)values[[NSString stringWithUTF8String:key.c_str()]]=[NSString stringWithUTF8String:value.c_str()];
    [clientPreferences setObject:values forKey:[NSString stringWithFormat:@"OpenBF42MatchSettings.%s",frontMod->mod().id.c_str()]];
}
- (void)saveFrontAirSettings {
    if(!frontAir||!frontMod)return;
    bf::SpawnMenuView values;frontAir->bind(values);NSMutableDictionary* saved=[NSMutableDictionary dictionary];
    for(const auto& [key,value]:values.numbers)if(key.find("InputType")==std::string::npos)saved[[NSString stringWithUTF8String:key.c_str()]]=@(value);
    [clientPreferences setObject:saved forKey:airSettingsPreferenceKey(*frontMod)];
    auto* r=self.renderer;
    if(r->gameMod&&bf::canonical(r->gameMod->mod().id)==bf::canonical(frontMod->mod().id)){
        r->airViewSettings.mouseSensitivity=frontAir->mouseSensitivity;r->airViewSettings.invert=frontAir->invert;
        r->vehicleViewSettings.mouseSensitivity=frontAir->landSeaSensitivity;r->vehicleViewSettings.invert=frontAir->landSeaInvert;
    }
}
- (BOOL)setFrontNumber:(const std::string&)key value:(float)value {
    if(key=="Join/AddServer/Port"){frontServerPort=uint32_t(std::clamp(value,0.f,999999.f));return YES;}
    if(key=="Join/AddServer/ShowAddServer"||key=="Join/Disconnect/ShowDisconnectConfirm"||
       key=="InfoErrorMessage/ShowInfoText"){frontNumbers[key]=value;return YES;}
    if(key.rfind("Headings/Flags/",0)==0||key.rfind("ServerInfo/Transition",0)==0||
       key=="Filter/NonPasswordFilter"||key=="Filter/DedicatedOnlyFilter"||key=="Filter/NonEmptyOnlyFilter"||
       key=="Filter/FavoritesOnlyFilter"||key=="Filter/PureOnlyFilter"||key=="Filter/OfficialOnlyFilter"||key=="Filter/PunkbusterOnlyFilter"){
        frontNumbers[key]=value;return YES;
    }
    if(frontAir&&frontAir->set(key,value))return YES;
    if(key=="Options/Controls/Tab"||key=="Options/Controls/WaitForKey"||key=="Options/Controls/Alternate"||
       key=="Options/Controls/Key/ActiveKey"||key=="Options/Controls/Key/DefineKeyX"||key=="Options/Controls/Key/DefineKeyY"||
       key=="Options/Controls/ShowControlsConfirmation"){frontNumbers[key]=value;return YES;}
#if TARGET_OS_IPHONE
    if(frontDevice.set(key,value)){[self applyDeviceSettings];return YES;}
    if(key.rfind("OpenBF42/Video/",0)==0){openbf42SetMoreVideo(key,value);return YES;} // the More page
#endif
    if(frontSettings->set(key,value))return YES;
    if(bf::FrontCreateSettings::editable(key)&&frontCreate->numbers.count(key)){frontCreate->numbers[key]=value;return YES;}
    return NO;
}
- (void)finishFrontEdit {
    if(!frontEditing)return;
    auto found=frontNumericEdits.find(frontEditBinding);
    if(found!=frontNumericEdits.end()){
        for(const auto& w:frontLayout.widgets)if(w.binding==frontEditBinding&&w.numeric){
            const long long input=strtoll(found->second.c_str(),nullptr,10);
            double bounded=double(input);
            if(w.minimum!=-1)bounded=std::max(bounded,double(w.minimum));
            if(w.maximum!=-1)bounded=std::min(bounded,double(w.maximum));
            [self setFrontNumber:w.binding value:float(bounded)];break;
        }
        frontNumericEdits.erase(found);[self saveFrontSettings];
    }
    frontEditing=NO;frontSelectAll=NO;
}
- (void)filterFrontLevels {
    frontLevels.clear();frontSelection=0;frontFirstRow=0;frontRotation.clear();frontAvailable.clear();frontRotationSelection=frontRotationFirst=0;
    if(frontCatalog.empty())frontCatalog=bf::FrontLevel::catalog(*frontMod);
    const bool instant=frontPage==bf::RetailFrontPage::InstantBattle;
    const std::string mode=frontCreate->numbers.at("Host/Create/GameType")==4?"coop":"conquest";
    if(instant)frontLevels=bf::FrontLevel::skirmishRows(frontCatalog,*frontResources,*frontLexicon);
    else for(const auto& level:frontCatalog){
        const bool available=std::any_of(level.modes.begin(),level.modes.end(),[&](const auto& name){return bf::canonical(name)==mode;});
        if(available)frontLevels.push_back(level);
    }
    for(size_t i=0;i<frontLevels.size();++i)frontAvailable.push_back(i);
    const bool freshSkirmish=instant&&frontListPictures.returningToSkirmish&&!frontListPictures.initialSkirmishThumbnail.has_value();
    if(!freshSkirmish)for(size_t i=0;i<frontLevels.size();++i)
        if(bf::canonical(frontLevels[i].archive.string())==bf::canonical(self.renderer->levelArchive.string()))frontSelection=i;
    frontPreviewSelection=frontSelection;
    if(instant&&!frontLevels.empty()&&!frontLevels[frontSelection].available[frontTeam])frontTeam=3-frontTeam;
}
- (void)activateFrontMod {
    if(!frontMods||frontModSelection>=frontMods->mods().size())return;
    try{
        auto selected=frontMods->activate(frontMods->mods()[frontModSelection].id);
        for(const auto& warning:selected.mod().originalConsoleWarnings)
            std::clog<<warning.source.file<<':'<<warning.source.line<<": "<<warning.message<<'\n';
        auto resources=std::make_shared<bf::Vfs>();selected.mountShared(*resources);
        auto graph=bf::RetailFrontMenu::load(*resources);auto lexicon=bf::MenuLexicon::load(*resources);
        frontMod=std::move(selected);frontResources=std::move(resources);frontGraph=std::move(graph);frontLexicon=std::move(lexicon);
        frontListPictures={};
        frontCatalog.clear();frontLevels.clear();frontSettings.reset();frontCreate.reset();frontAir.reset();[self loadFrontSettings];
        frontNumbers.clear();frontMusic.reset();[self playFrontMusic:bf::FrontMusicTrack::Menu];
        frontFeedback.reset();frontFeedback=std::make_unique<bf::FrontFeedback>();
        if(!frontFeedback->configure(*frontResources,frontAuditMuted?0.f:frontMusic->effectsVolume()))
            std::cout<<"[menu sound] "<<frontFeedback->lastError()<<std::endl;
        [self goFront:bf::RetailFrontPage::Home];
        self.window.subtitle=[NSString stringWithFormat:@"Active game: %s",frontMod->mod().displayName.c_str()];
    }catch(const std::exception& e){frontError=e.what();self.window.subtitle=[NSString stringWithUTF8String:frontError.c_str()];}
}
- (void)prepareFrontResources {
    auto* r=self.renderer;const auto prefix="front:"+bf::canonical(frontMod->mod().id)+":";
    for(auto& draw:frontLayout.draws){
        if(draw.localized){if(auto text=frontLexicon->find(draw.text)){draw.text=bf::menuUTF8(*text);draw.localized=false;}}
        if(!draw.texture.empty()){
            const auto key=draw.texture.rfind(prefix,0)==0?draw.texture:prefix+draw.texture;
            if(!r->menuTextures.count(key)){
                const bool menuPicture=std::find(frontLayout.loadPictures.selected.begin(),frontLayout.loadPictures.selected.end(),
                    draw.texture)!=frontLayout.loadPictures.selected.end();
                auto asset=!menuPicture&&draw.texture.rfind("../",0)!=0&&frontResources->contains(draw.texture)?bf::canonical(draw.texture):
                    bf::SpawnMenuProfile::textureAsset(*frontResources,draw.texture);
                try{
                    const auto bytes=frontResources->read(asset);
                    r->menuTextures[key]=[r uiTexture:bf::canonical(asset).substr(asset.size()-4)==".dds"?bf::decodeDDS(bytes):bf::decodeMenuTGA(bytes)];
                }catch(const std::runtime_error& error){
                    throw std::runtime_error(asset+": "+error.what());
                }
            }
            draw.texture=key;
        }
        if(!draw.font.empty()){
            const auto key=prefix+draw.font;
            if(!r->menuFonts.count(key)){auto font=bf::MenuFont::load(*frontResources,draw.font);
                r->fontTextures[key]=[r uiTexture:font.atlas];r->menuFonts.emplace(key,std::move(font));}
            draw.font=key;
        }
    }
    for(auto& w:frontLayout.widgets)if(!w.font.empty())w.font=prefix+w.font;
}

#if TARGET_OS_IPHONE
// The Sound and Video pages. Volumes act at once; graphics quality waits for the next launch.
- (void)loadDeviceSettings {
    NSDictionary* saved=[clientPreferences dictionaryForKey:@"OpenBF42DeviceSettings"];
    for(NSString* name in saved)if([saved[name] isKindOfClass:NSNumber.class])frontDevice.set(name.UTF8String,[saved[name] floatValue]);
    frontDevice.set("Options/Video/GraphicsQuality",openbf42GraphicsQuality());
    frontDevice.set("Options/Video/Lightmaps",openbf42ObjectLightmaps());frontDevice.set("Options/Video/Shadows",openbf42Shadows());
    if(saved){
        frontMusic->setLevels(frontDevice.musicGain(),frontDevice.effectsGain());bf::NativeVehicleAudio::setOutputLevel(frontDevice.worldGain());
    }else frontDevice.startFrom(frontMusic->configuredMusicVolume());
}
- (void)applyDeviceSettings {
    [self musicPlayer].setLevels(frontDevice.musicGain(),frontDevice.effectsGain());
    bf::NativeVehicleAudio::setOutputLevel(frontDevice.worldGain());
    if(openbf42ObjectLightmaps()!=frontDevice.lightmaps()||openbf42Shadows()!=frontDevice.shadows())openbf42SetLight(frontDevice.lightmaps(),frontDevice.shadows());
    if(openbf42GraphicsQuality()!=frontDevice.graphicsQuality())openbf42SetGraphicsQuality(frontDevice.graphicsQuality());
    if(frontDevice.musicGain()>0&&!frontMusic->playing())[self playFrontMusic:bf::FrontMusicTrack::Menu]; // the profile had music off
    NSMutableDictionary* values=[NSMutableDictionary dictionary];
    frontDevice.saved([&](const std::string& name,float value){values[[NSString stringWithUTF8String:name.c_str()]]=@(value);});
    [clientPreferences setObject:values forKey:@"OpenBF42DeviceSettings"];
}
- (void)finishDeviceSettings { // menu clicks keep the volume they were loaded with
    if(frontFeedback&&frontResources)frontFeedback->configure(*frontResources,[self musicPlayer].effectsVolume());
}
#endif
- (void)stopFrontCredits { [frontCreditsTimer invalidate];frontCreditsTimer=nil; }
- (void)startFrontCredits {
    [self stopFrontCredits];frontCreditsStart=std::chrono::steady_clock::now();
    __weak TerrainView* weakSelf=self;
    frontCreditsTimer=[NSTimer timerWithTimeInterval:1./30 repeats:YES block:^(NSTimer* timer){
        TerrainView* view=weakSelf;
        if(!view||!view->frontMenu||view->frontPage!=bf::RetailFrontPage::Credits){[timer invalidate];return;}
        try{[view refreshFront];}catch(const std::exception& error){[timer invalidate];std::cerr<<"Credits: "<<error.what()<<std::endl;}
    }];
    [NSRunLoop.mainRunLoop addTimer:frontCreditsTimer forMode:NSRunLoopCommonModes];
}
- (bf::FrontMusic&)musicPlayer {
    if(!frontMusic){
        frontMusic=std::make_unique<bf::FrontMusic>();
        const auto mod=self.renderer->levelArchive.parent_path().parent_path().parent_path().parent_path();
        const bool configured=frontMod?frontMusic->configure(*frontMod):frontMusic->configure(mod);
        frontMusic->setMenuMuted(frontMenuMusicMuted);
#if TARGET_OS_IPHONE
        [self loadDeviceSettings];
#endif
        if(!configured)std::cerr<<"Menu music: "<<frontMusic->lastError()<<'\n';
    }
    return *frontMusic;
}
- (void)toggleMenuMusic:(id)sender {
    (void)sender;
    frontMenuMusicMuted=!frontMenuMusicMuted;
    [self musicPlayer].setMenuMuted(frontMenuMusicMuted);
}
- (void)playFrontMusic:(bf::FrontMusicTrack)track {
    if(![self musicPlayer].play(track))std::cerr<<"Menu music: "<<frontMusic->lastError()<<'\n';
}
- (void)stopFrontIntro {
    auto* r=self.renderer;
    [frontIntroEnd invalidate];frontIntroEnd=nil;
    r->frontPlayingIntro=false;r->frontMovie.close();r->menuTextures.erase(r->frontMovieName);r->frontMovieName.clear();
    if(frontMusic)frontMusic->stop();
}
- (void)finishFrontIntro {
    if(!frontIntroEnd)return;
    [self stopFrontIntro];
    [self playFrontMusic:bf::FrontMusicTrack::Menu];[self refreshFront];
}
- (void)playFrontIntro {
    if(!frontMod||frontIntroEnd)return;
    const auto file=frontMod->resolveFile(frontMod->mod().introMovie);
    if(file.empty())return;
    auto* r=self.renderer;
    r->frontMovieName.clear();
    if(!r->frontMovie.open(file)){[self refreshFront];return;}
    const auto* picture=r->frontMovie.frame(0);
    if(!picture){[self refreshFront];return;}
    r->frontMovieName="movie:intro:"+frontMod->mod().id;
    r->menuTextures[r->frontMovieName]=[r uiTexture:*picture];
    const float scale=std::min(800.f/picture->width,600.f/picture->height);
    const float width=picture->width*scale,height=picture->height*scale;
    frontLayout={};bf::SpawnMenuDraw movie;
    movie.texture=r->frontMovieName;movie.rectangle={(800-width)/2,(600-height)/2,width,height};
    frontLayout.draws.push_back(std::move(movie));
    r->frontPlayingIntro=true;r->frontCaret.reset();r->frontFocusedEditor.reset();r->frontEditors.clear();
    [r setFrontFrame:frontLayout];
    if(frontMusic)frontMusic->stop();
    if(r->frontMovie.hasAudio())[self playFrontMusic:bf::FrontMusicTrack::Intro];
    r->frontMovieStart=std::chrono::steady_clock::now();
    __weak TerrainView* weakView=self;
    frontIntroEnd=[NSTimer scheduledTimerWithTimeInterval:r->frontMovie.duration() repeats:NO block:^(NSTimer*){[weakView finishFrontIntro];}];
}
#if TARGET_OS_IPHONE
// iOS and visionOS (0.22.9): Quit, confirmed, leaves the round by Disconnect's own path and closes the dialog; the
// app's own menu then shows in front of the game (ios/app.mm parkGame), since an app does not quit itself there.
- (void)leaveForLauncher {
    frontNumbers.erase("Exit/ShowExit");
    auto* round=self.renderer;
    if(round->remoteLevel||round->jeepWorld||round->infantryEncounter)[self returnToFrontAfterRound];
    else [self refreshFront];
}
#endif
- (void)returnToFrontAfterRound {
    // DoneSkirmish requests +goToInterface 0 after the debriefing fade.
    [self loadFrontCatalog];
    Renderer* old=self.renderer;
    const bool returningToSkirmish=!old->remoteLevel&&!frontCreateLoading&&(old->jeepWorld||old->infantryEncounter);
    if(returningToSkirmish){
        // DoneSkirmish restarts into an idle menu. GameClient no longer
        // exists, so the next Join cannot take the direct restart route.
        frontGameCreated=false;
        frontListPictures={};
        frontListPictures.returningToSkirmish=true;
    }
    Renderer* home=[[Renderer alloc] initForMenu:*frontResources level:old->levelArchive game:*frontMod];
    home->levelAssetsOwner=frontResources;home->focused=old->focused;
    [self stopHostedTimer];[self releaseMouseCapture];[self cancelFrontServerWork];
    frontNumbers.erase("Join/Disconnect/ShowDisconnectConfirm");
    old->menuVisibilityChanged={};old->roundFinished={};[old unloadLocalRound];
    frontHostedName.clear();frontNext=nil;frontLevelReady=NO;
    frontRemoteLoad.reset();frontRemoteContent.reset();frontRemoteBridge.reset();
    self.renderer=home;self.delegate=home;[self bindDeploymentControls];
    self.window.title=@"OpenBF42 Client";
    [self showFrontPage:returningToSkirmish?bf::RetailFrontPage::InstantBattle:bf::RetailFrontPage::Home];
}
#if !TARGET_OS_IPHONE
- (void)auditDisconnectButton {
    auto* round=self.renderer;
    const bool remote=bool(round->remoteLevel);
    [self showFrontMenu:nil];
    auto click=[&](const std::string& action,bool opening){
        for(const auto& button:frontLayout.buttons){
            if(button.action!=action)continue;
            if(action=="Join/Disconnect/ShowDisconnectConfirm"){
                auto write=button.numericWrites.find(action);
                if(write==button.numericWrites.end()||bool(write->second)!=opening)continue;
            }
            const auto rect=button.rectangle;
            [self clickFront:bf::V2{rect[0]+rect[2]*.5f,rect[1]+rect[3]*.5f}];return;
        }
        throw std::runtime_error("Missing authored Disconnect action "+action);
    };
    click("Join/Disconnect/ShowDisconnectConfirm",true);
    bf::demand(frontNumbers["Join/Disconnect/ShowDisconnectConfirm"]==1,"Disconnect failed to request confirmation");
    click("Join/Disconnect/ShowDisconnectConfirm",false);
    bf::demand(!frontNumbers["Join/Disconnect/ShowDisconnectConfirm"]&&self.renderer==round,"Cancel left the round");
    click("Join/Disconnect/ShowDisconnectConfirm",true);
    click("Join/Disconnect/Disconnect",false);
    bf::demand(frontMenu&&self.renderer!=round&&!self.renderer->remoteLevel&&!self.renderer->jeepWorld&&
        !frontRemoteBridge&&(!remote||frontPage==bf::RetailFrontPage::Internet),"Disconnect retained the session");
    std::cout<<"PASS Disconnect, Cancel, confirm, and return to the menu"<<std::endl;
}
#endif
- (void)closeFrontMenu:(id)sender {
    auto* renderer=self.renderer;
    if(!renderer->jeepWorld&&!renderer->infantryEncounter&&!renderer->remoteLevel)return;
    if(frontIntroEnd)[self stopFrontIntro];
    (void)sender;
    if([self ownsFrontRemoteSession])[self cancelFrontDiscovery];
    else [self cancelFrontServerWork];
    if(frontMusic)frontMusic->stop();
    if(frontFeedback)frontFeedback->stop();
    frontNumbers.clear();
    [self finishFrontEdit];[self saveFrontSettings];frontSlider.reset();frontListDrag.reset();
    frontMenu=NO;frontNext=nil;frontLevelReady=NO;frontEditing=NO;
    if(renderer->vehicleAudio)renderer->vehicleAudio->setMenuMuted(false);
    if(renderer->modExtensions&&!renderer->modExtensions->vehiclePlaylist().empty())
        renderer->vehicleMusic.setGain([self musicPlayer].configuredMusicVolume());
    [self.window invalidateCursorRectsForView:self];
    self.renderer->frontFrame.reset();self.renderer->frontBackdrop=nil;self.renderer->frontCaret.reset();self.renderer->frontFocusedEditor.reset();self.renderer->frontEditors.clear();self.renderer->frontMovie.close();self.renderer->frontMovieName.clear();self.window.subtitle=@"";
    self.clearColor=MTLClearColorMake(0.55,0.70,0.78,1);
    if(frontMusic&&!self.renderer->levelMusic.empty()&&!frontMusic->playLevel(self.renderer->levelMusic))
        std::cerr<<"Level music: "<<frontMusic->lastError()<<'\n';
    [self.window makeFirstResponder:self];[self requestMouseCapture];
}
- (void)cancelOperation:(id)sender {
    if(frontMenu)[self leaveFrontPage];else [self showFrontMenu:sender];
}
- (void)loadFrontProfiles {
    if(frontProfiles)return;
    const auto mod=self.renderer->levelArchive.parent_path().parent_path().parent_path().parent_path();
    frontProfiles=bf::FrontProfiles::installed(mod);
    auto& profiles=*frontProfiles;
    NSArray* saved=[clientPreferences arrayForKey:@"OpenBF42Profiles"];
    if(saved){
        bf::FrontProfiles restored;
        for(id row in saved){
            if(![row isKindOfClass:NSDictionary.class])continue;
            NSString* name=row[@"name"];NSString* nickname=row[@"nickname"];
            if([name isKindOfClass:NSString.class]&&name.length&&[nickname isKindOfClass:NSString.class])
                restored.set(name.UTF8String,nickname.UTF8String);
        }
        if(!restored.rows.empty())profiles=std::move(restored);
    }else if(auto migrated=[clientPreferences stringForKey:@"OpenBF42PlayerName"]){
        profiles.rows.at(profiles.selected).nickname=migrated.UTF8String;
    }
    if(auto active=[clientPreferences stringForKey:@"OpenBF42Profile"]){
        const auto found=profiles.find(active.UTF8String);
        if(found<profiles.rows.size())profiles.selected=found;
    }
    if(!frontStartupProfiles)frontStartupProfiles=profiles;
}
- (void)writeFrontProfiles {
    auto& profiles=*frontProfiles;
    NSMutableArray* saved=[NSMutableArray arrayWithCapacity:profiles.rows.size()];
    for(const auto& p:profiles.rows){
        [saved addObject:@{@"name":[NSString stringWithUTF8String:p.name.c_str()],
            @"nickname":[NSString stringWithUTF8String:p.nickname.c_str()]}];
    }
    [clientPreferences setObject:saved forKey:@"OpenBF42Profiles"];
    [clientPreferences setObject:[NSString stringWithUTF8String:profiles.rows.at(profiles.selected).name.c_str()]
        forKey:@"OpenBF42Profile"];
}
- (std::string)profileLabel:(const std::string&)name {
    if(name=="Custom"||name=="Default")if(auto text=frontLexicon->find(name))return bf::menuUTF8(*text);
    return name;
}
- (void)editSelectedProfile {
    auto& profiles=*frontProfiles;
    const auto& row=profiles.rows.at(profiles.selected);
    frontProfile=[self profileLabel:row.name];frontEdit=row.nickname;
    frontEditing=NO;frontEditBinding.clear();frontSelectAll=NO;
}
- (void)openProfileChooser:(BOOL)popup {
    [self loadFrontProfiles];[self editSelectedProfile];
    frontProfilePopup=popup;frontProfileFirst=0;
    [self goFront:bf::RetailFrontPage::Profile];
    for(const auto& w:frontLayout.widgets)if(w.binding=="Profile/ProfileList"&&w.visibleRows){
        if(frontProfiles->selected>=w.visibleRows)frontProfileFirst=frontProfiles->selected+1-w.visibleRows;
        break;
    }
    [self refreshFront];
}
- (void)showStartupMenu {
    // Join retrieves the local key file when needed; the front menu does not
    // depend on authentication credentials being present.
    [self showFrontMenu:nil];[self openProfileChooser:NO];
}
- (void)useFrontProfile {
    auto name=frontProfile;
    if(name==[self profileLabel:std::string("Custom")])name="Custom";
    if(name==[self profileLabel:std::string("Default")])name="Default";
    if(!bf::FrontProfiles::validName(name)){
        frontNumbers["Profile/ShowProfileError"]=1;frontEditing=NO;[self refreshFront];return;
    }
    // Profile::saveProfile redirects the protected Default selection to Custom.
    if(name=="Default")name="Custom";
    auto& profiles=*frontProfiles;
    [self saveFrontName];
    profiles.selected=profiles.set(name,frontEdit);
    [self writeFrontProfiles];frontAir.reset();[self loadFrontSettings];frontProfilePopup=false;[self goFront:bf::RetailFrontPage::Home];
}
- (void)writeSelectedProfileNickname:(const std::string&)nickname {
    [self loadFrontProfiles];
    frontProfiles->rows.at(frontProfiles->selected).nickname=nickname;
    [self writeFrontProfiles];
}
- (void)saveCurrentProfileNickname {
    [self saveFrontName];
    [self writeSelectedProfileNickname:frontEdit];
}
- (void)showFrontMenu:(id)sender {
    (void)sender;[self showFrontPage:bf::RetailFrontPage::Home];
}
- (void)showFrontPage:(bf::RetailFrontPage)page {
    self.renderer->ingameChat.cancel();
    if(self.renderer->vehicleAudio)self.renderer->vehicleAudio->setMenuMuted(true);
    self.renderer->vehicleMusic.setGain(0);
    [self clearHeldInput];[self releaseMouseCapture];
    [self loadFrontCatalog];[self loadFrontSettings];
    if(!frontGraph)frontGraph=bf::RetailFrontMenu::load(*frontResources);
    if(!frontMenu){
        auto* r=self.renderer;r->frontEditPrevious=std::chrono::steady_clock::now();
        frontEdit=r->localPlayerName;frontTeam=r->jeepWorld?r->jeepWorld->playerState().team:r->deploymentTeam;
        [self loadFrontProfiles];frontProfile=[self profileLabel:frontProfiles->rows.at(frontProfiles->selected).name];
        self.renderer->menuMouse=[self menuPoint:[self convertPoint:self.window.mouseLocationOutsideOfEventStream fromView:nil]];
        [self playFrontMusic:bf::FrontMusicTrack::Menu];
        if(!frontFeedback){
            frontFeedback=std::make_unique<bf::FrontFeedback>();
            if(!frontFeedback->configure(*self.renderer->modelAssets,frontAuditMuted?0.f:frontMusic->effectsVolume()))
                std::cerr<<"Menu feedback: "<<frontFeedback->lastError()<<'\n';
        }
    }
    frontMenu=YES;[self.window invalidateCursorRectsForView:self];self.clearColor=MTLClearColorMake(0,0,0,1);
    [self goFront:page];[self.window makeFirstResponder:self];
}
- (void)goFront:(bf::RetailFrontPage)page {
    self.renderer->frontBackdrop=nil;
    using Page=bf::RetailFrontPage;
#if TARGET_OS_IPHONE
    if(frontPage==Page::Sound&&page!=frontPage)[self finishDeviceSettings];
    if(page!=Page::Video)frontNumbers["OpenBF42/MoreVideo"]=0; // the Video page opens on itself, not on More
#endif
    if(page==Page::Credits)[self startFrontCredits];else [self stopFrontCredits];
    if(page==Page::Home||page==Page::Profile||(page==Page::InstantBattle&&frontListPictures.returningToSkirmish))frontListPictures.sawMain=true;
    else if(page==Page::Internet)frontListPictures.sawInternet=true;
    // Custom Game requests the installed icons below and records its paints in
    // refreshFront. Only activating a game replaces the menu and its history.
    else if(page!=Page::Multiplayer&&page!=Page::CustomGame&&page!=Page::Loading&&frontListPictures.unsupportedVisit.empty())
        frontListPictures.unsupportedVisit="a visit outside the startup multiplayer menu";
    if(frontPage==bf::RetailFrontPage::Internet&&page!=frontPage){
        [self cancelFrontDiscovery];
        if(frontServerConnecting&&![self ownsFrontRemoteSession]&&page!=Page::Loading)
            [self cancelFrontServerWork];
    }
    if(page==bf::RetailFrontPage::Controls&&frontPage!=page){
        [self loadFrontKeyBindings];
        frontNumbers["Options/Controls/WaitForKey"]=0;frontNumbers["Options/Controls/ShowControlsConfirmation"]=0;
    }
    if(page==bf::RetailFrontPage::Internet)[self initializeFrontServers];
    if((page==bf::RetailFrontPage::Internet||page==bf::RetailFrontPage::CustomGame)&&frontMods)
        frontListPictures.rememberInstalledGames(*frontMods);
    [self finishFrontEdit];frontSlider.reset();frontListDrag.reset();frontPage=page;frontEditing=NO;frontSelectAll=NO;frontError.clear();self.window.subtitle=@"";
    if(page==bf::RetailFrontPage::InstantBattle||page==bf::RetailFrontPage::CreateGame)[self filterFrontLevels];
    [self refreshFront];
    if(page==bf::RetailFrontPage::Internet){
        self.window.subtitle=[NSString stringWithUTF8String:frontServerStatus.c_str()];
    }
    if(page==bf::RetailFrontPage::InstantBattle){
        for(const auto& w:frontLayout.widgets)if(w.binding=="Skirmish/SkirmishLevelsList"&&w.rowHeight>0){
            auto visible=std::max(size_t(1),w.visibleRows);
            if(frontSelection<frontFirstRow)frontFirstRow=frontSelection;
            else if(frontSelection>=frontFirstRow+visible)frontFirstRow=frontSelection+1-visible;
            break;
        }
        [self refreshFront];
    }
}
- (void)leaveFrontPage {
    if(frontIntroEnd){[self finishFrontIntro];return;}
    if(frontLoadActive){frontLoadCancelled=true;return;}
    using Page=bf::RetailFrontPage;
    if(frontNumbers["InfoErrorMessage/ShowInfoText"]!=0){[self dismissFrontServerNotice];return;}
    if(frontNumbers["Join/AddServer/ShowAddServer"]!=0){frontNumbers["Join/AddServer/ShowAddServer"]=0;[self finishFrontEdit];[self refreshFront];return;}
    if(frontServerConnecting&&![self ownsFrontRemoteSession]){
        [self cancelFrontServerWork];
        if(frontPage==Page::Loading){self.renderer->frontBackdrop=nil;frontNext=nil;frontLevelReady=false;frontRemoteContent.reset();frontRemoteLoad.reset();[self playFrontMusic:bf::FrontMusicTrack::Menu];[self goFront:Page::Internet];}
        [self setFrontServerStatus:"Connection attempt cancelled."];[self refreshFront];return;
    }
    if(frontNumbers["Exit/ShowExit"]!=0){frontNumbers["Exit/ShowExit"]=0;[self refreshFront];return;}
    if(frontNumbers["Join/Disconnect/ShowDisconnectConfirm"]!=0){
        frontNumbers["Join/Disconnect/ShowDisconnectConfirm"]=0;[self refreshFront];return;
    }
    for(auto key:{"Profile/ShowProfileError","Profile/ShowDeleteProfile"})if(frontNumbers[key]!=0){frontNumbers[key]=0;[self refreshFront];return;}
    if(frontEditing){[self finishFrontEdit];[self refreshFront];return;}
    switch(frontPage){
        case Page::Home:[self closeFrontMenu:nil];return;
        case Page::Profile:if(frontProfilePopup){[self editSelectedProfile];frontProfilePopup=false;[self goFront:Page::Home];}return;
        case Page::Loading:
            self.renderer->frontBackdrop=nil;frontNext=nil;frontLevelReady=NO;
            [self setGameFocused:self.renderer->focused];
            if(frontRemoteContent){frontRemoteContent.reset();frontRemoteLoad.reset();[self playFrontMusic:bf::FrontMusicTrack::Menu];[self goFront:Page::Internet];return;}
            [self playFrontMusic:bf::FrontMusicTrack::Menu];[self goFront:Page::InstantBattle];return;
        case Page::InstantBattle:[self goFront:Page::SinglePlayer];return;
        case Page::Internet:case Page::Local:case Page::CreateGame:[self goFront:Page::Multiplayer];return;
        case Page::GeneralOptions:case Page::Controls:case Page::Sound:[self goFront:Page::Options];return;
        case Page::Video:
#if TARGET_OS_IPHONE
            if(frontNumbers["OpenBF42/MoreVideo"]!=0){frontNumbers["OpenBF42/MoreVideo"]=0;[self refreshFront];return;} // More: back to the Video page
#endif
            [self goFront:Page::Options];return;
        default:[self goFront:Page::Home];return;
    }
}
- (void)refreshFront {
    if(frontIntroEnd)return;
    [self updateCursorPresentation];
    if(!frontMenu||!frontGraph)return;
    using Page=bf::RetailFrontPage;auto* r=self.renderer;
    bf::SpawnMenuView state;state.numbers=frontNumbers;state.mouseX=r->menuMouse.x;state.mouseY=r->menuMouse.y;
    state.numbers["PlayBink"]=1;
    const bool liveHosted=r->jeepWorld||r->infantryEncounter;
    const int disconnectMode=r->remoteLevel?1:liveHosted?(frontCreateLoading?1:2):0;
    state.numbers["Join/Disconnect/ShowDisconnect"]=disconnectMode;
    state.numbers["Campaign/Team"]=frontTeam;
    NSString* version=[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"];
    state.strings["Version"]=version?version.UTF8String:"development";
    state.strings["Options/General/PlayerName"]=frontEdit;state.strings["ConfirmEdit/PlayerNameEditData"]=frontEdit;
    state.strings["Profile/ProfileName"]=frontProfile;
    if(frontPage==Page::Profile){
        state.numbers["Profile/ShowMainProfile"]=frontProfilePopup?0:1;
        state.numbers["Profile/ShowProfile"]=frontProfilePopup?1:0;
    }
    if(frontProfiles){
        auto& list=state.lists["Profile/ProfileList"];list.columns={0,250};list.totalRows=frontProfiles->rows.size();list.firstRow=frontProfileFirst;
        for(size_t i=frontProfileFirst;i<frontProfiles->rows.size();++i){
            const auto& profile=frontProfiles->rows[i];
            bf::SpawnMenuListCell nickname,name;nickname.text=profile.nickname;name.text=[self profileLabel:profile.name];
            list.rows.push_back({std::move(nickname),std::move(name)});
        }
        if(frontProfiles->selected>=frontProfileFirst)list.selectedRow=frontProfiles->selected-frontProfileFirst;
    }
    if(frontCreate)frontCreate->bind(state);
    if(frontPage==Page::GeneralOptions)frontSettings->bind(state);
    if(frontPage==Page::Credits)
        state.numbers["OpenBF42/CreditsScroll"]=45*std::chrono::duration<float>(std::chrono::steady_clock::now()-frontCreditsStart).count();
#if TARGET_OS_IPHONE
    if(frontPage==Page::Sound||frontPage==Page::Video)frontDevice.bind(state);
    if(frontPage==Page::Video){
        auto& modes=state.lists["Options/Video/DisplayModeList"];modes.columns={0};
        for(auto& name:openbf42DisplayModes()){bf::SpawnMenuListCell cell;cell.text=std::move(name);modes.rows.push_back({std::move(cell)});}
        modes.totalRows=modes.rows.size();modes.selectedRow=openbf42DisplayMode();
    }
#endif
    if(frontPage==Page::Controls){
        state.numbers["Options/Controls/WaitForKey"]=frontNumbers["Options/Controls/WaitForKey"];
        bf::bindFrontControlKeys(frontKeys,bf::frontControlsContext(frontControlsLayer),state,frontLexicon?&*frontLexicon:nullptr);
        frontAir->bind(state);state.strings["OpenBF42/ControlsLayer"]=frontControlsLayer;state.strings["OpenBF42/ControlsPageLayer"]=frontControlsPage;
    }
    if(frontPage==Page::Sound&&!frontSoundPage.empty())state.strings["OpenBF42/SoundPageLayer"]=frontSoundPage;
    if(frontEditing&&frontNumericEdits.count(frontEditBinding))state.strings[frontEditBinding]=frontNumericEdits.at(frontEditBinding);
    if(frontPage==Page::CustomGame&&frontMods){
        auto& list=state.lists["CustomGame/CustomGameList"];list.columns={0,8,170,210};list.totalRows=frontMods->mods().size();list.firstRow=frontModFirst;
        for(size_t i=frontModFirst;i<frontMods->mods().size();++i){
            const auto& mod=frontMods->mods()[i];bf::SpawnMenuListCell icon,name,version;
            name.text=mod.displayName;if(auto text=frontLexicon->find(name.text))name.text=bf::menuUTF8(*text);
            version.text=mod.version;
            // CustomGameMenu::init 0x4b5e48 and BfListBoxData column offsets.
            const auto color=bf::canonical(mod.id)==bf::canonical(frontMod->mod().id)?
                std::array<float,4>{.6796f,.7109f,.5195f,1}:std::array<float,4>{.8f,.8f,.8f,1};
            name.rgba=version.rgba=color;
            if(!mod.icon.empty()){icon.picture=mod.icon;icon.pictureRect={-5,14,16,16};}
            list.rows.push_back({icon,name,version,{}});
        }
        list.selectedRow=frontModSelection>=frontModFirst?frontModSelection-frontModFirst:SIZE_MAX;
        if(frontModSelection<frontMods->mods().size()){
            const auto& mod=frontMods->mods()[frontModSelection];
            state.strings["CustomGame/CustomGameInfo"]=mod.description;
            if(auto text=frontLexicon->find(mod.description))state.strings["CustomGame/CustomGameInfo"]=bf::menuUTF8(*text);
            state.strings["CustomGame/CustomGameUrl"]=mod.url;
            if(!mod.diagnostics.empty())state.strings["CustomGame/CustomGameInfo"]+="\n"+mod.diagnostics.front().message;
        }
    }
    if(frontPage==Page::CreateGame){
        auto& available=state.lists["Host/Create/LevelsList"];available.columns={0,18};
        available.totalRows=frontAvailable.size();available.firstRow=frontFirstRow;
        for(size_t i=frontFirstRow;i<frontAvailable.size();++i){bf::SpawnMenuListCell cell;cell.text=frontLevels.at(frontAvailable[i]).name;available.rows.push_back({{},cell});
            if(frontAvailable[i]==frontSelection)available.selectedRow=i-frontFirstRow;}
        auto& selected=state.lists["Host/Create/SelectedLevelsList"];selected.columns={0};selected.totalRows=frontRotation.size();selected.firstRow=frontRotationFirst;
        for(size_t i=frontRotationFirst;i<frontRotation.size();++i){bf::SpawnMenuListCell cell;cell.text=frontLevels.at(frontRotation[i]).name;selected.rows.push_back({cell});}
        selected.selectedRow=frontRotationSelection>=frontRotationFirst?frontRotationSelection-frontRotationFirst:SIZE_MAX;
        auto& modes=state.lists["Host/Create/GameTypeList"];modes.columns={0};
        for(const auto* key:{"CONQUEST","COOP"}){bf::SpawnMenuListCell cell;auto text=frontLexicon->find(key);
            cell.text=text?bf::menuUTF8(*text):key;std::replace(cell.text.begin(),cell.text.end(),'\n',' ');modes.rows.push_back({cell});}
        modes.selectedRow=frontCreate->numbers.at("Host/Create/GameType")==4?1:0;
    }
    if(frontPage==Page::Local){
        const bool running=!frontHostedName.empty()&&r->jeepWorld&&r->jeepWorld->conquestState();
        auto& servers=state.lists["Join/Lan/LanServerList"];servers.columns={0,20,280,340,385,445};
        if(running){
            const auto people=1+(r->wakeRoster?r->wakeRoster->botCount():0);
            bf::SpawnMenuListCell icon,name,players,ping,mode,map;
            name.text=frontHostedName;players.text=std::to_string(people)+"/"+std::to_string(r->conquestCatalog.settings.maxPlayers);
            ping.text="0";mode.text=r->rosterMode?"Coop":"Conquest";map.text=r->terrain.name;
            servers.rows.push_back({icon,name,players,ping,mode,map});servers.selectedRow=0;
            state.numbers["Join/NumPlayers"]=people;
        }else state.numbers["Join/NumPlayers"]=0;
        state.numbers["Join/NumServers"]=state.numbers["Join/TotServers"]=running?1:0;
        state.numbers["Join/ShowServerInfo"]=0;
        state.strings["ServerInfo/ServerInfoName"]="";state.strings["ServerInfo/ServerIpPort"]="";state.strings["ServerInfo/ServerPing"]="";
    }
    if(frontPage==Page::Internet)[self bindFrontServers:state];
    const size_t previewSelection=frontPage==Page::CreateGame?frontPreviewSelection:frontSelection;
    if(previewSelection<frontLevels.size()){
        const auto& level=frontLevels[previewSelection];
        if(frontPage==Page::InstantBattle){
            frontSettings->bind(state);
        }
        auto& mapList=state.lists["Skirmish/SkirmishLevelsList"];mapList.columns={0,18};mapList.totalRows=frontLevels.size();mapList.firstRow=frontFirstRow;
        for(size_t i=frontFirstRow;i<frontLevels.size();++i){
            bf::SpawnMenuListCell icon,name;
            icon.picture=frontLevels[i].serverInfoIcon;icon.pictureRect={-5,14,16,16};
            name.text=bf::menuUTF8(frontLexicon->at(frontLevels[i].name));
            mapList.rows.push_back({std::move(icon),std::move(name)});
        }
        if(frontSelection>=frontFirstRow)mapList.selectedRow=frontSelection-frontFirstRow;
        // The shared file manager has registered every level namespace. Keep
        // the authored bindings here; prepareFrontResources opens visible art.
        if(frontPage==Page::InstantBattle){
            state.strings["Skirmish/SkirmishMap"]=level.thumbnail;
            if(frontListPictures.returningToSkirmish&&!frontListPictures.initialSkirmishThumbnail)
                frontListPictures.initialSkirmishThumbnail=level.thumbnail;
        }
        if(frontPage==Page::CreateGame)state.strings["Host/Create/LevelPicture"]=level.thumbnail;
        if(frontPage==Page::Loading&&(frontRemoteContent||!frontServerConnecting)){
            auto label=[&](const std::string& value){
                if(level.localized)if(auto t=frontLexicon->find(value))return bf::menuUTF8(*t);
                return value;
            };
            const bool briefing=[self frontBriefingReady];
            if(frontRemoteLoad&&!briefing)
                for(const auto& [binding,value]:frontRemoteLoad->loadMenuValues)state.numbers[binding]=value;
            state.numbers["Load/LoadState"]=briefing?4:1;
            // StartingGame is bfMenu+4c8. LoadSinglePlayer is an action,
            // not a data variable in the original LoadMenu graph.
            state.numbers["StartingGame"]=frontRemoteContent?2:frontCreateLoading?3:0;
            state.numbers["Load/LoadPercent"]=frontLevelReady?100:frontNumbers["Load/LoadPercent"];
            state.strings["Load/LevelName"]=level.name;
            state.strings["Load/LoadPicture"]=level.loadPicture;
            state.strings["Briefing/BriefingPicture"]=level.briefingPicture;
            int briefingTeam=frontTeam;
            if(frontRemoteContent&&briefing){
                const int assigned=frontNext->remoteLevel->menuPlayer().team;
                if(assigned==1||assigned==2)briefingTeam=assigned;
            }
            state.strings["Briefing/BriefingText"]=label(level.briefing.at(briefingTeam));
            state.strings["Briefing/ObjectivesText"]=label(level.objectives.at(briefingTeam));
            state.strings["InfoMenu/InfoMenuHeading"]=level.name;
            const bool coop=frontCreateLoading&&frontCreate->numbers.at("Host/Create/GameType")==4;
            // An online CTF game says so (0.20.0); every other game is named as before.
            const bool remoteCtf=frontRemoteContent&&frontRemoteContent->level.gamePlayMode==1;
            state.strings["InfoMenu/InfoMenuGameType"]=bf::menuUTF8(frontLexicon->at(remoteCtf?bf::gameModeLexiconKey(1):coop?"COOP":"CONQUEST"));
            if(!level.conquestType.empty()&&!remoteCtf)state.strings["InfoMenu/InfoMenuGameType"]+=" "+label(level.conquestType);
            state.strings["InfoMenu/InfoMenuObjectives"]=label(level.conquestObjectives);
            const std::optional<float> hostedRatio=frontCreateLoading?std::optional<float>(frontNext?
                frontNext->conquestCatalog.settings.ticketRatio:frontCreate->match(frontTeam).ticketRatio):std::nullopt;
            frontSettings->bindWelcome(state,*frontLexicon,frontNext?&frontNext->spawnMapProfile:nullptr,100,hostedRatio);
            if(frontRemoteContent){
                // Local menu choices never stand in for remote server rules.
                for(unsigned i=1;i<=3;++i)state.strings["InfoMenu/InfoMenuGeneralInfo"+std::to_string(i)].clear();
                if(const auto& rules=frontRemoteContent->rules){
                    const auto percent=[](float value){return std::isfinite(value)&&value>=-21474800.f&&value<=21474800.f?std::to_string(int(value*100.f))+"%":std::string{};};
                    state.strings["InfoMenu/InfoMenuGeneralInfo1"]=percent(rules->soldierFriendlyFireRatio);
                    state.strings["InfoMenu/InfoMenuGeneralInfo2"]=bf::menuUTF8(frontLexicon->at(rules->allowNoseCam?"INFO_MENU_ON":"INFO_MENU_OFF"));
                    if(frontRemoteContent->level.gamePlayMode==2||frontRemoteContent->level.gamePlayMode==4)
                        state.strings["InfoMenu/InfoMenuGeneralInfo3"]=percent(rules->ticketRatioOrRounds);
                }
            }
            for(unsigned i=1;i<=5;++i)state.strings["InfoMenu/InfoMenuComments"+std::to_string(i)]="";
        }
    }
    if(frontPage==Page::Loading&&frontServerConnecting&&!frontRemoteContent){
        // InternetMenu::restartInternetJoin, before the server selects its level.
        state.numbers["StartingGame"]=2;
        state.numbers["Load/LoadState"]=1;
        state.numbers["Load/LoadPercent"]=0;
        state.numbers["Load/ShowDefaultLoadingPicture"]=!frontCatalog.empty();
        state.strings["Load/LoadPicture"]="";
        state.strings["Load/LevelName"]=bf::menuUTF8(frontLexicon->at("BRIEFING_CONNECT"))+" "+frontJoinAddress;
    }
    if(frontPage==Page::Loading&&frontServerConnecting)
        state.strings["Briefing/EscapeToCancel"]=bf::menuUTF8(frontLexicon->at("LOADING_PRESS_ESCAPE_TO_CANCEL"));
    static const std::set<std::string> supported={
        "MainNavigationIntro","IntroNavigation","PlayIntro","MainNavigationCredits",
#if TARGET_OS_IPHONE
        "SoundNavigation","VideoNavigation","Options/Sound/SaveSoundOptions","Options/Video/SaveVideoOptions","SoundOptionsPage1","SoundOptionsPage2",
#endif
        "MainNavigationSingleplayer","SingleplayerNavigation","SkirmishMenu","SkirmishNavigation","Skirmish/InitSkirmish",
        "MainNavigationOptions","OptionsNavigation","GeneralOptionsMenu","GeneralOptionsNavigation",
        "ControlsMenu","ControlsNavigation","ControlsAirMenu","CommonControlsMenu",
        "Options/Controls/SaveAllControls","Options/Controls/Air/AirMouseInvert","Options/Controls/Air/AirMouseSensitivity",
        "Options/Controls/LandSea/LandSeaMouseInvert","Options/Controls/LandSea/LandSeaMouseSensitivity",
        "Profile/ShowMainProfile","Profile/ShowProfile","Profile/InitProfile","Options/General/SaveGeneralOptions",
        "Profile/UseProfile","Profile/NewProfile","Profile/SelectProfile","Profile/ScrollDownProfileList",
        "Profile/ScrollUpProfileList","Profile/ShowDeleteProfile","Profile/DeleteProfile","Profile/ShowProfileError","Skirmish/StartSkirmish","InfoMenu/DeActivateInfoMenu","CancelLoading",
        "Skirmish/ScrollDownSkirmishLevelsList","Skirmish/ScrollUpSkirmishLevelsList","Skirmish/SelectSkirmishLevel","Campaign/Team","Exit/ShowExit","Exit/Exit",
        "Skirmish/SkirmishDifficultyLevel","Skirmish/SkirmishAiSkill","Skirmish/SkirmishNrOfLives","Skirmish/SkirmishBotRatio",
        "Options/General/SkirmishPercentageOfBots","Options/General/SkirmishPercentageOfCpu",
        "Options/General/PlayerName","Profile/ProfileName",
        "MainNavigationCustomGame","CustomGameNavigation","CustomGameMenu","CustomGame/SelectCustomGame","CustomGame/ScrollUpCustomGameList","CustomGame/ScrollDownCustomGameList",
        "MainNavigationMultiplayer","MultiplayerNavigation","LocalNavigation","LocalMenu","CreateGameNavigation","CreateGameMenu",
        "InternetNavigation","InternetMenu","Join/Internet/SelectInternetServer","Join/Internet/ScrollUpInternetServerList","Join/Internet/ScrollDownInternetServerList",
        "Join/AddServer/ShowAddServer","Join/AddServer/IP1","Join/AddServer/Port",
        "CreateGameMenuPage1","CreateGameMenuPage2","Host/Create/SelectLevel","Host/Create/SelectSelectedLevel","Host/Create/SelectGameType",
        "Host/Create/ScrollUpLevelsList","Host/Create/ScrollDownLevelsList",
        "Host/Create/ScrollUpSelectedLevelsList","Host/Create/ScrollDownSelectedLevelsList","Join/Lan/ClearLanServers","Join/Lan/SelectLanServer"
    };
    const bool addServer=frontNumbers["Join/AddServer/ShowAddServer"]!=0;
    const bool confirmingExit=frontNumbers["Exit/ShowExit"]!=0;
    const bool profilePage=frontPage==Page::Profile;
    const bool error=frontNumbers["Profile/ShowProfileError"]!=0,remove=frontNumbers["Profile/ShowDeleteProfile"]!=0;
    frontLayout=frontGraph->frame(frontPage,state,[&,confirmingExit,profilePage,error,remove](const auto& action){
        if(frontNumbers["Join/Disconnect/ShowDisconnectConfirm"]!=0)
            return disconnectMode&&(action=="Join/Disconnect/Disconnect"||action=="Join/Disconnect/ShowDisconnectConfirm");
        if(frontNumbers["InfoErrorMessage/ShowInfoText"]!=0)return action=="InfoErrorMessage/ShowInfoText";
        if(addServer)return action=="Join/AddServer/ShowAddServer"||action=="Join/AddServer/IP1"||action=="Join/AddServer/Port"||action=="Join/AddServer/AddServer"||action=="Join/AddServer/JoinAddServer";
        if(frontServerConnecting&&![self ownsFrontRemoteSession]&&frontPage==Page::Internet)return false;
        if(frontRemoteContent&&action=="InfoMenu/DeActivateInfoMenu")return bool([self frontBriefingReady]);
        if(error)return action=="Profile/ShowProfileError";
        if(remove)return action=="Profile/ShowDeleteProfile"||action=="Profile/DeleteProfile";
        if(profilePage&&action.rfind("Profile/",0)!=0&&action!="Options/General/PlayerName"&&
           (frontProfilePopup||action.rfind("MainNavigation",0)!=0))return false;
        if(frontPage==Page::Controls){
            if(frontNumbers["Options/Controls/ShowControlsConfirmation"]!=0)
                return action=="Options/Controls/DefaultAllControls"||action=="Options/Controls/ShowControlsConfirmation";
            if(action=="Options/Controls/WaitForKey"||action=="Options/Controls/ShowControlsConfirmation"||
               action=="Options/Controls/LoadAllControls"||action=="Options/Controls/DefaultAllControls"||
               !bf::frontControlsContext(action).empty()||bf::frontControlsPageFor(bf::frontControlsContext(frontControlsLayer),action))return true;
        }
        if(confirmingExit)return action=="Exit/Exit"||action=="Exit/ShowExit";
        if(action=="Join/Disconnect/ShowDisconnectConfirm")return disconnectMode!=0;
        if(action=="CustomGame/ActivateCustomGame")return frontMods&&frontModSelection<frontMods->mods().size()&&frontMods->mods()[frontModSelection].diagnostics.empty();
        if(action=="Host/Create/AddLevel")return std::find(frontAvailable.begin(),frontAvailable.end(),frontSelection)!=frontAvailable.end();
        if(action=="Host/Create/RemoveLevel")return frontRotationSelection<frontRotation.size();
        if(action=="Host/Create/MoveUpLevelsList")return frontRotationSelection>0&&frontRotationSelection<frontRotation.size();
        if(action=="Host/Create/MoveDownLevelsList")return frontRotationSelection<frontRotation.size()&&frontRotationSelection+1<frontRotation.size();
        if(action=="Host/Lan/HostLanGame")return !frontRotation.empty();
        if(action=="Join/Internet/JoinInternetGame")return frontServerSelection<frontServers.size();
        if(action=="Join/Internet/RefreshInternetServers"||action=="Join/Internet/UpdateInternetServers"||action=="Join/Internet/PostHideInternetServers")return true;
        if(action=="Join/Internet/AddFavorite")return frontServerSelection<frontServers.size();
        if(action=="Join/Internet/RemFavorite")return frontServerSelection<frontServers.size()&&[self frontServerIsFavorite:frontServers[frontServerSelection].gameEndpoint];
        if(frontPage==Page::Internet&&(action.empty()||[self frontServerFilterString:action]||
           action=="Filter/ApplyFilter"||action=="Filter/ClearFilter"||
           action=="ServerInfo/ShowServerInfo"||action=="ServerInfo/HideServerInfo"||
           action=="ServerInfo/ScrollUpRulesList"||action=="ServerInfo/ScrollDownRulesList"||
           action=="ServerInfo/ScrollUpPlayerInfoList"||action=="ServerInfo/ScrollDownPlayerInfoList"||
           action.rfind("Headings/Sort",0)==0||action.rfind("Headings/Flags/",0)==0))return true;
        if(action=="Join/Lan/JoinLanGame")return !frontHostedName.empty()&&r->jeepWorld&&r->jeepWorld->conquestState();
#if TARGET_OS_IPHONE
        if(frontPage==Page::Sound||frontPage==Page::Video)
            if(bf::FrontDeviceSettings::adjustable(action)||(frontPage==Page::Video&&action.empty()))return true;
#endif
        return supported.count(action)!=0||bf::FrontCreateSettings::editable(action);
    });
#if TARGET_OS_IPHONE
    if(frontPage==Page::Video){ // OpenBF42's More page behind it: the iPad's own settings (more_video_page.hpp)
        if(frontNumbers["OpenBF42/MoreVideo"]!=0)bf::makeMoreVideoPage(frontLayout,openbf42MoreVideoRows());
        else bf::addMoreVideoButton(frontLayout);
    }
#endif
    if(frontPage!=Page::Loading){
        for(const auto& picture:frontLayout.pictureRequests)frontListPictures.remember(picture.handle(frontMod->mod().id));
        for(size_t i=0;i<frontLayout.draws.size();++i){
            const auto movie=frontLayout.movies.find(i);
            if(movie==frontLayout.movies.end())frontListPictures.paintedPicture(frontLayout.draws[i].texture);
            else if(frontListPictures.returningToSkirmish)
                frontListPictures.paintedPicture(bf::RetailMenuPictureRequest{movie->second,bf::RetailMenuPictureRequest::Kind::Movie}.handle(frontMod->mod().id));
        }
    }
    if(frontListPictures.returningToSkirmish&&!frontLayout.draws.empty()){
        if(frontPage==Page::InstantBattle)frontListPictures.paintedSkirmish=true;
        if(frontPage==Page::Internet)frontListPictures.paintedInternet=true;
    }
    [self prepareFrontResources];
    [r bindFrontMovies:frontLayout game:&*frontMod];
    [r setFrontFrame:frontLayout]; // Load even an empty editor's authored font.
    r->frontCaret.reset();r->frontFocusedEditor.reset();r->frontEditors.clear();
    for(const auto& w:frontLayout.widgets)if(w.kind==bf::RetailFrontWidget::Kind::Edit){
        auto& retained=frontEditors[{w.binding,w.sourceOffset}];if(!retained)retained=std::make_shared<bf::MenuEditState>();
        r->frontEditors.push_back(retained);
        auto found=std::find_if(r->frontFrame->draws.begin(),r->frontFrame->draws.end(),[&](const auto& d){
            return d.kind==bf::SpawnMenuDraw::Kind::Text&&d.sourceOffset==w.sourceOffset&&d.rectangle==w.rectangle;
        });
        if(found==r->frontFrame->draws.end())continue;
        auto text=bf::menuUTF32(found->text);auto& editor=*retained;
        editor.scroll(r->menuFonts.at(w.font),text,w.rectangle[2]);
        if(frontEditing&&frontEditBinding==w.binding&&frontEditSource==w.sourceOffset){
            const auto box=editor.caret(r->menuFonts.at(w.font),text,
                {w.rectangle[0],w.rectangle[1],w.rectangle[2],w.rectangle[3]});
            bf::SpawnMenuDraw cursor;cursor.rectangle={box.x,box.y,box.width,box.height};
            cursor.rgba=found->rgba;cursor.clip=w.rectangle;
            r->frontCaret=std::move(cursor);r->frontFocusedEditor=retained;
        }
        found->text=bf::menuUTF8(text.substr(editor.first));
    }
}
- (void)saveFrontName {
    auto* r=self.renderer;
    auto input=bf::originalValidPlayerName(frontEdit,bf::menuUTF8(frontLexicon->at("DEFAULT_PLAYER_NAME")));
    if(input.size()>23&&(static_cast<unsigned char>(input[23])&0xc0)==0x80){
        size_t boundary=23;while(boundary&&(static_cast<unsigned char>(input[boundary])&0xc0)==0x80)--boundary;
        input.resize(boundary);
    }
    auto exists=[r](const std::string& name){
        if(r->wakeRoster)for(size_t i=0;i<r->wakeRoster->botCount();++i)
            if(!strcasecmp(bf::menuByteStringUTF8(r->wakeRoster->botName(i)).c_str(),name.c_str()))return true;
        return false;
    };
    if(r->jeepWorld){
        const int id=r->jeepWorld->playerState().id;
        r->localPlayerName=bf::originalCreatedPlayerName(input,id,exists);
        if(auto* score=r->personalScores.player(id))score->name=r->localPlayerName;
    }else r->localPlayerName=input;
    [clientPreferences setObject:[NSString stringWithUTF8String:input.c_str()] forKey:@"OpenBF42PlayerName"];
    frontEdit=r->localPlayerName;frontEditing=NO;[self refreshFront];
}
- (void)beginFrontLoadWithBots:(unsigned)count {
    if(frontLoadActive||frontSelection>=frontLevels.size())return;
    frontGameCreated=true;
    frontRemoteContent.reset();frontRemoteLoad.reset();
    const auto& level=frontLevels[frontSelection];
    const auto loadStarted=std::chrono::steady_clock::now();
    auto old=self.renderer;old->frontBackdrop=nil;frontLevelReady=NO;frontNext=nil;
    frontLoadActive=true;frontLoadCancelled=false;frontLoadMoved=false;frontLoadMonotonic=true;frontLoadFrames=0;
    frontLoadStat.reset();frontLoadClock={};frontLoadEpoch=loadStarted;frontNumbers["Load/LoadPercent"]=0;
    auto assets=std::make_shared<bf::Vfs>();
    auto progress=[self,old]{
        const float now=std::chrono::duration<float>(std::chrono::steady_clock::now()-frontLoadEpoch).count();
        if(!frontLoadClock.begin(now))return;
        try{
            // Original callback pumps input before updating/drawing the menu.
            // Keep the partially constructed next world private until Ready.
            if(NSApp.running)while(NSEvent* event=[NSApp nextEventMatchingMask:NSEventMaskAny untilDate:NSDate.distantPast inMode:NSDefaultRunLoopMode dequeue:YES])
                [NSApp sendEvent:event];
            if(frontLoadCancelled)throw std::runtime_error("Map loading cancelled");
            const float value=frontLoadStat.percent();
            if(value<frontNumbers["Load/LoadPercent"])frontLoadMonotonic=false;
            if(frontLoadFrames&&value!=frontNumbers["Load/LoadPercent"])frontLoadMoved=true;
            frontNumbers["Load/LoadPercent"]=value;++frontLoadFrames;
            [self refreshFront];[self draw];
            if(frontAuditMuted&&frontLoadFrames==2)if(const char* path=std::getenv("OPENBF42_AUDIT_LOADING_CAPTURE"))
                [old snapshot:[NSString stringWithUTF8String:path] width:960 height:640];
        }catch(...){frontLoadClock.end();throw;}
        frontLoadClock.end();
    };
    try{
        [self goFront:bf::RetailFrontPage::Loading];[self playFrontMusic:bf::FrontMusicTrack::Loading];
        [self draw];
        progress();frontMod->mountLevel(*assets,level.archive);
        const auto selectedSettings=frontCreateLoading?frontCreate->match(frontTeam):frontSettings->match(*level.playerLimit[frontTeam],frontTeam);
        const std::string identity=frontMod->mod().directory.string()+"\n"+level.archive.string()+"\n"+
            std::to_string(std::filesystem::file_size(level.archive))+"\n"+
            std::to_string(std::chrono::duration_cast<std::chrono::seconds>(std::filesystem::last_write_time(level.archive).time_since_epoch()).count())+"\n"+
            frontMod->mod().version+"\n"+std::to_string(selectedSettings.cooperative)+"/"+std::to_string(count)+"/"+std::to_string(frontTeam)+"\nnative-decoded-v1";
        uint64_t cacheKey=14695981039346656037ull;
        for(unsigned char c:identity){cacheKey^=c;cacheKey*=1099511628211ull;}
        const auto cacheRoot=std::getenv("OPENBF42_AUDIT_LOAD_CACHE");
        const auto cacheDirectory=cacheRoot?std::filesystem::path(cacheRoot):
            std::filesystem::path([NSSearchPathForDirectoriesInDomains(NSCachesDirectory,NSUserDomainMask,YES).firstObject fileSystemRepresentation])/"OpenBF42"/"LoadCounters";
        const auto cachePath=cacheDirectory/(std::to_string(cacheKey)+".dat");
        const auto originalTotal=bf::loadOriginalLoadCounter(*assets,"bf1942/levels/"+bf::canonical(level.archive.stem().string()));
        const auto cachedTotal=bf::readNativeLoadCounter(cachePath,identity);
        frontLoadStat.reset(cachedTotal.value_or(originalTotal.value_or(0)));
        std::clog<<"Loading bytes: expected="<<frontLoadStat.expectedBytes<<" source="<<(cachedTotal?"native-cache":originalTotal?"original-counter":"unknown")<<'\n';
        // Archive setup clears the VFS, including optional observers.
        // Attach only after that reset, before any level content is read.
        assets->loadingRead=[self](const std::string&,uint64_t bytes){frontLoadStat.recordRead(bytes);};
        assets->loadingCallback=progress;
        auto terrain=bf::Terrain::load(*assets,level.archive.stem().string());
        frontNext=loadMapRenderer(terrain,*assets,level.archive,count!=0,!frontCreateLoading||selectedSettings.cooperative,&*frontMod,&selectedSettings);
        frontNext->frontMatchSettings=selectedSettings;
        frontNext->levelAssetsOwner=assets;frontNext->deploymentTeam=frontTeam;frontNext->levelMusic=level.backgroundMusic;
        if(count)frontNext->wakeBotCount=count;
        [frontNext startDeployment];
        frontLoadStat.finish();frontLoadClock.next=0;progress();
        assets->loadingCallback={};assets->loadingRead={};frontLoadActive=false;
        bf::writeNativeLoadCounter(cachePath,identity,frontLoadStat.loadedBytes);
        std::clog<<"Loading bytes: completed="<<frontLoadStat.loadedBytes<<" monotonic="<<frontLoadMonotonic<<'\n';
        frontLevelReady=YES;old->frontBackdrop=frontNext;
        [self setGameFocused:old->focused];[self refreshFront];
        std::clog<<"Map ready: "<<level.name<<" in "<<std::chrono::duration<double>(std::chrono::steady_clock::now()-loadStarted).count()<<"s\n";
    }catch(const std::exception& e){
        assets->loadingCallback={};assets->loadingRead={};frontLoadActive=false;
        frontNext=nil;[self playFrontMusic:bf::FrontMusicTrack::Menu];[self goFront:frontCreateLoading?bf::RetailFrontPage::CreateGame:bf::RetailFrontPage::InstantBattle];
        old->previous=std::chrono::steady_clock::now();
        if(frontLoadCancelled){frontError.clear();return;}
        frontError=e.what();
        std::clog<<"Map load stopped: "<<level.name<<" after "<<std::chrono::duration<double>(std::chrono::steady_clock::now()-loadStarted).count()<<"s: "<<frontError<<'\n';
        self.window.subtitle=[NSString stringWithUTF8String:frontError.c_str()];
        if(NSApp.running){auto alert=[NSAlert new];alert.messageText=@"Unable to start the selected map";
            alert.informativeText=self.window.subtitle;[alert beginSheetModalForWindow:self.window completionHandler:nil];}
    }
}
- (BOOL)frontBriefingReady {
    if(!frontLevelReady||!frontNext)return NO;
    if(!frontRemoteContent)return YES;
    return frontRemoteBridge&&frontRemoteBridge->ready(frontServerGeneration)&&
        frontNext->remoteLevel&&(self.renderer->frontBackdrop==frontNext||
            (frontNext->remoteLevel->deploymentStateReady()&&frontNext->spawnMenu.visible&&frontNext->spawnMap.panelReady()));
}
- (void)finishFrontLoad {
    if(![self frontBriefingReady])return;
    auto old=self.renderer;auto next=frontNext;
    if(frontCreateLoading)frontHostedName=frontCreate->strings.at("Host/Create/ServerName");
    else frontHostedName.clear();
    next->focused=old->focused;old->menuVisibilityChanged={};old->roundFinished={};old->frontFrame.reset();old->frontBackdrop=nil;[old unloadLocalRound];
    if(next->remoteLevel){frontRemoteContent.reset();frontRemoteLoad.reset();}
    self.renderer=next;self.delegate=next;[self bindDeploymentControls];[self setGameFocused:next->focused];
    self.window.title=[NSString stringWithFormat:@"OpenBF42 Client — %s",frontLevels[frontSelection].name.c_str()];
    [self closeFrontMenu:nil];
}
- (void)frontAction:(const std::string&)action {
    if(frontLoadActive){if(action=="CancelLoading")frontLoadCancelled=true;return;}
    using Page=bf::RetailFrontPage;
    if(frontPage==Page::Profile&&!frontProfilePopup&&action.rfind("MainNavigation",0)==0){
        // Top navigation starts the highlighted existing profile. Only Use
        // creates/edits a profile from the adjacent text fields.
        [self editSelectedProfile];[self saveFrontName];[self writeFrontProfiles];
        frontAir.reset();[self loadFrontSettings];
    }
    if(action=="InfoErrorMessage/ShowInfoText"){[self dismissFrontServerNotice];}
    else if(action=="Join/Disconnect/Disconnect"){
        if(self.renderer->remoteLevel||self.renderer->jeepWorld||self.renderer->infantryEncounter){
            const bool remote=bool(self.renderer->remoteLevel);
            const bool createdHere=!remote&&frontCreateLoading;
            [self returnToFrontAfterRound];
            if(remote)[self goFront:Page::Internet];
            else if(createdHere){
                frontGameCreated=false;frontListPictures={};
                [self goFront:Page::CreateGame];
            }
        }
    }
    else if(action=="MainNavigationSingleplayer"||action=="SingleplayerNavigation")[self goFront:Page::SinglePlayer];
    else if(action=="SkirmishMenu"||action=="SkirmishNavigation"||action=="Skirmish/InitSkirmish")[self goFront:Page::InstantBattle];
    else if(action=="MainNavigationIntro"||action=="IntroNavigation")[self goFront:Page::Intro];
    else if(action=="PlayIntro")[self playFrontIntro];
    else if(action=="MainNavigationCustomGame"||action=="CustomGameNavigation"||action=="CustomGameMenu")[self goFront:Page::CustomGame];
    else if(action=="CustomGame/ActivateCustomGame")[self activateFrontMod];
    else if(action=="CustomGame/ScrollUpCustomGameList")[self scrollFront:-1];
    else if(action=="CustomGame/ScrollDownCustomGameList")[self scrollFront:1];
    else if(action=="MainNavigationMultiplayer"||action=="MultiplayerNavigation")[self goFront:Page::Multiplayer];
    else if(action=="InternetNavigation"||action=="InternetMenu"){
        [self goFront:Page::Internet];if(frontServers.empty()&&!frontServerUpdating)[self refreshFrontServers];
    }else if(action.rfind("Join/Internet/",0)==0||action.rfind("Join/AddServer/",0)==0||
             (frontPage==Page::Internet&&(action.rfind("ServerInfo/",0)==0||action.rfind("Headings/",0)==0||action.rfind("Filter/",0)==0))){[self frontServerAction:action];}
    else if(action=="LocalNavigation"||action=="LocalMenu")[self goFront:Page::Local];
    else if(action=="CreateGameNavigation"||action=="CreateGameMenu")[self goFront:Page::CreateGame];
    else if(action=="CreateGameMenuPage1"||action=="CreateGameMenuPage2"){
        frontNumbers["OpenBF42/CreatePage"]=action=="CreateGameMenuPage2"?2:1;[self refreshFront];
    }else if(action=="Host/Create/AddLevel"){
        auto found=std::find(frontAvailable.begin(),frontAvailable.end(),frontSelection);
        if(found==frontAvailable.end())return;
        const size_t row=size_t(found-frontAvailable.begin());
        // CreateGameMenu::addLevel 0x4b3a50 transfers the row, including its
        // archive identity, to the other list; it does not duplicate it.
        frontPreviewSelection=*found;frontRotation.push_back(*found);frontRotationSelection=frontRotation.size()-1;frontAvailable.erase(found);
        const size_t next=row?row-1:SIZE_MAX;
        frontSelection=next<frontAvailable.size()?frontAvailable[next]:SIZE_MAX;
        [self scrollFrontList:"Host/Create/LevelsList" rows:0];
        [self scrollFrontList:"Host/Create/SelectedLevelsList" rows:0];
    }else if(action=="Host/Create/RemoveLevel"&&frontRotationSelection<frontRotation.size()){
        const size_t row=frontRotationSelection;frontAvailable.push_back(frontRotation[row]);frontSelection=frontAvailable.back();frontPreviewSelection=frontSelection;
        frontRotation.erase(frontRotation.begin()+row);frontRotationSelection=row?row-1:SIZE_MAX;
        [self scrollFrontList:"Host/Create/LevelsList" rows:0];
        [self scrollFrontList:"Host/Create/SelectedLevelsList" rows:0];
    }else if(action=="Host/Create/MoveUpLevelsList"||action=="Host/Create/MoveDownLevelsList"){
        const auto row=frontRotationSelection;
        if(row>=frontRotation.size())return;
        const bool up=action=="Host/Create/MoveUpLevelsList";
        if((up&&row==0)||(!up&&row+1>=frontRotation.size()))return;
        const auto next=up?row-1:row+1;std::swap(frontRotation[row],frontRotation[next]);frontRotationSelection=next;
        [self refreshFront];
    }else if(action=="Host/Create/ScrollUpLevelsList")[self scrollFrontList:"Host/Create/LevelsList" rows:-1];
    else if(action=="Host/Create/ScrollDownLevelsList")[self scrollFrontList:"Host/Create/LevelsList" rows:1];
    else if(action=="Host/Create/ScrollUpSelectedLevelsList")[self scrollFrontList:"Host/Create/SelectedLevelsList" rows:-1];
    else if(action=="Host/Create/ScrollDownSelectedLevelsList")[self scrollFrontList:"Host/Create/SelectedLevelsList" rows:1];
    else if(action=="Host/Lan/HostLanGame"&&!frontRotation.empty()){
        [self finishFrontEdit];[self saveFrontSettings];frontSelection=frontRotation.front();frontCreateLoading=true;
        const auto settings=frontCreate->match(frontTeam);[self beginFrontLoadWithBots:settings.versusAI?settings.players-1:0];
    }else if(action=="Join/Lan/JoinLanGame"&&!frontHostedName.empty()){
        [self closeFrontMenu:nil];
    }else if(action=="Join/Lan/ClearLanServers")[self refreshFront];
    else if(action=="MainNavigationOptions"||action=="OptionsNavigation")[self goFront:Page::Options];
    else if(action=="GeneralOptionsMenu"||action=="GeneralOptionsNavigation")[self goFront:Page::GeneralOptions];
    else if(action=="ControlsMenu"||action=="ControlsNavigation")[self goFront:Page::Controls];
    else if(action=="MainNavigationCredits")[self goFront:Page::Credits];
#if TARGET_OS_IPHONE
    else if(action=="SoundNavigation"){frontSoundPage="SoundOptionsPage1";[self goFront:Page::Sound];} // the original opens on page 1
    else if(action=="SoundOptionsPage1"||action=="SoundOptionsPage2"){frontSoundPage=action;[self refreshFront];}
    else if(action=="VideoNavigation"){frontNumbers["OpenBF42/MoreVideo"]=0;[self goFront:Page::Video];}
    else if(action==bf::moreVideoAction){frontNumbers["OpenBF42/MoreVideo"]=1;[self refreshFront];}
    else if(action==bf::moreVideoBackAction){frontNumbers["OpenBF42/MoreVideo"]=0;[self refreshFront];}
    else if(action=="Options/Sound/SaveSoundOptions"||action=="Options/Video/SaveVideoOptions")[self goFront:Page::Options];
#endif
    else if(const auto context=bf::frontControlsContext(action);!context.empty()){
        frontControlsLayer=action;frontControlsPage=context+"ControlsPage1";[self refreshFront];
    }else if(bf::frontControlsPageFor(bf::frontControlsContext(frontControlsLayer),action)){
        frontControlsPage=action;[self refreshFront];
    }else if(action=="Options/Controls/WaitForKey"){
        const auto slot=bf::frontControlSlot(bf::frontControlsContext(frontControlsLayer),
            int(frontNumbers["Options/Controls/Key/ActiveKey"]),unsigned(frontNumbers["Options/Controls/Alternate"]!=0));
        frontNumbers[action]=slot?1:0;[self refreshFront];
    }else if(action=="Options/Controls/ShowControlsConfirmation"){[self refreshFront];}
    else if(action=="Options/Controls/LoadAllControls"){
        [self loadFrontKeyBindings];frontNumbers["Options/Controls/WaitForKey"]=0;[self refreshFront];
    }else if(action=="Options/Controls/DefaultAllControls"){
        frontKeys.reset();if(frontMod)frontAir=bf::FrontAirSettings::load(*frontMod,"Default");
        frontNumbers["Options/Controls/ShowControlsConfirmation"]=0;frontNumbers["Options/Controls/WaitForKey"]=0;[self refreshFront];
    }else if(action=="Options/Controls/SaveAllControls"){[self saveFrontAirSettings];[self saveFrontKeyBindings];[self refreshFront];}
    else if(action=="Profile/ShowMainProfile"||action=="Profile/ShowProfile"||action=="Profile/InitProfile")[self openProfileChooser:YES];
    else if(action=="Options/General/SaveGeneralOptions")[self saveCurrentProfileNickname];
    else if(action=="Profile/UseProfile")[self useFrontProfile];
    else if(action=="Profile/NewProfile"){frontProfile.clear();frontEdit.clear();frontEditing=NO;[self refreshFront];}
    else if(action=="Profile/ShowProfileError"){frontNumbers[action]=0;[self refreshFront];}
    else if(action=="Profile/ShowDeleteProfile"){frontNumbers[action]=!frontNumbers[action];[self refreshFront];}
    else if(action=="Profile/DeleteProfile"){
        auto& profiles=*frontProfiles;
        if(profiles.rows.size()>1&&profiles.rows.at(profiles.selected).name!="Custom"){
            profiles.rows.erase(profiles.rows.begin()+profiles.selected);profiles.selected=0;frontProfileFirst=0;
            [self editSelectedProfile];[self saveFrontName];[self writeFrontProfiles];
        }
        frontNumbers["Profile/ShowDeleteProfile"]=0;[self refreshFront];
    }else if(action=="Profile/ScrollDownProfileList")[self scrollFront:1];
    else if(action=="Profile/ScrollUpProfileList")[self scrollFront:-1];
    else if(action=="Skirmish/StartSkirmish"&&frontSelection<frontLevels.size()){
        [self finishFrontEdit];[self saveFrontSettings];frontCreateLoading=false;
        const auto& level=frontLevels[frontSelection];
        bf::demand(level.playerLimit[frontTeam].has_value(),"Selected singleplayer script has no max-player declaration");
        const auto settings=frontSettings->match(*level.playerLimit[frontTeam],frontTeam);
        [self beginFrontLoadWithBots:settings.players-1];
    }else if(action=="InfoMenu/DeActivateInfoMenu")[self finishFrontLoad];
    else if(action=="CancelLoading")[self leaveFrontPage];
    else if(action=="Skirmish/ScrollDownSkirmishLevelsList")[self scrollFront:1];
    else if(action=="Skirmish/ScrollUpSkirmishLevelsList")[self scrollFront:-1];
    else if(action=="Exit/ShowExit"){frontNumbers[action]=!frontNumbers[action];[self refreshFront];}
    else if(action=="Exit/Exit"&&frontNumbers["Exit/ShowExit"]!=0)[NSApp terminate:self];
}
- (void)scrollFrontList:(const std::string&)binding rows:(int)rows {
    size_t* first=nullptr;size_t total=0;
    if(binding=="Profile/ProfileList"&&frontProfiles){first=&frontProfileFirst;total=frontProfiles->rows.size();}
    else if(binding=="CustomGame/CustomGameList"&&frontMods){first=&frontModFirst;total=frontMods->mods().size();}
    else if(binding=="Host/Create/SelectedLevelsList"){first=&frontRotationFirst;total=frontRotation.size();}
    else if(binding=="Host/Create/LevelsList"){first=&frontFirstRow;total=frontAvailable.size();}
    else if(binding=="Skirmish/SkirmishLevelsList"){first=&frontFirstRow;total=frontLevels.size();}
    else if(binding=="Join/Internet/InternetServerList"){first=&frontServerFirst;total=frontServerRows.size();}
    else if(binding=="ServerInfo/PlayerInfoList"||binding=="ServerInfo/RulesList"){
        first=binding=="ServerInfo/PlayerInfoList"?&frontServerPlayerFirst:&frontServerRuleFirst;
        for(const auto& w:frontLayout.widgets)if(w.binding==binding)total=w.totalRows;
    }
    if(!first)return;
    for(const auto& w:frontLayout.widgets)if(w.binding==binding&&w.visibleRows){
        const size_t last=total>w.visibleRows?total-w.visibleRows:0;
        *first=size_t(std::clamp<long>(long(*first)+rows,0,long(last)));break;
    }
    [self refreshFront];
}
- (void)scrollFront:(int)rows {
    const auto binding=frontPage==bf::RetailFrontPage::Profile?"Profile/ProfileList":
        frontPage==bf::RetailFrontPage::CustomGame?"CustomGame/CustomGameList":
        frontPage==bf::RetailFrontPage::CreateGame?"Host/Create/LevelsList":"Skirmish/SkirmishLevelsList";
    [self scrollFrontList:binding rows:rows];
}
- (void)frontSound:(bf::RetailFrontFrame::AudioEvent::Kind)kind point:(bf::V2)point {
    if(!frontFeedback)return;
    for(const auto& event:frontLayout.audioEvents){
        if(event.kind!=kind)continue;
        auto inside=[&](bf::V2 p){const auto& b=event.rectangle;return p.x>=b[0]&&p.x<b[0]+b[2]&&p.y>=b[1]&&p.y<b[1]+b[3];};
        if(inside(point)&&(kind!=bf::RetailFrontFrame::AudioEvent::Kind::Hover||!inside(self.renderer->menuMouse))){
            if(!frontFeedback->play(event.function)){ // once a session is enough to see why
                static bool told=false;if(!told){told=true;std::cout<<"[menu sound] "<<frontFeedback->lastError()<<std::endl;}
            }
            break;
        }
    }
}
- (BOOL)frontQuickClick { return NSApp.currentEvent.type==NSEventTypeLeftMouseDown&&NSApp.currentEvent.clickCount>=2; }
- (void)clickFront:(bf::V2)point {
    if(frontIntroEnd){[self finishFrontIntro];return;}
    if(frontLoadActive){
        for(const auto& button:frontLayout.buttons)if(button.action=="CancelLoading"&&button.contains(point.x,point.y))frontLoadCancelled=true;
        return;
    }
    [self frontSound:bf::RetailFrontFrame::AudioEvent::Kind::Press point:point];
    frontListClick.begin();[self finishFrontEdit];frontSlider.reset();frontListDrag.reset();
    auto hit=[&](const std::array<float,4>& box){return point.x>=box[0]&&point.y>=box[1]&&point.x<box[0]+box[2]&&point.y<box[1]+box[3];};
    for(const auto& w:frontLayout.widgets)if(w.enabled&&(!frontNumbers["Join/AddServer/ShowAddServer"]||w.binding.rfind("Join/AddServer/",0)==0)&&!frontNumbers["Exit/ShowExit"]&&!frontNumbers["Profile/ShowDeleteProfile"]&&!frontNumbers["Profile/ShowProfileError"]&&hit(w.rectangle)){
        if(w.kind==bf::RetailFrontWidget::Kind::List&&w.paintedRows&&hit(w.scrollHit)){
            if(point.y<w.scrollThumb[1])[self scrollFrontList:w.binding rows:-int(w.paintedRows)];
            else if(point.y>w.scrollThumb[1]+w.scrollThumb[3])[self scrollFrontList:w.binding rows:int(w.paintedRows)];
            else {frontListDrag=w;frontListDragY=point.y;}
            return;
        }
        if(w.kind==bf::RetailFrontWidget::Kind::List&&(w.binding=="Skirmish/SkirmishLevelsList"||w.binding=="Host/Create/LevelsList")&&w.rowHeight>0){
            if(point.y<w.firstRowY||point.y>=w.firstRowY+w.rowHeight*w.visibleRows)continue;
            auto index=frontFirstRow+size_t((point.y-w.firstRowY)/w.rowHeight);
            if(w.binding=="Host/Create/LevelsList")index=index<frontAvailable.size()?frontAvailable[index]:SIZE_MAX;
            if(index<frontLevels.size()){frontSelection=index;frontPreviewSelection=index;if(frontPage==bf::RetailFrontPage::InstantBattle&&!frontLevels[index].available[frontTeam])frontTeam=3-frontTeam;}
            const auto activate=index<frontLevels.size()&&frontListClick.second(w.binding,index,[self frontQuickClick])?w.doubleClickAction:std::string{};
            [self refreshFront];if(!activate.empty())[self frontAction:activate];
            return;
        }
        if(w.kind==bf::RetailFrontWidget::Kind::List&&w.rowHeight>0){
            if(point.y<w.firstRowY||point.y>=w.firstRowY+w.rowHeight*w.visibleRows)continue;
            const size_t row=size_t((point.y-w.firstRowY)/w.rowHeight);
            if(w.binding=="CustomGame/CustomGameList"){ // a double click (or double tap) switches to the game, as Activate does (0.19.1)
                const bool chosen=frontModFirst+row<frontMods->mods().size();
                if(chosen)frontModSelection=frontModFirst+row;
                const bool usable=chosen&&frontMods->mods()[frontModSelection].diagnostics.empty();
                const bool activate=chosen&&frontListClick.second(w.binding,frontModSelection,[self frontQuickClick])&&usable;
                [self refreshFront];if(activate)[self frontAction:"CustomGame/ActivateCustomGame"];
                return;
            }
            if(w.binding=="Host/Create/GameTypeList"){
                if(row<2){frontCreate->numbers["Host/Create/GameType"]=row==1?4:2;[self filterFrontLevels];}
                [self refreshFront];return;
            }
            if(w.binding=="Host/Create/SelectedLevelsList"){
                const bool chosen=frontRotationFirst+row<frontRotation.size();
                if(chosen){frontRotationSelection=frontRotationFirst+row;frontPreviewSelection=frontRotation[frontRotationSelection];}
                const auto activate=chosen&&frontListClick.second(w.binding,frontRotation[frontRotationSelection],[self frontQuickClick])?w.doubleClickAction:std::string{};
                [self refreshFront];if(!activate.empty())[self frontAction:activate];
                return;
            }
            if(w.binding=="Join/Internet/InternetServerList"){
                if(frontServerFirst+row<frontServerRows.size())frontServerSelection=frontServerRows[frontServerFirst+row];
                frontServerPlayerFirst=frontServerRuleFirst=0;
                const auto activate=frontListClick.second(w.binding,frontServerSelection,[self frontQuickClick])?w.doubleClickAction:std::string{};
                [self refreshFront];
                if(!activate.empty())
                    [self frontServerAction:activate];
                return;
            }
            if(w.binding=="Join/Lan/LanServerList"){[self refreshFront];return;}
#if TARGET_OS_IPHONE
            if(w.binding=="Options/Video/DisplayModeList"){
                if(row<openbf42DisplayModes().size())openbf42SetDisplayMode(row);
                [self refreshFront];return;
            }
#endif
        }
        if(w.kind==bf::RetailFrontWidget::Kind::Slider){
            bf::SpawnMenuView state;frontSettings->bind(state);frontCreate->bind(state);frontDevice.bind(state);if(frontAir)frontAir->bind(state);
#if TARGET_OS_IPHONE
            if(w.binding.rfind("OpenBF42/Video/",0)==0)for(const auto& row:openbf42MoreVideoRows())state.numbers[row.binding]=float(row.value); // the More page's
#endif
            const auto found=state.numbers.find(w.binding);const float current=found!=state.numbers.end()?found->second:w.minimum;
            const float travel=w.rectangle[2]-w.thumbWidth;
            float cursor=(current-w.minimum)*(travel/(w.maximum-w.minimum));
            const float local=point.x-w.rectangle[0];
            frontSlider=w;frontSliderGrip=local-cursor;
            // Original track clicks page the thumb until it contains the
            // pointer, retaining the clicked offset for subsequent dragging.
            while(frontSliderGrip<0){cursor-=w.thumbWidth;frontSliderGrip+=w.thumbWidth;
                if(cursor<0){cursor=0;frontSliderGrip=local;break;}}
            while(frontSliderGrip>w.thumbWidth){cursor+=w.thumbWidth;frontSliderGrip-=w.thumbWidth;
                if(cursor+w.thumbWidth>=w.rectangle[2]){cursor=travel;frontSliderGrip=local-cursor;break;}}
            [self dragFront:point];return;
        }
        if(w.kind==bf::RetailFrontWidget::Kind::List&&w.binding=="Profile/ProfileList"&&w.rowHeight>0){
            if(point.y>=w.firstRowY&&point.y<w.firstRowY+w.rowHeight*w.visibleRows){
                size_t index=frontProfileFirst+size_t((point.y-w.firstRowY)/w.rowHeight);
                if(index<frontProfiles->rows.size()){frontProfiles->selected=index;[self editSelectedProfile];[self refreshFront];}
            }
            return;
        }
        if(w.kind==bf::RetailFrontWidget::Kind::Edit&&(w.numeric||w.binding=="Options/General/PlayerName"||w.binding=="Profile/ProfileName"||w.binding=="Host/Create/ServerName"||w.binding=="Join/AddServer/IP1"||[self frontServerFilterString:w.binding])){
            frontEditBinding=w.binding;frontEditSource=w.sourceOffset;frontEditing=YES;
            auto& editor=*frontEditors.at({w.binding,w.sourceOffset});
            if(w.numeric){bf::SpawnMenuView state;frontSettings->bind(state);frontCreate->bind(state);frontDevice.bind(state);if(frontAir)frontAir->bind(state);
                frontNumericEdits[w.binding]=std::to_string(w.binding=="Join/AddServer/Port"?frontServerPort:int(state.numbers.at(w.binding)));}
            const auto* filter=[self frontServerFilterString:w.binding];
            const auto& value=filter?*filter:w.numeric?frontNumericEdits.at(w.binding):w.binding=="Host/Create/ServerName"?frontCreate->strings.at(w.binding):w.binding=="Profile/ProfileName"?frontProfile:w.binding=="Join/AddServer/IP1"?frontServerHost:frontEdit;
            editor.click(self.renderer->menuFonts.at(w.font),bf::menuUTF32(value),point.x-w.rectangle[0],w.rectangle[2]);
            [self refreshFront];return;
        }
    }
    for(auto it=frontLayout.buttons.rbegin();it!=frontLayout.buttons.rend();++it)if(it->contains(point.x,point.y)){
        if(it->action=="Campaign/Team"&&it->selectedTeam>=1&&it->selectedTeam<=2&&!frontLevels.empty()){
            if(frontLevels[frontSelection].available[it->selectedTeam])frontTeam=it->selectedTeam;
            [self refreshFront];return;
        }
        const auto clicked=*it;bool changed=false;
        for(const auto& [key,value]:clicked.numericWrites)changed|=[self setFrontNumber:key value:value];
        if(changed){[self saveFrontSettings];[self refreshFront];}
        [self frontAction:clicked.action];return;
    }
    [self refreshFront];
}
- (void)dragFront:(bf::V2)point {
    self.renderer->menuMouse=point;
    if(frontListDrag){
        const auto w=*frontListDrag;float delta=point.y-frontListDragY;
        if(w.scrollStep>0&&std::abs(delta)>w.scrollStep){
            int rows=0;for(float left=std::abs(delta);left>w.scrollStep;left-=w.scrollStep)++rows;
            [self scrollFrontList:w.binding rows:delta<0?-rows:rows];frontListDragY=point.y;
        }
        [self refreshFront];return;
    }
    if(!frontSlider){[self refreshFront];return;}
    const auto& w=*frontSlider;const float travel=w.rectangle[2]-w.thumbWidth;
    if(travel<=0)return;
    const float cursor=std::clamp(point.x-w.rectangle[0]-frontSliderGrip,0.f,travel);
    float value=w.minimum+cursor/(travel/(w.maximum-w.minimum));
    if(w.integerValue)value=float(int(value));
    if(w.interval>0){int steps=0;for(float remaining=value;remaining>0;remaining-=w.interval)++steps;value=float(steps)*w.interval;}
    [self setFrontNumber:w.binding value:std::clamp(value,w.minimum,w.maximum)];[self refreshFront];
}
- (void)captureFrontControlInput:(const std::string&)token {
    if(frontPage!=bf::RetailFrontPage::Controls||!frontNumbers["Options/Controls/WaitForKey"]||token.empty())return;
    auto slot=bf::frontControlSlot(bf::frontControlsContext(frontControlsLayer),int(frontNumbers["Options/Controls/Key/ActiveKey"]),
                                   unsigned(frontNumbers["Options/Controls/Alternate"]!=0));
    if(slot)frontKeys.assign(*slot,token);
    frontNumbers["Options/Controls/WaitForKey"]=0;[self refreshFront];
}
- (void)frontKey:(NSEvent*)event {
    const bool capturingBinding=frontPage==bf::RetailFrontPage::Controls&&frontNumbers["Options/Controls/WaitForKey"];
    if(!frontIntroEnd&&!frontEditing&&!capturingBinding&&event.type==NSEventTypeKeyDown&&
       !(event.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption))&&
       [event.charactersIgnoringModifiers.lowercaseString isEqualToString:@"m"]){
        if(!event.isARepeat)[self toggleMenuMusic:nil];
        return;
    }
    if(frontIntroEnd){if(event.keyCode==53)[self finishFrontIntro];return;}
    if(frontLoadActive){if(event.keyCode==53)frontLoadCancelled=true;return;}
    if(frontPage==bf::RetailFrontPage::Controls){
        if(frontNumbers["Options/Controls/WaitForKey"]){
            if(event.keyCode==53){frontNumbers["Options/Controls/WaitForKey"]=0;[self refreshFront];}
            else [self captureFrontControlInput:bf::frontMacKey(event.keyCode)];
            return;
        }
        if(event.keyCode==53&&frontNumbers["Options/Controls/ShowControlsConfirmation"]){
            frontNumbers["Options/Controls/ShowControlsConfirmation"]=0;[self refreshFront];return;
        }
    }
    if(event.keyCode==53){[self leaveFrontPage];return;}
    if(frontPage==bf::RetailFrontPage::Loading&&(event.keyCode==36||event.keyCode==49)){[self finishFrontLoad];return;}
    if(frontNumbers["InfoErrorMessage/ShowInfoText"]&&(event.keyCode==36||event.keyCode==76)){[self dismissFrontServerNotice];return;}
    if(frontNumbers["Profile/ShowProfileError"]){frontNumbers["Profile/ShowProfileError"]=0;[self refreshFront];return;}
    if(!frontEditing){
        if(frontPage==bf::RetailFrontPage::Internet&&(event.keyCode==36||event.keyCode==76))
            [self frontServerAction:frontNumbers["Join/AddServer/ShowAddServer"]?"Join/AddServer/JoinAddServer":"Join/Internet/JoinInternetGame"];
        return;
    }
    if(event.keyCode==36||event.keyCode==76){
        if([self frontServerFilterString:frontEditBinding]){[self finishFrontEdit];[self applyFrontServerFilters];return;}
        if(frontNumericEdits.count(frontEditBinding)||frontEditBinding=="Host/Create/ServerName"||frontEditBinding=="Join/AddServer/IP1"){
            [self finishFrontEdit];[self saveFrontSettings];[self refreshFront];return;
        }
        if(frontPage==bf::RetailFrontPage::Profile){frontEditing=NO;frontSelectAll=NO;[self refreshFront];}
        else [self saveCurrentProfileNickname];return;
    }
    auto* filter=[self frontServerFilterString:frontEditBinding];
    auto& value=filter?*filter:frontNumericEdits.count(frontEditBinding)?frontNumericEdits.at(frontEditBinding):
        frontEditBinding=="Host/Create/ServerName"?frontCreate->strings.at(frontEditBinding):frontEditBinding=="Profile/ProfileName"?frontProfile:frontEditBinding=="Join/AddServer/IP1"?frontServerHost:frontEdit;
    auto text=bf::menuUTF32(value);auto& editor=*frontEditors.at({frontEditBinding,frontEditSource});
    editor.cursor=std::min(editor.cursor,text.size());
    const bool command=(event.modifierFlags&NSEventModifierFlagCommand)!=0;
    // Keep the existing native Select All/Paste convenience separate from
    // BfEditNode's original click-to-position and insertion behavior.
    if(command&&event.keyCode==0){frontSelectAll=YES;editor.cursor=text.size();[self refreshFront];return;}
    if(event.keyCode==123){if(editor.cursor)--editor.cursor;frontSelectAll=NO;}
    else if(event.keyCode==124){if(editor.cursor<text.size())++editor.cursor;frontSelectAll=NO;}
    else if(event.keyCode==115){editor.cursor=0;frontSelectAll=NO;}
    else if(event.keyCode==119){editor.cursor=text.empty()?0:text.size()-1;frontSelectAll=NO;}
    else if(event.keyCode==51||event.keyCode==117){
        if(frontSelectAll){text.clear();editor.cursor=0;}
        else if(event.keyCode==51&&editor.cursor){text.erase(--editor.cursor,1);}
        else if(event.keyCode==117&&editor.cursor<text.size())text.erase(editor.cursor,1);
        frontSelectAll=NO;
    }else{
        NSString* add=command&&event.keyCode==9?[NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString]:event.characters;
        if(!add.length||(command&&event.keyCode!=9)||[add rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location!=NSNotFound)return;
        if(frontSelectAll){text.clear();editor.cursor=0;}
        auto added=bf::menuUTF32(add.UTF8String);
        if(frontNumericEdits.count(frontEditBinding)&&std::any_of(added.begin(),added.end(),[](auto c){return c<U'0'||c>U'9';}))return;
        for(const auto& w:frontLayout.widgets)if(w.binding==frontEditBinding&&w.maximumCharacters>0){
            const auto used=bf::menuUTF8(text).size();
            if(used>=size_t(w.maximumCharacters))return;
            while(!added.empty()&&bf::menuUTF8(added).size()>size_t(w.maximumCharacters)-used)added.pop_back();
            if(!added.empty()&&added.back()>=0xd800&&added.back()<=0xdbff)added.pop_back();
            break;
        }
        text.insert(editor.cursor,added);editor.cursor+=added.size();frontSelectAll=NO;
    }
    value=bf::menuUTF8(text);[self refreshFront];
}
#if !TARGET_OS_IPHONE // audits
- (void)auditHostedDebriefing:(Renderer*)coop {
    auto& world=*coop->jeepWorld;auto& soldier=*coop->physicsPreview;
    auto* round=world.conquestState();const auto frame=coop->wakeRoster->ticks();
    // Explicit audit fixture: drain one side through the existing ticket
    // producer, then let the actual hosted/client loop dispatch EndGame.
    while(round->tickets()[1]>0)round->playerDied(1);
    for(unsigned tick=0;tick<182;++tick){
        world.step(soldier,{});coop->wakeRoster->updateDisplayFrame(1.f/30);coop->wakeRoster->finishDisplayFrame(1.f/30);
        world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    }
    bf::demand(!round->playing()&&!world.playerState().alive&&coop->wakeRoster->ticks()==frame+182,
        "Hosted end-game stopped simulation or retained the living player");
    for(size_t i=0;i<coop->wakeRoster->botCount();++i)
        bf::demand(!coop->wakeRoster->bot(i).player.alive,"Hosted end-game retained a living bot");
    const auto expected=coop->spawnCatalog.preSpawnCameras.at(world.playerState().team);
    bf::demand(simd::length(world.playerCamera(soldier).columns[3].xyz-expected)<1e-4f,
        "Hosted end-game camera differs from authored before-spawn camera");

    [coop updateSpawnMenu:0];[coop updateRadioMenu:0];
    const auto frameControls=[coop menuFrame];
    bool clicked=false;
    for(const auto& button:frameControls.buttons){
        auto state=coop->debriefingNumbers;
        if(!coop->debriefingProfile.activateButton(button.action,state))continue;
        bool abort=false;
        coop->debriefingProfile.updateNumbers(state,1.f,[&](const auto& fn){abort|=fn=="DoneSkirmish";});
        if(!abort)continue;
        const auto& b=button.rectangle;
        [coop menuClick:bf::V2{b[0]+b[2]/2,b[1]+b[3]/2} button:1];clicked=true;break;
    }
    bf::demand(clicked,"Missing authored Abort control");
    [coop updateRadioMenu:.1f];bf::demand(self.renderer==coop&&coop->pendingRoundAction==bf::ConquestRoundAction::None,"Abort skipped the debriefing fade");
    [coop updateRadioMenu:.1f];bf::demand(coop->pendingRoundAction==bf::ConquestRoundAction::Done,"Abort did not finish its fade");
    [coop updateMovement];
    bf::demand(frontMenu&&frontPage==bf::RetailFrontPage::Home&&self.renderer!=coop&&self.renderer->menuOnly&&
        !self.renderer->frontBackdrop&&!self.renderer->jeepWorld&&!coop->wakeRoster&&!coop->jeepWorld&&frontHostedName.empty(),
        "Abort retained a world or failed to return to the main menu");
    [self leaveFrontPage];bf::demand(frontMenu&&frontPage==bf::RetailFrontPage::Home,"Escape resumed a finished match");
    std::cout<<"PASS authored end-of-round Abort, main menu, released local server and no stale Resume\n";
}
- (void)auditFrontSetup:(NSString*)output {
    using Page=bf::RetailFrontPage;
    frontAuditMuted=YES;
    auto capture=[&](NSString* label){[self.renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingFormat:@"-%@.png",label] width:960 height:640];};
    auto click=[&](const std::string& action){
        auto found=std::find_if(frontLayout.buttons.begin(),frontLayout.buttons.end(),[&](const auto& b){return b.action==action&&b.rectangle[2]>0&&b.rectangle[3]>0;});
        bf::demand(found!=frontLayout.buttons.end(),("Missing setup button "+action).c_str());auto r=found->rectangle;
        [self clickFront:bf::V2{r[0]+r[2]*.5f,r[1]+r[3]*.5f}];
    };
    auto key=[&](unsigned short code,NSString* chars,NSEventModifierFlags mods=0){
        auto event=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:mods timestamp:0
            windowNumber:self.window.windowNumber context:nil characters:chars charactersIgnoringModifiers:chars isARepeat:NO keyCode:code];
        [self keyDown:event];
    };
    auto edit=[&](const std::string& binding,NSString* text){
        auto found=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[&](const auto& w){return w.enabled&&w.kind==bf::RetailFrontWidget::Kind::Edit&&w.binding==binding;});
        bf::demand(found!=frontLayout.widgets.end(),("Missing enabled setup editor "+binding).c_str());auto box=found->rectangle;
        [self clickFront:bf::V2{box[0]+2,box[1]+2}];key(0,@"a",NSEventModifierFlagCommand);key(0,text);key(36,@"\r");
    };
    auto listRow=[&](const std::string& binding,size_t row){
        auto found=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[&](const auto& w){return w.enabled&&w.kind==bf::RetailFrontWidget::Kind::List&&w.binding==binding;});
        bf::demand(found!=frontLayout.widgets.end()&&row<found->visibleRows,("Missing visible setup list row "+binding).c_str());
        [self clickFront:bf::V2{found->rectangle[0]+22,found->firstRowY+found->rowHeight*(float(row)+.5f)}];
    };
    auto selectMod=[&](const std::string& id){
        [self goFront:Page::Home];click("MainNavigationCustomGame");
        auto found=std::find_if(frontMods->mods().begin(),frontMods->mods().end(),[&](const auto& m){return bf::canonical(m.id)==bf::canonical(id);});
        bf::demand(found!=frontMods->mods().end(),"Installed test game missing");
        const size_t row=size_t(found-frontMods->mods().begin());frontModFirst=row;[self refreshFront];listRow("CustomGame/CustomGameList",0);
        capture([NSString stringWithFormat:@"custom-%s",id.c_str()]);click("CustomGame/ActivateCustomGame");
        bf::demand(frontPage==Page::Home&&bf::canonical(frontMod->mod().id)==bf::canonical(id),("Custom Game did not activate "+id+": "+frontError).c_str());
    };
    auto chooseLevel=[&](const std::string& binding,const std::string& requested="wake"){
        auto found=std::find_if(frontLevels.begin(),frontLevels.end(),[&](const auto& level){return bf::canonical(level.archive.stem().string())==requested;});
        bf::demand(found!=frontLevels.end(),("Selected test level absent from active map catalog: "+requested).c_str());
        const auto wanted=size_t(found-frontLevels.begin());
        const size_t row=binding=="Host/Create/LevelsList"?size_t(std::find(frontAvailable.begin(),frontAvailable.end(),wanted)-frontAvailable.begin()):wanted;
        frontFirstRow=row;[self scrollFront:0];listRow(binding,row-frontFirstRow);
        bf::demand(frontSelection==wanted,"Setup selected wrong map");
    };
    [self showFrontMenu:nil];[self musicPlayer].setVolume(0);
    if(const char* intro=std::getenv("OPENBF42_AUDIT_INTRO181")){
        selectMod(intro);
        click("MainNavigationIntro");click("PlayIntro");
        auto* r=self.renderer;
        if(frontMod->resolveFile(frontMod->mod().introMovie).empty()){
            bf::demand(!r->frontPlayingIntro&&frontPage==Page::Intro,"Missing explicit intro unexpectedly started another movie");
            click("MainNavigationMultiplayer");click("CreateGameNavigation");
            bf::demand(frontPage==Page::CreateGame&&!frontLevels.empty(),"Activated game did not populate its Create Game map list");
            capture(@"active-levels");
            std::cout<<"PASS activated "<<frontMod->mod().id<<" through Custom Game and displayed "<<frontLevels.size()
                <<" Conquest maps; missing authored intro returned without playing another file"<<std::endl;return;
        }
        bf::demand(r->frontPlayingIntro&&r->frontMovie.duration()>1&&frontMusic->playing(bf::FrontMusicTrack::Intro),
            "The expansion intro did not start video and audio");
        r->frontMovieStart-=std::chrono::seconds(8);capture(@"intro-playing");
        bf::demand(r->frontMovieFrames&&r->menuTextures.at(r->frontMovieName).width==640&&r->menuPointerDraws==0,
            "Intro movie failed to reach the original menu's display");
        key(53,@"");bf::demand(!frontIntroEnd&&!r->frontPlayingIntro&&frontPage==Page::Intro&&
            !frontMusic->playing(bf::FrontMusicTrack::Intro),"Skipping the intro failed to return to the original menu");
        click("PlayIntro");[frontIntroEnd fire];
        bf::demand(!r->frontPlayingIntro&&frontPage==Page::Intro,"Completing the movie failed to return to the original menu");
        std::cout<<"PASS Custom Game intro, original PlayIntro button, Bink video and audio, skip and completion"<<std::endl;return;
    }
    const auto base=frontMod->mod().id;
    if(std::getenv("OPENBF42_AUDIT_FRONT_LISTS121")){
        click("MainNavigationMultiplayer");click("CreateGameNavigation");
        auto listWidget=[&](const std::string& binding){
            auto it=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[&](const auto& w){return w.binding==binding;});
            bf::demand(it!=frontLayout.widgets.end(),"Missing actual list widget");return *it;
        };
        const auto total=frontAvailable.size();auto w=listWidget("Host/Create/LevelsList");
        bf::demand(w.totalRows==total&&w.totalRows>w.paintedRows&&w.scrollThumb[3]>0,"Long map list has no scrollbar");
        const float x=w.scrollThumb[0]+w.scrollThumb[2]/2;
        [self clickFront:bf::V2{x,w.scrollHit[1]+w.scrollHit[3]-1}];
        bf::demand(frontFirstRow>0,"Original scrollbar page-down did not scroll");
        w=listWidget("Host/Create/LevelsList");
        [self clickFront:bf::V2{x,w.scrollThumb[1]+1}];
        [self dragFront:bf::V2{x,-500}];frontListDrag.reset();
        bf::demand(frontFirstRow==0,"Original scrollbar thumb did not drag to first map");
        for(size_t n=0;n<total;++n){frontFirstRow=0;[self refreshFront];listRow("Host/Create/LevelsList",0);click("Host/Create/AddLevel");}
        bf::demand(frontRotation.size()==total&&frontAvailable.empty(),"Multiple maps not transferred into queue");
        w=listWidget("Host/Create/SelectedLevelsList");bf::demand(w.totalRows>w.paintedRows,"Queue fixture did not overflow");
        [self scrollFrontList:w.binding rows:1000];w=listWidget(w.binding);
        const auto remove=frontRotation.back();listRow(w.binding,frontRotation.size()-1-frontRotationFirst);
        const auto order=frontRotation;
        click("Host/Create/MoveUpLevelsList");
        bf::demand(frontRotation[frontRotation.size()-2]==remove,"Queue move-up lost selected map");
        click("Host/Create/MoveDownLevelsList");bf::demand(frontRotation==order,"Queue move-down did not restore map order");
        click("Host/Create/RemoveLevel");
        bf::demand(frontRotation.size()+1==total&&frontAvailable.back()==remove&&frontAvailable.size()+frontRotation.size()==total,"Remove did not return only selected map");
        std::set<size_t> unique(frontRotation.begin(),frontRotation.end());unique.insert(frontAvailable.begin(),frontAvailable.end());
        bf::demand(unique.size()==total,"Create Game duplicated or lost a map");
        capture(@"queued-maps-scrollbars");
        std::clog<<"PASS actual Create Game available/queue scrollbars, page and drag, all available maps queued, selected removal, identity partition\n";
        return;
    }
    if(const char* map=std::getenv("OPENBF42_AUDIT_FRONT_COOP_MAP")){
        if(const char* mod=std::getenv("OPENBF42_AUDIT_FRONT_MOD"))selectMod(mod);
        const bool instant=std::getenv("OPENBF42_AUDIT_FRONT_INSTANT")!=nullptr;
        if(instant){
            click("MainNavigationSingleplayer");click("SkirmishNavigation");
            chooseLevel("Skirmish/SkirmishLevelsList",bf::canonical(map));click("Skirmish/StartSkirmish");
        }else{
            click("MainNavigationMultiplayer");click("CreateGameNavigation");
            listRow("Host/Create/GameTypeList",1);chooseLevel("Host/Create/LevelsList",bf::canonical(map));
            edit("Host/Create/MaxPlayers",@"8");click("Host/Create/AddLevel");click("Host/Lan/HostLanGame");
        }
        bf::demand(frontNext&&frontLevelReady,("Selected Coop map failed: "+frontError).c_str());
        click("InfoMenu/DeActivateInfoMenu");auto active=self.renderer;
        bf::demand(!frontMenu&&active->wakeRoster&&active->spawnMenu.visible,"Coop failed to reach deployment");
        auto groups=active->jeepWorld->spawnMenuGroups();
        auto spawn=std::find_if(groups.begin(),groups.end(),[&](const auto& g){return g.active&&g.team==active->jeepWorld->playerState().team;});
        bf::demand(spawn!=groups.end()&&active->jeepWorld->chooseSpawnGroup(spawn->id),"Selected Coop map has no available human spawn");
        if(const char* kit=std::getenv("OPENBF42_AUDIT_BOT_FIRE_KIT")){
            for(const auto& [teamSlot,name]:active->jeepWorld->spawnCatalog().kits)if(bf::canonical(name)==bf::canonical(kit)){
                auto group=std::find_if(groups.begin(),groups.end(),[&](const auto& g){return g.active&&g.team==teamSlot.first;});
                bf::demand(group!=groups.end(),"Weapon encounter kit has no available team spawn");
                for(size_t i=0;i<active->wakeRoster->botCount();++i)if(auto& b=active->wakeRoster->bot(i);b.player.team==teamSlot.first)
                    b.requestSpawn(group->id,teamSlot.second);
            }
        }
        const auto before=active->wakeRoster->ticks();
        unsigned updates=0,observedSpawn=0;
        // A map may restart the wave timer as the server leaves pregame. Wait
        // for actual deployment before counting the following six seconds.
        for(;updates<127u*30+180u&&(observedSpawn==0||updates<observedSpawn+180);++updates){
            auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
            world.step(soldier,{});active->wakeRoster->updateDisplayFrame(1.f/30);active->wakeRoster->finishDisplayFrame(1.f/30);
            world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
            if(observedSpawn==0&&world.playerState().alive)
                for(size_t i=0;i<active->wakeRoster->botCount();++i)
                    if(active->wakeRoster->bot(i).player.alive){observedSpawn=updates+1;break;}
        }
        std::array<size_t,3> alive{};
        for(size_t i=0;i<active->wakeRoster->botCount();++i){
            const auto& player=active->wakeRoster->bot(i).player;
            if(player.alive)++alive.at(player.team);
        }
        if(!observedSpawn||updates<observedSpawn+180||active->wakeRoster->ticks()!=before+updates){
            std::ostringstream failure;
            failure<<"Co-op deployment on "<<map<<": player alive="<<active->jeepWorld->playerState().alive
                   <<", remaining="<<active->jeepWorld->playerState().remaining<<", bots alive="<<alive[1]<<"/"<<alive[2]
                   <<", ticks="<<active->wakeRoster->ticks()<<"/"<<before+updates;
            throw std::runtime_error(failure.str());
        }
        if(const char* requested=std::getenv("OPENBF42_AUDIT_FRONT_COOP_VEHICLE")){
            auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
            const auto name=bf::canonical(requested);
            size_t model=0;
            while(model<world.modelCount()&&bf::canonical(world.modelDefinition(model).name)!=name)++model;
            bf::demand(model<world.modelCount(),"Requested Co-op vehicle was not spawned");
            auto& graph=world.dynamics(model).graph;auto door=bf::vehicleEntryPoint(graph,0);
            bf::demand(bool(door),"Requested Co-op vehicle has no driver entrance");
            soldier.state().object.setPhysicsPosition(graph.nodes[*door]->object.worldPosition());
            auto step=[&](const bf::JeepLiveInput& input){
                world.step(soldier,input);
                active->wakeRoster->updateDisplayFrame(1.f/30);active->wakeRoster->finishDisplayFrame(1.f/30);
                world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
            };
            bf::JeepLiveInput use;use.use=true;step(use);
            bf::demand(world.drivenModel()==model&&soldier.seated(),"Co-op player did not enter the requested vehicle");
            for(unsigned i=0;i<360;++i)step({});
            bf::demand(active->wakeRoster->ticks()==before+updates+361&&world.drivenModel()==model&&world.playerState().alive,
                "Co-op stopped updating or lost its occupied driver");
            std::cout<<"PASS human occupied "<<name<<" for 360 further Co-op updates; tick "<<active->wakeRoster->ticks()<<'\n';
            if(std::getenv("OPENBF42_AUDIT_OUTSIDE_WRECK")){
                auto& vehicle=world.dynamics(model);
                auto& root=graph.nodes.front()->object;
                const bf::V3 outside={active->terrain.worldSize*10,180,active->terrain.worldSize*10};
                root.setPhysicsPosition(outside);vehicle.body.linear.position=outside;
                step({}); // The normal ObjectManager refresh drops both sight memberships.
                auto* armor=vehicle.armorFor(0);
                bf::demand(armor&&armor->damage(armor->hitpoints+1),"Co-op hull failed to become a wreck");
                const auto expiry=unsigned(std::ceil(armor->deathRemaining*30))+120;
                for(unsigned n=0;n<expiry&&!vehicle.removed();++n)step({});
                bf::demand(vehicle.removed(),"Out-of-grid co-op wreck did not expire");
                const auto retired=active->wakeRoster->ticks();
                for(unsigned n=0;n<120;++n)step({});
                bf::demand(active->wakeRoster->ticks()==retired+120,"Co-op failed to continue after out-of-grid retirement");
                std::cout<<"PASS "<<name<<" wreck removed outside the map; hosted round continued to tick "<<active->wakeRoster->ticks()<<'\n';
            }
        }
        if(const char* aircraft=std::getenv("OPENBF42_AUDIT_LANDING_GEAR186"))auditLandingGear186(active,output,aircraft);
#include "../tools/viewer_night_spotting214.inc"
#include "../tools/viewer_coop_projectile189.inc"
#include "../tools/viewer_coop_equipment190.inc"
#include "../tools/viewer_radio_wheel191.inc"
#include "../tools/viewer_bfv_growth208.inc"
        if(std::getenv("OPENBF42_AUDIT_HOSTED_TICKS"))auditHostedMap(active);
        capture(@"coop-deployed");
        std::cout<<"PASS selected "<<map<<(instant?" Instant Battle":" Co-op")<<": human and "<<alive[1]+alive[2]<<" bots deployed (team 1: "<<alive[1]<<", team 2: "<<alive[2]<<"); "<<updates<<" complete updates\n";
        if(std::getenv("OPENBF42_AUDIT_FRONT_END_ROUND")){[self auditHostedDebriefing:active];capture(@"coop-aborted");}
        return;
    }
    if(const char* requested=std::getenv("OPENBF42_AUDIT_FRONT_MOD")){
        selectMod(requested);capture(@"custom-active");
        click("MainNavigationMultiplayer");click("CreateGameNavigation");
        bf::demand(!frontLevels.empty(),"Activated custom game has no Conquest maps in Create Game");
        capture(@"custom-maps");const auto count=frontLevels.size();
        if(const char* map=std::getenv("OPENBF42_AUDIT_FRONT_MAP")){
            listRow("Host/Create/GameTypeList",0);chooseLevel("Host/Create/LevelsList",bf::canonical(map));
            click("Host/Create/AddLevel");click("Host/Lan/HostLanGame");
            if(const auto* expected=std::getenv("OPENBF42_AUDIT_LOADING_ERROR")){
                bf::demand(!frontLoadActive&&!frontLevelReady&&!frontNext&&frontPage==Page::CreateGame&&
                    frontError.find(expected)!=std::string::npos,"Failed load did not restore Create Game with the affected asset");
                [self goFront:Page::Home];capture(@"returned-home");
                std::cout<<"PASS failed map load returned to an interactive menu\n";return;
            }
            bf::demand(frontNext&&frontLevelReady,(std::string("Custom map load failed: ")+frontError).c_str());
            capture(@"custom-loading");click("InfoMenu/DeActivateInfoMenu");
            auto active=self.renderer;
            bf::demand(!frontMenu&&active->spawnMenu.visible&&!active->wakeRoster&&active->gameMod&&
                bf::canonical(active->gameMod->mod().id)==bf::canonical(requested)&&
                bf::canonical(active->levelArchive.stem().string())==bf::canonical(map),"Custom map lost its activation or mode");
            if(std::getenv("OPENBF42_AUDIT_FLIGHT_HUD188")){
                for(unsigned i=0;i<45;++i){
                    active->jeepWorld->step(*active->physicsPreview,{});
                    [active updateSpawnMenu:1.f/30];
                    [active finishMenuFrame];active->jeepWorld->finishCameraFrame(1.f/30);
                    active->physicsPreview->finishAnimationFrame();active->jeepWorld->finishSoldierWeaponFrame(1.f/30);
                }
                bf::demand(active->spawnMap.panelReady(),"Hosted spawn panel did not finish opening");
            }
            if(const char* value=std::getenv("OPENBF42_AUDIT_FRONT_TEAM")){
                const int team=std::stoi(value);
                if(active->jeepWorld->playerState().team!=team){
                    // Select the requested side through the same request and
                    // player transition used by the spawn-menu team button.
                    if(std::getenv("OPENBF42_AUDIT_FLIGHT_HUD188")){
                        const auto frame=[active menuFrame];
                        const auto button=std::find_if(frame.buttons.begin(),frame.buttons.end(),[&](const auto& b){return b.selectedTeam==team;});
                        bf::demand(button!=frame.buttons.end(),"Missing hosted team button");
                        const auto r=button->rectangle;
                        [active menuClick:bf::V2{r[0]+r[2]*.5f,r[1]+r[3]*.5f} button:1];
                        bf::demand(active->jeepWorld->playerState().team==team,"Hosted team button did not change faction");
                    }else{
                        bf::demand(active->spawnMenu.requestTeam(team,active->jeepWorld->playerState().team)&&
                            active->jeepWorld->changeTeam(*active->physicsPreview,team),"Requested custom game team is unavailable");
                        [active updateSpawnMenu:0];
                    }
                }
            }
            auto groups=active->jeepWorld->spawnMenuGroups();
            auto spawn=std::find_if(groups.begin(),groups.end(),[&](const auto& g){return g.active&&g.team==active->jeepWorld->playerState().team;});
            if(std::getenv("OPENBF42_AUDIT_FLIGHT_HUD188")){
                bf::demand(spawn!=groups.end(),"No available spawn for aircraft audit");
                capture(@"deployment");
                for(const auto& group:groups){
                    if(!group.active||group.team!=active->jeepWorld->playerState().team)continue;
                    auto marker=active->spawnMap.mapToScreen(active->spawnMap.worldToMap(group.position));
                    [active menuClick:marker button:1];
                    if(active->spawnMenu.chosenGroup)break;
                }
                bf::demand(active->spawnMenu.chosenGroup,"Hosted map clicks did not select a spawn marker");
                [active menuEnter];
                bf::demand(!active->spawnMenu.visible&&active->spawnMenu.submittedGroup,"Return did not submit the selected hosted spawn");
            }else bf::demand(spawn!=groups.end()&&active->jeepWorld->chooseSpawnGroup(spawn->id),"Custom map has no human spawn");
            if(std::getenv("OPENBF42_AUDIT_SPAWN_DAMAGE")){
                // Exercise the normal world update with no vehicle occupied and no shots fired.
                auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
                std::map<size_t,float> lastHealth;
                std::vector<size_t> replacements;
                if(const char* requested=std::getenv("OPENBF42_AUDIT_SPAWN_REPLACEMENTS")){
                    std::istringstream indices(requested);size_t index;
                    while(indices>>index)replacements.push_back(index);
                    bf::demand(indices.eof()&&!replacements.empty(),"Expected space-separated vehicle indices for respawn audit");
                }
                const unsigned lastTick=replacements.empty()?900:2400;
                for(unsigned tick=0;tick<=lastTick;++tick){
                    for(size_t i=0;i<world.modelCount();++i){
                        const auto* armor=world.dynamics(i).armorFor(0);if(!armor)continue;
                        const float hp=armor->hitpoints;auto [previous,added]=lastHealth.emplace(i,hp);
                        if(!added&&previous->second==hp&&tick!=900&&tick!=lastTick)continue;
                        const auto matrix=world.modelWorld(i,0);const auto pos=matrix.columns[3].xyz;
                        std::clog<<"spawn-health t="<<tick<<" i="<<i<<" "<<world.modelDefinition(i).name
                                 <<" hp="<<hp<<" xyz="<<pos.x<<","<<pos.y<<","<<pos.z<<" upY="<<matrix.columns[1].y
                                 <<" speed="<<simd::length(world.dynamics(i).body.linear.velocity)<<'\n';
                        previous->second=hp;
                    }
                    if(tick==lastTick)break;
                    if(tick==900)for(size_t i:replacements){
                        auto* armor=world.dynamics(i).armorFor(0);
                        bf::demand(world.serverGameStatus()==1&&armor&&!armor->destroyed,"Respawn audit requires a live vehicle in a playing round");
                        armor->damage(armor->hitpoints+1,true);
                        std::clog<<"respawn-audit deliberately destroyed i="<<i<<" at t="<<tick<<'\n';
                    }
                    world.step(soldier,{});world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
                }
            }
            for(unsigned tick=0;tick<127u*30&&!active->jeepWorld->playerState().alive;++tick){
                auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
                world.step(soldier,{});world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
            }
            if(!active->jeepWorld->playerState().alive){
                const auto& world=*active->jeepWorld;const auto& player=world.playerState();
                std::ostringstream failure;
                failure<<map<<" deployment: team="<<player.team<<" selected group="<<spawn->id<<" requested group="<<player.requestedGroup
                       <<" successful spawns="<<world.respawns()
                       <<" remaining="<<player.remaining<<" game status="<<world.serverGameStatus()<<" available groups=";
                for(const auto& group:world.spawnMenuGroups())if(group.active&&group.team==player.team)failure<<group.id<<' ';
                throw std::runtime_error(failure.str());
            }
            for(unsigned tick=0;tick<90;++tick){
                auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
                world.step(soldier,{});world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
            }
#include "../tools/viewer_local_pickups202.inc"
#include "../tools/viewer_local_ce_truck202.inc"
#include "../tools/viewer_local_ce_fighter203.inc"
#include "../tools/viewer_local_ce_helicopter204.inc"
#include "../tools/viewer_local_ce210.inc"
#include "../tools/viewer_underwater211.inc"
#include "../tools/viewer_night_water212.inc"
#include "../tools/viewer_local_weather201.inc"
#include "../tools/viewer_neo_sky205.inc"
#include "../tools/viewer_tree_sway206.inc"
#include "../tools/viewer_bfv_growth208.inc"
#include "../tools/viewer_local_vehicle_spawn_check.inc"
#include "../tools/viewer_surface193.inc"
#include "../tools/viewer_neo_playtest188.inc"
            if(std::getenv("OPENBF42_AUDIT_VISUAL_COMPONENTS"))auditVisualComponents120(active,output);
            if(std::getenv("OPENBF42_AUDIT_HANDHELD121"))auditHandheld121(active,output);
            if(std::getenv("OPENBF42_AUDIT_VEHICLE_COMPONENTS"))auditVehicleComponents121(active,output);
            if(const char* aircraft=std::getenv("OPENBF42_AUDIT_LANDING_GEAR186"))auditLandingGear186(active,output,aircraft);
            if(std::getenv("OPENBF42_AUDIT_VEHICLE122"))auditVehicle122(active,output);
            if(std::getenv("OPENBF42_AUDIT_AERIAL_CAPTURE"))auditAerialCaptureLabel(active,output);
            if(std::getenv("OPENBF42_AUDIT_SCENERY_MATERIALS"))auditSceneryMaterials120(active,output);
            if(std::getenv("OPENBF42_AUDIT_FRONT_GUIDED"))auditLocalGuided(active,output);
            if(std::getenv("OPENBF42_AUDIT_FRONT_FIRE")){
                auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
                const auto* inventory=world.soldierInventory();
                const auto* item=inventory?inventory->selectedItem():nullptr;
                bf::demand(item&&item->firearms().ammo()>0,"Custom map has no loaded equipped weapon");
                const auto name=inventory->itemName();const int ammo=item->firearms().ammo();
                const auto shots=world.weaponShots();
                for(unsigned tick=0;tick<60;++tick){
                    bf::JeepLiveInput input;input.fire=true;
                    world.step(soldier,input);world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
                }
                const auto* afterInventory=world.soldierInventory();
                const auto* afterItem=afterInventory?afterInventory->selectedItem():nullptr;
                bf::demand(world.playerState().alive&&afterItem&&afterInventory->itemName()==name&&world.weaponShots()>shots&&afterItem->firearms().ammo()<ammo,
                    "Custom map equipped weapon did not fire through the live world");
                std::cout<<"PASS custom map live weapon "<<name<<" shots="<<world.weaponShots()-shots<<" ammo="<<ammo<<"->"<<afterItem->firearms().ammo()<<'\n';
            }
            capture(@"custom-playing");
            if(std::getenv("OPENBF42_AUDIT_DISCONNECT")){[self auditDisconnectButton];return;}
            [self showFrontMenu:nil];
            std::cout<<"PASS "<<requested<<" "<<map<<" local Conquest loading, deployment and 90 updates\n";
        }
        selectMod(base);capture(@"base-restored");
        std::cout<<"PASS original Custom Game activation for "<<requested<<", "<<count
            <<" Conquest maps and return to "<<base<<"; gameplay not implied\n";
        return;
    }
    selectMod("XPack1");click("MainNavigationSingleplayer");click("SkirmishNavigation");
    bf::demand(std::any_of(frontLevels.begin(),frontLevels.end(),[&](const auto& l){return bf::canonical(l.archive.string()).find(bf::canonical(frontMod->mod().directory.string()))==0;}),"Expansion Instant Battle has no expansion levels");
    capture(@"expansion-instant");
    if(const char* expansion=std::getenv("OPENBF42_AUDIT_FRONT_EXPANSION")){
        const bool localConquest=std::string(expansion)=="conquest";
        if(localConquest){
            [self goFront:Page::Home];click("MainNavigationMultiplayer");click("CreateGameNavigation");
            listRow("Host/Create/GameTypeList",0);chooseLevel("Host/Create/LevelsList","anzio");
            click("Host/Create/AddLevel");click("Host/Lan/HostLanGame");
        }else{chooseLevel("Skirmish/SkirmishLevelsList","anzio");click("Skirmish/StartSkirmish");}
        bf::demand(frontNext&&frontLevelReady,(std::string("Expansion ")+(localConquest?"local Conquest":"Instant Battle")+" failed to load: "+frontError).c_str());
        capture(@"expansion-loading");click("InfoMenu/DeActivateInfoMenu");
        auto active=self.renderer;
        bf::demand(!frontMenu&&active->spawnMenu.visible&&active->gameMod&&
            bf::canonical(active->gameMod->mod().id)=="xpack1"&&bf::canonical(active->levelArchive.stem().string())=="anzio"&&
            (!localConquest||!active->wakeRoster),"Expansion Ready did not retain its activation and selected mode/level");
        capture(@"expansion-deployment");
        if(localConquest){
            auto groups=active->jeepWorld->spawnMenuGroups();
            auto spawn=std::find_if(groups.begin(),groups.end(),[&](const auto& g){return g.active&&g.team==active->jeepWorld->playerState().team;});
            bf::demand(spawn!=groups.end()&&active->jeepWorld->chooseSpawnGroup(spawn->id),"Expansion Conquest has no available human spawn");
            for(unsigned tick=0;tick<1100&&!active->jeepWorld->playerState().alive;++tick){
                auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
                world.step(soldier,{});world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
            }
            bf::demand(active->jeepWorld->playerState().alive,"Expansion Conquest failed actual human deployment");
            capture(@"expansion-playing");
        }
        std::cout<<"PASS actual Custom Game activation through Anzio "<<(localConquest?"local Conquest Ready, human deployment and90 playing frames":"Instant Battle Ready and Metal deployment")<<std::endl;
        [self showFrontMenu:nil];click("MainNavigationSingleplayer");click("SkirmishNavigation");
    }
    chooseLevel("Skirmish/SkirmishLevelsList");
    const auto expansionPreview="front:"+bf::canonical(frontMod->mod().id)+":"+frontLevels.at(frontSelection).thumbnail;
    auto expansionTexture=self.renderer->menuTextures.at(expansionPreview);
    selectMod(base);
    click("MainNavigationSingleplayer");click("SkirmishNavigation");chooseLevel("Skirmish/SkirmishLevelsList");
    const auto basePreview="front:"+bf::canonical(frontMod->mod().id)+":"+frontLevels.at(frontSelection).thumbnail;
    bf::demand(expansionPreview!=basePreview&&expansionTexture!=self.renderer->menuTextures.at(basePreview),
        "Same-name level previews reused another active game's cached texture");
    bf::demand(std::any_of(frontLayout.draws.begin(),frontLayout.draws.end(),[&](const auto& d){return d.texture==basePreview;}),
        "Level preview lost its active-game provenance");
    auto hard=std::find_if(frontLayout.buttons.begin(),frontLayout.buttons.end(),[](const auto& b){auto i=b.numericWrites.find("Skirmish/SkirmishDifficultyLevel");return i!=b.numericWrites.end()&&i->second==4;});
    bf::demand(hard!=frontLayout.buttons.end(),"Missing authored Hard preset");auto box=hard->rectangle;[self clickFront:bf::V2{box[0]+1,box[1]+1}];
    bf::demand(frontSettings->aiSkill==3&&frontSettings->botRatio==3&&frontSettings->deathPenalty==3,"Preset did not apply all authored assignments");
    auto custom=std::find_if(frontLayout.buttons.begin(),frontLayout.buttons.end(),[](const auto& b){auto i=b.numericWrites.find("Skirmish/SkirmishDifficultyLevel");return i!=b.numericWrites.end()&&i->second==1;});
    bf::demand(custom!=frontLayout.buttons.end(),"Missing authored Custom preset");box=custom->rectangle;[self clickFront:bf::V2{box[0]+1,box[1]+1}];
    auto skill=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[](const auto& w){return w.enabled&&w.binding=="Skirmish/SkirmishAiSkill";});
    bf::demand(skill!=frontLayout.widgets.end(),"Missing custom skill slider");auto slider=*skill;
    [self clickFront:bf::V2{slider.rectangle[0]+slider.rectangle[2]-1,slider.rectangle[1]+2}];
    [self dragFront:bf::V2{slider.rectangle[0]+slider.rectangle[2]+50,slider.rectangle[1]+2}];frontSlider.reset();frontListDrag.reset();
    bf::demand(frontSettings->aiSkill==4,"Slider drag did not reach original maximum");
    edit("Options/General/SkirmishPercentageOfBots",@"50");edit("Options/General/SkirmishPercentageOfCpu",@"12");
    auto expected=frontSettings->match(*frontLevels[frontSelection].playerLimit[frontTeam],frontTeam);
    bf::demand(expected.botSkill==1&&expected.cpuPercent==12&&expected.ticketLossPerDeath==10,"Singleplayer selection conversion");
    capture(@"instant-settings");click("Skirmish/StartSkirmish");
    bf::demand(frontNext&&frontLevelReady,("Selected Instant Battle settings failed to load: "+frontError).c_str());
    bf::demand(frontNext->wakeRoster&&frontNext->wakeRoster->botCount()==expected.players-1&&
        frontNext->conquestCatalog.settings.maxPlayers==int(expected.players)&&
        frontNext->conquestCatalog.settings.ticketLossPerDeath==10,"Instant Battle settings did not reach runtime");
    const auto instantObserved=frontNext->wakeRoster->setupObservation();
    bf::demand(instantObserved.botSkill==expected.botSkill&&instantObserved.cpuQuotient==double(float(expected.cpuPercent)/100.f)&&
        instantObserved.maximumPlayers==int(expected.players)&&instantObserved.teamRatio==std::array<float,2>{expected.teamRatio[1],expected.teamRatio[2]},
        "Instant settings did not reach actual AI owners");
    bf::demand(instantObserved.levelScript==expected.levelScript()&&
        instantObserved.scriptedTicketLossPerMinute==std::array<float,2>{15,30}&&
        frontNext->conquestCatalog.settings.ticketLossPerMinute[1]==15&&frontNext->conquestCatalog.settings.ticketLossPerMinute[2]==30,
        "Instant Battle executed Coop declarations instead of the selected team script");
    click("InfoMenu/DeActivateInfoMenu");[self showFrontMenu:nil];
    click("MainNavigationMultiplayer");click("CreateGameNavigation");
    bf::demand(std::none_of(frontLayout.buttons.begin(),frontLayout.buttons.end(),[](const auto& b){return b.action=="Host/Internet/HostInternetGame";}),"Unsupported Internet hosting remained clickable");
    listRow("Host/Create/GameTypeList",1);chooseLevel("Host/Create/LevelsList");
    edit("Host/Create/ServerName",@"Local co-op audit");edit("Host/Create/MaxPlayers",@"8");
    edit("Host/Create/Tickets",@"150");edit("Host/Create/GameTime",@"1");
    click("CreateGameMenuPage2");edit("Host/Create/AxisTeamRatio",@"2");edit("Host/Create/AlliedTeamRatio",@"1");
    edit("Host/Create/Coop/CoopAiSkill",@"60");edit("Host/Create/Coop/CoopCpu",@"15");capture(@"create-coop-settings");
    click("Host/Create/AddLevel");click("Host/Lan/HostLanGame");
    bf::demand(frontNext&&frontLevelReady,("Create Coop failed: "+frontError).c_str());
    bf::demand(frontNext->wakeRoster&&frontNext->wakeRoster->botCount()==7&&frontNext->conquestCatalog.settings.maxPlayers==8&&
        frontNext->conquestCatalog.settings.ticketRatio==1.5f&&frontNext->conquestCatalog.settings.timeLimitSeconds==60,
        "Create Coop settings did not reach running server");
    const auto coopObserved=frontNext->wakeRoster->setupObservation();
    bf::demand(coopObserved.botSkill==.6f&&coopObserved.cpuQuotient==double(15.f/100.f)&&
        coopObserved.maximumPlayers==8&&coopObserved.teamRatio==std::array<float,2>{2,1}&&coopObserved.levelScript=="Coop.con"&&
        coopObserved.scriptedTicketLossPerMinute==std::array<float,2>{15,10000},"Coop settings did not reach actual AI owners");
    bf::demand(std::any_of(frontLayout.draws.begin(),frontLayout.draws.end(),[](const auto& d){return d.text=="150%";}),
        "Create Coop welcome did not display its actual ticket percentage");
    auto coop=frontNext;click("InfoMenu/DeActivateInfoMenu");
    auto groups=coop->jeepWorld->spawnMenuGroups();
    auto spawn=std::find_if(groups.begin(),groups.end(),[&](const auto& g){return g.active&&g.team==coop->jeepWorld->playerState().team;});
    bf::demand(spawn!=groups.end()&&coop->jeepWorld->chooseSpawnGroup(spawn->id),"Coop has no available local spawn");
    const auto before=coop->wakeRoster->ticks();
    for(unsigned tick=0;tick<1100&&(tick<90||!coop->jeepWorld->playerState().alive);++tick){
        auto& world=*coop->jeepWorld;auto& soldier=*coop->physicsPreview;
        world.step(soldier,{});coop->wakeRoster->updateDisplayFrame(1.f/30);coop->wakeRoster->finishDisplayFrame(1.f/30);
        world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    }
    bf::demand(coop->wakeRoster->ticks()>=before+90&&coop->jeepWorld->playerState().alive,"Created Coop failed to update and deploy the local player");
    capture(@"coop-deployed");
    [self showFrontMenu:nil];click("MainNavigationMultiplayer");click("LocalNavigation");
    listRow("Join/Lan/LanServerList",0);capture(@"local-join");click("Join/Lan/JoinLanGame");
    bf::demand(!frontMenu&&self.renderer==coop,"Local Join replaced the existing in-process server");
    if(std::getenv("OPENBF42_AUDIT_FRONT_END_ROUND")){
        [self auditHostedDebriefing:coop];capture(@"coop-aborted");
    }
    [self showFrontMenu:nil];click("MainNavigationMultiplayer");click("CreateGameNavigation");
    listRow("Host/Create/GameTypeList",0);chooseLevel("Host/Create/LevelsList");click("Host/Create/AddLevel");
    click("Host/Lan/HostLanGame");bf::demand(frontNext&&frontLevelReady&&!frontNext->wakeRoster,"Local Conquest unexpectedly created bots");
    click("InfoMenu/DeActivateInfoMenu");capture(@"local-conquest");
    [self showFrontMenu:nil];click("MainNavigationSingleplayer");click("SkirmishNavigation");
    bf::demand(frontSettings->botPercent==50&&frontSettings->cpuPercent==12,"Setup settings did not persist across maps");
    std::cout<<"PASS original Custom Game XPack1/base activation, installed expansion list, authored difficulty preset/slider/numeric edits, Instant Battle runtime population, local Coop settings and 90 playing updates, existing local Join, botless Conquest"<<std::endl;
}
- (void)auditFrontMenu:(NSString*)output {
    if(std::getenv("OPENBF42_AUDIT_CURSOR176")){[self auditLoadingCursor176:output];return;}
    if(std::getenv("OPENBF42_AUDIT_FRONT_JOIN131")){[self auditFrontRemoteJoin:output];return;}
    if(std::getenv("OPENBF42_AUDIT_FRONT_NETWORK130")||std::getenv("OPENBF42_AUDIT_FRONT_NETWORK127")){[self auditFrontNetwork:output];return;}
    if(std::getenv("OPENBF42_AUDIT_FRONT_SETUP")){[self auditFrontSetup:output];return;}
    using Page=bf::RetailFrontPage;
    using Track=bf::FrontMusicTrack;
    const bool auditMenuMute=std::getenv("OPENBF42_AUDIT_MENU_MUTE")!=nullptr;
    frontAuditMuted=YES;
    if(auditMenuMute)[clientPreferences setBool:YES forKey:@"OpenBF42MenuMusicMuted"]; // Older clients persisted the M shortcut.
    else [self musicPlayer].setVolume(0);
    auto capture=[&](NSString* label){
        auto path=label.length?[output.stringByDeletingPathExtension stringByAppendingFormat:@"-%@.png",label]:output;
        [self.renderer snapshot:path width:960 height:640];
    };
    auto button=[&](const std::string& name){
        auto it=std::find_if(frontLayout.buttons.begin(),frontLayout.buttons.end(),[&](const auto& b){
            return b.action==name&&b.rectangle[2]>=1&&b.rectangle[3]>=1;
        });
        if(it==frontLayout.buttons.end())throw std::runtime_error("Missing authored menu hit target "+name);
        auto b=it->rectangle;[self clickFront:bf::V2{b[0]+b[2]*.5f,b[1]+b[3]*.5f}];
    };
    auto key=[&](unsigned short code,NSString* characters,NSEventModifierFlags modifiers=0,BOOL repeat=NO){
        auto e=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:modifiers timestamp:0
            windowNumber:self.window.windowNumber context:nil characters:characters charactersIgnoringModifiers:characters
            isARepeat:repeat keyCode:code];
        [self keyDown:e];
    };
    auto editProfile=[&](const std::string& binding,NSString* string){
        auto field=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[&](const auto& w){
            return w.kind==bf::RetailFrontWidget::Kind::Edit&&w.binding==binding;
        });
        bf::demand(field!=frontLayout.widgets.end(),"Missing original profile field");
        auto r=field->rectangle;[self clickFront:bf::V2{r[0]+3,r[1]+3}];key(0,@"a",NSEventModifierFlagCommand);key(0,string);
    };
    const bool startedWithoutWorld=self.renderer->menuOnly;
    [self showStartupMenu];
    if(auditMenuMute){
        auto& menu=[self musicPlayer];
        const auto effects=menu.effectsVolume();
        bf::demand(!frontMenuMusicMuted&&menu.playing(Track::Menu)&&menu.playbackVolume()>0,
            "A saved mute from an earlier launch silenced the new menu session");
        key(46,@"m");
        bf::demand(menu.playing(Track::Menu)&&menu.playbackVolume()==0&&frontMenuMusicMuted,
            "M did not silence the playing menu track");
        key(46,@"m",0,YES);key(46,@"m",NSEventModifierFlagCommand);
        bf::demand(menu.playbackVolume()==0&&menu.effectsVolume()==effects,"Key repeat, command-M or mute changed the wrong audio state");
        button("Profile/NewProfile");editProfile("Profile/ProfileName",@"m");key(46,@"m");
        bf::demand(frontProfile=="mm"&&menu.playbackVolume()==0,"Music shortcut captured a typed profile character");
        [self finishFrontEdit];[self goFront:Page::Loading];
        frontMusic.reset();
        [self musicPlayer].setVolume(.01f);[self playFrontMusic:Track::Loading];
        bf::demand(frontMusic->playing(Track::Loading)&&frontMusic->playbackVolume()==0,"A new music player lost the mute setting");
        frontLoadActive=YES;key(46,@"m");frontLoadActive=NO;
        bf::demand(frontMusic->playing(Track::Loading)&&std::abs(frontMusic->playbackVolume()-.01f)<.0001f&&
            !frontMenuMusicMuted,"M did not restore the configured volume during loading");
        std::cout<<"PASS startup music at configured volume despite legacy mute, M toggle, player recreation and unmute during loading\n";
        return;
    }
    if(startedWithoutWorld){
        auto* r=self.renderer;
        bf::demand(!r->jeepWorld&&!r->physicsPreview&&!r->vehicleAudio&&r->vehicleModels.vehicles.empty()&&r->scene.instances.empty(),
            "Front-end startup loaded an unselected world");
        [self closeFrontMenu:nil];bf::demand(frontMenu,"Resume closed a menu with no running session");
        if(std::getenv("OPENBF42_AUDIT_STARTUP_ONLY")){
            capture(@"");std::cout<<"PASS original startup profile/menu without world construction\n";return;
        }
    }
    bf::demand(frontPage==Page::Profile&&!self.renderer->mouseCaptured,"Startup must open the original profile chooser with a free pointer");
    const auto profileTexture="front:"+bf::canonical(frontMod->mod().id)+":menu/menu_profile_512x256.tga";
    bf::demand(std::any_of(frontLayout.draws.begin(),frontLayout.draws.end(),[&](const auto& d){
        return bf::canonical(d.texture)==profileTexture&&d.rgba[3]>0;
    }),"Original profile panel did not reach its authored visible state");
    self.renderer->menuMouse={400,286};[self refreshFront];capture(@"profile");
    button("Profile/NewProfile");editProfile("Profile/ProfileName",@"Bad?Profile");
    button("Profile/UseProfile");bf::demand(frontNumbers["Profile/ShowProfileError"]==1,"Original invalid profile path was accepted");
    key(53,@"\x1b");editProfile("Profile/ProfileName",@"Island Scout");
    editProfile("Options/General/PlayerName",@"Deck Scout");button("Profile/UseProfile");
    bf::demand(frontPage==Page::Home&&self.renderer->localPlayerName=="Deck Scout","Created profile did not reach the player");
    button("MainNavigationOptions");button("ControlsNavigation");button("ControlsAirMenu");
    {
        const auto originalKeys=frontKeys;
        auto settingsKey=frontKeySettingsName(*frontMod);
        id savedKeyPreference=[clientPreferences objectForKey:settingsKey];
        auto chooseSlot=[&](int row,int alternate){
            for(const auto& b:frontLayout.buttons){
                if(b.action!="Options/Controls/WaitForKey")continue;
                if(b.numericWrites.at("Options/Controls/Key/ActiveKey")!=row||
                   b.numericWrites.at("Options/Controls/Alternate")!=alternate)continue;
                const auto rect=b.rectangle;[self clickFront:bf::V2{rect[0]+rect[2]*.5f,rect[1]+rect[3]*.5f}];
                bf::demand(frontNumbers["Options/Controls/WaitForKey"]!=0,"Click did not begin retail key capture");return;
            }
            throw std::runtime_error("Missing original key slot "+std::to_string(row));
        };
        button("CommonControlsMenu");button("CommonControlsPage2");button("CommonControlsPage3");
        button("ControlsLandSeaMenu");button("LandSeaControlsPage2");
        button("ControlsAirMenu");button("AirControlsPage2");button("ControlsInfantryMenu");
        const auto primary=*bf::frontControlSlot("Infantry",6,0),alternate=*bf::frontControlSlot("Infantry",6,1);
        chooseSlot(6,0);key(35,@"p");chooseSlot(6,1);key(61,@"",NSEventModifierFlagOption);
        bf::demand(frontKeys.input(primary)=="IDKey_P"&&frontKeys.input(alternate)=="IDKey_RightAlt","Primary or alternate key capture failed");
        chooseSlot(6,0);key(53,@"");bf::demand(frontPage==Page::Controls&&frontKeys.input(primary)=="IDKey_P"&&
            !frontNumbers["Options/Controls/WaitForKey"],"Escape did not cancel key capture");
        bf::demand(std::any_of(frontLayout.draws.begin(),frontLayout.draws.end(),[](const auto& d){return d.text=="P";})&&
            std::any_of(frontLayout.draws.begin(),frontLayout.draws.end(),[](const auto& d){return d.text=="OPTION";}),
            "Original controls page did not paint the updated labels");
        button("Options/Controls/SaveAllControls");[self loadFrontKeyBindings];
        bf::demand(frontKeys.input(primary)=="IDKey_P"&&frontKeys.input(alternate)=="IDKey_RightAlt","Saved controls did not reload");
        button("InfantryControlsPage2");button("Options/Controls/ShowControlsConfirmation");button("Options/Controls/DefaultAllControls");
        bf::demand(!frontNumbers["Options/Controls/ShowControlsConfirmation"]&&frontKeys.input(primary)==
            bf::FrontKeyBindings::load(*frontMod,"Default").input(primary),"Controls reset confirmation did not restore defaults");
        if(savedKeyPreference)[clientPreferences setObject:savedKeyPreference forKey:settingsKey];
        else [clientPreferences removeObjectForKey:settingsKey];
        frontKeys=originalKeys;[self loadFrontKeyBindings];button("ControlsAirMenu");
    }
    const bool originalInvert=frontAir->invert;button("Options/Controls/Air/AirMouseInvert");
    bf::demand(frontAir->invert!=originalInvert,"Original Air checkbox did not toggle");
    auto airSlider=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[](const auto& w){return w.binding=="Options/Controls/Air/AirMouseSensitivity";});
    bf::demand(airSlider!=frontLayout.widgets.end()&&airSlider->enabled&&!airSlider->integerValue,"Air sensitivity is not an enabled continuous slider");
    const auto slider=*airSlider;const auto travel=slider.rectangle[2]-slider.thumbWidth;
    const float cursor=(frontAir->mouseSensitivity-slider.minimum)*(travel/(slider.maximum-slider.minimum));
    [self clickFront:bf::V2{slider.rectangle[0]+cursor+slider.thumbWidth*.5f,slider.rectangle[1]+slider.rectangle[3]*.5f}];
    const bf::V2 dragPoint{slider.rectangle[0]+.37f*travel+slider.thumbWidth*.5f,slider.rectangle[1]+slider.rectangle[3]*.5f};
    [self dragFront:dragPoint];frontSlider.reset();
    bf::demand(simd_distance(self.renderer->menuMouse,dragPoint)<.001f,"Menu pointer did not follow the sensitivity thumb");
    button("Options/Controls/SaveAllControls");
    const auto savedAir=savedAirSettings(*frontMod);
    bf::demand(savedAir.invert!=originalInvert&&std::abs(savedAir.mouseSensitivity-.37f)<.0001f,"Aircraft controls did not persist their configured values");
    capture(@"air-controls");[self goFront:Page::Home];
    [self closeFrontMenu:nil];
    key(53,@"\x1b");
    bf::demand(frontMenu&&frontPage==Page::Home,"Escape exposed a world while the client had no active match");
    [self closeFrontMenu:nil];frontProfiles.reset();[self showStartupMenu];
    bf::demand(frontPage==Page::Profile&&frontProfile=="Island Scout"&&frontEdit=="Deck Scout","Relaunch lost profile or nickname");
    auto profileList=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[](const auto& w){return w.binding=="Profile/ProfileList";});
    bf::demand(profileList!=frontLayout.widgets.end(),"Startup has no selectable profile list");
    auto listRect=profileList->rectangle;auto rowY=profileList->firstRowY+.5f*profileList->rowHeight;
    auto step=profileList->rowHeight;const auto chosen=frontProfiles->selected;
    [self clickFront:bf::V2{listRect[0]+12,rowY}];
    bf::demand(frontProfiles->selected==0&&frontProfile!=std::string("Island Scout"),"Selecting an existing profile did not update the fields");
    [self clickFront:bf::V2{listRect[0]+12,rowY+step*chosen}];button("MainNavigationCustomGame");
    bf::demand(frontPage==Page::CustomGame&&self.renderer->localPlayerName=="Deck Scout"&&
        [[clientPreferences stringForKey:@"OpenBF42Profile"] isEqualToString:@"Island Scout"],"Top navigation did not activate the highlighted profile");
    [self goFront:Page::Home];
    bf::demand(frontMenu&&self.sampleCount==4&&self.renderer->worldAnisotropy==16,"Missing default 4x MSAA or 16x filtering");
    bf::demand(self.renderer->frontMovieFrames>0,"Main menu did not decode the authored movie");
    auto frames=self.renderer->frontMovieFrames;
    self.renderer->frontMovieStart-=std::chrono::milliseconds(120);
    auto pass=self.currentRenderPassDescriptor;
    bf::demand(pass.colorAttachments[0].texture.sampleCount==4&&pass.depthAttachment.texture.sampleCount==4&&
        pass.colorAttachments[0].resolveTexture==self.currentDrawable.texture,"Live Metal view has no four-sample drawable resolve");
    [self draw];auto fence=[self.renderer->queue commandBuffer];[fence commit];[fence waitUntilCompleted];
    bf::demand(fence.status==MTLCommandBufferStatusCompleted&&self.renderer->frontMovieFrames>frames&&
        frontMusic&&frontMusic->playing(Track::Menu),"Main-menu drawable, movie advance or music output failed");
    capture(@"");button("Exit/ShowExit");
    bf::demand(std::any_of(frontLayout.buttons.begin(),frontLayout.buttons.end(),[](const auto& b){return b.action=="Exit/Exit";}),"Missing authored quit confirmation");
    [self leaveFrontPage];button("MainNavigationOptions");bf::demand(frontPage==Page::Options,"Retail Options navigation failed");
    button("GeneralOptionsNavigation");bf::demand(frontPage==Page::GeneralOptions,"General Options navigation failed");
    auto edit=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[](const auto& w){
        return w.binding=="Options/General/PlayerName"&&w.kind==bf::RetailFrontWidget::Kind::Edit;
    });
    bf::demand(edit!=frontLayout.widgets.end(),"No authored player-name field");
    auto rect=edit->rectangle;[self clickFront:bf::V2{rect[0]+3,rect[1]+3}];key(0,@"a",NSEventModifierFlagCommand);
    auto event=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0
        windowNumber:self.window.windowNumber context:nil characters:@"Wake Scout" charactersIgnoringModifiers:@"Wake Scout" isARepeat:NO keyCode:13];
    [self frontKey:event];button("Options/General/SaveGeneralOptions");
    bf::demand(self.renderer->localPlayerName=="Wake Scout","Player-name edit did not reach the local profile");
    if(self.renderer->jeepWorld)bf::demand(self.renderer->personalScores.player(self.renderer->jeepWorld->playerState().id)->name=="Wake Scout",
        "Player-name edit did not reach scoreboard");
    capture(@"general");
    const bool reduced=std::getenv("OPENBF42_AUDIT_REDUCED_GRAPHICS")!=nullptr;
    if(reduced){
        auto graphics=[[self gameMenu] itemWithTitle:@"Graphics for Next Map"].submenu;
        for(NSMenuItem* category in graphics.itemArray){
            const int n=[category.title isEqualToString:@"Anti-aliasing"]?1:4;
            auto choice=[category.submenu itemWithTag:n];bf::demand(choice!=nil,"Missing graphics preset");
            [NSApp sendAction:choice.action to:choice.target from:choice];
        }
    }
    [self goFront:Page::Home];button("MainNavigationSingleplayer");button("SkirmishNavigation");
    bf::demand(frontPage==Page::InstantBattle&&!frontLevels.empty(),"Retail Instant Battle list missing");
    const char* requested=std::getenv("OPENBF42_AUDIT_MAP");
    auto selected=std::find_if(frontLevels.begin(),frontLevels.end(),[&](const auto& item){return item.name==(requested?requested:"Midway");});
    bf::demand(selected!=frontLevels.end(),"Requested map missing from installed singleplayer catalog");
    const auto wanted=size_t(selected-frontLevels.begin());frontFirstRow=wanted;[self scrollFront:0];
    auto list=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[](const auto& w){return w.binding=="Skirmish/SkirmishLevelsList";});
    bf::demand(list!=frontLayout.widgets.end()&&list->rowHeight>0,"Missing authored level list geometry");
    auto box=list->rectangle;[self clickFront:bf::V2{box[0]+12,list->firstRowY+list->rowHeight*(.5f+wanted-frontFirstRow)}];
    bf::demand(frontSelection==wanted,"Click selected the wrong level");capture(@"instant");
    button("Skirmish/StartSkirmish");
    if(!frontLevelReady||!frontNext||!frontMusic->playing(Track::Loading))throw std::runtime_error("Level loading or music failed: "+frontError);
    bf::demand(frontLoadFrames>2&&frontLoadMoved&&frontLoadMonotonic&&frontLoadStat.loadedBytes>0&&!frontLoadActive&&
        !frontNext->levelAssetsOwner->loadingCallback&&!frontNext->levelAssetsOwner->loadingRead,
        "Loading screen did not advance its original progress animation or release its callback");
    std::cout<<"PASS original loading animation: "<<frontLoadFrames<<" presented callbacks; Ready clears resource observer\n";
    capture(@"loading");
    if(frontNext->wakeRoster){
        const auto tick=frontNext->wakeRoster->ticks();const auto water=frontNext->waterScroll.layer1;
        [self setGameFocused:YES];
        for(unsigned i=0;i<6;++i){
            frontNext->previous=std::chrono::steady_clock::now()-std::chrono::milliseconds(34);
            [self.renderer drawInMTKView:self];
        }
        bf::demand(frontNext->previewProblem.empty()&&frontNext->wakeRoster->ticks()>tick&&frontNext->waterScroll.layer1!=water,
            "Ready briefing froze the hosted world or water animation");
        const auto after=frontNext->wakeRoster->ticks();capture(@"loading-running");
        bf::demand(frontNext->wakeRoster->ticks()==after,"A briefing snapshot advanced simulation");
        std::cout<<"PASS ready briefing: world advances before Ready; snapshot leaves server clock unchanged\n";
    }
    button("InfoMenu/DeActivateInfoMenu");
    auto current=self.renderer;
    bf::demand(current->worldSamples==(reduced?1u:4u)&&self.sampleCount==current->worldSamples&&
        current->worldAnisotropy==(reduced?4u:16u),"Next-map graphics preference did not reach Metal");
    const bool audioReady=current->levelMusic.empty()?!frontMusic->playing():frontMusic->playing(Track::Level);
    bf::demand(!frontMenu&&current->levelArchive==selected->archive&&current->spawnMenu.visible&&
        current->localPlayerName=="Wake Scout"&&audioReady,"Ready did not transfer profile, deployment and music ownership");
    capture(@"deployment");auto groups=current->jeepWorld->spawnMenuGroups();
    const char* requestedGroup=std::getenv("OPENBF42_AUDIT_SPAWN_GROUP");
    auto group=std::find_if(groups.begin(),groups.end(),[&](const auto& g){
        return g.active&&g.team==current->jeepWorld->playerState().team&&(!requestedGroup||g.id==std::stoi(requestedGroup));
    });
    bf::demand(group!=groups.end()&&current->jeepWorld->chooseSpawnGroup(group->id),"No friendly spawn on selected map");
    const bool localDeployed=auditHostedMap(current);
    bf::demand(localDeployed,"Selected map failed to deploy the local player");
    if(requestedGroup){
        const auto& selectedGroup=current->spawnCatalog.groups.at(group->id);
        const bool allParatroopers=std::all_of(selectedGroup.points.begin(),selectedGroup.points.end(),[&](size_t i){return current->spawnCatalog.points.at(i).parachute;});
        if(allParatroopers)bf::demand(current->physicsPreview->parachuteOpen(),"Authored human paratrooper spawn did not open its canopy");
    }
    [self showFrontMenu:nil];bf::demand(frontMusic->playing(Track::Menu),"Returning to the main menu did not restore its track");
    button("MainNavigationOptions");button("ControlsNavigation");button("ControlsAirMenu");
    const bool beforeSave=current->airViewSettings.invert;
    button("Options/Controls/Air/AirMouseInvert");button("Options/Controls/SaveAllControls");
    bf::demand(current->airViewSettings.invert!=beforeSave&&current->airViewSettings.invert==savedAirSettings(*frontMod).invert,
        "Saving Air inversion did not apply to the running world and profile");
    button("Options/Controls/Air/AirMouseInvert");button("Options/Controls/SaveAllControls");
    bf::demand(current->airViewSettings.invert==beforeSave,"Air checkbox failed its reverse toggle while in game");
    std::cout<<"PASS running-world Air inversion: both checkbox directions, Save, live input setting and profile reload\n";
    [self closeFrontMenu:nil];bf::demand(current==self.renderer&&!frontMenu,"Resume replaced the active round");
    if(!requestedGroup&&current->jeepWorld->playerState().alive&&!current->jeepWorld->driving()){
        const auto prior=frontKeys;
        frontKeys.assign({"Infantry","c_PIThrottle",1,0},"IDKey_U");[self saveFrontKeyBindings];
        if(current->spawnMenu.visible)[current menuEnter];
        bf::demand(!current->spawnMenu.visible,"Deployed player did not close the spawn screen");
        // This audit window is intentionally in the background. Exercise
        // AppKit key events in captured gameplay without taking the user's pointer.
        const bool captured=current->mouseCaptured;current->mouseCaptured=true;
        key(13,@"w");bf::demand([current heldInfantryKeys].forward==0,"Former forward key still drives the soldier");
        key(32,@"u");bf::demand([current heldInfantryKeys].forward==1,"New forward key did not reach the soldier controller");
        auto up=[NSEvent keyEventWithType:NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0 timestamp:0
            windowNumber:self.window.windowNumber context:nil characters:@"u" charactersIgnoringModifiers:@"u" isARepeat:NO keyCode:32];
        [self keyUp:up];bf::demand([current heldInfantryKeys].forward==0,"Releasing a customized key left forward held");
        current->mouseCaptured=captured;frontKeys=prior;[self saveFrontKeyBindings];
        std::cout<<"PASS deployed soldier uses the saved forward key and releases it on key-up\n";
    }
    std::cout<<"PASS retail menu clicks, editable name, level list and thumbnail, main/load music, Play, deployment on "
        <<current->terrain.name<<", resume, "<<self.sampleCount<<"x MSAA and "<<current->worldAnisotropy<<"x filtering"<<std::endl;
}
#endif
