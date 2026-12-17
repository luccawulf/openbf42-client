// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ce_wheel_settings.hpp"
#include "ce_campaign_route.hpp"
#include "scene.hpp"
#include "object_spawner.hpp"
#include <memory>
#include <set>
namespace bf {
struct ConquestCatalog;
struct VehicleVariantTrees;
// AnimatedBundleTemplate::addSkeletonIK is inherited by FireArms; plain
// AnimatedBundle children also use it (including passenger hand anchors).
struct SkeletonIKDeclaration {
    std::string bone;
    V3 position={0,0,0},rotation={0,0,0};
    int childIndex=-1;
    std::optional<M4> rigidChildRelative={};
    std::string source={};
    size_t line=0;
};
// The model catalogue retains the original child hierarchy and declarations.
// This is an initial-spawn/rendering projection, not a running CON interpreter.
struct VehicleWinchLink {
    std::string mesh;
    V3 scale;
    float length,stiffness,damping;
};
struct VehicleNode {
    std::string name,type,source,mesh;
    // Authored internal cockpit is a rendering alternative, never collision geometry.
    std::string seatedMesh;
    // An authored empty internal child still selects child1 and hides child0.
    bool seatedAlternative=false;
    // Local station occupancy controls this alternative independently of camera mode.
    bool seatedUntilExit=false;
    M4 seatedRelative=matrix_identity_float4x4;
    V3 seatedScale={1,1,1};
    int parent=-1;
    uint32_t lodSelectorClass=0;
    M4 relative=matrix_identity_float4x4,model=matrix_identity_float4x4;
    V3 meshScale={1,1,1};
    std::map<std::string,std::string> properties;
    // Resolved relative to each declaring CON file, preserving repeated loads.
    std::vector<std::string> soundScripts;
    std::optional<VehicleWinchLink> winchLink;
    std::string animatedSkin;
    // Resolved model nodes in authored ObjectTemplate.useAsBone order.
    std::vector<size_t> animationBoneNodes;
    // PlayerControlObjectTemplate::addPcoPosId appends; a scalar map cannot
    // represent this current-position allowlist or preserve its order.
    std::vector<int> pcoPositionIds;
    // addToCollisionGroup ORs each authored argument; it is not a scalar
    // property overwrite. Shared bits exclude a response pair.
    uint32_t collisionGroups=0;
    uint32_t seatFlags=0; // SeatObjectTemplate::setSeatFlags ORs repeated commands.
    bool usesSoldierWeapons=false;
    std::optional<SupplyDepotDefinition> supply;
    // Declaration ordinal under the parent before renderer-only omissions.
    // Required by AnimatedBundleTemplate IK's getNoTemplates()-1 scope.
    int authoredChildIndex=-1;
    std::vector<SkeletonIKDeclaration> skeletonIKDeclarations;
    size_t sourceLine=0;
    std::optional<std::string> standardGeometryFile; // Authored GeometryTemplate.file, before archive-path normalization.
    std::string authoredName; // Original-case template name retained for attribution.
    float scalar(const std::string&) const;
    bool initiallyVisible()const{auto it=properties.find("createinvisible");return it==properties.end()||it->second!="1";}
    V3 vector(const std::string&) const;
};
struct VehicleDestroyedRender {
    size_t lodNode=0,armorNode=0;
    // Alternate rendering tree only: parent indices refer to this vector.
    // Root model transforms inherit the intact LodObject's current pose.
    std::vector<VehicleNode> nodes;
};
// Distance-only visual selectors whose children are geometry leaves. Physical
// collision retains the separate forced-highest graph.
struct VehicleDistanceRender {
    size_t lodNode=0;
    std::vector<float> squaredDistances;
    std::vector<VehicleNode> levels;
};
// Native widescreen presentation classification, after original LOD selection:
// an authored near-only visual whose farther alternatives are all empty.
bool vehicleDistanceInteriorLeaf(const VehicleDistanceRender&,size_t selected);
struct VehicleEngineRender {
    size_t engineNode=0,lodNode=0;
    std::vector<float> comparisons;
    // Each level is a separate retained object tree, as in LodObject. Its
    // first relative pose rotates independently while that level is selected.
    std::vector<std::vector<VehicleNode>> levels;
};
// Identity of an authored initial ObjectSpawner instance, retained separately
// from the spawned object's hierarchy. Copies of a projected model preserve
// identity; a reduced test catalogue may omit its parent instance.
struct VehicleSpawnerPlacement {
    std::string name,source;
    std::shared_ptr<const VehicleSpawnerPlacement> parent;
    size_t parentNode=0;
    M4 relative=matrix_identity_float4x4; // Absolute for a map-level spawner.
    V3 spawnOffset={0,0,0}; // Original adds this in WORLD axes.
    bool holdObject=false,active=true;
    int remaining=-1; // Authored nrOfObjectToSpawn, after the initial spawn.
    bool teamOnVehicle=false; // ObjectSpawnerTemplate+0x1cd; distinct from spawn selection team.
    ObjectSpawnerDefinition definition; // Original ordered template properties, before the initial spawn.
    int team=0,groupId=-1; // Placed Object.setTeam / Object.setOSId; nested spawners retain their template team.
};
struct VehicleModel {
    std::string name,spawner;
    unsigned team=0;
    M4 world=matrix_identity_float4x4;
    std::vector<VehicleNode> nodes;
    std::vector<VehicleDestroyedRender> destroyedRender;
    std::vector<VehicleEngineRender> engineRender;
    std::vector<VehicleDistanceRender> distanceRender;
    // Preload is not object construction. Keep every authored leaf variant
    // behind a meshless slot until the live factory advances the shared cycle.
    struct LeafVariants {size_t node=0;std::string baseName;std::vector<VehicleNode> alternatives;};
    std::vector<LeafVariants> leafVariants;
    // Numbered children can own complete, differently shaped object hierarchies.
    std::shared_ptr<const VehicleVariantTrees> variantTrees;
    std::shared_ptr<const VehicleSpawnerPlacement> spawnPlacement;
    // Authored child spawners in declaration order. Template-only models have
    // no instance parent; a live factory supplies their new parent identity.
    std::vector<std::shared_ptr<const VehicleSpawnerPlacement>> spawnChildren;
    // Recompute descendants after modifying local steering/wheel transforms.
    void updateTransforms();
    size_t find(const std::string&) const;
};
struct VehicleVariantTrees {
    struct Outcome {VehicleModel model;unsigned finalOrdinal;};
    // Indexed by the first actual child selection. It bounds all possible
    // outcomes because the original shares a single increment-and-wrap ordinal.
    std::vector<Outcome> outcomes;
};
VehicleModel materializeVehicleVariants(const VehicleModel&,unsigned& constructionOrdinal);
// Native lookup index of a finalized model's immutable hierarchy. Rebuild when
// loading/replacing a model; poses, damage, LOD selection and update order stay
// live in their existing owners. This is not an original-game runtime cache.
class VehicleModelIndex {
public:
    explicit VehicleModelIndex(const VehicleModel&);
    std::optional<size_t> controlOwner(size_t node) const {return entries.at(node).owner;}
    bool contains(size_t ancestor,size_t node) const {
        const auto& a=entries.at(ancestor);const auto& n=entries.at(node);
        return a.begin<=n.begin&&n.begin<a.end; // Includes the ancestor itself.
    }
    bool hasSeatedAncestor(size_t node,bool inside=true) const {
        const auto& entry=entries.at(node);
        return inside?entry.seatedAncestor:entry.seatedUntilExitAncestor;
    }
private:
    struct Entry {std::optional<size_t> owner;size_t begin=0,end=0;bool seatedAncestor=false,seatedUntilExitAncestor=false;};
    std::vector<Entry> entries;
};
struct VehicleModels {
    std::vector<VehicleModel> vehicles;
    std::set<std::string> spawnerEffectResources,vehicleEffectResources;
    // Placed ObjectSpawner instances with no resolved template for the team.
    // Their poses and alternate templates survive later control-point changes.
    std::vector<std::shared_ptr<const VehicleSpawnerPlacement>> unspawnedPlacements;
    std::map<std::string,Mesh> meshes;
    std::map<std::string,size_t> omitted;
    // Original console rejected these statements and continued. They are not
    // missing native implementations and do not invalidate an entire vehicle.
    std::vector<std::string> consoleWarnings;
    // Both teams' original spawn alternatives, built by the same catalogue
    // path at identity, with nested declarations retained but not spawned.
    std::map<std::string,VehicleModel> spawnTemplates;
    // Authored names absent from the object catalogue, not declared classes
    // whose native implementation or preload failed. Runtime constructors
    // omit only these names from their resolved team/template map.
    std::set<std::string> absentSpawnTemplates;
    // Reachable FireArms targets whose actual class is PlayerControlObject.
    // Built by the same vehicle graph factory, without spawning an instance.
    std::map<std::string,VehicleModel> weaponTargets;
    // Battle Royale's plane: the game's own transport or bomber, only to be looked at (royale_plane.hpp).
    std::optional<VehicleModel> carrier;
    // Flat destroyed templates from the already loaded ordered catalogue; geometry
    // stays lazy until an authored Emitter references it. No additional CON scan.
    std::map<std::string,VehicleModel> emittedObjects;
    std::map<std::string,std::string> emittedObjectIssues;
    struct ControlPointRender {
        VehicleModel model; // Pole and authored child hierarchy at identity.
        // ControlPoint::setTeamGeometry replaces only its FIRST child.
        std::map<int,VehicleNode> teamGeometry;
    };
    std::map<std::string,ControlPointRender> controlPoints;
    // Initial Conquest placements including carrier/destroyer child spawners.
    // Optional hosted controller bindings from the selected map's import.
    struct ImportedHullOutlet {V3 offset;unsigned life;float radius,growth;bool large;};
    struct ImportedHull {
        std::vector<ImportedHullOutlet> outlets;
        std::array<int,3> percent; // Bullet, shell, gas, in the selected armor column.
        bool surviveBullet,breakApart;
        std::optional<float> waterDamageDepth;
        float hit(int classIndex,float strength,float hp)const {
            const float amount=std::trunc(std::trunc(strength)*percent[classIndex]/100.f);
            return classIndex==0&&surviveBullet&&amount>=hp?0.f:amount;
        }
    };
    std::map<std::string,ImportedHull> importedHulls;
    bool eagleWaterMarks=false;
    struct ImportedFighterRig {
        std::array<std::string,7> parts;
        unsigned ignitionTicks;
        std::string secondPropeller;
    };
    std::map<std::string,ImportedFighterRig> importedFighterParts;
    struct ImportedHelicopterRig {std::array<std::string,6> parts;unsigned delay;};
    std::map<std::string,ImportedHelicopterRig> importedHelicopters;
    std::set<std::string> importedAirships;
    std::map<std::string,std::vector<std::string>> importedTruckWheels;
    std::map<std::string,ce::WheelSettings> importedWheelSettings;
    ce::CampaignRoutes importedActorRoutes;
    static VehicleModels load(Vfs&,const std::string& levelPrefix);
    static VehicleModels load(Vfs&,const std::string& levelPrefix,const std::string& modeDirectory);
    static VehicleModels load(Vfs&,const std::string& levelPrefix,const std::string& modeDirectory,const ConquestCatalog& initialMode,bool hosting=true);
};
// Shared retail StandardMesh/RS loading for dynamically created object trees.
Mesh loadVehicleMesh(Vfs&,const std::string& path,bool partial=false);
// Literal ShaderManager color setters, including original Color32 quantization.
V3 defaultShaderSolidColor(const std::string& script);
}
