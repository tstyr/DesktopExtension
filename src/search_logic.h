#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace dx {
// SYSTEMINDEX statement for files whose name contains text literally.
inline std::wstring fileSearchSql(std::wstring_view text) {
    // In LIKE, %, _ and [ are literal only inside brackets. A ] with no open set is already literal.
    std::wstring literal;
    for(auto c:text){
        if(c==L'\'')literal+=L"''";
        else if(c==L'%'||c==L'_'||c==L'['){literal+=L'[';literal+=c;literal+=L']';}
        else literal+=c;
    }
    return L"SELECT TOP 18 System.ItemNameDisplay, System.ItemPathDisplay FROM SYSTEMINDEX "
        L"WHERE System.FileName LIKE '%"+literal+L"%' AND System.ItemPathDisplay IS NOT NULL "
        L"AND System.ItemType <> 'Directory' ORDER BY System.DateModified DESC";
}
// Row to select after a list is refilled for an unchanged query: the item the user moved to, else the
// first row. Row 0 is only the default, so it is not followed when other rows appear above it.
template<class Item>
size_t keptRow(const std::vector<Item>& before,std::ptrdiff_t selected,const std::vector<Item>& after) {
    if(selected<=0||static_cast<size_t>(selected)>=before.size())return 0;
    const auto& chosen=before[static_cast<size_t>(selected)];
    for(size_t row=0;row<after.size();++row)
        if(after[row].kind==chosen.kind&&after[row].target==chosen.target)return row;
    return 0;
}
}
