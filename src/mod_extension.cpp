// SPDX-License-Identifier: GPL-3.0-or-later
#include "mod_extension.hpp"
#include <JavaScriptCore/JavaScript.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>

// Exported by the macOS JavaScriptCore C framework. Refuse to instantiate a
// module if this OS cannot interrupt a runaway callback.
extern "C" void JSContextGroupSetExecutionTimeLimit(JSContextGroupRef,double,
    bool (*)(JSContextRef,void*),void*) __attribute__((weak_import));

namespace bf {
namespace {
namespace fs=std::filesystem;
constexpr size_t maxModules=8,maxCommands=256,maxFields=48;
const std::set<std::string> hooks={"botAircraftRoute","skyEffects","waterSurface","aircraftWash","aircraftAction","hudDraw","weaponLockCues","aircraftHud","vehicleForces","vehiclePresentation","vehicleStep","itemDeploy","projectileSpawn","projectileImpact","equipmentTemplates","weaponLock"};

struct JsString {
    JSStringRef value;
    explicit JsString(const std::string& text):value(JSStringCreateWithUTF8CString(text.c_str())){}
    ~JsString(){JSStringRelease(value);}
    JsString(const JsString&)=delete;
};
std::string utf8(JSStringRef text,size_t limit){
    const auto size=JSStringGetMaximumUTF8CStringSize(text);
    if(size>4*limit+1)throw std::runtime_error("text exceeds API limit");
    std::string out(size,'\0');
    const size_t used=JSStringGetUTF8CString(text,out.data(),out.size());
    if(!used||used-1>limit)throw std::runtime_error("invalid or oversized UTF-8 string");
    out.resize(used-1);
    if(out.find('\0')!=out.npos)throw std::runtime_error("embedded NUL in API string");
    return out;
}
std::string valueText(JSContextRef ctx,JSValueRef value,size_t limit){
    JSValueRef exception=nullptr;
    auto string=JSValueToStringCopy(ctx,value,&exception);
    if(!string||exception)throw std::runtime_error("invalid JavaScript string");
    try{auto result=utf8(string,limit);JSStringRelease(string);return result;}
    catch(...){JSStringRelease(string);throw;}
}
void check(JSContextRef ctx,JSValueRef exception){
    if(exception){
        std::string message="JavaScript exception or time limit exceeded";
        if(JSValueIsString(ctx,exception))message=valueText(ctx,exception,1024);
        else if(JSValueIsObject(ctx,exception)){
            JsString key("message");JSValueRef nested=nullptr;
            auto value=JSObjectGetProperty(ctx,JSValueToObject(ctx,exception,nullptr),key.value,&nested);
            if(!nested&&value&&JSValueIsString(ctx,value))message=valueText(ctx,value,1024);
        }
        throw std::runtime_error(message);
    }
}
JSValueRef get(JSContextRef ctx,JSObjectRef object,const std::string& key){
    JsString name(key);JSValueRef exception=nullptr;
    auto value=JSObjectGetProperty(ctx,object,name.value,&exception);
    check(ctx,exception);return value;
}
struct Names {
    JSPropertyNameArrayRef list;
    Names(JSContextRef ctx,JSObjectRef object):list(JSObjectCopyPropertyNames(ctx,object)){}
    ~Names(){JSPropertyNameArrayRelease(list);}
};
struct Protected {
    JSContextRef ctx;JSValueRef value;
    Protected(JSContextRef ctx,JSValueRef value):ctx(ctx),value(value){JSValueProtect(ctx,value);}
    ~Protected(){JSValueUnprotect(ctx,value);}
};
bool safeFilename(const std::string& name){
    return name.size()>3&&name.size()<80&&name.substr(name.size()-3)==".js"&&
        name.find("..")==name.npos&&name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.")==name.npos;
}
std::string readBounded(const fs::path& path,size_t limit,bool text=true){
    if(!fs::is_regular_file(fs::symlink_status(path)))throw std::runtime_error("expected a local regular file: "+path.string());
    std::ifstream stream(path,std::ios::binary);
    if(!stream)throw std::runtime_error("cannot open "+path.string());
    std::string source(limit+1,'\0');
    stream.read(source.data(),static_cast<std::streamsize>(source.size()));
    const auto length=static_cast<size_t>(stream.gcount());
    if(stream.bad()||length>limit)throw std::runtime_error("unreadable or oversized file: "+path.string());
    source.resize(length);
    if(text&&source.find('\0')!=source.npos)throw std::runtime_error("embedded NUL in "+path.string());
    return source;
}

struct Module {
    std::string name;
    JSContextGroupRef group=JSContextGroupCreate();
    JSGlobalContextRef ctx=JSGlobalContextCreateInGroup(group,nullptr);
    std::map<std::string,JSObjectRef> functions;
    bool active=true;
    ~Module(){for(auto& pair:functions)JSValueUnprotect(ctx,pair.second);JSGlobalContextRelease(ctx);JSContextGroupRelease(group);}
    void load(const fs::path& file){
        name=file.filename().string();
        JSContextGroupSetExecutionTimeLimit(group,0.05,nullptr,nullptr);
        JsString source(readBounded(file,128*1024)),url(name);
        JSValueRef exception=nullptr;
        auto exports=JSEvaluateScript(ctx,source.value,nullptr,url.value,1,&exception);check(ctx,exception);
        if(!exports||!JSValueIsObject(ctx,exports))throw std::runtime_error("module must evaluate to an object of hook functions");
        Protected hold(ctx,exports);
        auto object=JSValueToObject(ctx,exports,nullptr);
        Names keys(ctx,object);
        const auto count=JSPropertyNameArrayGetCount(keys.list);
        if(!count||count>hooks.size())throw std::runtime_error("invalid number of exported hooks");
        for(size_t i=0;i<count;++i){
            const auto hook=utf8(JSPropertyNameArrayGetNameAtIndex(keys.list,i),64);
            if(!hooks.count(hook))throw std::runtime_error("unknown API v1 hook "+hook);
            auto value=get(ctx,object,hook);
            auto function=JSValueIsObject(ctx,value)?JSValueToObject(ctx,value,nullptr):nullptr;
            if(!function||!JSObjectIsFunction(ctx,function))throw std::runtime_error("expected a function for "+hook);
            functions.emplace(hook,function);JSValueProtect(ctx,function);
        }
    }
    std::vector<ModExtensionEvent> call(JSObjectRef function,const ModExtensionEvent& event){
        auto input=JSObjectMake(ctx,nullptr,nullptr);Protected holdInput(ctx,input);
        JSObjectSetPrototype(ctx,input,JSValueMakeNull(ctx));
        auto put=[&](const std::string& key,JSValueRef value){
            JsString name(key);JSValueRef exception=nullptr;
            JSObjectSetProperty(ctx,input,name.value,value,kJSPropertyAttributeReadOnly,&exception);check(ctx,exception);
        };
        for(const auto& [key,value]:event.numbers){
            if(!std::isfinite(value))throw std::runtime_error("nonfinite event field "+key);
            put(key,JSValueMakeNumber(ctx,value));
        }
        for(const auto& [key,value]:event.strings){JsString text(value);put(key,JSValueMakeString(ctx,text.value));}
        const JSValueRef arg=input;
        JSValueRef exception=nullptr;
        auto result=JSObjectCallAsFunction(ctx,function,nullptr,1,&arg,&exception);check(ctx,exception);
        if(!result||!JSValueIsArray(ctx,result))throw std::runtime_error("hook must return a command array");
        Protected holdResult(ctx,result);
        auto array=JSValueToObject(ctx,result,nullptr);
        const double length=JSValueToNumber(ctx,get(ctx,array,"length"),nullptr);
        if(!(length>=0&&length<=maxCommands&&length==std::floor(length)))throw std::runtime_error("too many commands");
        std::vector<ModExtensionEvent> commands;
        for(unsigned i=0;i<static_cast<unsigned>(length);++i){
            auto entry=JSObjectGetPropertyAtIndex(ctx,array,i,&exception);check(ctx,exception);
            if(!entry||!JSValueIsObject(ctx,entry)||JSValueIsArray(ctx,entry))throw std::runtime_error("expected command record");
            auto record=JSValueToObject(ctx,entry,nullptr);
            Protected holdRecord(ctx,record);
            Names keys(ctx,record);
            const size_t count=JSPropertyNameArrayGetCount(keys.list);
            if(count>maxFields)throw std::runtime_error("too many command fields");
            ModExtensionEvent command;
            for(size_t k=0;k<count;++k){
                const auto key=utf8(JSPropertyNameArrayGetNameAtIndex(keys.list,k),64);
                const auto value=get(ctx,record,key);
                if(JSValueIsString(ctx,value))command.strings.emplace(key,valueText(ctx,value,256));
                else if(JSValueIsNumber(ctx,value)){
                    const double number=JSValueToNumber(ctx,value,nullptr);
                    if(!std::isfinite(number))throw std::runtime_error("nonfinite command field "+key);
                    command.numbers.emplace(key,number);
                }else throw std::runtime_error("command field must be a string or number: "+key);
            }
            if(!command.strings.count("op")||command.strings.at("op").empty())throw std::runtime_error("missing command op");
            commands.push_back(std::move(command));
        }
        return commands;
    }
};
}

struct ModExtensionRuntime::Impl {
    std::vector<fs::path> localArchives;
    std::vector<ModMusicTrack> vehiclePlaylist;
    std::vector<std::unique_ptr<Module>> modules;
    std::map<std::string,std::vector<uint8_t>> hudImages;
    std::vector<std::string> diagnostics;
    mutable std::mutex lock;
};
ModExtensionRuntime::ModExtensionRuntime():impl_(std::make_unique<Impl>()){}
ModExtensionRuntime::~ModExtensionRuntime()=default;
std::unique_ptr<ModExtensionRuntime> ModExtensionRuntime::load(const fs::path& mod,bool remoteSession){
    if(remoteSession)return {};
    const auto directory=mod/"openbf42",manifest=directory/"manifest";
    if(!fs::exists(fs::symlink_status(manifest)))return {};
    if(!fs::is_directory(fs::symlink_status(directory)))throw std::runtime_error("extension directory must be local: "+directory.string());
    if(!JSContextGroupSetExecutionTimeLimit)throw std::runtime_error("JavaScriptCore execution limits unavailable on this system");
    std::istringstream input(readBounded(manifest,4096));std::string line;
    std::set<std::string> filenames,imageHandles;
    auto result=std::unique_ptr<ModExtensionRuntime>(new ModExtensionRuntime);
    size_t number=0;bool version=false,playlistDeclared=false;
    while(std::getline(input,line)){
        ++number;std::istringstream fields(line);std::string key,value,extra;
        if(!(fields>>key)||key[0]=='#')continue;
        // A local album is an explicitly declared, flat directory. Use only
        // real audio files beside the manifest, never links or playlist URLs.
        if(version&&key=="optional-local-album"){
            if(playlistDeclared||!(fields>>value)||fields>>extra||value.size()>64||
               value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=value.npos)
                throw std::runtime_error("invalid optional album declaration");
            playlistDeclared=true;
            try{
                auto folder=directory/value;
                if(!fs::is_directory(fs::symlink_status(folder)))continue;
                auto& tracks=result->impl_->vehiclePlaylist;
                for(const auto& entry:fs::directory_iterator(folder)){
                    const auto& path=entry.path();
                    if(!fs::is_regular_file(entry.symlink_status()))continue;
                    auto ext=path.extension().string();
                    std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return std::tolower(c);});
                    if(ext!=".mp3"&&ext!=".wav")continue;
                    auto title=path.stem().string();
                    if(title.empty()||title[0]=='.'||title.size()>140||
                       std::any_of(title.begin(),title.end(),[](unsigned char c){return c<32||c==127;}))continue;
                    auto label=JSStringCreateWithUTF8CString(title.c_str());
                    if(!label)continue;
                    JSStringRelease(label);
                    tracks.push_back({title,path});
                }
                std::sort(tracks.begin(),tracks.end(),[](const auto& a,const auto& b){return a.file<b.file;});
                if(tracks.size()>26)tracks.resize(26);
            }catch(const std::exception& error){
                result->impl_->diagnostics.push_back("Optional album: "+std::string(error.what()));
            }
            continue;
        }
        if(version&&key=="optional-local-playlist"){
            if(playlistDeclared||!(fields>>value)||fields>>extra)
                throw std::runtime_error("invalid optional playlist declaration in "+manifest.string());
            playlistDeclared=true;
            const fs::path relative(value);
            if(relative.is_absolute()||relative.extension()!=".tsv"||value.size()>160||
               value.find("..")!=value.npos||value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./-")!=value.npos)
                throw std::runtime_error("invalid optional playlist path: "+value);
            try{
                auto parent=directory;
                for(const auto& part:relative.parent_path()){
                    parent/=part;
                    if(fs::is_symlink(fs::symlink_status(parent)))throw std::runtime_error("symlink in playlist path");
                }
                const auto path=directory/relative;
                if(!fs::exists(fs::symlink_status(path)))continue;
                std::istringstream list(readBounded(path,8192));
                std::vector<ModMusicTrack> tracks;
                std::string row;
                while(std::getline(list,row)){
                    if(!row.empty()&&row.back()=='\r')row.pop_back();
                    if(row.empty())continue;
                    const auto tab=row.find('\t');
                    if(tab==row.npos||!tab||tab>140||tracks.size()>=26)
                        throw std::runtime_error("expected one title and WAV filename per letter");
                    auto title=row.substr(0,tab),file=row.substr(tab+1);
                    if(std::any_of(title.begin(),title.end(),[](unsigned char c){return c<32||c==127;})||
                       file.size()<5||file.size()>96||file.find("..")!=file.npos||fs::path(file).extension()!=".wav"||
                       file.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-. ")!=file.npos)
                        throw std::runtime_error("invalid playlist title or WAV filename");
                    auto label=JSStringCreateWithUTF8CString(title.c_str());
                    if(!label)throw std::runtime_error("invalid UTF-8 in playlist title");
                    char encoded[141]{};
                    const size_t length=JSStringGetUTF8CString(label,encoded,sizeof(encoded));
                    JSStringRelease(label);
                    if(length!=title.size()+1||title!=encoded)throw std::runtime_error("invalid UTF-8 in playlist title");
                    const auto wave=parent/file;
                    if(!fs::is_regular_file(fs::symlink_status(wave)))throw std::runtime_error("missing local WAV: "+file);
                    tracks.push_back({std::move(title),wave});
                }
                result->impl_->vehiclePlaylist=std::move(tracks);
            }catch(const std::exception& error){
                result->impl_->diagnostics.push_back("Optional vehicle playlist: "+std::string(error.what()));
            }
            continue;
        }
        if(version&&key=="optional-local-archive"){
            if(!(fields>>value)||fields>>extra||value.size()<5||value.size()>80||value.substr(value.size()-4)!=".rfa"||
                value.find("..")!=value.npos||value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.")!=value.npos)
                throw std::runtime_error("invalid optional archive declaration in "+manifest.string());
            auto path=directory/value;
            if(fs::is_regular_file(fs::symlink_status(path))){
                if(result->impl_->localArchives.size()>=4||fs::file_size(path)>128u*1024*1024)
                    throw std::runtime_error("optional mod archive exceeds limit: "+value);
                result->impl_->localArchives.push_back(std::move(path));
            }
            continue;
        }
        if(version&&key=="optional-image"){
            std::string file;
            if(!(fields>>value>>file)||fields>>extra||value.empty()||value.size()>40||
               value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=value.npos||
               file.size()<5||file.size()>79||file.substr(file.size()-4)!=".dds"||file.find("..")!=file.npos||
               file.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.")!=file.npos||
               !imageHandles.insert(value).second||imageHandles.size()>16)
                throw std::runtime_error("invalid optional image declaration on line "+std::to_string(number));
            const auto path=directory/file;
            if(!fs::exists(fs::symlink_status(path)))continue;
            try{
                const auto bytes=readBounded(path,1024*1024+4096,false);
                auto word=[&](size_t n){return uint32_t(uint8_t(bytes[n]))|uint32_t(uint8_t(bytes[n+1]))<<8|
                    uint32_t(uint8_t(bytes[n+2]))<<16|uint32_t(uint8_t(bytes[n+3]))<<24;};
                if(bytes.size()<128||bytes.compare(0,4,"DDS ")||word(4)!=124||word(12)==0||word(16)==0||
                   word(12)>512||word(16)>512)throw std::runtime_error("invalid DDS header or texture dimensions");
                result->impl_->hudImages.emplace(value,std::vector<uint8_t>(bytes.begin(),bytes.end()));
            }catch(const std::exception& problem){
                result->impl_->diagnostics.push_back("Optional HUD image "+value+": "+problem.what());
            }
            continue;
        }
        if(!(fields>>value)||fields>>extra)throw std::runtime_error("invalid "+manifest.string()+" line "+std::to_string(number));
        if(!version){
            if(key!="openbf42-api"||value!="1")throw std::runtime_error("unsupported extension API in "+manifest.string());
            version=true;continue;
        }
        if(key!="module"||!safeFilename(value)||!filenames.insert(value).second||filenames.size()>maxModules)
            throw std::runtime_error("invalid module declaration in "+manifest.string()+" line "+std::to_string(number));
        auto module=std::make_unique<Module>();
        try{module->load(directory/value);}
        catch(const std::exception& problem){throw std::runtime_error((directory/value).string()+": "+problem.what());}
        result->impl_->modules.push_back(std::move(module));
    }
    if(!version||filenames.empty())throw std::runtime_error("empty extension manifest: "+manifest.string());
    return result;
}
const std::vector<fs::path>& ModExtensionRuntime::localArchives()const{return impl_->localArchives;}
const std::vector<ModMusicTrack>& ModExtensionRuntime::vehiclePlaylist()const{return impl_->vehiclePlaylist;}
const std::map<std::string,std::vector<uint8_t>>& ModExtensionRuntime::hudImages()const{return impl_->hudImages;}
bool ModExtensionRuntime::handles(const std::string& hook)const{
    std::lock_guard guard(impl_->lock);
    return std::any_of(impl_->modules.begin(),impl_->modules.end(),[&](const auto& module){
        return module->active&&module->functions.count(hook);
    });
}
std::vector<std::string> ModExtensionRuntime::diagnostics()const{
    std::lock_guard guard(impl_->lock);return impl_->diagnostics;
}
std::vector<ModExtensionEvent> ModExtensionRuntime::dispatch(const std::string& hook,const ModExtensionEvent& event){
    std::lock_guard guard(impl_->lock);
    std::vector<ModExtensionEvent> commands;
    for(auto& module:impl_->modules){
        const auto found=module->functions.find(hook);
        if(!module->active||found==module->functions.end())continue;
        try{
            auto batch=module->call(found->second,event);
            commands.insert(commands.end(),std::make_move_iterator(batch.begin()),std::make_move_iterator(batch.end()));
        }catch(const std::exception& problem){
            module->active=false;
            impl_->diagnostics.push_back(module->name+" disabled during "+hook+": "+problem.what());
            std::cerr<<"OpenBF42 extension: "<<impl_->diagnostics.back()<<'\n';
        }
    }
    return commands;
}
}
