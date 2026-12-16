// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "object_line_query.hpp"
static void objectLineTests(const std::function<void(const char*,const std::function<void()>&)>& test) {
    using namespace bf;
    auto setup=[](ObjectNode& o,GeometryBinding& g,float radius){o.flags=ObjectNode::rootFlag|0x200;o.geometry=&g;o.cachedBoundingRadius=radius;};
    test("Exit line zero length and sphere tangency never query the mesh",[&]{
        unsigned calls=0;CollisionFaceInterface faces;faces.query=[&](const M4&,V3,V3,uint32_t)->std::optional<CollisionMeshHit>{++calls;return CollisionMeshHit{};};
        GeometryBinding g{nullptr,&faces};ObjectNode o;setup(o,g,1);CollisionTraversalContext c;
        check(!restrictedExitLineBlocked(V3{0,0,0},V3{0,0,0},{&o},nullptr,c));
        check(!restrictedExitLineBlocked(V3{-2,1,0},V3{2,1,0},{&o},nullptr,c));
        check(!restrictedExitLineBlocked(V3{-2,0,0},V3{-1,0,0},{&o},nullptr,c));
        check(!restrictedExitLineBlocked(V3{1,0,0},V3{2,0,0},{&o},nullptr,c));check(calls==0);
    });
    test("Exit line clips the sphere then subdivides using floor length over two plus one",[&]{
        std::vector<V3> starts,steps;CollisionFaceInterface faces;
        faces.query=[&](const M4&,V3 p,V3 d,uint32_t filter)->std::optional<CollisionMeshHit>{check(filter==1);starts.push_back(p);steps.push_back(d);return {};};
        GeometryBinding g{nullptr,&faces};ObjectNode o;setup(o,g,2);CollisionTraversalContext c;
        check(!restrictedExitLineBlocked(V3{-3,0,0},V3{3,0,0},{&o},nullptr,c));check(starts.size()==3);
        check(starts[0].x==-2&&steps[0].x==4.f/3&&starts[1].x==starts[0].x+steps[0].x&&starts[2].x==starts[1].x+steps[1].x);
        starts.clear();steps.clear();check(!restrictedExitLineBlocked(V3{0,0,0},V3{1.5f,0,0},{&o},nullptr,c));
        check(starts.size()==1&&starts[0].x==0&&steps[0].x==1.5f);
    });
    test("Exit predicate excludes the complete exited root and all soldier templates",[&]{
        unsigned calls=0;CollisionFaceInterface faces;faces.query=[&](const M4&,V3,V3,uint32_t)->std::optional<CollisionMeshHit>{++calls;return CollisionMeshHit{};};
        GeometryBinding g{nullptr,&faces};ObjectNode root,child;setup(root,g,2);setup(child,g,2);
        root.firstChild=&child;child.parent=&root;child.flags&=~ObjectNode::rootFlag;CollisionTraversalContext c;
        check(!restrictedExitLineBlocked(V3{-1,0,0},V3{1,0,0},{&root},&root,c)&&calls==0);
        root.templateClass=child.templateClass=0x9493;
        check(!restrictedExitLineBlocked(V3{-1,0,0},V3{1,0,0},{&root},nullptr,c)&&calls==0);
        child.templateClass=0;check(restrictedExitLineBlocked(V3{-1,0,0},V3{1,0,0},{&root},nullptr,c)&&calls==1);
    });
    test("Exit line retains the collision mask and original disabled radius gate",[&]{
        CollisionFaceInterface faces;faces.query=[](const M4&,V3,V3,uint32_t)->std::optional<CollisionMeshHit>{return CollisionMeshHit{};};
        GeometryBinding g{nullptr,&faces};ObjectNode o;setup(o,g,2);CollisionTraversalContext c;
        o.flags&=~0x200;check(!restrictedExitLineBlocked(V3{-1,0,0},V3{1,0,0},{&o},nullptr,c));
        o.flags|=0x200;check(restrictedExitLineBlocked(V3{-1,0,0},V3{1,0,0},{&o},nullptr,c));
        o.flags|=1;check(o.boundingRadius(c)==0&&!restrictedExitLineBlocked(V3{-1,0,0},V3{1,0,0},{&o},nullptr,c));
    });
    test("Plain obstruction roots retain their order beside live child selectors",[&]{
        std::vector<int> order;bool select=false;
        CollisionFaceInterface firstFaces,childFaces;GeometryBinding firstGeometry{nullptr,&firstFaces},childGeometry{nullptr,&childFaces};
        firstFaces.query=[&](const M4&,V3,V3,uint32_t)->std::optional<CollisionMeshHit>{
            order.push_back(2);if(select)return {};return CollisionMeshHit{};
        };
        childFaces.query=[&](const M4&,V3,V3,uint32_t)->std::optional<CollisionMeshHit>{order.push_back(3);return CollisionMeshHit{};};
        ObjectNode first,selector,child;setup(first,firstGeometry,2);setup(child,childGeometry,2);
        selector.flags=ObjectNode::rootFlag;child.flags=0x200;child.parent=&selector;
        selector.selectChild=[&](bool)->ObjectNode*{order.push_back(1);return select?&child:nullptr;};
        CollisionTraversalContext context;
        auto hit=[&]{return restrictedExitLineBlocked(V3{0,0,0},V3{1,0,0},{&first,&selector},nullptr,context);};
        check(hit()&&order==std::vector<int>({1,2}));
        select=true;order.clear();check(hit()&&order==std::vector<int>({1,2,3}));
    });
    test("Exit enumeration reaches children of noncolliding parents in sibling-first order",[&]{
        std::vector<int> order;CollisionFaceInterface a,b;GeometryBinding ga{nullptr,&a},gb{nullptr,&b};
        a.query=[&](const M4&,V3,V3,uint32_t)->std::optional<CollisionMeshHit>{order.push_back(1);return {};};
        b.query=[&](const M4&,V3,V3,uint32_t)->std::optional<CollisionMeshHit>{order.push_back(2);return {};};
        ObjectNode root,parent,leaf,sibling;root.flags=ObjectNode::rootFlag;root.firstChild=&parent;
        parent.parent=&root;parent.firstChild=&leaf;parent.sibling=&sibling;
        setup(leaf,ga,2);setup(sibling,gb,2);leaf.flags=sibling.flags=0x200;leaf.parent=&parent;sibling.parent=&root;
        CollisionTraversalContext c;check(!restrictedExitLineBlocked(V3{0,0,0},V3{1,0,0},{&root},nullptr,c));
        check(order==std::vector<int>({2,1}));
    });
    test("World query geometry ignores registered components and retains direct interface misses",[&]{
        ObjectNode root;root.flags=ObjectNode::rootFlag;GeometryBinding registered,direct;GeometryComponentBinding component{nullptr,&registered};
        root.registeredGeometry=&component;CollisionTraversalContext c;
        check(objectQueryGeometry(root,c)==nullptr);root.geometry=&direct;check(objectQueryGeometry(root,c)==&direct&&!direct.faces);
    });
    test("World query geometry forces the first LOD child without selecting a collision LOD",[&]{
        ObjectNode root,lod,high,low;ObjectLod selector;GeometryBinding hi,lo;CollisionTraversalContext c;
        root.flags=ObjectNode::rootFlag|0x01000000;root.firstChild=&lod;lod.parent=&root;lod.lod=&selector;
        selector.children={&high,&low};selector.relativeLevel=[](const ObjectNode&){return 1u;};high.geometry=&hi;low.geometry=&lo;
        unsigned setters=0;CollisionVertexInterface vertices;vertices.setLod=[&](uint32_t){++setters;};hi.vertices=&vertices;
        check(objectQueryGeometry(root,c)==&hi&&!c.forceHighestLod&&setters==0);
    });
    test("Exit mesh query preserves shared collision selection and includes material 90",[&]{
        CollisionMeshData wall;wall.minimum={0,-2,-2};wall.maximum={0,2,2};
        for(auto p:{V3{0,-2,-2},V3{0,2,-2},V3{0,0,2}})wall.vertices.push_back({p,45,{0,0}});
        wall.bspFaces={{{-1,0,0},0,{0,1,2},45}};wall.bspNodes={{{0,0,0},{0,0,0},{0},{-1,-1}}};
        std::vector<CollisionMeshData> meshes{CollisionMeshData{},wall};meshes[1].bspFaces[0].material=90;uint32_t selection=1;
        MeshCollisionBinding binding(meshes,selection);ObjectNode o;setup(o,binding.geometry,3);CollisionTraversalContext c;
        check(restrictedExitLineBlocked(V3{-1,0,0},V3{1,0,0},{&o},nullptr,c)&&selection==1);
        selection=0;check(!restrictedExitLineBlocked(V3{-1,0,0},V3{1,0,0},{&o},nullptr,c)&&selection==0);
    });
}
