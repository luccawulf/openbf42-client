// SPDX-License-Identifier: GPL-3.0-or-later
// The in-game console (game_console.hpp) over the top of the view, and console.showFPS's frame rate.
// Included in encodeMenu's monitor pass, after the frame monitor.
{
    auto& console=bf::theGameConsole();
    const float left=ui.unproject(bf::V2{0,0}).x,right=ui.unproject(bf::V2{width,0}).x,across=right-left;
    bf::SpawnMenuFrame consoleText;
    auto line=[&](std::string value,float px,float py,float pw,std::array<float,4> rgba){
        bf::SpawnMenuDraw t;t.kind=bf::SpawnMenuDraw::Kind::Text;t.rectangle={px,py,pw,16};
        t.style="Style";t.text=std::move(value);t.font=radioWheelFont;t.rgba=rgba;consoleText.draws.push_back(std::move(t));
    };
    if(console.showFps){ // counted here, once a frame
        const double now=CACurrentMediaTime();++consoleFpsFrames;
        if(consoleFpsSince<=0)consoleFpsSince=now;
        if(now-consoleFpsSince>=.5){consoleFps=float(double(consoleFpsFrames)/(now-consoleFpsSince));consoleFpsFrames=0;consoleFpsSince=now;}
        char text[32];std::snprintf(text,sizeof(text),"FPS: %.0f",double(consoleFps));
        paint({right-78,4,74,18},{0,0,0,.55f},{0,0,1,1},whiteTexture);line(text,right-74,5,70,{1,1,.45f,1});
    }else consoleFpsSince=0;
    if(console.open){
        constexpr float top=0,tall=270,row=14;
        paint({left,top,across,tall},{.02f,.03f,.03f,.84f},{0,0,1,1},whiteTexture);
        paint({left,top+tall-22,across,1},{.55f,.66f,.55f,.8f},{0,0,1,1},whiteTexture);
        const auto shown=console.visible(size_t((tall-28)/row));
        float y=top+tall-26-row*float(shown.size());
        for(const auto& text:shown){line(text,left+8,y,across-16,{.85f,.92f,.85f,1});y+=row;}
        std::string input="> "+console.line();input.insert(2+console.cursor(),"|");
        line(input,left+8,top+tall-19,across-16,{1,1,1,1});
    }
    if(!radioWheelFont.empty()&&!consoleText.draws.empty())paintFrame(consoleText);
}
