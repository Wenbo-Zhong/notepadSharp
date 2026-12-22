#pragma once
#include "DiskNavigation.h"
#include "ResourceLimits.h"
#include "Scintilla.h"

struct DiskSelection {
    uint64_t anchor = 0,caret = 0;
    uint64_t anchorSpace = 0,caretSpace = 0;
    uint64_t anchorByte = 0,caretByte = 0;
    uint64_t begin() const { return std::min(anchor,caret); }
    uint64_t end() const { return std::max(anchor,caret); }
    bool empty() const { return anchor == caret && anchorByte == caretByte && anchorSpace == caretSpace; }
};
struct DiskSelections {
    std::vector<DiskSelection> ranges;
    size_t main = 0;
    int mode = SC_SEL_STREAM;
    DiskSelection rectangle;
    bool moveExtends = false;
    bool rectangular() const { return mode == SC_SEL_RECTANGLE || mode == SC_SEL_THIN; }
    bool virtualSpace() const {
        return std::any_of(ranges.begin(),ranges.end(),[](const auto &r) { return r.anchorSpace || r.caretSpace; });
    }
    bool empty() const { return ranges.empty(); }
};
template<class Send,class Map>
DiskSelections captureDiskSelections(Send send,Map map) {
    DiskSelections state;
    state.main = static_cast<size_t>(send(SCI_GETMAINSELECTION,0,0));
    state.mode = static_cast<int>(send(SCI_GETSELECTIONMODE,0,0));
    state.moveExtends = send(SCI_GETMOVEEXTENDSSELECTION,0,0) != 0;
    for (intptr_t n = 0,count = send(SCI_GETSELECTIONS,0,0);n < count;++n)
        state.ranges.push_back({map(send(SCI_GETSELECTIONNANCHOR,n,0)),map(send(SCI_GETSELECTIONNCARET,n,0)),
            uint64_t(send(SCI_GETSELECTIONNANCHORVIRTUALSPACE,n,0)),uint64_t(send(SCI_GETSELECTIONNCARETVIRTUALSPACE,n,0))});
    if (state.rectangular()) state.rectangle = {
        map(send(SCI_GETRECTANGULARSELECTIONANCHOR,0,0)),map(send(SCI_GETRECTANGULARSELECTIONCARET,0,0)),
        uint64_t(send(SCI_GETRECTANGULARSELECTIONANCHORVIRTUALSPACE,0,0)),
        uint64_t(send(SCI_GETRECTANGULARSELECTIONCARETVIRTUALSPACE,0,0))};
    return state;
}
template<class Send,class Map>
void restoreDiskSelections(Send send,Map map,const DiskSelections &state,bool rectangle = true) {
    if (state.empty()) return;
    send(SCI_CHANGESELECTIONMODE,SC_SEL_STREAM,0);
    for (size_t n = 0;n < state.ranges.size();++n) {
        const auto &r = state.ranges[n];
        if (!n) send(SCI_SETSELECTION,map(r.caret),map(r.anchor));
        else {
            const auto temporary = send(SCI_GETLENGTH,0,0)+1;
            send(SCI_ADDSELECTION,temporary,temporary);
            send(SCI_SETSELECTIONNANCHOR,n,map(r.anchor)); send(SCI_SETSELECTIONNCARET,n,map(r.caret));
        }
        send(SCI_SETSELECTIONNANCHORVIRTUALSPACE,n,r.anchorSpace);
        send(SCI_SETSELECTIONNCARETVIRTUALSPACE,n,r.caretSpace);
    }
    send(SCI_SETMAINSELECTION,state.main,0);
    if (state.rectangular() && rectangle) {
        send(SCI_CHANGESELECTIONMODE,state.mode,0);
        send(SCI_SETRECTANGULARSELECTIONANCHOR,map(state.rectangle.anchor),0);
        send(SCI_SETRECTANGULARSELECTIONCARET,map(state.rectangle.caret),0);
        send(SCI_SETRECTANGULARSELECTIONANCHORVIRTUALSPACE,state.rectangle.anchorSpace,0);
        send(SCI_SETRECTANGULARSELECTIONCARETVIRTUALSPACE,state.rectangle.caretSpace,0);
        if (state.mode == SC_SEL_THIN) send(SCI_CHANGESELECTIONMODE,SC_SEL_THIN,0);
        // Rectangle setters regenerate ranges in rectangle mode even for a saved
        // thin shape. Preserve the native vector after restoring its descriptor.
        if (state.mode == SC_SEL_THIN) {
            while (static_cast<size_t>(send(SCI_GETSELECTIONS,0,0)) > state.ranges.size())
                send(SCI_DROPSELECTIONN,send(SCI_GETSELECTIONS,0,0)-1,0);
        }
        if (state.mode == SC_SEL_THIN) for (size_t n = 0;n < state.ranges.size();++n) {
            const auto &r = state.ranges[n];
            if (n >= static_cast<size_t>(send(SCI_GETSELECTIONS,0,0)))
                send(SCI_ADDSELECTION,send(SCI_GETLENGTH,0,0)+1,send(SCI_GETLENGTH,0,0)+1);
            send(SCI_SETSELECTIONNANCHOR,n,map(r.anchor)); send(SCI_SETSELECTIONNCARET,n,map(r.caret));
            send(SCI_SETSELECTIONNANCHORVIRTUALSPACE,n,r.anchorSpace);
            send(SCI_SETSELECTIONNCARETVIRTUALSPACE,n,r.caretSpace);
        }
        send(SCI_SETMAINSELECTION,state.main,0);
    } else if (!state.rectangular()) send(SCI_CHANGESELECTIONMODE,state.mode,0);
    send(SCI_SETMOVEEXTENDSSELECTION,state.moveExtends,0);
}
struct DiskEditSpan { DiskDocument::Match range; uint64_t length = 0; };
struct DiskClipboardPlan {
    std::string text;
    DiskSelections selection;
    std::unique_ptr<DiskDocument::Adoption> adoption;
    bool publish = false;
    bool rectangular = false;
    std::vector<DiskEditSpan> edits;
};
bool readDiskSelectionText(const DiskDocument &document,const DiskSelection &selection,uint64_t maximum,
    std::string &text,DiskDocument::Progress &progress,std::string &error);
// Stage deletion and undo data before the caller publishes the system clipboard.
bool prepareDiskClipboard(const DiskDocument &document,const DiskSelections &selection,
    const DiskNavigationRequest &request,DiskClipboardPlan &result,const ResourceLimits &limits,
    DiskDocument::Progress &progress,std::string &error);
// Both inputs and results retain source-byte positions, including noncanonical legacy encodings.
bool selectDiskOccurrences(const DiskDocument &document,const DiskSelections &selection,bool each,
    DiskSelections &result,const ResourceLimits &limits,DiskDocument::Progress &progress,std::string &error,int flags = 0);
DiskSelections dropDiskSelection(DiskSelections selection,size_t index);
bool editDiskSelections(DiskDocument &document,const DiskSelections &selection,const DiskNavigationRequest &request,
    DiskSelections &result,const ResourceLimits &limits,DiskDocument::Progress &progress,std::string &error,
    std::vector<DiskEditSpan> *spans = nullptr);
DiskSelections addDiskSelection(DiskSelections selection,const DiskSelection &range,bool trimMain = true);
DiskSelections replaceDiskMainSelection(DiskSelections selection,const DiskSelection &range,bool trimOthers);
void removeDuplicateDiskCarets(DiskSelections &selection);
struct DiskTransformRequest;
bool transformDiskSelections(DiskDocument &document,const DiskSelections &selection,const DiskTransformRequest &request,
    DiskSelections &result,DiskDocument::Progress &progress,std::string &error);
