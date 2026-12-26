#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <memory>
#include <iosfwd>
#include "Settings.h"
#include "NativeLanguage.h"
#include "VersionHistory.h"
#include "FileFollower.h"
#include "Tools.h"
#include "CustomLanguages.h"
#include "ScriptPlugins.h"
#include "PagedSession.h"
#include "DiskSyntax.h"
#include "SessionViews.h"
#include "CodeIntelligence.h"
#include "AutomaticInput.h"
#include "PathCompletion.h"
#include "VisualDecorations.h"
#include "SearchHistory.h"
#include "GoToPosition.h"
#include "MacroRunRequest.h"

struct SCNotification;
class FolderSearchTask;
struct FolderSearchReport;
struct FolderSnapshot;
struct FolderReplacement;

enum Command : int {
    CmdNew = 1,
    CmdOpen,
    CmdSave,
    CmdSaveAs,
    CmdClose,
    CmdExit,
    CmdUndo,
    CmdRedo,
    CmdCut,
    CmdCopy,
    CmdPaste,
    CmdDelete,
    CmdSelectAll,
    CmdFind,
    CmdFindNext,
    CmdFindPrev,
    CmdReplace,
    CmdGoto,
    CmdWrap,
    CmdLineNumbers,
    CmdWhitespace,
    CmdEol,
    CmdZoomIn,
    CmdZoomOut,
    CmdZoomReset,
    CmdSaveAll, CmdCloseAll, CmdDuplicateLine, CmdDeleteLine, CmdMoveLineUp, CmdMoveLineDown,
    CmdUpperCase, CmdLowerCase, CmdTrimTrailing, CmdEolCRLF, CmdEolLF, CmdEolCR,
    CmdToggleBookmark, CmdNextBookmark, CmdPrevBookmark, CmdClearBookmarks,
    CmdFoldAll, CmdUnfoldAll, CmdFontItalic,
    CmdEncodingUtf8, CmdEncodingUtf8Bom, CmdEncodingUtf16LE, CmdEncodingUtf16BE, CmdEncodingLatin1,
    CmdSaveSession, CmdLoadSession, CmdFindAllOpen, CmdNextResult, CmdPrevResult, CmdMarkAll, CmdClearMarks,
    CmdSortAsc, CmdSortDesc, CmdUniqueLines, CmdToggleComment, CmdTabsToSpaces,
    CmdFindInFolder, CmdMacroStart, CmdMacroStop, CmdMacroPlay, CmdMacroSave, CmdMacroLoad,
    CmdCompleteWord, CmdAutoComplete,
    CmdReload, CmdSaveCopy, CmdCloseOthers, CmdCloseLeft, CmdCloseRight, CmdReadOnly, CmdStatistics,
    CmdRemoveEmptyLines, CmdRemoveBlankLines, CmdUniqueAdjacent, CmdReverseLines, CmdSortLengthAsc, CmdSortLengthDesc,
    CmdSortIgnoreCaseAsc, CmdSortIgnoreCaseDesc, CmdTrimLeading, CmdTrimBoth,
    CmdSelectNextOccurrence, CmdSelectAllOccurrences, CmdGotoBrace, CmdSelectBrace,
    CmdMacroRepeat, CmdMacroToEnd, CmdEolsToSpaces, CmdTrimAndJoin, CmdSpacesToTabs, CmdIndentToTabs,
    CmdNextTab, CmdPrevTab, CmdCopyFullPath, CmdCopyFileName, CmdCopyDirectory,
    CmdFullScreen, CmdAlwaysOnTop, CmdFoldCurrent, CmdUnfoldCurrent, CmdHideLines, CmdShowAllLines,
    CmdMonitorFile, CmdReopenClosed,
    CmdEncodingChoose, CmdReopenEncoding, CmdEncodingAll,
    CmdWorkspace, CmdWorkspaceRefresh, CmdDocumentList, CmdFunctionList,
    CmdDocumentMap, CmdDualView, CmdDualHorizontal, CmdSyncScroll, CmdSettings, CmdSidebar,
    CmdReplaceInFolder, CmdSearchResults, CmdCancelSearch,
    CmdMacroName, CmdMacroLibrary, CmdMacroDelete, CmdCallTip, CmdImportApi,
    CmdColumnEditor, CmdBookmarkCopy, CmdBookmarkCut, CmdBookmarkDelete, CmdBookmarkKeep,
    CmdBookmarkInvert, CmdBookmarkPaste,
    CmdSortIntegerAsc, CmdSortIntegerDesc, CmdSortDecimalAsc, CmdSortDecimalDesc,
    CmdSortNaturalAsc, CmdSortNaturalDesc,
    CmdHistory,
    CmdPrint, CmdPrintPreview, CmdPageSetup, CmdExternalTools, CmdMarkdownPreview,
    CmdFormatJson, CmdFormatXml, CmdBase64Encode, CmdBase64Decode, CmdUrlEncode, CmdUrlDecode, CmdSha256,
    CmdFormatJavascript, CmdMd5, CmdSha1, CmdSha3, CmdCrc32,
    CmdPrintColours, CmdHashFile,
    CmdFontSizeBase = 200, CmdFontWeightBase = 300,
    CmdLanguageBase = 2000, CmdRecentBase = 500, CmdDocumentBase = 600,
    CmdCustomLanguages = 1600, CmdChooseCustomLanguage, CmdScriptPlugins, CmdCompareFiles, CmdCompareCurrent, CmdCompareFolders,
    CmdOpenPaged, CmdOpenHex, CmdRecoverPaged,
    CmdPinTab, CmdTabColor, CmdRenameFile, CmdDeleteFile, CmdCompletePath,
    CmdProjectNew, CmdProjectRename, CmdProjectRemove, CmdProjectAddRoot, CmdProjectRemoveRoot,
    CmdWorkspaceSave, CmdWorkspaceImport, CmdFindInProject, CmdImportNppConfiguration,
    CmdCompleteApi, CmdCompleteDocumentWord, CmdCallTipPrevious, CmdCallTipNext,
    CmdProperCaseForce, CmdProperCaseBlend, CmdSentenceCaseForce, CmdSentenceCaseBlend,
    CmdInvertCase, CmdRandomCase, CmdCommentLine, CmdUncommentLine, CmdStreamComment, CmdStreamUncomment,
    CmdProjectPanel1, CmdProjectPanel2, CmdProjectPanel3, CmdProjectAddFolder, CmdProjectAddFile,
    CmdProjectRenameNode, CmdProjectRemoveNode, CmdProjectMoveUp, CmdProjectMoveDown,
    CmdMoveOtherView, CmdCloneOtherView, CmdSwitchView,
    CmdSelectNextCase, CmdSelectNextWord, CmdSelectNextCaseWord,
    CmdSelectAllCase, CmdSelectAllWord, CmdSelectAllCaseWord, CmdSelectUndo, CmdSelectSkip,
    CmdBeginEndSelection, CmdBeginEndRectangle, CmdIncrementalFind,
    CmdMarkGroup1, CmdMarkGroup2, CmdMarkGroup3, CmdMarkGroup4, CmdMarkGroup5,
    CmdMarkOne1, CmdMarkOne2, CmdMarkOne3, CmdMarkOne4, CmdMarkOne5,
    CmdClearGroup1, CmdClearGroup2, CmdClearGroup3, CmdClearGroup4, CmdClearGroup5,
    CmdNextGroup1, CmdNextGroup2, CmdNextGroup3, CmdNextGroup4, CmdNextGroup5,
    CmdPreviousGroup1, CmdPreviousGroup2, CmdPreviousGroup3, CmdPreviousGroup4, CmdPreviousGroup5,
    CmdClearMarkGroups, CmdNextSearchMark, CmdPreviousSearchMark,
    CmdCopyGroup1, CmdCopyGroup2, CmdCopyGroup3, CmdCopyGroup4, CmdCopyGroup5,
    CmdCopyMarkGroups, CmdCopySearchMarks,
    CmdSortDecimalCommaAsc, CmdSortDecimalCommaDesc, CmdSortRandom, CmdSortLocaleAsc, CmdSortLocaleDesc,
    CmdSplitLines, CmdJoinLines, CmdBlankAbove, CmdBlankBelow,
    CmdDateTimeShort, CmdDateTimeLong, CmdDateTimeCustom,
    CmdCharacterPanel, CmdClipboardHistory, CmdDistractionFree, CmdIndentGuides, CmdWrapSymbols,
    CmdCloseUnchanged, CmdCloseButPinned, CmdReadOnlyAll, CmdClearReadOnlyAll,
    CmdToolbar, CmdStatusbar, CmdTabbar, CmdAllSymbols,
    CmdSha512,
    CmdGenerateMd5, CmdGenerateSha256, CmdGenerateSha1, CmdGenerateSha512,
    CmdFileMd5, CmdFileSha256, CmdFileSha1, CmdFileSha512,
    CmdCopyMd5Hash, CmdCopySha256Hash, CmdCopySha1Hash, CmdCopySha512Hash,
    CmdSetFindNext, CmdSetFindPrevious, CmdVolatileFindNext, CmdVolatileFindPrevious, CmdFindCharacterRange,
    CmdFoldLevel1, CmdFoldLevel2, CmdFoldLevel3, CmdFoldLevel4, CmdFoldLevel5, CmdFoldLevel6, CmdFoldLevel7, CmdFoldLevel8,
    CmdUnfoldLevel1, CmdUnfoldLevel2, CmdUnfoldLevel3, CmdUnfoldLevel4, CmdUnfoldLevel5, CmdUnfoldLevel6, CmdUnfoldLevel7, CmdUnfoldLevel8,
    CmdNonPrinting, CmdControlCharacters, CmdTextRTL, CmdTextLTR, CmdPostIt,
    CmdSyncHorizontal, CmdSyncZoom,
    CmdRedact, CmdRedactBullet, CmdPasteHtml, CmdPasteRtf, CmdCopyAllNames, CmdCopyAllPaths,
    CmdTab1, CmdTab2, CmdTab3, CmdTab4, CmdTab5, CmdTab6, CmdTab7, CmdTab8, CmdTab9,
    CmdFirstTab, CmdLastTab, CmdTabForward, CmdTabBackward,
    CmdWindowManager, CmdWindowNameAsc, CmdWindowNameDesc, CmdWindowPathAsc, CmdWindowPathDesc,
    CmdWindowTypeAsc, CmdWindowTypeDesc, CmdWindowSizeAsc, CmdWindowSizeDesc, CmdWindowDateAsc, CmdWindowDateDesc,
    CmdDocumentSwitcher, CmdPreviousDocumentSwitcher,
    CmdOpenSelectedFile, CmdRevealSelectedPath, CmdRevealCurrentFile, CmdCurrentFolderWorkspace, CmdDefaultViewer,
    CmdMoveNewInstance, CmdLoadNewInstance,
    CmdTabDropdown,
    CmdPrintSettings,
    CmdNextChange, CmdPrevChange, CmdClearChangeHistory,
    CmdCopyBinary, CmdCutBinary, CmdPasteBinary,
    CmdOpenUrl, CmdInternetSearch, CmdBrowserPreview, CmdBrowserChoose, CmdSearchEngine,
    CmdTabMoveFirst, CmdTabMoveLast, CmdTabColorNone, CmdTabColor1, CmdTabColor2, CmdTabColor3, CmdTabColor4, CmdTabColor5,
    CmdBrowserFirefox, CmdBrowserChrome, CmdBrowserEdge, CmdBrowserIE,
    CmdOpenTerminal, CmdOpenPowerShell, CmdSystemReadOnly,
    CmdStyleSettings, CmdShortcutSettings, CmdRetiredAppearanceSlot, CmdPrintNow,
    CmdFocusSearchResults, CmdColumnModeTip,
    CmdMenuIndent, CmdMenuUnindent,
    CmdEditContextMenu, CmdCommandLineHelp, CmdDebugInfo, CmdAbout,
    CmdNppHome, CmdNppProject, CmdNppManual, CmdNppCommunity,
    CmdDefaultCustomLanguage, CmdOpenUdlDirectory, CmdUdlCollection,
    CmdValidateCommands,
    CmdOpenAllRecentFiles, CmdClearRecentFiles,
    CmdManageExternalTools,
    CmdFocusProjectPanel1, CmdFocusProjectPanel2, CmdFocusProjectPanel3,
    CmdFocusSidebar, CmdFocusFunctionList, CmdFocusDocumentList,
    CmdWorkspaceNew, CmdWorkspaceReload, CmdWorkspaceSaveAs, CmdWorkspaceSaveCopy,
    CmdProjectAddDirectory, CmdProjectModifyFilePath,
    CmdCheckUpdate, CmdUpdateProxy,
    CmdOriginalEncodingBase = 3000,
    CmdOriginalWindowTabBase = 4000,
    CmdOriginalWindowTabLast = CmdOriginalWindowTabBase+39,
    CmdBatchRules = 9000, CmdBatchRename, CmdBatchEncoding, CmdCycleSave, CmdCopyLink, CmdMinimizeToTray, CmdFileAssociations
};

enum class OpenRoute { Ordinary, FullText, Handled, Cancelled };
enum class SaveChoice { Save, Discard, Cancel };
enum class SaveAllChoice { Save, SaveWithoutAsking, Cancel };

enum class FindAction { Next, Previous, ReplaceOne, ReplaceAll, ReplaceAllOpen, Count, FindAllCurrent, FindAllOpen, MarkAll, ClearMarks,
    FindFiles, ReplaceFiles, FindProjects, ReplaceProjects };

struct FindRequest {
    std::string find;
    std::string replace;
    bool matchCase = false;
    bool wholeWord = false;
    bool regex = false;
    bool extended = false;
    bool wrapAround = true;
    bool backwards = false;
    bool inSelection = false;
    bool selectionAvailable = true; // Runtime dialog state; not a saved search or macro option.
    bool selectionSeed = false,autoFilled = false;
    bool dotMatchesNewline = false;
    bool unicode = false; // ICU properties, full case folding and grapheme clusters.
    bool purge = true, markLine = false;
    bool recursive = true, hidden = false;
    unsigned projectMask = 0;
    std::string directory, filters = "*";
    FindAction action = FindAction::Next;
    bool cancelled = true;
};

struct CharacterRangeRequest {
    unsigned first = 128, last = 255;
    bool backwards = false, wrap = true, cancelled = true;
};

struct DocumentInfo {
    int id;
    std::string name, path, language;
    bool modified;
    bool pinned = false;
    int tabColor = -1;
};

struct SearchResult {
    int doc = 0;
    intptr_t start = 0, end = 0;
    std::string path;
    size_t contentHash = 0;
    size_t line = 0, column = 0;
    std::string label, snippet, replacement;
    bool replaceable = false;
    bool rawOffsets = false;
    std::string sourceHash, encoding, diskVersion;
    // UTF-8 offsets within the displayed snippet; source coordinates remain
    // separate (and may be encoded bytes). Never infer these from visual columns.
    uint64_t snippetSourceBegin = 0;
    size_t snippetMatchBegin = 0, snippetMatchEnd = 0;
};
struct ResultSearchSource {
    int doc = 0;
    std::string path,label;
    std::vector<size_t> lines;
};
struct FolderRequest {
    FindRequest query;
    std::string root, include = "*", exclude = ".git/**;node_modules/**";
    std::string encoding; // Empty: BOM/UTF-8/Latin-1 detection.
    std::string snapshotDirectory; // Host cache volume, so paged preview adoption needs no full-file GUI copy.
    std::vector<std::string> roots; // When nonempty, all roots share one budget and result set.
    bool recursive = true, hidden = false, replacement = false, cancelled = true;
    bool diskOnly = false; // Captured by App at search start, not read again when applying a preview.
    bool resultSearch = false,foundLinesOnly = true;
    std::vector<ResultSearchSource> resultSources;
    uint64_t maxFiles = 0, maxInputBytes = 0, maxFileBytes = 0; // Zero: unlimited.
    size_t maxResults = 100000, maxDepth = 256;
    uint64_t maxPreviewBytes = uint64_t{8}*1024*1024*1024;
    size_t maxSnapshotBytes = 256*1024*1024, maxResultBytes = 64*1024*1024;
    int maxTimeMs = 60000;
};
// Shared by normal and disk-backed editors. Text arguments always own their bytes.
struct MacroStep {
    unsigned message = 0; uintptr_t w = 0; intptr_t l = 0; std::string text;
    int kind = 0; // 0 Scintilla, 1 application, 2 search, 3 column, 4 global line/column.
    FindRequest query;
    ColumnRequest column;
    size_t bytes() const { return text.size()+query.find.size()+query.replace.size()+query.directory.size()+query.filters.size()+column.text.size()+column.prefix.size(); }
    size_t memoryBytes() const { return sizeof(MacroStep)+bytes(); }
};
struct NamedMacro { std::string name; std::vector<MacroStep> steps; };

// Platform window. The same App drives every backend.
class Host {
public:
    virtual ~Host() = default;
    virtual intptr_t send(int doc, unsigned msg, uintptr_t wParam, intptr_t lParam) = 0;
    virtual void updateLineNumberMargins(int doc,bool shown,bool dynamic);
    virtual int createEditor() = 0;
    virtual void destroyEditor(int doc) = 0;
    virtual void showEditor(int doc) = 0;
    // An empty fallback lets non-tabbed hosts use App's active document.
    virtual std::vector<int> visibleDocumentIDs() const { return {}; }
    virtual std::function<void()> captureEditorSelection() { return {}; }
    virtual SessionViews sessionViews(int doc) {
        SessionViews state;
        state.views[0] = captureSessionView([&](unsigned m,uintptr_t w,intptr_t l) { return send(doc,m,w,l); });
        state.views[1] = state.views[0];
        for (intptr_t line = send(doc,SCI_MARKERNEXT,0,1);line >= 0;
             line = send(doc,SCI_MARKERNEXT,line+1,1)) state.bookmarks.push_back(line);
        return state;
    }
    virtual void restoreSessionViews(int doc,const SessionViews &state) {
        restoreSessionView([&](unsigned m,uintptr_t w,intptr_t l) { return send(doc,m,w,l); },state.views[0]);
        send(doc,SCI_MARKERDELETEALL,0,0);
        for (auto line : state.bookmarks)
            if (line < send(doc,SCI_GETLINECOUNT,0,0)) send(doc,SCI_MARKERADD,line,0);
    }
    virtual void restoreReloadViews(int doc,const SessionViews &state) { restoreSessionViews(doc,state); }
    virtual void externalReloadToEnd(int doc,bool activation = false) { send(doc,SCI_DOCUMENTEND,0,0); }
    virtual void setWindowTitle(const std::string &title) = 0;
    virtual void setStatus(const std::string &text) = 0;
    virtual void setTabTitle(int doc, const std::string &title) = 0;
    virtual void setTabDecoration(int, bool, int) {}
    virtual void settingsChanged(const EditorSettings &) {}
    virtual void customLanguageReassigned(const std::string &,const std::string &) {}
    virtual void alertMessage(const NativeMessage &message) { alert(message.body); }
    virtual void captureViewPreferences(EditorSettings &) const {}
    virtual void initializeEditorZoom(int doc,const EditorSettings &settings);
    virtual void initializeEditorDirection(int doc,const EditorSettings &settings) {
        send(doc,SCI_SETBIDIRECTIONAL,nativeEditorRightToLeft(settings) ? SC_BIDIRECTIONAL_R2L : SC_BIDIRECTIONAL_DISABLED,0);
    }
    virtual std::vector<DecorationView> decorationViews(int doc) {
        if (!doc) return {};
        return {{doc,[this,doc](unsigned m,uintptr_t w,intptr_t l) { return send(doc,m,w,l); }}};
    }
    virtual bool openWebAddress(const std::string &,const std::string &,std::string &error) {
        error = "当前窗口不支持打开浏览器。"; return false;
    }
    virtual std::string promptOpenPath() = 0;
    virtual std::vector<std::string> promptOpenPaths() {
        const auto path=promptOpenPath();
        return path.empty()?std::vector<std::string>{}:std::vector<std::string>{path};
    }
    virtual OpenRoute routeOpen(const std::string &,bool) { return OpenRoute::Ordinary; }
    virtual void focusSpecialFile(const std::string &) {}
    virtual bool hasSpecialEditors() const { return false; }
    virtual std::vector<DocumentInfo> specialDocuments() const { return {}; }
    virtual bool restorePagedVersion(const VersionHistory &,const HistoryEntry &,std::string &) { return false; }
    virtual std::vector<PagedSession> pagedSessions(bool) { return {}; }
    virtual void restorePagedSessions(const std::vector<PagedSession> &) {}
    virtual bool capturePagedArchive(std::vector<PagedSession> &states,std::string &) {
        states = pagedSessions(true); return states.empty();
    }
    virtual bool prepareSessionReplacement() { return true; }
    virtual bool askKeepAbsentSessionFiles(const std::string &,bool) { return false; }
    virtual void cancelSessionReplacement() {}
    virtual void finishSessionReplacement(const std::vector<PagedSession> &) {}
    virtual bool sessionIO(const std::string &,const std::function<bool(DiskDocument::Progress &,std::string &)> &work,
                           std::string &error) {
        DiskDocument::Progress progress; return work(progress,error);
    }
    virtual bool openSpecialResult(const SearchResult &) { return false; }
    virtual bool collectFolderSnapshots(const FolderRequest &,std::vector<FolderSnapshot> &,std::string &) { return true; }
    virtual bool appendSpecialSearchResults(const FindRequest &,std::vector<SearchResult> &,size_t,std::string &) { return true; }
    virtual bool replaceSpecialOpen(const FindRequest &,std::string &) { return true; }
    virtual std::vector<std::vector<std::string>> projectSearchRoots() const { return {}; }
    virtual std::string folderSnapshotDirectory() const { return {}; }
    virtual bool applyFolderSnapshots(std::vector<FolderReplacement> &,size_t &,std::string &,bool saveFiles = false) {
        (void)saveFiles; return true;
    }
    virtual std::string promptDirectory() { return {}; }
    virtual std::string promptEncoding(const std::string &, bool) { return {}; }
    virtual std::string promptSavePath(const std::string &suggested) = 0;
    virtual std::string promptSavePath(const std::string &suggested,int) { return promptSavePath(suggested); }
    virtual bool promptRenameTab(const std::string &,std::string &) { return false; }
    virtual std::string promptOpenSessionPath() { return promptOpenPath(); }
    virtual std::string promptSaveSessionPath(const std::string &suggested) { return promptSavePath(suggested); }
    virtual SaveChoice askSave(const std::string &name) = 0;
    virtual SaveChoice askReloadDocument(const NativeMessage &,const std::string &name) { return askSave(name); }
    virtual bool askEncodingSave(const NativeMessage &,const std::string &name) { return askSave(name) == SaveChoice::Save; }
    virtual bool askEncodingLoss(const NativeMessage &) { return true; }
    virtual SaveAllChoice askSaveAll(size_t) { return SaveAllChoice::Save; }
    virtual bool saveAllEditors() { return false; }
    virtual bool askDeleteFile(const std::string &) { return false; }
    virtual void alert(const std::string &message) = 0;
    virtual void reviewCommandConfiguration(const std::string &,const std::string &message) { alert(message); }
    virtual bool showFindDialog(const FindRequest &, bool, const std::function<void(const FindRequest &)> &) { return false; }
    virtual void showIncrementalFind() {}
    virtual int editorViewIndex(int) const { return 0; }
    virtual bool showFolderSearch(const FindRequest &, bool) { return false; }
    virtual void findFeedback(const std::string &message) { alert(message); }
    virtual FindRequest promptFind(const FindRequest &seed, bool replaceMode) = 0;
    virtual bool confirmReplaceAllOpen() { return true; }
    virtual void searchHistoryChanged(const SearchHistory &) {}
    virtual FolderRequest promptFolderSearch(const FindRequest &seed, bool replaceMode) {
        FolderRequest request;
        request.root = promptDirectory();
        if (request.root.empty()) return request;
        request.query = promptFind(seed,replaceMode);
        request.cancelled = request.query.cancelled;
        request.replacement = replaceMode;
        return request;
    }
    virtual bool presentSearchResults(const std::string &, const std::vector<SearchResult> &, bool) { return false; }
    virtual bool presentResultSearchResults(const std::string &summary,const std::vector<SearchResult> &rows) {
        return presentSearchResults(summary,rows,false);
    }
    virtual bool navigateSearchResults(bool) { return false; }
    virtual void searchProgress(const std::string &, bool) {}
    virtual bool macroProgress(size_t, bool) { return true; }
    virtual bool selectionProgress(uint64_t,bool) { return true; }
    virtual bool showMacroRunner(const std::vector<std::string> &,bool,
        const std::function<std::string(const MacroRunRequest &)> &) { return false; }
    // A paged host supplies stable document IDs and completes asynchronous work
    // before the next step. IDs share the ordinary editor namespace.
    virtual int specialMacroTarget(uint64_t &,uint64_t &) const { return 0; }
    virtual bool specialMacroLines(uint64_t &,uint64_t &,std::string &) { return false; }
    virtual void macroRecordingChanged(bool) {}
    virtual void macroLibraryChanged() {}
    virtual void beginSpecialMacro(int) {}
    virtual void endSpecialMacros() {}
    virtual bool executeSpecialMacroStep(const MacroStep &,std::string &) { return false; }
    virtual bool dispatchMacroCommand(Command) { return false; }
    virtual bool waitMacroReady(const std::function<bool()> &,std::string &) { return true; }
    virtual void invalidateSearchResults() {}
    virtual int promptGoto(int currentLine, int lineCount) = 0;
    virtual GoToRequest promptGotoPosition(uint64_t currentLine,uint64_t lineCount,uint64_t,uint64_t) {
        const auto chosen = promptGoto(static_cast<int>(std::min<uint64_t>(currentLine,INT32_MAX)),
            static_cast<int>(std::min<uint64_t>(lineCount,INT32_MAX)));
        GoToRequest request;
        if (chosen > 0) { request.position = chosen; request.cancelled = false; }
        return request;
    }
    virtual int promptNumber(const std::string &, int initial, int maximum) { return promptGoto(initial, maximum); }
    virtual std::string promptText(const std::string &, const std::string & = {}) { return {}; }
    virtual void promptMacroSave(const std::function<bool(const std::string &,const std::string &,std::string &)> &save) {
        const auto name = promptText("保存当前宏（同名会更新）");
        std::string error;
        if (!name.empty() && !save(name,{},error)) alert(error);
    }
    virtual int chooseItem(const std::string &, const std::vector<std::string> &) { return -1; }
    virtual ColumnRequest promptColumn() { return {}; }
    virtual std::string clipboardText() { return {}; }
    virtual bool clipboardFormat(const std::string &,std::string &) { return false; }
    virtual bool readBinaryClipboard(std::string &,uint64_t,std::string &error) {
        error = "当前窗口未提供二进制剪贴板。"; return false;
    }
    virtual bool writeBinaryClipboard(const std::string &,std::string &error) {
        error = "当前窗口未提供二进制剪贴板。"; return false;
    }
    virtual void copyAllDocumentNames(bool) {}
    virtual CharacterRangeRequest promptCharacterRange(const CharacterRangeRequest &) { return {}; }
    virtual std::string monoFont() const = 0;
    virtual int defaultEol() const = 0;
    virtual std::string stateDirectory() const { return {}; }
    virtual bool askReloadExternal(const std::string &message) { alert(message); return false; }
    virtual bool askReloadExternal(const NativeMessage &message,bool) { return askReloadExternal(message.body); }
    virtual bool askKeepExternalFile(const NativeMessage &message) { alertMessage(message); return true; }
    virtual bool askOverwriteExternal(const std::string &message) { alert(message); return false; }
    virtual bool askOverwriteExternal(const NativeMessage &message) { return askOverwriteExternal(message.body); }
    virtual void setFullScreen(bool) {}
    virtual void showCharacterPanel() {}
    virtual void showClipboardHistory() {}
    virtual void toggleDistractionFree() {}
    virtual void togglePostIt() {}
    virtual bool windowCommand(Command) { return false; }
    virtual bool fileCommand(Command) { return false; }
    virtual void setAlwaysOnTop(bool) {}
    virtual void quit() = 0;
};

class App {
public:
    explicit App(Host &host);
    ~App();
    App(const App &) = delete;
    App &operator=(const App &) = delete;

    void start(bool restoreSession = true);
    void refreshView();
    void refreshDecorations(const DecorationSend &origin,int doc = 0);
    void setGlobalReadOnly(bool enabled,bool savingForbidden = false);
    bool savingForbidden() const { return savingForbidden_; }
    bool globalReadOnly() const { return globalReadOnly_; }
    void setUserReadOnly(int id,bool enabled);
    bool userReadOnly(int id) const;
    bool systemReadOnly(int id) const;
    bool openWebAddress(const std::string &url,const std::string &browser,std::string &error) {
        return host_.openWebAddress(url,browser,error);
    }
    void checkpoint();
    void pollFiles();
    void pollBackground();
    bool backgroundBusy() const;
    void cancelBackground();
    void waitBackground(); // Joins only an explicit caller; normal UI polls without blocking.
    void beginFolderSearch(const FolderRequest &request);
    void beginResultSearch(const std::vector<ResultSearchSource> &sources,const FindRequest &query,bool foundLinesOnly);
    void applyFolderReplacement(const std::vector<size_t> &results);
    void selectSearchResult(size_t index);
    bool selectSearchResult(const SearchResult &hit);
    void publishSearchResults(const std::string &summary,std::vector<SearchResult> rows) {
        showSearchResults(summary,std::move(rows));
    }
    const std::vector<SearchResult> &searchResults() const { return searchHits_; }
    const std::vector<std::string> &recentFiles() const { return recentFiles_; }
    std::vector<std::string> documentNames() const;
    std::vector<DocumentInfo> documents() const;
    std::string documentBufferName(int id) const {
        const auto *doc = findDoc(id); return doc ? bufferName(*doc) : std::string();
    }
    std::string documentPath(int id) const {
        const auto *doc = findDoc(id); return doc ? doc->path : std::string();
    }
    int activeDocument() const;
    std::string activeText();
    std::string activeSelection(uint64_t maxBytes = 0);
    intptr_t documentLength(int doc);
    bool confirmSaveAll(size_t dirtyTabs,bool currentDirty);
    bool saveAll(bool confirm = true);
    std::string textSnapshot(int doc) { return findDoc(doc) ? documentText(doc) : std::string(); }
    std::string documentEncoding(int id) { const auto *doc = findDoc(id); return doc ? doc->encoding : std::string(); }
    ToolContext toolContext(const std::string &workspace = {});
    bool canWriteState() const { return stateLock_ != -1; }
    bool recordUpdateDate(int date);
    const FindRequest &searchRequest() const { return find_; }
    const SearchHistory &searchHistory() const { return searchHistory_; }
    void adoptSearchHistory(const SearchHistory &history);
    void updateSearchHistory(const SearchHistory &history) {
        if (validSearchHistory(history)) searchHistory_ = history;
    }
    SyntaxConfiguration documentSyntax(int id) {
        return syntaxForDocument(id);
    }
    void performFind(const FindRequest &request);
    void findSelection(bool backwards,bool temporary);
    void findCharacterRange(const CharacterRangeRequest &request);
    bool executeMacroSearch(const FindRequest &request);
    bool macroSearchBusy() const { return folderMacro_; }
    const std::string &macroSearchError() const { return folderMacroError_; }
    const std::vector<CustomLanguage> &customLanguages() const { return customLanguages_; }
    // Explicit rename/removal remaps documents using that UDL only after successful publication.
    // A removal uses customLanguageTemplateKey as the replacement; bulk imports do not infer changes.
    bool setCustomLanguages(const std::vector<CustomLanguage> &languages,
        const std::string &previousName = {},const std::string &newName = {});
    bool reloadCustomLanguages(std::string &error);
    const CustomLanguage &customLanguageTemplate() const { return customLanguageTemplate_; }
    uint64_t customLanguageRevision() const { return customLanguageRevision_; }
    bool setCustomLanguageTemplate(const CustomLanguage &language);
    bool chooseCustomLanguage(const std::string &name);
    const std::vector<ScriptPlugin> &scriptPlugins() const { return scriptPlugins_; }
    bool setScriptPlugins(const std::vector<ScriptPlugin> &plugins);
    bool runPlugin(const std::string &source,std::string &output,std::string &error);
    bool replaceSnapshot(int id,const std::string &expected,const std::string &text,std::string &error);
    void gotoPosition(size_t position);
    void gotoLine(uint64_t line,uint64_t column = 1);
    bool gotoOffsetMode() const { return gotoOffsetMode_; }
    void rememberGotoOffsetMode(bool offset) { gotoOffsetMode_ = offset; }
    bool renameActiveFile(const std::string &path);
    bool renameActiveTab(const std::string &name);
    bool validateTabName(const std::string &name,std::string &trimmed);
    bool deleteActiveFile();
    bool setTabColor(int color);
    EditorSettings settings() const;
    uint64_t ordinaryOpenLimit() const { return ResourceLimits::mib(settings_.resources.ordinaryOpenMiB); }
    bool setSettings(const EditorSettings &settings);
    bool saveSettingsChecked(const EditorSettings &settings,std::string &error);
    bool rememberColumnEditor(const ColumnEditorSettings &column);
    bool importNppSession(const std::string &path,bool confirm,std::string &error);
    bool loadSession(const std::string &path,bool confirm = true) { return readState(path,confirm); }
    bool importNppConfiguration(const std::string &path,const EditorSettings &candidate,std::string &error);
    std::vector<std::string> macroNames() const;
    bool saveNamedMacro(const std::string &name);
    bool saveNamedMacro(const std::string &name,const std::vector<MacroStep> &steps);
    bool saveNamedMacroShortcut(const std::string &name,const std::string &key,std::string &error);
    bool namedMacro(const std::string &name,std::vector<MacroStep> &steps) const;
    bool runNamedMacro(const std::string &name, int repetitions = 1);
    bool deleteNamedMacro(const std::string &name);
    bool approveMacroLibrary(std::string &error,const std::string *reviewedBytes = nullptr);
    static bool readMacroSteps(std::istream &in,std::vector<MacroStep> &steps,const ResourceLimits &limits = {});
    static bool readMacroFile(const std::string &path,std::vector<NamedMacro> &macros,
        std::string &error,const ResourceLimits &limits = {});
    static void writeMacroSteps(std::ostream &out,const std::vector<MacroStep> &steps);
    static bool captureMacroStep(const SCNotification &notification,MacroStep &step,std::string &error,
        const ResourceLimits &limits = {});
    static bool macroTextMessage(unsigned message);
    static bool validateMacroSteps(const std::vector<MacroStep> &steps,const ResourceLimits &limits = {});
    static std::string lexerForPath(const std::string &path);
    SyntaxConfiguration syntaxForPath(const std::string &path,int language = -1,const std::string &custom = {}) const;
    SyntaxConfiguration syntaxForDocument(int id);
    SyntaxConfiguration themedSyntax(SyntaxConfiguration configuration) const;
    void configureSyntaxEditor(const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send,
        const SyntaxConfiguration &configuration) const;
    void themeSyntaxEditor(const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send,
        const SyntaxConfiguration &configuration) const;
    // Execute an application/column action on a borrowed editor without opening
    // documents, loading state, or taking ownership of the host control.
    static bool executeEditorMacro(const MacroStep &step,
        const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send,
        const std::string &path,const EditorSettings &settings,std::string &error,const SyntaxConfiguration *syntax = nullptr);
    void insertColumn(const ColumnRequest &request);
    void replaceTypedSelections(const std::string &text);
    void closeUnchangedDocument(int id);
    std::vector<HistoryEntry> historyEntries() const;
    bool historyText(const std::string &id, std::string &text, std::string &error) const;
    bool historyPreview(const std::string &id,std::string &text,std::string &error) const;
    bool captureDiskVersion(const DiskDocument &document,DiskDocument::Progress &progress,std::string &error);
    bool restoreVersion(const std::string &id);
    bool deleteVersion(const std::string &id);
    bool monitoring() const;
    void enableMonitoringMode();
    void saveModifiedFilesOnTimer();
    void openPath(const std::string &path,bool interactive = true);
    static constexpr uint64_t fullTextLimit = 128ull*1024*1024;
    void onCommand(Command command);
    void onNotify(int doc, const SCNotification *notification);
    void onTabChanged(int doc);
    void onTabOrderChanged(const std::vector<int> &ids);
    bool onCloseRequested();

    int fontSize() const { return fontSize_; }
    int fontWeight() const { return fontWeight_; }
    bool macroRecording() const { return recordingDoc_ != 0; }
    bool approveExternalReload(const std::string &path,bool dirty);
    bool approveExternalFileRetention(const std::string &path);
    bool macroPlaying() const { return playingMacro_; }
    bool hasRecordedMacro() const { return !macro_.empty(); }
    const std::vector<MacroStep> &recordedMacro() const { return macro_; }
    void recordExternalMacroStep(MacroStep step);
    bool playMacroSteps(const std::vector<MacroStep> &steps,int repetitions = 1,bool untilEnd = false);
    bool runMacro(const MacroRunRequest &request);
    const std::string &macroPlaybackError() const { return macroPlaybackError_; }
    static bool macroHostCommand(Command command);
    bool recordApplicationCommand(Command command);
    struct MacroCaptureGuard {
        App &app; bool enabled;
        MacroCaptureGuard(App &a, bool e) : app(a), enabled(e) { if (enabled) ++app.macroCaptureDepth_; }
        ~MacroCaptureGuard() { if (enabled) --app.macroCaptureDepth_; }
    };
    bool autoComplete() const { return autoComplete_; }
    bool apiForLanguage(const std::string &language,std::string &api,std::string &error) const;
    SyntaxConfiguration languagePreferences(SyntaxConfiguration configuration) const;
    bool importApiForLanguage(const std::string &language,const std::string &path,std::string &error);
    bool validateOpenedEncoding(const std::string &encoding,std::string &error);
    bool convertOpenedEncoding(const std::string &encoding,std::string &error);
    bool fontItalic() const { return fontItalic_; }
    bool fullScreen() const { return fullScreen_; }
    bool alwaysOnTop() const { return alwaysOnTop_; }
    int languageSelection() const;
    bool wrap() const { return wrap_; }
    bool lineNumbers() const { return lineNumbers_; }
    bool whitespace() const { return whitespace_; }
    bool eolVisible() const { return eolVisible_; }

private:
    bool gotoOffsetMode_ = false;
    struct Doc {
        int changeHistorySetting = 1;
        int id = 0;
        std::string path;
        std::string bufferName;
        bool tabRenamed = false;
        bool modified = false;
        bool pinned = false;
        int tabColor = -1;
        std::string lexer = "text";
        std::string syntaxLanguage, navigationLanguage;
        std::string keywords;
        int language = -1;
        bool languageFromMenu = false;
        std::string customLanguage;
        bool monitoring = false, monitorReadOnly = false;
        bool userReadOnly = false, fileReadOnly = false;
        bool diskKnown = false, diskChanged = false, deferredReload = false, absentPlaceholder = false;
        int64_t diskTime = 0;
        uintmax_t diskSize = 0;
        uint64_t savedDiskHash = 0;
        bool savedDiskHashKnown = false;
        std::string encoding = "UTF-8";
        bool originalCharset = false;
        bool transient = false;
        std::string savedEncoding = "UTF-8";
        size_t revision = 0;
        size_t decorationRevision = SIZE_MAX;
        intptr_t decorationCaret = -1;
        MarkupDecoration markup;
        AutomaticInputState automaticInput;
        std::shared_ptr<FileFollower> follower;
        std::string recoveryKey;
        intptr_t beginSelection[2] = {-1,-1};
    };

    Host &host_;
    std::vector<Doc> docs_;
    int active_ = -1;
    FindRequest find_{};
    SearchHistory searchHistory_;
    bool suppressSettingsSave_ = false;
    bool decorating_ = false, globalReadOnly_ = false, savingForbidden_ = false;
    bool fullScreen_ = false;
    bool alwaysOnTop_ = false;
    bool wrap_ = false;
    bool lineNumbers_ = true;
    bool whitespace_ = false;
    bool eolVisible_ = false;
    intptr_t lastZeroMatch_ = -1;
    int lastFindDoc_ = 0;
    int zoom_ = 0;
    int fontSize_ = 12;
    int fontWeight_ = 400;
    bool fontItalic_ = false;
    int multiSelectFlags_ = 0;
    EditorSettings settings_;
    std::vector<CustomLanguage> customLanguages_;
    std::vector<CustomLanguageSource> customLanguageSources_;
    bool customLanguageLoadFailed_ = false;
    uint64_t customLanguageRevision_ = 0;
    CustomLanguage customLanguageTemplate_ = emptyCustomLanguageTemplate();
    std::vector<ScriptPlugin> scriptPlugins_;

    using SearchHit = SearchResult;
    std::vector<NamedMacro> macroLibrary_;
    std::string macroLibrarySignature_;
    std::vector<MacroStep> macro_;
    int recordingDoc_ = 0;
    bool playingMacro_ = false;
    bool selectingDelimiter_ = false;
    std::string macroPlaybackError_;
    bool folderMacro_ = false;
    bool folderMacroCancelled_ = false;
    bool macroSearchDispatch_ = false;
    std::string folderMacroError_;
    size_t macroBytes_ = 0;
    ResourceLimits recordingLimits_;
    int macroCaptureDepth_ = 0;
    bool recordSearch(const FindRequest &query);
    void appendMacroStep(MacroStep step);
    bool persistMacroLibrary(const std::vector<NamedMacro> &library);
    bool publishMacroLibrary(const std::vector<NamedMacro> &library,const EditorSettings *candidate,std::string &error);
    bool serializeMacroLibrary(const std::vector<NamedMacro> &library,const ResourceLimits &limits,std::string &bytes) const;
    void loadMacroLibrary();
    bool parseMacroLibrary(const std::string &bytes,std::vector<NamedMacro> &library) const;
    bool verifyMacroLibrary() const;
    bool autoComplete_ = true;
    void recordMacro(int doc, const SCNotification &notification);
    void stopMacro();
    void moveMacroRecording(int doc);
    void playMacro(int repetitions = 1, bool untilEnd = false);
    void executeMacro(const std::vector<MacroStep> &steps,int repetitions,bool untilEnd,bool linePolicy = false);
    void saveMacro();
    void loadMacro();
    void completeWord(bool automatic);
    void completePath();
    void showCallTip(bool automatic);
    void beginCompletion(bool callTip,bool automatic,int sourceMode = -1);
    void pollCompletion();
public:
    bool completionPending() const { return completionCapture_ || completionJob_ || pathCompletionJob_; }
    void incrementalFind(const FindRequest &query,intptr_t origin,bool highlight,bool count = true);
    void clearIncrementalMarks();
    bool incrementalPending() const { return bool(incrementalJob_); }
    void cycleCallTip(int direction);
    const CallTip &activeCallTip() const { return currentCallTip_; }
private:
    struct IncrementalJob;
    std::shared_ptr<IncrementalJob> incrementalJob_;
    std::vector<std::shared_ptr<IncrementalJob>> retiredIncrementalJobs_;
    void pollIncrementalFind();
    void cancelIncrementalFind();
    std::unique_ptr<OrdinaryCompletionCapture> completionCapture_;
    std::unique_ptr<CompletionJob> completionJob_;
    std::unique_ptr<PathCompletionJob> pathCompletionJob_;
    bool pendingPathCompletion_ = false;
    int pathCompletionDoc_ = 0;
    size_t pathCompletionRevision_ = 0;
    intptr_t pathCompletionCaret_ = 0;
    int completionDoc_ = 0;
    size_t completionRevision_ = 0;
    intptr_t completionCaret_ = 0,completionPrefixBytes_ = 0;
    bool completionCallTip_ = false,completionAutomatic_ = false;
    bool pendingCompletion_ = false,pendingCallTip_ = false,pendingAutomatic_ = false;
    int pendingCompletionMode_ = -1;
    std::string completionPrefix_,completionLanguage_,completionKeywords_,completionApi_;
    ResourceLimits completionLimits_;
    CompletionSettings completionSettings_;
    std::chrono::steady_clock::time_point completionDeadline_;
    CallTip currentCallTip_;
    void importApi();
    std::string apiSignatures_;
    int apiDoc_ = 0;
    std::string callTipText_;
    intptr_t callTipPosition_ = -1;
    intptr_t callTipCaret_ = -1;
    int callTipDoc_ = 0;
    size_t callTipRevision_ = 0;
    void bookmarkCommand(Command command);
    void findInFolder(bool replacement = false);
    void navigateResult(bool forward);
    bool referenceCommand(Command command);
    bool markCommand(Command command);
    void reloadActive(bool discardConfirmed = false);
    bool reloadEncoded(const std::string &encoding,bool discardConfirmed = false,
        const std::string &outputEncoding = {});
    bool reloadDocument(Doc &doc,const std::string &encoding,bool discardConfirmed,
        const std::string &outputEncoding = {},bool goEnd = false);
    bool changeEncoding(int doc,const std::string &encoding);
    bool changeEncodingMode(int doc,const std::string &encoding);
    bool approveCharsetChange(int doc);
    std::vector<std::string> recentFiles_, closedFiles_;
    bool pollingFiles_ = false;
    void rememberFile(const std::string &path);
    void observeDisk(Doc &doc);
    bool diskChanged(const Doc &doc) const;
    bool diskContentChanged(const Doc &doc) const;
    static uint64_t diskHash(const std::string &bytes);
    void refreshDiskHash(Doc &doc);
    bool monitoringMode_ = false;
    void startMonitoring(Doc &doc);
    void toggleMonitoring();
    void followFile(Doc &doc);
    bool writeDocumentFile(const std::string &path, const std::string &bytes, const Doc &doc, std::string &error,bool periodic = false);
    void applyReadOnly(Doc &doc);
    void refreshFileReadOnly(Doc &doc);
    VersionHistory historyStore() const;
    HistoryPolicy historyPolicy() const;
    bool checkpointVersions(std::string &error);
    void saveCopy();
    void closeGroup(Command command);
    void documentStatistics();
    void showSearchResults(const std::string &report, std::vector<SearchHit> hits);
    std::vector<SearchHit> searchHits_;
    int searchHitIndex_ = -1;
    bool navigatingResult_ = false;
    std::unique_ptr<FolderSearchTask> folderTask_;
    std::unique_ptr<FolderSearchReport> folderPreview_;
    size_t backgroundBuffers_ = 0;
    size_t backgroundSaveFailures_ = 0;
    bool restoring_ = false;
    bool suppressSession_ = false;
    intptr_t stateLock_ = -1;
    bool checkpointFailed_ = false;
    bool acquireStateLock();
    std::string documentText(int doc);
    bool writeState(const std::string &path, bool snapshot, bool portable = false);
    bool readState(const std::string &path, bool confirm);
    void persistCleanState();
    bool extraCommand(Command command);
    bool documentToolCommand(Command command);
    void findAllOpen(bool markOnly, bool useRequest = false, bool currentOnly = false);
    void transformLines(Command command);
    void transformSelectionCase(Command command);
    void commentSelection(Command command);
    Doc *active();
    Doc *findDoc(int id);
    const Doc *findDoc(int id) const;
    intptr_t send(unsigned msg, uintptr_t w = 0, intptr_t l = 0);
    intptr_t sendTo(int doc, unsigned msg, uintptr_t w = 0, intptr_t l = 0);
    void configure(Doc &doc);
    void applyView(int doc);
    void applyTheme(int doc);
    void applyLexer(Doc &doc);
    void touchTitles();
    void updateStatus();
    bool save(Doc &doc, bool forceDialog,bool periodic = false);
    bool confirmClose(Doc &doc);
    void closeActive();
    void closeDocument(int id,bool confirm);
    bool findBounds(intptr_t &low, intptr_t &high);
    void countMatches();
    bool editingSearch_ = false;
    int scopeDoc_ = 0;
    intptr_t scopeStart_ = 0, scopeEnd_ = 0;
    void findAgain(bool forward);
    intptr_t replaceAll(bool quiet = false);
    std::string displayName(const Doc &doc) const;
    std::string bufferName(const Doc &doc) const;
    std::string documentIdentity(const Doc &doc) const;
    std::string nextUntitledName() const;
};

struct ExtraCommand { Command command; const char *label; };
struct LanguageChoice { const char *label; const char *example; const char *lexer = ""; };
inline constexpr LanguageChoice languageChoices[] = {
    {"自动（根据扩展名）", ""}, {"普通文本", "file.txt"}, {"C++", "file.cpp"},
    {"Python", "file.py"}, {"JavaScript", "file.js"}, {"Rust", "file.rs"},
    {"JSON", "file.json"}, {"XML", "file.xml"}, {"HTML", "file.html"}, {"CSS", "file.css"},
    {"Markdown", "file.md"}, {"Shell", "file.sh"}, {"Lua", "file.lua"}, {"SQL", "file.sql"},
    {"YAML", "file.yaml"}, {"CMake", "CMakeLists.txt"}, {"Makefile", "Makefile"},
    {"Ruby", "file.rb"}, {"Perl", "file.pl"}, {"PHP", "file.php"},
    {"Ada", "file.ada", "ada"}, {"Assembly", "file.asm", "asm"},
    {"AutoHotkey / AutoIt", "file.au3", "au3"}, {"Batch", "file.bat", "batch"},
    {"BibTeX", "file.bib", "bib"}, {"Caml / OCaml", "file.ml", "caml"},
    {"CIL", "file.il", "cil"}, {"COBOL", "file.cob", "COBOL"},
    {"CoffeeScript", "file.coffee", "coffeescript"}, {"Configuration", "file.conf", "conf"},
    {"D", "file.d", "d"}, {"Dart", "file.dart", "dart"}, {"Diff / Patch", "file.diff", "diff"},
    {"Erlang", "file.erl", "erlang"}, {"F#", "file.fs", "fsharp"},
    {"Fortran", "file.f90", "fortran"}, {"Fortran 77", "file.f", "f77"},
    {"GDScript", "file.gd", "gdscript"}, {"Haskell", "file.hs", "haskell"},
    {"INI / Properties", "file.ini", "props"}, {"Inno Setup", "file.iss", "inno"},
    {"Julia", "file.jl", "julia"}, {"LaTeX", "file.tex", "latex"},
    {"Lisp", "file.lisp", "lisp"}, {"MATLAB", "file.m", "matlab"},
    {"MySQL", "file.mysql", "mysql"}, {"Nim", "file.nim", "nim"},
    {"Nix", "file.nix", "nix"}, {"NSIS", "file.nsi", "nsis"},
    {"Octave", "file.oct", "octave"}, {"Pascal", "file.pas", "pascal"},
    {"PowerShell", "file.ps1", "powershell"}, {"R", "file.r", "r"},
    {"Raku", "file.raku", "raku"}, {"Registry", "file.reg", "registry"},
    {"SAS", "file.sas", "sas"}, {"Smalltalk", "file.st", "smalltalk"},
    {"Stata", "file.do", "stata"}, {"Tcl", "file.tcl", "tcl"},
    {"TOML", "file.toml", "toml"}, {"VB", "file.vb", "vb"},
    {"VBScript", "file.vbs", "vbscript"}, {"Verilog", "file.v", "verilog"},
    {"VHDL", "file.vhd", "vhdl"}, {"Zig", "file.zig", "zig"},
    {"AsciiDoc", "file.adoc", "asciidoc"}, {"PostScript", "file.ps", "ps"},
    {"TeX", "file.sty", "tex"}, {"Troff", "file.roff", "troff"},
    {"PO", "file.po", "po"}, {"Intel Hex", "file.ihex", "ihex"},
    {"Motorola S-record", "file.srec", "srec"}, {"Tektronix Hex", "file.tehex", "tehex"},
    {"A68K", "file.a68k", "a68k"}, {"Abaqus", "file.inp", "abaqus"},
    {"ABL", "file.abl", "abl"}, {"APDL", "file.apdl", "apdl"},
    {"ActionScript", "file.as", "as"}, {"ASN.1", "file.asn", "asn1"},
    {"Asymptote", "file.asy", "asy"}, {"Avenue", "file.ave", "ave"},
    {"AviSynth", "file.avs", "avs"}, {"Baan", "file.baan", "baan"},
    {"BlitzBasic", "file.bb", "blitzbasic"}, {"Bullant", "file.ant", "bullant"},
    {"Clarion", "file.clw", "clarion"}, {"Clarion (ignore case)", "", "clarionnocase"},
    {"C++ (ignore case)", "", "cppnocase"}, {"Csound", "file.orc", "csound"},
    {"DataFlex", "file.flx", "dataflex"}, {"DMAP", "file.dmap", "DMAP"},
    {"DMIS", "file.dmis", "DMIS"}, {"ECL", "file.ecl", "ecl"},
    {"EDIFACT", "file.edi", "edifact"}, {"Eiffel", "file.e", "eiffel"},
    {"Eiffel (keywords)", "", "eiffelkw"}, {"Error list", "", "errorlist"},
    {"EScript", "file.es", "escript"}, {"Escape sequences", "", "escseq"},
    {"FCST", "file.fcst", "fcST"}, {"FlagShip", "file.prg", "flagship"},
    {"Forth", "file.fth", "forth"}, {"FreeBasic", "file.bas", "freebasic"},
    {"GAP", "file.gap", "gap"}, {"Gui4Cli", "file.gc", "gui4cli"},
    {"Hollywood", "file.hws", "hollywood"}, {"Indentation", "", "indent"},
    {"KiXtart", "file.kix", "kix"}, {"KVIrc", "file.kvs", "kvirc"},
    {"Literate Haskell", "file.lhs", "literatehaskell"}, {"LOT", "file.lot", "lot"},
    {"Lout", "file.lout", "lout"}, {"Magik", "file.magik", "magiksf"},
    {"Maxima", "file.mac", "maxima"}, {"MetaPost", "file.mp", "metapost"},
    {"MMIX", "file.mms", "mmixal"}, {"Modula", "file.mod", "modula"},
    {"MS SQL", "file.mssql", "mssql"}, {"Nimrod", "", "nimrod"},
    {"nnCron", "file.tab", "nncrontab"}, {"Opal", "file.opal", "opal"},
    {"OScript", "file.os", "oscript"}, {"PL/M", "file.plm", "PL/M"},
    {"POV-Ray", "file.pov", "pov"}, {"PowerBasic", "", "powerbasic"},
    {"PowerPro", "file.powerpro", "powerpro"}, {"PureBasic", "file.pb", "purebasic"},
    {"Rebol", "file.reb", "rebol"}, {"Scriptol", "file.sol", "scriptol"},
    {"SINEX", "file.snx", "sinex"}, {"SML", "file.sml", "SML"},
    {"Sorcins", "file.sc", "sorcins"}, {"Specman", "file.spec", "specman"},
    {"SPICE", "file.cir", "spice"}, {"TACL", "file.tacl", "TACL"},
    {"TADS3", "file.t", "tads3"}, {"TAL", "file.tal", "TAL"},
    {"Take Command", "file.btm", "tcmd"}, {"Txt2Tags", "file.t2t", "txt2tags"},
    {"Visual Prolog", "file.pro", "visualprolog"}, {"X12", "file.x12", "x12"},
    {"Go", "file.go", "go"}, {"Swift", "file.swift", "swift"}, {"Kotlin", "file.kt", "kotlin"},
    {"C", "file.c"}, {"Java", "file.java"}, {"C#", "file.cs"}, {"TypeScript", "file.ts"},
    {"Objective-C", "file.mm", "cpp"}, {"ASP", "file.asp", "hypertext"},
    {"JSP", "file.jsp", "hypertext"}, {"Scheme", "file.scm", "lisp"}, {"JSON5", "file.json5", "json"},
    {"Resource", "file.rc", "cpp"}, {"ASCII", "file.nfo", "null"}, {"Structured Text", "file.stx", "fcST"},
    {"PHP Script（无标签）", "file.phpscript", "phpscript"}
};
inline constexpr int languageChoiceCount = sizeof(languageChoices) / sizeof(languageChoices[0]);
inline constexpr ExtraCommand extraCommands[] = {
    {CmdBatchRules,"多规则查找与替换"}, {CmdBatchRename,"目录批量重命名"}, {CmdBatchEncoding,"目录批量转码"},
    {CmdCharacterPanel,"字符面板"}, {CmdClipboardHistory,"剪贴板历史"},
    {CmdDistractionFree,"专注模式"}, {CmdIndentGuides,"显示缩进参考线"}, {CmdWrapSymbols,"显示自动换行符号"},
    {CmdCloseUnchanged,"关闭当前视图未修改文件"}, {CmdCloseButPinned,"关闭所有未固定文件"},
    {CmdReadOnlyAll,"所有文档设为只读"}, {CmdClearReadOnlyAll,"取消所有文档只读"},
    {CmdProperCaseForce, "单词首字母大写（其余小写）"}, {CmdProperCaseBlend, "单词首字母大写（保留其余）"},
    {CmdSentenceCaseForce, "句首大写（其余小写）"}, {CmdSentenceCaseBlend, "句首大写（保留其余）"},
    {CmdInvertCase, "反转大小写"}, {CmdRandomCase, "随机大小写"},
    {CmdCommentLine, "设置行注释"}, {CmdUncommentLine, "取消行注释"},
    {CmdStreamComment, "设置块注释"}, {CmdStreamUncomment, "取消块注释"},
    {CmdCompleteApi, "API 补全"}, {CmdCompleteDocumentWord, "仅文档单词补全"},
    {CmdCallTipPrevious, "上一个函数重载"}, {CmdCallTipNext, "下一个函数重载"},
    {CmdHistory, "版本备份与恢复管理..."},
    {CmdMacroName, "将当前宏命名保存..."}, {CmdMacroLibrary, "运行已保存的宏..."}, {CmdMacroDelete, "删除已保存的宏..."},
    {CmdCallTip, "函数调用提示\tCtrl+Shift+Space"}, {CmdImportApi, "导入当前语言 API 签名..."},
    {CmdColumnEditor, "列编辑：插入文字 / 编号..."},
    {CmdBookmarkCopy, "复制书签行"}, {CmdBookmarkCut, "剪切书签行"}, {CmdBookmarkDelete, "删除书签行"},
    {CmdBookmarkKeep, "保留书签行"}, {CmdBookmarkInvert, "反转书签"}, {CmdBookmarkPaste, "粘贴到书签行"},
    {CmdSortIntegerAsc, "按整数升序"}, {CmdSortIntegerDesc, "按整数降序"},
    {CmdSortDecimalCommaAsc, "逗号小数升序"}, {CmdSortDecimalCommaDesc, "逗号小数降序"},
    {CmdSortRandom, "随机排列行"}, {CmdSortLocaleAsc, "按地区规则升序"}, {CmdSortLocaleDesc, "按地区规则降序"},
    {CmdSplitLines, "分割行"}, {CmdJoinLines, "合并行"},
    {CmdBlankAbove, "在当前行上方插入空行"}, {CmdBlankBelow, "在当前行下方插入空行"},
    {CmdDateTimeShort, "插入短日期与时间"}, {CmdDateTimeLong, "插入长日期与时间"},
    {CmdDateTimeCustom, "插入自定义日期与时间"},
    {CmdSortDecimalAsc, "按小数升序"}, {CmdSortDecimalDesc, "按小数降序"},
    {CmdSortNaturalAsc, "自然排序升序"}, {CmdSortNaturalDesc, "自然排序降序"},
    {CmdEncodingChoose, "转换为其他编码..."}, {CmdReopenEncoding, "按指定编码重新载入..."},
    {CmdEncodingAll, "批量转换打开文档的编码..."},
    {CmdMonitorFile, "监视文件（只读跟随末尾）"}, {CmdReopenClosed, "重新打开最近关闭的文件"},
    {CmdFullScreen, "切换全屏（F11）"}, {CmdAlwaysOnTop, "总在最前"},
    {CmdFoldCurrent, "折叠当前层次"}, {CmdUnfoldCurrent, "展开当前层次"},
    {CmdHideLines, "隐藏选中行"}, {CmdShowAllLines, "显示所有隐藏行"},
    {CmdMacroRepeat, "重复运行宏..."}, {CmdMacroToEnd, "运行宏到文件尾"},
    {CmdEolsToSpaces, "换行符转空格"}, {CmdTrimAndJoin, "移除行首尾空格并将换行转空格"},
    {CmdSpacesToTabs, "空格转 TAB（全部）"}, {CmdIndentToTabs, "空格转 TAB（行首）"},
    {CmdNextTab, "下一个标签页"}, {CmdPrevTab, "上一个标签页"},
    {CmdCopyFullPath, "复制完整文件路径"}, {CmdCopyFileName, "复制文件名"}, {CmdCopyDirectory, "复制所在目录路径"},
    {CmdReload, "重新读取文件"}, {CmdSaveCopy, "拷贝另存为..."},
    {CmdCloseOthers, "关闭其他文档"}, {CmdCloseLeft, "关闭左侧文档"}, {CmdCloseRight, "关闭右侧文档"},
    {CmdReadOnly, "切换编辑器只读"}, {CmdStatistics, "文档统计..."},
    {CmdRemoveEmptyLines, "移除空行"}, {CmdRemoveBlankLines, "移除空行（包括空白字符）"},
    {CmdUniqueAdjacent, "删除连续的重复行"}, {CmdReverseLines, "逆序排列行"},
    {CmdSortLengthAsc, "按行长升序"}, {CmdSortLengthDesc, "按行长降序"},
    {CmdSortIgnoreCaseAsc, "忽略大小写升序"}, {CmdSortIgnoreCaseDesc, "忽略大小写降序"},
    {CmdTrimLeading, "移除行首空白"}, {CmdTrimBoth, "移除行首及行尾空白"},
    {CmdSelectNextOccurrence, "多重选取：下一处"}, {CmdSelectAllOccurrences, "多重选取：全部"},
    {CmdSelectNextCase, "多重选取：下一处（区分大小写）"}, {CmdSelectNextWord, "多重选取：下一处（全词）"},
    {CmdSelectNextCaseWord, "多重选取：下一处（区分大小写及全词）"},
    {CmdSelectAllCase, "多重选取：全部（区分大小写）"}, {CmdSelectAllWord, "多重选取：全部（全词）"},
    {CmdSelectAllCaseWord, "多重选取：全部（区分大小写及全词）"},
    {CmdSelectUndo, "撤销最近一处多选"}, {CmdSelectSkip, "跳过最近一处多选"},
    {CmdBeginEndSelection, "开始 / 结束选择"}, {CmdBeginEndRectangle, "开始 / 结束矩形选择"},
    {CmdIncrementalFind, "增量搜索"},
    {CmdMarkGroup1,"使用标记样式 1"}, {CmdMarkGroup2,"使用标记样式 2"}, {CmdMarkGroup3,"使用标记样式 3"},
    {CmdMarkGroup4,"使用标记样式 4"}, {CmdMarkGroup5,"使用标记样式 5"},
    {CmdMarkOne1,"标记当前选区：样式 1"}, {CmdMarkOne2,"标记当前选区：样式 2"}, {CmdMarkOne3,"标记当前选区：样式 3"},
    {CmdMarkOne4,"标记当前选区：样式 4"}, {CmdMarkOne5,"标记当前选区：样式 5"},
    {CmdClearGroup1,"清除标记样式 1"}, {CmdClearGroup2,"清除标记样式 2"}, {CmdClearGroup3,"清除标记样式 3"},
    {CmdClearGroup4,"清除标记样式 4"}, {CmdClearGroup5,"清除标记样式 5"},
    {CmdNextGroup1,"下一处标记：样式 1"}, {CmdNextGroup2,"下一处标记：样式 2"}, {CmdNextGroup3,"下一处标记：样式 3"},
    {CmdNextGroup4,"下一处标记：样式 4"}, {CmdNextGroup5,"下一处标记：样式 5"},
    {CmdPreviousGroup1,"上一处标记：样式 1"}, {CmdPreviousGroup2,"上一处标记：样式 2"}, {CmdPreviousGroup3,"上一处标记：样式 3"},
    {CmdPreviousGroup4,"上一处标记：样式 4"}, {CmdPreviousGroup5,"上一处标记：样式 5"},
    {CmdClearMarkGroups,"清除五组标记"}, {CmdNextSearchMark,"下一处搜索标记"}, {CmdPreviousSearchMark,"上一处搜索标记"},
    {CmdSetFindNext,"选中文字查找下一处"},{CmdSetFindPrevious,"选中文字查找上一处"},
    {CmdVolatileFindNext,"临时查找下一处"},{CmdVolatileFindPrevious,"临时查找上一处"},
    {CmdFindCharacterRange,"查找字符范围"},
    {CmdFoldLevel1,"折叠第 1 层"},{CmdFoldLevel2,"折叠第 2 层"},{CmdFoldLevel3,"折叠第 3 层"},{CmdFoldLevel4,"折叠第 4 层"},
    {CmdFoldLevel5,"折叠第 5 层"},{CmdFoldLevel6,"折叠第 6 层"},{CmdFoldLevel7,"折叠第 7 层"},{CmdFoldLevel8,"折叠第 8 层"},
    {CmdUnfoldLevel1,"展开第 1 层"},{CmdUnfoldLevel2,"展开第 2 层"},{CmdUnfoldLevel3,"展开第 3 层"},{CmdUnfoldLevel4,"展开第 4 层"},
    {CmdUnfoldLevel5,"展开第 5 层"},{CmdUnfoldLevel6,"展开第 6 层"},{CmdUnfoldLevel7,"展开第 7 层"},{CmdUnfoldLevel8,"展开第 8 层"},
    {CmdNonPrinting,"不可打印字符"},{CmdControlCharacters,"控制字符与 Unicode 换行"},
    {CmdTextRTL,"文字从右到左"},{CmdTextLTR,"文字从左到右"},{CmdPostIt,"便签模式"},
    {CmdSyncScroll,"同步纵向滚动"},{CmdSyncHorizontal,"同步横向滚动"},{CmdSyncZoom,"同步缩放"},
    {CmdNextChange,"下一个修改块"},{CmdPrevChange,"上一个修改块"},{CmdClearChangeHistory,"清除修改轨迹"},
    {CmdRedact,"遮盖选区为 █"},{CmdRedactBullet,"遮盖选区为 ●"},
    {CmdPasteHtml,"粘贴 HTML 源码"},{CmdPasteRtf,"粘贴 RTF 源码"},
    {CmdCopyBinary,"复制二进制内容"},{CmdCutBinary,"剪切二进制内容"},{CmdPasteBinary,"粘贴二进制内容"},
    {CmdOpenUrl,"打开光标处链接"},{CmdCopyLink,"复制光标处链接"},{CmdInternetSearch,"选区联网搜索"},{CmdBrowserPreview,"在指定浏览器中预览"},
    {CmdBrowserChoose,"选择预览浏览器"},{CmdSearchEngine,"搜索引擎设置"},
    {CmdBrowserFirefox,"在 Firefox 中预览"},{CmdBrowserChrome,"在 Chrome 中预览"},
    {CmdBrowserEdge,"在 Edge 中预览"},{CmdBrowserIE,"在 Internet Explorer 中预览"},
    {CmdCopyAllNames,"复制全部文件名"},{CmdCopyAllPaths,"复制全部文件路径"},
    {CmdCopyGroup1,"复制标记文本：样式 1"}, {CmdCopyGroup2,"复制标记文本：样式 2"}, {CmdCopyGroup3,"复制标记文本：样式 3"},
    {CmdCopyGroup4,"复制标记文本：样式 4"}, {CmdCopyGroup5,"复制标记文本：样式 5"},
    {CmdCopyMarkGroups,"复制五组标记文本"}, {CmdCopySearchMarks,"复制搜索标记文本"},
    {CmdGotoBrace, "转到匹配括号"}, {CmdSelectBrace, "选中匹配括号之间的内容"},
    {CmdFindInFolder, "在文件夹中查找..."},
    {CmdReplaceInFolder, "在文件夹中替换（预览）..."}, {CmdCancelSearch, "取消后台搜索 / 替换"},
    {CmdMacroStart, "开始 / 停止录制宏"}, {CmdMacroStop, "停止录制宏"}, {CmdMacroPlay, "回放宏"},
    {CmdMacroSave, "保存宏..."}, {CmdMacroLoad, "载入宏..."},
    {CmdCompleteWord, "单词补全（Ctrl+Space）"}, {CmdAutoComplete, "切换自动补全"},
    {CmdSaveSession, "保存会话（包含未保存内容）"}, {CmdLoadSession, "载入会话..."},
    {CmdEncodingUtf8, "编码：UTF-8"}, {CmdEncodingUtf8Bom, "编码：UTF-8 BOM"},
    {CmdEncodingUtf16LE, "编码：UTF-16 LE"}, {CmdEncodingUtf16BE, "编码：UTF-16 BE"}, {CmdEncodingLatin1, "编码：Latin-1"},
    {CmdFindAllOpen, "在所有打开文档中查找..."}, {CmdNextResult, "下一个搜索结果"}, {CmdPrevResult, "上一个搜索结果"},
    {CmdMarkAll, "标记当前文档所有匹配..."}, {CmdClearMarks, "清除搜索标记"},
    {CmdSortAsc, "行排序：升序"}, {CmdSortDesc, "行排序：降序"}, {CmdUniqueLines, "删除重复行（保留首次）"},
    {CmdToggleComment, "切换行注释"}, {CmdTabsToSpaces, "制表符转换为空格"},
    {CmdSaveAll, "全部保存"}, {CmdCloseAll, "全部关闭"},
    {CmdDuplicateLine, "复制当前行 / 选区"}, {CmdDeleteLine, "删除当前行"},
    {CmdMoveLineUp, "上移选中行"}, {CmdMoveLineDown, "下移选中行"},
    {CmdUpperCase, "转为大写"}, {CmdLowerCase, "转为小写"},
    {CmdTrimTrailing, "删除行尾空白"},
    {CmdEolCRLF, "转换换行符：Windows (CRLF)"}, {CmdEolLF, "转换换行符：Unix (LF)"},
    {CmdEolCR, "转换换行符：Mac (CR)"},
    {CmdToggleBookmark, "切换当前行书签"}, {CmdNextBookmark, "下一个书签"},
    {CmdPrevBookmark, "上一个书签"}, {CmdClearBookmarks, "清除所有书签"},
    {CmdFoldAll, "折叠全部"}, {CmdUnfoldAll, "展开全部"}
};

inline const char *extraCommandGroup(int command) {
    if (command >= CmdCharacterPanel && command <= CmdWrapSymbols) return "视图";
    if (command >= CmdCloseUnchanged && command <= CmdClearReadOnlyAll) return "会话与文件";
    if (command >= CmdMarkGroup1 && command <= CmdCopySearchMarks) return "搜索结果";
    if (command == CmdIncrementalFind) return "搜索结果";
    if (command >= CmdMacroName && command <= CmdMacroDelete) return "宏";
    if (command == CmdCallTip || command == CmdImportApi || command == CmdCompleteApi ||
        command == CmdCompleteDocumentWord || command == CmdCallTipPrevious || command == CmdCallTipNext) return "代码补全";
    if (command >= CmdBookmarkCopy && command <= CmdBookmarkPaste) return "书签与折叠";
    if(command==CmdEncodingChoose||command==CmdReopenEncoding||command==CmdEncodingAll) return "编码";
    if (command == CmdMonitorFile || command == CmdReopenClosed || command == CmdHistory) return "会话与文件";
    if (command >= CmdFullScreen && command <= CmdShowAllLines) return "视图";
    if (command == CmdMacroRepeat || command == CmdMacroToEnd) return "宏";
    if (command >= CmdNextTab && command <= CmdCopyDirectory) return "会话与文件";
    if (command >= CmdReload && command <= CmdCloseRight) return "会话与文件";
    if (command == CmdGotoBrace || command == CmdSelectBrace) return "搜索结果";
    if (command >= CmdMacroStart && command <= CmdMacroLoad) return "宏";
    if (command == CmdCompleteWord || command == CmdAutoComplete) return "代码补全";
    if (command == CmdFindInFolder || command == CmdReplaceInFolder || command == CmdCancelSearch) return "搜索结果";
    if (command >= CmdEncodingUtf8 && command <= CmdEncodingLatin1) return "编码";
    if (command >= CmdFindAllOpen && command <= CmdClearMarks) return "搜索结果";
    if (command == CmdSaveSession || command == CmdLoadSession || command == CmdSaveAll || command == CmdCloseAll) return "会话与文件";
    if (command >= CmdToggleBookmark && command <= CmdUnfoldAll) return "书签与折叠";
    return "文本处理";
}
