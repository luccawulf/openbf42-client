// SPDX-License-Identifier: GPL-3.0-or-later
#include "retail_front_menu.hpp"
#include "front_credits.hpp"
#include "menu_font.hpp"
#include "meme_records.hpp"
#include <algorithm>
#include <set>
namespace bf {
std::string RetailMenuPictureRequest::handle(const std::string& mod)const{
    if(kind==Kind::Variable)return value;
    // Data::stringCopy uses a 128-byte buffer in both onStream and onUpdate.
    const auto text=value.substr(0,std::min<size_t>(127,value.find(char(0))));
    if(kind==Kind::MovieFallback)return text;
    return ("../../mods/"+mod+"/"+text).substr(0,127)+".tga";
}
namespace {
using Rect=std::array<float,4>;
using Record=MemeRecords::Record;
struct Asset {
    Bytes bytes;
    MemeRecords mem;
    Record root;
    explicit Asset(Bytes b):bytes(std::move(b)),mem(bytes),root(mem.root()){}
};
struct Paint {Rect rect{0,0,800,600},color{1,1,1,1};};
using Library=std::map<std::string,std::unique_ptr<Asset>>;
struct Page {
    const Library& assets;
    const SpawnMenuView& view;
    std::map<std::string,std::string> paths;
    std::map<std::string,float> values;
    RetailFrontFrame out;
    unsigned int visits=0;
    std::map<std::string,std::string> timedActions;
    std::map<std::string,float>* loadWrites=nullptr;
    std::optional<size_t> indexedItem(const MemeRecords& m,const Record& owner)const{
        const auto list=m.record(owner.at+8);
        if(m.type(list)!="DataListData")return {};
        const auto index=number(m,m.afterNext(owner));
        if(!std::isfinite(index)||index<0||index>=float(list.size/8))return {};
        size_t p=list.at+8;
        for(unsigned i=0;p<list.at+list.size;++i){
            const auto item=m.record(p);
            demand(item.size<=list.at+list.size-p,"Indexed menu value escapes its list");
            if(!item.type&&!item.name)return {};
            if(i==unsigned(index))return p;
            p+=item.size;
        }
        return {};
    }
    float number(const MemeRecords& m,size_t p)const{
        const auto r=m.record(p);const auto key=m.binding(r),type=m.type(r);
        auto i=values.find(key);if(!key.empty()&&i!=values.end())return i->second;
        Reader input{m.b,p+8,p+r.size};
        if(type=="IndexDataData"){auto item=indexedItem(m,r);return item?number(m,*item):0;}
        if(type=="FloatData")return input.f32();
        if(type=="IntData")return float(int32_t(input.u32()));
        if(type=="BoolData")return input.u8()!=0;
        if(type=="PointerXData")return view.mouseX;
        if(type=="PointerYData")return view.mouseY;
        if(type.empty())return 0;
        if(type!="NotData"&&type!="AndData"&&type!="OrData"&&type!="EqualData"&&type!="NotEqualData"&&type!="LessData"&&type!="LessEqualData"&&type!="AddData"&&type!="SubData"&&type!="MultData"&&type!="MulData"&&type!="DivData")
            throw std::runtime_error("Unsupported front-end numeric expression "+type+" binding "+key+" at "+std::to_string(p));
        const auto a=number(m,p+8);
        if(type=="NotData")return a==0;
        const auto b=number(m,m.afterNext(r));
        if(type=="AndData")return a!=0&&b!=0;
        if(type=="OrData")return a!=0||b!=0;
        if(type=="EqualData")return a==b;
        if(type=="NotEqualData")return a!=b;
        if(type=="LessData")return a<b;
        if(type=="LessEqualData")return a<=b;
        if(type=="AddData")return a+b;
        if(type=="SubData")return a-b;
        if(type=="MultData"||type=="MulData")return a*b; // the class is MulData (RefractorForge, Meme_Format.md)
        if(type=="DivData")return b!=0?a/b:0;
        throw std::runtime_error("Unsupported front-end numeric value "+type+" at "+std::to_string(p));
    }
    std::string string(const MemeRecords& m,size_t p,bool& local)const{
        auto r=m.record(p);auto type=m.type(r),key=m.binding(r);
        const auto found=view.strings.find(key);
        if(!key.empty()&&found!=view.strings.end())return found->second;
        Reader input{m.b,p+8,p+r.size};
        if(type=="IndexDataData"){auto item=indexedItem(m,r);return item?string(m,*item,local):std::string{};}
        if(type=="BfLocaleStringData"){auto q=m.afterNext(r);local=true;return string(m,q+m.record(q).size,local);}
        if(type=="StringData"){ // one byte per letter, as in the credits' names; the rest of the menu uses UTF-8
            auto s=input.string();while(!s.empty()&&s.back()==0)s.pop_back();
            return std::any_of(s.begin(),s.end(),[](unsigned char c){return c>=0x80;})?menuByteStringUTF8(s):s;
        }
        if(type=="WstringData"){std::string result;const auto n=input.count(1u<<16);
            for(uint32_t j=0;j<n;++j){
                const auto code=input.u16();if(!code)continue;
                if(code<128)result.push_back(char(code));
                else if(code<2048){result.push_back(char(0xc0|(code>>6)));result.push_back(char(0x80|(code&63)));}
                else{result.push_back(char(0xe0|(code>>12)));result.push_back(char(0x80|((code>>6)&63)));result.push_back(char(0x80|(code&63)));}
            }return result;}
        if(type=="IntData"||type=="FloatData")return std::to_string(int(number(m,p)));
        return {};
    }
    struct Actions {std::vector<std::string> paths,functions,variables;};
    void actions(const MemeRecords& m,size_t p,Actions& result)const{
        const auto r=m.record(p);const auto type=m.type(r);
        if(type=="SetPathAction"){
            auto layer=m.record(p+8),dest=m.record(m.afterNext(r));
            result.paths.push_back(m.binding(layer)+"="+m.binding(dest));return;
        }
        if(type=="CallFunctionAction"){result.functions.push_back(m.binding(m.record(p+8)));return;}
        if(type=="SetVariableAction"||type=="ToggleVariableAction"){result.variables.push_back(m.binding(m.record(p+8)));return;}
        if(type=="ActionListAction"||type=="SplitAction")
            for(size_t q=p+8;q<p+r.size;q+=m.record(q).size)actions(m,q,result);
    }
    std::string action(const MemeRecords& m,size_t p)const{
        Actions a;actions(m,p,a);
        for(const auto* layer:{"MenuLayer","MainNavigationLayer","ButtonNavigationLayer","SecondNavigationLayer","CreateGameMenuPageLayer","ControlsLayer","ControlsPageLayer","SoundOptionsPageLayer"})
            for(auto& value:a.paths){const auto at=value.find('=');const auto dest=value.substr(at+1);
                if(value.substr(0,at)==layer&&dest!="MainMenu"&&dest!="ButtonNavigationMenu"&&dest!="SecondNavigationMenu")return dest;}
        for(const auto& f:a.functions)if(!f.empty()&&f.compare(0,6,"Sound/")&&f!="PostShowEvent")return f;
        for(auto& key:a.variables)if(!key.empty()&&key.compare(0,11,"Navigation/")&&key.compare(0,12,"FocusEffect/"))return key;
        for(auto& key:a.variables)if(key=="FocusEffect/GoFadeOut")return key;
        return {};
    }
    void selectedValue(const MemeRecords& m,size_t p,SpawnMenuButton& b)const{
        const auto r=m.record(p);const auto type=m.type(r);
        if(type=="SetVariableAction"||type=="ToggleVariableAction"){
            const auto key=m.binding(m.record(p+8));
            const float value=type=="SetVariableAction"?number(m,m.afterNext(r)):!number(m,p+8);
            b.numericWrites[key]=value;
            if(key=="Campaign/Team")b.selectedTeam=int(value);
        }
        if(type=="ActionListAction"||type=="SplitAction")
            for(size_t q=p+8;q<p+r.size;q+=m.record(q).size)selectedValue(m,q,b);
    }
    void applyNumericAction(const MemeRecords& m,size_t at){
        const auto a=m.record(at);
        const auto type=m.type(a);
        if(type=="ActionListAction"){
            for(size_t p=at+8;p<at+a.size;p+=m.record(p).size)applyNumericAction(m,p);
        }else if(type=="SetVariableAction"){
            const auto target=m.record(at+8);
            const auto binding=m.binding(target);
            if(binding.empty())return;
            float scalar=number(m,m.afterNext(a));
            const auto kind=m.type(target);
            if(kind=="BoolData")scalar=scalar==1;
            else if(kind=="IntData")scalar=std::round(scalar);
            else if(kind!="FloatData"&&(!kind.empty()||!values.count(binding)))return;
            values[binding]=scalar;
            (*loadWrites)[binding]=scalar;
        }
    }
    using AudioEvent=RetailFrontFrame::AudioEvent;
    void soundEvents(const MemeRecords& m,size_t action,const Rect& rect,AudioEvent::Kind kind){
        Actions a;actions(m,action,a);
        for(const auto& f:a.functions)if(f.compare(0,6,"Sound/")==0)out.audioEvents.push_back({kind,rect,f});
    }
    void draw(size_t p,const Paint& state,std::string picture){
        if(state.color[3]<=0)return;
        SpawnMenuDraw d;d.rectangle=state.rect;d.rgba=state.color;d.texture=std::move(picture);d.sourceOffset=p;
        out.draws.push_back(std::move(d));
    }
    static constexpr unsigned deepest=1024; // some mods chain hundreds of credit lines
    std::pair<size_t,size_t> creditDraws{};
    void visitAsset(std::string name,Paint state,unsigned depth){
        auto override=paths.find(name);if(override!=paths.end())name=override->second;
        auto it=assets.find(canonical(name));if(it==assets.end())return;
        const auto& asset=*it->second;const size_t first=out.draws.size();
        visitNode(asset.mem,asset.root,asset.root.at+2,state,depth+1);
        if(it->first=="creditsmenu")creditDraws={first,out.draws.size()};
    }
    void visit(const MemeRecords& m,size_t p,Paint state,unsigned depth){
        visitNode(m,m.record(p),p+8,state,depth);
    }
    void visitNode(const MemeRecords& m,const Record& r,size_t next,Paint state,unsigned depth){
        demand(depth<deepest&&++visits<60000,"Retail front page exceeded graph traversal limit");
        const auto p=r.at;const auto type=m.type(r);
        if(type.empty()){const auto name=m.binding(r);if(!name.empty())visitAsset(name,state,depth);return;}
        const size_t end=p+r.size;
        const auto first=m.record(next);
        demand(next<=end&&first.size<=end-next,"Menu next node escapes parent");
        const size_t q=next+first.size;
        auto after=[&](size_t z){return z+m.record(z).size;};
        if(type=="SplitNode")visit(m,q,state,depth+1);
        else if(type=="TransformNode"||type=="BfTransformNode"){
            Paint child=state;Reader v{m.b,q,end};auto& rect=child.rect;
            if(type=="TransformNode"){rect[0]+=v.f32();rect[1]+=v.f32();}
            else{rect[0]+=number(m,v.p);v.p=after(v.p);rect[1]+=number(m,v.p);v.p=after(v.p);}
            rect[2]=v.f32();rect[3]=v.f32();visit(m,v.p,child,depth+1);
        }else if(type=="BfTransformNodeSize"){
            Paint child=state;Reader v{m.b,q,end};child.rect[0]+=v.f32();child.rect[1]+=v.f32();
            child.rect[2]=number(m,v.p);v.p=after(v.p);child.rect[3]=number(m,v.p);v.p=after(v.p);
            visit(m,v.p,child,depth+1);
        }else if(type=="TranslateNode"){state.rect[0]+=number(m,q);state.rect[1]+=number(m,after(q));}
        else if(type=="CullNode"){if(!number(m,q))return;}
        else if(type=="EffectNode"){
            const auto e=m.record(q);const auto et=m.type(e);Reader v{m.b,q+8,q+e.size};
            // EffectNode pushes onto EffectPipe (0x5189c0..5189f8). A
            // picture applies its innermost effect first, then the previous
            // pipe. Applying these during descent lets an inner ColorEffect
            // erase an outer fade, leaving LoadMenu's black curtain opaque.
            if(et=="ColorEffect"||et=="VariableColorEffect"||et=="BfMultiplyColorEffect2"){
                Rect color={1,1,1,1};
                if(et=="ColorEffect")for(auto& val:color)val=v.f32();
                else if(et=="VariableColorEffect")for(auto& val:color){val=number(m,v.p);v.p=after(v.p);}
                else color[3]=number(m,v.p);
                const auto first=out.draws.size();visit(m,next,state,depth+1);
                for(size_t i=first;i<out.draws.size();++i)
                    if(et=="BfMultiplyColorEffect2")out.draws[i].rgba[3]*=color[3];
                    else out.draws[i].rgba=color;
                return;
            }
        }else if(type=="PictureNode"){size_t z=q;draw(p,state,m.shortString(z));}
        else if(type=="VariablePictureNode"||type=="BfVariablePictureNode"){
            // VariablePictureNode::onUpdate joins all three bound values.
            // The BF subclass has one filename and a separate change flag.
            bool local=false;
            std::string name;
            appendMenuPicturePart(name,string(m,q,local));
            if(type=="VariablePictureNode"){
                const auto second=after(q);
                const auto third=after(second);
                appendMenuPicturePart(name,string(m,second,local));
                appendMenuPicturePart(name,string(m,third,local));
                if(m.binding(m.record(q))=="Load/LoadPicture"||m.binding(m.record(second))=="Load/LoadPicture"||
                   m.binding(m.record(third))=="Load/LoadPicture")out.loadPictures.selected.push_back(name);
            }
            bool lookup=type=="VariablePictureNode";
            if(!lookup){
                const auto flag=m.record(after(q));
                lookup=(flag.type||flag.name)&&number(m,flag.at)>0;
                if(lookup){
                    const auto binding=m.binding(flag),kind=m.type(flag);
                    if(!binding.empty()&&(kind=="FloatData"||kind=="IntData"||kind=="BoolData"||
                        (kind.empty()&&values.count(binding))))values[binding]=0;
                }
            }
            if(lookup&&!name.empty())out.pictureRequests.push_back({name,RetailMenuPictureRequest::Kind::Variable});
            if(!name.empty())draw(p,state,std::move(name));
        }
        else if(type=="BfVariablePictureFillNode"){
            size_t z=q;auto empty=m.shortString(z),full=m.shortString(z);
            float amount=number(m,z);z=after(z);float maximum=number(m,z);z=after(z);
            Reader reader{m.b,z,end};const float size=float(int32_t(reader.u32()));const bool horizontal=reader.u8()!=0,reverse=reader.u8()!=0;
            if(maximum>0&&size>0&&state.rect[2]>0&&state.rect[3]>0&&state.color[3]>0){
                draw(p,state,std::move(empty));const float extent=amount*(size/maximum);const auto& r=state.rect;
                auto& back=out.draws.back();auto d=back;d.texture=std::move(full);
                if(horizontal){d.rectangle[2]=std::clamp(extent,0.f,r[2]);d.uv[2]=d.rectangle[2]/r[2];}
                else{float y=reverse?(r[1]+size)-extent:(r[1]+r[3])-size;float top=std::max(r[1],y),bottom=std::min(r[1]+r[3],y+extent);
                    d.rectangle[1]=top;d.rectangle[3]=std::max(0.f,bottom-top);d.uv[1]=(top-r[1])/r[3];d.uv[3]=(bottom-r[1])/r[3];}
                if(d.rectangle[2]>0&&d.rectangle[3]>0)out.draws.push_back(std::move(d));
            }
        }else if(type=="BfBinkNode"){
            bool local=false;const auto movie=string(m,q,local);auto z=after(q);const auto fallback=string(m,z,local);
            Reader fields{m.b,after(z),end};(void)fields.f32();
            const auto play=m.record(fields.p);
            const bool active=number(m,fields.p)!=0;
            const auto selected=m.record(active?q:z);
            if((play.type||play.name)&&(selected.type||selected.name)){
                const auto& value=active?movie:fallback;
                if(active||!value.empty())out.pictureRequests.push_back({value,active?
                    RetailMenuPictureRequest::Kind::Movie:RetailMenuPictureRequest::Kind::MovieFallback});
            }
            if(!fallback.empty()&&state.color[3]>0){
                if(!movie.empty()&&active)out.movies.emplace(out.draws.size(),movie);
                draw(p,state,fallback);
            }
        }else if(type=="TimeoutActionNode"&&loadWrites){
            Reader timeout{m.b,after(q),end};
            // TimeoutActionNode::onUpdate compares elapsed >= duration.
            // No application time assumption is needed for an immediate action.
            if(0.f>=timeout.f32())applyNumericAction(m,q);
        }else if(type=="BfAddSubNextEffectNode"){
            size_t z=q;for(unsigned i=0;i<7;++i)z=after(z);
            Actions a;actions(m,z,a);
            if(a.functions.size()==1){
                timedActions[m.binding(m.record(after(z)))]=a.functions.front();
                SpawnMenuButton completed;selectedValue(m,z,completed);
                const auto binding=m.binding(m.record(q));
                if(!binding.empty())completed.numericWrites[binding]=number(m,after(q));
                out.transitionWrites[a.functions.front()]=std::move(completed.numericWrites);
            }
        }
        else if(type=="TextNode"||type=="BfTextNode"){
            SpawnMenuDraw d;d.rectangle=state.rect;d.rgba=state.color;d.sourceOffset=p;d.kind=SpawnMenuDraw::Kind::Text;
            d.text=string(m,q,d.localized);const auto style=m.record(after(q));d.style=m.type(style);size_t pos=style.at+8;
            if(style.type)d.font=m.shortString(pos);
            if(d.style=="CenterAlignedStyle")d.alignment=SpawnMenuDraw::Alignment::Center;
            if(d.style=="RightAlignedStyle")d.alignment=SpawnMenuDraw::Alignment::Right;
            if(!d.text.empty()&&d.rgba[3]>0)out.draws.push_back(std::move(d));
        }else if(type=="BfButtonNode"||type=="BfNavigationButtonNode"){
            size_t z=q;const auto normal=m.shortString(z),over=m.shortString(z);
            const bool nav=type=="BfNavigationButtonNode";std::string selected;if(nav)selected=m.shortString(z);
            const auto actionRecord=z;const auto activate=action(m,z);z=after(z);
            Reader rd{m.b,z,end};unsigned index=0;std::string clicked;bool overlay=false;
            if(nav){overlay=rd.u8()!=0;index=rd.u32();rd.p=after(rd.p);const auto cell=m.record(rd.p);clicked=m.binding(cell);rd.p+=cell.size;rd.p=after(rd.p);}
            auto hit=state.rect;hit[2]=rd.f32();hit[3]=rd.f32();
            SpawnMenuButton button{activate,hit,-1,-1,{}};
            selectedValue(m,actionRecord,button);
            soundEvents(m,actionRecord,hit,AudioEvent::Kind::Press);
            const auto active=values.find(clicked);const bool on=nav&&active!=values.end()&&active->second==float(index);
            const bool hovered=button.contains(view.mouseX,view.mouseY);
            // BfNavigationButtonNode divides its base and rollover across two
            // paint nodes. Some level-3 buttons have no base/rollover pair.
            const bool paired=nav&&!clicked.empty();
            if(!paired||(overlay?(hovered&&!on):(!hovered||on))){
                auto pic=on?selected:hovered?over:normal;
                if(!pic.empty())draw(p,state,std::move(pic));
            }
            if(!activate.empty())out.buttons.push_back(std::move(button));
        }else if(type=="BfLocalePictureButtonNode"||type=="BfPictureButtonNode"){
            // Battlefield Vietnam's menu buttons (RefractorForge, Meme_Format.md): next node, picture and mouse-over
            // picture (empty in every file), action, start X, total movement, width, height, then Data: is selected,
            // current X and, for the locale button, the picture's name and folder. The picture is
            // menu/Texture/<folder><language>/<name>: the button's words drawn in the player's language.
            size_t z=q;(void)m.shortString(z);(void)m.shortString(z);
            const auto actionRecord=z;const auto activate=action(m,z);z=after(z);
            Reader rd{m.b,z,end};(void)rd.f32();(void)rd.f32();const float width=rd.f32(),height=rd.f32();z=rd.p;
            const bool selected=number(m,z)!=0;z=after(z);
            const float currentX=number(m,z);z=after(z);
            std::string picture;
            if(type=="BfLocalePictureButtonNode"){
                bool local=false;const auto name=string(m,z,local);z=after(z);auto folder=string(m,z,local);
                if(!folder.empty()&&folder.back()!='/')folder+='/';
                if(!name.empty())picture=folder+"English/"+name;
            }
            Paint at=state;at.rect[0]+=currentX;at.rect[2]=width;at.rect[3]=height;
            SpawnMenuButton button{activate,at.rect,-1,-1,{}};
            selectedValue(m,actionRecord,button);
            soundEvents(m,actionRecord,at.rect,AudioEvent::Kind::Press);
            // Lit when chosen or under the pointer, a little dimmer otherwise.
            if(!selected&&!button.contains(view.mouseX,view.mouseY))for(size_t i=0;i<3;++i)at.color[i]*=.78f;
            if(!picture.empty())draw(p,at,std::move(picture));
            if(!activate.empty())out.buttons.push_back(std::move(button));
        }else if(type=="BfTriangleButtonsNode"){
            // Battlefield Vietnam's team chooser (RefractorForge, Meme_Format.md): next node, the picture for a chosen top
            // half and for a chosen bottom half, action, width, height, and the team Data (Campaign/Team). One square cut
            // along its diagonal: the top half is the US flag (team 2 in every level), the bottom half the NVA's (team 1).
            // Here each half is a button.
            size_t z=q;const auto top=m.shortString(z),bottom=m.shortString(z);
            const auto actionRecord=z;z=after(z);
            Reader rd{m.b,z,end};const float width=rd.f32(),height=rd.f32();z=rd.p;
            const auto binding=m.binding(m.record(z));const int team=int(std::lround(number(m,z)));
            Paint at=state;at.rect[2]=width;at.rect[3]=height;
            const auto& chosen=team==2?top:bottom;if(!chosen.empty())draw(p,at,chosen);
            if(!binding.empty())for(int side=1;side<=2;++side){
                Rect half=at.rect;half[3]=height*.5f;if(side==2)half[1]+=height*.5f;
                const int picks=side==1?2:1;
                SpawnMenuButton b{binding,half,-1,picks,{}};selectedValue(m,actionRecord,b);b.numericWrites[binding]=float(picks);
                soundEvents(m,actionRecord,half,AudioEvent::Kind::Press);out.buttons.push_back(std::move(b));
            }
        }else if(type=="BfNewListBoxNode"){
            auto data=m.record(q);size_t z=q+data.size;const auto font=m.shortString(z);auto activate=action(m,z);z=after(z);auto change=action(m,z);z=after(z);
            for(int i=0;i<3;++i)(void)m.shortString(z);Reader rd{m.b,z,end};
            const auto binding=m.binding(data);float height=rd.f32();demand(height>0,"Invalid retail list row height");
            const float firstRowY=state.rect[1]+height;
            const size_t visibleRows=size_t(std::max(0.f,std::floor(state.rect[3]/height)-2.f));
            out.widgets.push_back({RetailFrontWidget::Kind::List,binding,change,font,state.rect,height,activate,firstRowY,visibleRows});
            const bool selectable=rd.u8()!=0;(void)rd.u8();Rect bg{},border{},select{};
            for(auto& c:bg)c=rd.f32();const float scrollbar=rd.f32();
            for(auto& c:border)c=rd.f32();for(auto& c:select)c=rd.f32();
            (void)rd.u8();const float scrollOffset=rd.f32();
            const auto it=view.lists.find(binding);
            if(it!=view.lists.end()){
                const auto& list=it->second;const auto& r=state.rect;
                const size_t count=std::min({list.rows.size(),list.visibleRows,visibleRows});
                // BfNewListBoxNode::onPaint 0x5f8684..0x5f8a24. The 25/52
                // insets are constructor/paint constants, not the row baseline.
                auto& widget=out.widgets.back();
                widget.totalRows=list.totalRows==SIZE_MAX?list.rows.size():list.totalRows;
                widget.firstRow=list.firstRow;widget.paintedRows=count;
                widget.scrollStep=widget.totalRows?(25+r[1]+r[3])/float(widget.totalRows):0;
                if(count){
                    const bool overflow=count<widget.totalRows;
                    const float thumbHeight=overflow?std::max(4.f,(r[3]-25-2*height)*float(count)/float(widget.totalRows)):
                        r[3]-25-(1.5f*height+5);
                    const float top=r[1]+25+(overflow?float(widget.firstRow)/float(widget.totalRows-count)*(r[3]-thumbHeight-52):0);
                    widget.scrollThumb={r[0]+r[2]-scrollbar-scrollOffset,top,scrollbar,thumbHeight};
                    widget.scrollHit={widget.scrollThumb[0]-4,r[1]+2*height-2,scrollbar+8,r[3]-4*height+4};
                    auto thumb=state;thumb.rect=widget.scrollThumb;draw(p,thumb,{});
                }
                for(size_t row=0;row<count;++row){
                    const float y=firstRowY+float(row)*height;
                    if(row==list.selectedRow&&selectable){Paint fill=state;
                        fill.rect={r[0]+2,y+2,r[2]-(scrollbar+2*scrollOffset+2+4),height};
                        for(size_t i=0;i<4;++i)fill.color[i]*=select[i];draw(p,fill,{});}
                    for(size_t col=0;col<std::min(list.rows[row].size(),list.columns.size());++col){
                        const auto& cell=list.rows[row][col];SpawnMenuDraw d;d.font=font;d.rgba=state.color;d.sourceOffset=p;
                        for(size_t i=0;i<4;++i)d.rgba[i]*=cell.rgba[i];d.clip=r;
                        if(!cell.picture.empty()){d.texture=cell.picture;
                            d.rectangle={r[0]+10+cell.pictureRect[0],y+height-cell.pictureRect[1],cell.pictureRect[2],cell.pictureRect[3]};}
                        else if(!cell.text.empty()){d.kind=SpawnMenuDraw::Kind::Text;d.style="BfListBox";d.text=cell.text;
                            const float endX=col+1<list.columns.size()?list.columns[col+1]:r[2];
                            d.rectangle={r[0]+10+list.columns[col],y+height,std::max(0.f,endX-list.columns[col]-10),height};}
                        else continue;
                        out.draws.push_back(std::move(d));
                    }
                }
            }
        }else if(type=="BfEditNode"||type=="BfEditNodeInt"||type=="BfEditNodeNew"){
            size_t z=q;const auto font=m.shortString(z);const auto data=m.record(z);
            out.widgets.push_back({RetailFrontWidget::Kind::Edit,m.binding(data),{},font,state.rect,0,{}});
            out.widgets.back().sourceOffset=p;
            if(type=="BfEditNode"){
                Reader edit{m.b,data.at+data.size,end};out.widgets.back().maximumCharacters=int32_t(edit.u32());
            }else if(type=="BfEditNodeInt"){
                Reader edit{m.b,after(data.at+data.size),end};auto& w=out.widgets.back();
                w.numeric=true;w.minimum=float(int32_t(edit.u32()));w.maximum=float(int32_t(edit.u32()));
            }
            SpawnMenuDraw d;d.font=font;d.kind=SpawnMenuDraw::Kind::Text;d.style="Style";d.rectangle=state.rect;
            d.rgba=state.color;d.clip=state.rect;d.sourceOffset=p;d.text=string(m,z,d.localized);
            if(out.widgets.back().numeric){auto value=values.find(out.widgets.back().binding);
                if(value!=values.end()&&!view.strings.count(out.widgets.back().binding))d.text=std::to_string(int(value->second));}
            if(state.color[3]>0)out.draws.push_back(std::move(d));
        }else if(type=="BfSliderNode"||type=="BfFixedSliderNode"){
            const auto track=m.record(q),data=m.record(q+track.size);
            Reader rd{m.b,data.at+data.size,end};const float lo=rd.f32(),hi=rd.f32(),size=rd.f32();
            const float interval=type=="BfFixedSliderNode"?rd.f32():0;
            if(hi!=lo){
                const float width=size*(state.rect[2]/std::abs(hi-lo));
                const float x=(number(m,data.at)-lo)*((state.rect[2]-width)/(hi-lo));
                auto cursor=state;cursor.rect[0]+=x;cursor.rect[2]=width;
                visit(m,q,cursor,depth+1);
                RetailFrontWidget w{RetailFrontWidget::Kind::Slider,m.binding(data),{},{},state.rect,0,{}};
                w.minimum=lo;w.maximum=hi;w.interval=interval;w.thumbWidth=width;w.integerValue=m.type(data)=="IntData";out.widgets.push_back(std::move(w));
            }
        }else if(type=="CullEventActionNode"||type=="CullVariableAndEventActionNode"){
            size_t e=after(q);const bool variable=type=="CullVariableAndEventActionNode";
            if(variable){if(number(m,e)==0){visit(m,next,state,depth+1);return;}e=after(e);}
            const auto event=m.record(e);Reader rd{m.b,e+8,e+event.size};
            const auto eventType=m.type(event);
            if(eventType=="TypeEvent"&&rd.u8()==0){
                auto code=rd.u32();
                if(code==9||code==1)soundEvents(m,q,state.rect,code==9?AudioEvent::Kind::Hover:AudioEvent::Kind::Press);
                // Navigation children can carry their press action here while
                // the enclosing button's action list is empty (e.g. favorites).
                // The authored CullNode branches supply eligibility and bounds.
                if(code==1){const auto activate=action(m,q);if(!activate.empty()){SpawnMenuButton b{activate,state.rect,-1,-1,{}};selectedValue(m,q,b);out.buttons.push_back(std::move(b));}}
            }
            if(eventType=="ButtonEvent"&&rd.u8()==0&&rd.u32()==1&&rd.u32()==1){
                soundEvents(m,q,state.rect,AudioEvent::Kind::Press);
                const auto activate=action(m,q);if(!activate.empty()){SpawnMenuButton b{activate,state.rect,-1,-1,{}};selectedValue(m,q,b);out.buttons.push_back(std::move(b));}
            }
        }
        visit(m,next,state,depth+1);
    }
};
}
struct RetailFrontMenu::Impl { Library assets;};
RetailFrontMenu RetailFrontMenu::load(Vfs& v){
    RetailFrontMenu result;auto impl=std::make_shared<Impl>();
    for(const auto& file:v.names())if(file.compare(0,5,"menu/")==0&&file.find('/',5)==std::string::npos&&file.find('.',5)==std::string::npos){
        auto b=v.read(file);
        if(MemeRecords::hasClassDictionary(b))
            impl->assets.emplace(file.substr(5),std::make_unique<Asset>(std::move(b)));
    }
    result.impl_=std::move(impl);return result;
}
std::map<std::string,float> RetailFrontMenu::immediateLoadActions(const SpawnMenuView& view)const{
    demand(bool(impl_),"Unloaded front-end graph");
    std::map<std::string,float> writes;
    Page state{impl_->assets,view,{},view.numbers,{},0,{},&writes};
    state.visitAsset("LoadMenu",Paint{},0);
    return writes;
}
RetailFrontFrame RetailFrontMenu::frame(RetailFrontPage page,const SpawnMenuView& v,
    const std::function<bool(const std::string&)>& actionEnabled)const{
    demand(bool(impl_),"Unloaded front-end graph");
    Page state{impl_->assets,v,{},{},{},0,{}};
    const bool single=page==RetailFrontPage::SinglePlayer||page==RetailFrontPage::InstantBattle;
    const bool options=page==RetailFrontPage::Options||page==RetailFrontPage::GeneralOptions||page==RetailFrontPage::Controls||
        page==RetailFrontPage::Sound||page==RetailFrontPage::Video;
    const bool multi=page==RetailFrontPage::Multiplayer||page==RetailFrontPage::Internet||page==RetailFrontPage::Local||page==RetailFrontPage::CreateGame;
    const bool custom=page==RetailFrontPage::CustomGame;
    const bool intro=page==RetailFrontPage::Intro,credits=page==RetailFrontPage::Credits;
    const bool third=page==RetailFrontPage::Controls||page==RetailFrontPage::InstantBattle||page==RetailFrontPage::GeneralOptions||page==RetailFrontPage::Internet||page==RetailFrontPage::Local||page==RetailFrontPage::CreateGame||
        page==RetailFrontPage::Sound||page==RetailFrontPage::Video||custom;
    state.values={{"IsMainMenu",1},{"FocusEffect/Init/ShowBackground",1},{"Profile/ShowMainProfile",page==RetailFrontPage::Profile},
        {"FocusEffect/Init/AlphaRight",1},{"FocusEffect/Init/XPosRight",0},{"Profile/ShowProfile",0},{"Join/Internet/ShowLegend",0},{"FocusEffect/BGAlpha",0},{"Navigation/Level1/MouseClickedIndex",single?2.f:multi?1.f:options?3.f:custom?6.f:intro?5.f:0.f},
        {"Navigation/Level2/MouseClickedIndex2",page==RetailFrontPage::InstantBattle?3.f:page==RetailFrontPage::GeneralOptions?6.f:page==RetailFrontPage::Controls?1.f:page==RetailFrontPage::Internet?1.f:page==RetailFrontPage::Local?2.f:page==RetailFrontPage::CreateGame?3.f:0.f},
        {"Navigation/NavigationY",third?33.f:single||options||multi||intro?58.f:85.f},{"Navigation/Level2/Fade/CurrentAlpha2",1},
        {"Navigation/Level2/Fade/CurrentAlpha3",1},{"Navigation/Level3/Fade/AlphaFade12",1},
        {"Navigation/Level3/Fade/AlphaFade19",1},{"Navigation/Level3/Fade/AlphaFade20",1},
        {"FocusEffect/AlphaLeft",1},{"FocusEffect/AlphaRight",1},{"FocusEffect/AlphaCenter",1},
        {"FocusEffect/XPosLeft",0},{"FocusEffect/XPosRight",0},
        {"Join/ShowServerInfo",0},{"Join/ServerListHeight",245},{"Join/ServerInfoPosY",0},{"Join/ScrollbarHeight",245}};
    // Settled navigation fades are authored per tab, including the local and
    // create-game branches. They share the same timer's completed value.
    for(unsigned i=1;i<=23;++i)state.values["Navigation/Level3/Fade/AlphaFade"+std::to_string(i)]=1;
    // InternetMenu carries its collapsed list/info geometry in the authored
    // graph (base270/58/245). Do not impose the older Local adapter's245/0/245:
    // that places the info separator through the server rows. Leaving these
    // unbound also preserves mod-specific authored dimensions.
    if(page==RetailFrontPage::Internet)
        for(const auto* key:{"Join/ServerListHeight","Join/ServerInfoPosY","Join/ScrollbarHeight"})state.values.erase(key);
    for(auto& [k,val]:v.numbers)state.values[k]=val;
    if(auto i=v.numbers.find("OpenBF42/CreatePage");i!=v.numbers.end()&&i->second==2)
        state.paths["CreateGameMenuPageLayer"]="CreateGameMenuPage2";
    if(page==RetailFrontPage::SinglePlayer||page==RetailFrontPage::InstantBattle){
        state.paths["MainNavigationLayer"]="MainNavigationSingleplayer";
        state.paths["SecondNavigationLayer"]="SingleplayerNavigation";
    }
    if(page==RetailFrontPage::InstantBattle){state.paths["ButtonNavigationLayer"]="SkirmishNavigation";state.paths["MenuLayer"]="SkirmishMenu";}
    if(intro){
        state.paths["MainNavigationLayer"]="MainNavigationIntro";state.paths["SecondNavigationLayer"]="IntroNavigation";
        state.values["Navigation/Level2/Fade/CurrentAlpha4"]=1;
    }
    if(options){
        state.paths["MainNavigationLayer"]="MainNavigationOptions";state.paths["SecondNavigationLayer"]="OptionsNavigation";
    }
    if(page==RetailFrontPage::GeneralOptions){state.paths["ButtonNavigationLayer"]="GeneralOptionsNavigation";state.paths["MenuLayer"]="GeneralOptionsMenu";}
    if(page==RetailFrontPage::Sound){
        state.paths["ButtonNavigationLayer"]="SoundNavigation";state.paths["MenuLayer"]="SoundMenu";
        if(auto tab=v.strings.find("OpenBF42/SoundPageLayer");tab!=v.strings.end())state.paths["SoundOptionsPageLayer"]=tab->second;
    }
    if(page==RetailFrontPage::Video){state.paths["ButtonNavigationLayer"]="VideoNavigation";state.paths["MenuLayer"]="VideoMenu";}
    if(credits){state.paths["MainNavigationLayer"]="MainNavigationCredits";state.paths["MenuLayer"]="CreditsMenu";}
    if(page==RetailFrontPage::Controls){
        state.paths["ButtonNavigationLayer"]="ControlsNavigation";state.paths["MenuLayer"]="ControlsMenu";
        if(auto tab=v.strings.find("OpenBF42/ControlsLayer");tab!=v.strings.end())state.paths["ControlsLayer"]=tab->second;
        if(auto tab=v.strings.find("OpenBF42/ControlsPageLayer");tab!=v.strings.end())state.paths["ControlsPageLayer"]=tab->second;
    }
    if(multi){state.paths["MainNavigationLayer"]="MainNavigationMultiplayer";state.paths["SecondNavigationLayer"]="MultiplayerNavigation";}
    if(page==RetailFrontPage::Internet){state.paths["ButtonNavigationLayer"]="InternetNavigation";state.paths["MenuLayer"]="InternetMenu";}
    if(page==RetailFrontPage::Local){state.paths["ButtonNavigationLayer"]="LocalNavigation";state.paths["MenuLayer"]="LocalMenu";}
    if(page==RetailFrontPage::CreateGame){state.paths["ButtonNavigationLayer"]="CreateGameNavigation";state.paths["MenuLayer"]="CreateGameMenu";}
    if(custom){state.paths["MainNavigationLayer"]="MainNavigationCustomGame";state.paths["ButtonNavigationLayer"]="CustomGameNavigation";state.paths["MenuLayer"]="CustomGameMenu";}
    state.visitAsset(page==RetailFrontPage::Loading?"LoadMenu":"BattlefieldMenu",Paint{},0);
    if(credits&&state.creditDraws.second>state.creditDraws.first){
        const auto distance=v.numbers.find("OpenBF42/CreditsScroll");
        scrollCredits(state.out.draws,state.creditDraws.first,state.creditDraws.second,distance==v.numbers.end()?0:distance->second);
    }
    for(auto& b:state.out.buttons){
        const auto i=state.timedActions.find(b.action);
        if(i!=state.timedActions.end())b.action=i->second;
    }
    // An embedding client can expose its current capabilities without changing
    // the installed menu graph. Use the authored art and its existing opacity.
    if(actionEnabled){
        for(auto& d:state.out.draws)
            for(const auto& b:state.out.buttons)
                if(!actionEnabled(b.action)&&b.contains(d.rectangle[0],d.rectangle[1])){
                    d.rgba[3]*=.6f;break;
                }
        for(auto& w:state.out.widgets){
            w.enabled=actionEnabled(w.kind==RetailFrontWidget::Kind::List?w.action:w.binding);
            if(!w.enabled)for(auto& d:state.out.draws)
                if(d.rectangle[0]>=w.rectangle[0]&&d.rectangle[1]>=w.rectangle[1]&&
                    d.rectangle[0]<w.rectangle[0]+w.rectangle[2]&&d.rectangle[1]<w.rectangle[1]+w.rectangle[3])d.rgba[3]*=.6f;
        }
        auto& buttons=state.out.buttons;
        auto& sounds=state.out.audioEvents;
        sounds.erase(std::remove_if(sounds.begin(),sounds.end(),[&](const auto& event){
            const auto& r=event.rectangle;
            return std::any_of(buttons.begin(),buttons.end(),[&](const auto& b){
                return !actionEnabled(b.action)&&b.contains(r[0]+.5f*r[2],r[1]+.5f*r[3]);
            });
        }),sounds.end());
        buttons.erase(std::remove_if(buttons.begin(),buttons.end(),[&](const auto& b){return !actionEnabled(b.action);}),buttons.end());
    }
    if(page==RetailFrontPage::Loading){
        for(const auto& draw:state.out.draws){
            if(draw.kind!=SpawnMenuDraw::Kind::Texture||draw.texture.empty())continue;
            const auto& r=draw.rectangle;
            if(r[2]<=0||r[3]<=0)continue;
            if(draw.clip){
                const auto& c=*draw.clip;
                if(c[2]<=0||c[3]<=0||r[0]+r[2]<=c[0]||r[0]>=c[0]+c[2]||r[1]+r[3]<=c[1]||r[1]>=c[1]+c[3])continue;
            }
            state.out.loadPictures.painted.push_back(draw.texture);
        }
    }
    return std::move(state.out);
}
}
