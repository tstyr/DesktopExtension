#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace dx {
enum class FileSearchMode { substring, exact };

inline std::wstring fileSearchSql(std::wstring_view text,FileSearchMode mode=FileSearchMode::substring) {
    // In LIKE, %, _ and [ are literal only inside brackets. A ] with no open set is already literal.
    std::wstring literal;
    for(auto c:text){
        if(c==L'\'')literal+=L"''";
        else if(mode==FileSearchMode::substring&&(c==L'%'||c==L'_'||c==L'[')){literal+=L'[';literal+=c;literal+=L']';}
        else literal+=c;
    }
    const auto condition=mode==FileSearchMode::exact?L"= '"+literal+L"'":L"LIKE '%"+literal+L"%'";
    return L"SELECT TOP 18 System.ItemNameDisplay, System.ItemUrl FROM SYSTEMINDEX "
        L"WHERE System.FileName "+condition+
        L" AND System.ItemType <> 'Directory' ORDER BY System.DateModified DESC";
}
// Automatic selection follows the first result. An explicit choice follows its identity, even on row 0.
// If that item disappears, leave the list unselected until the user chooses a replacement.
template<class Item>
std::ptrdiff_t keptRow(const std::vector<Item>& before,std::ptrdiff_t selected,
    const std::vector<Item>& after,bool explicitSelection) {
    if(!explicitSelection)return after.empty()?-1:0;
    if(selected<0||static_cast<size_t>(selected)>=before.size())return -1;
    const auto& chosen=before[static_cast<size_t>(selected)];
    for(size_t row=0;row<after.size();++row)
        if(after[row].kind==chosen.kind&&after[row].target==chosen.target)return static_cast<std::ptrdiff_t>(row);
    return -1;
}
}
