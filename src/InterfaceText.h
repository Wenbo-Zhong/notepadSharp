#pragma once
#include "NativeLanguage.h"
#include "InterfaceEnglish.h"
#include <map>

// Application-owned text has its own catalogue; upstream resource identities remain intact.
inline std::string interfaceText(const EditorSettings &settings,const std::string &source) {
    if (const auto *text = nativeLanguageAttribute(settings,"NotepadSharp/Text/"+source,"value")) return *text;
    return settings.interfaceLanguage == "English" || settings.interfaceLanguage == "english" ?
        interfaceEnglish(source) : source;
}

inline std::string interfaceFormat(const EditorSettings &settings,const std::string &source,
    const std::map<std::string,std::string> &values) {
    const auto pattern = interfaceText(settings,source);
    std::string output;
    for (size_t at = 0;at < pattern.size();) {
        const auto begin = pattern.find('$',at);
        if (begin == std::string::npos) { output.append(pattern,at); break; }
        output.append(pattern,at,begin-at);
        const auto end = pattern.find('$',begin+1);
        if (end == std::string::npos) { output.append(pattern,begin); break; }
        const auto token = pattern.substr(begin,end-begin+1);
        const auto found = values.find(token);
        output += found == values.end() ? token : found->second;
        at = end+1;
    }
    return output;
}
