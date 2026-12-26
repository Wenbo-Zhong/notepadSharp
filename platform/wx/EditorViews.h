#pragma once
#include "EditorBridge.h"
#include "SessionViews.h"
#include "ViewPreferences.h"
#include <wx/splitter.h>
#include <wx/sizer.h>
#include <wx/scrolbar.h>
#include <algorithm>

// Every view owns a reference to the same Scintilla document. Only the
// primary forwards document notifications; view-local events follow focus.
class EditorViews final : public wxPanel {
public:
    explicit EditorViews(wxWindow *parent, EditorBridge::Observer observer = {}, bool sharedDocument = true)
        : wxPanel(parent), observer_(std::move(observer)), sharedDocument_(sharedDocument) {
        splitter_ = new wxSplitterWindow(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxSP_LIVE_UPDATE);
        primary_ = new EditorBridge(splitter_, [this](const SCNotification &n) { notify(primary_, n); });
        secondary_ = new EditorBridge(splitter_, [this](const SCNotification &n) { notify(secondary_, n); });
        map_ = new EditorBridge(this);
        if (sharedDocument_) secondary_->SetDocPointer(primary_->GetDocPointer());
        map_->SetDocPointer(primary_->GetDocPointer());
        active_ = primary_;
        for (int n = 0;n < 2;++n) {
            auto *view = n ? secondary_ : primary_;
            panes_[n] = view;
            if (!sharedDocument_) {
                auto *pane = new wxPanel(splitter_);
                view->Reparent(pane);
                auto *row = new wxBoxSizer(wxHORIZONTAL);
                scrollbars_[n] = new wxScrollBar(pane,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxSB_VERTICAL);
                view->SetUseVerticalScrollBar(false);
                row->Add(view,1,wxEXPAND); row->Add(scrollbars_[n],0,wxEXPAND);
                pane->SetSizer(row); panes_[n] = pane;
            }
        }
        panes_[1]->Hide();
        splitter_->Initialize(panes_[0]);
        splitter_->SetMinimumPaneSize(80);
        splitter_->SetSashGravity(0.5);
        // Read-only belongs to the shared Document, not an individual view.
        // Keep the minimap non-editable through its input surface instead.
        map_->UsePopUp(SC_POPUP_NEVER);
        map_->Bind(wxEVT_CHAR, [](wxKeyEvent &) {});
        map_->Bind(wxEVT_KEY_DOWN, [](wxKeyEvent &) {});
        map_->Bind(wxEVT_CONTEXT_MENU, [](wxContextMenuEvent &) {});
        map_->Bind(wxEVT_MIDDLE_DOWN, [](wxMouseEvent &) {});
        map_->Bind(wxEVT_MIDDLE_UP, [](wxMouseEvent &) {});
        map_->Bind(wxEVT_STC_START_DRAG, [](wxStyledTextEvent &e) { e.SetDragResult(wxDragNone); });
        map_->Bind(wxEVT_STC_DO_DROP, [](wxStyledTextEvent &e) { e.SetDragResult(wxDragNone); e.SetDragText(""); });
        map_->SetCaretWidth(0);
        map_->SetUseHorizontalScrollBar(false);
        map_->SetUseVerticalScrollBar(false);
        map_->SetMinSize(wxSize(110, -1));
        map_->Hide();
        auto *sizer = new wxBoxSizer(wxHORIZONTAL);
        sizer->Add(splitter_, 1, wxEXPAND);
        sizer->Add(map_, 0, wxEXPAND);
        SetSizer(sizer);
        for (auto *view : {primary_, secondary_})
            view->Bind(wxEVT_SET_FOCUS, [this, view](wxFocusEvent &e) {
                if (focusObserver_) focusObserver_(view);
                if (view != active_ && activationRouter_) activationRouter_(view);
                else selectView(view);
                e.Skip();
            });
        for (auto *view : {primary_, secondary_})
            view->Bind(wxEVT_STC_ZOOM,[this,view](wxStyledTextEvent &) {
                if (updating_) return;
                updating_ = true;
                if (zoomObserver_) zoomObserver_(view);
                if (sync_.zoom && dual() && !externalSecondary_)
                    (view == primary_ ? secondary_ : primary_)->send(SCI_SETZOOM,view->send(SCI_GETZOOM));
                updating_ = false;
            });
        map_->Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent &) { if (active_) active_->SetFocus(); });
        map_->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &e) {
            if (previewingMap_) return;
            const auto position = map_->PositionFromPointClose(e.GetPosition().x, e.GetPosition().y);
            if (position >= 0) {
                active_->GotoLine(map_->LineFromPosition(position));
                active_->SetFocus();
            }
        });
    }
    EditorBridge *primary() const { return primary_; }
    EditorBridge *secondary() const { return secondary_; }
    EditorBridge *documentMap() const { return map_; }
    EditorBridge *activeView() const { return active_; }
    wxScrollBar *globalScrollbar(bool secondary) const { return scrollbars_[secondary ? 1 : 0]; }
    void setLineNumberPreferences(bool shown,bool dynamic) {
        managedLineNumbers_ = true; showLineNumbers_ = shown; dynamicLineNumbers_ = dynamic;
        for (auto *view : {primary_,secondary_})
            updateLineNumberMargin(sender(view),shown,dynamic);
    }
    void attachOverview(wxWindow *overview) { GetSizer()->Add(overview,0,wxEXPAND); Layout(); }
    void setActivationRouter(std::function<void(EditorBridge *)> router) { activationRouter_ = std::move(router); }
    void setFocusObserver(std::function<void(EditorBridge *)> observer) { focusObserver_ = std::move(observer); }
    void setScrollObserver(std::function<void(EditorBridge *)> observer) { scrollObserver_ = std::move(observer); }
    void setZoomObserver(std::function<void(EditorBridge *)> observer) { zoomObserver_ = std::move(observer); }
    void detachSecondary(wxWindow *parent,bool horizontal = false) {
        if (externalSecondary_) return;
        if (splitter_->IsSplit()) splitter_->Unsplit(panes_[1]);
        panes_[1]->Reparent(parent); panes_[1]->Show();
        externalSecondary_ = true; externalHorizontal_ = horizontal;
        Layout();
    }
    void attachSecondary() {
        if (!externalSecondary_) return;
        panes_[1]->Reparent(splitter_); panes_[1]->Hide();
        externalSecondary_ = false; selectView(primary_); Layout();
    }
    wxWindow *secondaryPane() const { return panes_[1]; }
    bool externalSecondary() const { return externalSecondary_; }
    void selectView(EditorBridge *view) {
        active_ = view;
        if (!sharedDocument_) map_->SetDocPointer(view->GetDocPointer());
    }
    void setKeyboardRouter(std::function<bool(wxKeyEvent &)> router) {
        if (!keyboardRouterInstalled_) {
            // Install after the owning document has added its local handlers.
            // User shortcuts and disabled defaults must run before those.
            for (auto *view : {primary_,secondary_})
                view->Bind(wxEVT_KEY_DOWN,[this](wxKeyEvent &e) {
                    if (!keyboardRouter_ || !keyboardRouter_(e)) e.Skip();
                });
            keyboardRouterInstalled_ = true;
        }
        keyboardRouter_ = std::move(router);
    }
    void focusEditor() { active_->SetFocus(); }
    void setDual(bool enabled, bool horizontal = false) {
        if (externalSecondary_) { externalHorizontal_ = horizontal; return; }
        if (enabled && splitter_->IsSplit() &&
            splitter_->GetSplitMode() == (horizontal ? wxSPLIT_HORIZONTAL : wxSPLIT_VERTICAL)) return;
        if (!enabled && !splitter_->IsSplit()) return;
        if (splitter_->IsSplit()) splitter_->Unsplit(panes_[1]);
        if (!enabled) {
            selectView(primary_);
            panes_[1]->Hide();
        } else {
            panes_[1]->Show();
            if (horizontal) splitter_->SplitHorizontally(panes_[0], panes_[1]);
            else splitter_->SplitVertically(panes_[0], panes_[1]);
            splitter_->SetSashPosition(horizontal ? GetClientSize().y / 2 : GetClientSize().x / 2);
        }
        Layout();
    }
    bool dual() const { return externalSecondary_ || splitter_->IsSplit(); }
    bool horizontal() const { return externalSecondary_ ? externalHorizontal_ : splitter_->GetSplitMode() == wxSPLIT_HORIZONTAL; }
    void setMap(bool enabled) { previewMap(nullptr); map_->Show(enabled); Layout(); updateMap(); }
    void previewMap(EditorViews *source) {
        // SCI_SETDOCPOINTER holds a document reference. Never retain the
        // hovered window, which can be closed before the next mouse event.
        if (!mapShown() || !sharedDocument_ || source == this || (source && !source->sharedDocument_))
            source = nullptr;
        if (!source && !previewingMap_) return;
        auto *view = source ? source->active_ : active_;
        auto *document = view->GetDocPointer();
        if (source && map_->GetDocPointer() == document) return;
        if (!previewingMap_) {
            mapAnchor_ = map_->send(SCI_GETANCHOR);
            mapCaret_ = map_->send(SCI_GETCURRENTPOS);
            mapTop_ = map_->GetFirstVisibleLine();
            mapLeft_ = map_->send(SCI_GETXOFFSET);
            mapChanged_ = false;
        }
        previewingMap_ = source != nullptr;
        map_->SetDocPointer(document);
        // Syntax style IDs belong to the document, their colours to the view.
        // Only change view-local properties, leaving the shared lexer alone.
        for (const auto &change : mapStyles_)
            map_->send(change.message,change.style,change.value);
        mapStyles_.clear();
        if (source) {
            for (unsigned style = 0;style < 256;++style) {
                const auto copy = [&](unsigned get,unsigned set) {
                    const auto old = map_->send(get,style);
                    const auto value = source->map_->send(get,style);
                    if (old == value) return;
                    mapStyles_.push_back({set,style,old});
                    map_->send(set,style,value);
                };
                copy(SCI_STYLEGETFORE,SCI_STYLESETFORE);
                copy(SCI_STYLEGETBACK,SCI_STYLESETBACK);
                copy(SCI_STYLEGETITALIC,SCI_STYLESETITALIC);
                copy(SCI_STYLEGETWEIGHT,SCI_STYLESETWEIGHT);
            }
            showMapViewport(view);
        } else if (mapChanged_) {
            updateMap();
        } else {
            map_->send(SCI_SETSEL,mapAnchor_,mapCaret_);
            map_->SetFirstVisibleLine(mapTop_);
            map_->send(SCI_SETXOFFSET,mapLeft_);
        }
    }
    void setSyncScroll(bool enabled) { setSynchronization(enabled,enabled,sync_.zoom); }
    void setSynchronization(bool vertical,bool horizontal,bool zoom) {
        if (vertical && !sync_.vertical)
            sync_.lineDelta = primary_->send(SCI_GETFIRSTVISIBLELINE)-secondary_->send(SCI_GETFIRSTVISIBLELINE);
        if (horizontal && !sync_.horizontal) sync_.columnDelta = viewColumn(sender(primary_))-viewColumn(sender(secondary_));
        const bool enableZoom = zoom && !sync_.zoom;
        sync_.vertical = vertical; sync_.horizontal = horizontal; sync_.zoom = zoom;
        if (enableZoom && !externalSecondary_)
            (active_ == primary_ ? secondary_ : primary_)->send(SCI_SETZOOM,active_->send(SCI_GETZOOM));
    }
    const ViewSync &synchronization() const { return sync_; }
    bool mapShown() const { return map_->IsShown(); }
    bool syncScroll() const { return sync_.vertical; }
    SessionViews sessionState() const {
        SessionViews state;
        state.dual = dual(); state.horizontal = horizontal();
        state.secondary = active_ == secondary_; state.map = map_->IsShown(); state.sync = sync_.vertical;
        state.synchronization = sync_;
        for (size_t n = 0;n < 2;++n) {
            auto *view = n ? secondary_ : primary_;
            state.views[n] = captureSessionView([&](unsigned m,uintptr_t w,intptr_t l) { return view->send(m,w,l); });
        }
        for (intptr_t line = primary_->send(SCI_MARKERNEXT,0,1);line >= 0;
             line = primary_->send(SCI_MARKERNEXT,line+1,1)) state.bookmarks.push_back(line);
        return state;
    }
    void restoreSession(const SessionViews &state) {
        sync_ = {}; setDual(state.dual,state.horizontal); setMap(state.map);
        for (size_t n = 0;n < 2;++n) {
            auto *view = n ? secondary_ : primary_;
            restoreSessionView([&](unsigned m,uintptr_t w,intptr_t l) { return view->send(m,w,l); },state.views[n]);
        }
        primary_->send(SCI_MARKERDELETEALL,0);
        for (auto line : state.bookmarks)
            if (line < primary_->send(SCI_GETLINECOUNT)) primary_->send(SCI_MARKERADD,line,0);
        selectView(state.secondary ? secondary_ : primary_); sync_ = state.synchronization;
        if (state.sync && !sync_.vertical && !sync_.horizontal) sync_.vertical = sync_.horizontal = true;
    }
    void activateSecondary() {
        if (!dual()) return;
        if (activationRouter_) activationRouter_(secondary_);
        else { selectView(secondary_); secondary_->SetFocus(); }
    }
    intptr_t send(unsigned message, uintptr_t w = 0, intptr_t l = 0) {
        if (viewSetting(message)) {
            // Some settings (e.g. tab width) affect the entire document.
            if (previewingMap_ && mapSetting(message)) previewMap(nullptr);
            const auto result = primary_->send(message, w, l);
            secondary_->send(message, w, l);
            // The map has its own font size, margins and viewport selection.
            if (mapSetting(message)) map_->send(message, w, l);
            if (message == SCI_STYLECLEARALL) {
                for (int style = 0; style < 256; ++style) map_->StyleSetSize(style, 2);
                for (int margin = 0; margin < 5; ++margin) map_->SetMarginWidth(margin, 0);
                map_->SetSelBackground(true, wxColour(165, 190, 220));
                map_->SetSelAlpha(90);
            }
            return result;
        }
        return active_->send(message, w, l);
    }
private:
    EditorBridge::Observer observer_;
    std::function<bool(wxKeyEvent &)> keyboardRouter_;
    bool keyboardRouterInstalled_ = false;
    std::function<void(EditorBridge *)> activationRouter_;
    std::function<void(EditorBridge *)> focusObserver_;
    std::function<void(EditorBridge *)> scrollObserver_;
    std::function<void(EditorBridge *)> zoomObserver_;
    wxSplitterWindow *splitter_ = nullptr;
    EditorBridge *primary_ = nullptr, *secondary_ = nullptr, *map_ = nullptr, *active_ = nullptr;
    wxWindow *panes_[2]{};
    wxScrollBar *scrollbars_[2]{};
    ViewSync sync_;
    bool updating_ = false;
    bool managedLineNumbers_ = false,showLineNumbers_ = true,dynamicLineNumbers_ = true;
    bool sharedDocument_ = true;
    struct MapStyleChange { unsigned message,style; intptr_t value; };
    std::vector<MapStyleChange> mapStyles_;
    bool previewingMap_ = false,mapChanged_ = false;
    intptr_t mapAnchor_ = 0,mapCaret_ = 0,mapLeft_ = 0;
    int mapTop_ = 0;
    bool externalSecondary_ = false,externalHorizontal_ = false;
    static bool documentEvent(int code) {
        return code == SCN_MODIFIED || code == SCN_SAVEPOINTLEFT || code == SCN_SAVEPOINTREACHED;
    }
    static bool mapSetting(unsigned m) {
        switch (m) {
        case SCI_STYLERESETDEFAULT: case SCI_STYLESETFONT: case SCI_STYLESETSIZE:
        case SCI_STYLESETWEIGHT: case SCI_STYLESETITALIC: case SCI_STYLESETFORE:
        case SCI_STYLESETBACK: case SCI_STYLECLEARALL: case SCI_SETCODEPAGE:
        case SCI_SETTABWIDTH: case SCI_SETINDENT: return true;
        default: return false;
        }
    }
    static bool viewSetting(unsigned m) {
        if (mapSetting(m)) return true;
        switch (m) {
        case SCI_SETWRAPMODE: case SCI_SETVIEWWS: case SCI_SETVIEWEOL:
        case SCI_SETINDENTATIONGUIDES: case SCI_SETWRAPVISUALFLAGS: case SCI_SETWRAPVISUALFLAGSLOCATION:
        case SCI_SETWRAPINDENTMODE: case SCI_SETWRAPSTARTINDENT: case SCI_SETMARGINLEFT: case SCI_SETMARGINRIGHT:
        case SCI_SETMARGINWIDTHN: case SCI_SETMARGINTYPEN: case SCI_SETMARGINMASKN:
        case SCI_SETMARGINSENSITIVEN: case SCI_SETMARGINBACKN: case SCI_MARKERDEFINE: case SCI_MARKERSETBACK:
        case SCI_MARKERSETFORE: case SCI_MARKERSETBACKSELECTED: case SCI_MARKERENABLEHIGHLIGHT: case SCI_SETCHANGEHISTORY:
        case SCI_SETELEMENTCOLOUR: case SCI_RESETELEMENTCOLOUR: case SCI_SETSELFORE:
        case SCI_SETMULTIPLESELECTION: case SCI_SETADDITIONALSELECTIONTYPING:
        case SCI_SETVIRTUALSPACEOPTIONS:
        case SCI_SETMULTIPASTE: case SCI_SETAUTOMATICFOLD: case SCI_SETUSETABS:
        case SCI_SETMODEVENTMASK: case SCI_SETREADONLY: case SCI_SETCARETFORE:
        case SCI_SETCARETWIDTH: case SCI_SETCARETPERIOD: case SCI_SETCARETLINEVISIBLE:
        case SCI_SETCARETLINEFRAME: case SCI_SETENDATLASTLINE: case SCI_SETBACKSPACEUNINDENTS:
        case SCI_SETSELBACK: case SCI_SETEOLMODE: case SCI_INDICSETSTYLE:
        case SCI_SETREPRESENTATION: case SCI_CLEARREPRESENTATION:
        case SCI_INDICSETALPHA: case SCI_INDICSETOUTLINEALPHA:
        case SCI_INDICSETHOVERSTYLE: case SCI_INDICSETHOVERFORE:
        case SCI_INDICSETFORE: case SCI_STARTRECORD: case SCI_STOPRECORD: return true;
        default: return false;
        }
    }
    void notify(EditorBridge *view, const SCNotification &n) {
        if (!active_ || !map_) return;
        if (managedLineNumbers_ && n.nmhdr.code == SCN_UPDATEUI)
            updateLineNumberMargin(sender(view),showLineNumbers_,dynamicLineNumbers_);
        if (n.nmhdr.code == SCN_UPDATEUI && view == active_ && !updating_) {
            updating_ = true;
            if (scrollObserver_ && (n.updated & (SC_UPDATE_V_SCROLL | SC_UPDATE_H_SCROLL))) scrollObserver_(view);
            if (sharedDocument_ && !externalSecondary_ && dual() && (n.updated & (SC_UPDATE_V_SCROLL | SC_UPDATE_H_SCROLL))) {
                auto *other = view == primary_ ? secondary_ : primary_;
                if (sync_.vertical && (n.updated&SC_UPDATE_V_SCROLL))
                    other->send(SCI_SETFIRSTVISIBLELINE,syncedLine(sync_,view == secondary_,view->send(SCI_GETFIRSTVISIBLELINE)));
                if (sync_.horizontal && (n.updated&SC_UPDATE_H_SCROLL))
                    other->send(SCI_SETXOFFSET,syncedX(sync_,view == secondary_,sender(view),sender(other)));
            }
            updateMap();
            updating_ = false;
        }
        if (observer_ && (documentEvent(n.nmhdr.code) && sharedDocument_ ? view == primary_ : view == active_))
            observer_(n);
    }
    static ViewSyncSend sender(EditorBridge *view) {
        return [view](unsigned m,uintptr_t w,intptr_t l) { return view->send(m,w,l); };
    }
    void updateMap() {
        if (!map_->IsShown()) return;
        if (previewingMap_) { mapChanged_ = true; return; }
        showMapViewport(active_);
    }
    void showMapViewport(EditorBridge *view) {
        const int first = view->DocLineFromVisible(view->GetFirstVisibleLine());
        const int last = view->DocLineFromVisible(view->GetFirstVisibleLine() + view->LinesOnScreen());
        map_->SetSelection(map_->PositionFromLine(first), last < 0 ? map_->GetLength() : map_->GetLineEndPosition(last));
        map_->SetFirstVisibleLine(std::max(0, first - map_->LinesOnScreen() / 3));
    }
};
