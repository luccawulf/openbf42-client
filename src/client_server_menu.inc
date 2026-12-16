// SPDX-License-Identifier: GPL-3.0-or-later
// Native browser adapter for the installed InternetMenu/ConfirmationMenu graph.
// Discovery and gameplay ports remain separate. All network waits run off the
// render thread; generation checks discard callbacks from cancelled work.
- (std::string*)frontServerFilterString:(const std::string&)binding {
    if(binding=="Filter/ServerFilter")return &frontServerFilters.server;
    if(binding=="Filter/PlayersFilter")return &frontServerFilters.players;
    if(binding=="Filter/PingFilter")return &frontServerFilters.ping;
    if(binding=="Filter/GameFilter")return &frontServerFilters.game;
    if(binding=="Filter/MapFilter")return &frontServerFilters.map;
    return nullptr;
}
- (void)applyFrontServerFilters {
    auto filters=frontServerFilters;
    filters.noPassword=frontNumbers["Filter/NonPasswordFilter"]!=0;
    filters.dedicatedOnly=frontNumbers["Filter/DedicatedOnlyFilter"]!=0;
    filters.nonEmptyOnly=frontNumbers["Filter/NonEmptyOnlyFilter"]!=0;
    filters.favoritesOnly=frontNumbers["Filter/FavoritesOnlyFilter"]!=0;
    filters.pureOnly=frontNumbers["Filter/PureOnlyFilter"]!=0;
    filters.officialOnly=frontNumbers["Filter/OfficialOnlyFilter"]!=0;
    filters.punkBusterOnly=frontNumbers["Filter/PunkbusterOnlyFilter"]!=0;
    try{bf::net::validateServerBrowserFilters(filters);frontServerAppliedFilters=std::move(filters);frontServerFirst=0;}
    catch(const std::invalid_argument&){[self showFrontServerNotice:bf::menuUTF8(frontLexicon->at("ERROR_INVALID_FILTER"))];return;}
    [self refreshFront];
}
- (void)initializeFrontServers {
    if(frontServerInitialized)return;
    frontServerInitialized=true;frontServerSelection=SIZE_MAX;frontServerPort=14567;
    for(NSDictionary* row in [clientPreferences arrayForKey:@"OpenBF42ServerFavorites"]){
        if(![row isKindOfClass:NSDictionary.class])continue;
        id host=row[@"host"],port=row[@"port"];
        if(![host isKindOfClass:NSString.class]||![port isKindOfClass:NSNumber.class])continue;
        const NSInteger value=[port integerValue];if(value<=0||value>65535)continue;
        frontServerFavorites.push_back({[host UTF8String],uint16_t(value)});
    }
    for(const auto& endpoint:frontServerFavorites){bf::net::ServerInfo info;info.gameEndpoint=endpoint;frontServers.push_back(std::move(info));}
}
- (BOOL)frontServerIsFavorite:(const bf::net::Endpoint&)endpoint {
    return std::find(frontServerFavorites.begin(),frontServerFavorites.end(),endpoint)!=frontServerFavorites.end();
}
- (void)saveFrontServerFavorites {
    NSMutableArray* rows=[NSMutableArray array];
    for(const auto& endpoint:frontServerFavorites)[rows addObject:@{@"host":[NSString stringWithUTF8String:endpoint.host.c_str()],@"port":@(endpoint.port)}];
    [clientPreferences setObject:rows forKey:@"OpenBF42ServerFavorites"];
}
- (std::string)frontServerText:(const std::string&)bytes {
    NSString* text=[[NSString alloc] initWithBytes:bytes.data() length:bytes.size() encoding:NSUTF8StringEncoding];
    if(!text)text=[[NSString alloc] initWithBytes:bytes.data() length:bytes.size() encoding:NSISOLatin1StringEncoding];
    return text?text.UTF8String:"";
}
- (void)setFrontServerStatus:(const std::string&)message {
    frontServerStatus=[self frontServerText:message];
    if(frontMenu&&frontPage==bf::RetailFrontPage::Internet)self.window.subtitle=[NSString stringWithUTF8String:frontServerStatus.c_str()];
}
- (void)showFrontServerNotice:(const std::string&)message {
    [self setFrontServerStatus:message];
#if TARGET_OS_IPHONE
    std::cout<<"[notice] "<<frontServerStatus<<std::endl;
#endif
    if(frontNumbers["InfoErrorMessage/ShowInfoText"]!=0)return; // Keep the notice being read stable.
    frontServerNotice=frontServerStatus;
    if(frontMenu&&frontPage==bf::RetailFrontPage::Internet){frontNumbers["InfoErrorMessage/ShowInfoText"]=1;[self refreshFront];}
}
- (void)recordFrontConnection:(const bf::net::ConnectionAttemptDiagnostic&)report {
    if(frontAuditMuted)return; // Synthetic UI checks never alter a user's log.
    try{
        NSURL* library=[NSFileManager.defaultManager URLsForDirectory:NSLibraryDirectory inDomains:NSUserDomainMask].firstObject;
        NSURL* dir=[library URLByAppendingPathComponent:@"Logs/OpenBF42" isDirectory:YES];
        if(!dir||![NSFileManager.defaultManager createDirectoryAtURL:dir withIntermediateDirectories:YES attributes:nil error:nil])return;
        const std::filesystem::path path([[dir URLByAppendingPathComponent:@"connection-attempts.log"] fileSystemRepresentation]);
        std::error_code error;
        if(std::filesystem::file_size(path,error)>1024*1024&&!error){
            const auto previous=path.string()+".previous";std::filesystem::remove(previous,error);
            error.clear();std::filesystem::rename(path,previous,error);if(error)return;
        }
        std::ofstream log(path,std::ios::app);log<<report.jsonLine();
    }catch(...){/* A diagnostic file must never break Join or cancellation. */}
}
- (void)dismissFrontServerNotice {
    frontNumbers["InfoErrorMessage/ShowInfoText"]=0;
    if(frontServerRetryAddress){frontServerRetryAddress=false;frontNumbers["Join/AddServer/ShowAddServer"]=1;}
    [self refreshFront];
}
- (BOOL)ownsFrontRemoteSession {
    auto* r=self.renderer;
    return r&&r->remoteLevel&&frontRemoteBridge&&r->remoteBridge==frontRemoteBridge&&r->remoteGeneration==frontServerGeneration;
}
- (void)cancelFrontDiscovery {
    if(frontDiscoveryCancel)frontDiscoveryCancel->store(true);
    ++frontDiscoveryGeneration;frontDiscoveryCancel.reset();frontServerUpdating=false;
}
- (void)cancelFrontServerWork {
    [self cancelFrontDiscovery];
    if(self.renderer)self.renderer->prepareRemoteBriefing={};
    if(frontServerCancel)frontServerCancel->store(true);
    if(frontRemoteBridge)frontRemoteBridge->close(frontServerGeneration);
    ++frontServerGeneration;frontServerConnecting=false;
    frontServerCancel.reset();
}
- (void)bindFrontServers:(bf::SpawnMenuView&)state {
    frontServerRows=bf::net::serverBrowserRows(frontServers,frontServerAppliedFilters,frontServerSort,frontServerFavorites);
    if(frontServerFirst>=frontServerRows.size())frontServerFirst=0;
    auto& list=state.lists["Join/Internet/InternetServerList"];
    // InternetMenu::registerMenuData 0x4b7480 and BfListBoxData::addColumn
    // 0x5fadb8: absolute positions, including reserved/icon columns. Hidden
    // columns 12/13 carry the endpoint in the original; it is retained in info.
    list.columns={0,16,20,32,45,57,69,223,283,323,419,540};list.totalRows=frontServerRows.size();list.firstRow=frontServerFirst;
    size_t people=0;
    for(size_t row=0;row<frontServerRows.size();++row){
        const size_t i=frontServerRows[row];
        const auto& server=frontServers[i];
        auto field=[&](const char* key){const auto found=server.fields.find(key);return found==server.fields.end()?std::string{}:[self frontServerText:found->second];};
        const auto count=field("numplayers");
        if(!count.empty()&&count.size()<7&&std::all_of(count.begin(),count.end(),[](unsigned char c){return c>='0'&&c<='9';}))people+=std::stoul(count);
        const auto pictures=bf::net::serverBrowserPictures(server,[&](const auto& id){return frontMods->serverInfoPicture(*frontResources,id);});
        for(const auto& pic:pictures)frontListPictures.remember(pic.name);
        if(row<frontServerFirst)continue;
        std::vector<bf::SpawnMenuListCell> cells(list.columns.size());
        for(const auto& pic:pictures){
            auto& cell=cells[pic.column];cell.picture=pic.name;cell.pictureRect={pic.x,pic.y,16,16};
        }
        auto& name=cells[6];auto& players=cells[7];auto& ping=cells[8];auto& mode=cells[9];auto& map=cells[10];
        name.text=field("hostname");if(name.text.empty())name.text=server.gameEndpoint.host+":"+std::to_string(server.gameEndpoint.port);
        const auto maximum=field("maxplayers");players.text=count.empty()?"":count+(maximum.empty()?"":"/"+maximum);
        ping.text=server.fields.empty()?"":std::to_string(int(server.pingMilliseconds));mode.text=field("gametype");map.text=field("mapname");
        name.text="> "+name.text; // BfMultiplayerLobby::outputServer 0x54204c.
        list.rows.push_back(std::move(cells));
    }
    const auto selected=std::find(frontServerRows.begin(),frontServerRows.end(),frontServerSelection);
    const size_t row=size_t(selected-frontServerRows.begin());
    list.selectedRow=selected!=frontServerRows.end()&&row>=frontServerFirst?row-frontServerFirst:SIZE_MAX;
    if(selected==frontServerRows.end())frontServerSelection=SIZE_MAX;
    state.numbers["Join/NumPlayers"]=people;state.numbers["Join/NumServers"]=frontServerRows.size();state.numbers["Join/TotServers"]=frontServers.size();
    state.numbers["Join/Internet/Updating"]=frontServerUpdating;
    state.numbers["Join/Internet/EnableAddFavorite"]=frontServerSelection<frontServers.size()&&![self frontServerIsFavorite:frontServers[frontServerSelection].gameEndpoint];
    state.numbers["Join/Internet/ShowLegend"]=0;
    state.strings["ServerInfo/ServerInfoName"]="";state.strings["ServerInfo/ServerIpPort"]="";state.strings["ServerInfo/ServerPing"]="";
    for(const auto* key:{"Filter/ServerFilter","Filter/PlayersFilter","Filter/PingFilter","Filter/GameFilter","Filter/MapFilter"})state.strings[key]=*[self frontServerFilterString:key];
    if(frontServerSelection<frontServers.size())try{
        auto details=bf::net::serverBrowserDetails(frontServers[frontServerSelection],bf::menuUTF8(frontLexicon->at("MULTIPLAYER_MS")));
        state.strings["ServerInfo/ServerInfoName"]=[self frontServerText:details.name];
        state.strings["ServerInfo/ServerIpPort"]=[self frontServerText:details.address];
        state.strings["ServerInfo/ServerPing"]=[self frontServerText:details.ping];
        auto fill=[&](const char* key,const auto& rows,size_t& first,std::vector<float> columns){
            auto& target=state.lists[key];target.columns=std::move(columns);target.totalRows=rows.size();
            if(first>=rows.size())first=0;target.firstRow=first;
            for(size_t i=first;i<rows.size();++i){std::vector<bf::SpawnMenuListCell> cells;
                for(const auto& value:rows[i]){bf::SpawnMenuListCell cell;cell.text=[self frontServerText:value];cells.push_back(std::move(cell));}
                target.rows.push_back(std::move(cells));
            }
        };
        fill("ServerInfo/PlayerInfoList",details.players,frontServerPlayerFirst,{0,132,172,215,257,290,350});
        fill("ServerInfo/RulesList",details.rules,frontServerRuleFirst,{0,110,112,220});
    }catch(const std::exception& error){[self setFrontServerStatus:std::string("Server details unavailable: ")+error.what()];}
    // Filter::initFilter 0x4cfe00: the blank mod identifier uses FILTER_ALL.
    state.strings["Filter/CustomGameFilter"]=bf::menuUTF8(frontLexicon->at("FILTER_ALL"));
    state.strings["InfoErrorMessage/InfoText"]=frontServerNotice;
    state.strings["Join/AddServer/IP1"]=frontServerHost;state.numbers["Join/AddServer/Port"]=frontServerPort;
    if(auto edit=frontNumericEdits.find("Join/AddServer/Port");edit!=frontNumericEdits.end())state.strings[edit->first]=edit->second;
}
- (void)acceptFrontServer:(const bf::net::ServerInfo&)info generation:(uint64_t)generation {
    if(generation!=frontDiscoveryGeneration)return;
    auto found=std::find_if(frontServers.begin(),frontServers.end(),[&](const auto& row){return row.gameEndpoint==info.gameEndpoint;});
    if(found==frontServers.end())frontServers.push_back(info);else *found=info;
    [self setFrontServerStatus:"Finding servers: "+std::to_string(frontServers.size())+" responded"];
    if(frontMenu&&frontPage==bf::RetailFrontPage::Internet)[self refreshFront];
}
- (bf::net::Endpoint)primaryMasterServer {
    NSString* stored=[clientPreferences stringForKey:@"OpenBF42MasterServer"];
    if(stored.length)try{return bf::net::parseMasterAddress(stored.UTF8String);}catch(const std::exception&){}
    return {bf::net::defaultMasterHost,bf::net::masterServerPort};
}
#if !TARGET_OS_IPHONE // the first screen has this there
- (void)editMasterServer:(id)sender {
    (void)sender;
    if(self.window.attachedSheet)return;
    const bool resumeCapture=self.renderer->mouseCaptured;
    if(resumeCapture)[self releaseMouseCapture];
    const auto current=[self primaryMasterServer];
    NSAlert* alert=[NSAlert new];
    alert.messageText=@"Master Server Address";
    alert.informativeText=@"Enter an IPv4 address or hostname. You can include a port, such as example.org:28900. The Internet browser also searches OpenSpy.";
    NSTextField* field=[[NSTextField alloc] initWithFrame:NSMakeRect(0,0,345,24)];
    const auto address=current.host+(current.port==bf::net::masterServerPort?"":":"+std::to_string(current.port));
    field.stringValue=[NSString stringWithUTF8String:address.c_str()];
    alert.accessoryView=field;
    NSButton* save=[alert addButtonWithTitle:@"Save"];
    [alert addButtonWithTitle:@"Cancel"];[alert addButtonWithTitle:@"Use Default"];
    auto trimmed=^NSString*{return [field.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];};
    id observer=[NSNotificationCenter.defaultCenter addObserverForName:NSControlTextDidChangeNotification object:field
        queue:nil usingBlock:^(NSNotification*){
            try{(void)bf::net::parseMasterAddress(trimmed().UTF8String);save.enabled=YES;}
            catch(const std::exception&){save.enabled=NO;}
        }];
    [alert.window setInitialFirstResponder:field];
    [alert beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        [NSNotificationCenter.defaultCenter removeObserver:observer];
        if(resumeCapture)[self requestMouseCapture];
        if(response==NSAlertSecondButtonReturn||response==NSModalResponseCancel)return;
        if(response==NSAlertThirdButtonReturn)[clientPreferences removeObjectForKey:@"OpenBF42MasterServer"];
        else if(response==NSAlertFirstButtonReturn){
            try{(void)bf::net::parseMasterAddress(trimmed().UTF8String);}catch(const std::exception&){return;}
            [clientPreferences setObject:trimmed() forKey:@"OpenBF42MasterServer"];
        }else return;
        if([self primaryMasterServer]==current)return;
        [self cancelFrontDiscovery];frontServers.clear();frontServerFirst=0;frontServerSelection=SIZE_MAX;
        if(frontMenu&&frontPage==bf::RetailFrontPage::Internet&&!frontServerConnecting)[self refreshFrontServers];
    }];
}
#endif
- (void)refreshFrontServers {
    [self cancelFrontDiscovery];[self initializeFrontServers];
    const uint64_t generation=frontDiscoveryGeneration;
    const auto cancel=std::make_shared<std::atomic_bool>(false);frontDiscoveryCancel=cancel;frontServerUpdating=true;
    frontServers.clear();frontServerFirst=0;frontServerSelection=SIZE_MAX;
    for(const auto& endpoint:frontServerFavorites){bf::net::ServerInfo row;row.gameEndpoint=endpoint;frontServers.push_back(std::move(row));}
    auto primary=[self primaryMasterServer];
    bf::net::Endpoint openSpy{bf::net::openSpyMasterHost,bf::net::masterServerPort};
    // Test-only override is confined to an isolated audit preferences domain
    // and a loopback literal, so rendered regressions never query public hosts.
    const bool localFixture=frontAuditMuted&&primary.host=="127.0.0.1"&&[clientPreferences integerForKey:@"OpenBF42AuditMasterPort"]>0;
    if(localFixture){
        const auto secondary=[clientPreferences integerForKey:@"OpenBF42AuditSecondMasterPort"];
        openSpy={"127.0.0.1",uint16_t(secondary>0?secondary:[clientPreferences integerForKey:@"OpenBF42AuditMasterPort"])};
    }
    [self setFrontServerStatus:"Finding community servers…"];[self refreshFront];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0), ^{
        std::string failure,warning;size_t discovered=0;
        try{
            bf::net::DiscoveryOptions options;options.cancelled=cancel.get();options.timeout=std::chrono::milliseconds(5000);options.maxServers=1024;
            auto directory=bf::net::discoverCommunityServers(primary,openSpy,options);
            const auto& endpoints=directory.servers;warning=directory.warning;
            discovered=endpoints.size();
            std::atomic_size_t next{0};std::vector<std::thread> workers;
            try{for(size_t worker=0;worker<std::min(size_t(4),endpoints.size());++worker)workers.emplace_back([&]{
                while(!cancel->load()){
                    const size_t index=next.fetch_add(1);if(index>=endpoints.size())break;
                    try{
                        auto queryOptions=options;queryOptions.timeout=std::chrono::milliseconds(1800);
                        const auto info=bf::net::queryServer(endpoints[index],queryOptions);
                        // Do not let an escaping Objective-C block refer to
                        // captures stored in this worker lambda after it exits.
                        const uint64_t callbackGeneration=generation;
                        auto* callbackOwner=self;
                        const auto snapshot=std::make_shared<const bf::net::ServerInfo>(info);
                        dispatch_async(dispatch_get_main_queue(), ^{[callbackOwner acceptFrontServer:*snapshot generation:callbackGeneration];});
                    }catch(const std::exception& error){
                        // Offline listed servers do not abort the browser.
                        if(localFixture)std::clog<<"Local fixture query failed: "<<error.what()<<'\n';
                    }
                }
            });}catch(...){for(auto& worker:workers)if(worker.joinable())worker.join();throw;}
            for(auto& worker:workers)worker.join();
        }catch(const std::exception& e){failure=e.what();}
        dispatch_async(dispatch_get_main_queue(), ^{
            if(generation!=frontDiscoveryGeneration)return;
            frontServerUpdating=false;frontDiscoveryCancel.reset();
            size_t responding=0;for(const auto& row:frontServers)responding+=!row.fields.empty();
            if(!failure.empty())[self showFrontServerNotice:failure];
            else {
                auto status=std::to_string(responding)+" servers responded ("+std::to_string(discovered)+" listed).";
                if(!warning.empty())status+=" One directory was unavailable. "+warning;
                [self setFrontServerStatus:status];
            }
            if(frontMenu&&frontPage==bf::RetailFrontPage::Internet)[self refreshFront];
        });
    });
}
- (void)beginFrontServerConnection:(const bf::net::Endpoint&)endpoint {
    [self beginFrontServerConnection:endpoint reconnectWith:std::string{} restartMod:nullptr allowUnreservedRestart:YES];
}
- (void)beginFrontServerConnection:(const bf::net::Endpoint&)endpoint reconnectWith:(const std::string&)token
                       restartMod:(const bf::GameModActivation*)restartMod allowUnreservedRestart:(BOOL)allowUnreservedRestart {
    const bf::net::Endpoint target=endpoint; // Own the address across the asynchronous block.
    const auto reconnectToken=token;
    const bool allowReconnect=!singleMatchCheck;
    const bool diagnosticAudit=frontAuditMuted&&!std::getenv("OPENBF42_AUDIT_FRONT_JOIN131");
    if(!diagnosticAudit&&!frontServerCredentials)[self loadRememberedNetworkKeys];
    if(!diagnosticAudit&&!frontServerCredentials&&frontCredentialLoadStatus){
        [self showFrontServerNotice:cdKeyReadProblem];return;
    }
    if(!diagnosticAudit&&!frontServerCredentials){[self requestFrontServerKey:target];return;}
    // startJoinGame constructs the GameClient before it opens the connection.
    // A later join therefore uses the restart path even if login failed.
    // The browser route replays only the startup multiplayer menus. After any other
    // page, such as Options, join as the original does from a freshly started game.
    const bool restart=frontGameCreated||!frontListPictures.unsupportedVisit.empty();
    const auto menuRoute=restart?bf::net::InternetJoinMenu::Restart:bf::net::InternetJoinMenu::Browser;
    frontGameCreated=true;
    if([self ownsFrontRemoteSession]){
        [self returnToFrontAfterRound];[self goFront:bf::RetailFrontPage::Internet];
    }else [self cancelFrontServerWork];
    frontRemoteContent.reset();frontRemoteLoad.reset();
    if(restartMod&&(!frontMod||frontMod->mod().id!=restartMod->mod().id)){
        try{[self loadFrontRemoteModResources:*restartMod];}
        catch(const std::exception& error){[self showFrontServerNotice:error.what()];return;}
    }
    const uint64_t generation=frontServerGeneration;
    const auto bridge=std::make_shared<bf::net::NetworkClientBridge143>(generation);frontRemoteBridge=bridge;
    const auto worldDispatchPending=std::make_shared<std::atomic_bool>(false);
    const auto cancel=std::make_shared<std::atomic_bool>(false);frontServerCancel=cancel;frontServerConnecting=true;
    const auto credentials=frontServerCredentials;
    const auto catalog=*frontMods;
    const auto dataDirectory=frontMod->dataDirectory();
    const auto selectedModId=frontMod->mod().id;
    const auto playerName=frontEdit;
    auto selectedSpeed=frontSettings->connectionProfile;
    if(frontProfiles&&frontProfiles->selected<frontProfiles->rows.size()){
        const auto& name=frontProfiles->rows[frontProfiles->selected].name;
        const auto folder=bf::FrontProfiles::folderName(name);
        if(!folder.empty()&&folder!="."&&folder!=".."&&folder.find_first_of("/\\")==std::string::npos&&
           !frontMod->resolveFile("Settings/Profiles/"+folder+"/GeneralOptions.con").empty()){
            const auto profile=bf::FrontSkirmishSettings::load(*frontMod,folder);
            if(profile.connectionProfile)selectedSpeed=profile.connectionProfile;
        }
    }
    // The native preference uses the retail menu's 1..4 values. Login keeps
    // its bootstrap rate until the local player and the database are ready.
    NSNumber* speed=[clientPreferences objectForKey:@"OpenBF42ConnectionSetting"];
    if(speed&&speed.integerValue>=1&&speed.integerValue<=4)selectedSpeed=int(speed.integerValue)+1;
    frontJoinAddress=target.host+":"+std::to_string(target.port);
    frontLevelReady=NO;frontNext=nil;
    [self setFrontServerStatus:"Connecting to "+frontJoinAddress+"… (Escape cancels)"];
    [self goFront:bf::RetailFrontPage::Loading];
    [self draw];
    const bool qaMovement=frontAuditMuted||(singleMatchCheck&&target.host=="127.0.0.1");
    frontConnectionWorker=dispatch_group_create();
    dispatch_group_async(frontConnectionWorker,dispatch_get_global_queue(QOS_CLASS_UTILITY,0), ^{
        std::shared_ptr<bf::OnlineMovementLog> movement;
        std::string message;
        bool missingCredentials=false;
        std::optional<bf::net::ServerGameStatusEvent::Restart> nextRound;
        std::optional<bf::GameModActivation> restartReady;
        auto loadedModId=selectedModId;
        bf::net::ConnectionAttemptDiagnostic report(target);
        report.clientBuild=uint32_t([[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"] intValue]);
        using Stage=bf::net::ConnectionAttemptDiagnostic::Stage;
        const auto began=std::chrono::steady_clock::now();
        std::unique_ptr<bf::net::GameSession> session;
        try{
            constexpr auto profile=bf::net::AuthClientProfile::RetainedWindows1610;
            const auto identity=bf::net::identityForProfile(profile);
            bf::net::GameConnectionOptions options;options.cancelled=cancel.get();
            options.gameVersion=identity.gameVersion;
            options.reconnectToken=reconnectToken;
            report.clientGameVersion=options.gameVersion;
            report.compiledExecutableIdentity=identity.compiledExecutableChecksum;
            session=bf::net::GameSession::connect(target,options);
            if(session->isOpen())bridge->setConnectionType(generation,session->connectionType());
            // InternetMenu joins team0 using login profile0. Its selected
            // connection speed is restored only after startJoinGame succeeds.
            // The name request must precede auth: the original server's auth
            // consumer requires the player created by this request.
            if(session->isOpen())session->requestPlayer(playerName,0);
            if(session->isOpen())report.stage=Stage::ReceivingDetails;
            std::future<bf::net::LocalAuthResult> authentication;
            std::chrono::steady_clock::time_point authenticationBegan;
            struct CancelPreparation {std::shared_ptr<std::atomic_bool> token;~CancelPreparation(){token->store(true);}} cancelPreparation{cancel};
            std::shared_ptr<FrontRemoteLoadResult> loaded;
            bool authenticationStarted=false,authenticationSubmitted=false,levelStarted=false,levelAcknowledged=false;
            if(session->isOpen())dispatch_async(dispatch_get_main_queue(), ^{
                if(generation==frontServerGeneration)[self setFrontServerStatus:"Server connected. Receiving game details… (Escape cancels)"];
            });
            bool postJoinSpeedApplied=false,localPlayerCreated=false,databaseCreated=false;
            while(session->isOpen()){
                bool simulationAdvanced=false;
                for(auto& command:bridge->takeCommands(generation,&simulationAdvanced)){
                    if(auto* player=std::get_if<bf::net::RemotePlayerConstructed143>(&command)){
                        session->submitPlayerCreated(player->playerId);
                        localPlayerCreated|=session->result().startup.localPlayerId==player->playerId;
                    }else if(std::holds_alternative<bf::net::RemoteDatabaseConstructed143>(command)){
                        session->submitDatabaseCreated();databaseCreated=true;
                    }else if(auto* input=std::get_if<bf::PlayerAction>(&command))session->submitPlayerAction(*input);
                    else session->submitClientEvent(std::move(std::get<bf::net::EncodedStartupReply>(command)));
                }
                if(selectedSpeed&&!postJoinSpeedApplied&&localPlayerCreated&&databaseCreated&&simulationAdvanced){
                    session->setConnectionType(*selectedSpeed);
                    bridge->setConnectionType(generation,session->connectionType());
                    postJoinSpeedApplied=true;
                }
                try{session->poll(std::chrono::milliseconds(20),simulationAdvanced?1:0);}
                catch(...){if(session->shouldWaitForMapChange(bool(nextRound),allowUnreservedRestart))break;throw;}
                bool rulesChanged=false;
                // Preserve world packets until their registered components can
                // consume them; receiving a length-delimited body is not applying it.
                auto packets=session->takePackets();
                for(auto& packet:packets){
                    for(const auto& event:packet.events){
                        if(const auto* status=std::get_if<bf::net::ServerGameStatusEvent>(&event);status&&status->restart)
                            nextRound=status->restart;
                        rulesChanged|=std::holds_alternative<bf::net::ServerGameRulesEvent>(event)||std::holds_alternative<bf::net::ServerTimerSyncEvent>(event);
                    }
                }
                // A terminal control datagram may follow the round transition in the same
                // poll. Keep the announcement above, then stop work on the closed session.
                if(!session->isOpen())break;
                bridge->receive(generation,std::move(packets),session->serverTimeMilliseconds());
                if(auto failure=bridge->error(generation);!failure.empty())throw std::runtime_error(failure);
                if(levelAcknowledged&&!worldDispatchPending->exchange(true))dispatch_async(dispatch_get_main_queue(), ^{
                    worldDispatchPending->store(false);
                    if(generation==frontServerGeneration)[self applyFrontRemotePackets:generation forGameUpdate:NO];
                });
                if(diagnosticAudit&&session->result().startup.challenge){
                    const auto& startup=session->result().startup;
                    message="Connected to "+(startup.server?startup.server->name:target.host);
                    if(startup.content)message+=" (mod: "+startup.content->modId+")";
                    message+=". Authentication is not ready; no player joined.";
                    session->disconnect();break;
                }
                const auto& startup=session->result().startup;
                if(levelStarted&&rulesChanged&&startup.rules){
                    const auto rules=*startup.rules;
                    dispatch_async(dispatch_get_main_queue(), ^{if(generation==frontServerGeneration&&frontRemoteContent){frontRemoteContent->rules=rules;[self refreshFront];}});
                }
                if(!authenticationStarted&&startup.challenge&&startup.content){
                    const bf::net::AuthInputRequest request{profile,
                        bf::net::AuthUnwrittenPolicy::ZeroUnwrittenFields,startup.content->gameId,*startup.challenge};
                    const auto plan=bf::net::planAuthenticationInputs(request);
                    if(plan.supported())for(const auto& response:plan.responses){
                        switch(response.credential){
                        case bf::net::AuthCredentialKind::Battlefield1942:report.plannedCredentialKinds|=1;break;
                        case bf::net::AuthCredentialKind::RoadToRome:report.plannedCredentialKinds|=2;break;
                        case bf::net::AuthCredentialKind::SecretWeapons:report.plannedCredentialKinds|=4;break;
                        }
                    }
                    authenticationStarted=true;
                    authenticationBegan=std::chrono::steady_clock::now();
                    report.stage=Stage::PreparingAuthentication;
                    authentication=std::async(std::launch::async,[request,credentials,cancel,dataDirectory]{
                        bf::net::LocalAuthOptions inputs;inputs.credentials=credentials.get();inputs.dataDirectory=dataDirectory;
                        inputs.resolveArchive=[dataDirectory](const std::string& path){return bf::gameModFile(dataDirectory,path);};
                        inputs.cancelled=[cancel]{return cancel->load();};
                        return bf::net::prepareLocalAuthentication(request,inputs);
                    });
                    dispatch_async(dispatch_get_main_queue(), ^{if(generation==frontServerGeneration)[self setFrontServerStatus:"Checking installed game files for authentication… (Escape cancels)"];});
                }
                if(authentication.valid()&&authentication.wait_for(std::chrono::milliseconds(0))==std::future_status::ready){
                    auto prepared=authentication.get();
                    report.authenticationPreparationMilliseconds=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-authenticationBegan).count();
                    if(prepared.assembly.status!=bf::net::AuthInputAssembly::Status::Ready){
                        missingCredentials=prepared.assembly.issue==bf::net::AuthInputIssue::MissingBaseKey||prepared.assembly.issue==bf::net::AuthInputIssue::MissingExpansionKey;
                        throw std::runtime_error(prepared.assembly.diagnostic);
                    }
                    session->submitAuthentication(prepared.assembly.responses);
                    authenticationSubmitted=true;
                    report.authenticationQueued=true;report.stage=Stage::AwaitingMap;
                    report.authenticationQueuedMilliseconds=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-began).count();
                    dispatch_async(dispatch_get_main_queue(), ^{if(generation==frontServerGeneration)[self setFrontServerStatus:"Sending login reply. Waiting for the server's map… (Escape cancels)"];});
                }
                if(!levelStarted&&startup.level){
                    if(!startup.content)throw std::runtime_error("Server announced a map before its content identity");
                    if(!authenticationSubmitted)
                        throw std::runtime_error("Server announced a map before authentication was sent");
                    auto selected=std::make_shared<const bf::net::NetworkJoinContent>(bf::net::resolveNetworkJoinContent(catalog,*startup.content,*startup.level,startup.rules,startup.gameStatusAtLevel));
                    loadedModId=selected->activation.mod().id;
                    levelStarted=true;loaded=std::make_shared<FrontRemoteLoadResult>();loaded->menuRoute=menuRoute;const auto loadResult=loaded;
                    std::filesystem::path logDir;
                    if(qaMovement){
                        if(const char* testDir=std::getenv("OPENBF42_TEST_MOVEMENT_DIR"))logDir=testDir;
                    }else{
                        if(NSURL* dir=onlineMovementDirectory())logDir=dir.fileSystemRepresentation;
                    }
                    movement=bf::OnlineMovementLog::open(logDir,report.clientBuild,loadedModId,selected->levelName);
                    loaded->movementLog=movement;session->setMovementLog(movement);
                    if(startup.challenge)loaded->challenge=startup.challenge->challenge;
                    report.stage=Stage::LoadingMap;
                    dispatch_async(dispatch_get_main_queue(), ^{[self loadFrontRemoteContent:*selected generation:generation result:loadResult];});
                }
                if(loaded&&loaded->done.load(std::memory_order_acquire)&&!levelAcknowledged){
                    if(!loaded->error.empty())throw std::runtime_error(loaded->error);
                    report.stage=Stage::MapLoaded;
                    report.restartedMenu=loaded->menuRoute==bf::net::InternetJoinMenu::Restart;
                    report.browserProblem=loaded->browserProblem;
                    if(loaded->contentChecksum){session->submitLevelLoaded(*loaded->contentChecksum);levelAcknowledged=true;}
                    else{
                        report.contentIncomplete=true;
                        report.contentProblem=bf::net::ConnectionAttemptDiagnostic::classifyContentProblem(loaded->contentBoundary);
                        message="Authentication passed and the server's map loaded. The original content-integrity check is not complete, so deployment is unavailable.";
                        if(!loaded->contentBoundary.empty())message+=" "+loaded->contentBoundary;
                        session->disconnect();break;
                    }
                }
            }
            if(allowReconnect&&session->shouldWaitForMapChange(bool(nextRound),allowUnreservedRestart)&&!cancel->load()){
                bridge->close(generation);
                dispatch_async(dispatch_get_main_queue(), ^{
                    if(generation==frontServerGeneration)[self setFrontServerStatus:"Waiting for the server to load its next map…"];
                });
                if(movement)movement->finish();
                bf::net::waitForRestartedGameServer(target,cancel.get());
                restartReady=catalog.activate(nextRound?nextRound->nextMod:loadedModId);
            }else if(session->result().rejectionCode==0x14)missingCredentials=true;
            if(message.empty())message=session->result().message;
        }catch(const std::system_error& error){
            if(session)report.observe(session->result());
            report.failed=true;report.systemError=error.code().value();
            message=std::string(report.failureContext())+" "+error.what();
        }catch(const std::exception& error){
            if(session)report.observe(session->result());
            if(const auto* read=dynamic_cast<const bf::net::NetworkReadError*>(&error))report.readFault=read->fault;
            else report.readFault=bridge->readFault(generation);
            const std::string reason=error.what();
            report.cancelled=reason=="Network: cancelled"||reason=="Remote map loading cancelled"||
                reason=="Connection cancelled"||reason=="Authentication preparation cancelled";
            report.failed=!report.cancelled;
            message=report.cancelled?"Connection cancelled.":std::string(report.failureContext())+" "+reason;
        }
        if(session)report.observe(session->result());
        if(movement)movement->finish();
        bridge->close(generation,message);
        if(report.rejectionCode&&!restartReady)report.failed=true;
        report.elapsedMilliseconds=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-began).count();
        dispatch_async(dispatch_get_main_queue(), ^{
            [self recordFrontConnection:report];
            if(generation!=frontServerGeneration)return;
            if(restartReady){
                [self beginFrontServerConnection:target reconnectWith:(nextRound?nextRound->reconnectToken:std::string{})
                    restartMod:&*restartReady allowUnreservedRestart:bool(nextRound)];
                return;
            }
            frontServerConnecting=false;frontServerCancel.reset();
            if(missingCredentials)frontServerCredentials.reset();
            if(frontRemoteContent&&frontPage==bf::RetailFrontPage::Loading){
                self.window.subtitle=[NSString stringWithUTF8String:message.c_str()];
                if(!frontAuditMuted){
                    auto notice=[NSAlert new];notice.messageText=@"Multiplayer connection";notice.informativeText=self.window.subtitle;
                    [notice beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse){
                        if(generation==frontServerGeneration&&frontPage==bf::RetailFrontPage::Loading&&!frontServerConnecting)
                            [self leaveFrontPage];
                    }];
                }
            }else if([self ownsFrontRemoteSession]){
                [self returnToFrontAfterRound];[self goFront:bf::RetailFrontPage::Internet];
                [self showFrontServerNotice:message];
            }else{
                if(frontPage==bf::RetailFrontPage::Loading)[self goFront:bf::RetailFrontPage::Internet];
                [self showFrontServerNotice:message];
            }
            if(frontMenu&&frontPage==bf::RetailFrontPage::Internet)[self refreshFront];
        });
    });
}
- (void)frontServerAction:(const std::string&)action {
    if(action=="ServerInfo/ShowServerInfo"||action=="ServerInfo/HideServerInfo"){
        const auto transition=frontLayout.transitionWrites.find(action);
        if(transition==frontLayout.transitionWrites.end()){[self showFrontServerNotice:"This menu has no server-information transition."];return;}
        for(const auto& [key,value]:transition->second)frontNumbers[key]=value;
        // The move is already finished here. A flag left set hides the player
        // and rule lists the next time the panel opens.
        frontNumbers["ServerInfo/TransitionShowServerInfo"]=frontNumbers["ServerInfo/TransitionHideServerInfo"]=0;
        [self refreshFront];
        if(action=="ServerInfo/ShowServerInfo"){
            const auto selected=std::find(frontServerRows.begin(),frontServerRows.end(),frontServerSelection);
            if(selected!=frontServerRows.end())for(const auto& widget:frontLayout.widgets)
                if(widget.binding=="Join/Internet/InternetServerList"&&widget.visibleRows){
                    const size_t row=size_t(selected-frontServerRows.begin());
                    if(row>=frontServerFirst+widget.visibleRows){frontServerFirst=row-widget.visibleRows+1;[self refreshFront];}
                    break;
                }
        }
    }else if(action=="ServerInfo/ScrollUpPlayerInfoList"||action=="ServerInfo/ScrollDownPlayerInfoList")
        [self scrollFrontList:"ServerInfo/PlayerInfoList" rows:action=="ServerInfo/ScrollUpPlayerInfoList"?-1:1];
    else if(action=="ServerInfo/ScrollUpRulesList"||action=="ServerInfo/ScrollDownRulesList")
        [self scrollFrontList:"ServerInfo/RulesList" rows:action=="ServerInfo/ScrollUpRulesList"?-1:1];
    else if(action=="Filter/ApplyFilter"){[self finishFrontEdit];[self applyFrontServerFilters];}
    else if(action=="Filter/ClearFilter"){
        [self finishFrontEdit];frontServerFilters={};
        for(const auto* key:{"Filter/NonPasswordFilter","Filter/DedicatedOnlyFilter","Filter/NonEmptyOnlyFilter","Filter/FavoritesOnlyFilter","Filter/PureOnlyFilter","Filter/OfficialOnlyFilter","Filter/PunkbusterOnlyFilter"})frontNumbers[key]=0;
        [self applyFrontServerFilters];
    }else if(action.rfind("Headings/",0)==0){
        using Field=bf::net::ServerBrowserSortField;
        const std::array<std::pair<const char*,Field>,5> fields{{{"Server",Field::Server},{"Players",Field::Players},{"Ping",Field::Ping},{"Game",Field::Game},{"Map",Field::Map}}};
        for(const auto& [name,field]:fields)if(action.find(name)!=std::string::npos){
            frontServerSort.field=field;
            frontServerSort.ascending=action.rfind("Headings/Flags/",0)==0?frontNumbers[action]==0:action.size()>=3&&action.substr(action.size()-3)=="Asc";
            frontServerFirst=0;break;
        }
        [self refreshFront];
    }else if(action=="Join/Internet/RefreshInternetServers"||action=="Join/Internet/UpdateInternetServers"){
        if(frontServerUpdating){[self cancelFrontDiscovery];[self setFrontServerStatus:"Server search stopped."];[self refreshFront];}
        else [self refreshFrontServers];
    }else if(action=="Join/Internet/PostHideInternetServers"){
        [self cancelFrontDiscovery];[self setFrontServerStatus:"Server search stopped."];[self refreshFront];
    }else if(action=="Join/Internet/ScrollUpInternetServerList")[self scrollFrontList:"Join/Internet/InternetServerList" rows:-1];
    else if(action=="Join/Internet/ScrollDownInternetServerList")[self scrollFrontList:"Join/Internet/InternetServerList" rows:1];
    else if(action=="Join/AddServer/ShowAddServer"){
        [self finishFrontEdit];[self refreshFront];
    }else if(action=="Join/AddServer/AddServer"||action=="Join/AddServer/JoinAddServer"){
        [self finishFrontEdit];
        if(frontServerHost.empty()||frontServerPort==0||frontServerPort>65535){
            frontNumbers["Join/AddServer/ShowAddServer"]=0;frontServerRetryAddress=true;
            [self showFrontServerNotice:"Enter a server hostname or IP and a gameplay port from 1 to 65535."];return;
        }
        const bf::net::Endpoint endpoint{frontServerHost,uint16_t(frontServerPort)};
        auto found=std::find_if(frontServers.begin(),frontServers.end(),[&](const auto& row){return row.gameEndpoint==endpoint;});
        if(found==frontServers.end()){bf::net::ServerInfo row;row.gameEndpoint=endpoint;frontServers.push_back(std::move(row));frontServerSelection=frontServers.size()-1;}
        else frontServerSelection=size_t(found-frontServers.begin());
        frontNumbers["Join/AddServer/ShowAddServer"]=0;
        if(action=="Join/AddServer/JoinAddServer")[self beginFrontServerConnection:endpoint];
        else {[self setFrontServerStatus:"Address added. Select Join to test its connection."];[self refreshFront];}
    }else if(action=="Join/Internet/JoinInternetGame"&&frontServerSelection<frontServers.size()){
        const auto endpoint=frontServers[frontServerSelection].gameEndpoint;[self beginFrontServerConnection:endpoint];
    }else if((action=="Join/Internet/AddFavorite"||action=="Join/Internet/RemFavorite")&&frontServerSelection<frontServers.size()){
        const auto endpoint=frontServers[frontServerSelection].gameEndpoint;
        auto found=std::find(frontServerFavorites.begin(),frontServerFavorites.end(),endpoint);
        if(action=="Join/Internet/AddFavorite"&&found==frontServerFavorites.end())frontServerFavorites.push_back(endpoint);
        else if(action=="Join/Internet/RemFavorite"&&found!=frontServerFavorites.end())frontServerFavorites.erase(found);
        [self saveFrontServerFavorites];[self refreshFront];
    }
}
#if !TARGET_OS_IPHONE
- (void)auditFrontNetwork:(NSString*)output {
    using Page=bf::RetailFrontPage;
    frontAuditMuted=YES;[self showStartupMenu];[self musicPlayer].setVolume(0);
    const char* fixturePort=std::getenv("OPENBF42_AUDIT_MASTER_PORT");
    bf::demand(fixturePort&&*fixturePort,"Network menu audit requires a loopback fixture; public discovery is not a regression test");
    const unsigned port=unsigned(std::stoul(fixturePort));bf::demand(port>0&&port<=65535,"Invalid local fixture port");
    [clientPreferences setObject:[NSString stringWithFormat:@"127.0.0.1:%u",port] forKey:@"OpenBF42MasterServer"];
    [clientPreferences setInteger:port forKey:@"OpenBF42AuditMasterPort"];
#include "../tools/viewer_master_directory206.inc"
    auto* initialRenderer=self.renderer;
    auto filterPictures=frontListPictures;
    const auto beforeFilter=filterPictures.requests.size();
    [self goFront:Page::Internet];
    filterPictures.rememberInstalledGames(*frontMods);
    bf::demand(filterPictures.requests.size()>beforeFilter&&frontListPictures.requests==filterPictures.requests&&frontServers.empty(),
        "Internet entry did not request its closed filter's installed mod icons before discovery");
    auto click=[&](const std::string& action){
        auto found=frontLayout.buttons.end();
        for(auto i=frontLayout.buttons.begin();i!=frontLayout.buttons.end();++i)
            if(i->action==action&&i->rectangle[3]>0&&(found==frontLayout.buttons.end()||i->rectangle[2]>found->rectangle[2]))found=i;
        if(found==frontLayout.buttons.end()){
            std::clog<<"Audit missing action: "<<action<<" selection="<<frontServerSelection<<" rows="<<frontServers.size()<<" favorites="<<frontServerFavorites.size()<<'\n';
            std::clog<<"Audit modal="<<frontNumbers["InfoErrorMessage/ShowInfoText"]<<" connecting="<<frontServerConnecting<<" notice="<<frontServerNotice<<'\n';
            for(const auto& button:frontLayout.buttons)std::clog<<"Audit available: "<<button.action<<'\n';
            throw std::runtime_error("Missing network menu action "+action);
        }
        const auto box=found->rectangle;[self clickFront:bf::V2{box[0]+box[2]*.5f,box[1]+box[3]*.5f}];
    };
    auto key=[&](unsigned short code,NSString* text,NSEventModifierFlags modifiers=0){
        [self frontKey:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:modifiers timestamp:0
            windowNumber:self.window.windowNumber context:nil characters:text charactersIgnoringModifiers:text isARepeat:NO keyCode:code]];
    };
    auto edit=[&](const std::string& binding,NSString* text){
        auto found=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[&](const auto& widget){return widget.binding==binding;});
        bf::demand(found!=frontLayout.widgets.end(),("Missing network editor "+binding).c_str());
        const auto box=found->rectangle;[self clickFront:bf::V2{box[0]+3,box[1]+3}];key(0,@"a",NSEventModifierFlagCommand);key(0,text);
    };
    auto capture=[&](NSString* label,unsigned width=960,unsigned height=640){
        // Let the authored menu fades advance before freezing an audit image.
        // An immediate snapshot can capture a mostly transparent modal frame.
        for(unsigned frame=0;frame<12;++frame){
            [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.016]];
            [self draw];
        }
        [self.renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingFormat:@"-%@.png",label] width:width height:height];
    };
    bf::demand(std::any_of(frontLayout.widgets.begin(),frontLayout.widgets.end(),[](const auto& widget){return widget.binding=="Join/Internet/InternetServerList"&&widget.visibleRows>0;}),"Internet list not visible");
    click("Join/AddServer/ShowAddServer");edit("Join/AddServer/IP1",@"127.0.0.1");edit("Join/AddServer/Port",@"14568");
    [self finishFrontEdit];bf::demand(frontServerHost=="127.0.0.1"&&frontServerPort==14568,"Original direct-address editors did not commit");
    capture(@"addserver");click("Join/AddServer/ShowAddServer");bf::demand(!frontNumbers["Join/AddServer/ShowAddServer"],"Direct-address Cancel did not close popup");
    click("Join/AddServer/ShowAddServer");edit("Join/AddServer/Port",@"70000");click("Join/AddServer/AddServer");
    bf::demand(frontNumbers["InfoErrorMessage/ShowInfoText"]&&!frontNumbers["Join/AddServer/ShowAddServer"],"Invalid address did not open a visible modal notice");
    const auto invalidNotice=frontServerNotice;
    [self setFrontServerStatus:std::string("caf\xe9")];
    bf::demand(frontServerStatus=="caf\xc3\xa9"&&frontServerNotice==invalidNotice,"Legacy status decoding or notice isolation failed");
    click("InfoErrorMessage/ShowInfoText");
    bf::demand(frontNumbers["Join/AddServer/ShowAddServer"]&&frontServerPort==70000&&frontServerHost=="127.0.0.1","Invalid address notice lost entered values on retry");
    edit("Join/AddServer/Port",@"14568");click("Join/AddServer/ShowAddServer");
    [self showFrontServerNotice:"Connected to 1234567890123456789012345678901 (mod: 123456789012345). Authentication is not implemented yet. Disconnected."];
    bf::demand(std::any_of(frontLayout.draws.begin(),frontLayout.draws.end(),[](const auto& draw){return draw.text.find("Connected to ")==0&&draw.rgba[3]>0;}),"Original network notice is not in the drawable frame");
    capture(@"notice-wide",1920,1080);click("InfoErrorMessage/ShowInfoText");
    bf::demand(!frontNumbers["InfoErrorMessage/ShowInfoText"],"Network notice did not dismiss");
    [self refreshFrontServers];
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(35);unsigned frames=0;
    while(frontServerUpdating&&std::chrono::steady_clock::now()<deadline){
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
        [self draw];++frames;
    }
    if(frontServerUpdating){[self cancelFrontDiscovery];throw std::runtime_error("Live browser exceeded its bounded search deadline");}
    size_t responding=0;for(const auto& row:frontServers)responding+=!row.fields.empty();
    bf::demand(responding>=5,("Local fixture discovery returned too few responses: "+frontServerStatus).c_str());
    bf::demand(frames>2&&self.renderer==initialRenderer&&!self.renderer->jeepWorld,"Browser blocked rendering or constructed a local match");
    capture(@"internet");
    for(const auto* name:{"Menu/serverinfo/menu_icon_password_16x16.tga","Menu/serverinfo/menu_icon_dedicated_16x16.tga"}){
        const auto key="front:"+bf::canonical(frontMod->mod().id)+":"+name;
        bf::demand(initialRenderer->menuTextures.count(key)&&
            std::any_of(frontLayout.draws.begin(),frontLayout.draws.end(),[&](const auto& draw){
                return draw.texture==key&&draw.rectangle[2]==16&&draw.rectangle[3]==16&&draw.rgba[3]>0;
            })&&std::find(frontListPictures.requests.begin(),frontListPictures.requests.end(),name)!=frontListPictures.requests.end(),
            "Original server status icon missing from the row, renderer or pre-join resource history");
    }
    if(const char* mod=std::getenv("OPENBF42_AUDIT_BROWSER_MOD_ICON")){
        const auto authored=frontMods->serverInfoPicture(*frontResources,mod);
        bf::demand(authored.rfind("../../Mods/",0)==0,"Browser fixture needs an installed mod with its authored badge");
        const auto key="front:"+bf::canonical(frontMod->mod().id)+":"+authored;
        bf::demand(initialRenderer->menuTextures.count(key)&&std::any_of(frontLayout.draws.begin(),frontLayout.draws.end(),[&](const auto& draw){
            return draw.texture==key&&draw.rectangle[2]==16&&draw.rectangle[3]==16&&draw.rgba[3]>0;
        }),"Installed mod's authored badge did not reach the Internet server row");
        std::cout<<"Internet server row rendered original 16x16 mod badge "<<authored<<std::endl;
    }
    auto select=[&](const std::string& name){
        const auto found=std::find_if(frontServerRows.begin(),frontServerRows.end(),[&](size_t i){auto n=frontServers[i].fields.find("hostname");return n!=frontServers[i].fields.end()&&n->second==name;});
        bf::demand(found!=frontServerRows.end(),"Fixture server not in visible list");
        const auto widget=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[](const auto& w){return w.binding=="Join/Internet/InternetServerList";});
        bf::demand(widget!=frontLayout.widgets.end(),"Missing fixture server list");
        const size_t index=size_t(found-frontServerRows.begin());
        const size_t wanted=*found;
        [self clickFront:bf::V2{widget->rectangle[0]+80,widget->firstRowY+widget->rowHeight*(float(index-frontServerFirst)+.5f)}];
        bf::demand(frontServerSelection==wanted,"Sorted/filtered selection chose the wrong endpoint");
    };
    select("Local base fixture");click("ServerInfo/ShowServerInfo");
    auto players=std::find_if(frontLayout.widgets.begin(),frontLayout.widgets.end(),[](const auto& w){return w.binding=="ServerInfo/PlayerInfoList";});
    bf::demand(players!=frontLayout.widgets.end()&&players->totalRows==16&&players->visibleRows<16,"Original player list did not receive all fixture players");
    capture(@"details-wide",1920,1080);capture(@"details");
    click("ServerInfo/ScrollDownPlayerInfoList");bf::demand(frontServerPlayerFirst==1,"Player list did not scroll");
    click("ServerInfo/ScrollDownRulesList");bf::demand(frontServerRuleFirst==1,"Rules list did not scroll");
    click("ServerInfo/HideServerInfo");bf::demand(!frontNumbers["Join/ShowServerInfo"],"Server details did not collapse");
    click("Join/Internet/AddFavorite");bf::demand([self frontServerIsFavorite:frontServers[frontServerSelection].gameEndpoint],"Favorite was not saved");
    const auto favorite=std::find_if(frontLayout.buttons.begin(),frontLayout.buttons.end(),[](const auto& button){return button.action=="Filter/ApplyFilter"&&button.numericWrites.count("Filter/FavoritesOnlyFilter");});
    bf::demand(favorite!=frontLayout.buttons.end(),"Missing original favorites checkbox");
    const auto favoriteBox=favorite->rectangle;[self clickFront:bf::V2{favoriteBox[0]+5,favoriteBox[1]+5}];
    bf::demand(frontServerAppliedFilters.favoritesOnly&&frontServerRows.size()==1,"Original favorites checkbox did not filter");
    click("Filter/ClearFilter");click("Join/Internet/RemFavorite");
    edit("Filter/ServerFilter",@"Local mod");click("Filter/ApplyFilter");
    bf::demand(frontServerRows.size()==1,"Server text filter did not apply");capture(@"filtered");
    click("Filter/ClearFilter");bf::demand(frontServerRows.size()==responding,"Clear filter did not restore list");
    edit("Filter/PlayersFilter",@"invalid");click("Filter/ApplyFilter");
    bf::demand(frontNumbers["InfoErrorMessage/ShowInfoText"]!=0&&frontServerRows.size()==responding,"Invalid numeric filter replaced active list");
    click("InfoErrorMessage/ShowInfoText");click("Filter/ClearFilter");
    click("Headings/SortServerDesc");bf::demand(!frontServerSort.ascending&&frontServerSort.field==bf::net::ServerBrowserSortField::Server,"Original heading did not sort descending");
    select("Local base fixture");
    auto waitConnection=[&]{const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(4);while(frontServerConnecting&&std::chrono::steady_clock::now()<end){
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.01]];[self draw];++frames;
    }bf::demand(!frontServerConnecting,"Local connection did not finish");};
    click("Join/Internet/JoinInternetGame");waitConnection();
    bf::demand(frontServerNotice.find("Authentication is not ready")!=std::string::npos,("Actual fixture startup was not reported: "+frontServerNotice).c_str());capture(@"connection");click("InfoErrorMessage/ShowInfoText");
    select("Local rejection fixture");click("Join/Internet/JoinInternetGame");waitConnection();
    bf::demand(frontServerNotice.find("full")!=std::string::npos,"Original server refusal was hidden");click("InfoErrorMessage/ShowInfoText");
    select("Local silent fixture");click("Join/Internet/JoinInternetGame");[self leaveFrontPage];
    bf::demand(!frontServerConnecting&&frontServerStatus.find("cancelled")!=std::string::npos,"Pending connection did not cancel");
    bf::demand(self.renderer==initialRenderer&&!self.renderer->jeepWorld,"Browser created a counterfeit local match");
    [self refreshFrontServers];const uint64_t cancelledGeneration=frontDiscoveryGeneration;
    auto token=frontDiscoveryCancel;[self cancelFrontDiscovery];
    bf::demand(token->load()&&!frontServerUpdating,"Browser cancellation did not signal worker");
    const auto retained=frontServers.size();bf::net::ServerInfo late;late.gameEndpoint={"192.0.2.1",14567};
    [self acceptFrontServer:late generation:cancelledGeneration];
    bf::demand(frontServers.size()==retained,"Cancelled browser mutated a newer generation");
    [self goFront:Page::Local];bf::demand(std::any_of(frontLayout.widgets.begin(),frontLayout.widgets.end(),[](const auto& widget){return widget.binding=="Join/Lan/LanServerList";}),"Internet browser broke Local menu");
    std::cout<<"PASS original Internet/Add Server menus, direct-address editing/cancel, wide information notice, "<<responding
        <<" local fixture responses, "<<frames<<" continuing render frames, original details/scroll/filter/sort, persistent startup, refusal, cancellation and stale callbacks; no public requests or local match created\n";
}
#endif
