#include "Settings.h"
#include "NativeLanguages.h"
#include "ILexer.h"
#include "Lexilla.h"
#include <algorithm>
#include <map>
#include "OriginalLanguageKeywords.inc"

std::vector<std::string> availableLexerNames() {
    std::vector<std::string> result;
    for (int i = 0,count = GetLexerCount();i < count;++i) {
        char name[128]{};
        GetLexerName(i,name,sizeof(name));
        if (*name) result.emplace_back(name);
    }
    result.insert(result.end(),{"go","swift","kotlin"});
    std::sort(result.begin(),result.end()); return result;
}

std::vector<LanguageStyle> defaultLexerStyles(const std::string &lexer,bool dark) {
    std::vector<LanguageStyle> result;
    for (const auto &info : lexerStyleChoices(lexer)) {
        std::string tags = info.tags + ' ' + info.name;
        for (auto &c : tags) if (c >= 'A' && c <= 'Z') c += 'a'-'A';
        const auto has = [&](const char *s) { return tags.find(s) != std::string::npos; };
        LanguageStyle style; style.lexer = lexer; style.style = info.style;
        style.foreground = dark ? 0xD8D8D8 : 0x202020;
        if (has("comment")) style.foreground = dark ? 0x80B080 : 0x008000;
        else if (has("string") || has("character") || has("regex") || has("literal"))
            style.foreground = dark ? 0x90C0E0 : 0x1515A0;
        else if (has("number") || has("numeric")) style.foreground = dark ? 0xB0A0D0 : 0x800080;
        else if (has("keyword") || has("reserved") || has("preprocessor") || has("tag") || has("heading")) {
            style.foreground = dark ? 0xF0BA80 : 0xFF0000; style.bold = true;
        } else if (has("error")) style.foreground = dark ? 0x8080FF : 0x0000C0;
        result.push_back(std::move(style));
    }
    return result;
}

std::string languageSubstyleKeywords(const std::string &language,int group,const EditorSettings &settings) {
    if (group < 0 || group >= 8) return {};
    std::string raw,user;
    const auto index = group+9;
    if (const auto entry = settings.languageDefinitions.find(languagePreferenceIdentity(language));
        entry != settings.languageDefinitions.end()) raw = entry->second.keywords[index];
    else if (const auto entry = originalLanguageKeywords.find(language);entry != originalLanguageKeywords.end())
        raw = entry->second[index];
    if (const auto entry = originalStyleKeywords.find(language);entry != originalStyleKeywords.end())
        user = entry->second[index];
    for (const auto &style : settings.styles)
        if (style.keywordClass == index && matchesLanguageStyle(style,themeLexerForLanguage(language),language))
            user = style.keywords;
    return user.empty() ? raw : raw.empty() ? user : user+" "+raw;
}

std::vector<std::string> lexerKeywordDefaults(const std::string &lexer,const std::string &language,const EditorSettings *settings) {
    static const std::map<std::string,std::string> identities = {
        {"au3","autoit"},{"hypertext","html"},{"phpscript","php"},{"ps","postscript"},{"baan","baanc"},
        {"f77","fortran77"},{"nimrod","nim"},{"vbscript","vb"},{"COBOL","cobol"},{"mysql","sql"}};
    auto identity = language.empty() ? lexer : language;
    if (const auto alias = identities.find(identity);alias != identities.end()) identity = alias->second;
    if (identity == "sttxt") identity = "fcST";
    const auto raw = [&](const std::string &name,int group) -> std::string {
        if (settings) {
            const auto override = settings->languageDefinitions.find(languagePreferenceIdentity(name));
            if (override != settings->languageDefinitions.end()) return override->second.keywords[group];
        }
        const auto source = originalLanguageKeywords.find(name);
        return source == originalLanguageKeywords.end() ? std::string() : source->second[group];
    };
    const auto styled = [&](const std::string &name,int group,const std::string &styleLanguage = std::string()) {
        const auto &styleIdentity = styleLanguage.empty() ? name : styleLanguage;
        std::string user;
        if (const auto source = originalStyleKeywords.find(styleIdentity);source != originalStyleKeywords.end())
            user = source->second[group];
        if (settings) for (const auto &style : settings->styles)
            if (style.keywordClass == group &&
                matchesLanguageStyle(style,themeLexerForLanguage(styleIdentity),styleIdentity)) user = style.keywords;
        const auto base = raw(name,group);
        return user.empty() ? base : base.empty() ? user : user+" "+base;
    };
    if (originalLanguageKeywords.count(identity) || (settings && settings->languageDefinitions.count(languagePreferenceIdentity(identity)))) {
        std::vector<std::string> words(9);
        for (size_t i = 0;i < words.size();++i) words[i] = styled(identity,static_cast<int>(i));
        const bool cpp = identity == "c" || identity == "cpp" || identity == "java" || identity == "cs" ||
            identity == "rc" || identity == "javascript.js" || identity == "typescript" ||
            identity == "actionscript" || identity == "go" || identity == "swift" || identity == "objc";
        if (cpp) {
            words = {styled(identity,0),styled(identity,2),identity == "rc" ? "" : raw("cpp",3),
                identity == "typescript" ? "" : styled(identity,1)};
            if (identity == "objc") words.push_back(styled(identity,3));
        } else if (identity == "xml") {
            words = {"","","","","",styled("xml",0)};
        } else if (identity == "html" || identity == "asp" || identity == "jsp" ||
            (identity == "php" && (lexer == "hypertext" || lexer == "phpscript"))) {
            // setEmbeddedAspLexer combines ASP style words with VB's langs.xml list.
            words = {styled("html",0),styled("javascript",0),styled("vb",0,"asp"),"",
                styled("php",0),styled("html",1)};
        } else if (identity == "json5") {
            words = {styled("json",0),styled("json",1)};
        } else if (identity == "tcl") {
            std::swap(words[1],words[2]);
        }
        while (!words.empty() && words.back().empty()) words.pop_back();
        return words;
    }
    // Only languages absent from the pinned original need an additional word list.
    static const std::map<std::string,std::string> extra = {
        {"kotlin","as break class continue do else false for fun if in interface is null object package return super this throw true try typealias typeof val var when while by catch constructor delegate dynamic field file finally get import init param property receiver set setparam where actual abstract annotation companion const crossinline data enum expect external final infix inline inner internal lateinit noinline open operator out override private protected public reified sealed suspend tailrec vararg"},
        {"julia","baremodule begin break catch const continue do else elseif end export false finally for function global if import let local macro module quote return struct true try using while where mutable primitive abstract type"},
        {"dart","abstract as assert async await break case catch class const continue covariant default deferred do dynamic else enum export extends extension external factory false final finally for Function get hide if implements import in interface is late library mixin new null of on operator part required rethrow return set show static super switch sync this throw true try typedef var void while with yield"},
        {"zig","addrspace align allowzero and anyframe anytype asm async await break callconv catch comptime const continue defer else enum errdefer error export extern fn for if inline linksection noalias noinline nosuspend opaque or orelse packed pub resume return section struct suspend switch test threadlocal try union unreachable usingnamespace var volatile while"},
        {"fsharp","abstract and as assert base begin class default delegate do done downcast downto elif else end exception extern false finally fixed for fun function global if in inherit inline interface internal lazy let match member module mutable namespace new not null of open or override private public rec return sig static struct then to true try type upcast use val void when while with yield"},
    };
    const auto it = extra.find(lexer);
    std::vector<std::string> words(9);
    if (it != extra.end()) words[0] = it->second;
    if (settings) for (const auto &style : settings->styles)
        if (style.keywordClass >= 0 && style.keywordClass < 9 && matchesLanguageStyle(style,lexer,identity)) {
            auto &group = words[style.keywordClass];
            if (!group.empty() && !style.keywords.empty()) group += ' ';
            group += style.keywords;
        }
    while (!words.empty() && words.back().empty()) words.pop_back();
    return words;
}
