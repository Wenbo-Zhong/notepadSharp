#pragma once
#include "NotepadSharpExtensions.h"

inline void DiskEditorFrame::renderChangeHistory() {
    if (!document_ || !pageReady_ || pageDirty()) return;
    const auto setting = historyDisplay_;
    const int flags = hex_ ? 0 : setting;
    configureChangeHistory([&](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); },flags);
    std::vector<NSChangeHistorySpan> projection;
    uint64_t origin = 0; DiskDocument::Progress progress; std::string error;
    if (!document_->utf8Position(page_.begin,origin,progress,error)) { showError(error); return; }
    for (const auto &span : document_->changeTextSpans(origin,origin+static_cast<uint64_t>(editor_->send(SCI_GETLENGTH)))) {
        const auto begin = static_cast<intptr_t>(span.begin-origin),end = static_cast<intptr_t>(span.end-origin);
        if (begin < end || span.deletion) projection.push_back({begin,end,static_cast<int>(span.edition),span.deletion});
    }
    const NSChangeHistoryProjection payload{projection.data(),projection.size()};
    editor_->send(NS_SCI_SETCHANGEHISTORYPROJECTION,0,reinterpret_cast<intptr_t>(&payload));
}
inline void DiskEditorFrame::changeHistoryCommand(Command command) {
    if (command != CmdClearChangeHistory && !(historyDisplay_&1)) return;
    const auto caret = selectionCaret();
    applyPage([this,command,caret] {
        if (command == CmdClearChangeHistory) {
            start([this] { document_->clearChangeHistory(error_); },[this,caret] {
                if (!error_.empty()) return;
                editor_->send(SCI_EMPTYUNDOBUFFER); renderChangeHistory(); setSelection(caret,caret);
                if (views_->dual() && otherPane_.ready) { swapPane(); renderChangeHistory(); swapPane(); }
            });
            return;
        }
        auto target = std::make_shared<DiskDocument::Location>();
        auto found = std::make_shared<bool>(false);
        start([this,command,caret,target,found] {
            document_->nextChange(caret,command == CmdPrevChange,*target,*found,progress_,error_);
        },[this,target,found] {
            if (error_.empty() && *found)
                loadPage(target->byte,[this,target] { setSelection(target->byte,target->byte); });
        });
    });
}
