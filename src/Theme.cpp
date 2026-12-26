#include "Settings.h"
#include "Scintilla.h"
#include "SciLexer.h"
#include "ILexer.h"
#include "DiskSyntax.h"
#include <filesystem>
#include <map>
#include <algorithm>
#include <cctype>

std::string themeLexerForLanguage(const std::string &name) {
    static const std::map<std::string,std::string> aliases = {
        {"c","cpp"},{"c++","cpp"},{"javascript","hypertext"},{"javascript.js","cpp"},{"typescript","cpp"},{"java","cpp"},{"cs","cpp"},
        {"html","hypertext"},{"php","hypertext"},{"shell","bash"},{"udf","au3"},{"udl","notepadsharp_custom"},
        {"cobol","COBOL"},{"sml","SML"},{"plm","PL/M"},{"tacl","TACL"},{"tal","TAL"},
        {"nfo","null"},{"normal","null"},{"searchResult","null"},{"objc","cpp"},{"rc","cpp"},
        {"ini","props"},{"fortran77","f77"},{"fortran_free","fortran"},
        {"autoit","au3"},{"baanc","baan"},{"postscript","ps"},{"actionscript","as"},
        {"asp","hypertext"},{"jsp","hypertext"},{"scheme","lisp"},{"json5","json"},{"sttxt","fcST"}};
    const auto it = aliases.find(name); return it == aliases.end() ? name : it->second;
}
std::string themeLanguageForPath(const std::string &path,const std::string &lexer) {
    auto ext = std::filesystem::u8path(path).extension().u8string();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c) { return std::tolower(c); });
    static const std::map<std::string,std::string> dialects = {
        {".c","c"},{".lex","c"},{".java","java"},{".cs","cs"},{".js","javascript.js"},
        {".jsx","javascript.js"},{".ts","typescript"},{".tsx","typescript"},{".rc","rc"},{".mm","objc"},
        {".html","html"},{".htm","html"},{".sh","bash"},{".php","php"},{".ini","ini"},
        {".f","fortran77"},{".f90","fortran"},{".f95","fortran"},{".for","fortran77"},
        {".asp","asp"},{".jsp","jsp"},{".as","actionscript"},{".au3","autoit"},{".baan","baanc"},
        {".conf","props"},{".properties","props"},{".ps","postscript"},{".vbs","vb"},{".json5","json5"},{".scm","scheme"},
        {".nfo","nfo"},{".stx","sttxt"}};
    const auto it = dialects.find(ext);
    return it == dialects.end() ? lexer : it->second;
}
std::string syntaxThemeLanguage(const std::vector<std::pair<std::string,std::string>> &properties,
    const std::string &lexer) {
    for (const auto &p : properties) if (p.first == "notepadsharp.theme.language") return p.second;
    return lexer;
}
bool matchesLanguageStyle(const LanguageStyle &style,const std::string &lexer,const std::string &language) {
    // Preserve language settings saved before embedded PHP/JavaScript acquired the correct lexer identity.
    if (style.lexer != lexer && !(lexer == "hypertext" &&
        ((style.language == "php" && style.lexer == "phpscript") ||
         (style.language == "javascript" && style.lexer == "cpp")))) return false;
    return style.language.empty() || style.language == language;
}
bool matchesSyntaxStyle(const LanguageStyle &style,const std::string &lexer,const std::string &language) {
    if ((lexer == "hypertext" || lexer == "phpscript") && !style.language.empty()) {
        return style.language == "html" || style.language == "javascript" ||
            style.language == "php" || style.language == "asp";
    }
    return matchesLanguageStyle(style,lexer,language);
}
int themeIndicatorColour(const EditorSettings &settings,int indicator,int fallback) {
    const std::string name = indicator >= 21 && indicator <= 25 ? "Mark Style "+std::to_string(26-indicator) :
        indicator == 8 ? "Find Mark Style" : indicator == 20 ? "Incremental highlight all" :
        indicator == 26 ? "Smart Highlighting" : indicator == 27 ? "Tags match highlighting" :
        indicator == 28 ? "Tags attribute" : "";
    for (const auto &s : settings.styles) if (s.lexer == "*" && s.name == name &&
        (s.colorStyle&2) && s.background >= 0) return s.background;
    return fallback;
}
std::vector<SyntaxSubstyleGroup> syntaxSubstyleGroups(const SyntaxConfiguration &configuration) {
    const auto &name = configuration.lexer;
    const auto identity = syntaxThemeLanguage(configuration.properties,name);
    if (name == "cpp") return {{identity,SCE_C_IDENTIFIER,0,8}};
    if (name == "python") return {{identity,SCE_P_IDENTIFIER,0,8}};
    if (name == "gdscript") return {{identity,SCE_GD_IDENTIFIER,0,8}};
    if (name == "lua") return {{identity,SCE_LUA_IDENTIFIER,0,4}};
    if (name == "bash") return {{identity,SCE_SH_IDENTIFIER,0,4},{identity,SCE_SH_SCALAR,4,4}};
    if (name == "xml") return {{identity,SCE_H_ATTRIBUTE,0,8}};
    if (name == "hypertext" || name == "phpscript")
        return {{"html",SCE_H_TAG,0,4},{"html",SCE_H_ATTRIBUTE,4,4},{"javascript",SCE_HJ_WORD,0,8},
            {"php",SCE_HPHP_WORD,0,8},{"asp",SCE_HB_WORD,0,8}};
    return {};
}
void configureSyntaxSubstyles(Scintilla::ILexer5 *lexer,const SyntaxConfiguration &configuration) {
    if (!lexer) return;
    // Allocate even empty groups, preserving original numeric style IDs.
    for (const auto &group : syntaxSubstyleGroups(configuration)) {
        const int start = lexer->AllocateSubStyles(group.base,group.count);
        if (start < 0) continue;
        for (int n = 0;n < group.count;++n) {
            const auto prefix = "notepadsharp.substyle.";
            const auto key = prefix+group.language+"."+std::to_string(group.first+n);
            std::string words;
            for (const auto &p : configuration.properties)
                if (p.first == key || p.first == prefix+std::to_string(group.first+n)) words = p.second;
            lexer->SetIdentifiers(start+n,words.c_str());
        }
    }
}
