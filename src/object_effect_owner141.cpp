// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_effect_owner141.hpp"
#include "object_template_registry.hpp"
#include <cmath>
namespace bf {
ObjectEffectConstruction141 originalConstructEffect141(ObjectNode& object,const ObjectEffectTemplate141& definition,ParticleRandom& random){
    ObjectEffectConstruction141 state;state.lifetime=random.sample(definition.lifetime);
    if(state.lifetime>0||definition.minimumDepth>=0)object.updateFlags(0x1000);
    else object.updateFlags(1);
    return state;
}
ObjectEmitterConstruction141 originalConstructEmitter141(ObjectNode& object){
    ObjectEmitterConstruction141 state;object.updateFlags(1);return state;
}
void originalInitializeEffect141(ObjectNode& object,ObjectEffectConstruction141& state,const ObjectEffectTemplate141& definition,
    const std::function<std::shared_ptr<const ObjectTemplateDeclaration>(ObjectNode&)>& getTemplate,
    const std::function<void(ObjectNode&)>& start){
    if(state.lifetime<0&&!object.parent){state.lifetime=.5f;object.updateFlags(0,1);object.updateFlags(0x1000);}
    float greatest=-1;
    // Both calls in879b0 use virtual+74 (getChild), including the loop step.
    // Preserve the actual first-child chain rather than substituting siblings.
    for(auto* child=object.firstChild;child;child=child->firstChild){
        if(child->templateClass!=0x9475)continue;
        demand(bool(getTemplate),"Effect initialization needs actual child template ownership");
        const auto emitter=getTemplate(*child);demand(emitter&&emitter->emitter,"Missing original Emitter template state");
        if(emitter->emitter->alwaysStart){demand(bool(start),"Effect start message needs its actual owner");start(object);}
        if(greatest<emitter->emitter->lodDistance)greatest=emitter->emitter->lodDistance;
    }
    if(greatest>=0)definition.lodDistance=greatest;
}
void originalInitializeEmitter141(ObjectNode& object,const ObjectEmitterTemplate141& definition,const std::function<void(ObjectNode&)>& start){
    if(definition.alwaysStart&&!object.parent){demand(bool(start),"Root Emitter start requires its actual owner");start(object);}
}
void originalStartEmitter142(ObjectNode& object,ObjectEmitterConstruction141& state,const ObjectEmitterTemplate141& d,
    const std::string& target,ParticleRandom& random,const ObjectEffectStartServices142& services){
    demand(bool(services.hasGameServer),"Emitter start requires actual GameServer interface presence");
    const bool server=services.hasGameServer();if(d.serverOnly&&!server)return;
    if(d.startProbability<1&&random.sample({ParticleDistribution::Uniform,0,1,false})>=d.startProbability)return;
    if(state.fields118to128[0]==0){
        if(object.parent&&object.parent->templateClass==0x9474){
            demand(bool(services.addPlayingEmitter),"Emitter start requires its actual parent EffectBundle");services.addPlayingEmitter(*object.parent);
        }
        if(!state.emittedTemplate){demand(bool(services.findTemplate),"Emitter start requires actual lazy template lookup");state.emittedTemplate=services.findTemplate(target);}
        if(state.emittedTemplate)object.updateFlags(0x3000,1);
    }
    ++state.starts;
    state.field110=random.sample(d.delay);state.field114=random.sample(d.lifetime);
    state.fields118to128[0]=-1;state.fields118to128[1]=0;
    const auto position=object.worldTransform().columns[3].xyz;
    for(unsigned i=0;i<3;++i)state.fields118to128[2+i]=position[i];
    if(!d.serverOnly||!server){
        demand(bool(services.cameraPosition),"Emitter start requires the actual manager camera position");
        const auto difference=services.cameraPosition()-position;
        const float distance=std::fma(difference.z,difference.z,std::fma(difference.x,difference.x,difference.y*difference.y));
        if(d.lodDistance*d.lodDistance<=distance){state.visibleUntilFrame=0;return;}
    }
    demand(bool(services.rendererFrame),"Emitter start requires the actual renderer frame");
    state.visibleUntilFrame=services.rendererFrame()+100;
}
}
