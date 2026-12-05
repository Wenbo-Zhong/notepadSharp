#pragma once
#include "Scintilla.h"
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

inline bool redactSelection(const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> &send,
    bool bullet,uint64_t budget,std::string &error) {
    if (send(SCI_GETREADONLY,0,0)) return true;
    struct Edit { intptr_t begin,end; std::string text; };
    std::vector<Edit> edits;
    uint64_t total = 0;
    const std::string symbol = send(SCI_GETCODEPAGE,0,0) == SC_CP_UTF8 ?
        (bullet ? "\xE2\x97\x8F" : "\xE2\x96\x88") : (bullet ? "." : "#");
    for (intptr_t n = 0,count = send(SCI_GETSELECTIONS,0,0);n < count;++n) {
        Edit edit{send(SCI_GETSELECTIONNSTART,n,0),send(SCI_GETSELECTIONNEND,n,0),{}};
        for (auto p = edit.begin;p < edit.end;) {
            const auto ch = send(SCI_GETCHARAT,p,0);
            const auto size = ch == '\r' || ch == '\n' ? size_t{1} : symbol.size();
            if (size > budget-total) { error = "遮盖后的文本超过选区文本资源限额，文档保留。"; return false; }
            if (size == 1) edit.text += static_cast<char>(ch == '\r' || ch == '\n' ? ch : symbol[0]);
            else edit.text += symbol;
            total += size;
            // PositionAfter treats CRLF as one caret stop; PositionRelative
            // follows the original scalar counting and preserves both bytes.
            const auto next = send(SCI_POSITIONRELATIVE,p,1);
            if (next <= p) { error = "无法读取选区的字符边界，文档保留。"; return false; }
            p = next;
        }
        if (edit.begin < edit.end) edits.push_back(std::move(edit));
    }
    std::sort(edits.begin(),edits.end(),[](const auto &a,const auto &b) { return a.begin < b.begin; });
    for (size_t n = 1;n < edits.size();++n) if (edits[n-1].end > edits[n].begin) {
        error = "遮盖选区重叠，请重新选择。"; return false;
    }
    send(SCI_BEGINUNDOACTION,0,0);
    for (auto it = edits.rbegin();it != edits.rend();++it) {
        send(SCI_SETTARGETRANGE,it->begin,it->end);
        send(SCI_REPLACETARGET,it->text.size(),reinterpret_cast<intptr_t>(it->text.data()));
    }
    send(SCI_ENDUNDOACTION,0,0);
    return true;
}
