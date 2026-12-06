// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_response_construction.hpp"
#include "objective161.hpp"

namespace bf {
StaticObjectResponse::StaticObjectResponse() {
    registration.classId=[this]{return classId();};
    link.shouldCheck=[this](CollisionTraversalContext& context){
        demand(link.owner&&cache.owner==link.owner,"Static response lacks its actual object owner");
        return shouldCheckObjectCollision(link.owner->flags,link.owner->geometry!=nullptr,
            cache.eligibilityCalls(context));
    };
}
void StaticObjectResponse::setObject(ObjectNode& object) {
    link.owner=&object;
    cache.owner=&object;
}
void originalConstructStaticObjectResponse(ObjectNode& object,
    std::shared_ptr<StaticObjectResponse>& slot,
    const ObjectResponseConstructionInputs& inputs,
    const std::function<void(ObjectNode&)>& managerAdd) {
    demand(isObjectiveTemplate161(object.templateClass)||object.templateClass==0x94a5||object.templateClass==0x94af||object.templateClass==0x94b3||
        object.templateClass==0x9479||object.templateClass==0x9494||object.templateClass==0x9497||object.templateClass==0x9496||object.templateClass==0x949a||object.templateClass==0x9492||object.templateClass==0x94a3||object.templateClass==0x94bc||object.templateClass==0x94ae||object.templateClass==0x949d||object.templateClass==0x94a2||object.templateClass==0x94a4||object.templateClass==0xc4c9||object.templateClass==0x947d||object.templateClass==0x947e||object.templateClass==0x9471||object.templateClass==0x9474||object.templateClass==0x949c||object.templateClass==0x9475||object.templateClass==0x94a1||object.templateClass==0x9477||object.templateClass==0xc4c6||object.templateClass==0x94a7||object.templateClass==0x9472||object.templateClass==0x948b||object.templateClass==0xc4c2||object.templateClass==0x9476||object.templateClass==0x9478||object.templateClass==0x9483||object.templateClass==0x9481,
        "Response construction requires an admitted original SimpleObject-derived constructor");
    demand(inputs.knownMask&8,"Response construction needs actual template point-physics flag");
    demand(!(inputs.physicsFlags&8),"PointResponse construction is not recovered here");
    demand(inputs.knownMask&1,"Response construction needs actual template mobile-physics flag");
    demand(!(inputs.physicsFlags&1),"Dynamic ResponsePhysics construction is not recovered here");
    demand(!slot&&!object.response&&!object.collisionCache,"Response replacement/lifetime is not admitted");
    slot=std::make_shared<StaticObjectResponse>();
    // StaticResponse exposes IResponsePhysics but not IObjectComponent, so the
    // base/composite setComponent prelude does not call setObject itself.
    object.response=&slot->link;
    object.collisionCache=&slot->cache;
    slot->setObject(object);
    demand(bool(inputs.readGrip),"Response construction needs actual late template grip read");
    slot->setPermanentGrip(inputs.readGrip());
    demand(bool(inputs.readGroups),"Response construction needs actual late template group read");
    slot->addToCollisionGroup(inputs.readGroups());
    demand(bool(managerAdd),"Response construction needs actual ResponsePhysicsManager registration");
    managerAdd(object);
}
}
