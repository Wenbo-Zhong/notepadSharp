#include "BundledFunctions.h"
#include <initializer_list>
#include <map>

namespace {
std::string joinRules(std::initializer_list<const char *> pieces) {
    std::string result;
    for (const auto *piece : pieces) result += piece;
    return result;
}
const std::map<std::string,std::string> &rules() {
    static const auto values = [] {
        std::map<std::string,std::string> bundled = {
#include "BundledFunctionsData.h"
        };
        // Upstream fcaaca3c misses a closing parenthesis in the fixed-form
        // comment expression. Keep the vendored bytes and user XML untouched.
        auto &fixed = bundled.at("fortran77");
        const std::string incomplete = "(?m-s:(?:!|^[Cc*].*$)";
        const auto at = fixed.find(incomplete+" ");
        if (at != std::string::npos) fixed.insert(at+incomplete.size(),")");
        return bundled;
    }();
    return values;
}
}
const std::string &bundledFunctionRule(const std::string &language) {
    static const std::map<std::string,std::string> aliases = {
        {"c++","cpp"},{"csharp","cs"},{"c#","cs"},{"javascript","javascript.js"},
        {"js","javascript.js"},{"typescriptreact","typescript"},{"ts","typescript"},
        {"phpscript","php"},{"au3","autoit"},{"baan","baanc"},{"f77","fortran77"},
        {"props","ini"},{"nimrod","nim"},{"vbscript","vb"},{"COBOL","cobol"},
        {"sh","bash"},{"shell","bash"},{"assembly","asm"},
        {"udl:KRL","krl"},{"udl:NppExec","nppexec"},{"udl:Sinumerik","sinumerik"},
        {"udl:UniVerse BASIC","universe_basic"}
    };
    const auto alias = aliases.find(language);
    const auto found = rules().find(alias == aliases.end() ? language : alias->second);
    static const std::string empty;
    return found == rules().end() ? empty : found->second;
}
std::vector<std::string> bundledFunctionLanguages() {
    std::vector<std::string> languages;
    for (const auto &rule : rules()) languages.push_back(rule.first);
    return languages;
}
const std::string &bundledFunctionFile(const std::string &filename) {
    static const std::string empty;
    if (filename.size() <= 4 || filename.compare(filename.size()-4,4,".xml")) return empty;
    const auto found = rules().find(filename.substr(0,filename.size()-4));
    return found == rules().end() ? empty : found->second;
}
