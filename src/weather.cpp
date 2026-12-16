#include "weather.h"
#include <winhttp.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <mutex>
#include <thread>

namespace dx {
using namespace winrt::Windows::Data::Json;
struct Weather::Data {
    mutable std::mutex mutex;
    HWND owner{};
    ULONGLONG next{}, generation{}, requested{};
    unsigned failures{};
    std::wstring city;
    Forecast forecast;
};
namespace {
struct HttpHandle {
    HINTERNET value;
    ~HttpHandle() { if (value) WinHttpCloseHandle(value); }
};
std::wstring queryEncode(std::wstring_view input) {
    const auto utf8 = winrt::to_string(input);
    constexpr wchar_t hex[] = L"0123456789ABCDEF";
    std::wstring result;
    for (unsigned char byte : utf8) {
        if ((byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') || (byte >= '0' && byte <= '9'))
            result += static_cast<wchar_t>(byte);
        else { result += L'%'; result += hex[byte >> 4]; result += hex[byte & 15]; }
    }
    return result;
}
JsonObject get(const wchar_t* server, const std::wstring& path) {
    HttpHandle session{WinHttpOpen(L"DesktopExtension/0.1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.value) throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
    WinHttpSetTimeouts(session.value, 4000, 4000, 4000, 6000);
    HttpHandle connection{WinHttpConnect(session.value, server, INTERNET_DEFAULT_HTTPS_PORT, 0)};
    if (!connection.value) throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
    HttpHandle request{WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!request.value || !WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
        WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.value, nullptr))
        throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
    DWORD status{}, size=sizeof(status);
    if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) || status != 200)
        throw winrt::hresult_error(E_FAIL);
    std::string bytes;
    char chunk[8192];
    for (;;) {
        DWORD read{};
        if (!WinHttpReadData(request.value, chunk, sizeof(chunk), &read)) throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
        if (!read) break;
        if (bytes.size()+read>1024*1024) throw winrt::hresult_error(E_OUTOFMEMORY);
        bytes.append(chunk,read);
    }
    return JsonObject::Parse(winrt::to_hstring(bytes));
}
std::wstring weatherName(int code) {
    if (code==0) return L"快晴";
    if (code==1) return L"晴れ";
    if (code<=3) return L"くもり";
    if (code<=48) return L"霧";
    if (code<=57) return L"霧雨";
    if (code<=67) return L"雨";
    if (code<=77) return L"雪";
    if (code<=82) return L"にわか雨";
    if (code<=86) return L"にわか雪";
    return L"雷雨";
}
std::wstring temperature(double value) { return std::to_wstring(static_cast<int>(std::lround(value))) + L"°"; }
Forecast fetch(const std::wstring& city) {
    auto geocode=get(L"geocoding-api.open-meteo.com",L"/v1/search?language=ja&count=4&format=json&name="+queryEncode(city));
    if (!geocode.HasKey(L"results") || !geocode.GetNamedArray(L"results").Size()) throw winrt::hresult_error(E_INVALIDARG);
    auto entries=geocode.GetNamedArray(L"results");
    auto place=entries.GetObjectAt(0);
    auto location=std::wstring(place.GetNamedString(L"name"));
    auto region=place.GetNamedString(L"admin1",L"");
    if(!region.empty() && region!=location) location+=L" · "+std::wstring(region);
    wchar_t coordinates[128]{};
    swprintf_s(coordinates,L"/v1/forecast?latitude=%.5f&longitude=%.5f",place.GetNamedNumber(L"latitude"),place.GetNamedNumber(L"longitude"));
    auto json=get(L"api.open-meteo.com",std::wstring(coordinates)+
        L"&timezone=auto&current=temperature_2m,weather_code&hourly=temperature_2m,precipitation_probability&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max&forecast_days=7");
    auto now=json.GetNamedObject(L"current");
    Forecast result;
    result.place=std::move(location);
    result.current=weatherName(static_cast<int>(now.GetNamedNumber(L"weather_code")))+L" "+temperature(now.GetNamedNumber(L"temperature_2m"));
    result.updated=now.GetNamedString(L"time");
    if(result.updated.size()>10) result.updated[10]=L' ';
    auto day=json.GetNamedObject(L"daily");
    auto dates=day.GetNamedArray(L"time"), maximum=day.GetNamedArray(L"temperature_2m_max"), minimum=day.GetNamedArray(L"temperature_2m_min"),
        rain=day.GetNamedArray(L"precipitation_probability_max"), codes=day.GetNamedArray(L"weather_code");
    auto arrayValue=[](const JsonArray& array,uint32_t index) {
        return index<array.Size()&&array.GetAt(index).ValueType()==JsonValueType::Number;
    };
    auto precipitation=[&](const JsonArray& array,uint32_t index){return arrayValue(array,index)
        ?std::to_wstring(static_cast<int>(array.GetNumberAt(index)))+L"%":L"—";};
    for (uint32_t i=0;i<std::min(dates.Size(),7u);++i) {
        auto date=dates.GetStringAt(i);
        if(date.size()<10||!arrayValue(maximum,i)||!arrayValue(minimum,i)||!arrayValue(codes,i))continue;
        result.daily+=std::wstring(date.c_str()+5)+L"   "+weatherName(static_cast<int>(codes.GetNumberAt(i)))+L"   "+
            temperature(maximum.GetNumberAt(i))+L" / "+temperature(minimum.GetNumberAt(i))+L"    降水 "+precipitation(rain,i)+L"\r\n";
    }
    auto hour=json.GetNamedObject(L"hourly");
    auto times=hour.GetNamedArray(L"time"), temperatures=hour.GetNamedArray(L"temperature_2m"), probabilities=hour.GetNamedArray(L"precipitation_probability");
    int shown=0;
    for(uint32_t i=0;i<times.Size()&&shown<8;++i) {
        auto stamp=times.GetStringAt(i);
        if(stamp.size()<16||stamp<now.GetNamedString(L"time")||!arrayValue(temperatures,i))continue;
        result.hourly+=std::wstring(stamp.c_str()+11)+L"   "+temperature(temperatures.GetNumberAt(i))+L"    降水 "+precipitation(probabilities,i)+L"\r\n";
        ++shown;
    }
    return result;
}
}
Weather::Weather(HWND owner):data_(std::make_shared<Data>()) { data_->owner=owner; }
Weather::~Weather() { std::lock_guard lock(data_->mutex);data_->owner=nullptr; }
Forecast Weather::values() const { std::lock_guard lock(data_->mutex);return data_->forecast; }
void Weather::update(const std::wstring& city,bool force) {
    ULONGLONG generation{};
    {
        std::lock_guard lock(data_->mutex);
        auto now=ticks();
        if(city!=data_->city) {
            data_->city=city;data_->forecast={};data_->failures=0;
            ++data_->generation;data_->next=0;data_->requested=0;
        }
        if(city.empty()||city.size()>80||data_->forecast.busy||
            (now<data_->next&&(!force||now-data_->requested<60000)))return;
        data_->forecast.busy=true;data_->next=now+1200000;data_->requested=now;
        generation=++data_->generation;
    }
    std::thread([data=data_,city,generation]{
        Forecast next;
        try {
            winrt::init_apartment();
            next=fetch(city);
            winrt::uninit_apartment();
        } catch (...) {}
        std::lock_guard lock(data->mutex);
        if(!data->owner||generation!=data->generation)return;
        if(next.current.empty()) {
            data->forecast.stale=true;data->forecast.busy=false;
            data->failures=std::min(5u,data->failures+1);
            data->next=ticks()+30000ULL*(1ULL<<data->failures);
            log(L"Weather provider lookup or request failed");
        } else {
            data->forecast=std::move(next);data->failures=0;
            log(L"Weather provider current and forecast available");
        }
        PostMessageW(data->owner,WM_SERVICE,4,0);
    }).detach();
}
}
