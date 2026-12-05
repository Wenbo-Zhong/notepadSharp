#pragma once
#include "Settings.h"
#include "OriginalLanguageExtensions.h"
#include <sstream>
#include <set>

inline std::string languageSearchFilter(const EditorSettings &settings,const std::string &language,
    const std::string &customExtensions = {},bool custom = false) {
    std::string extensions = customExtensions;
    const auto identity = languagePreferenceIdentity(language);
    if (!custom) {
        const auto original = originalLanguageExtensions.find(identity);
        if (original != originalLanguageExtensions.end()) extensions = original->second;
        for (const auto &entry : settings.defaultLanguageExtensions)
            if (entry.first == identity) { extensions = entry.second; break; }
        for (const auto &entry : settings.userLanguageExtensions)
            if (entry.first == identity) extensions += " "+entry.second;
    }
    std::istringstream input(extensions); std::string item,result; std::set<std::string> seen;
    while (input >> item) {
        if (!item.empty() && item.front() == '.') item.erase(0,1);
        if (item.empty() || !seen.insert(item).second) continue;
        if (!result.empty()) result += ' ';
        result += "*."+item;
    }
    return result.empty() ? "*.*" : result;
}
