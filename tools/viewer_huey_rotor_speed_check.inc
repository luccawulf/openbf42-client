// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_HUEY_ROTOR_SPEED")){
    auto& blades=flight.engineVisuals.engines;
    bf::demand((name=="neo_uh1assault"||name=="uh1assault")&&blades.size()==2,"Expected the imported pilot's two rotor shafts");
    world.selectCamera(bf::VehicleCameraCommand::Chase);
    std::array<double,2> travel{};
    std::array<unsigned,2> blurred{};
    for(int tick=0;tick<180;++tick){
        const std::array previous{blades[0].relative,blades[1].relative};
        const std::array counts{blades[0].updates,blades[1].updates};
        step(flightInput);
        bf::demand(world.piloting()&&world.playerState().alive,"Lost the Huey pilot during takeoff");
        for(size_t n=0;n<blades.size();++n){
            const auto& blade=blades[n];
            bf::demand(blade.updates==counts[n]+1,"Rotor phase did not advance exactly once per physics frame");
            if(tick<150)continue;
            const auto a=previous[n].at(blade.selected).columns[0].xyz,b=blade.relative.at(blade.selected).columns[0].xyz;
            travel[n]+=std::acos(std::clamp(simd_dot(simd_normalize(a),simd_normalize(b)),-1.f,1.f))*180/M_PI;
            blurred[n]+=unsigned(blade.selected==1);
        }
        if(tick==179){
            const auto hull=world.modelWorld(model,0);
            const auto eye=bf::originalTransformPoint(hull,{13,6,-15});
            active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,bf::originalTransformPoint(hull,{0,1,-2})));
            image(@"rotors-powered");
            // Hold the hull, camera, LOD and light constant; draw each shaft's
            // previous phase independently to isolate its visible blade pixels.
            for(size_t n=0;n<blades.size();++n){
                auto& pose=blades[n].relative[blades[n].selected];
                const auto current=pose;
                pose=previous[n].at(blades[n].selected);
                image([NSString stringWithFormat:@"rotor-prior-%zu",n]);
                pose=current;
            }
            active->snapshotCamera.reset();
        }
    }
    const auto climb=flight.body.linear.position.y-start.columns[3].y;
    std::cout<<"Huey airborne height gain="<<climb<<" degrees per final gameplay tick and blurred ticks/30:";
    for(size_t n=0;n<blades.size();++n)std::cout<<' '<<flight.graph.model.nodes.at(blades[n].engineNode).name
        <<'='<<travel[n]/30<<'/'<<blurred[n];
    std::cout<<std::endl;
    bf::demand(climb>2,"Rotor test did not achieve liftoff");
    for(size_t n=0;n<blades.size();++n){
        const bool main=flight.graph.model.nodes.at(blades[n].engineNode).name.find("uh1_assaultmainengine")!=std::string::npos;
        bf::demand(blades[n].modDriven&&std::abs(travel[n]/30-(main?154.3:114.3))<1&&blurred[n]==(main?30:0),
            "Powered Huey blade speed or authored blur selection is incorrect");
    }
    return;
}
