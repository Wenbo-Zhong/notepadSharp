#pragma once
#include "CustomLanguages.h"
#include "AtomicFile.h"
#include <sstream>

inline void runUdlDuplicateImportTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root=temp/"udl-duplicate-import"; fs::create_directories(root);
    auto first=emptyCustomLanguageTemplate(); first.name="Same 中文"; first.extensions="first"; first.keywords="alpha";
    auto second=first; second.extensions="second"; second.keywords="beta"; second.darkModeTheme=true;
    std::string error,left,right;
    require(serializeUdlXml({first},left,error) && serializeUdlXml({second},right,error),
        "prepare two individually valid original definitions with the same name");
    const auto element=[](const std::string &xml) {
        const auto begin=xml.find("<UserLang "),end=xml.find("</UserLang>",begin);
        require(begin!=std::string::npos && end!=std::string::npos,"serialized UDL contains a complete language element");
        return xml.substr(begin,end+11-begin);
    };
    std::vector<CustomLanguage> languages;
    require(parseUdlXml("<NotepadPlus>"+element(left)+element(right)+"</NotepadPlus>",languages,error) &&
        languages.size()==2 && languages[0].name==languages[1].name && languages[0].keywords=="alpha" &&
        languages[1].keywords=="beta","original XML import preserves both same-name definitions and their order");
    require(customLanguageFor(languages,"",first.name)==&languages[0] &&
        customLanguageFor(languages,"file.second",{},true)==&languages[1],
        "manual lookup follows the original first-name match while extension selection retains each definition");
    const auto output=(root/"duplicates.xml").u8string();
    require(exportUdlXml(output,languages,error),"export retains all same-name definitions");
    std::vector<CustomLanguage> restored;
    require(importUdlXml(output,restored,error) && restored.size()==2 && restored[1].keywords=="beta",
        "same-name definitions survive original XML file roundtrip");
    std::stringstream native;
    require(writeCustomLanguages(native,languages) && readCustomLanguages(native,restored) &&
        restored.size()==2 && restored[0].keywords=="alpha" && restored[1].keywords=="beta",
        "portable native libraries retain both definitions without renaming or merging them");
    const auto directory=root/"state",folder=directory/"userDefineLangs"; fs::create_directories(folder);
    const auto main=(directory/"userDefineLang.xml").u8string(),side=(folder/"same.xml").u8string();
    require(writeFileAtomic(main,left,error) && writeFileAtomic(side,right,error),
        "prepare same-name definitions in two original source files");
    std::vector<CustomLanguageSource> sources;
    require(loadUdlDirectory(directory.u8string(),languages,sources,error) && languages.size()==2 &&
        sources.size()==2 && languages[0].sourceFile==main && languages[1].sourceFile==side,
        "directory loading retains both same-name source files");
    languages[1].keywords="edited beta";
    require(saveUdlDirectory(directory.u8string(),languages,sources,error) &&
        importUdlXml(side,restored,error) && restored.size()==1 && restored[0].keywords=="edited beta" &&
        importUdlXml(main,restored,error) && restored.size()==1 && restored[0].keywords=="alpha",
        "editing the second same-name definition changes only its own original source");
    languages.erase(languages.begin());
    require(saveUdlDirectory(directory.u8string(),languages,sources,error) && !fs::exists(fs::u8path(main)) &&
        importUdlXml(side,restored,error) && restored.size()==1 && restored[0].keywords=="edited beta",
        "removing one same-name definition preserves the other definition and its source");
    require(loadUdlDirectory(directory.u8string(),languages,sources,error) && languages.size()==1 &&
        languages[0].name==first.name && languages[0].keywords=="edited beta",
        "same-name source edits and removal survive a fresh directory load");
    auto invalid=first; invalid.name.push_back('\0');
    require(!validateCustomLanguages({first,invalid}),"accepting duplicate names still rejects invalid text");
}
