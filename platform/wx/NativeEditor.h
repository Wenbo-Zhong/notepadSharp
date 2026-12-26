#pragma once
#include <wx/stc/stc.h>
#include <wx/control.h>
#include <wx/dc.h>
#include <wx/font.h>
#include <algorithm>
#include <string>
#include <vector>
#include "Scintilla.h"

wxDECLARE_EVENT(NS_EVT_NATIVE_FILES,wxStyledTextEvent);

inline int editorCharacter(const wxKeyEvent &event) {
#ifdef __WXMSW__
#if wxCHECK_VERSION(3,3,4)
    // GetUnicodeKey() is limited to one UTF-16 code unit on Windows.
    if (const auto cp = event.GetUnicodeChar().GetValue()) return static_cast<int>(cp);
#endif
    // Synthetic character events from paged editing carry the scalar in the key code.
    const int code = event.GetKeyCode();
    if (code > 0xffff && code <= 0x10ffff && (code & 0xffff) == event.GetUnicodeKey()) return code;
#endif
    return event.GetUnicodeKey();
}

// wxString cannot carry malformed UTF-8. Keep native notification bytes owned
// for synchronous observers and for any cloned event, including embedded NULs.
class NativeEditorEvent final : public wxStyledTextEvent {
public:
    std::string rawText;
    bool hasRawText = false;
    NativeEditorEvent(wxEventType type,int id) : wxStyledTextEvent(type,id) {}
    wxEvent *Clone() const override { return new NativeEditorEvent(*this); }
};

// Own the current native engine instead of forwarding new messages to wxSTC's
// older engine. wxStyledTextCtrl::SendMsg and its generated wrappers aren't virtual.
class NativeEditor : public wxControl {
    void *native_ = nullptr;
    bool nativeKeyActive_ = false;
    void defaultKey(wxKeyEvent &event);
    void defaultCharacter(wxKeyEvent &event);
    bool nativeCharacterActive() const;
    wxString nativeFontFace(const wxFont &font) const;
    void applyDirectionKeys(bool rtl) const;
public:
    explicit NativeEditor(wxWindow *parent,wxWindowID id = wxID_ANY);
    ~NativeEditor() override;
    wxIntPtr SendMsg(int message,wxUIntPtr w = 0,wxIntPtr l = 0) const;
    void notification(const SCNotification &n);
#ifdef __WXOSX_COCOA__
    bool nativeKey(void *event,bool down);
    bool nativeMouse(void *event);
    bool nativeWheel(void *event);
    bool nativeCharacter(uint32_t character);
    void nativeFocus(bool focus);
#elif defined(__WXMSW__)
    bool MSWOnNotify(int id,WXLPARAM lParam,WXLPARAM *result) override;
    WXLRESULT MSWWindowProc(WXUINT message,WXWPARAM w,WXLPARAM l) override;
#endif
    void SetFocus() override;
    wxLayoutDirection GetLayoutDirection() const override;
    void SetLayoutDirection(wxLayoutDirection direction) override;
    int FormatRange(bool draw,int begin,int end,wxDC *dc,wxDC *measure,wxRect render,wxRect page);
    int GetLength() const { return SendMsg(SCI_GETLENGTH); }
    int GetTextLength() const { return GetLength(); }
    wxString GetText() const {
        std::string bytes(GetLength()+1,'\0'); SendMsg(SCI_GETTEXT,bytes.size(),reinterpret_cast<intptr_t>(bytes.data()));
        return wxString::FromUTF8(bytes.data(),bytes.size()-1);
    }
    wxString GetSelectedText() const {
        std::string bytes(SendMsg(SCI_GETSELTEXT)+1,'\0');
        SendMsg(SCI_GETSELTEXT,0,reinterpret_cast<intptr_t>(bytes.data())); return wxString::FromUTF8(bytes.data());
    }
    void SetText(const wxString &text) { const auto bytes = text.ToUTF8(); SendMsg(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(bytes.data())); }
    void AppendText(const wxString &text) { const auto bytes = text.ToUTF8(); SendMsg(SCI_APPENDTEXT,bytes.length(),reinterpret_cast<intptr_t>(bytes.data())); }
    void Clear() { SendMsg(SCI_CLEARALL); }
    void SelectAll() { SendMsg(SCI_SELECTALL); }
    void SetSelection(int begin,int end) { SendMsg(SCI_SETSEL,begin,end); }
    int GetSelectionStart() const { return SendMsg(SCI_GETSELECTIONSTART); }
    void GotoPos(int pos) { SendMsg(SCI_GOTOPOS,pos); }
    void GotoLine(int line) { SendMsg(SCI_GOTOLINE,line); }
    int LineFromPosition(int pos) const { return SendMsg(SCI_LINEFROMPOSITION,pos); }
    int PositionFromLine(int line) const { return SendMsg(SCI_POSITIONFROMLINE,line); }
    int DocLineFromVisible(int line) const { return SendMsg(SCI_DOCLINEFROMVISIBLE,line); }
    int PositionFromPointClose(int x,int y) { return SendMsg(SCI_POSITIONFROMPOINTCLOSE,x,y); }
    int GetLineEndPosition(int line) const { return SendMsg(SCI_GETLINEENDPOSITION,line); }
    int GetColumn(int pos) const { return SendMsg(SCI_GETCOLUMN,pos); }
    int LinesOnScreen() const { return SendMsg(SCI_LINESONSCREEN); }
    int GetFirstVisibleLine() const { return SendMsg(SCI_GETFIRSTVISIBLELINE); }
    void SetFirstVisibleLine(int line) { SendMsg(SCI_SETFIRSTVISIBLELINE,line); }
    bool GetReadOnly() const { return SendMsg(SCI_GETREADONLY); }
    bool GetModify() const { return SendMsg(SCI_GETMODIFY); }
    int GetTabWidth() const { return SendMsg(SCI_GETTABWIDTH); }
    bool GetUseTabs() const { return SendMsg(SCI_GETUSETABS); }
    int GetVirtualSpaceOptions() const { return SendMsg(SCI_GETVIRTUALSPACEOPTIONS); }
    bool GetUseHorizontalScrollBar() const { return SendMsg(SCI_GETHSCROLLBAR); }
    bool GetUseVerticalScrollBar() const { return SendMsg(SCI_GETVSCROLLBAR); }
    void SetUseHorizontalScrollBar(bool visible) { SendMsg(SCI_SETHSCROLLBAR,visible); }
    void SetUseVerticalScrollBar(bool visible) { SendMsg(SCI_SETVSCROLLBAR,visible); }
    void *GetDocPointer() { return reinterpret_cast<void *>(SendMsg(SCI_GETDOCPOINTER)); }
    void SetDocPointer(void *pointer) { SendMsg(SCI_SETDOCPOINTER,0,reinterpret_cast<intptr_t>(pointer)); }
    void SetCaretWidth(int width) { SendMsg(SCI_SETCARETWIDTH,width); }
    void SetMarginWidth(int margin,int width) { SendMsg(SCI_SETMARGINWIDTHN,margin,width); }
    void UsePopUp(int mode) { SendMsg(SCI_USEPOPUP,mode); }
    void SetSelAlpha(int alpha) { SendMsg(SCI_SETSELALPHA,alpha); }
    static int colour(const wxColour &c) { return c.Red()|(c.Green()<<8)|(c.Blue()<<16); }
    void SetSelBackground(bool use,const wxColour &c) { SendMsg(SCI_SETSELBACK,use,colour(c)); }
    wxColour StyleGetForeground(int style) const { const auto c = SendMsg(SCI_STYLEGETFORE,style); return wxColour(c&255,(c>>8)&255,(c>>16)&255); }
    wxColour StyleGetBackground(int style) const { const auto c = SendMsg(SCI_STYLEGETBACK,style); return wxColour(c&255,(c>>8)&255,(c>>16)&255); }
    int StyleGetSize(int style) const { return SendMsg(SCI_STYLEGETSIZE,style); }
    void StyleSetSize(int style,int size) { SendMsg(SCI_STYLESETSIZE,style,size); }
    void StyleSetFont(int style,const wxFont &font);
    bool SaveFile(const wxString &path);
};
