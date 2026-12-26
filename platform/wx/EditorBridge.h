#pragma once

#include <wx/stc/stc.h>
#include <wx/menu.h>
#include <stdexcept>
#include <algorithm>
#include <functional>
#include <limits>
#include <string>
#include <vector>
#include <utility>
#include "Scintilla.h"
#include "NotepadSharpExtensions.h"
#include "NativePaste.h"
#include "NativeEditor.h"

// wxStyledTextEvent stores lParam as int and does not copy macro text.
// Never reinterpret it as a pointer. Capture API arguments before SendMsg,
// and direct keyboard input from CHARADDED, while the UTF-8 bytes are owned.
class EditorBridge final : public NativeEditor {
public:
    using Observer = std::function<void(const SCNotification &)>;
    using CommandRouter = std::function<bool(unsigned,uintptr_t,intptr_t)>;
    void setContextMenuBuilder(std::function<bool(wxMenu &)> builder) { contextMenuBuilder_ = std::move(builder); }
    void setLinkMenuBuilder(std::function<void(wxMenu &,intptr_t)> builder) { linkMenuBuilder_ = std::move(builder); }
    bool populateContextMenu(wxMenu &menu) { return contextMenuBuilder_ && contextMenuBuilder_(menu); }
    void setCommandRouter(CommandRouter router) { router_ = std::move(router); }
    void setColumnSelectionKeyRouter(std::function<bool(int)> router) { columnSelectionKeyRouter_ = std::move(router); }
    void enableSharedClipboard(std::function<uint64_t()> budget,std::function<void(const std::string &)> error) {
        clipboardBudget_ = std::move(budget); clipboardError_ = std::move(error);
        UsePopUp(SC_POPUP_NEVER);
    }
    explicit EditorBridge(wxWindow *parent, Observer observer = {})
        : NativeEditor(parent, wxID_ANY), observer_(std::move(observer)) {
        const struct { wxEventTypeTag<wxStyledTextEvent> type; int code; } events[] = {
            {wxEVT_STC_CHARADDED, SCN_CHARADDED}, {wxEVT_STC_MODIFIED, SCN_MODIFIED},
            {wxEVT_STC_SAVEPOINTLEFT, SCN_SAVEPOINTLEFT}, {wxEVT_STC_SAVEPOINTREACHED, SCN_SAVEPOINTREACHED},
            {wxEVT_STC_MARGINCLICK, SCN_MARGINCLICK}, {wxEVT_STC_UPDATEUI, SCN_UPDATEUI},
            {wxEVT_STC_MACRORECORD, SCN_MACRORECORD}, {wxEVT_STC_CALLTIP_CLICK, SCN_CALLTIPCLICK},
            {wxEVT_STC_DOUBLECLICK,SCN_DOUBLECLICK}
        };
        for (const auto &entry : events)
            Bind(entry.type, [this, code = entry.code](wxStyledTextEvent &event) { notify(code, event); });
        Bind(wxEVT_KEY_DOWN,[this](wxKeyEvent &event) {
            if (!clipboardBudget_) { event.Skip(); return; }
            unsigned message = 0;
            const auto key = event.GetKeyCode();
            if (event.CmdDown() && !event.AltDown()) {
                if (key == 'C') message = SCI_COPY;
                if (key == 'X') message = SCI_CUT;
                if (key == 'V') message = SCI_PASTE;
            }
            if (event.ShiftDown() && key == WXK_INSERT) message = SCI_PASTE;
            if (event.ShiftDown() && key == WXK_DELETE) message = SCI_CUT;
            if (event.ControlDown() && key == WXK_INSERT) message = SCI_COPY;
            if (message) send(message); else event.Skip();
        });
        Bind(wxEVT_CONTEXT_MENU,[this](wxContextMenuEvent &event) {
            if (!clipboardBudget_) { event.Skip(); return; }
            wxMenu menu;
            if (linkMenuBuilder_) {
                const auto point = event.GetPosition();
                auto pos = send(SCI_GETCURRENTPOS);
                if (point != wxDefaultPosition) {
                    const auto client = ScreenToClient(point);
                    pos = send(SCI_POSITIONFROMPOINTCLOSE,client.x,client.y);
                }
                if (pos >= 0) linkMenuBuilder_(menu,pos);
            }
            if (populateContextMenu(menu)) { PopupMenu(&menu); return; }
            const std::pair<int,const char *> entries[] = {{wxID_UNDO,"撤销"},{wxID_REDO,"重做"},
                {wxID_CUT,"剪切"},{wxID_COPY,"复制"},{wxID_PASTE,"粘贴"},{wxID_DELETE,"删除"},{wxID_SELECTALL,"全选"}};
            for (const auto &entry : entries) menu.Append(entry.first,wxString::FromUTF8(entry.second));
            menu.Enable(wxID_UNDO,SendMsg(SCI_CANUNDO)); menu.Enable(wxID_REDO,SendMsg(SCI_CANREDO));
            menu.Enable(wxID_PASTE,!SendMsg(SCI_GETREADONLY) && SendMsg(SCI_CANPASTE));
            menu.Enable(wxID_CUT,!SendMsg(SCI_GETREADONLY)); menu.Enable(wxID_DELETE,!SendMsg(SCI_GETREADONLY));
            menu.Bind(wxEVT_MENU,[this](wxCommandEvent &e) {
                const std::pair<int,unsigned> commands[] = {{wxID_UNDO,SCI_UNDO},{wxID_REDO,SCI_REDO},
                    {wxID_CUT,SCI_CUT},{wxID_COPY,SCI_COPY},{wxID_PASTE,SCI_PASTE},{wxID_DELETE,SCI_CLEAR},{wxID_SELECTALL,SCI_SELECTALL}};
                for (const auto &entry : commands) if (entry.first == e.GetId()) { send(entry.second); return; }
                e.Skip();
            });
            PopupMenu(&menu);
        });
    }

    intptr_t send(unsigned message, uintptr_t w = 0, intptr_t l = 0) {
        if (message == NS_SCI_SETKEYBOARDOPTIONS) { keyboardOptions_ = w; return 0; }
        if (message == NS_SCI_GETKEYBOARDOPTIONS) return keyboardOptions_;
        if (router_ && router_(message,w,l)) return 0;
        if (clipboardBudget_ && !clipboardBusy_ &&
            (message == SCI_COPY || message == SCI_CUT || message == SCI_COPYALLOWLINE || message == SCI_LINECOPY ||
             message == SCI_LINECUT || message == SCI_PASTE)) {
            sharedClipboard(message); return 0;
        }
        if (message == SCI_STARTRECORD) recording_ = true;
        if (message == SCI_STOPRECORD) { recording_ = false; typed_.clear(); }
        const bool capture = recording_ && pointerText(message);
        if (capture && observer_) {
            SCNotification n{};
            n.nmhdr.code = SCN_MACRORECORD;
            n.message = message; n.wParam = w; n.lParam = l;
            observer_(n); // App immediately copies text, including counted NULs.
        }
        if (capture) ++capturing_;
        const auto result = SendMsg(message, w, l);
        if (message == SCI_SETCHANGEHISTORY) Refresh();
        if (capture) --capturing_;
        return result;
    }
    // AddSelection trims existing auxiliary ranges. Restore an already valid
    // selection vector without trimming by creating each range outside the text
    // and immediately assigning its real endpoints before any paint/idle work.
    void setSelectionRanges(const std::vector<std::pair<intptr_t,intptr_t>> &ranges,size_t main) {
        if (ranges.empty()) return;
        SendMsg(SCI_SETSELECTION,ranges[0].second,ranges[0].first);
        const auto temporary = SendMsg(SCI_GETLENGTH)+1;
        for (size_t i = 1;i < ranges.size();++i) {
            SendMsg(SCI_ADDSELECTION,temporary,temporary);
            SendMsg(SCI_SETSELECTIONNANCHOR,i,ranges[i].first);
            SendMsg(SCI_SETSELECTIONNCARET,i,ranges[i].second);
        }
        SendMsg(SCI_SETMAINSELECTION,std::min(main,ranges.size()-1));
    }
protected:
    bool TryBefore(wxEvent &event) override {
        if (event.GetEventType() == wxEVT_CHAR && (keyboardOptions_&NS_KEYBOARD_BLOCK_C0)) {
            const auto &key = static_cast<wxKeyEvent &>(event);
            const auto unicode = editorCharacter(key);
            const auto character = unicode == WXK_NONE ? key.GetKeyCode() : unicode;
            if ((character >= 0 && character <= 31) || character == 127) return true;
        }
        if (event.GetEventType() == wxEVT_KEY_DOWN && (keyboardOptions_&NS_KEYBOARD_COLUMN_TO_MULTI)) {
            const auto key = static_cast<wxKeyEvent &>(event).GetKeyCode();
            const bool move = key == WXK_LEFT || key == WXK_RIGHT || key == WXK_UP || key == WXK_DOWN ||
                key == WXK_HOME || key == WXK_END || key == WXK_RETURN || key == WXK_NUMPAD_ENTER || key == WXK_BACK;
            if (move || key == WXK_ESCAPE) {
                const bool routed = columnSelectionKeyRouter_ && columnSelectionKeyRouter_(key);
                const auto mode = SendMsg(SCI_GETSELECTIONMODE);
                if (!routed && (mode == SC_SEL_RECTANGLE || mode == SC_SEL_THIN)) {
                    if (key == WXK_ESCAPE) {
                        const auto caret = SendMsg(SCI_GETSELECTIONNCARET,SendMsg(SCI_GETMAINSELECTION));
                        SendMsg(SCI_SETSELECTION,caret,caret);
                    }
                    // Original ScintillaEditView calls twice to reset move-extends as well.
                    SendMsg(SCI_SETSELECTIONMODE,SC_SEL_STREAM);
                    SendMsg(SCI_SETSELECTIONMODE,SC_SEL_STREAM);
                }
            }
        }
        return NativeEditor::TryBefore(event);
    }
private:
    uintptr_t keyboardOptions_ = 0; // Temporary macro/API engines don't filter text input.
    std::function<bool(int)> columnSelectionKeyRouter_;
    std::function<bool(wxMenu &)> contextMenuBuilder_;
    std::function<void(wxMenu &,intptr_t)> linkMenuBuilder_;
    Observer observer_;
    CommandRouter router_;
    std::function<uint64_t()> clipboardBudget_;
    std::function<void(const std::string &)> clipboardError_;
    bool clipboardBusy_ = false;
    void sharedClipboard(unsigned message);
    bool recording_ = false;
    int capturing_ = 0;
    std::string typed_;
    static bool pointerText(unsigned message) {
        return message == SCI_ADDTEXT || message == SCI_APPENDTEXT || message == SCI_INSERTTEXT ||
               message == SCI_REPLACESEL || message == SCI_SEARCHNEXT || message == SCI_SEARCHPREV;
    }
    void notify(int code, wxStyledTextEvent &event) {
        if (clipboardBusy_ && code == SCN_MACRORECORD) return;
        SCNotification n{};
        n.nmhdr.code = code;
        n.position = event.GetPosition(); n.ch = event.GetKey();
        n.modificationType = event.GetModificationType(); n.margin = event.GetMargin();
        n.message = event.GetMessage(); n.wParam = static_cast<uptr_t>(event.GetWParam());
        n.lParam = event.GetLParam(); n.length = event.GetLength();
        n.linesAdded = event.GetLinesAdded(); n.updated = event.GetUpdated();
        n.modifiers = event.GetModifiers();
        const auto eventText = event.GetString();
        const auto bytes = eventText.ToUTF8();
        n.text = bytes.data();
        if (const auto *native = dynamic_cast<const NativeEditorEvent *>(&event); native && native->hasRawText)
            n.text = native->rawText.data();
        if (code == SCN_CHARADDED && recording_ && !capturing_) {
            const wxString characterText(wxUniChar(static_cast<unsigned>(n.ch)));
            const auto character = characterText.ToUTF8();
            typed_.assign(character.data(), character.length());
        }
        if (code == SCN_MACRORECORD && pointerText(n.message)) {
            if (capturing_) return;
            if (n.message != SCI_REPLACESEL || typed_.empty()) return;
            // wParam=1 distinguishes native typed input from the ReplaceSel API.
            n.wParam = 1;
            n.lParam = reinterpret_cast<sptr_t>(typed_.c_str());
            if (observer_) observer_(n);
            typed_.clear();
            return;
        }
        if (observer_) observer_(n);
    }
};
#include "OrdinaryClipboard.h"
