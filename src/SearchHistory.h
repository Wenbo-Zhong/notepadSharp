#pragma once
#include <string>
#include <vector>
#include <cstddef>
struct SearchHistory {
    std::vector<std::string> find,replace,paths,filters;
    int maxFind = 10,maxReplace = 10,maxPaths = 10,maxFilters = 10;
    int transparency = 150,transparencyMode = 1,syntax = 0;
    bool matchWord = false,matchCase = false,wrap = true,directionDown = true,dotAll = false;
    bool recursive = true,hidden = false,filterFollowsDocument = false;
    unsigned projectMask = 0;
    bool twoButtons = false,regexBackward = false,markLine = false,purge = false;
    bool incrementalMatchCase = false,incrementalHighlight = false,incrementalCount = true;
};
void rememberSearch(std::vector<std::string> &history,const std::string &text,
    size_t capacity = 10,bool allowEmpty = false);
bool validSearchHistory(const SearchHistory &history);
bool parseSearchHistory(const std::string &bytes,SearchHistory &history);
bool serializeSearchHistory(const SearchHistory &history,std::string &bytes,std::string &error);
bool loadSearchHistory(const std::string &path,SearchHistory &history);
bool saveSearchHistory(const std::string &path,const SearchHistory &history,std::string &error);
