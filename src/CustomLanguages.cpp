#include "CustomLanguages.h"
#include "UdlTokens.h"
#include "AtomicFile.h"
#include "TextEncoding.h"
#include "Scintilla.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>

namespace {
std::string lower(std::string text) {
    for (auto &c : text) if (c >= 'A' && c <= 'Z') c += 'a'-'A';
    return text;
}
std::set<std::string> words(const std::string &text) {
    std::istringstream in(text); std::set<std::string> result; std::string word;
    while (in >> word) result.insert(word);
    return result;
}
bool valid(const std::string &text,size_t limit) {
    std::string checked,error;
    return text.size() <= limit && text.find('\0') == std::string::npos &&
        text.find_first_of("\r\n") == std::string::npos && TextEncoding::encode(text,"UTF-8",checked,error);
}
bool delimiterFields(size_t limit,const std::string &open,const std::string &close,const std::string &escape = {}) {
    std::vector<std::vector<std::string>> a,b,c;
    // Upstream pads missing close/escape branches with empty lists. Additional
    // closing branches remain valid data even when no opener references them.
    return valid(open,limit) && valid(close,limit) && valid(escape,limit) &&
        Udl::groups(open,a) && Udl::groups(close,b) && Udl::groups(escape,c);
}
}
CustomLanguage emptyCustomLanguageTemplate() {
    CustomLanguage language;
    language.name = "new user define";
    language.operators.clear(); language.lineComment.clear();
    language.blockOpen.clear(); language.blockClose.clear(); language.quotes.clear();
    language.foldCompact = false; language.separateLineStyle = true;
    language.literalExtensions = true; language.stylePresent.fill(false);
    language.inheritFontStyle.fill(true);
    language.colours.fill(-1);
    return language;
}
bool validateCustomLanguages(const std::vector<CustomLanguage> &languages,const ResourceLimits &limits) {
    const auto budget = ResourceLimits::mib(limits.udlLibraryMiB);
    if (languages.size() > budget/sizeof(CustomLanguage)) return false;
    uint64_t used = languages.size()*sizeof(CustomLanguage);
    for (const auto &l : languages) {
        for (const auto *s : {&l.name,&l.extensions,&l.keywords,&l.keywords2,&l.operators,&l.lineComment,
            &l.blockOpen,&l.blockClose,&l.quotes,&l.foldOpen,&l.foldMiddle,&l.foldClose,&l.lineComments,
            &l.operatorWords,&l.operatorTokens,&l.lineContinue,&l.lineClose}) used += s->size();
        for (const auto &s : l.extraKeywords) used += s.size();
        for (const auto &s : l.numbers) used += s.size();
        for (const auto &s : l.fonts) used += s.size();
        for (const auto &g : l.folders) for (const auto &s : g) used += s.size();
        for (const auto &d : l.delimiters) used += d.open.size()+d.close.size()+d.escape.size();
        if (used > budget) return false;
        // Original XML stores names as strings. Its dialog accepts 63 UTF-16
        // units, which can exceed 128 UTF-8 bytes. Use the library budget.
        // Imported UDLs can share names. The original name lookup chooses the
        // first definition; only interactive creation/renaming rejects a clash.
        if (l.name.empty() || !valid(l.name,budget) ||
            !valid(l.extensions,1024) || !valid(l.keywords,32768) || !valid(l.keywords2,32768) ||
            !valid(l.operators,256) || !valid(l.lineComment,16) || !delimiterFields(budget,l.blockOpen,l.blockClose) ||
            !valid(l.quotes,4) || l.quotes.find_first_not_of("\"'`") != std::string::npos ||
            l.pureLineComment < 0 || l.pureLineComment > 2 || l.decimalSeparator < 0 || l.decimalSeparator > 2) return false;
        for (const auto *text : {&l.foldOpen,&l.foldMiddle,&l.foldClose,&l.lineComments,&l.operatorWords,
            &l.operatorTokens,&l.lineContinue,&l.lineClose}) if (!valid(*text,budget)) return false;
        std::vector<std::vector<std::string>> a,b,c;
        if (!Udl::groups(l.lineComments,a) || !Udl::groups(l.lineContinue,b) || !Udl::groups(l.lineClose,c)) return false;
        std::vector<std::string> tokens;
        for (const auto *text : {&l.keywords,&l.keywords2,&l.operatorWords})
            if (!Udl::backwardTokens(*text,tokens)) return false;
        for (const auto &text : l.extraKeywords)
            if (!valid(text,32768) || !Udl::backwardTokens(text,tokens)) return false;
        for (const auto &d : l.delimiters) if (!delimiterFields(budget,d.open,d.close,d.escape)) return false;
        for (const auto &g : l.folders) for (const auto &s : g)
            if (!valid(s,budget) || !Udl::backwardTokens(s,tokens)) return false;
        for (const auto &s : l.numbers) if (!valid(s,budget)) return false;
        for (auto colour : l.colours) if (colour < -1 || colour > 0xFFFFFF) return false;
        for (auto colour : l.backgrounds) if (colour < -1 || colour > 0xFFFFFF) return false;
        for (size_t i = 0; i < l.styleCount; ++i)
            if (!valid(l.fonts[i],128) || l.fontSizes[i] < 0 || l.fontSizes[i] > 200 || l.nesting[i] > Udl::allMask ||
                l.colorStyle[i] < 0 || l.colorStyle[i] > 3) return false;
        for (const auto &ext : words(lower(l.extensions))) {
            if (ext == "." || ext.find_first_of("/\\*?;") != std::string::npos) return false;
        }
    }
    return true;
}
bool saveCustomLanguages(const std::string &path,const std::vector<CustomLanguage> &languages,const ResourceLimits &limits) {
    std::ostringstream out;
    if (!writeCustomLanguages(out,languages,limits) || out.str().size() > ResourceLimits::mib(limits.udlLibraryMiB)) return false;
    std::string error; return writeFileAtomic(path,out.str(),error);
}
bool writeCustomLanguages(std::ostream &out,const std::vector<CustomLanguage> &languages,const ResourceLimits &limits) {
    if (!validateCustomLanguages(languages,limits)) return false;
    out << "NotepadSharpLanguages5\n" << languages.size() << '\n';
    for (const auto &l : languages) {
        for (const auto *s : {&l.name,&l.extensions,&l.keywords,&l.keywords2,&l.operators,&l.lineComment,&l.blockOpen,&l.blockClose,&l.quotes})
            out << std::quoted(*s) << ' ';
        out << l.ignoreCase; for (auto c : l.colours) out << ' ' << c; out << '\n';
        for (const auto *s : {&l.foldOpen,&l.foldMiddle,&l.foldClose,&l.lineComments,&l.operatorWords}) out << std::quoted(*s) << ' ';
        for (const auto &s : l.extraKeywords) out << std::quoted(s) << ' ';
        for (const auto &d : l.delimiters) out << std::quoted(d.open) << ' ' << std::quoted(d.escape) << ' ' << std::quoted(d.close) << ' ';
        for (auto c : l.backgrounds) out << c << ' ';
        for (auto b : l.bold) out << b << ' ';
        for (auto b : l.italic) out << b << ' ';
        out << '\n';
        for (auto b : l.keywordPrefixes) out << b << ' ';
        for (const auto *s : {&l.operatorTokens,&l.lineContinue,&l.lineClose}) out << std::quoted(*s) << ' ';
        for (const auto &g : l.folders) for (const auto &s : g) out << std::quoted(s) << ' ';
        for (const auto &s : l.numbers) out << std::quoted(s) << ' ';
        out << l.pureLineComment << ' ' << l.decimalSeparator << ' ' << l.foldComments << ' ' << l.foldCompact << ' ' << l.separateLineStyle << ' ';
        for (size_t i = 0; i < l.styleCount; ++i)
            out << l.nesting[i] << ' ' << l.underline[i] << ' ' << std::quoted(l.fonts[i]) << ' ' << l.fontSizes[i] << ' ';
        out << '\n' << l.darkModeTheme << '\n';
        out << l.literalExtensions;
        for (size_t i = 0; i < l.styleCount; ++i)
            out << ' ' << l.colorStyle[i] << ' ' << l.stylePresent[i] << ' ' << l.inheritFontStyle[i];
        out << '\n';
    }
    return bool(out);
}
bool loadCustomLanguages(const std::string &path,std::vector<CustomLanguage> &languages,const ResourceLimits &limits) {
    std::error_code ec; const auto size = std::filesystem::file_size(std::filesystem::u8path(path),ec);
    if (ec || size > ResourceLimits::mib(limits.udlLibraryMiB)) return false;
    std::ifstream in(std::filesystem::u8path(path),std::ios::binary);
    std::vector<CustomLanguage> result;
    if (!readCustomLanguages(in,result,limits)) return false;
    in >> std::ws; if (!in.eof()) return false;
    languages = std::move(result); return true;
}
bool readCustomLanguages(std::istream &in,std::vector<CustomLanguage> &languages,const ResourceLimits &limits) {
    in >> std::ws;
    std::string magic; size_t count = 0; std::getline(in,magic);
    if ((magic != "NotepadSharpLanguages1" && magic != "NotepadSharpLanguages2" && magic != "NotepadSharpLanguages3" &&
         magic != "NotepadSharpLanguages4" && magic != "NotepadSharpLanguages5") ||
        !(in >> count) || count > ResourceLimits::mib(limits.udlLibraryMiB)/sizeof(CustomLanguage)) return false;
    const int version = magic.back()-'0';
    const size_t styles = version == 1 ? 7 : version == 2 ? 20 : CustomLanguage::styleCount;
    std::vector<CustomLanguage> result(count);
    for (auto &l : result) {
        for (auto *s : {&l.name,&l.extensions,&l.keywords,&l.keywords2,&l.operators,&l.lineComment,&l.blockOpen,&l.blockClose,&l.quotes})
            if (!(in >> std::quoted(*s))) return false;
        if (!(in >> l.ignoreCase)) return false;
        for (size_t i = 0; i < styles; ++i) if (!(in >> l.colours[i])) return false;
        if (version >= 2) {
            for (auto *s : {&l.foldOpen,&l.foldMiddle,&l.foldClose,&l.lineComments,&l.operatorWords}) if (!(in >> std::quoted(*s))) return false;
            for (auto &s : l.extraKeywords) if (!(in >> std::quoted(s))) return false;
            for (auto &d : l.delimiters) if (!(in >> std::quoted(d.open) >> std::quoted(d.escape) >> std::quoted(d.close))) return false;
            for (size_t i = 0; i < styles; ++i) if (!(in >> l.backgrounds[i])) return false;
            for (size_t i = 0; i < styles; ++i) if (!(in >> l.bold[i])) return false;
            for (size_t i = 0; i < styles; ++i) if (!(in >> l.italic[i])) return false;
        }
        if (version >= 3) {
            for (auto &b : l.keywordPrefixes) if (!(in >> b)) return false;
            for (auto *s : {&l.operatorTokens,&l.lineContinue,&l.lineClose}) if (!(in >> std::quoted(*s))) return false;
            for (auto &g : l.folders) for (auto &s : g) if (!(in >> std::quoted(s))) return false;
            for (auto &s : l.numbers) if (!(in >> std::quoted(s))) return false;
            if (!(in >> l.pureLineComment >> l.decimalSeparator >> l.foldComments >> l.foldCompact >> l.separateLineStyle)) return false;
            for (size_t i = 0; i < styles; ++i)
                if (!(in >> l.nesting[i] >> l.underline[i] >> std::quoted(l.fonts[i]) >> l.fontSizes[i])) return false;
        }
        if (version >= 4 && !(in >> l.darkModeTheme)) return false;
        if (version >= 5) {
            if (!(in >> l.literalExtensions)) return false;
            for (size_t i = 0; i < l.styleCount; ++i)
                if (!(in >> l.colorStyle[i] >> l.stylePresent[i] >> l.inheritFontStyle[i])) return false;
        }
    }
    if (!validateCustomLanguages(result,limits)) return false;
    languages = std::move(result); return true;
}
std::string customLanguageExtensions(const CustomLanguage &language) {
    std::istringstream in(language.extensions); std::string word,result;
    while (in >> word) {
        if (!language.literalExtensions && word.front() == '.') word.erase(0,1);
        if (!result.empty()) result += ' ';
        result += word;
    }
    return result;
}
void applyCustomLanguageStyles(const CustomLanguage &l,
    const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send) {
    for (size_t i = 0; i < l.styleCount; ++i) {
        if (!l.stylePresent[i]) continue;
        if ((l.colorStyle[i]&1) && l.colours[i] >= 0) send(SCI_STYLESETFORE,i,l.colours[i]);
        if ((l.colorStyle[i]&2) && l.backgrounds[i] >= 0) send(SCI_STYLESETBACK,i,l.backgrounds[i]);
        if (!l.inheritFontStyle[i]) {
            send(SCI_STYLESETBOLD,i,l.bold[i]); send(SCI_STYLESETITALIC,i,l.italic[i]);
            send(SCI_STYLESETUNDERLINE,i,l.underline[i]);
        }
        if (!l.fonts[i].empty()) send(SCI_STYLESETFONT,i,reinterpret_cast<intptr_t>(l.fonts[i].c_str()));
        if (l.fontSizes[i]) send(SCI_STYLESETSIZE,i,l.fontSizes[i]);
    }
}
const CustomLanguage *customLanguageFor(const std::vector<CustomLanguage> &languages,const std::string &path,const std::string &manual,bool dark) {
    const auto file = lower(std::filesystem::u8path(path).filename().u8string());
    auto ext = lower(std::filesystem::u8path(path).extension().u8string());
    if (!ext.empty()) ext.erase(0,1);
    const CustomLanguage *matched = nullptr;
    for (const auto &l : languages) {
        if (!manual.empty()) { if (l.name == manual) return &l; continue; }
        for (const auto &word : words(lower(customLanguageExtensions(l)))) {
            const bool fullName = file.find('.') != std::string::npos && word == file;
            if (word != ext && !fullName) continue;
            matched = &l;
            if (l.darkModeTheme == dark) return matched;
        }
    }
    return matched;
}
