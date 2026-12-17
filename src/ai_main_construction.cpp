// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_main_construction.hpp"
#include "ai_strategic_side.hpp"
#include <new>
#include "ai_environment_runtime.hpp"
#include "object_world_registry.hpp"
namespace bf {
AiBotManagerConstruction::Publication::Publication(AiBotManagerGlobals& g,AiBotManagerConstruction& owner):globals(g){
    globals.manager=&owner.managerInterface_;globals.modifier=&owner.modifierInterface_;
}
AiBotManagerConstruction::Publication::~Publication(){globals.modifier=nullptr;globals.manager=nullptr;}
AiBotManagerConstruction::AiBotManagerConstruction(AiBotManagerGlobals& globals,AiMainGlobals& main,
    AiPlayerSharedState& players,AiRetainedBotPoolSources sources):publication_(globals,*this){
    runtime_=std::make_unique<AiBotRuntime>();
    objectMap_=std::make_unique<AiBotObjectMap>();
    paths_=std::make_unique<AiBotPathfinding>();
    capturedMain_=main.main; //714c60/6c, after empty queues/lists, before defaults/pool.
    // Actual scheduler defaults are produced by its recovered config owner.
    // Empty queues need no comparator calls, player lookup, or invented reset.
    pool_=std::make_unique<AiRetainedBotPool>(*runtime_,players,std::move(sources));
    complete_=true;
}
AiBotManagerConstruction::~AiBotManagerConstruction(){
    // Host cleanup only. Original D1 calls reset first, which has additional
    // registered-owner removal and intentionally preserves selected queues.
    // No original reset is claimed by destroying native storage here.
    pool_.reset();paths_.reset();objectMap_.reset();runtime_.reset();
}
AiBotRuntime& AiBotManagerConstruction::runtime(){demand(bool(runtime_),"BotManager runtime not constructed");return *runtime_;}
AiBotObjectMap& AiBotManagerConstruction::objectMap(){demand(bool(objectMap_),"BotManager object map not constructed");return *objectMap_;}
AiBotPathfinding& AiBotManagerConstruction::paths(){demand(bool(paths_),"BotManager pending paths not constructed");return *paths_;}
const AiRetainedBotPool& AiBotManagerConstruction::pool()const{demand(bool(pool_),"BotManager retained pool not constructed");return *pool_;}
AiRetainedBotPool& AiBotManagerConstruction::pool(){demand(bool(pool_),"BotManager retained pool not constructed");return *pool_;}

AiMainConstruction::Publication::Publication(AiMainGlobals& g,AiMainConstruction& owner):globals(g){
    globals.timer=&owner.timerInterface_;globals.main=&owner.mainInterface_;
}
AiMainConstruction::Publication::~Publication(){globals.main=nullptr;globals.timer=nullptr;}
AiMainSettingsView& AiMainConstruction::settings()const{
    demand(bool(sources_.settings),"Main requires published actual AISettings");
    auto* current=sources_.settings();demand(current,"Main reached absent actual AISettings");return *current;
}
AiMainConstruction::AiMainConstruction(AiMainGlobals& globals,AiMainConstructionSources sources)
    :publication_(globals,*this),sources_(std::move(sources)){
    initialization_=std::make_unique<AiMainInitialization>();
    demand(sources_.preparation,"Main requires actual shared curve/MapPos preparation");
    sources_.preparation->initializeCurves();
    (void)settings().interpreters.vehicleCount(); //Each original call resolves the singleton again.
    (void)settings().behaviors.behaviorCount();
    AiWorldMapSettings map;map.x=settings().navigation.x;map.z=settings().navigation.z;
    timeWritten_=true; //Main+8/+c written after settings, before log/MapPos/counter.
    sources_.preparation->configureMap(originalAiWorldMapBits(map));
    sources_.preparation->setMapScale(1.f,1.f,1.f);
    clock_=std::make_unique<AiMainClock>(sources_.performance);
    demand(sources_.children,"Main requires actual child publication state");
    collision_=std::make_unique<AiCollisionHandlerOwner>(*sources_.children,
        [this]{return settings().capacity.maximumBots();},[](const ObjectNode& object){
            const auto p=const_cast<ObjectNode&>(object).worldPosition();return V3{p.x,p.y,p.z};});
    demand(sources_.assets,"Main pathfinding requires the actual asset world");
    pathfinding_=std::make_unique<AiPathfindingOwner>(*sources_.children,*sources_.assets,
        sources_.levelPrefix,sources_.preparation->worldMapBits(),sources_.pathRandom);
    demand(sources_.debug&&sources_.renderResources,"Main requires actual published debug/render resource owners");
    debug_=std::make_unique<AiDebugRendererOwner>(*sources_.debug,*sources_.renderResources);
    demand(sources_.bots&&sources_.players,"Main requires actual BotManager/player shared owners");
    bots_=std::make_unique<AiBotManagerConstruction>(*sources_.bots,globals,*sources_.players,
        AiRetainedBotPoolSources{[this]{return settings().capacity.maximumBots();},
            [this]{return settings().behaviors.behaviorCount();},[&globals]{
                demand(globals.timer&&globals.timer->owner,"BotMain constructor requires the actual published timer");
                return globals.timer->owner->gameTime();},sources_.publishedBehaviorByte});
    demand(bool(sources_.publishedRadio),"Main constructor requires actual AIRadio publication");
    auto* radio=sources_.publishedRadio(); //Capture radio BEFORE invoking own time getter.
    const double time=gameTime();demand(radio,"Main constructor reached absent AIRadio");radio->setLastUpdateTime(time);
    strategic_=std::array<AiStrategicSide*,3>{nullptr,nullptr,nullptr};
    complete_=true;
}
AiMainConstruction::~AiMainConstruction(){
    // Child cleanup order follows D1. Native host cleanup of initialized
    // environments is separate: retail D1 never deletes Main+84/AIRenderUtil.
    strategicAllocations_.clear(); // Host cleanup also releases sides displaced by repeated createSAI.
    clock_.reset();collision_.reset();debug_.reset();bots_.reset();pathfinding_.reset();
    initialization_.reset();
}
double AiMainConstruction::gameTime()const{
    demand(timeWritten_,"Main time fields have not reached their original constructor writes");
    return clock_?clock_->gameTime():0.;
}
AiMainClock& AiMainConstruction::clock(){demand(bool(clock_),"Main counter storage not constructed");return *clock_;}
AiMainInitialization& AiMainConstruction::initialization(){demand(bool(initialization_),"Main initial field writes not reached");return *initialization_;}
AiCollisionHandlerOwner& AiMainConstruction::collision(){demand(bool(collision_),"Main collision association unwritten");return *collision_;}
AiPathfindingOwner& AiMainConstruction::pathfinding(){demand(bool(pathfinding_),"Main pathfinding association unwritten");return *pathfinding_;}
AiDebugRendererOwner& AiMainConstruction::debug(){demand(bool(debug_),"Main debug association unwritten");return *debug_;}
AiBotManagerConstruction& AiMainConstruction::bots(){demand(bool(bots_),"Main BotManager association unwritten");return *bots_;}
// The PowerPC compares against the signed, wrapping result of sideCount + 1.
// Settings is a fresh virtual lookup at every loop test, including the last.
bool AiMainConstruction::includesStrategicSide(int32_t side) const {
    const int32_t count = settings().environment.sides();
    return count != INT32_MAX && side <= count;
}
void AiMainConstruction::assignSquad(int squad,int team){
    demand(squad>=firstSquad&&squad<firstSquad+256&&(team==1||team==2),"Invalid Battle Royale squad");
    const auto slot=size_t(squad-firstSquad);if(slot>=squadTeams_.size())squadTeams_.resize(slot+1,0);
    squadTeams_[slot]=team;
}
AiStrategicSide* AiMainConstruction::strategicSide(unsigned team) const {
    if(team>=unsigned(firstSquad)&&team-unsigned(firstSquad)<squadTeams_.size())team=unsigned(squadTeams_[team-unsigned(firstSquad)]);
    demand(strategic_ && team < strategic_->size(), "AI Main strategic side slot is unavailable");
    return (*strategic_)[team];
}
AiStrategicRoster* AiMainConstruction::strategicRoster(unsigned team) const {
    auto* side = strategicSide(team);
    return side ? &side->roster() : nullptr;
}
void AiMainConstruction::setStrategicMapDimension(bool xAxis, int32_t value) {
    (xAxis ? strategicMapWidth_ : strategicMapHeight_) = value;
    for (int32_t team = 1; includesStrategicSide(team); ++team) {
        // SAI forwards these setters to SAIMap. Both map methods return with
        // a single blr. Existing maps keep their dimensions and contents.
        if (auto* side = strategicSide(unsigned(team))) (void)side->map();
    }
}
void AiMainConstruction::createStrategicSides() {
    demand(!interruptedStrategicCreation_, "Interrupted native strategic construction cannot be replayed");
    AiStrategicSideServices services;
    services.behaviorManager = sources_.publishedBehaviorManager;
    services.behaviorCount = [this] { return settings().behaviors.behaviorCount(); };
    services.maximumBots = [this] { return settings().capacity.maximumBots(); };
    services.hasActiveRenderer = [this] {
        const auto* setup = settings().rendererSetup;
        demand(setup, "Strategic side reached absent Setup renderer state");
        return setup->active != 0;
    };
    try {
        for (int32_t team = 1; includesStrategicSide(team); ++team) {
            demand(sources_.world, "Strategic side requires world bounds");
            const std::array<float,2> maximum{sources_.world->x(), sources_.world->z()};
            std::unique_ptr<AiStrategicSide> owner(new (std::nothrow) AiStrategicSide(
                team, strategicMapWidth_, strategicMapHeight_, {0.f,0.f}, maximum, services));
            auto* result = owner.get();
            if (owner) strategicAllocations_.push_back(std::move(owner));
            demand(strategic_ && size_t(team) < strategic_->size(),
                "Original strategic side write exceeds Main's three slots");
            // ISAI::create can return null. Repeated creates replace the slot
            // after construction. Older published objects remain alive.
            (*strategic_)[size_t(team)] = result;
        }
    } catch (...) {
        interruptedStrategicCreation_ = true;
        throw;
    }
}
std::string AiMainConstruction::initialize(int value){
    demand(complete_,"Main init requires its completed actual constructor");
    AiEnvironmentGridSources grids;
    grids.sideCount=[this]{return settings().environment.knowledgeSides();};
    grids.captureInformationGridDimension=[this]{const auto* captured=&settings().environment;
        return std::function<int32_t()>([captured]{return captured->dimension();});};
    grids.worldSizeX=[this]{demand(sources_.world,"Environment reached absent WorldPref X");return sources_.world->x();};
    grids.worldSizeZ=[this]{demand(sources_.world,"Environment reached absent WorldPref Z");return sources_.world->z();};
    return initialization_->initialize(value,sources_.environment,grids,sources_.information,sources_.renderUtil);
}
bool AiConsoleMainOwner::init(int value,AiMainConstructionSources sources){
    demand(!failed_,"Interrupted AIConsole Main creation cannot be replayed");
    if(globals_.main)return false; //Original returns even if its Main has not called init.
    try{
        auto created=std::make_unique<AiMainConstruction>(globals_,std::move(sources));
        auto* pointer=created.get();allocations_.push_back(std::move(created));associated_=pointer;
        // Original re-resolves active Main after storing the newly created
        // association; reentrant publication may select a different owner.
        demand(globals_.main&&globals_.main->owner,"AIConsole lost published Main before init");
        (void)globals_.main->owner->initialize(value);
        return true;
    }catch(...){failed_=true;throw;}
}
int originalAiConsoleInitCommand(const std::vector<int32_t>& arguments,uint8_t& byteA0,
    const std::function<AiConsoleMainOwner*()>& publishedConsole,const AiMainConstructionSources& sources){
    if(arguments.size()==1){
        const int32_t value=arguments.front();byteA0=0;
        demand(bool(publishedConsole),"ai.init requires actual published AIConsole");
        auto* console=publishedConsole();demand(console,"ai.init reached absent AIConsole");
        (void)console->init(value,sources);
    }
    return 0;
}
}
