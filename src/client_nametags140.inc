// SPDX-License-Identifier: GPL-3.0-or-later
// Nametags world-overlay integration. Query and fade never create game actors.
- (void)encodePlayerNames:(id<MTLRenderCommandEncoder>)enc view:(bf::M4)view projection:(bf::M4)projection camera:(bf::M4)camera width:(float)width height:(float)height {
    nameTagDrawCount=0;
    if(!nameTagTexture||(eagleHud&&eagleMapHeld))return;
    auto* remote=remoteLevel?remoteLevel->remoteWorld():nullptr;
    int localId,localTeam,observerKit=-1;
    std::vector<bf::PlayerNameTagSubject> subjects;
    if(remote){
        const auto* local=remote->localPlayer();if(!local)return;
        localId=local->identity().id();localTeam=local->team();
        observerKit=remote->observerKitType();subjects=remote->nameTagSubjects();
    }else if(jeepWorld){
        const auto& local=jeepWorld->playerState();localId=local.id;localTeam=local.side();
        if(const auto* inv=jeepWorld->soldierInventory();inv&&inv->kit()&&!jeepWorld->driving())observerKit=bf::originalAiKitType(inv->kit()->type);
        std::vector<const bf::SoldierPlayerOwner*> owners=jeepWorld->hostedDamagePlayers;
        if(owners.empty())for(const auto& owner:jeepWorld->playerOwners().records())owners.push_back(owner.get());
        std::map<int,std::string> names;
        if(wakeRoster)for(size_t i=0;i<wakeRoster->botCount();++i)names[wakeRoster->bot(i).player.id]=wakeRoster->botName(i);
        for(const auto& record:personalScores.players())if(!names.count(record.id)){
            std::string bytes;for(auto c:bf::menuUTF32(record.name))if(c<=255)bytes+=char(c);
            names.emplace(record.id,std::move(bytes));
        }
        for(const auto* owner:owners){
            const auto& player=owner->player;
            if(player.id==localId||!player.alive)continue;
            auto* object=owner->controlledObject();
            if(!object)object=jeepWorld->playerControlledObject(player.id);
            if(!object||(object->flags&1))continue;
            const auto name=names.find(player.id);if(name==names.end())continue;
            bf::V3 offset{};
            if(object->templateClass==0x9493){
                auto model=soldierModels.find(player.team);
                if(model!=soldierModels.end())offset=model->second.model->definition.nameTagOffset;
            }else if(auto authored=jeepWorld->playerObjectNameTagOffset(*object))offset=*authored;
            subjects.push_back({player.id,player.side(),object,offset,name->second});
            const bool infantry=object->templateClass==0x9493;
            if(localTeam!=player.side()||observerKit!=(infantry?3:4))continue;
            const bf::ArmorState* armor=nullptr;
            if(infantry&&owner->soldier())armor=owner->soldier()->obstacleArmor();
            if(!infantry)if(auto model=jeepWorld->modelForObject(*object)){
                const auto& body=jeepWorld->dynamics(*model);
                armor=body.armorFor(body.graph.index(*object));if(!armor)armor=body.armorFor(0);
            }
            if(armor)subjects.back().conditionPercent=bf::originalTagCondition(observerKit,true,infantry,
                armor->hitpoints,armor->maxHitpoints,armor->parameters.criticalDamage);
        }
    }else return;
    const float elapsed=nameTags.update(nameTagElapsed,localId);nameTagElapsed=0;
    if(subjects.empty()){nameTags.drew();return;}
    auto* lampVehicle=night&&night->litSight?[self nightLampVehicle]:nullptr;
    auto* nightSoldier=[self nightSoldier];
    const bool aimOnly=lampVehicle?!lampVehicle->vehicleLamps.value():nightSoldier&&!nightSoldier->shoulderTorch;
    bf::ObjectNode* aimedRoot=nullptr;
    if(elapsed>0||aimOnly){
        auto* hit=remote?remoteLevel->nameTagTarget(camera,nameTagRanges.aim):
            jeepWorld->weaponProjectiles().nameTagTarget(camera,nameTagRanges.aim);
        if(hit){
            auto* root=&hit->root();aimedRoot=root;
            if(root->templateClass==0x9493||root->templateClass==bf::playerControlTemplateClass)
                for(const auto& subject:subjects)if(&subject.controlled->root()==root)nameTags.expose(subject.id,elapsed);
        }
    }
    [enc setRenderPipelineState:nameTagFont.alphaBlend?menuPipeline:menuChatPipeline];
    [enc setDepthStencilState:skyDepthState];[enc setCullMode:MTLCullModeNone];[enc setTriangleFillMode:MTLTriangleFillModeFill];
    // Texture alpha modulates diffuse alpha. NewRendFont does not set the
    // separate DifFont luminance-whitening bit.
    simd::uint2 mode={0,uint32_t(nameTagFont.alphaTest&&!nameTagFont.alphaBlend?8:0)};
    [enc setFragmentBytes:&mode length:sizeof(mode) atIndex:0];[enc setFragmentTexture:nameTagTexture atIndex:0];
    std::vector<MenuVertex> tagVertices;
    for(const auto& subject:subjects){
        if(aimOnly&&aimedRoot!=&subject.controlled->root())continue;
        const auto world=remote?remote->displayTransform(*subject.controlled):subject.controlled->worldTransform();
        const bf::V3 delta=world.columns[3].xyz-camera.columns[3].xyz;
        const float tagDistance=float(std::sqrt(double(std::fma(delta.z,delta.z,std::fma(delta.x,delta.x,delta.y*delta.y)))));
        const int alpha=subject.carryingFlag?255:bf::originalNameTagAlpha(nameTags.players[subject.id],tagDistance,subject.team==localTeam,nameTagRanges);
        if(alpha<=0)continue;
        const auto offset=subject.offset;
        const bf::V3 point=world.columns[3].xyz+(world*float4{offset.x,offset.y,offset.z,0}).xyz+world.columns[1].xyz*1.5f;
        const auto clip=projection*view*float4{point.x-extent/2,point.y,point.z-extent/2,1};if(!(clip.w>0))continue;
        const float x=(clip.x/clip.w+1)*width*.5f,y=(1-clip.y/clip.w)*height*.5f;
        std::string label="["+subject.name+"]";
        if(subject.conditionPercent>=0)label+=" ("+std::to_string(subject.conditionPercent)+"%)";
        const uint32_t rgb=bf::originalNameTagTeamColor(unsigned(subject.team));
        float4 color={float((rgb>>16)&255)/255.f,float((rgb>>8)&255)/255.f,float(rgb&255)/255.f,float(alpha)/255.f};
        if(subject.carryingFlag||(subject.team==localTeam&&nameTags.players[subject.id].requesting(observerKit))){
            // Nametags::draw 0x5bfdac..0x5bfe84, a one-second blend to yellow.
            const double seconds=demoReader?demoSeconds:CACurrentMediaTime();
            const float weight=float(.5*std::sin(6.283*(seconds-std::floor(seconds)))+.5);
            // The request branches at 0x5bfe8c and 0x5bff5c blend all
            // three channels to white and retain the distance alpha.
            color=color*weight+float4{1,1,subject.carryingFlag?127.f/255.f:1.f,color.w}*(1-weight);
        }
        ++nameTagDrawCount;
        for(const auto& glyph:nameTagFont.layout(label,float(int(x-.5f*nameTagFont.width(label))),float(int(y)))){
            const float x0=2*glyph.x/width-1,x1=2*(glyph.x+glyph.width)/width-1,y0=1-2*glyph.y/height,y1=1-2*(glyph.y+glyph.height)/height;
            const auto& uv=glyph.uv;const MenuVertex a={{x0,y0,0,1},color,{uv[0],uv[1],0,0}},b={{x1,y0,0,1},color,{uv[2],uv[1],0,0}},c={{x1,y1,0,1},color,{uv[2],uv[3],0,0}},d={{x0,y1,0,1},color,{uv[0],uv[3],0,0}};
            tagVertices.insert(tagVertices.end(),{a,b,c,a,c,d});
        }
    }
    if(!tagVertices.empty()){
        // Metal's inline-byte limit is4096; actual server rosters can exceed it.
        auto buffer=[device newBufferWithBytes:tagVertices.data() length:tagVertices.size()*sizeof(MenuVertex) options:MTLResourceStorageModeShared];
        [enc setVertexBuffer:buffer offset:0 atIndex:0];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:tagVertices.size()];
    }
    nameTags.drew();
}
