#pragma once
#include "DiskSelections.h"
#include <wx/clipbrd.h>
#include <wx/dataobj.h>
#include <wx/textbuf.h>
#include <functional>
#include <optional>
#ifdef __WXOSX__
#include <objc/runtime.h>
#include <objc/message.h>
#elif defined(__WXMSW__)
#include <wx/msw/wrapwin.h>
#endif

namespace NativePaste {
inline bool publishesClipboardText(const std::string &text) {
#ifdef __WXOSX__
    // Cocoa leaves the pasteboard unchanged for an empty native copy.
    return !text.empty();
#else
    return true;
#endif
}
inline bool rawFormat(bool html,std::string &text,uint64_t budget,std::string &error) {
    wxTheClipboard->UsePrimarySelection(false);
    if (!wxTheClipboard->Open()) { error = "无法打开系统剪贴板。"; return false; }
#ifdef __WXOSX__
    const wxDataFormat format(html ? "public.html" : "public.rtf");
#elif defined(__WXMSW__)
    const wxDataFormat format(html ? "HTML Format" : "Rich Text Format");
#else
    const wxDataFormat format(html ? "text/html" : "text/rtf");
#endif
    wxCustomDataObject data(format);
    const bool supported = wxTheClipboard->IsSupported(format);
    const bool obtained = supported && wxTheClipboard->GetData(data);
    wxTheClipboard->Close();
    if (!obtained) { if (supported) error = "无法读取剪贴板源码格式。"; return false; }
    if (data.GetSize() > budget) { error = "剪贴板源码超过选区文本资源限额，文档保留。"; return false; }
    text.assign(data.GetSize() ? static_cast<const char *>(data.GetData()) : "",data.GetSize());
    const auto nul = text.find('\0');
    if (nul != std::string::npos) text.resize(nul);
    return true;
}
inline std::optional<uint64_t> clipboardRevision() {
#ifdef __WXOSX__
    auto cls = objc_getClass("NSPasteboard");
    if (!cls) return {};
    auto board = reinterpret_cast<id(*)(id,SEL)>(objc_msgSend)(
        reinterpret_cast<id>(cls),sel_registerName("generalPasteboard"));
    if (!board) return {};
    return static_cast<uint64_t>(reinterpret_cast<long(*)(id,SEL)>(objc_msgSend)(
        board,sel_registerName("changeCount")));
#elif defined(__WXMSW__)
    return GetClipboardSequenceNumber();
#else
    return {};
#endif
}
inline wxDataFormat binaryFormat() { return wxDataFormat("NotepadSharp.BinaryText"); }
inline void addBinaryFormat(wxDataObjectComposite &data,const std::string &text) {
    auto *binary = new wxCustomDataObject(binaryFormat());
    binary->SetData(text.size(),text.data()); data.Add(binary);
}
// Clipboard must be open. The private format preserves embedded NUL bytes.
inline bool clipboardText(std::string &text) {
    if (wxTheClipboard->IsSupported(binaryFormat())) {
        wxCustomDataObject binary(binaryFormat());
        if (!wxTheClipboard->GetData(binary)) return false;
        text.assign(static_cast<const char *>(binary.GetData()),binary.GetSize()); return true;
    }
#ifdef __WXOSX__
    // wx's text reader maps every CR to LF, including the CR in a CRLF pair.
    // Read the same NSString as ScintillaCocoa before converting paste EOLs.
    const auto boardClass = objc_getClass("NSPasteboard"),stringClass = objc_getClass("NSString");
    if (!boardClass || !stringClass) return false;
    const auto board = reinterpret_cast<id(*)(id,SEL)>(objc_msgSend)(
        reinterpret_cast<id>(boardClass),sel_registerName("generalPasteboard"));
    const auto type = reinterpret_cast<id(*)(id,SEL,const char *)>(objc_msgSend)(
        reinterpret_cast<id>(stringClass),sel_registerName("stringWithUTF8String:"),"public.utf8-plain-text");
    const auto value = reinterpret_cast<id(*)(id,SEL,id)>(objc_msgSend)(
        board,sel_registerName("stringForType:"),type);
    if (!value) return false;
    const auto bytes = reinterpret_cast<const char *(*)(id,SEL)>(objc_msgSend)(value,sel_registerName("UTF8String"));
    const auto length = reinterpret_cast<unsigned long(*)(id,SEL,unsigned long)>(objc_msgSend)(
        value,sel_registerName("lengthOfBytesUsingEncoding:"),4); // NSUTF8StringEncoding
    if (!bytes && length) return false;
    text.assign(bytes ? bytes : "",length); return true;
#else
    wxTextDataObject data;
    if (!wxTheClipboard->GetData(data)) return false;
    const auto snapshot = data.GetText();
    const auto bytes = snapshot.ToUTF8();
    text.assign(bytes.data() ? bytes.data() : "",bytes.length()); return true;
#endif
}
inline uint64_t followingLines(const std::string &text) {
    size_t length = text.size();
    while (length && (text[length-1] == '\r' || text[length-1] == '\n')) --length;
    uint64_t lines = 2;
    for (size_t n = 0;n < length;++n) {
        if (text[n] == '\r') {
            ++lines;
            if (n+1 < length && text[n+1] == '\n') ++n;
        } else if (text[n] == '\n') ++lines;
    }
    return lines;
}
inline wxDataFormat rectangleFormat() { return wxDataFormat("NotepadSharp.RectangularText"); }
inline bool rectangularClipboard() {
    if (wxTheClipboard->IsSupported(rectangleFormat())) return true;
#ifdef __WXMSW__
    return wxTheClipboard->IsSupported(wxDataFormat("MSDEVColumnSelect"));
#elif defined(__WXGTK__)
    return wxTheClipboard->IsSupported(wxDataFormat("SECONDARY"));
#else
    return false;
#endif
}
inline void addRectangleFormat(wxDataObjectComposite &data) {
    auto *shape = new wxCustomDataObject(rectangleFormat());
    const char marker = 1; shape->SetData(1,&marker); data.Add(shape);
#ifdef __WXMSW__
    data.Add(new wxCustomDataObject(wxDataFormat("MSDEVColumnSelect")));
#elif defined(__WXGTK__)
    data.Add(new wxCustomDataObject(wxDataFormat("SECONDARY")));
#endif
}
template<class Send>
void copyStyles(Send source,Send target) {
    for (unsigned n = 0;n < 256;++n) {
        std::vector<char> font(static_cast<size_t>(std::max<intptr_t>(0,source(SCI_STYLEGETFONT,n,0)))+1);
        source(SCI_STYLEGETFONT,n,reinterpret_cast<intptr_t>(font.data()));
        target(SCI_STYLESETFONT,n,reinterpret_cast<intptr_t>(font.data()));
        for (const auto &pair : {std::pair<unsigned,unsigned>{SCI_STYLESETSIZEFRACTIONAL,SCI_STYLEGETSIZEFRACTIONAL},
                {SCI_STYLESETWEIGHT,SCI_STYLEGETWEIGHT},{SCI_STYLESETITALIC,SCI_STYLEGETITALIC},
                {SCI_STYLESETUNDERLINE,SCI_STYLEGETUNDERLINE},{SCI_STYLESETVISIBLE,SCI_STYLEGETVISIBLE},
                {SCI_STYLESETCHANGEABLE,SCI_STYLEGETCHANGEABLE},{SCI_STYLESETCHARACTERSET,SCI_STYLEGETCHARACTERSET},
                {SCI_STYLESETCASE,SCI_STYLEGETCASE}})
            target(pair.first,n,source(pair.second,n,0));
    }
}
// Public-message adapter for wx Scintilla's ClearSelection, InsertPaste and
// PasteRectangular. The caller owns the frozen UTF-8 text and stages mutations.
template<class Send,class Continue>
bool apply(Send send,const std::string &text,bool rectangle,uint64_t budget,Continue proceed,std::string &error) {
    const auto get = [&](unsigned m,uintptr_t w = 0,intptr_t l = 0) { return send(m,w,l); };
    if (text.size() > budget) { error = "粘贴文本超过选区文本资源限额，文档保留。"; return false; }
    if (get(SCI_GETREADONLY)) return true;
#ifdef __WXOSX__
    // ScintillaCocoa::Paste returns before clearing selections for empty text.
    if (text.empty()) return true;
#endif
    const auto check = [&] {
        if (!error.empty()) return false;
        if (!proceed()) { error = "粘贴已取消，文档保留。"; return false; }
        return true;
    };
    const auto protectedRange = [&](intptr_t a,intptr_t c) {
        for (auto p = std::min(a,c);p < std::max(a,c);++p)
            if (!get(SCI_STYLEGETCHANGEABLE,get(SCI_GETSTYLEAT,p))) return true;
        return false;
    };
    auto state = captureDiskSelections(send,[](intptr_t p) { return uint64_t(p); });
    const bool each = get(SCI_GETMULTIPASTE) == SC_MULTIPASTE_EACH;
#ifdef __WXOSX__
    const bool retainSelections = false; // Cocoa calls ClearSelection(false).
#else
    const bool retainSelections = each;
#endif
    if (!state.rectangular() && !retainSelections && !get(SCI_GETADDITIONALSELECTIONTYPING) && state.ranges.size() > 1) {
        state.ranges = {state.ranges[state.main]}; state.main = 0;
        restoreDiskSelections(send,[](uint64_t p) { return intptr_t(p); },state);
    }
    // SCI_CLEAR calls ClearSelection. Windows/GTK retain multiple ranges for
    // SC_MULTIPASTE_EACH; Cocoa first filters them using the typing preference.
    const bool nonempty = std::any_of(state.ranges.begin(),state.ranges.end(),[](const auto &r) { return !r.empty(); });
    if (!check()) return false;
    if (nonempty) {
        const auto typing = get(SCI_GETADDITIONALSELECTIONTYPING);
        if (retainSelections) get(SCI_SETADDITIONALSELECTIONTYPING,1);
        get(SCI_CLEAR);
        get(SCI_SETADDITIONALSELECTIONTYPING,typing);
    }
    auto cleared = captureDiskSelections(send,[](intptr_t p) { return uint64_t(p); });
    if (!nonempty && cleared.rectangular()) {
        const auto &first = cleared.ranges.front(),&last = cleared.ranges.back();
        const auto &r = state.rectangle;
        const bool reversed = std::make_pair(r.caret,r.caretSpace) < std::make_pair(r.anchor,r.anchorSpace);
        cleared.rectangle = reversed ? DiskSelection{first.anchor,last.caret,first.anchorSpace,last.caretSpace} :
            DiskSelection{first.caret,last.anchor,first.caretSpace,last.anchorSpace};
        cleared.mode = SC_SEL_THIN;
    }
    if (!nonempty) {
        removeDuplicateDiskCarets(cleared);
        restoreDiskSelections(send,[](uint64_t p) { return intptr_t(p); },cleared);
    }
    uint64_t output = 0;
    const auto insert = [&](intptr_t p,const std::string &bytes) {
        if (!check()) return false;
        if (bytes.size() > budget-output) { error = "粘贴输出超过选区文本资源限额，文档保留。"; return false; }
        const auto before = get(SCI_GETLENGTH);
        get(SCI_SETTARGETSTART,p); get(SCI_SETTARGETEND,p);
        get(SCI_REPLACETARGET,bytes.size(),reinterpret_cast<intptr_t>(bytes.data()));
        output += bytes.size();
        if (!check()) return false;
        if (get(SCI_GETLENGTH)-before != static_cast<intptr_t>(bytes.size())) {
            error = "原生粘贴插入未完成，文档保留。"; return false;
        }
        return true;
    };
    const auto realize = [&](intptr_t p,intptr_t space) {
        if (space <= 0) return p;
        if (static_cast<uint64_t>(space) > budget-output || !check()) {
            if (error.empty()) error = "粘贴虚拟列超过选区文本资源限额，文档保留。";
            return intptr_t(-1);
        }
        const auto line = get(SCI_LINEFROMPOSITION,p);
        if (get(SCI_GETLINEINDENTPOSITION,line) == p) {
            const auto before = get(SCI_GETLENGTH);
            get(SCI_SETLINEINDENTATION,line,get(SCI_GETLINEINDENTATION,line)+space);
            output += static_cast<uint64_t>(std::max<intptr_t>(0,get(SCI_GETLENGTH)-before));
            return check() ? get(SCI_GETLINEINDENTPOSITION,line) : intptr_t(-1);
        }
        return insert(p,std::string(static_cast<size_t>(space),' ')) ? p+space : intptr_t(-1);
    };
    if (!rectangle) {
        if (!each) {
            const auto &r = cleared.rectangular() ? cleared.rectangle : cleared.ranges[cleared.main];
            const bool reversed = std::make_pair(r.caret,r.caretSpace) < std::make_pair(r.anchor,r.anchorSpace);
            const auto p = realize(reversed ? r.caret : r.anchor,reversed ? r.caretSpace : r.anchorSpace);
            if (p < 0 || !insert(p,text)) return false;
            if (!text.empty()) get(SCI_SETEMPTYSELECTION,p+text.size());
        } else for (size_t n = 0,count = get(SCI_GETSELECTIONS);n < count;++n) {
            const auto a = get(SCI_GETSELECTIONNANCHOR,n),c = get(SCI_GETSELECTIONNCARET,n);
            if (protectedRange(a,c)) continue;
            const auto p = realize(std::min(a,c),get(SCI_GETSELECTIONNCARETVIRTUALSPACE,n));
            if (p < 0 || !insert(p,text)) return false;
            if (!text.empty()) {
                get(SCI_SETSELECTIONNANCHOR,n,p+text.size()); get(SCI_SETSELECTIONNCARET,n,p+text.size());
            }
            get(SCI_SETSELECTIONNANCHORVIRTUALSPACE,n,0); get(SCI_SETSELECTIONNCARETVIRTUALSPACE,n,0);
        }
        return check();
    }
    for (const auto &r : cleared.ranges) if (protectedRange(r.anchor,r.caret)) return true;
    const auto &r = cleared.rectangular() ? cleared.rectangle : cleared.ranges[cleared.main];
    const bool reversed = std::make_pair(r.caret,r.caretSpace) < std::make_pair(r.anchor,r.anchorSpace);
    const auto origin = reversed ? r.caret : r.anchor,space = reversed ? r.caretSpace : r.anchorSpace;
    get(SCI_SETEMPTYSELECTION,origin);
    auto p = realize(origin,space);
    if (p < 0) return false;
    auto line = get(SCI_LINEFROMPOSITION,p);
    const auto x = get(SCI_POINTXFROMPOSITION,0,p);
    size_t length = text.size();
    while (length && (text[length-1] == '\r' || text[length-1] == '\n')) --length;
    for (size_t at = 0;at < length;) {
        auto end = at;
        while (end < length && text[end] != '\r' && text[end] != '\n') ++end;
        if (end > at && !insert(p,text.substr(at,end-at))) return false;
        if (end == length) break;
        at = end+1;
        if (text[end] == '\r' && at < length && text[at] == '\n') ++at;
        if (++line >= get(SCI_GETLINECOUNT)) {
            const auto eol = get(SCI_GETEOLMODE);
            if (!insert(get(SCI_GETLENGTH),eol == SC_EOL_CRLF ? "\r\n" : eol == SC_EOL_CR ? "\r" : "\n")) return false;
        }
        // PositionFromLineX selects the nearest character boundary, using the
        // actual style fonts. Rectangular paste follows physical document lines.
        auto low = get(SCI_POSITIONFROMLINE,line),high = get(SCI_GETLINEENDPOSITION,line);
        while (low < high) {
            auto mid = get(SCI_POSITIONBEFORE,(low+high)/2+1);
            if (mid < low) mid = low;
            if (get(SCI_POINTXFROMPOSITION,0,mid) < x) {
                const auto next = get(SCI_POSITIONAFTER,mid);
                if (next <= low) break;
                low = next;
            } else high = mid;
        }
        p = low;
        const auto previous = get(SCI_POSITIONBEFORE,p);
        if (previous >= get(SCI_POSITIONFROMLINE,line) &&
            x-get(SCI_POINTXFROMPOSITION,0,previous) < get(SCI_POINTXFROMPOSITION,0,p)-x) p = previous;
        while (get(SCI_POINTXFROMPOSITION,0,p) < x && at < length) {
            if (!insert(p," ")) return false;
            ++p;
        }
    }
    get(SCI_SETEMPTYSELECTION,origin);
    return check();
}
}
