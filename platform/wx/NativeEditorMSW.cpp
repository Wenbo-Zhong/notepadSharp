#include "NativeEditor.h"
#include <wx/msw/private.h>
#include <stdexcept>

NativeEditor::NativeEditor(wxWindow *parent,wxWindowID id) {
    static const bool registered = Scintilla_RegisterClasses(wxGetInstance()) != 0;
    if (!registered || !CreateControl(parent,id,wxDefaultPosition,wxDefaultSize,
            wxBORDER_NONE|wxWANTS_CHARS,wxDefaultValidator,wxT("editor")) ||
        !MSWCreateControl(L"NotepadSharpScintilla",wxEmptyString,wxDefaultPosition,wxDefaultSize))
        throw std::runtime_error("无法创建原生编辑器。");
    native_ = GetHWND();
    SendMsg(SCI_SETCODEPAGE,SC_CP_UTF8);
    // DirectWrite is required by the original engine for bidi text layout.
    SendMsg(SCI_SETTECHNOLOGY,SC_TECHNOLOGY_DIRECTWRITE);
    Bind(wxEVT_KEY_DOWN,&NativeEditor::defaultKey,this);
    Bind(wxEVT_CHAR,&NativeEditor::defaultCharacter,this);
}
NativeEditor::~NativeEditor() = default;
bool NativeEditor::nativeCharacterActive() const { return nativeKeyActive_; }
wxIntPtr NativeEditor::SendMsg(int message,wxUIntPtr w,wxIntPtr l) const {
    const auto result = ::SendMessage(static_cast<HWND>(native_),message,w,l);
    if (message == SCI_SETBIDIRECTIONAL) applyDirectionKeys(w == SC_BIDIRECTIONAL_R2L);
    return result;
}
bool NativeEditor::MSWOnNotify(int id,WXLPARAM lParam,WXLPARAM *result) {
    const auto *n = reinterpret_cast<const SCNotification *>(lParam);
    if (n && n->nmhdr.hwndFrom == GetHWND() && n->nmhdr.code >= SCN_STYLENEEDED && n->nmhdr.code <= SCN_AUTOCSELECTIONCHANGE) {
        notification(*n); *result = 0; return true;
    }
    return wxControl::MSWOnNotify(id,lParam,result);
}
WXLRESULT NativeEditor::MSWWindowProc(WXUINT message,WXWPARAM w,WXLPARAM l) {
    const bool previous = nativeKeyActive_;
    nativeKeyActive_ = true;
    const auto result = wxControl::MSWWindowProc(message,w,l);
    nativeKeyActive_ = previous;
    return result;
}
void NativeEditor::defaultKey(wxKeyEvent &event) {
    if (nativeKeyActive_) { event.Skip(); return; }
    UINT key = 0;
    switch (event.GetKeyCode()) {
    case WXK_LEFT: key = VK_LEFT; break;
    case WXK_RIGHT: key = VK_RIGHT; break;
    case WXK_UP: key = VK_UP; break;
    case WXK_DOWN: key = VK_DOWN; break;
    case WXK_HOME: key = VK_HOME; break;
    case WXK_END: key = VK_END; break;
    case WXK_PAGEUP: key = VK_PRIOR; break;
    case WXK_PAGEDOWN: key = VK_NEXT; break;
    case WXK_DELETE: key = VK_DELETE; break;
    case WXK_INSERT: key = VK_INSERT; break;
    case WXK_BACK: key = VK_BACK; break;
    case WXK_RETURN: key = VK_RETURN; break;
    case WXK_TAB: key = VK_TAB; break;
    case WXK_ESCAPE: key = VK_ESCAPE; break;
    default: key = event.GetKeyCode() < 128 ? event.GetKeyCode() : 0; break;
    }
    if (!key) { event.Skip(); return; }
    BYTE oldState[256],state[256]; ::GetKeyboardState(oldState);
    std::copy(std::begin(oldState),std::end(oldState),std::begin(state));
    state[VK_CONTROL] = event.ControlDown() ? 0x80 : 0;
    state[VK_SHIFT] = event.ShiftDown() ? 0x80 : 0; state[VK_MENU] = event.AltDown() ? 0x80 : 0;
    ::SetKeyboardState(state);
    MSWDefWindowProc(WM_KEYDOWN,key,1);
    ::SetKeyboardState(oldState);
}
wxString NativeEditor::nativeFontFace(const wxFont &font) const {
    const HDC dc = ::CreateCompatibleDC(nullptr);
    const auto old = ::SelectObject(dc,font.GetHFONT());
    wchar_t face[LF_FACESIZE]{};
    ::GetTextFaceW(dc,LF_FACESIZE,face);
    ::SelectObject(dc,old); ::DeleteDC(dc);
    return wxString(face);
}
int NativeEditor::FormatRange(bool draw,int begin,int end,wxDC *dc,wxDC *measure,wxRect render,wxRect page) {
    Sci_RangeToFormatFull range{dc ? dc->GetHandle() : nullptr,measure ? measure->GetHandle() : nullptr,
        {render.x,render.y,render.GetRight()+1,render.GetBottom()+1},
        {page.x,page.y,page.GetRight()+1,page.GetBottom()+1},{begin,end}};
    // Scintilla changes text alignment to TA_BASELINE even when measuring.
    // Restore both borrowed DCs before wx draws the page header and footer.
    const HDC output = dc ? static_cast<HDC>(dc->GetHandle()) : nullptr;
    const HDC metrics = measure ? static_cast<HDC>(measure->GetHandle()) : nullptr;
    const int outputState = output ? ::SaveDC(output) : 0;
    const int metricsState = metrics && metrics != output ? ::SaveDC(metrics) : 0;
    // wxMSW adds the device origin in wxDC only. Give the native formatter
    // the same page margins, otherwise its body can cover the page header.
    if (outputState) {
        const auto origin = dc->GetDeviceOrigin();
        ::OffsetViewportOrgEx(output,origin.x,origin.y,nullptr);
    }
    const auto next = SendMsg(SCI_FORMATRANGEFULL,draw,reinterpret_cast<intptr_t>(&range));
    if (metricsState) ::RestoreDC(metrics,metricsState);
    if (outputState) ::RestoreDC(output,outputState);
    return next;
}
