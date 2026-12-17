// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_information_grid.hpp"
#include "ai_startup.hpp"
namespace bf {
struct WorldMapGridInitialization {
    AiSpawnPosition minimum,maximum;
    int32_t depth;
    AiSpawnWorldPosition parameters;
};
// WorldPref's four size fields and the complete Setup::setWorldSize leaf.
// The required callback is the actual ObjectManager::initGrid phase, not an
// observer: Console.worldSize cannot silently succeed with only field writes.
class WorldMapSizeState {
    float x_=4096,z_=4096;
    int32_t integerX_=4096,integerZ_=4096;
    std::optional<AiStartupSource> source_;
public:
    using InitializeGrid=std::function<void(const WorldMapGridInitialization&)>;
    float x()const{return x_;} float z()const{return z_;}
    int32_t integerX()const{return integerX_;} int32_t integerZ()const{return integerZ_;}
    const auto& source()const{return source_;}
    void set(int32_t,const InitializeGrid&);
    AiStartupCommandResult dispatch(const AiStartupCommand&,const InitializeGrid&);
};
// Only the two AISettings fields consumed by BFEnvironment grid construction.
// This does not stand in for the full settings singleton or ai.init.
class AiEnvironmentGridSettings {
    int32_t sides_=0,dimension_=32,squads_=0;
    std::optional<AiStartupSource> sidesSource_,dimensionSource_;
public:
    int32_t sides()const{return sides_;}
    int32_t dimension()const{return dimension_;}
    // How many sides can know things about each other. The same as sides() but for Battle Royale, where every
    // squad is a side while the strategic layer (flags, two teams) keeps the level's own two.
    int32_t knowledgeSides()const{return squads_>0?squads_:sides_;}
    void setSquads(int32_t value){squads_=value;}
    void setSides(int32_t value){sides_=value;sidesSource_.reset();}
    void setDimension(int32_t value){dimension_=value;dimensionSource_.reset();}
    const auto& sidesSource()const{return sidesSource_;}
    const auto& dimensionSource()const{return dimensionSource_;}
    AiStartupCommandResult dispatch(const AiStartupCommand&);
};
struct AiEnvironmentGridSources {
    std::function<int32_t()> sideCount,informationGridDimension;
    // Actual WorldPref fields, distinct from AISettings navigation map size.
    std::function<float()> worldSizeX,worldSizeZ;
    // Resolve the actual current AISettings once per grid, BEFORE WorldPref
    // reads, returning its captured dimension getter for both calls. The old
    // getter above denotes an explicitly fixed settings identity only.
    std::function<std::function<int32_t()>()> captureInformationGridDimension={};
};
struct AiEnvironmentGridShape {
    int32_t width,height;
    AiSpawnPosition origin,extent;
};
// BFEnvironment's two owned grid arrays only. Does not publish IAIEnvironment
// or claim completion of its Aimer, matrix, scratch lists, or AIMain owner.
// Provider captures and Information handles must outlive all these grids.
class AiEnvironmentGrids {
    struct Entry {AiEnvironmentGridShape shape;std::unique_ptr<AiInformationGrid> grid;};
    std::array<std::vector<Entry>,2> grids_;
public:
    AiEnvironmentGrids(const AiEnvironmentGridSources&,const AiInformationGridProviders&);
    ~AiEnvironmentGrids();
    // BFEnvironment destroys grid pointees before Aimer, but releases these
    // pointer arrays later, after scratch storage and the tree.
    void releaseEntries();
    AiEnvironmentGrids(const AiEnvironmentGrids&)=delete;
    AiEnvironmentGrids& operator=(const AiEnvironmentGrids&)=delete;
    AiInformationGrid& grid(int side,bool primary);
    const AiInformationGrid& grid(int side,bool primary)const;
    const AiEnvironmentGridShape& shape(int side,bool primary)const;
    size_t sideSlots()const{return grids_[0].size();}
};
}
