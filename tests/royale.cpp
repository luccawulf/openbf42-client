// SPDX-License-Identifier: GPL-3.0-or-later
// Battle Royale's rules on their own: circles, time, who is out and who wins.
#include "../src/royale.cpp"
#include <iostream>
static int failed=0;
static void check(bool ok,const char* what){if(!ok){std::cerr<<"FAIL: "<<what<<"\n";++failed;}}
static bf::RoyaleGround square(float size){
    bf::RoyaleGround g;g.world=size;for(float x=8;x<size;x+=16)for(float z=8;z<size;z+=16)g.land.push_back(simd::float2{x,z});return g;
}
using bf::RoyalePhase;
int main(){
    {
        bf::RoyaleMatch m(square(2048),7,32),same(square(2048),7,32),other(square(2048),8,32);
        std::vector<bf::RoyalePlayer> all(32);for(int i=0;i<32;++i)all[size_t(i)]={i+3,true,{1024,1024}};
        bf::RoyaleCircle before=m.view().circle;float time=0;int stage=0;bool differs=false;
        for(const auto& p:square(2048).land)if(!before.holds(p)){check(false,"the first circle holds all the land");break;}
        check(m.hurtAt({5000,5000})==0,"nobody is hurt while dropping");
        while(m.view().phase!=RoyalePhase::Closed&&time<3000){
            m.step(1/30.f,all);same.step(1/30.f,all);other.step(1/30.f,all);time+=1/30.f;const auto& v=m.view();
            check(v.circle.radius<=before.radius+.01f,"the circle never grows");
            check(v.circle.centre.x==same.view().circle.centre.x&&v.circle.radius==same.view().circle.radius,"one seed, one match");
            differs|=v.circle.centre.x!=other.view().circle.centre.x;
            check(v.remaining<=v.lasts+.01f&&(v.phase!=RoyalePhase::Shrink||v.lasts==v.shrink)&&(v.phase!=RoyalePhase::Wait||v.shrink>0),"how long this phase and the next closing take");
            if(v.stage!=stage){stage=v.stage;check(v.announced&&v.next.radius<=v.circle.radius,"the next circle is announced while waiting");
                check(simd::distance(v.next.centre,v.circle.centre)+v.next.radius<=v.circle.radius+.5f,"the next circle lies inside this one");}
            before=v.circle;if(failed>5)break;
        }
        check(differs,"another seed gives another match");
        check(stage==7&&time>500&&time<900,"seven stages in eight to fifteen minutes");
        check(m.view().circle.radius<1&&m.hurtAt({m.view().circle.centre.x+5,m.view().circle.centre.y})>.1f,"the last circle closes on everybody");
        check(m.view().alive==32&&m.storm()==1,"nobody out, and the storm is at its worst");
    }
    {
        bf::RoyaleMatch small(square(1024),3,8);std::vector<bf::RoyalePlayer> all(8,{3,true,{500,500}});
        for(int i=0;i<8;++i)all[size_t(i)].side=3+i;
        float time=0;while(small.view().phase!=RoyalePhase::Closed&&time<3000){small.step(1/30.f,all);time+=1/30.f;}
        check(time>240&&time<560,"smaller ground is a shorter match");
    }
    { // who is out, in which place
        bf::RoyaleMatch m(square(512),1,4);std::vector<bf::RoyalePlayer> p(4,{0,false,{250,250}});for(int i=0;i<4;++i)p[size_t(i)].side=3+i;
        m.step(1/30.f,p);check(m.view().alive==4&&m.view().phase==RoyalePhase::Drop,"nobody is out before he has dropped");
        p[0].alive=p[1].alive=true;m.step(1/30.f,p);p[0].alive=false;m.step(1/30.f,p);
        check(m.place(0)==4&&m.view().phase!=RoyalePhase::Over,"one down while others are still dropping");
        p[2].alive=p[3].alive=true;m.step(1/30.f,p);p[1].alive=p[2].alive=false;m.step(1/30.f,p);
        check(m.place(1)==2&&m.place(2)==2&&m.place(3)==1,"falling together shares the better place");
        check(m.view().phase==RoyalePhase::Over&&m.view().winner==6,"the last side standing wins");
        const auto radius=m.view().circle.radius;m.step(60,p);check(m.view().circle.radius==radius,"nothing happens after the end");
    }
    { // everybody at once, and a squad
        bf::RoyaleMatch m(square(512),1,3);std::vector<bf::RoyalePlayer> p(3,{3,true,{250,250}});p[2].side=4;
        m.step(1/30.f,p);check(m.view().phase==RoyalePhase::Drop,"two sides stand");
        p[2].alive=false;m.step(1/30.f,p);check(m.view().winner==3&&m.place(0)==1&&m.place(1)==1,"a squad wins together");
        bf::RoyaleMatch d(square(512),1,2);std::vector<bf::RoyalePlayer> q(2,{3,true,{250,250}});q[1].side=4;d.step(1/30.f,q);
        q[0].alive=q[1].alive=false;d.step(1/30.f,q);check(d.view().winner==0&&d.place(0)==1,"the last two can fall together");
    }
    { // a long thin island
        bf::RoyaleGround g;g.world=2048;for(float x=100;x<1900;x+=16)for(float z=1000;z<1080;z+=16)g.land.push_back(simd::float2{x,z});
        for(uint32_t seed=0;seed<200;++seed){
            bf::RoyaleMatch m(g,seed,2);std::vector<bf::RoyalePlayer> p(2,{3,true,{1000,1040}});p[1].side=4;
            for(int i=0;i<30*900&&m.view().phase!=RoyalePhase::Closed;++i)m.step(1/30.f,p);
            const auto at=m.view().circle.centre;check(at.y>980&&at.y<1100,"a match ends on land");
            if(failed>5)break;
        }
        bf::RoyaleMatch m(g,5,64);auto d=m.drops(64);float nearest=1e9f;
        for(size_t i=0;i<d.size();++i)for(size_t j=0;j<i;++j)nearest=std::min(nearest,simd::distance(d[i],d[j]));
        check(d.size()==64&&nearest>5,"nobody lands on another");
        for(const auto p:m.drops(10,{simd::float2{300,1040},simd::float2{320,1040}}))check(p.x<330,"and where he is told to");
    }
    if(!failed)std::cout<<"royale tests passed\n";
    return failed?1:0;
}
