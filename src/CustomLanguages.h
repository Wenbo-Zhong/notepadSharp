#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include <iosfwd>
#include <functional>
#include "ResourceLimits.h"

namespace Scintilla { class ILexer5; }
inline constexpr const char *customLanguageTemplateKey = "\x01NotepadSharp UDL template";
struct CustomLanguage {
    static constexpr size_t styleCount = 24;
    struct Delimiter { std::string open, escape, close; };
    std::string name, extensions, keywords, keywords2, operators = "+-*/=<>!&|%{}[]();,:";
    std::string lineComment = "//", blockOpen = "/*", blockClose = "*/", quotes = "\"'";
    std::string foldOpen, foldMiddle, foldClose, lineComments, operatorWords;
    std::array<std::string,6> extraKeywords{};
    std::array<Delimiter,8> delimiters{};
    bool ignoreCase = false;
    bool darkModeTheme = false;
    // XML uses bare extensions or complete dotted filenames; old NSU uses .ext.
    bool literalExtensions = false;
    // Runtime provenance only. Portable libraries/sessions never grant write access to a path.
    std::string sourceFile;
    std::array<bool,8> keywordPrefixes{};
    std::string operatorTokens, lineContinue, lineClose;
    // Code1 uses foldOpen/Middle/Close; these are code2 and comment folders.
    std::array<std::array<std::string,3>,2> folders{};
    // Prefix1, prefix2, extras1, extras2, suffix1, suffix2, range.
    std::array<std::string,7> numbers{};
    int pureLineComment = 0, decimalSeparator = 0;
    bool foldComments = false, foldCompact = true, separateLineStyle = false;
    std::array<uint32_t,styleCount> nesting{};
    // 0..6 preserve v1 IDs; 7..12 keywords 3..8; 13..19 delimiters 2..8.
    // 20: line comments; 21..23: code1, code2, comment folders.
    std::array<int,styleCount> colours{{-1,0x008000,0xFF0000,0xA06000,0x1515A0,0x800080,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,0x008000,-1,-1,-1}};
    std::array<int,styleCount> backgrounds = [] { std::array<int,styleCount> a{}; a.fill(-1); return a; }();
    std::array<int,styleCount> colorStyle = [] { std::array<int,styleCount> a{}; a.fill(3); return a; }();
    std::array<bool,styleCount> stylePresent = [] { std::array<bool,styleCount> a{}; a.fill(true); return a; }();
    std::array<bool,styleCount> inheritFontStyle{};
    std::array<bool,styleCount> bold{}, italic{}, underline{};
    std::array<std::string,styleCount> fonts{};
    std::array<int,styleCount> fontSizes{};
};
std::string customLanguageExtensions(const CustomLanguage &language);
void applyCustomLanguageStyles(const CustomLanguage &language,
    const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send);
CustomLanguage emptyCustomLanguageTemplate();
bool validateCustomLanguages(const std::vector<CustomLanguage> &languages,const ResourceLimits &limits = {});
bool loadCustomLanguages(const std::string &path, std::vector<CustomLanguage> &languages,const ResourceLimits &limits = {});
bool saveCustomLanguages(const std::string &path, const std::vector<CustomLanguage> &languages,const ResourceLimits &limits = {});
bool writeCustomLanguages(std::ostream &out, const std::vector<CustomLanguage> &languages,const ResourceLimits &limits = {});
bool readCustomLanguages(std::istream &in, std::vector<CustomLanguage> &languages,const ResourceLimits &limits = {});
bool importUdlXml(const std::string &path, std::vector<CustomLanguage> &languages, std::string &error,const ResourceLimits &limits = {});
bool exportUdlXml(const std::string &path, const std::vector<CustomLanguage> &languages, std::string &error,const ResourceLimits &limits = {});
bool parseUdlXml(const std::string &bytes,std::vector<CustomLanguage> &languages,std::string &error,const ResourceLimits &limits = {});
bool serializeUdlXml(const std::vector<CustomLanguage> &languages,std::string &bytes,std::string &error,const ResourceLimits &limits = {});
struct CustomLanguageSource {
    std::string path,bytes;
    std::vector<CustomLanguage> languages;
    bool native = false;
};
bool loadUdlDirectory(const std::string &directory,std::vector<CustomLanguage> &languages,
    std::vector<CustomLanguageSource> &sources,std::string &error,const ResourceLimits &limits = {});
bool saveUdlDirectory(const std::string &directory,std::vector<CustomLanguage> &languages,
    std::vector<CustomLanguageSource> &sources,std::string &error,const ResourceLimits &limits = {});
const CustomLanguage *customLanguageFor(const std::vector<CustomLanguage> &languages,
                                       const std::string &path, const std::string &manual = {},bool dark = false);
struct UdlLimits { size_t nesting = 4096,states = 1000000; };
Scintilla::ILexer5 *createCustomLexer(const CustomLanguage &language,const UdlLimits &limits = {});
