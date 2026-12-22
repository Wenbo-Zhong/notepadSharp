#pragma once
#include "DiskDocument.h"
#include "DelimiterSelection.h"

struct DiskNavigationRequest {
    unsigned message = 0;
    uint64_t anchor = 0, caret = 0, position = 0;
    int tabWidth = 8, indentWidth = 0;
    bool useTabs = true, tabIndents = true, backspaceUnindents = false;
    bool overtype = false;
    bool multipleTyping = false;
    bool menuIndent = false;
    std::string eol = "\n";
    std::string text;
    bool moveExtends = false;
};
struct DiskNavigationResult {
    uint64_t anchor = 0, caret = 0;
    DiskDocument::Match erase;
    DiskDocument::Match clipboardRange;
    std::string clipboardSuffix;
    bool clipboard = false, cut = false;
};
bool diskNavigationMessage(unsigned message);
bool diskRectangleNavigationMessage(unsigned message);
bool diskNativeEditMessage(unsigned message);
bool diskTextEditMessage(unsigned message);
bool executeDiskTextEdit(DiskDocument &document,const DiskNavigationRequest &request,
    DiskNavigationResult &result,DiskDocument::Progress &progress,std::string &error);
bool planDiskTextEdit(const DiskDocument &document,const DiskNavigationRequest &request,
    DiskNavigationResult &result,std::string &bytes,DiskDocument::Progress &progress,std::string &error);
bool diskWordSelection(const DiskDocument &document,uint64_t caret,DiskDocument::Match &range,
    DiskDocument::Progress &progress,std::string &error,bool onlyWord = true,uint64_t maximum = 0);
bool diskDelimiterSelection(const DiskDocument &document,uint64_t click,uint32_t left,uint32_t right,
    bool entire,DelimiterSelection &result,DiskDocument::Progress &progress,std::string &error,uint64_t clickByte = 0);
bool diskFilenameAtCaret(const DiskDocument &document,uint64_t caret,uint64_t maximum,std::string &word,
    DiskDocument::Progress &progress,std::string &error);
bool executeDiskNativeEdit(DiskDocument &document,const DiskNavigationRequest &request,
    DiskNavigationResult &result,DiskDocument::Progress &progress,std::string &error);
// Text coordinates are original bytes; SCI_GOTOPOS uses the ordinary editor's UTF-8 coordinate.
// Produces a plan without changing the document. A failed/cancelled plan is never published.
bool planDiskNavigation(const DiskDocument &document,const DiskNavigationRequest &request,
    DiskNavigationResult &result,DiskDocument::Progress &progress,std::string &error);
