// SPDX-License-Identifier: GPL-3.0-or-later
#include "menu_font.hpp"
#include "game_profile.hpp"
#include "game_mods.hpp"
#include "binary.hpp"
#include "dds.hpp"
#include <sstream>
#include <cmath>

#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
std::string folded(std::string s) {for(auto& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;}
std::string narrow(const std::u32string& s){std::string out;for(auto c:s){demand(c<=255,"Non-byte menu lexicon identifier");out.push_back(char(c));}return out;}
float metric(std::istream& in){float f;demand(bool(in>>f)&&std::isfinite(f),"Invalid DIF metric");return f;}
uint32_t number(std::istream& in,uint32_t max){uint32_t n;demand(bool(in>>n)&&n<=max,"Invalid DIF integer");return n;}
}
Image decodeMenuTGA(const Bytes& b) {
    // Battlefield Vietnam ships some menu pictures named .tga in BF1942 as DDS (menu/Texture/Mouse_s2.dds).
    if(b.size()>=4&&b[0]=='D'&&b[1]=='D'&&b[2]=='S'&&b[3]==' ')return decodeDDS(b);
    Reader r{b};r.need(18);unsigned id=r.u8(),map=r.u8(),type=r.u8();
    auto first=r.u16(),count=r.u16();auto paletteBits=r.u8();r.skip(4);
    unsigned width=r.u16(),height=r.u16(),bits=r.u8(),descriptor=r.u8();
    demand(width&&height&&uint64_t(width)*height<=16777216,"Invalid menu TGA dimensions");
    demand(type==1||type==2||type==3||type==10,"Unsupported retail menu TGA type");
    demand((type==1&&map==1&&bits==8&&first==0&&count==256&&paletteBits==24)||
        (map==0&&((type==3&&bits==8)||((type==2||type==10)&&(bits==16||bits==24||bits==32)))),
        "Unsupported retail menu TGA pixel format");
    r.skip(id);
    std::array<std::array<uint8_t,4>,256> palette{};
    if(map)for(auto& p:palette){auto blue=r.u8(),green=r.u8(),red=r.u8();p={red,green,blue,255};}
    auto pixel=[&]()->std::array<uint8_t,4>{
        if(type==1)return palette[r.u8()];
        // TextureConverter::convert 0x227c94..0x227e60 duplicates L8 into
        // ARGB32, including alpha. The Mac backend rejects native L8.
        if(bits==8){auto l=r.u8();return {l,l,l,l};}
        if(bits==16){
            // TextureHandlerTarga::getFormat selects format 7 (D3DFMT_X1R5G5B5),
            // including for files whose descriptor declares one attribute bit.
            const uint16_t packed=r.u16();
            const auto channel=[packed](unsigned shift){
                return uint8_t((((packed>>shift)&31u)*255u+15u)/31u);
            };
            return {channel(10),channel(5),channel(0),255};
        }
        auto blue=r.u8(),green=r.u8(),red=r.u8();uint8_t alpha=bits==32?r.u8():255;return {red,green,blue,alpha};
    };
    Image out{width,height,Bytes(size_t(width)*height*4)};size_t written=0,total=size_t(width)*height;
    auto put=[&](const std::array<uint8_t,4>& p){
        demand(written<total,"Menu TGA packet exceeds image");size_t y=written/width,x=written%width;
        // 0x22c78c honors vertical origin for uncompressed images. The retail
        // compressed routine 0x22c928 writes consecutive rows regardless of it.
        if(type!=10&&!(descriptor&0x20))y=height-1-y;
        size_t dst=(y*width+x)*4;for(unsigned k=0;k<4;++k)out.rgba[dst+k]=p[k];++written;
    };
    while(written<total) {
        if(type!=10){put(pixel());continue;}
        auto packet=r.u8();unsigned length=(packet&127)+1;demand(length<=total-written,"Menu TGA packet exceeds image");
        if(packet&128){auto p=pixel();for(unsigned n=0;n<length;++n)put(p);}
        else for(unsigned n=0;n<length;++n)put(pixel());
    }
    return out;
}
MenuFont MenuFont::parseDIF(const std::string& text) {
    MenuFont out;std::istringstream in(text);std::string section;bool header=false,haveGlyphs=false;
    while(in>>section) {
        if(section=="header") {
            demand(!header,"Duplicate DIF header");header=true;out.version=number(in,2);demand(out.version>=1,"Invalid DIF version");
            in>>std::ws;std::getline(in,out.family);if(!out.family.empty()&&out.family.back()=='\r')out.family.pop_back();
            out.atlasWidth=number(in,65535);out.atlasHeight=out.version>1?number(in,65535):out.atlasWidth;out.height=metric(in);
            demand(out.atlasWidth&&out.atlasHeight&&out.height>0,"Invalid DIF dimensions");
        }else if(section=="glyphs") {
            demand(!haveGlyphs,"Duplicate DIF glyph section");haveGlyphs=true;unsigned n=number(in,65536);
            for(unsigned k=0;k<n;++k){char32_t code=number(in,65535);MenuFontGlyph g;g.left=metric(in);g.width=metric(in);g.right=metric(in);
                int baseline;demand(bool(in>>baseline),"Invalid DIF baseline");g.baseline=float(baseline);
                for(auto& v:g.pixels)v=uint16_t(number(in,65535));
                demand(g.pixels[2]>=g.pixels[0]&&g.pixels[3]>=g.pixels[1],"Invalid DIF glyph rectangle");
                g.height=float(g.pixels[3]-g.pixels[1]);out.glyphs[code]=g;
            }
        }else if(section=="kerning") {
            unsigned n=number(in,1048576);for(unsigned k=0;k<n;++k){char32_t a=number(in,65535),b=number(in,65535);out.kernings[{a,b}]=metric(in);}
        }else demand(false,"Unknown DIF section");
    }
    demand(header&&haveGlyphs&&!out.glyphs.empty(),"Incomplete DIF font");
    out.declaredAtlasWidth=out.atlasWidth;out.declaredAtlasHeight=out.atlasHeight;
    return out;
}
MenuFont MenuFont::load(Vfs& v,const std::string& name,const std::string& language) {
    auto file=canonical(name);if(file.rfind("font/",0)==0)file=file.substr(5);
    demand(file.size()>4&&file.substr(file.size()-4)==".dif","Menu font requires original DIF metrics");
    std::string path="font/"+canonical(language)+"/"+file;if(!v.contains(path))path="font/"+file;
    auto out=parseDIF(v.text(path));out.source=path;out.texture=path.substr(0,path.size()-4)+".tga";
    out.atlas=decodeMenuTGA(v.read(out.texture));
    // Retail standard6 declares 256x256 but ships a 256x72 atlas. charPaint
    // reads loaded texture dimensions; authored UV endpoints may exceed them.
    out.atlasWidth=out.atlas.width;out.atlasHeight=out.atlas.height;return out;
}
const MenuFontGlyph* MenuFont::findGlyph(char32_t code) const {
    const auto it=glyphs.find(code);
    return it==glyphs.end()?nullptr:&it->second;
}
float MenuFont::characterWidth(char32_t code) const {
    const auto* metrics=findGlyph(code);
    // The single-character width call has no initialized metric on a miss.
    return metrics?metrics->advance():0.f;
}
const MenuFontGlyph& MenuFont::glyph(char32_t code) const {
    auto i=glyphs.find(code);demand(i!=glyphs.end(),("Original menu font lacks requested glyph "+std::to_string(uint32_t(code))).c_str());return i->second;
}
float MenuFont::kerning(char32_t a,char32_t b) const {auto i=kernings.find({a,b});return i==kernings.end()?0:i->second;}
float MenuFont::lineWidth(const std::u32string& text) const {
    float w=0;for(auto c:text){if(!c||c=='\n')break;if(c!='\r')w+=characterWidth(c);}return w;
}
MenuTextAlignment menuTextAlignment(const std::string& originalStyle) {
    if(originalStyle=="BfCenterStyle")return MenuTextAlignment::WordCenter;
    if(originalStyle=="BfOutlineStyle")return MenuTextAlignment::OutlineCenter;
    if(originalStyle=="Style")return MenuTextAlignment::Left;
    if(originalStyle=="CenterAlignedStyle")return MenuTextAlignment::Center;
    if(originalStyle=="RightAlignedStyle")return MenuTextAlignment::Right;
    // BfLeftOutlineStyle605b98 has the same left-aligned word wrapping,
    // font-height first baseline and1.5 line step as BfStyle; BfTextNode
    // supplies its separate foreground/outline passes.
    if(originalStyle=="BfStyle"||originalStyle=="BfLeftOutlineStyle")return MenuTextAlignment::BfStyle;
    if(originalStyle=="BfListBox")return MenuTextAlignment::List;
    if(originalStyle=="BfChatListBox")return MenuTextAlignment::ListChat;
    demand(originalStyle=="BfStyle2",("Unsupported original menu text style: "+originalStyle).c_str());return MenuTextAlignment::BfStyle2;
}
std::array<std::array<float,2>,8> menuTextOutlineOffsets(float ratio) {
    demand(std::isfinite(ratio)&&ratio>0,"Invalid original font resolution ratio");const float d=1.f/ratio;
    // Colored pass precedes these with depth-.33; black passes use-.55.
    // A renderer without the original depth test must preserve that visible
    // foreground priority separately. The x coordinate is intentionally not
    // restored before the two y-only writes at0x606310..635c.
    return {{{-d,0},{d,0},{d,-d},{d,d},{d,d},{d,-d},{-d,d},{-d,-d}}};
}
std::array<std::array<float,2>,8> menuChatOutlineOffsets(float resolution) {
    demand(std::isfinite(resolution)&&resolution>0,"Invalid original chat resolution");const float d=800.f/resolution;
    // BfNewListBoxNode::onPaint0x5f80a4..5f8450, not BfTextNode.
    return {{{d,d},{d,0},{d,-d},{0,-d},{-d,-d},{-d,0},{-d,d},{0,d}}};
}
std::string menuUTF8(const std::u32string& units) {
    std::string out;
    for(size_t i=0;i<units.size();++i){uint32_t c=units[i];demand(c<=0x10ffff,"Invalid menu Unicode value");
        if(c>=0xd800&&c<=0xdbff&&i+1<units.size()&&units[i+1]>=0xdc00&&units[i+1]<=0xdfff)
            c=0x10000+((c-0xd800)<<10)+(units[++i]-0xdc00);
        if(c<0x80)out.push_back(char(c));
        else if(c<0x800){out.push_back(char(0xc0|(c>>6)));out.push_back(char(0x80|(c&63)));}
        else if(c<0x10000){out.push_back(char(0xe0|(c>>12)));out.push_back(char(0x80|((c>>6)&63)));out.push_back(char(0x80|(c&63)));}
        else {out.push_back(char(0xf0|(c>>18)));out.push_back(char(0x80|((c>>12)&63)));out.push_back(char(0x80|((c>>6)&63)));out.push_back(char(0x80|(c&63)));}
    }
    return out;
}
std::u32string menuUTF32(const std::string& text) {
    std::u32string out;
    for(size_t i=0;i<text.size();){uint32_t c=uint8_t(text[i++]),minimum=0;unsigned n=0;
        if(c>=0xc2&&c<=0xdf){c&=31;n=1;minimum=0x80;}
        else if(c>=0xe0&&c<=0xef){c&=15;n=2;minimum=0x800;}
        else if(c>=0xf0&&c<=0xf4){c&=7;n=3;minimum=0x10000;}
        else demand(c<0x80,"Invalid menu UTF8 leading byte");
        demand(n<=text.size()-i,"Truncated menu UTF8 sequence");
        while(n--){uint32_t next=uint8_t(text[i++]);demand((next&0xc0)==0x80,"Invalid menu UTF8 continuation");c=(c<<6)|(next&63);}
        demand(c>=minimum&&c<=0x10ffff,"Invalid menu UTF8 code point");
        if(c>=0x10000){c-=0x10000;out.push_back(0xd800+(c>>10));out.push_back(0xdc00+(c&1023));}
        else out.push_back(c);
    }
    return out;
}
std::string menuByteStringUTF8(const std::string& text) {
    // BfMenu::stringToWideString0x53ebe0 -> mbstowcs0x795574 ->
    // __mbtowc_noconv0x7954bc. lbz/stw widens one unsigned byte; NUL ends it.
    std::u32string wide;wide.reserve(text.size());
    for(unsigned char byte:text){if(!byte)break;wide.push_back(byte);}
    return menuUTF8(wide);
}
std::vector<MenuGlyphQuad> MenuFont::layout(const std::u32string& text,MenuFontRect box,MenuTextAlignment alignment) const {
    demand(std::isfinite(box.x)&&std::isfinite(box.y)&&std::isfinite(box.width)&&std::isfinite(box.height),"Invalid menu text rectangle");
    std::vector<MenuGlyphQuad> out;float x=box.x,y=box.y+height;size_t line=0;
    auto emit=[&](char32_t c,const MenuFontGlyph& g){
        if(c!=' '){MenuGlyphQuad q;q.character=c;q.rectangle={x,y-g.baseline,g.width,g.height};
            q.uv={float(g.pixels[0])/atlasWidth,float(g.pixels[1])/atlasHeight,float(g.pixels[2])/atlasWidth,float(g.pixels[3])/atlasHeight};out.push_back(q);}
    };
    MenuFontGlyph retained{};
    auto paint=[&](char32_t c){
        const auto* g=findGlyph(c);
        if(g)retained=*g;
        x+=retained.left;
        if(g)emit(c,retained);
        x+=retained.width+retained.right;
        return g!=nullptr;
    };
    auto null=text.find(U'\0');const size_t length=null==std::u32string::npos?text.size():null;
    if(alignment==MenuTextAlignment::WordCenter){
        // BfCenterStyle::onPaint 0x604e58..0x60525c. Its separate word
        // lookahead deliberately retains the final glyph advance, not the
        // space advance. Preserve that original quirk and float ordering.
        float width=0,lastLookaheadAdvance=0;MenuFontGlyph retainedMain{};bool wrap=false;
        size_t stop=std::u32string::npos;
        for(size_t k=0;;++k){const auto c=k<length?text[k]:U'\0';
            if(!c||c=='\n'||wrap){
                wrap=false;x=std::fma(.5f,box.width-width,box.x);
                for(size_t n=line;n<k;++n){
                    if(n==stop){k=stop;stop=std::u32string::npos;break;}
                    if(text[n]!='\r'&&text[n]!='\n'){
                        // charMetrics leaves its output unchanged on a miss;
                        // charPaint then returns false and ends this style.
                        auto found=glyphs.find(text[n]);if(found==glyphs.end())return out;
                        retainedMain=found->second;paint(text[n]);
                    }
                }
                if(!c)break;
                line=k;y+=height*1.5f;width=0;
            }else if(c!='\r'){
                if(c==' '){float ahead=width;
                    for(size_t n=k+1;n<length&&text[n]!='\n'&&text[n]!=' ';++n){
                        const auto found=glyphs.find(text[n]);
                        if(found!=glyphs.end())lastLookaheadAdvance=found->second.advance();
                        ahead+=lastLookaheadAdvance;
                    }
                    // Retail can read an unwritten lookahead metric when the
                    // first word is empty. Zero only that undefined advance;
                    // initialized metrics retain the original reuse behavior.
                    width+=lastLookaheadAdvance;
                    if(std::fma(.5f,box.width-ahead,box.x)<box.x+1){
                        width-=lastLookaheadAdvance;stop=k;wrap=true;
                    }
                }else{
                    auto found=glyphs.find(c);if(found!=glyphs.end())retainedMain=found->second;
                    width+=retainedMain.advance();
                }
            }
        }
    }else if(alignment==MenuTextAlignment::Center||alignment==MenuTextAlignment::OutlineCenter){
        while(line<length) {auto end=text.find(U'\n',line);if(end==std::u32string::npos||end>length)end=length;
            float width=0;for(auto k=line;k<end;++k)if(text[k]!='\r'){
                if(const auto* g=findGlyph(text[k]))retained=*g;
                width+=retained.advance();
            }
            x=std::fma(.5f,box.width-width,box.x);
            for(auto k=line;k<end;++k)if(text[k]!='\r'&&!paint(text[k]))return out;
            if(end==length)break;y+=height*(alignment==MenuTextAlignment::OutlineCenter?1.5f:1.f);line=end+1;
        }
    }else if(alignment==MenuTextAlignment::Right){
        // This original style traverses the string backwards, including
        // line breaks; it is not a left-to-right run shifted by its width.
        x=box.x+box.width;
        for(size_t k=length;k>0;){auto c=text[--k];
            if(c=='\r'){x=box.x+box.width;continue;}
            if(c=='\n'){y+=height;if(y>=box.y+box.height)break;continue;}
            const auto* g=findGlyph(c);if(!g)return out;
            x-=g->width+g->right;emit(c,*g);x-=g->left;
            if(x<box.x){x=box.x+box.width;y+=height;if(y>=box.y+box.height)break;}
        }
    }else if(alignment==MenuTextAlignment::BfStyle2||alignment==MenuTextAlignment::BfStyle){
        // BfStyle0x604a74 uses1.5, BfStyle2 uses1.25. Both first baselines
        // use the font height returned by System::fontHeight, not box width
        // (the decompiler incorrectly reuses that floating-point register).
        const float step=height*(alignment==MenuTextAlignment::BfStyle?1.5f:1.25f);MenuFontGlyph lookaheadMetrics{};
        for(size_t k=0;k<length;++k){auto c=text[k];
            if(c==' '){float ahead=x;bool wrap=false;
                for(size_t n=k+1;n<length;++n){auto next=text[n];auto found=glyphs.find(next);
                    if(found!=glyphs.end())lookaheadMetrics=found->second;
                    ahead+=lookaheadMetrics.left;ahead+=lookaheadMetrics.width+lookaheadMetrics.right;
                    if(ahead>=box.x+box.width){x=box.x;y+=step;wrap=true;break;}
                    if(next=='\r'||next=='\n'||next==' ')break;
                }
                if(wrap){if(y>=box.y+box.height)break;continue;}
            }
            if(c=='\r'||c=='\n'){x=box.x;y+=step;if(y>=box.y+box.height)break;continue;}
            if(!paint(c))return out;
            if(x>=box.x+box.width){x=box.x;y+=step;if(y>=box.y+box.height)break;}
        }
    }else if(alignment==MenuTextAlignment::List||alignment==MenuTextAlignment::ListChat){
        // BfNewListBoxNode keeps advancing after charPaint(false), using the
        // previous metrics when charMetrics leaves its output untouched.
        y=box.y;
        for(auto c:text){if(!c)break;paint(c);if(alignment==MenuTextAlignment::ListChat)x+=1;
            if(x>box.x+box.width)break;}
    }else for(auto c:text){
        if(!c)break;
        if(c=='\r'){x=box.x;continue;}
        if(c=='\n'){y+=height;if(y>=box.y+box.height)break;continue;}
        if(!paint(c))return out;
        if(x>=box.x+box.width){x=box.x;y+=height;if(y>=box.y+box.height)break;}
    }
    return out;
}
MenuLexicon MenuLexicon::load(Vfs& v,const std::string& language) {
    auto read=[&](const std::filesystem::path& path){
        std::ifstream in(path,std::ios::binary);demand(bool(in),"Cannot read retail menu lexicon");
        in.seekg(0,std::ios::end);auto size=in.tellg();demand(size>=0&&size<=16777216,"Invalid menu lexicon size");
        in.seekg(0);Bytes bytes(static_cast<size_t>(size));in.read(reinterpret_cast<char*>(bytes.data()),size);
        demand(bool(in),"Truncated menu lexicon file");return parse(bytes,language);
    };
    if(v.originalSearchRoots().size()>1){
        MenuLexicon result;bool loaded=false;
        // addModPath loads each declared lexicon with append priority.
        // Locale::getWideLocale stops at the first lexicon containing the key.
        for(const auto& path:v.originalLexiconFiles()){
            auto next=read(path);
            if(!loaded){result=std::move(next);loaded=true;}
            else {result.strings_.insert(next.strings_.begin(),next.strings_.end());result.rowCount+=next.rowCount-1;}
        }
        demand(loaded,"Cannot read active mod dependency lexicons");return result;
    }
    auto path=std::filesystem::path(v.source(bf::gamePath("game/init/menu.con")));
    while(!path.empty()&&canonical(path.filename().string())!="archives"){
        auto parent=path.parent_path();if(parent==path)break;path=parent;
    }
    demand(canonical(path.filename().string())=="archives","Cannot locate retail menu lexicon");
    return read(gameModFile(path.parent_path(),"lexiconAll.dat"));
}

MenuLexicon MenuLexicon::parse(const Bytes& b,const std::string& requested) {
    Reader r{b};MenuLexicon out;out.rowCount=r.count(100000);out.columnCount=r.count(256);
    demand(out.rowCount&&out.columnCount,"Empty menu lexicon");
    auto cell=[&]{std::u32string s;for(;;){auto c=r.u16();if(!c)break;demand(s.size()<16384,"Menu lexicon cell too long");s.push_back(c);}return s;};
    int selected=-1;
    for(uint32_t col=0;col<out.columnCount;++col){auto language=narrow(cell());if(selected<0&&folded(language)==folded(requested)){selected=int(col);out.language=language;}}
    demand(selected>0,"Requested menu lexicon language unavailable");
    for(uint32_t row=1;row<out.rowCount;++row){std::string key;std::u32string value;
        for(uint32_t col=0;col<out.columnCount;++col){auto s=cell();if(col==0)key=narrow(s);if(int(col)==selected)value=std::move(s);}
        // Original bucket search returns the first case-insensitive match.
        out.strings_.emplace(folded(key),std::move(value));
    }
    return out;
}
const std::u32string* MenuLexicon::find(const std::string& key) const {auto i=strings_.find(folded(key));return i==strings_.end()?nullptr:&i->second;}
std::u32string MenuLexicon::at(const std::string& key) const {
    if(auto p=find(key))return *p;
    // Locale::getWideLocale0x392eb0 calls asciiToUnicode0x392bf0 on a miss.
    // Its verified 256-entry table0x925918 widens unsigned bytes unchanged;
    // it neither rejects literal map labels nor interprets them as UTF8.
    std::u32string result;result.reserve(key.size());
    for(unsigned char byte:key)result.push_back(byte);
    return result;
}
}
