// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <memory>
#include <string>

namespace bf {
class GameModActivation;
class ObjectSoundLanguageOptions;
std::filesystem::path fileWithinMod(const std::filesystem::path& root,const std::string& name);
enum class FrontMusicTrack { Menu=1, Loading=2, Win=3, Lose=4, CampaignLose=5, Debriefing=6, Level=7, Intro=8 };

// Streaming decoder for the audio track of the original Bink 1 containers.
// Samples are interleaved floating point PCM at the authored sample rate.
class BinkMusicStream {
    struct Impl;std::unique_ptr<Impl> impl_;
public:
    explicit BinkMusicStream(const std::filesystem::path&);
    ~BinkMusicStream();
    unsigned rate()const;
    unsigned channels()const;
    size_t read(float* output,size_t frames);
    void rewind();
};

class FrontMusic {
    struct Impl;std::unique_ptr<Impl> impl_;
public:
    FrontMusic();
    ~FrontMusic();
    bool configure(const std::filesystem::path& modDirectory);
    bool configure(const GameModActivation&);
    bool play(FrontMusicTrack);
    bool playLevel(const std::string& relativeFilename);
    bool playing()const;
    bool playing(FrontMusicTrack) const;
    void stop();
    void setVolume(float);
    void setMenuMuted(bool);
    void setLevels(float music,float effects); // replaces the volumes read from the game profile
    float playbackVolume() const;
    float configuredMusicVolume() const;
    float effectsVolume() const;
    const ObjectSoundLanguageOptions& soundLanguageOptions() const;
    std::string lastError()const;
};
}
