// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_object_physical.hpp"
#include "vehicle_damage.hpp"
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {namespace {
template<class F,class... A>decltype(auto) call(const F& f,A&&... a){demand(bool(f),"Missing original generic Physical provider");return f(std::forward<A>(a)...);}
std::array<simd::float3,8> corners(const GeometryBounds& b){
    std::array<simd::float3,8> out;for(unsigned n=0;n<8;++n)out[n]={(n&4)?b.maximum.x:b.minimum.x,(n&2)?b.maximum.y:b.minimum.y,(n&1)?b.maximum.z:b.minimum.z};return out;
}
}
AiObjectPhysicsNode originalAiStaticPhysicsNode(){
    return {[]{return 1.e12f;},[]{return false;},[]{},[](int){}};
}
struct AiObjectPhysical::Impl {
    ObjectNode& object;std::shared_ptr<AiPhysicalTemplateState> shared;AiObjectPhysicalServices services;
    std::optional<float> initialHealth;const AiInformationHandles* pool=nullptr;
    struct Record {AiLiveInformationWorld* world;const AiLiveInformation* identity;const AiLiveInformation* source;std::function<double()> time;float modifier=0;};
    std::map<uint32_t,Record> records;
    Impl(ObjectNode& o,std::shared_ptr<AiPhysicalTemplateState> p,AiObjectPhysicalServices s):object(o),shared(std::move(p)),services(std::move(s)){validate();}
    void validate()const{demand(shared&&shared->declaration&&shared->declaration->type=="Physical"&&shared->declaration->slot==1&&!shared->declaration->retired,"Generic Physical declaration is absent or retired");}
    GeometryBinding* firstGeometry()const{demand(services.traversal,"Physical needs actual shared geometry traversal state");return originalAiFirstGeometry(object,*services.traversal);}
    GeometryBounds bounds(const GeometryBinding& geometry)const{demand(services.geometry,"Physical geometry interface binding is absent");return call(services.geometry->operations(geometry).localBounds);}
    GeometryBounds localBounds()const{auto* geometry=firstGeometry();demand(geometry,"Native guard: Physical bounding-box getter dereferences absent first geometry");return bounds(*geometry);}
    void initialize(){
        validate();initialHealth=shared->maximumHealth; // before first template init
        if(shared->initialized)return;
        const auto* armor=call(services.armor,object);
        if(armor){const float critical=armor->parameters.criticalDamage;shared->maximumHealth=armor->hitpoints-critical;}
        else shared->maximumHealth=1000000.f;
        if(const auto* node=call(services.componentPhysicsNode,object))shared->mass=call(node->mass);
        if(auto* geometry=firstGeometry()){
            const auto box=bounds(*geometry);const auto size=box.maximum-box.minimum;
            shared->volume=float(size.z*float(size.x*size.y));shared->radius=call(geometry->radius);
        }
        shared->initialized=true;
    }
    Record& resolve(uint32_t h){
        validate();auto i=records.find(h);
        demand(i!=records.end()&&i->second.world->lookup(h)==i->second.identity,"Physical Information generation is absent or retired");
        const auto* source=i->second.world->lookup(i->second.source->handle);
        demand(source==i->second.source&&source->object==&object,"Physical plugin lost its source Information generation");
        return i->second;
    }
    float usableHealth()const{const auto* armor=call(services.armor,object);if(!armor)return 0;const float critical=armor->parameters.criticalDamage;return armor->hitpoints-critical;}
    float health(uint32_t h){resolve(h);const float maximum=shared->maximumHealth;return usableHealth()/maximum;}
    void update(uint32_t h){auto& record=resolve(h);const float fraction=health(h);record.modifier=.5f;const float curve=originalAiSCurve(fraction);record.modifier=float(std::fma(.5,double(curve),double(record.modifier)));}
    const AiObjectPhysicsNode* direct()const{return call(services.directPhysicsNode,object);}
};
AiObjectPhysical::AiObjectPhysical(ObjectNode& object,std::shared_ptr<AiPhysicalTemplateState> shared,AiObjectPhysicalServices services):impl(std::make_shared<Impl>(object,std::move(shared),std::move(services))){}
void AiObjectPhysical::initialize(){impl->initialize();}
AiLiveObjectPlugin AiObjectPhysical::livePlugin(AiLiveInformationWorld& world,std::function<double()> time){
    demand(bool(time),"Generic Physical Real Information requires AI timer");auto source=impl;
    demand(!source->pool||source->pool==&world.handles(),"Generic Physical cannot mix distinct Information pools");source->pool=&world.handles();
    AiLiveObjectPlugin out;out.initialize=[source]{source->initialize();};out.positionChanged=[]{};
    auto create=[source,&world,time](uint32_t parent,uint32_t h)->std::optional<AiLiveInformationPlugin>{
        demand(source->initialHealth.has_value()&&source->shared->initialized,"Physical Real factory preceded object/template init");
        const auto* info=world.lookup(h);const auto* owner=world.lookup(parent);
        demand(info&&owner&&owner->object==&source->object,"Physical Real parent belongs to another object");
        demand(!source->records.count(h),"Duplicate Physical Real generation");source->records.emplace(h,Impl::Record{&world,info,owner,time,0});
        // IPIPhysicalReal ctor initializes modifier0, not a health snapshot and
        // not setTime. Shared parents deliberately do not update after factory.
        auto key=std::make_shared<uint32_t>(h);
        return AiLiveInformationPlugin{0,[source,key](float){source->update(*key);},[source,key]{demand(source->records.erase(*key)==1,"Physical Real destroyed twice");},
            [source,key](uint32_t destination){auto node=source->records.extract(*key);demand(!node.empty(),"Physical migration lost retained record");node.key()=destination;demand(source->records.insert(std::move(node)).inserted,"Physical destination collision");*key=destination;}};
    };
    out.createInformation=[create](uint32_t handle){return create(handle,handle);};
    out.createLinkedInformation=std::move(create);
    return out;
}
ObjectNode& AiObjectPhysical::owner()const{return impl->object;}
bool AiObjectPhysical::initialized()const{return impl->initialHealth.has_value();}
std::optional<float> AiObjectPhysical::healthAtObjectInit()const{return impl->initialHealth;}
size_t AiObjectPhysical::informationCount()const{return impl->records.size();}
bool AiObjectPhysical::hasInformation(const AiLiveInformation& info)const{auto i=impl->records.find(info.handle);return i!=impl->records.end()&&i->second.identity==&info&&i->second.world->lookup(info.handle)==&info;}
float AiObjectPhysical::objectHealth()const{demand(initialized(),"Physical observation before init");return impl->usableHealth()/impl->shared->maximumHealth;}
float AiObjectPhysical::objectMaximumHealth()const{demand(initialized(),"Physical maximum health before init");return impl->shared->maximumHealth;}
float AiObjectPhysical::objectMass()const{demand(initialized(),"Physical mass before init");return impl->shared->mass;}
float AiObjectPhysical::objectRadius()const{demand(initialized(),"Physical radius before init");return impl->shared->radius;}
int AiObjectPhysical::objectStrengthType()const{demand(initialized(),"Physical strength before init");return impl->shared->declaration->strengthType;}
GeometryBounds AiObjectPhysical::objectLocalBounds()const{demand(initialized(),"Physical bounds before init");return impl->localBounds();}
bool AiObjectPhysical::objectPhysicsEnabled()const{demand(initialized(),"Physical sleep query before init");const auto* node=impl->direct();return node&&!call(node->sleeping);}
float AiObjectPhysical::health(uint32_t h)const{return impl->health(h);}
float AiObjectPhysical::maximumHealth(uint32_t h)const{impl->resolve(h);return objectMaximumHealth();}
int AiObjectPhysical::strengthType(uint32_t h)const{impl->resolve(h);return impl->shared->declaration->strengthType;}
float AiObjectPhysical::mass(uint32_t h)const{impl->resolve(h);return impl->shared->mass;}
float AiObjectPhysical::volume(uint32_t h)const{impl->resolve(h);return impl->shared->volume;}
float AiObjectPhysical::radius(uint32_t h)const{impl->resolve(h);return impl->shared->radius;}
GeometryBounds AiObjectPhysical::localBounds(uint32_t h)const{impl->resolve(h);return impl->localBounds();}
simd::float3 AiObjectPhysical::sphereLocalOffset(uint32_t h)const{const auto box=localBounds(h);return (box.minimum+box.maximum)*.5f;}
float AiObjectPhysical::smallestRadius(uint32_t h)const{
    const auto box=localBounds(h);const auto center=(box.minimum+box.maximum)*.5f;float largest=0;
    for(const auto p:corners(box)){const auto delta=p-center;const float square=std::fma(delta.z,delta.z,std::fma(delta.x,delta.x,float(delta.y*delta.y)));if(square>largest)largest=square;}
    return float(std::sqrt(double(largest)));
}
AiPhysicalWorldBox AiObjectPhysical::currentBoundingBox(uint32_t h)const{
    impl->resolve(h);const auto& matrix=impl->object.worldTransform();const auto box=impl->localBounds();auto result=corners(box);
    for(auto& point:result)point=originalTransformPoint(matrix,point);return result;
}
void AiObjectPhysical::refresh(uint32_t h){auto& record=impl->resolve(h);(void)record.time();impl->update(h);}
float AiObjectPhysical::modifier(uint32_t h){refresh(h);return impl->resolve(h).modifier;}
bool AiObjectPhysical::hasPhysicsEnabled(uint32_t h)const{impl->resolve(h);const auto* node=impl->direct();return node&&!call(node->sleeping);}
bool AiObjectPhysical::enablePhysics(uint32_t h,int side){
    return enableObjectPhysics(*impl->resolve(h).world,side);
}
bool AiObjectPhysical::enableObjectPhysics(const AiLiveInformationWorld& world,int side){
    demand(impl->pool==&world.handles(),"Physical received a foreign AI world");
    const auto* ai=world.attached(impl->object);demand(ai,"Physical lost actual AI owner");
    if(ai->side!=side)return false;const auto* node=impl->direct();if(!node)return false;call(node->wake);return true;
}
bool AiObjectPhysical::disablePhysics(uint32_t h,int side){
    const auto& record=impl->resolve(h);const auto* ai=record.world->attached(impl->object);demand(ai,"Physical lost actual AI owner");
    if(ai->side!=side)return false;const auto* node=impl->direct();if(!node)return false;call(node->setSleepiness,-1);return true;
}
}
