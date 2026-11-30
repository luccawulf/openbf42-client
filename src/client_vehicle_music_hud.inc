// SPDX-License-Identifier: GPL-3.0-or-later
const auto& songs=modExtensions->vehiclePlaylist();
const float width=198, line=14, height=50+line*float(songs.size());
const float x=14-ui.rightGutter(), y=300-height*.5f;
auto slab=[&](float left,float top,float w,float h,std::array<float,4> color){
    paint({x+left,y+top,w,h},color,{0,0,1,1},whiteTexture);
};
// The cut corners and stepped bezel follow Neo's attitude indicator.
auto plate=[&](float inset,float cut,std::array<float,4> color){
    const float l=x+inset,r=x+width-inset,t=y+inset,b=y+height-inset;
    quadPaint({bf::V2{l+cut,t},bf::V2{r-cut,t},bf::V2{r,t+cut},bf::V2{l,t+cut}},color,{},whiteTexture);
    slab(inset,inset+cut,width-2*inset,height-2*(inset+cut),color);
    quadPaint({bf::V2{l,b-cut},bf::V2{r,b-cut},bf::V2{r-cut,b},bf::V2{l+cut,b}},color,{},whiteTexture);
};
plate(0,5,{.08f,.08f,.07f,1});
plate(1,4.5f,{.53f,.49f,.40f,1});
plate(2,4,{.10f,.11f,.09f,1});
slab(5,4,width-10,16,{.22f,.23f,.19f,1});
slab(6,23,15,height-48,{.15f,.16f,.13f,1});
const auto backdrop=modHudImages.find("RadioListWindow");
if(backdrop!=modHudImages.end())
    paint({x+1,y+1,width-2,height-2},{1,1,1,.85f},{0,0,161.f/256,263.f/512},backdrop->second);
bf::SpawnMenuFrame list;
const std::array<float,4> cream={.94f,.92f,.83f,1}, amber={1,.82f,.32f,1};
auto label=[&](std::string text,float left,float top,float w,std::array<float,4> color){
    bf::SpawnMenuDraw draw;
    draw.kind=bf::SpawnMenuDraw::Kind::Text;draw.text=std::move(text);draw.font=modHudTextFont;
    draw.rectangle={x+left,y+top,w,line};draw.clip=draw.rectangle;
    draw.style="Style";draw.rgba=color;list.draws.push_back(std::move(draw));
};
label("VEHICLE RADIO",8,4,width-16,cream);
if(vehicleMusic.track())label("PLAY",width-35,4,29,amber);
for(size_t i=0;i<songs.size();++i){
    const float top=23+float(i)*line;
    const bool playing=vehicleMusic.track()==i;
    if(playing)slab(3,top,width-6,line,{.33f,.28f,.16f,1});
    label(std::string(1,char('A'+i)),8,top,14,amber);
    label(songs[i].title,26,top,width-33,playing?amber:cream);
}
slab(6,height-22,width-12,1,{.44f,.42f,.33f,1});
label("Backspace  Off",8,height-18,100,cream);
label("Esc  Close",width-70,height-18,66,cream);
paintFrame(list);
