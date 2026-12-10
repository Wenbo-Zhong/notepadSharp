#pragma once
#include "NppPreferences.h"
#include "Settings.h"
#include "SessionViews.h"
#include "Tools.h"

struct NppSessionFile {
    std::string path,backup,encoding,language,bufferName,originalFilename;
    bool legacyPositions = false,readOnly = false,pinned = false,selected = false;
    bool tabRenamed = false;
    int tabColor = -1;
    SessionViews views;
};
bool readNppSession(const std::string &path,std::vector<NppSessionFile> &files,
                    const ResourceLimits &limits,std::string &error);
bool readNppConfiguration(const std::string &path,EditorSettings &settings,std::string &error,
    ToolSettings *tools = nullptr,NppImportReport *report = nullptr);
bool readNppHistory(pugi::xml_node history,const std::string &directory,
    EditorSettings &settings,std::vector<std::string> &files,std::string &error);
bool validImportedShortcutMessage(unsigned message);
// Generates original menu IDs and Run names, retaining labels, folders and separators.
// No file is written on failure, including commands with no upstream equivalent.
bool serializeNppContextMenu(const EditorSettings &settings,const ToolSettings &tools,
    std::string &bytes,std::string &error);
// Loads just the two context-menu sections; unrelated settings are not applied.
bool readNppContextMenu(const std::string &path,EditorSettings &settings,
    const ToolSettings &tools,std::string &error);
