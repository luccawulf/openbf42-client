// SPDX-License-Identifier: GPL-3.0-or-later
// Called only for an explicitly configured loopback test. Use the same
// briefing/map/button handlers as interactive play, across the live socket.
- (void)auditRemoteDeployment161:(NSString*)output templateId:(uint32_t)definition {
    auto briefing=std::find_if(frontLayout.buttons.begin(),frontLayout.buttons.end(),[](const auto& button){
        return button.action=="InfoMenu/DeActivateInfoMenu"&&button.rectangle[2]>0&&button.rectangle[3]>0;
    });
    bf::demand(briefing!=frontLayout.buttons.end(),"Deployment fixture could not find the briefing Continue button");
    const auto continueBox=briefing->rectangle;
    [self clickFront:bf::V2{continueBox[0]+continueBox[2]*.5f,continueBox[1]+continueBox[3]*.5f}];
    auto renderer=self.renderer;
    bf::demand(!frontMenu&&renderer->remoteLevel&&renderer->spawnMenu.visible,"Briefing did not hand off to the remote deployment screen");
    auto* world=renderer->remoteLevel->remoteWorld();
    bf::demand(renderer->remoteWorld&&!renderer->modExtensions,"A remote deployment retained local mod scripts");
    // Compare the same game frame with two reticle colors. This exercises the
    // Metal/menu draw without mistaking a bright object at the aim point for a HUD.
    auto checkReticle=[&](NSString* path,bf::CrosshairType expected){
        auto read=[](NSString* file){return [[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:file]];};
        auto baseline=read(path);
        auto& color=renderer->crosshair.rgba;const auto saved=color;
        for(unsigned c=0;c<3;++c)color[c]=saved[c]>.5f?0.f:1.f;
        NSString* compare=[path.stringByDeletingPathExtension stringByAppendingString:@"-reticle-check.png"];
        [renderer snapshot:compare width:1280 height:900];const auto changed=color;color=saved;
        auto tinted=read(compare);
        bf::demand(baseline&&tinted&&baseline.bitsPerPixel==32&&tinted.bitsPerPixel==32,"Missing remote reticle readback");
        unsigned differences=0;int radiusPixels=0;std::array<bool,4> arms{};
        for(int y=330;y<=570;++y)for(int x=520;x<=760;++x){
            auto* a=baseline.bitmapData+y*baseline.bytesPerRow+x*4;
            auto* b=tinted.bitmapData+y*tinted.bytesPerRow+x*4;
            int contrast=0,tintError=0;bool shiftedTowardTint=true;
            for(unsigned c=0;c<3;++c){contrast+=std::abs(int(a[c])-b[c]);tintError+=std::abs(int(b[c])-int(changed[c]*255));
                shiftedTowardTint&=(int(b[c])-int(a[c]))*(changed[c]-saved[c])>=0;}
            // The icon texture modulates its authored tint; quads emit the tint directly.
            if(contrast<64||(expected==bf::CrosshairType::Icon?!shiftedTowardTint:tintError>15))continue;
            ++differences;radiusPixels=std::max(radiusPixels,std::max(std::abs(x-640),std::abs(y-450)));
            if(x<638)arms[0]=true;if(x>642)arms[1]=true;if(y<448)arms[2]=true;if(y>452)arms[3]=true;
        }
        if(expected==bf::CrosshairType::Crosshair)
            bf::demand(std::all_of(arms.begin(),arms.end(),[](bool present){return present;}),"Remote weapon lost one or more crosshair arms");
        else if(expected==bf::CrosshairType::Icon)bf::demand(differences>0,"Remote weapon lost its authored crosshair icon");
        else bf::demand(differences==0,"A hidden remote reticle reached the screen");
        std::cout<<"Remote reticle readback: type="<<int(expected)<<" changed pixels="<<differences<<std::endl;
        return radiusPixels;
    };
    const auto advance=[&]{
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.012]];
        [self draw];
    };
    auto waitFor=[&](const auto& condition,unsigned seconds=5){
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(seconds);
        while(frontServerConnecting&&!condition()&&std::chrono::steady_clock::now()<deadline)advance();
        return frontServerConnecting&&condition();
    };
    auto hearPatch=[&](unsigned patch,const std::string& sample){
        return waitFor([&]{
            if(!renderer->vehicleAudio)return false;
            const auto sounds=renderer->vehicleAudio->audibleGameplaySources();
            return std::any_of(sounds.begin(),sounds.end(),[&](const auto& source){
                return source.performance=="bf1942/game/gameplay.ssc"&&source.patch==patch&&source.recording.find(sample)!=std::string::npos;
            });
        });
    };
    const auto deploymentBridge=renderer->remoteBridge;
    const auto deploymentGeneration=renderer->remoteGeneration;
    if(!renderer->spawnMap.panelReady()||!renderer->remoteLevel->deploymentStateReady()){
        const auto reason=deploymentBridge->error(deploymentGeneration);
        throw std::runtime_error("Remote deployment map did not open. "+(reason.empty()?frontServerNotice:reason));
    }
    if(std::getenv("OPENBF42_AUDIT_REMOTE_TANK_AUDIO180")){
        bf::ObjectNode* tank=nullptr;
        world->visitObjects([&](bf::ObjectNode& n,const bf::ObjectTemplateDeclaration& def){
            if(!n.parent&&bf::canonical(def.name)=="sherman"&&!tank)tank=&n;
        });
        auto& objects=world->network().objects();
        auto record=std::find_if(objects.begin(),objects.end(),[&](const auto& pair){return pair.second==tank;});
        bf::demand(tank&&record!=objects.end()&&renderer->remoteSounds&&renderer->vehicleAudio,
            "AudioQueue tank fixture requires an announced Sherman and native audio output");
        const auto saved=tank->worldPosition();
        // The selected player stays at the actual deployment camera. Send two
        // positions through the descriptor, as for a nearby remote vehicle.
        bf::M4 listener;
        if(!world->cameraTransform(listener,0,true))listener=renderer->remoteLevel->cachedManagerCamera()->worldTransform();
        auto nearby=listener.columns[3].xyz+bf::V3{5,0,2};
        auto drive=[&](unsigned frame,bf::V3 position,bf::V3 velocity){
            const bf::trackfixture::AudioMotion motion{position,velocity,nullptr,32768,frame,false};
            bf::trackfixture::drive(*world,record->first,2048,2048,nullptr,0,{},&motion);
        };
        drive(1,nearby,bf::V3{0,0,0});drive(4,nearby+bf::V3{1,0,0},bf::V3{10,0,0});
        const auto treadCursor=[&]{
            double cursor=0;
            world->visitObjects([&](bf::ObjectNode& n,const bf::ObjectTemplateDeclaration& def){
                if(&n.root()!=tank||bf::canonical(def.name)!="shermantrackl")return;
                for(const auto& v:renderer->remoteSounds->audibleSources(n,0))
                    if(v.recording.find("vealttrack.wav")!=std::string::npos)cursor=std::max(cursor,v.cursor);
            });return cursor;
        };
        bf::demand(waitFor([&]{return treadCursor()>0;}),"Native AudioQueue did not advance the observer's Sherman tread sample");
        const double first=treadCursor();
        bf::demand(waitFor([&]{const double cursor=treadCursor();return cursor>0&&cursor!=first;}),
            "Observer's tread PCM buffer did not advance between device callbacks");
        drive(7,nearby+bf::V3{1,0,0},bf::V3{0,0,0});
        bf::demand(waitFor([&]{return treadCursor()==0;}),"Stopped remote Sherman kept a moving-tread recording");
        drive(1,saved,bf::V3{0,0,0});
        std::cout<<"Native AudioQueue advanced the moving remote Sherman tread recording and silenced it at rest"<<std::endl;
    }
    if(std::getenv("OPENBF42_AUDIT_REMOTE_ANIMATION172")){
        auto& moving=renderer->movingScenery;
        bf::demand(!moving.empty()&&!moving.front().batches.empty(),"Wake moving scenery has no Metal draw");
        const auto& instance=renderer->scene.instances.at(moving.front().instance);
        const auto startMatrix=instance.matrix;
        const auto initialBuffer=moving.front().batches.front().vertices;
        bf::demand(waitFor([&]{return !simd_equal(instance.matrix,startMatrix);}),"Remote radar did not rotate across simulation ticks");
        // The deployment camera starts outside the detailed tank LOD. Observe one
        // actual server-announced Sherman from a nearby camera for this readback.
        bf::ObjectNode* tank=nullptr;
        world->visitObjects([&](bf::ObjectNode& node,const bf::ObjectTemplateDeclaration& type){
            if(!tank&&!node.parent&&bf::canonical(type.name)=="sherman")tank=&node;
        });
        bf::demand(tank,"Wake database did not announce the expected tank");
        auto pixelDifference=[&](NSBitmapImageRep* a,NSBitmapImageRep* b){
            size_t count=0;
            for(NSInteger y=0;y<a.pixelsHigh;++y)for(NSInteger x=0;x<a.pixelsWide;++x){
                const auto* p=a.bitmapData+y*a.bytesPerRow+4*x;
                const auto* q=b.bitmapData+y*b.bytesPerRow+4*x;
                if(std::abs(int(p[0])-q[0])+std::abs(int(p[1])-q[1])+std::abs(int(p[2])-q[2])>12)++count;
            }
            return count;
        };
        const auto previousCamera=renderer->snapshotCamera;
        const auto stance=tank->worldTransform();
        const bf::V3 focus=tank->worldPosition()+bf::V3{0,1,0};
        const bf::V3 eye=focus+stance.columns[0].xyz*7.f-stance.columns[2].xyz*4.f+bf::V3{0,2,0};
        renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,focus));
        // Exercise the complete descriptor that a remote driver publishes, while
        // holding the camera and all unrelated simulation state fixed for readback.
        const auto& network=world->network();
        const auto registered=std::find_if(network.objects().begin(),network.objects().end(),
            [&](const auto& record){return record.second==tank;});
        bf::demand(registered!=network.objects().end(),"No network identity for the displayed tank");
        const auto id=registered->first;
        auto frame=[&](NSString* suffix){
            world->updateLocalInfantryView(1.f/60);
            auto path=[output.stringByDeletingPathExtension stringByAppendingString:suffix];
            [renderer snapshot:path width:1280 height:900 worldOnly:YES];
            return [NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:path]];
        };
        bf::trackfixture::drive(*world,id,3071,2457);world->predict(1000.f/30);
        bf::demand(waitFor([&]{
            bool posed=false;
            world->visitMeshes([&](bf::ObjectNode& node,const bf::StandardMeshInstance& mesh){
                if(&node.root()==tank&&mesh.hasChildBonePose)posed=true;
            },true);
            return posed;
        }),"Near view of server-announced Sherman did not select a posed track");
        auto trackBuffers=[&]{
            std::map<const bf::StandardMeshInstance*,decltype(moving.front().batches.front().vertices)> drawn;
            world->visitMeshes([&](bf::ObjectNode& node,const bf::StandardMeshInstance& mesh){
                if(&node.root()!=tank||!mesh.hasChildBonePose)return;
                const auto found=renderer->remoteSkinDraws.find(mesh.skinnedMesh);
                if(found==renderer->remoteSkinDraws.end()||found->second.draw.batches.empty())return;
                if(auto buffer=found->second.draw.batches.front().vertices)drawn.emplace(&mesh,buffer);
            },true);
            return drawn;
        };
        auto t1=frame(@"-tread-first.png");
        const auto firstBuffers=trackBuffers();
        auto t2=frame(@"-tread-next.png");
        const auto nextBuffers=trackBuffers();
        bf::demand(!firstBuffers.empty()&&firstBuffers.size()==nextBuffers.size()&&
            std::all_of(firstBuffers.begin(),firstBuffers.end(),[&](const auto& drawn){
                auto next=nextBuffers.find(drawn.first);
                return next!=nextBuffers.end()&&next->second!=drawn.second;
            }),"The visible tank did not publish new track buffers after movement");
        const auto tracks=nextBuffers.size();
        auto repeatPath=[output.stringByDeletingPathExtension stringByAppendingString:@"-tread-unchanged.png"];
        [renderer snapshot:repeatPath width:1280 height:900 worldOnly:YES];
        auto repeat=[NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:repeatPath]];
        bf::demand(nextBuffers==trackBuffers(),"An identical presentation changed the visible tank's track buffers");
        size_t changedPixels=0;
        for(NSInteger y=0;y<t1.pixelsHigh;++y)for(NSInteger x=0;x<t1.pixelsWide;++x){
            const auto* a=t1.bitmapData+y*t1.bytesPerRow+4*x;
            const auto* b=t2.bitmapData+y*t2.bytesPerRow+4*x;
            bf::demand(std::memcmp(b,repeat.bitmapData+y*repeat.bytesPerRow+4*x,3)==0,
                "Tank readback changed without a new presentation frame");
            if(std::abs(int(a[0])-b[0])+std::abs(int(a[1])-b[1])+std::abs(int(a[2])-b[2])>12)++changedPixels;
        }
        bf::demand(changedPixels>30,"Replicated engine motion did not change the visible tread pixels");
        std::cout<<"Consecutive track frames changed "<<changedPixels<<" pixels without advancing the hull"<<std::endl;
        if(std::getenv("OPENBF42_AUDIT_REMOTE_WHEELS174")){
            auto* chassis=world->simpleOwner(*tank)->dynamicPhysics();
            bf::demand(chassis,"Displayed tank has no native chassis");
            const auto savedHull=tank->worldTransform();const auto savedVelocity=chassis->linear.velocity;
            world->updateVehicleSprings(1.f/30);
            float offset=-INFINITY;
            bf::CollisionTraversalContext ctx;
            world->visitMeshes([&](bf::ObjectNode& n,const bf::StandardMeshInstance&){
                if(&n.root()!=tank)return;auto* part=world->simpleOwner(n);
                if(!part||!part->spring()||!part->dynamicResponse())return;
                auto* source=part->dynamicResponse()->cache.getVertices(0,ctx);
                auto* points=source&&source->selectedVertices?source->selectedVertices():nullptr;
                if(!points)return;
                for(const auto& v:*points){
                    const auto pt=simd_mul(n.worldTransform(),simd_make_float4(v.position,1)).xyz;
                    offset=std::max(offset,renderer->terrain.facetedCollisionSurfaceAt(pt.x,pt.z).height-pt.y);
                }
            },true);
            bf::demand(std::isfinite(offset),"Displayed tank has no authored wheel contact geometry");
            auto grounded=savedHull;grounded.columns[3].y+=offset-.20f;
            tank->setRootAbsoluteTransformation(grounded);chassis->linear.velocity=savedHull.columns[2].xyz*6.f;
            auto wheelFrame=[&](NSString* suffix){
                auto path=[output.stringByDeletingPathExtension stringByAppendingString:suffix];
                [renderer snapshot:path width:1280 height:900 worldOnly:YES];
                return [NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:path]];
            };
            auto tick=[&]{world->updateVehicleSprings(1.f/30);world->solveVehicleWheels();};
            tick();auto a=wheelFrame(@"-wheel-first.png");tick();auto b=wheelFrame(@"-wheel-next.png");
            auto repeat=wheelFrame(@"-wheel-unchanged.png");size_t changed=0;
            for(NSInteger y=0;y<a.pixelsHigh;++y)for(NSInteger x=0;x<a.pixelsWide;++x){
                const auto* pa=a.bitmapData+y*a.bytesPerRow+4*x;const auto* pb=b.bitmapData+y*b.bytesPerRow+4*x;
                bf::demand(!std::memcmp(pb,repeat.bitmapData+y*repeat.bytesPerRow+4*x,3),"Parked presentation changed between repeated wheel readbacks");
                if(std::abs(int(pa[0])-pb[0])+std::abs(int(pa[1])-pb[1])+std::abs(int(pa[2])-pb[2])>12)++changed;
            }
            bf::demand(changed>30,"Contact-driven wheel spin failed to change the rendered wheel pixels");
            std::cout<<"Consecutive wheel physics changed "<<changed<<" pixels with fixed hull and track shader"<<std::endl;
            if(std::getenv("OPENBF42_AUDIT_MOTION_FX180")){
                auto previous=std::move(renderer->particles);
                renderer->particles=std::make_unique<bf::ParticleScene>(renderer->particleEffects,497);
                renderer->particles->setWaterLevel(renderer->terrain.waterLevel);
                bf::RemoteVehicleEffects180 effects;
                for(const auto& registered:renderer->remoteLevel->worldObjects().updateObjects()){
                    auto* node=registered.second;
                    if(node->templateClass==0x9481 && &node->root()==tank)world->simpleOwner(*node)->spring()->contacts={};
                }
                for(int i=0;i<35;++i){
                    tick();
                    effects.update(renderer->remoteLevel->worldObjects(),[&](bf::ObjectNode& node){return world->simpleOwner(node);},*renderer->particles);
                    renderer->particles->update(1.f/30,bf::Player::gravity);
                    renderer->particles->sprites(*renderer->snapshotCamera);
                }
                bf::demand(renderer->particles->activeParticles()>0,"No moving tank particles at the remote camera");
                auto dusty=wheelFrame(@"-moving-tank-dust.png");
                renderer->particles.reset();auto clean=wheelFrame(@"-moving-tank-control.png");
                const auto dustPixels=pixelDifference(dusty,clean);
                const bool landingCraft=std::getenv("OPENBF42_AUDIT_LANDING_STREAK180");
                bf::ObjectNode* boat=nullptr;bf::ObjectNode* gate=nullptr;
                for(auto& entry:renderer->remoteLevel->worldObjects().updateObjects()){
                    auto* node=entry.second;if(node->templateClass!=0x9474||!node->parent)continue;
                    auto* part=world->simpleOwner(*node);auto* hull=world->simpleOwner(node->root());
                    if(!part||!hull||!hull->pco()||!hull->dynamicPhysics()||!part->definition()->effect)continue;
                    const auto& d=*part->definition()->effect;
                    if(d.minimumDepth<0||d.maximumDepth<d.minimumDepth)continue;
                    if(bf::canonical(hull->definition()->name)!=(landingCraft?"lcvp":"hatsuzuki"))continue;
                    if(landingCraft&&bf::canonical(part->definition()->name)!="e_waterbacksmall")continue;
                    if(!boat||simd_distance(node->worldPosition(),node->root().worldPosition())>simd_distance(gate->worldPosition(),boat->worldPosition())){
                        boat=&node->root();gate=node;
                    }
                }
                bf::demand(boat&&gate,"No server-announced hull with an authored water effect");
                const auto previousBoat=boat->worldTransform();auto hullPose=previousBoat;
                auto* body=world->simpleOwner(*boat)->dynamicPhysics();const auto oldSpeed=body->linear.velocity;
                const auto& depth=*world->simpleOwner(*gate)->definition()->effect;
                hullPose.columns[3].y+=renderer->terrain.waterLevel-gate->worldPosition().y-depth.minimumDepth
                    -std::min(.1f,depth.maximumDepth-depth.minimumDepth);
                const auto shipRecord=std::find_if(network.objects().begin(),network.objects().end(),[&](const auto& record){return record.second==boat;});
                bf::demand(shipRecord!=network.objects().end(),"Ship has no server network ID");
                const auto speed=hullPose.columns[2].xyz*7.f;
                const bf::trackfixture::AudioMotion underway{hullPose.columns[3].xyz,speed,nullptr,32768,1,true};
                bf::trackfixture::drive(*world,shipRecord->first,2048,2048,nullptr,0,{},&underway);
                bf::demand(!(boat->flags&1),"First normal ship update did not activate the server-announced hull");
                renderer->particles=std::make_unique<bf::ParticleScene>(renderer->particleEffects,497);
                renderer->particles->setWaterLevel(renderer->terrain.waterLevel);
                bf::RemoteVehicleEffects180 water;
                const auto tankCamera=renderer->snapshotCamera;
                bool streakVisible=false;
                for(int i=0;i<(landingCraft?120:40);++i){
                    hullPose.columns[3].xyz+=body->linear.velocity/30.f;boat->setRootAbsoluteTransformation(hullPose);
                    const bf::V3 focus=gate->worldPosition();
                    renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(focus+hullPose.columns[0].xyz*9.f-hullPose.columns[2].xyz*12.f+bf::V3{0,7,0},focus));
                    water.update(renderer->remoteLevel->worldObjects(),[&](bf::ObjectNode& n){return &n.root()==boat?world->simpleOwner(n):nullptr;},*renderer->particles);
                    renderer->particles->update(1.f/30,bf::Player::gravity);renderer->particles->sprites(*renderer->snapshotCamera);
                    if(landingCraft){
                        for(const auto& mesh:renderer->particles->meshes()){
                            if(mesh.mesh!="standardmesh/watermesh_streak_m1.sm"||mesh.alpha<130||mesh.scale.x<22)continue;
                            const auto& bounds=renderer->particleEffects.meshes.at(mesh.mesh).bounds;
                            const auto center=(bounds.minimum+bounds.maximum)*.5f*mesh.scale;
                            const bf::V3 target=(mesh.world*simd_make_float4(center,1)).xyz;
                            const auto eye=target+hullPose.columns[0].xyz*6.f-hullPose.columns[2].xyz*8.f+bf::V3{0,14,0};
                            for(const auto& batch:renderer->particleMeshBatches.at(mesh.mesh))
                                std::cout<<"Rear streak draw at step "<<i<<", target "<<target.x<<"/"<<target.y<<"/"<<target.z<<", hull "<<boat->worldPosition().x<<"/"<<boat->worldPosition().y<<"/"<<boat->worldPosition().z<<", scale "<<mesh.scale.x<<" / alpha "<<unsigned(mesh.alpha)<<", indices "<<batch.count<<", transparent "<<batch.transparent<<", additive "<<batch.additive<<", alpha ref "<<batch.alphaTestRef<<", twosided "<<batch.twoSided<<", texture "<<batch.texture.width<<"x"<<batch.texture.height<<std::endl;
                            renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,target));streakVisible=true;break;
                        }
                        if(streakVisible)break;
                    }
                }
                bf::demand(!landingCraft||streakVisible,"No newly emitted rear-streak mesh reached the remote draw list");
                bf::demand(renderer->particles->activeParticles()>0,"Active ship emitted no motion particles");
                auto wake=wheelFrame(@"-moving-hull-wake.png");
                if(landingCraft){
                    auto& streak=renderer->particleMeshBatches.at("standardmesh/watermesh_streak_m1.sm");
                    auto saved=std::move(streak);streak.clear();
                    const auto streakPixels=pixelDifference(wake,wheelFrame(@"-moving-hull-without-rear-streak.png"));
                    streak=std::move(saved);
                    std::cout<<"Remote landing craft rear streak changed "<<streakPixels<<" Metal pixels"<<std::endl;
                    bf::demand(streakPixels>20,"Rear streak was invisible beside the other landing craft effects");
                }
                renderer->particles.reset();
                const auto wakePixels=pixelDifference(wake,wheelFrame(@"-moving-hull-control.png"));
                std::cout<<"Remote "<<world->simpleOwner(*boat)->definition()->name<<" wake changed "<<wakePixels<<" Metal pixels"<<std::endl;
                bf::demand(wakePixels>20,"Moving hull wake did not reach the Metal readback");
                boat->setRootAbsoluteTransformation(previousBoat);body->linear.velocity=oldSpeed;renderer->snapshotCamera=tankCamera;
                renderer->particles=std::move(previous);
                std::cout<<"Remote tank dust changed "<<dustPixels<<" Metal pixels"<<std::endl;
                bf::demand(dustPixels>20,"Moving tank dust did not reach the Metal readback");
            }
            tank->setRootAbsoluteTransformation(savedHull);chassis->linear.velocity=savedVelocity;
        }
        const bool menuVisible=renderer->spawnMenu.visible;
        renderer->spawnMenu.visible=false;
        [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-scenery-tracks.png"] width:1280 height:900];
        renderer->spawnMenu.visible=menuVisible;
        bf::demand(moving.front().revision==instance.poseRevision&&moving.front().batches.front().vertices!=initialBuffer,
            "Radar pose change did not reach its Metal geometry");
        std::array<bf::ObjectNode*,2> axes{};
        for(auto* receiver:world->simpleOwner(*tank)->pco()->inputObjects){
            auto* definition=world->simpleOwner(*receiver)->definition()->rotational.get();
            if(receiver->templateClass!=0x947d||!definition)continue;
            for(unsigned i=0;i<2;++i)
                if(!axes[i]&&definition->input[i]!=55&&definition->maximumSpeed[i]!=0)axes[i]=receiver;
        }
        bf::demand(axes[0]&&axes[1],"Server-announced Sherman lacks an authored turret and barrel");
        auto aim=[&](unsigned tick,uint16_t yaw,uint16_t pitch){
            bf::net::NetworkGhostBatch update;update.simulationFrame=tick;
            update.records.push_back({bf::net::NetworkGhostRecord::Action::Update,id,true,bf::turretfixture::angles(*world,id,axes,yaw,pitch)});
            world->applyGhosts(update);
        };
        auto turretImage=[&](NSString* suffix){
            auto path=[output.stringByDeletingPathExtension stringByAppendingString:suffix];
            [renderer snapshot:path width:1280 height:900 worldOnly:YES];
            return [NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:path]];
        };

        aim(40,32768,32768);world->beginClientFrame(0,1,0,{});
        auto firstTurret=turretImage(@"-turret-start.png");
        world->beginClientFrame(0,1,.5,[&]{aim(46,43690,30100);});
        auto middleTurret=turretImage(@"-turret-half.png");
        world->beginClientFrame(0,1,0,{});
        auto lastTurret=turretImage(@"-turret-end.png");
        const auto firstHalf=pixelDifference(firstTurret,middleTurret),secondHalf=pixelDifference(middleTurret,lastTurret);
        bf::demand(firstHalf>30&&secondHalf>30&&pixelDifference(firstTurret,lastTurret)>30,
            "The displayed tank turret skipped its intermediate pose");
        bf::demand(pixelDifference(lastTurret,turretImage(@"-turret-unchanged.png"))==0&&nextBuffers==trackBuffers(),
            "Repeating the turret frame changed the scene or advanced the tracks");
        std::cout<<"Replicated turret changed "<<firstHalf<<" then "<<secondHalf<<" pixels across a single input interval"<<std::endl;
        if(std::getenv("OPENBF42_AUDIT_PRESENTATION173")){
            const auto* armor=world->simpleOwner(*tank)->armor();
            bf::demand(armor&&armor->effects&&armor->effects->count(50)&&armor->effects->count(12),
                "Sherman fixture lacks installed smoke and fire stages");
            auto setHealth=[&](unsigned hp){bf::trackfixture::drive(*world,id,0,0,nullptr,0,hp);};
            auto activeSprite=[&](const std::string& texture){
                auto sprites=renderer->particles->sprites(*renderer->snapshotCamera);
                return std::any_of(sprites.begin(),sprites.end(),[&](const auto& s){
                    return s.texture==texture&&simd_distance(s.center,tank->worldPosition())<10;
                });
            };
            for(auto hp:{50u,12u}){
                setHealth(hp);
                const auto texture=hp==50?"texture/e_muzs2_i":"texture/e_fire256";
                const bool visible=waitFor([&]{return armor->playingStage==&armor->effects->at(hp)&&activeSprite(texture);});
                if(!visible){
                    std::cout<<"Armor sample: hp="<<armor->state.hitpoints<<" flags="<<tank->flags<<" handles="<<armor->playingParticles.size()
                        <<" matchingStage="<<(armor->playingStage==&armor->effects->at(hp))<<" emitters="<<renderer->particles->activeEmitters()
                        <<" particles="<<renderer->particles->activeParticles()<<" issue="<<renderer->particleProblem<<std::endl;
                    std::map<std::string,float> textures;
                    for(const auto& sprite:renderer->particles->sprites(*renderer->snapshotCamera)){
                        auto distance=simd_distance(sprite.center,tank->worldPosition());
                        auto [it,added]=textures.emplace(sprite.texture,distance);if(!added)it->second=std::min(distance,it->second);
                    }
                    for(const auto& entry:textures)std::cout<<"Armor sprite "<<entry.first<<" distance="<<entry.second<<std::endl;
                }
                bf::demand(visible,"Server-announced tank did not emit its authored damage stage");
                auto name=hp==50?@"-tank-smoke":@"-tank-fire";
                auto png=[[output.stringByDeletingPathExtension stringByAppendingString:name] stringByAppendingString:@".png"];
                [renderer snapshot:png width:960 height:640 worldOnly:YES];
                auto hidden=[png.stringByDeletingPathExtension stringByAppendingString:@"-hidden.png"];
                auto saved=std::move(renderer->particles);
                [renderer snapshot:hidden width:960 height:640 worldOnly:YES];renderer->particles=std::move(saved);
                auto a=[NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:png]];
                auto b=[NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:hidden]];
                size_t changed=0;
                for(NSInteger y=0;y<a.pixelsHigh;++y)for(NSInteger x=0;x<a.pixelsWide;++x){
                    const auto* u=a.bitmapData+y*a.bytesPerRow+x*4;const auto* v=b.bitmapData+y*b.bytesPerRow+x*4;
                    if(std::abs(int(u[0])-v[0])+std::abs(int(u[1])-v[1])+std::abs(int(u[2])-v[2])>6)++changed;
                }
                bf::demand(changed>0,"Burning vehicle particles did not reach the Metal color buffer");
                std::cout<<"Replicated Sherman HP "<<hp<<" rendered "<<texture<<" ("<<changed<<" changed pixels)"<<std::endl;
            }
            setHealth(100);
            bf::demand(waitFor([&]{return armor->state.hitpoints==100&&armor->playingParticles.empty();}),
                "Repair did not switch off the vehicle's former damage emitters");
        }
        renderer->snapshotCamera=previousCamera;
        bf::demand(tracks>0,"Wake fixture did not draw a replicated vehicle track");
        std::cout<<"Remote animated scenery revision="<<instance.poseRevision<<" Metal track draws="<<tracks<<std::endl;
    }
    const bf::KitNetworkable152* droppedKit=nullptr;
    if(const auto* fixture=std::getenv("OPENBF42_AUDIT_DROPPED_KIT167")){
        const auto* descriptor=world->network().descriptors().at(61800);
        droppedKit=dynamic_cast<const bf::KitNetworkable152*>(descriptor->rootNetworkable().vehiclePart());
        bf::demand(droppedKit&&droppedKit->state().field0c&&droppedKit->item().ownerId==37,
            "Initial kit team record did not update the live dropped kit");
        bool matches=false;
        world->visitObjects([&](bf::ObjectNode& object,const bf::ObjectTemplateDeclaration& type){
            if(&object==droppedKit->object())matches=type.id()==std::stoul(fixture)&&bool(type.kit);
        });
        bf::demand(matches,"Dropped kit lost its server-announced template");
        std::cout<<"Remote dropped kit: received=2 team="<<droppedKit->item().team<<" owner="<<droppedKit->item().ownerId<<std::endl;
    }
    if(std::getenv("OPENBF42_AUDIT_JEEP162")){
        for(const auto& [id,descriptor]:world->network().descriptors()){
            const auto* simple=descriptor->rootNetworkable().simpleObject();
            const auto* armor=simple?simple->directArmor():nullptr;
            if(!armor)continue;
            std::cout<<"Remote parked armor: "<<id<<' '<<armor->hitpoints<<' '<<armor->critical<<' '<<armor->destroyed<<'\n';
        }
    }
    const auto* poolTemplate=std::getenv("OPENBF42_AUDIT_PROJECTILES163");
    if(poolTemplate){
        for(uint16_t id=61900;id<61904;++id){
            const auto* component=world->network().descriptors().at(id)->rootNetworkable().projectile();
            bf::demand(component&&component->networkId()==id&&component->state().field0c&&!component->active(),
                "Announced projectile slot did not retain its initial dormant state");
            bool matches=false;
            world->visitObjects([&](bf::ObjectNode& object,const bf::ObjectTemplateDeclaration& type){
                if(&object==component->object())matches=type.id()==std::stoul(poolTemplate);
            });
            bf::demand(matches,"Projectile pool did not use the server's installed template");
        }
    }
    const auto team=renderer->remoteLevel->menuPlayer().team;
    const auto groups=renderer->remoteLevel->spawnGroups();
    auto group=std::find_if(groups.begin(),groups.end(),[&](const auto& row){
        return row.id&&row.team==team&&row.active&&(row.position.x!=0||row.position.z!=0);
    });
    bf::demand(group!=groups.end(),"Server did not place an active friendly deployment marker");
    const auto marker=renderer->spawnMap.mapToScreen(renderer->spawnMap.worldToMap(group->position));
    [renderer menuClick:marker button:1];
    bf::demand(renderer->spawnMenu.chosenGroup==group->id,"Deployment map click selected the wrong spawn group");
    const auto menu=[renderer menuFrame];
    if(menu.buttons.empty()){
        const auto reason=deploymentBridge->error(deploymentGeneration);
        throw std::runtime_error("No deployment controls after selecting the spawn point. "+
            (reason.empty()?std::string("menu visible=")+std::to_string(renderer->spawnMenu.visible)+
                " panel ready="+std::to_string(renderer->spawnMap.panelReady())+
                " world ready="+std::to_string(renderer->remoteLevel->menuStateReady()):reason));
    }
    const char* kitTemplate=std::getenv("OPENBF42_AUDIT_KIT161");
    auto chooseClass=[&](const bf::SpawnMenuFrame& page,int slot){
        auto kit=std::find_if(page.buttons.begin(),page.buttons.end(),[&](const auto& button){return button.selectedKit==slot;});
        bf::demand(kit!=page.buttons.end(),"Deployment screen did not present the requested team kit");
        auto kitBox=kit->rectangle;
        [renderer menuClick:bf::V2{kitBox[0]+kitBox[2]*.5f,kitBox[1]+kitBox[3]*.5f} button:1];
    };
    if(kitTemplate){
        const char* slot=std::getenv("OPENBF42_AUDIT_KIT_SLOT");
        chooseClass(menu,slot?std::stoi(slot):0);
    }
    auto deploy=std::find_if(menu.buttons.begin(),menu.buttons.end(),[](const auto& button){return button.action=="Kit/DoneSpawnInterface";});
    bf::demand(deploy!=menu.buttons.end(),"Remote deployment screen has no Done button");
    [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-deployment.png"] width:1280 height:900];
    auto box=deploy->rectangle;
    [renderer menuClick:bf::V2{box[0]+box[2]*.5f,box[1]+box[3]*.5f} button:1];
    bf::demand(!renderer->spawnMenu.visible&&renderer->spawnMenu.submittedGroup==group->id,"Deployment button did not submit the selected group");
    bf::demand(waitFor([&]{return world->localPlayer()->alive()&&world->controlMap()==bf::RemoteControlMap::Infantry;}),
        "Peer did not grant first-person infantry control after the deployment request");
    if(const char* station=std::getenv("OPENBF42_AUDIT_ATTACHED_CAMERA")){
        auto* vehicle=world->network().objects().at(uint16_t(std::stoul(station)));
        bf::demand(waitFor([&]{
            auto* peer=world->player(39);
            auto* camera=peer?peer->controlState().defaultCamera.value_or(nullptr):nullptr;
            return camera&&camera->parent && &camera->root()==vehicle;
        }),"The server did not seat the peer with its independently owned camera");
        [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-peer-seated.png"] width:1280 height:900];
        std::cout<<"Remote vehicle drawn while its passenger remains in the personal camera"<<std::endl;
    }
    if(std::getenv("OPENBF42_AUDIT_SCOREBOARD_BOT_KIT")){
        const std::string icon="Debriefing/classes/class_bot_medic_16x16.tga";
        bf::demand(waitFor([&]{
            const auto* bot=world->player(39);
            return bot&&bot->isAi()&&bot->alive()&&bot->identity().defaultVehicle()&&
                world->soldierLife(*bot->identity().defaultVehicle())->kitId==3;
        }),"Remote heavy assault bot did not receive its scoreboard class");
        [self recordDeviceInput:"IDKey_Tab" down:YES];
        const auto page=[renderer scoreboardFrame];
        bf::demand(renderer->scoreboardHeld&&std::any_of(page.draws.begin(),page.draws.end(),
            [&](const auto& draw){return draw.texture==icon;}),"Scoreboard did not request the live bot's class icon");
        // Exercise the first dynamically selected row even on mods that also preload it.
        renderer->menuTextures.erase(icon);
        [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-bot-scoreboard.png"] width:1280 height:900];
        const auto texture=renderer->menuTextures.find(icon);
        bf::demand(texture!=renderer->menuTextures.end()&&texture->second&&texture->second.width==16&&texture->second.height==16,
            "Remote scoreboard did not render the archived 16 x 16 class picture");
        [self recordDeviceInput:"IDKey_Tab" down:NO];
        std::cout<<"PASS remote bot class slot 3, Tab scoreboard and cold-loaded 16 x 16 icon"<<std::endl;
    }
    if(std::getenv("OPENBF42_AUDIT_ROUND_RESULTS")){
        bf::demand(waitFor([&]{return renderer->remoteResultsActive&&renderer->remoteLevel->scores().victoryType()==3;}),
            "Deployed client did not enter the server's results");
        const auto heading=bf::menuUTF8(renderer->lexicon.at("DEBRIEFING_TOTAL_VICTORY"));
        const auto name=world->localPlayer()->identity().name();
        auto summary=[renderer remoteResultsFrame];
        auto hasText=[&](const std::string& text){
            return std::any_of(summary.draws.begin(),summary.draws.end(),[&](const auto& row){return row.text==text;});
        };
        bf::demand(!renderer->mouseCaptured&&!renderer->spawnMenu.visible&&!renderer->remoteResultsScoreboard&&
            hasText(heading)&&hasText(name)&&hasText("77"),"Multiplayer debriefing lost its winner, score, or player");
        [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-results.png"] width:1280 height:900];
        [renderer menuEnter];[self recordDeviceInput:"IDKey_W" down:YES];
        bf::demand(renderer->deviceHeld.empty()&&!renderer->spawnMenu.visible,"Result screen leaked a gameplay control");
        bf::demand(waitFor([&]{return renderer->remoteResultsScoreboard;},10),"Multiplayer debriefing did not advance to the scoreboard");
        [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-end-scoreboard.png"] width:1280 height:900];
        [self recordDeviceInput:"IDKey_Tab" down:YES];[self recordDeviceInput:"IDKey_Tab" down:NO];
        bf::demand(!renderer->remoteResultsScoreboard&&renderer->remoteResultsToggled,"Scoreboard binding did not restore results");
        auto next=std::chrono::steady_clock::now()+std::chrono::seconds(60);
        while(std::chrono::steady_clock::now()<next&&!(frontMenu&&frontLevelReady&&frontNext&&frontNext!=renderer))advance();
        bf::demand(frontMenu&&frontLevelReady&&frontNext&&frontNext!=renderer&&!frontNext->remoteResultsActive&&
            !frontNext->remoteResultsToggled,"Server rotation reused the finished match's results");
        // The level loader finishes on the main thread; the worker sends the receipt,
        // then the second peer closes normally after receiving it.
        while(frontServerConnecting&&std::chrono::steady_clock::now()<next)advance();
        bf::demand(!frontServerConnecting&&frontRemoteLoad&&frontRemoteLoad->contentChecksum.has_value(),
            "Next round did not finish its authenticated content exchange");
        [self leaveFrontPage];
        std::cout<<"PASS deployed multiplayer results and fresh next map"<<std::endl;
        return;
    }
    if(droppedKit){
        bf::demand(waitFor([&]{return droppedKit->item().ownerId==-1;}),"Later kit team record was not applied");
        std::cout<<"Remote dropped kit: received=-1 team="<<droppedKit->item().team<<" owner="<<droppedKit->item().ownerId<<std::endl;
    }
    auto* player=world->localPlayer();auto* soldier=player->identity().defaultVehicle();auto* station=player->controlState().selectedCamera;
#include "../tools/viewer_remote_radar180.inc"
    if(poolTemplate){
        auto* launched=world->network().descriptors().at(61901)->rootNetworkable().projectile();
        bf::demand(waitFor([&]{return launched->active();}),"Server's launch did not activate its pooled grenade");
        const auto slot=launched->state().baselineIndex;
        const auto spawn=soldier->worldPosition();
        const bf::V3 received{launched->baseline().readFloat(slot,4),launched->baseline().readFloat(slot,8),launched->baseline().readFloat(slot,12)};
        bf::demand(simd::distance(received,spawn+bf::V3{0,5,8})<.01f,"Grenade launch position differs from the peer");
        for(uint16_t id:{61900,61902,61903})
            bf::demand(!world->network().descriptors().at(id)->rootNetworkable().projectile()->active(),
                "Launching one pooled grenade activated another slot");
    }
    const auto teamScore=[renderer remoteScoreFrame];
    const bool captureScores=renderer->remoteLevel->runtime().content().level.gamePlayMode==1;
    const std::array<std::string,2> expectedTotals=captureScores?std::array<std::string,2>{"1","3"}:std::array<std::string,2>{"214","217"};
    for(const auto& number:expectedTotals)
        bf::demand(std::any_of(teamScore.draws.begin(),teamScore.draws.end(),[&](const auto& d){
            return d.kind==bf::SpawnMenuDraw::Kind::Text&&d.text==number;}),
            "Remote scoreboard ghost did not reach the on-screen team totals");
    const auto& announced=world->network().objects();
    const auto assigned=announced.find(62038);
    bool installedSoldier=false;
    world->visitObjects([&](bf::ObjectNode& object,const bf::ObjectTemplateDeclaration& type){
        if(&object==soldier)installedSoldier=type.id()==definition&&bool(type.soldierSkeleton);
    });
    bf::M4 view;
    bf::demand(assigned!=announced.end()&&assigned->second==soldier&&station&&station!=soldier&&&station->root()==soldier&&
        installedSoldier&&world->soldierLife(*soldier)&&world->soldierLife(*soldier)->firstPerson&&
        world->cameraTransform(view),"Assigned soldier or its original first-person camera did not reach the renderer");
    auto forwardKey=[&](bool down){
        auto event=[NSEvent keyEventWithType:down?NSEventTypeKeyDown:NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0
            timestamp:0 windowNumber:self.window.windowNumber context:nil characters:@"w" charactersIgnoringModifiers:@"w" isARepeat:NO keyCode:13];
        if(down)[self keyDown:event];else [self keyUp:event];
    };
    auto receivedSoldierPosition=[&](uint16_t id){
        const auto* component=world->network().descriptors().at(id)->rootNetworkable().soldier();
        bf::demand(component,"Peer soldier has no received position sample");
        const auto position=component->controlBaseline().position;
        return bf::V3{position[0],position[1],position[2]};
    };
    auto followsSoldier=[&](bf::ObjectNode& body,bf::M4& pose){
        const auto* life=world->soldierLife(body);auto* camera=player->controlState().selectedCamera;
        if(!life||!camera||camera->parent!=&body||!world->cameraTransform(pose))return false;
        const auto eye=bf::SoldierLook{life->verticalLook,life->horizontalLook}.cameraRelative(camera->relativeTransform().columns[3].xyz);
        const auto expected=bf::originalMatrixMultiply(life->cameraShakeTransform,bf::originalMatrixMultiply(eye,body.worldTransform()));
        return simd_distance(pose.columns[3],expected.columns[3])<.002f;
    };
    if(kitTemplate){
        const auto* life=world->soldierLife(*soldier);
        bool equipped=false;
        world->visitObjects([&](bf::ObjectNode& object,const bf::ObjectTemplateDeclaration& type){
            if(&object==life->equippedKit)equipped=type.id()==std::stoul(kitTemplate)&&bool(type.kit);
        });
        bf::HudView hud;bf::demand(equipped&&world->bindLocalHud(hud)&&hud.hasSoldierWeapon,
            "Assigned kit did not transfer its authored weapon and ammunition to the deployed soldier");
        bf::demand(world->environmentSoundEnabled()==true,"The deployed infantry camera did not enable environment audio");
        if(bf::canonical(renderer->terrain.name)=="wake"){
            bf::demand(!renderer->scene.environmentSoundScripts.empty()&&renderer->vehicleAudio,
                "Wake deployment lost its environment sound definition or output");
            const auto& path=renderer->scene.environmentSoundScripts.back();
            bf::demand(waitFor([&]{
                auto sources=renderer->vehicleAudio->audibleGameplaySources();
                return std::any_of(sources.begin(),sources.end(),[&](const auto& s){return s.performance==path;});
            }),"The remote sound output did not play Wake's authored environment performance");
            std::cout<<"Remote environment audio: "<<path<<std::endl;
        }
        if(std::getenv("OPENBF42_AUDIT_REMOTE_DESERTION181")){
            bf::demand(renderer->vehicleAudio&&renderer->remoteCombatWarning.allowed==7,"Peer's custom desertion grace period was lost");
            const float initialHealth=renderer->remoteHud.soldierHitPoints;
            const auto warning=[&]{return [renderer combatWarningFrame:renderer->remoteCombatWarning.countdown() alive:true];};
            auto update=[&](int elapsed){
                bf::demand(renderer->remoteChatOutbox.enqueue(false,"outside "+std::to_string(elapsed)),"Could not request fixture ghost");
                bf::demand(waitFor([&]{return renderer->remoteCombatWarning.elapsed==elapsed;}),"Local player's outside timer did not receive the peer update");
            };
            auto sample=[&]{
                for(const auto& voice:renderer->vehicleAudio->audibleGameplaySources())if(voice.owner==(uint64_t(4)<<60)&&voice.patch==4&&
                    voice.recording.find("warningdesertersshot")!=std::string::npos&&voice.cursor>0)return voice.recording;
                return std::string{};
            };
            bf::demand(warning().draws.empty()&&renderer->outsideWarningArmed,"Desertion HUD visible before server countdown");
            update(1);
            auto frame=warning();bf::demand(frame.draws.size()==3&&std::any_of(frame.draws.begin(),frame.draws.end(),
                [](const auto& draw){return draw.text=="6";}),"Desertion panel did not display the server's remaining six seconds");
            bf::demand(waitFor([&]{return !sample().empty();}),"Server's warning did not play an installed desertion voice through AudioQueue");
            const auto recording=sample();
            auto visiblePath=[output.stringByDeletingPathExtension stringByAppendingString:@"-desertion.png"];
            [renderer snapshot:visiblePath width:1280 height:900];
            const auto snapshot=renderer->remoteCombatWarning;renderer->remoteCombatWarning.elapsed=0;
            auto hiddenPath=[output.stringByDeletingPathExtension stringByAppendingString:@"-desertion-hidden.png"];
            [renderer snapshot:hiddenPath width:1280 height:900];renderer->remoteCombatWarning=snapshot;
            auto image=[NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:visiblePath]];
            auto base=[NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:hiddenPath]];
            bf::demand(image&&base&&image.bitsPerPixel==32&&base.bitsPerPixel==32,"Missing desertion HUD readback");
            size_t changed=0;
            for(int y=255;y<355;++y)for(int x=490;x<892;++x){
                const auto* a=image.bitmapData+y*image.bytesPerRow+4*x;
                const auto* b=base.bitmapData+y*base.bytesPerRow+4*x;
                changed+=std::abs(int(a[0])-int(b[0]))+std::abs(int(a[1])-int(b[1]))+std::abs(int(a[2])-int(b[2]))>12;
            }
            bf::demand(changed>100,"Warning frame did not reach the Metal HUD");
            update(4);bf::demand(!renderer->outsideWarningArmed&&renderer->remoteCombatWarning.countdown()==3,"Partial timer rearmed the desertion voice");
            update(7);bf::demand(!renderer->outsideWarningArmed&&warning().draws.empty(),"Countdown panel remained visible at the damage threshold");
            bf::demand(renderer->remoteHud.soldierHitPoints==initialHealth,"Server countdown changed health without a damage update");
            update(0);bf::demand(renderer->outsideWarningArmed,"Returning inside did not rearm the warning");
            update(1);bf::demand(!renderer->outsideWarningArmed&&waitFor([&]{return !sample().empty();}),"Second excursion lost the warning voice");
            update(0);
            std::cout<<"Remote desertion: server grace=7 elapsed=1/4/7/0/1/0; native HUD changed "<<changed
                <<" pixels, AudioQueue played "<<recording<<", voice rearmed on return"<<std::endl;
        }
        if(std::getenv("OPENBF42_AUDIT_CANOPY180")){
            const auto prior=renderer->snapshotCamera;
            bf::checkRemoteCanopy180(*world,*soldier,[&](const char* stage,bf::ObjectNode& canopy){
                [renderer prepareRemoteModels];
                const auto aim=world->displayTransform(*canopy.parent).columns[3].xyz+bf::V3{0,6.7f,0};
                renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(aim+bf::V3{6,0,-23},aim));
                [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingFormat:@"-canopy-%s.png",stage] width:1280 height:900];
                if(std::string(stage)!="closed"){
                    const auto* mesh=world->simpleOwner(canopy)->geometryInstance();
                    auto draw=renderer->remoteSkinDraws.find(mesh->skinnedMesh);
                    bf::demand(draw!=renderer->remoteSkinDraws.end()&&draw->second.revision==mesh->skinnedMesh->revision(),
                        "Visible parachute did not submit the current skinned buffers to Metal");
                }
            });
            renderer->snapshotCamera=prior;
        }
        const auto before=receivedSoldierPosition(62038);
        // The headless audit owns no foreground mouse. Inject that adapter's
        // active/captured state, then use actual key events and the normal
        // installed binding/input/UDP path rather than writing player actions.
        bf::demand(mouseCaptureRequested,"Server possession failed to transfer input focus to the living soldier");
        const bool oldCapture=renderer->mouseCaptured,oldFocus=renderer->focused;
        renderer->focused=true;renderer->mouseCaptured=true;
        forwardKey(true);
        auto confirmed=[&]{return world->lastConfirmedInput()&&std::abs(receivedSoldierPosition(62038).z-before.z-1.5f)<.001f;};
        const bool received=waitFor(confirmed);
        forwardKey(false);renderer->mouseCaptured=oldCapture;renderer->focused=oldFocus;
        bf::demand(received,"Independent peer did not confirm the native forward movement input");
        const auto& projected=renderer->remoteInfantryView;
        bf::demand(projected.sampled&&projected.soldier==soldier&&life->field3c8<life->inventory.size()&&
            projected.weapon==life->inventory[life->field3c8]&&!renderer->remoteSkinDraws.empty(),
            "First-person draw did not use the installed soldier skin, active upper animation and equipped weapon");
        bf::M4 after;
        bf::demand(soldier->worldPosition().z>before.z&&followsSoldier(*soldier,after),
            "The first-person camera did not follow the corrected and predicted soldier");
        const auto hasChat=[&](const std::string& text){
            const auto& lines=renderer->conquestMessages.radioMessages();
            return std::any_of(lines.begin(),lines.end(),[&](const auto& row){return row.text==text;});
        };
        bf::demand(waitFor([&]{return hasChat("Loopback server chat")&&renderer->remoteServerMessage=="Loopback announcement";}),
            "Server chat fragments failed to reach the radio history or original server-message banner");
        auto type=[&](unsigned short key,NSString* characters){
            auto event=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0
                windowNumber:self.window.windowNumber context:nil characters:characters charactersIgnoringModifiers:characters isARepeat:NO keyCode:key];
            [self keyDown:event];
        };
        for(bool team:{false,true}){
            type(team?37:40,team?@"l":@"k");bf::demand(renderer->ingameChat.active(),"Bound key did not open the remote chat editor");
            type(0,team?@"allied test":@"global fragment test");type(36,@"\r");
            bf::demand(!renderer->ingameChat.active(),"Enter did not submit the remote chat");
        }
        bf::demand(waitFor([&]{return hasChat("Delivered");}),"Peer did not receive both complete native global and team messages");
        if(std::getenv("OPENBF42_AUDIT_FLAG_CHAT"))
            bf::demand(hearPatch(5,"radiomess.wav"),"Delivered remote chat failed to reach the radio crackle recording");
        const auto name=bf::menuByteStringUTF8(world->localPlayer()->identity().name());
        const auto radio=name+": "+bf::menuUTF8(renderer->lexicon.at("RADIO_ROGER"))+"!";
        const auto speech=name+": "+bf::menuUTF8(renderer->lexicon.at("RADIO_LOCAL_MEDIC"));
        const auto& radioRows=renderer->conquestMessages.radioMessages();
        const bool coordinateRadio=std::any_of(radioRows.begin(),radioRows.end(),[&](const auto& row){
            return !row.text.empty()&&row.text.front()=='['&&row.text.size()>=radio.size()&&
                row.text.compare(row.text.size()-radio.size(),radio.size(),radio)==0;
        });
        bf::demand(coordinateRadio&&hasChat(speech),"Server radio or local voice text did not reach the HUD before the following chat");
        bf::demand(waitFor([&]{return !renderer->remoteSounds->audibleSources(*soldier,23).empty();}),
            "Server local voice did not activate the speaking soldier's installed performance 23");
        bf::demand(renderer->remoteSounds->audibleSources(*soldier,16).empty(),
            "Deployed soldier played the high-fall loop while standing on land");
        bf::demand(waitFor([&]{
            if(!renderer->vehicleAudio)return false;
            const auto sources=renderer->vehicleAudio->audibleGameplaySources();
            return std::any_of(sources.begin(),sources.end(),[](const auto& source){
                return source.performance=="menu/menuradiosound.ssc"&&source.patch==0&&source.recording.find("roger")!=std::string::npos;
            });
        }),"Server radio failed to produce the listener's installed Roger recording");
        bf::demand(renderer->remoteVotes.active()&&renderer->remoteVotes.mapCounts()[0]==1,
            "Unsolicited map vote did not open while the soldier was deployed");
        type(26,@"7");
        bf::demand(waitFor([&]{return !renderer->remoteVotes.active()&&renderer->remoteVotes.mapCounts()[0]==2;}),
            "Server did not receive the configured map-vote response");
        renderer->focused=true;renderer->mouseCaptured=true;
        NSString* f1=[NSString stringWithFormat:@"%C",(unichar)NSF1FunctionKey];
        auto release=[&](unsigned short key,NSString* characters){
            [self keyUp:[NSEvent keyEventWithType:NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0 timestamp:0
                windowNumber:self.window.windowNumber context:nil characters:characters charactersIgnoringModifiers:characters isARepeat:NO keyCode:key]];
        };
        type(122,f1);
        bf::demand(waitFor([&]{return renderer->radioControls.category==1;}),"Remote F1 did not open the first radio category");
        release(122,f1);
        const auto releaseTick=renderer->radioInputTime;
        bf::demand(waitFor([&]{return renderer->radioInputTime>releaseTick;}),"Remote radio release was not sampled");
        type(122,f1);
        bf::demand(waitFor([&]{return renderer->radioControls.currentMessage==1&&renderer->radioControls.category==0;}),
            "Remote second F1 did not send Roger");
        release(122,f1);
        const auto& lastRadio=renderer->conquestMessages.radioMessages().back().text;
        bf::demand(lastRadio.size()>=radio.size()&&lastRadio.compare(lastRadio.size()-radio.size(),radio.size(),radio)==0,
            "F1 Roger waited for a server relay to appear in the local radio history");
        bf::demand(renderer->vehicleAudio&&renderer->vehicleAudio->outputGain()==1.f,"Deployed gameplay audio was muted");
        type(53,@"\x1b");
        bf::demand(frontMenu&&renderer->vehicleAudio->outputGain()==0.f,"Escape failed to mute the gameplay mixer");
        advance();
        bf::demand(frontServerConnecting&&renderer->vehicleAudio->outputGain()==0.f,"Menu lost its audio mute or its session");
        type(53,@"\x1b");
        bf::demand(!frontMenu&&frontServerConnecting&&renderer->vehicleAudio->outputGain()==1.f,"Resume did not restore live gameplay audio");
        std::cout<<"Remote Escape menu muted gameplay and resumed its live mixer"<<std::endl;
        std::cout<<"Remote map vote received, answered and concluded while deployed"<<std::endl;
        std::cout<<"Remote broadcast, positional soldier voice and following chat received"<<std::endl;
        std::cout<<"Remote global and team chat delivered"<<std::endl;
        bf::demand(waitFor([&]{return life->refillSoundElapsed>3.f;}),"Soldier refill sound timer never became eligible");
        renderer->focused=true;renderer->mouseCaptured=true;
        auto primary=[&](bool down){
            auto event=[NSEvent mouseEventWithType:down?NSEventTypeLeftMouseDown:NSEventTypeLeftMouseUp location:NSZeroPoint
                modifierFlags:0 timestamp:0 windowNumber:self.window.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1];
            if(down)[self mouseDown:event];else [self mouseUp:event];
        };
        if(std::getenv("OPENBF42_AUDIT_WEAPON_SELECTION171")){
            bf::demand(hud.activeWeapon==3&&hud.weaponIcons.size()>=3&&life->inventory.at(2),
                "Weapon chooser fixture requires the installed pistol and rifle slots");
            const auto beforeSelection=world->lastConfirmedInput();
            auto key=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0
                windowNumber:self.window.windowNumber context:nil characters:@"2" charactersIgnoringModifiers:@"2" isARepeat:NO keyCode:19];
            [self keyDown:key];
            [self keyUp:[NSEvent keyEventWithType:NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0 timestamp:0
                windowNumber:self.window.windowNumber context:nil characters:@"2" charactersIgnoringModifiers:@"2" isARepeat:NO keyCode:19]];
            bf::demand(waitFor([&]{return renderer->remoteHud.activeWeapon==2&&renderer->remoteInfantryView.weapon==life->inventory[2];}),
                "Number key failed to equip and draw the pistol");
            bf::demand(waitFor([&]{return world->lastConfirmedInput()!=beforeSelection;})&&
                life->field3c8==2&&renderer->remoteInfantryView.weapon==life->inventory[2],
                "An earlier server rifle correction undid the unacknowledged pistol selection");
            bf::demand(waitFor([&]{return !renderer->remoteHud.selectingWeapon;}),"Direct selection did not expire");
            auto wheel=CGEventCreateScrollWheelEvent(nullptr,kCGScrollEventUnitLine,1,1);
            auto scroll=[NSEvent eventWithCGEvent:wheel];CFRelease(wheel);[self scrollWheel:scroll];
            bf::demand(waitFor([&]{const auto& state=renderer->remoteHud;
                return state.selectingWeapon&&state.highlightedWeapon==3&&state.activeWeapon==2;}),
                "Scrolling failed to highlight the rifle while retaining the pistol");
            const auto menu=renderer->hudProfile.paint(renderer->remoteHud,renderer->kitProfile);
            const auto& icon=hud.weaponIcons.at(2);
            bf::demand(std::any_of(menu.draws.begin(),menu.draws.end(),[&](const auto& draw){
                return bf::canonical(draw.texture)==bf::canonical(icon);}),"Authored highlighted weapon icon did not reach HUD paint");
            [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-weapon-selection.png"] width:1280 height:900];
            // Confirm for one numbered input. Holding through the next input
            // would also fire and consume the peer's single hit response early.
            primary(true);
            [renderer updateRemoteMenu:1.f/30];
            primary(false);
            const bool changed=waitFor([&]{return renderer->remoteHud.activeWeapon==3&&
                renderer->remoteInfantryView.weapon==life->inventory[3]&&!renderer->remoteHud.selectingWeapon;});
            bf::demand(changed&&renderer->remoteHud.soldierAmmo.templateName==hud.soldierAmmo.templateName&&
                renderer->remoteHud.soldierAmmo.currentAmmo==hud.soldierAmmo.currentAmmo,
                "Confirming the chooser failed to restore the rifle, or fired its magazine");
            std::cout<<"Remote weapon selector: number equipped pistol, wheel highlighted rifle, click equipped rifle"<<std::endl;
        }
        if(std::getenv("OPENBF42_AUDIT_PRESENTATION173")){
            auto alternate=[&](bool down){
                auto mouse=CGEventCreateMouseEvent(nullptr,down?kCGEventRightMouseDown:kCGEventRightMouseUp,CGPointZero,kCGMouseButtonRight);
                bf::demand(mouse,"Could not create a right mouse event");auto e=[NSEvent eventWithCGEvent:mouse];CFRelease(mouse);
                bf::demand(e.buttonNumber==1,"Alternate mouse event has the wrong button");
                if(down)[self rightMouseDown:e];else [self rightMouseUp:e];
            };
            auto* rifle=life->inventory.at(life->field3c8);
            bf::WeaponZoomParameters zoom;
            world->visitObjects([&](bf::ObjectNode& object,const bf::ObjectTemplateDeclaration& type){
                if(&object==rifle&&type.firearms)zoom=type.firearms->hand.zoom;
            });
            bf::demand(zoom.fieldOfView>0&&zoom.fieldOfView!=renderer->startupWorldFieldOfView,"Zoom check needs an authored zoom rifle");
            // enableMessageLatches deliberately holds alternate until the first
            // released simulation sample after switching weapons.
            const auto idle=life->lastPredictedWeaponInput;
            bf::demand(idle&&waitFor([&]{return life->lastPredictedWeaponInput&&uint32_t(*life->lastPredictedWeaponInput-*idle)>=3;}),
                "Equipped rifle did not receive three released input ticks");
            alternate(true);
            bf::demand(renderer->deviceHeld.count("IDButton_1")&&renderer->gameplayBindings.sample("Infantry",renderer->deviceHeld,renderer->devicePresses,0,0).test(23),
                "Native right button did not feed infantry alternate fire");
            const bool aimed=waitFor([&]{return renderer->remoteInfantryView.worldFieldOfView==zoom.fieldOfView;});
            alternate(false);
            std::cout<<"Rifle sight: target="<<zoom.fieldOfView<<" view="<<renderer->remoteInfantryView.worldFieldOfView.value_or(-1)
                <<" scoped="<<renderer->remoteHud.scope.scopeIndex<<" expected="<<zoom.useScope<<" ammo="<<renderer->remoteHud.soldierAmmo.currentAmmo<<std::endl;
            bf::demand(aimed&&renderer->remoteHud.scope.scopeIndex==int(zoom.useScope),"Right click did not reach the original rifle FOV and scope");
            [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-aim.png"] width:1280 height:900];
            const auto unlatched=life->lastPredictedWeaponInput;
            bf::demand(waitFor([&]{return uint32_t(*life->lastPredictedWeaponInput-*unlatched)>=3;}),"Rifle did not receive the alternate-button release");
            alternate(true);
            const bool released=waitFor([&]{return renderer->remoteInfantryView.worldFieldOfView==renderer->startupWorldFieldOfView;});
            alternate(false);bf::demand(released&&!renderer->remoteHud.scope.scopeIndex,"Second right click did not restore normal view");

            const auto saved=soldier->worldTransform();
            auto swimmingControls=[&](float height){
                auto pose=saved;pose.columns[3].y=height;soldier->setRootAbsoluteTransformation(pose);
                bf::AiPlayerInput input;
                for(unsigned channel:{0u,3u,4u,12u}){input.enabled|=uint64_t(1)<<channel;input.values[channel]=1;}
                world->filterLocalInfantryInput(input);
                bf::demand(input.get(3)==1&&input.get(4)==1,"Water gate removed forward swimming or turning");
                return std::pair{input.get(0),input.test(12)};
            };
            const float water=renderer->terrain.waterLevel;
            bf::demand(swimmingControls(water-.5f)==std::pair{0.f,false}&&swimmingControls(water+2)==std::pair{1.f,true},
                "Numbered infantry input lost the swim restriction or suppressed dry-ground movement");
            soldier->setRootAbsoluteTransformation(saved);
            auto& indicators=renderer->remoteHud;
            bool ammo=false,heal=false;
            for(const auto& placed:renderer->scene.supplies){
                if((placed.definition.healthRate<=0||heal)&&(placed.definition.ammunition.empty()||ammo))continue;
                auto pose=saved;pose.columns[3]=placed.world.columns[3];soldier->setRootAbsoluteTransformation(pose);
                if(!world->bindLocalHud(indicators,&renderer->kitProfile))continue;
                const bool gotAmmo=indicators.nearAmmunition&&!ammo,gotHeal=indicators.nearHealing&&!heal;
                if(!gotAmmo&&!gotHeal)continue;
                const auto withIcons=renderer->hudProfile.paint(indicators,renderer->kitProfile);
                auto away=indicators;away.nearAmmunition=away.nearHealing=false;
                bf::demand(withIcons.draws.size()>renderer->hudProfile.paint(away,renderer->kitProfile).draws.size(),
                    "Supply availability did not reach the original drawable HUD");
                [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:gotAmmo?@"-ammocrate.png":@"-cabinet.png"] width:1280 height:900];
                ammo|=gotAmmo;heal|=gotHeal;if(ammo&&heal)break;
            }
            soldier->setRootAbsoluteTransformation(saved);world->bindLocalHud(indicators,&renderer->kitProfile);
            bf::demand(ammo&&heal&&!indicators.nearHealing&&!indicators.nearAmmunition,"Remote Wake supply availability failed entry or exit");
            renderer->conquestMessages.radio(bf::menuByteStringUTF8(std::string("A")+char(128)+"B"),0);
            [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-chat-byte.png"] width:1280 height:900];
            std::cout<<"Remote sights, ammo crate, medicine cabinet and chat byte 128 painted during deployment"<<std::endl;
        }
        if(std::getenv("OPENBF42_AUDIT_HUD174")||std::getenv("OPENBF42_AUDIT_FLAG_CHAT")){
            std::optional<uint16_t> id;
            for(const auto& [networkId,descriptor]:world->network().descriptors()){
                auto* group=descriptor->rootNetworkable().vehiclePart();
                if(!group||group->object()->templateClass!=0x94a5)continue;
                const auto* owner=world->simpleOwner(*group->object());
                if(owner&&!owner->definition()->controlPoint->unableToChangeTeam){id=networkId;break;}
            }
            bf::demand(id.has_value(),"No server-announced changeable flag for capture HUD");
            auto* pole=world->network().objects().at(*id);
            auto assignTeam=[&](uint8_t owningTeam){
                bf::net::NetworkBitWriter body(16);body.writeUnsigned(1,2);body.writeSigned(owningTeam,4);
                bf::net::NetworkGhostBatch ghost;ghost.simulationFrame=1;
                ghost.records.push_back({bf::net::NetworkGhostRecord::Action::Update,*id,false,{body.bytes(),body.bitSize()}});
                world->applyGhosts(ghost);[renderer updateRemoteMenu:0];
            };
            auto saved=soldier->worldTransform();auto nearby=saved;nearby.columns[3]=pole->worldTransform().columns[3];
            soldier->setRootAbsoluteTransformation(nearby);assignTeam(3-player->team());
            bf::demand(renderer->remoteHud.nearCapturableFlag,"Enemy flag failed to set deployed capture icon");
            auto flagFrame=renderer->hudProfile.paint(renderer->remoteHud,renderer->kitProfile);
            bf::demand(std::any_of(flagFrame.draws.begin(),flagFrame.draws.end(),[](const auto& draw){
                return bf::canonical(draw.texture).find("icon_flag.")!=std::string::npos;
            }),"Original flag texture did not reach the online HUD");
            [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-capturing.png"] width:960 height:640];
            assignTeam(player->team());bf::demand(!renderer->remoteHud.nearCapturableFlag,"Captured flag still prompted the new owning team");
            const auto& point=*world->simpleOwner(*pole)->definition()->controlPoint;
            const auto expected="["+bf::menuUTF8(renderer->lexicon.at(point.label))+"] "+
                bf::menuUTF8(renderer->lexicon.at(player->team()==2?"ALLIES_CAPTURED":"AXIS_CAPTURED"))+" ";
            const auto& notices=renderer->conquestMessages.messages();
            bf::demand(!notices.empty()&&notices.back().text==expected&&notices.back().team==player->team(),
                "Server control point omitted its localized capture notice");
            bf::demand(hearPatch(0,"wenowhavecontrolover"),"Server control point omitted the gain radio");
            [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-secured.png"] width:960 height:640];
            assignTeam(0);bf::demand(renderer->remoteHud.nearCapturableFlag,"Neutralized flag lost its vicinity indicator");
            bf::demand(hearPatch(1,"wehavelostcontrolof")&&notices.back().text==expected,
                "Neutralization must play loss radio and retain the prior capture text");
            std::cout<<"Remote localized flag notification "<<expected<<" and installed gain/loss radio"<<std::endl;
            soldier->setRootAbsoluteTransformation(saved);[renderer updateRemoteMenu:0];
            std::cout<<"Remote capture HUD: enemy and neutral flag in range, cleared on friendly capture"<<std::endl;
        }
        primary(true);
        if(std::getenv("OPENBF42_AUDIT_REMOTE_ROCKET173")){
            auto& shots=*renderer->remoteProjectiles;
            bf::demand(waitFor([&]{return !shots.visuals().empty();}),"Primary input did not create the equipped launcher's local projectile");
            const auto oldCamera=renderer->snapshotCamera;
            auto projectile=shots.visuals().front();const auto& def=renderer->weaponCatalog.projectiles.at(projectile.projectile);
            bf::demand(!def.invisible&&def.networkableInfo.empty()&&!def.creationEffects.empty(),"Expected a visible ordinary projectile with a trail");
            auto center=projectile.world.columns[3].xyz;
            renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(center+bf::V3{2,1,-2},center));
            [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-rocket.png"] width:960 height:640];
            bf::demand(renderer->particles&&!renderer->projectileEffects.empty(),"Rocket failed to start its authored smoke effect");
            const auto effects=renderer->particles->sprites(*renderer->snapshotCamera);
            std::cout<<"Remote local shot "<<projectile.projectile<<" child effect "<<def.creationEffects.front().effect
                <<" active sprites="<<effects.size()<<std::endl;
            renderer->snapshotCamera=oldCamera;
        }
        const bool hit=waitFor([&]{return player->networkField19c()>0&&
            renderer->damageHudNumbers.at("HitFromDir/HitFromDir")==6;});
        if(!frontServerConnecting){
            const auto reason=deploymentBridge->error(deploymentGeneration);
            throw std::runtime_error("Firing interrupted the remote match. "+(reason.empty()?frontServerNotice:reason));
        }
        primary(false);renderer->mouseCaptured=oldCapture;renderer->focused=oldFocus;
        bf::demand(hit,"Primary fire did not receive both the shooter confirmation and the separate directional damage event");
        auto marks=[renderer hitIndicationFrame:player->networkField19c() showCrosshair:world->localCameraShowsCrosshair() periscope:renderer->submarineHud.periscope];
        bf::demand(marks.draws.size()==4&&renderer->damageHudNumbers.at("HitFromDir/HitFromDirAlpha")>0&&
            renderer->damageHudNumbers.at("HitFromDir/HitFromDirAlpha")<=128.f/255.f,"Original hit marker or direction overlay did not paint");
        [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-hit.png"] width:1280 height:900];
        if(std::getenv("OPENBF42_AUDIT_DAMAGE_EDGES179")){
            auto& direction=renderer->damageHudNumbers.at("HitFromDir/HitFromDir");
            const float saved=direction;direction=0;
            [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-hit-off.png"] width:1280 height:900];
            direction=saved;
        }
        std::string refill;
        bf::demand(waitFor([&]{
            if(life->refillSoundElapsed>1||!renderer->remoteSounds)return false;
            auto voices=renderer->remoteSounds->audibleSources(*soldier,25);
            if(voices.empty())return false;
            refill=voices.front().recording;return true;
        }),"Server refill did not play a loaded soldier recording with positive mixer gain");
        bf::demand(waitFor([&]{return player->networkField19c()==0;}),"Remote hit indication did not expire");
        std::cout<<"Remote combat feedback: shooter=4 direction=6 refill="<<refill<<std::endl;
        std::cout<<"Remote infantry: kit="<<kitTemplate<<" weapon="<<hud.soldierAmmo.templateName<<" confirmed="<<*world->lastConfirmedInput()<<std::endl;
    }
    if(std::getenv("OPENBF42_AUDIT_FOG167")){
        const auto& mapFog=renderer->fog;
        bf::demand(renderer->remoteWorld&&!renderer->physicsPreview&&!renderer->walking,
                   "Fog audit expected a server-owned camera");
        // The server spawn can be indoors. Use the same outdoor camera for
        // both frames so that geometry spans the map's authored fog distances.
        const float extent=renderer->terrain.worldSize;
        const float near=extent/3.f,mid=extent/2.f;
        const bf::V3 eye={near,std::max(renderer->terrain.heightAt(near,near),renderer->sea)+mapFog.end*.15f,near};
        auto previousCamera=renderer->snapshotCamera;
        renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,bf::V3{mid,renderer->sea,mid}));
        std::cout<<"Remote world fog: enabled="<<mapFog.enabled<<" start="<<mapFog.start<<" end="<<mapFog.end
                 <<" far="<<mapFog.viewDistance<<" rgb="<<mapFog.color.x<<'/'<<mapFog.color.y<<'/'<<mapFog.color.z<<'\n';
        NSString* authored=[output.stringByDeletingPathExtension stringByAppendingString:@"-fog-authored.png"];
        NSString* toggled=[output.stringByDeletingPathExtension stringByAppendingString:@"-fog-toggled.png"];
        [renderer snapshot:authored width:1280 height:900];
        const bool wasEnabled=mapFog.enabled;
        renderer->fog.enabled=!wasEnabled;
        [renderer snapshot:toggled width:1280 height:900];
        renderer->fog.enabled=wasEnabled;
        renderer->snapshotCamera=previousCamera;
        auto fogged=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:(wasEnabled?authored:toggled)]];
        auto clear=[[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:(wasEnabled?toggled:authored)]];
        bf::demand(fogged&&clear&&fogged.bitsPerPixel==32&&clear.bitsPerPixel==32,"Missing fog audit images");
        std::array<int,3> target;
        for(unsigned c=0;c<3;++c)target[c]=int(std::lround(mapFog.color[c]*255));
        size_t closer=0,farther=0;
        for(NSInteger y=0;y<fogged.pixelsHigh;++y){
            const auto* a=fogged.bitmapData+y*fogged.bytesPerRow;
            const auto* b=clear.bitmapData+y*clear.bytesPerRow;
            for(NSInteger x=0;x<fogged.pixelsWide;++x,a+=4,b+=4){
                int difference=0;
                for(unsigned c=0;c<3;++c)difference+=std::abs(b[c]-target[c])-std::abs(a[c]-target[c]);
                if(difference>8)++closer;
                if(difference< -8)++farther;
            }
        }
        std::cout<<"Remote world fog pixels: closer="<<closer<<" farther="<<farther<<'\n';
        bf::demand(closer>100&&closer>farther,"Outdoor world pixels did not approach the map fog color");
    }
    NSString* infantryFrame=[output.stringByDeletingPathExtension stringByAppendingString:@"-infantry.png"];
    [renderer snapshot:infantryFrame width:1280 height:900];
    if(std::getenv("OPENBF42_AUDIT_EDGE_HUD187")){
        const auto clock=[renderer roundClockFrame];
        bf::demand(!clock.draws.empty(),"Timed deployed round did not draw the authored clock");
        [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-infantry-wide.png"] width:1920 height:1080];
        std::cout<<"Remote deployed round timer: "<<clock.draws.back().text<<std::endl;
    }
    if(kitTemplate){
        const auto* life=world->soldierLife(*soldier);
        auto* selected=life->inventory.at(life->field3c8);
        std::optional<bf::CrosshairType> authored;
        world->visitObjects([&](bf::ObjectNode& node,const bf::ObjectTemplateDeclaration& type){
            if(&node==selected&&type.firearms)authored=static_cast<bf::CrosshairType>(type.firearms->crosshairType);
        });
        bf::demand(authored&&renderer->remoteHud.crosshair.type==*authored,"Remote crosshair lost the selected weapon template");
        if(frontRemoteContent&&frontRemoteContent->rules)
            bf::demand(renderer->crosshair.centerPoint==frontRemoteContent->rules->crosshairCenterPoint,"Remote center dot disagrees with server rules");
        checkReticle(infantryFrame,*authored);
    }
#include "client_remote_frame_audit175.inc"
#include "client_remote_station_audit174.inc"
    if(const char* requestedJeep=std::getenv("OPENBF42_AUDIT_JEEP162")){
        const auto* originalStation=player->controlState().selectedCamera;
        const auto infantryWeapon=renderer->remoteHud.soldierAmmo.templateName;
        auto& network=world->network().objects();
        const bool passengerSeated=waitFor([&]{auto* passenger=world->player(38);
            return network.count(62200)&&network.count(62201)&&passenger&&passenger->controlState().controlled==network.at(62201);});
        if(!passengerSeated){
            if(!frontServerConnecting)throw std::runtime_error("Passenger seat grant interrupted. "+deploymentBridge->error(deploymentGeneration));
            const auto* who=world->player(38);
            int controlId=-1;
            if(who)for(const auto& entry:network)if(entry.second==who->controlState().controlled)controlId=entry.first;
            throw std::runtime_error("Passenger seat grant failed (jeep="+std::to_string(network.count(62200))+
                ", station="+std::to_string(network.count(62201))+", player="+std::to_string(who!=nullptr)+
                ", control="+std::to_string(controlId)+"). "+renderer->remoteBridge->error(renderer->remoteGeneration));
        }
        auto* jeep=network.at(62200);
        bool installed=false;
        world->visitObjects([&](bf::ObjectNode& object,const bf::ObjectTemplateDeclaration& type){
            if(&object==jeep)installed=type.id()==std::stoul(requestedJeep);
        });
        bf::demand(installed,"Server jeep did not use the caller's installed vehicle template");
        if(std::getenv("OPENBF42_AUDIT_HUD174")||std::getenv("OPENBF42_AUDIT_RADIO_WHEEL191")){
            const auto saveCamera=renderer->snapshotCamera;
            auto picture=[&](NSString* suffix){
                [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:suffix] width:960 height:640];
            };
            auto* crew=world->player(38);
            const auto team=uint8_t(crew->team());
            const auto hull=jeep->worldPosition();
            renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(hull+bf::V3{6,2,3},hull+bf::V3{0,.6f,0}));
            renderer->nameTags={};renderer->nameTagElapsed=0;
            picture(@"-friendly-tag.png");
            bf::demand(renderer->nameTagDrawCount==1,"Friendly vehicle passenger's original label did not draw");
            const bool wheelCheck=std::getenv("OPENBF42_AUDIT_RADIO_WHEEL191")!=nullptr;
            auto spot=[&](unsigned expected,NSString* suffix){
                auto q=[&](bool down){
                    auto event=[NSEvent keyEventWithType:down?NSEventTypeKeyDown:NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0 timestamp:0
                        windowNumber:self.window.windowNumber context:nil characters:@"q" charactersIgnoringModifiers:@"q" isARepeat:NO keyCode:12];
                    if(down)[self keyDown:event];else [self keyUp:event];
                };
                q(true);
                bf::demand(renderer->radioWheel.open,"Q did not open remote wheel");
                const bool medic=expected==40;
                if(medic)renderer->radioWheel.move(bf::V2{118,0});
                picture(suffix);
                if(!medic&&renderer->radioWheel.spot!=expected)throw std::runtime_error("Remote wheel target expected "+
                    std::to_string(expected)+", got "+std::to_string(renderer->radioWheel.spot));
                auto e=[NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:NSZeroPoint modifierFlags:0 timestamp:0
                    windowNumber:self.window.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1];
                [self mouseDown:e];q(false);
                bf::demand(!renderer->radioWheel.open&&renderer->radioControls.currentMessage==expected&&
                    !renderer->devicePresses.count("IDButton_0"),"Remote wheel click leaked into primary fire");
                if(!expected)return;
                const auto& rows=renderer->conquestMessages.radioMessages();
                const auto localName=bf::menuByteStringUTF8(player->identity().name());
                bf::demand(!rows.empty()&&rows.back().text.find(localName+": ")!=std::string::npos,
                           "Wheel call did not immediately present the sender's own radio line");
                if(medic){
                    auto* body=player->identity().defaultVehicle();
                    const auto speech=bf::soldierRadioAnimation(renderer->remoteLevel->runtime().game().teamSkin(player->team()),expected);
                    bf::demand(body&&speech&&waitFor([&]{
                        const auto voices=renderer->remoteSounds->audibleSources(*body,23);
                        return std::any_of(voices.begin(),voices.end(),[&](const auto& v){return v.patch==speech->voice;});
                    }),"Wheel Medic did not play the local soldier's authored voice");
                    return;
                }
                if(expected==17)world->applyEvent(bf::net::ServerSetTeamEvent{team,38});
                bf::demand(waitFor([&]{
                    const auto sounds=renderer->vehicleAudio->audibleGameplaySources();
                    return std::any_of(sounds.begin(),sounds.end(),[&](const auto& v){
                        return v.performance=="menu/menuradiosound.ssc"&&v.patch==expected-1&&!v.recording.empty();
                    });
                }),"Wheel sighting did not play its installed listener radio recording");
                if(expected==17){
                    const auto otherName=bf::menuByteStringUTF8(crew->identity().name());
                    const auto phrase=bf::menuUTF8(renderer->lexicon.at("RADIO_UNIT_SPOTTED"));
                    auto count=[&](const std::string& name){
                        const auto& history=renderer->conquestMessages.radioMessages();
                        return std::count_if(history.begin(),history.end(),[&](const auto& row){
                            return row.text.find(name+": "+phrase+"!")!=std::string::npos;
                        });
                    };
                    bf::demand(waitFor([&]{return count(otherName)==1;})&&count(localName)==1,
                               "Echo duplicated the local call or suppressed the teammate's matching call");
                    bf::demand(waitFor([&]{return renderer->gameplayMap.radio.flashes(38);})&&
                        !renderer->gameplayMap.radio.flashes(player->identity().id()),
                        "Received spotted call did not flash its actual sender");
                    const auto observer=world->localMapPlayer();
                    const auto vehicles=world->mapVehicles(observer);
                    auto source=std::find_if(vehicles.begin(),vehicles.end(),[](const auto& vehicle){return vehicle.iconPlayer==38;});
                    bf::demand(source!=vehicles.end(),"Radio sender was not bound to the occupied vehicle map icon");
                    const bf::UiViewport radioViewport(960,640);
                    auto display=renderer->spawnMap;display.compactRightOffset=radioViewport.rightGutter();
                    const auto painted=bf::paintGameplayMap(renderer->gameplayMapProfile,renderer->spawnMapProfile,
                        display,renderer->gameplayMap,observer,false,{},0,vehicles);
                    const std::array<float,4> yellow{1,1,0,1};
                    bf::demand(std::any_of(painted.draws.begin(),painted.draws.end(),[&](const auto& draw){
                        return draw.texture==source->icon&&draw.rgba==yellow;
                    }),"Actual received radio sender did not tint its authored vehicle icon");
                    picture(@"-map-radio-sender.png");
                    const auto originalRadio=renderer->gameplayMap.radio;
                    renderer->gameplayMap.radio={};
                    picture(@"-map-radio-normal.png");
                    renderer->gameplayMap.radio=originalRadio;
                    auto mapImage=[&](NSString* suffix){
                        NSString* path=[output.stringByDeletingPathExtension stringByAppendingString:suffix];
                        return [[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:path]];
                    };
                    auto flashing=mapImage(@"-map-radio-sender.png"),normal=mapImage(@"-map-radio-normal.png");
                    const auto marker=radioViewport.project(bf::originalGameplayMapMarker(display,renderer->gameplayMap,source->pose.columns[3].xyz,false));
                    unsigned highlighted=0;
                    for(int y=std::max(0,int(marker.y)-20);y<std::min(640,int(marker.y)+21);++y)
                        for(int x=std::max(0,int(marker.x)-20);x<std::min(960,int(marker.x)+21);++x){
                            NSUInteger on[4]{},off[4]{};[flashing getPixel:on atX:x y:y];[normal getPixel:off atX:x y:y];
                            if(on[1]>off[1]+12&&off[2]>on[2]+12)++highlighted;
                        }
                    bf::demand(highlighted>0,"Remote radio tint did not reach the Metal minimap at the occupied vehicle");
                    std::cout<<"Remote spotted call flashed "<<highlighted<<" pixels on the sender's occupied vehicle icon"<<std::endl;
                    world->applyEvent(bf::net::ServerSetTeamEvent{uint8_t(3-team),38});
                }
            };
            if(wheelCheck){
                // The loopback peer announces the parked jeep before its first movement update.
                // Publish it normally before testing the occupied vehicle under the crosshair.
                bf::trackfixture::AudioMotion parked{hull,bf::V3{0,0,0}};
                bf::trackfixture::drive(*world,62200,0,0,nullptr,0,{},&parked);
                renderer->remoteLevel->worldObjects().drainGrid();
                [self toggleRadioWheel:nil];renderer->mouseCaptured=true;renderer->focused=true;
                spot(0,@"-wheel-friendly.png");
                spot(40,@"-wheel-medic.png");
            }
            world->applyEvent(bf::net::ServerSetTeamEvent{uint8_t(3-team),38});
            if(wheelCheck){
                // The peer parks the jeep inside a building. Find a clear camera
                // angle inside that room using the same collision mesh as a player.
                bool visible=false;
                const auto center=world->displayTransform(*jeep).columns[3].xyz+bf::V3{0,.65f,0};
                for(unsigned i=0;i<12&&!visible;++i){
                    const float angle=float(i)*.523599f;
                    const auto camera=bf::originalRigidInverse(bf::viewMatrix(center+bf::V3{3*std::sin(angle),1,3*std::cos(angle)},center));
                    auto* hit=renderer->remoteLevel->nameTagTarget(camera,10);
                    if(hit&&&hit->root()==jeep){renderer->snapshotCamera=camera;visible=true;}
                }
                if(!visible)renderer->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(center+bf::V3{0,2,-2},center));
                picture(@"-wheel-vehicle-view.png");
                spot(17,@"-wheel-vehicle.png");
            }
            world->applyEvent(bf::net::ServerExitVehicleEvent{38,false});
            auto* other=crew->controlState().controlled;
            bf::demand(other&&other==crew->identity().defaultVehicle()&&world->soldierLife(*other),"Remote enemy failed to dismount");
            const auto pose=other->worldTransform();
            auto place=pose;place.columns[3].xyz=hull+bf::V3{8,0,6};
            place.columns[3].y=renderer->terrain.heightAt(place.columns[3].x,place.columns[3].z)+1.f;
            const auto& objects=world->network().objects();
            const auto registration=std::find_if(objects.begin(),objects.end(),[&](const auto& entry){return entry.second==other;});
            bf::demand(registration!=objects.end(),"Dismounted opponent has no server identity");
            // A seat transfer alone does not publish a remote soldier. The server
            // activates the body with its position before it can be seen or hit.
            const auto& graph=*world->simpleOwner(*other)->definition()->soldierSkeleton->animations;
            int lower=graph.find("Lb_Stand"),upper=graph.find("Ub_StandAim");
            bf::demand(lower>=0&&upper>=0,"Missing installed standing animations for soldier fixture");
            unsigned stateBits=0;while(((size_t(1)<<stateBits)-1)<graph.states.size())++stateBits;
            bf::net::NetworkBitWriter position(32);position.writeUnsigned(0x61,14);position.writeBool(false);position.writeUnsigned(0,2);
            for(unsigned i=0;i<3;++i){float coordinate=place.columns[3][i];uint32_t bits;std::memcpy(&bits,&coordinate,4);position.writeUnsigned(bits,32);}
            position.writeUnsigned(unsigned(lower),stateBits);position.writeUnsigned(unsigned(upper),stateBits);
            bf::net::NetworkGhostBatch active;active.simulationFrame=41;
            active.records.push_back({bf::net::NetworkGhostRecord::Action::Update,registration->first,false,{position.bytes(),position.bitSize()}});
            world->applyGhosts(active);renderer->remoteLevel->worldObjects().drainGrid();
            for(unsigned tick=0;tick<12;++tick)[renderer updateRemoteMenu:1.f/30];
            bool aimed=false;
            world->visitMeshes([&](bf::ObjectNode& node,const bf::StandardMeshInstance& mesh){
                if(aimed||&node.root()!=other||!mesh.soldierCollision)return;
                auto body=mesh.soldierCollision;auto skeleton=body->skeleton.lock();
                if(!skeleton||!body->boneTable)return;
                for(auto bone:body->boneTable->sequence){
                    const auto target=bf::originalTransformPoint(node.worldTransform(),skeleton->world.at(bone).columns[3].xyz);
                    const auto camera=bf::originalRigidInverse(bf::viewMatrix(target+bf::V3{4,1,-6},target));
                    auto* hit=renderer->remoteLevel->nameTagTarget(camera,renderer->nameTagRanges.aim);
                    if(hit && &hit->root()==other){renderer->snapshotCamera=camera;aimed=true;break;}
                }
            });
            bf::demand(aimed,"View rays missed the active opponent's authored collision bones");
            world->applyEvent(bf::net::ServerSetTeamEvent{team,38});
            renderer->nameTags={};renderer->nameTagElapsed=0;picture(@"-friendly-infantry.png");
            bf::demand(renderer->nameTagDrawCount==1,"Friendly infantry required aim exposure");
            world->applyEvent(bf::net::ServerSetTeamEvent{uint8_t(3-team),38});
            renderer->nameTags={};renderer->nameTagElapsed=0;picture(@"-enemy-unidentified.png");
            bf::demand(renderer->nameTagDrawCount==0,"Enemy appeared before identification");
            renderer->nameTagElapsed=.12f;picture(@"-enemy-identified.png");
            bf::demand(renderer->nameTagDrawCount==1,"Aimed enemy failed to appear over its player model");
            if(wheelCheck){
                spot(world->soldierLife(*other)->kitId==0?21:16,@"-wheel-enemy.png");
                [self toggleRadioWheel:nil];
                std::cout<<"Remote radio wheel played own soldier speech and spotting calls; peer echo suppressed, teammate heard"<<std::endl;
            }
            active.records.front().action=bf::net::NetworkGhostRecord::Action::Deactivate;
            world->applyGhosts(active);other->setRootAbsoluteTransformation(pose);
            world->applyEvent(bf::net::ServerSetTeamEvent{team,38});
            world->applyEvent(bf::net::ServerSetVehicleEvent{38,62201,false});
            renderer->snapshotCamera=saveCamera;renderer->nameTags={};
            std::cout<<"Remote name tags: friendly passenger visible, opposing infantry hidden until collision ray and dwell"<<std::endl;
        }
        const auto before=jeep->worldPosition();
        auto* replication=world->network().descriptors().at(62200)->rootNetworkable().simpleObject();
        bf::demand(replication,"Willy has no server movement component");
        auto receivedJeepZ=[&]{return replication->controlBaseline().position[2];};
        auto press=[&](unsigned short key,NSString* name,bool down){
            auto event=[NSEvent keyEventWithType:down?NSEventTypeKeyDown:NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0 timestamp:0
                windowNumber:self.window.windowNumber context:nil characters:name charactersIgnoringModifiers:name isARepeat:NO keyCode:key];
            if(down)[self keyDown:event];else [self keyUp:event];
        };
        const bool oldFocus=renderer->focused,oldCapture=renderer->mouseCaptured;renderer->focused=true;renderer->mouseCaptured=true;
        press(14,@"e",true);
        const bool entered=waitFor([&]{return world->controlMap()==bf::RemoteControlMap::LandSea&&renderer->remoteHud.occupied;});
        press(14,@"e",false);
        bf::demand(entered&&player->controlState().controlled==jeep&&soldier->parent&&&soldier->root()==jeep&&
            player->identity().defaultVehicle()==soldier&&player->controlState().selectedCamera!=originalStation&&
            &player->controlState().selectedCamera->root()==jeep,"E did not transfer control and camera to the driver's station");
        const auto& hud=renderer->remoteHud;
        bf::demand(!hud.vehicleIcon.empty()&&hud.seats.size()==2&&hud.vehiclePlayersVisible,"Mounted HUD did not open the two-person crew list");
        auto seated=[&](int id,bool local){
            return std::find_if(hud.seats.begin(),hud.seats.end(),[&](const auto& seat){
                return seat.occupied&&seat.hasPlayer&&seat.localPlayer==local&&seat.playerId==id&&
                    seat.playerName==(local?"Loopback player":"Loopback passenger");
            })!=hud.seats.end();
        };
        bf::demand(seated(37,true)&&seated(38,false),"Mounted HUD crew did not identify both occupants");
        if(std::getenv("OPENBF42_AUDIT_FLAG_CHAT")){
            const auto* speaker=world->player(38);
            const bf::ChatMessage teamChat{bf::ChatChannel::Team,{38,speaker->team(),bf::menuByteStringUTF8(speaker->identity().name())},"Here we go"};
            const auto& received=renderer->conquestMessages.radioMessages();
            bf::demand(!received.empty()&&received.back().text==bf::originalChatText(teamChat,renderer->lexicon)&&
                hearPatch(5,"radiomess.wav"),"Occupied passenger's team chat did not reach the driver and radio");
            std::optional<uint16_t> flag;
            for(const auto& [netId,descriptor]:world->network().descriptors()){
                auto* part=descriptor->rootNetworkable().vehiclePart();
                if(!part||part->object()->templateClass!=0x94a5)continue;
                auto* pole=world->simpleOwner(*part->object());
                if(pole&&!pole->definition()->controlPoint->unableToChangeTeam&&pole->controlPoint()->team==0){flag=netId;break;}
            }
            bf::demand(flag.has_value(),"Mounted capture fixture lacks the neutralized flag");
            bf::net::NetworkBitWriter bits(16);bits.writeUnsigned(1,2);bits.writeSigned(player->team(),4);
            bf::net::NetworkGhostBatch batch;batch.simulationFrame=2;
            batch.records.push_back({bf::net::NetworkGhostRecord::Action::Update,*flag,false,{bits.bytes(),bits.bitSize()}});
            world->applyGhosts(batch);
            bf::demand(hearPatch(0,"wenowhavecontrolover")&&renderer->conquestMessages.messages().back().team==player->team(),
                "Occupied Willys suppressed server flag feedback");
            std::cout<<"Remote flag notice and gain radio arrived while driving the occupied Willys"<<std::endl;
        }
        auto* passenger=world->player(38)->identity().defaultVehicle();
        bf::demand(passenger&&passenger->parent&&passenger->parent!=soldier->parent&&
            simd::distance(passenger->worldPosition(),passenger->parent->worldPosition())<.0001f,
            "Remote passenger did not retain its own authored seat anchor");
        auto announcedView=[](const bf::PlayerConstruction& owner){
            return owner.baseline()->read(owner.networkState().baselineIndex,0x3c,4);
        };
        bf::demand(announcedView(*world->player(38))==13&&world->cameraTransform(view),
            "The passenger's front-chase update did not reach its own camera");
        auto* driverCamera=player->controlState().selectedCamera;
        const bf::ObjectStationCameraTemplate150* authoredCamera=nullptr;
        world->visitObjects([&](auto& node,const auto& type){if(&node==driverCamera)authoredCamera=type.stationCamera.get();});
        bf::demand(authoredCamera&&authoredCamera->inside,"Willy has no authored inside camera");
        unsigned driverMeshes=0,passengerSkins=0;
        world->visitMeshes([&](bf::ObjectNode& part,const bf::StandardMeshInstance& mesh){
            if(!renderer->vehicleBatches.count("remote:"+bf::canonical(mesh.declaration().name)))return;
            for(auto* parent=&part;parent;parent=parent->parent){
                if(parent==soldier){++driverMeshes;std::cout<<"Mounted driver drawable: "<<mesh.declaration().name<<std::endl;}
                if(parent==passenger&&mesh.skinnedMesh)++passengerSkins;
            }
        },true);
        std::cout<<"Remote mounted visuals: driver meshes="<<driverMeshes<<" visible passenger skins="<<passengerSkins<<std::endl;
        bf::SpawnMenuView panel;bf::bindVehicleHud(panel,hud.vehicle,{},hud.seats);
        bf::demand(panel.numbers.at("Occupied/OccupiedData/0")==1&&panel.numbers.at("Occupied/OccupiedData/1")==3,
            "Installed HUD seat markers did not identify the local driver and allied passenger");
        bf::demand(panel.strings.at("Vehicle/VehiclePlayers/VehiclePlayersText1")=="(1) Loopback player"&&
            panel.strings.at("Vehicle/VehiclePlayers/VehiclePlayersText2")=="(2) Loopback passenger",
            "Native seat labels did not reach the loaded HUD");
        press(13,@"w",true);
        // Receipt is exact. The displayed chassis can already be advancing
        // from that position under the driver's queued throttle and suspension.
        bool moved=waitFor([&]{return std::abs(receivedJeepZ()-before.z-4.f)<.001f&&
            renderer->remoteHud.vehicleHitPoints==5&&renderer->remoteHud.vehicleMaxHitPoints==50&&
            renderer->remoteHud.vehicleCriticalDamage==6;});
        press(13,@"w",false);
        std::cout<<"Remote driver first update: initial="<<before.z<<" network="<<receivedJeepZ()
            <<" chassis="<<jeep->worldPosition().z<<" health="<<renderer->remoteHud.vehicleHitPoints<<std::endl;
        bf::demand(moved&&std::abs(jeep->worldPosition().z-receivedJeepZ())<1.f&&world->cameraTransform(view),
            "Server vehicle position or critical health did not reach the controlled jeep");
        auto localMap=world->localMapPlayer();
        auto expectedMap=renderer->spawnMap;expectedMap.setCameraCenter(jeep->worldPosition());
        bf::demand(!localMap.onFoot&&!localMap.vehicleIcon.empty()&&localMap.vehicleIconSize>0&&localMap.vehicleIconPose&&
            simd_length(localMap.vehicleIconPose->columns[3].xyz-jeep->worldPosition())<.001f&&
            simd_length(localMap.pose.columns[3].xyz-jeep->worldPosition())<.001f&&
            simd_length(renderer->spawnMap.mapCenter-expectedMap.mapCenter)<.00001f,
            "The remote minimap did not follow the server-updated driver position and its jeep icon");
        const int zoom=renderer->gameplayMap.zoomLevel;
        press(46,@"m",true);press(46,@"m",false);
        bf::demand(renderer->gameplayMap.fullscreen&&waitFor([&]{return renderer->spawnMap.panelReady();}),"Mounted map did not expand on M");
        [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-vehicle-map.png"] width:1280 height:900];
        press(46,@"m",true);press(46,@"m",false);
        press(45,@"n",true);press(45,@"n",false);
        bf::demand(!renderer->gameplayMap.fullscreen&&renderer->gameplayMap.zoomLevel==(zoom+1)%3&&
            waitFor([&]{return renderer->spawnMap.expansion<.01f;}),"Mounted map did not collapse on M or cycle zoom on N");
        NSString* jeepFrame=[output.stringByDeletingPathExtension stringByAppendingString:@"-vehicle.png"];
        [renderer snapshot:jeepFrame width:1280 height:900];
        if(std::getenv("OPENBF42_AUDIT_EDGE_HUD187"))
            [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-vehicle-wide.png"] width:1920 height:1080];
        checkReticle(jeepFrame,bf::CrosshairType::None);
        // Distinct normal throttle presses cause the independent peer to emit
        // a full control sample and then one relative to that saved baseline.
        struct Correction {float distance;int health;};
        for(const auto& expected:{Correction{7.f,30},Correction{9.f,49}}){
            const auto previous=world->lastConfirmedInput();
            press(13,@"w",true);
            const bool corrected=waitFor([&]{return world->lastConfirmedInput()!=previous&&
                std::abs(receivedJeepZ()-before.z-expected.distance)<.002f&&
                renderer->remoteHud.vehicleHitPoints==expected.health;});
            press(13,@"w",false);
            bf::demand(corrected&&std::abs(jeep->worldPosition().z-receivedJeepZ())<1.f,
                "Controlled jeep did not apply its authoritative full or delta correction");
            for(unsigned frame=0;frame<6;++frame)advance();
            const bool chase=expected.health==30;
            bf::demand(announcedView(*player)==(chase?12u:3u)&&announcedView(*world->player(38))==13&&
                world->cameraTransform(view),"Local and passenger view updates did not remain independent");
            const auto offset=driverCamera->worldPosition()-view.columns[3].xyz;
            const bool external=chase&&authoredCamera->chase;
            bf::demand(world->localCrosshairCameraMode()==(external?12:3)&&
                (external?(simd_length(offset)>.0001f&&simd_dot(simd_normalize(offset),view.columns[2].xyz)>.999f):
                simd_length(offset)<.001f),"Displayed driver view did not obey the authored camera mode");
        }
        std::cout<<"Remote station views: passenger and driver camera packets obey their own authored permissions"<<std::endl;
        std::cout<<"Remote Willys armor: critical=5 repaired=30 delta=49 maximum=50"<<std::endl;
        bf::demand(world->cameraTransform(view)&&simd_length(world->localMapPlayer().pose.columns[3].xyz-jeep->worldPosition())<.001f,
            "Driver's view or minimap stopped following the corrected chassis");
        press(14,@"e",true);
        bool exited=waitFor([&]{return world->controlMap()==bf::RemoteControlMap::Infantry&&!renderer->remoteHud.occupied;});
        press(14,@"e",false);renderer->focused=oldFocus;renderer->mouseCaptured=oldCapture;
        bf::demand(exited&&!soldier->parent&&player->controlState().controlled==soldier&&player->controlState().selectedCamera==originalStation&&
            world->soldierLife(*soldier)->firstPerson&&renderer->remoteHud.hasSoldierWeapon&&!infantryWeapon.empty()&&
            renderer->remoteHud.soldierAmmo.templateName==infantryWeapon&&world->player(38)->controlState().controlled==network.at(62201),
            "Dismount failed to restore the native soldier, its first-person camera or the other crew member");
        std::cout<<"Remote vehicle: crew=2 position=confirmed exit=infantry"<<std::endl;
        bf::demand(driverMeshes==0&&passengerSkins>0,"Occupied soldier visibility leaked driver meshes or hid the passenger's skin");
    }
    if(std::getenv("OPENBF42_AUDIT_RESPAWN164")){
        const auto firstWeapon=renderer->remoteHud.soldierAmmo.templateName;
        auto type=[&](unsigned short key,NSString* characters){
            [self keyDown:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0
                windowNumber:self.window.windowNumber context:nil characters:characters charactersIgnoringModifiers:characters isARepeat:NO keyCode:key]];
        };
        const auto& objects=world->network().objects();
        const bool boundRemoval=std::getenv("OPENBF42_AUDIT_BOUND_DESTRUCTION168");
        const bool crewRemoval=boundRemoval&&std::getenv("OPENBF42_AUDIT_JEEP162");
        if(crewRemoval){
            type(40,@"k");type(0,@"passenger removal");type(36,@"\r");
            if(!waitFor([&]{return !objects.count(62205);}))
                throw std::runtime_error("Occupied passenger removal failed. "+deploymentBridge->error(deploymentGeneration));
            const auto* passenger=world->player(38);
            bf::demand(objects.count(62200)&&objects.count(62201)&&passenger&&
                passenger->identity().defaultVehicle()==objects.at(62204)&&passenger->controlState().controlled==objects.at(62204),
                "Remote passenger removal lost the jeep, passenger player or their personal camera");
            bf::demand(world->localPlayer()==player&&player->alive()&&player->identity().defaultVehicle()==soldier&&
                player->controlState().controlled==soldier&&player->controlState().selectedCamera==station&&world->cameraTransform(view),
                "Destruction of the other player's soldier interfered with the local soldier or view");
            std::cout<<"Remote bound destruction: occupied passenger soldier removed; jeep and passenger player retained"<<std::endl;
        }
        [renderer menuEnter];
        bf::demand(waitFor([&]{return renderer->spawnMenu.visible&&renderer->spawnMap.panelReady();}),
            "Living soldier could not reopen deployment");
        const auto liveMenu=[renderer menuFrame];
        const auto suicide=std::find_if(liveMenu.buttons.begin(),liveMenu.buttons.end(),
            [](const auto& button){return button.action=="Suicide/Suicide";});
        bf::demand(suicide!=liveMenu.buttons.end(),"Living soldier has no Suicide button");
        const auto suicideBox=suicide->rectangle;
        [renderer menuClick:bf::V2{suicideBox[0]+suicideBox[2]*.5f,suicideBox[1]+suicideBox[3]*.5f} button:1];
        if(!waitFor([&]{return !player->alive()&&world->controlMap()==bf::RemoteControlMap::Camera;}))
            throw std::runtime_error("Death and exit events failed to restore the server's camera. "+deploymentBridge->error(deploymentGeneration));
        bf::demand(player->identity().defaultVehicle()==objects.at(62034)&&player->controlState().controlled==objects.at(62034),
            "Server did not return the local player to its own personal camera");
        if(boundRemoval){
            bf::demand(!objects.count(62038)&&world->localPlayer()==player&&world->cameraTransform(view),
                "Server removal left an old soldier registered or lost the local player and its view");
            std::cout<<"Remote bound destruction: first soldier removed; original player camera controlled"<<std::endl;
            if(crewRemoval){
                const auto* passenger=world->player(38);
                bf::demand(passenger&&passenger->controlState().controlled==objects.at(62204),
                    "Local soldier destruction interfered with the other player's control");
            }
        }else bf::demand(objects.count(62038)&&objects.at(62038)==soldier,"Death removed the corpse before the server did");
        bf::demand(waitFor([&]{return renderer->spawnMenu.visible&&renderer->spawnMap.panelReady();},12),
            "The ordinary deployment screen did not reopen after death");
        if(std::getenv("OPENBF42_AUDIT_FREE_CAMERA179")){
            bf::demand(waitFor([&]{return world->localFreeCameraEnabled();}),"Local test server did not grant free camera");
            const auto menu=[renderer menuFrame];
            const auto close=std::find_if(menu.buttons.begin(),menu.buttons.end(),[](const auto& b){return b.action=="Kit/CloseSpawnInterface";});
            bf::demand(close!=menu.buttons.end(),"Missing deployment close button");
            const auto box=close->rectangle;
            [renderer menuClick:bf::V2{box[0]+box[2]*.5f,box[1]+box[3]*.5f} button:1];
            bf::demand(!renderer->spawnMenu.visible&&[self isFirstPerson],"Server-enabled personal camera could not take input after closing deployment");
            const bool focused=renderer->focused,captured=renderer->mouseCaptured;
            renderer->focused=true;renderer->mouseCaptured=true;
            const auto start=world->camera(62034)->object().worldPosition();
            type(13,@"w"); // An ordinary AppKit W key while the server owns the death camera.
            const bool moved=waitFor([&]{return simd_distance(start,world->camera(62034)->object().worldPosition())>2.f;});
            [self keyUp:[NSEvent keyEventWithType:NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0 timestamp:0
                windowNumber:self.window.windowNumber context:nil characters:@"w" charactersIgnoringModifiers:@"w" isARepeat:NO keyCode:13]];
            renderer->focused=focused;renderer->mouseCaptured=captured;
            bf::demand(moved&&world->cameraTransform(view),"Personal camera ignored movement between server updates");
            std::cout<<"Remote free camera: moved "<<simd_distance(start,world->camera(62034)->object().worldPosition())
                <<" metres after death from an AppKit movement key"<<std::endl;
            auto& runtime=renderer->remoteLevel->runtime();
            const auto rates=*runtime.game().freeCameraSpeeds;
            bf::AiPlayerInput forward;forward.enabled=1ull<<3;forward.values[3]=1.f;
            auto displacement=[&]{
                auto& camera=world->camera(62034)->object();
                const auto from=camera.worldPosition();
                world->applyLocalCameraInput(forward,1.f/30);
                return simd_distance(from,camera.worldPosition());
            };
            runtime.console().executeLine({"camera-probe/Init.con",1},"Game.freeCameraBaseSpeed 1");
            const auto unit=displacement();
            runtime.console().executeLine({"camera-probe/Init.con",2},"Game.freeCameraBaseSpeed 2");
            const auto twice=displacement();
            *runtime.game().freeCameraSpeeds=rates;
            bf::demand(std::abs(unit-20.f/30)<.001f&&std::abs(twice-2*unit)<.001f,
                "Loaded level console speed did not reach the network camera");
            [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-free-camera.png"] width:1280 height:900];
            [renderer menuEnter];
            bf::demand(waitFor([&]{return renderer->spawnMenu.visible&&renderer->spawnMap.panelReady();}),
                "Could not return from free camera to deployment");
        }
        const auto point=renderer->spawnMap.mapToScreen(renderer->spawnMap.worldToMap(group->position));
        [renderer menuClick:point button:1];
        const auto again=[renderer menuFrame];
        const char* secondKit=std::getenv("OPENBF42_AUDIT_RESPAWN_KIT");
        unsigned secondDefinition=0;
        if(secondKit){
            std::istringstream values(secondKit);int slot;char slash;
            bf::demand(bool(values>>slot>>slash>>secondDefinition)&&slash=='/',"Invalid respawn kit fixture");
            chooseClass(again,slot);
        }
        auto done=std::find_if(again.buttons.begin(),again.buttons.end(),[](const auto& button){return button.action=="Kit/DoneSpawnInterface";});
        bf::demand(done!=again.buttons.end(),"Respawn did not offer the deployment button");
        auto r=done->rectangle;[renderer menuClick:bf::V2{r[0]+r[2]*.5f,r[1]+r[3]*.5f} button:1];
        bf::demand(waitFor([&]{return player->alive()&&objects.count(62300)&&player->identity().defaultVehicle()==objects.at(62300)&&
            !objects.count(62038)&&world->controlMap()==bf::RemoteControlMap::Infantry&&
            renderer->remoteHud.hasSoldierWeapon&&(secondKit?renderer->remoteHud.soldierAmmo.templateName!=firstWeapon:
            renderer->remoteHud.soldierAmmo.templateName==firstWeapon);}),
            "Second deployment failed to transfer infantry control and kit or release the old corpse");
        if(secondKit){
            auto* kit=world->soldierLife(*objects.at(62300))->equippedKit;
            bool correct=false;
            world->visitObjects([&](bf::ObjectNode& n,const bf::ObjectTemplateDeclaration& t){if(&n==kit)correct=t.id()==secondDefinition;});
            bf::demand(correct,"Respawn equipped a different kit from the menu selection");
            std::cout<<"Second kit "<<secondDefinition<<" equipped "<<renderer->remoteHud.soldierAmmo.templateName<<std::endl;
        }
        bf::demand(player->identity().name()=="Second tour"&&renderer->localPlayerName=="Second tour"&&
            [[clientPreferences stringForKey:@"OpenBF42PlayerName"] isEqualToString:@"Second tour"]&&
            frontProfiles->rows.at(frontProfiles->selected).nickname=="Second tour",
            "The server's local player rename did not reach the roster and selected test profile");
        if(boundRemoval){
            const auto firstConfirmed=world->lastConfirmedInput();
            const auto spawn=receivedSoldierPosition(62300);
            const bool oldFocus=renderer->focused,oldCapture=renderer->mouseCaptured;
            renderer->focused=true;renderer->mouseCaptured=true;forwardKey(true);
            const bool moved=waitFor([&]{return world->lastConfirmedInput()&&world->lastConfirmedInput()!=firstConfirmed&&
                std::abs(receivedSoldierPosition(62300).z-spawn.z-1.5f)<.001f;});
            forwardKey(false);renderer->mouseCaptured=oldCapture;renderer->focused=oldFocus;
            bf::demand(moved&&objects.at(62300)->worldPosition().z>spawn.z&&followsSoldier(*objects.at(62300),view),
                "Respawned soldier or its first-person camera failed to follow the peer's movement correction");
            std::cout<<"Remote second soldier movement: confirmed="<<*world->lastConfirmedInput()<<std::endl;
        }
        [renderer snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-respawn.png"] width:1280 height:900];
        std::cout<<"Remote second deployment: server soldier=62300; original corpse removed"<<std::endl;
    }
#include "../tools/viewer_remote_artillery180.inc"
#include "../tools/viewer_remote_gunner181.inc"
    std::cout<<"Remote deployment: group="<<group->id<<" template="<<definition<<" network=62038 camera=first-person"<<std::endl;
    [self auditDisconnectButton];
}
