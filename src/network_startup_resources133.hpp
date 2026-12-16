// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "network_texture_loading132.hpp"
#include <array>
#include <memory>

namespace bf {class GameModCatalog;class GameModActivation;}
namespace bf::net {
// Setup::initEngine writes this before subsequent startup scripts. It does
// not reset the working directory, checksum, engine registries or resources.
void initializeOriginalEngineConsole133(AiStartupConsole&);
struct OriginalMenuResourceStage133 {
    const char* stream;
    uint32_t group;
    bool delayed;
};
// BfMenu::load order; flags are the actual caller's flags, not game-mode guesses.
std::array<OriginalMenuResourceStage133,3> originalMenuResourceStages133(uint32_t flags);

// A named font handle is distinct from the texture used for the DIF atlas.
// The caller owns the process-wide names and shares them across Ref2System instances.
enum class OriginalMenuFontResult {Loaded,Missing,Unsupported};
// RenderSetup::loadFonts constructs two independent world-text fonts. They
// share the TextureManager cache with the menu and use the unlocalized path.
unsigned loadOriginalWorldFonts(NetworkTextureLoading&,const NetworkTextureFiles&);
// Setup::loadArchives reloads two fixed UI textures after replacing the
// archive search paths. Existing menu handles keep their texture objects.
unsigned reloadOriginalArchiveTextures(NetworkTextureLoading&);
class OriginalMenuFontCache {
    NetworkTextureLoading& textures_;
    std::set<std::string>& global_;
    std::set<std::string> local_;
public:
    OriginalMenuFontCache(NetworkTextureLoading& textures,std::set<std::string>& global):textures_(textures),global_(global){}
    OriginalMenuFontResult fontHandle(const std::string& name,const std::string& language,const NetworkTextureFiles&);
};

// Ref2System picture handles are distinct from the TextureManager cache. Feed
// actual original onStream/onUpdate/pictureHandle calls in their execution
// order. This class does not discover those calls by scanning image strings,
// and does not certify a complete startup cache by itself.
class OriginalMenuTextureCache133 {
    struct Picture {std::string name,file;uint32_t group=0;bool loaded=false;};
    NetworkTextureLoading& textures_;
    std::vector<Picture> pictures_;
    bool load(Picture&);
    Picture* findPicture(const std::string&);
public:
    explicit OriginalMenuTextureCache133(NetworkTextureLoading& textures):textures_(textures){}
    bool pictureHandle(const std::string& name,bool delayed,uint32_t group);
    // Reached original Texture::reload, not an unsolicited renderer preload.
    bool reload(const std::string& name);
    // QuadDrawer::setStates reloads an existing handle whose texture is
    // absent. A null handle or a resident texture performs no file work.
    bool reloadForPaint(const std::string& name);
    bool hasPicture(const std::string& name){return findPicture(name)!=nullptr;}
    size_t unloadGroup(uint32_t group);
    size_t pictureCount()const{return pictures_.size();}
    NetworkTextureLoading& textures(){return textures_;}
};
// Resource effects of BfMenu::paint when entering a different menu path.
// BfMenu::load ends with group 4 active before the first paint.
enum class OriginalMenuScreen {Unset=-1,Main=0,InGame=1,Loading=3};
struct OriginalMenuPaintResources {
    OriginalMenuScreen current=OriginalMenuScreen::Unset;
    uint32_t group=4;
    size_t changeScreen(OriginalMenuScreen,uint32_t loadedMask,OriginalMenuTextureCache133&);
};
// Record picture handles from main-menu updates, including the movie node
// and offscreen list rows. Repeated names within the visit share one handle.
struct MainMenuListPictures {
    // Expansion -> base is the original inline cross-game join. Its browser
    // pictures were requested from the expansion before the map was mounted.
    std::shared_ptr<const GameModActivation> expansionBrowser;
    std::vector<std::string> requests;
    std::set<std::string> painted;
    bool sawMain=false,sawInternet=false,returningToSkirmish=false;
    bool paintedSkirmish=false,paintedInternet=false;
    std::optional<std::string> initialSkirmishThumbnail;
    // A delayed handle starts loading when its first textured quad is bound.
    // Keep update requests interleaved with the first draws of each frame.
    struct VisitPicture {std::string name;bool paint;};
    std::vector<VisitPicture> skirmishVisit;
    void paintedPicture(const std::string&);
    std::string unsupportedVisit;
    void remember(const std::string&);
    void rememberInstalledGames(const GameModCatalog&);
    size_t acquire(OriginalMenuTextureCache133&,uint32_t group,size_t* paintReloads=nullptr)const;
    std::string firstUnobservedJoinResource(OriginalMenuTextureCache133&,const std::optional<std::string>& skirmishThumbnail={})const;
};
// BfMenu::setInGameMap reaches pictureHandle once with the exact current Game
// level path. Caller supplies the actual existing menu cache and context;
// absent menus and unsuccessful pictures do not turn this void phase into an
// error. No normalization is applied to the original picture-cache name.
void loadOriginalIngameMapResources135(OriginalMenuTextureCache133* pictures,
    const std::string& gameLevelPath,bool delayed,uint32_t group);
}
