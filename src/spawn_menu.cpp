// SPDX-License-Identifier: GPL-3.0-or-later
#include <iostream>
#include "spawn_menu.hpp"
#include "meme_records.hpp"
#include "binary.hpp"
#include "radio_controls.hpp"
#include "conquest.hpp"
#include "menu_font.hpp"
#include "level_textures.hpp"
#include <set>
#include <sstream>
namespace bf {
namespace {
struct Number {
    std::string binding,op;float fallback=0;
    std::shared_ptr<Number> a,b;
    float value(const std::map<std::string,float>& values) const {
        auto i=values.find(binding);if(!binding.empty()&&i!=values.end())return i->second;
        if(op.empty())return fallback;
        if(op=="MulData"){
            if(!a||!b)return 0;
            // MulData::value0x510ab0..adc evaluates operand2 then operand1,
            // and returns their single-precision fmuls product.
            const float second=b->value(values),first=a->value(values);return first*second;
        }
        const float x=a->value(values);if(op=="NotData")return x==0;
        const float y=b->value(values);
        if(op=="Multiply")return x*y;
        if(op=="DivData"){demand(y!=0,"Zero menu divisor");return x/y;}
        if(op=="AddData")return x+y;if(op=="SubData")return x-y;
        if(op=="EqualData")return x==y;if(op=="NotEqualData")return x!=y;
        if(op=="LessData")return x<y;if(op=="LessEqualData")return x<=y;
        if(op=="AndData")return x!=0&&y!=0;if(op=="OrData")return x!=0||y!=0;
        throw std::runtime_error("Unsupported spawn-menu numeric operation");
    }
};
struct TextValue {std::string binding,fallback;bool localized=false,numeric=false;Number number;};
struct MenuAction {Number target,value;std::string function;};
struct PaintRotation {Number angle,speed,x,y;size_t source=0;bool fixed=false;};
struct Item {
    std::vector<PaintRotation> rotations;
    SpawnMenuDraw draw;
    TextValue text;
    Number outlineType;
    std::array<Number,4> color;
    std::vector<Number> conditions;
    std::vector<std::array<Number,2>> offsets;
    std::string occupiedBinding;
    int occupiedIndex=-1;
    std::string hover,action,clicked;
    bool selectButton=false,selectHasValue=false;int selectIndex=0;Number selectValue;
    std::array<float,4> hit{};
    bool scoreboard=false,spawnPanel=true,eventOnly=false,fill=false,horizontal=false,fillOrder=false,variablePicture=false,bfText=false;
    int selectedKit=-1,selectedTeam=-1;
    TextValue fullPicture;
    Number amount,maximum,barSize;
    bool scroll=false,scrollFromBottom=false;
    int scrollOffset=0,scrollSize=0;
    Number scrollVariableSize,scrollMaintain;
    std::string listBinding;
    float rowHeight=0;
    size_t clipOffsetCount=0;
    std::vector<MenuAction> clickActions;
};
struct MenuUpdate {
    std::vector<Number> conditions;
    std::vector<MenuAction> actions;
    bool timeout=false,inclusiveTimeout=false;
    Number current,limit;
    bool fade=false;
    Number fadeValue,fadeEnd,fadeStartTime,fadePercentage,fadeEndTime,fadeDelay,fadeUp,fadeGo;
    std::string fadeState;
};
const std::array<const char*,5> occupiedPictures={"empty.tga","Icon_vehicledot_local.tga",
    "Icon_vehicledot_empty.tga","Icon_vehicledot_friend.tga","Icon_vehicledot_enemy.tga"};
struct Menu: MemeRecords {
    using MemeRecords::MemeRecords;
    mutable std::map<std::string,float> defaults;
    Number number(size_t p) const {
        auto r=record(p);const auto t=type(r);Number n;n.binding=binding(r);Reader v{b,p+8,p+r.size};
        if(t=="BoolData")n.fallback=v.u8()!=0;
        else if(t=="IntData")n.fallback=float(int32_t(v.u32()));
        else if(t=="FloatData")n.fallback=v.f32();
        else if(t=="MulData"){
            n.op=t;const auto first=record(p+8),second=record(p+8+first.size);
            if(!type(first).empty())n.a=std::make_shared<Number>(number(first.at));
            if(!type(second).empty())n.b=std::make_shared<Number>(number(second.at));
        }
        else if(t=="NotData"||t=="EqualData"||t=="NotEqualData"||t=="LessData"||t=="LessEqualData"||t=="AndData"||t=="OrData"||t=="AddData"||t=="SubData"||t=="DivData") {
            n.op=t;n.a=std::make_shared<Number>(number(p+8));
            if(t!="NotData")n.b=std::make_shared<Number>(number(p+8+record(p+8).size));
        } else throw std::runtime_error("Unsupported spawn-menu condition at "+std::to_string(p)+": "+t);
        if(!n.binding.empty()&&n.op.empty())defaults.emplace(n.binding,n.fallback);
        return n;
    }
    TextValue text(size_t p) const {
        auto r=record(p);auto t=type(r);TextValue out;out.binding=binding(r);
        if(t=="BfLocaleStringData") {
            size_t q=p+8;q+=record(q).size;q+=record(q).size;out=text(q);out.localized=true;
        } else if(t=="StringData") {
            Reader v{b,p+8,p+r.size};out.fallback=v.string();while(!out.fallback.empty()&&out.fallback.back()==0)out.fallback.pop_back();
        } else if(t=="WstringData") {
            Reader v{b,p+8,p+r.size};const auto count=v.count(4096);for(uint32_t i=0;i<count;++i){const auto c=v.u16();if(!c)continue;if(c<128)out.fallback+=char(c);else if(c<2048){out.fallback+=char(0xc0|(c>>6));out.fallback+=char(0x80|(c&63));}else{out.fallback+=char(0xe0|(c>>12));out.fallback+=char(0x80|((c>>6)&63));out.fallback+=char(0x80|(c&63));}}
        } else if(t=="IntData"||t=="FloatData") {out.numeric=true;out.number=number(p);}
        // A record without a class is a null slot or a by-name reference to a variable defined elsewhere (Meme 2.0,
        // RefractorForge's Meme_Format.md section 3): the binding, if any, carries it; the text starts empty.
        else if(t.empty()){}
        else throw std::runtime_error("Unsupported spawn-menu text: "+t);
        return out;
    }
    std::string action(size_t p) const {
        auto r=record(p);auto t=type(r);if(t=="Function")return binding(r);
        if(t.empty()||t=="SetVariableAction")return {};
        for(size_t q=p+8;q<p+r.size;) {auto child=record(q);auto a=action(q);if(!a.empty())return a;q+=child.size;}
        return {};
    }
    int selectedKitAction(size_t p) const {
        const auto n=record(p);const auto t=type(n);
        if(t=="SetVariableAction") {
            const auto target=record(p+8);const auto value=p+8+target.size;
            if(binding(target)=="Kit/SelectedKit")return int(number(value).fallback);
            return -1;
        }
        if(t=="ActionListAction"||t=="SplitAction")for(size_t q=p+8;q<p+n.size;) {
            const int result=selectedKitAction(q);if(result>=0)return result;q+=record(q).size;
        }
        return -1;
    }
    int selectedTeamAction(size_t p) const {
        const auto n=record(p);const auto t=type(n);
        if(t=="SetVariableAction") {
            const auto target=record(p+8);
            if(binding(target)=="ChangeTeam/NewTeam")return int(number(p+8+target.size).fallback);
        }
        if(t=="ActionListAction"||t=="SplitAction")for(size_t q=p+8;q<p+n.size;q+=record(q).size) {
            const int team=selectedTeamAction(q);if(team>=0)return team;
        }
        return -1;
    }
    std::vector<MenuAction> updateActions(size_t p,unsigned depth=0) const {
        demand(depth<64,"Menu action graph exceeds traversal depth");const auto n=record(p);const auto t=type(n);
        if(t.empty())return {};
        if(t=="SetVariableAction") {
            auto target=number(p+8),value=number(p+8+record(p+8).size);
            demand(!target.binding.empty(),"Menu action target has no named binding");
            return {{target,value,{}}};
        }
        if(t=="ToggleVariableAction") {
            auto target=number(p+8);demand(!target.binding.empty()&&record(p+8).size+8==n.size,"Unsupported menu toggle target");
            Number value;value.op="NotData";value.a=std::make_shared<Number>(target);
            return {{target,value,{}}};
        }
        if(t=="CallFunctionAction") {
            const auto fn=record(p+8);demand(type(fn)=="Function"&&!binding(fn).empty()&&8+fn.size==n.size,"Unsupported menu function action");
            return {{{},{},binding(fn)}};
        }
        demand(t=="ActionListAction","Unsupported menu update action");std::vector<MenuAction> out;
        for(size_t q=p+8;q<p+n.size;q+=record(q).size){auto child=updateActions(q,depth+1);out.insert(out.end(),child.begin(),child.end());}
        // ActionListAction0x508470 stops on a nonzero action result, but all
        // admitted actions return zero. CallFunctionAction0x508750 explicitly
        // discards the called function's result (li r3,0 at0x508780).
        return out;
    }
    void walkUpdates(size_t p,const std::vector<Number>& conditions,std::vector<MenuUpdate>& out,unsigned depth=0,bool oneNode=false) const {
        demand(depth<256,"Menu update graph exceeds traversal depth");auto n=record(p);auto t=type(n);if(t.empty())return;
        const size_t next=p+8,q=afterNext(n);
        if(t=="TransformNode"){walkUpdates(q+16,conditions,out,depth+1);walkUpdates(next,conditions,out,depth+1);return;}
        if(t=="SplitNode"){walkUpdates(q,conditions,out,depth+1);walkUpdates(next,conditions,out,depth+1);return;}
        if(t=="CullNode") {
            auto c=conditions;c.push_back(number(q));Reader r{b,q+record(q).size,p+n.size};
            // CullNode::iterateUpdate0x517424 applies fading before visiting
            // its child. This projection admits the authored zero-fade path.
            demand(r.f32()==0&&r.f32()==0,"Menu update requires unrecovered fade state");
            walkUpdates(next,c,out,depth+1);return;
        }
        if(t=="ActionNode"||t=="CullVariableActionNode"||t=="BfVariableTimeoutActionNode2"||t=="TimeoutActionNode") {
            MenuUpdate update;update.conditions=conditions;update.actions=updateActions(q);update.inclusiveTimeout=t=="TimeoutActionNode";
            update.timeout=t=="BfVariableTimeoutActionNode2"||update.inclusiveTimeout;
            size_t z=q+record(q).size;
            if(update.inclusiveTimeout) {
                update.current.binding="@TimeoutActionNode/"+std::to_string(p);update.current.fallback=0;
                Reader r{b,z,p+n.size};update.limit.fallback=r.f32();z=r.p;
                defaults.emplace(update.current.binding,0);
            }else if(update.timeout){update.current=number(z);z+=record(z).size;update.limit=number(z);z+=record(z).size;
                demand(!update.current.binding.empty(),"Menu timeout has no named current variable");}
            if(t=="CullVariableActionNode") {update.conditions.push_back(number(z));z+=record(z).size;}
            demand(z==p+n.size,"Unsupported menu update payload");out.push_back(std::move(update));
        }else if(t=="BfAddSubNextEffectNode") {
            MenuUpdate u;u.conditions=conditions;u.fade=true;u.fadeState="@MenuFade/"+std::to_string(p);
            size_t z=q;for(auto* value:{&u.fadeValue,&u.fadeEnd,&u.fadeStartTime,&u.fadePercentage,&u.fadeEndTime,&u.fadeDelay,&u.fadeUp}){*value=number(z);z+=record(z).size;}
            u.actions=updateActions(z);z+=record(z).size;u.fadeGo=number(z);z+=record(z).size;
            demand(z==p+n.size&&!u.fadeValue.binding.empty()&&!u.fadeGo.binding.empty(),"Unsupported menu fade binding");
            out.push_back(std::move(u));
        }else demand(t=="CullEventActionNode"||t.find("Action")==std::string::npos,("Unsupported menu update action node: "+t).c_str());
        if(!oneNode)walkUpdates(next,conditions,out,depth+1);
    }
    void walk(size_t p,std::array<float,4> rect,const std::vector<Number>& conditions,
              std::array<Number,4> color,std::vector<Item>& out,bool scoreboard=false,unsigned depth=0,
              const std::vector<std::array<Number,2>>& offsets={},bool oneNode=false,const std::vector<PaintRotation>& rotations={}) const {
        demand(depth<256,"Spawn-menu graph exceeds traversal depth");const auto n=record(p);const auto t=type(n);if(t.empty())return;
        const size_t next=p+8,q=afterNext(n);
        auto visit=[&](size_t at){if(!oneNode)walk(at,rect,conditions,color,out,scoreboard,depth+1,offsets,false,rotations);};
        if(t=="TransformNode") {
            Reader r{b,q,p+n.size};auto transformed=rect;transformed[0]+=r.f32();transformed[1]+=r.f32();transformed[2]=r.f32();transformed[3]=r.f32();
            walk(r.p,transformed,conditions,color,out,scoreboard,depth+1,offsets,false,rotations);visit(next);return;
        }
        if(t=="BfTransformNode") {
            // onStream0x606c20: numeric X/Y bindings, float width/height,
            // transformed child. The next sibling does not inherit this offset.
            size_t z=q;auto x=number(z);z+=record(z).size;auto y=number(z);z+=record(z).size;
            Reader r{b,z,p+n.size};auto transformed=rect;transformed[2]=r.f32();transformed[3]=r.f32();
            auto dynamic=offsets;dynamic.push_back({x,y});
            walk(r.p,transformed,conditions,color,out,scoreboard,depth+1,dynamic,false,rotations);visit(next);return;
        }
        if(t=="ClipNode"){
            // 0x517194 forwards the current rectangle as the next chain's clip.
            const auto first=out.size();visit(next);
            for(auto n=first;n<out.size();++n)if(!out[n].draw.clip){
                out[n].draw.clip=rect;out[n].clipOffsetCount=offsets.size();
            }
            return;
        }
        if(t=="TranslateNode") {
            auto dynamic=offsets;auto x=number(q);auto y=number(q+record(q).size);dynamic.push_back({x,y});
            demand(q+record(q).size+record(q+record(q).size).size==p+n.size,"Unsupported original translate payload");
            walk(next,rect,conditions,color,out,scoreboard,depth+1,dynamic,false,rotations);return;
        }
        if(t=="SplitNode") {visit(q);visit(next);return;}
        if(t=="CullNode") {
            // A culled empty chain has no paint output. The retail scoreboard
            // includes such a node with an unbound NotData operand.
            if(type(record(next)).empty())return;
            auto c=conditions;c.push_back(number(q));walk(next,rect,c,color,out,scoreboard,depth+1,offsets,false,rotations);return;
        }
        if(t=="VariableEffectNode"){
            const auto effect=record(q);
            demand(type(effect)=="AlphaFadeEffect","Unsupported variable menu effect");
            const size_t value=q+effect.size;
            demand(value+record(value).size==p+n.size,"Unexpected variable alpha payload");
            Number alpha;alpha.op="Multiply";alpha.a=std::make_shared<Number>(color[3]);alpha.b=std::make_shared<Number>(number(value));
            color[3]=std::move(alpha);
            walk(next,rect,conditions,color,out,scoreboard,depth+1,offsets,false,rotations);return;
        }
        if(t=="EffectNode") {
            auto effect=record(q);auto et=type(effect);Reader r{b,q+8,q+effect.size};
            if(et=="ColorEffect")for(auto& c:color){c={};c.fallback=r.f32();}
            else if(et=="VariableColorEffect")for(auto& c:color){c=number(r.p);r.p+=record(r.p).size;}
            else if(et=="BfMultiplyColorEffect2") {
                // BfMultiplyColorEffect2::onStream0x5f4dbc serializes Alpha;
                // its factory supplies the constant RGB multipliers as1.
                const auto alpha=number(q+8);const auto first=out.size();
                demand(q+8+record(q+8).size==q+effect.size,"Unsupported menu color multiplier");
                walk(next,rect,conditions,color,out,scoreboard,depth+1,offsets,false,rotations);
                for(auto i=first;i<out.size();++i){
                    Number product;product.op="Multiply";
                    product.a=std::make_shared<Number>(out[i].color[3]);product.b=std::make_shared<Number>(alpha);
                    out[i].color[3]=std::move(product);
                }
                return;
            }
            else if(et=="RotateEffect"||et=="RotateAroundCoordinateEffect") {
                PaintRotation rotation;rotation.source=q;size_t z=q+8;rotation.angle=number(z);z+=record(z).size;rotation.speed=number(z);z+=record(z).size;
                rotation.fixed=et=="RotateAroundCoordinateEffect";
                if(rotation.fixed){rotation.x=number(z);z+=record(z).size;rotation.y=number(z);z+=record(z).size;}
                demand(z==q+effect.size,"Unsupported original rotation payload");auto effects=rotations;effects.push_back(rotation);
                walk(next,rect,conditions,color,out,scoreboard,depth+1,offsets,false,effects);return;
            }
            else throw std::runtime_error("Unsupported spawn-menu paint effect: "+et);
            walk(next,rect,conditions,color,out,scoreboard,depth+1,offsets,false,rotations);return;
        }
        if(t=="CullVariableAndEventActionNode") {
            const int team=selectedTeamAction(q);
            if(team>=0) {
                demand(action(q)=="ChangeTeam/ChangeTeam","Unsupported original team action sequence");
                const auto gate=q+record(q).size,eventAt=gate+record(gate).size;
                const auto event=record(eventAt);Reader e{b,event.at+8,event.at+event.size};
                demand(type(event)=="ButtonEvent"&&e.u8()==0&&e.u32()==1&&e.u32()==1,"Unsupported original team-select event");
                Item i;i.eventOnly=true;i.action="ChangeTeam/ChangeTeam";i.selectedTeam=team;
                i.hit=rect;i.draw.rectangle=rect;i.conditions=conditions;i.conditions.push_back(number(gate));i.offsets=offsets;
                out.push_back(std::move(i));
            }
            visit(next);return;
        }
        if(t=="CullEventActionNode") {
            const auto selected=selectedKitAction(q);
            if(selected>=0) {
                const auto event=record(q+record(q).size);Reader e{b,event.at+8,event.at+event.size};
                demand(type(event)=="ButtonEvent"&&e.u8()==0&&e.u32()==1&&e.u32()==1,"Unsupported original kit-select event");
                Item i;i.eventOnly=true;i.action=action(q);i.selectedKit=selected;i.hit=rect;i.draw.rectangle=rect;i.conditions=conditions;i.offsets=offsets;out.push_back(std::move(i));
            }
            visit(next);return;
        }
        if(t=="BfScrollPictureNode") {
            // onStream0x600158: texture, data, maximum, signed offset/size,
            // variable size, maintained value, from-bottom flag.
            Item item;item.scroll=true;item.draw.rectangle=rect;item.draw.sourceOffset=p;
            item.conditions=conditions;item.color=color;item.offsets=offsets;item.rotations=rotations;
            size_t z=q;item.draw.texture=shortString(z);item.amount=number(z);z+=record(z).size;
            item.maximum=number(z);z+=record(z).size;Reader r{b,z,p+n.size};
            item.scrollOffset=int32_t(r.u32());item.scrollSize=int32_t(r.u32());z=r.p;
            item.scrollVariableSize=number(z);z+=record(z).size;item.scrollMaintain=number(z);z+=record(z).size;
            Reader tail{b,z,p+n.size};item.scrollFromBottom=tail.u8()!=0;
            demand(tail.p==p+n.size,"Unexpected original scrolling-picture payload");
            out.push_back(std::move(item));visit(next);return;
        }
        if(t=="BfVariablePictureFillNode"||t=="BfVariablePictureFillNode2") {
            Item item;item.fill=true;item.draw.rectangle=rect;item.draw.sourceOffset=p;item.conditions=conditions;item.color=color;item.offsets=offsets;item.rotations=rotations;
            size_t z=q;
            if(t=="BfVariablePictureFillNode2") {item.text=text(z);z+=record(z).size;item.fullPicture=text(z);z+=record(z).size;}
            else {item.text.fallback=shortString(z);item.fullPicture.fallback=shortString(z);}
            item.amount=number(z);z+=record(z).size;item.maximum=number(z);z+=record(z).size;
            if(t=="BfVariablePictureFillNode2"){item.barSize=number(z);z+=record(z).size;}
            else {Reader r{b,z};item.barSize.fallback=float(int32_t(r.u32()));z=r.p;}
            Reader r{b,z};item.horizontal=r.u8()!=0;item.fillOrder=r.u8()!=0;demand(r.p==p+n.size,"Unexpected original health-fill payload");out.push_back(std::move(item));visit(next);return;
        }
        if(t=="BfEditNode") {
            // onStream0x5eff24: font, narrow StringData, maximum length,
            // submit action, BfEditData and a trailing edit option. Retained
            // editing/caret state is supplied by the input owner, not paint.
            Item item;item.draw.rectangle=rect;item.draw.sourceOffset=p;
            item.conditions=conditions;item.color=color;item.offsets=offsets;item.rotations=rotations;
            size_t z=q;item.draw.font=shortString(z);item.text=text(z);
            item.draw.kind=SpawnMenuDraw::Kind::Text;item.draw.style="BfEdit";
            item.draw.clip=rect;item.clipOffsetCount=offsets.size();
            out.push_back(std::move(item));visit(next);return;
        }
        if(t=="BfNewListBoxNode") {
            Item item;item.draw.rectangle=rect;item.draw.sourceOffset=p;item.conditions=conditions;item.color=color;item.offsets=offsets;item.rotations=rotations;
            size_t z=q;auto data=record(z);demand(type(data)=="BfListBoxData","Unsupported menu list data");item.listBinding=binding(data);z+=data.size;
            item.draw.font=shortString(z);z+=record(z).size;z+=record(z).size;
            for(unsigned i=0;i<3;++i)(void)shortString(z);
            Reader r{b,z,p+n.size};item.rowHeight=r.f32();(void)r.u8();(void)r.u8();
            // Background, border, selection and scrollbar are transparent in
            // the admitted message/results graph. Interactive lists remain
            // a separate path; no invented selection/scroll behavior.
            for(unsigned i=0;i<4;++i)(void)r.f32();(void)r.f32();
            for(unsigned i=0;i<8;++i)(void)r.f32();(void)r.u8();(void)r.f32();
            demand(r.p==p+n.size&&item.rowHeight>0,"Unexpected menu list payload");
            out.push_back(std::move(item));visit(next);return;
        }
        if(t=="PictureNode"||t=="VariablePictureNode"||t=="BfVariablePictureNode"||t=="BfOccupiedVehicleNode"||t=="TextNode"||t=="BfTextNode"||t=="BfButtonNode"||t=="BfSelectButtonNode") {
            Item item;item.draw.rectangle=rect;item.draw.sourceOffset=p;item.conditions=conditions;item.color=color;item.scoreboard=scoreboard;item.offsets=offsets;item.rotations=rotations;
            if(t=="BfOccupiedVehicleNode") {
                Reader r{b,q,p+n.size};item.occupiedIndex=int32_t(r.u32());(void)r.u8();
                const auto data=record(r.p);demand(type(data)=="BfOccupiedVehicleData"&&r.p+data.size==p+n.size,"Invalid original vehicle-position picture binding");
                item.occupiedBinding=binding(data);
            }
            else if(t=="PictureNode"){size_t z=q;item.draw.texture=shortString(z);}
            else if(t=="VariablePictureNode"||t=="BfVariablePictureNode"){
                item.text=text(q);
                if(t=="BfVariablePictureNode"){
                    item.variablePicture=true;
                    // 0x607a88 streams picture-string then redraw binding.
                    // The native UI resolves the current string every paint;
                    // its texture cache replaces the original redraw latch.
                    const size_t redraw=q+record(q).size;
                    (void)number(redraw);
                    demand(redraw+record(redraw).size==p+n.size,"Unexpected original variable-picture payload");
                }
            }
            else if(t=="TextNode"||t=="BfTextNode") {
                item.draw.kind=SpawnMenuDraw::Kind::Text;item.text=text(q);auto st=record(q+record(q).size);auto style=type(st);item.draw.style=style;size_t z=st.at+8;item.draw.font=shortString(z);
                if(style=="CenterAlignedStyle"||style=="BfCenterStyle")item.draw.alignment=SpawnMenuDraw::Alignment::Center; // BfCenterStyle: BFV
                else if(style=="RightAlignedStyle")item.draw.alignment=SpawnMenuDraw::Alignment::Right;
                else if(!(style=="Style"||style=="BfStyle"||style=="BfStyle2"||style=="BfOutlineStyle"||style=="BfLeftOutlineStyle"||style=="BfCenterStyle")){
#ifdef OPENBF42_BFV
                    static std::set<std::string> noted;if(noted.insert(style).second)std::clog<<"Menu: text style "<<style<<" drawn left-aligned\n";
#else
                    throw std::runtime_error("Unsupported spawn-menu font style");
#endif
                }
                if(t=="BfTextNode"){item.bfText=true;item.outlineType=number(st.at+st.size);}
            } else if(t=="BfSelectButtonNode") {
                // onStream0x5ed4a4 is independent of BfButtonNode's payload.
                size_t z=q;item.selectButton=true;item.draw.texture=shortString(z);item.hover=shortString(z);item.clicked=shortString(z);
                item.action=action(z);z+=record(z).size;Reader index{b,z,p+n.size};item.selectIndex=int32_t(index.u32());z=index.p;
                item.selectHasValue=!type(record(z)).empty();
                if(item.selectHasValue)item.selectValue=number(z);z+=record(z).size;
                Reader r{b,z,p+n.size};item.hit={rect[0],rect[1],r.f32(),r.f32()};
                demand(r.p==p+n.size,"Unexpected original select-button payload");
                if(item.selectValue.binding=="Kit/SelectedKit")item.selectedKit=item.selectIndex;
            } else {
                size_t z=q;item.draw.texture=shortString(z);item.hover=shortString(z);item.action=action(z);z+=record(z).size;
                if(item.action.empty()) {size_t a=q;(void)shortString(a);(void)shortString(a);item.clickActions=updateActions(a);if(!item.clickActions.empty())item.action="@MenuButton/"+std::to_string(p);}
                Reader r{b,z,p+n.size};item.hit={rect[0],rect[1],r.f32(),r.f32()};
                item.scoreboard=scoreboard=item.action=="Kit/ScoreboardSpawnInterface";
            }
            out.push_back(std::move(item));
        // TimeoutActionNode inherits Node::onPaint (0x51b688: blr),
        // then Node::iteratePaint visits its next node. Its timed actions
        // belong to onUpdate, independently of the ticket-strip paint path.
        } else {
            const bool known=t=="BfAddSubNextEffectNode"||t=="ActionNode"||t=="TimeoutActionNode"||t=="CullEventActionNode"||t=="CullVariableAndEventActionNode"||t=="CullVariableActionNode"||t=="BfVariableTimeoutActionNode"||t=="BfVariableTimeoutActionNode2";
#ifdef OPENBF42_BFV
            // Battlefield Vietnam's menus add node types (DisableNode and others). Skip one this reader doesn't know,
            // noted once, rather than lose the whole HUD; if it paints, that part isn't drawn yet.
            if(!known){static std::set<std::string> noted;if(noted.insert(t).second)std::clog<<"Menu: skipped node type "<<t<<'\n';}
#else
            demand(known,("Unsupported spawn-menu paint node: "+t).c_str());
#endif
        }
        visit(next);
    }
};
}
struct SpawnMenuProfile::Impl {std::vector<Item> items;std::vector<MenuUpdate> updates;std::map<std::string,float> defaults;};
bool SpawnMenuButton::contains(float x,float y) const {
    // Class-row event actions inherit TransformNode pointer mode, whose
    // 0x520b24..0x520b7c comparisons INCLUDE every rectangle edge.
    if(!strictHit&&(selectedKit>=0||selectedTeam>=0))return rectangle[0]<=x&&x<=rectangle[0]+rectangle[2]&&rectangle[1]<=y&&y<=rectangle[1]+rectangle[3];
    // BfButtonNode::onButtonPress0x5ec814..0x5ec844 uses strict edges.
    return rectangle[0]<x&&x<rectangle[0]+rectangle[2]&&rectangle[1]<y&&y<rectangle[1]+rectangle[3];
}
SpawnMenuProfile SpawnMenuProfile::fromMenu(const Bytes& bytes) {
    Menu menu(bytes);size_t root=0,largest=0;std::vector<Menu::Record> records;
    // Locate the actual Kit/ShowKit subtree by serialized type and binding,
    // not a hardcoded byte offset or an inferred visual rectangle.
    for(size_t p=menu.payload;p+8<=bytes.size();++p) {
        Reader r{bytes,p};const auto size=r.u32();const auto name=r.u16(),type=r.u16();
        if(size<8||size>bytes.size()-p||name>=menu.names.size()||type>=menu.names.size())continue;
        if(!menu.shaped(p))continue;
        if(menu.names[type].rfind("dice::meme::",0)==0)records.push_back({p,size,name,type});
        if(size<16||menu.names[type]!="dice::meme::CullNode")continue;
        auto n=menu.record(p);const auto q=menu.afterNext(n);if(q+8>p+size)continue;
        const auto data=menu.record(q);
        if(menu.binding(data)=="Kit/ShowKit"&&size>largest){largest=size;root=p;}
    }
    demand(root!=0,"Original spawn interface is missing");auto impl=std::make_shared<Impl>();std::array<Number,4> color;for(auto& c:color)c.fallback=1;
    // The selected CullNode is below the authored panel's TransformNode.
    // Its serialized next chain contains unrelated HUD siblings; only the
    // transformed-child span inherits this rectangle (iteratePaint5208e0).
    std::array<float,4> panel{0,0,800,600};
    for(const auto& r:records)if(menu.type(r)=="TransformNode"&&r.at<root&&root<r.at+r.size) {
        const auto q=menu.afterNext(r);if(q+16<=root){Reader v{bytes,q};panel[0]+=v.f32();panel[1]+=v.f32();panel[2]=v.f32();panel[3]=v.f32();}
    }
    menu.walk(root,panel,{},color,impl->items);
    // These HUD subtrees remain active when the map itself is closed. Recover
    // their ancestor offsets by the TransformNode's child span; its serialized
    // next node is a sibling and must not inherit the transform.
    for(const auto* wanted:{"SpawnText","TimerText","RESPAWN_SPAWN_POINT_LOST"}) {
        size_t target=0;for(const auto& r:records)if(menu.type(r)=="TextNode") {const auto q=menu.afterNext(r);const auto value=menu.record(q);if(menu.binding(value)==wanted||(std::string(wanted)=="RESPAWN_SPAWN_POINT_LOST"&&menu.type(value)=="BfLocaleStringData"&&menu.text(q).fallback==wanted)){target=r.at;break;}}
#ifdef OPENBF42_BFV
        if(target==0){std::clog<<"Menu: Battlefield Vietnam's in-game menu has no "<<wanted<<" text\n";continue;}
#endif
        demand(target!=0,"Original spawn-status text missing");Menu::Record subtree{0,bytes.size(),0,0};
        for(const auto& r:records)if(menu.type(r)=="CullNode"&&r.at<target&&target<r.at+r.size&&r.size<subtree.size)subtree=r;
        demand(subtree.at!=0,"Original spawn-status condition missing");std::array<float,4> rect{0,0,800,600};
        for(const auto& r:records)if(menu.type(r)=="TransformNode") {const auto q=menu.afterNext(r);if(q+16<=subtree.at&&subtree.at<r.at+r.size){Reader v{bytes,q};rect[0]+=v.f32();rect[1]+=v.f32();rect[2]=v.f32();rect[3]=v.f32();}}
        const auto first=impl->items.size();menu.walk(subtree.at,rect,{},color,impl->items);for(size_t i=first;i<impl->items.size();++i)impl->items[i].spawnPanel=false;
    }
    SpawnMenuProfile profile;size_t canvasSize=0;
    for(const auto& r:records)if(menu.type(r)=="TransformNode"&&r.size>canvasSize){Reader v{bytes,menu.afterNext(r)};const float x=v.f32(),y=v.f32(),w=v.f32(),h=v.f32();if(x==0&&y==0&&w>0&&h>0){canvasSize=r.size;profile.width=w;profile.height=h;}}
    demand(canvasSize>0,"Original menu canvas is missing");profile.impl_=std::move(impl);return profile;
}
SpawnMenuProfile SpawnMenuProfile::healthFromMenu(const Bytes& bytes) {return hudFromMenu(bytes,false);}
SpawnMenuProfile SpawnMenuProfile::weaponSelectionFromMenu(const Bytes& bytes) {return hudFromMenu(bytes,true);}
SpawnMenuProfile SpawnMenuProfile::scopeFromMenu(const Bytes& bytes) {return boundHudFromMenu(bytes,true);}
SpawnMenuProfile SpawnMenuProfile::recoveryFromMenu(const Bytes& bytes) {return boundHudFromMenu(bytes,false);}
SpawnMenuProfile SpawnMenuProfile::conquestFromMenu(const Bytes& bytes) {
    auto impl=std::make_shared<Impl>();
    for(const auto* binding:{"ShowTicket","ControlPoint/ShowControlPoints"}) {
        auto part=boundHudFromMenu(bytes,false,binding);
        if(part.impl_) {
            impl->items.insert(impl->items.end(),part.impl_->items.begin(),part.impl_->items.end());
            impl->updates.insert(impl->updates.end(),part.impl_->updates.begin(),part.impl_->updates.end());
            impl->defaults.insert(part.impl_->defaults.begin(),part.impl_->defaults.end());
        }
    }
    SpawnMenuProfile profile;profile.impl_=std::move(impl);return profile;
}
void bindConquestHud(SpawnMenuView& view,const ConquestState& state,
    const std::string& alliedFlag,const std::string& axisFlag,bool mapFullscreen,const std::array<bool,3>& blink) {
    bindTeamScoreHud(view,state.tickets(),conquestControlHud(state),alliedFlag,axisFlag,state.playing(),!mapFullscreen,blink);
}
void bindTeamScoreHud(SpawnMenuView& view,const std::array<int,3>& scores,const std::vector<int>& row,
    const std::string& alliedFlag,const std::string& axisFlag,bool playing,bool showControlPoints,const std::array<bool,3>& blink) {
    auto& n=view.numbers;auto& s=view.strings;
    // Score::outputScore44faa0..44fac0 uses MenuMapNode::getFullscreen;
    // neither selected scout camera nor view mode17 suppresses this strip.
    n["ShowTicket"]=playing;n["ControlPoint/ShowControlPoints"]=showControlPoints;
    s["AlliedTicket"]=std::to_string(scores[2]);s["AxisTicket"]=std::to_string(scores[1]);
    s["AlliedTicketFlag"]=alliedFlag;s["AxisTicketFlag"]=axisFlag;
    n["Radio/NumberOfControlPoints"]=float(row.size());
    for(size_t i=0;i<7;++i)n["ControlPoint/ControlPoint"+std::to_string(i+1)]=i<row.size()?row[i]:0;
    // Score callbacks produce visibility; authored TimeoutActionNodes own
    // the independent one-second Axis/AlliedTicketBlink phase variables.
    n["Ticket/ShowAlliedTicketBlink"]=blink[2];n["Ticket/ShowAxisTicketBlink"]=blink[1];
}
void bindConquestDebriefingHeading(SpawnMenuView& view,const ConquestState& state,int localTeam,const MenuLexicon& lexicon) {
    const auto key=conquestDebriefingHeading(state,localTeam);
    view.numbers["ShowDebriefing"]=key.empty()?0:1;
    view.strings["Debriefing/DebriefingHeading"]=key.empty()?"":menuUTF8(lexicon.at(key));
}
SpawnMenuProfile SpawnMenuProfile::debriefingHeadingFromMenu(const Bytes& bytes) {
    Menu m(bytes);std::vector<Menu::Record> records;
    for(size_t p=m.payload;p+8<=bytes.size();++p) {
        Reader r{bytes,p};auto size=r.u32();auto name=r.u16(),type=r.u16();
        if(size>=8&&size<=bytes.size()-p&&name<m.names.size()&&type<m.names.size()&&
            m.names[type].rfind("dice::meme::",0)==0&&m.shaped(p))records.push_back({p,size,name,type});
    }
    auto impl=std::make_shared<Impl>();
    for(const auto& target:records)if(m.type(target)=="TextNode"&&m.binding(m.record(m.afterNext(target)))=="Debriefing/DebriefingHeading") {
        demand(m.type(m.record(target.at+8)).empty(),"Debriefing heading has an unsupported sibling chain");
        std::array<float,4> rect{0,0,800,600};std::array<Number,4> color;for(auto& c:color)c.fallback=1;
        std::vector<Number> conditions;
        for(const auto& parent:records)if(parent.at<target.at&&target.at<parent.at+parent.size) {
            const auto type=m.type(parent);
            if(type!="TransformNode"&&type!="CullNode"&&type!="EffectNode")continue;
            const auto q=m.afterNext(parent);
            if(type=="TransformNode"&&q+16<=target.at) {Reader r{bytes,q};rect[0]+=r.f32();rect[1]+=r.f32();rect[2]=r.f32();rect[3]=r.f32();}
            else if(type=="CullNode")conditions.push_back(m.number(q));
            else if(type=="EffectNode"&&target.at<q) {
                const auto effect=m.record(q);const auto kind=m.type(effect);Reader r{bytes,q+8,q+effect.size};
                if(kind=="ColorEffect")for(auto& c:color){c={};c.fallback=r.f32();}
                else if(kind=="BfMultiplyColorEffect2") {Number product;product.op="Multiply";product.a=std::make_shared<Number>(color[3]);product.b=std::make_shared<Number>(m.number(q+8));color[3]=std::move(product);}
                else throw std::runtime_error("Unsupported debriefing heading ancestor effect: "+kind);
            }
        }
        m.walk(target.at,rect,conditions,color,impl->items);
    }
    demand(!impl->items.empty(),"Original debriefing heading missing");
    for(auto& item:impl->items)item.spawnPanel=false;
    impl->defaults=m.defaults;SpawnMenuProfile profile;profile.impl_=std::move(impl);return profile;
}
SpawnMenuProfile SpawnMenuProfile::debriefingFromMenu(const Bytes& bytes) {
    Menu m(bytes);Menu::Record root{};
    std::function<bool(const Number&)> hasDebriefing=[&](const Number& n){return n.binding=="ShowDebriefing"||(n.a&&hasDebriefing(*n.a))||(n.b&&hasDebriefing(*n.b));};
    for(size_t p=m.payload;p+8<=bytes.size();++p) {
        Reader r{bytes,p};auto size=r.u32();auto name=r.u16(),type=r.u16();
        if(size<8||size>bytes.size()-p||name>=m.names.size()||type>=m.names.size()||m.names[type]!="dice::meme::CullNode"||!m.shaped(p))continue;
        Menu::Record n{p,size,name,type};auto condition=m.number(m.afterNext(n));
        if(condition.op=="OrData"&&hasDebriefing(condition)&&n.size>root.size)root=n;
    }
    demand(root.at,"Original result menu branch missing");auto impl=std::make_shared<Impl>();std::array<Number,4> color;for(auto& c:color)c.fallback=1;
    m.walk(root.at,{0,0,800,600},{},color,impl->items);m.walkUpdates(root.at,{},impl->updates);
    for(auto& item:impl->items)item.spawnPanel=false;impl->defaults=m.defaults;
    SpawnMenuProfile result;result.impl_=std::move(impl);return result;
}
SpawnMenuProfile SpawnMenuProfile::scoreboardFromMenu(const Bytes& bytes){return boundHudFromMenu(bytes,false,"Scoreboard/SpawnScoreBoard");}
SpawnMenuProfile SpawnMenuProfile::voteFeedbackFromMenu(const Bytes& bytes){
    return boundHudFromMenu(bytes,false,"Scoreboard/ShowVoteMessageIngame");
}
SpawnMenuProfile SpawnMenuProfile::serverMessageFromMenu(const Bytes& bytes){
    return boundHudFromMenu(bytes,false,"ServerMessage/ShowServerMessage");
}
SpawnMenuProfile SpawnMenuProfile::messagesFromMenu(const Bytes& bytes) {
    Menu m(bytes);std::vector<Menu::Record> records;Menu::Record target{};
    for(size_t p=m.payload;p+8<=bytes.size();++p){Reader r{bytes,p};auto size=r.u32();auto name=r.u16(),type=r.u16();
        if(size<8||size>bytes.size()-p||name>=m.names.size()||type>=m.names.size()||m.names[type].rfind("dice::meme::",0)!=0||!m.shaped(p))continue;
        Menu::Record n{p,size,name,type};records.push_back(n);
        if(m.type(n)=="BfNewListBoxNode"&&m.binding(m.record(m.afterNext(n)))=="Chat/ChatMessages")target=n;
    }
    demand(target.at,"Original in-game message list missing");std::array<float,4> rect{0,0,800,600};std::vector<Number> conditions;
    for(const auto& n:records)if(n.at<target.at&&target.at<n.at+n.size){
        if(m.type(n)=="TransformNode"){const auto q=m.afterNext(n);if(q+16<=target.at){Reader r{bytes,q};rect[0]+=r.f32();rect[1]+=r.f32();rect[2]=r.f32();rect[3]=r.f32();}}
        else if(m.type(n)=="CullNode")conditions.push_back(m.number(m.afterNext(n)));
    }
    auto impl=std::make_shared<Impl>();std::array<Number,4> color;for(auto& c:color)c.fallback=1;
    m.walk(target.at,rect,conditions,color,impl->items,false,0,{},true);
    for(auto& item:impl->items)item.spawnPanel=false;impl->defaults=m.defaults;
    auto localKill=boundHudFromMenu(bytes,false,"KillMessage/ShowKillMessage");
    impl->items.insert(impl->items.end(),localKill.impl_->items.begin(),localKill.impl_->items.end());
    impl->defaults.insert(localKill.impl_->defaults.begin(),localKill.impl_->defaults.end());
    SpawnMenuProfile result;result.impl_=std::move(impl);return result;
}
SpawnMenuProfile SpawnMenuProfile::chatFromMenu(const Bytes& bytes,bool team) {
    return boundHudFromMenu(bytes,false,team?"Chat/ChatBoxSayTeam":"Chat/ChatBoxSayAll");
}
SpawnMenuProfile SpawnMenuProfile::hitIndicationFromMenu(const Bytes& bytes){return boundHudFromMenu(bytes,false,"CrossHair/HitIndicationTime");}
SpawnMenuProfile SpawnMenuProfile::nearbyFlagFromMenu(const Bytes& bytes) {return boundHudFromMenu(bytes,false,"ShowFlagIcon");}
SpawnMenuProfile SpawnMenuProfile::damageFromMenu(const Bytes& bytes) {return boundHudFromMenu(bytes,false,"HitFromDir/HitFromDir");}
SpawnMenuProfile SpawnMenuProfile::submarineFromMenu(const Bytes& bytes,bool beforeMap) {
    Menu m(bytes);auto impl=std::make_shared<Impl>();Reader input{bytes,m.payload};
    demand(input.u16()==1,"Submarine menu needs one original named root");
    const auto root=m.record(input.p);demand(root.at+root.size==bytes.size(),"Invalid submarine menu root");
    bool passedMap=false;unsigned visits=0;
    using Path=std::vector<Menu::Record>;
    auto project=[&](const Menu::Record& node,const Path& path,bool paint,bool oneUpdate=false){
        std::array<float,4> rect{0,0,800,600};std::array<Number,4> color;for(auto& n:color)n.fallback=1;
        std::vector<Number> conditions;std::vector<std::array<Number,2>> offsets;
        for(const auto& parent:path){
            const auto type=m.type(parent);size_t q=m.afterNext(parent);
            if(type=="TransformNode"){
                Reader r{bytes,q,parent.at+parent.size};rect[0]+=r.f32();rect[1]+=r.f32();rect[2]=r.f32();rect[3]=r.f32();
            }else if(type=="BfTransformNode"){
                auto x=m.number(q);q+=m.record(q).size;auto y=m.number(q);q+=m.record(q).size;
                Reader r{bytes,q,parent.at+parent.size};rect[2]=r.f32();rect[3]=r.f32();offsets.push_back({x,y});
            }else if(type=="CullNode")conditions.push_back(m.number(q));
            else demand(false,"Submarine branch requires its inherited menu effect");
        }
        if(paint)m.walk(node.at,rect,conditions,color,impl->items,false,0,offsets);
        if(!beforeMap)m.walkUpdates(node.at,conditions,impl->updates,0,oneUpdate);
    };
    std::function<void(size_t,const Path&,unsigned)> visit;
    visit=[&](size_t p,const Path& path,unsigned depth){
        demand(depth<256&&++visits<12000,"Submarine menu graph exceeds traversal limit");
        const auto node=m.record(p);const auto type=m.type(node);
        if(type.empty()){if(m.binding(node)=="MapPath")passedMap=true;return;}
        const size_t next=p+8,q=m.afterNext(node);
        if(type=="CullNode"&&m.binding(m.record(q)).rfind("Submarine/",0)==0){
            project(node,path,beforeMap!=passedMap);return;
        }
        // The reset actions are a separate sibling of ShowDepthHud, guarded
        // by !ShowDepthHud. Select their named variables, not a retail offset.
        if(type=="CullVariableActionNode"){
            const auto actions=m.record(q);bool submarine=false;
            for(size_t at=q;at+8<=q+actions.size;++at){
                Reader r{bytes,at};const auto size=r.u32();const auto name=r.u16(),kind=r.u16();
                if(size>=8&&size<=q+actions.size-at&&name<m.names.size()&&kind<m.names.size()&&
                        m.names[name].rfind("Submarine/",0)==0){submarine=true;break;}
            }
            if(submarine)project(node,path,false,true);
        }
        if(type=="SplitNode")visit(q,path,depth+1);
        else if(type=="TransformNode"||type=="BfTransformNode"){
            size_t child=q;
            if(type=="TransformNode")child+=16;
            else {child+=m.record(child).size;child+=m.record(child).size;child+=8;}
            auto inherited=path;inherited.push_back(node);visit(child,inherited,depth+1);
        }
        auto inherited=path;
        if(type=="CullNode"||type=="EffectNode"||type=="VariableEffectNode")inherited.push_back(node);
        visit(next,inherited,depth+1);
    };
    // SplitNode0x51e79c/TransformNode0x5208e0 visit their child before their
    // next chain. The map's null named node is supplied by BfMenu at runtime.
    visit(root.at,{},0);for(auto& item:impl->items)item.spawnPanel=false;
    impl->defaults=m.defaults;SpawnMenuProfile result;result.impl_=std::move(impl);return result;
}
SpawnMenuProfile SpawnMenuProfile::vehiclePlayersFromMenu(const Bytes& bytes) {return boundHudFromMenu(bytes,false,"Vehicle/ShowVehiclePlayers");}
SpawnMenuProfile SpawnMenuProfile::turretFromMenu(const Bytes& bytes) {return boundHudFromMenu(bytes,false,"Vehicle/ShowTurretIcon");}
SpawnMenuProfile SpawnMenuProfile::supplyFromMenu(const Bytes& bytes) {
    SpawnMenuProfile out;auto combined=std::make_shared<Impl>();
    for(const auto* binding:{"ShowRepairIcon","ShowHealIcon","ShowReloadIcon"}) {
        auto part=boundHudFromMenu(bytes,false,binding);
        combined->items.insert(combined->items.end(),part.impl_->items.begin(),part.impl_->items.end());
    }
    out.impl_=std::move(combined);return out;
}
SpawnMenuProfile SpawnMenuProfile::artilleryFromMenu(const Bytes& bytes) {
    auto impl=std::make_shared<Impl>();
    for(const auto* binding:{"DirectionBar/ShowDirectionBar","Camera/CameraTimer"}) {
        auto part=boundHudFromMenu(bytes,false,binding);
        impl->items.insert(impl->items.end(),part.impl_->items.begin(),part.impl_->items.end());
        impl->defaults.insert(part.impl_->defaults.begin(),part.impl_->defaults.end());
    }
    // Both original releases place their two compass indicators around the
    // literal pixel (0,1). Recognize the shipped instrument by its pictures,
    // authored positions and shared effect. Other menu pivots remain literal.
    const auto literal=[](const Number& n,float v){return n.binding.empty()&&n.op.empty()&&n.fallback==v;};
    const auto picture=[](const Item& item,const char* texture,std::array<float,4> rect){
        return item.offsets.empty()&&item.draw.rectangle==rect&&canonical(item.draw.texture)==texture;
    };
    const auto marker=[&](const Item& item,const char* texture,std::array<float,4> rect){
        if(!picture(item,texture,rect)||item.rotations.size()!=3)return false;
        const auto& orbit=item.rotations[0];const auto& flip=item.rotations[1];const auto& heading=item.rotations[2];
        return orbit.fixed&&orbit.angle.binding=="DirectionBar/ArtPosAngle"&&literal(orbit.speed,0)&&
            literal(orbit.x,0)&&literal(orbit.y,1)&&!flip.fixed&&literal(flip.angle,3.14f)&&literal(flip.speed,0)&&
            !heading.fixed&&heading.angle.binding=="DirectionBar/ArtDofAngle"&&literal(heading.speed,0);
    };
    for(size_t i=0;i+2<impl->items.size();++i){
        const auto& circle=impl->items[i];auto& ring=impl->items[i+1];auto& arrow=impl->items[i+2];
        if(!circle.rotations.empty()||!picture(circle,"ingame/artillery/artillery_circle_256x256.tga",{273,174,256,256})||
           !marker(ring,"minimap/minimap_icon_ring_32x32.tga",{384,160,32,32})||
           !marker(arrow,"ingame/artillery/artillery_arrow_16x16.tga",{392,167,16,16})||
           ring.rotations.front().source!=arrow.rotations.front().source)continue;
        const auto& rect=circle.draw.rectangle;
        for(auto* item:{&ring,&arrow}){
            auto& orbit=item->rotations.front();
            orbit.x.fallback=rect[0]+rect[2]*.5f;orbit.y.fallback=rect[1]+rect[3]*.5f;
        }
    }
    SpawnMenuProfile result;result.impl_=std::move(impl);return result;
}
SpawnMenuProfile SpawnMenuProfile::boundHudFromMenu(const Bytes& bytes,bool scope,const std::string& binding) {
    Menu m(bytes);std::vector<Menu::Record> records;
    for(size_t p=m.payload;p+8<=bytes.size();++p) {
        Reader r{bytes,p};auto size=r.u32();auto name=r.u16(),type=r.u16();
        if(size>=8&&size<=bytes.size()-p&&name<m.names.size()&&type<m.names.size()&&
            m.names[type].rfind("dice::meme::",0)==0&&m.shaped(p))records.push_back({p,size,name,type});
    }
    auto impl=std::make_shared<Impl>();Menu::Record subtree{};
    if(binding=="CrossHair/HitIndicationTime"){
        for(const auto& value:records)if(m.binding(value)==binding){
            demand(!subtree.at&&m.type(value)=="FloatData"&&value.size==12,"Invalid hit indication time binding");
            for(const auto& effect:records)if(m.type(effect)=="BfMultiplyColorEffect2"&&effect.at+8==value.at){
                for(const auto& node:records)if(m.type(node)=="EffectNode"&&node.at<effect.at&&
                        node.at+node.size==effect.at+effect.size&&m.afterNext(node)==effect.at){
                    demand(!subtree.at,"Ambiguous original hit indicator");subtree=node;
                }
            }
            demand(subtree.at,"Hit indication binding has no containing picture effect");
        }
    }else for(const auto& r:records)if(m.type(r)=="CullNode"){
        const auto condition=m.record(m.afterNext(r));
        const bool selected=scope?(m.type(condition)=="NotEqualData"&&m.binding(m.record(condition.at+8))=="CrossHair/ScopeIndex"):
            m.binding(condition)==binding;
        if(selected) {
            if(scope){
                const auto number=m.number(condition.at);
                demand(number.b&&number.b->op.empty()&&number.b->binding.empty()&&number.b->fallback==0,
                    "Unsupported original scope visibility comparison");
            }
            // ShowHealIcon also occurs inside the mine-icon placement
            // branch. Select the standalone indicator, not that sibling.
            if(binding=="ShowHealIcon") {
                bool mine=false;
                for(const auto& parent:records)if(m.type(parent)=="CullNode"&&parent.at<r.at&&r.at<parent.at+parent.size&&
                    m.binding(m.record(m.afterNext(parent)))=="ShowMineIcon")mine=true;
                if(mine)continue;
            }
            demand(!subtree.at,"Ambiguous original bound HUD subtree");subtree=r;
        }
    }
    // Authored menus may omit this equipment feature.
    if(subtree.at) {
        std::array<float,4> rect{0,0,800,600};std::array<Number,4> color;for(auto& c:color)c.fallback=1;
        std::vector<Number> conditions;std::vector<std::array<Number,2>> offsets;
        for(const auto& r:records)if(r.at<subtree.at&&subtree.at<r.at+r.size) {
            const auto type=m.type(r);
            if(type=="TransformNode") {
                const auto q=m.afterNext(r);
                // Serialized next precedes the transformed child; a sibling
                // in that next region must not inherit this transform.
                if(q+16<=subtree.at){Reader v{bytes,q};rect[0]+=v.f32();rect[1]+=v.f32();rect[2]=v.f32();rect[3]=v.f32();}
            }else if(type=="BfTransformNode") {
                size_t q=m.afterNext(r);auto x=m.number(q);q+=m.record(q).size;auto y=m.number(q);q+=m.record(q).size;
                if(q+8<=subtree.at){Reader v{bytes,q};rect[2]=v.f32();rect[3]=v.f32();offsets.push_back({x,y});}
            }else if(type=="CullNode")conditions.push_back(m.number(m.afterNext(r)));
        }
        m.walk(subtree.at,rect,conditions,color,impl->items,false,0,offsets);
        if(binding=="ServerMessage/ShowServerMessage"||binding=="ShowTicket"||binding=="Vehicle/ShowVehiclePlayers"||binding=="HitFromDir/HitFromDir"||binding=="Submarine/ShowSubmarine")m.walkUpdates(subtree.at,conditions,impl->updates);
        for(auto& item:impl->items)item.spawnPanel=false;
    }
    impl->defaults=m.defaults;
    SpawnMenuProfile profile;profile.impl_=std::move(impl);return profile;
}
SpawnMenuProfile SpawnMenuProfile::hudFromMenu(const Bytes& bytes,bool weaponSelectionOnly) {
    Menu m(bytes);std::vector<Menu::Record> records;
    for(size_t p=m.payload;p+8<=bytes.size();++p) {
        Reader r{bytes,p};auto size=r.u32();auto name=r.u16(),type=r.u16();
        if(size>=8&&size<=bytes.size()-p&&name<m.names.size()&&type<m.names.size()&&m.names[type].rfind("dice::meme::",0)==0&&m.shaped(p))records.push_back({p,size,name,type});
    }
    auto impl=std::make_shared<Impl>();std::array<Number,4> color;for(auto& c:color)c.fallback=1;
    std::vector<Menu::Record> selected;
    for(const auto* binding:{"Soldier/SoldierHitPoints","Vehicle/VehicleIcon","Vehicle/VehicleHitPoints","Ammo/NumberOfWeaponIcons","Ammo/AmmoType","Weapon/SelectingWeapon"}) {
        if((std::string(binding)=="Weapon/SelectingWeapon")!=weaponSelectionOnly)continue;
        size_t target=0;for(const auto& r:records)if(m.binding(r)==binding){target=r.at;break;}
        const bool vehicleIcon=std::string(binding)=="Vehicle/VehicleIcon",ammo=std::string(binding)=="Ammo/NumberOfWeaponIcons",soldierAmmo=std::string(binding)=="Ammo/AmmoType",selector=std::string(binding)=="Weapon/SelectingWeapon";
        if((vehicleIcon||ammo||soldierAmmo||selector)&&!target)continue; // An authored menu may omit equipment.
        demand(target!=0,"Original health binding missing");Menu::Record fill{0,bytes.size(),0,0};
        if(std::any_of(selected.begin(),selected.end(),[&](const auto& r){return r.at<target&&target<r.at+r.size;}))continue;
        for(const auto& r:records)if(((ammo||soldierAmmo||selector)?m.type(r)=="CullNode":vehicleIcon?m.type(r)=="BfVariablePictureNode":
            (m.type(r)=="BfVariablePictureFillNode"||m.type(r)=="BfVariablePictureFillNode2"))&&r.at<target&&target<r.at+r.size&&r.size<fill.size)fill=r;
#ifdef OPENBF42_BFV
        if(fill.at==0)continue; // Battlefield Vietnam's HUD arranges this readout differently; not drawn yet
#endif
        demand(fill.at!=0,"Original health fill missing");
        // Soldier's nearest visibility subtree includes the stance silhouette.
        // Vehicle's corresponding subtree also contains ammo/seat machinery;
        // select the requested picture/fill and retain its visibility condition.
        Menu::Record subtree=fill;
        if(std::string(binding).rfind("Soldier/",0)==0)for(const auto& r:records)if(m.type(r)=="CullNode"&&r.at<fill.at&&fill.at<r.at+r.size&&(subtree.at==fill.at||r.size<subtree.size))subtree=r;
        if(ammo||vehicleIcon) {
            Menu::Record vehicle{0,bytes.size(),0,0};
            for(const auto& r:records)if(m.type(r)=="CullNode"&&r.at<target&&target<r.at+r.size&&r.size<vehicle.size&&m.binding(m.record(m.afterNext(r)))=="Vehicle/ShowVehicleIcon")vehicle=r;
            const bool hasPositions=vehicle.at&&std::any_of(records.begin(),records.end(),[&](const auto& r){return m.type(r)=="BfOccupiedVehicleNode"&&vehicle.at<r.at&&r.at<vehicle.at+vehicle.size;});
            if(ammo||hasPositions){demand(vehicle.at!=0,"Original vehicle-equipment visibility gate missing");subtree=vehicle;}
        }
        if(soldierAmmo){
            // Keep the complete original soldier-ammo branch (all AmmoType
            // variants), including authored dynamic offsets and conditions.
            Menu::Record equipment{0,bytes.size(),0,0};
            for(const auto& r:records)if(m.type(r)=="CullNode"&&r.at<target&&target<r.at+r.size&&r.size<equipment.size&&
                m.binding(m.record(m.afterNext(r)))=="Soldier/ShowSoldierIcon")equipment=r;
            demand(equipment.at!=0,"Original soldier-ammo visibility gate missing");subtree=equipment;
        }
        selected.push_back(subtree);
        std::array<float,4> rect{0,0,800,600};std::vector<Number> conditions;
        for(const auto& r:records)if(r.at<subtree.at&&subtree.at<r.at+r.size) {
            if(m.type(r)=="TransformNode"){const auto q=m.afterNext(r);if(q+16<=subtree.at){Reader v{bytes,q};rect[0]+=v.f32();rect[1]+=v.f32();rect[2]=v.f32();rect[3]=v.f32();}}
            if(m.type(r)=="CullNode")conditions.push_back(m.number(m.afterNext(r)));
        }
        const size_t first=impl->items.size();m.walk(subtree.at,rect,conditions,color,impl->items);for(size_t i=first;i<impl->items.size();++i)impl->items[i].spawnPanel=false;
    }
    SpawnMenuProfile profile;profile.impl_=std::move(impl);return profile;
}
SpawnMenuProfile SpawnMenuProfile::combatAreaFromMenu(const Bytes& bytes) {
    Menu m(bytes);std::vector<Menu::Record> records;size_t target=0;
    for(size_t p=m.payload;p+8<=bytes.size();++p) {
        Reader r{bytes,p};auto size=r.u32();auto name=r.u16(),type=r.u16();
        if(size<8||size>bytes.size()-p||name>=m.names.size()||type>=m.names.size()||m.names[type].rfind("dice::meme::",0)!=0||!m.shaped(p))continue;
        records.push_back({p,size,name,type});
        if(m.names[name]=="Outside/OutsideText")target=p;
    }
    demand(target!=0,"Original combat-area text binding missing");Menu::Record subtree{0,bytes.size(),0,0};
    for(const auto& r:records)if(m.type(r)=="CullNode"&&r.at<target&&target<r.at+r.size&&r.size<subtree.size)subtree=r;
    demand(subtree.at!=0,"Original combat-area warning condition missing");
    std::array<float,4> rect{0,0,800,600};std::vector<Number> conditions;
    for(const auto& r:records)if(r.at<subtree.at&&subtree.at<r.at+r.size) {
        if(m.type(r)=="TransformNode") {const auto q=m.afterNext(r);if(q+16<=subtree.at){Reader v{bytes,q};rect[0]+=v.f32();rect[1]+=v.f32();rect[2]=v.f32();rect[3]=v.f32();}}
        if(m.type(r)=="CullNode")conditions.push_back(m.number(m.afterNext(r)));
    }
    auto impl=std::make_shared<Impl>();std::array<Number,4> color;for(auto& c:color)c.fallback=1;
    m.walk(subtree.at,rect,conditions,color,impl->items);for(auto& item:impl->items)item.spawnPanel=false;
    SpawnMenuProfile profile;profile.impl_=std::move(impl);return profile;
}
SpawnMenuProfile SpawnMenuProfile::radioFromMenu(const Bytes& bytes) {
    Menu menu(bytes);Menu::Record root{0,0,0,0};
    for(size_t p=menu.payload;p+8<=bytes.size();++p){
        Reader r{bytes,p};auto size=r.u32();auto name=r.u16(),type=r.u16();
        if(size<8||size>bytes.size()-p||name>=menu.names.size()||type>=menu.names.size())continue;
        if(menu.names[type]=="dice::meme::TransformNode"&&size>root.size&&menu.shaped(p))root={p,size,name,type};
    }
    demand(root.at!=0,"Original radio menu root missing");
    auto impl=std::make_shared<Impl>();std::array<Number,4> color;for(auto& c:color)c.fallback=1;
    menu.walk(root.at,{0,0,800,600},{},color,impl->items);for(auto& item:impl->items)item.spawnPanel=false;
    menu.walkUpdates(root.at,{},impl->updates);impl->defaults=menu.defaults;
    SpawnMenuProfile result;result.impl_=std::move(impl);return result;
}
std::map<std::string,float> SpawnMenuProfile::numericDefaults() const {return impl_?impl_->defaults:std::map<std::string,float>{};}
bool SpawnMenuProfile::activateButton(const std::string& action,std::map<std::string,float>& values) const {
    if(!impl_)return false;
    for(const auto& i:impl_->items)if(i.action==action&&!i.clickActions.empty()) {
        if(std::any_of(i.conditions.begin(),i.conditions.end(),[&](const Number& n){return n.value(values)==0;}))return false;
        for(const auto& a:i.clickActions){demand(a.function.empty(),"Button function requires its normal action consumer");values[a.target.binding]=a.value.value(values);}
        return true;
    }
    return false;
}
void SpawnMenuProfile::updateNumbers(std::map<std::string,float>& values,float seconds,
    const std::function<void(const std::string&)>& function) const {
    demand(std::isfinite(seconds)&&seconds>=0,"Invalid menu update interval");if(!impl_)return;
    for(const auto& update:impl_->updates) {
        if(std::any_of(update.conditions.begin(),update.conditions.end(),[&](const Number& n){return n.value(values)==0;}))continue;
        if(update.fade) {
            const auto key=update.fadeState;
            if(update.fadeGo.value(values)==0){values[key+"/active"]=0;values[key+"/time"]=0;continue;}
            if(values[key+"/active"]==0) {
                const float delta=update.fadeEnd.value(values)-update.fadeValue.value(values);
                const float first=delta*update.fadePercentage.value(values),second=delta-first;
                // Original computes even the unused zero-duration division.
                values[key+"/first"]=first/update.fadeStartTime.value(values);
                values[key+"/second"]=second/update.fadeEndTime.value(values);
                values[key+"/delay"]=update.fadeDelay.value(values);values[key+"/active"]=1;
            }
            auto& delay=values[key+"/delay"];
            if(double(delay)>0.01){delay-=seconds;continue;}
            auto& time=values[key+"/time"];time+=seconds;
            const float first=update.fadeStartTime.value(values),last=update.fadeEndTime.value(values);
            if(time>=first+last) {values[update.fadeValue.binding]=update.fadeEnd.value(values);values[update.fadeGo.binding]=0;}
            else {values[update.fadeValue.binding]=update.fadeValue.value(values)+seconds*values[key+(time<first?"/first":"/second")];continue;}
        }
        if(update.timeout){float current=update.current.value(values);bool fire;
            if(update.inclusiveTimeout){current+=seconds;fire=current>=update.limit.value(values);if(fire)current=0;}
            else fire=advanceRadioMenuTimeout(current,update.limit.value(values),seconds);
            values[update.current.binding]=current;if(!fire)continue;}
        for(const auto& action:update.actions)if(!action.function.empty()){demand(bool(function),"Missing menu function consumer");function(action.function);}
        else values[action.target.binding]=action.value.value(values);
    }
}
SpawnMenuProfile SpawnMenuProfile::load(Vfs& v){return fromMenu(v.read("menu/ingame"));}
SpawnMenuFrame SpawnMenuProfile::paint(const SpawnMenuView& state) const {
    SpawnMenuFrame out;if(!impl_)return out;
    auto vars=state.numbers;vars["Kit/ShowKit"]=state.shown?float(state.team):0;vars["Kit/IsAlive"]=state.alive;vars["ChangeTeam/ShowChangeTeam"]=state.includeTeamSelection;
    if(!vars.count("Kit/SelectedKit"))vars["Kit/SelectedKit"]=-1;
    // Original row enter/leave actions only change their MouseOver binding.
    static const char* hoverNames[]={"Scout","Assault","AT","Medic","Engineer"};
    if(state.includeKitPanel)for(const auto& i:impl_->items)if(i.selectedKit>=0&&i.selectedKit<5) {
        SpawnMenuButton b{i.action,i.hit,i.selectedKit,-1,{}};const auto name=std::string("Kit/MouseOver/MouseOver")+hoverNames[i.selectedKit];if(!vars.count(name))vars[name]=b.contains(state.mouseX,state.mouseY);
    }
    for(const auto& i:impl_->items) {
        if((i.spawnPanel&&!state.includeKitPanel&&i.draw.rectangle[1]<550)||(!state.includeScoreboard&&i.scoreboard))continue;
        if(std::any_of(i.conditions.begin(),i.conditions.end(),[&](const Number& n){return n.value(vars)==0;}))continue;
        if(i.eventOnly){
            SpawnMenuButton button{i.action,i.hit,i.selectedKit,i.selectedTeam,{}};
            if(i.selectedKit>=0)button.numericWrites["Kit/SelectedKit"]=float(i.selectedKit);
            out.buttons.push_back(std::move(button));continue;
        }
        auto d=i.draw;d.textOutline=std::trunc(i.outlineType.value(vars))!=0;for(unsigned c=0;c<4;++c)d.rgba[c]=i.color[c].value(vars);
        if(i.bfText&&!d.textOutline)d.rectangle[1]+=1; // BfTextNode0x6061f8..6228.
        for(const auto& xy:i.offsets){d.rectangle[0]+=xy[0].value(vars);d.rectangle[1]+=xy[1].value(vars);}
        if(d.clip)for(size_t j=0;j<i.clipOffsetCount;++j){
            (*d.clip)[0]+=i.offsets[j][0].value(vars);(*d.clip)[1]+=i.offsets[j][1].value(vars);
        }
        if(!i.listBinding.empty()) {
            const auto found=state.lists.find(i.listBinding);if(found==state.lists.end())continue;
            const auto& list=found->second;
            d.rectangle[0]+=list.horizontalOffset;
            if(d.clip)(*d.clip)[0]+=list.horizontalOffset;
            const auto rows=std::min(list.rows.size(),list.visibleRows);
            for(size_t column=0;column<list.columns.size();++column)for(size_t row=0;row<rows;++row){
                const float baseline=d.rectangle[1]+float(row+list.firstBaselineRows)*i.rowHeight;
                // BfNewListBoxNode paints each row's own background once,
                // immediately before it paints the first column of that row.
                if(column==0){
                    const auto bg=list.backgrounds.find(row);
                    if(bg!=list.backgrounds.end()){
                        auto fill=d;const auto& b=bg->second;
                        fill.rectangle={d.rectangle[0]+b.x,baseline+b.y,d.rectangle[2]+b.widthAdjustment,b.height};
                        for(unsigned c=0;c<4;++c)fill.rgba[c]*=b.rgba[c];
                        out.draws.push_back(std::move(fill));
                    }
                }
                if(baseline>d.rectangle[1]+d.rectangle[3]-i.rowHeight)break;
                if(column>=list.rows[row].size())continue;const auto& cell=list.rows[row][column];
                if(cell.text.empty()&&cell.picture.empty())continue;auto cellDraw=d;
                for(unsigned c=0;c<4;++c)cellDraw.rgba[c]*=cell.rgba[c];
                if(!cell.picture.empty()) {cellDraw.texture=cell.picture;cellDraw.rectangle={d.rectangle[0]+10+cell.pictureRect[0],baseline-cell.pictureRect[1],cell.pictureRect[2],cell.pictureRect[3]};}
                else {cellDraw.kind=SpawnMenuDraw::Kind::Text;cellDraw.text=cell.text;cellDraw.style=list.chat?"BfChatListBox":"BfListBox";cellDraw.textOutline=list.outline;
                    const float end=column+1<list.columns.size()?list.columns[column+1]:d.rectangle[2];
                    cellDraw.rectangle={d.rectangle[0]+10+list.columns[column],baseline+list.textY,std::max(0.f,end-list.columns[column]-10),i.rowHeight};}
                out.draws.push_back(std::move(cellDraw));
            }
            continue;
        }
        if(i.occupiedIndex>=0) {
            const auto state=vars.find(i.occupiedBinding+"/"+std::to_string(i.occupiedIndex));
            const int index=state==vars.end()?0:int(state->second);
            if(index<0||index>=int(occupiedPictures.size()))continue;
            d.texture=occupiedPictures[size_t(index)];
        }
        if(i.selectButton) {
            bool selected=false;
            if(i.selectHasValue){const float value=i.selectValue.value(vars);
                demand(std::isfinite(value)&&double(value)>=-2147483648.0&&double(value)<2147483648.0,"Select-button index outside original fctiwz range");
                selected=int(std::trunc(value))==i.selectIndex;
            }
            SpawnMenuButton button{selected?std::string():i.action,i.hit,i.selectedKit,-1,{}};button.strictHit=true;
            for(const auto& xy:i.offsets){button.rectangle[0]+=xy[0].value(vars);button.rectangle[1]+=xy[1].value(vars);}
            if(!selected&&i.selectHasValue&&!i.selectValue.binding.empty())button.numericWrites[i.selectValue.binding]=float(i.selectIndex);
            out.buttons.push_back(button);
            if(selected)d.texture=i.clicked;
            else if(button.contains(state.mouseX,state.mouseY))d.texture=i.hover;
        }else if(!i.action.empty()) {SpawnMenuButton button{i.action,i.hit,-1,-1,{}};out.buttons.push_back(button);if(button.contains(state.mouseX,state.mouseY))d.texture=i.hover;}
        const auto value=state.strings.find(i.text.binding);
        const auto text=value!=state.strings.end()?value->second:i.text.fallback;
        if(i.variablePicture&&text.empty())continue; // No authored picture, not an untextured UI quad.
        if(d.kind==SpawnMenuDraw::Kind::Text){d.text=i.text.numeric?std::to_string(int(i.text.number.value(vars))):text;d.localized=i.text.localized;}
        else if(!i.text.binding.empty()||!i.text.fallback.empty())d.texture=text;
        if(i.scroll){
            const float maximum=i.maximum.value(vars),value=i.amount.value(vars),maintain=i.scrollMaintain.value(vars);
            if(d.texture.empty()||!(maximum>0)||i.scrollSize==0)continue;
            const auto rect=d.rectangle;
            // 0x600468..490: single divisions, fmadds then fnmsubs.
            const float first=std::fma(-value,rect[3]/maximum,rect[1]);
            d.rectangle[1]=-std::fma(2.f,value/10.f,-first);
            float size=float(i.scrollSize);
            if(maintain>0){
                size=std::fma(2.8f,maintain-value,32.f);
                if(i.scrollFromBottom&&size<0)size=0;
                if(!i.scrollVariableSize.binding.empty())vars[i.scrollVariableSize.binding]=size;
            }
            const float top=float(i.scrollOffset)+rect[1];
            std::array<float,4> clip{rect[0],i.scrollFromBottom?size+top:top,rect[2],0};
            clip[3]=i.scrollFromBottom?(float(i.scrollSize)+rect[1])-clip[1]:size-float(i.scrollOffset);
            if(clip[2]<=0||clip[3]<=0)continue;
            d.clip=clip; // onPaint supplies its own clip; incoming clip is unused.
        }
        if(i.fill) {
            const float maximum=i.maximum.value(vars),size=i.barSize.value(vars);
            if(!(maximum>0&&size>0))continue;
            // 0x5ff71c / 0x5fffb0: amount * (authored size / maximum),
            // with no gameplay clamping. The original rectangle clip intersects
            // the full picture; cropping UV here preserves that artwork scale.
            out.draws.push_back(d);auto full=d;
            const auto found=state.strings.find(i.fullPicture.binding);full.texture=found==state.strings.end()?i.fullPicture.fallback:found->second;
            const float extent=i.amount.value(vars)*(size/maximum);
            const auto r=d.rectangle;
            if(i.horizontal){full.rectangle[2]=std::clamp(extent,0.f,r[2]);full.uv[2]=full.rectangle[2]/r[2];}
            else {const float y=i.fillOrder?(r[1]+size)-extent:(r[1]+r[3])-size;const float top=std::max(r[1],y),bottom=std::min(r[1]+r[3],y+extent);full.rectangle[1]=top;full.rectangle[3]=std::max(0.f,bottom-top);full.uv[1]=(top-r[1])/r[3];full.uv[3]=(bottom-r[1])/r[3];}
            if(full.rectangle[2]>0&&full.rectangle[3]>0)out.draws.push_back(std::move(full));continue;
        }
        if(!i.rotations.empty()) {
            demand(d.kind==SpawnMenuDraw::Kind::Texture,"Text rotation needs per-glyph PaintData");
            const auto r=d.rectangle;std::array<std::array<float,2>,4> points={{{r[0],r[1]},{r[0]+r[2],r[1]},{r[0]+r[2],r[1]+r[3]},{r[0],r[1]+r[3]}}};
            // Each EffectPipe applies its inner effect then forwards outward.
            for(auto it=i.rotations.rbegin();it!=i.rotations.rend();++it){
                float x=0,y=0;
                if(it->fixed){x=it->x.value(vars);y=it->y.value(vars);}
                else {for(const auto& p:points){x+=p[0];y+=p[1];}x*=.25f;y*=.25f;}
                // Ordinary EffectNode initializes its EffectPipe time to1
                // (0x5189f4/0x518a0c). Timed transitional effects are distinct.
                const float angle=std::fma(it->speed.value(vars),1.f,it->angle.value(vars));
                const float c=float(std::cos(double(angle))),s=float(std::sin(double(angle)));
                for(auto& p:points){const float dx=p[0]-x,dy=p[1]-y;p={std::fma(c,dx,s*dy)+x,std::fma(-s,dx,c*dy)+y};}
            }
            d.corners=points;
        }
        out.draws.push_back(std::move(d));
    }return out;
}
std::vector<std::string> SpawnMenuProfile::textures() const {
    std::set<std::string> names;if(impl_)for(const auto& i:impl_->items){if(!i.draw.texture.empty())names.insert(i.draw.texture);if(!i.hover.empty())names.insert(i.hover);if(!i.clicked.empty())names.insert(i.clicked);if(i.draw.kind==SpawnMenuDraw::Kind::Texture&&!i.text.fallback.empty())names.insert(i.text.fallback);if(i.fill&&!i.fullPicture.fallback.empty())names.insert(i.fullPicture.fallback);if(i.occupiedIndex>=0)names.insert(occupiedPictures.begin(),occupiedPictures.end());}
    return {names.begin(),names.end()};
}
std::vector<std::string> SpawnMenuProfile::fonts() const {
    std::set<std::string> names;if(impl_)for(const auto& i:impl_->items)if(!i.draw.font.empty())names.insert(i.draw.font);return {names.begin(),names.end()};
}
std::string SpawnMenuProfile::textureAsset(Vfs& v,const std::string& name,const std::string& levelPrefix,bool required) {
    if(name.empty())return {};
    const auto path=canonical("menu/texture/"+name);
    // Ref2System::pictureHandle0x33ea9c -> menu::Texture::load0x341ddc
    // uses the same TextureManager +0xc loader as meshes and terrain.
    return LevelTexturePaths(v,levelPrefix).resolveWithFallback(v,path,required);
}
}
