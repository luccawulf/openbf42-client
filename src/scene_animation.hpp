// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_turret.hpp"
#include <array>
#include <set>
namespace bf {
struct EagleTrainRoute {
    std::string train,platform;
    V3 startPlatform,destination;
    float scale,maxSpeed,acceleration,braking,brakingRange;
    std::array<std::string,2> coachNames;
    std::array<std::string,4> sounds; // steam, departure, engine loop, whistle
    static EagleTrainRoute read(const Bytes&,const std::string& prefix);
};
// Normal-frequency scenery components. The Scene must outlive this object and
// its collision/render consumers; construct before those consumers so only
// moving descendants leave the immutable rendering batches.
class SceneAnimation {
    struct Rotation {size_t object;VehicleTurret state;};
    Scene& scene;
    std::vector<Rotation> rotations,initialRotations;
    struct Pose {M4 relative,world;};
    std::vector<Pose> initialObjectPoses;
    std::vector<M4> initialInstancePoses;
    std::vector<Collider> initialColliders;
    std::vector<size_t> movingObjects,movingInstances,movingColliders;
    std::vector<bool> changed;
    std::optional<EagleTrainRoute> train;
    size_t trainIndex=SIZE_MAX;
    uint64_t platformId=0;
    enum class Journey {Parked,Running,Arrived} journey=Journey::Parked;
    std::set<uint64_t> coaches;
    uintptr_t rider=0;
    unsigned contactRefresh=18,steamTicks=73,runningTicks=0;
    double trainTicks=0;
    float speed=0,acceleration=0;
    bool updateTrain(float seconds);
public:
    explicit SceneAnimation(Scene&,std::optional<EagleTrainRoute> route={});
    bool hasStationTrigger() const{return platformId!=0;}
    void playerTouched(uint64_t objectId,uintptr_t actor=0);
    const EagleTrainRoute* trainRoute()const{return train?&*train:nullptr;}
    std::function<void(uintptr_t,V3)> carryTrainRider;
    std::function<void(const std::string&,V3,bool)> trainSound;
    std::function<void(V3)> moveTrainSounds;
    void updateNormal(float seconds);
    // Native restartMap adapter: restore the initial authored scenery without
    // reparsing/replacing shared geometry. Call after disposing the old world.
    void reset();
    size_t componentCount() const{return rotations.size();}
    std::optional<V3> rotationAngles(uint64_t objectId) const;
    std::optional<float> rotationSoundModifier(uint64_t objectId) const;
    // Unsupported components remain explicit; their meshes are retained at
    // the authored pose. No name-specific animation or fallback speed.
    std::map<uint64_t,std::string> unsupported;
};
}
