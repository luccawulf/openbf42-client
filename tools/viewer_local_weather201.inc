// SPDX-License-Identifier: GPL-3.0-or-later
if(const char* expected=std::getenv("OPENBF42_AUDIT_PRECIPITATION201")){
    if(std::string(expected)=="dry"){
        bf::demand(!active->precipitation,"Dry map activated precipitation");
        std::cout<<"PASS dry map "<<map<<std::endl;
        return;
    }
    bf::demand(active->precipitation&&active->precipitationTexture,"Weather description or texture is absent");
    auto base=output.stringByDeletingPathExtension;
    auto picture=[&](NSString* suffix){
        [active snapshot:[base stringByAppendingString:suffix] width:960 height:640 worldOnly:YES];
    };
    for(unsigned i=0;i<4;++i){
        active->surfaceState.x+=1.f/30;
        picture(@"-precipitation.png");
    }
    bf::demand(active->precipitationVertices>0,"No weather geometry reached the scene");
    active->hidePrecipitationForAudit=true;
    picture(@"-without-precipitation.png");
    active->hidePrecipitationForAudit=false;
    std::cout<<"PASS "<<map<<" drew "<<active->precipitationVertices<<" precipitation vertices"<<std::endl;
    return;
}
