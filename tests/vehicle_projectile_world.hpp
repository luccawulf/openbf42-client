// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../src/vehicle_projectile_world.hpp"
static void vehicleProjectileWorldTests(const std::function<void(const char*,const std::function<void()>&)>& test){
    using namespace bf;
    auto terrain=[](){Terrain t;t.side=4;t.worldSize=4;t.yScale=256;t.waterLevel=-100;t.heightSamples.assign(16,30);t.heights.assign(16,30);t.loadMaterialMap(Bytes(16,2),4);return t;};
    auto definition=[](){VehicleProjectileDefinition d;d.name="fixture";d.model.name=d.name;d.model.nodes.emplace_back();d.model.nodes[0].type="projectile";
        d.lifetime={ParticleDistribution::None,3,0,false};d.gravityModifier=0;d.material=213;return d;};
    test("Projectile impact retains shot-time vehicle source separately from its gun",[=]{
        auto t=terrain();ContactMaterials materials;VehicleWeaponCatalog catalog;auto d=definition();
        auto& gun=catalog.weapons["turret_gun"];gun.name="turret_gun";gun.authoredName="Turret_Gun";
        VehicleProjectileWorld world(catalog,t,materials);unsigned hits=0;
        world.impact=[&](auto,const auto&,auto,ObjectNode& root,const auto&,auto*,auto,auto){
            const auto p=world.projectileForRoot(root);check(bool(p));const auto source=p->damageSource(1./30);
            check(source.player==7&&source.weaponKnown&&source.weaponTemplate=="ParentVehicle");
            check(p->firingWeapon==&gun);++hits;
        };
        VehicleWeaponShot shot;shot.weapon="turret_gun";shot.damageTemplate="ParentVehicle";
        shot.world.columns[3]={1,32,1,1};shot.velocity={0,-90,0};world.spawn(d,shot,nullptr,0,0,{},7);
        shot.damageTemplate="DifferentVehicle"; // Later control changes cannot relabel an in-flight shot.
        world.updateNormal(1.f/30,1./30);world.integrate();world.gatherWorld();world.solveWorld();world.finishFrame();check(hits==1);
    });
    test("A bot's torpedo is set up with its floaters, as the one a player fires",[=]{
        // BF1942's AircraftTorpedo: two FloatingBundles, an Engine and a Wing. Midway's SBD-T bot needs it.
        auto t=terrain();ContactMaterials materials;VehicleWeaponCatalog catalog;auto d=definition();d.pointPhysics=false;
        auto part=[&](const char* type,float y,float z){auto& n=d.model.nodes.emplace_back();n.name=n.type=type;n.parent=0;n.model.columns[3]={0,y,z,1};n.relative=n.model;return &n;};
        for(float z:{-2.f,2.f})part("floatingbundle",3,z)->properties={{"sethullheight","4.3"},{"setfloatmaxlift","5.9"},{"setfloatminlift","5.9"}};
        part("wing",0,-3);
        catalog.projectiles[d.name]=d;VehicleWeaponDefinition rack;rack.name="rack";rack.projectile=d.name;
        VehicleProjectileWorld world(catalog,t,materials);
        const auto made=world.initializeAiWeaponProjectile(rack,0,0);
        // The size a bot aims with reaches the floaters: sqrt(3*3+2*2), not the wing's 3.
        check(made&&std::abs(made->boundingRadius-std::sqrt(13.f))<1e-5f);
        world.finishFrame();check(world.activeCount()==0);
        // A part with a shape or a sound of its own is still refused.
        for(const char* field:{"mesh","sound"}){
            auto other=catalog;auto& floater=other.projectiles[d.name].model.nodes[1];
            if(field[0]=='m')floater.mesh="torpedo";else floater.soundScripts={"torpedo.ssc"};
            VehicleProjectileWorld strict(other,t,materials);bool refused=false;
            try{strict.initializeAiWeaponProjectile(rack,0,0);}catch(const std::exception& e){refused=std::string(e.what()).find("unsupported child")!=std::string::npos;}
            check(refused);
        }
    });
    test("Projectile expiry follows ordinary update and precedes physics without explosion",[=]{
        auto t=terrain();ContactMaterials materials;VehicleWeaponCatalog catalog;auto d=definition();d.lifetime.first=1.f/30;d.model.nodes[0].soundScripts={"test.ssc"};d.tracerScale=50;
        VehicleProjectileWorld world(catalog,t,materials);std::vector<int> order;
        world.soundEvent=[&](const auto& s){check(s.patches.empty());order.push_back(s.stop?4:1);};
        world.event=[&](const auto& e){order.push_back(e.kind==VehicleWeaponEvent::Kind::ProjectileStart?2:5);};
        world.impact=[&](auto,const auto&,auto,auto&,const auto&,auto*,auto,auto){order.push_back(99);};
        VehicleWeaponShot shot;shot.world.columns[3]={1,31,1,1};shot.velocity={0,-90,0};world.spawn(d,shot,nullptr,0);
        world.updateNormal(1.f/30,1./30);world.integrate();world.gatherWorld();world.solveWorld();world.finishFrame();
        check(world.activeCount()==0&&world.visuals().empty()&&order==std::vector<int>({1,2,4,5}));
    });
    test("Point projectile impact notifies before reset and preserves original material override",[=]{
        auto t=terrain();ContactMaterials materials;VehicleWeaponCatalog catalog;auto d=definition();VehicleProjectileWorld world(catalog,t,materials);unsigned hits=0,stops=0;
        world.impact=[&](uint64_t owner,const auto&,V3 launch,ObjectNode& root,const PointProjectileHit& hit,auto* target,size_t,bool objectHit){
            ++hits;check(owner>>63&&world.activeCount()==1&&launch.y==32&&root.worldPosition().y==29);
            check(!objectHit&&!target&&hit.sourceMaterial==213&&hit.targetMaterial==2&&std::fabs(hit.point.y-30)<1e-5f&&hit.relativePoint().y==1);};
        world.event=[&](const auto& e){if(e.kind==VehicleWeaponEvent::Kind::ProjectileStop){++stops;check(hits==1);}};
        VehicleWeaponShot shot;shot.world.columns[3]={1,32,1,1};shot.velocity={0,-90,0};world.spawn(d,shot,nullptr,0);
        world.updateNormal(1.f/30,1./30);world.integrate();world.gatherWorld();world.solveWorld();world.finishFrame();check(hits==1&&stops==1&&world.activeCount()==0);
    });
    test("Point projectile object selection preserves endpoint and contact material fallback",[=]{
        auto t=terrain();ContactMaterials materials;VehicleWeaponCatalog catalog;auto d=definition();d.material=-1;VehicleProjectileWorld world(catalog,t,materials);unsigned hits=0;
        world.pointCandidates=[](const PointProjectileFrame& f,ObjectNode&,ObjectNode*,uint32_t groups,PointProjectileContacts& contacts){
            check(groups==8);contacts.considerObject(f,42,{2,60,1},{},[](uint8_t,V3,V3,uint32_t)->std::optional<CollisionMeshHit>{return CollisionMeshHit{V3{2,60,1},V3{-1,0,0},-1,-1,45,0};},[](V3){return V3{0,0,0};});};
        world.impact=[&](auto,const auto&,V3 launch,ObjectNode& root,const PointProjectileHit& hit,auto*,auto,bool objectHit){++hits;check(objectHit&&hit.target==42&&hit.sourceMaterial==0&&launch.x==1&&root.worldPosition().x==4&&hit.relativePoint().x==-2);};
        VehicleWeaponShot shot;shot.world.columns[3]={1,60,1,1};shot.velocity={90,0,0};world.spawn(d,shot,nullptr,0);
        world.updateNormal(1.f/30,1./30);world.integrate();world.gatherWorld();world.solveWorld();world.finishFrame();check(hits==1);
    });
    test("Projectile water detonation veto keeps projectile active",[=]{
        auto t=terrain();t.waterLevel=40;ContactMaterials materials;VehicleWeaponCatalog catalog;auto d=definition();d.detonateOnWater=false;VehicleProjectileWorld world(catalog,t,materials);unsigned hits=0;
        world.impact=[&](auto,const auto&,auto,auto&,const auto&,auto*,auto,auto){++hits;};
        VehicleWeaponShot shot;shot.world.columns[3]={1,41,1,1};shot.velocity={0,-90,0};world.spawn(d,shot,nullptr,0);
        world.updateNormal(1.f/30,1./30);world.integrate();world.gatherWorld();world.solveWorld();world.finishFrame();check(world.activeCount()==1&&hits==0);
    });
    test("Point response collision notifications preserve registration order",[=]{
        auto t=terrain();ContactMaterials materials;VehicleWeaponCatalog catalog;auto d=definition();VehicleProjectileWorld world(catalog,t,materials);std::vector<uint64_t> ids;
        world.impact=[&](uint64_t id,const auto&,auto,auto&,const auto&,auto*,auto,auto){ids.push_back(id);};
        VehicleWeaponShot shot;shot.world.columns[3]={1,32,1,1};shot.velocity={0,-90,0};auto first=world.spawn(d,shot,nullptr,0),second=world.spawn(d,shot,nullptr,0);
        world.updateNormal(1.f/30,1./30);world.integrate();world.gatherWorld();world.solveWorld();world.finishFrame();check(ids==std::vector<uint64_t>({first,second}));
    });
    test("Projectile expiry queue sorts mixed deadlines and keeps equal posting order",[=]{
        auto t=terrain();ContactMaterials materials;VehicleWeaponCatalog catalog;auto later=definition(),earlier=definition();later.lifetime.first=.02f;earlier.lifetime.first=.01f;
        VehicleProjectileWorld world(catalog,t,materials);std::vector<uint64_t> stopped;
        world.event=[&](const auto& e){if(e.kind==VehicleWeaponEvent::Kind::ProjectileStop)stopped.push_back(e.owner);};
        VehicleWeaponShot shot;shot.world.columns[3]={1,100,1,1};auto a=world.spawn(later,shot,nullptr,0),b=world.spawn(earlier,shot,nullptr,0),c=world.spawn(earlier,shot,nullptr,0);
        world.updateNormal(1.f/30,1./30);check(stopped==std::vector<uint64_t>({b,c,a})&&!world.activeCount());
    });
    test("Full projectile source ignores material90 while ordinary body retains it",[]{
        std::vector<CollisionVertex> points(4);for(auto& p:points){p.position={0,0,0};p.material=45;}
        SoldierObjectSweep sweep{{0,0,0},{0,0,0},{10,0,0},{0,0,0},matrix_identity_float3x3,.1f,{1,0},true,false};SoldierObjectCalls calls;unsigned notified=0,impulses=0;
        calls.query=[](V3,V3,uint32_t)->std::optional<ObjectGeometryHit>{return ObjectGeometryHit{{0,0,0},{-1,0,0},-1,-1,90};};
        calls.firstTangentSpeed=[](V3){return V3{10,0,0};};calls.secondTangentSpeed=[](V3){return V3{0,0,0};};
        calls.firstPosition=calls.secondPosition=[]{return V3{0,0,0};};calls.firstCollision=[&](const auto&){++notified;return true;};calls.secondCollision=[](const auto&){return true;};calls.firstImpulse=[&](const auto&){++impulses;};
        check(visitVehicleObjectContacts(points,sweep,calls,true)==0&&notified==0&&impulses==0);
        check(visitVehicleObjectContacts(points,sweep,calls)==4&&notified==4&&impulses==4);
    });
}
