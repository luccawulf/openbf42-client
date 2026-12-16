// SPDX-License-Identifier: GPL-3.0-or-later
const auto& album=modExtensions->vehiclePlaylist();
float x=14-ui.rightGutter(),y=119;
paint({x,y,264,264},{1,1,1,1},{0,0,1,1},modHudImages.at("TapeFace"));
bf::SpawnMenuFrame tape;
using Ink=std::array<float,4>;
auto label=[&](std::string s,float dx,float dy,float width,Ink color){
    bf::SpawnMenuDraw row;row.kind=bf::SpawnMenuDraw::Kind::Text;row.font=radioWheelFont;
    row.text=std::move(s);row.rectangle={x+dx,y+dy,width,17};row.clip=row.rectangle;row.style="Style";row.rgba=color;
    tape.draws.push_back(row);
};
Ink dark{.063f,.16f,.18f,1},bright{.58f,1,.84f,1},cream{.9f,.93f,.91f,1};
char digits[40];
int elapsed=int(vehicleMusic.playbackTime());
auto selected=vehicleMusic.track();
std::snprintf(digits,sizeof(digits),"%02d    %02d:%02d",selected?int(*selected)+1:0,elapsed/60,elapsed%60);
label(digits,43,65,125,dark);
label(selected?"PLAY":"STOP",176,65,60,dark);
if(album.empty()){
    label("NO TAPE",41,111,185,bright);
    label("SDAT   /   MP3",41,141,180,cream);
}
for(size_t i=0;i<album.size();i++){
    const float dx=i<5?0.f:248.f;
    const float top=i<5?101+float(i)*17:float(i-5)*17;
    if(i>=5)paint({x+dx+24,y+top,216,17},{.038f,.061f,.071f,.95f},{0,0,1,1},whiteTexture);
    if(selected==i)paint({x+dx+25,y+top,214,17},{.10f,.26f,.24f,1},{0,0,1,1},whiteTexture);
    label(std::string(1,char('A'+i)),dx+33,top,18,bright);
    label(album[i].title,dx+53,top,177,selected==i?bright:cream);
}
label("Backspace  Stop      Esc  Close",33,203,212,cream);
paintFrame(tape);
