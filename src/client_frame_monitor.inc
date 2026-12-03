// SPDX-License-Identifier: GPL-3.0-or-later
const auto frame=frameMonitor->sample();
const float x=ui.unproject(bf::V2{0,0}).x+10,y=132,w=206,h=84;
auto rect=[&](float px,float py,float rw,float rh,std::array<float,4> color){
    paint({px,py,rw,rh},color,{0,0,1,1},whiteTexture);
};
rect(x,y,w,h,{.035f,.05f,.045f,.9f});
bf::SpawnMenuFrame labels;
auto textAt=[&](std::string value,float px,float py){
    bf::SpawnMenuDraw t;t.kind=bf::SpawnMenuDraw::Kind::Text;t.rectangle={px,py,w,16};
    t.style="Style";t.text=std::move(value);t.font=radioWheelFont;t.rgba={.9f,.96f,.9f,1};labels.draws.push_back(std::move(t));
};
char label[100];
if(frame.count)std::snprintf(label,sizeof(label),"%.0f FPS   P95 %.1f ms",frame.fps,frame.p95);
else std::snprintf(label,sizeof(label),"Measuring frames...");
textAt(label,x+6,y+1);
if(frame.gpu>0)std::snprintf(label,sizeof(label),"GPU %.1f ms   %s",frame.gpu,frame.displayed?"Displayed":"Submitted");
else std::snprintf(label,sizeof(label),"GPU --");
textAt(label,x+6,y+15);
constexpr float maxMs=50;
const float left=x+6,top=y+34,plotW=w-48,plotH=h-39,bottom=top+plotH;
auto plotY=[&](double ms){return bottom-plotH*float(std::min(ms,double(maxMs)))/maxMs;};
for(const auto ms:{1000./60,1000./30}){
    const float at=plotY(ms);rect(left,at,plotW,.65f,{.55f,.65f,.58f,.7f});
    textAt(ms<20?"16.7":"33.3",left+plotW+2,at-7);
}
// One strip encodes the rolling graph. Tall spikes stay visible at its top.
std::array<MenuVertex,2*bf::FrameMonitor::capacity> graph;
for(size_t i=0;i<frame.count;++i){
    const auto ms=frame.ms[i];
    const float px=left+(bf::FrameMonitor::capacity-frame.count+i)*plotW/(bf::FrameMonitor::capacity-1);
    const float4 color=ms>1000./30?float4{1,.43f,.23f,1}:float4{.42f,.93f,.56f,1};
    for(unsigned j=0;j<2;++j){
        const auto point=ui.project({px,plotY(ms)+j*1.3f});
        graph[2*i+j]={{2*point.x/width-1,1-2*point.y/height,0,1},color,{0,0,0,0}};
    }
}
if(frame.count>=2){
    const simd::uint2 mode={0,0};[enc setFragmentBytes:&mode length:sizeof(mode) atIndex:0];
    [enc setFragmentTexture:whiteTexture atIndex:0];
    // Inline Metal buffers have a 4 KiB limit. Overlap the last point.
    for(size_t first=0;first+1<frame.count;first+=39){
        const size_t n=2*std::min<size_t>(40,frame.count-first);
        [enc setVertexBytes:graph.data()+2*first length:n*sizeof(MenuVertex) atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:n];
    }
}
if(!radioWheelFont.empty())paintFrame(labels);
