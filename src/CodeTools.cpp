#include "App.h"
#include "Scintilla.h"
#include "ScintillaMessages.h"
#include "AtomicFile.h"
#include "CommandTrust.h"
#include "ConfigurationPublication.h"
#include "TextEncoding.h"
#include "CodeIntelligence.h"
#include "BundledApis.h"
#include "PathCompletion.h"
#include "FolderSearch.h"
#include "SelectionCommands.h"
#include "MarkCommands.h"
#include "MacroLineRepeat.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>

namespace {
// Only the editing/movement messages emitted by Scintilla macro recording are replayable.
// Pointer-bearing messages below always use owned text, never serialized addresses.
bool allowedMacroMessage(unsigned message) {
    switch (message) {
    case static_cast<unsigned>(Scintilla::Message::Cut):
    case static_cast<unsigned>(Scintilla::Message::Copy):
    case static_cast<unsigned>(Scintilla::Message::Paste):
    case static_cast<unsigned>(Scintilla::Message::Clear):
    case static_cast<unsigned>(Scintilla::Message::ReplaceSel):
    case static_cast<unsigned>(Scintilla::Message::AddText):
    case static_cast<unsigned>(Scintilla::Message::InsertText):
    case static_cast<unsigned>(Scintilla::Message::AppendText):
    case static_cast<unsigned>(Scintilla::Message::ClearAll):
    case static_cast<unsigned>(Scintilla::Message::SelectAll):
    case static_cast<unsigned>(Scintilla::Message::GotoLine):
    case static_cast<unsigned>(Scintilla::Message::GotoPos):
    case static_cast<unsigned>(Scintilla::Message::SearchAnchor):
    case static_cast<unsigned>(Scintilla::Message::SearchNext):
    case static_cast<unsigned>(Scintilla::Message::SearchPrev):
    case static_cast<unsigned>(Scintilla::Message::LineDown):
    case static_cast<unsigned>(Scintilla::Message::LineDownExtend):
    case static_cast<unsigned>(Scintilla::Message::ParaDown):
    case static_cast<unsigned>(Scintilla::Message::ParaDownExtend):
    case static_cast<unsigned>(Scintilla::Message::LineUp):
    case static_cast<unsigned>(Scintilla::Message::LineUpExtend):
    case static_cast<unsigned>(Scintilla::Message::ParaUp):
    case static_cast<unsigned>(Scintilla::Message::ParaUpExtend):
    case static_cast<unsigned>(Scintilla::Message::CharLeft):
    case static_cast<unsigned>(Scintilla::Message::CharLeftExtend):
    case static_cast<unsigned>(Scintilla::Message::CharRight):
    case static_cast<unsigned>(Scintilla::Message::CharRightExtend):
    case static_cast<unsigned>(Scintilla::Message::WordLeft):
    case static_cast<unsigned>(Scintilla::Message::WordLeftExtend):
    case static_cast<unsigned>(Scintilla::Message::WordRight):
    case static_cast<unsigned>(Scintilla::Message::WordRightExtend):
    case static_cast<unsigned>(Scintilla::Message::WordPartLeft):
    case static_cast<unsigned>(Scintilla::Message::WordPartLeftExtend):
    case static_cast<unsigned>(Scintilla::Message::WordPartRight):
    case static_cast<unsigned>(Scintilla::Message::WordPartRightExtend):
    case static_cast<unsigned>(Scintilla::Message::WordLeftEnd):
    case static_cast<unsigned>(Scintilla::Message::WordLeftEndExtend):
    case static_cast<unsigned>(Scintilla::Message::WordRightEnd):
    case static_cast<unsigned>(Scintilla::Message::WordRightEndExtend):
    case static_cast<unsigned>(Scintilla::Message::Home):
    case static_cast<unsigned>(Scintilla::Message::HomeExtend):
    case static_cast<unsigned>(Scintilla::Message::LineEnd):
    case static_cast<unsigned>(Scintilla::Message::LineEndExtend):
    case static_cast<unsigned>(Scintilla::Message::HomeWrap):
    case static_cast<unsigned>(Scintilla::Message::HomeWrapExtend):
    case static_cast<unsigned>(Scintilla::Message::LineEndWrap):
    case static_cast<unsigned>(Scintilla::Message::LineEndWrapExtend):
    case static_cast<unsigned>(Scintilla::Message::DocumentStart):
    case static_cast<unsigned>(Scintilla::Message::DocumentStartExtend):
    case static_cast<unsigned>(Scintilla::Message::DocumentEnd):
    case static_cast<unsigned>(Scintilla::Message::DocumentEndExtend):
    case static_cast<unsigned>(Scintilla::Message::StutteredPageUp):
    case static_cast<unsigned>(Scintilla::Message::StutteredPageUpExtend):
    case static_cast<unsigned>(Scintilla::Message::StutteredPageDown):
    case static_cast<unsigned>(Scintilla::Message::StutteredPageDownExtend):
    case static_cast<unsigned>(Scintilla::Message::PageUp):
    case static_cast<unsigned>(Scintilla::Message::PageUpExtend):
    case static_cast<unsigned>(Scintilla::Message::PageDown):
    case static_cast<unsigned>(Scintilla::Message::PageDownExtend):
    case static_cast<unsigned>(Scintilla::Message::EditToggleOvertype):
    case static_cast<unsigned>(Scintilla::Message::Cancel):
    case static_cast<unsigned>(Scintilla::Message::DeleteBack):
    case static_cast<unsigned>(Scintilla::Message::Tab):
    case static_cast<unsigned>(Scintilla::Message::NewLine):
    case static_cast<unsigned>(Scintilla::Message::LineIndent):
    case static_cast<unsigned>(Scintilla::Message::BackTab):
    case static_cast<unsigned>(Scintilla::Message::LineDedent):
    case static_cast<unsigned>(Scintilla::Message::FormFeed):
    case static_cast<unsigned>(Scintilla::Message::VCHome):
    case static_cast<unsigned>(Scintilla::Message::VCHomeExtend):
    case static_cast<unsigned>(Scintilla::Message::VCHomeWrap):
    case static_cast<unsigned>(Scintilla::Message::VCHomeWrapExtend):
    case static_cast<unsigned>(Scintilla::Message::VCHomeDisplay):
    case static_cast<unsigned>(Scintilla::Message::VCHomeDisplayExtend):
    case static_cast<unsigned>(Scintilla::Message::DelWordLeft):
    case static_cast<unsigned>(Scintilla::Message::DelWordRight):
    case static_cast<unsigned>(Scintilla::Message::DelWordRightEnd):
    case static_cast<unsigned>(Scintilla::Message::DelLineLeft):
    case static_cast<unsigned>(Scintilla::Message::DelLineRight):
    case static_cast<unsigned>(Scintilla::Message::LineCopy):
    case static_cast<unsigned>(Scintilla::Message::LineCut):
    case static_cast<unsigned>(Scintilla::Message::LineDelete):
    case static_cast<unsigned>(Scintilla::Message::LineTranspose):
    case static_cast<unsigned>(Scintilla::Message::LineReverse):
    case static_cast<unsigned>(Scintilla::Message::LineDuplicate):
    case static_cast<unsigned>(Scintilla::Message::LowerCase):
    case static_cast<unsigned>(Scintilla::Message::UpperCase):
    case static_cast<unsigned>(Scintilla::Message::LineScrollDown):
    case static_cast<unsigned>(Scintilla::Message::LineScrollUp):
    case static_cast<unsigned>(Scintilla::Message::DeleteBackNotLine):
    case static_cast<unsigned>(Scintilla::Message::HomeDisplay):
    case static_cast<unsigned>(Scintilla::Message::HomeDisplayExtend):
    case static_cast<unsigned>(Scintilla::Message::LineEndDisplay):
    case static_cast<unsigned>(Scintilla::Message::LineEndDisplayExtend):
    case static_cast<unsigned>(Scintilla::Message::SetSelectionMode):
    case static_cast<unsigned>(Scintilla::Message::LineDownRectExtend):
    case static_cast<unsigned>(Scintilla::Message::LineUpRectExtend):
    case static_cast<unsigned>(Scintilla::Message::CharLeftRectExtend):
    case static_cast<unsigned>(Scintilla::Message::CharRightRectExtend):
    case static_cast<unsigned>(Scintilla::Message::HomeRectExtend):
    case static_cast<unsigned>(Scintilla::Message::VCHomeRectExtend):
    case static_cast<unsigned>(Scintilla::Message::LineEndRectExtend):
    case static_cast<unsigned>(Scintilla::Message::PageUpRectExtend):
    case static_cast<unsigned>(Scintilla::Message::PageDownRectExtend):
    case static_cast<unsigned>(Scintilla::Message::SelectionDuplicate):
    case static_cast<unsigned>(Scintilla::Message::CopyAllowLine):
    case static_cast<unsigned>(Scintilla::Message::CutAllowLine):
    case static_cast<unsigned>(Scintilla::Message::VerticalCentreCaret):
    case static_cast<unsigned>(Scintilla::Message::MoveSelectedLinesUp):
    case static_cast<unsigned>(Scintilla::Message::MoveSelectedLinesDown):
    case static_cast<unsigned>(Scintilla::Message::ScrollToStart):
    case static_cast<unsigned>(Scintilla::Message::ScrollToEnd):
    case static_cast<unsigned>(Scintilla::Message::SetVirtualSpaceOptions):
    case static_cast<unsigned>(Scintilla::Message::SetCaretLineBackAlpha):
        return true;
    default:
        return false;
    }
}
bool countedText(unsigned message) { return message == SCI_ADDTEXT || message == SCI_APPENDTEXT; }
bool pointerText(unsigned message) {
    return countedText(message) || message == SCI_INSERTTEXT || message == SCI_REPLACESEL ||
           message == SCI_SEARCHNEXT || message == SCI_SEARCHPREV;
}
bool allowedApplicationCommand(Command command) {
    if (App::macroHostCommand(command)) return true;
    if (command >= CmdFoldLevel1 && command <= CmdUnfoldLevel8) return true;
    if (occurrenceCommandId(command) || beginEndCommandId(command) || markCommandId(command)) return true;
    if (command >= CmdProperCaseForce && command <= CmdStreamUncomment) return true;
    switch (command) {
    case CmdFormatJson: case CmdFormatXml: case CmdFormatJavascript: case CmdBase64Encode: case CmdBase64Decode:
    case CmdUrlEncode: case CmdUrlDecode:
        return true;
    case CmdCut: case CmdCopy: case CmdPaste: case CmdDelete: case CmdSelectAll:
    case CmdCopyBinary: case CmdCutBinary: case CmdPasteBinary:
    case CmdMenuIndent: case CmdMenuUnindent:
    case CmdDuplicateLine: case CmdDeleteLine: case CmdMoveLineUp: case CmdMoveLineDown:
    case CmdUpperCase: case CmdLowerCase: case CmdTrimTrailing:
    case CmdEolCRLF: case CmdEolLF: case CmdEolCR:
    case CmdToggleBookmark: case CmdNextBookmark: case CmdPrevBookmark: case CmdClearBookmarks:
    case CmdNextChange: case CmdPrevChange: case CmdClearChangeHistory:
    case CmdBookmarkCopy: case CmdBookmarkCut: case CmdBookmarkDelete: case CmdBookmarkKeep: case CmdBookmarkInvert: case CmdBookmarkPaste:
    case CmdSortAsc: case CmdSortDesc: case CmdUniqueLines: case CmdToggleComment: case CmdTabsToSpaces:
    case CmdRemoveEmptyLines: case CmdRemoveBlankLines: case CmdUniqueAdjacent: case CmdReverseLines:
    case CmdSortLengthAsc: case CmdSortLengthDesc: case CmdSortIgnoreCaseAsc: case CmdSortIgnoreCaseDesc:
    case CmdTrimLeading: case CmdTrimBoth: case CmdEolsToSpaces: case CmdTrimAndJoin:
    case CmdSpacesToTabs: case CmdIndentToTabs: case CmdSelectNextOccurrence: case CmdSelectAllOccurrences:
    case CmdGotoBrace: case CmdSelectBrace: case CmdClearMarks:
    case CmdSortIntegerAsc: case CmdSortIntegerDesc: case CmdSortDecimalAsc: case CmdSortDecimalDesc:
    case CmdSortNaturalAsc: case CmdSortNaturalDesc:
    case CmdSortDecimalCommaAsc: case CmdSortDecimalCommaDesc: case CmdSortRandom:
    case CmdSortLocaleAsc: case CmdSortLocaleDesc: case CmdSplitLines: case CmdJoinLines:
    case CmdBlankAbove: case CmdBlankBelow: case CmdDateTimeShort: case CmdDateTimeLong: case CmdDateTimeCustom:
    case CmdIndentGuides: case CmdWrapSymbols: case CmdReadOnlyAll: case CmdClearReadOnlyAll:
    case CmdWrap: case CmdWhitespace: case CmdEol: case CmdZoomIn: case CmdZoomOut: case CmdZoomReset:
    case CmdFoldAll: case CmdUnfoldAll: case CmdFoldCurrent: case CmdUnfoldCurrent: case CmdHideLines: case CmdShowAllLines:
    case CmdReadOnly: case CmdSystemReadOnly: case CmdCopyFullPath: case CmdCopyFileName: case CmdCopyDirectory:
    case CmdSetFindNext: case CmdSetFindPrevious: case CmdVolatileFindNext: case CmdVolatileFindPrevious:
    case CmdNonPrinting: case CmdControlCharacters: case CmdTextRTL: case CmdTextLTR:
    case CmdRedact: case CmdRedactBullet: case CmdPasteHtml: case CmdPasteRtf: case CmdCopyAllNames: case CmdCopyAllPaths:
    case CmdEncodingUtf8: case CmdEncodingUtf8Bom: case CmdEncodingUtf16LE: case CmdEncodingUtf16BE:
        return true;
    default: return false;
    }
}
bool allowedSearchAction(FindAction action) {
    return action == FindAction::Next || action == FindAction::Previous || action == FindAction::ReplaceOne ||
           action == FindAction::ReplaceAll || action == FindAction::Count || action == FindAction::MarkAll ||
           action == FindAction::ClearMarks || action == FindAction::FindAllCurrent ||
           action == FindAction::FindAllOpen || action == FindAction::ReplaceAllOpen ||
           action == FindAction::FindFiles || action == FindAction::ReplaceFiles ||
           action == FindAction::FindProjects || action == FindAction::ReplaceProjects;
}
bool validMacroName(const std::string &name) {
    std::string checked, error;
    return !name.empty() && name.size() <= 128 && name.find_first_of("\r\n\0",0,3) == std::string::npos &&
           name.find_first_not_of(" \t") != std::string::npos &&
           TextEncoding::encode(name,"UTF-8",checked,error);
}
} // namespace
bool App::macroHostCommand(Command command) {
    if (command >= CmdOriginalWindowTabBase && command <= CmdOriginalWindowTabLast) return true;
    if (command >= CmdFocusProjectPanel1 && command <= CmdFocusDocumentList) return true;
    if (command >= CmdTab1 && command <= CmdTabBackward) return true;
    if (command >= CmdBrowserFirefox && command <= CmdBrowserIE) return true;
    switch (command) {
    case CmdNew: case CmdClose: case CmdCloseAll: case CmdCloseOthers: case CmdCloseLeft: case CmdCloseRight:
    case CmdCloseUnchanged: case CmdCloseButPinned: case CmdSave: case CmdSaveAll: case CmdReload:
    case CmdUndo: case CmdRedo: case CmdNextTab: case CmdPrevTab:
    case CmdTabMoveFirst: case CmdTabMoveLast:
    case CmdDocumentSwitcher: case CmdPreviousDocumentSwitcher:
    case CmdFindNext: case CmdFindPrev:
    case CmdMoveOtherView: case CmdCloneOtherView: case CmdSwitchView:
    case CmdMoveNewInstance: case CmdLoadNewInstance:
    case CmdFullScreen: case CmdAlwaysOnTop: case CmdSyncScroll: case CmdSyncHorizontal:
    case CmdCopyAllNames: case CmdCopyAllPaths:
        return true;
    default: return false;
    }
}
void App::stopMacro() {
    if (!recordingDoc_)
        return;
    const int doc = recordingDoc_;
    recordingDoc_ = 0;
    if (doc > 0 && findDoc(doc)) sendTo(doc, SCI_STOPRECORD);
    host_.macroRecordingChanged(false);
    updateStatus();
}
void App::moveMacroRecording(int doc) {
    if (!recordingDoc_ || recordingDoc_ == doc) return;
    if (recordingDoc_ > 0 && findDoc(recordingDoc_)) sendTo(recordingDoc_,SCI_STOPRECORD);
    recordingDoc_ = doc ? doc : -1;
    if (doc > 0 && findDoc(doc)) sendTo(doc,SCI_STARTRECORD);
}
void App::recordExternalMacroStep(MacroStep step) {
    if (recordingDoc_ && !playingMacro_ && !macroCaptureDepth_) appendMacroStep(std::move(step));
}
void App::recordMacro(int doc, const SCNotification &notification) {
    if (doc != recordingDoc_ || playingMacro_ || macroCaptureDepth_) return;
    MacroStep step; std::string error;
    if (captureMacroStep(notification,step,error,recordingLimits_)) appendMacroStep(std::move(step));
    else if (!error.empty()) { stopMacro(); host_.alert(error); }
}
bool App::macroTextMessage(unsigned message) { return pointerText(message); }
bool App::captureMacroStep(const SCNotification &notification,MacroStep &step,std::string &error,const ResourceLimits &limits) {
    const auto maxMacroBytes = ResourceLimits::mib(limits.macroMemoryMiB);
    error.clear(); step = {};
    if (!allowedMacroMessage(notification.message)) return false;
    step.message = static_cast<unsigned>(notification.message); step.w = notification.wParam; step.l = notification.lParam;
    if (pointerText(step.message)) {
        const char *text = reinterpret_cast<const char *>(notification.lParam);
        if (!text)
            return false;
        size_t length = 0;
        if (countedText(step.message))
            length = notification.wParam;
        else
            while (length <= maxMacroBytes && text[length])
                ++length;
        if (length > maxMacroBytes) {
            error = "宏文本超过设置中的内存预算，录制已停止。";
            return false;
        }
        step.text.assign(text, length);
        step.l = 0;
    }
    return true;
}
void App::appendMacroStep(MacroStep step) {
    const auto bytes = step.memoryBytes();
    const auto maxMacroBytes = ResourceLimits::mib(recordingLimits_.macroMemoryMiB);
    if (bytes > maxMacroBytes || macroBytes_ > maxMacroBytes - bytes) {
        stopMacro(); host_.alert("宏录制超过设置中的内存预算，录制已停止。"); return;
    }
    macroBytes_ += bytes;
    macro_.push_back(std::move(step));
}
bool App::recordApplicationCommand(Command command) {
    if (!recordingDoc_ || playingMacro_ || macroCaptureDepth_ || !allowedApplicationCommand(command)) return false;
    MacroStep step; step.kind = 1; step.message = command; appendMacroStep(std::move(step));
    return true;
}
bool App::recordSearch(const FindRequest &query) {
    if (!recordingDoc_ || playingMacro_ || macroCaptureDepth_ || query.cancelled || !allowedSearchAction(query.action))
        return false;
    MacroStep step; step.kind = 2; step.query = query; appendMacroStep(std::move(step));
    return true;
}
void App::playMacro(int repetitions, bool untilEnd) {
    const auto steps = macro_;
    executeMacro(steps,repetitions,untilEnd);
}
void App::executeMacro(const std::vector<MacroStep> &steps,int repetitions,bool untilEnd,bool linePolicy) {
    if (playingMacro_) return;
    stopMacro();
    macroPlaybackError_.clear();
    if (steps.empty()) {
        macroPlaybackError_ = "没有可回放的宏。";
        host_.alert("没有可回放的宏。");
        return;
    }
    struct Target { int id = 0; uint64_t position = 0,length = 0; bool special = false; };
    const auto target = [&]() {
        Target result;
        result.id = host_.specialMacroTarget(result.position,result.length);
        result.special = result.id != 0;
        if (!result.special && active() && !active()->transient) {
            result.id = active()->id;
            result.position = send(SCI_GETCURRENTPOS); result.length = send(SCI_GETLENGTH);
        }
        return result;
    };
    if (repetitions < 1) return;
    const auto linePosition = [&](uint64_t &line,uint64_t &count) {
        uint64_t position = 0,length = 0;
        if (host_.specialMacroTarget(position,length)) {
            if (host_.specialMacroLines(line,count,macroPlaybackError_)) return true;
            if (macroPlaybackError_.empty()) macroPlaybackError_ = "无法取得分页宏目标的全文行位置。";
            return false;
        }
        if (!active() || active()->transient) { macroPlaybackError_ = "宏目标已经关闭。"; return false; }
        line = send(SCI_LINEFROMPOSITION,send(SCI_GETCURRENTPOS));
        count = send(SCI_GETLINECOUNT);
        return true;
    };
    playingMacro_ = true;
    struct PlayingEnd {
        bool &playing;
        ~PlayingEnd() { playing = false; }
    } playingEnd{playingMacro_};
    const auto limits = settings_.resources;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(limits.macroTimeMs);
    auto nextProgress = std::chrono::steady_clock::now()+std::chrono::milliseconds(100);
    struct ProgressEnd {
        Host &host;
        ~ProgressEnd() { host.macroProgress(0,true); }
    } progressEnd{host_};
    uint64_t firstLine = 0,firstCount = 1;
    if (linePolicy && !linePosition(firstLine,firstCount)) { host_.alert(macroPlaybackError_); return; }
    MacroLineRepeat lines(firstLine,firstCount);
    struct Affected { Target first; uint64_t growth = 0; };
    std::vector<Affected> affected;
    const auto touch = [&](const Target &current) {
        auto found = std::find_if(affected.begin(),affected.end(),[&](const auto &item) { return item.first.id == current.id; });
        if (found == affected.end()) {
            affected.push_back({current,0});
            if (current.special) host_.beginSpecialMacro(current.id);
            else { sendTo(current.id,SCI_AUTOCCANCEL); sendTo(current.id,SCI_BEGINUNDOACTION); }
            return true;
        }
        found->growth = current.length > found->first.length ? current.length-found->first.length : 0;
        uint64_t available = ResourceLimits::mib(limits.macroGrowthMiB);
        for (const auto &item : affected) {
            if (item.growth > available) return false;
            available -= item.growth;
        }
        return true;
    };
    size_t actions = 0;
    bool stopped = false;
    const auto keepRunning = [&] {
        if (std::chrono::steady_clock::now() > deadline) return false;
        const auto now = std::chrono::steady_clock::now();
        if (now < nextProgress) return true;
        nextProgress = now+std::chrono::milliseconds(50);
        return host_.macroProgress(actions,false);
    };
    for (int iteration = 0; iteration < repetitions; ++iteration) {
        const auto before = target();
        if (untilEnd && !linePolicy && before.position >= before.length)
            break;
        for (const auto &step : steps) {
            if (++actions > static_cast<size_t>(limits.macroSteps) || !keepRunning() ||
                !host_.waitMacroReady(keepRunning,macroPlaybackError_)) { stopped = true; break; }
            const auto current = target();
            if (!current.id || !touch(current)) { stopped = true; break; }
            if (current.special && !(step.kind == 1 && macroHostCommand(static_cast<Command>(step.message)))) {
                if (!host_.executeSpecialMacroStep(step,macroPlaybackError_)) { stopped = true; break; }
            }
            else if (step.kind == 1) {
                const auto command = static_cast<Command>(step.message);
                if (!host_.dispatchMacroCommand(command)) onCommand(command);
            }
            else if (step.kind == 2) {
                if (!executeMacroSearch(step.query)) {
                    macroPlaybackError_ = macroSearchError(); stopped = true; break;
                }
                while (macroSearchBusy()) {
                    pollBackground();
                    if (std::chrono::steady_clock::now() > deadline || !host_.macroProgress(actions,false)) {
                        cancelBackground(); stopped = true;
                    }
                    if (stopped) {
                        if (folderTask_) folderTask_->wait();
                        pollBackground(); break;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
                if (!macroSearchError().empty()) { macroPlaybackError_ = macroSearchError(); stopped = true; break; }
            }
            else if (step.kind == 3) insertColumn(step.column);
            else if (step.kind == 4) gotoLine(step.w,static_cast<uint64_t>(step.l));
            else if (step.message == SCI_REPLACESEL && step.w == 1) replaceTypedSelections(step.text);
            else send(step.message, step.w,
                      pointerText(step.message) ? reinterpret_cast<intptr_t>(step.text.c_str()) : step.l);
            if (!host_.waitMacroReady(keepRunning,macroPlaybackError_)) { stopped = true; break; }
            const auto after = target();
            if (after.id == current.id && !touch(after)) { stopped = true; break; }
        }
        if (stopped)
            break;
        if (linePolicy) {
            uint64_t line = 0,count = 0;
            if (!linePosition(line,count)) { stopped = true; break; }
            if (lines.complete(line,count)) break;
            if (iteration+1 == repetitions) stopped = true;
            continue;
        }
        const auto after = target();
        if (untilEnd && after.id == before.id && after.position <= before.position && after.length >= before.length) {
            stopped = true;
            break;
        }
        if (untilEnd && iteration + 1 == repetitions && after.position < after.length)
            stopped = true;
    }
    for (const auto &item : affected)
        if (!item.first.special && findDoc(item.first.id)) sendTo(item.first.id,SCI_ENDUNDOACTION);
    host_.endSpecialMacros();
    playingMacro_ = false;
    host_.macroProgress(0,true);
    updateStatus();
    if (stopped) {
        if (macroPlaybackError_.empty())
            macroPlaybackError_ = "宏已停止：未向文件尾推进，或已达到运行次数、时间、操作数或文本增长上限。";
        host_.alert(macroPlaybackError_);
    }
}
bool App::playMacroSteps(const std::vector<MacroStep> &steps,int repetitions,bool untilEnd) {
    if (playingMacro_) return false;
    if (repetitions < 1 || !validateMacroSteps(steps,settings_.resources)) {
        macroPlaybackError_ = "宏动作无效、超过内存预算或重复次数小于一；宏未执行。"; return false;
    }
    const auto playback = steps;
    executeMacro(playback,repetitions,untilEnd);
    return macroPlaybackError_.empty();
}
bool App::runMacro(const MacroRunRequest &request) {
    if (playingMacro_ || macroRecording()) {
        macroPlaybackError_ = "请先停止录制或等待当前宏运行完成。"; return false;
    }
    std::vector<MacroStep> steps;
    if (request.current) steps = macro_;
    else if (!namedMacro(request.name,steps)) {
        macroPlaybackError_ = "所选命名宏已不存在或配置校验未通过。"; return false;
    }
    if (request.repetitions < 1 || !validateMacroSteps(steps,settings_.resources)) {
        macroPlaybackError_ = "宏动作无效、超过内存预算或重复次数小于一；宏未执行。"; return false;
    }
    executeMacro(steps,request.untilEnd ? settings_.resources.macroSteps : request.repetitions,
        request.untilEnd,request.untilEnd);
    return macroPlaybackError_.empty();
}
void App::replaceTypedSelections(const std::string &text) {
    if (send(SCI_GETREADONLY)) return;
    const auto count = send(SCI_GETSELECTIONS);
    if (count < 1) return;
    if (count > settings_.resources.selectionCount ||
        text.size() > ResourceLimits::mib(settings_.resources.selectionTextMiB)/static_cast<uint64_t>(count)) {
        host_.alert("输入文本超过资源限额，文档保留。"); return;
    }
    if (count == 1 && text.find('\0') == std::string::npos) {
        send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>(text.c_str())); return;
    }
    struct Range { intptr_t begin,end,caret; size_t index; };
    std::vector<Range> ranges;
    const auto main = send(SCI_GETMAINSELECTION);
    for (intptr_t i = 0;i < count;++i)
        ranges.push_back({send(SCI_GETSELECTIONNSTART,i),send(SCI_GETSELECTIONNEND,i),0,static_cast<size_t>(i)});
    std::sort(ranges.begin(),ranges.end(),[](const auto &a,const auto &b) { return a.begin < b.begin; });
    for (size_t i = 1;i < ranges.size();++i) if (ranges[i-1].end > ranges[i].begin) {
        host_.alert("多光标输入选区重叠，文档保留。"); return;
    }
    send(SCI_BEGINUNDOACTION);
    for (auto i = ranges.rbegin();i != ranges.rend();++i) {
        send(SCI_SETTARGETRANGE,i->begin,i->end);
        send(SCI_REPLACETARGET,text.size(),reinterpret_cast<intptr_t>(text.data()));
    }
    intptr_t shift = 0;
    for (auto &r : ranges) {
        r.caret = r.begin+shift+static_cast<intptr_t>(text.size());
        shift += static_cast<intptr_t>(text.size())-(r.end-r.begin);
    }
    std::sort(ranges.begin(),ranges.end(),[](const auto &a,const auto &b) { return a.index < b.index; });
    for (size_t i = 0;i < ranges.size();++i)
        send(i ? SCI_ADDSELECTION : SCI_SETSELECTION,ranges[i].caret,ranges[i].caret);
    send(SCI_SETMAINSELECTION,main); send(SCI_ENDUNDOACTION);
}
void App::saveMacro() {
    stopMacro();
    if (macro_.empty()) {
        host_.alert("没有可保存的宏。");
        return;
    }
    const auto path = host_.promptSavePath("macro.nsm");
    if (path.empty())
        return;
    std::ostringstream out; writeMacroSteps(out,macro_);
    std::string error;
    if (!writeFileAtomic(path,out.str(),error)) host_.alert("无法保存宏：" + error);
}
void App::loadMacro() {
    const auto path = host_.promptOpenPath();
    if (path.empty())
        return;
    std::vector<NamedMacro> imported; std::string error;
    if (!readMacroFile(path,imported,error,settings_.resources)) { host_.alert(error); return; }
    size_t selected = 0;
    if (imported.size() > 1) {
        std::vector<std::string> names; for (const auto &m : imported) names.push_back(m.name);
        const int choice = host_.chooseItem("选择要载入的宏",names);
        if (choice < 0 || static_cast<size_t>(choice) >= imported.size()) return;
        selected = static_cast<size_t>(choice);
    }
    stopMacro();
    macro_ = std::move(imported[selected].steps);
    macroBytes_ = 0;
    for (const auto &step : macro_)
        macroBytes_ += step.memoryBytes();
}
void App::writeMacroSteps(std::ostream &out, const std::vector<MacroStep> &steps) {
    const bool withPrefix = std::any_of(steps.begin(),steps.end(),[](const auto &s) {
        return s.kind == 3 && !s.column.prefix.empty();
    });
    out << (withPrefix ? "NotepadSharpMacro6\n" : "NotepadSharpMacro5\n") << steps.size() << '\n';
    for (const auto &step : steps) {
        out << step.kind << ' ' << step.message << ' ' << step.w << ' ' << step.l << ' ' << std::quoted(step.text);
        if (step.kind == 2) {
            const auto &q = step.query;
            out << ' ' << std::quoted(q.find) << ' ' << std::quoted(q.replace) << ' ' << q.matchCase << ' '
                << q.wholeWord << ' ' << q.regex << ' ' << q.extended << ' ' << q.wrapAround << ' ' << q.backwards
                << ' ' << q.inSelection << ' ' << q.dotMatchesNewline << ' ' << q.unicode << ' ' << int(q.action);
            out << ' ' << q.purge << ' ' << q.markLine << ' ' << q.recursive << ' ' << q.hidden << ' '
                << q.projectMask << ' ' << std::quoted(q.directory) << ' ' << std::quoted(q.filters);
        } else if (step.kind == 3) {
            const auto &c = step.column;
            out << ' ' << std::quoted(c.text) << ' ' << c.start << ' ' << c.step << ' ' << c.width
                << ' ' << c.numbers << ' ' << c.hexadecimal << ' ' << c.original << ' ' <<
                c.repeat << ' ' << c.format << ' ' << c.leading;
            if (withPrefix) out << ' ' << std::quoted(c.prefix);
        }
        out << '\n';
    }
}
bool App::readMacroSteps(std::istream &in, std::vector<MacroStep> &steps,const ResourceLimits &limits) {
    const auto maxMacroBytes = ResourceLimits::mib(limits.macroMemoryMiB);
    std::string magic; in >> std::ws; std::getline(in,magic);
    // Binary input preserves quoted action bytes. Strip CR only on the format line.
    if (!magic.empty() && magic.back() == '\r') magic.pop_back();
    size_t count = 0, bytes = 0;
    const bool version6 = magic == "NotepadSharpMacro6";
    const bool version5 = version6 || magic == "NotepadSharpMacro5";
    const bool version4 = version5 || magic == "NotepadSharpMacro4";
    if ((magic != "NotepadSharpMacro1" && magic != "NotepadSharpMacro2" && magic != "NotepadSharpMacro3" && !version4) ||
        !(in >> count) || count > maxMacroBytes/sizeof(MacroStep)) return false;
    std::vector<MacroStep> parsed;
    for (size_t i = 0; i < count; ++i) {
        MacroStep step;
        if (magic != "NotepadSharpMacro1" && !(in >> step.kind)) return false;
        if (!(in >> step.message >> step.w >> step.l >> std::quoted(step.text)) || step.kind < 0 ||
            step.kind > (magic == "NotepadSharpMacro3" || version4 ? 4 : 3))
            return false;
        if (step.kind == 0) {
            if (!allowedMacroMessage(step.message) || (countedText(step.message) && step.w != step.text.size()) ||
                (!pointerText(step.message) && !step.text.empty()) ||
                (pointerText(step.message) && step.l != 0) ||
                (pointerText(step.message) && !countedText(step.message) && step.text.find('\0') != std::string::npos))
                return false;
        } else if (step.kind == 4) {
            if (step.message || !step.w || step.l < 1 || !step.text.empty()) return false;
        } else {
            if (step.w || step.l || !step.text.empty()) return false;
            if (step.kind == 1 && !allowedApplicationCommand(static_cast<Command>(step.message))) return false;
            if (step.kind != 1 && step.message) return false;
        }
        if (step.kind == 2) {
            auto &q = step.query; int action = -1;
            if (!(in >> std::quoted(q.find) >> std::quoted(q.replace) >> q.matchCase >> q.wholeWord >> q.regex
                  >> q.extended >> q.wrapAround >> q.backwards >> q.inSelection >> q.dotMatchesNewline
                  >> q.unicode >> action)) return false;
            q.action = static_cast<FindAction>(action); q.cancelled = false;
            if (version4 &&
                (!(in >> q.purge >> q.markLine >> q.recursive >> q.hidden >> q.projectMask >>
                    std::quoted(q.directory) >> std::quoted(q.filters)) || q.projectMask > 7 ||
                 q.directory.find('\0') != std::string::npos || q.filters.find('\0') != std::string::npos)) return false;
            if (!allowedSearchAction(q.action)) return false;
        } else if (step.kind == 3) {
            auto &c = step.column;
            if (!(in >> std::quoted(c.text) >> c.start >> c.step >> c.width >> c.numbers >> c.hexadecimal) ||
                c.width < 0 || c.width > 64 || c.text.size() > maxMacroBytes ||
                c.text.find_first_of("\r\n\0",0,3) != std::string::npos) return false;
            if (version5 && (!(in >> c.original >> c.repeat >> c.format >> c.leading) ||
                (version6 && !(in >> std::quoted(c.prefix))) || !validColumnRequest(c))) return false;
            c.cancelled = false;
        }
        if (step.memoryBytes() > maxMacroBytes-bytes) return false;
        bytes += step.memoryBytes();
        parsed.push_back(std::move(step));
    }
    steps = std::move(parsed);
    return true;
}
std::vector<std::string> App::macroNames() const {
    std::vector<std::string> names;
    for (const auto &macro : macroLibrary_) names.push_back(macro.name);
    return names;
}
bool App::persistMacroLibrary(const std::vector<NamedMacro> &library) {
    std::string error;
    const bool saved = publishMacroLibrary(library,nullptr,error);
    if (!saved && !error.empty()) host_.alert(error);
    return saved;
}
bool App::publishMacroLibrary(const std::vector<NamedMacro> &library,const EditorSettings *candidate,std::string &error) {
    error.clear();
    if (!canWriteState()) { error = "当前实例不能保存宏。"; return false; }
    if (!macroLibrary_.empty() && !verifyMacroLibrary()) { error = "请先确认现有宏配置。"; return false; }
    const auto &limits = candidate ? candidate->resources : settings_.resources;
    std::string bytes,approval;
    if (!serializeMacroLibrary(library,limits,bytes)) { error = "宏库超过资源预算。"; return false; }
    const auto path = (std::filesystem::u8path(host_.stateDirectory())/"macros.nsl").u8string();
    ConfigurationPublication publication,receipt;
    if (!CommandTrust::approvalRecord(bytes,approval,error) ||
        !publication.prepare(path,bytes,ResourceLimits::mib(limits.macroLibraryMiB),error) ||
        !receipt.prepare(path+".hmac",approval,256,error)) return false;
    if (!publication.publish(error) || !receipt.publish(error) ||
        !CommandTrust::verify(path,CommandTrust::signature(bytes),bytes.size()+1,error) ||
        (candidate && !saveSettingsChecked(*candidate,error))) {
        std::string failure;
        if (!receipt.rollback(failure)) error += "\n宏确认记录回滚失败："+failure;
        if (!publication.rollback(failure)) error += "\n宏配置回滚失败："+failure;
        return false;
    }
    macroLibrarySignature_ = CommandTrust::signature(bytes); return true;
}
bool App::serializeMacroLibrary(const std::vector<NamedMacro> &library,const ResourceLimits &limits,std::string &bytes) const {
    uint64_t used = 0; const auto budget = ResourceLimits::mib(limits.macroLibraryMiB);
    for (const auto &m : library) {
        used += sizeof(NamedMacro)+m.name.size()+1;
        for (const auto &s : m.steps) used += s.memoryBytes();
        if (used > budget) return false;
    }
    std::ostringstream out; out << "NotepadSharpMacroLibrary1\n" << library.size() << '\n';
    for (const auto &macro : library) { out << std::quoted(macro.name) << '\n'; writeMacroSteps(out,macro.steps); }
    bytes = out.str();
    if (bytes.size() > budget) return false;
    return true;
}
void App::loadMacroLibrary() {
    const auto path = std::filesystem::u8path(host_.stateDirectory())/"macros.nsl";
    std::error_code ec;
    const auto size = std::filesystem::file_size(path,ec);
    if (ec) return;
    auto fail = [&] { host_.alert("宏库损坏或超过设置中的资源预算，现有配置保留。"); };
    const auto budget = ResourceLimits::mib(settings_.resources.macroLibraryMiB);
    if (size > budget) { fail(); return; }
    std::string bytes,error; std::vector<NamedMacro> library;
    if (!readFileBounded(path.u8string(),budget,bytes,error) || !parseMacroLibrary(bytes,library)) { fail(); return; }
    macroLibrary_ = std::move(library); macroLibrarySignature_ = CommandTrust::signature(bytes);
    host_.macroLibraryChanged();
}
bool App::parseMacroLibrary(const std::string &bytes,std::vector<NamedMacro> &result) const {
    const auto budget = ResourceLimits::mib(settings_.resources.macroLibraryMiB);
    if (bytes.size() > budget) return false;
    std::istringstream in(bytes); std::string magic; std::getline(in,magic);
    if (!magic.empty() && magic.back() == '\r') magic.pop_back();
    size_t count = 0;
    if (magic != "NotepadSharpMacroLibrary1" || !(in >> count) || count > budget/sizeof(NamedMacro)) return false;
    std::vector<NamedMacro> library; std::set<std::string> names;
    uint64_t used = 0;
    for (size_t i = 0; i < count; ++i) {
        NamedMacro macro;
        if (!(in >> std::quoted(macro.name)) || !validMacroName(macro.name) || !names.insert(macro.name).second ||
            !readMacroSteps(in,macro.steps,settings_.resources)) return false;
        used += sizeof(NamedMacro)+macro.name.size()+1;
        for (const auto &s : macro.steps) used += s.memoryBytes();
        if (used > budget) return false;
        library.push_back(std::move(macro));
    }
    in >> std::ws; if (!in.eof()) return false;
    result = std::move(library); return true;
}
bool App::verifyMacroLibrary() const {
    const auto path = (std::filesystem::u8path(host_.stateDirectory())/"macros.nsl").u8string();
    std::string error;
    if (CommandTrust::verify(path,macroLibrarySignature_,ResourceLimits::mib(settings_.resources.macroLibraryMiB),error)) return true;
    host_.reviewCommandConfiguration(path,error); return false;
}
bool App::approveMacroLibrary(std::string &error,const std::string *reviewedBytes) {
    if (!canWriteState()) { error = "当前实例不能写入配置目录。"; return false; }
    const auto path = std::filesystem::u8path(host_.stateDirectory())/"macros.nsl";
    std::error_code ec;
    if (!std::filesystem::exists(path,ec) && !ec && macroLibrary_.empty()) return true;
    std::string bytes; std::vector<NamedMacro> library;
    if (!readFileBounded(path.u8string(),ResourceLimits::mib(settings_.resources.macroLibraryMiB),bytes,error)) return false;
    if (reviewedBytes && bytes != *reviewedBytes) { error = "宏库已发生变化，请重新核对。"; return false; }
    if (!parseMacroLibrary(bytes,library)) { error = "宏库格式无效，未确认，原配置保留。"; return false; }
    if (!CommandTrust::approve(path.u8string(),bytes,error)) return false;
    macroLibrary_ = std::move(library); macroLibrarySignature_ = CommandTrust::signature(bytes);
    host_.macroLibraryChanged(); return true;
}
bool App::saveNamedMacro(const std::string &name) {
    stopMacro();
    return saveNamedMacro(name,macro_);
}
bool App::validateMacroSteps(const std::vector<MacroStep> &steps,const ResourceLimits &limits) {
    const auto maxMacroBytes = ResourceLimits::mib(limits.macroMemoryMiB);
    if (steps.size() > maxMacroBytes/sizeof(MacroStep)) return false;
    size_t bytes = 0;
    for (const auto &step : steps) {
        if (step.memoryBytes() > maxMacroBytes-bytes) return false;
        bytes += step.memoryBytes();
    }
    std::ostringstream out; writeMacroSteps(out,steps);
    std::istringstream in(out.str()); std::vector<MacroStep> checked;
    return readMacroSteps(in,checked,limits);
}
bool App::saveNamedMacro(const std::string &name,const std::vector<MacroStep> &steps) {
    if (!validMacroName(name) || steps.empty() || !validateMacroSteps(steps,settings_.resources)) return false;
    auto library = macroLibrary_;
    auto it = std::find_if(library.begin(),library.end(),[&](const auto &m) { return m.name == name; });
    if (it == library.end()) library.push_back({name,steps}); else it->steps = steps;
    if (!persistMacroLibrary(library)) return false;
    macroLibrary_ = std::move(library); host_.macroLibraryChanged(); return true;
}
bool App::saveNamedMacroShortcut(const std::string &name,const std::string &key,std::string &error) {
    error.clear();
    stopMacro();
    if (!canWriteState()) { error = "当前实例不能保存宏。"; return false; }
    if (!validMacroName(name) || macro_.empty() || !validateMacroSteps(macro_,settings_.resources)) {
        error = "请检查宏名称、录制内容和资源预算。"; return false;
    }
    auto library = macroLibrary_;
    const auto found = std::find_if(library.begin(),library.end(),[&](const auto &m) { return m.name == name; });
    if (found == library.end()) library.push_back({name,macro_}); else found->steps = macro_;
    auto candidate = settings();
    candidate.importedShortcuts.erase(std::remove_if(candidate.importedShortcuts.begin(),candidate.importedShortcuts.end(),
        [&](const auto &binding) { return binding.macro == name; }),candidate.importedShortcuts.end());
    if (!key.empty()) {
        ImportedShortcut binding; binding.macro = name; binding.keys = {key};
        candidate.importedShortcuts.push_back(std::move(binding));
    }
    if (!validateSettings(candidate)) { error = "快捷键或设置超过资源预算。"; return false; }
    if (!publishMacroLibrary(library,&candidate,error)) return false;
    macroLibrary_ = std::move(library);
    host_.macroLibraryChanged();
    return true;
}
bool App::namedMacro(const std::string &name,std::vector<MacroStep> &steps) const {
    const auto it = std::find_if(macroLibrary_.begin(),macroLibrary_.end(),[&](const auto &m) { return m.name == name; });
    if (it == macroLibrary_.end() || !verifyMacroLibrary()) return false;
    steps = it->steps; return true;
}
bool App::runNamedMacro(const std::string &name, int repetitions) {
    if (playingMacro_) return false;
    const auto it = std::find_if(macroLibrary_.begin(),macroLibrary_.end(),[&](const auto &m) { return m.name == name; });
    if (it == macroLibrary_.end() || repetitions < 1 || !validateMacroSteps(it->steps,settings_.resources) ||
        !verifyMacroLibrary()) return false;
    return playMacroSteps(it->steps,repetitions);
}
bool App::deleteNamedMacro(const std::string &name) {
    auto library = macroLibrary_;
    library.erase(std::remove_if(library.begin(),library.end(),[&](const auto &m) { return m.name == name; }),library.end());
    if (library.size() == macroLibrary_.size()) return false;
    auto candidate = settings();
    candidate.importedShortcuts.erase(std::remove_if(candidate.importedShortcuts.begin(),candidate.importedShortcuts.end(),
        [&](const auto &binding) { return binding.macro == name; }),candidate.importedShortcuts.end());
    std::string error;
    const auto *updated = candidate.importedShortcuts.size() == settings_.importedShortcuts.size() ? nullptr : &candidate;
    if (!publishMacroLibrary(library,updated,error)) {
        if (!error.empty()) host_.alert(error);
        return false;
    }
    macroLibrary_ = std::move(library); host_.macroLibraryChanged(); return true;
}
void App::completeWord(bool automatic) {
    beginCompletion(false,automatic);
}
void App::completePath() {
    if (!active() || active()->transient || send(SCI_GETREADONLY) || !send(SCI_GETSELECTIONEMPTY)) return;
    const auto caret = send(SCI_GETCURRENTPOS),line = send(SCI_LINEFROMPOSITION,caret);
    const auto begin = send(SCI_POSITIONFROMLINE,line);
    if (uint64_t(caret-begin) > ResourceLimits::mib(settings_.resources.completionMemoryMiB)) {
        host_.findFeedback("路径补全上下文超过内存预算。"); return;
    }
    if (pathCompletionJob_) {
        if (pathCompletionDoc_ != active()->id || pathCompletionRevision_ != active()->revision ||
            pathCompletionCaret_ != caret || pathCompletionJob_->cancel) {
            pathCompletionJob_->cancel = true; pendingPathCompletion_ = true;
        }
        return;
    }
    if (completionJob_) completionJob_->progress.cancel = true;
    completionCapture_.reset(); pendingCompletion_ = false;
    std::string text(static_cast<size_t>(caret-begin)+1,'\0');
    Sci_TextRangeFull range{{begin,caret},text.data()};
    send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); text.resize(text.size()-1);
    std::error_code ec;
    const auto base = active()->path.empty() ? std::filesystem::current_path(ec) :
        std::filesystem::absolute(std::filesystem::u8path(active()->path),ec).parent_path();
    if (ec) return;
    pathCompletionDoc_ = active()->id; pathCompletionRevision_ = active()->revision; pathCompletionCaret_ = caret;
    pathCompletionJob_ = std::make_unique<PathCompletionJob>(std::move(text),base.u8string(),settings_.resources);
}
bool App::apiForLanguage(const std::string &language,std::string &api,std::string &error) const {
    api.clear(); error.clear();
    if (language.empty() || language.find('\0') != std::string::npos ||
        language.find_first_of("/\\") != std::string::npos || language == "..") {
        error = "语言 API 名称无效。"; return false;
    }
    if (host_.stateDirectory().empty()) { api = bundledApi(language); return true; }
    const auto path = (std::filesystem::u8path(host_.stateDirectory())/"api"/(language+".api")).u8string();
    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::u8path(path),ec) && !ec) {
        api = bundledApi(language); return true;
    }
    if (!readFileBounded(path,static_cast<size_t>(ResourceLimits::mib(settings_.resources.completionMemoryMiB)),api,error) ||
        !validateApiSignatures(api,settings_.resources)) {
        api.clear(); error = "语言 API 配置无法读取或无效："+path; return false;
    }
    return true;
}
void App::showCallTip(bool automatic) {
    beginCompletion(true,automatic);
}
void App::beginCompletion(bool callTip,bool automatic,int sourceMode) {
    pendingPathCompletion_ = false;
    if (pathCompletionJob_) pathCompletionJob_->cancel = true;
    const auto *doc = active();
    if (!doc || doc->transient || recordingDoc_ || playingMacro_ || send(SCI_GETREADONLY) ||
        !send(SCI_GETSELECTIONEMPTY) || (automatic && !autoComplete_)) return;
    const auto caret = send(SCI_GETCURRENTPOS);
    if (automatic && callTipDoc_ == doc->id && callTipCaret_ == caret && callTipRevision_ == doc->revision) return;
    if (completionJob_) {
        completionJob_->progress.cancel = true;
        pendingCompletion_ = true; pendingCallTip_ = callTip; pendingAutomatic_ = automatic;
        pendingCompletionMode_ = sourceMode;
        return;
    }
    completionCapture_.reset();
    completionDoc_ = doc->id; completionCaret_ = caret; completionRevision_ = doc->revision;
    completionCallTip_ = callTip; completionAutomatic_ = automatic;
    completionLimits_ = settings_.resources; completionSettings_ = settings_.completion;
    if (sourceMode >= 0) completionSettings_.mode = sourceMode;
    const auto info = documents();
    const auto item = std::find_if(info.begin(),info.end(),[&](const auto &d) { return d.id == doc->id; });
    if (item == info.end()) return;
    completionLanguage_ = item->language; completionKeywords_ = doc->keywords;
    ApiDefinitions api; std::string error;
    if (!apiForLanguage(doc->syntaxLanguage,completionApi_,error)) { host_.findFeedback(error); return; }
    if (!parseApiDefinitions(completionApi_,api,error,completionLimits_)) return;
    auto start = caret;
    while (start > 0) {
        const auto c = static_cast<unsigned char>(send(SCI_GETCHARAT,start-1));
        if (c < 128 && !std::isalnum(c) && c != '_' && api.additionalWordChars.find(static_cast<char>(c)) == std::string::npos) break;
        --start;
    }
    completionPrefixBytes_ = caret-start; completionPrefix_.clear();
    if (completionPrefixBytes_ >= (automatic ? settings_.completion.triggerLength : 1) &&
        uint64_t(completionPrefixBytes_) < ResourceLimits::mib(settings_.resources.completionMemoryMiB)) {
        std::string prefix(static_cast<size_t>(completionPrefixBytes_)+1,'\0');
        Sci_TextRangeFull range{{start,caret},prefix.data()};
        send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); prefix.pop_back();
        if (!automatic || !settings_.completion.ignoreNumbers || !std::isdigit(static_cast<unsigned char>(prefix[0])))
            completionPrefix_ = std::move(prefix);
    }
    if (!callTip && completionPrefix_.empty()) { send(SCI_AUTOCCANCEL); return; }
    callTipDoc_ = doc->id; callTipCaret_ = caret; callTipRevision_ = doc->revision;
    const auto suffix = std::filesystem::u8path(documentIdentity(*doc)).extension().u8string();
    completionCapture_ = std::make_unique<OrdinaryCompletionCapture>(send(SCI_GETLENGTH),suffix,error);
    completionDeadline_ = std::chrono::steady_clock::now()+std::chrono::milliseconds(settings_.resources.completionTimeMs);
    if (!error.empty()) { completionCapture_.reset(); host_.findFeedback(error); return; }
    pollCompletion();
}
void App::pollCompletion() {
    if (pathCompletionJob_) {
        const auto *doc = active();
        const bool current = doc && doc->id == pathCompletionDoc_ && doc->revision == pathCompletionRevision_ &&
            send(SCI_GETCURRENTPOS) == pathCompletionCaret_ && !send(SCI_GETREADONLY) && send(SCI_GETSELECTIONEMPTY);
        if (!current) pathCompletionJob_->cancel = true;
        if (pathCompletionJob_->done()) {
            auto job = std::move(pathCompletionJob_);
            if (current && !job->cancel) {
                const auto &result = job->result;
                if (!result.error.empty()) host_.findFeedback(result.error);
                else if (result.candidates.empty()) send(SCI_AUTOCCANCEL);
                else {
                    std::string list; for (const auto &name : result.candidates) { if (!list.empty()) list += '\n'; list += name; }
                    send(SCI_AUTOCSETSEPARATOR,'\n'); send(SCI_AUTOCSETIGNORECASE,0); send(SCI_AUTOCSETDROPRESTOFWORD,0);
                    send(SCI_AUTOCSETMAXHEIGHT,10); send(SCI_AUTOCSHOW,result.prefixBytes,reinterpret_cast<intptr_t>(list.c_str()));
                }
            }
            if (pendingPathCompletion_) { pendingPathCompletion_ = false; completePath(); }
        }
    }
    if (!completionCapture_ && !completionJob_) return;
    const auto *doc = active();
    const bool current = doc && doc->id == completionDoc_ && doc->revision == completionRevision_ &&
        send(SCI_GETCURRENTPOS) == completionCaret_ && !send(SCI_GETREADONLY) && send(SCI_GETSELECTIONEMPTY);
    const bool expired = std::chrono::steady_clock::now() > completionDeadline_;
    if (!current || expired) {
        if (completionJob_) completionJob_->progress.cancel = true;
        else { completionCapture_.reset(); return; }
    }
    if (completionJob_) {
        if (!completionJob_->done()) return;
        auto job = std::move(completionJob_);
        if (current && !expired && !job->progress.cancel && job->error.empty()) {
            if (!job->tip.text.empty()) {
                const auto selected = currentCallTip_.selected,position = currentCallTip_.position;
                currentCallTip_ = std::move(job->tip);
                if (position == currentCallTip_.position && selected < currentCallTip_.overloads.size()) currentCallTip_.selected = selected;
                cycleCallTip(0);
            } else {
                send(SCI_CALLTIPCANCEL); currentCallTip_ = {}; callTipPosition_ = -1;
                if (job->candidates.empty()) send(SCI_AUTOCCANCEL);
                else {
                    std::string list; for (const auto &word : job->candidates) { if (!list.empty()) list += '\n'; list += word; }
                    ApiDefinitions api; std::string error; parseApiDefinitions(completionApi_,api,error,completionLimits_);
                    send(SCI_AUTOCSETSEPARATOR,'\n'); send(SCI_AUTOCSETIGNORECASE,completionSettings_.ignoreCase || api.ignoreCase);
                    send(SCI_AUTOCSETCHOOSESINGLE,0); send(SCI_AUTOCSETDROPRESTOFWORD,1); send(SCI_AUTOCSETMAXHEIGHT,10);
                    send(SCI_AUTOCSHOW,completionPrefixBytes_,reinterpret_cast<intptr_t>(list.c_str()));
                }
            }
        } else if (current && !job->error.empty() && !completionAutomatic_) host_.findFeedback(job->error);
        job.reset(); completionCapture_.reset();
        if (pendingCompletion_) {
            pendingCompletion_ = false; beginCompletion(pendingCallTip_,pendingAutomatic_,pendingCompletionMode_);
        }
        return;
    }
    if (!current || expired) return;
    auto &capture = *completionCapture_; std::string error;
    const auto count = static_cast<size_t>(std::min<uint64_t>(262144,capture.size-capture.captured));
    if (count) {
        std::string bytes(count+1,'\0');
        Sci_TextRangeFull range{{static_cast<Sci_Position>(capture.captured),static_cast<Sci_Position>(capture.captured+count)},bytes.data()};
        send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); bytes.pop_back();
        if (!capture.append(bytes,error)) { completionCapture_.reset(); host_.findFeedback(error); return; }
    }
    if (capture.captured == capture.size) {
        DiskDocument::Progress progress;
        auto snapshot = capture.finish(progress,error);
        if (!snapshot) { completionCapture_.reset(); host_.findFeedback(error); return; }
        completionJob_ = std::make_unique<CompletionJob>(std::move(snapshot),completionCaret_,0,
            completionPrefix_,completionKeywords_,completionLanguage_,completionApi_,completionCallTip_,completionAutomatic_,
            completionLimits_,completionSettings_);
    }
}
void App::cycleCallTip(int direction) {
    if (currentCallTip_.overloads.empty()) return;
    currentCallTip_.select(direction);
    send(SCI_AUTOCCANCEL);
    callTipText_ = currentCallTip_.text; callTipPosition_ = currentCallTip_.position;
    send(SCI_CALLTIPSHOW,currentCallTip_.position,reinterpret_cast<intptr_t>(currentCallTip_.text.c_str()));
    send(SCI_CALLTIPSETHLT,currentCallTip_.highlightStart,currentCallTip_.highlightEnd);
}
void App::importApi() {
    if (!active()) return;
    const auto path = host_.promptOpenPath();
    if (path.empty()) return;
    const auto info = documents();
    const auto item = std::find_if(info.begin(),info.end(),[&](const auto &d) { return d.id == active()->id; });
    if (item == info.end()) return;
    std::string error;
    const auto syntax = syntaxForDocument(active()->id);
    if (!importApiForLanguage(syntaxThemeLanguage(syntax.properties,syntax.lexer),path,error)) { host_.alert(error); return; }
    host_.findFeedback("API 签名已导入，Ctrl+Shift+Space 显示调用提示。");
}
bool App::importApiForLanguage(const std::string &language,const std::string &path,std::string &error) {
    if (stateLock_ == -1) { error = "当前配置目录不可写。"; return false; }
    if (language.empty() || language == ".." || language.find_first_of("/\\") != std::string::npos ||
        language.find('\0') != std::string::npos) { error = "API 语言名称无效。"; return false; }
    std::string api;
    if (!readFileBounded(path,static_cast<size_t>(ResourceLimits::mib(settings_.resources.completionMemoryMiB)),api,error)) return false;
    if (!validateApiSignatures(api,settings_.resources)) {
        error = "API 格式无效。支持 Notepad++ autoCompletion XML 或逐行函数签名。"; return false;
    }
    std::error_code ec;
    const auto folder = std::filesystem::u8path(host_.stateDirectory())/"api";
    std::filesystem::create_directories(folder,ec);
    if (ec) { error = ec.message(); return false; }
    if (!writeFileAtomic((folder/(language+".api")).u8string(),api,error)) return false;
    apiDoc_ = 0; callTipDoc_ = 0;
    if (completionJob_) completionJob_->progress.cancel = true;
    else completionCapture_.reset();
    pendingCompletion_ = false;
    return true;
}
