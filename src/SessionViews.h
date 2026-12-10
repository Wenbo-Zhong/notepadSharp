#pragma once
#include "Scintilla.h"
#include "ResourceLimits.h"
#include "TabPlacement.h"
#include "ViewSync.h"
#include <array>
#include <functional>
#include <iomanip>
#include <istream>
#include <ostream>
#include <sstream>
#include <vector>

struct SessionSelection {
    intptr_t anchor = 0,caret = 0,anchorSpace = 0,caretSpace = 0;
};
struct SessionView {
    std::vector<SessionSelection> selections;
    size_t main = 0;
    int mode = SC_SEL_STREAM, zoom = 0, direction = SC_BIDIRECTIONAL_DISABLED;
    int virtualSpace = 0,multiPaste = SC_MULTIPASTE_ONCE;
    bool multiple = true,typing = true,overtype = false;
    SessionSelection rectangle;
    intptr_t firstLine = 0,xOffset = 0;
    std::vector<intptr_t> folded;
    std::vector<std::pair<intptr_t,intptr_t>> hidden;
};
struct SessionViews {
    std::array<SessionView,2> views;
    bool dual = false,horizontal = false,secondary = false,map = false,sync = false;
    ViewSync synchronization;
    std::vector<intptr_t> bookmarks;
    TabPlacement tabs;
};
using SessionSend = std::function<intptr_t(unsigned,uintptr_t,intptr_t)>;

inline SessionViews absentSessionViews(SessionViews state) {
    state.bookmarks.clear();
    for (auto &view : state.views) {
        for (auto &range : view.selections) range = {};
        if (view.selections.empty()) view.selections.push_back({});
        view.rectangle = {};
        view.firstLine = view.xOffset = 0;
        view.folded.clear(); view.hidden.clear();
    }
    return state;
}

inline SessionView captureSessionView(const SessionSend &send) {
    const auto get = [&](unsigned m,uintptr_t w = 0) { return send(m,w,0); };
    SessionView state;
    state.mode = static_cast<int>(get(SCI_GETSELECTIONMODE));
    state.zoom = static_cast<int>(get(SCI_GETZOOM));
    state.direction = static_cast<int>(get(SCI_GETBIDIRECTIONAL));
    state.main = static_cast<size_t>(get(SCI_GETMAINSELECTION));
    state.virtualSpace = static_cast<int>(get(SCI_GETVIRTUALSPACEOPTIONS));
    state.multiPaste = static_cast<int>(get(SCI_GETMULTIPASTE));
    state.multiple = get(SCI_GETMULTIPLESELECTION); state.typing = get(SCI_GETADDITIONALSELECTIONTYPING);
    state.overtype = get(SCI_GETOVERTYPE);
    for (intptr_t n = 0,count = get(SCI_GETSELECTIONS);n < count;++n)
        state.selections.push_back({get(SCI_GETSELECTIONNANCHOR,n),get(SCI_GETSELECTIONNCARET,n),
            get(SCI_GETSELECTIONNANCHORVIRTUALSPACE,n),get(SCI_GETSELECTIONNCARETVIRTUALSPACE,n)});
    state.rectangle = {get(SCI_GETRECTANGULARSELECTIONANCHOR),get(SCI_GETRECTANGULARSELECTIONCARET),
        get(SCI_GETRECTANGULARSELECTIONANCHORVIRTUALSPACE),get(SCI_GETRECTANGULARSELECTIONCARETVIRTUALSPACE)};
    state.firstLine = get(SCI_GETFIRSTVISIBLELINE); state.xOffset = get(SCI_GETXOFFSET);
    intptr_t begin = -1;
    for (intptr_t n = 0,count = get(SCI_GETLINECOUNT);n < count;++n) {
        if ((get(SCI_GETFOLDLEVEL,n)&SC_FOLDLEVELHEADERFLAG) && !get(SCI_GETFOLDEXPANDED,n))
            state.folded.push_back(n);
        if (!get(SCI_GETLINEVISIBLE,n)) { if (begin < 0) begin = n; }
        else if (begin >= 0) { state.hidden.emplace_back(begin,n-1); begin = -1; }
    }
    if (begin >= 0) state.hidden.emplace_back(begin,get(SCI_GETLINECOUNT)-1);
    return state;
}
inline void restoreSessionView(const SessionSend &send,const SessionView &state) {
    const auto set = [&](unsigned m,uintptr_t w = 0,intptr_t l = 0) { return send(m,w,l); };
    const auto length = set(SCI_GETLENGTH),lines = set(SCI_GETLINECOUNT);
    const auto pos = [&](intptr_t p) { return std::min(p,length); };
    set(SCI_SETZOOM,state.zoom); set(SCI_SETBIDIRECTIONAL,state.direction);
    set(SCI_COLOURISE,0,-1);
    set(SCI_SHOWLINES,0,lines-1);
    set(SCI_FOLDALL,SC_FOLDACTION_EXPAND);
    for (auto line : state.folded)
        if (line < lines && (set(SCI_GETFOLDLEVEL,line)&SC_FOLDLEVELHEADERFLAG))
            set(SCI_FOLDLINE,line,SC_FOLDACTION_CONTRACT);
    for (const auto &range : state.hidden)
        if (range.first < lines) set(SCI_HIDELINES,range.first,std::min(range.second,lines-1));
    set(SCI_CLEARSELECTIONS);
    set(SCI_SETSELECTIONMODE,SC_SEL_STREAM);
    set(SCI_SETVIRTUALSPACEOPTIONS,state.virtualSpace); set(SCI_SETMULTIPASTE,state.multiPaste);
    set(SCI_SETMULTIPLESELECTION,state.multiple); set(SCI_SETADDITIONALSELECTIONTYPING,state.typing);
    set(SCI_SETOVERTYPE,state.overtype);
    for (size_t n = 0;n < state.selections.size();++n) {
        const auto &s = state.selections[n];
        if (!n) set(SCI_SETSELECTION,pos(s.caret),pos(s.anchor));
        else {
            set(SCI_ADDSELECTION,length+1,length+1);
            set(SCI_SETSELECTIONNANCHOR,n,pos(s.anchor)); set(SCI_SETSELECTIONNCARET,n,pos(s.caret));
        }
        set(SCI_SETSELECTIONNANCHORVIRTUALSPACE,n,s.anchorSpace);
        set(SCI_SETSELECTIONNCARETVIRTUALSPACE,n,s.caretSpace);
    }
    set(SCI_SETMAINSELECTION,state.main);
    // Setting a line selection mode does not normalize saved directional endpoints.
    set(SCI_SETSELECTIONMODE,state.mode);
    if (state.mode == SC_SEL_RECTANGLE || state.mode == SC_SEL_THIN) {
        set(SCI_SETRECTANGULARSELECTIONANCHOR,pos(state.rectangle.anchor));
        set(SCI_SETRECTANGULARSELECTIONCARET,pos(state.rectangle.caret));
        set(SCI_SETRECTANGULARSELECTIONANCHORVIRTUALSPACE,state.rectangle.anchorSpace);
        set(SCI_SETRECTANGULARSELECTIONCARETVIRTUALSPACE,state.rectangle.caretSpace);
        if (state.mode == SC_SEL_THIN) set(SCI_SETSELECTIONMODE,SC_SEL_THIN);
        if (state.mode == SC_SEL_THIN) {
            while (static_cast<size_t>(set(SCI_GETSELECTIONS)) > state.selections.size())
                set(SCI_DROPSELECTIONN,set(SCI_GETSELECTIONS)-1);
        }
        if (state.mode == SC_SEL_THIN) for (size_t n = 0;n < state.selections.size();++n) {
            const auto &s = state.selections[n];
            if (n >= static_cast<size_t>(set(SCI_GETSELECTIONS))) set(SCI_ADDSELECTION,length+1,length+1);
            set(SCI_SETSELECTIONNANCHOR,n,pos(s.anchor)); set(SCI_SETSELECTIONNCARET,n,pos(s.caret));
            set(SCI_SETSELECTIONNANCHORVIRTUALSPACE,n,s.anchorSpace);
            set(SCI_SETSELECTIONNCARETVIRTUALSPACE,n,s.caretSpace);
        }
        set(SCI_SETMAINSELECTION,state.main);
    }
    set(SCI_SETFIRSTVISIBLELINE,state.firstLine);
    set(SCI_SETXOFFSET,state.xOffset);
}
inline bool writeSessionViews(std::ostream &out,const SessionViews &state) {
    out << state.dual << ' ' << state.horizontal << ' ' << state.secondary << ' ' << state.map << ' ' << state.sync;
    if (state.tabs.present) { out << " Tabs1 "; writeTabPlacement(out,state.tabs); }
    out << " Sync1 "; writeViewSync(out,state.synchronization);
    out << '\n';
    for (const auto &v : state.views) {
        out << v.selections.size() << ' ' << v.main << ' ' << v.mode << ' ' << v.firstLine << ' ' << v.xOffset << ' '
            << v.virtualSpace << ' ' << v.multiPaste << ' ' << v.multiple << ' ' << v.typing << ' ' << v.overtype
            << " View1 " << v.zoom << ' ' << v.direction << '\n';
        const auto range = [&](const SessionSelection &s) {
            out << s.anchor << ' ' << s.caret << ' ' << s.anchorSpace << ' ' << s.caretSpace << '\n';
        };
        range(v.rectangle);
        for (const auto &s : v.selections) range(s);
        out << v.folded.size() << ' ' << v.hidden.size() << '\n';
        for (auto n : v.folded) out << n << '\n';
        for (const auto &r : v.hidden) out << r.first << ' ' << r.second << '\n';
    }
    out << state.bookmarks.size() << '\n';
    for (auto line : state.bookmarks) out << line << '\n';
    return bool(out);
}
inline bool readSessionViews(std::istream &in,SessionViews &state,const ResourceLimits &limits,
                             intptr_t length = INTPTR_MAX,intptr_t lines = INTPTR_MAX) {
    if (!(in >> state.dual >> state.horizontal >> state.secondary >> state.map >> state.sync) ||
        (!state.dual && state.secondary)) return false;
    std::string suffix;
    if (!std::getline(in,suffix)) return false;
    std::istringstream metadata(suffix);
    std::string tag;
    state.synchronization.vertical = state.synchronization.horizontal = state.sync;
    while (metadata >> tag) {
        if (tag == "Tabs1") { if (!readTabPlacement(metadata,state.tabs)) return false; }
        else if (tag == "Sync1") { if (!readViewSync(metadata,state.synchronization)) return false; }
        else return false;
    }
    const auto range = [&](SessionSelection &s,bool unset = false) {
        return bool(in >> s.anchor >> s.caret >> s.anchorSpace >> s.caretSpace) &&
            ((s.anchor >= 0 && s.caret >= 0 && s.anchor <= length && s.caret <= length) ||
                (unset && s.anchor == -1 && s.caret == -1 && !s.anchorSpace && !s.caretSpace)) &&
            s.anchorSpace >= 0 && s.caretSpace >= 0 && s.anchorSpace <= INT32_MAX && s.caretSpace <= INT32_MAX;
    };
    const auto sorted = [&](std::vector<intptr_t> &out,size_t count) {
        intptr_t previous = -1;
        for (size_t n = 0;n < count;++n) {
            intptr_t line = 0;
            if (!(in >> line) || line <= previous || line >= lines) return false;
            previous = line; out.push_back(line);
        }
        return true;
    };
    for (auto &v : state.views) {
        size_t count = 0,folds = 0,hidden = 0;
        if (!(in >> count >> v.main >> v.mode >> v.firstLine >> v.xOffset >>
                v.virtualSpace >> v.multiPaste >> v.multiple >> v.typing >> v.overtype) ||
            !count || count > size_t(limits.selectionCount) || v.main >= count || v.mode < 0 || v.mode > SC_SEL_THIN ||
            v.virtualSpace < 0 || v.virtualSpace > 7 || v.multiPaste < 0 || v.multiPaste > SC_MULTIPASTE_EACH ||
            v.firstLine < 0 || v.firstLine > INT32_MAX || v.xOffset < 0 || v.xOffset > INT32_MAX ||
            !std::getline(in,suffix)) return false;
        std::istringstream viewMetadata(suffix);
        if (viewMetadata >> tag) {
            if (tag != "View1" || !(viewMetadata >> v.zoom >> v.direction) || v.zoom < -10 || v.zoom > 100 ||
                v.direction < SC_BIDIRECTIONAL_DISABLED || v.direction > SC_BIDIRECTIONAL_R2L || (viewMetadata >> tag)) return false;
        }
        if (!range(v.rectangle,v.mode != SC_SEL_RECTANGLE && v.mode != SC_SEL_THIN)) return false;
        for (size_t n = 0;n < count;++n) {
            SessionSelection s; if (!range(s)) return false; v.selections.push_back(s);
        }
        if (!(in >> folds >> hidden) || folds > size_t(limits.syntaxFolds) || hidden > size_t(limits.syntaxFolds) ||
            !sorted(v.folded,folds)) return false;
        intptr_t previous = 0;
        for (size_t n = 0;n < hidden;++n) {
            intptr_t first = 0,last = 0;
            if (!(in >> first >> last) || first <= previous || last < first || last >= lines) return false;
            previous = last; v.hidden.emplace_back(first,last);
        }
    }
    size_t bookmarks = 0;
    if (!(in >> bookmarks) ||
        bookmarks > ResourceLimits::mib(limits.sessionMetadataMiB)/sizeof(intptr_t) ||
        !sorted(state.bookmarks,bookmarks)) return false;
    size_t ranges = 0;
    intptr_t previous = -2;
    for (auto line : state.bookmarks) {
        if (line > previous+1 && ++ranges > size_t(limits.bookmarkRanges)) return false;
        previous = line;
    }
    return true;
}
