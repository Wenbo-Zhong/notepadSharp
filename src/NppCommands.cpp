#include "NppCommands.h"
#include "App.h"
#include "NppPreferences.h"
#include "Scintilla.h"
#include <map>

int nppCommandId(int64_t id) {
    if (id >= 44051 && id <= 44058) return CmdFoldLevel1+static_cast<int>(id-44051);
    if (id >= 44061 && id <= 44068) return CmdUnfoldLevel1+static_cast<int>(id-44061);
    if (id >= 44086 && id <= 44094) return CmdTab1+static_cast<int>(id-44086);
    if (id >= 11001 && id <= 11011) return CmdWindowManager+static_cast<int>(id-11001);
    if (id >= 11020 && id <= 11059) return CmdOriginalWindowTabBase+static_cast<int>(id-11020);
    if (const int language = nppLanguageCommand(id)) return language;
    if ((id >= 45004 && id <= 45009) || (id >= 45020 && id <= 45068)) {
        const int command = CmdOriginalEncodingBase+static_cast<int>(id-45000);
        if (!nppEncodingCommand(command,EditorSettings{}).encoding.empty()) return command;
        return 0;
    }
    // PowerEditor/src/menuCmdID.h. Shared by macro, shortcut and context-menu imports.
    static const std::map<int64_t,int> commands = {
        {48011,CmdSettings},{46001,CmdStyleSettings},{48009,CmdShortcutSettings},
        {48006,CmdImportTheme},{1001,CmdPrintNow},
        {48018,CmdEditContextMenu},{47010,CmdCommandLineHelp},{47012,CmdDebugInfo},{47000,CmdAbout},
        {47001,CmdNppHome},{47002,CmdNppProject},{47003,CmdNppManual},{47004,CmdNppCommunity},
        {47006,CmdCheckUpdate},{47009,CmdUpdateProxy},
        {43045,CmdFocusSearchResults},{42037,CmdColumnModeTip},
        {44104,CmdFocusProjectPanel1},{44105,CmdFocusProjectPanel2},{44106,CmdFocusProjectPanel3},
        {44107,CmdFocusSidebar},{44108,CmdFocusFunctionList},{44109,CmdFocusDocumentList},
        {50005,CmdMacroStart},
        {42008,CmdMenuIndent},{42009,CmdMenuUnindent},
        {46250,CmdCustomLanguages},
        {46180,CmdDefaultCustomLanguage},{46300,CmdOpenUdlDirectory},{46301,CmdUdlCollection},
        {42051,CmdCharacterPanel},{42052,CmdClipboardHistory},{44011,CmdDistractionFree},
        {41020,CmdOpenTerminal},{41027,CmdOpenPowerShell},{42033,CmdSystemReadOnly},
        {44020,CmdIndentGuides},{44041,CmdWrapSymbols},{41024,CmdCloseUnchanged},{41026,CmdCloseButPinned},
        {42102,CmdReadOnlyAll},{42103,CmdClearReadOnlyAll},
        {42106,CmdRedact},{42038,CmdPasteHtml},{42039,CmdPasteRtf},
        {42087,CmdCopyAllNames},{42088,CmdCopyAllPaths},
        {44019,CmdAllSymbols},{44097,CmdMonitorFile},
        {44130,CmdNonPrinting},{44131,CmdControlCharacters},{42026,CmdTextRTL},{42027,CmdTextLTR},{44009,CmdPostIt},
        {41001,CmdNew},{41002,CmdOpen},{41003,CmdClose},{41004,CmdCloseAll},{41005,CmdCloseOthers},
        {41006,CmdSave},{41007,CmdSaveAll},{41008,CmdSaveAs},{41009,CmdCloseLeft},{41010,CmdPrint},
        {41011,CmdExit},{41012,CmdLoadSession},{41013,CmdSaveSession},{41014,CmdReload},{41015,CmdSaveCopy},
        {41016,CmdDeleteFile},{41017,CmdRenameFile},{41018,CmdCloseRight},{41021,CmdReopenClosed},
        {42040,CmdOpenAllRecentFiles},{42041,CmdClearRecentFiles},
        {42001,CmdCut},{42002,CmdCopy},{42003,CmdUndo},{42004,CmdRedo},{42005,CmdPaste},
        {42048,CmdCopyBinary},{42049,CmdCutBinary},{42050,CmdPasteBinary},
        {42006,CmdDelete},{42007,CmdSelectAll},{42010,CmdDuplicateLine},{42014,CmdMoveLineUp},
        {42015,CmdMoveLineDown},{42016,CmdUpperCase},{42017,CmdLowerCase},
        {42018,CmdMacroStart},{42019,CmdMacroStop},{42021,CmdMacroPlay},{42022,CmdToggleComment},
        {42023,CmdStreamComment},{42035,CmdCommentLine},{42036,CmdUncommentLine},{42047,CmdStreamUncomment},
        {42067,CmdProperCaseForce},{42068,CmdProperCaseBlend},{42069,CmdSentenceCaseForce},
        {42070,CmdSentenceCaseBlend},{42071,CmdInvertCase},{42072,CmdRandomCase},
        {42024,CmdTrimTrailing},{42025,CmdMacroName},{42028,CmdReadOnly},{42029,CmdCopyFullPath},
        {42030,CmdCopyFileName},{42031,CmdCopyDirectory},{42032,CmdMacroRepeat},{42034,CmdColumnEditor},
        {42042,CmdTrimLeading},{42043,CmdTrimBoth},{42044,CmdEolsToSpaces},{42045,CmdTrimAndJoin},
        {42046,CmdTabsToSpaces},{42053,CmdIndentToTabs},{42054,CmdSpacesToTabs},
        {42055,CmdRemoveEmptyLines},{42056,CmdRemoveBlankLines},
        {42059,CmdSortAsc},{42060,CmdSortDesc},{42061,CmdSortIntegerAsc},{42062,CmdSortIntegerDesc},
        {42012,CmdSplitLines},{42013,CmdJoinLines},{42057,CmdBlankAbove},{42058,CmdBlankBelow},
        {42063,CmdSortDecimalCommaAsc},{42064,CmdSortDecimalCommaDesc},{42078,CmdSortRandom},
        {42084,CmdDateTimeShort},{42085,CmdDateTimeLong},{42086,CmdDateTimeCustom},
        {42100,CmdSortLocaleAsc},{42101,CmdSortLocaleDesc},
        {42065,CmdSortDecimalAsc},{42066,CmdSortDecimalDesc},{42077,CmdUniqueAdjacent},
        {42079,CmdUniqueLines},{42080,CmdSortIgnoreCaseAsc},{42081,CmdSortIgnoreCaseDesc},
        {42075,CmdInternetSearch},{42076,CmdSearchEngine},
        {44100,CmdBrowserFirefox},{44101,CmdBrowserChrome},{44102,CmdBrowserEdge},{44103,CmdBrowserIE},
        {42083,CmdReverseLines},{42090,CmdSelectAllOccurrences},{42094,CmdSelectNextOccurrence},
        {42091,CmdSelectAllCase},{42092,CmdSelectAllWord},{42093,CmdSelectAllCaseWord},
        {42095,CmdSelectNextCase},{42096,CmdSelectNextWord},{42097,CmdSelectNextCaseWord},
        {42098,CmdSelectUndo},{42099,CmdSelectSkip},{42020,CmdBeginEndSelection},{42089,CmdBeginEndRectangle},
        {42104,CmdSortLengthAsc},{42105,CmdSortLengthDesc},
        {43001,CmdFind},{43002,CmdFindNext},{43003,CmdReplace},{43004,CmdGoto},
        {43005,CmdToggleBookmark},{43006,CmdNextBookmark},{43007,CmdPrevBookmark},{43008,CmdClearBookmarks},
        {43067,CmdNextChange},{43068,CmdPrevChange},{43069,CmdClearChangeHistory},
        {43009,CmdGotoBrace},{43010,CmdFindPrev},{43013,CmdFindInFolder},
        {43018,CmdBookmarkCut},{43019,CmdBookmarkCopy},{43020,CmdBookmarkPaste},{43021,CmdBookmarkDelete},
        {43011,CmdIncrementalFind},
        {43048,CmdSetFindNext},{43049,CmdSetFindPrevious},
        {43014,CmdVolatileFindNext},{43015,CmdVolatileFindPrevious},{43052,CmdFindCharacterRange},
        {43022,CmdMarkGroup1},{43024,CmdMarkGroup2},{43026,CmdMarkGroup3},{43028,CmdMarkGroup4},{43030,CmdMarkGroup5},
        {43023,CmdClearGroup1},{43025,CmdClearGroup2},{43027,CmdClearGroup3},{43029,CmdClearGroup4},{43031,CmdClearGroup5},
        {43062,CmdMarkOne1},{43063,CmdMarkOne2},{43064,CmdMarkOne3},{43065,CmdMarkOne4},{43066,CmdMarkOne5},
        {43033,CmdPreviousGroup1},{43034,CmdPreviousGroup2},{43035,CmdPreviousGroup3},{43036,CmdPreviousGroup4},{43037,CmdPreviousGroup5},
        {43039,CmdNextGroup1},{43040,CmdNextGroup2},{43041,CmdNextGroup3},{43042,CmdNextGroup4},{43043,CmdNextGroup5},
        {43038,CmdPreviousSearchMark},{43044,CmdNextSearchMark},
        {43055,CmdCopyGroup1},{43056,CmdCopyGroup2},{43057,CmdCopyGroup3},{43058,CmdCopyGroup4},{43059,CmdCopyGroup5},
        {43060,CmdCopyMarkGroups},{43061,CmdCopySearchMarks},
        {43032,CmdClearMarkGroups},{43046,CmdNextResult},{43047,CmdPrevResult},
        {43050,CmdBookmarkInvert},{43051,CmdBookmarkKeep},{43053,CmdSelectBrace},{43054,CmdMarkAll},
        {44010,CmdFoldAll},{44022,CmdWrap},{44023,CmdZoomIn},{44024,CmdZoomOut},
        {44025,CmdWhitespace},{44026,CmdEol},{44029,CmdUnfoldAll},{44030,CmdFoldCurrent},
        {44031,CmdUnfoldCurrent},{44032,CmdFullScreen},{44033,CmdZoomReset},{44034,CmdAlwaysOnTop},
        {44035,CmdSyncScroll},{44036,CmdSyncHorizontal},{44027,CmdSyncZoom},
        {44042,CmdHideLines},{44048,CmdPinTab},{44049,CmdStatistics},
        {44070,CmdDocumentList},{44080,CmdDocumentMap},{44081,CmdProjectPanel1},{44082,CmdProjectPanel2},
        {44083,CmdProjectPanel3},{44084,CmdFunctionList},{44085,CmdSidebar},{44095,CmdNextTab},{44096,CmdPrevTab},
        {10001,CmdMoveOtherView},{10002,CmdCloneOtherView},{44072,CmdSwitchView},
        {44116,CmdFirstTab},{44117,CmdLastTab},{44098,CmdTabForward},{44099,CmdTabBackward},
        {10005,CmdTabMoveFirst},{10006,CmdTabMoveLast},
        {44110,CmdTabColorNone},{44111,CmdTabColor1},{44112,CmdTabColor2},{44113,CmdTabColor3},{44114,CmdTabColor4},{44115,CmdTabColor5},
        {42073,CmdOpenSelectedFile},{42074,CmdRevealSelectedPath},{41019,CmdRevealCurrentFile},
        {41022,CmdWorkspace},{41025,CmdCurrentFolderWorkspace},{41023,CmdDefaultViewer},
        {10003,CmdMoveNewInstance},{10004,CmdLoadNewInstance},
        {14001,CmdTabDropdown},{11060,CmdCopyFileName},{11061,CmdCopyFullPath},
        {45001,CmdEolCRLF},{45002,CmdEolLF},{45003,CmdEolCR},
        {45010,CmdEncodingUtf8},{45011,CmdEncodingUtf8Bom},{45012,CmdEncodingUtf16BE},{45013,CmdEncodingUtf16LE},
        {49000,CmdExternalTools},{49001,CmdValidateCommands},
        {48501,CmdGenerateMd5},{48502,CmdFileMd5},{48503,CmdCopyMd5Hash},
        {48504,CmdGenerateSha256},{48505,CmdFileSha256},{48506,CmdCopySha256Hash},
        {48507,CmdGenerateSha1},{48508,CmdFileSha1},{48509,CmdCopySha1Hash},
        {48510,CmdGenerateSha512},{48511,CmdFileSha512},{48512,CmdCopySha512Hash},
        {50000,CmdCompleteApi},{50001,CmdCompleteDocumentWord},{50002,CmdCallTip},{50006,CmdCompletePath},
        {50003,CmdPreviousDocumentSwitcher},{50004,CmdDocumentSwitcher},
        {50010,CmdCallTipPrevious},{50011,CmdCallTipNext}
    };
    const auto found = commands.find(id);
    return found == commands.end() ? 0 : found->second;
}
unsigned nppEditorMessage(int64_t id) {
    switch (id) {
    case 42011: return SCI_LINETRANSPOSE;
    default: return 0;
    }
}
