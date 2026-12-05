#pragma once

namespace DiskDisplay {
inline bool rectangle(unsigned value) {
    return value == SCI_LINEUPRECTEXTEND || value == SCI_LINEDOWNRECTEXTEND ||
        value == SCI_PAGEUPRECTEXTEND || value == SCI_PAGEDOWNRECTEXTEND;
}
inline bool message(unsigned value) {
    if (rectangle(value)) return true;
    switch (value) {
    case SCI_LINEUP: case SCI_LINEDOWN: case SCI_LINEUPEXTEND: case SCI_LINEDOWNEXTEND:
    case SCI_PAGEUP: case SCI_PAGEDOWN: case SCI_PAGEUPEXTEND: case SCI_PAGEDOWNEXTEND:
    case SCI_STUTTEREDPAGEUP: case SCI_STUTTEREDPAGEDOWN:
    case SCI_STUTTEREDPAGEUPEXTEND: case SCI_STUTTEREDPAGEDOWNEXTEND:
    case SCI_HOMEDISPLAY: case SCI_HOMEDISPLAYEXTEND:
    case SCI_VCHOMEDISPLAY: case SCI_VCHOMEDISPLAYEXTEND:
    case SCI_LINEENDDISPLAY: case SCI_LINEENDDISPLAYEXTEND:
    case SCI_HOMEWRAP: case SCI_HOMEWRAPEXTEND: case SCI_VCHOMEWRAP: case SCI_VCHOMEWRAPEXTEND:
    case SCI_LINEENDWRAP: case SCI_LINEENDWRAPEXTEND:
    case SCI_LINESCROLLDOWN: case SCI_LINESCROLLUP: return true;
    default: return false;
    }
}
inline bool extend(unsigned value) {
    if (rectangle(value)) return true;
    switch (value) {
    case SCI_LINEUPEXTEND: case SCI_LINEDOWNEXTEND: case SCI_PAGEUPEXTEND: case SCI_PAGEDOWNEXTEND:
    case SCI_STUTTEREDPAGEUPEXTEND: case SCI_STUTTEREDPAGEDOWNEXTEND:
    case SCI_HOMEDISPLAYEXTEND: case SCI_VCHOMEDISPLAYEXTEND: case SCI_LINEENDDISPLAYEXTEND:
    case SCI_HOMEWRAPEXTEND: case SCI_VCHOMEWRAPEXTEND: case SCI_LINEENDWRAPEXTEND: return true;
    default: return false;
    }
}
inline bool vertical(unsigned value) {
    return rectangle(value) || value == SCI_LINEUP || value == SCI_LINEDOWN || value == SCI_LINEUPEXTEND || value == SCI_LINEDOWNEXTEND ||
        value == SCI_PAGEUP || value == SCI_PAGEDOWN || value == SCI_PAGEUPEXTEND || value == SCI_PAGEDOWNEXTEND ||
        value == SCI_STUTTEREDPAGEUP || value == SCI_STUTTEREDPAGEDOWN ||
        value == SCI_STUTTEREDPAGEUPEXTEND || value == SCI_STUTTEREDPAGEDOWNEXTEND ||
        value == SCI_LINESCROLLDOWN || value == SCI_LINESCROLLUP;
}
struct Block { uint64_t begin = 0,end = 0; size_t start = 0,stop = 0; std::string bytes; };
struct Window {
    std::string text,styles;
    std::vector<Block> blocks;
    std::vector<std::pair<size_t,size_t>> hidden;
    intptr_t local(uint64_t raw,const std::string &encoding) const {
        for (const auto &b : blocks) if (raw >= b.begin && raw <= b.end) {
            std::string decoded,error; size_t consumed = 0;
            // Decode original bytes; legacy aliases must keep their exact offsets.
            if (!TextEncoding::decodeAvailable(b.bytes.substr(0,static_cast<size_t>(raw-b.begin)),
                    encoding == "UTF-8 BOM" ? "UTF-8" : encoding,decoded,consumed,error)) break;
            return static_cast<intptr_t>(b.start+decoded.size());
        }
        // A folded gap projects to the boundary between its visible neighbours.
        for (const auto &b : blocks) if (raw < b.begin) return static_cast<intptr_t>(b.start);
        return static_cast<intptr_t>(text.size());
    }
    uint64_t raw(intptr_t position,const std::string &encoding) const {
        const auto p = static_cast<size_t>(std::clamp<intptr_t>(position,0,text.size()));
        for (const auto &b : blocks) if (p >= b.start && p < b.stop) {
            std::string error; size_t original = 0;
            if (TextEncoding::originalPosition(b.bytes,encoding,p-b.start,original,error)) return b.begin+original;
        }
        return blocks.back().end;
    }
};
}

inline void DiskEditorFrame::displayNavigation(unsigned message) {
    if (busy_ || !document_ || hex_ || !DiskDisplay::message(message)) return;
    MacroStep step; step.message = message; appendMacro(step);
    const auto anchor = selectionAnchor(),caret = selectionCaret();
    const auto selections = globalSelections();
    const bool multiple = selections.ranges.size() > 1 || selections.rectangular() || selections.virtualSpace() ||
        DiskDisplay::rectangle(message);
    const auto dimensions = editor_->GetSize();
    const auto wrap = editor_->send(SCI_GETWRAPMODE),zoom = editor_->send(SCI_GETZOOM);
    if (displayPreference_.caret != caret || displayPreference_.version != document_->version() ||
        displayPreference_.width != dimensions.x || displayPreference_.wrap != wrap || displayPreference_.zoom != zoom)
        displayPreference_ = {};
    const auto left = editor_->send(SCI_GETMARGINLEFT)+editor_->send(SCI_GETMARGINWIDTHN,0)+
        editor_->send(SCI_GETMARGINWIDTHN,1)+editor_->send(SCI_GETMARGINWIDTHN,2)+editor_->send(SCI_GETMARGINWIDTHN,3);
    const auto topPosition = editor_->send(SCI_POSITIONFROMPOINTCLOSE,left,0);
    const auto topRaw = rawPosition(std::max<intptr_t>(0,topPosition));
    const auto xOffset = editor_->send(SCI_GETXOFFSET);
    // PageMove also scrolls a full screen. Keep another screen beyond its
    // destination so the temporary document does not clamp MaxScrollPos early.
    const auto context = static_cast<uint64_t>(std::max<intptr_t>(4,editor_->send(SCI_LINESONSCREEN)*2+4));
    auto result = std::make_shared<DiskDisplay::Window>();
    const auto syntax = syntaxCurrent() ? syntax_ : std::shared_ptr<DiskSyntax>{};
    const auto collapsed = collapsedSyntax_;
    const auto hidden = hiddenSyntax_;
    const size_t budget = displayBudget();
    applyPage([this,result,anchor,caret,selections,multiple,topRaw,xOffset,context,syntax,collapsed,hidden,message,dimensions,wrap,zoom,left,budget] {
        start([this,result,selections,context,syntax,collapsed,hidden,budget,message] {
            size_t originalTotal = 0;
            const bool rectangle = selections.rectangular() || DiskDisplay::rectangle(message);
            std::vector<std::pair<uint64_t,uint64_t>> folds;
            if (syntax) for (const auto &c : collapsed) {
                uint64_t end = 0;
                if (!syntax->lineFromPosition(c.second.end,end,error_)) return;
                if (!folds.empty() && c.first+1 < folds.back().second)
                    folds.back().second = std::max(folds.back().second,end+1);
                else folds.emplace_back(c.first+1,end+1);
            }
            if (syntax) for (const auto &range : hidden) {
                uint64_t first = 0,last = 0,begin = 0,end = 0; int level = 0;
                if (!syntax->lineFromPosition(range.begin,first,error_) ||
                    !syntax->lineFromPosition(range.end,last,error_) ||
                    !syntax->line(last,begin,end,level,error_)) return;
                if (begin != range.end) ++last;
                folds.emplace_back(first,last+1);
            }
            std::sort(folds.begin(),folds.end());
            std::vector<std::pair<uint64_t,uint64_t>> mergedFolds;
            for (const auto &range : folds) {
                if (!mergedFolds.empty() && range.first < mergedFolds.back().second-1)
                    mergedFolds.back().second = std::max(mergedFolds.back().second,range.second);
                else mergedFolds.push_back(range);
            }
            folds = std::move(mergedFolds);
            auto visible = [&](uint64_t line,bool backwards) {
                for (const auto &f : folds) if (line > f.first && line < f.second)
                    return backwards ? f.first : f.second;
                return line;
            };
            std::vector<std::pair<uint64_t,uint64_t>> ranges;
            for (const auto &selection : selections.ranges) {
                DiskDocument::Location location;
                if (!document_->location(selection.caret,location,progress_,error_)) return;
                auto line = visible(location.line,true),first = line;
                for (uint64_t n = 0;n < context && first > 1;++n) first = visible(first-1,true);
                uint64_t last = line;
                for (uint64_t n = 0;n < context && last < document_->lineCount();++n) last = visible(last+1,false);
                ranges.emplace_back(first,last);
            }
            if (DiskDisplay::rectangle(message)) {
                const auto &main = selections.ranges[selections.main];
                DiskDocument::Location a,c;
                if (!document_->location(main.anchor,a,progress_,error_) ||
                    !document_->location(main.caret,c,progress_,error_)) return;
                ranges.emplace_back(std::min(a.line,c.line),std::max(a.line,c.line));
            }
            std::sort(ranges.begin(),ranges.end());
            std::vector<std::pair<uint64_t,uint64_t>> merged;
            for (const auto &range : ranges) {
                if (!merged.empty() && range.first <= merged.back().second+1)
                    merged.back().second = std::max(merged.back().second,range.second);
                else merged.push_back(range);
            }
            for (const auto &bounds : merged) for (auto current = bounds.first;current <= bounds.second;) {
                if (progress_.cancel) { error_ = "已取消屏幕导航。"; return; }
                DiskDocument::Location begin,end;
                if (!document_->linePosition(current,1,begin,progress_,error_)) return;
                if (current < document_->lineCount()) {
                    if (!document_->linePosition(current+1,1,end,progress_,error_)) return;
                } else end.byte = document_->size();
                if (end.byte-begin.byte > budget-originalTotal || result->text.size() > budget) {
                    error_ = "屏幕导航上下文超过排版预算，请在资源限额中提高导航窗口。"; return;
                }
                DiskDisplay::Block block{begin.byte,end.byte,result->text.size(),0,{}};
                for (auto p = begin.byte;p < end.byte;) {
                    DiskDocument::Page page;
                    if (!document_->textPage(p,page,error_)) return;
                    if (page.end <= p) { error_ = "屏幕导航解码未前进。"; return; }
                    page.bytes.resize(static_cast<size_t>(std::min(page.end,end.byte)-p));
                    size_t consumed = 0;
                    if (!TextEncoding::decodeAvailable(page.bytes,
                            document_->encoding() == "UTF-8 BOM" ? "UTF-8" : document_->encoding(),
                            page.text,consumed,error_) || consumed != page.bytes.size()) return;
                    if (page.text.size() > budget-result->text.size()) {
                        error_ = "屏幕导航上下文超过排版预算，请在资源限额中提高导航窗口。"; return;
                    }
                    result->text += page.text; block.bytes += page.bytes; p = std::min(page.end,end.byte);
                }
                originalTotal += block.bytes.size();
                block.stop = result->text.size(); result->blocks.push_back(block);
                if (rectangle && std::any_of(folds.begin(),folds.end(),[&](const auto &fold) {
                        return current > fold.first && current < fold.second;
                    })) {
                    if (!result->hidden.empty() && result->hidden.back().second == block.start)
                        result->hidden.back().second = block.stop;
                    else result->hidden.emplace_back(block.start,block.stop);
                }
                if (syntax) {
                    uint64_t beginUtf8 = 0;
                    if (!syntax->source()->utf8Position(block.begin,beginUtf8,progress_,error_)) return;
                    for (size_t n = 0;n < block.stop-block.start;) {
                        std::string styles;
                        const auto count = std::min<size_t>(1024*1024,block.stop-block.start-n);
                        if (progress_.cancel || !syntax->styles(beginUtf8+n,count,styles,error_)) return;
                        result->styles += styles; n += count;
                    }
                }
                if (current == bounds.second) break;
                current = rectangle ? current+1 : visible(current+1,false);
            }
        },[this,result,anchor,caret,selections,multiple,topRaw,xOffset,message,dimensions,wrap,zoom,left] {
            if (!error_.empty() || progress_.cancel || result->blocks.empty()) return;
            wxFrame storage(nullptr,wxID_ANY,"Native display layout");
            EditorBridge layout(&storage);
            layout.SetSize(dimensions);
            layout.send(SCI_SETCODEPAGE,SC_CP_UTF8); layout.send(SCI_SETUNDOCOLLECTION,0);
            const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> source =
                [&](unsigned m,uintptr_t w,intptr_t l) { return editor_->send(m,w,l); };
            const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> send =
                [&](unsigned m,uintptr_t w,intptr_t l) { return layout.send(m,w,l); };
            NativePaste::copyStyles(source,send);
            for (int n = 0;n < 5;++n) layout.send(SCI_SETMARGINWIDTHN,n,editor_->send(SCI_GETMARGINWIDTHN,n));
            for (const auto &pair : {std::pair<unsigned,unsigned>{SCI_SETWRAPMODE,SCI_GETWRAPMODE},
                    {SCI_SETWRAPVISUALFLAGS,SCI_GETWRAPVISUALFLAGS},{SCI_SETWRAPVISUALFLAGSLOCATION,SCI_GETWRAPVISUALFLAGSLOCATION},
                    {SCI_SETWRAPSTARTINDENT,SCI_GETWRAPSTARTINDENT},{SCI_SETWRAPINDENTMODE,SCI_GETWRAPINDENTMODE},
                    {SCI_SETTABWIDTH,SCI_GETTABWIDTH},{SCI_SETZOOM,SCI_GETZOOM},
                     {SCI_SETVIRTUALSPACEOPTIONS,SCI_GETVIRTUALSPACEOPTIONS},
                    {SCI_SETHSCROLLBAR,SCI_GETHSCROLLBAR},{SCI_SETVSCROLLBAR,SCI_GETVSCROLLBAR}})
                layout.send(pair.first,editor_->send(pair.second));
            layout.send(SCI_SETMARGINLEFT,0,editor_->send(SCI_GETMARGINLEFT));
            layout.send(SCI_SETMARGINRIGHT,0,editor_->send(SCI_GETMARGINRIGHT));
            layout.send(SCI_ADDTEXT,result->text.size(),reinterpret_cast<intptr_t>(result->text.data()));
            if (!result->styles.empty()) {
                layout.send(SCI_STARTSTYLING); layout.send(SCI_SETSTYLINGEX,result->styles.size(),reinterpret_cast<intptr_t>(result->styles.data()));
            }
            layout.send(SCI_ENSUREVISIBLE,layout.send(SCI_GETLINECOUNT)-1);
            for (const auto &range : result->hidden) if (range.first < range.second)
                layout.send(SCI_HIDELINES,layout.send(SCI_LINEFROMPOSITION,range.first),
                    layout.send(SCI_LINEFROMPOSITION,range.second-1));
            const auto at = result->local(caret,document_->encoding());
            const auto localAnchor = result->local(anchor,document_->encoding());
            const bool vertical = DiskDisplay::vertical(message);
            // CHOOSECARETX has no setter for arbitrary pixels. Recreate the original
            // physical line, choose its exact glyph position, then remove it through
            // ReplaceTarget (which preserves Scintilla's lastXChosen).
            if (vertical && !displayPreference_.text.empty()) {
                const auto begin = layout.send(SCI_GETLENGTH);
                const std::string extra = "\n"+displayPreference_.text;
                layout.send(SCI_APPENDTEXT,extra.size(),reinterpret_cast<intptr_t>(extra.data()));
                if (!displayPreference_.styles.empty()) {
                    layout.send(SCI_STARTSTYLING,begin+1);
                    layout.send(SCI_SETSTYLINGEX,displayPreference_.styles.size(),reinterpret_cast<intptr_t>(displayPreference_.styles.data()));
                }
                layout.send(SCI_ENSUREVISIBLE,layout.send(SCI_GETLINECOUNT)-1);
                layout.send(SCI_SETSEL,begin+1+displayPreference_.position,begin+1+displayPreference_.position);
                layout.send(SCI_CHOOSECARETX);
                layout.send(SCI_SETTARGETSTART,begin); layout.send(SCI_SETTARGETEND,layout.send(SCI_GETLENGTH));
                layout.send(SCI_REPLACETARGET,0,reinterpret_cast<intptr_t>(""));
                layout.send(SCI_ENSUREVISIBLE,layout.send(SCI_GETLINECOUNT)-1);
                layout.send(SCI_SETANCHOR,localAnchor); layout.send(SCI_SETCURRENTPOS,at);
            } else {
                layout.send(SCI_SETSEL,localAnchor,at); layout.send(SCI_CHOOSECARETX);
                if (vertical) for (const auto &b : result->blocks) if (at >= static_cast<intptr_t>(b.start) &&
                        at <= static_cast<intptr_t>(b.stop)) {
                    displayPreference_.text = result->text.substr(b.start,b.stop-b.start);
                    displayPreference_.styles = result->styles.empty() ? "" : result->styles.substr(b.start,b.stop-b.start);
                    displayPreference_.position = at-b.start; break;
                }
            }
            if (multiple) {
                layout.send(SCI_SETMULTIPLESELECTION,editor_->send(SCI_GETMULTIPLESELECTION));
                layout.send(SCI_SETADDITIONALSELECTIONTYPING,editor_->send(SCI_GETADDITIONALSELECTIONTYPING));
                restoreDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return layout.send(m,w,l); },
                    [&](uint64_t p) { return result->local(p,document_->encoding()); },selections);
            }
            const auto height = std::max<intptr_t>(1,layout.send(SCI_TEXTHEIGHT));
            const auto top = result->local(topRaw,document_->encoding());
            const auto row = layout.send(SCI_LINEFROMPOSITION,top);
            const auto rowStart = layout.send(SCI_POSITIONFROMLINE,row);
            const auto first = layout.send(SCI_VISIBLEFROMDOCLINE,row)+
                (layout.send(SCI_POINTYFROMPOSITION,0,top)-layout.send(SCI_POINTYFROMPOSITION,0,rowStart))/height;
            layout.send(SCI_SETFIRSTVISIBLELINE,first); layout.send(SCI_SETXOFFSET,xOffset);
            layout.send(message);
            const auto target = result->raw(layout.send(SCI_GETCURRENTPOS),document_->encoding());
            const bool scroll = message == SCI_LINESCROLLUP || message == SCI_LINESCROLLDOWN;
            const auto nextAnchor = DiskDisplay::extend(message) || (scroll && layout.send(SCI_GETANCHOR) == localAnchor) ?
                anchor : result->raw(layout.send(SCI_GETANCHOR),document_->encoding());
            const auto topAt = layout.send(SCI_POSITIONFROMPOINTCLOSE,left,0);
            const auto nextTop = result->raw(std::max<intptr_t>(0,topAt),document_->encoding());
            displayPreference_.caret = target; displayPreference_.version = document_->version();
            displayPreference_.width = dimensions.x; displayPreference_.wrap = wrap; displayPreference_.zoom = zoom;
            if (!vertical) displayPreference_ = {};
            if (multiple) {
                DiskSelections next;
                const auto count = static_cast<size_t>(layout.send(SCI_GETSELECTIONS));
                if (count > static_cast<size_t>((playing_ ? macroLimits_ : limits_).selectionCount)) {
                    showError("屏幕导航产生的选区超过全文多选位置资源限额，文档保留。"); return;
                }
                for (size_t i = 0;i < count;++i) {
                    const auto &previous = selections.ranges[count == selections.ranges.size() ? i : selections.main];
                    const auto a = layout.send(SCI_GETSELECTIONNANCHOR,i),c = layout.send(SCI_GETSELECTIONNCARET,i);
                    const auto rawAnchor = a == result->local(previous.anchor,document_->encoding()) ?
                        previous.anchor : result->raw(a,document_->encoding());
                    next.ranges.push_back({rawAnchor,result->raw(c,document_->encoding())});
                }
                next.main = static_cast<size_t>(layout.send(SCI_GETMAINSELECTION));
                const auto native = captureDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return layout.send(m,w,l); },
                    [&](intptr_t p) { return result->raw(p,document_->encoding()); });
                next.mode = native.mode; next.rectangle = native.rectangle; next.moveExtends = native.moveExtends;
                for (size_t n = 0;n < next.ranges.size();++n) {
                    next.ranges[n].anchorSpace = native.ranges[n].anchorSpace;
                    next.ranges[n].caretSpace = native.ranges[n].caretSpace;
                }
                loadPage(nextTop,[this,next=std::move(next),xOffset] {
                    publishSelections(next); editor_->send(SCI_SETXOFFSET,xOffset); editor_->send(SCI_SETFIRSTVISIBLELINE,0);
                });
                return;
            }
            loadPage(nextTop,[this,target,nextAnchor,xOffset] {
                setSelection(nextAnchor,target); editor_->send(SCI_SETXOFFSET,xOffset);
                // The native layout already applied caret visibility policies.
                // Restoring the projected selection must not scroll a second time.
                editor_->send(SCI_SETFIRSTVISIBLELINE,0);
            });
        });
    });
}
