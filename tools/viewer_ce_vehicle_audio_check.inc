// SPDX-License-Identifier: GPL-3.0-or-later
// Called after the usual simulation steps in the vehicle gameplay smoke checks.
auto ceRecordingPitch=[&](size_t model,const std::string& file){
    if(!active->vehicleAudio)throw std::runtime_error("Imported vehicle audio could not start: "+active->audioProblem);
    active->vehicleAudio->update(1.f/30,world,world.playerCamera(soldier));
    for(const auto& voice:active->vehicleAudio->audibleGameplaySources())
        if(voice.performance=="ce/vehicle"&&voice.owner==model&&voice.recording=="sound/ce_vehicles/"+file)
            return voice.pitch;
    return 0.f;
};
