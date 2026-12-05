#include "BundledApis.h"
#include <initializer_list>
#include <map>

namespace {
std::string joinApi(std::initializer_list<const char *> pieces) {
    std::string result;
    for (const auto *piece : pieces) result += piece;
    return result;
}
const std::map<std::string,std::string> &apis() {
    static const std::map<std::string,std::string> values = {
#include "BundledApisData.h"
    };
    return values;
}
}
const std::string &bundledApi(const std::string &language) {
    static const std::map<std::string,std::string> aliases = {
        {"c++","cpp"},{"csharp","cs"},{"javascript.js","javascript"},
        {"phpscript","php"},{"hypertext","html"},{"au3","autoit"},
        {"baan","BaanC"},{"baanc","BaanC"},{"coffeescript","coffee"},
        {"COBOL","cobol"},{"vbscript","vb"}};
    const auto alias = aliases.find(language);
    const auto found = apis().find(alias == aliases.end() ? language : alias->second);
    static const std::string empty;
    return found == apis().end() ? empty : found->second;
}
std::vector<std::string> bundledApiLanguages() {
    std::vector<std::string> names;
    for (const auto &entry : apis()) names.push_back(entry.first);
    return names;
}
