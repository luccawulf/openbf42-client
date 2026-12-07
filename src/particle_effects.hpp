// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_model.hpp"
#include "engine_uniform.hpp"
#include "dds.hpp"
#include <array>
#include <optional>
#include <functional>
namespace bf {
// Render-independent projection of the recovered emitter/ParticleSystem path.
// Unknown effect classes/properties are reported; they do not get substitutes.
struct ParticleDistribution {
    enum Kind {None,Uniform,Exponential,Normal};Kind kind=None;float first=0,second=0;bool signedValue=false;
    static ParticleDistribution parse(std::string);
};
struct ParticleCurve {
    std::array<float,101> samples{};
    explicit ParticleCurve(float value=1){samples.fill(value);}
    static ParticleCurve parse(std::string);
    float at(float fraction) const;
};
// ConsoleClass178 extracts index/R/G/B/A, then continues only when the next
// unformatted byte is '|'. Trailing fields terminate, rather than reject, it.
std::array<ParticleCurve,4> originalParticleColorCurves(const std::string&);
class ParticleRandom {
    uint32_t state;bool normalCached=false;float normalValue=0;
public:
    static constexpr uint32_t initialSeed=originalEngineRandomSeed;
    explicit ParticleRandom(uint32_t seed=initialSeed):state(seed){}
    float uniform();
    float sample(const ParticleDistribution&);
};
struct ParticleSprite {
    std::string texture;V3 center={0,0,0};
    // Same corner order as SpriteInfo: top-left, top-right, bottom-right, bottom-left.
    std::array<V2,4> offsets{},uv{}; // View-space X/Y offsets; add AFTER world->view.
    simd::float4 color={1,1,1,1};
    bool additive=false; // Destination One when true; depth read/no write.
    bool inverseSourceAlpha=false; // Original source blend: InvSourceAlpha or SourceAlpha.
    float viewDepth=0;
    bool destinationAlpha=false; // Destination DestAlpha; otherwise InvSourceAlpha unless additive.
};
struct ParticleMeshVisual {
    std::string mesh;M4 world=matrix_identity_float4x4;V3 scale={1,1,1};uint8_t alpha=255;
    float firstPersonFov=-1;
};
struct ParticleMeshMaterial {
    bool additive=false;float alphaTestRef=0;
};
std::array<V2,4> originalParticleUV(unsigned animationFrames,float frame);
// Emitter::handleUpdate chooses a visibility flag using its inherited
// first-person FOV. Vehicle muzzle emitters retain constructor value -1.
bool originalEmitterVisible(float firstPersonFov,bool showInFirstPerson,bool showInThirdPerson);
struct ParticleEffectPlacement {std::string effect;M4 relative=matrix_identity_float4x4;};
struct ArmorParticleSelection {std::optional<int> key;std::vector<ParticleEffectPlacement> effects;};
// One emitter of an effect as ParticleScene::start would build it (Replay Table 0.22.7): effect bundles are
// followed to their emitters as State::add does, so another renderer (RealityKit's emitters) can mirror the
// recovered parameters. Underwater-gated bundles are left out (they only play under water).
struct ParticleEmitterSummary {
    std::string emitter,target; // the Emitter template and what it emits
    M4 relative=matrix_identity_float4x4; // its place in the effect's frame
    // timeToLive of each enclosing EffectBundle, outermost first: the shortest caps the emitter's life.
    std::vector<ParticleDistribution> bundleLifetimes;
    ParticleDistribution delay,lifetime,intensity,startRotation;
    std::array<ParticleDistribution,3> position,speed; // relative position and speed in dof, up, right
    ParticleCurve intensityCurve;
    float startProbability=1,emitterSpeedScale=1,intensityAtSpeed=0,lodDistance=300;
    bool looping=false,inheritSpeed=false,overDamage=false,showInFirstPerson=false,showInThirdPerson=false;
    // A sprite particle target (false: a mesh particle or emitted object, described by name only).
    bool sprite=false;
    std::string texture; // the key into ParticleEffects::textures
    ParticleDistribution particleLifetime,gravity,drag,size,aspect,rotation,rotationSpeed,frame,animationSpeed,colorOffset;
    ParticleCurve sizeCurve,aspectCurve,gravityCurve,dragCurve,rotationCurve,animationCurve;
    std::array<ParticleCurve,4> color; // RGBA 0..255 over the particle's life
    unsigned frames=0;
    bool additive=false,inverseSourceAlpha=false,staticColor=false,destinationAlpha=false;
    std::string mesh; // a mesh particle's StandardMesh
};
struct ParticleDefinitions;
class EmittedObjectWorld;
class ParticleEffects {
    std::shared_ptr<ParticleDefinitions> data;
    friend class ParticleScene;
public:
    std::vector<std::string> issues;
    std::map<std::string,Image> textures;
    std::map<std::string,Mesh> meshes;
    // Per StandardMesh material-part order; the base MeshPart supplies texture,
    // two-sided/depth/lighting states. Water streaks use destination One.
    std::map<std::string,std::vector<ParticleMeshMaterial>> meshMaterials;
    // textureLimit: the longest texture side kept (0 keeps full size); iOS passes its Texture size.
    static ParticleEffects load(Vfs&,const VehicleModels&,const std::vector<std::string>& additionalRoots={},uint32_t textureLimit=0);
    ArmorParticleSelection select(const VehicleNode&,float hp,int material=-1,bool water=false) const;
    // Authored direct underwater and Spring EffectBundle children. Spring
    // effects start/stop through the original contact-material messages.
    std::vector<ParticleEffectPlacement> attached(const VehicleNode&) const;
    const std::vector<int>& workOnMaterials(const std::string& effect) const;
    bool startsAtCreation(const std::string& effect) const;
    // Replay Table (0.22.7): every emitter an effect starts, flattened (empty when it is unknown).
    std::vector<ParticleEmitterSummary> describe(const std::string& effect) const;
    // An object template's addArmorEffect stages: hit-point threshold -> effects on its armored root.
    std::map<int,std::vector<ParticleEffectPlacement>> armorStages(const std::string& templateName) const;
    size_t emitterDefinitions() const;
    size_t spriteDefinitions() const;
    size_t meshDefinitions() const;
    size_t emittedObjectDefinitions() const;
};
class ParticleScene {
    struct State;std::unique_ptr<State> state;
public:
    explicit ParticleScene(const ParticleEffects&,uint32_t seed=0x759dc150);
    // Gameplay may share dice::ref2::Rand with projectile construction. The
    // caller owns the stream and must keep it alive for this scene's lifetime.
    ParticleScene(const ParticleEffects&,ParticleRandom& sharedRandom);
    ~ParticleScene();
    ParticleScene(ParticleScene&&) noexcept;
    ParticleScene& operator=(ParticleScene&&) noexcept;
    void start(uint64_t owner,const std::string& effect,M4 pose,V3 parentVelocity={0,0,0},float damageFraction=0);
    // The original remote emitter has already sampled its probability, delay and life.
    void startSampledEmitter(uint64_t owner,const std::string& emitter,const M4& pose,V3 previous,float delay,float lifetime,bool visible);
    void move(uint64_t owner,M4 pose,V3 parentVelocity={0,0,0},float damageFraction=0);
    // Composite children read their current parent at draw time. Refresh only
    // attached mesh poses; emitter history, particles and clocks stay unchanged.
    void moveAttached(uint64_t owner,const M4& pose);
    void followRigidBody(uint64_t owner,const M4& pose,V3 root,V3 linear,V3 angular);
    void setVelocityProvider(std::function<V3(uint64_t,V3)>);
    void setAngularVelocityProvider(std::function<V3(uint64_t)>);
    void setFirstPersonFov(uint64_t owner,float fov);
    // Original start-message distance gate and handleVisualUpdate stamp. The
    // caller forwards visual updates only through the selected LodObject tree.
    // Timers continue when the stamp expires; changing LOD never restarts them.
    void initializeRenderVisibility(uint64_t owner,V3 cameraPosition);
    void visualUpdate(uint64_t owner,float distance);
    void setWaterLevel(float);
    void setWaterSurface(std::function<float(V3)>);
    // Mesh particles an emitter places on the water's surface (moveToWaterSurface, such as a
    // torpedo's streaks) stay on it for their life instead of sinking under default gravity.
    void setSurfaceParticlesFloat(bool);
    void stop(uint64_t owner); // Stop emitters; detached particles finish their own lifetime.
    // Called once per original simulation step, after Armor effect selection.
    // Emitter inherited velocity uses original gravity; particle gravity is -9.82.
    void update(float seconds,float worldGravity,V3 wind={0,0,0});
    // Ordinary emitted rigid roots integrate in PhysicsNodeManager phase,
    // after normal update/emission and before preexisting mobile roots.
    void integrateObjects(float seconds,float worldGravity,V3 wind={0,0,0});
    size_t activeObjects() const;
    // Weak registration owner: a live world can bind ordinary emitted roots
    // without retaining their scene or catalogue after it is replaced.
    std::weak_ptr<EmittedObjectWorld> emittedObjectWorld() const;
    // Called once per rendered frame (original rotation/atlas clocks advance here).
    std::vector<ParticleSprite> sprites(M4 cameraWorld);
    // No clocks advance here. sprites() remains the once-per-render frame
    // boundary for both paths, even when no sprite is visible.
    std::vector<ParticleMeshVisual> meshes() const;
    void reset();
    size_t activeParticles() const;
    size_t activeEmitters() const;
};
}
