#pragma once
#include "Settings.h"
#include "Tools.h"
#include "pugixml.hpp"
#include "SearchHistory.h"
#include <cstdint>

struct NppImportReport {
    size_t preferences = 0;
    bool contextMenus = false;
    bool history = false;
    bool searchHistoryPresent = false,searchHistoryApplied = false;
    SearchHistory searchHistory;
    std::vector<std::string> recentFiles;
    std::vector<std::string> omitted;
    std::string text() const;
};
int nppLanguageIndex(int64_t language);
int nppLanguageCommand(int64_t command);
std::string nppCodepage(int64_t codepage);
struct NppEncodingCommand { std::string encoding; bool reload = false, mode = false; };
NppEncodingCommand nppEncodingCommand(int command,const EditorSettings &settings);
bool readNppPreferences(pugi::xml_node configs,EditorSettings &settings,NppImportReport &report,std::string &error,
    ToolSettings *tools = nullptr);
bool decodeWithPreferences(const std::string &bytes,const EditorSettings &settings,
    std::string &text,std::string &encoding,std::string &error);
