#pragma once
#include <wx/textbuf.h>

inline bool DiskEditorFrame::resetBookmarkSnapshot() {
    auto snapshot = bookmarks_.empty() ? nullptr : document_->snapshot(error_);
    if (!bookmarks_.empty() && !snapshot) return false;
    bookmarkSnapshot_ = std::move(snapshot); bookmarkVersion_ = document_->version(); bookmarkDraft_ = false; return true;
}
inline bool DiskEditorFrame::syncBookmarks() {
    if (bookmarks_.empty()) { bookmarkSnapshot_.reset(); bookmarkVersion_ = document_->version(); bookmarkDraft_ = false; return true; }
    if (bookmarkDraft_) return resetBookmarkSnapshot();
    if (bookmarkVersion_ == document_->version()) return true;
    auto next = bookmarks_;
    if (bookmarkSnapshot_ && !remapDiskBookmarks(*bookmarkSnapshot_,*document_,next,progress_,error_)) return false;
    if (!document_->binary()) {
        if (!document_->buildLineIndex(progress_,error_)) return false;
        next.clamp(document_->lineCount());
    }
    auto snapshot = document_->snapshot(error_);
    if (!snapshot) return false;
    bookmarks_ = std::move(next); bookmarkSnapshot_ = std::move(snapshot); bookmarkVersion_ = document_->version(); return true;
}
inline void DiskEditorFrame::bookmarkCommand(Command command,const std::string &paste) {
    if (busy_ || !document_ || !diskBookmarkCommand(command)) return;
    if (hex_) { showError("书签按全文文本行定位，请切换到文本模式。"); return; }
    const bool modifies = command == CmdBookmarkCut || command == CmdBookmarkDelete ||
        command == CmdBookmarkKeep || command == CmdBookmarkPaste;
    if (modifies && editor_->send(SCI_GETREADONLY)) return;
    MacroStep step; step.kind = 1; step.message = command; appendMacro(step);
    auto clipboard = std::make_shared<std::string>(paste);
    if (command == CmdBookmarkPaste && paste.empty()) {
        if (!wxTheClipboard->Open()) { showError("无法打开系统剪贴板。"); return; }
        wxTextDataObject data;
        const bool read = wxTheClipboard->GetData(data); wxTheClipboard->Close();
        if (!read) { showError("剪贴板没有文本。"); return; }
        *clipboard = DiskEditorUI::utf8(data.GetText());
    }
    const auto caret = selectionCaret();
    auto line = std::make_shared<uint64_t>(0);
    const auto limits = playing_ ? macroLimits_ : limits_;
    auto prepared = std::make_shared<std::unique_ptr<DiskDocument::Adoption>>();
    auto stagedBookmarks = std::make_shared<LineBookmarks>();
    applyPage([this,command,clipboard,caret,line,modifies,limits,prepared,stagedBookmarks] {
        start([this,command,clipboard,caret,line,limits,prepared,stagedBookmarks] {
            if (!syncBookmarks() || !document_->buildLineIndex(progress_,error_)) return;
            DiskDocument::Location at;
            if (!document_->location(std::min(caret,document_->size()),at,progress_,error_)) return;
            auto next = bookmarks_;
            next.setRangeLimit(limits.bookmarkRanges);
            if (command == CmdToggleBookmark) {
                if (!next.toggle(at.line)) { error_ = "书签区间超过全文书签区间资源预算。"; return; }
            } else if (command == CmdClearBookmarks) next.clear();
            else if (command == CmdBookmarkInvert) {
                if (!next.invert(document_->lineCount())) { error_ = "书签区间超过全文书签区间资源预算。"; return; }
            } else if (command == CmdNextBookmark || command == CmdPrevBookmark) {
                *line = next.next(at.line,command == CmdPrevBookmark);
                if (!*line) error_ = "文档中没有书签行。";
                return;
            } else {
                const auto action = command == CmdBookmarkCut ? CmdBookmarkCopy : command;
                std::string copied;
                if (!editDiskBookmarks(*document_,action,next,*clipboard,copied,progress_,error_,limits)) return;
                if (action == CmdBookmarkCopy) {
                    *clipboard = std::move(copied);
                    if (command == CmdBookmarkCut) {
                        auto output = document_->snapshot(error_);
                        if (!output) return;
                        struct Cleanup { DiskDocument *document; ~Cleanup() { document->discard(); } } cleanup{output.get()};
                        std::string ignored;
                        if (!editDiskBookmarks(*output,CmdBookmarkDelete,next,{},ignored,progress_,error_,limits)) return;
                        *prepared = document_->prepareAdoption(*output,progress_,error_);
                        *stagedBookmarks = std::move(next);
                    }
                    return;
                }
            }
            bookmarks_ = std::move(next); resetBookmarkSnapshot();
        },[this,command,clipboard,line,caret,modifies,prepared,stagedBookmarks] {
            if (!error_.empty()) return;
            if (*line) {
                const bool recording = recording_; recording_ = false;
                gotoLine(*line); recording_ = recording; return;
            }
            if (command == CmdBookmarkCopy || command == CmdBookmarkCut) {
                if (progress_.cancel || (playing_ && !macroError_.empty())) return;
                if (!wxTheClipboard->Open()) { showError("无法打开系统剪贴板，文档保留。"); return; }
                const bool written = wxTheClipboard->SetData(new wxTextDataObject(wxTextBuffer::Translate(DiskEditorUI::wide(*clipboard))));
                wxTheClipboard->Close();
                if (!written) { showError("写入剪贴板失败，文档保留。"); return; }
                if (command == CmdBookmarkCut) {
                    if (!*prepared || !document_->adopt(**prepared,error_)) { showError(error_); return; }
                    bookmarks_ = std::move(*stagedBookmarks); resetBookmarkSnapshot();
                    marks_.clear(); loadPage(std::min(caret,document_->size()));
                }
                return;
            }
            if (modifies) { marks_.clear(); loadPage(std::min(caret,document_->size())); }
            else renderMarks();
        });
    });
}
inline void DiskEditorFrame::createBookmarkMenu(wxMenuBar *bar) {
    auto *menu = new wxMenu;
    const std::pair<const char *,Command> commands[] = {
        {"切换当前行书签\tCtrl+F2",CmdToggleBookmark},{"下一书签\tF2",CmdNextBookmark},
        {"上一书签\tShift+F2",CmdPrevBookmark},{"清除全部书签",CmdClearBookmarks},
        {"复制书签行",CmdBookmarkCopy},{"剪切书签行",CmdBookmarkCut},{"删除书签行",CmdBookmarkDelete},
        {"保留书签行",CmdBookmarkKeep},{"反选全文书签",CmdBookmarkInvert},{"粘贴到书签行",CmdBookmarkPaste}
    };
    for (const auto &item : commands) {
        const auto id = wxWindow::NewControlId(); menu->Append(id,DiskEditorUI::wide(item.first));
        Bind(wxEVT_MENU,[this,command=item.second](wxCommandEvent &) { if (!busy()) bookmarkCommand(command); },id);
    }
    bar->Append(menu,"书签");
}
