// SPDX-License-Identifier: GPL-3.0-or-later
// CE's HUD is authored on a 640x480 display. Give the paper map and all
// sprites the same uniform projection so digit and map geometry stay square.
const auto texture=[&](const char* name){return menuTextures.at(eagleHud->prefix+name+".dds");};
const std::array<float,4> white={1,1,1,1};
const auto blit=[&](id<MTLTexture> tex,float x,float y,float w,float h,std::array<float,4> uv,float alpha=1.f){
    paint({x*1.25f,y*1.25f,w*1.25f,h*1.25f},{1,1,1,alpha},uv,tex);
};
const auto pose=jeepWorld->controlledObjectWorld(*physicsPreview);
if(eagleMapHeld&&!spawnMenu.visible){
    for(int i=0;i<4;++i){
        const auto name="map"+std::to_string(i);
        blit(texture(name.c_str()),64+(i%2)*256,(i/2)*256,256,256,{.01f,.01f,1,1});
    }
    const auto marker=[&](bf::V3 position,float angle,float u,float v){
        const auto p=eagleHud->mapPoint(position);
        const float c=std::cos(angle),s=std::sin(angle);
        const auto corner=[&](float x,float y)->bf::V2{
            return {(p.x+c*x-s*y)*1.25f,(p.y+s*x+c*y)*1.25f};
        };
        quadPaint({corner(-7.5f,-7.5f),corner(8.5f,-7.5f),corner(8.5f,8.5f),corner(-7.5f,8.5f)},white,
            {bf::V2{u,v},bf::V2{u+.25f,v},bf::V2{u+.25f,v+.25f},bf::V2{u,v+.25f}},texture("mapmark"));
    };
    const auto& local=jeepWorld->playerState();
    const auto teammate=[&](const bf::SoldierPlayerOwner& owner){
        const auto& player=owner.player;
        if(player.id==local.id||!player.alive||player.team<0||((player.team^local.team)&1))return;
        auto* object=owner.controlledObject();
        if(!object)object=jeepWorld->playerControlledObject(player.id);
        // 446c70 includes the attached object's world transform. Marker 17
        // has fixed orientation in 4468a0, even on a moving vehicle.
        if(object)marker(object->worldPosition(),3.141592f,.5f,.5f);
    };
    marker(pose.columns[3].xyz,std::atan2(pose.columns[2].x,pose.columns[2].z),0,0);
    if(jeepWorld->hostedDamagePlayers.empty()){
        for(const auto& owner:jeepWorld->playerOwners().records())teammate(*owner);
    }else for(const auto* owner:jeepWorld->hostedDamagePlayers)if(owner)teammate(*owner);
    if(eagleCtf&&eagleCtf->playing)for(const auto& icon:eagleCtf->mapIcons){
        const auto& flag=eagleCtf->flags.at(icon.team);
        bf::V3 position=scene.instances.at(flag.instance).matrix.columns[3].xyz;
        if(icon.followsFlag&&flag.carrier>=0){
            auto* carrier=jeepWorld->playerControlledObject(flag.carrier);
            if(!carrier)continue;
            position=carrier->worldPosition();
        }
        const auto p=eagleHud->mapPoint(position);
        const auto& s=icon.sprite;
        // Marker IDs above 13 receive a half-turn in 4468a0, around the
        // authored (not necessarily centered) pivot in each icon's record.
        blit(texture("mapmark"),p.x+s[6]-s[4],p.y+s[7]-s[5],s[4],s[5],{s[2],s[3],s[0],s[1]});
    }
}else if(!spawnMenu.visible&&jeepWorld->playerState().alive&&!physicsPreview->dead()){
    const auto art=texture("interfc1"),glyphs=texture("interfc2");
    const auto sprite=[&](id<MTLTexture> tex,float x,float y,float w,float h,float sx,float sy,float sw,float sh,float alpha=1.f){
        const float tw=float(tex.width),th=float(tex.height);
        blit(tex,x,y,w,h,{(sx+1)/tw,(sy+1)/th,(sx+sw-1)/tw,(sy+sh-1)/th},alpha);
    };
    // 438310 uses seven 17x15 number cells per row, drawn at 16x14.
    const auto digits=[&](int value,float center,float top){
        const std::string chars=std::to_string(std::clamp(value,0,9999));
        float x=center-8.f-6.f*float(chars.size()-1);
        for(const char ch:chars){
            int d=ch-'0';blit(glyphs,x,top,16,14,
                {(d%7)*17/128.f,(d/7)*15/128.f,((d%7)+1)*17/128.f,((d/7)+1)*15/128.f});
            x+=12;
        }
    };
    const auto panel=[&](float x,float y){
        sprite(glyphs,x-24,y-24,48,48,0,64,64,64);
    };
    const double now=demoReader?demoSeconds:CACurrentMediaTime();
    int hp=0;
    if(auto* armor=physicsPreview->obstacleArmor();armor&&armor->maxHitpoints>0)
        hp=std::clamp(int(std::lround(100*armor->hitpoints/armor->maxHitpoints)),0,100);
    if(eagleHudPriorHealth>=0&&eagleHudPriorHealth!=hp)eagleHudHurtUntil=now+10./36.4;
    eagleHudPriorHealth=hp;
    // 4399a0: 21 HP per portrait column, ten ticks of the reaction face.
    panel(361,438);
    sprite(art,296,414,48,48,(4-hp/21)*48,now<eagleHudHurtUntil?208:160,48,48);
    digits(hp,361,431);
    auto* inventory=jeepWorld->soldierInventory();
    const auto model=jeepWorld->drivenModel();
    const auto ammo=[&](unsigned resource,int count,float y){
        // 439af0: bullet at atlas X=128, shells at 160, gas at 192.
        const int cell=resource==1?4:resource==4?5:6;
        panel(583,y+6);sprite(art,526,y-10,32,32,cell*32,128,32,32);digits(count,583,y-1);
    };
    if(model){
        const auto& vehicle=jeepWorld->modelDefinition(*model);
        using Kind=bf::EagleMountKind;
        std::set<Kind> kinds;
        for(const auto& node:vehicle.nodes){
            if(node.type!="firearms")continue;
            const auto found=weaponCatalog.weapons.find(bf::canonical(node.name));
            if(found!=weaponCatalog.weapons.end()&&found->second.eagleMount)kinds.insert(found->second.eagleMount->kind);
        }
        // Select the same hull icon from the imported controller and its
        // weapon configuration. The digits read hull hitpoints (+288).
        const auto name=bf::canonical(vehicle.name);
        auto wheels=vehicleModels.importedWheelSettings.find(name);
        auto fighter=vehicleModels.importedFighterParts.find(name);
        const bool heli=vehicleModels.importedHelicopters.count(name);
        const bool airship=vehicleModels.importedAirships.count(name);
        const bool fly=fighter!=vehicleModels.importedFighterParts.end();
        int cell=24;
        if(heli)cell=2;
        else if(fly)cell=fighter->second.secondPropeller.empty()?33:32;
        else if(airship)cell=35;
        else if(wheels!=vehicleModels.importedWheelSettings.end()){
            const auto& rig=wheels->second;
            if(rig.tracks){
                auto type=vehicle.nodes.front().properties.find("setvehicletype");
                cell=kinds.count(Kind::Flame)?31:type!=vehicle.nodes.front().properties.end()&&bf::canonical(type->second)=="vtheavytank"?29:30;
            }else if(rig.boat){if(rig.boat->waterHull)cell=34;}
            else if(kinds.count(Kind::CarGun))cell=28;
            else if(!rig.independentSteering)cell=27;
            else cell=26;
        }
        if(auto* armor=jeepWorld->dynamics(*model).armorFor(0)){
            panel(105,438);
            sprite(art,40,418,40,40,(cell%8)*32,(cell/8)*32,32,32);
            digits(int(std::lround(armor->hitpoints)),105,431);
        }
        if(auto* body=dynamic_cast<bf::PassiveVehiclePhysics*>(&jeepWorld->dynamics(*model))){
            // 439f50 tests the normalized fuel store against 0.1 and flashes
            // the lamp on a ten-tick cadence.
            if(auto fuel=body->importedFuel();fuel&&*fuel<.1f&&int(std::fmod(now*36.4,20.))<10){
                sprite(glyphs,16,16,64,64,64,64,64,64);
                sprite(art,84,36,24,24,32,0,32,32);
            }
        }
        if(inventory){
            if(kinds.count(Kind::Flame))ammo(5,inventory->eagleReserve(5),432);
            else if(kinds.count(Kind::TankGun))ammo(4,inventory->eagleReserve(4),432);
            else if(heli||fly||kinds.count(Kind::CarGun))ammo(1,inventory->eagleReserve(1),432);
            if(heli||fly||airship)ammo(4,inventory->eagleReserve(4),384);
        }
    }
    if(inventory&&(!model||jeepWorld->personalWeaponSeat())){
        const auto [resource,count]=inventory->eagleAmmoReadout();
        if(resource)ammo(resource,int(count),432);
        if(eagleHudPriorSlot>=0&&eagleHudPriorSlot!=inventory->selectedIndex())eagleWeaponMenuUntil=now+5;
        eagleHudPriorSlot=inventory->selectedIndex();
        const auto selector=[&](float x,float y,int cell,bool active,double end){
            const float age=float(5-(end-now));
            const float alpha=std::clamp(std::min(age,float(end-now))*5.f,0.f,1.f);
            sprite(glyphs,x,y,32,32,0,64,64,64,alpha);
            if(cell<0)return;
            const float size=active?32*std::clamp(1.f+age*2.5f,1.f,1.5f):32.f;
            const float shift=(size-32)*.5f;
            sprite(art,x-shift,y-shift,size,size,(cell%8)*32,(cell/8)*32,32,32,(active?1.f:.7f)*alpha);
        };
        if(now<eagleWeaponMenuUntil){
            // 43fb30: knife, pistol, rifle, sniper, SMG, grenade, charge,
            // rocket, gas and flame; only owned projects populate the slots.
            constexpr int slots[]={10,2,3,5,4,1,9,6,8,7};
            constexpr int cells[]={17,15,13,18,14,19,20,22,21,16};
            for(size_t i=0;i<10;++i)
                selector(142.f+i*36,10,inventory->acquiredEagleWeapons().count(slots[i])?cells[i]:-1,
                         slots[i]==inventory->selectedIndex(),eagleWeaponMenuUntil);
        }
        if(now<eagleItemMenuUntil){
            const auto* current=collectibles?collectibles->selectedSupply():nullptr;
            for(size_t i=0;i<8;++i){
                int cell=-1;bool active=false;
                if(collectibles&&i<collectibles->carriedSupplies().size()){
                    const auto& item=collectibles->definitions.at(collectibles->carriedSupplies()[i]);
                    auto found=eagleHud->itemCells.find(item.itemName);
                    if(found!=eagleHud->itemCells.end())cell=found->second;
                    active=&item==current;
                }
                selector(580,10.f+i*36,cell,active,eagleItemMenuUntil);
            }
        }
    }
    if(!eagleFootCamera&&!snapshotCamera&&demoTarget.empty()&&
       (!model||jeepWorld->vehicleCameraMode()==bf::VehicleCameraMode::Cockpit)){
        if(scope.eagleSniper&&scope.scopeIndex)paintScope(scope);
        else{
            const auto center=ui.unproject({width/2,height/2});
            paint({center.x-8,center.y-8,16,16},white,{0,0,1,1},texture("target"));
        }
    }
}else {eagleHudPriorHealth=eagleHudPriorSlot=-1;eagleItemMenuUntil=eagleWeaponMenuUntil=0;}
if(!eagleMapHeld&&!spawnMenu.visible){
    const double now=demoReader?demoSeconds:CACurrentMediaTime();
    const auto font=menuTextures.find("menu/ce/chat-font.dds");
    const auto text=[&](const std::string& line,float x,float y){
        // Existing imports without the four CE font sheets still support chat.
        if(font==menuTextures.end()){
            bf::SpawnMenuFrame frame;bf::SpawnMenuDraw draw;
            draw.kind=bf::SpawnMenuDraw::Kind::Text;draw.font=modHudTextFont;draw.text=line;
            draw.rectangle={x*1.25f,y*1.25f,(630-x)*1.25f,70};draw.textOutline=true;
            frame.draws.push_back(std::move(draw));paintFrame(frame);return;
        }
        const float left=x;
        for(const auto code:bf::menuUTF32(line)){
            if(code=='\n'||x>620){x=left;y+=12;if(code=='\n')continue;}
            const unsigned cell=code<=255?unsigned(code):'?';
            const float u=(cell%16)/16.f,v=(cell/16)/16.f;
            blit(font->second,x,y,16,16,{u,v,u+1.f/16,v+1.f/16});
            x+=8;
        }
    };
    if(now<eagleChatUntil&&!conquestMessages.radioMessages().empty())
        text(conquestMessages.radioMessages().back().text,16,32);
    if(ingameChat.active()){
        auto bytes=ingameChat.text();
        bytes.insert(ingameChat.cursor(),"|");
        text(std::string(ingameChat.channel()==bf::ChatChannel::Team?"Team: ":"All: ")+bf::menuByteStringUTF8(bytes),16,376);
    }
}
