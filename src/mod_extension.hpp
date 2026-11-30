// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace bf {
// API v1 passes detached values. Object pointers, local files and sockets
// never cross this boundary. Each hook defines its own units and command types.
struct ModExtensionEvent {
    std::map<std::string,double> numbers;
    std::map<std::string,std::string> strings;
};

struct ModMusicTrack {
    std::string title;
    std::filesystem::path file;
};

class ModExtensionRuntime {
public:
    // Inspect only the selected mod's own directory. A legacy remote session
    // cannot activate any installed mod code, even through inherited assets.
    static std::unique_ptr<ModExtensionRuntime> load(const std::filesystem::path& selectedMod,
                                                     bool remoteSession);
    ~ModExtensionRuntime();
    bool handles(const std::string& hook) const;
    // Selected local mod's bounded, declared DDS resources. The renderer exposes
    // only successful symbolic handles to scripts, never their paths or bytes.
    const std::map<std::string,std::vector<uint8_t>>& hudImages() const;
    const std::vector<std::filesystem::path>& localArchives() const;
    const std::vector<ModMusicTrack>& vehiclePlaylist() const;
    std::vector<ModExtensionEvent> dispatch(const std::string& hook,const ModExtensionEvent& event);
    std::vector<std::string> diagnostics() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    ModExtensionRuntime();
};
}
