// SPDX-License-Identifier: GPL-3.0-or-later
// Optional walker instrument sheet, specified by the mod. Keep the central
// field clear once the link finishes. All values use the hosted tick clock.
const auto& w=*walker;
const auto panel=modHudImages.at("PilotInstruments");
const float left=9-ui.rightGutter(),right=791+ui.rightGutter();
using Color=std::array<float,4>;
const Color jade{.38f,1,.74f,1},amber{1,.67f,.19f,1},red{1,.24f,.085f,1};
auto fill=[&](float x,float y,float dx,float dy,Color c){paint({x,y,dx,dy},c,{0,0,1,1},whiteTexture);};
auto plate=[&](float x,float y,float sy,float sw,float sh,float scale){
    paint({x,y,sw*scale,sh*scale},{1,1,1,1},{0,sy/512,sw/512,(sy+sh)/512},panel);
};
bf::SpawnMenuFrame labels;
auto line=[&](float x,float y,float width,const std::string& title,Color ink){
    bf::SpawnMenuDraw d;d.kind=bf::SpawnMenuDraw::Kind::Text;d.font=radioWheelFont;
    d.text=title;d.rectangle={x,y,width,17};d.style="Style";d.rgba=ink;d.textOutline=true;
    labels.draws.push_back(d);
};
const int speed=int(simd_length(w.velocity)*3.6f+.5f);
const bool air=w.air>.01f;
const int bearing=(360+int(std::round(w.yaw*57.29578f)))%360;
const auto mode=air?"AIR":w.blocked?"LIMIT":w.crouch>.4f?"LOW":speed<1?"IDLE":w.pace>.45f?"RUN":"WALK";
plate(left,512,0,408,160,.50f);
plate(right-181,526,160,362,132,.50f);
line(left+12,548,80,std::to_string(speed)+" km/h",jade);
line(left+106,548,94,std::string(mode),w.blocked?red:amber);
const auto eye=w.air+w.height*(.89f-.066f*w.pace*w.blend-.157f*w.crouch);
line(right-171,553,82,std::to_string(int(eye+.5f))+" m",jade);
line(right-92,553,85,std::to_string(bearing)+" DEG",amber);
for(int i=0;i<29;i++)fill(left+12+6*i,571,4,7,i*3.6f*w.fast/29.f<speed?(i<23?jade:amber):Color{.12f,.26f,.22f,.8f});
for(int i=0;i<26;i++){
    float h=3+7*std::abs(std::sin(w.clock*3.85f+i*.41f)*std::cos(w.clock*2.f+i*.25f));
    fill(right-170+i*6,578-h*.5f,4,h,w.startup>.5f?red:jade);
}
// Project the eye height onto a metre tape at the edge of the glass.
// The chase view uses the very same pilot datum, independent of camera collision.
if(w.inside&&!vehicleMusic.visible()&&!radioControls.category){
    const float eyeY=eye;
    const Color glass{.018f,.05f,.085f,.69f};
    const Color silver{.86f,.99f,.91f,.85f};
    fill(left,9,161,27,glass);
    fill(left,9,3,27,w.startup>0?red:jade);
    fill(left+3,35,157,1,amber);
    char clockText[16];int elapsed=int(w.clock);
    std::snprintf(clockText,sizeof(clockText),"%02d:%02d",elapsed/60,elapsed%60);
    line(left+10,14,87,w.startup>0?"LINKING":"LINK OK",w.startup>0?amber:jade);
    line(left+98,14,62,clockText,silver);
    for(int j=0;j<7;j++)fill(left+164+j*5,9,3,8,j<4?amber:red);
    fill(left,228,24,144,{.018f,.05f,.085f,.45f});
    for(int i=0;i<=35;i++){
        float py=300+(eyeY-2*i)*3.45f;
        if(py<230||py>370)continue;
        const bool tens=i%5==0;
        fill(left+1,py,tens?20:7,1.35f,tens?amber:silver);
        if(tens&&std::abs(py-300)>12)line(left+26,py-8,44,std::to_string(2*i),silver);
    }
    fill(left,291,52,18,glass);fill(left,291,2,18,jade);
    line(left+6,292,45,std::to_string(int(eyeY+.5f))+"m",jade);
}
if(w.startup>0){
    const float progress=1-w.startup/w.linkTime;
    const float opacity=std::clamp(w.startup*2.f,0.f,1.f);
    fill(left-9,0,right-left+18,600,{.065f,.012f,.025f,.68f*opacity});
    fill(left-9,600*progress,right-left+18,600*(1-progress),{.6f,.13f,.015f,.44f*opacity});
    plate(220,213,292,512,220,.703125f);
    line(236,302,264,progress<.32f?"LCL   /   PRESSURIZING":progress<.75f?"NEURAL LINK   /   SYNC":"ALL SYSTEMS GREEN",progress<.75f?amber:jade);
    line(515,302,60,std::to_string(int(progress*100))+"%",jade);
    for(int i=0;i<43;i++)fill(237+i*7.6f,331,5.5f,12,i<progress*43?(progress<.75f?amber:jade):Color{.24f,.16f,.13f,1});
}else if(w.clock<9.f&&!vehicleMusic.visible()){
    fill(248,562,304,22,{.02f,.04f,.055f,.82f});
    line(260,565,295,"SHIFT Run    C View    0 Audio    E Exit",jade);
}
paintFrame(labels);
