#pragma once
#include "Navigator.h"
#include <filesystem>

// Language IDs refer to Notepad++ LangType, not to menu offsets or shared lexers.
struct FunctionAssociation {
    int languageId = -1;
    std::string userLanguage, file;
};
std::string functionLanguageIdentity(const std::string &language);
std::string functionLanguageForId(int id);
std::filesystem::path functionRulePath(const std::string &directory,const std::string &language);
bool parseFunctionAssociations(const std::string &xml,std::vector<FunctionAssociation> &associations,
    std::string &error,const ResourceLimits &limits = {});
// An empty parser selects the packaged/default parser; failures never silently fall back.
bool loadConfiguredFunctionParser(const std::string &directory,const std::string &language,
    std::shared_ptr<FunctionParser> &parser,std::string &error,const ResourceLimits &limits = {});
// Validates every effective reference before publishing an atomic map. Source rules are copied.
bool importFunctionAssociations(const std::string &path,const std::string &directory,bool writable,
    std::string &error,const ResourceLimits &limits = {});
// A null XML resets this language without deleting rules shared by another association.
bool setConfiguredFunctionRule(const std::string &directory,const std::string &language,
    const std::string *xml,bool writable,std::string &error,const ResourceLimits &limits = {});
