// SPDX-License-Identifier: GPL-3.0-or-later
// The More page behind the original Video page, made from a stand-in of that page with the
// positions the game's own menu gives it.
// clang++ -std=c++17 -Isrc tests/more_video_page.cpp
#include "more_video_page.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b){return std::fabs(a-b)<.6f;}

static RetailFrontFrame videoPage(){
    RetailFrontFrame f;
    auto picture=[&](const std::string& texture,float x,float y,float w,float h){SpawnMenuDraw d;d.texture=texture;d.rectangle={x,y,w,h};f.draws.push_back(d);};
    auto text=[&](const std::string& key,float x,float y){SpawnMenuDraw d;d.kind=SpawnMenuDraw::Kind::Text;d.text=key;d.localized=true;d.rectangle={x,y,150,20};f.draws.push_back(d);};
    picture("Menu/Background.tga",0,85,800,450);
    picture("Menu/options/menu_videoperf_256x128.tga",65,125,256,128);text("VIDEO_OPTIONS_VIDEO_PERF",77,133);
    picture("",71,153,170,14);text("VIDEO_OPTIONS_CUSTOM",77,156);
    picture("Menu/options/menu_videodispl_256x256.tga",65,230,256,256);text("VIDEO_OPTIONS_DISPLAY_MODE",77,238);
    picture("Menu/options/menu_options_512x512.tga",300,125,512,512);text("VIDEO_OPTIONS",312,133);
    text("VIDEO_OPTIONS_GRAPHICS_QUALITY",312,165);picture("",473,164,76,11);picture("",474,165,74,9);picture("",507.3f,166,7,7);text("VIDEO_OPTIONS_MEDIUM",558,165);
    text("VIDEO_OPTIONS_SHADOWS",312,290);picture("",473,285,19,19);picture("",474,286,17,17);picture("",478,290,9,9);
    text("VIDEO_OPTIONS_RENDER_WITH_SPAWN",312,375);picture("",473,370,19,19);
    picture("Menu/knapp3_N.tga",345,85,128,128);text("MENU_DEFAULT",353,94);
    picture("Menu/knapp3_N.tga",453,85,128,128);text("MENU_SAVE",461,94);
    picture("Menu/knapp2_N.tga",453,59,128,128);text("MENU_VIDEO",461,68);
    auto button=[&](const std::string& action,float x,float y,float w,float h){SpawnMenuButton b;b.action=action;b.rectangle={x,y,w,h};f.buttons.push_back(b);};
    button("Options/Video/ChangeVideoPerformance",71,153,170,14);button("Options/Video/ScrollUpDisplayModeList",234,257,16,8);
    button("Options/Video/Shadows",474,286,17,17);f.buttons.back().numericWrites={{"Options/Video/Shadows",0}};
    button("Options/Controls/ShowControlsConfirmation",345,85,109,25);button("Options/Video/SaveVideoOptions",453,85,109,25);
    button("VideoNavigation",453,59,107,24);
    RetailFrontWidget modes;modes.kind=RetailFrontWidget::Kind::List;modes.binding="Options/Video/DisplayModeList";modes.rectangle={69,242,177,200};f.widgets.push_back(modes);
    RetailFrontWidget quality;quality.kind=RetailFrontWidget::Kind::Slider;quality.binding="Options/Video/GraphicsQuality";quality.rectangle={475,166,68,7};
    quality.minimum=1;quality.maximum=3;quality.thumbWidth=3.4f;quality.integerValue=true;f.widgets.push_back(quality);
    f.audioEvents.push_back({RetailFrontFrame::AudioEvent::Kind::Press,{474,286,17,17},"Sound/PlayMenuCheck"});
    f.audioEvents.push_back({RetailFrontFrame::AudioEvent::Kind::Hover,{454,86,107,24},"Sound/PlayMenuHighLight"});
    return f;
}
static const SpawnMenuDraw* textNamed(const RetailFrontFrame& f,const std::string& s){for(const auto& d:f.draws)if(d.kind==SpawnMenuDraw::Kind::Text&&d.text==s)return &d;return nullptr;}
static const SpawnMenuButton* buttonFor(const RetailFrontFrame& f,const std::string& a){for(const auto& b:f.buttons)if(b.action==a)return &b;return nullptr;}
static const RetailFrontWidget* widgetFor(const RetailFrontFrame& f,const std::string& b){for(const auto& w:f.widgets)if(w.binding==b)return &w;return nullptr;}
static bool drawnAt(const RetailFrontFrame& f,float x,float y){for(const auto& d:f.draws)if(near(d.rectangle[0],x)&&near(d.rectangle[1],y))return true;return false;}
static bool pictureNamed(const RetailFrontFrame& f,const std::string& t){for(const auto& d:f.draws)if(d.texture==t)return true;return false;}

// The Video page gets a MORE button beside SAVE, drawn as SAVE is, one button further along.
static void theVideoPageGetsAMoreButtonBesideSave(){
    auto f=videoPage();const size_t before=f.draws.size();
    CHECK(addMoreVideoButton(f));
    const auto* more=buttonFor(f,moreVideoAction);CHECK(more);
    CHECK(near(more->rectangle[0],561)&&near(more->rectangle[1],85)&&near(more->rectangle[2],109)&&near(more->rectangle[3],25));
    const auto* label=textNamed(f,"MORE");CHECK(label&&!label->localized&&near(label->rectangle[0],569)&&near(label->rectangle[1],94));
    CHECK(drawnAt(f,561,85));CHECK(f.draws.size()==before+2);
    CHECK(buttonFor(f,"Options/Video/SaveVideoOptions")&&textNamed(f,"MENU_SAVE")); // SAVE is untouched
}
static std::vector<MoreVideoRow> rows(){
    return {{"OpenBF42/Video/TextureSize","TEXTURE SIZE:",{"1K","2K","FULL"},2,true,true},
            {"OpenBF42/Video/Water","ENHANCED WATER:",{"OFF","ON"},1,true,true},
            {"OpenBF42/Video/LongShadows","LONG SHADOWS:",{"OFF","ON"},0,true,false},
            {"OpenBF42/Video/CleanSky","CLEAN SKY:",{"OFF","ON"},0,false,true}};
}
// The More page keeps the Video page's frame and right-hand panel, and shows the rows in it the way
// the Video page draws its sliders and boxes, 30 apart from the first row's place.
static void theMorePageShowsTheRows(){
    auto f=videoPage();CHECK(makeMoreVideoPage(f,rows()));
    CHECK(!pictureNamed(f,"Menu/options/menu_videoperf_256x128.tga")&&!pictureNamed(f,"Menu/options/menu_videodispl_256x256.tga")); // the left panels go
    CHECK(!widgetFor(f,"Options/Video/DisplayModeList")&&!buttonFor(f,"Options/Video/ChangeVideoPerformance"));
    CHECK(!textNamed(f,"VIDEO_OPTIONS_SHADOWS")&&!buttonFor(f,"Options/Video/Shadows")&&!widgetFor(f,"Options/Video/GraphicsQuality"));
    CHECK(pictureNamed(f,"Menu/options/menu_options_512x512.tga")&&pictureNamed(f,"Menu/Background.tga"));
    CHECK(textNamed(f,"MORE VIDEO OPTIONS")&&!textNamed(f,"VIDEO_OPTIONS"));
    // A slider: its widget, track, thumb at the chosen value and the value's name.
    const auto* size=textNamed(f,"TEXTURE SIZE: *");CHECK(size&&near(size->rectangle[0],312)&&near(size->rectangle[1],165));
    const auto* slider=widgetFor(f,"OpenBF42/Video/TextureSize");
    CHECK(slider&&slider->kind==RetailFrontWidget::Kind::Slider&&slider->minimum==0&&slider->maximum==2&&near(slider->rectangle[0],475)&&near(slider->rectangle[1],166));
    CHECK(drawnAt(f,473,164)&&drawnAt(f,541,166)&&textNamed(f,"FULL"));
    // A ticked box writes the other value when clicked; an empty one has no tick.
    const auto* water=buttonFor(f,"OpenBF42/Video/Water");CHECK(water&&near(water->rectangle[0],474)&&near(water->rectangle[1],191));
    CHECK(water->numericWrites.at("OpenBF42/Video/Water")==0);CHECK(drawnAt(f,478,195)&&drawnAt(f,473,190));
    const auto* shadows=buttonFor(f,"OpenBF42/Video/LongShadows");CHECK(shadows&&shadows->numericWrites.at("OpenBF42/Video/LongShadows")==1);
    CHECK(!drawnAt(f,478,225)&&textNamed(f,"LONG SHADOWS:"));
    // A greyed-out row can't be changed.
    CHECK(!buttonFor(f,"OpenBF42/Video/CleanSky"));const auto* clean=textNamed(f,"CLEAN SKY: *");CHECK(clean&&clean->rgba[3]<.7f);
    CHECK(textNamed(f,"* FROM THE NEXT MAP"));
    // BACK in MORE's place; DEFAULT, which resets the Video page, goes; SAVE stays.
    const auto* back=buttonFor(f,moreVideoBackAction);CHECK(back&&near(back->rectangle[0],561));CHECK(textNamed(f,"BACK"));
    CHECK(!buttonFor(f,"Options/Controls/ShowControlsConfirmation")&&!textNamed(f,"MENU_DEFAULT"));
    CHECK(buttonFor(f,"Options/Video/SaveVideoOptions")&&buttonFor(f,"VideoNavigation"));
    for(const auto& e:f.audioEvents)CHECK(!(near(e.rectangle[0],474)&&near(e.rectangle[1],286))); // the old box's sound went with it
}
// A box clicks as the Video page's own do: the check sound when it ticks, the other when it clears.
static void theBoxesClickLikeTheVideoPages(){
    auto f=videoPage();CHECK(makeMoreVideoPage(f,rows()));
    auto soundAt=[&](float x,float y)->std::string{for(const auto& e:f.audioEvents)if(near(e.rectangle[0],x)&&near(e.rectangle[1],y))return e.function;return "";};
    CHECK(soundAt(474,191)=="Sound/PlayMenuUnCheck"); // Enhanced water is ticked
    CHECK(soundAt(474,221)=="Sound/PlayMenuCheck");   // Long shadows isn't
    CHECK(soundAt(474,251).empty());                   // Clean sky can't be changed
}
// A setting with two choices can still be a slider (Texture size where the device allows 1K and 2K).
static void twoChoicesCanBeASlider(){
    auto f=videoPage();MoreVideoRow size{"OpenBF42/Video/TextureSize","TEXTURE SIZE:",{"1K","2K"},1,true,true,true};
    CHECK(makeMoreVideoPage(f,{size}));const auto* w=widgetFor(f,"OpenBF42/Video/TextureSize");
    CHECK(w&&w->kind==RetailFrontWidget::Kind::Slider&&w->maximum==1);CHECK(textNamed(f,"2K"));CHECK(!buttonFor(f,"OpenBF42/Video/TextureSize"));
}
// A movie on the page stays on its own picture when the pictures before it are cleared.
static void aMovieKeepsItsPicture(){
    auto f=videoPage();SpawnMenuDraw movie;movie.texture="movie";movie.rectangle={20,540,64,64};f.draws.push_back(movie);f.movies[f.draws.size()-1]="intro";
    CHECK(makeMoreVideoPage(f,rows()));CHECK(f.movies.size()==1);
    const auto at=f.movies.begin()->first;CHECK(at<f.draws.size()&&f.draws[at].texture=="movie");
}
// MORE copies SAVE as it looks when nothing is pointed at, not SAVE lit up.
static void moreLooksLikeAnUnlitButton(){
    auto f=videoPage();for(auto& d:f.draws)if(d.texture=="Menu/knapp3_N.tga"&&near(d.rectangle[0],453))d.texture="Menu/knapp3_MC.tga";
    CHECK(addMoreVideoButton(f));bool unlit=false;
    for(const auto& d:f.draws)if(near(d.rectangle[0],561)&&near(d.rectangle[1],85)){CHECK(d.texture!="Menu/knapp3_MC.tga");unlit|=d.texture=="Menu/knapp3_N.tga";}
    CHECK(unlit);
}
// A mod's Video page without the rows the More page is laid out from is left as it is.
static void aPageWithoutTheVideoRowsIsLeftAlone(){
    RetailFrontFrame f;SpawnMenuDraw d;d.texture="Menu/Background.tga";f.draws.push_back(d);
    CHECK(!addMoreVideoButton(f));CHECK(!makeMoreVideoPage(f,rows()));CHECK(f.draws.size()==1&&f.buttons.empty());
}

// More rows than the panel holds 30 apart (0.15.0: eleven) close up evenly, the last and the note
// still where eight leave them.
static void manyRowsCloseUp(){
    std::vector<MoreVideoRow> many;for(int i=0;i<11;++i)many.push_back({"OpenBF42/Video/Row"+std::to_string(i),"ROW "+std::to_string(i)+":",{"OFF","ON"},0,true,i==0});
    auto f=videoPage();CHECK(makeMoreVideoPage(f,many));
    const auto* first=textNamed(f,"ROW 0: *");const auto* second=textNamed(f,"ROW 1:");const auto* last=textNamed(f,"ROW 10:");
    CHECK(first&&second&&last);
    const float pitch=second->rectangle[1]-first->rectangle[1];CHECK(pitch>=21&&pitch<30);
    CHECK(last->rectangle[1]-first->rectangle[1]<=7*30+1);
    const auto* note=textNamed(f,"* FROM THE NEXT MAP");CHECK(note&&note->rectangle[1]<=first->rectangle[1]+8*30+6+1);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theVideoPageGetsAMoreButtonBesideSave);
    RUN(theMorePageShowsTheRows);
    RUN(aPageWithoutTheVideoRowsIsLeftAlone);
    RUN(theBoxesClickLikeTheVideoPages);
    RUN(twoChoicesCanBeASlider);
    RUN(aMovieKeepsItsPicture);
    RUN(moreLooksLikeAnUnlitButton);
    RUN(manyRowsCloseUp);
    std::cout<<"more video page tests passed"<<std::endl;
}
