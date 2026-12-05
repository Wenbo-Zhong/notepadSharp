#include "CustomLanguages.h"
#include "UdlTokens.h"
#include "AtomicFile.h"
#include "pugixml.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <map>
#include <set>
#include <charconv>

namespace {
std::string normalized(const std::string &text) {
    std::istringstream in(text); std::string word,result;
    while (in >> word) { if (!result.empty()) result += ' '; result += word; } return result;
}
bool number(const char *text,int &value,int base = 10) {
    const std::string s = text;
    const auto r = std::from_chars(s.data(),s.data()+s.size(),value,base);
    return !s.empty() && r.ec == std::errc() && r.ptr == s.data()+s.size();
}
bool colour(const char *text,int &value) {
    const std::string s = text;
    // The original Style default is COLORREF(-1), which Scintilla renders white.
    // Native libraries use -1 as an inheritance marker; XML exports disable that
    // color bit so their roundtrip keeps the native meaning.
    if (s.empty() || s == "-1" || s == "FFFFFFFF" || s == "ffffffff") { value = 0xffffff; return true; }
    int rgb;
    if (s.size() != 6 || !number(text,rgb,16) || rgb < 0 || rgb > 0xFFFFFF) return false;
    value = ((rgb&255)<<16)|(rgb&0xFF00)|((rgb>>16)&255); return true;
}
std::string colour(int bgr) {
    if (bgr < 0) return "-1";
    std::ostringstream out; out << std::hex << std::setw(6) << std::setfill('0')
        << (((bgr&255)<<16)|(bgr&0xFF00)|((bgr>>16)&255)); return out.str();
}
// UDL encodes each field as two digits followed immediately by its value.
bool fields(const std::string &text,size_t count,std::vector<std::string> &result) {
    result.assign(count,{});
    size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && text[i] == ' ') ++i;
        if (i == text.size()) break;
        if (text.size()-i < 2 || text[i] < '0' || text[i] > '9' || text[i+1] < '0' || text[i+1] > '9') return false;
        const size_t index = (text[i]-'0')*10+text[i+1]-'0'; i += 2;
        if (index >= count) return false;
        size_t end;
        if (text.compare(i,2,"((") == 0) {
            end = text.find("))",i+2);
            if (end == std::string::npos) return false;
            end += 2;
        } else { end = text.find(' ',i); if (end == std::string::npos) end = text.size(); }
        if (!result[index].empty()) result[index] += ' ';
        result[index] += text.substr(i,end-i); i = end;
        if (i < text.size() && text[i] != ' ') return false;
    }
    return true;
}
const char *numberNames[] = {"Numbers, prefix1","Numbers, prefix2","Numbers, extras1","Numbers, extras2",
    "Numbers, suffix1","Numbers, suffix2","Numbers, range"};
const char *styleNames[] = {"DEFAULT","COMMENTS","KEYWORDS1","KEYWORDS2","DELIMITERS1","NUMBERS","OPERATORS",
    "KEYWORDS3","KEYWORDS4","KEYWORDS5","KEYWORDS6","KEYWORDS7","KEYWORDS8",
    "DELIMITERS2","DELIMITERS3","DELIMITERS4","DELIMITERS5","DELIMITERS6","DELIMITERS7","DELIMITERS8",
    "LINE COMMENTS","FOLDER IN CODE1","FOLDER IN CODE2","FOLDER IN COMMENT"};
const int styleIds[] = {0,1,4,5,16,3,12,6,7,8,9,10,11,17,18,19,20,21,22,23,2,13,14,15};
std::string keywordName(std::string name) {
    static const std::map<std::string,std::string> aliases{
        {"Operators","Operators1"},{"Folder+","Folders in code1 open"},{"Folder-","Folders in code1 close"},
        {"Words1","Keywords1"},{"Words2","Keywords2"},{"Words3","Keywords3"},{"Words4","Keywords4"},
        {"Numbers, additional","Numbers, range"},{"Numbers, prefixes","Numbers, prefix2"},
        {"Numbers, extras with prefixes","Numbers, extras2"},{"Numbers, suffixes","Numbers, suffix2"}};
    const auto found = aliases.find(name);
    if (found != aliases.end()) return found->second;
    const auto comma = name.find(", ");
    if (name.compare(0,8,"Folders ") == 0 && comma != std::string::npos) name.erase(comma,1);
    return name;
}
std::string legacyStyleName(const std::string &name) {
    static const std::map<std::string,std::string> aliases{
        {"FOLDEROPEN","FOLDER IN CODE1"},{"FOLDERCLOSE","FOLDER IN CODE1"},
        {"KEYWORD1","KEYWORDS1"},{"KEYWORD2","KEYWORDS2"},{"KEYWORD3","KEYWORDS3"},{"KEYWORD4","KEYWORDS4"},
        {"COMMENT","COMMENTS"},{"COMMENT LINE","LINE COMMENTS"},{"NUMBER","NUMBERS"},{"OPERATOR","OPERATORS"},
        {"DELIMINER1","DELIMITERS1"},{"DELIMINER2","DELIMITERS2"},{"DELIMINER3","DELIMITERS3"}};
    const auto found = aliases.find(name); return found == aliases.end() ? name : found->second;
}
bool legacyComments(const std::string &text,std::string &result) {
    std::istringstream in(text); std::string token; result.clear();
    while (in >> token) {
        if (token[0] < '0' || token[0] > '2') return false;
        if (!result.empty()) result += ' ';
        result += std::string(token[0] == '0' ? "00" : token[0] == '1' ? "03" : "04")+token.substr(1);
    }
    result += " 01 02"; return true;
}
std::string encoded(size_t index,const std::string &raw) {
    std::string out; size_t i = 0;
    // Keep ((alternatives)) together when prefixing each paired branch.
    while (i < raw.size()) {
        while (i < raw.size() && raw[i] == ' ') ++i;
        if (i == raw.size()) break;
        size_t end = raw.compare(i,2,"((") == 0 ? raw.find("))",i+2)+2 : raw.find(' ',i);
        if (end == std::string::npos) end = raw.size();
        std::ostringstream prefix; prefix << std::setw(2) << std::setfill('0') << index;
        if (!out.empty()) out += ' ';
        out += prefix.str()+raw.substr(i,end-i); i = end;
    }
    if (out.empty()) { std::ostringstream prefix; prefix << std::setw(2) << std::setfill('0') << index; out = prefix.str(); }
    return out;
}
}
bool importUdlXml(const std::string &path,std::vector<CustomLanguage> &languages,std::string &error,const ResourceLimits &limits) {
    error.clear();
    std::error_code ec; const auto size = std::filesystem::file_size(std::filesystem::u8path(path),ec);
    if (ec || size > ResourceLimits::mib(limits.udlLibraryMiB)) { error = "UDL 文件不可读或超过自定义语言库资源预算。"; return false; }
    std::string bytes;
    if (!readFileBounded(path,ResourceLimits::mib(limits.udlLibraryMiB),bytes,error)) return false;
    return parseUdlXml(bytes,languages,error,limits);
}
bool parseUdlXml(const std::string &bytes,std::vector<CustomLanguage> &languages,std::string &error,const ResourceLimits &limits) {
    error.clear();
    if (bytes.size() > ResourceLimits::mib(limits.udlLibraryMiB)) { error = "UDL XML 超过语言库资源预算。"; return false; }
    pugi::xml_document xml;
    if (!xml.load_buffer(bytes.data(),bytes.size(),pugi::parse_default,pugi::encoding_utf8)) {
        error = "UDL XML 损坏。"; return false;
    }
    auto root = xml.child("NotepadPlus");
    if (!root) { error = "需要 Notepad++ UDL XML。"; return false; }
    std::vector<CustomLanguage> result;
    for (auto item : root.children("UserLang")) {
        if (result.size() >= ResourceLimits::mib(limits.udlLibraryMiB)/sizeof(CustomLanguage)) {
            error = "UDL 语言库超过资源预算。"; return false;
        }
        const std::string version = item.attribute("udlVersion").as_string();
        const bool legacy = version.empty() || version == "1.0" || version == "1.1";
        if (!legacy && version != "2.0" && version != "2.1") { error = "无法识别 UDL 版本："+version; return false; }
        CustomLanguage l; l.name = item.attribute("name").as_string();
        l.extensions = normalized(item.attribute("ext").as_string());
        l.literalExtensions = true;
        l.colours.fill(-1); l.stylePresent.fill(false); l.inheritFontStyle.fill(true);
        l.darkModeTheme = std::string(item.attribute("darkModeTheme").value()) == "yes";
        l.quotes.clear(); l.lineComment.clear(); l.blockOpen.clear(); l.blockClose.clear();
        l.operators.clear();
        const auto global = item.child("Settings").child("Global");
        l.ignoreCase = std::string(global.attribute("caseIgnored").value()) == "yes";
        if (global.attribute("forcePureLC") && !number(global.attribute("forcePureLC").value(),l.pureLineComment)) {
            error = "UDL 行注释位置无效。"; return false;
        }
        l.foldComments = std::string(global.attribute("allowFoldOfComments").value()) == "yes";
        l.foldCompact = std::string(global.attribute("foldCompact").value()) == "yes";
        const std::string decimal = global.attribute("decimalSeparator").value();
        if (!decimal.empty()) {
            if (decimal == "0" || decimal == "1" || decimal == "2") l.decimalSeparator = decimal[0]-'0';
            else { error = "UDL 小数点设置无效。"; return false; }
        }
        l.separateLineStyle = true;
        for (int i = 0; i < (legacy ? 4 : 8); ++i)
            l.keywordPrefixes[i] = std::string(item.child("Settings").child("Prefix").attribute(
                ((legacy ? "words" : "Keywords")+std::to_string(i+1)).c_str()).value()) == "yes";
        std::map<std::string,std::string> lists;
        for (auto entry : item.child("KeywordLists").children("Keywords")) {
            std::string name = keywordName(entry.attribute("name").value()), value = normalized(entry.text().get());
            if (name == "Comment") {
                if (!legacyComments(value,value)) { error = "旧 UDL 注释字段损坏。"; return false; }
                name = "Comments";
            }
            if (version.empty() && name == "Delimiters" && !value.empty()) {
                if (value.size() != 6) { error = "旧 UDL 字符串分隔符必须包含六个字符。"; return false; }
                std::string converted;
                for (size_t d = 0;d < 8;++d) {
                    const auto open = d < 3 && value[d] != '0' ? value.substr(d,1) : std::string();
                    const auto close = d < 3 && value[d+3] != '0' ? value.substr(d+3,1) : std::string();
                    if (!converted.empty()) converted += ' ';
                    converted += encoded(d*3,open)+" "+encoded(d*3+1,{})+" "+encoded(d*3+2,close);
                }
                value = std::move(converted);
            }
            if (!lists.emplace(name,std::move(value)).second) { error = "UDL 关键字组重复。"; return false; }
        }
        l.keywords = lists["Keywords1"]; l.keywords2 = lists["Keywords2"];
        for (size_t i = 0; i < l.extraKeywords.size(); ++i) l.extraKeywords[i] = lists["Keywords"+std::to_string(i+3)];
        l.operatorWords = lists["Operators2"];
        l.operatorTokens = lists["Operators1"];
        l.foldOpen = lists["Folders in code1 open"]; l.foldMiddle = lists["Folders in code1 middle"]; l.foldClose = lists["Folders in code1 close"];
        for (int g = 0; g < 2; ++g) for (int k = 0; k < 3; ++k)
            l.folders[g][k] = lists[std::string(g == 0 ? "Folders in code2" : "Folders in comment")+
                (k == 0 ? " open" : k == 1 ? " middle" : " close")];
        for (size_t i = 0; i < l.numbers.size(); ++i) l.numbers[i] = lists[numberNames[i]];
        std::vector<std::string> tokens;
        if (!fields(lists["Comments"],5,tokens)) { error = "UDL 注释分隔符损坏。"; return false; }
        l.lineComments = tokens[0]; l.blockOpen = tokens[3]; l.blockClose = tokens[4];
        l.lineContinue = tokens[1]; l.lineClose = tokens[2];
        if (!fields(lists["Delimiters"],24,tokens)) { error = "UDL 字符串分隔符损坏。"; return false; }
        for (size_t i = 0; i < 8; ++i) {
            l.delimiters[i] = {tokens[i*3],tokens[i*3+1],tokens[i*3+2]};
        }
        std::set<int> seenStyles;
        for (auto entry : item.child("Styles").children("WordsStyle")) {
            const std::string rawName = entry.attribute("name").value();
            const std::string name = legacyStyleName(rawName);
            int style = -1;
            for (size_t i = 0; i < l.styleCount; ++i) if (name == styleNames[i]) style = static_cast<int>(i);
            if (style < 0) continue;
            if (!seenStyles.insert(style).second && rawName != "FOLDERCLOSE") { error = "UDL 样式重复。"; return false; }
            int font = -1, nesting = 0;
            if (!colour(entry.attribute("fgColor").value(),l.colours[style]) ||
                !colour(entry.attribute("bgColor").value(),l.backgrounds[style]) ||
                (entry.attribute("fontStyle") && !number(entry.attribute("fontStyle").value(),font)) ||
                (entry.attribute("colorStyle") && !number(entry.attribute("colorStyle").value(),l.colorStyle[style])) ||
                (entry.attribute("nesting") && !number(entry.attribute("nesting").value(),nesting)) ||
                (entry.attribute("fontSize") && *entry.attribute("fontSize").value() && !number(entry.attribute("fontSize").value(),l.fontSizes[style])) ||
                nesting < 0 || font < -1 || font > 7) { error = "UDL 样式损坏。"; return false; }
            l.stylePresent[style] = true; l.inheritFontStyle[style] = font == -1;
            if (l.fontSizes[style] == -1) l.fontSizes[style] = 0;
            l.nesting[style] = static_cast<uint32_t>(nesting);
            l.bold[style] = font >= 0 && (font&1); l.italic[style] = font >= 0 && (font&2); l.underline[style] = font >= 0 && (font&4);
            l.fonts[style] = entry.attribute("fontName").value();
        }
        result.push_back(std::move(l));
    }
    if (!validateCustomLanguages(result,limits)) {
        error = "UDL 配置为空、冲突或超限；跨词关键字须有完整引号。现有语言库保持不变。"; return false;
    }
    languages = std::move(result); return true;
}
bool exportUdlXml(const std::string &path,const std::vector<CustomLanguage> &languages,std::string &error,const ResourceLimits &limits) {
    std::string bytes;
    return serializeUdlXml(languages,bytes,error,limits) && writeFileAtomic(path,bytes,error);
}
bool serializeUdlXml(const std::vector<CustomLanguage> &languages,std::string &bytes,std::string &error,const ResourceLimits &limits) {
    error.clear();
    if (!validateCustomLanguages(languages,limits)) { error = "自定义语言设置无效或超过资源预算。"; return false; }
    pugi::xml_document xml; auto root = xml.append_child("NotepadPlus");
    for (const auto &l : languages) {
        auto item = root.append_child("UserLang");
        item.append_attribute("name") = l.name.c_str(); item.append_attribute("udlVersion") = "2.1";
        if (l.darkModeTheme) item.append_attribute("darkModeTheme") = "yes";
        const auto extensions = customLanguageExtensions(l);
        item.append_attribute("ext") = extensions.c_str();
        auto settings = item.append_child("Settings");
        auto global = settings.append_child("Global");
        global.append_attribute("caseIgnored") = l.ignoreCase ? "yes" : "no";
        global.append_attribute("forcePureLC") = l.pureLineComment;
        global.append_attribute("allowFoldOfComments") = l.foldComments ? "yes" : "no";
        global.append_attribute("foldCompact") = l.foldCompact ? "yes" : "no";
        global.append_attribute("decimalSeparator") = l.decimalSeparator;
        auto prefix = settings.append_child("Prefix");
        for (size_t i = 0; i < 8; ++i) prefix.append_attribute(("Keywords"+std::to_string(i+1)).c_str()) = l.keywordPrefixes[i] ? "yes" : "no";
        auto lists = item.append_child("KeywordLists");
        auto list = [&](const std::string &name,const std::string &value) {
            auto entry = lists.append_child("Keywords"); entry.append_attribute("name") = name.c_str(); entry.text() = value.c_str();
        };
        list("Keywords1",l.keywords); list("Keywords2",l.keywords2);
        for (size_t i = 0; i < 6; ++i) list("Keywords"+std::to_string(i+3),l.extraKeywords[i]);
        std::string operators; for (char c : l.operators) { if (!operators.empty()) operators += ' '; operators += c; }
        if (!operators.empty() && !l.operatorTokens.empty()) operators += ' ';
        list("Operators1",operators+l.operatorTokens); list("Operators2",l.operatorWords);
        list("Folders in code1 open",l.foldOpen); list("Folders in code1 middle",l.foldMiddle); list("Folders in code1 close",l.foldClose);
        for (int g = 0; g < 2; ++g) for (int k = 0; k < 3; ++k)
            list(std::string(g == 0 ? "Folders in code2" : "Folders in comment")+(k == 0 ? " open" : k == 1 ? " middle" : " close"),l.folders[g][k]);
        for (size_t i = 0; i < l.numbers.size(); ++i) list(numberNames[i],l.numbers[i]);
        std::string lineComments = l.lineComments;
        if (!lineComments.empty() && !l.lineComment.empty()) lineComments += ' ';
        lineComments += l.lineComment;
        list("Comments",encoded(0,lineComments)+" "+encoded(1,l.lineContinue)+" "+encoded(2,l.lineClose)+" "+
            encoded(3,l.blockOpen)+" "+encoded(4,l.blockClose));
        std::string delimiters;
        auto add = [&](size_t index,const std::string &value) {
            if (!delimiters.empty()) delimiters += ' ';
            delimiters += encoded(index,value);
        };
        size_t quote = 0;
        for (size_t i = 0; i < 8; ++i) {
            auto d = l.delimiters[i];
            if (d.open.empty() && quote < l.quotes.size()) { d.open = d.close = l.quotes.substr(quote++,1); d.escape = "\\"; }
            add(i*3,d.open); add(i*3+1,d.escape); add(i*3+2,d.close);
        }
        list("Delimiters",delimiters);
        auto styles = item.append_child("Styles");
        for (size_t i = 0; i < l.colours.size(); ++i) {
            const size_t source = i == 20 && !l.separateLineStyle ? 1 : i;
            if (!l.stylePresent[source]) continue;
            auto s = styles.append_child("WordsStyle"); s.append_attribute("name") = styleNames[i];
            s.append_attribute("styleID") = styleIds[i]; s.append_attribute("fgColor") = colour(l.colours[source]).c_str();
            s.append_attribute("bgColor") = colour(l.backgrounds[source]).c_str();
            s.append_attribute("colorStyle") = l.colorStyle[source]&
                (l.colours[source] < 0 ? ~1 : ~0)&(l.backgrounds[source] < 0 ? ~2 : ~0);
            s.append_attribute("fontStyle") = l.inheritFontStyle[source] ? -1 :
                (l.bold[source] ? 1 : 0)|(l.italic[source] ? 2 : 0)|(l.underline[source] ? 4 : 0);
            s.append_attribute("nesting") = l.nesting[source];
            s.append_attribute("fontName") = l.fonts[source].c_str(); s.append_attribute("fontSize") = l.fontSizes[source];
        }
    }
    std::ostringstream out; xml.save(out,"  ");
    if (out.str().size() > ResourceLimits::mib(limits.udlLibraryMiB)) { error = "UDL XML 超过语言库资源预算。"; return false; }
    bytes = out.str(); return true;
}
