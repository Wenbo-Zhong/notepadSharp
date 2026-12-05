#include "Settings.h"
#include "App.h"
#include <algorithm>
#include <filesystem>
#include <sstream>

int languageKeywordGroup(const std::string &name) {
    static const std::array<std::string,17> names{"instre1","instre2","type1","type2","type3","type4","type5","type6","type7",
        "substyle1","substyle2","substyle3","substyle4","substyle5","substyle6","substyle7","substyle8"};
    for (size_t i = 0;i < names.size();++i) if (names[i] == name) return static_cast<int>(i);
    if (name.size() == 1 && name[0] >= '0' && name[0] <= '8') return name[0]-'0';
    return -1;
}
std::string languagePreferenceIdentity(const std::string &language) {
    static const std::map<std::string,std::string> aliases = {
        {"null","normal"},{"text","normal"},{"c++","cpp"},{"csharp","cs"},
        {"shell","bash"},{"fortran_free","fortran"},
        {"hypertext","html"},{"phpscript","php"},{"au3","autoit"},{"baan","baanc"},
        {"ps","postscript"},{"COBOL","cobol"},{"SML","sml"},{"PL/M","plm"},{"TACL","tacl"},{"TAL","tal"},
        {"fcST","sttxt"}};
    const auto found = aliases.find(language);
    return found == aliases.end() ? language : found->second;
}
int languageChoiceForIdentity(const std::string &language) {
    const auto identity = languagePreferenceIdentity(language);
    // Embedded JavaScript and search results have settings in the original Lang table.
    if (identity == "javascript") return languageChoiceForIdentity("javascript.js");
    if (identity == "searchResult") return 1;
    for (int n = 1;n < languageChoiceCount;++n)
        if (identity == languagePreferenceIdentity(themeLanguageForPath(languageChoices[n].example,
            *languageChoices[n].lexer ? languageChoices[n].lexer : App::lexerForPath(languageChoices[n].example))))
            return n;
    return -1;
}
LanguageIndent effectiveLanguageIndent(const EditorSettings &settings,const std::string &language) {
    const auto found = settings.languageIndent.find(languagePreferenceIdentity(language));
    if (found != settings.languageIndent.end() && found->second.tabWidth) return found->second;
    return {settings.tabWidth,settings.useTabs,settings.backspaceUnindent};
}
std::string languageForExtensions(const EditorSettings &settings,const std::string &path,const std::string &fallback) {
    auto extension = std::filesystem::u8path(path).extension().u8string();
    if (!extension.empty()) extension.erase(0,1);
    if (extension.empty()) return fallback;
    const auto lower = [](std::string value) {
        for (char &c : value) if (c >= 'A' && c <= 'Z') c += 'a'-'A';
        return value;
    };
    extension = lower(extension);
    const auto matches = [&](const std::string &extensions) {
        std::istringstream in(extensions); std::string ext;
        while (in >> ext) if (lower(ext) == extension) return true;
        return false;
    };
    for (const auto &entry : settings.userLanguageExtensions) if (matches(entry.second)) return entry.first;
    for (auto it = settings.defaultLanguageExtensions.rbegin();it != settings.defaultLanguageExtensions.rend();++it)
        if (matches(it->second)) return it->first;
    // Import replaces a language's default extension list, including an explicitly empty list.
    const auto identity = languagePreferenceIdentity(fallback);
    for (const auto &entry : settings.defaultLanguageExtensions)
        if (entry.first == identity) return "normal";
    return fallback;
}
