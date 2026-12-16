// SPDX-License-Identifier: GPL-3.0-or-later
struct NightGlowDraw {float4 clip,color,size;};
- (bf::ObjectNode*)nightSoldier {
    if(!night||night->torchSight.x<=0)return nullptr;
    if(remoteWorld&&remoteLevel&&remoteLevel->remoteWorld()){
        auto* p=remoteLevel->remoteWorld()->localPlayer();if(!p||!p->alive())return nullptr;
        auto* o=p->controlState().controlled;return o&&o->templateClass==0x9493&&!o->parent?o:nullptr;
    }
    if(!jeepWorld||!physicsPreview||!jeepWorld->playerState().alive||jeepWorld->driving())return nullptr;
    return &physicsPreview->state().object;
}
- (BOOL)canUseNightGoggles:(bf::ObjectNode*)soldier {
    if(!soldier||night->goggles.empty())return NO;
    if(remoteWorld){
        auto* w=remoteLevel->remoteWorld();auto* life=w->soldierLife(*soldier);
        auto* kit=life&&life->equippedKit?w->simpleOwner(*life->equippedKit):nullptr;
        return kit&&night->goggles.count(bf::canonical(kit->definition()->name));
    }
    auto* inv=jeepWorld->soldierInventory();
    return inv&&inv->kit()&&night->goggles.count(bf::canonical(inv->kit()->name));
}
- (BOOL)gogglesActive {
    auto* soldier=[self nightSoldier];
    if(!soldier||!soldier->nightGoggles)return NO;
    if(![self canUseNightGoggles:soldier])soldier->nightGoggles=false;
    return soldier->nightGoggles;
}
- (void)settleNightTap:(double)time {
    if(!pendingTorchOwner)return;
    auto* now=[self nightSoldier];
    if(now!=pendingTorchOwner||spawnMenu.visible||ingameChat.active()){pendingTorchOwner=nullptr;return;}
    if(time>=torchDeadline){now->shoulderTorch=!now->shoulderTorch;pendingTorchOwner=nullptr;}
}
- (BOOL)nightTap:(double)time {
    [self settleNightTap:time];
    if([self toggleNightVehicleLights:YES])return YES;
    auto* soldier=[self nightSoldier];if(!soldier)return NO;
    if(![self canUseNightGoggles:soldier]){soldier->shoulderTorch=!soldier->shoulderTorch;return YES;}
    if(pendingTorchOwner==soldier){
        pendingTorchOwner=nullptr;soldier->nightGoggles=!soldier->nightGoggles;goggleGlare=0;completedSunSequence=sunSequence;
    }else{pendingTorchOwner=soldier;torchDeadline=time+.30;}
    return YES;
}
- (void)probeNightLights:(id<MTLRenderCommandEncoder>)enc camera:(const bf::M4&)camera width:(float)width height:(float)height {
    if(goggleGlare&&(simd_dot(camera.columns[2].xyz,glareForward)<.96f||simd_distance_squared(camera.columns[3].xyz,lastSunEye)>16))goggleGlare=0;
    if(activeSunQuery<0)return;
    auto& slot=sunQueries[activeSunQuery];slot.eye=camera.columns[3].xyz;slot.forward=camera.columns[2].xyz;
    slot.issued=true;slot.goggles=true;
    slot.exposure=nightExposure;
    // Group nearby exposure strengths into a few depth-tested draws. A
    // hidden searchlight must not borrow visibility from a dim runway lamp.
    std::vector<HudVertex> tri;
    std::array<NSUInteger,bf::goggleExposureBands> ends{};
    for(size_t band=0;band<nightProbes.size();++band){
        for(const auto& p:nightProbes[band]){
            tri.push_back({{p.x-2/width,p.y-2/height,p.z,1},{}});
            tri.push_back({{p.x+2/width,p.y-2/height,p.z,1},{}});
            tri.push_back({{p.x,p.y+2/height,p.z,1},{}});
        }
        ends[band]=tri.size();
    }
    if(tri.empty())return;
    auto buf=[device newBufferWithBytes:tri.data() length:tri.size()*sizeof(HudVertex) options:MTLResourceStorageModeShared];
    [enc setRenderPipelineState:clearDepthPipeline];[enc setDepthStencilState:transparentDepthState];[enc setCullMode:MTLCullModeNone];
    [enc setVertexBuffer:buf offset:0 atIndex:0];
    NSUInteger start=0;
    for(size_t band=0;band<ends.size();++band){
        if(ends[band]==start)continue;
        [enc setVisibilityResultMode:MTLVisibilityResultModeBoolean offset:band*sizeof(uint64_t)];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:start vertexCount:ends[band]-start];start=ends[band];
    }
    [enc setVisibilityResultMode:MTLVisibilityResultModeDisabled offset:0];
}
- (void)drawGoggles:(id<MTLRenderCommandEncoder>)enc width:(float)width height:(float)height {
    float4 frame={width,height,std::min(goggleGlare,*std::max_element(nightExposure.begin(),nightExposure.end())),std::fmod(surfaceState.x*25.f,11.f)};
    [enc setDepthStencilState:skyDepthState];[enc setCullMode:MTLCullModeNone];[enc setRenderPipelineState:nightGogglePipeline];
    [enc setFragmentBytes:&frame length:sizeof(frame) atIndex:14];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}
- (bf::ObjectNode*)nightLampVehicle {
    if(!night)return nullptr;
    bf::ObjectNode* root=nullptr;
    std::string name;bool aircraft=false;
    if(remoteWorld&&remoteLevel&&remoteLevel->remoteWorld()){
        auto* world=remoteLevel->remoteWorld();
        auto* local=world->localPlayer();
        if(local&&local->alive()&&local->controlState().controlled){
            root=&local->controlState().controlled->root();aircraft=world->controlMap()==bf::RemoteControlMap::Air;
            if(auto* owner=world->simpleOwner(*root))name=owner->definition()->name;
        }
    }else if(jeepWorld&&!remoteWorld){
        if(auto index=jeepWorld->drivenModel()){
            root=&jeepWorld->dynamics(*index).graph.nodes.front()->object;
            name=jeepWorld->modelDefinition(*index).name;
            auto* passive=dynamic_cast<bf::PassiveVehiclePhysics*>(&jeepWorld->dynamics(*index));aircraft=passive&&passive->aircraft();
        }
    }
    return root&&root->vehicleLamps.has_value()&&(night->mounts.count(bf::canonical(name))||night->cockpits.count(bf::canonical(name))||(aircraft&&night->cockpits.count("*")))?root:nullptr;
}
- (BOOL)toggleNightVehicleLights:(BOOL)change {
    auto* root=[self nightLampVehicle];if(!root)return NO;
    if(change)root->vehicleLamps=!*root->vehicleLamps;
    return YES;
}
- (void)bindNightLighting:(id<MTLRenderCommandEncoder>)enc view:(const bf::M4&)view projection:(const bf::M4&)proj
                      eye:(bf::V3)eye viewDistance:(float)viewDistance width:(float)width height:(float)height
                    glows:(std::vector<NightGlowDraw>&)glows {
    bf::NightLightFrame frame{};
    if(night){
        const float viewDistanceSquared=viewDistance*viewDistance;
        const float exposureRange=std::min(viewDistance,325.f);
        std::vector<bf::NightLight> lights;
        for(auto& band:nightProbes)band.clear();
        nightExposure.fill(0);const bool intensifying=[self gogglesActive];
        night->collectFlashes(surfaceState.x,lights);
        auto fire=[&](const bf::M4& pose,uint64_t id){
            const auto p=pose.columns[3].xyz+pose.columns[1].xyz*1.1f;
            float f=.95f+.13f*std::sin(9.7f*surfaceState.x+float(id%67))+.08f*std::sin(17.1f*surfaceState.x+float(id%41));
            lights.push_back({{p.x,p.y,p.z,33.f},{3.6f*f,1.08f*f,.21f*f,-1},{}});
        };
        auto torch=[&](bf::ObjectNode& soldier,const bf::M4& camera,const bf::SkeletalPose* skeleton){
            if(!soldier.shoulderTorch||soldier.parent)return;
            auto p=camera.columns[3].xyz+.205f*camera.columns[0].xyz-.205f*camera.columns[1].xyz+.095f*camera.columns[2].xyz;
            if(skeleton){
                int bone=skeleton->find("Bip01 R UpperArm");
                if(bone>=0&&size_t(bone)<skeleton->world.size()){
                    const auto pose=bf::originalMatrixMultiply(skeleton->world[bone],soldier.worldTransform());
                    p=pose.columns[3].xyz+camera.columns[2].xyz*.11f;
                }
            }
            auto dir=simd_normalize(camera.columns[2].xyz);
            lights.push_back({{p.x,p.y,p.z,70.f},{2.45f,2.34f,2.03f,.918f},{dir.x,dir.y,dir.z,.042f}});
        };
        if(!remoteWorld&&jeepWorld){
#if TARGET_OS_IPHONE
            if(auto* own=[self nightSoldier];own&&[self smoothsFootView]){ // the light follows the view that is drawn
                auto camera=bf::originalRigidInverse(view);camera.columns[3].xyz=eye;torch(*own,camera,nullptr);
            }else
#endif
            if(auto* o=[self nightSoldier])torch(*o,physicsPreview->cameraWorld(),soldierBody.model&&soldierBody.soldier==physicsPreview.get()?&soldierBody.model->body.skeleton():nullptr);
            if(wakeRoster)for(size_t i=0;i<wakeRoster->botCount();++i){auto& bot=wakeRoster->bot(i);
                if(bot.player.alive&&bot.soldier()&&!bot.soldier()->seated()&&bot.soldier()->state().object.shoulderTorch)
                    torch(bot.soldier()->state().object,bot.soldier()->cameraWorld(),wakeRoster->body(i)?&wakeRoster->body(i)->body.skeleton():nullptr);
            }
        }else if(auto* o=[self nightSoldier]){
            bf::M4 camera;auto* life=remoteLevel->remoteWorld()->soldierLife(*o);
            if(remoteLevel->remoteWorld()->cameraTransform(camera,0,true))torch(*o,camera,life?life->visual.get():nullptr);
        }
        for(const auto& lamp:night->buildingLights)
            if(simd_distance_squared(lamp.positionRadius.xyz,eye)<=viewDistanceSquared)lights.push_back(lamp);
        if(jeepWorld&&!remoteWorld)for(const auto& item:engineParticleOwners){
            const auto& outlet=item.second;
            auto* plane=dynamic_cast<bf::PassiveVehiclePhysics*>(&jeepWorld->dynamics(outlet.model));
            if(!plane||plane->removed()||plane->destroyed()||plane->pilotSystems.exhaustEffect.empty())continue;
            const auto& state=plane->engineVisuals.engines.at(outlet.visual);
            if(state.selected!=outlet.level||!plane->engineState(state.engineNode).running)continue;
            const auto& lod=plane->graph.model.engineRender.at(outlet.visual);
            if(lod.levels[outlet.level][outlet.node].name!=plane->pilotSystems.exhaustEffect)continue;
            const auto root=plane->graph.nodes.at(lod.lodNode)->object.worldTransform();
            if(simd_distance_squared(root.columns[3].xyz,eye)>viewDistanceSquared)continue;
            const auto outlets=bf::vehicleEngineLevelWorld(lod,state,outlet.level,root);
            const auto p=outlets[outlet.node].columns[3].xyz;
            lights.push_back({{p.x,p.y,p.z,11.f},{1.85f,.57f,.24f,-1},{0,0,0,1.05f}});
        }
        auto flights=[&](const auto& shots){
            for(const auto& shot:shots)night->flightLight(shot.projectile,shot.world,lights);
        };
        if(!night->flightProfiles.empty()){
            if(remoteWorld&&remoteProjectiles)flights(remoteProjectiles->visuals(true));
            if(!remoteWorld&&jeepWorld)flights(jeepWorld->projectileVisuals(true));
            if(!remoteWorld&&wakeRoster)flights(wakeRoster->projectileVisuals(true));
            if(!remoteWorld&&infantryEncounter)flights(infantryEncounter->projectileVisuals(true));
        }
        if(remoteWorld&&remoteLevel&&remoteLevel->remoteWorld()){
            auto* world=remoteLevel->remoteWorld();
            for(const auto& [id,object]:world->network().objects()){
                if(!object||object->parent||(object->flags&1))continue;
                auto* owner=world->simpleOwner(*object);if(!owner)continue;
                const auto* armor=owner->directArmorState();if(armor&&armor->removed)continue;
                if(armor&&armor->critical&&owner->definition()->pco&&object->templateClass!=0x9493)fire(world->displayTransform(*object),id);
                if(object->destroyed||(armor&&armor->destroyed))continue;
                const auto name=bf::canonical(owner->definition()->name);
                if(night->flightProfiles.count(name))night->flightLight(name,world->displayTransform(*object),lights);
                if(!object->vehicleLamps.value_or(false))continue;
                const auto entry=night->mounts.find(name);
                if(entry==night->mounts.end())continue;
                auto* rootObject=object;
                const auto pose=world->displayTransform(*rootObject);
                if(simd_distance_squared(pose.columns[3].xyz,eye)>viewDistanceSquared)continue;
                std::map<std::string,bf::M4> parts;bool braking=false;
                if(!entry->second.lenses.empty()||!entry->second.leftPart.empty()||!entry->second.beams.empty()){
                    std::vector<bf::ObjectNode*> pending{rootObject};
                    while(!pending.empty()){
                        auto* node=pending.back();pending.pop_back();
                        auto* part=world->simpleOwner(*node);if(!part)continue;
                        if(!part->landingGear()||!part->landingGear()->retract)parts.emplace(bf::canonical(part->definition()->name),world->displayTransform(*node));
                        if(auto* engine=part->engine())if(auto* drive=std::get_if<bf::CarEngine>(&engine->drive))braking|=drive->braking;
                        for(auto* child=node->firstChild;child;child=child->sibling)pending.push_back(child);
                    }
                }
                night->lamps(entry->second,pose,surfaceState.x+.37*double(id),lights,[&](const auto& part)->std::optional<bf::M4>{
                    const auto it=parts.find(part);if(it!=parts.end())return it->second;return {};
                },braking);
            }
        }else if(jeepWorld&&!remoteWorld)for(size_t i=0;i<jeepWorld->modelCount();++i){
            if(jeepWorld->modelRemoved(i))continue;
            if(const auto* armor=jeepWorld->dynamics(i).armorFor(0);armor&&armor->critical)fire(jeepWorld->modelWorld(i,0),i);
            if(jeepWorld->modelDestroyed(i))continue;
            const auto& model=jeepWorld->modelDefinition(i);
            const auto name=bf::canonical(model.name);
            if(night->flightProfiles.count(name))night->flightLight(name,jeepWorld->modelWorld(i,0),lights);
            if(!jeepWorld->dynamics(i).graph.nodes.front()->object.vehicleLamps.value_or(false))continue;
            const auto it=night->mounts.find(name);
            if(it==night->mounts.end())continue;
            const auto root=jeepWorld->modelWorld(i,0);
            if(simd_distance_squared(root.columns[3].xyz,eye)>viewDistanceSquared)continue;
            night->lamps(it->second,root,surfaceState.x+.37*double(i),lights,[&](const std::string& part)->std::optional<bf::M4>{
                for(size_t n=0;n<model.nodes.size();++n)if(bf::canonical(model.nodes[n].name)==part){
                    auto* vehicle=dynamic_cast<bf::PassiveVehiclePhysics*>(&jeepWorld->dynamics(i));
                    if(vehicle&&vehicle->gearStowed(n))return {};
                    return jeepWorld->modelWorld(i,n);
                }
                return {};
            },jeepWorld->dynamics(i).braking());
        }
        // Positions from both the world and the combat event stream use map
        // coordinates. Center them exactly once before the camera transform.
        for(auto& lamp:lights){
            const auto p=lamp.positionRadius.xyz-float3{extent*.5f,0,extent*.5f};
            lamp.positionRadius.xyz=(view*float4{p.x,p.y,p.z,1}).xyz;
            auto dir=lamp.directionGlow.xyz;
            lamp.directionGlow.xyz=(view*float4{dir.x,dir.y,dir.z,0}).xyz;
            float radius=lamp.directionGlow.w;
            // The tiny navigation bulbs appear bright at a distance but cast
            // much less light over the ground than a vehicle headlamp.
            const auto emission=lamp.colorCone.xyz;
            const bool room=simd_length_squared(lamp.roomAxes[0].xyz)>0;
            if(room)for(auto& a:lamp.roomAxes){
                const auto axis=view*float4{a.x,a.y,a.z,0};
                a.xyz=axis.xyz;
            }
            if(radius>0&&lamp.colorCone.w==-1&&!room)lamp.colorCone.xyz*=.26f;
            if(lamp.positionRadius.z<=.05f)continue;
            const auto clip=proj*float4{lamp.positionRadius.x,lamp.positionRadius.y,lamp.positionRadius.z,1};
            if(std::abs(clip.x)>1.03f*clip.w||std::abs(clip.y)>1.03f*clip.w)continue;
            float facing=1;
            if(lamp.colorCone.w>0)
                facing=simd_smoothstep(-.1f,.82f,simd_dot(-simd_normalize(lamp.positionRadius.xyz),lamp.directionGlow.xyz));
            if(facing<=0)continue;
            if(intensifying&&simd_length_squared(lamp.positionRadius.xyz)>.65f*.65f&&
                simd_length_squared(lamp.positionRadius.xyz)<exposureRange*exposureRange){
                auto ndc=clip.xyz/clip.w;
                if(std::hypot(ndc.x*width/height,ndc.y)<.90f){
                    const float strength=bf::nightGoggleExposure(lamp,emission);
                    if(strength>.015f){
                        // Reserve the top band for genuinely head-on whiteout.
                        const size_t band=strength>=.965f?4:std::min(size_t(strength/.24f),size_t(3));
                        nightProbes[band].push_back(ndc);nightExposure[band]=std::max(nightExposure[band],strength);
                    }
                }
            }
            if(radius<=0)continue;
            const float rad=std::max(radius*proj.columns[1].y/clip.w,(lamp.colorCone.w==-3.f?5.5f:2.4f)/height);
            auto rgb=emission*facing;
            glows.push_back({clip,{rgb.x,rgb.y,rgb.z,1},{rad*height/width,rad,0,0}});
        }
        // Each screen tile references all the light volumes that reach it.
        // A lit base stays visible even when another base is closer to the eye.
        const unsigned size=bf::nightTileSize,cols=(unsigned(std::ceil(width))+size-1)/size,rows=(unsigned(std::ceil(height))+size-1)/size;
        std::vector<std::vector<uint32_t>> tiles(cols*rows);
        for(size_t i=0;i<lights.size();++i){
            const auto p=lights[i].positionRadius;float r=p.w;
            if(p.z+r<=0)continue;
            float left=-1,right=1,bottom=-1,top=1;
            if(p.z>r+.01f){
                auto span=[&](float x,float scale){
                    float a=scale*(x-r),b=scale*(x+r);
                    return simd::float2{a/(a<0?p.z-r:p.z+r),b/(b>0?p.z-r:p.z+r)};
                };
                auto x=span(p.x,proj.columns[0].x),y=span(p.y,proj.columns[1].y);
                left=x.x;right=x.y;bottom=y.x;top=y.y;
            }
            if(left>1||right<-1||bottom>1||top<-1)continue;
            auto tile=[&](float ndc,float pixels,unsigned count){
                return std::min(count-1,unsigned((std::clamp(ndc,-1.f,1.f)+1)*.5f*pixels)/size);
            };
            for(unsigned y=tile(-top,height,rows);y<=tile(-bottom,height,rows);++y)
                for(unsigned x=tile(left,width,cols);x<=tile(right,width,cols);++x)tiles[y*cols+x].push_back(uint32_t(i));
        }
        frame.screen={2/(width*proj.columns[0].x),-2/(height*proj.columns[1].y),-1/proj.columns[0].x,1/proj.columns[1].y};
        frame.ambientCount={night->moonlight.x,night->moonlight.y,night->moonlight.z,0};
        frame.tiles={size,cols,rows,uint32_t(lights.size())};
        std::vector<uint32_t> offsets{0},references;
        for(const auto& tile:tiles){references.insert(references.end(),tile.begin(),tile.end());offsets.push_back(uint32_t(references.size()));}
        const size_t length=sizeof(frame)+lights.size()*sizeof(bf::NightLight)+(references.size()+offsets.size())*sizeof(uint32_t);
        auto buffer=[device newBufferWithLength:length options:MTLResourceStorageModeShared];
        bf::demand(buffer!=nil,"Cannot allocate night lighting buffer");
        auto* out=static_cast<uint8_t*>(buffer.contents);
        auto copy=[&](const void* bytes,size_t n){if(n){std::memcpy(out,bytes,n);out+=n;}};
        copy(&frame,sizeof(frame));copy(lights.data(),lights.size()*sizeof(bf::NightLight));
        copy(offsets.data(),offsets.size()*sizeof(uint32_t));copy(references.data(),references.size()*sizeof(uint32_t));
        [enc setFragmentBuffer:buffer offset:0 atIndex:12];return;
    }
    [enc setFragmentBytes:&frame length:sizeof(frame) atIndex:12];
}
