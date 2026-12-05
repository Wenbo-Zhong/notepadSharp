#include "SearchHistory.h"
#include "AtomicFile.h"
#include "TextEncoding.h"
#include <algorithm>
#include <iomanip>
#include <sstream>
namespace {
bool validText(const std::string &text) {
    if (text.size() > 32768 || text.find('\0') != std::string::npos) return false;
    std::string bytes,error;
    return TextEncoding::encode(text,"UTF-8",bytes,error);
}
bool validItems(const std::vector<std::string> &items,size_t maximum,bool allowEmpty) {
    if (items.size() > maximum+(allowEmpty && !items.empty() && items.front().empty() ? 1 : 0)) return false;
    for (size_t n = 0;n < items.size();++n) {
        if ((!allowEmpty || n != 0) && items[n].empty()) return false;
        if (!validText(items[n]) || std::find(items.begin(),items.begin()+n,items[n]) != items.begin()+n) return false;
    }
    return true;
}
bool boolean(std::istream &in,bool &value) {
    int integer = 0;
    if (!(in >> integer) || integer < 0 || integer > 1) return false;
    value = integer != 0; return true;
}
bool readItems(std::istream &in,std::vector<std::string> &items,size_t maximum) {
    size_t count = 0; if (!(in >> count) || count > maximum) return false;
    for (size_t n = 0;n < count;++n) {
        std::string text;
        if (!(in >> std::quoted(text)) || !validText(text)) return false;
        items.push_back(std::move(text));
    }
    return true;
}
}
void rememberSearch(std::vector<std::string> &history,const std::string &text,size_t capacity,bool allowEmpty) {
    if ((!allowEmpty && text.empty()) || !validText(text)) return;
    // Original history publication measures Windows wchar units, with a 2047-unit limit.
    std::string wide,error;
    if (!TextEncoding::encode(text,"UTF-16 LE (no BOM)",wide,error) || wide.size()/2 > 2047) return;
    if (!capacity) { history.clear(); return; }
    if (allowEmpty) history.erase(std::remove(history.begin(),history.end(),std::string()),history.end());
    history.erase(std::remove(history.begin(),history.end(),text),history.end());
    history.insert(history.begin(),text);
    const auto maximum = capacity+(allowEmpty && history.front().empty() ? 1 : 0);
    if (history.size() > maximum) history.resize(maximum);
}
bool validSearchHistory(const SearchHistory &history) {
    return history.maxFind >= 0 && history.maxFind <= 30 &&
        history.maxReplace >= 0 && history.maxReplace <= 30 &&
        history.maxPaths >= 0 && history.maxPaths <= 30 && history.maxFilters >= 0 && history.maxFilters <= 20 &&
        history.transparency >= 1 && history.transparency <= 255 &&
        history.transparencyMode >= 0 && history.transparencyMode <= 2 &&
        history.syntax >= 0 && history.syntax <= 2 && history.projectMask <= 7 &&
        validItems(history.find,30,false) && validItems(history.replace,30,true) &&
        validItems(history.paths,30,false) && validItems(history.filters,20,true);
}
bool parseSearchHistory(const std::string &bytes,SearchHistory &history) {
    if (bytes.size() > 2*1024*1024) return false;
    std::istringstream in(bytes); SearchHistory candidate; std::string magic; int version = 0;
    if (!(in >> magic >> version) || magic != "NSSEARCH") return false;
    if (version == 1) {
        int opacity = 0; bool inactive = true;
        if (!(in >> opacity) || opacity < 30 || opacity > 100 || !boolean(in,inactive) ||
            !readItems(in,candidate.find,20) || !readItems(in,candidate.replace,20)) return false;
        candidate.maxFind = candidate.maxReplace = 20;
        candidate.transparency = opacity*255/100;
        candidate.transparencyMode = opacity == 100 ? 0 : inactive ? 1 : 2;
    } else if (version == 2) {
        if (!(in >> candidate.maxFind >> candidate.maxReplace >> candidate.maxPaths >> candidate.maxFilters >>
            candidate.transparency >> candidate.transparencyMode >> candidate.syntax >> candidate.projectMask)) return false;
        for (auto *field : {&candidate.matchWord,&candidate.matchCase,&candidate.wrap,&candidate.directionDown,
            &candidate.dotAll,&candidate.recursive,&candidate.hidden,&candidate.filterFollowsDocument,
            &candidate.twoButtons,&candidate.regexBackward,&candidate.markLine,&candidate.purge,
            &candidate.incrementalMatchCase,&candidate.incrementalHighlight,&candidate.incrementalCount})
            if (!boolean(in,*field)) return false;
        for (auto field : {std::pair<std::vector<std::string> *,size_t>{&candidate.find,30},
            {&candidate.replace,31},{&candidate.paths,30},{&candidate.filters,21}})
            if (!readItems(in,*field.first,field.second)) return false;
    } else return false;
    in >> std::ws;
    if (!in.eof() || !validSearchHistory(candidate)) return false;
    history = std::move(candidate); return true;
}
bool serializeSearchHistory(const SearchHistory &history,std::string &bytes,std::string &error) {
    if (!validSearchHistory(history)) { error = "搜索历史或搜索选项无效。"; return false; }
    std::ostringstream out;
    out << "NSSEARCH 2\n" << history.maxFind << ' ' << history.maxReplace << ' ' << history.maxPaths << ' ' <<
        history.maxFilters << ' ' << history.transparency << ' ' << history.transparencyMode << ' ' <<
        history.syntax << ' ' << history.projectMask << '\n';
    for (const auto field : {history.matchWord,history.matchCase,history.wrap,history.directionDown,history.dotAll,
        history.recursive,history.hidden,history.filterFollowsDocument,history.twoButtons,history.regexBackward,
        history.markLine,history.purge,history.incrementalMatchCase,history.incrementalHighlight,history.incrementalCount})
        out << field << ' ';
    out << '\n';
    for (const auto *items : {&history.find,&history.replace,&history.paths,&history.filters}) {
        out << items->size() << '\n';
        for (const auto &text : *items) out << std::quoted(text) << '\n';
    }
    const auto result = out.str();
    if (result.size() > 2*1024*1024) { error = "搜索历史超过文件资源预算。"; return false; }
    bytes = result; return true;
}
bool loadSearchHistory(const std::string &path,SearchHistory &history) {
    std::string bytes,error;
    return readFileBounded(path,2*1024*1024,bytes,error) && parseSearchHistory(bytes,history);
}
bool saveSearchHistory(const std::string &path,const SearchHistory &history,std::string &error) {
    std::string bytes;
    return serializeSearchHistory(history,bytes,error) && writeFileAtomic(path,bytes,error);
}
