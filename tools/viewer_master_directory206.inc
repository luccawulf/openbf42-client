// SPDX-License-Identifier: GPL-3.0-or-later
if(const char* secondary=std::getenv("OPENBF42_AUDIT_SECOND_MASTER_PORT")){
    const auto second=bf::net::parseMasterAddress("127.0.0.1:"+std::string(secondary));
    [clientPreferences setInteger:second.port forKey:@"OpenBF42AuditSecondMasterPort"];
    auto menu=[self gameMenu];
    const auto index=[menu indexOfItemWithTarget:self andAction:@selector(editMasterServer:)];
    bf::demand(index>=0&&[menu indexOfItemWithTarget:self andAction:@selector(joinWakeRound:)]<0&&
        [menu indexOfItemWithTarget:self andAction:@selector(playObjective:)]<0,"Game menu exposes legacy bot tests or lacks the address editor");
    auto tick=[]{[NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.02]];};
    auto change=[&](NSString* address,NSModalResponse response){
        [menu performActionForItemAtIndex:index];auto sheet=self.window.attachedSheet;
        bf::demand(sheet!=nil,"Game menu did not open the master address editor");
        NSTextField* field=(NSTextField*)sheet.initialFirstResponder;
        bf::demand([field isKindOfClass:NSTextField.class],"Master address field unavailable");
        field.stringValue=address;
        [NSNotificationCenter.defaultCenter postNotificationName:NSControlTextDidChangeNotification object:field];
        [self.window endSheet:sheet returnCode:response];
        for(unsigned i=0;i<20;++i)tick();
    };
    NSString* address=[NSString stringWithFormat:@"127.0.0.1:%u",port];
    change(@"ignored.invalid",NSAlertSecondButtonReturn);
    bf::demand([self primaryMasterServer].port==port,"Cancel changed the saved master");
    change(@"",NSAlertThirdButtonReturn);
    bf::demand([self primaryMasterServer].host==bf::net::defaultMasterHost,"Use Default did not restore the community master");
    change(address,NSAlertFirstButtonReturn);
    bf::demand([self primaryMasterServer]==bf::net::Endpoint{"127.0.0.1",uint16_t(port)},"Custom address was not saved");
    [self goFront:Page::Internet];[self refreshFrontServers];
    auto finish=[&]{
        const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while(frontServerUpdating&&std::chrono::steady_clock::now()<end)tick();
        bf::demand(!frontServerUpdating,"Local browser refresh did not finish");
        [self refreshFront];
    };
    finish();
    std::set<std::string> names;
    for(const auto& row:frontServers)names.insert(row.fields.at("hostname"));
    bf::demand(frontServerRows.size()==3&&names==std::set<std::string>{"Local base fixture","Local mod fixture","Local password fixture"},
        "Server browser did not show exactly three distinct servers from overlapping directories");
    [self.renderer snapshot:output width:960 height:640];
    const char* closed=std::getenv("OPENBF42_AUDIT_CLOSED_MASTER_PORT");
    bf::demand(closed,"Expected unavailable loopback master");
    change([NSString stringWithFormat:@"127.0.0.1:%s",closed],NSAlertFirstButtonReturn);
    finish();
    bf::demand(frontServerRows.size()==2&&frontServerStatus.find("unavailable")!=std::string::npos,
        "An unavailable primary directory hid OpenSpy entries");
    std::cout<<"PASS Game menu, custom host and port, cancel, restore default; merged two directories with one overlap; retained OpenSpy on primary outage\n";
    return;
}
