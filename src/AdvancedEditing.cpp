#include "App.h"
#include "Scintilla.h"
#include "TextEncoding.h"
#include <algorithm>
#include <iomanip>
#include <limits>
#include <sstream>
void App::insertColumn(const ColumnRequest &request) {
    if (request.cancelled || !active() || active()->transient || send(SCI_GETREADONLY)) return;
    const auto budget = ResourceLimits::mib(settings_.resources.selectionTextMiB);
    std::string checked,error;
    if (!validColumnRequest(request) || request.text.size() > budget ||
        !TextEncoding::encode(request.prefix,"UTF-8",checked,error) ||
        !TextEncoding::encode(request.text,"UTF-8",checked,error)) {
        host_.alert("列插入内容无效：只支持单行文字，编号宽度为 0–64。"); return;
    }
    struct Edit {
        intptr_t start, end, padding;
        std::string text;
        intptr_t order = 0;
        bool forward = true;
        intptr_t resultBegin = 0, resultEnd = 0;
    };
    std::vector<Edit> edits;
    const auto selections = send(SCI_GETSELECTIONS), begin = send(SCI_GETSELECTIONSTART), end = send(SCI_GETSELECTIONEND);
    const auto mainSelection = send(SCI_GETMAINSELECTION);
    const bool multiple = selections > 1 || send(SCI_SELECTIONISRECTANGLE);
    if (request.original && send(SCI_SELECTIONISRECTANGLE) && selections == 1) return;
    if (multiple) {
        if (selections > settings_.resources.selectionCount) { host_.alert("列插入位置数超过资源限额。"); return; }
        for (intptr_t i = 0; i < selections; ++i) {
            const auto anchor = send(SCI_GETSELECTIONNANCHOR,i),caret = send(SCI_GETSELECTIONNCARET,i);
            const auto av = send(SCI_GETSELECTIONNANCHORVIRTUALSPACE,i),cv = send(SCI_GETSELECTIONNCARETVIRTUALSPACE,i);
            edits.push_back({std::min(anchor,caret),std::max(anchor,caret),std::min(av,cv),{},i,
                anchor == caret ? av <= cv : anchor <= caret});
        }
    } else {
        const auto caret = send(SCI_GETCURRENTPOS);
        auto first = send(SCI_LINEFROMPOSITION,request.original ? caret : begin);
        auto last = send(SCI_LINEFROMPOSITION,request.original ? send(SCI_GETLENGTH) : end);
        if (!request.original && last > first && send(SCI_POSITIONFROMLINE,last) == end) --last;
        if (last-first >= settings_.resources.selectionCount) { host_.alert("列插入行数超过资源限额。"); return; }
        if (!request.original && first == last) edits.push_back({begin,end,send(SCI_GETSELECTIONNCARETVIRTUALSPACE,0),{}});
        else {
            const auto column = send(SCI_GETCOLUMN,request.original ? caret : begin);
            for (auto line = first; line <= last; ++line) {
                const auto position = send(SCI_FINDCOLUMN,line,column);
                const auto lineEnd = send(SCI_GETLINEENDPOSITION,line);
                const auto padding = request.original ?
                    std::max<intptr_t>(0,column-send(SCI_GETCOLUMN,lineEnd)) :
                    std::max<intptr_t>(0,column-send(SCI_GETCOLUMN,position));
                edits.push_back({position,position,padding,{}});
            }
        }
    }
    std::sort(edits.begin(),edits.end(),[](const auto &a,const auto &b) { return a.start < b.start; });
    ColumnSequence sequence;
    if (!sequence.prepare(request,edits.size(),error)) { host_.alert(error); return; }
    size_t bytes = 0;
    intptr_t delta = 0;
    ColumnSelection ordinarySelection{uint64_t(send(SCI_GETANCHOR)),uint64_t(send(SCI_GETCURRENTPOS)),
        uint64_t(send(SCI_GETSELECTIONNANCHORVIRTUALSPACE,0)),uint64_t(send(SCI_GETSELECTIONNCARETVIRTUALSPACE,0))};
    for (size_t i = 0; i < edits.size(); ++i) {
        auto &edit = edits[i];
        if (i && (edits[i-1].end > edit.start || edits[i-1].start == edit.start)) { host_.alert("列插入选区重叠，请重新选择。"); return; }
        if (!sequence.text(i,edit.text,error)) { host_.alert(error); return; }
        if (edit.padding < 0 || uint64_t(edit.padding) > budget-bytes ||
            edit.text.size() > budget-bytes-uint64_t(edit.padding)) {
            host_.alert("列插入文本超过选区文本资源限额，文档保留。"); return;
        }
        edit.resultBegin = edit.start+delta+edit.padding;
        edit.resultEnd = edit.resultBegin+edit.text.size();
        edit.text.insert(0,static_cast<size_t>(edit.padding),' ');
        bytes += edit.text.size();
        if (request.original && !multiple) {
            const auto line = send(SCI_LINEFROMPOSITION,edit.start);
            const auto lineBegin = send(SCI_POSITIONFROMLINE,line),lineEnd = send(SCI_GETLINEENDPOSITION,line);
            ordinarySelection.replaceLine(uint64_t(lineBegin+delta),uint64_t(lineEnd-lineBegin),
                uint64_t(lineEnd-lineBegin)+edit.text.size());
        }
        delta += static_cast<intptr_t>(edit.text.size())-(edit.end-edit.start);
    }
    if (recordingDoc_ && !playingMacro_ && !macroCaptureDepth_) {
        MacroStep step; step.kind = 3; step.column = request; appendMacroStep(std::move(step));
    }
    MacroCaptureGuard capture(*this,recordingDoc_ != 0);
    send(SCI_BEGINUNDOACTION);
    for (auto it = edits.rbegin(); it != edits.rend(); ++it) {
        send(SCI_SETTARGETRANGE,it->start,it->end);
        send(SCI_REPLACETARGET,it->text.size(),reinterpret_cast<intptr_t>(it->text.data()));
    }
    send(SCI_ENDUNDOACTION);
    if (request.original && multiple) {
        // Scintilla adjusts and merges selections during replacement. Rebuild the
        // original order with each inserted value selected and consumed virtual space.
        std::sort(edits.begin(),edits.end(),[](const auto &a,const auto &b) { return a.order < b.order; });
        for (size_t i = 0;i < edits.size();++i) {
            const auto &edit = edits[i];
            const auto anchor = edit.forward ? edit.resultBegin : edit.resultEnd;
            const auto caret = edit.forward ? edit.resultEnd : edit.resultBegin;
            send(i ? SCI_ADDSELECTION : SCI_SETSELECTION,caret,anchor);
        }
        if (mainSelection < intptr_t(edits.size())) send(SCI_SETMAINSELECTION,mainSelection);
    } else if (request.original) {
        send(SCI_SETSEL,ordinarySelection.anchor,ordinarySelection.caret);
        send(SCI_SETSELECTIONNANCHORVIRTUALSPACE,0,ordinarySelection.anchorVirtual);
        send(SCI_SETSELECTIONNCARETVIRTUALSPACE,0,ordinarySelection.caretVirtual);
    } else {
        send(SCI_CLEARSELECTIONS);
        if (!edits.empty()) send(SCI_SETSEL,edits.front().start,edits.front().start + edits.front().text.size());
    }
}
void App::bookmarkCommand(Command command) {
    if (!active() || active()->transient) return;
    const bool copy = command == CmdBookmarkCopy || command == CmdBookmarkCut;
    if (command != CmdBookmarkCopy && command != CmdBookmarkInvert && send(SCI_GETREADONLY)) return;
    std::vector<intptr_t> marked;
    const auto count = send(SCI_GETLINECOUNT);
    for (intptr_t line = 0; line < count; ++line) if (send(SCI_MARKERGET,line)&1) marked.push_back(line);
    if (command == CmdBookmarkInvert) {
        for (intptr_t line = 0; line < count; ++line)
            send((send(SCI_MARKERGET,line)&1) ? SCI_MARKERDELETE : SCI_MARKERADD,line,0);
        return;
    }
    if (marked.empty()) { host_.alert("文档中没有书签行。"); return; }
    const auto budget = ResourceLimits::mib(settings_.resources.selectionTextMiB);
    const auto lineEnd = [&](intptr_t line) { return line+1 < count ? send(SCI_POSITIONFROMLINE,line+1) : send(SCI_GETLENGTH); };
    if (copy) {
        std::string text;
        for (auto line : marked) {
            const auto start = send(SCI_POSITIONFROMLINE,line);
            const auto size = static_cast<size_t>(lineEnd(line)-start);
            if (size > budget-text.size()) { host_.alert("书签复制超过选区文本资源限额，文档和剪贴板保留。"); return; }
            std::string part(size+1,0);
            Sci_TextRangeFull range{{start,lineEnd(line)},part.data()};
            send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); part.resize(size); text += part;
        }
        send(SCI_COPYTEXT,text.size(),reinterpret_cast<intptr_t>(text.data()));
        if (command == CmdBookmarkCopy) return;
    }
    std::string pasted;
    if (command == CmdBookmarkPaste) {
        pasted = host_.clipboardText();
        if (pasted.empty()) return;
        std::string checked,error;
        if (pasted.find_first_of("\r\n\0",0,3) != std::string::npos || pasted.size() > budget ||
            !TextEncoding::encode(pasted,"UTF-8",checked,error) || marked.size() > budget/pasted.size()) {
            host_.alert("粘贴到书签行需要单行文字，合计不能超过选区文本资源限额。"); return;
        }
    }
    send(SCI_BEGINUNDOACTION);
    for (intptr_t line = count; line-- > 0;) {
        const bool bookmark = std::binary_search(marked.begin(),marked.end(),line);
        if (command == CmdBookmarkKeep ? bookmark : !bookmark) continue;
        const auto start = send(SCI_POSITIONFROMLINE,line);
        const auto stop = command == CmdBookmarkPaste ? send(SCI_GETLINEENDPOSITION,line) : lineEnd(line);
        send(SCI_SETTARGETRANGE,start,stop);
        send(SCI_REPLACETARGET,pasted.size(),reinterpret_cast<intptr_t>(pasted.data()));
    }
    send(SCI_ENDUNDOACTION);
}
