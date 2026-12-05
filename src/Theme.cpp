#include "Settings.h"
#include "AtomicFile.h"
#include "Scintilla.h"
#include "SciLexer.h"
#include "ILexer.h"
#include "DiskSyntax.h"
#include "pugixml.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <set>
#include <map>
#include <charconv>
#include <algorithm>
#include <tuple>
#include <cctype>

namespace {
bool integer(const char *text,int &value,int base = 10) {
    const std::string s = text;
    if (s.empty()) return false;
    const auto r = std::from_chars(s.data(),s.data()+s.size(),value,base);
    return r.ec == std::errc() && r.ptr == s.data()+s.size();
}
bool rgb(const char *s,int &value) {
    if (std::string(s) == "FFFFFFFF" || std::string(s) == "ffffffff" || std::string(s) == "-1") {
        value = -1; return true;
    }
    int colour;
    if (std::string(s).size() != 6 || !integer(s,colour,16) || colour < 0 || colour > 0xFFFFFF) return false;
    value = ((colour&255)<<16)|(colour&0xFF00)|((colour>>16)&255); return true;
}
std::string rgb(int colour) {
    std::ostringstream out;
    out << std::hex << std::setw(6) << std::setfill('0')
        << (((colour&255)<<16)|(colour&0xFF00)|((colour>>16)&255)); return out.str();
}
}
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
    // Preserve themes saved before embedded PHP/JavaScript acquired the correct lexer identity.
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
    // Allocate even empty groups, preserving the original theme's numeric style IDs.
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
namespace {
int keywordClass(const std::string &name) {
    static const std::vector<std::string> names = {"instre1","instre2","type1","type2","type3","type4",
        "type5","type6","type7","substyle1","substyle2","substyle3","substyle4","substyle5","substyle6","substyle7","substyle8"};
    auto it = std::find(names.begin(),names.end(),name);
    if (it != names.end()) return int(it-names.begin());
    return name.size() == 1 && name[0] >= '0' && name[0] <= '8' ? name[0]-'0' : -1;
}
auto styleKey(const LanguageStyle &s) { return std::make_tuple(s.language.empty() ? s.lexer : s.language,s.style,
    s.lexer == "*" ? s.name : std::string()); }
}
bool importTheme(const std::string &path,EditorSettings &settings,std::string &error) {
    error.clear();
    std::error_code ec; const auto size = std::filesystem::file_size(std::filesystem::u8path(path),ec);
    const auto budget = ResourceLimits::mib(settings.resources.themeMiB);
    if (ec || size > budget) { error = "主题文件不可读或超过主题资源预算。"; return false; }
    std::string bytes;
    if (!readFileBounded(path,budget,bytes,error)) return false;
    pugi::xml_document xml;
    if (!xml.load_buffer(bytes.data(),bytes.size(),pugi::parse_default,pugi::encoding_utf8)) {
        error = "主题 XML 损坏。"; return false;
    }
    auto candidate = settings; candidate.styles.clear(); candidate.caretColour = candidate.selectionColour = -1;
    candidate.importedThemeName = std::filesystem::u8path(path).stem().u8string();
    const auto names = availableLexerNames();
    std::set<std::tuple<std::string,int,std::string>> used;
    auto add = [&](LanguageStyle style) {
        if (!used.insert(styleKey(style)).second) return false;
        candidate.styles.push_back(std::move(style)); return true;
    };
    const auto native = xml.child("NotepadSharpTheme");
    if (native) {
        const int version = native.attribute("version").as_int();
        if (version != 1 && version != 2) { error = "不支持的主题版本。"; return false; }
        candidate.theme = native.attribute("base").as_string();
        candidate.importedThemeName = native.attribute("name").as_string();
        if (native.attribute("caret") && !rgb(native.attribute("caret").value(),candidate.caretColour)) { error = "无效光标颜色。"; return false; }
        if (native.attribute("selection") && !rgb(native.attribute("selection").value(),candidate.selectionColour)) { error = "无效选区颜色。"; return false; }
        for (auto item : native.children()) {
            LanguageStyle s; s.lexer = item.attribute("lexer").as_string();
            if (version == 2) {
                s.language = item.attribute("language").as_string(); s.name = item.attribute("name").as_string();
                s.fontName = item.attribute("fontName").as_string();
                for (const auto &field : {std::pair<const char *,int *>{"fontSize",&s.fontSize},
                    {"colorStyle",&s.colorStyle},{"keywordClass",&s.keywordClass}}) {
                    if (item.attribute(field.first) && !integer(item.attribute(field.first).value(),*field.second)) {
                        error = "无效主题数值字段。"; return false;
                    }
                }
                s.underline = item.attribute("underline").as_bool(); s.inheritFontStyle = item.attribute("inheritFontStyle").as_bool();
                s.keywords = item.text().as_string();
            }
            int weight = 0,italic = 0;
            if (std::string(item.name()) != "Style" ||
                !integer(item.attribute("id").value(),s.style) ||
                (item.attribute("fore") ? !rgb(item.attribute("fore").value(),s.foreground) : version == 1) ||
                (item.attribute("back") && !rgb(item.attribute("back").value(),s.background)) ||
                !integer(item.attribute("bold").value(),weight) || weight < 0 || weight > 1 ||
                !integer(item.attribute("italic").value(),italic) || italic < 0 || italic > 1 ||
                (s.lexer != "*" && s.lexer != "notepadsharp_custom" &&
                 !std::binary_search(names.begin(),names.end(),s.lexer))) {
                error = "无效或重复主题样式。"; return false;
            }
            if (!item.attribute("fore")) s.foreground = -1;
            s.bold = weight; s.italic = italic;
            if (!add(std::move(s))) { error = "重复主题样式。"; return false; }
        }
    } else {
        const auto root = xml.child("NotepadPlus");
        if (!root || !root.child("LexerStyles") || !root.child("GlobalStyles")) { error = "需要 NotepadSharp 或 Notepad++ 主题 XML。"; return false; }
        candidate.theme = "Light";
        auto parse = [&](pugi::xml_node item,const std::string &lexer,const std::string &language,int id) {
            LanguageStyle s; s.lexer = lexer; s.language = language; s.style = id;
            s.name = item.attribute("name").as_string(); s.fontName = item.attribute("fontName").as_string();
            s.keywords = item.text().as_string(); s.keywordClass = keywordClass(item.attribute("keywordClass").as_string());
            s.fontSize = item.attribute("fontSize").as_int(0);
            if (*item.attribute("fontSize").value() && !integer(item.attribute("fontSize").value(),s.fontSize)) return false;
            int font = -1;
            if (!rgb(item.attribute("fgColor").value(),s.foreground)) {
                if (*item.attribute("fgColor").value()) return false;
                s.foreground = -1;
            }
            if (item.attribute("bgColor") && !rgb(item.attribute("bgColor").value(),s.background)) return false;
            if (item.attribute("fontStyle") && !integer(item.attribute("fontStyle").value(),font)) return false;
            if (item.attribute("colorStyle") && !integer(item.attribute("colorStyle").value(),s.colorStyle)) return false;
            if (s.style < 0 || s.style > 255 || font < -1 || font > 7) return false;
            s.bold = font >= 0 && (font&1); s.italic = font >= 0 && (font&2);
            s.underline = font >= 0 && (font&4); s.inheritFontStyle = font < 0;
            return add(std::move(s));
        };
        for (auto item : root.child("GlobalStyles").children("WidgetStyle")) {
            const std::string name = item.attribute("name").value();
            int id = item.attribute("styleID").as_int();
            if (name == "Default Style") id = STYLE_DEFAULT;
            if (name == "Line number margin") id = STYLE_LINENUMBER;
            if (name == "Caret colour") {
                if (!rgb(item.attribute("fgColor").value(),candidate.caretColour)) { error = "无效光标颜色。"; return false; }
            } else if (name == "Selected text colour") {
                if (!rgb(item.attribute("bgColor").value(),candidate.selectionColour)) { error = "无效选区颜色。"; return false; }
            }
            if (!parse(item,"*","",id)) { error = "无效全局样式。"; return false; }
        }
        for (auto block : root.child("LexerStyles").children("LexerType")) {
            const std::string language = block.attribute("name").value();
            const auto lexer = themeLexerForLanguage(language);
            // Other editor's unsupported languages do not become fake lexers.
            if (!std::binary_search(names.begin(),names.end(),lexer)) continue;
            for (auto item : block.children("WordsStyle")) {
                int id;
                if (!integer(item.attribute("styleID").value(),id) || !parse(item,lexer,language,id)) { error = "无效语言样式。"; return false; }
            }
        }
        for (const auto &s : candidate.styles) if (s.lexer == "*" && s.style == STYLE_DEFAULT && s.background >= 0) {
            const int luminance = (s.background&255)*299 + ((s.background>>8)&255)*587 + ((s.background>>16)&255)*114;
            if (luminance < 128000) candidate.theme = "Dark";
        }
    }
    if (!validateSettings(candidate) || candidate.styles.empty()) { error = "主题为空或样式超限。"; return false; }
    settings = std::move(candidate); return true;
}
bool exportTheme(const std::string &path,const EditorSettings &settings,std::string &error) {
    if (!validateSettings(settings)) { error = "主题设置无效。"; return false; }
    pugi::xml_document xml;
    auto root = xml.append_child("NotepadSharpTheme");
    root.append_attribute("version") = 2;
    root.append_attribute("base") = settings.theme.c_str();
    root.append_attribute("name") = (settings.importedThemeName.empty() ? settings.theme : settings.importedThemeName).c_str();
    if (settings.caretColour >= 0) root.append_attribute("caret") = rgb(settings.caretColour).c_str();
    if (settings.selectionColour >= 0) root.append_attribute("selection") = rgb(settings.selectionColour).c_str();
    auto styles = settings.styles;
    auto addDefault = [&](const std::string &lexer,int id,int fore,int back) {
        if (std::none_of(styles.begin(),styles.end(),[&](const LanguageStyle &s) { return s.lexer == lexer && s.style == id; }))
            styles.push_back({lexer,id,fore,back,false,false});
    };
    const bool dark = settings.theme == "Dark",solar = settings.theme == "Solarized";
    addDefault("*",STYLE_DEFAULT,dark ? 0xD8D8D8 : solar ? 0x756E58 : 0x202020,dark ? 0x242424 : solar ? 0xE3F6FD : 0xFFFFFF);
    addDefault("*",STYLE_LINENUMBER,dark ? 0xA0A0A0 : 0x606060,dark ? 0x303030 : solar ? 0xD5EEE8 : 0xF3F3F3);
    for (const auto &s : styles) {
        auto item = root.append_child("Style");
        item.append_attribute("lexer") = s.lexer.c_str(); item.append_attribute("id") = s.style;
        if (s.foreground >= 0) item.append_attribute("fore") = rgb(s.foreground).c_str();
        if (s.background >= 0) item.append_attribute("back") = rgb(s.background).c_str();
        item.append_attribute("bold") = s.bold ? 1 : 0; item.append_attribute("italic") = s.italic ? 1 : 0;
        item.append_attribute("language") = s.language.c_str(); item.append_attribute("name") = s.name.c_str();
        item.append_attribute("fontName") = s.fontName.c_str(); item.append_attribute("fontSize") = s.fontSize;
        item.append_attribute("colorStyle") = s.colorStyle; item.append_attribute("keywordClass") = s.keywordClass;
        item.append_attribute("underline") = s.underline; item.append_attribute("inheritFontStyle") = s.inheritFontStyle;
        if (!s.keywords.empty()) item.text().set(s.keywords.c_str());
    }
    std::ostringstream out; xml.save(out,"  ");
    if (out.str().size() > ResourceLimits::mib(settings.resources.themeMiB)) {
        error = "导出主题超过主题资源预算。"; return false;
    }
    return writeFileAtomic(path,out.str(),error);
}
