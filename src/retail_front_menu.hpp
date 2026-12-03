// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "spawn_menu.hpp"
namespace bf {
enum class RetailFrontPage {Home, SinglePlayer, InstantBattle, Profile, Options, GeneralOptions, Controls, CustomGame, Multiplayer, Internet, Local, CreateGame, Loading, Intro, Sound, Video, Credits};
struct RetailFrontWidget {
    enum class Kind {List, Edit, Slider};
    Kind kind;
    std::string binding,action,font;
    std::array<float,4> rectangle{};
    float rowHeight=0;
    std::string doubleClickAction;
    float firstRowY=0;
    size_t visibleRows=0;
    float minimum=0,maximum=0,interval=0,thumbWidth=0;
    int maximumCharacters=0;
    bool numeric=false,enabled=true,integerValue=false;
    size_t sourceOffset=0;
    std::array<float,4> scrollThumb{},scrollHit{};
    size_t totalRows=0,firstRow=0,paintedRows=0;
    float scrollStep=0;
};
struct RetailLoadMenuPictures {
    // VariablePictureNode::onUpdate and the subsequent nonempty texture
    // batches run at different times. Preserve each order before GPU aliases.
    std::vector<std::string> selected,painted;
};
struct RetailMenuPictureRequest {
    enum class Kind {Variable,Movie,MovieFallback};
    std::string value;
    Kind kind;
    // BfBinkNode rewrites the movie stem with Setup's active mod during
    // streaming. Its fallback picture stays in the menu texture namespace.
    std::string handle(const std::string& mod)const;
};
struct RetailFrontFrame:SpawnMenuFrame {
    struct AudioEvent {
        enum class Kind {Hover,Press};
        Kind kind;
        std::array<float,4> rectangle;
        std::string function;
    };
    std::vector<RetailFrontWidget> widgets;
    std::map<size_t,std::string> movies;
    // Variable-picture and movie nodes acquire handles during graph updates,
    // including pictures whose subsequent draw is transparent or clipped.
    std::vector<RetailMenuPictureRequest> pictureRequests;
    std::vector<AudioEvent> audioEvents;
    // Active VariablePictureNode requests involving the selected level. A
    // zero-alpha effect can hide a draw without suppressing its handle lookup.
    RetailLoadMenuPictures loadPictures;
    // Settled values of authored timed transitions, keyed by completion action.
    std::map<std::string,std::map<std::string,float>> transitionWrites;
};
class RetailFrontMenu {
    struct Impl;
    std::shared_ptr<const Impl> impl_;
public:
    static RetailFrontMenu load(Vfs&);
    // Numeric actions whose LoadMenu timeouts are already due when SetLevel
    // changes TransitionEffect. Later timed animations have their own clocks.
    std::map<std::string,float> immediateLoadActions(const SpawnMenuView&)const;
    RetailFrontFrame frame(RetailFrontPage,const SpawnMenuView& = {},
        const std::function<bool(const std::string&)>& actionEnabled={})const;
};
}
