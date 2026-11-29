// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_SHORE193")){
    bf::demand(active->surfaceState.z>0&&active->hasAircraftWash,"Active mod did not request a sea state and wash");
    const auto& terrain=active->terrain;
    const float sea=terrain.waterLevel;
    for(float z=32;z<terrain.worldSize-32;z+=8)for(float x=32;x<terrain.worldSize-32;x+=8){
        auto ground=[&](float dx){return terrain.facetedCollisionSurfaceAt(x+dx,z).height;};
        if(ground(0)<=sea+1||ground(8)<=sea||ground(20)>=sea-1||ground(32)>=sea-2)continue;
        bf::V3 from={x,ground(0)+4,z-4},to={x+24,sea,z+4};
        active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(from,to));
        active->surfaceState.x=0;capture(@"coast-start");
        active->surfaceState.x=1.2f;capture(@"coast-moving");
        active->surfaceState.y=0;active->surfaceState.z=0;capture(@"coast-still");
        std::cout<<"PASS mod shoreline viewed at "<<x<<","<<z<<" on "<<terrain.name<<std::endl;
        return;
    }
    throw std::runtime_error("Map lacks a shoreline for the selected camera");
}
