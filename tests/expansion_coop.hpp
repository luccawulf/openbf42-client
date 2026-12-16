// SPDX-License-Identifier: GPL-3.0-or-later
// What kept co-op from starting on The Road to Rome's maps and on Secret Weapons' Hellendoorn.
#pragma once
#include "../src/ai_navigation.hpp"
#include "../src/soldier_model.hpp"
#include "../src/vfs.hpp"
static void expansionCoopTests(const std::function<void(const char*,const std::function<void()>&)>& test,
        const std::function<void(const bf::Bytes&)>& write,const std::filesystem::path& path){
    using namespace bf;
    test("A soldier borrows a part that two others declare alike",[&]{
        // XPack1's Italian and French soldiers wear 1PUSSoldierRightHand, which USSoldier and USMarineSoldier
        // both declare, each in a file that also includes the shared soldier data.
        const auto american=[](const std::string& name,const std::string& hand){
            return "ObjectTemplate.create BFSoldier "+name+"\nObjectTemplate.createSkeleton animations/us.ske\n"
                "include ../Common/CommonSoldierData.inc\ngame.addLanguageRunTimeDirectory USEnglish\n"
                "ObjectTemplate.addTemplate 1pUSSoldierRightHand\n"
                "ObjectTemplate.create SimpleObject "+name+"Body\nObjectTemplate.geometry Soldier/Body\n"+hand;};
        const std::string hand="ObjectTemplate.create SimpleObject 1pUSSoldierRightHand\nObjectTemplate.geometry Soldier/1pUSRightHand\n";
        auto part=[&](const std::string& first,const std::string& second){
            write(scriptsFixture({
                {"objects/soldiers/common/objects.con","ObjectTemplate.create EntryPoint SoldierEntry\n"},
                {"objects/soldiers/italian/geometries.con","GeometryTemplate.create AnimatedMesh Soldier/ItBody\nGeometryTemplate.file soldier/itbody\nGeometryTemplate.setSkin animations/itbody.skn\n"},
                {"objects/soldiers/italian/objects.con",
                    "ObjectTemplate.create BFSoldier Italian\nObjectTemplate.createSkeleton animations/it.ske\nObjectTemplate.setRadioLanguage \"Italian\"\n"
                    "ObjectTemplate.center1pHands 0/0/0\nObjectTemplate.setCharacterHeight 1.8\nObjectTemplate.set1pFov 1\nObjectTemplate.setLiePointUpDownAngle -30 30\n"
                    "ObjectTemplate.addTemplate ItBody\nObjectTemplate.addTemplate 1PUSSoldierRightHand\nObjectTemplate.setIsFirstPersonPart 1\n"
                    "ObjectTemplate.create SimpleObject ItBody\nObjectTemplate.geometry Soldier/ItBody\n"},
                {"objects/soldiers/us/objects.con",american("US",first)},
                {"objects/soldiers/usmarine/objects.con",american("USMarine",second)}}));
            Vfs files;files.mount(path);
            for(const auto& node:SoldierVisualDefinition::load(files,"Italian").aiHierarchy)if(node.templateName=="1pussoldierrighthand")return node;
            throw std::runtime_error("the borrowed part is missing");
        };
        const auto shared=part(hand,hand);
        check(shared.resolved&&shared.type=="simpleobject"&&shared.aiTemplate.empty());
        check(part(hand,"").resolved);
        // Two that differ in what a bot would need, a part with children, or one changed later: still not guessed at.
        check(!part(hand,hand+"ObjectTemplate.aiTemplate Hand\n").resolved);
        check(!part(hand,hand+"ObjectTemplate.addTemplate USBody\n").resolved);
        check(!part(hand,hand+"include more.inc\n").resolved);
        check(!part(hand+"ObjectTemplate.active USBody\nObjectTemplate.active 1pUSSoldierRightHand\nObjectTemplate.aiTemplate Hand\n",hand).resolved);
    });
    test("A navigation level coarser than its world is empty, not broken",[]{
        // Hellendoorn is 1024 m across; its boats' level 5 has 2048 m cells. DICE's file counts -1 of them each
        // way, and the original reader (1942 server 0x85f86a0) then reads none and succeeds.
        auto bytes=[](std::initializer_list<uint32_t> words){Bytes b;for(auto w:words)put(b,w);return b;};
        const auto coarse=AiCellMapLayout::local(5,10,10);
        const auto map=AiCellMap::decode(bytes({UINT32_MAX,UINT32_MAX,11,5,0,2,0,UINT32_MAX}),coarse);
        check(map.cellCount()==0&&map.storedCellCount()==2);
        check(map.pixel(0,0)!=0&&map.pixel(1023,1023)!=0); // blocked: nothing to travel on
        auto refuses=[](const std::function<void()>& run){try{run();}catch(const std::exception&){return true;}return false;};
        check(refuses([&]{map.pixel(1024,0);}));
        check(refuses([&]{AiCellMap::decode(bytes({0,0,11,5,0,2,0,UINT32_MAX}),coarse);}));
        // Level 4 fits the same world exactly once and still reads its one cell.
        const auto one=AiCellMap::decode(bytes({0,0,10,4,0,2,0,UINT32_MAX,1}),AiCellMapLayout::local(4,10,10));
        check(one.cellCount()==1&&one.pixel(500,500)==1);
        check(refuses([&]{AiCellMap::decode(bytes({0,0,10,4,0,2,0,UINT32_MAX}),AiCellMapLayout::local(4,10,10));}));
    });
}
