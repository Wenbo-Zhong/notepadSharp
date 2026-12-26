#pragma once
#include "ResourceLimits.h"
#include "CompletionSettings.h"
#include "ColumnEditing.h"
#include <map>
#include <string>
#include <vector>
#include <array>

struct LanguageStyle {
    std::string lexer;
    int style = 0, foreground = 0, background = -1;
    bool bold = false, italic = false;
    std::string language, name, fontName, keywords;
    int fontSize = 0, colorStyle = 3, keywordClass = -1;
    bool underline = false, inheritFontStyle = false;
};
std::string themeLexerForLanguage(const std::string &language);
std::string themeLanguageForPath(const std::string &path,const std::string &lexer);
std::string syntaxThemeLanguage(const std::vector<std::pair<std::string,std::string>> &properties,
    const std::string &lexer);
inline std::string windowLanguageIdentity(std::string language) {
    return language == "null" || language == "text" ? "normal" : language;
}
bool matchesLanguageStyle(const LanguageStyle &style,const std::string &lexer,const std::string &language);
bool matchesSyntaxStyle(const LanguageStyle &style,const std::string &lexer,const std::string &language);
int themeIndicatorColour(const struct EditorSettings &settings,int indicator,int fallback);
struct LexerStyleInfo { int style; std::string name, tags; };
struct ImportedShortcut {
    int command = 0;
    unsigned message = 0;
    std::string macro;
    std::vector<std::string> keys; // Empty retires the original binding.
    std::string tool;
    int nth = -1; // -1 is a Scintilla/macro/Run or legacy aggregate; menu slots are 0-based.
};
struct ContextMenuItem {
    int command = 0;
    unsigned message = 0;
    std::string label,folder;
    std::string tool;
};
struct LanguageIndent {
    int tabWidth = 0; // Zero inherits all three global indentation settings.
    bool useTabs = true, backspaceUnindent = false;
};
struct LanguageDefinition {
    // instre1, instre2, type1..type7, substyle1..8; presence replaces the entire entry.
    std::array<std::string,17> keywords{};
    std::string lineComment,blockOpen,blockClose;
};
struct DialogTranslation {
    std::map<std::string,std::string> attributes;
    std::map<int,std::string> items;
    std::map<int,std::vector<std::string>> combos;
};
inline constexpr int recentFileMaximum = 30; // Notepad++ NB_MAX_LRF_FILE.
int languageKeywordGroup(const std::string &name);
std::string languagePreferenceIdentity(const std::string &language);
int languageChoiceForIdentity(const std::string &language);
LanguageIndent effectiveLanguageIndent(const struct EditorSettings &settings,const std::string &language);
std::string languageForExtensions(const struct EditorSettings &settings,const std::string &path,
    const std::string &fallback);
std::vector<LexerStyleInfo> lexerStyleChoices(const std::string &lexer);
std::vector<std::string> availableLexerNames();
std::vector<std::string> lexerKeywordDefaults(const std::string &lexer,const std::string &language = {},
    const struct EditorSettings *settings = nullptr);
std::string languageSubstyleKeywords(const std::string &language,int group,const struct EditorSettings &settings);
std::vector<LanguageStyle> defaultLexerStyles(const std::string &lexer);
struct EditorSettings {
    ResourceLimits resources;
    CompletionSettings completion;
    ColumnEditorSettings columnEditor;
    std::string fontFace, defaultEncoding = "UTF-8";
    int caretColour = -1, selectionColour = -1;
    int fontSize = 12, fontWeight = 400, tabWidth = 4, defaultEol = -1, zoom = 0;
    int zoom2 = 0;
    bool zoomSync = false;
    bool italic = false, useTabs = false, restoreSession = true, autoComplete = true;
    bool wrap = false, lineNumbers = true, whitespace = false, eolVisible = false;
    bool indentGuides = false, wrapSymbols = false;
    bool nonPrinting = false, controlCharacters = true;
    int eolDisplayMode = 1, nonPrintingMode = 1;
    bool nonPrintingCustomColour = false, nonPrintingIncludeControls = false;
    int changeHistory = 1;
    int paddingLeft = 0, paddingRight = 0, distractionFreeDivisor = 4;
    int defaultLanguage = 0, caretWidth = 1, caretBlink = 500, wrapIndentMode = 0;
    int currentLineMode = 0, currentLineFrame = 1, maintainIndent = 0;
    bool bookmarkMargin = true, virtualSpace = false, scrollBeyondLastLine = false;
    bool lineNumberDynamicWidth = true, selectionSingleForeground = false;
    int foldMarkerStyle = 3; // simple, arrow, circle, box, none
    bool multipleSelection = true, lineCopyWithoutSelection = true, backspaceUnindent = false;
    bool columnSelectionToMultiEdit = true, disableSelectedTextDragDrop = false, blockControlCharacterInput = true;
    bool toolbarVisible = true, statusbarVisible = true, tabbarVisible = true;
    bool tabDrag = true, tabCloseButton = true, tabDoubleClickClose = false, splitHorizontal = false;
    bool documentSwitcher = true, switcherMru = true;
    bool detectEncoding = true, openAnsiAsUtf8 = false;
    bool fillFindSelection = true, fillFindCaret = true, replaceStops = false;
    bool incrementalAtTop = false;
    bool monospacedFind = false, findAlwaysVisible = false, confirmReplaceAllOpen = true;
    bool fillDirectoryFromActive = false;
    int inSelectionThreshold = 1024, fillFindThreshold = 1024;
    bool finderWrap = false, finderPurge = false, finderOneEntryPerLine = true, folderPreferDisk = false;
    bool snapshotMode = true;
    bool keepSessionAbsentFileEntries = false;
    int snapshotIntervalMs = 30000;
    std::string ansiEncoding = "Windows-1252";
    bool markCaseSensitive = false, markWholeWord = true;
    std::string sortLocale, dateTimeFormat = "yyyy-MM-dd HH:mm:ss";
    bool sortCaseSensitive = false, sortDigitsAsNumbers = false;
    bool sortIgnoreDiacritics = false, sortIgnoreSymbols = false, dateTimeReverseOrder = false;
    bool backupOnSave = true, recoveryVersions = true;
    int backupMode = 1;
    bool backupUseDirectory = false;
    std::string backupDirectory;
    int historyVersions = 10, historyDays = 30, historyMiB = 256;
    int recentFileCount = 10, recentFileLength = -1;
    bool recentFilesInSubMenu = false, checkHistoryFiles = false;
    int fileDetectionScope = 2; // 0: disabled, 1: all files, 2: current files in both visible views.
    bool fileAutoReload = false, fileReloadGoEnd = false;
    std::vector<LanguageStyle> styles;
    std::map<int, std::string> shortcuts;
    std::vector<ImportedShortcut> importedShortcuts;
    bool customContextMenu = false;
    std::vector<ContextMenuItem> contextMenu;
    std::map<std::string,LanguageIndent> languageIndent{{"python",{4,false,false}},{"yaml",{4,false,false}}};
    // Ordered like langs.xml and stylers.xml respectively; keep the two priorities separate.
    std::vector<std::pair<std::string,std::string>> defaultLanguageExtensions, userLanguageExtensions;
    std::map<std::string,LanguageDefinition> languageDefinitions;
    bool smartHighlight = true, smartMatchCase = false, smartWholeWord = true, smartUseFind = false, smartOtherView = false;
    bool tagHighlight = true, tagAttributes = true, tagNonHtml = false;
    int urlStyle = 2, searchEngine = 0;
    std::string uriSchemes, customSearch, browserPath;
    bool wordCharsDefault = true, rightClickKeepsSelection = false, edgeBackground = false;
    std::string wordChars, edgeColumns;
    bool menuVisible = true;
    bool shortTitleBar = false;
    int leftDelimiter = '(',rightDelimiter = ')';
    bool delimiterEntireDocument = false;
    int toolbarStyle = 0;
    std::vector<int> toolbarHidden;
    std::string toolbarIconDirectory;
    std::string interfaceLanguage;
    std::map<int,std::string> menuTranslations, commandTranslations;
    std::map<std::string,std::string> submenuTranslations;
    std::map<std::string,DialogTranslation> dialogTranslations;
    bool tabVertical = false, tabMultiLine = false, tabReduced = false, tabInactiveButtons = true;
    bool tabPinButton = false, tabOnlyPinnedButton = false, docPeekOnTab = false, docPeekOnMap = false;
    bool askLargeFileMode = false, folderDropOpenFiles = false, sqlBackslashEscapes = true;
    bool findWindowImported = false,findWindowLessMode = false;
    int findWindowLeft = 0,findWindowTop = 0,findWindowRight = 0,findWindowBottom = 0;
    bool saveAllConfirm = true, quitOnEmpty = false;
    int tabCompactLength = 0;
    bool customTabContextMenu = false;
    std::vector<ContextMenuItem> tabContextMenu;
    bool documentExtColumn = true,documentPathColumn = false,functionSort = false;
    int documentExtWidth = 50,documentPathWidth = 50;
    bool overrideForeground = false,overrideBackground = false,overrideFont = false,overrideFontSize = false;
    bool overrideBold = false,overrideItalic = false,overrideUnderline = false;
    int openSaveDirectoryMode = 0,dialogFontSize = 0;
    int multiInstanceMode = 0,trayMode = 0;
    int updateMode = 0,updateIntervalDays = 15,nextUpdateDate = 0;
    std::string defaultDialogDirectory,lastDialogDirectory,dialogFontFace,sessionExtension,workspaceExtension;
};
struct BooleanPreference { const char *key; bool EditorSettings::*member; };
struct IntegerPreference { const char *key; int EditorSettings::*member; int minimum,maximum; };
struct StringPreference { const char *key; std::string EditorSettings::*member; };
inline constexpr BooleanPreference extendedBooleans[] = {
    {"overrideForeground",&EditorSettings::overrideForeground},{"overrideBackground",&EditorSettings::overrideBackground},
    {"overrideFont",&EditorSettings::overrideFont},{"overrideFontSize",&EditorSettings::overrideFontSize},
    {"overrideBold",&EditorSettings::overrideBold},{"overrideItalic",&EditorSettings::overrideItalic},
    {"overrideUnderline",&EditorSettings::overrideUnderline},
    {"lineNumberDynamicWidth",&EditorSettings::lineNumberDynamicWidth},
    {"selectionSingleForeground",&EditorSettings::selectionSingleForeground},
    {"smartHighlight",&EditorSettings::smartHighlight},{"smartMatchCase",&EditorSettings::smartMatchCase},
    {"smartWholeWord",&EditorSettings::smartWholeWord},{"smartUseFind",&EditorSettings::smartUseFind},
    {"smartOtherView",&EditorSettings::smartOtherView},{"tagHighlight",&EditorSettings::tagHighlight},
    {"tagAttributes",&EditorSettings::tagAttributes},{"tagNonHtml",&EditorSettings::tagNonHtml},
    {"wordCharsDefault",&EditorSettings::wordCharsDefault},{"rightClickKeepsSelection",&EditorSettings::rightClickKeepsSelection},
    {"edgeBackground",&EditorSettings::edgeBackground},{"menuVisible",&EditorSettings::menuVisible},
    {"shortTitleBar",&EditorSettings::shortTitleBar},
    {"delimiterEntireDocument",&EditorSettings::delimiterEntireDocument},
    {"tabVertical",&EditorSettings::tabVertical},{"tabMultiLine",&EditorSettings::tabMultiLine},
    {"tabReduced",&EditorSettings::tabReduced},{"tabInactiveButtons",&EditorSettings::tabInactiveButtons},
    {"tabPinButton",&EditorSettings::tabPinButton},{"tabOnlyPinnedButton",&EditorSettings::tabOnlyPinnedButton},
    {"docPeekOnTab",&EditorSettings::docPeekOnTab},{"docPeekOnMap",&EditorSettings::docPeekOnMap},
    {"askLargeFileMode",&EditorSettings::askLargeFileMode},{"folderDropOpenFiles",&EditorSettings::folderDropOpenFiles},
    {"sqlBackslashEscapes",&EditorSettings::sqlBackslashEscapes},
    {"findWindowImported",&EditorSettings::findWindowImported},{"findWindowLessMode",&EditorSettings::findWindowLessMode},
    {"customTabContextMenu",&EditorSettings::customTabContextMenu},
    {"documentExtColumn",&EditorSettings::documentExtColumn},{"documentPathColumn",&EditorSettings::documentPathColumn},
    {"functionSort",&EditorSettings::functionSort},
    {"recentFilesInSubMenu",&EditorSettings::recentFilesInSubMenu},
    {"checkHistoryFiles",&EditorSettings::checkHistoryFiles},
    {"fileAutoReload",&EditorSettings::fileAutoReload},{"fileReloadGoEnd",&EditorSettings::fileReloadGoEnd},
    {"keepSessionAbsentFileEntries",&EditorSettings::keepSessionAbsentFileEntries},
    {"nonPrintingCustomColour",&EditorSettings::nonPrintingCustomColour},
    {"nonPrintingIncludeControls",&EditorSettings::nonPrintingIncludeControls},
    {"columnSelectionToMultiEdit",&EditorSettings::columnSelectionToMultiEdit},
    {"disableSelectedTextDragDrop",&EditorSettings::disableSelectedTextDragDrop},
    {"blockControlCharacterInput",&EditorSettings::blockControlCharacterInput},
    {"saveAllConfirm",&EditorSettings::saveAllConfirm},{"quitOnEmpty",&EditorSettings::quitOnEmpty},
    {"zoomSync",&EditorSettings::zoomSync},
    {"monospacedFind",&EditorSettings::monospacedFind},
    {"findAlwaysVisible",&EditorSettings::findAlwaysVisible},
    {"confirmReplaceAllOpen",&EditorSettings::confirmReplaceAllOpen},
    {"fillDirectoryFromActive",&EditorSettings::fillDirectoryFromActive},
    {"finderWrap",&EditorSettings::finderWrap},{"finderPurge",&EditorSettings::finderPurge},
    {"finderOneEntryPerLine",&EditorSettings::finderOneEntryPerLine},
    {"folderPreferDisk",&EditorSettings::folderPreferDisk}
};
inline constexpr IntegerPreference extendedIntegers[] = {
    {"findWindowLeft",&EditorSettings::findWindowLeft,INT32_MIN,INT32_MAX},
    {"findWindowTop",&EditorSettings::findWindowTop,INT32_MIN,INT32_MAX},
    {"findWindowRight",&EditorSettings::findWindowRight,INT32_MIN,INT32_MAX},
    {"findWindowBottom",&EditorSettings::findWindowBottom,INT32_MIN,INT32_MAX},
    {"multiInstanceMode",&EditorSettings::multiInstanceMode,0,2},
    {"trayMode",&EditorSettings::trayMode,0,3},
    {"updateMode",&EditorSettings::updateMode,0,2},
    {"updateIntervalDays",&EditorSettings::updateIntervalDays,0,36500},
    {"nextUpdateDate",&EditorSettings::nextUpdateDate,0,99991231},
    {"leftDelimiter",&EditorSettings::leftDelimiter,1,255},
    {"rightDelimiter",&EditorSettings::rightDelimiter,1,255},
    {"openSaveDirectoryMode",&EditorSettings::openSaveDirectoryMode,0,2},
    {"dialogFontSize",&EditorSettings::dialogFontSize,0,65535},
    {"zoom2",&EditorSettings::zoom2,-10,100},
    {"foldMarkerStyle",&EditorSettings::foldMarkerStyle,0,4},
    {"urlStyle",&EditorSettings::urlStyle,0,4},{"searchEngine",&EditorSettings::searchEngine,0,5},
    {"toolbarStyle",&EditorSettings::toolbarStyle,0,5},{"tabCompactLength",&EditorSettings::tabCompactLength,0,INT32_MAX},
    {"documentExtWidth",&EditorSettings::documentExtWidth,0,INT32_MAX},{"documentPathWidth",&EditorSettings::documentPathWidth,0,INT32_MAX},
    {"recentFileCount",&EditorSettings::recentFileCount,0,recentFileMaximum},
    {"recentFileLength",&EditorSettings::recentFileLength,-1,259},
    {"fileDetectionScope",&EditorSettings::fileDetectionScope,0,2},
    {"eolDisplayMode",&EditorSettings::eolDisplayMode,0,3},
    {"nonPrintingMode",&EditorSettings::nonPrintingMode,0,2},
    {"inSelectionThreshold",&EditorSettings::inSelectionThreshold,0,1024},
    {"fillFindThreshold",&EditorSettings::fillFindThreshold,1,16383}
};
inline constexpr StringPreference extendedStrings[] = {
    {"defaultDialogDirectory",&EditorSettings::defaultDialogDirectory},{"lastDialogDirectory",&EditorSettings::lastDialogDirectory},
    {"dialogFontFace",&EditorSettings::dialogFontFace},{"sessionExtension",&EditorSettings::sessionExtension},
    {"workspaceExtension",&EditorSettings::workspaceExtension},
    {"uriSchemes",&EditorSettings::uriSchemes},{"customSearch",&EditorSettings::customSearch},
    {"browserPath",&EditorSettings::browserPath},{"wordChars",&EditorSettings::wordChars},
    {"edgeColumns",&EditorSettings::edgeColumns},{"interfaceLanguage",&EditorSettings::interfaceLanguage},
    {"toolbarIconDirectory",&EditorSettings::toolbarIconDirectory}
};
bool validateSettings(const EditorSettings &settings);
bool loadSettings(const std::string &path, EditorSettings &settings,bool *zoomSyncPresent = nullptr);
bool saveSettings(const std::string &path, const EditorSettings &settings);
bool serializeSettings(const EditorSettings &settings,std::string &bytes);
