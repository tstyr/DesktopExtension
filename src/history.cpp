#include "history.h"
#include <wincrypt.h>
#include <fstream>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace dx {
namespace {
using namespace winrt::Windows::Data::Json;
long long stamp(const FILETIME& f){return static_cast<long long>((static_cast<ULONGLONG>(f.dwHighDateTime)<<32)|f.dwLowDateTime);}
long long oldest(){
    FILETIME f{};GetSystemTimeAsFileTime(&f);
    return stamp(f)-7LL*24*60*60*10000000;
}
// Where save() sets aside a file that load() could not read.
fs::path preserved(fs::path file){file+=L".unreadable";return file;}
// The preserved file expires with the seven days of history in it.
void expirePreserved(const fs::path& file){
    const auto copy=preserved(file);
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if(GetFileAttributesExW(copy.c_str(),GetFileExInfoStandard,&info)&&stamp(info.ftLastWriteTime)<oldest())DeleteFileW(copy.c_str());
}
}
fs::path NoticeHistory::location(){auto folder=dataPath();return folder.empty()?fs::path{}:folder/L"notification-history.dat";}
bool NoticeHistory::accept(const Notice& notice) const {
    const auto key=std::pair{notice.id,notice.time};
    return notice.time>=oldest()&&std::find(ignored.begin(),ignored.end(),key)==ignored.end();
}
void NoticeHistory::remove(unsigned id,long long time) {
    std::erase_if(entries,[&](const auto& entry){return entry.id==id&&entry.time==time;});
    const auto key=std::pair{id,time};
    if(std::find(ignored.begin(),ignored.end(),key)==ignored.end())ignored.push_back(key);
    prune();
}
void NoticeHistory::prune() {
    const auto cutoff=oldest();
    std::erase_if(entries,[&](const auto& entry){return entry.time<cutoff;});
    std::erase_if(ignored,[&](const auto& entry){return entry.second<cutoff;});
    if(entries.size()>500)entries.resize(500);
    if(ignored.size()>1000)ignored.erase(ignored.begin(),ignored.end()-1000);
}
bool NoticeHistory::load(const fs::path& file) {
    if(file.empty())return false;
    expirePreserved(file);
    std::error_code error;const auto size=fs::file_size(file,error);
    // Anything but a missing or empty file must survive the next save unless it loads below.
    unreadable=error?error!=std::errc::no_such_file_or_directory:size!=0;
    if(error||size==0||size>6*1024*1024)return false;
    std::ifstream stream(file,std::ios::binary);
    std::vector<BYTE> input(static_cast<size_t>(size));
    if(!stream.read(reinterpret_cast<char*>(input.data()),static_cast<std::streamsize>(size)))return false;
    DATA_BLOB encrypted{static_cast<DWORD>(input.size()),input.data()},plain{};
    if(!CryptUnprotectData(&encrypted,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&plain))return false;
    bool ok=false;
    try {
        const auto value=winrt::to_hstring(std::string_view{reinterpret_cast<const char*>(plain.pbData),plain.cbData});
        auto data=JsonObject::Parse(value);
        for(auto member:data.GetNamedArray(L"ignored")){
            const auto entry=member.GetObject();
            ignored.emplace_back(static_cast<unsigned>(entry.GetNamedNumber(L"id")),std::stoll(std::wstring(entry.GetNamedString(L"time"))));
            if(ignored.size()==1000)break;
        }
        for(auto member:data.GetNamedArray(L"entries")){
            const auto entry=member.GetObject();
            Notice notice{static_cast<unsigned>(entry.GetNamedNumber(L"id")),std::stoll(std::wstring(entry.GetNamedString(L"time"))),
                std::wstring(entry.GetNamedString(L"app")),std::wstring(entry.GetNamedString(L"title")),std::wstring(entry.GetNamedString(L"body")),std::wstring(entry.GetNamedString(L"source"))};
            if(accept(notice))entries.push_back(std::move(notice));
            if(entries.size()==500)break;
        }
        prune();ok=true;unreadable=false;
    }catch(...){entries.clear();ignored.clear();}
    SecureZeroMemory(plain.pbData,plain.cbData);LocalFree(plain.pbData);
    return ok;
}
bool NoticeHistory::save(const fs::path& file) {
    if(file.empty())return false;
    try{
        JsonArray stored,hidden;
        const auto key=[](unsigned id,long long time) {
            JsonObject object;
            object.SetNamedValue(L"id",JsonValue::CreateNumberValue(id));
            object.SetNamedValue(L"time",JsonValue::CreateStringValue(std::to_wstring(time)));
            return object;
        };
        for(const auto& entry:entries){
            auto value=key(entry.id,entry.time);
            value.SetNamedValue(L"app",JsonValue::CreateStringValue(entry.app));
            value.SetNamedValue(L"title",JsonValue::CreateStringValue(entry.title));
            value.SetNamedValue(L"body",JsonValue::CreateStringValue(entry.body));
            value.SetNamedValue(L"source",JsonValue::CreateStringValue(entry.source));
            stored.Append(value);
        }
        for(const auto& entry:ignored)hidden.Append(key(entry.first,entry.second));
        JsonObject root;root.SetNamedValue(L"entries",stored);root.SetNamedValue(L"ignored",hidden);
        auto bytes=winrt::to_string(root.Stringify());
        DATA_BLOB input{static_cast<DWORD>(bytes.size()),reinterpret_cast<BYTE*>(bytes.data())},output{};
        const auto encrypted=CryptProtectData(&input,L"DesktopExtension notification history",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output);
        SecureZeroMemory(bytes.data(),bytes.size());
        if(!encrypted)return false;
        const std::string payload(reinterpret_cast<char*>(output.pbData),output.cbData);
        LocalFree(output.pbData);
        if(unreadable){
            // Move it aside once. If it cannot be moved, do not overwrite it.
            if(!MoveFileExW(file.c_str(),preserved(file).c_str(),MOVEFILE_REPLACE_EXISTING)&&
                GetLastError()!=ERROR_FILE_NOT_FOUND)return false;
            unreadable=false;
        }
        expirePreserved(file);
        return atomicWrite(file,payload);
    }catch(...){return false;}
}
void NoticeHistory::eraseFile(const fs::path& file){
    if(file.empty())return;
    DeleteFileW(file.c_str());DeleteFileW(preserved(file).c_str());
}
}
