#include "NppSearchHistory.h"
#include <algorithm>
#include <charconv>

bool readNppSearchHistory(pugi::xml_node node,SearchHistory &history,size_t &translated,std::string &error) {
    if (!node) return true;
    SearchHistory candidate; size_t imported = 0;
    const auto integer = [&](const char *key,int &value,int low,int high,bool capacity = false) {
        const auto attribute = node.attribute(key); if (!attribute) return true;
        const std::string text = attribute.value(); int parsed = 0;
        const auto result = std::from_chars(text.data(),text.data()+text.size(),parsed);
        if (text.empty() || result.ec != std::errc() || result.ptr != text.data()+text.size()) {
            error = std::string("原版搜索历史数值无效：")+key; return false;
        }
        if (capacity) parsed = std::clamp(parsed,low,high);
        if (parsed < low || parsed > high) {
            error = std::string("原版搜索历史数值超出范围：")+key; return false;
        }
        value = parsed; ++imported; return true;
    };
    const auto boolean = [&](const char *key,bool &value) {
        const auto attribute = node.attribute(key); if (!attribute) return true;
        const std::string text = attribute.value();
        if (text != "yes" && text != "no") {
            error = std::string("原版搜索历史开关无效：")+key; return false;
        }
        value = text == "yes"; ++imported; return true;
    };
    if (!integer("nbMaxFindHistoryFind",candidate.maxFind,0,30,true) ||
        !integer("nbMaxFindHistoryReplace",candidate.maxReplace,0,30,true) ||
        !integer("nbMaxFindHistoryPath",candidate.maxPaths,0,30,true) ||
        !integer("nbMaxFindHistoryFilter",candidate.maxFilters,0,20,true) ||
        !integer("transparency",candidate.transparency,1,200) ||
        !integer("transparencyMode",candidate.transparencyMode,0,2) ||
        !integer("searchMode",candidate.syntax,0,2)) return false;
    for (auto field : {
        std::pair<const char *,bool *>{"matchWord",&candidate.matchWord},{"matchCase",&candidate.matchCase},
        {"wrap",&candidate.wrap},{"directionDown",&candidate.directionDown},{"dotMatchesNewline",&candidate.dotAll},
        {"fifRecuisive",&candidate.recursive},{"fifInHiddenFolder",&candidate.hidden},
        {"fifFilterFollowsDoc",&candidate.filterFollowsDocument},{"isSearch2ButtonsMode",&candidate.twoButtons},
        {"regexBackward4PowerUser",&candidate.regexBackward},{"bookmarkLine",&candidate.markLine},
        {"purge",&candidate.purge},{"incrementalMatchCase",&candidate.incrementalMatchCase},
        {"incrementalHighlightAll",&candidate.incrementalHighlight},{"incrementalCount",&candidate.incrementalCount}})
        if (!boolean(field.first,*field.second)) return false;
    for (unsigned n = 0;n < 3;++n) {
        bool checked = false; const auto key = "fifProjectPanel"+std::to_string(n+1);
        if (!boolean(key.c_str(),checked)) return false;
        if (checked) candidate.projectMask |= 1u << n;
    }
    struct Group { const char *tag; std::vector<std::string> *items; int capacity,maximum; bool allowEmpty; };
    for (auto group : {
        Group{"Find",&candidate.find,candidate.maxFind,30,false},
        Group{"Replace",&candidate.replace,candidate.maxReplace,30,true},
        Group{"Path",&candidate.paths,candidate.maxPaths,30,false},
        Group{"Filter",&candidate.filters,candidate.maxFilters,20,true}}) {
        if (!group.capacity) continue;
        size_t count = 0; bool first = true;
        for (auto child : node.children(group.tag)) {
            if (count >= size_t(group.maximum)) break;
            if (!child.attribute("name")) continue;
            const std::string text = child.attribute("name").value(); ++count; ++imported;
            if (!text.empty() || (first && group.allowEmpty))
                if (std::find(group.items->begin(),group.items->end(),text) == group.items->end())
                    group.items->push_back(text);
            first = false;
        }
    }
    if (!validSearchHistory(candidate)) { error = "原版搜索历史内容无效或超过资源预算。"; return false; }
    history = std::move(candidate); translated += imported; return true;
}
