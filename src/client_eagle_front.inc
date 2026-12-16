// SPDX-License-Identifier: GPL-3.0-or-later
// Menupics.dat supplies the complete 640x480 page, including its lettering.
- (BOOL)prepareEagleFront {
    using Page=bf::RetailFrontPage;
    const auto page=frontPage;
    if(!frontEagle||frontRemoteContent||frontNumbers["Exit/ShowExit"]||
       (page!=Page::Home&&page!=Page::Multiplayer&&page!=Page::CreateGame&&
        page!=Page::SinglePlayer&&page!=Page::Loading))return NO;
    frontLayout={};
    const auto rect=[](float x,float y,float w,float h){return std::array<float,4>{1.25f*x,1.25f*y,1.25f*w,1.25f*h};};
    const auto image=[&](const std::string& asset,float x,float y,float w,float h,std::array<float,4> uv=std::array<float,4>{0,0,1,1}){
        bf::SpawnMenuDraw draw;draw.texture="menu/ce/"+asset+".dds";draw.rectangle=rect(x,y,w,h);draw.uv=uv;
        frontLayout.draws.push_back(std::move(draw));
    };
    const auto button=[&](const std::string& action,float x,float y,float w,float h){
        bf::SpawnMenuButton b;b.action=action;b.rectangle=rect(x,y,w,h);frontLayout.buttons.push_back(std::move(b));
    };
    const auto text=[&](const std::string& label,float x,float y,float advance,size_t columns=100){
        size_t count=0;
        for(const auto code:bf::menuUTF32(label)){
            if(count++==columns)break;
            const unsigned cell=code<=255?unsigned(code):'?';
            const float u=(cell%16)/16.f,v=(cell/16)/16.f;
            image("chat-font",x,y,advance*2,advance*2,{u,v,u+1.f/16,v+1.f/16});x+=advance;
        }
    };
    if(page==Page::Home){
        image("front/m_main",0,0,640,480);
        button("MainNavigationSingleplayer",90,96,140,45);
        button("MainNavigationMultiplayer",90,141,152,40);
        button("MainNavigationOptions",90,181,140,40);
        button("Exit/ShowExit",90,259,100,39);
        text("Custom Game",478,444,7);button("MainNavigationCustomGame",466,436,130,32);
    }else if(page==Page::Multiplayer){
        image("front/mp_main",0,0,640,480);
        button("CreateGameNavigation",233,140,172,53);
        button("Eagle/Home",0,426,100,38);
    }else if(page==Page::SinglePlayer){
        image("front/sp_main",0,0,640,480);
        // Imported campaign levels can be explored with team deployment.
        button("Eagle/Explore",230,130,190,65);
        button("Eagle/Home",0,426,100,38);
    }else if(page==Page::Loading){
        image("front/loading",0,0,640,480);
        if(!frontError.empty())text(frontError,18,445,6,95);
    }else{
        image("front/hg_main",0,0,640,480);
        const bool ctf=frontCreate->numbers.at("Host/Create/GameType")==1;
        // The checked state is the centre frame of the original three-frame button.
        const auto dim=[&](float x,float y,float w,float h){
            bf::SpawnMenuDraw shade;shade.rectangle=rect(x,y,w,h);shade.rgba={.08f,.065f,.045f,.64f};frontLayout.draws.push_back(shade);
        };
        dim(176,338,151,31);dim(176,404,151,32);
        if(ctf){image("front/hg_ctf",178,369,153,31,{0,1.f/3,1,2.f/3});button("Eagle/CTF",171,369,168,34);}
        else{dim(176,369,151,31);text("Explore",244,451,7);}
        // Use the three existing boxes painted into HG_MAIN.
        for(int i=0;i<3;++i){
            const float x=i==0?440.f:i==1?491.f:545.f;
            button(i==0?"Eagle/Red":i==1?"Eagle/Blue":"Eagle/Auto",x-30,133,48,30);
            if(frontEagleTeam==(i+1)%3)
                image("front/hg_ctf",x,136,17,22,{135.f/153,1.f/3+4.f/93,152.f/153,2.f/3-5.f/93});
        }
        text(frontEdit,478,97,5.3f,14);
        text(frontCreate->strings.at("Host/Create/ServerName"),250,190,5.4f,18);
        text(std::to_string(int(frontCreate->numbers.at("Host/Create/MaxPlayers"))),295,229,5.6f,4);
        const auto& current=frontLevels;
        bf::RetailFrontWidget list{};list.enabled=true;list.kind=bf::RetailFrontWidget::Kind::List;
        list.binding="Host/Create/LevelsList";list.rectangle=rect(471,189,90,224);list.firstRowY=189*1.25f;
        list.rowHeight=14*1.25f;list.visibleRows=16;list.firstRow=frontFirstRow;list.totalRows=frontAvailable.size();
        frontLayout.widgets.push_back(list);
        for(size_t i=frontFirstRow;i<std::min(frontAvailable.size(),frontFirstRow+16);++i){
            const auto index=frontAvailable[i];auto label=current[index].name;
            if(label.rfind("CE ",0)==0)label.erase(0,3);
            const auto y=189+14*float(i-frontFirstRow);
            if(index==frontSelection){bf::SpawnMenuDraw highlight;highlight.rectangle=rect(474,y,85,13);highlight.rgba={.44f,.35f,.12f,.9f};frontLayout.draws.push_back(highlight);}
            text(label,474,y,5.3f,16);
        }
        button("Host/Create/ScrollUpLevelsList",568,185,30,26);button("Host/Create/ScrollDownLevelsList",568,388,30,30);
        button("Eagle/Multiplayer",0,426,100,38);
        if(!frontLevels.empty())button("Eagle/Start",501,423,136,42);
        if(!frontError.empty())text(frontError,16,455,6,97);
    }
    return YES;
}
