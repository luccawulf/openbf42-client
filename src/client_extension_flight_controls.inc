// SPDX-License-Identifier: GPL-3.0-or-later
// configureWorldLifecycle can run on restart. The current renderer owns the module.
jeepWorld->modPresentation=modVehiclePresentation;
jeepWorld->aircraftControlExtension=[owner=(__bridge void*)self](const bf::VehicleDynamics& vehicle,
        bf::VehicleTurretInput& input,uint8_t enabled,float seconds){
    auto* runtime=((__bridge Renderer*)owner)->modExtensions.get();
    bf::applyLocalAircraftControlExtension(runtime,vehicle,input,enabled,seconds);
};
jeepWorld->setPropellerFactory(bf::localPropellerFactory(modExtensions.get()));
jeepWorld->botPilotRouteFactory=[owner=(__bridge void*)self](const std::string& root){
    return bf::localBotPilotRoute(((__bridge Renderer*)owner)->modExtensions.get(),root);
};
