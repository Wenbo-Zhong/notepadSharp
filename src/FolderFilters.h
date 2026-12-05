#pragma once
#include "FolderSearch.h"
#include <algorithm>

inline void applyOriginalFolderFilters(const std::string &filters,FolderRequest &request) {
    request.include.clear();
    const auto append = [](std::string &list,const std::string &token) {
        if (!list.empty()) list += ';';
        list += token == "*.*" ? "*" : token;
    };
    std::string token;
    const auto flush = [&] {
        if (token.empty()) return;
        if (token.front() != '!') append(request.include,token);
        else if (token.size() > 1) {
            token.erase(0,1);
            if (token.front() == '\\') {
                token.erase(0,1); std::replace(token.begin(),token.end(),'\\','/');
                while (!token.empty() && token.back() == '/') token.pop_back();
                if (!token.empty()) { append(request.exclude,token+"/**"); append(request.exclude,"*/"+token+"/**"); }
            } else append(request.exclude,token);
        }
        token.clear();
    };
    for (char c : filters) {
        if (c == ' ' || c == '\t' || c == ';') flush(); else token += c;
    }
    flush(); if (request.include.empty()) request.include = "*";
}
