#include "App.h"
#include "AtomicFile.h"
#include "TextStatistics.h"
#include "DocumentSummary.h"
#include "SummarySelections.h"
#include "Scintilla.h"
#include "TextEncoding.h"
#include "NppPreferences.h"
#include "SelectionCommands.h"
#include "MarkCommands.h"
#include "SearchOptions.h"
#include "FoldCommands.h"
#include "Redaction.h"
#include "FileReadOnly.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <thread>
namespace fs = std::filesystem;

bool App::referenceCommand(Command command) {
    if (command >= CmdFoldLevel1 && command <= CmdUnfoldLevel8) {
        const bool expand = command >= CmdUnfoldLevel1;
        executeFoldLevel([&](unsigned m,uintptr_t w,intptr_t l) { return send(m,w,l); },
            command-(expand ? CmdUnfoldLevel1 : CmdFoldLevel1),expand);
        return true;
    }
    if (occurrenceCommandId(command)) {
        executeOccurrenceCommand(command,multiSelectFlags_,
            [&](unsigned m,uintptr_t w,intptr_t l) { return send(m,w,l); });
        return true;
    }
    if (markCommandId(command)) return markCommand(command);
    if (beginEndCommandId(command)) {
        if (!active()) return true;
        auto &begin = active()->beginSelection[std::clamp(host_.editorViewIndex(active()->id),0,1)];
        const auto caret = send(SCI_GETCURRENTPOS);
        if (begin < 0) {
            begin = caret; host_.setStatus("已记录选择起点；移动光标后再次执行本命令结束选择。");
        } else {
            send(SCI_CHANGESELECTIONMODE,command == CmdBeginEndRectangle ? SC_SEL_RECTANGLE : SC_SEL_STREAM);
            send(command == CmdBeginEndRectangle ? SCI_SETANCHOR : SCI_SETSEL,
                std::min(begin,send(SCI_GETLENGTH)),caret);
            begin = -1; updateStatus();
        }
        return true;
    }
    switch (command) {
    case CmdRedact: case CmdRedactBullet: {
        std::string error;
        if (!redactSelection([&](unsigned m,uintptr_t w,intptr_t l) { return send(m,w,l); },
            command == CmdRedactBullet,ResourceLimits::mib(settings_.resources.selectionTextMiB),error)) host_.alert(error);
        return true;
    }
    case CmdPasteHtml: case CmdPasteRtf: {
        std::string bytes;
        if (!host_.clipboardFormat(command == CmdPasteHtml ? "html" : "rtf",bytes)) return true;
        bytes.resize(bytes.find('\0') == std::string::npos ? bytes.size() : bytes.find('\0'));
        if (bytes.size() > ResourceLimits::mib(settings_.resources.selectionTextMiB)) {
            host_.alert("剪贴板源码超过选区文本资源限额，文档保留。"); return true;
        }
        send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>(bytes.c_str()));
        return true;
    }
    case CmdCopyAllNames: case CmdCopyAllPaths: host_.copyAllDocumentNames(command == CmdCopyAllPaths); return true;
    case CmdIncrementalFind: host_.showIncrementalFind(); return true;
    case CmdHistory: {
        const auto entries = historyEntries();
        std::vector<std::string> labels;
        for (const auto &entry : entries)
            labels.push_back(std::string(entry.recovery ? "恢复 · " : "备份 · ")+entry.source+" · "+std::to_string(entry.timestamp));
        const auto selected = host_.chooseItem("恢复历史版本（打开为未保存副本）",labels);
        if (selected >= 0 && selected < static_cast<int>(entries.size())) restoreVersion(entries[selected].id);
        return true;
    }
    case CmdMonitorFile:
        toggleMonitoring();
        return true;
    case CmdReopenClosed:
        if (!closedFiles_.empty()) {
            const auto path = closedFiles_.back();
            closedFiles_.pop_back();
            openPath(path);
        }
        return true;
    case CmdCharacterPanel: host_.showCharacterPanel(); return true;
    case CmdClipboardHistory: host_.showClipboardHistory(); return true;
    case CmdDistractionFree: host_.toggleDistractionFree(); return true;
    case CmdPostIt: host_.togglePostIt(); return true;
    case CmdTextRTL: case CmdTextLTR:
        send(SCI_SETBIDIRECTIONAL,command == CmdTextRTL ? SC_BIDIRECTIONAL_R2L : SC_BIDIRECTIONAL_L2R);
        return true;
    case CmdNonPrinting: case CmdControlCharacters: {
        auto candidate = settings();
        if (command == CmdNonPrinting) candidate.nonPrinting = !candidate.nonPrinting;
        else candidate.controlCharacters = !candidate.controlCharacters;
        setSettings(candidate); return true;
    }
    case CmdIndentGuides:
    case CmdWrapSymbols: {
        auto candidate = settings();
        if (command == CmdIndentGuides) candidate.indentGuides = !candidate.indentGuides;
        else candidate.wrapSymbols = !candidate.wrapSymbols;
        setSettings(candidate); return true;
    }
    case CmdFullScreen:
        fullScreen_ = !fullScreen_;
        host_.setFullScreen(fullScreen_);
        return true;
    case CmdAlwaysOnTop:
        alwaysOnTop_ = !alwaysOnTop_;
        host_.setAlwaysOnTop(alwaysOnTop_);
        return true;
    case CmdFoldCurrent:
    case CmdUnfoldCurrent: {
        auto line = send(SCI_LINEFROMPOSITION, send(SCI_GETCURRENTPOS));
        if (!(send(SCI_GETFOLDLEVEL, line) & SC_FOLDLEVELHEADERFLAG))
            line = send(SCI_GETFOLDPARENT, line);
        if (line >= 0)
            send(SCI_FOLDLINE, line,
                 command == CmdFoldCurrent ? SC_FOLDACTION_CONTRACT : SC_FOLDACTION_EXPAND);
        return true;
    }
    case CmdHideLines: {
        auto start = send(SCI_LINEFROMPOSITION, send(SCI_GETSELECTIONSTART));
        auto last = send(SCI_LINEFROMPOSITION, send(SCI_GETSELECTIONEND));
        if (last > start && send(SCI_POSITIONFROMLINE, last) == send(SCI_GETSELECTIONEND))
            --last;
        start = std::max<intptr_t>(1, start);
        if (last >= start) {
            send(SCI_HIDELINES, start, last);
            send(SCI_GOTOLINE, start - 1);
        }
        return true;
    }
    case CmdShowAllLines:
        send(SCI_SHOWLINES, 0, send(SCI_GETLINECOUNT) - 1);
        return true;
    case CmdNextTab:
    case CmdPrevTab:
        if (!docs_.empty()) {
            const int index = (active_ + (command == CmdNextTab ? 1 : -1) + static_cast<int>(docs_.size())) %
                              static_cast<int>(docs_.size());
            onTabChanged(docs_[index].id);
        }
        return true;
    case CmdCopyFullPath:
    case CmdCopyFileName:
    case CmdCopyDirectory:
        if (active()) {
            const auto path = active()->path.empty() ? fs::u8path(bufferName(*active())) :
                fs::absolute(fs::u8path(active()->path));
            const auto text = command == CmdCopyFileName    ? path.filename().u8string()
                              : command == CmdCopyDirectory ? path.parent_path().u8string()
                                                            : path.u8string();
            send(SCI_COPYTEXT, text.size(), reinterpret_cast<intptr_t>(text.data()));
        }
        return true;
    case CmdReload:
        reloadActive();
        return true;
    case CmdSaveCopy:
        saveCopy();
        return true;
    case CmdCloseOthers:
    case CmdCloseLeft:
    case CmdCloseRight:
    case CmdCloseUnchanged:
    case CmdCloseButPinned:
        closeGroup(command);
        return true;
    case CmdReadOnlyAll:
    case CmdClearReadOnlyAll:
        if (savingForbidden_ && command == CmdClearReadOnlyAll) { host_.alert("此实例启动时禁止解除只读。"); return true; }
        for (auto &doc : docs_)
            if (!doc.transient && !doc.monitoring)
                setUserReadOnly(doc.id,command == CmdReadOnlyAll);
        updateStatus(); return true;
    case CmdReadOnly:
        if (savingForbidden_) { host_.alert("此实例启动时禁止解除只读。"); return true; }
        if (monitoring()) {
            host_.alert("请先停止文件监视，再调整只读状态。");
            return true;
        }
        if (active() && !active()->transient)
            setUserReadOnly(active()->id,!active()->userReadOnly);
        updateStatus();
        return true;
    case CmdSystemReadOnly: {
        auto *doc = active(); if (!doc || doc->transient) return true;
        std::string error; bool value = false;
        if (!toggleFileReadOnly(doc->path,value,error)) host_.alert(error);
        else { doc->fileReadOnly = value; applyReadOnly(*doc); updateStatus(); }
        return true;
    }
    case CmdStatistics:
        documentStatistics();
        return true;
    case CmdGotoBrace:
    case CmdSelectBrace: {
        const auto pos = send(SCI_GETCURRENTPOS);
        auto brace = pos;
        auto match = send(SCI_BRACEMATCH, pos, 0);
        if (match < 0 && pos > 0) {
            brace = pos - 1;
            match = send(SCI_BRACEMATCH, brace, 0);
        }
        if (match >= 0) {
            if (command == CmdGotoBrace)
                send(SCI_GOTOPOS, match);
            else
                send(SCI_SETSEL, std::min(brace, match) + 1, std::max(brace, match));
            send(SCI_SCROLLCARET);
        }
        return true;
    }
    default:
        return false;
    }
}
bool App::markCommand(Command command) {
    if (!active()) return true;
    const auto action = describeMarkCommand(command);
    const auto length = send(SCI_GETLENGTH);
    const auto sender = [&](unsigned m,uintptr_t w,intptr_t l) { return send(m,w,l); };
    configureMarkIndicators(sender,settings_);
    if (action.action == MarkAction::Clear || action.action == MarkAction::ClearGroups) {
        const int first = action.action == MarkAction::Clear ? action.group : 0;
        const int last = action.action == MarkAction::Clear ? action.group : 4;
        for (int n = first;n <= last;++n) {
            send(SCI_SETINDICATORCURRENT,markIndicator(n)); send(SCI_INDICATORCLEARRANGE,0,length);
        }
        return true;
    }
    if (action.action == MarkAction::All || action.action == MarkAction::One) {
        auto start = send(SCI_GETSELECTIONSTART),end = send(SCI_GETSELECTIONEND);
        if (start == end) {
            const auto caret = send(SCI_GETCURRENTPOS);
            start = send(SCI_WORDSTARTPOSITION,caret,true); end = send(SCI_WORDENDPOSITION,caret,true);
            if (action.action == MarkAction::All && start != end) send(SCI_SETSEL,start,end);
        }
        if (start == end) return true;
        std::vector<TextMatch> matches;
        if (action.action == MarkAction::One) matches.push_back({size_t(start),size_t(end),{}});
        else {
            if (end-start > intptr_t(ResourceLimits::mib(settings_.resources.selectionTextMiB))) {
                folderMacroError_ = "用于标记的文本超过选区资源预算。"; host_.findFeedback(folderMacroError_); return true;
            }
            const int id = active()->id;
            const auto text = documentText(id);
            FindRequest query; query.cancelled = false;
            query.find = text.substr(start,end-start);
            query.matchCase = settings_.markCaseSensitive; query.wholeWord = settings_.markWholeWord;
            const auto limits = settings_.resources;
            TextSearchBudget budget; budget.memoryBytes = ResourceLimits::mib(limits.searchMemoryMiB);
            budget.timeMs = limits.searchTimeMs;
            std::string error;
            if (!host_.sessionIO("准备彩色标记",[&](DiskDocument::Progress &progress,std::string &failure) {
                return scanSearchText(query,text,matches,failure,limits.searchResults,
                    [&] { return progress.cancel.load(); },budget);
            },error) || !findDoc(id) || documentText(id) != text) {
                folderMacroError_ = error.empty() ? "标记期间文档已变化或操作已取消，原标记保留。" : error;
                host_.findFeedback(folderMacroError_); return true;
            }
        }
        send(SCI_SETINDICATORCURRENT,markIndicator(action.group));
        for (const auto &match : matches) send(SCI_INDICATORFILLRANGE,match.start,match.end-match.start);
        return true;
    }
    auto ranges = indicatorRanges(sender,action.group);
    if (action.action == MarkAction::CopyGroups) {
        for (int n = 1;n < 5;++n) {
            auto other = indicatorRanges(sender,n); ranges.insert(ranges.end(),other.begin(),other.end());
        }
        std::sort(ranges.begin(),ranges.end());
    }
    if (ranges.empty()) return true;
    if (action.action == MarkAction::Next || action.action == MarkAction::Previous) {
        const auto caret = send(SCI_GETCURRENTPOS);
        auto at = std::find_if(ranges.begin(),ranges.end(),[&](const auto &r) { return r.first > caret; });
        if (action.action == MarkAction::Previous) {
            at = ranges.begin()+previousMarkIndex(ranges,caret);
        } else if (at == ranges.end()) at = ranges.begin();
        send(SCI_ENSUREVISIBLE,send(SCI_LINEFROMPOSITION,at->second));
        send(SCI_SETSEL,action.action == MarkAction::Previous ? at->second : at->first,
            action.action == MarkAction::Previous ? at->first : at->second);
        send(SCI_SCROLLCARET); return true;
    }
    const auto text = documentText(active()->id);
    std::vector<std::string> texts;
    uint64_t bytes = 0;
    for (const auto &r : ranges) {
        bytes += r.second-r.first+8;
        if (bytes > ResourceLimits::mib(settings_.resources.selectionTextMiB)) {
            folderMacroError_ = "复制标记文本超过选区资源预算，剪贴板保留。";
            host_.findFeedback(folderMacroError_); return true;
        }
        texts.push_back(text.substr(size_t(r.first),size_t(r.second-r.first)));
    }
    std::string error;
    const auto copied = joinMarkedText(texts,ResourceLimits::mib(settings_.resources.selectionTextMiB),error);
    if (!error.empty()) { folderMacroError_ = error; host_.findFeedback(error); return true; }
    send(SCI_COPYTEXT,copied.size(),reinterpret_cast<intptr_t>(copied.data()));
    return true;
}
struct App::IncrementalJob {
    int doc = 0;
    size_t revision = 0;
    intptr_t origin = 0;
    bool highlight = false,count = true;
    FindRequest query;
    std::string text,error;
    std::vector<TextMatch> matches;
    DiskDocument::Progress progress;
    std::atomic<bool> done{false};
    std::thread worker;
    ~IncrementalJob() { progress.cancel = true; if (worker.joinable()) worker.join(); }
};
void App::clearIncrementalMarks() {
    if (incrementalJob_) {
        incrementalJob_->progress.cancel = true;
        retiredIncrementalJobs_.push_back(std::move(incrementalJob_));
    }
    if (!active()) return;
    send(SCI_SETINDICATORCURRENT,20); send(SCI_INDICATORCLEARRANGE,0,send(SCI_GETLENGTH));
}
void App::cancelIncrementalFind() {
    if (incrementalJob_) incrementalJob_->progress.cancel = true;
}
void App::incrementalFind(const FindRequest &query,intptr_t origin,bool highlight,bool count) {
    if (!active()) return;
    if (query.find.empty()) { clearIncrementalMarks(); host_.findFeedback(""); return; }
    const auto limits = settings_.resources;
    if (send(SCI_GETLENGTH) > intptr_t(ResourceLimits::mib(limits.searchMemoryMiB))) {
        host_.findFeedback("增量搜索快照超过搜索内存资源预算。"); return;
    }
    if (incrementalJob_) {
        incrementalJob_->progress.cancel = true;
        retiredIncrementalJobs_.push_back(std::move(incrementalJob_));
    }
    auto job = std::make_shared<IncrementalJob>();
    job->doc = active()->id; job->revision = active()->revision;
    job->text = documentText(job->doc); job->query = query; job->origin = origin; job->highlight = highlight; job->count = count;
    TextSearchBudget budget; budget.memoryBytes = ResourceLimits::mib(limits.searchMemoryMiB);
    budget.timeMs = limits.searchTimeMs;
    incrementalJob_ = job;
    job->worker = std::thread([state = job.get(),budget,limits] {
        try {
            scanSearchText(state->query,state->text,state->matches,state->error,limits.searchResults,
                [&] { return state->progress.cancel.load(); },budget);
        } catch (const std::exception &e) { state->error = e.what(); }
        catch (...) { state->error = "增量搜索失败。"; }
        state->done = true;
    });
}
void App::pollIncrementalFind() {
    retiredIncrementalJobs_.erase(std::remove_if(retiredIncrementalJobs_.begin(),retiredIncrementalJobs_.end(),
        [](const auto &job) { return job->done.load(); }),retiredIncrementalJobs_.end());
    if (!incrementalJob_ || !incrementalJob_->done.load()) return;
    auto job = std::move(incrementalJob_);
    if (!active() || active()->id != job->doc || active()->revision != job->revision || job->progress.cancel) return;
    if (!job->error.empty()) {
        host_.findFeedback(job->error); return;
    }
    const auto &matches = job->matches;
    clearIncrementalMarks();
    if (matches.empty()) { host_.findFeedback("找不到"); return; }
    if (job->highlight) {
        send(SCI_INDICSETSTYLE,20,INDIC_ROUNDBOX); send(SCI_INDICSETFORE,20,themeIndicatorColour(settings_,20,0x8080FF));
        send(SCI_INDICSETALPHA,20,100); send(SCI_INDICSETUNDER,20,true);
        for (const auto &match : matches) send(SCI_INDICATORFILLRANGE,match.start,match.end-match.start);
    }
    const size_t from = size_t(std::max<intptr_t>(0,job->origin));
    auto at = std::find_if(matches.begin(),matches.end(),[&](const auto &r) { return r.start >= from; });
    bool wrapped = false;
    if (job->query.backwards) {
        at = std::upper_bound(matches.begin(),matches.end(),from,[](size_t p,const auto &r) { return p < r.start; });
        wrapped = at == matches.begin();
        at = wrapped ? std::prev(matches.end()) : std::prev(at);
    } else if (at == matches.end()) { at = matches.begin(); wrapped = true; }
    send(SCI_SETSEL,at->start,at->end); send(SCI_SCROLLCARET);
    host_.findFeedback(job->count ? std::to_string(matches.size())+" 处匹配"+(wrapped ? "（已回绕）" : "") :
        wrapped ? "已回绕" : "");
}
void App::saveCopy() {
    if (savingForbidden_) {
        host_.alertMessage(nativeMessage(settings_,"FullReadOnlySavingForbidden","保存失败","此实例启动时禁止保存。"));
        return;
    }
    auto *doc = active();
    if (!doc)
        return;
    auto path = host_.promptSavePath("copy.txt",CmdSaveCopy);
    if (path.empty())
        return;
    std::error_code ec;
    if (!doc->path.empty() && fs::equivalent(fs::u8path(path), fs::u8path(doc->path), ec) && !ec) {
        host_.alert("拷贝另存为请选择不同的文件路径。");
        return;
    }
    std::string bytes, error;
    if (!TextEncoding::encodeEditorText(documentText(doc->id), doc->encoding, bytes, error)) {
        host_.alert(error);
        return;
    }
    if (!writeDocumentFile(path,bytes,*doc,error)) host_.alert(error);
}
void App::reloadActive(bool discardConfirmed) {
    reloadEncoded({},discardConfirmed);
}
bool App::reloadEncoded(const std::string &forcedEncoding,bool discardConfirmed,const std::string &outputEncoding) {
    auto *doc = active();
    if (!doc || doc->path.empty() || doc->transient)
        return false;
    if (!forcedEncoding.empty() && !discardConfirmed) {
        const int id = doc->id;
        if (!approveCharsetChange(id)) return false;
        doc = findDoc(id);
        if (!doc) return false;
        discardConfirmed = true;
    }
    return reloadDocument(*doc,forcedEncoding,discardConfirmed,outputEncoding);
}
bool App::approveCharsetChange(int id) {
    auto *doc = findDoc(id);
    if (!doc) return false;
    const bool dirty = doc->modified || sendTo(id,SCI_GETMODIFY);
    if (dirty) {
        if (!host_.askEncodingSave(nativeMessage(settings_,"SaveCurrentModifWarning","保存当前修改",
            "请先保存当前修改。保存后的修改将无法撤销。\n\n继续？"),displayName(*doc))) return false;
        doc = findDoc(id);
        return doc && save(*doc,false);
    }
    return !sendTo(id,SCI_CANUNDO) || host_.askEncodingLoss(nativeMessage(settings_,
        "LoseUndoAbilityWarning","丢失撤销能力","此前保存的修改将无法撤销。\n\n继续？"));
}
bool App::reloadDocument(Doc &document,const std::string &forcedEncoding,bool discardConfirmed,
    const std::string &outputEncoding,bool goEnd) {
    auto *doc = &document;
    const auto send = [this,doc](unsigned m,uintptr_t w = 0,intptr_t l = 0) {
        return sendTo(doc->id,m,w,l);
    };
    if (!discardConfirmed && (doc->modified || send(SCI_GETMODIFY))) {
        const auto choice = host_.askReloadDocument(nativeMessage(settings_,"DocReloadWarning","重新载入",
            "放弃当前修改，重新载入磁盘文件？"),displayName(*doc));
        if (choice == SaveChoice::Cancel || (choice == SaveChoice::Save && !save(*doc,false))) return false;
    }
    std::string bytes, text, encoding, error;
    std::error_code ec;
    const auto size = fs::file_size(fs::u8path(doc->path),ec);
    if (!ec && size > fullTextLimit) {
        host_.alert("文件已超过 128 MiB，当前内容保留。请使用分页编辑。");
        return false;
    }
    if (!readFileBounded(doc->path,fullTextLimit,bytes,error)) {
        host_.alert(error+" 当前内容保留。");
        return false;
    }
    // Resetting an original explicit charset disables statistics, while keeping BOM authority.
    const bool bom = bytes.compare(0,3,"\xef\xbb\xbf") == 0 || bytes.compare(0,2,"\xff\xfe") == 0 ||
        bytes.compare(0,2,"\xfe\xff") == 0 || bytes.compare(0,4,std::string("\0\0\xfe\xff",4)) == 0;
    const auto inputEncoding = bom ? std::string() :
        forcedEncoding.empty() && doc->originalCharset ? doc->encoding : forcedEncoding;
    const bool decoded = (!outputEncoding.empty() && bom) ? TextEncoding::decode(bytes,text,encoding,error) :
        inputEncoding.empty() ? decodeWithPreferences(bytes,settings_,text,encoding,error) :
        TextEncoding::decodeAs(bytes,inputEncoding,text,error);
    if (!decoded) {
        host_.alert(error.empty() ? "文件读取失败。" : error);
        return false;
    }
    if (!inputEncoding.empty() && (outputEncoding.empty() || !bom)) encoding = inputEncoding;
    if (!outputEncoding.empty()) {
        std::string output;
        if (!TextEncoding::encode(text,outputEncoding,output,error)) { host_.alert(error); return false; }
        encoding = outputEncoding;
    }
    const auto views = host_.sessionViews(doc->id);
    const auto previousLength = send(SCI_GETLENGTH);
    const auto previousUndo = send(SCI_GETUNDOCURRENT);
    const auto wasModified = doc->modified;
    send(SCI_SETSTATUS,SC_STATUS_OK);
    send(SCI_ALLOCATE,text.size());
    if (send(SCI_GETSTATUS) != SC_STATUS_OK) {
        send(SCI_SETSTATUS,SC_STATUS_OK);
        host_.alert("没有足够的内存重新载入文件，当前内容保留。");
        return false;
    }
    // Preserve the previous bytes until Scintilla confirms the entire replacement.
    send(SCI_SETREADONLY,0);
    send(SCI_BEGINUNDOACTION);
    send(SCI_CLEARALL);
    send(SCI_ADDTEXT,text.size(),reinterpret_cast<intptr_t>(text.data()));
    send(SCI_ENDUNDOACTION);
    if (send(SCI_GETSTATUS) != SC_STATUS_OK || send(SCI_GETLENGTH) != intptr_t(text.size())) {
        send(SCI_SETSTATUS,SC_STATUS_OK);
        if (send(SCI_GETUNDOCURRENT) > previousUndo) send(SCI_UNDO);
        const bool restored = send(SCI_GETSTATUS) == SC_STATUS_OK &&
            send(SCI_GETLENGTH) == previousLength && send(SCI_GETUNDOCURRENT) == previousUndo;
        doc->modified = wasModified || !restored;
        if (!restored) {
            doc->diskChanged = true;
            doc->savedDiskHashKnown = false;
            doc->userReadOnly = true;
        }
        host_.restoreReloadViews(doc->id,views);
        applyReadOnly(*doc);
        touchTitles();
        host_.alert(restored ? "无法载入完整文件，原编辑内容已保留。" :
            "无法完整恢复编辑内容，已设为只读。请检查原文件和历史版本。");
        return false;
    }
    doc->encoding = encoding;
    doc->originalCharset = outputEncoding.empty() && TextEncoding::codecName(encoding).compare(0,4,"UTF-") != 0 &&
        (!inputEncoding.empty() || settings_.detectEncoding);
    doc->savedEncoding = encoding;
    doc->savedDiskHash = diskHash(bytes); doc->savedDiskHashKnown = true;
    send(SCI_EMPTYUNDOBUFFER);
    send(SCI_SETSAVEPOINT);
    doc->modified = false; doc->deferredReload = false; doc->absentPlaceholder = false;
    observeDisk(*doc);
    send(SCI_SETEOLMODE, text.find("\r\n") != std::string::npos ? SC_EOL_CRLF
                         : text.find('\n') != std::string::npos ? SC_EOL_LF
                         : text.find('\r') != std::string::npos ? SC_EOL_CR
                                                                : host_.defaultEol());
    applyLexer(*doc);
    applyView(doc->id);
    host_.restoreReloadViews(doc->id,views);
    if (goEnd) host_.externalReloadToEnd(doc->id);
    applyReadOnly(*doc);
    if (doc->monitoring) {
        doc->follower = std::make_shared<FileFollower>();
        if (!doc->follower->start(doc->path,encoding,error)) {
            doc->monitoring = false; doc->follower.reset();
            applyReadOnly(*doc); host_.alert(error);
        }
    }
    touchTitles();
    checkpoint();
    return true;
}
void App::closeGroup(Command command) {
    if (!active())
        return;
    const int keep = active()->id, index = active_;
    std::vector<int> remove;
    for (int i = 0; i < static_cast<int>(docs_.size()); ++i)
        if ((!docs_[i].pinned || command != CmdCloseButPinned) && (command == CmdCloseAll || command == CmdCloseButPinned ||
            (command == CmdCloseUnchanged && ((!docs_[i].modified && !sendTo(docs_[i].id,SCI_GETMODIFY)) ||
                (docs_[i].path.empty() && !sendTo(docs_[i].id,SCI_GETLENGTH)))) ||
            (i != index && (command == CmdCloseOthers || (command == CmdCloseLeft && i < index) ||
                           (command == CmdCloseRight && i > index)))))
            remove.push_back(docs_[i].id);
    // Complete confirmations first: cancellation leaves the tab set intact.
    for (int id : remove) {
        onTabChanged(id);
        if (auto *doc = findDoc(id); doc && !confirmClose(*doc)) {
            touchTitles();
            return;
        }
    }
    onTabChanged(keep);
    for (int id : remove) {
        if (auto *doc = findDoc(id); doc && !doc->path.empty() && !doc->transient) {
            closedFiles_.push_back(doc->path);
            if (closedFiles_.size() > 20)
                closedFiles_.erase(closedFiles_.begin());
        }
        docs_.erase(std::remove_if(docs_.begin(), docs_.end(), [&](const Doc &doc) { return doc.id == id; }),
                    docs_.end());
        // Keep active_ valid during backend tab-change callbacks.
        active_ = docs_.empty() ? -1 : 0;
        for (size_t i = 0; i < docs_.size(); ++i)
            if (docs_[i].id == keep)
                active_ = static_cast<int>(i);
        host_.destroyEditor(id);
    }
    searchHits_.clear();
    searchHitIndex_ = -1;
    host_.invalidateSearchResults();
    if (docs_.empty()) {
        if (!host_.hasSpecialEditors()) {
            onCommand(CmdNew);
            if (settings_.quitOnEmpty) host_.quit();
        }
    }
    else onTabChanged(active()->id);
    touchTitles();
    checkpoint();
}
void App::documentStatistics() {
    if (!active())
        return;
    const auto text = documentText(active()->id);
    TextStatistics stats; DiskDocument::Progress progress; std::string error;
    if (!textStatistics([&](uint64_t pos,size_t n,std::string &bytes,std::string &) {
        bytes = text.substr(static_cast<size_t>(pos),n); return true;
    },text.size(),progress,stats,error)) { host_.alert(error); return; }
    const auto selections = send(SCI_GETSELECTIONS);
    std::vector<SummarySelection> summarySelections;
    for (intptr_t n = 0;n < selections;++n) {
        const auto begin = send(SCI_GETSELECTIONNSTART,n),end = send(SCI_GETSELECTIONNEND,n);
        stats.selectedUtf8Bytes += end-begin;
        stats.selectedCharacters += send(SCI_COUNTCHARACTERS,begin,end);
        stats.selectedLineBreaks += send(SCI_LINEFROMPOSITION,end)-send(SCI_LINEFROMPOSITION,begin);
        summarySelections.push_back({static_cast<uint64_t>(begin),static_cast<uint64_t>(end),
            static_cast<uint64_t>(send(SCI_LINEFROMPOSITION,begin))+1,static_cast<uint64_t>(send(SCI_LINEFROMPOSITION,end))+1});
    }
    stats.selectedRanges = selections == 1 ? (stats.selectedUtf8Bytes ? 1 : 0) :
        send(SCI_SELECTIONISRECTANGLE) ? 1 : selections;
    if (originalSummaryUsesUtf8(active()->encoding,active()->originalCharset)) {
        if (!summaryUtf8SelectedCharacters([&](uint64_t position,size_t count,std::string &bytes,std::string &) {
            bytes = text.substr(position,count); return true;
        },text.size(),summarySelections,progress,stats.summarySelectedCharacters,error)) { host_.alert(error); return; }
        stats.summarySelectedKnown = true;
    }
    host_.alertMessage(documentSummary(settings_,active()->path,stats,active()->encoding,
        send(SCI_GETEOLMODE) == SC_EOL_CRLF,active()->originalCharset));
}
