#pragma once

inline void DiskEditorFrame::followTail(const std::function<void()> &finish) {
    const auto end = document_->size();
    const auto begin = end > pageSize()/2 ? end-pageSize()/2 : document_->contentStart();
    loadPage(begin,[this,finish] {
        setSelection(document_->size(),document_->size());
        editor_->send(SCI_SCROLLCARET); updateVirtualViewport();
        if (finish) finish();
    });
}

inline void DiskEditorFrame::setFollowing(bool enabled,bool moveToEnd) {
    if (busy_ || !document_ || shutdownPrepared_ || playing_) return;
    if (!enabled) {
        document_->stopFollow(); following_ = followPending_ = false; observeExternalSource(); enable(true);
        SetStatusText("已停止日志跟随。"); updateTitle(); return;
    }
    if (following_) return;
    if (hasUnsavedChanges() || recording_) { SetStatusText("请先保存修改并停止宏录制，再开启日志跟随。"); return; }
    start([this] { document_->beginFollow(progress_,error_); },[this,moveToEnd] {
        following_ = document_->following(); enable(true);
        if (!following_) return;
        lastFollow_ = {};
        updateTitle();
        if (moveToEnd) followTail();
        else SetStatusText("日志跟随已开启，文档只读。");
    });
}

inline void DiskEditorFrame::pollFollowing(bool force) {
    if (!following_ || busy() || refreshingViews_ || shutdownPrepared_ || !document_ || !pageReady_) return;
    const auto now = std::chrono::steady_clock::now();
    if (!force && !followPending_ && now-lastFollow_ < std::chrono::milliseconds(500)) return;
    lastFollow_ = now;
    const auto state = sessionState();
    const auto active = state.secondary ? 1 : 0;
    const bool tail = page_.end == document_->size() && selectionCaret() == document_->size() &&
        editor_->send(SCI_GETFIRSTVISIBLELINE)+editor_->send(SCI_LINESONSCREEN) >=
        editor_->send(SCI_VISIBLEFROMDOCLINE,editor_->send(SCI_GETLINECOUNT)-1);
    const auto version = document_->version();
    auto update = std::make_shared<FollowUpdate>();
    start([this,update] {
        document_->pollFollow(*update,progress_,error_);
    },[this,update,state,active,tail,version] {
        followPending_ = update->pending;
        if (!error_.empty() || progress_.cancel) {
            following_ = followPending_ = false; document_->stopFollow(); enable(true); updateTitle();
            if (error_.empty()) SetStatusText("日志跟随已取消。");
        }
        // Publication can precede a late cancellation; still retire the old projection.
        if (document_->version() == version) return;
        observeExternalSource();
        marks_.clear(); searchResult_ = {};
        bookmarkSnapshot_.reset(); bookmarkDraft_ = false; bookmarkVersion_.clear();
        const auto lastPage = document_->size() > pageSize()/2 ? document_->size()-pageSize()/2 : document_->contentStart();
        if (update->reset) {
            bookmarks_.clear(); collapsedSyntax_.clear(); otherPane_.collapsedSyntax.clear();
            otherPane_.page.begin = std::min(otherPane_.page.begin,lastPage);
            otherPane_.multiSelections = {};
        }
        auto ready = [this] {
            enable(true);
            if (following_) SetStatusText("日志跟随中 · "+DiskEditorUI::wide(std::to_string(document_->size()))+" 字节 · 只读");
        };
        if (tail) followTail(ready);
        else {
            auto view = state.views[active];
            // A shortened replacement must show its last content, not an empty
            // projection starting at EOF when the reader was farther into the old file.
            view.begin = std::min(view.begin,update->reset ? lastPage : document_->size());
            if (update->reset) { view.selections = {}; view.folds.clear(); }
            loadPanePosition(view,ready);
        }
    },true);
}
