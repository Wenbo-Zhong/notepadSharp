#include "App.h"
#include "WorkflowFiles.h"
#include "LineTransforms.h"
#include "Scintilla.h"
#include "SearchOptions.h"
#include "TextEncoding.h"
#include "NppPreferences.h"
#include "TextAlgorithms.h"
#include "CaseConversion.h"
#include "SearchSnippet.h"
#include <algorithm>
#include <filesystem>
#include <sstream>
#include <unordered_set>

namespace {
struct SelectionEdit { intptr_t begin,end; std::string text; };
template<class Send>
void applySelectionEdits(const Send &send,std::vector<SelectionEdit> edits,bool excludeEndInsertion = false) {
    if (edits.empty()) return;
    struct Selection { intptr_t anchor,caret,av,cv; };
    std::vector<Selection> selections;
    const auto main = send(SCI_GETMAINSELECTION,0,0),count = send(SCI_GETSELECTIONS,0,0);
    for (intptr_t n = 0;n < count;++n) selections.push_back({
        send(SCI_GETSELECTIONNANCHOR,n,0),send(SCI_GETSELECTIONNCARET,n,0),
        send(SCI_GETSELECTIONNANCHORVIRTUALSPACE,n,0),send(SCI_GETSELECTIONNCARETVIRTUALSPACE,n,0)});
    std::sort(edits.begin(),edits.end(),[](const auto &a,const auto &b) { return a.begin < b.begin; });
    auto mapped = [&](intptr_t p,bool left) {
        intptr_t delta = 0;
        for (const auto &e : edits) {
            if (p < e.begin || (left && p == e.begin && e.begin == e.end)) break;
            if (p < e.end) return e.begin+delta+std::min<intptr_t>(p-e.begin,e.text.size());
            delta += static_cast<intptr_t>(e.text.size())-(e.end-e.begin);
        }
        return p+delta;
    };
    send(SCI_BEGINUNDOACTION,0,0);
    for (auto e = edits.rbegin();e != edits.rend();++e) {
        send(SCI_SETTARGETRANGE,e->begin,e->end);
        send(SCI_REPLACETARGET,e->text.size(),reinterpret_cast<intptr_t>(e->text.data()));
    }
    for (size_t n = 0;n < selections.size();++n) {
        const auto &s = selections[n];
        send(SCI_SETSELECTIONNANCHOR,n,mapped(s.anchor,excludeEndInsertion && s.anchor > s.caret));
        send(SCI_SETSELECTIONNCARET,n,mapped(s.caret,excludeEndInsertion && s.caret > s.anchor));
        send(SCI_SETSELECTIONNANCHORVIRTUALSPACE,n,s.av); send(SCI_SETSELECTIONNCARETVIRTUALSPACE,n,s.cv);
    }
    send(SCI_SETMAINSELECTION,main,0); send(SCI_ENDUNDOACTION,0,0);
}
}

void App::transformSelectionCase(Command command) {
    if (!active() || active()->transient || send(SCI_GETREADONLY)) return;
    std::vector<SelectionEdit> edits; uint64_t bytes = 0;
    for (intptr_t n = 0;n < send(SCI_GETSELECTIONS);++n) {
        const auto a = send(SCI_GETSELECTIONNANCHOR,n),c = send(SCI_GETSELECTIONNCARET,n);
        const auto first = std::min(a,c),end = std::max(a,c);
        if (end == first) continue;
        bytes += end-first;
        if (bytes > ResourceLimits::mib(settings_.resources.selectionTextMiB)) {
            host_.alert("大小写转换超过选区文本资源预算，文档保留。"); return;
        }
        std::string source(static_cast<size_t>(end-first)+1,0);
        Sci_TextRangeFull range{{first,end},source.data()};
        send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); source.pop_back();
        const auto replacement = convertSelectionCase(source,command);
        if (replacement != source) edits.push_back({first,end,replacement});
    }
    applySelectionEdits([&](unsigned m,uintptr_t w,intptr_t l) { return send(m,w,l); },std::move(edits));
}

void App::commentSelection(Command command) {
    if (!active() || active()->transient || send(SCI_GETREADONLY)) return;
    const auto configuration = syntaxForDocument(active()->id);
    const auto syntax = commentSyntax(configuration.lexer,configuration.custom.get(),
        syntaxThemeLanguage(configuration.properties,configuration.lexer),&settings_);
    if (syntax.line.empty() && syntax.open.empty()) { host_.alert("当前语言未定义注释符号。"); return; }
    if (streamCommentCommand(command) && syntax.open.empty())
        command = command == CmdStreamComment ? CmdCommentLine : CmdUncommentLine;
    std::vector<SelectionEdit> edits;
    auto begin = send(SCI_GETSELECTIONSTART),end = send(SCI_GETSELECTIONEND);
    if (lineCommentCommand(command)) {
        const auto first = send(SCI_LINEFROMPOSITION,begin);
        auto last = send(SCI_LINEFROMPOSITION,end);
        if (last > first && send(SCI_POSITIONFROMLINE,last) == end) --last;
        uint64_t bytes = 0;
        for (auto line = first;line <= last;++line) {
            const auto a = send(SCI_POSITIONFROMLINE,line),b = send(SCI_GETLINEENDPOSITION,line);
            bytes += b-a;
            if (bytes > ResourceLimits::mib(settings_.resources.selectionTextMiB)) {
                host_.alert("注释操作超过选区文本资源预算，文档保留。"); return;
            }
            std::string source(static_cast<size_t>(b-a)+1,0);
            Sci_TextRangeFull range{{a,b},source.data()};
            send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); source.pop_back();
            auto result = commentTextLine(source,command,syntax);
            if (result == source) continue;
            size_t prefix = 0,suffix = 0;
            while (prefix < source.size() && prefix < result.size() && source[prefix] == result[prefix]) ++prefix;
            while (suffix < source.size()-prefix && suffix < result.size()-prefix &&
                source[source.size()-1-suffix] == result[result.size()-1-suffix]) ++suffix;
            edits.push_back({a+static_cast<intptr_t>(prefix),b-static_cast<intptr_t>(suffix),
                result.substr(prefix,result.size()-prefix-suffix)});
        }
    } else if (command == CmdStreamComment) {
        if (begin == end) {
            const auto line = send(SCI_LINEFROMPOSITION,begin);
            begin = send(SCI_GETLINEINDENTPOSITION,line); end = send(SCI_GETLINEENDPOSITION,line);
            send(SCI_SETSEL,begin,end);
        }
        edits.push_back({begin,begin,syntax.open+" "}); edits.push_back({end,end," "+syntax.close});
    } else {
        const auto length = send(SCI_GETLENGTH),flags = send(SCI_GETSEARCHFLAGS);
        auto find = [&](const std::string &token,intptr_t from) {
            send(SCI_SETSEARCHFLAGS,SCFIND_MATCHCASE); send(SCI_SETTARGETRANGE,from,length);
            return send(SCI_SEARCHINTARGET,token.size(),reinterpret_cast<intptr_t>(token.data()));
        };
        for (intptr_t pos = 0;pos <= end;) {
            const auto a = find(syntax.open,pos);
            if (a < 0 || a > end) break;
            const auto b = find(syntax.close,a+syntax.open.size());
            if (b < 0) break;
            pos = b+syntax.close.size();
            if (pos < begin || (begin != end && a == end)) continue;
            auto openEnd = a+static_cast<intptr_t>(syntax.open.size()),closeBegin = b;
            if (send(SCI_GETCHARAT,openEnd) == ' ') ++openEnd;
            if (closeBegin > openEnd && send(SCI_GETCHARAT,closeBegin-1) == ' ') --closeBegin;
            edits.push_back({a,openEnd,{}}); edits.push_back({closeBegin,pos,{}});
            if (edits.size() > static_cast<size_t>(settings_.resources.selectionCount)*2) {
                send(SCI_SETSEARCHFLAGS,flags); host_.alert("块注释数量超过选区资源预算，文档保留。"); return;
            }
        }
        send(SCI_SETSEARCHFLAGS,flags);
    }
    applySelectionEdits([&](unsigned m,uintptr_t w,intptr_t l) { return send(m,w,l); },std::move(edits),true);
}

bool App::validateOpenedEncoding(const std::string &encoding,std::string &error) {
    std::string bytes;
    for (const auto &doc : docs_) if (!doc.transient && !sendTo(doc.id,SCI_GETREADONLY)) {
        if (!TextEncoding::encodeEditorText(documentText(doc.id),encoding,bytes,error)) {
            error = displayName(doc)+"\n"+error; return false;
        }
    }
    return true;
}
bool App::convertOpenedEncoding(const std::string &encoding,std::string &error) {
    if (!validateOpenedEncoding(encoding,error)) return false;
    std::vector<int> ids;
    for (const auto &doc : docs_) if (!doc.transient && !sendTo(doc.id,SCI_GETREADONLY)) ids.push_back(doc.id);
    for (int id : ids) if (!changeEncoding(id,encoding)) { error = "文档编码转换失败。"; return false; }
    return true;
}

bool App::extraCommand(Command command) {
    if (command >= CmdSplitLines && command <= CmdDateTimeCustom) {
        if (!active() || active()->transient || send(SCI_GETREADONLY)) return true;
        send(SCI_BEGINUNDOACTION);
        if (command == CmdSplitLines || command == CmdJoinLines) {
            if (command == CmdSplitLines && send(SCI_GETSELECTIONS) != 1) { send(SCI_ENDUNDOACTION); return true; }
            const auto begin = send(SCI_GETSELECTIONSTART),end = send(SCI_GETSELECTIONEND);
            const auto first = send(SCI_LINEFROMPOSITION,begin);
            auto last = send(SCI_LINEFROMPOSITION,end);
            if (last > first && send(SCI_POSITIONFROMLINE,last) == end) --last;
            if (command == CmdSplitLines || first != last) {
                send(SCI_SETSELECTION,send(SCI_GETLINEENDPOSITION,last),send(SCI_POSITIONFROMLINE,first));
                send(SCI_TARGETFROMSELECTION);
                if (command == CmdJoinLines) send(SCI_LINESJOIN);
                else {
                    const auto width = send(SCI_GETEDGEMODE) == EDGE_NONE ? 0 :
                        send(SCI_TEXTWIDTH,STYLE_DEFAULT,reinterpret_cast<intptr_t>("P"))*(send(SCI_GETEDGECOLUMN)+1);
                    send(SCI_LINESSPLIT,width);
                }
            }
        } else if (command == CmdBlankAbove || command == CmdBlankBelow) {
            const auto line = send(SCI_LINEFROMPOSITION,send(SCI_GETCURRENTPOS));
            const auto mode = send(SCI_GETEOLMODE);
            const std::string eol = mode == SC_EOL_CRLF ? "\r\n" : mode == SC_EOL_CR ? "\r" : "\n";
            const auto pos = command == CmdBlankAbove ? (line == 0 ? 0 : send(SCI_POSITIONFROMLINE,line)-eol.size()) :
                (line == send(SCI_GETLINECOUNT)-1 ? send(SCI_GETLENGTH) : send(SCI_POSITIONFROMLINE,line+1));
            send(SCI_INSERTTEXT,pos,reinterpret_cast<intptr_t>(eol.c_str()));
            send(SCI_SETEMPTYSELECTION,send(SCI_POSITIONFROMLINE,line+(command == CmdBlankBelow)));
        } else {
            try {
                const auto text = editorDateTime(command == CmdDateTimeLong,command == CmdDateTimeCustom,
                    settings_.dateTimeReverseOrder,settings_.dateTimeFormat);
                send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>(text.c_str()));
            } catch (const std::exception &e) { host_.alert(e.what()); }
        }
        send(SCI_ENDUNDOACTION); return true;
    }
    if (command >= CmdProperCaseForce && command <= CmdRandomCase) {
        transformSelectionCase(command); return true;
    }
    if (command == CmdToggleComment || (command >= CmdCommentLine && command <= CmdStreamUncomment)) {
        commentSelection(command); return true;
    }
    if (referenceCommand(command))
        return true;
    if (command >= CmdOriginalEncodingBase && command <= CmdOriginalEncodingBase+68) {
        const auto action = nppEncodingCommand(command,settings_);
        if (action.encoding.empty()) { host_.alert("原版编码命令无效。"); return true; }
        if (action.reload) {
            reloadEncoded(action.encoding);
        } else if (active()) {
            if (action.mode) changeEncodingMode(active()->id,action.encoding);
            else changeEncoding(active()->id,action.encoding);
        }
        return true;
    }
    if(command==CmdReopenEncoding) {
        if(active()) {
            const auto encoding=host_.promptEncoding(active()->encoding,true);
            if(!encoding.empty()) reloadEncoded(encoding);
        }
        return true;
    }
    if(command==CmdEncodingChoose||command==CmdEncodingAll) {
        if(!active()) return true;
        const auto encoding=host_.promptEncoding(active()->encoding,false);
        if(encoding.empty()) return true;
        std::vector<int> targets;
        if(command==CmdEncodingChoose) targets.push_back(active()->id);
        else for(const auto &doc:docs_) if(!doc.transient&&!sendTo(doc.id,SCI_GETREADONLY)) targets.push_back(doc.id);
        // Validate all buffers before changing any encoding.
        std::string bytes,error;
        for(int id:targets) if(!TextEncoding::encodeEditorText(documentText(id),encoding,bytes,error)) {
            host_.alert(displayName(*findDoc(id))+"\n"+error); return true;
        }
        for(int id:targets) changeEncoding(id,encoding);
        return true;
    }
    const char *encoding = nullptr;
    switch (command) {
    case CmdMacroName: {
        host_.promptMacroSave([this](const std::string &name,const std::string &key,std::string &error) {
            return saveNamedMacroShortcut(name,key,error);
        });
        return true;
    }
    case CmdMacroLibrary:
    case CmdMacroDelete: {
        const auto names = macroNames();
        if (names.empty()) { host_.alert("没有已保存的宏。"); return true; }
        const int selected = host_.chooseItem(command == CmdMacroLibrary ? "运行已保存的宏" : "选择要删除的宏",names);
        if (selected >= 0 && selected < static_cast<int>(names.size())) {
            if (command == CmdMacroLibrary) runNamedMacro(names[selected]);
            else if (!deleteNamedMacro(names[selected])) host_.alert("删除宏失败，宏库保留。");
        }
        return true;
    }
    case CmdCallTip: showCallTip(false); return true;
    case CmdImportApi: importApi(); return true;
    case CmdColumnEditor: insertColumn(host_.promptColumn()); return true;
    case CmdBookmarkCopy: case CmdBookmarkCut: case CmdBookmarkDelete:
    case CmdBookmarkKeep: case CmdBookmarkInvert: case CmdBookmarkPaste:
        bookmarkCommand(command); return true;
    case CmdEncodingUtf8:
        encoding = "UTF-8";
        break;
    case CmdEncodingUtf8Bom:
        encoding = "UTF-8 BOM";
        break;
    case CmdEncodingUtf16LE:
        encoding = "UTF-16 LE";
        break;
    case CmdEncodingUtf16BE:
        encoding = "UTF-16 BE";
        break;
    case CmdEncodingLatin1:
        encoding = "Latin-1";
        break;
    case CmdSaveSession: {
        auto path = host_.promptSaveSessionPath("session"+workflowExtension(settings_.sessionExtension,".nss"));
        if (!path.empty() && !writeState(path, true, true))
            host_.alert("无法保存会话：任务已取消、内容超过资源设置的上限，或存档目标不可写。");
        return true;
    }
    case CmdLoadSession: {
        auto path = host_.promptOpenSessionPath();
        if (!path.empty() && !readState(path, true))
            host_.alertMessage(nativeMessage(settings_,"SessionFileInvalidError","无法载入会话",
                "无法读取会话文件，当前文档保持不变。"));
        return true;
    }
    case CmdFindInFolder:
        findInFolder();
        return true;
    case CmdReplaceInFolder:
        findInFolder(true);
        return true;
    case CmdCancelSearch:
        cancelBackground();
        return true;
    case CmdMacroStart: {
        if (recordingDoc_) {
            stopMacro();
            return true;
        }
        uint64_t position = 0,length = 0;
        if ((active() && !active()->transient) || host_.specialMacroTarget(position,length)) {
            macro_.clear();
            macroBytes_ = 0;
            recordingLimits_ = settings_.resources;
            recordingDoc_ = active() ? active()->id : -1;
            if (active()) send(SCI_STARTRECORD);
            host_.macroRecordingChanged(true);
            updateStatus();
        }
        return true;
    }
    case CmdMacroStop:
        stopMacro();
        return true;
case CmdMacroRepeat: {
        if (host_.showMacroRunner(macroNames(),hasRecordedMacro() && !macroRecording(),
            [this](const MacroRunRequest &request) {
                runMacro(request); return macroPlaybackError_;
            })) return true;
        const int count = host_.promptNumber("重复运行宏", 1, settings_.resources.macroSteps);
        if (count > 0)
            playMacro(count);
        return true;
    }
    case CmdMacroToEnd:
        playMacro(settings_.resources.macroSteps, true);
        return true;
    case CmdMacroPlay:
        playMacro();
        return true;
    case CmdMacroSave:
        saveMacro();
        return true;
    case CmdMacroLoad:
        loadMacro();
        return true;
    case CmdCompleteWord:
        completeWord(false);
        return true;
    case CmdCompleteApi: beginCompletion(false,false,1); return true;
    case CmdCompleteDocumentWord: beginCompletion(false,false,2); return true;
    case CmdCallTipPrevious: cycleCallTip(-1); return true;
    case CmdCallTipNext: cycleCallTip(1); return true;
    case CmdAutoComplete:
        autoComplete_ = !autoComplete_;
        if (!autoComplete_)
            send(SCI_AUTOCCANCEL);
        return true;
    case CmdFindAllOpen:
        findAllOpen(false);
        return true;
    case CmdMarkAll:
        findAllOpen(true);
        return true;
    case CmdClearMarks:
        send(SCI_SETINDICATORCURRENT, 8);
        send(SCI_INDICATORCLEARRANGE, 0, send(SCI_GETLENGTH));
        return true;
    case CmdNextResult:
    case CmdPrevResult:
        navigateResult(command == CmdNextResult);
        return true;
    case CmdEolsToSpaces:
    case CmdTrimAndJoin:
    case CmdSpacesToTabs:
    case CmdIndentToTabs:
    case CmdRemoveEmptyLines:
    case CmdRemoveBlankLines:
    case CmdUniqueAdjacent:
    case CmdReverseLines:
    case CmdSortLengthAsc:
    case CmdSortLengthDesc:
    case CmdSortIgnoreCaseAsc:
    case CmdSortIgnoreCaseDesc:
    case CmdSortIntegerAsc: case CmdSortIntegerDesc: case CmdSortDecimalAsc: case CmdSortDecimalDesc:
    case CmdSortNaturalAsc: case CmdSortNaturalDesc:
    case CmdSortDecimalCommaAsc: case CmdSortDecimalCommaDesc: case CmdSortRandom:
    case CmdSortLocaleAsc: case CmdSortLocaleDesc:
    case CmdTrimLeading:
    case CmdTrimBoth:
    case CmdSortAsc:
    case CmdSortDesc:
    case CmdUniqueLines:
    case CmdToggleComment:
    case CmdTabsToSpaces:
        transformLines(command);
        return true;
    default:
        return false;
    }
    if (auto *doc = active()) changeEncoding(doc->id,encoding);
    return true;
}

bool App::changeEncoding(int id,const std::string &encoding) {
    auto *doc=findDoc(id);
    if(!doc||doc->transient||sendTo(id,SCI_GETREADONLY)) return false;
    std::string bytes,error;
    if(!TextEncoding::encodeEditorText(documentText(id),encoding,bytes,error)) { host_.alert(error); return false; }
    doc->encoding=encoding;
    doc->originalCharset=false;
    doc->modified=doc->diskChanged||sendTo(id,SCI_GETMODIFY)||doc->encoding!=doc->savedEncoding;
    touchTitles();
    return true;
}

bool App::changeEncodingMode(int id,const std::string &encoding) {
    auto *doc = findDoc(id);
    if (!doc || doc->transient || sendTo(id,SCI_GETREADONLY)) return false;
    const bool unicode = TextEncoding::codecName(encoding).compare(0,4,"UTF-") == 0;
    const bool wasUnicode = TextEncoding::codecName(doc->encoding).compare(0,4,"UTF-") == 0;
    if (doc->originalCharset) {
        // Original charset commands reload source; leaving that mode must also reload,
        // instead of reinterpreting the already converted UTF-8 editor representation.
        if (!approveCharsetChange(id)) return false;
        return reloadEncoded(unicode ? "UTF-8" : encoding,true,encoding);
    }
    if (unicode == wasUnicode) return changeEncoding(id,encoding);
    const auto source = documentText(id);
    std::string internal,text,output,error;
    if (!TextEncoding::encodeEditorText(source,wasUnicode ? "UTF-8" : doc->encoding,internal,error) ||
        !TextEncoding::decodeAs(internal,unicode ? "UTF-8" : encoding,text,error) ||
        !TextEncoding::encode(text,encoding,output,error)) {
        host_.alert(error+"\n编码模式未改变，原文保留。"); return false;
    }
    // Stage decoding and output validation before touching either the shared buffer or metadata.
    if (text != source) {
        const auto anchor = sendTo(id,SCI_GETANCHOR),caret = sendTo(id,SCI_GETCURRENTPOS);
        sendTo(id,SCI_BEGINUNDOACTION);
        sendTo(id,SCI_SETTARGETRANGE,0,source.size());
        sendTo(id,SCI_REPLACETARGET,text.size(),reinterpret_cast<intptr_t>(text.data()));
        sendTo(id,SCI_SETSEL,std::min<intptr_t>(anchor,text.size()),std::min<intptr_t>(caret,text.size()));
        sendTo(id,SCI_ENDUNDOACTION);
    }
    doc->encoding = encoding;
    doc->modified = doc->diskChanged || sendTo(id,SCI_GETMODIFY) || encoding != doc->savedEncoding;
    touchTitles();
    return true;
}

void App::findAllOpen(bool markOnly, bool useRequest, bool currentOnly) {
    auto request = useRequest ? find_ : host_.promptFind(find_, false);
    if (request.cancelled || request.find.empty())
        return;
    if (markOnly) request.action = FindAction::MarkAll;
    MacroCaptureGuard capture(*this,!useRequest && markOnly && recordSearch(request));
    find_ = request;
    PreparedSearch query;
    std::string error;
    if (!prepareSearch(find_, query, error)) {
        folderMacroError_ = error; host_.findFeedback(error);
        return;
    }
    std::vector<SearchHit> hits;
    std::ostringstream report;
    report << "搜索：" << find_.find << "\nF4 / Shift+F4 跳转结果；编辑源文档后请重新搜索。\n\n";
    const auto limits = settings_.resources;
    struct Snapshot {
        int id,tabWidth;
        std::string path,label,text;
        size_t first,last;
        std::vector<TextMatch> matches;
    };
    std::vector<Snapshot> snapshots;
    size_t sourceBytes = 0;
    for (const auto &doc : docs_) {
        if (doc.transient ||
            ((markOnly || currentOnly || find_.inSelection) && active() && doc.id != active()->id))
            continue;
        auto length = sendTo(doc.id,SCI_GETLENGTH);
        intptr_t first = 0;
        if (find_.inSelection) {
            if (!findBounds(first, length))
                return;
        }
        sourceBytes += length;
        if (sourceBytes > ResourceLimits::mib(limits.searchMemoryMiB)) {
            host_.findFeedback("打开文档搜索快照超过内存资源预算。"); return;
        }
        snapshots.push_back({doc.id,static_cast<int>(sendTo(doc.id,SCI_GETTABWIDTH)),
            doc.path,doc.path.empty()?displayName(doc):doc.path,documentText(doc.id),
            static_cast<size_t>(first),static_cast<size_t>(length),{}});
    }
    bool truncated = false;
    auto searchRequest = find_; searchRequest.replace.clear();
    if (!host_.sessionIO(markOnly ? "准备搜索标记" : "搜索打开文档",
        [&](DiskDocument::Progress &progress,std::string &failure) {
            size_t matched = 0,bytes = sourceBytes;
            for (auto &snapshot : snapshots) {
                TextSearchBudget budget; budget.memoryBytes = ResourceLimits::mib(limits.searchMemoryMiB);
                budget.timeMs = limits.searchTimeMs; budget.begin = snapshot.first; budget.end = snapshot.last;
                budget.limited = markOnly ? nullptr : &truncated;
                if (!scanSearchText(searchRequest,snapshot.text,snapshot.matches,failure,
                    static_cast<size_t>(limits.searchResults)-matched,[&] { return progress.cancel.load(); },budget) &&
                    !truncated) return false;
                matched += snapshot.matches.size();
                if (markOnly) continue;
                const auto &text = snapshot.text;
                const auto hash = std::hash<std::string>{}(text);
                size_t scanned = 0,start = 0,line = 1,column = 1;
                for (const auto &match : snapshot.matches) {
                    if (progress.cancel) { failure = "已取消搜索。"; return false; }
                    while (scanned < match.start) {
                        const auto c = static_cast<unsigned char>(text[scanned++]);
                        if (c == '\r' || (c == '\n' && (scanned == 1 || text[scanned-2] != '\r'))) {
                            ++line; column = 1; start = scanned;
                        } else if (c == '\n') start = scanned;
                        else if (c == '\t') column += snapshot.tabWidth-(column-1)%snapshot.tabWidth;
                        else if ((c&0xc0) != 0x80) ++column;
                    }
                    SearchHit hit{snapshot.id,static_cast<intptr_t>(match.start),static_cast<intptr_t>(match.end),
                        snapshot.path,hash,line,column,snapshot.label,{},{}};
                    searchSnippet(hit,text,start,match.start,match.end);
                    bytes += sizeof(SearchHit)+snapshot.path.size()+snapshot.label.size()+hit.snippet.size();
                    if (bytes > budget.memoryBytes) { failure = "搜索结果超过内存资源预算。"; return false; }
                    hits.push_back(std::move(hit));
                    progress.bytes = sourceBytes;
                }
                if (truncated) { failure.clear(); break; }
            }
            return true;
        },error)) {
        folderMacroError_ = error.empty() ? "已取消搜索。" : error; host_.findFeedback(folderMacroError_); return;
    }
    for (const auto &snapshot : snapshots)
        if (documentText(snapshot.id) != snapshot.text) { host_.findFeedback("搜索期间文档已变化，请重新搜索。"); return; }
    if (markOnly) {
        for (const auto &snapshot : snapshots) {
            auto s = [&](unsigned m,uintptr_t w = 0,intptr_t l = 0) { return sendTo(snapshot.id,m,w,l); };
            s(SCI_SETINDICATORCURRENT,8);
            if (find_.purge) {
                s(SCI_INDICATORCLEARRANGE,snapshot.first,snapshot.last-snapshot.first);
                if (find_.markLine) {
                    if (!find_.inSelection) s(SCI_MARKERDELETEALL,0);
                    else for (intptr_t line = s(SCI_LINEFROMPOSITION,snapshot.first),
                        end = s(SCI_LINEFROMPOSITION,snapshot.last > snapshot.first ? snapshot.last-1 : snapshot.first);
                        line <= end;++line) s(SCI_MARKERDELETE,line,0);
                }
            }
            for (const auto &match : snapshot.matches) {
                s(SCI_INDICATORFILLRANGE,match.start,match.end-match.start);
                if (find_.markLine) for (intptr_t line = s(SCI_LINEFROMPOSITION,match.start),
                    end = s(SCI_LINEFROMPOSITION,match.end > match.start ? match.end-1 : match.start);
                    line <= end;++line) s(SCI_MARKERADD,line,0);
            }
        }
        host_.findFeedback("已标记所有非空匹配。");
        return;
    }
    if (!currentOnly && !find_.inSelection && !truncated) {
        if (!host_.appendSpecialSearchResults(find_,hits,limits.searchResults,error)) {
            folderMacroError_ = error; host_.findFeedback(error); return;
        }
    }
    for (const auto &hit : hits) report << hit.label << ":" << hit.line << ":" << hit.column << "  " << hit.snippet << "\n";
    showSearchResults(report.str() + (truncated ? "\n搜索结果超过当前条数预算 "+std::to_string(limits.searchResults)+"，请提高预算后重试。\n" : ""), std::move(hits));
}

void App::showSearchResults(const std::string &report, std::vector<SearchHit> hits) {
    if (playingMacro_ || folderMacro_ || macroSearchDispatch_) {
        host_.presentSearchResults(report,hits,false);
        searchHits_ = std::move(hits); searchHitIndex_ = -1;
        return;
    }
    stopMacro();
    if (host_.presentSearchResults(report,hits,false)) {
        searchHits_ = std::move(hits); searchHitIndex_ = -1; return;
    }
    onCommand(CmdNew);
    active()->transient = true;
    const auto text = report + "\n结果数：" + std::to_string(hits.size()) + "\n";
    send(SCI_ADDTEXT, text.size(), reinterpret_cast<intptr_t>(text.data()));
    send(SCI_EMPTYUNDOBUFFER);
    send(SCI_SETSAVEPOINT);
    send(SCI_SETREADONLY, 1);
    active()->modified = false;
    searchHits_ = std::move(hits);
    searchHitIndex_ = -1;
    send(SCI_GOTOPOS, 0);
    touchTitles();
}

void App::transformLines(Command command) {
    if (!active() || active()->transient || send(SCI_GETREADONLY))
        return;
    LineOrder order; bool descending;
    const bool sorting = lineSortOrder(command,order,descending);
    const bool rectangle = sorting && send(SCI_SELECTIONISRECTANGLE);
    const auto rectangleMode = send(SCI_GETSELECTIONMODE);
    const auto rectangleAnchor = send(SCI_GETRECTANGULARSELECTIONANCHOR),rectangleCaret = send(SCI_GETRECTANGULARSELECTIONCARET);
    const auto rectangleAnchorColumn = send(SCI_GETCOLUMN,rectangleAnchor)+send(SCI_GETRECTANGULARSELECTIONANCHORVIRTUALSPACE);
    const auto rectangleCaretColumn = send(SCI_GETCOLUMN,rectangleCaret)+send(SCI_GETRECTANGULARSELECTIONCARETVIRTUALSPACE);
    if (sorting && !send(SCI_SELECTIONISRECTANGLE) && send(SCI_GETSELECTIONS) > 1) {
        host_.alert("行排序不支持多个流式选区。"); return;
    }
    LineSortOptions options; options.locale = settings_.sortLocale; options.caseSensitive = settings_.sortCaseSensitive;
    options.digitsAsNumbers = settings_.sortDigitsAsNumbers; options.ignoreDiacritics = settings_.sortIgnoreDiacritics;
    options.ignoreSymbols = settings_.sortIgnoreSymbols;
    options.tabWidth = send(SCI_GETTABWIDTH);
    if (sorting && send(SCI_SELECTIONISRECTANGLE)) {
        const auto a = send(SCI_GETRECTANGULARSELECTIONANCHOR),c = send(SCI_GETRECTANGULARSELECTIONCARET);
        const auto ac = send(SCI_GETCOLUMN,a)+send(SCI_GETRECTANGULARSELECTIONANCHORVIRTUALSPACE);
        const auto cc = send(SCI_GETCOLUMN,c)+send(SCI_GETRECTANGULARSELECTIONCARETVIRTUALSPACE);
        options.fromColumn = std::min(ac,cc); options.toColumn = std::max(ac,cc);
    }
    auto begin = send(SCI_GETSELECTIONSTART), end = send(SCI_GETSELECTIONEND);
    const bool backwards = send(SCI_GETANCHOR) > send(SCI_GETCURRENTPOS);
    if (sorting && send(SCI_SELECTIONISRECTANGLE)) {
        const auto a = send(SCI_GETRECTANGULARSELECTIONANCHOR),c = send(SCI_GETRECTANGULARSELECTIONCARET);
        begin = std::min(a,c); end = std::max(a,c);
    }
    const auto selectTransformed = [&](intptr_t from,intptr_t to) {
        if (begin == end || send(SCI_SELECTIONISRECTANGLE)) return;
        if (send(SCI_GETSELECTIONS) == 1) send(SCI_SETSEL,backwards && sorting && order == LineOrder::Locale ? to : from,
            backwards && sorting && order == LineOrder::Locale ? from : to);
        else {
            const auto main = send(SCI_GETMAINSELECTION);
            send(SCI_SETSELECTIONNANCHOR,main,from); send(SCI_SETSELECTIONNCARET,main,to);
            send(SCI_SETSELECTIONNANCHORVIRTUALSPACE,main,0); send(SCI_SETSELECTIONNCARETVIRTUALSPACE,main,0);
        }
    };
    const bool currentLineOnly = (begin == end && command == CmdToggleComment) || rectangle;
    const auto first = begin == end && !currentLineOnly ? 0 : send(SCI_LINEFROMPOSITION, begin);
    auto last =
        begin == end && !currentLineOnly ? send(SCI_GETLINECOUNT) - 1 : send(SCI_LINEFROMPOSITION, end);
    if (!rectangle && begin != end && last > first && send(SCI_POSITIONFROMLINE, last) == end)
        --last;
    const auto from = send(SCI_POSITIONFROMLINE, first);
    const auto to =
        last + 1 < send(SCI_GETLINECOUNT) ? send(SCI_POSITIONFROMLINE, last + 1) : send(SCI_GETLENGTH);
    const auto all = documentText(active()->id);
    const auto source = all.substr(static_cast<size_t>(from), static_cast<size_t>(to - from));
    std::vector<std::string> lines, endings;
    size_t pos = 0;
    bool finalEol = false;
    while (pos < source.size()) {
        auto stop = source.find_first_of("\r\n", pos);
        if (stop == std::string::npos) {
            lines.push_back(source.substr(pos));
            endings.emplace_back();
            finalEol = false;
            break;
        }
        lines.push_back(source.substr(pos, stop - pos));
        pos = stop + 1;
        if (source[stop] == '\r' && pos < source.size() && source[pos] == '\n')
            ++pos;
        endings.push_back(source.substr(stop, pos - stop));
        finalEol = pos == source.size();
    }
    if (lines.empty())
        return;
    std::string error;
    std::vector<size_t> permutation;
    if (sorting && order == LineOrder::Locale) {
        try { sortTextLines(lines,order,descending,options,&permutation); }
        catch (const std::exception &e) { host_.alert(e.what()); return; }
    } else if (!transformTextLines(lines,command,static_cast<int>(send(SCI_GETTABWIDTH)),active()->lexer,error,options)) {
        host_.alert(error); return;
    }
    if (command == CmdEolsToSpaces || command == CmdTrimAndJoin) {
        std::string joined;
        for (size_t i = 0; i < lines.size(); ++i) {
            joined += lines[i];
            if (i + 1 < lines.size() || finalEol)
                joined += ' ';
        }
        if (joined != source) {
            send(SCI_BEGINUNDOACTION);
            send(SCI_SETTARGETRANGE, from, to);
            send(SCI_REPLACETARGET, joined.size(), reinterpret_cast<intptr_t>(joined.data()));
            send(SCI_ENDUNDOACTION);
            selectTransformed(from,from+joined.size());
        }
        return;
    }
    const auto mode = send(SCI_GETEOLMODE);
    const std::string eol = mode == SC_EOL_CRLF ? "\r\n" : mode == SC_EOL_CR ? "\r" : "\n";
    std::string replacement;
    for (size_t i = 0; i < lines.size(); ++i) {
        replacement += lines[i];
        if (i + 1 < lines.size() || finalEol)
            replacement +=
                !permutation.empty() ? (endings[permutation[i]].empty() ? eol : endings[permutation[i]]) :
                preservesLineEndings(command) ? endings[i] : eol;
    }
    if (replacement == source)
        return;
    send(SCI_BEGINUNDOACTION);
    send(SCI_SETTARGETRANGE, from, to);
    send(SCI_REPLACETARGET, replacement.size(), reinterpret_cast<intptr_t>(replacement.data()));
    send(SCI_ENDUNDOACTION);
    if (rectangle) {
        const bool forward = rectangleAnchor <= rectangleCaret;
        const auto firstLine = send(SCI_LINEFROMPOSITION,from);
        const auto lastLine = firstLine+static_cast<intptr_t>(lines.size())-1;
        const auto a = send(SCI_FINDCOLUMN,forward ? firstLine : lastLine,rectangleAnchorColumn);
        const auto c = send(SCI_FINDCOLUMN,forward ? lastLine : firstLine,rectangleCaretColumn);
        send(SCI_SETSELECTIONMODE,rectangleMode);
        send(SCI_SETRECTANGULARSELECTIONANCHOR,a); send(SCI_SETRECTANGULARSELECTIONCARET,c);
        send(SCI_SETRECTANGULARSELECTIONANCHORVIRTUALSPACE,std::max<intptr_t>(0,rectangleAnchorColumn-send(SCI_GETCOLUMN,a)));
        send(SCI_SETRECTANGULARSELECTIONCARETVIRTUALSPACE,std::max<intptr_t>(0,rectangleCaretColumn-send(SCI_GETCOLUMN,c)));
    }
    selectTransformed(from,from+replacement.size());
}
