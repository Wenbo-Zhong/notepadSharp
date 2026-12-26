#include "NativeEditor.h"
#include <wx/file.h>
#include <cstring>
#include "NotepadSharpExtensions.h"

wxDEFINE_EVENT(NS_EVT_NATIVE_FILES,wxStyledTextEvent);

void NativeEditor::defaultCharacter(wxKeyEvent &event) {
    const auto character = editorCharacter(event);
    if (nativeCharacterActive() || character == WXK_NONE || character < 0) { event.Skip(); return; }
    const wxString text{wxUniChar(static_cast<unsigned>(character))};
    const auto bytes = text.ToUTF8();
    SendMsg(NS_SCI_TYPECHARACTER,bytes.length(),reinterpret_cast<intptr_t>(bytes.data()));
}
void NativeEditor::SetFocus() { wxControl::SetFocus(); SendMsg(SCI_GRABFOCUS); }
wxLayoutDirection NativeEditor::GetLayoutDirection() const {
    return SendMsg(SCI_GETBIDIRECTIONAL) == SC_BIDIRECTIONAL_R2L ? wxLayout_RightToLeft : wxLayout_LeftToRight;
}
void NativeEditor::SetLayoutDirection(wxLayoutDirection direction) {
    SendMsg(SCI_SETBIDIRECTIONAL,direction == wxLayout_RightToLeft ? SC_BIDIRECTIONAL_R2L : SC_BIDIRECTIONAL_L2R);
}
void NativeEditor::applyDirectionKeys(bool rtl) const {
    const int modifiers[] = {0,SCMOD_SHIFT,SCMOD_SHIFT|SCMOD_ALT,SCMOD_CTRL,SCMOD_SHIFT|SCMOD_CTRL};
    const unsigned left[] = {SCI_CHARLEFT,SCI_CHARLEFTEXTEND,SCI_CHARLEFTRECTEXTEND,SCI_WORDLEFT,SCI_WORDLEFTEXTEND};
    const unsigned right[] = {SCI_CHARRIGHT,SCI_CHARRIGHTEXTEND,SCI_CHARRIGHTRECTEXTEND,SCI_WORDRIGHT,SCI_WORDRIGHTEXTEND};
    for (size_t i = 0;i < std::size(modifiers);++i) {
        SendMsg(SCI_ASSIGNCMDKEY,SCK_RIGHT|(modifiers[i]<<16),rtl ? left[i] : right[i]);
        SendMsg(SCI_ASSIGNCMDKEY,SCK_LEFT|(modifiers[i]<<16),rtl ? right[i] : left[i]);
    }
}
void NativeEditor::notification(const SCNotification &n) {
    wxEventType type;
    switch (n.nmhdr.code) {
    case SCN_CHARADDED: type = wxEVT_STC_CHARADDED; break;
    case SCN_MODIFIED: type = wxEVT_STC_MODIFIED; break;
    case SCN_SAVEPOINTLEFT: type = wxEVT_STC_SAVEPOINTLEFT; break;
    case SCN_SAVEPOINTREACHED: type = wxEVT_STC_SAVEPOINTREACHED; break;
    case SCN_MARGINCLICK: type = wxEVT_STC_MARGINCLICK; break;
    case SCN_UPDATEUI: type = wxEVT_STC_UPDATEUI; break;
    case SCN_MACRORECORD: type = wxEVT_STC_MACRORECORD; break;
    case SCN_CALLTIPCLICK: type = wxEVT_STC_CALLTIP_CLICK; break;
    case SCN_DOUBLECLICK: type = wxEVT_STC_DOUBLECLICK; break;
    case SCN_ZOOM: type = wxEVT_STC_ZOOM; break;
    case SCN_URIDROPPED: type = NS_EVT_NATIVE_FILES; break;
    default: return;
    }
    NativeEditorEvent event(type,GetId());
    event.SetEventObject(this);
    const bool fileDrop = n.nmhdr.code == SCN_URIDROPPED;
    // URIDropped defines only NUL-terminated text; its other fields are unset.
    if (!fileDrop) {
        event.SetPosition(n.position); event.SetKey(n.ch);
        event.SetModificationType(n.modificationType); event.SetMargin(n.margin); event.SetMessage(n.message);
        event.SetWParam(n.wParam); event.SetLParam(n.lParam); event.SetLength(n.length);
        event.SetLinesAdded(n.linesAdded); event.SetUpdated(n.updated);
        event.SetModifiers(n.modifiers);
    }
    if (n.text) {
        const auto length = fileDrop || n.length <= 0 ? std::strlen(n.text) : static_cast<size_t>(n.length);
        event.rawText.assign(n.text,length);
        event.hasRawText = true;
        event.SetText(wxString::FromUTF8(event.rawText.data(),event.rawText.size()));
    }
    GetEventHandler()->ProcessEvent(event);
}
bool NativeEditor::SaveFile(const wxString &path) {
    wxFile file(path,wxFile::write);
    if (!file.IsOpened()) return false;
    std::string bytes(GetLength()+1,'\0'); SendMsg(SCI_GETTEXT,bytes.size(),reinterpret_cast<intptr_t>(bytes.data()));
    return file.Write(bytes.data(),bytes.size()-1) == bytes.size()-1 && file.Close();
}
void NativeEditor::StyleSetFont(int style,const wxFont &font) {
    if (!font.IsOk()) return;
    const auto name = nativeFontFace(font);
    const auto face = name.ToUTF8();
    SendMsg(SCI_STYLESETFONT,style,reinterpret_cast<intptr_t>(face.data()));
    SendMsg(SCI_STYLESETSIZEFRACTIONAL,style,static_cast<int>(font.GetFractionalPointSize()*100));
    SendMsg(SCI_STYLESETWEIGHT,style,font.GetNumericWeight());
    SendMsg(SCI_STYLESETITALIC,style,font.GetStyle() == wxFONTSTYLE_ITALIC);
    SendMsg(SCI_STYLESETUNDERLINE,style,font.GetUnderlined());
}
