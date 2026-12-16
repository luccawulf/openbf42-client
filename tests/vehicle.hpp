// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_seat.hpp"
#include "ce_drive_axes.hpp"
#include "ce_blast_sprites.hpp"
#include "ce_truck_controls.hpp"
#pragma once
#include "vehicle_physics.hpp"
#include "collision_transform.hpp"
#include "vehicle_graph.hpp"
#include "vehicle_entry.hpp"
#include "soldier_terrain.hpp"
#include "soldier_object.hpp"
// Included after the common check helper. Fixtures are arithmetic/adapter
// regressions, not recordings from a running retail game.
static void vehicleTests(const std::function<void(const char*,const std::function<void()>&)>& test) {
    using namespace bf;using simd::float3x3;
    const CarEngineSettings settings{{-5000,5000,5000,55000},10.5f,7,.95f,.4f,1,5};
    auto close=[](float a,float b){return std::fabs(a-b)<.00001f;};
    test("CE blast smoke follows the three original delays and atlas rows", [&]{
        const ce::BlastSprites blast{100,V3{0,0,10},V3{0,0,6}};
        std::vector<ParticleSprite> sprites;
        blast.append(sprites,matrix_identity_float4x4,108);
        if(sprites.size()!=3||sprites[0].texture!="ceblast_flash"||
           !close(sprites[1].uv[0].y,.625f)||!close(sprites[2].uv[0].y,.8125f)||!close(sprites[2].center.y,1))
            throw std::runtime_error("Wrong blast flash, atlas frame or delayed puff");
        sprites.clear();
        blast.append(sprites,matrix_identity_float4x4,145);
        if(sprites.size()!=1||!close(sprites.front().center.y,2))
            throw std::runtime_error("Wrong final smoke puff");
        sprites.clear();
        blast.append(sprites,matrix_identity_float4x4,146);
        if(!sprites.empty())throw std::runtime_error("Blast outlived the source smoke callbacks");
    });
    test("CE driver builds and reverses steering on the vehicle clock",[&]{
        ce::DriveAxes axes;
        axes.sample(true,1,1,.025f);
        check(close(axes.yaw,.05f)&&close(axes.throttle,.05f));
        for(int i=1;i<20;++i)axes.sample(true,1,1,.025f);
        check(close(axes.yaw,1));
        for(int i=0;i<20;++i)axes.sample(true,0,-1,.025f);
        check(close(axes.yaw,0)&&close(axes.throttle,0));
        axes.sample(false,1,-1,.025f);
        check(axes.yaw==0&&axes.throttle==0);
        ce::TruckControls car,truck;
        ce::TruckControls::Input unpowered{.5f,1,0,0,0,false,false,false};
        car.update(unpowered,.1f,true);
        truck.update(unpowered,.05f,false);
        check(car.steering==.5f&&car.drive==0&&truck.steering==0&&truck.drive==0);
    });
    test("vehicle model index retains nested owners and noncontiguous subtrees",[]{
        VehicleModel m;m.nodes.resize(6);m.nodes[0].type="bundle";
        m.nodes[1].parent=0;m.nodes[1].type="playercontrolobject";m.nodes[1].seatedMesh="cockpit";
        m.nodes[2].parent=0;m.nodes[3].parent=1;m.nodes[3].type="playercontrolobject";
        m.nodes[4].parent=2;m.nodes[5].parent=3;VehicleModelIndex index(m);
        check(!index.controlOwner(0)&&!index.controlOwner(4)&&index.controlOwner(1)==1&&index.controlOwner(5)==3);
        check(index.contains(1,5)&&!index.contains(1,2)&&!index.contains(1,4)&&index.contains(4,4));
        check(!index.hasSeatedAncestor(1)&&index.hasSeatedAncestor(3)&&index.hasSeatedAncestor(5)&&!index.hasSeatedAncestor(4));
        m.nodes[3].relative.columns[3].y=20;m.updateTransforms();check(index.controlOwner(5)==3&&index.contains(1,5));
        m.nodes[1].parent=3;bool rejected=false;try{VehicleModelIndex invalid(m);}catch(const std::exception&){rejected=true;}check(rejected);
    });
    test("vehicle reverse bindings preserve shared LOD selection and reject foreign identities",[]{
        VehicleModel m;m.nodes.resize(3);for(size_t i=0;i<3;++i){m.nodes[i].parent=i?0:-1;m.nodes[i].mesh="shared";}
        std::map<std::string,Mesh> meshes;auto& mesh=meshes["shared"];mesh.collisionLods.resize(2);
        mesh.collisionLods[0].vertices.resize(4);mesh.collisionLods[1].vertices.resize(1);
        VehicleCollisionGraph graph(m,meshes);
        for(size_t i=0;i<3;++i)check(graph.index(graph.nodes[i]->object)==i&&graph.resolvedMesh(i)==&mesh&&graph.geometryMesh(i)==&mesh);
        check(graph.vertices(1,1)==&mesh.collisionLods[1]&&graph.nodes[2]->binding->vertices.vertexCount()==1);
        check(graph.vertices(2,255)==&mesh.collisionLods[0]&&graph.nodes[1]->binding->vertices.vertexCount()==4);
        ObjectNode foreign;bool rejected=false;try{graph.index(foreign);}catch(const std::exception&){rejected=true;}check(rejected);
        GeometryBinding unbound;graph.nodes[1]->object.geometry=&unbound;rejected=false;
        try{graph.geometryMesh(1);}catch(const std::exception&){rejected=true;}check(rejected);
        // Dirty resolution may redirect to a different registered node; only the
        // pointer-to-owner mapping is indexed, never the chosen result.
        graph.nodes[1]->object.geometry=&graph.nodes[2]->binding->geometry;graph.nodes[1]->cache.markDirty();
        check(graph.resolvedMesh(1)==&mesh&&graph.nodes[1]->cache.vertices==&graph.nodes[2]->binding->vertices);
    });
    test("Vehicle exit notification window uses exact object and original float timer",[]{
        VehicleExitCollisionWindow window;ObjectNode root,child;child.parent=&root;
        window.remember(root);check(window.matches(root)&&!window.matches(child));
        window.advance(1.99f);check(window.matches(root));
        window.advance(.01f);check(!window.matches(root));
    });
    test("Vehicle view reads retail settings without guessed defaults",[&]{
        auto v=bf::VehicleViewSettings::load("game.setLandSeaMouseSensitivity .25\ngame.setLandSeaMouseInvert 0\n","renderer.fieldOfView 1\n");
        check(v.mouseSensitivity==.25f&&v.fieldOfView==1&&!v.invert);
        bool rejected=false;try{bf::VehicleViewSettings::load("","");}catch(const std::exception&){rejected=true;}check(rejected);
    });
    test("Vehicle restricted exit uses authored side before mirrored side",[&]{
        bf::VehicleExit exit{bf::V3{-1.5f,0,-.8f},bf::V3{0,0,0},true};
        auto world=bf::placementTransform(bf::V3{10,20,30},bf::V3{90,0,0});unsigned calls=0;
        auto result=exit.resolve(world,[&](bf::V3 start,bf::V3 end){++calls;check(simd::all(start==bf::V3{10,20,30}));check(end.y==20.5f);return false;});
        check(result&&calls==1&&result->columns[3].y==20);
        calls=0;result=exit.resolve(world,[&](bf::V3,bf::V3){return ++calls==1;});
        check(result&&calls==2&&result->columns[3].y==20.5f);
        auto expected=bf::originalTransformPoint(world,bf::V3{1.5f,.5f,-.8f});check(simd::length(result->columns[3].xyz-expected)<1e-5f);
        calls=0;result=exit.resolve(world,[&](bf::V3,bf::V3){++calls;return true;});check(!result&&calls==2);
    });
    test("Vehicle entry uses strict centimetre-truncated full 3D distance",[&]{
        check(bf::vehicleEntryDistance({0,0,0},{0,2.299f,0},2.3f)==2.29f);
        check(!bf::vehicleEntryDistance({0,0,0},{0,2.3f,0},2.3f));
        check(!bf::vehicleEntryDistance({0,0,0},{2,2,0},2.3f));
        check(bf::vehicleEntryDistance({0,0,0},{0,0,4},6)==4); // ship entry radius exceeds grid query radius
        check(!bf::vehicleEntryDistance({0,0,0},{0,0,6},6));
        check(bf::vehicleEntryDistance({0,0,0},{0,0,9.009f},20)==9);
        check(!bf::vehicleEntryDistance({0,0,0},{0,0,9.011f},20));
        check(bf::vehicleOccupiedEntryDistance({0,0,0},{0,2.299f,0},2.3f)==2.299f);
        check(!bf::vehicleOccupiedEntryDistance({0,0,0},{0,2.3f,0},2.3f));
        check(bf::vehicleOccupiedEntryDistance({0,0,0},{0,0,9},20)==9);
        check(!bf::vehicleOccupiedEntryDistance({0,0,0},{0,0,9.009f},20));
    });
    test("Willy camera retains authored positive pivot and limits",[&]{
        bf::VehicleNode n;n.relative=bf::placementTransform(bf::V3{-.38f,.95f,-1.25f},bf::V3{0,0,0});
        n.properties={{"setpivotposition","0/.25/.3"},{"setminrotation","-110/-40/0"},{"setmaxrotation","110/10/0"},
            {"setmaxspeed","90/90/0"},{"setacceleration","5000/5000/0"},{"setinputtoyaw","c_PIMouseLookX"},{"setinputtopitch","c_PIMouseLookY"}};
        bf::VehicleSeatCamera camera(n);auto p=camera.relative().columns[3].xyz;
        check(simd::length(p-bf::V3{-.38f,1.2f,-.95f})<1e-6f);
        for(unsigned i=0;i<100;++i)camera.update(1,-1);auto pose=camera.relative();camera.update(0,0);
        for(unsigned i=0;i<4;++i)check(simd::length(camera.relative().columns[i]-pose.columns[i])<1e-6f);
    });
    test("Corsair camera uses zero default pivot and original per-sample free-look reset",[]{
        VehicleNode n;n.relative=placementTransform(V3{.028f,1.202f,.04f},V3{0,0,0});
        n.properties={{"togglemouselook","1"},{"setminrotation","-70/-40/0"},{"setmaxrotation","70/5/0"},
            {"setmaxspeed","90/90/0"},{"setacceleration","5000/-5000/0"},{"setinputtoyaw","c_PIMouseLookX"},{"setinputtopitch","c_PIMouseLookY"}};
        VehicleSeatCamera camera(n);check(simd::length(camera.relative().columns[3].xyz-n.relative.columns[3].xyz)<1e-6f);
        camera.update(1,0,true);auto before=camera.relative();camera.update(1,0,false);auto after=camera.relative();
        float a=std::atan2(before.columns[2].x,before.columns[2].z),b=std::atan2(after.columns[2].x,after.columns[2].z);
        check(std::fabs(b-a*.75f)<1e-6f);for(unsigned i=0;i<100;++i)camera.update(1,1,false);
        check(simd::length(camera.relative().columns[2].xyz-V3{0,0,1})<1e-6f);
    });
    test("disabled M3A1 passenger camera axes retain unused authored bindings",[]{
        VehicleNode n;n.properties={{"setmaxspeed","500/0/0"},{"setacceleration","1000/0/0"},
            {"setinputtoyaw","c_PIMouseLookX"},{"setinputtopitch","c_PIMenuSelect3"}};
        VehicleSeatCamera camera(n);camera.update(1,1);
        check(camera.relative().columns[2].x!=0&&camera.relative().columns[2].y==0);
        n.properties["setmaxspeed"]="500/1/0";
        n.properties["setinputtopitch"]="c_PIUnknown";
        bool rejected=false;try{VehicleSeatCamera unsupported(n);}catch(const std::runtime_error&){rejected=true;}
        check(rejected,"Active unsupported camera binding was silently admitted");
    });
    test("vehicle camera ramps angular speed and holds angle on release",[&]{
        RateVehicleAxis a{-110,110,90,5000,0};a.update(1,.005f);
        check(close(a.speed,25)&&close(a.angle,.125f));a.update(1,1.f/30);
        check(a.speed==90&&close(a.angle,3.125f));a.update(0,1.f/30);
        check(a.speed==0&&close(a.angle,3.125f));
    });
    test("vehicle camera retains speed at limits and reverses through acceleration",[&]{
        RateVehicleAxis a{-40,10,90,5000,0};a.update(1,1);check(a.angle==10&&a.speed==90);
        a.update(-1,.001f);check(a.angle==10&&a.speed==85);
        a.update(-1,1);check(a.angle==-40&&a.speed==-90);
        RateVehicleAxis negative{-110,110,90,-5000,0};negative.update(1,1.f/30);check(close(negative.angle,-3));
    });
    test("vehicle non-resetting axis preserves zero-acceleration and single-wrap branches",[&]{
        RateVehicleAxis a{0,0,90,0,0,200,30};a.update(1,1);check(a.angle==200&&a.speed==30);
        a.constantRotation=1;a.update(0,1);check(a.angle==-129&&a.speed==30);
        a.angle=900;a.update(0,0);check(a.angle==540); // one wrap, not modulo
    });
    test("entry search walks breadth first and excludes nested player owners",[&]{
        VehicleModel m;m.nodes.resize(6);for(size_t i=0;i<6;++i)m.nodes[i].parent=i?0:-1;
        m.nodes[0].type=m.nodes[1].type="playercontrolobject";m.nodes[2].type="bundle";
        m.nodes[3].parent=1;m.nodes[4].parent=2;
        for(size_t i=3;i<6;++i)m.nodes[i].type="entrypoint";
        std::map<std::string,Mesh> meshes;VehicleCollisionGraph graph(m,meshes);
        check(vehicleEntryPoint(graph,0)==5&&vehicleEntryPoint(graph,1)==3);
        m.nodes[5].type="bundle";check(vehicleEntryPoint(graph,0)==4);
        m.nodes[4].type="bundle";check(!vehicleEntryPoint(graph,0));
    });
    test("entry validation uses candidate position and explicit occupancy and Armor state",[&]{
        VehicleModel m;m.nodes.resize(4);m.nodes[0].type="playercontrolobject";
        m.nodes[1].parent=0;m.nodes[1].type="entrypoint";m.nodes[1].properties["setentryradius"]="2";
        m.nodes[2].parent=0;m.nodes[2].type="playercontrolobject";m.nodes[3].parent=2;m.nodes[3].type="entrypoint";
        m.nodes[3].properties["setentryradius"]="2";
        m.nodes[1].relative.columns[3].x=-10;m.nodes[3].relative.columns[3].x=10;m.updateTransforms();
        std::map<std::string,Mesh> meshes;VehicleCollisionGraph graph(m,meshes);
        bool occupied=false,destroyed=false,armor=true;
        VehicleEntryCalls calls{false,[&](size_t i){check(i==0||i==2);return occupied;},
            [&](size_t i)->std::optional<bool>{return i==0&&armor?std::optional<bool>{destroyed}:std::nullopt;}};
        check(validateVehicleEntry(graph,0,V3{2,0,0},.1f,true,calls)==0); // first entry is ten metres away
        check(!validateVehicleEntry(graph,0,V3{0,2.001f,0},100,true,calls));
        check(validateVehicleEntry(graph,3,V3{12,0,0},100,true,calls)==2); // passenger owns its entry
        check(!validateVehicleEntry(graph,3,V3{12,0,0},1,false,calls));
        occupied=true;check(!validateVehicleEntry(graph,3,V3{10,0,0},3,true,calls));occupied=false;
        destroyed=true;check(!validateVehicleEntry(graph,3,V3{10,0,0},3,true,calls));destroyed=false;
        armor=false;check(!validateVehicleEntry(graph,3,V3{10,0,0},3,true,calls));
        check(!validateVehicleEntry(graph,0,V3{0,0,0},3,true,VehicleEntryCalls{true,{},{}}));
    });
    test("vehicle control ramps, returns and clamps at original limits",[&]{
        ResettingVehicleAxis a{-30,30,200,0};a.update(1,1.f/30);check(close(a.angle,6.6666665f));
        for(unsigned i=0;i<10;++i)a.update(1,1.f/30);check(a.angle==30);
        a.update(0,1.f/30);check(close(a.angle,23.333334f));
        for(unsigned i=0;i<10;++i)a.update(0,1.f/30);check(a.angle==0);
        a.update(-1,1);check(a.angle==-30);
    });
    test("negative steering-wheel acceleration reverses target",[&]{
        ResettingVehicleAxis a{-60,60,-180,0};a.update(1,.5f);check(a.angle==-60);a.update(-1,1);check(a.angle==60);
    });
    test("tyre snapshots body correction at contact time, before body solve",[&]{
        VehicleResponse body(1),wheel(2);ContactMaterial material{1,0,0};
        body.accumulate({0,0,0},{0,-1,0},{0,1,0},material,material,-.25f,&body);
        wheel.accumulate({0,0,0},{0,-1,0},{0,1,0},material,material,-.75f,&body);
        body.bodyImpulse(30);check(wheel.secondaryCorrection.y==.25f);
        check(wheel.springCorrection().y==.5f&&wheel.secondaryCorrection.y==0);
        wheel.accumulate({0,0,0},{0,-1,0},{0,1,0},material,material,-.75f,&body);
        check(wheel.springCorrection().y==.75f);
    });
    test("occupied physics and collision traverse distinct orders and prune ownership",[&]{
        VehicleModel m;m.nodes.resize(7);
        for(unsigned i=0;i<7;++i){m.nodes[i].parent=i?0:-1;m.nodes[i].properties={{"hasmobilephysics","1"},{"hasresponsephysics","1"},{"hascollisionphysics","1"}};}
        m.nodes[2].parent=1;m.nodes[3].parent=1;m.nodes[4].type="playercontrolobject";m.nodes[5].parent=4;
        m.nodes[6].parent=3;m.nodes[3].properties["hasmobilephysics"]="0";
        std::map<std::string,Mesh> meshes;VehicleCollisionGraph graph(m,meshes);
        check(graph.playerPhysicsOrder()==std::vector<size_t>({2,1,0}));
        check(graph.playerCollisionOrder()==std::vector<size_t>({0,1,2,3,6}));
        check(graph.playerPhysicsOrder(0,true)==std::vector<size_t>({2,1,5,4,0}));
        graph.nodes[1]->object.flags|=1;
        check(graph.playerPhysicsOrder()==std::vector<size_t>({0}));
        check(graph.playerCollisionOrder()==std::vector<size_t>({0}));
    });
    test("vehicle PCO numbering retains restrictions and stable sorted camera lists",[]{
        VehicleModel m;m.nodes.resize(7);
        for(size_t i=0;i<m.nodes.size();++i)m.nodes[i].parent=i?0:-1;
        m.nodes[0].type="playercontrolobject";m.nodes[0].pcoPositionIds={0,2,0};
        m.nodes[1].type="camera";
        m.nodes[2].type="playercontrolobject";m.nodes[2].properties["pcoid"]="0";
        m.nodes[3].parent=m.nodes[4].parent=2;m.nodes[3].type=m.nodes[4].type="camera";
        m.nodes[5].type="playercontrolobject";m.nodes[6].parent=5;m.nodes[6].type="camera";
        std::map<std::string,Mesh> meshes;VehicleCollisionGraph graph(m,meshes);
        auto root=vehiclePositions(graph,true);
        check(root.size()==1&&root.front().owner==0&&root.front().id==1&&root.front().camera==1&&root.front().seatless);
        check(root.front().allowedPositionIds==std::vector<int>({0,2,0})&&root.front().permits(2)&&!root.front().permits(3));
        auto all=vehiclePositions(graph);
        check(all.size()==3&&all[1].id==0&&all[1].camera==3&&all[1].cameras==std::vector<size_t>({3,4})&&all[1].permits(8));
        m.nodes[4].properties["cameraid"]="-2";all=vehiclePositions(graph);
        check(all[1].camera==4&&all[1].cameras==std::vector<size_t>({4,3}));
        // findCameras includes explicitly reassigned descendants, even under
        // a nested PCO; each owner's list starts at that owner's own subtree.
        m.nodes[3].properties["pcoid"]="1";all=vehiclePositions(graph);
        check(all[0].cameras==std::vector<size_t>({1,3})&&all[1].cameras==std::vector<size_t>({4}));
    });
    test("seat attachment uses original first-child sibling-before-child recursion",[]{
        VehicleModel m;m.nodes.resize(6);
        m.nodes[0].type="playercontrolobject";
        m.nodes[1].parent=m.nodes[3].parent=m.nodes[5].parent=0;
        m.nodes[2].parent=1;m.nodes[4].parent=3;
        m.nodes[2].type=m.nodes[4].type="seatobject";m.nodes[5].type="camera";
        std::map<std::string,Mesh> meshes;VehicleCollisionGraph graph(m,meshes);
        check(vehiclePositions(graph).front().seat==4);
        graph.nodes[3]->object.flags|=1;
        check(vehiclePositions(graph).front().seat==2);
    });
    test("vehicle hierarchy rotates a wheel around its own steering parent",[&]{
        VehicleModel m;m.nodes.resize(3);m.nodes[0].relative=placementTransform(V3{1,2,3},V3{20,0,0});
        m.nodes[1].parent=0;m.nodes[1].relative=placementTransform(V3{.6f,.11f,1},V3{30,0,0});
        m.nodes[2].parent=1;m.nodes[2].relative=placementTransform(V3{0,-.599f,0},V3{0,0,0});m.updateTransforms();
        auto p=originalTransformPoint(m.nodes[1].model,V3{0,-.599f,0});check(simd::length(p-m.nodes[2].model.columns[3].xyz)<1e-6f);
        auto before=m.nodes[2].model.columns[3].xyz;m.nodes[1].relative=placementTransform(V3{.6f,.11f,1},V3{-30,0,0});m.updateTransforms();
        check(simd::length(before-m.nodes[2].model.columns[3].xyz)<1e-6f);
    });
    test("retail car curves retain knots and weighted interpolation",[&]{
        auto t=CarEngine::torqueCurve(),r=CarEngine::ratioCurve();
        check(close(t[0],.7f)&&close(t[10],.8f)&&close(t[30],.9f)&&close(t[60],1)&&close(t[85],.85f)&&close(t[100],.7f));
        check(close(t[20],.85f)&&close(t[70],.94f));
        check(close(r[20],3.5f)&&close(r[40],2.2f)&&close(r[60],1.5f)&&close(r[80],1.1f)&&close(r[100],.94f));
        check(close(r[30],2.85f));
    });
    test("all five car ratios and reverse torque use original curves",[&]{
        CarEngine e(settings);const float ratio[]={7,11.136363f,16.333334f,22.272726f,26.063831f};
        for(unsigned i=0;i<5;++i){e.gear=i+1;check(close(e.currentRatio(),ratio[i]));}
        e.rpm=.6f;check(e.currentTorque()==10.5f);e.rpm=-.6f;check(e.currentTorque()==10.5f);
        e.rpm=1.2f;check(close(e.currentTorque(),7.35f));
    });
    test("empty and disabled engines ignore player throttle",[&]{
        CarEngine e(settings);e.inputUpdate(1,1.f/30);check(e.rpm==0&&e.settings.throttle.angle==0);
        e.running=true;e.disabled=true;e.inputUpdate(1,1.f/30);check(e.rpm==0&&e.settings.throttle.angle==0);
    });
    test("first car tick retains original throttle and RPM smoothing",[&]{
        CarEngine e(settings);e.running=true;e.inputUpdate(1,1.f/30);
        check(close(e.settings.throttle.angle,1833.33337f)&&close(e.rpm,.018333334f)&&close(e.clutch,.96666664f));
    });
    test("wheel feedback clamps then averages in contact order",[&]{
        CarEngine e(settings);e.rpm=.6f;
        check(e.wheelFeedback({0,0,100},{0,0,1})==1&&e.feedback==.99f);
        check(e.wheelFeedback({0,0,-100},{0,0,1})==-1);
        check(close(e.feedback,-.004949995f)&&e.feedbackCount==2);
        float old=e.feedback;e.running=true;e.inputUpdate(0,1.f/30);
        check(e.previousFeedback==old&&e.feedback==0&&e.feedbackCount==0);
    });
    test("opposing throttle brakes; zero throttle does not force velocity to zero",[&]{
        CarEngine e(settings);e.running=true;e.rpm=.5f;e.inputUpdate(-1,1.f/30);check(e.braking);
        auto wheel=vehicleWheelRequest(4,V3{1,0,5},V3{0,1,0},V3{0,0,1},V3{1,0,0},&e);
        check(simd::all(wheel.correction==V3{-1,0,-5})&&simd::all(wheel.rollingVelocity==V3{0,0,0}));
        e.inputUpdate(0,1.f/30);check(!e.braking&&e.rpm>0);
    });
    test("gear shifts obey clutch, thresholds and one shift per update",[&]{
        CarEngine e(settings);e.running=true;e.rpm=1.1f;e.clutch=1;e.inputUpdate(1,.01f);check(e.gear==1);
        e.clutch=0;e.inputUpdate(1,.01f);check(e.gear==2);
        e.inputUpdate(1,.01f);check(e.gear==3);
        e.rpm=0;e.inputUpdate(0,.01f);check(e.gear==2);
        e.rpm=-.5f;e.inputUpdate(-1,.01f);check(e.gear==1);
    });
    test("front wheel removes sideways motion and preserves free rolling",[&]{
        auto wheel=vehicleWheelRequest(2,V3{3,0,8},V3{0,1,0},V3{0,0,1},V3{1,0,0});
        check(simd::all(wheel.correction==V3{-3,0,0})&&simd::all(wheel.rollingVelocity==V3{0,0,8}));
    });
    test("rear wheel clutch blends engine request with existing rolling speed",[&]{
        CarEngine e(settings);e.rpm=1;e.clutch=1;
        auto wheel=vehicleWheelRequest(4,V3{3,0,9},V3{0,1,0},V3{0,0,1},V3{1,0,0},&e);
        check(simd::all(wheel.correction==V3{-3,0,-1})&&wheel.rollingVelocity.z==8);
        e.clutch=0;wheel=vehicleWheelRequest(4,V3{3,0,9},V3{0,1,0},V3{0,0,1},V3{1,0,0},&e);check(wheel.rollingVelocity.z==7);
    });
    test("car grip scales linearly with normal Y unlike soldier grip",[&]{
        auto level=vehicleContactLimits(1,.8f,30),slope=vehicleContactLimits(.5f,.8f,30);
        check(slope.sticking==level.sticking*.5f&&slope.sliding==level.sliding*.5f);
        check(close(level.sticking,.5892f)&&close(level.sliding,.3928f));
    });
    test("retail wheel spin uses radius, single wrap and outlier gate",[&]{
        GeometryBounds b{{-.2f,-.5f,-.5f},{.2f,.5f,.5f}};
        check(spinVehicleWheel(355,5,b)==5&&spinVehicleWheel(-355,-5,b)==-5);
        check(spinVehicleWheel(20,10001,b)==20);
        b.maximum.y=b.minimum.y;check(spinVehicleWheel(0,1,b)==20);
    });
    test("spring compression pushes root up and damping is history-dependent",[&]{
        VehicleSpring s{V3{0,-.5f,0},V3{0,0,0},25,5};auto parent=placementTransform(V3{.6f,1,1},V3{0,0,0});
        auto first=s.update(parent,{0,1,0},{.6f,.7f,1},-14.729999542236328f,1.f/30);
        check(close(first.error.y,-.2f)&&first.acceleration.y>37&&first.acceleration.y<38);
        auto second=s.update(parent,{0,1,0},{.6f,.7f,1},-14.729999542236328f,1.f/30);
        check(second.acceleration.y>7&&second.acceleration.y<8);
        auto released=s.update(parent,{0,1,0},{.6f,.5f,1},-14.729999542236328f,1.f/30);
        check(released.acceleration.y< -29.9f);
    });
    test("off-center acceleration creates torque without dividing by mass",[&]{
        PositionalPhysics p;VehicleRotation r;r.addAcceleration(p,{1,0,0},{0,10,0});
        check(simd::all(p.acceleration==V3{0,10,0})&&simd::all(r.acceleration==V3{0,0,10}));
    });
    test("vehicle rotational inertia uses original geometry dimensions",[&]{
        PositionalPhysics p;VehicleRotation r;r.acceleration={0,0,10};GeometryBounds b{{-1,-2,-3},{1,2,3}};
        auto m=r.integrate(p,matrix_identity_float3x3,b,{1,1,1},.1f);
        check(close(r.velocity.z,.15f)&&simd::all(r.acceleration==V3{0,0,0})&&p.frictionCount==0);
        check(std::fabs(m.columns[0].y)>.01f);
    });
    test("large angular friction retains only pre-gate forward projection",[&]{
        PositionalPhysics p;p.rotationalFriction={201,0,201};VehicleRotation r;GeometryBounds b{{-1,-1,-1},{1,1,1}};
        r.integrate(p,matrix_identity_float3x3,b,{1,1,1},.01f);
        check(r.velocity.x==0&&r.velocity.y==0&&r.velocity.z>.75f);
    });
    test("nonfinite angular forces are cleared before integration",[&]{
        PositionalPhysics p;p.rotationalFriction={0,NAN,0};VehicleRotation r;r.acceleration={INFINITY,0,0};
        r.integrate(p,matrix_identity_float3x3,GeometryBounds{{-1,-1,-1},{1,1,1}},{1,1,1},.01f);check(simd::all(r.velocity==V3{0,0,0}));
    });
    test("angular drag opposes each axis without adding linear force",[&]{
        VehicleRotation r;r.velocity={1,2,3};r.applyDrag(matrix_identity_float3x3,{{-1,-2,-3},{1,2,3}},0,1.5f,2500);
        check(simd::all(r.acceleration<V3{0,0,0}));
    });
    test("spring contact corrects only spring position and caps penetration",[&]{
        VehicleResponse r(2);r.accumulate({0,-.5f,0},{0,-4,0},{0,1,0},{1,0,0},{1,0,0},-2);
        auto d=r.springCorrection();check(simd::all(d==V3{0,1,0})&&r.contacts.count==1&&r.contacts.meanVelocity.y==-4);
        check(simd::all(r.contacts.normalVelocityCorrection==V3{0,0,0}));
    });
    test("zero-penetration body contact queues no bounce acceleration",[&]{
        VehicleResponse r(1);r.accumulate({0,-1,0},{0,-4,0},{0,1,0},{1,0,0},{1,0,0},0);
        auto i=r.bodyImpulse(30);check(simd::all(i.acceleration==V3{0,0,0})&&r.contacts.count==1);
    });
    test("projectile contact orientation samples pitch before roll and clears the torque arm last",[&]{
        VehicleResponse response(1);response.contacts.meanNormal={.2f,.9f,.3f};response.contacts.meanPoint={1,-2,3};
        auto world=placementTransform(V3{4,5,6},V3{32,28,-17});auto initial=world;unsigned writes=0;
        auto forward=world.columns[2].xyz;float pitch=10.f*std::clamp(std::fma(forward.z,.3f,std::fma(forward.x,.2f,forward.y*.9f)),-1.f,1.f);
        auto pitched=originalRotateAboutAxis({world.columns[0].xyz,world.columns[1].xyz,world.columns[2].xyz},world.columns[0].xyz,pitch);
        response.orientProjectile(world,[&](const M4& pose){
            ++writes;check(simd::all(response.contacts.meanPoint==V3{1,-2,3}));
            check(simd::all(pose.columns[3]==initial.columns[3]));
            if(writes==1)for(unsigned i=0;i<3;++i)check(simd::all(pose.columns[i].xyz==pitched.columns[i]));
            world=pose;
        });
        auto right=pitched.columns[0];float roll=-10.f*std::clamp(std::fma(right.z,.3f,std::fma(right.x,.2f,right.y*.9f)),-1.f,1.f);
        auto expected=originalRotateAboutAxis(pitched,pitched.columns[2],roll);
        check(writes==2&&simd::all(response.contacts.meanPoint==V3{0,0,0}));
        for(unsigned i=0;i<3;++i)check(simd::all(world.columns[i].xyz==expected.columns[i]));
    });
    test("car response preserves callback order and next-tick feedback",[&]{
        VehicleResponse r(4);CarEngine e(settings);e.rpm=.5f;e.clutch=0;std::string order;
        r.accumulate({0,-.4f,0},{1,-2,4},{0,1,0},{1,0,.1f},{1,0,.1f},-.1f);r.springCorrection();
        VehicleResponse::Calls c;c.resistance=[&](V3){order+='r';};c.spin=[&](float){order+='s';};
        c.friction=[&](V3){check(e.feedbackCount==1&&r.contacts.count==1);order+='f';};c.wake=[&]{order+='w';};
        GeometryBounds b{{-.2f,-.5f,-.5f},{.2f,.5f,.5f}};r.friction(-14.73f,30,100,{0,0,1},{1,0,0},&b,&e,c);
        check(order=="rsfw"&&r.contacts.count==0&&r.contacts.material.resistance==.1f);
    });
    test("vehicle terrain uses all four wheel points and their own materials",[&]{
        Terrain t;t.side=4;t.worldSize=8;t.yScale=256;t.seaFloorLevel=0;t.heightSamples.assign(16,10);t.loadMaterialMap(std::vector<uint8_t>(16,3),4);
        std::vector<CollisionVertex> points={{{-.2f,0,0},41,{}},{{.2f,0,0},42,{}},{{0,.5f,0},43,{}},{{0,-.5f,0},44,{}}};
        unsigned seen=0;auto count=visitVehicleTerrainContacts(t,points,matrix_identity_float3x3,V3{4,9,4},
            [](V3){return V3{0,-1,0};},[&](const auto& c){check(c.vertex==seen&&c.bodyMaterial==41+seen&&c.terrainMaterial==3&&c.invokesCollisionCallback);++seen;});
        check(count==4&&seen==4);
    });
    test("vehicle terrain meshes with one to three vertices check only first",[&]{
        Terrain t;t.side=4;t.worldSize=8;t.yScale=256;t.seaFloorLevel=0;t.heightSamples.assign(16,10);t.loadMaterialMap(std::vector<uint8_t>(16,3),4);
        for(unsigned n=0;n<=4;++n) {
            std::vector<CollisionVertex> points(n,CollisionVertex{V3{0,0,0},41,{}});unsigned seen=0;
            auto count=visitVehicleTerrainContacts(t,points,matrix_identity_float3x3,V3{4,10,4},[](V3){return V3{0,0,0};},
                [&](const auto& c){check(!c.invokesCollisionCallback&&c.penetration==0);++seen;});
            check(count==(n==0?0:n<=3?1:4)&&seen==count);
        }
    });
    test("vehicle object impacts retain face normal for every vertex",[&]{
        std::vector<CollisionVertex> points(4,CollisionVertex{V3{1,0,1},41,{}});
        SoldierObjectSweep sweep{V3{4,4,4},V3{4,4,4},V3{0,0,1},V3{0,0,0},matrix_identity_float3x3,1.f/30,{1,0},true,false};
        SoldierObjectCalls calls;unsigned impulses=0,queries=0;std::string order;
        calls.query=[&](V3,V3,uint32_t material)->std::optional<ObjectGeometryHit>{check(material==(queries?17u:1u));++queries;return ObjectGeometryHit{V3{4,4,5},V3{0,0,-1},-.2f,-.6f,17};};
        calls.firstTangentSpeed=[&](V3){order+='a';return V3{0,0,1};};calls.secondTangentSpeed=[&](V3){order+='b';return V3{0,0,0};};
        calls.firstPosition=[]{return V3{4,4,4};};calls.secondPosition=[]{return V3{4,4,5};};
        calls.firstCollision=[&](const auto& c){check(c.firstMaterial==41&&c.secondMaterial==17);order+='c';return true;};
        calls.secondCollision=[&](const auto& c){check(c.velocity.z==-1);order+='d';return true;};
        calls.firstImpulse=[&](const auto& c){check(simd::all(c.normal==V3{0,0,-1})&&c.penetration==-.2f&&c.vertex==impulses);++impulses;order+='i';};
        check(visitVehicleObjectContacts(points,sweep,calls)==4&&impulses==4&&order=="bacdibacdibacdibacdi");
        points.resize(3);impulses=queries=0;order.clear();check(visitVehicleObjectContacts(points,sweep,calls)==1&&impulses==1);
    });
    test("vehicle geometry selects DistCompare cockpit beneath outer Compare2 LOD",[&]{
        VehicleModel model;model.nodes.resize(6);model.nodes[0].type="playercontrolobject";
        model.nodes[0].properties={{"hasresponsephysics","1"},{"hasmobilephysics","1"},{"hascollisionphysics","1"}};
        for(unsigned i=1;i<5;++i)model.nodes[i].parent=i-1;
        model.nodes[1].type="lodobject";model.nodes[1].lodSelectorClass=distanceCompare2LodSelectorClass;
        model.nodes[2].type="bundle";model.nodes[3].type="lodobject";model.nodes[3].lodSelectorClass=distanceCompareLodSelectorClass;
        model.nodes[4].mesh="hull";model.nodes[5].parent=2;model.nodes[5].mesh="wheel";model.nodes[5].properties=model.nodes[0].properties;
        std::map<std::string,Mesh> meshes;for(auto name:{"hull","wheel"}){auto& m=meshes[name];m.collisionLods.resize(1);m.collisionLods[0].vertices.resize(4);}
        VehicleCollisionGraph graph(model,meshes);check(graph.resolvedMesh(0)==&meshes.at("hull"));
        check(graph.responseOrder()==std::vector<size_t>({0,5})&&graph.worldPhysicsOrder()==std::vector<size_t>({5,0}));
        model.nodes[3].lodSelectorClass=distanceLodSelectorClass;VehicleCollisionGraph wrong(model,meshes);check(!wrong.resolvedMesh(0));
    });
    const VehicleRootPhysics::Parameters rootParameters{-14.73f,1,0,2500,0,V3{0,0,0},V3{1,1,1},{{-1,-1,-2},{1,1,2}},100};
    test("mesh radius ignores unordered corners after a zero template scale",[&]{
        GeometryBounds original{{-2,-1,-1},{1,1,1}};V3 zeroHeight={1,0,1};
        auto box=original.rescaled(zeroHeight,zeroHeight);
        check(std::isnan(box.minimum.y)&&std::isnan(box.maximum.y)&&box.originRadius()==0);
        original.maximum.x=NAN;check(close(original.originRadius(),std::sqrt(6.f)));
    });
    test("rigid body queries geometry on both sides of the position write",[&]{
        VehicleRootPhysics root;auto parameters=rootParameters;parameters.drag=1;
        root.linear.velocity={2,0,0};root.angular.acceleration={0,10,0};
        std::optional<GeometryBounds> selected;std::string order;
        root.update(matrix_identity_float3x3,parameters,.1f,[&](V3){
            order+='p';selected=parameters.bounds;
        },[&](simd::float3x3){order+='r';},[&]{order+='g';return selected;});
        check(order=="gpgr"&&root.linear.velocity.x==2);
        check(close(root.angular.velocity.y,.15f)); // 1 / ((2^2 + 4^2) / 3).
    });
    test("missing hull uses constant inertia and a strict angular step limit",[&]{
        PositionalPhysics linear;VehicleRotation rotation;
        constexpr float inertia=.03140000253915787f;
        for(float torque:{1000.0f,1001.0f}){
            rotation.velocity={0,0,0};linear.rotationalFriction={0,torque,0};linear.frictionCount=2;
            rotation.integrate(linear,matrix_identity_float3x3,std::nullopt,V3{1,9,1},inertia);
            check(rotation.velocity.y==(torque==1000.f?1000.f:0.f)&&linear.frictionCount==0);
        }
    });
    test("simple rigid body uses radial drag and consults geometry only after translation",[&]{
        VehicleRootPhysics root;auto parameters=rootParameters;parameters.drag=10;parameters.mass=2;
        root.linear.velocity={3,0,0};root.angular.acceleration={0,.03140000253915787f,0};std::string order;
        auto expected=root.linear;expected.applySimpleDrag(parameters.wind,.1f,1,parameters.drag,parameters.mass);expected.updatePosition(.1f);
        root.update(matrix_identity_float3x3,parameters,.1f,[&](V3){order+='p';},[&](simd::float3x3){order+='r';},
            [&]{order+='g';return parameters.bounds;},true);
        check(order=="pgr"&&root.linear.velocity.x==expected.velocity.x&&close(root.angular.velocity.y,.1f));
    });
    test("flat geometry follows the drag and force finite checks",[&]{
        VehicleRootPhysics root;auto parameters=rootParameters;parameters.drag=1;parameters.bounds={{-1,0,-1},{1,0,1}};
        root.linear.velocity={3,0,0};root.angular.acceleration={0,1,0};
        root.update(matrix_identity_float3x3,parameters,.1f,[](V3){},[](simd::float3x3){});
        check(root.linear.velocity.x==3&&root.angular.velocity.y==0);
        parameters.immersion=1;root.linear.velocity={0,2,0};
        root.update(matrix_identity_float3x3,parameters,.1f,[](V3){},[](simd::float3x3){});
        check(std::isfinite(root.linear.velocity.y)&&root.linear.velocity.y<2);
    });
    test("vehicle gravity queues after position and rotational integration",[&]{
        VehicleRootPhysics root;std::string order;root.linear.acceleration={0,3,0};root.angular.acceleration={0,2,0};
        root.update(matrix_identity_float3x3,rootParameters,.1f,[&](V3){check(root.linear.acceleration.y==3);order+='p';},
            [&](simd::float3x3){check(root.linear.acceleration.y==0&&root.linear.frictionCount==0);order+='r';});
        check(order=="pr"&&close(root.linear.velocity.y,.3f)&&root.linear.acceleration.y==-14.73f);
    });
    test("vehicle sleep thresholds are strict and negative count is persistent",[&]{
        VehicleRootPhysics root;root.sleepiness=1;root.linear.velocity={.499f,0,0};unsigned writes=0;
        auto position=[&](V3){++writes;};auto rotation=[&](simd::float3x3){++writes;};
        root.update(matrix_identity_float3x3,rootParameters,.1f,position,rotation);check(root.sleepiness==0&&writes==0&&root.linear.acceleration.y==0&&root.linear.velocity.x==0);
        root.sleepiness=1;root.linear.velocity={.5f,0,0};root.update(matrix_identity_float3x3,rootParameters,.1f,position,rotation);check(root.sleepiness==100&&writes==1);
        const auto held=root.linear.position;
        root.sleepiness=-1;root.linear.acceleration={4,9,2};root.angular.velocity={0,2,0};
        root.update(matrix_identity_float3x3,rootParameters,.1f,position,rotation);
        check(root.sleeping()&&root.sleepiness==-1&&writes==1&&simd::all(root.linear.position==held)&&
            simd::length(root.linear.velocity)==0&&simd::length(root.linear.acceleration)==0&&simd::length(root.angular.velocity)==0);
    });
    test("engine wake uses absolute RPM and preserves permanent awake state",[&]{
        VehicleRootPhysics root;root.sleepiness=0;root.engineWake(.049f,100);check(root.sleepiness==0);
        root.engineWake(-.05f,100);check(root.sleepiness==100);root.sleepiness=-1;root.engineWake(1,100);check(root.sleepiness==-1);
    });

}
