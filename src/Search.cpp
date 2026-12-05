#include "App.h"
#include "Scintilla.h"
#include "SearchOptions.h"
#include <algorithm>

void App::findSelection(bool backwards,bool temporary) {
    if (!active()) return;
    auto first = send(SCI_GETSELECTIONSTART),last = send(SCI_GETSELECTIONEND);
    if (first == last && !temporary) {
        first = send(SCI_WORDSTARTPOSITION,first,true);
        last = send(SCI_WORDENDPOSITION,last,true);
        send(SCI_SETSEL,first,last);
    }
    if (last <= first) return;
    const auto text = activeSelection(ResourceLimits::mib(settings_.resources.selectionTextMiB));
    if (text.empty()) return;
    // These original menu actions always search literally. Set-and-find keeps
    // the dialog's case/word/wrap settings; volatile find uses private defaults.
    const auto saved = find_;
    const auto savedZero = lastZeroMatch_;
    const auto savedDoc = lastFindDoc_;
    auto request = temporary ? FindRequest{} : find_;
    request.find = text.substr(0,text.find('\0'));
    request.regex = request.extended = request.inSelection = request.backwards = false;
    request.cancelled = false;
    request.action = backwards ? FindAction::Previous : FindAction::Next;
    performFind(request);
    if (temporary) {
        find_ = saved; lastZeroMatch_ = savedZero; lastFindDoc_ = savedDoc;
    } else {
        find_ = saved; find_.find = request.find; lastZeroMatch_ = -1;
    }
}

void App::findCharacterRange(const CharacterRangeRequest &request) {
    if (request.cancelled || !active() || request.first > request.last || request.last > 255) return;
    // The original dialog tests unsigned bytes in Scintilla's document buffer.
    // Read bounded blocks instead of allocating an additional full snapshot.
    const auto size = send(SCI_GETLENGTH),start = send(SCI_GETCURRENTPOS);
    auto scan = [&](intptr_t first,intptr_t last) {
        const bool backwards = request.backwards;
        while (backwards ? first > last : first < last) {
            const auto begin = backwards ? std::max(last,first-65536) : first;
            const auto end = backwards ? first : std::min(last,first+65536);
            std::string bytes(static_cast<size_t>(end-begin)+1,'\0');
            Sci_TextRangeFull range{{begin,end},bytes.data()};
            send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range));
            for (intptr_t n = backwards ? end-begin-1 : 0;
                 backwards ? n >= 0 : n < end-begin; backwards ? --n : ++n) {
                const auto value = static_cast<unsigned char>(bytes[n]);
                if (value >= request.first && value <= request.last) return begin+n;
            }
            first = backwards ? begin : end;
        }
        return intptr_t{-1};
    };
    auto found = scan(start,request.backwards ? 0 : size);
    if (found < 0 && request.wrap) found = scan(request.backwards ? size : 0,request.backwards ? 0 : size);
    if (found >= 0) {
        send(SCI_ENSUREVISIBLE,send(SCI_LINEFROMPOSITION,found));
        send(SCI_SETSEL,request.backwards ? found+1 : found,request.backwards ? found : found+1);
        send(SCI_SCROLLCARET); updateStatus();
    } else host_.findFeedback("找不到指定范围的字符。");
}

bool App::findBounds(intptr_t &low, intptr_t &high) {
    low = 0;
    high = send(SCI_GETLENGTH);
    if (!active())
        return false;
    if (find_.inSelection) {
        if (scopeDoc_ != active()->id || scopeEnd_ <= scopeStart_) {
            folderMacroError_ = "请先选中搜索范围，再启用选区搜索。";
            host_.findFeedback(folderMacroError_);
            return false;
        }
        low = std::min(scopeStart_, high);
        high = std::min(scopeEnd_, high);
    }
    return true;
}
void App::performFind(const FindRequest &request) {
    if (request.cancelled) return;
    if (request.action == FindAction::ReplaceAllOpen && settings_.confirmReplaceAllOpen &&
        !macroSearchDispatch_ && !host_.confirmReplaceAllOpen()) return;
    MacroCaptureGuard capture(*this,recordSearch(request));
    if (request.action == FindAction::FindFiles || request.action == FindAction::ReplaceFiles ||
        request.action == FindAction::FindProjects || request.action == FindAction::ReplaceProjects) {
        if (!executeMacroSearch(request)) host_.findFeedback(macroSearchError());
        return;
    }
    if (request.action == FindAction::FindAllOpen && !request.inSelection) {
        find_ = request; findAllOpen(false,true,false); return;
    }
    if (!active() && request.action != FindAction::ReplaceAllOpen)
        return;
    if (request.inSelection && (!find_.inSelection || scopeDoc_ != active()->id)) {
        scopeDoc_ = active()->id;
        scopeStart_ = send(SCI_GETSELECTIONSTART);
        scopeEnd_ = send(SCI_GETSELECTIONEND);
    }
    const bool changed =
        request.find != find_.find || request.regex != find_.regex || request.extended != find_.extended ||
        request.matchCase != find_.matchCase || request.wholeWord != find_.wholeWord ||
        request.dotMatchesNewline != find_.dotMatchesNewline || request.unicode != find_.unicode;
    if (changed)
        lastZeroMatch_ = -1;
    find_ = request;
    if (request.action == FindAction::ClearMarks) {
        intptr_t first = 0,last = send(SCI_GETLENGTH);
        if (!findBounds(first,last)) return;
        send(SCI_SETINDICATORCURRENT, 8);
        send(SCI_INDICATORCLEARRANGE,first,last-first);
        if (request.markLine) {
            if (!request.inSelection) send(SCI_MARKERDELETEALL,0);
            else for (intptr_t line = send(SCI_LINEFROMPOSITION,first),end = send(SCI_LINEFROMPOSITION,last > first ? last-1 : first);
                line <= end;++line) send(SCI_MARKERDELETE,line,0);
        }
        host_.findFeedback("已清除搜索标记。");
        return;
    }
    if (request.action == FindAction::Count) {
        countMatches();
        return;
    }
    if (request.action == FindAction::FindAllCurrent || request.action == FindAction::FindAllOpen ||
        request.action == FindAction::MarkAll) {
        findAllOpen(request.action == FindAction::MarkAll, true, request.action != FindAction::FindAllOpen);
        return;
    }
    if (request.action == FindAction::ReplaceAllOpen) {
        struct SelectionRestore {
            std::function<void()> restore;
            ~SelectionRestore() { if (restore) restore(); }
        } selectionRestore{host_.captureEditorSelection()};
        if (find_.inSelection) {
            host_.findFeedback("跨文档替换请先关闭选区范围。");
            return;
        }
        const int previous = active() ? active()->id : 0;
        const bool wrap = find_.wrapAround;
        find_.wrapAround = true;
        intptr_t count = 0;
        int files = 0, skipped = 0;
        std::vector<int> ids;
        for (const auto &doc : docs_)
            if (!doc.transient)
                ids.push_back(doc.id);
        for (int id : ids) {
            onTabChanged(id);
            if (send(SCI_GETREADONLY)) {
                ++skipped;
                continue;
            }
            const auto changed = replaceAll(true);
            if (changed < 0) {
                find_.wrapAround = wrap;
                onTabChanged(previous);
                return;
            }
            count += changed;
            if (changed)
                ++files;
        }
        find_.wrapAround = wrap;
        onTabChanged(previous);
        std::string error;
        if (!host_.replaceSpecialOpen(request,error)) {
            folderMacroError_ = error; host_.findFeedback(error); return;
        }
        host_.findFeedback("已在 " + std::to_string(files) + " 个文档替换 " + std::to_string(count) +
                           " 处；跳过只读文档 " + std::to_string(skipped) + " 个。");
        return;
    }
    if (request.action == FindAction::ReplaceAll) {
        replaceAll();
        return;
    }
    if (request.action == FindAction::ReplaceOne) {
        if (send(SCI_GETREADONLY)) {
            host_.findFeedback("文档为只读，无法替换。");
            return;
        }
        PreparedSearch query;
        std::string error;
        if (!prepareSearch(find_, query, error, true)) {
            host_.findFeedback(error);
            return;
        }
        intptr_t low, high;
        if (!findBounds(low, high))
            return;
        const auto start = send(SCI_GETSELECTIONSTART), end = send(SCI_GETSELECTIONEND);
        if (start >= low && end <= high && (end > start || lastZeroMatch_ == start)) {
            send(SCI_SETSTATUS, SC_STATUS_OK);
            send(SCI_SETSEARCHFLAGS, query.flags);
            send(SCI_SETTARGETRANGE, start, high);
            const auto found = searchInTarget(host_, active()->id, query);
            if (found == start && send(SCI_GETTARGETEND) == end) {
                editingSearch_ = true;
                send(SCI_BEGINUNDOACTION);
                const auto added = replaceInTarget(host_, active()->id, query);
                send(SCI_ENDUNDOACTION);
                editingSearch_ = false;
                if (find_.inSelection)
                    scopeEnd_ += added - (end - start);
                send(SCI_SETSEL, start + added, start + added);
                if (start == end) {
                    lastZeroMatch_ = start + added;
                    lastFindDoc_ = active()->id;
                }
            }
        }
        if (!settings_.replaceStops) findAgain(!find_.backwards);
        return;
    }
    findAgain(request.action == FindAction::Previous ? find_.backwards : !find_.backwards);
}
void App::findAgain(bool forward) {
    if (find_.find.empty()) {
        onCommand(CmdFind);
        return;
    }
    PreparedSearch query;
    std::string error;
    if (!prepareSearch(find_, query, error)) {
        host_.findFeedback(error);
        return;
    }
    intptr_t low, high;
    if (!findBounds(low, high))
        return;
    send(SCI_SETSEARCHFLAGS, query.flags);
    send(SCI_SETSTATUS, SC_STATUS_OK);
    auto anchor = std::clamp(forward ? send(SCI_GETSELECTIONEND) : send(SCI_GETSELECTIONSTART), low, high);
    bool boundary = false;
    if (query.regex && active()->id == lastFindDoc_ && anchor == lastZeroMatch_ &&
        send(SCI_GETSELECTIONEMPTY)) {
        boundary = forward ? anchor == high : anchor == low;
        if (!boundary)
            anchor = advanceSearchPosition(host_, active()->id, anchor, forward);
    }
    auto search = [&](intptr_t from, intptr_t to) {
        send(SCI_SETTARGETRANGE, from, to);
        return searchInTarget(host_, active()->id, query);
    };
    auto found = boundary ? -1 : search(anchor, forward ? high : low);
    bool wrapped = false;
    if (found < 0 && find_.wrapAround && send(SCI_GETSTATUS) != SC_STATUS_WARN_REGEX) {
        found = search(forward ? low : high, forward ? high : low);
        wrapped = found >= 0;
    }
    if (send(SCI_GETSTATUS) == SC_STATUS_WARN_REGEX) {
        host_.findFeedback("正则表达式无效，请检查语法。");
        return;
    }
    if (found < 0) {
        host_.findFeedback(find_.wrapAround ? "找不到匹配内容。" : "已到搜索范围边界，未找到更多匹配。");
        return;
    }
    const auto end = send(SCI_GETTARGETEND);
    lastZeroMatch_ = query.regex && found == end ? found : -1;
    lastFindDoc_ = active()->id;
    send(SCI_SETSEL, found, end);
    send(SCI_SCROLLCARET);
    updateStatus();
    host_.findFeedback(wrapped ? "已循环到搜索范围另一端。" : "已找到匹配内容。");
}
void App::countMatches() {
    PreparedSearch query;
    std::string error;
    if (!prepareSearch(find_, query, error)) {
        host_.findFeedback(error);
        return;
    }
    intptr_t low, high;
    if (!findBounds(low, high))
        return;
    send(SCI_SETSEARCHFLAGS, query.flags);
    send(SCI_SETSTATUS, SC_STATUS_OK);
    query.allowEmptyAfterMatch = false;
    intptr_t count = 0, from = low;
    while (from <= high) {
        send(SCI_SETTARGETRANGE, from, high);
        auto found = searchInTarget(host_, active()->id, query);
        if (found < 0)
            break;
        auto end = send(SCI_GETTARGETEND);
        ++count;
        if (end > found)
            from = end;
        else {
            if (end == high)
                break;
            from = advanceSearchPosition(host_, active()->id, end);
        }
    }
    if (send(SCI_GETSTATUS) == SC_STATUS_WARN_REGEX)
        host_.findFeedback("正则表达式无效。");
    else
        host_.findFeedback("匹配数量：" + std::to_string(count));
}
intptr_t App::replaceAll(bool quiet) {
    if (send(SCI_GETREADONLY)) {
        folderMacroError_ = "文档为只读，无法替换。"; host_.findFeedback(folderMacroError_);
        return -1;
    }
    PreparedSearch query;
    std::string error;
    if (!prepareSearch(find_, query, error, true)) {
        folderMacroError_ = error; host_.findFeedback(error);
        return -1;
    }
    intptr_t low, high;
    if (!findBounds(low, high))
        return -1;
    if (!find_.inSelection && !find_.wrapAround) {
        if (find_.backwards)
            high = send(SCI_GETSELECTIONSTART);
        else
            low = send(SCI_GETSELECTIONEND);
    }
    const int id = active()->id;
    const auto source = documentText(id);
    const auto request = find_;
    const auto limits = settings_.resources;
    std::vector<TextMatch> matches;
    intptr_t outputSize = high-low;
    const bool ready = host_.sessionIO("准备文本替换",[&](DiskDocument::Progress &progress,std::string &failure) {
        TextSearchBudget budget; budget.begin = low; budget.end = high;
        budget.memoryBytes = ResourceLimits::mib(limits.searchMemoryMiB); budget.timeMs = limits.searchTimeMs;
        budget.sequentialReplacement = true;
        if (!scanSearchText(request,source,matches,failure,limits.searchReplacements,
                            [&] { return progress.cancel.load(); },budget)) return false;
        uint64_t size = high-low;
        for (const auto &match : matches) {
            size -= match.end-match.start; size += match.replacement.size();
            if (size > static_cast<uint64_t>(high-low)+ResourceLimits::mib(limits.searchGrowthMiB) ||
                size > budget.memoryBytes) {
                failure = "替换结果超过增长或内存资源预算，文档保留。"; return false;
            }
        }
        outputSize = static_cast<intptr_t>(size);
        progress.bytes = high-low;
        return true;
    },error);
    if (!ready || documentText(id) != source || sendTo(id,SCI_GETREADONLY)) {
        if (error.empty()) error = ready ? "替换期间文档已变化，请重新执行。" : "已取消替换，文档保留。";
        folderMacroError_ = error; host_.findFeedback(error); return -1;
    }
    const auto count = static_cast<intptr_t>(matches.size());
    if (count) {
        editingSearch_ = true;
        sendTo(id,SCI_BEGINUNDOACTION);
        // FindReplaceDlg::processRange performs replacements from start to end.
        // Preserve this order for history deletion points and grouped undo.
        intptr_t delta = 0;
        for (const auto &match : matches) {
            sendTo(id,SCI_SETTARGETRANGE,match.start+delta,match.end+delta);
            sendTo(id,SCI_REPLACETARGET,match.replacement.size(),reinterpret_cast<intptr_t>(match.replacement.data()));
            delta += static_cast<intptr_t>(match.replacement.size())-(match.end-match.start);
        }
        sendTo(id,SCI_ENDUNDOACTION);
        editingSearch_ = false;
    }
    high = low+outputSize;
    if (find_.inSelection) {
        scopeEnd_ = high;
        send(SCI_SETSEL, low, high);
    }
    if (!quiet) host_.findFeedback("已替换 " + std::to_string(count) + " 处。");
    return count;
}
