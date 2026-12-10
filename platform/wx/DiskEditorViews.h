#pragma once

inline void DiskEditorFrame::createPaneMenu(wxMenuBar *bar) {
    auto *menu = new wxMenu;
    auto action = [&](const char *label,const std::function<void()> &run) {
        const int id = wxWindow::NewControlId(); menu->Append(id,DiskEditorUI::wide(label));
        Bind(wxEVT_MENU,[this,run](wxCommandEvent &) { if (!busy() && !shutdownPrepared_) run(); },id);
    };
    action("单视图",[this] { setDual(false); });
    action("左右分栏",[this] { setDual(true,false); });
    action("上下分栏",[this] { setDual(true,true); });
    menu->AppendSeparator();
    action("切换到主视图",[this] { activatePane(false); });
    action("切换到副视图",[this] { activatePane(true); });
    action("开启/停止日志跟随",[this] { setFollowing(!following_); });
    bar->Append(menu,"视图");
    createSyntaxMenu(bar);
}

inline void DiskEditorFrame::swapPane() {
    if (pageReady_) {
        if (!hex_ && multiSelections_.empty()) {
            const auto current = globalSelections();
            if (current.ranges.size() > 1 || current.rectangular() || current.virtualSpace()) {
                multiSelections_ = current; multiVersion_ = document_->version();
            }
        }
        const auto a = selectionAnchor(),c = selectionCaret();
        anchor_ = a; caret_ = c; selectionValid_ = true;
        visibleAnchor_ = editor_->send(SCI_GETANCHOR); visibleCaret_ = editor_->send(SCI_GETCURRENTPOS);
    }
    std::swap(page_,otherPane_.page); std::swap(pageLocation_,otherPane_.location);
    std::swap(layout_,otherPane_.layout); std::swap(layoutProjection_,otherPane_.layoutProjection);
    std::swap(pageVersion_,otherPane_.version); std::swap(hex_,otherPane_.hex);
    std::swap(pageReady_,otherPane_.ready); std::swap(selectionValid_,otherPane_.selection);
    std::swap(anchor_,otherPane_.anchor); std::swap(caret_,otherPane_.caret);
    std::swap(nativeSearchAnchor_,otherPane_.nativeSearchAnchor);
    std::swap(visibleAnchor_,otherPane_.visibleAnchor); std::swap(visibleCaret_,otherPane_.visibleCaret);
    std::swap(expanded_,otherPane_.expanded); std::swap(dirtySince_,otherPane_.dirtySince);
    std::swap(draftChanges_,otherPane_.draftChanges); std::swap(draftChangeError_,otherPane_.draftChangeError);
    std::swap(hiddenSyntax_,otherPane_.hiddenSyntax);
    collapsedSyntax_.swap(otherPane_.collapsedSyntax);
    std::swap(displayPreference_,otherPane_.displayPreference);
    std::swap(multiSelections_,otherPane_.multiSelections);
    std::swap(multiVersion_,otherPane_.multiVersion);
    std::swap(nativeSelectionProjection_,otherPane_.nativeSelectionProjection);
    std::swap(lastLoadedHex_,otherPane_.lastLoadedHex);
    editor_ = editor_ == views_->primary() ? views_->secondary() : views_->primary();
    views_->selectView(editor_);
    mode_->SetSelection(hex_ ? 1 : 0);
}

inline void DiskEditorFrame::loadPanePosition(const PagedViewState &position,const std::function<void()> &finish) {
    hex_ = position.hex; mode_->SetSelection(hex_ ? 1 : 0);
    auto complete = [this,position,finish] {
        if (pageReady_) {
            loadingPage_ = true;
            if (position.details) {
                editor_->send(SCI_SETVIRTUALSPACEOPTIONS,position.virtualSpace);
                editor_->send(SCI_SETMULTIPASTE,position.multiPaste);
                editor_->send(SCI_SETADDITIONALSELECTIONTYPING,position.multipleTyping);
                editor_->send(SCI_SETWRAPMODE,position.wrap); editor_->send(SCI_SETZOOM,position.zoom);
                editor_->send(SCI_SETBIDIRECTIONAL,position.direction);
            }
            anchor_ = std::clamp(position.anchor,hex_ ? uint64_t(0) : document_->contentStart(),document_->size());
            caret_ = std::clamp(position.caret,hex_ ? uint64_t(0) : document_->contentStart(),document_->size());
            selectionValid_ = true; renderSelection();
            if (position.details) {
                multiSelections_ = {};
                if (!hex_ && !position.selections.empty()) {
                    multiSelections_ = position.selections; multiVersion_ = document_->version();
                    for (auto &range : multiSelections_.ranges) {
                        range.anchor = std::clamp(range.anchor,document_->contentStart(),document_->size());
                        range.caret = std::clamp(range.caret,document_->contentStart(),document_->size());
                    }
                    anchor_ = multiSelections_.ranges[multiSelections_.main].anchor;
                    caret_ = multiSelections_.ranges[multiSelections_.main].caret;
                    renderSelection();
                }
                collapsedSyntax_.clear();
                if (syntaxCurrent() && !hex_) {
                    for (const auto &fold : position.folds) collapsedSyntax_[fold.line] = {fold.begin,fold.end};
                    hiddenSyntax_ = position.hidden;
                    renderSyntax();
                }
            }
            editor_->send(SCI_SETFIRSTVISIBLELINE,position.firstLine);
            editor_->send(SCI_SETXOFFSET,position.xOffset);
            loadingPage_ = false;
        }
        if (finish) finish();
    };
    loadPage(position.begin,complete,[this,finish] {
        // Do not retry a failed inactive page on every timer tick.
        pageVersion_ = document_->version();
        if (finish) finish();
    });
}

inline PagedSession DiskEditorFrame::sessionState(bool snapshot) const {
    if (busy_ || refreshingViews_) {
        auto state = stableSession_;
        if (!snapshot) state.recovery.clear();
        return state;
    }
    PagedSession state;
    state.path = document_ ? document_->path() : recoveryInput_ ? std::string() : input_;
    state.bufferName = bufferName_; state.tabRenamed = tabRenamed_;
    state.encoding = document_ ? document_->encoding() : "UTF-8";
    state.originalCharset = document_ && document_->originalCharset();
    if (snapshot && document_) state.recovery = document_->manifest();
    state.dual = views_->dual(); state.horizontal = views_->horizontal();
    state.map = mapShown(); state.syncScroll = sync_.vertical; state.synchronization = sync_; state.following = following_;
    state.pinned = pinned_; state.tabColor = tabColor_; state.readOnly = readOnly_; state.autoComplete = autoComplete_;
    state.secondary = editor_ == views_->secondary();
    state.bookmarks = bookmarks_;
    state.modified = hasUnsavedChanges();
    state.hasSyntax = document_ && !document_->binary() && (syntaxConfiguration_.lexer != "null" || syntax_);
    state.syntax = syntaxConfiguration_;
    const auto active = state.secondary ? 1 : 0;
    state.views[active] = {page_.begin,pageReady_ ? selectionAnchor() : 0,pageReady_ ? selectionCaret() : 0,
        static_cast<int>(editor_->send(SCI_GETFIRSTVISIBLELINE)),static_cast<int>(editor_->send(SCI_GETXOFFSET)),hex_};
    auto *other = state.secondary ? views_->primary() : views_->secondary();
    state.views[1-active] = {otherPane_.page.begin,otherPane_.anchor,otherPane_.caret,
        static_cast<int>(other->send(SCI_GETFIRSTVISIBLELINE)),static_cast<int>(other->send(SCI_GETXOFFSET)),otherPane_.hex};
    for (auto &view : state.views) view.details = true;
    for (size_t n = 0;n < 2;++n) {
        auto *control = n ? views_->secondary() : views_->primary();
        auto &view = state.views[n];
        view.virtualSpace = static_cast<int>(control->send(SCI_GETVIRTUALSPACEOPTIONS));
        view.multiPaste = static_cast<int>(control->send(SCI_GETMULTIPASTE));
        view.multipleTyping = control->send(SCI_GETADDITIONALSELECTIONTYPING);
        view.wrap = static_cast<int>(control->send(SCI_GETWRAPMODE)); view.zoom = static_cast<int>(control->send(SCI_GETZOOM));
        view.direction = static_cast<int>(control->send(SCI_GETBIDIRECTIONAL));
    }
    if (document_ && pageReady_ && !hex_) state.views[active].selections = globalSelections();
    if (document_ && otherPane_.ready && !otherPane_.hex) state.views[1-active].selections = otherPane_.multiSelections;
    if (syntaxCurrent()) {
        if (!hex_) state.views[active].hidden = hiddenSyntax_;
        if (!otherPane_.hex && !syntaxDraft_) state.views[1-active].hidden = otherPane_.hiddenSyntax;
        if (!hex_) for (const auto &fold : collapsedSyntax_) state.views[active].folds.push_back({fold.first,fold.second.begin,fold.second.end});
        if (!otherPane_.hex && !syntaxDraft_) for (const auto &fold : otherPane_.collapsedSyntax) state.views[1-active].folds.push_back({fold.first,fold.second.begin,fold.second.end});
    }
    return state;
}

inline void DiskEditorFrame::activatePane(bool secondary) {
    auto *target = secondary ? views_->secondary() : views_->primary();
    if (target == editor_) return;
    // Inactive-page refresh temporarily borrows editor_ but does not own focus.
    if (refreshingViews_) return;
    // Keep focus and the semantic page together until the outgoing draft is durable.
    editor_->SetFocus();
    if (busy() || shutdownPrepared_ || (secondary && !views_->dual())) return;
    if (secondary && !otherPane_.ready && otherPane_.version.empty()) {
        otherPane_.hex = hex_; otherPane_.page.begin = page_.begin;
        otherPane_.anchor = selectionAnchor(); otherPane_.caret = selectionCaret();
    }
    applyPage([this,target] {
        swapPane();
        auto ready = [this,target] { enable(true); target->SetFocus(); };
        if (!pageReady_ || pageVersion_ != document_->version()) {
            PagedViewState position{page_.begin,anchor_,caret_,
                static_cast<int>(editor_->send(SCI_GETFIRSTVISIBLELINE)),static_cast<int>(editor_->send(SCI_GETXOFFSET)),hex_};
            loadPanePosition(position,ready);
        } else { renderMarks(); ready(); }
    });
}

inline void DiskEditorFrame::setDual(bool enabled,bool horizontal) {
    if (busy() || !document_) return;
    applyPage([this,enabled,horizontal] {
        syncedByte_ = UINT64_MAX;
        if (!enabled && editor_ == views_->secondary()) {
            swapPane();
            views_->setDual(false);
            PagedViewState position{page_.begin,anchor_,caret_,
                static_cast<int>(editor_->send(SCI_GETFIRSTVISIBLELINE)),static_cast<int>(editor_->send(SCI_GETXOFFSET)),hex_};
            loadPanePosition(position,[this] { enable(true); editor_->SetFocus(); });
        } else {
            if (enabled && otherPane_.version.empty()) {
                otherPane_.hex = hex_; otherPane_.page.begin = page_.begin;
                otherPane_.anchor = selectionAnchor(); otherPane_.caret = selectionCaret();
            }
            views_->setDual(enabled,horizontal);
            refreshOtherPane();
        }
    });
}

inline void DiskEditorFrame::refreshOtherPane() {
    if (busy_ || playing_ || shutdownPrepared_ || refreshingViews_ || !document_ || !views_->dual() || pageDirty() ||
        otherPane_.version == document_->version()) return;
    const auto state = sessionState();
    stableSession_ = state;
    refreshingViews_ = true;
    swapPane();
    const auto index = editor_ == views_->secondary() ? 1 : 0;
    loadPanePosition(state.views[index],[this] {
        const bool focused = views_->primary()->HasFocus() || views_->secondary()->HasFocus();
        swapPane(); refreshingViews_ = false; enable(true);
        if (focused) editor_->SetFocus();
    });
}

inline void DiskEditorFrame::restoreSession(const PagedSession &state) {
    bufferName_ = state.bufferName; tabRenamed_ = state.tabRenamed;
    if (busy_ || !document_) {
        stableSession_ = state; pendingSession_ = std::make_unique<PagedSession>(state); return;
    }
    applyPage([this,state] {
        if (following_) setFollowing(false);
        auto restore = [this,state] {
            if (!error_.empty()) return;
            stableSession_ = state;
            pinned_ = state.pinned; tabColor_ = state.tabColor; readOnly_ = state.readOnly; autoComplete_ = state.autoComplete;
            updateTitle();
            bookmarks_ = state.bookmarks; bookmarkSnapshot_.reset(); bookmarkVersion_.clear(); bookmarkDraft_ = false;
            bookmarks_.setRangeLimit(limits_.bookmarkRanges);
            refreshingViews_ = true;
            if (editor_ != views_->primary()) swapPane();
            views_->setDual(state.dual,state.horizontal);
            setMap(state.map); sync_ = state.synchronization;
            if (state.syncScroll && !sync_.vertical && !sync_.horizontal) sync_.vertical = sync_.horizontal = true;
            views_->setSynchronization(false,false,sync_.zoom);
            loadPanePosition(state.views[0],[this,state] {
                if (!state.dual) {
                    refreshingViews_ = false; enable(true);
                    if (state.following) setFollowing(true,false);
                    return;
                }
                swapPane();
                loadPanePosition(state.views[1],[this,state] {
                    if (!state.secondary) swapPane();
                    refreshingViews_ = false; enable(true); editor_->SetFocus();
                    if (state.following) setFollowing(true,false);
                });
            });
        };
        auto syntaxThenRestore = [this,state,restore] {
            if (state.preparedSyntax) {
                syntax_ = state.preparedSyntax; syntaxVersion_ = document_->version(); syntaxConfiguration_ = state.syntax;
                applyViewPreferences();
                syntaxDraft_ = false;
                restore();
            } else if (state.hasSyntax) {
                hex_ = false;
                rebuildSyntax(state.syntax,[restore](bool) { restore(); });
            } else restore();
        };
        // Recovery manifests may be newer than the periodic UI checkpoint.
        // Their encoding belongs to the actual recovered bytes.
        if (input_ != state.recovery && !state.encoding.empty() &&
            !(state.originalCharset && document_->contentStart()) &&
            (state.encoding != document_->encoding() || state.originalCharset != document_->originalCharset()))
            start([this,state] { document_->reinterpretEncoding(state.encoding,progress_,error_,state.originalCharset); },syntaxThenRestore);
        else syntaxThenRestore();
    });
}

inline void DiskEditorFrame::prepareShutdown(const std::function<void(bool)> &finish) {
    shutdownPrepared_ = false;
    if (busy_ || playing_) {
        SetStatusText("请等待或取消当前后台任务后再退出。"); finish(false); return;
    }
    if (!hasUnsavedChanges()) { shutdownPrepared_ = true; enable(false); finish(true); return; }
    const auto answer = askNativeDocumentSave(this,application_ ? application_->settings() : EditorSettings{},
        path().empty() ? bufferName() : path());
    if (answer != wxID_YES && answer != wxID_NO) { finish(false); return; }
    if (answer == wxID_NO) { shutdownPrepared_ = true; enable(false); finish(true); return; }
    applyPage([this,finish] {
        const auto target = document_->path(); const bool backup = backup_->GetValue();
        const auto settings = application_ ? application_->settings() : EditorSettings{};
        start([this,target,backup,settings] {
            std::string backupPath;
            if (backup && !backupFilePath(target,settings,backupPath,error_)) return;
            document_->save(target,progress_,error_,backup && settings.backupMode != 0,backupPath);
        },[this,finish] {
            shutdownPrepared_ = error_.empty();
            if (shutdownPrepared_) { input_ = document_->path(); observeExternalSource(); updateTitle(); }
            enable(!shutdownPrepared_);
            finish(shutdownPrepared_);
        });
    },[finish] { finish(false); });
}
