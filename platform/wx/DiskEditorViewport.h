#pragma once

inline bool DiskEditorFrame::layoutCurrent(EditorBridge *view) const {
    const auto &layout = view == editor_ ? layout_ : otherPane_.layout;
    if (!layout || !document_ || layout->version != document_->version() ||
        layout->syntax() != (syntaxCurrent() ? syntax_ : std::shared_ptr<DiskSyntax>{})) return false;
    NSLayoutStamp stamp;
    const auto &location = view == editor_ ? pageLocation_ : otherPane_.location;
    view->send(NS_SCI_GETLAYOUTSTAMP,location.line ? location.line-1 : 0,reinterpret_cast<intptr_t>(&stamp));
    return stamp == layout->stamp;
}
inline void DiskEditorFrame::ensureLayout(const std::function<void()> &finish) {
    if (busy_ || !document_) return;
    if (hex_ || !editor_->send(SCI_GETWRAPMODE) || layoutCurrent(editor_)) { finish(); return; }
    updateMargins();
    NSLayoutStamp stamp; NSNativeLayoutPtr native;
    const auto lineOffset = pageLocation_.line ? pageLocation_.line-1 : 0;
    editor_->send(NS_SCI_GETLAYOUTSTAMP,lineOffset,reinterpret_cast<intptr_t>(&stamp));
    editor_->send(NS_SCI_CAPTURELAYOUT,lineOffset,reinterpret_cast<intptr_t>(&native));
    const auto syntax = syntaxCurrent() ? syntax_ : std::shared_ptr<DiskSyntax>{};
    const auto version = document_->version();
    const auto limits = limits_;
    const auto previous = layout_ ? layout_->source() : std::shared_ptr<const StreamArtifacts::PrintSnapshot>{};
    auto result = std::make_shared<std::shared_ptr<DiskLayout>>();
    start([this,native,syntax,version,limits,previous,result,stamp] {
        const auto source = syntax ? syntax->source() : StreamArtifacts::PrintSnapshot::create(*document_,false,progress_,error_,previous);
        if (!source) return;
        *result = DiskLayout::create(source,syntax,native,limits,progress_,error_);
        if (*result) { (*result)->stamp = stamp; (*result)->version = version; }
    },[this,result,finish] {
        if (!*result) return;
        layout_ = *result;
        finish();
    });
}
inline uint64_t DiskEditorFrame::layoutRow(EditorBridge *view) const {
    const bool current = view == editor_;
    const auto &layout = current ? layout_ : otherPane_.layout;
    const auto &page = current ? page_ : otherPane_.page;
    const auto &location = current ? pageLocation_ : otherPane_.location;
    const auto visible = std::max<intptr_t>(0,view->send(SCI_GETFIRSTVISIBLELINE));
    const auto localLine = std::max<intptr_t>(0,view->send(SCI_DOCLINEFROMVISIBLE,visible));
    const auto subline = std::max<intptr_t>(0,visible-view->send(SCI_VISIBLEFROMDOCLINE,localLine));
    if (layout && view->send(SCI_GETWRAPMODE)) {
        uint64_t utf8 = 0,row = 0; DiskDocument::Progress progress; std::string error;
        if (layout->source()->utf8Position(page.begin,utf8,progress,error) &&
            layout->rowFromPosition(utf8+view->send(SCI_POSITIONFROMLINE,localLine),row,error))
            return row+subline;
    }
    return (location.line ? location.line-1 : 0)+localLine+subline;
}
inline uint64_t DiskEditorFrame::visibleToLayoutRow(EditorBridge *view,uint64_t row) const {
    const auto &layout = view == editor_ ? layout_ : otherPane_.layout;
    for (const auto &range : hiddenLineIntervals(view)) {
        uint64_t first = range.first,last = range.second; std::string error;
        if (layout && view->send(SCI_GETWRAPMODE)) {
            if (!layout->rowOfLine(range.first,first,error) || !layout->rowOfLine(range.second,last,error)) continue;
        }
        if (row >= first) row += last-first;
    }
    return row;
}

inline std::vector<std::pair<uint64_t,uint64_t>> DiskEditorFrame::hiddenLineIntervals(EditorBridge *view) const {
    std::vector<std::pair<uint64_t,uint64_t>> result;
    if (!syntaxCurrent()) return result;
    const auto &folds = view == editor_ ? collapsedSyntax_ : otherPane_.collapsedSyntax;
    const auto &hidden = view == editor_ ? hiddenSyntax_ : otherPane_.hiddenSyntax;
    std::string error;
    auto add = [&](uint64_t begin,uint64_t end) {
        uint64_t first = 0,last = 0;
        if (syntax_->lineFromPosition(begin,first,error) && syntax_->lineFromPosition(end,last,error) && last > first)
            result.emplace_back(first,last);
    };
    for (const auto &fold : folds) add(fold.second.begin,fold.second.end);
    for (const auto &range : hidden) add(range.begin,range.end);
    std::sort(result.begin(),result.end());
    std::vector<std::pair<uint64_t,uint64_t>> merged;
    for (const auto &r : result) {
        if (!merged.empty() && r.first <= merged.back().second) merged.back().second = std::max(merged.back().second,r.second);
        else merged.push_back(r);
    }
    return merged;
}
inline intptr_t DiskEditorFrame::visibleViewportLine(EditorBridge *view) const {
    const bool current = view == editor_;
    uint64_t row = layoutRow(view);
    const auto &layout = current ? layout_ : otherPane_.layout;
    uint64_t removed = 0;
    for (const auto &r : hiddenLineIntervals(view)) {
        uint64_t first = r.first,last = r.second; std::string error;
        if (layout && view->send(SCI_GETWRAPMODE)) {
            if (!layout->rowOfLine(r.first,first,error) || !layout->rowOfLine(r.second,last,error)) continue;
        }
        if (first < row) removed += std::min<uint64_t>(row,last)-first;
    }
    row -= removed;
    return static_cast<intptr_t>(row);
}
inline void DiskEditorFrame::setSynchronization(bool vertical,bool horizontal,bool zoom) {
    if (vertical && !sync_.vertical)
        sync_.lineDelta = visibleViewportLine(views_->primary())-visibleViewportLine(views_->secondary());
    const auto sender = [](EditorBridge *v) -> ViewSyncSend {
        return [v](unsigned m,uintptr_t w,intptr_t l) { return v->send(m,w,l); };
    };
    if (horizontal && !sync_.horizontal)
        sync_.columnDelta = viewColumn(sender(views_->primary()))-viewColumn(sender(views_->secondary()));
    sync_.vertical = vertical; sync_.horizontal = horizontal; sync_.zoom = zoom;
    views_->setSynchronization(false,false,zoom);
    syncedByte_ = UINT64_MAX; syncedLine_ = -1; syncedX_ = -1;
}
inline void DiskEditorFrame::synchronizeViewport(EditorBridge *view,intptr_t line,intptr_t x) {
    if (shutdownPrepared_ || !document_) return;
    if (busy_ || refreshingViews_ || pageDirty()) {
        pendingSync_ = std::make_unique<SyncViewportRequest>(SyncViewportRequest{view,line,x});
        if (!busy_ && !refreshingViews_ && pageDirty()) applyPage([] {},[this] { pendingSync_.reset(); });
        return;
    }
    if (line < 0) { view->send(SCI_SETXOFFSET,x); return; }
    const bool swapped = view != editor_;
    if (swapped) swapPane();
    if (!hex_ && editor_->send(SCI_GETWRAPMODE) && !layoutCurrent(editor_)) {
        ensureLayout([this,line,x,swapped] {
            auto *view = editor_; if (swapped) swapPane(); synchronizeViewport(view,line,x);
        }); return;
    }
    const uint64_t row = visibleToLayoutRow(editor_,static_cast<uint64_t>(line));
    const bool wrapped = !hex_ && editor_->send(SCI_GETWRAPMODE) && layout_;
    scrolling_ = refreshingViews_ = true;
    auto target = std::make_shared<DiskDocument::Location>();
    start([this,row,target,wrapped] {
        if (wrapped) {
            uint64_t utf8 = 0;
            if (layout_->rowAt(row,utf8,error_)) layout_->source()->sourcePosition(utf8,target->byte,progress_,error_);
        } else if (hex_ || document_->lineCount() <= 1) target->byte = std::min(row*(hex_ ? 16 : 1),document_->size());
        else document_->linePosition(std::min<uint64_t>(row+1,document_->lineCount()),1,*target,progress_,error_);
    },[this,target,x,swapped] {
        auto finish = [this,x,swapped] {
            if (error_.empty()) editor_->send(SCI_SETXOFFSET,x);
            if (swapped) swapPane();
            scrolling_ = refreshingViews_ = false; enable(true); updateVirtualViewport();
        };
        if (error_.empty()) scrollToByte(target->byte,finish);
        else finish();
    },true);
}

inline uint64_t DiskEditorFrame::viewportByte() const {
    if (!pageReady_) return page_.begin;
    if (!hex_ && layout_ && editor_->send(SCI_GETWRAPMODE)) {
        uint64_t utf8 = 0,raw = 0; DiskDocument::Progress progress; std::string error;
        if (layout_->rowAt(layoutRow(editor_),utf8,error) &&
            layout_->source()->sourcePosition(utf8,raw,progress,error)) return raw;
    }
    const auto line = std::max<intptr_t>(0,editor_->send(SCI_DOCLINEFROMVISIBLE,editor_->send(SCI_GETFIRSTVISIBLELINE)));
    if (hex_) return std::min(page_.end,page_.begin+static_cast<uint64_t>(line)*16);
    return rawPosition(std::max<intptr_t>(0,editor_->send(SCI_POSITIONFROMLINE,line)));
}

inline uint64_t DiskEditorFrame::viewportRow() const {
    if (!document_ || !pageReady_) return 0;
    if (!hex_ && editor_->send(SCI_GETWRAPMODE) && layout_) return layoutRow(editor_);
    if (hex_ || document_->lineCount() <= 1) return viewportByte();
    return pageLocation_.line-1+std::max<intptr_t>(0,editor_->send(SCI_DOCLINEFROMVISIBLE,editor_->send(SCI_GETFIRSTVISIBLELINE)));
}

inline void DiskEditorFrame::bindVirtualScroll() {
    for (bool secondary : {false,true}) {
        auto *bar = views_->globalScrollbar(secondary);
        auto handle = [this,secondary,bar](wxScrollEvent &e) {
            if (shutdownPrepared_) return;
            if ((editor_ == views_->secondary()) != secondary) {
                activatePane(secondary);
                if ((editor_ == views_->secondary()) != secondary) return;
            }
            if (!document_ || busy_) {
                // Thumb drags can finish while the previous projection is loading.
                const auto range = std::max(1,bar->GetRange()-bar->GetThumbSize());
                pendingScroll_ = std::make_unique<uint64_t>(static_cast<uint64_t>(
                    static_cast<long double>(std::clamp(e.GetPosition(),0,range))*(virtualTotal_-1)/range));
                return;
            }
            const auto type = e.GetEventType();
            if (type == wxEVT_SCROLL_THUMBRELEASE) return;
            const auto top = hex_ || (!editor_->send(SCI_GETWRAPMODE) && document_->lineCount() <= 1) ?
                viewportRow() : static_cast<uint64_t>(visibleViewportLine(editor_));
            const uint64_t unit = hex_ ? 16 : !editor_->send(SCI_GETWRAPMODE) && document_->lineCount() <= 1 ? 256 : 1;
            const uint64_t page = unit*std::max<intptr_t>(1,editor_->send(SCI_LINESONSCREEN)-1);
            if (type == wxEVT_SCROLL_LINEUP || type == wxEVT_SCROLL_PAGEUP) {
                const auto step = type == wxEVT_SCROLL_LINEUP ? unit : page; scrollTo(top > step ? top-step : 0);
            } else if (type == wxEVT_SCROLL_LINEDOWN || type == wxEVT_SCROLL_PAGEDOWN)
                scrollTo(std::min(virtualTotal_-1,top+(type == wxEVT_SCROLL_LINEDOWN ? unit : page)));
            else if (type == wxEVT_SCROLL_TOP) scrollTo(0);
            else if (type == wxEVT_SCROLL_BOTTOM) scrollTo(virtualTotal_-1);
            else {
                const auto range = std::max(1,bar->GetRange()-bar->GetThumbSize());
                scrollTo(static_cast<uint64_t>(static_cast<long double>(std::clamp(e.GetPosition(),0,range))*(virtualTotal_-1)/range));
            }
        };
        bar->Bind(wxEVT_SCROLL_TOP,handle); bar->Bind(wxEVT_SCROLL_BOTTOM,handle);
        bar->Bind(wxEVT_SCROLL_LINEUP,handle); bar->Bind(wxEVT_SCROLL_LINEDOWN,handle);
        bar->Bind(wxEVT_SCROLL_PAGEUP,handle); bar->Bind(wxEVT_SCROLL_PAGEDOWN,handle);
        bar->Bind(wxEVT_SCROLL_THUMBTRACK,handle); bar->Bind(wxEVT_SCROLL_THUMBRELEASE,handle);
    }
}

inline void DiskEditorFrame::updateVirtualViewport() {
    if (busy_ || !document_ || !pageReady_) return;
    const bool wrapped = !hex_ && editor_->send(SCI_GETWRAPMODE) && layout_;
    const bool bytes = hex_ || (!wrapped && document_->lineCount() <= 1);
    virtualTotal_ = std::max<uint64_t>(1,wrapped ? layout_->rowCount() : bytes ? document_->size() : document_->lineCount());
    if (!bytes) for (const auto &range : hiddenLineIntervals(editor_)) {
        uint64_t first = range.first,last = range.second; std::string error;
        if (wrapped && (!layout_->rowOfLine(first,first,error) || !layout_->rowOfLine(last,last,error))) continue;
        virtualTotal_ -= std::min(virtualTotal_-1,last-first);
    }
    const auto top = std::min<uint64_t>(bytes ? viewportRow() : visibleViewportLine(editor_),virtualTotal_-1);
    const auto count = std::max<intptr_t>(1,editor_->send(SCI_LINESONSCREEN));
    const uint64_t visible = bytes ? std::min<uint64_t>(pageSize(),count*(hex_ ? 16 : 80)) : count;
    const int range = static_cast<int>(std::min<uint64_t>(1000000000,virtualTotal_));
    const int thumb = std::clamp(static_cast<int>(static_cast<long double>(visible)*range/virtualTotal_),1,range);
    const int position = virtualTotal_ == 1 ? 0 :
        static_cast<int>(static_cast<long double>(top)*(range-thumb)/(virtualTotal_-1));
    views_->globalScrollbar(editor_ == views_->secondary())->SetScrollbar(position,thumb,range,std::max(1,thumb));
    overview_->viewport(double(top)/virtualTotal_,double(std::min(virtualTotal_,top+visible))/virtualTotal_);
}

inline void DiskEditorFrame::scrollTo(uint64_t row) {
    if (shutdownPrepared_) return;
    if (busy_ || playing_ || refreshingViews_) { pendingScroll_ = std::make_unique<uint64_t>(row); return; }
    if (!document_) return;
    applyPage([this,row] {
        if (!hex_ && editor_->send(SCI_GETWRAPMODE) && !layoutCurrent(editor_)) {
            ensureLayout([this,row] { scrollTo(row); }); return;
        }
        const bool wrapped = !hex_ && editor_->send(SCI_GETWRAPMODE) && layout_;
        const bool bytes = hex_ || (!wrapped && document_->lineCount() <= 1);
        auto target = std::make_shared<DiskDocument::Location>();
        const auto targetRow = bytes ? row : visibleToLayoutRow(editor_,row);
        start([this,row,targetRow,bytes,wrapped,target] {
            if (wrapped) {
                uint64_t utf8 = 0;
                if (layout_->rowAt(targetRow,utf8,error_)) layout_->source()->sourcePosition(utf8,target->byte,progress_,error_);
            } else if (bytes) target->byte = std::min(row,document_->size());
            else document_->linePosition(targetRow+1,1,*target,progress_,error_);
        },[this,target] { if (error_.empty()) scrollToByte(target->byte); });
    });
}

inline void DiskEditorFrame::scrollToByte(uint64_t byte,const std::function<void()> &finish) {
    const auto anchor = selectionAnchor(),caret = selectionCaret();
    const auto selections = globalSelections();
    const auto x = editor_->send(SCI_GETXOFFSET);
    auto restore = [this,anchor,caret,selections,x,finish] {
        if (error_.empty() && pageReady_) {
            loadingPage_ = true;
            if (!hex_ && !selections.empty()) {
                multiSelections_ = selections; multiVersion_ = document_->version();
            }
            anchor_ = anchor; caret_ = caret; selectionValid_ = true; renderSelection();
            editor_->send(SCI_SETFIRSTVISIBLELINE,0); editor_->send(SCI_SETXOFFSET,x);
            loadingPage_ = false;
            updateVirtualViewport();
        }
        if (finish) finish();
    };
    // Reuse the current projection when it covers the complete next viewport.
    if (pageReady_ && byte >= page_.begin && byte < page_.end) {
        const auto local = hex_ ? static_cast<intptr_t>((byte-page_.begin)/16*48) : localPosition(byte);
        const auto line = editor_->send(SCI_LINEFROMPOSITION,local);
        // Scintilla changes wrap mode before rebuilding its display-line
        // heights. Resolve them before converting the requested document line.
        editor_->send(SCI_ENSUREVISIBLE,line);
        const auto display = editor_->send(SCI_VISIBLEFROMDOCLINE,line);
        auto targetDisplay = display;
        if (!hex_ && layout_ && editor_->send(SCI_GETWRAPMODE)) {
            uint64_t utf8 = 0,start = 0,a = 0,b = 0; DiskDocument::Progress progress; std::string error;
            if (layout_->source()->utf8Position(byte,utf8,progress,error) &&
                layout_->source()->utf8Position(page_.begin,start,progress,error) &&
                layout_->rowFromPosition(utf8,a,error) &&
                layout_->rowFromPosition(start+editor_->send(SCI_POSITIONFROMLINE,line),b,error))
                targetDisplay += a-b;
        }
        const auto end = editor_->send(SCI_VISIBLEFROMDOCLINE,std::max<intptr_t>(0,editor_->send(SCI_GETLINECOUNT)-1));
        if (page_.end == document_->size() || display+editor_->send(SCI_LINESONSCREEN)+2 < end) {
            editor_->send(SCI_SETFIRSTVISIBLELINE,targetDisplay); updateVirtualViewport();
            if (finish) finish();
            return;
        }
    }
    loadPage(byte,restore,[finish] { if (finish) finish(); });
}

inline void DiskEditorFrame::refreshVirtualViews() {
    if (busy_ || scrolling_ || refreshingViews_ || shutdownPrepared_ || !document_ || !pageReady_) return;
    if (!hex_ && !pageDirty() && editor_->send(SCI_GETWRAPMODE) && !layoutCurrent(editor_)) {
        const auto byte = viewportByte();
        const auto selection = globalSelections();
        const bool multiple = !multiSelections_.empty() || selection.ranges.size() > 1 ||
            selection.rectangular() || selection.virtualSpace();
        const auto x = editor_->send(SCI_GETXOFFSET);
        ensureLayout([this,byte,selection,multiple,x] {
            loadPage(byte,[this,selection,multiple,x] {
                if (!selection.empty()) {
                    loadingPage_ = true;
                    multiSelections_ = multiple ? selection : DiskSelections{};
                    multiVersion_ = document_->version();
                    anchor_ = selection.ranges[selection.main].anchor;
                    caret_ = selection.ranges[selection.main].caret;
                    selectionValid_ = true; renderSelection();
                    editor_->send(SCI_SETFIRSTVISIBLELINE,0); editor_->send(SCI_SETXOFFSET,x);
                    loadingPage_ = false;
                }
            });
        }); return;
    }
    updateVirtualViewport();
    if (pageDirty()) return;
    const auto byte = viewportByte();
    const auto x = static_cast<int>(editor_->send(SCI_GETXOFFSET));
    const auto line = visibleViewportLine(editor_);
    if ((sync_.vertical || sync_.horizontal) && views_->dual() && !views_->externalSecondary() &&
        ((sync_.vertical && syncedLine_ != line) || (sync_.horizontal && syncedX_ != x))) {
        syncedByte_ = byte; syncedX_ = x;
        syncedLine_ = line;
        auto *other = editor_ == views_->primary() ? views_->secondary() : views_->primary();
        const auto from = [this](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); };
        const auto to = [other](unsigned m,uintptr_t w,intptr_t l) { return other->send(m,w,l); };
        synchronizeViewport(other,sync_.vertical ? syncedLine(sync_,editor_ == views_->secondary(),line) : -1,
            sync_.horizontal ? syncedX(sync_,editor_ == views_->secondary(),from,to) : other->send(SCI_GETXOFFSET));
        return;
    }
    std::string overviewKey = document_->version();
    const auto mapLayout = !hex_ && editor_->send(SCI_GETWRAPMODE) ? layout_ : std::shared_ptr<DiskLayout>{};
    const auto mapHidden = hiddenLineIntervals(editor_);
    if (mapLayout) {
        overviewKey += ":"+std::to_string(mapLayout->stamp.generation)+":"+std::to_string(mapLayout->stamp.width);
    }
    for (const auto &range : mapHidden)
        overviewKey += ":"+std::to_string(range.first)+"-"+std::to_string(range.second);
    if (overview_->IsShown() && overviewAttempt_ != overviewKey && !(following_ && followPending_)) {
        overviewAttempt_ = overviewKey;
        auto source = std::make_shared<DiskOverview>();
        start([this,source,mapLayout,mapHidden] {
                if (mapLayout) mapLayout->overview(*source,mapHidden,progress_,error_);
                else source->build(*document_,progress_,error_,mapHidden);
            },
            [this,source] { if (error_.empty()) { overview_->setSource(source); updateVirtualViewport(); } });
    }
}
