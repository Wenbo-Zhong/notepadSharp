#pragma once
#include "Settings.h"
#include "pugixml.hpp"

bool importDialogTranslations(pugi::xml_node node,EditorSettings &settings,
    size_t &translated,std::string &error);
bool importNativeLanguageTranslations(pugi::xml_node language,EditorSettings &settings,
    size_t &translated,std::string &error);
const DialogTranslation *dialogTranslation(const EditorSettings &settings,const std::string &path);
std::string dialogAttribute(const EditorSettings &settings,const std::string &path,
    const std::string &attribute,const std::string &fallback);
std::string dialogItem(const EditorSettings &settings,const std::string &path,
    int id,const std::string &fallback);
