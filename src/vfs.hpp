// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "rfa.hpp"
#include <map>
#include <memory>
#include <optional>
#include <functional>
namespace bf {
// OldConsole exposes the session role and the ruleset separately. Standalone
// level loads use local hosted Conquest unless their caller selects a mode.
struct LevelScriptMode {
    enum class Role {Single,Client,Server,ClientServer};
    Role role=Role::ClientServer;
    uint32_t gameplay=2;
    bool royale=false; // Battle Royale on this level (royale_host.hpp)
    std::optional<std::string> readProperty(const std::string& lowerName)const;
};
class Vfs {
    struct Location { size_t archive,entry; };
    mutable std::vector<std::unique_ptr<Archive>> archives_;
    mutable std::vector<std::filesystem::path> paths_;
    std::map<std::string,Location> index_;
    // Original FileManager keeps an ordered vector for each archive namespace.
    mutable std::map<std::string,std::map<std::string,Location>> originalGroups_;
    // Enumeration retains each provider; case-sensitive findFiles de-dup occurs
    // before Game lowercases declarations, unlike no-case file-open lookup.
    mutable std::map<std::string,std::vector<size_t>> originalArchiveOrder_;
    // Setup registers every level archive. Defer opening each namespace until
    // it is requested, retaining the original dependency/patch insertion order.
    mutable std::map<std::string,std::vector<std::pair<std::filesystem::path,std::string>>> deferredOriginalGroups_;
    void openDeferredOriginalGroup(const std::string&)const;
    void cacheOriginalArchive(const std::filesystem::path&,const std::string&)const;
    std::vector<std::filesystem::path> looseRoots_,lexiconFiles_;
    mutable std::map<std::string,std::filesystem::path> looseCache_;
    std::optional<Location> originalLocation(const std::string&,bool& groupFound)const;
    std::filesystem::path looseLocation(const std::string&,bool existsQuery)const;
    std::string levelPrefix_;
    friend class GameModActivation;
    friend class LevelTexturePaths;
    mutable std::map<std::string,std::vector<std::string>> levelTextureDirectories_;
public:
    LevelScriptMode levelScriptMode;
    // Optional synchronous progress pump. It observes read boundaries without
    // changing resolution, caching, bytes or archive/loose-file precedence.
    std::function<void()> loadingCallback;
    // Successful decoded resource work, once per read (including repeated
    // reads), before the post-read repaint. Failed reads/contains/source do
    // not contribute. These are native VFS bytes, not retail stream I/O bytes.
    std::function<void(const std::string&,uint64_t)> loadingRead;
    void mount(const std::filesystem::path& path);
    // Setup::loadArchives order, first entry wins within the most-specific group.
    void mountOriginalArchive(const std::filesystem::path&,const std::string& archiveName);
    void setOriginalSearchRoots(std::vector<std::filesystem::path>);
    const std::vector<std::filesystem::path>& originalSearchRoots()const{return looseRoots_;}
    const std::vector<std::filesystem::path>& originalLexiconFiles()const{return lexiconFiles_;}
    static std::vector<std::filesystem::path> levelArchives(const std::filesystem::path& directory);
    void mountLevelFiles(const std::filesystem::path& baseMap);
    void mountLevel(const std::filesystem::path& path);
    const std::string& levelPrefix() const {return levelPrefix_;}
    // Case-preserved directory returned by enumeration of the mounted level.
    std::string originalLevelDirectory()const;
    bool contains(const std::string& name) const;
    Bytes read(const std::string& name);
    // Original FileManager read-mode boundary: archive-only suppresses disk
    // fallback, including nested run/include during loadAllConFiles. Missing
    // returns null; malformed resources/read failures still report errors.
    std::optional<Bytes> readOriginal(const std::string& name,bool archiveOnly);
    // Recursive original findFiles inventory, relative to the supplied prefix.
    // Matching archive namespaces suppress loose directory enumeration.
    std::vector<std::string> findOriginalFiles(const std::string& prefix,bool nonemptyOnly=false) const;
    std::vector<std::string> findOriginalDirectories(const std::string& prefix)const;
    std::string text(const std::string& name) { auto b=read(name);return {b.begin(),b.end()}; }
    std::vector<std::string> names() const;
    std::string source(const std::string& name) const;
    size_t archiveCount() const {return archives_.size();}
};
// Game::load registers the current level as an extra FileManager search path.
std::string resolveLevelFile(const Vfs&,const std::string& levelPrefix,const std::string& name);
}
