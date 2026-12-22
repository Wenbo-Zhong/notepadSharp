#pragma once
#include "ResourceLimits.h"
#include <string>
#include <vector>

struct ExternalTool {
    std::string name, executable, directory;
    std::vector<std::string> arguments;
    std::string commandLine,folder;
};
struct ToolContext {
    std::string file, workspace, selection;
    std::string bufferName; // Display identity without modified or pinned decorations.
    bool selectionTooLarge = false;
    bool selectionUnsupported = false;
    size_t line = 1, column = 1;
    size_t lineCaretBytes = 0;
    std::string word,lineText,appPath;
    bool wordTooLarge = false,lineTooLarge = false;
};
struct ToolInvocation { std::vector<std::string> argv; std::string directory; };
struct OriginalFileNameParts { std::string name,extension; };
OriginalFileNameParts originalFileNameParts(const std::string &fileName);
struct PrintSettings {
    int paper = 3; // wxPAPER_A4; persisted as the wxWidgets paper identifier.
    bool landscape = false;
    bool syntaxColours = true;
    int left = 15, top = 15, right = 15, bottom = 15;
    bool lineNumbers = true, formFeedPageBreak = false;
    int colourMode = 3; // Scintilla SC_PRINT_COLOURONWHITE.
    struct Band {
        std::string left, middle, right, font;
        int style = 0, size = 0; // Original bold=1, italic=2; zero size means 9 pt.
        bool present() const { return !left.empty() || !middle.empty() || !right.empty(); }
    } header,footer;
};
struct ToolSettings {
    std::vector<ExternalTool> tools;
    PrintSettings print;
};
bool validateToolSettings(const ToolSettings &settings,const ResourceLimits &limits = {});
bool parseToolSettings(const std::string &bytes,ToolSettings &settings,const ResourceLimits &limits = {});
bool loadToolSettings(const std::string &path, ToolSettings &settings,const ResourceLimits &limits = {},
                      std::string *loadedSignature = nullptr);
bool serializeToolSettings(const ToolSettings &settings,std::string &bytes,std::string &error,
                           const ResourceLimits &limits = {});
bool saveToolSettings(const std::string &path, const ToolSettings &settings, std::string &error,const ResourceLimits &limits = {},
                      std::string *savedSignature = nullptr);
bool expandTool(const ExternalTool &tool, const ToolContext &context,
                ToolInvocation &invocation, std::string &error,const ResourceLimits &limits = {});
void toolContextText(const std::string &text,size_t caret,ToolContext &context,const ResourceLimits &limits = {});
