#pragma once
#include <wx/clipbrd.h>
#include <wx/dataobj.h>
#include <wx/textbuf.h>

inline void DiskEditorFrame::findSelection(bool backwards,bool temporary) {
    if (busy_ || !document_ || hex_) return;
    auto selected = selectionRange();
    if (selected.begin == selected.end && !temporary) {
        const auto position = editor_->send(SCI_GETCURRENTPOS);
        selected = {rawPosition(editor_->send(SCI_WORDSTARTPOSITION,position,true)),
            rawPosition(editor_->send(SCI_WORDENDPOSITION,position,true))};
        setSelection(selected.begin,selected.end);
    }
    if (selected.end <= selected.begin) return;
    MacroStep step; step.kind = 1;
    step.message = temporary ? (backwards ? CmdVolatileFindPrevious : CmdVolatileFindNext) :
        (backwards ? CmdSetFindPrevious : CmdSetFindNext);
    appendMacro(std::move(step));
    const auto saved = searchRequest_;
    auto text = std::make_shared<std::string>();
    applyPage([this,selected,text,saved,backwards,temporary] {
        start([this,selected,text] {
            document_->readText(selected.begin,selected.end,ResourceLimits::mib(limits_.selectionTextMiB),*text,progress_,error_);
        },[this,selected,text,saved,backwards,temporary] {
            if (!error_.empty() || text->empty()) return;
            auto request = temporary ? DiskSearchRequest{} : saved;
            request.pattern = text->substr(0,text->find('\0'));
            request.options.regex = request.options.extended = request.inSelection = false;
            request.options.skipBegin = backwards ? selected.begin : UINT64_MAX;
            request.action = backwards ? DiskSearchRequest::Action::Previous : DiskSearchRequest::Action::Next;
            search(request,false,false);
            if (!temporary) searchRequest_.pattern = request.pattern;
        });
    });
}

inline void DiskEditorFrame::findCharacterRange(const CharacterRangeRequest &request) {
    if (request.cancelled || busy_ || !document_ || hex_ || request.first > request.last || request.last > 255) return;
    const auto caret = selectionCaret();
    preparePrintSnapshot([this,caret,request](auto source,const std::string &error) {
        if (!source || !error.empty()) return;
        auto match = std::make_shared<DiskDocument::Match>();
        auto found = std::make_shared<bool>(false);
        start([this,caret,request,source,match,found] {
            uint64_t start = 0;
            if (!source->utf8Position(caret,start,progress_,error_)) return;
            auto scan = [&](uint64_t first,uint64_t last) {
                while (request.backwards ? first > last : first < last) {
                    if (progress_.cancel) { error_ = "已取消字符范围查找。"; return false; }
                    const auto begin = request.backwards ? first-std::min<uint64_t>(first-last,65536) : first;
                    const auto end = request.backwards ? first : first+std::min<uint64_t>(last-first,65536);
                    std::string bytes;
                    if (!source->read(begin,static_cast<size_t>(end-begin),bytes,error_)) return false;
                    for (intptr_t n = request.backwards ? bytes.size()-1 : 0;
                         request.backwards ? n >= 0 : n < static_cast<intptr_t>(bytes.size()); request.backwards ? --n : ++n) {
                        const auto value = static_cast<unsigned char>(bytes[n]);
                        if (value >= request.first && value <= request.last) {
                            if (!source->sourcePosition(begin+n,match->begin,progress_,error_) ||
                                !source->sourcePosition(begin+n+1,match->end,progress_,error_)) return false;
                            *found = true; return true;
                        }
                    }
                    first = request.backwards ? begin : end; progress_.bytes = first;
                }
                return true;
            };
            if (!scan(start,request.backwards ? 0 : source->size())) return;
            if (!*found && request.wrap) scan(request.backwards ? source->size() : 0,request.backwards ? 0 : source->size());
        },[this,request,match,found] {
            if (!error_.empty()) return;
            if (!*found) { SetStatusText("找不到指定范围的字符。"); return; }
            const auto finish = [this,request,match] {
                setSelection(request.backwards ? match->end : match->begin,request.backwards ? match->begin : match->end);
            };
            loadPage(match->begin,finish);
        });
    });
}

inline bool DiskEditorFrame::globalMouseDown(EditorBridge *view,wxMouseEvent &event) {
    if (view != editor_) { activatePane(view == views_->secondary()); return true; }
    if (busy()) return true;
    if (multiSelections_.empty() || hex_) return false;
    const auto left = view->send(SCI_GETMARGINLEFT)+view->send(SCI_GETMARGINWIDTHN,0)+
        view->send(SCI_GETMARGINWIDTHN,1)+view->send(SCI_GETMARGINWIDTHN,2)+view->send(SCI_GETMARGINWIDTHN,3);
    if (event.GetX() < left) return false;
    if (event.AltDown()) {
        multiSelections_ = {}; selectionValid_ = false; return false;
    }
    const bool control = event.CmdDown() || event.ControlDown(),shift = event.ShiftDown();
    const auto now = std::chrono::steady_clock::now();
    // wx's shipped Scintilla uses 500 ms and a three-pixel radius on all ports.
    const bool repeat = now-mouseLastClick_ < std::chrono::milliseconds(500) &&
        std::abs(event.GetX()-mouseLastPoint_.x) < 3 && std::abs(event.GetY()-mouseLastPoint_.y) < 3;
    mouseLastClick_ = now; mouseLastPoint_ = event.GetPosition();
    const auto local = view->send(SCI_POSITIONFROMPOINTCLOSE,event.GetX(),event.GetY());
    const auto p = rawPosition(local);
    view->send(SCI_SETMOVEEXTENDSSELECTION,0);
    if (!control && !shift && !repeat) {
        multiSelections_ = {}; selectionValid_ = false;
        mouseType_ = 0; return false;
    }
    mouseSelections_ = multiSelections_; mouseInside_ = false; mouseAppending_ = !shift;
    if (!repeat) mouseAnchor_ = shift ? selectionAnchor() : p;
    if (repeat) {
        mouseType_ = (mouseType_+1)%3;
        DiskSelection range{p,p};
        if (mouseType_ == 1) {
            const auto line = view->send(SCI_LINEFROMPOSITION,local);
            const auto end = view->send(SCI_GETLINEENDPOSITION,line);
            const auto at = local < end ? view->send(SCI_POSITIONAFTER,local) : local;
            const auto begin = view->send(SCI_WORDSTARTPOSITION,at,0);
            range = {rawPosition(begin),rawPosition(view->send(SCI_WORDENDPOSITION,begin,0))};
            if (control) {
                const auto caret = mouseSelections_.ranges[mouseSelections_.main].caret;
                if (caret < range.begin() || caret > range.end()) {
                    DiskDocument::Progress progress; std::string error; DiskDocument::Match word;
                    DiskNavigationRequest step; step.message = caret < range.begin() ? SCI_CHARRIGHT : SCI_CHARLEFT;
                    step.anchor = step.caret = caret;
                    DiskNavigationResult adjacent;
                    if (!planDiskNavigation(*document_,step,adjacent,progress,error) ||
                        !diskWordSelection(*document_,adjacent.caret,word,progress,error,false,
                            ResourceLimits::mib(limits_.selectionTextMiB))) {
                        mouseSelections_ = {}; showError(error); return true;
                    }
                    range = caret < range.begin() ? DiskSelection{range.end(),word.begin} :
                        DiskSelection{range.begin(),word.end};
                } else if (caret < mouseAnchor_) std::swap(range.anchor,range.caret);
            }
        } else if (mouseType_ == 2) {
            const auto line = view->send(SCI_LINEFROMPOSITION,local),next = view->send(SCI_POSITIONFROMLINE,line+1);
            range = {rawPosition(view->send(SCI_POSITIONFROMLINE,line)),
                rawPosition(next < 0 ? view->send(SCI_GETLENGTH) : next)};
        }
        if (!control || mouseType_ != 1) {
            mouseSelections_.ranges = {range}; mouseSelections_.main = 0; multiSelections_ = mouseSelections_;
        } else multiSelections_ = replaceDiskMainSelection(mouseSelections_,range,true);
        mouseAppending_ = false;
        mouseAnchor_ = range.anchor;
        mouseSelections_ = multiSelections_;
        renderSelection();
    } else {
        mouseType_ = 0;
        if (!shift) {
            const auto charLocal = event.GetX() < view->send(SCI_POINTXFROMPOSITION,0,local) ?
                view->send(SCI_POSITIONBEFORE,local) : local;
            const auto charRaw = rawPosition(charLocal);
            const auto charX = view->send(SCI_POINTXFROMPOSITION,0,charLocal);
            const auto hit = std::find_if(mouseSelections_.ranges.begin(),mouseSelections_.ranges.end(),[&](const auto &r) {
                return r.begin() <= charRaw && charRaw <= r.end() && !r.empty() &&
                    !(charRaw == r.begin() && event.GetX() < charX) && !(charRaw == r.end() && event.GetX() > charX);
            });
            mouseInside_ = hit != mouseSelections_.ranges.end();
            if (control && mouseInside_ && mouseSelections_.ranges.size() > 1) {
                // Native Control-click deselects only the hit range and returns
                // before taking mouse capture.
                multiSelections_ = dropDiskSelection(mouseSelections_,hit-mouseSelections_.ranges.begin());
                const auto &main = multiSelections_.ranges[multiSelections_.main];
                anchor_ = main.anchor; caret_ = main.caret; selectionValid_ = true;
                mouseSelections_ = {}; renderSelection(); return true;
            }
        }
        if (!shift && !mouseInside_ && mouseSelections_.ranges.size() >= static_cast<size_t>(limits_.selectionCount)) {
            showError("全文多选达到位置数量资源限额。"); mouseSelections_ = {}; return true;
        }
        if (!mouseInside_) updateMouseSelection(p);
    }
    mouseSelecting_ = true;
    if (!view->HasCapture()) view->CaptureMouse();
    return true;
}

// Global selection uses source bytes; Scintilla holds only its visible projection.
inline uint64_t DiskEditorFrame::rawPosition(intptr_t position) const {
    const auto length = editor_->send(SCI_GETLENGTH);
    position = std::clamp<intptr_t>(position,0,length);
    if (hex_) return page_.begin+std::min<uint64_t>((position+1)/3,page_.bytes.size());
    if (!expandedEdit() && TextEncoding::codecName(document_->encoding()) == "UTF-8")
        return page_.begin+static_cast<uint64_t>(position);
    if (!pageDirty() && !expandedEdit()) {
        size_t original = 0; std::string error;
        if (TextEncoding::originalPosition(page_.bytes,document_->encoding(),
                static_cast<size_t>(position),original,error)) return page_.begin+original;
    }
    std::string text(static_cast<size_t>(position)+1,0),bytes,error;
    Sci_TextRangeFull range{{0,position},text.data()};
    editor_->send(SCI_GETTEXTRANGEFULL,0,reinterpret_cast<intptr_t>(&range)); text.resize(position);
    return (expandedEdit() ? expanded_->range.begin : page_.begin)+
        (encodeDiskFragment(text,document_->encoding(),bytes,error) ? bytes.size() : 0);
}
inline intptr_t DiskEditorFrame::localPosition(uint64_t byte) const {
    if (byte <= page_.begin) return 0;
    if (byte >= page_.end) return editor_->send(SCI_GETLENGTH);
    if (hex_) return static_cast<intptr_t>((byte-page_.begin)*3);
    if (TextEncoding::codecName(document_->encoding()) == "UTF-8") return static_cast<intptr_t>(byte-page_.begin);
    std::string text,error; size_t consumed = 0;
    return TextEncoding::decodeAvailable(page_.bytes.substr(0,static_cast<size_t>(byte-page_.begin)),
        document_->encoding(),text,consumed,error) ? static_cast<intptr_t>(text.size()) : 0;
}
inline uint64_t DiskEditorFrame::selectionAnchor() const {
    if (!multiSelections_.empty()) return multiSelections_.ranges[multiSelections_.main].anchor;
    const auto position = views_->activeView()->send(SCI_GETANCHOR);
    return selectionValid_ && position == visibleAnchor_ ? anchor_ : rawPosition(position);
}
inline uint64_t DiskEditorFrame::selectionCaret() const {
    if (!multiSelections_.empty()) return multiSelections_.ranges[multiSelections_.main].caret;
    const auto position = views_->activeView()->send(SCI_GETCURRENTPOS);
    return selectionValid_ && position == visibleCaret_ ? caret_ : rawPosition(position);
}
inline DiskDocument::Match DiskEditorFrame::selectionRange() const {
    if (!document_) return {};
    const auto a = selectionAnchor(),b = selectionCaret();
    return {std::min(a,b),std::max(a,b)};
}
inline void DiskEditorFrame::setSelection(uint64_t anchor,uint64_t caret) {
    if (!document_ || busy_) return;
    if (pageDirty()) { applyPage([this,anchor,caret] { setSelection(anchor,caret); }); return; }
    multiSelections_ = {};
    anchor_ = std::clamp(anchor,hex_ ? uint64_t(0) : document_->contentStart(),document_->size());
    caret_ = std::clamp(caret,hex_ ? uint64_t(0) : document_->contentStart(),document_->size());
    if (!hex_) {
        DiskDocument::Page probe; std::string error;
        for (auto *position : {&anchor_,&caret_}) {
            if (*position == document_->contentStart() || *position == document_->size()) continue;
            if (!document_->textPage(*position,probe,error)) { showError(error); return; }
            *position = probe.begin;
        }
    }
    if (anchor_ != caret_ && (std::max(anchor_,caret_) <= page_.begin || std::min(anchor_,caret_) >= page_.end)) {
        const auto a = anchor_,c = caret_;
        applyPage([this,a,c] { loadPage(std::min(a,c),[this,a,c] { setSelection(a,c); }); }); return;
    }
    selectionValid_ = true; renderSelection();
}
inline void DiskEditorFrame::renderSelection() {
    if (!selectionValid_ || !pageReady_) return;
    renderingSelection_ = true;
    if (!multiSelections_.empty()) {
        DiskSelections projected = multiSelections_; projected.ranges.clear(); projected.main = 0;
        std::vector<std::pair<uint64_t,intptr_t>> positions{{page_.begin,0}};
        intptr_t decoded = 0; std::string error;
        const bool directUtf8 = TextEncoding::codecName(document_->encoding()) == "UTF-8";
        if (!directUtf8 && !TextEncoding::scan([this](uint64_t p,size_t n,std::string &bytes,std::string &) {
                bytes = page_.bytes.substr(static_cast<size_t>(p),n); return true;
            },page_.bytes.size(),0,document_->encoding(),[&](uint32_t cp,uint64_t,uint64_t end) {
                decoded += cp <= 0x7f ? 1 : cp <= 0x7ff ? 2 : cp <= 0xffff ? 3 : 4;
                positions.emplace_back(page_.begin+end,decoded); return true;
            },{},error)) { renderingSelection_ = false; showError(error); return; }
        auto position = [&](uint64_t raw) {
            if (raw <= page_.begin) return intptr_t(0);
            if (raw >= page_.end) return editor_->send(SCI_GETLENGTH);
            if (directUtf8) return static_cast<intptr_t>(raw-page_.begin);
            const auto at = std::upper_bound(positions.begin(),positions.end(),raw,
                [](uint64_t p,const auto &at) { return p < at.first; });
            return std::prev(at)->second;
        };
        size_t main = 0;
        for (size_t i = 0;i < multiSelections_.ranges.size();++i) {
            const auto &range = multiSelections_.ranges[i];
            if (range.end() < page_.begin || range.begin() > page_.end ||
                (range.begin() != range.end() && (range.end() == page_.begin || range.begin() == page_.end))) continue;
            const auto a = position(range.anchor)+
                (range.anchor >= page_.begin && range.anchor < page_.end ? range.anchorByte : 0);
            const auto c = position(range.caret)+
                (range.caret >= page_.begin && range.caret < page_.end ? range.caretByte : 0);
            if (i == multiSelections_.main) main = projected.ranges.size();
            projected.ranges.push_back({uint64_t(a),uint64_t(c),
                range.anchor >= page_.begin && range.anchor <= page_.end ? range.anchorSpace : 0,
                range.caret >= page_.begin && range.caret <= page_.end ? range.caretSpace : 0});
        }
        if (projected.ranges.empty()) {
            const auto &range = multiSelections_.ranges[multiSelections_.main];
            const auto p = position(range.caret);
            projected.ranges.push_back({uint64_t(p),uint64_t(p)});
        }
        projected.main = main;
        const auto &rectangle = multiSelections_.rectangle;
        const bool fullRectangle = rectangle.anchor >= page_.begin && rectangle.anchor <= page_.end &&
            rectangle.caret >= page_.begin && rectangle.caret <= page_.end;
        projected.rectangle = {uint64_t(position(rectangle.anchor)),uint64_t(position(rectangle.caret)),
            rectangle.anchorSpace,rectangle.caretSpace};
        const auto send = [&](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); };
        restoreDiskSelections(send,[](uint64_t p) { return intptr_t(p); },projected,fullRectangle);
        nativeSelectionProjection_ = captureDiskSelections(send,[](intptr_t p) { return uint64_t(p); });
        visibleAnchor_ = editor_->send(SCI_GETANCHOR); visibleCaret_ = editor_->send(SCI_GETCURRENTPOS);
        renderingSelection_ = false; return;
    }
    visibleAnchor_ = localPosition(anchor_); visibleCaret_ = localPosition(caret_);
    views_->activeView()->send(SCI_SETSEL,visibleAnchor_,visibleCaret_);
    renderingSelection_ = false;
}
inline void DiskEditorFrame::selectAll() {
    if (busy_ || !document_) return;
    MacroStep step; step.message = SCI_SELECTALL; appendMacro(step);
    applyPage([this] { setSelection(hex_ ? 0 : document_->contentStart(),document_->size()); });
}
inline DiskSelections DiskEditorFrame::globalSelections() const {
    if (!multiSelections_.empty()) return multiSelections_;
    DiskSelections result;
    result = captureDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); },
        [&](intptr_t p) { return rawPosition(p); });
    if (!hex_ && !pageDirty()) for (size_t i=0;i<result.ranges.size();++i) {
        auto &range = result.ranges[i];
        range.anchorByte = static_cast<uint64_t>(std::max<intptr_t>(0,
            editor_->send(SCI_GETSELECTIONNANCHOR,i)-localPosition(range.anchor)));
        range.caretByte = static_cast<uint64_t>(std::max<intptr_t>(0,
            editor_->send(SCI_GETSELECTIONNCARET,i)-localPosition(range.caret)));
    }
    if (result.ranges.size() == 1 && !result.rectangular()) {
        result.ranges[0].anchor = selectionAnchor(); result.ranges[0].caret = selectionCaret();
    }
    return result;
}
inline void DiskEditorFrame::publishSelections(DiskSelections selection,bool scroll) {
    if (selection.empty() || selection.main >= selection.ranges.size()) return;
    const auto main = selection.ranges[selection.main];
    const auto firstLine = editor_->send(SCI_GETFIRSTVISIBLELINE),xOffset = editor_->send(SCI_GETXOFFSET);
    auto publish = [this,selection,scroll,firstLine,xOffset] {
        multiSelections_ = selection; multiVersion_ = document_->version();
        const auto main = selection.ranges[selection.main];
        anchor_ = main.anchor; caret_ = main.caret; selectionValid_ = true;
        renderSelection();
        if (scroll) editor_->send(SCI_SCROLLCARET);
        else { editor_->send(SCI_SETFIRSTVISIBLELINE,firstLine); editor_->send(SCI_SETXOFFSET,xOffset); }
        if (selection.ranges.size() > 1)
            SetStatusText(DiskEditorUI::wide("全文多选："+std::to_string(selection.ranges.size())+" 处"));
    };
    if (pageVersion_ == document_->version() && (!scroll || (main.caret >= page_.begin && main.caret <= page_.end))) publish();
    else {
        const auto before = DiskDocument::PageBytes/4;
        loadPage(scroll ? (main.caret > before ? main.caret-before : document_->contentStart()) : page_.begin,publish);
    }
}
inline void DiskEditorFrame::occurrenceCommand(Command command) {
    if (busy_ || !document_ || hex_ || !occurrenceCommandId(command)) return;
    MacroStep step; step.kind = 1; step.message = command; appendMacro(step);
    const auto selection = globalSelections();
    if (command == CmdSelectUndo) {
        publishSelections(dropDiskSelection(selection,selection.ranges.size()-1)); return;
    }
    multiSelectFlags_ = occurrenceFlags(command,multiSelectFlags_);
    const auto flags = multiSelectFlags_;
    const auto limits = playing_ ? macroLimits_ : limits_;
    auto result = std::make_shared<DiskSelections>();
    applyPage([this,selection,command,limits,result,flags] {
        start([this,selection,command,limits,result,flags] {
            auto input = selection;
            if (occurrenceEach(command) && input.ranges[input.main].begin() == input.ranges[input.main].end()) {
                DiskDocument::Match word;
                if (!diskWordSelection(*document_,input.ranges[input.main].caret,word,progress_,error_)) return;
                if (word.begin != word.end)
                    input = replaceDiskMainSelection(std::move(input),{word.begin,word.end},false);
            }
            if (!selectDiskOccurrences(*document_,input,occurrenceEach(command),*result,limits,progress_,error_,flags)) return;
            if (command == CmdSelectSkip && result->ranges.size() > 1) {
                const auto index = result->ranges.size()-2;
                *result = dropDiskSelection(std::move(*result),index);
            }
        },[this,result] {
            if (error_.empty() && !progress_.cancel) publishSelections(std::move(*result));
        });
    });
}
inline void DiskEditorFrame::beginEndSelection(Command command) {
    if (busy_ || !document_ || hex_) return;
    MacroStep step; step.kind = 1; step.message = command; appendMacro(step);
    const int pane = editor_ == views_->primary() ? 0 : 1;
    const auto caret = selectionCaret();
    if (beginSelections_[pane] == UINT64_MAX) {
        beginSelections_[pane] = caret;
        SetStatusText("已记录选择起点；移动光标后再次执行本命令结束选择。"); return;
    }
    const auto anchor = std::min(beginSelections_[pane],document_->size());
    if (command == CmdBeginEndSelection) {
        beginSelections_[pane] = UINT64_MAX; setSelection(anchor,caret); return;
    }
    auto buffer = std::make_shared<DiskNativeBuffer>();
    DiskSelections input; input.ranges = {{anchor,caret}};
    const auto limits = playing_ ? macroLimits_ : limits_;
    applyPage([this,input,limits,buffer,pane] {
        start([this,input,limits,buffer] {
            buffer->prepare(*document_,input,limits,progress_,error_);
        },[this,input,limits,buffer,pane] {
            if (!error_.empty() || progress_.cancel) return;
            wxFrame storage(nullptr,wxID_ANY,"Rectangle selection");
            EditorBridge native(&storage,{});
            native.send(SCI_SETCODEPAGE,SC_CP_UTF8); native.send(SCI_SETTABWIDTH,editor_->send(SCI_GETTABWIDTH));
            const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> source =
                [&](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); };
            const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> target =
                [&](unsigned m,uintptr_t w,intptr_t l) { return native.send(m,w,l); };
            NativePaste::copyStyles(source,target);
            native.send(SCI_SETZOOM,editor_->send(SCI_GETZOOM));
            native.send(SCI_SETVIRTUALSPACEOPTIONS,editor_->send(SCI_GETVIRTUALSPACEOPTIONS));
            native.send(SCI_ADDTEXT,buffer->text().size(),reinterpret_cast<intptr_t>(buffer->text().data()));
            native.send(SCI_GOTOPOS,buffer->local(input.ranges[0].caret));
            native.send(SCI_CHANGESELECTIONMODE,SC_SEL_RECTANGLE);
            native.send(SCI_SETANCHOR,buffer->local(input.ranges[0].anchor));
            if (native.send(SCI_GETSELECTIONS) > limits.selectionCount) {
                showError("矩形选区超过选区数量资源预算，原选区保留。"); return;
            }
            auto result = captureDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return native.send(m,w,l); },
                [&](intptr_t p) { return buffer->raw(p); });
            beginSelections_[pane] = UINT64_MAX; publishSelections(std::move(result));
        });
    });
}
inline void DiskEditorFrame::markCommand(Command command) {
    if (busy_ || !document_ || hex_) return;
    MacroStep step; step.kind = 1; step.message = command; appendMacro(step);
    const auto action = describeMarkCommand(command);
    if (action.action == MarkAction::ClearGroups || action.action == MarkAction::Clear) {
        if (action.action == MarkAction::ClearGroups) for (auto &group : markGroups_) group.clear();
        else markGroups_[action.group].clear();
        renderMarks(); return;
    }
    auto ranges = action.group == 5 ? marks_ : markGroups_[action.group];
    if (action.action == MarkAction::CopyGroups) {
        for (int n = 1;n < 5;++n) ranges.insert(ranges.end(),markGroups_[n].begin(),markGroups_[n].end());
        std::sort(ranges.begin(),ranges.end(),[](const auto &a,const auto &b) {
            return a.begin < b.begin || (a.begin == b.begin && a.end < b.end);
        });
    }
    if (action.action == MarkAction::Next || action.action == MarkAction::Previous) {
        if (ranges.empty()) return;
        const auto caret = selectionCaret();
        auto at = std::find_if(ranges.begin(),ranges.end(),[&](const auto &r) { return r.begin > caret; });
        if (action.action == MarkAction::Previous) {
            at = std::find_if(ranges.begin(),ranges.end(),[&](const auto &r) { return r.begin >= caret; });
            if (at != ranges.begin() && std::prev(at)->end > caret) --at;
            at = at == ranges.begin() ? std::prev(ranges.end()) : std::prev(at);
        } else if (at == ranges.end()) at = ranges.begin();
        const auto match = *at;
        const bool previous = action.action == MarkAction::Previous;
        applyPage([this,match,previous] {
            loadPage(match.begin,[this,match,previous] {
                setSelection(previous ? match.end : match.begin,previous ? match.begin : match.end);
                editor_->send(SCI_SCROLLCARET);
            });
        });
        return;
    }
    const auto limits = playing_ ? macroLimits_ : limits_;
    if (action.action == MarkAction::Copy || action.action == MarkAction::CopyGroups) {
        if (ranges.empty()) return;
        auto copied = std::make_shared<std::string>();
        applyPage([this,ranges,limits,copied] {
            start([this,ranges,limits,copied] {
                std::vector<std::string> texts;
                uint64_t used = 0;
                for (const auto &r : ranges) {
                    if (progress_.cancel) { error_ = "已取消复制标记文本。"; return; }
                    if (r.end-r.begin > ResourceLimits::mib(limits.selectionTextMiB)) { error_ = "标记文本超过选区资源预算。"; return; }
                    std::string text;
                    if (!document_->readText(r.begin,r.end,ResourceLimits::mib(limits.selectionTextMiB),text,progress_,error_)) return;
                    used += text.size()+8;
                    if (used > ResourceLimits::mib(limits.selectionTextMiB)) { error_ = "标记文本超过选区资源预算。"; return; }
                    texts.push_back(std::move(text));
                }
                *copied = joinMarkedText(texts,ResourceLimits::mib(limits.selectionTextMiB),error_);
            },[this,copied] {
                if (!error_.empty() || progress_.cancel || !wxTheClipboard->Open()) return;
                wxTheClipboard->SetData(new wxTextDataObject(wxTextBuffer::Translate(DiskEditorUI::wide(*copied)))); wxTheClipboard->Close();
            });
        });
        return;
    }
    const auto selection = selectionRange();
    const auto settings = application_ ? application_->settings() : EditorSettings{};
    auto result = std::make_shared<std::vector<DiskDocument::Match>>(std::move(ranges));
    applyPage([this,selection,action,limits,settings,result] {
        start([this,selection,action,limits,settings,result] {
            auto selected = selection;
            if (selected.begin == selected.end && !diskWordSelection(*document_,selected.begin,selected,progress_,error_)) return;
            if (selected.begin == selected.end) return;
            if (action.action == MarkAction::One) result->push_back(selected);
            else {
                if (selected.end-selected.begin > ResourceLimits::mib(limits.selectionTextMiB)) { error_ = "用于标记的文本超过选区资源预算。"; return; }
                std::string text;
                if (!document_->readText(selected.begin,selected.end,ResourceLimits::mib(limits.selectionTextMiB),text,progress_,error_)) return;
                DiskDocument::SearchOptions options;
                options.matchCase = settings.markCaseSensitive; options.wholeWord = settings.markWholeWord;
                options.memoryLimit = ResourceLimits::mib(limits.searchMemoryMiB); options.timeLimit = limits.searchTimeMs;
                DiskDocument::SearchResult found;
                if (!document_->searchText(text,options,document_->contentStart(),found,progress_,error_,true,limits.searchResults)) return;
                if (found.limited) {
                    error_ = "彩色标记超过搜索结果资源预算，原标记保留。"; return;
                }
                result->insert(result->end(),found.matches.begin(),found.matches.end());
            }
            std::sort(result->begin(),result->end(),[](const auto &a,const auto &b) { return a.begin < b.begin; });
            std::vector<DiskDocument::Match> merged;
            for (const auto &r : *result) {
                if (!merged.empty() && r.begin <= merged.back().end) merged.back().end = std::max(merged.back().end,r.end);
                else merged.push_back(r);
            }
            *result = std::move(merged);
            if (result->size() > size_t(limits.searchResults) ||
                result->size() > ResourceLimits::mib(limits.searchMemoryMiB)/sizeof(DiskDocument::Match))
                error_ = "彩色标记超过搜索结果资源预算，原标记保留。";
        },[this,action,result] {
            if (error_.empty() && !progress_.cancel) { markGroups_[action.group] = std::move(*result); renderMarks(); }
        });
    });
}
inline void DiskEditorFrame::incrementalFind(const FindRequest &query,uint64_t origin,bool highlight,bool count) {
    if (busy_ || !document_ || hex_) return;
    if (query.find.empty()) { clearIncrementalMarks(); return; }
    const auto limits = limits_;
    const auto epoch = ++incrementalEpoch_;
    auto result = std::make_shared<DiskDocument::SearchResult>();
    auto found = std::make_shared<DiskDocument::SearchResult>();
    applyPage([this,query,origin,highlight,count,limits,result,found,epoch] {
        start([this,query,origin,highlight,count,limits,result,found] {
            DiskDocument::SearchOptions options;
            options.matchCase = query.matchCase; options.backwards = query.backwards;
            options.memoryLimit = ResourceLimits::mib(limits.searchMemoryMiB); options.timeLimit = limits.searchTimeMs;
            if (!document_->searchText(query.find,options,std::min(origin,document_->size()),*found,progress_,error_)) return;
            if (highlight && (!document_->searchText(query.find,options,document_->contentStart(),*result,progress_,error_,true,limits.searchResults) ||
                result->limited)) {
                if (error_.empty()) error_ = "增量标记超过搜索结果资源预算，原标记保留。";
            } else if (count && !highlight &&
                !document_->searchText(query.find,options,document_->contentStart(),*result,progress_,error_,true,0)) {
                return;
            }
        },[this,highlight,count,result,found,epoch] {
            if (epoch != incrementalEpoch_) { renderMarks(); return; }
            if (!error_.empty() || progress_.cancel) return;
            incrementalMarks_ = highlight ? std::move(result->matches) : std::vector<DiskDocument::Match>{};
            renderMarks();
            if (found->found) {
                selectMatch(found->match);
                SetStatusText(count ? "增量搜索："+std::to_string(result->count)+" 处匹配"+(found->wrapped ? "（已回绕）" : "") :
                    found->wrapped ? "已回绕" : "");
            } else SetStatusText("增量搜索：找不到");
        });
    });
}
inline void DiskEditorFrame::multiEdit(const DiskNavigationRequest &request) {
    if (busy_ || !document_ || hex_) return;
    const bool edit = diskTextEditMessage(request.message) || request.message == SCI_CLEAR || request.message == SCI_CLEARALL ||
        request.message == SCI_DELETEBACK || request.message == SCI_DELETEBACKNOTLINE ||
        request.message == SCI_DELWORDLEFT || request.message == SCI_DELWORDRIGHT ||
        request.message == SCI_DELWORDRIGHTEND || request.message == SCI_DELLINELEFT || request.message == SCI_DELLINERIGHT;
    if (edit && editor_->send(SCI_GETREADONLY)) { showError("文档只读，无法编辑。"); return; }
    const auto selection = globalSelections();
    const auto limits = playing_ ? macroLimits_ : limits_;
    auto result = std::make_shared<DiskSelections>();
    auto edits = std::make_shared<std::vector<DiskEditSpan>>();
    applyPage([this,request,selection,limits,result,edits] {
        start([this,request,selection,limits,result,edits] {
            editDiskSelections(*document_,selection,request,*result,limits,progress_,error_,edits.get());
        },[this,result,edits] {
            if (!error_.empty()) return;
            remapMarks(*edits);
            marks_.clear(); multiSelections_ = {};
            publishSelections(std::move(*result));
        });
    });
}
inline bool DiskEditorFrame::routeSelectionCommand(EditorBridge *view,unsigned message,uintptr_t w,intptr_t l) {
    if (view != editor_ || loadingPage_ || renderingSelection_ || !document_) return false;
    if (message == SCI_UNDO || message == SCI_REDO) {
        if (busy_ || !pendingInput_.empty()) {
            MacroStep step; step.message = message; queueInput(std::move(step));
        } else nativeHistory(message == SCI_REDO);
        return true;
    }
    if (busy_ || hex_) return false;
    if (message == SCI_SETMOVEEXTENDSSELECTION && !multiSelections_.empty()) {
        multiSelections_.moveExtends = w != 0; return false;
    }
    if (message == SCI_SETSEL || message == SCI_SETSELECTION || message == SCI_CLEARSELECTIONS ||
        message == SCI_GOTOPOS || message == SCI_GOTOLINE || message == SCI_SETSELECTIONMODE || message == SCI_CHANGESELECTIONMODE ||
        message == SCI_SETRECTANGULARSELECTIONANCHOR || message == SCI_SETRECTANGULARSELECTIONCARET ||
        message == SCI_SETRECTANGULARSELECTIONANCHORVIRTUALSPACE || message == SCI_SETRECTANGULARSELECTIONCARETVIRTUALSPACE) {
        multiSelections_ = {}; return false;
    }
    if (message == SCI_MULTIPLESELECTADDNEXT || message == SCI_MULTIPLESELECTADDEACH) {
        occurrenceCommand(message == SCI_MULTIPLESELECTADDNEXT ? CmdSelectNextOccurrence : CmdSelectAllOccurrences); return true;
    }
    if (message == SCI_COPY || message == SCI_CUT || message == SCI_COPYALLOWLINE || message == SCI_CUTALLOWLINE) {
        if (application_ && !application_->settings().lineCopyWithoutSelection && selectionRange().begin == selectionRange().end)
            return true;
        if (message == SCI_COPY && application_ && application_->settings().lineCopyWithoutSelection)
            message = SCI_COPYALLOWLINE;
        clipboardCommand(message); return true;
    }
    if (message == SCI_PASTE) { pasteSelection(); return true; }
    if (DiskDisplay::rectangle(message)) { displayNavigation(message); return true; }
    if (diskRectangleNavigationMessage(message)) { nativeNavigation(message,w); return true; }
    const bool text = message == SCI_REPLACESEL || message == SCI_NEWLINE || message == SCI_FORMFEED;
    const bool movement = diskNavigationMessage(message) || diskNativeEditMessage(message);
    const bool transform = message == SCI_UPPERCASE || message == SCI_LOWERCASE || message == SCI_LINEDELETE ||
        message == SCI_MOVESELECTEDLINESUP || message == SCI_MOVESELECTEDLINESDOWN;
    if (!text && !movement && !transform) return false;
    if (multiSelections_.empty()) {
        const auto selected = selectionRange();
        // A single projected selection can also include unloaded bytes. Publish
        // its edit through the full-document path so history records that range.
        if (selected.begin >= page_.begin && selected.end <= page_.end) return false;
    }
    if (text) {
        MacroStep step; step.message = message; step.w = w;
        if (message == SCI_REPLACESEL && l) step.text = reinterpret_cast<const char *>(l);
        nativeTextEdit(step); return true;
    }
    if (movement) { nativeNavigation(message,w); return true; }
    if (transform) {
        MacroStep step; step.message = message; step.w = w; step.l = l;
        appendMacro(step); nativeMultiple(step); return true;
    }
    return false;
}
inline void DiskEditorFrame::pasteSelection() {
    if (busy_ || !document_ || editor_->send(SCI_GETREADONLY)) return;
    wxTheClipboard->UsePrimarySelection(false);
    if (!wxTheClipboard->Open()) { showError("无法打开系统剪贴板。"); return; }
    std::string bytes;
    const bool ok = NativePaste::clipboardText(bytes);
    const bool rectangle = ok && NativePaste::rectangularClipboard();
    wxTheClipboard->Close();
    if (ok && !hex_) {
        const auto budget = ResourceLimits::mib((playing_ ? macroLimits_ : limits_).selectionTextMiB);
        if (bytes.size() > budget) { showError("粘贴文本超过选区文本资源限额，文档保留。"); return; }
        const auto eol = editor_->send(SCI_GETEOLMODE);
        MacroStep step; step.message = SCI_PASTE;
        step.text = DiskEditorUI::utf8(wxTextBuffer::Translate(wxString::FromUTF8(bytes.data(),bytes.size()),
            eol == SC_EOL_CRLF ? wxTextFileType_Dos : eol == SC_EOL_CR ? wxTextFileType_Mac : wxTextFileType_Unix));
        if (step.text.size() > budget) {
            showError("粘贴文本超过选区文本资源限额，文档保留。"); return;
        }
        MacroStep recorded; recorded.message = SCI_PASTE; appendMacro(recorded);
        nativeMultiple(step,rectangle);
    } else if (ok) replaceSelectionText(bytes);
}
inline void DiskEditorFrame::nativeNavigation(unsigned message,uint64_t position,bool menuIndent) {
    if (busy_ || !document_ || hex_ || (!diskNavigationMessage(message) && !diskNativeEditMessage(message))) return;
    MacroStep step; step.message = menuIndent ? (message == SCI_TAB ? CmdMenuIndent : CmdMenuUnindent) : message;
    step.kind = menuIndent ? 1 : 0; step.w = position; appendMacro(step);
    if (message == SCI_LINECOPY || message == SCI_LINECUT || message == SCI_COPYALLOWLINE || message == SCI_CUTALLOWLINE) {
        clipboardCommand(message); return;
    }
    DiskNavigationRequest request;
    request.message = message; request.position = position;
    request.menuIndent = menuIndent;
    request.anchor = selectionAnchor(); request.caret = selectionCaret();
    request.moveExtends = editor_->send(SCI_GETMOVEEXTENDSSELECTION) != 0;
    request.tabWidth = static_cast<int>(editor_->send(SCI_GETTABWIDTH));
    request.indentWidth = static_cast<int>(editor_->send(SCI_GETINDENT));
    request.useTabs = editor_->send(SCI_GETUSETABS);
    request.tabIndents = editor_->send(SCI_GETTABINDENTS);
    request.backspaceUnindents = editor_->send(SCI_GETBACKSPACEUNINDENTS);
    const auto eol = editor_->send(SCI_GETEOLMODE);
    request.eol = eol == SC_EOL_CRLF ? "\r\n" : eol == SC_EOL_CR ? "\r" : "\n";
    const auto selections = globalSelections();
    if (selections.rectangular() || selections.virtualSpace() || diskRectangleNavigationMessage(message)) {
        nativeMultiple(step); return;
    }
    if (globalSelections().ranges.size() > 1 && (diskNativeEditMessage(message) ||
            (request.backspaceUnindents && (message == SCI_DELETEBACK || message == SCI_DELETEBACKNOTLINE)))) {
        nativeMultiple(step); return;
    }
    if ((!multiSelections_.empty() || editor_->send(SCI_GETSELECTIONS) > 1) && diskNavigationMessage(message)) {
        multiEdit(request); return;
    }
    const bool readOnly = editor_->send(SCI_GETREADONLY);
    auto result = std::make_shared<DiskNavigationResult>();
    applyPage([this,request,result,readOnly] {
        start([this,request,result,readOnly] {
            if (diskNativeEditMessage(request.message) || (request.backspaceUnindents &&
                    (request.message == SCI_DELETEBACK || request.message == SCI_DELETEBACKNOTLINE))) {
                if (readOnly) { error_ = "文档只读，无法编辑。"; return; }
                executeDiskNativeEdit(*document_,request,*result,progress_,error_); return;
            }
            if (!planDiskNavigation(*document_,request,*result,progress_,error_)) return;
            const auto &range = result->erase;
            if (range.begin != range.end) {
                if (readOnly) { error_ = "文档只读，无法删除。"; return; }
                document_->replace(range.begin,range.end-range.begin,{},error_,true,&progress_);
            }
        },[this,result] {
            if (!error_.empty()) return;
            if (pageVersion_ != document_->version()) marks_.clear();
            const auto at = result->caret;
            if (pageVersion_ == document_->version() && at >= page_.begin && at <= page_.end) {
                setSelection(result->anchor,at); editor_->send(SCI_SCROLLCARET); return;
            }
            // Keep both forward and backward context around a new caret.
            const auto before = DiskDocument::PageBytes/4;
            loadPage(at > before ? at-before : document_->contentStart(),[this,result] {
                setSelection(result->anchor,result->caret); editor_->send(SCI_SCROLLCARET);
            });
        });
    });
}
inline void DiskEditorFrame::nativeTextEdit(const MacroStep &step) {
    if (busy_ || !document_ || hex_ || !diskTextEditMessage(step.message)) return;
    if (editor_->send(SCI_GETREADONLY)) { showError("文档只读，无法编辑。"); return; }
    appendMacro(step);
    const auto selections = globalSelections();
    if (selections.rectangular() || selections.virtualSpace()) { nativeMultiple(step); return; }
    DiskNavigationRequest request; request.message = step.message; request.position = step.w;
    if (step.message == SCI_INSERTTEXT && step.w == UINTPTR_MAX) request.position = UINT64_MAX;
    request.anchor = selectionAnchor(); request.caret = selectionCaret(); request.text = step.text;
    request.multipleTyping = step.message == SCI_REPLACESEL && step.w == 1;
    request.overtype = editor_->send(SCI_GETOVERTYPE);
    const auto eol = editor_->send(SCI_GETEOLMODE);
    request.eol = eol == SC_EOL_CRLF ? "\r\n" : eol == SC_EOL_CR ? "\r" : "\n";
    if ((!multiSelections_.empty() || editor_->send(SCI_GETSELECTIONS) > 1) && (step.message == SCI_REPLACESEL || step.message == SCI_NEWLINE ||
        step.message == SCI_FORMFEED)) { multiEdit(request); return; }
    auto result = std::make_shared<DiskNavigationResult>();
    applyPage([this,request,result] {
        start([this,request,result] { executeDiskTextEdit(*document_,request,*result,progress_,error_); },
            [this,result] {
                if (!error_.empty()) return;
                if (pageVersion_ != document_->version()) marks_.clear();
                const auto before = DiskDocument::PageBytes/4;
                loadPage(result->caret > before ? result->caret-before : document_->contentStart(),[this,result] {
                    setSelection(result->anchor,result->caret); editor_->send(SCI_SCROLLCARET);
                });
            });
    });
}
inline void DiskEditorFrame::nativeSearch(const MacroStep &step) {
    if (busy_ || !document_ || hex_) return;
    appendMacro(step);
    if (step.message != SCI_SEARCHANCHOR && step.message != SCI_SEARCHNEXT && step.message != SCI_SEARCHPREV) return;
    const auto selected = std::min(selectionAnchor(),selectionCaret());
    auto result = std::make_shared<DiskNativeSearchResult>();
    applyPage([this,step,selected,result] {
        start([this,step,selected,result] {
            if (!nativeSearchSnapshot_ || nativeSearchVersion_ != document_->version()) {
                nativeSearchSnapshot_ = StreamArtifacts::PrintSnapshot::create(*document_,false,progress_,error_);
                if (!nativeSearchSnapshot_) return;
                nativeSearchVersion_ = document_->version();
            }
            if (step.message == SCI_SEARCHANCHOR) {
                nativeSearchSnapshot_->utf8Position(selected,nativeSearchAnchor_,progress_,error_); return;
            }
            uint64_t anchor = 0;
            if (!nativeSearchSnapshot_->sourcePosition(std::min(nativeSearchAnchor_,nativeSearchSnapshot_->size()),
                    anchor,progress_,error_)) return;
            searchDiskNative(*document_,*nativeSearchSnapshot_,step.text,step.w,anchor,
                step.message == SCI_SEARCHPREV,*result,progress_,error_);
        },[this,step,result] {
            if (!error_.empty()) return;
            if (step.message == SCI_SEARCHANCHOR) return;
            if (!result->found) { showError("原生宏搜索未找到匹配，后续步骤已停止。"); return; }
            const auto before = DiskDocument::PageBytes/4;
            loadPage(result->match.begin > before ? result->match.begin-before : document_->contentStart(),[this,result] {
                setSelection(result->match.end,result->match.begin); editor_->send(SCI_SCROLLCARET);
            });
        });
    });
}
inline void DiskEditorFrame::committedPage(std::string bytes,uint64_t begin) {
    const bool promote = syntaxDraft_ && syntax_ && syntaxDraftRevision_ == navigationRevision_ &&
        syntaxDraftEditor_ == editor_ && syntaxVersion_ == pageVersion_;
    pageVersion_ = document_->version();
    if (promote) { syntaxVersion_ = pageVersion_; syntaxDraft_ = false; syntaxAttempt_ = pageVersion_; }
    const bool changed = bytes != page_.bytes || expandedEdit();
    page_.begin = begin; page_.bytes = std::move(bytes); page_.end = begin+page_.bytes.size();
    const auto length = static_cast<size_t>(editor_->send(SCI_GETLENGTH));
    page_.text.assign(length+1,0);
    editor_->send(SCI_GETTEXT,page_.text.size(),reinterpret_cast<intptr_t>(page_.text.data())); page_.text.resize(length);
    expanded_.reset();
    // Old control history refers to obsolete page extents. Disk history now owns this edit.
    editor_->send(SCI_EMPTYUNDOBUFFER); editor_->send(SCI_SETSAVEPOINT);
    draftChanges_.clear(); draftChangeError_.clear();
    renderChangeHistory();
    if (changed) { selectionValid_ = false; marks_.clear(); renderMarks(); }
    if (promote) renderSyntax();
}
inline void DiskEditorFrame::selectionNotification(const SCNotification &n) {
    if (busy_ || !document_ || loadingPage_ || renderingSelection_ || !pageReady_) return;
    if (n.nmhdr.code == SCN_UPDATEUI) {
        auto *view = views_->activeView();
        if (!multiSelections_.empty()) {
            const auto projection = captureDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return view->send(m,w,l); },
                [](intptr_t p) { return uint64_t(p); });
            bool same = projection.ranges.size() == nativeSelectionProjection_.ranges.size() &&
                projection.mode == nativeSelectionProjection_.mode && projection.main == nativeSelectionProjection_.main;
            for (size_t i = 0;same && i < projection.ranges.size();++i) {
                const auto &a = projection.ranges[i],&b = nativeSelectionProjection_.ranges[i];
                same = a.anchor == b.anchor && a.caret == b.caret && a.anchorSpace == b.anchorSpace && a.caretSpace == b.caretSpace;
            }
            if (same) return;
            multiSelections_ = {}; selectionValid_ = false;
        }
        const auto a = view->send(SCI_GETANCHOR),c = view->send(SCI_GETCURRENTPOS);
        if (selectionValid_ && (a != visibleAnchor_ || c != visibleCaret_)) {
            if (!extendSelection_ || a != visibleAnchor_) anchor_ = rawPosition(a);
            caret_ = rawPosition(c); visibleAnchor_ = a; visibleCaret_ = c;
        }
        return;
    }
    if (n.nmhdr.code != SCN_MODIFIED || !(n.modificationType&(SC_MOD_INSERTTEXT|SC_MOD_DELETETEXT))) return;
    const bool undo = n.modificationType&SC_PERFORMED_UNDO,redo = n.modificationType&SC_PERFORMED_REDO;
    if (expanded_) {
        if (!undo && !redo && expanded_->depth <= 0) expanded_.reset();
        else expanded_->depth += undo ? -1 : 1;
    }
    if (!expanded_ && !undo && !redo && selectionValid_ && (n.modificationType&SC_MOD_DELETETEXT) &&
        n.position == std::min(visibleAnchor_,visibleCaret_) &&
        n.length == std::abs(visibleCaret_-visibleAnchor_) && n.length > 0) {
        const DiskDocument::Match range{std::min(anchor_,caret_),std::max(anchor_,caret_)};
        if (range.begin < page_.begin || range.end > page_.end) {
            expanded_ = std::make_unique<ExpandedEdit>();
            expanded_->range = {std::min(range.begin,page_.begin),std::max(range.end,page_.end)};
            expanded_->anchor = anchor_; expanded_->caret = caret_; expanded_->depth = 1;
        }
    }
    if (!hex_ && !bookmarks_.empty() && !expandedEdit()) {
        // Native markers provide exact page-edit semantics, including identical inserted
        // text and undo. Shift off-page intervals, then copy the bounded visible projection.
        auto next = bookmarks_;
        const auto line = pageLocation_.line+editor_->send(SCI_LINEFROMPOSITION,n.position);
        const auto count = static_cast<uint64_t>(editor_->send(SCI_GETLINECOUNT));
        bool ok = next.splice(line,n.linesAdded < 0 ? -n.linesAdded : 0,n.linesAdded > 0 ? n.linesAdded : 0) &&
            next.remove(pageLocation_.line,pageLocation_.line+count-1);
        uint64_t run = 0;
        for (uint64_t row = 0;ok && row <= count;++row) {
            const bool marked = row < count && (editor_->send(SCI_MARKERGET,row)&1);
            if (marked && !run) run = pageLocation_.line+row;
            if (!marked && run) { ok = next.add(run,pageLocation_.line+row-1); run = 0; }
        }
        if (ok) { bookmarks_ = std::move(next); bookmarkDraft_ = true; }
    }
    selectionValid_ = false;
    if (!hex_ && !expandedEdit() && std::any_of(markGroups_.begin(),markGroups_.end(),[](const auto &r) { return !r.empty(); })) {
        // Copy native indicator edits for the visible page; shift unloaded ranges
        // by the encoded insertion/deletion length.
        std::string encoded,error;
        const bool inserted = (n.modificationType&SC_MOD_INSERTTEXT) != 0;
        if (n.text && encodeDiskFragment(std::string(n.text,size_t(n.length)),document_->encoding(),encoded,error)) {
            const uint64_t removed = inserted ? 0 : encoded.size(),added = inserted ? encoded.size() : 0;
            const uint64_t newEnd = rawPosition(editor_->send(SCI_GETLENGTH));
            const uint64_t oldEnd = newEnd+removed-added;
            for (int group = 0;group < 5;++group) {
                std::vector<DiskDocument::Match> next;
                for (auto r : markGroups_[group]) {
                    if (r.begin >= oldEnd) { r.begin = r.begin-removed+added; r.end = r.end-removed+added; next.push_back(r); }
                    else if (r.end <= page_.begin) next.push_back(r);
                    else {
                        if (r.begin < page_.begin) next.push_back({r.begin,page_.begin});
                        if (r.end > oldEnd) next.push_back({newEnd,r.end-removed+added});
                    }
                }
                const auto visible = indicatorRanges([&](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); },group);
                for (const auto &r : visible) next.push_back({rawPosition(r.first),rawPosition(r.second)});
                std::sort(next.begin(),next.end(),[](const auto &a,const auto &b) { return a.begin < b.begin; });
                markGroups_[group] = std::move(next);
            }
            markDraft_ = true;
        }
    }
    if (!marks_.empty()) { marks_.clear(); renderMarks(); }
}
inline void DiskEditorFrame::replaceSelectionText(const std::string &text) {
    if (busy_ || !document_ || editor_->send(SCI_GETREADONLY)) return;
    if ((!multiSelections_.empty() || editor_->send(SCI_GETSELECTIONS) > 1 ||
            editor_->send(SCI_GETSELECTIONNCARETVIRTUALSPACE,0) || editor_->send(SCI_SELECTIONISRECTANGLE)) && !hex_) {
        MacroStep step; step.message = SCI_REPLACESEL; step.w = 1; step.text = text; nativeTextEdit(step); return;
    }
    const auto range = selectionRange();
    std::string bytes,error;
    if (!(hex_ ? DiskEditorUI::parseHex(text,bytes,error) : encodeDiskFragment(text,document_->encoding(),bytes,error))) {
        showError(error); return;
    }
    if (text.find('\0') == std::string::npos) {
        MacroStep step; step.message = SCI_REPLACESEL; step.text = text; appendMacro(std::move(step));
    } else {
        if (range.begin != range.end) { MacroStep clear; clear.message = SCI_CLEAR; appendMacro(clear); }
        MacroStep step; step.message = SCI_ADDTEXT; step.text = text; step.w = text.size(); appendMacro(std::move(step));
    }
    applyPage([this,range,bytes] {
        start([this,range,bytes] { document_->replace(range.begin,range.end-range.begin,bytes,error_,true,&progress_); },
            [this,range,bytes] {
                if (error_.empty()) {
                    const auto caret = range.begin+bytes.size();
                    loadPage(caret,[this,caret] { setSelection(caret,caret); });
                }
            });
    });
}
inline void DiskEditorFrame::copySelection(bool cut,const std::function<void()> &finish) {
    if (busy_ || !document_ || (cut && editor_->send(SCI_GETREADONLY))) return;
    if (application_ && !application_->settings().lineCopyWithoutSelection && selectionRange().begin == selectionRange().end) {
        if (finish) finish(); return;
    }
    MacroStep step; step.kind = 1; step.message = cut ? CmdCut : CmdCopy; appendMacro(step);
    if (hex_) copyRange(selectionRange(),cut,finish);
    else clipboardCommand(cut ? SCI_CUT : application_ && application_->settings().lineCopyWithoutSelection ?
        SCI_COPYALLOWLINE : SCI_COPY,finish);
}
inline void DiskEditorFrame::clipboardCommand(unsigned message,const std::function<void()> &finish) {
    if (busy_ || !document_ || hex_) return;
    const bool cut = message == SCI_CUT || message == SCI_LINECUT || message == SCI_CUTALLOWLINE;
    if (cut && editor_->send(SCI_GETREADONLY)) return;
    const auto selection = globalSelections();
    const auto limits = playing_ ? macroLimits_ : limits_;
    DiskNavigationRequest request; request.message = message;
    request.multipleTyping = editor_->send(SCI_GETADDITIONALSELECTIONTYPING);
    const auto eol = editor_->send(SCI_GETEOLMODE);
    request.eol = eol == SC_EOL_CRLF ? "\r\n" : eol == SC_EOL_CR ? "\r" : "\n";
    auto plan = std::make_shared<DiskClipboardPlan>();
    applyPage([this,selection,request,limits,plan,cut,finish] {
        start([this,selection,request,limits,plan] {
            prepareDiskClipboard(*document_,selection,request,*plan,limits,progress_,error_);
        },[this,plan,cut,finish] {
            if (!error_.empty() || progress_.cancel || (playing_ && !macroError_.empty())) return;
            if (plan->publish && NativePaste::publishesClipboardText(plan->text)) {
                if (!wxTheClipboard->Open()) { showError("无法打开系统剪贴板。"); return; }
                auto *data = new wxDataObjectComposite;
                data->Add(new wxTextDataObject(wxTextBuffer::Translate(DiskEditorUI::wide(plan->text))),true);
                if (plan->text.find('\0') != std::string::npos) NativePaste::addBinaryFormat(*data,plan->text);
                if (plan->rectangular) NativePaste::addRectangleFormat(*data);
                const bool copied = wxTheClipboard->SetData(data);
                wxTheClipboard->Close();
                if (!copied) { showError("写入系统剪贴板失败。"); return; }
            }
            if (plan->adoption && !document_->adopt(*plan->adoption,error_)) { showError(error_); return; }
            if (cut) {
                remapMarks(plan->edits);
                marks_.clear(); publishSelections(std::move(plan->selection));
            }
            if (finish) finish();
        });
    });
}
inline void DiskEditorFrame::copyRange(DiskDocument::Match range,bool cut,const std::function<void()> &finish) {
    if (busy_ || !document_) return;
    if (cut && editor_->send(SCI_GETREADONLY)) return;
    if (range.begin == range.end) return;
    const auto budget = ResourceLimits::mib((playing_ ? macroLimits_ : limits_).selectionTextMiB);
    if (range.end-range.begin > budget || (hex_ && range.end-range.begin > budget/3)) {
        showError("选区超过选区文本资源限额，请使用“导出选区”。"); return;
    }
    auto prepared = std::make_shared<std::unique_ptr<DiskDocument::Adoption>>();
    applyPage([this,range,cut,finish,budget,prepared] {
        auto text = std::make_shared<std::string>();
        start([this,range,text,budget,cut,prepared] {
            std::string bytes; size_t consumed = 0;
            for (auto pos = range.begin;pos < range.end;) {
                if (progress_.cancel) { error_ = "复制已取消。"; return; }
                std::string part;
                if (!document_->read(pos,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,range.end-pos)),part,error_)) return;
                pos += part.size(); bytes += part; progress_.bytes = pos-range.begin;
            }
            if (hex_) *text = DiskEditorUI::hexText(bytes);
            else if (!TextEncoding::decodeAvailable(bytes,document_->encoding(),*text,consumed,error_) || consumed != bytes.size()) {
                if (error_.empty()) error_ = "选区边界截断了编码字符。";
            }
            if (error_.empty() && (text->size() > budget || text->find('\0') != std::string::npos))
                error_ = "选区包含 NUL 或显示文本超过选区文本资源限额，请使用“导出选区”。";
            if (cut && error_.empty()) {
                auto output = document_->snapshot(error_);
                if (!output) return;
                struct Cleanup { DiskDocument *document; ~Cleanup() { document->discard(); } } cleanup{output.get()};
                if (!output->replace(range.begin,range.end-range.begin,{},error_,true,&progress_)) return;
                *prepared = document_->prepareAdoption(*output,progress_,error_);
            }
        },[this,range,text,cut,finish,prepared] {
            if (!error_.empty()) return;
            if (progress_.cancel || (playing_ && !macroError_.empty())) {
                if (playing_) macroError_ = "复制/剪切已取消，文档和剪贴板保留。";
                else SetStatusText("复制/剪切已取消，文档和剪贴板保留。");
                return;
            }
            if (!wxTheClipboard->Open()) { showError("无法打开系统剪贴板。"); return; }
            const bool copied = wxTheClipboard->SetData(new wxTextDataObject(DiskEditorUI::wide(*text)));
            wxTheClipboard->Close();
            if (!copied) { showError("写入系统剪贴板失败。"); return; }
            if (cut) {
                if (!*prepared || !document_->adopt(**prepared,error_)) { showError(error_); return; }
                setSelection(range.begin,range.begin);
                loadPage(range.begin,finish);
            }
            else if (finish) finish();
        });
    });
}
inline void DiskEditorFrame::exportSelection(const std::string &path) {
    if (busy_ || !document_) return;
    const auto range = selectionRange();
    applyPage([this,range,path] {
        start([this,range,path] {
            writeStreamAtomic(path,[&](const FileByteSink &sink,std::string &error) {
                for (auto pos = range.begin;pos < range.end;) {
                    if (progress_.cancel) { error = "导出已取消。"; return false; }
                    std::string bytes;
                    if (!document_->read(pos,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,range.end-pos)),bytes,error) ||
                        !sink(bytes.data(),bytes.size())) return false;
                    pos += bytes.size(); progress_.bytes = pos-range.begin;
                }
                return true;
            },{},error_);
        },[this] { if (error_.empty()) SetStatusText("选区已按原始编码导出。"); });
    });
}
inline bool DiskEditorFrame::convertColumnSelection(int key) {
    if (!document_ || hex_) return false;
    auto selection = globalSelections();
    if (!selection.rectangular()) return false;
    selection.mode = SC_SEL_STREAM; selection.moveExtends = false;
    if (key == WXK_ESCAPE) {
        const auto caret = selection.ranges[selection.main].caret;
        selection.ranges = {{caret,caret}}; selection.main = 0;
    }
    publishSelections(std::move(selection),false);
    return true;
}
inline bool DiskEditorFrame::selectionKey(wxKeyEvent &event) {
    const auto key = event.GetKeyCode();
    if (!document_) return busy_;
    if (!hex_ && event.AltDown() && event.ShiftDown() && !event.CmdDown()) {
        unsigned message = 0;
        switch (key) {
        case WXK_LEFT: message = SCI_CHARLEFTRECTEXTEND; break;
        case WXK_RIGHT: message = SCI_CHARRIGHTRECTEXTEND; break;
        case WXK_HOME: message = SCI_VCHOMERECTEXTEND; break;
        case WXK_END: message = SCI_LINEENDRECTEXTEND; break;
        case WXK_UP: message = SCI_LINEUPRECTEXTEND; break;
        case WXK_DOWN: message = SCI_LINEDOWNRECTEXTEND; break;
        case WXK_PAGEUP: message = SCI_PAGEUPRECTEXTEND; break;
        case WXK_PAGEDOWN: message = SCI_PAGEDOWNRECTEXTEND; break;
        default: break;
        }
        if (message) {
            if (busy_ || !pendingInput_.empty()) {
                MacroStep step; step.message = message; queueInput(std::move(step));
            } else if (DiskDisplay::message(message)) displayNavigation(message);
            else nativeNavigation(message);
            return true;
        }
    }
    if (!hex_ && !event.CmdDown() && !event.AltDown()) {
        unsigned message = 0;
        if (key == WXK_UP || key == WXK_DOWN) message = key == WXK_UP ?
            (event.ShiftDown() ? SCI_LINEUPEXTEND : SCI_LINEUP) : (event.ShiftDown() ? SCI_LINEDOWNEXTEND : SCI_LINEDOWN);
        if (key == WXK_PAGEUP || key == WXK_PAGEDOWN) message = key == WXK_PAGEUP ?
            (event.ShiftDown() ? SCI_PAGEUPEXTEND : SCI_PAGEUP) : (event.ShiftDown() ? SCI_PAGEDOWNEXTEND : SCI_PAGEDOWN);
        if (message) {
            if (busy_ || !pendingInput_.empty()) {
                MacroStep step; step.message = message; queueInput(std::move(step));
            } else displayNavigation(message);
            return true;
        }
    }
    if (busy_ || !pendingInput_.empty()) {
        if (event.CmdDown() && (key == 'Z' || key == 'Y')) {
            editor_->send(key == 'Y' || event.ShiftDown() ? SCI_REDO : SCI_UNDO); return true;
        }
        if (!multiSelections_.empty() && !hex_ && !playing_) {
            unsigned message = 0;
            const auto move = [&](unsigned normal,unsigned extend) { return event.ShiftDown() ? extend : normal; };
#ifdef __WXMAC__
            const bool wordModifier = event.RawControlDown();
#else
            const bool wordModifier = event.ControlDown();
#endif
            if (key == WXK_LEFT) message = wordModifier ? move(SCI_WORDLEFT,SCI_WORDLEFTEXTEND) : move(SCI_CHARLEFT,SCI_CHARLEFTEXTEND);
            if (key == WXK_RIGHT) message = wordModifier ? move(SCI_WORDRIGHT,SCI_WORDRIGHTEXTEND) : move(SCI_CHARRIGHT,SCI_CHARRIGHTEXTEND);
            if (key == WXK_HOME) message = move(SCI_VCHOME,SCI_VCHOMEEXTEND);
            if (key == WXK_END) message = move(SCI_LINEEND,SCI_LINEENDEXTEND);
#ifdef __WXMAC__
            if (event.CmdDown() && (key == WXK_LEFT || key == WXK_RIGHT))
                message = key == WXK_LEFT ? move(SCI_VCHOME,SCI_VCHOMEEXTEND) : move(SCI_LINEEND,SCI_LINEENDEXTEND);
            if (event.CmdDown() && (key == WXK_UP || key == WXK_DOWN))
                message = key == WXK_UP ? move(SCI_DOCUMENTSTART,SCI_DOCUMENTSTARTEXTEND) : move(SCI_DOCUMENTEND,SCI_DOCUMENTENDEXTEND);
#endif
            if ((event.CmdDown() || event.ControlDown()) && (key == WXK_HOME || key == WXK_END))
                message = key == WXK_HOME ? move(SCI_DOCUMENTSTART,SCI_DOCUMENTSTARTEXTEND) : move(SCI_DOCUMENTEND,SCI_DOCUMENTENDEXTEND);
            if (key == WXK_BACK) message = SCI_DELETEBACK;
            if (key == WXK_DELETE) message = SCI_CLEAR;
            if (event.CmdDown() && (key == WXK_BACK || key == WXK_DELETE))
                message = key == WXK_BACK ? (event.ShiftDown() ? SCI_DELLINELEFT : SCI_DELWORDLEFT) :
                    (event.ShiftDown() ? SCI_DELLINERIGHT : SCI_DELWORDRIGHT);
            if (key == WXK_RETURN || key == WXK_NUMPAD_ENTER) message = SCI_NEWLINE;
            if (key == WXK_TAB) message = event.ShiftDown() ? SCI_BACKTAB : SCI_TAB;
            if (message) { MacroStep step; step.message = message; queueInput(std::move(step)); return true; }
            if (!event.CmdDown() && !event.ControlDown() && !event.AltDown() && event.GetUnicodeKey() >= 32) return false;
        }
        return true;
    }
    extendSelection_ = event.ShiftDown();
    if (event.ShiftDown() && key == WXK_DELETE && !event.CmdDown()) { copySelection(true); return true; }
    if (event.ControlDown() && key == WXK_INSERT) { copySelection(); return true; }
    if (event.CmdDown()) {
        if (key == 'U') {
            transformText(event.ShiftDown() ? CmdUpperCase : CmdLowerCase); return true;
        }
        if (key == 'A') { selectAll(); return true; }
        if (key == 'V') { pasteSelection(); return true; }
        if (key == 'C' || key == 'X') { copySelection(key == 'X'); return true; }
        if (key == 'Z' || key == 'Y') {
            editor_->send(key == 'Y' || event.ShiftDown() ? SCI_REDO : SCI_UNDO);
            return true;
        }
    }
    if ((event.CmdDown() || event.ControlDown()) && (key == WXK_HOME || key == WXK_END)) {
        if (hex_) navigate(key == WXK_HOME ? 0 : document_->size(),event.ShiftDown());
        else nativeNavigation(key == WXK_HOME ?
            (event.ShiftDown() ? SCI_DOCUMENTSTARTEXTEND : SCI_DOCUMENTSTART) :
            (event.ShiftDown() ? SCI_DOCUMENTENDEXTEND : SCI_DOCUMENTEND));
        return true;
    }
    if (!hex_ && !event.AltDown() && (editor_->send(SCI_GETSELECTIONS) == 1 || !multiSelections_.empty()) &&
        !editor_->send(SCI_SELECTIONISRECTANGLE)) {
        const auto range = selectionRange();
        const bool hidden = !multiSelections_.empty() || range.begin < page_.begin || range.end > page_.end;
        const auto at = editor_->send(SCI_GETCURRENTPOS),length = editor_->send(SCI_GETLENGTH);
        const bool leftEdge = page_.begin > document_->contentStart() && at <= 4;
        const bool rightEdge = page_.end < document_->size() && at+4 >= length;
        unsigned message = 0;
        auto move = [&](unsigned normal,unsigned extend) { return event.ShiftDown() ? extend : normal; };
#ifdef __WXMAC__
        const bool wordModifier = event.RawControlDown();
        if (event.CmdDown() && (key == WXK_LEFT || key == WXK_RIGHT))
            message = key == WXK_LEFT ? move(SCI_VCHOME,SCI_VCHOMEEXTEND) : move(SCI_LINEEND,SCI_LINEENDEXTEND);
        if (event.CmdDown() && (key == WXK_UP || key == WXK_DOWN))
            message = key == WXK_UP ? move(SCI_DOCUMENTSTART,SCI_DOCUMENTSTARTEXTEND) : move(SCI_DOCUMENTEND,SCI_DOCUMENTENDEXTEND);
#else
        const bool wordModifier = event.ControlDown();
#endif
        if (key == WXK_TAB) message = event.ShiftDown() ? SCI_BACKTAB : SCI_TAB;
        if (key == WXK_RETURN || key == WXK_NUMPAD_ENTER) {
            MacroStep step; step.message = SCI_NEWLINE; nativeTextEdit(step); return true;
        }
        if (!message && (key == WXK_LEFT || key == WXK_RIGHT)) {
            if (wordModifier) message = key == WXK_LEFT ? move(SCI_WORDLEFT,SCI_WORDLEFTEXTEND) : move(SCI_WORDRIGHT,SCI_WORDRIGHTEXTEND);
            else if (hidden || (key == WXK_LEFT ? leftEdge : rightEdge))
                message = key == WXK_LEFT ? move(SCI_CHARLEFT,SCI_CHARLEFTEXTEND) : move(SCI_CHARRIGHT,SCI_CHARRIGHTEXTEND);
        }
        if (key == WXK_HOME && (hidden || (editor_->send(SCI_LINEFROMPOSITION,at) == 0 && pageLocation_.column > 1)))
            message = move(SCI_VCHOME,SCI_VCHOMEEXTEND);
        if (key == WXK_END && (hidden || (page_.end < document_->size() &&
                editor_->send(SCI_LINEFROMPOSITION,at) == editor_->send(SCI_GETLINECOUNT)-1)))
            message = move(SCI_LINEEND,SCI_LINEENDEXTEND);
        if (key == WXK_BACK || key == WXK_DELETE) {
            if (event.CmdDown()) message = key == WXK_BACK ?
                (event.ShiftDown() ? SCI_DELLINELEFT : SCI_DELWORDLEFT) :
                (event.ShiftDown() ? SCI_DELLINERIGHT : SCI_DELWORDRIGHT);
            else if (hidden || (key == WXK_BACK ? leftEdge : rightEdge))
                message = key == WXK_BACK ? SCI_DELETEBACK : SCI_CLEAR;
            else if (key == WXK_BACK && editor_->send(SCI_GETBACKSPACEUNINDENTS) &&
                pageLocation_.column > 1 && editor_->send(SCI_LINEFROMPOSITION,at) == 0)
                message = SCI_DELETEBACK;
        }
        if (event.CmdDown()) {
            if (key == '[') message = move(SCI_PARAUP,SCI_PARAUPEXTEND);
            if (key == ']') message = move(SCI_PARADOWN,SCI_PARADOWNEXTEND);
            if (key == '/') message = move(SCI_WORDPARTLEFT,SCI_WORDPARTLEFTEXTEND);
            if (key == '\\') message = move(SCI_WORDPARTRIGHT,SCI_WORDPARTRIGHTEXTEND);
            if (key == 'L' && !event.ShiftDown()) message = SCI_LINECUT;
            if (key == 'T' && event.ShiftDown()) message = SCI_LINECOPY;
            if (key == 'T' && !event.ShiftDown()) message = SCI_LINETRANSPOSE;
            if (key == 'D') message = SCI_SELECTIONDUPLICATE;
        }
        if (message) { nativeNavigation(message); return true; }
    }
    return false;
}
inline void DiskEditorFrame::remapMarks(const std::vector<DiskEditSpan> &edits) {
    // Spans retain pre-edit encoded offsets. Apply right to left so earlier edits
    // cannot change the coordinate system of later ones.
    for (auto e = edits.rbegin();e != edits.rend();++e) {
        const auto begin = e->range.begin,end = e->range.end,newEnd = begin+e->length;
        for (auto &group : markGroups_) {
            std::vector<DiskDocument::Match> next;
            for (const auto &r : group) {
                if (r.end <= begin) next.push_back(r);
                else if (r.begin >= end) next.push_back({r.begin-end+newEnd,r.end-end+newEnd});
                else {
                    if (r.begin < begin) next.push_back({r.begin,begin});
                    if (r.end > end) next.push_back({newEnd,r.end-end+newEnd});
                }
            }
            group = std::move(next);
        }
    }
    if (!edits.empty()) {
        markVersion_ = document_->version(); markDraft_ = false; markSnapshot_.reset();
    }
}
inline void DiskEditorFrame::renderMarks() {
    if (document_ && !pageDirty() && std::any_of(markGroups_.begin(),markGroups_.end(),[](const auto &g) { return !g.empty(); })) {
        if (markSnapshot_ && markVersion_ != document_->version()) {
            if (!markDraft_) {
                DiskDocument::Match changed;
                if (document_->snapshotChangeFrom(*markSnapshot_,changed)) {
                    const auto newEnd = changed.end+document_->size()-markSnapshot_->size();
                    for (auto &group : markGroups_) {
                        std::vector<DiskDocument::Match> next;
                        for (auto r : group) {
                            if (r.end <= changed.begin) next.push_back(r);
                            else if (r.begin >= changed.end) next.push_back({r.begin-changed.end+newEnd,r.end-changed.end+newEnd});
                            else {
                                if (r.begin < changed.begin) next.push_back({r.begin,changed.begin});
                                if (r.end > changed.end) next.push_back({newEnd,r.end-changed.end+newEnd});
                            }
                        }
                        group = std::move(next);
                    }
                } else for (auto &group : markGroups_) group.clear();
            }
            markDraft_ = false;
        }
        if (!markSnapshot_ || markVersion_ != document_->version()) {
            std::string error; markSnapshot_ = document_->snapshot(error);
            if (markSnapshot_) markVersion_ = document_->version();
        }
    }
    for (auto &group : markGroups_) {
        std::vector<DiskDocument::Match> merged;
        for (const auto &r : group) {
            if (!merged.empty() && r.begin <= merged.back().end) merged.back().end = std::max(merged.back().end,r.end);
            else merged.push_back(r);
        }
        group = std::move(merged);
    }
    auto render = [this](EditorBridge *view,const DiskDocument::Page &page,const DiskDocument::Location &location,bool hex) {
        if (bookmarkDraft_ || (document_ && bookmarkVersion_ == document_->version())) {
            view->send(SCI_MARKERDEFINE,0,SC_MARK_BOOKMARK); view->send(SCI_MARKERSETBACK,0,0xE69735);
            view->send(SCI_MARKERDELETEALL,0);
            if (!hex) for (intptr_t row = 0;row < view->send(SCI_GETLINECOUNT);++row)
                if (bookmarks_.contains(location.line+row)) view->send(SCI_MARKERADD,row,0);
        }
        const auto settings = application_ ? application_->settings() : EditorSettings{};
        view->send(SCI_INDICSETSTYLE,8,INDIC_ROUNDBOX); view->send(SCI_INDICSETFORE,8,themeIndicatorColour(settings,8,0x00a5ff));
        configureMarkIndicators([&](unsigned m,uintptr_t w,intptr_t l) { return view->send(m,w,l); },settings);
        for (int n = 0;n < 5;++n) {
            view->send(SCI_SETINDICATORCURRENT,markIndicator(n));
            view->send(SCI_INDICATORCLEARRANGE,0,view->send(SCI_GETLENGTH));
        }
        view->send(SCI_INDICSETSTYLE,20,INDIC_ROUNDBOX); view->send(SCI_INDICSETFORE,20,themeIndicatorColour(settings,20,0x8080FF));
        view->send(SCI_INDICSETALPHA,20,100); view->send(SCI_INDICSETUNDER,20,true);
        view->send(SCI_SETINDICATORCURRENT,20); view->send(SCI_INDICATORCLEARRANGE,0,view->send(SCI_GETLENGTH));
        view->send(SCI_SETINDICATORCURRENT,8); view->send(SCI_INDICATORCLEARRANGE,0,view->send(SCI_GETLENGTH));
        auto position = [&](uint64_t byte) -> intptr_t {
            if (byte <= page.begin) return 0;
            if (byte >= page.end) return view->send(SCI_GETLENGTH);
            if (hex) return static_cast<intptr_t>((byte-page.begin)*3);
            std::string text,error; size_t consumed = 0;
            return TextEncoding::decodeAvailable(page.bytes.substr(0,static_cast<size_t>(byte-page.begin)),
                document_->encoding(),text,consumed,error) ? static_cast<intptr_t>(text.size()) : 0;
        };
        for (int n = 0;n <= 5;++n) {
            view->send(SCI_SETINDICATORCURRENT,markIndicator(n));
            for (const auto &match : n == 5 ? marks_ : markGroups_[n]) {
                if (match.end <= page.begin || match.begin >= page.end) continue;
                const auto a = position(match.begin),b = position(match.end);
                view->send(SCI_INDICATORFILLRANGE,a,b-a);
            }
        }
        view->send(SCI_SETINDICATORCURRENT,20);
        for (const auto &match : incrementalMarks_) {
            if (match.end <= page.begin || match.begin >= page.end) continue;
            const auto a = position(match.begin),b = position(match.end);
            view->send(SCI_INDICATORFILLRANGE,a,b-a);
        }
    };
    render(editor_,page_,pageLocation_,hex_);
    if (document_ && views_->dual() && otherPane_.ready && otherPane_.version == document_->version())
        render(editor_ == views_->primary() ? views_->secondary() : views_->primary(),
            otherPane_.page,otherPane_.location,otherPane_.hex);
}
inline void DiskEditorFrame::createSelectionMenu(wxMenuBar *bar) {
    auto *menu = new wxMenu;
    auto action = [&](const char *label,const std::function<void()> &run) {
        const auto id = wxWindow::NewControlId(); menu->Append(id,DiskEditorUI::wide(label));
        Bind(wxEVT_MENU,[this,run](wxCommandEvent &) { if (!busy()) run(); },id);
    };
    action("全文全选\tCtrl+A",[this] { selectAll(); });
    action("多重选取：下一处",[this] { occurrenceCommand(CmdSelectNextOccurrence); });
    action("多重选取：全部",[this] { occurrenceCommand(CmdSelectAllOccurrences); });
    for (const auto &entry : extraCommands)
        if ((occurrenceCommandId(entry.command) && entry.command != CmdSelectNextOccurrence && entry.command != CmdSelectAllOccurrences) ||
            beginEndCommandId(entry.command) || markCommandId(entry.command))
            action(entry.label,[this,command = entry.command] { dispatchCommand(command); });
    action("转到匹配括号",[this] { braceCommand(CmdGotoBrace); });
    action("选中匹配括号之间的内容",[this] { braceCommand(CmdSelectBrace); });
    action("缩进所选行",[this] { nativeNavigation(SCI_LINEINDENT); });
    action("减少所选行缩进",[this] { nativeNavigation(SCI_LINEDEDENT); });
    action("复制光标所在行",[this] { nativeNavigation(SCI_LINEDUPLICATE); });
    action("交换当前行与上一行",[this] { nativeNavigation(SCI_LINETRANSPOSE); });
    action("反转所选行（保留换行符）",[this] { nativeNavigation(SCI_LINEREVERSE); });
    action("选择字节范围…",[this] {
        LanguageWindow<wxTextEntryDialog> dialog(this,"输入起始:结束字节（结束不包含在选区内）","全文选区","0:"+std::to_string(document_->size()));
        if (dialog.ShowModal() != wxID_OK) return;
        const auto text = DiskEditorUI::utf8(dialog.GetValue());
        const auto colon = text.find(':');
        try {
            size_t a = 0,b = 0; const auto left = text.substr(0,colon),right = text.substr(colon+1);
            if (colon == std::string::npos || left.empty() || right.empty() || left[0] == '-' || right[0] == '-') throw std::invalid_argument("range");
            const auto begin = std::stoull(left,&a),end = std::stoull(right,&b);
            if (a != left.size() || b != right.size() || begin > end || end > document_->size()) throw std::invalid_argument("range");
            applyPage([this,begin,end] { loadPage(begin,[this,begin,end] { setSelection(begin,end); }); });
        } catch (...) { showError("字节范围无效。"); }
    });
    action("复制选区\tCtrl+C",[this] { copySelection(); });
    action("剪切选区\tCtrl+X",[this] { copySelection(true); });
    action("删除选区",[this] { replaceSelectionText({}); });
    action("导出选区…",[this] {
        wxFileDialog dialog(this,"导出选区（新文件，原始编码字节）",{},"selection.txt","所有文件|*",wxFD_SAVE);
        if (dialog.ShowModal() == wxID_OK) exportSelection(DiskEditorUI::utf8(dialog.GetPath()));
    });
    action("撤销\tCtrl+Z",[this] {
        editor_->send(SCI_UNDO);
    });
    action("重做\tCtrl+Shift+Z",[this] {
        editor_->send(SCI_REDO);
    });
    bar->Append(menu,"编辑");
}
