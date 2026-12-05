#include "NativeEditor.h"
#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>
#include <wx/fontutil.h>
#include <wx/graphics.h>
#include "ScintillaWidget.h"
#include <stdexcept>

NativeEditor::NativeEditor(wxWindow *parent,wxWindowID id) {
    if (!PreCreation(parent,wxDefaultPosition,wxDefaultSize) ||
        !CreateBase(parent,id,wxDefaultPosition,wxDefaultSize,wxBORDER_NONE|wxWANTS_CHARS))
        throw std::runtime_error("无法创建原生编辑器。");
    m_widget = scintilla_new(); native_ = m_widget;
    if (!m_widget || !SCINTILLA(m_widget)->pscin) throw std::runtime_error("无法初始化原生编辑器。");
    g_object_ref(m_widget);
    scintilla_set_id(SCINTILLA(m_widget),GetId());
    g_signal_connect(m_widget,SCINTILLA_NOTIFY,G_CALLBACK(+[](ScintillaObject *,int,SCNotification *n,NativeEditor *editor) {
        editor->notification(*n);
    }),this);
    m_parent->DoAddChild(this); m_focusWidget = m_widget; PostCreation(wxDefaultSize);
    SendMsg(SCI_SETCODEPAGE,SC_CP_UTF8);
    Bind(wxEVT_KEY_DOWN,&NativeEditor::defaultKey,this);
    Bind(wxEVT_CHAR,&NativeEditor::defaultCharacter,this);
}
NativeEditor::~NativeEditor() {
    if (m_widget) g_signal_handlers_disconnect_by_data(m_widget,this);
}
bool NativeEditor::nativeCharacterActive() const {
    GdkEvent *current = gtk_get_current_event();
    const bool key = current && (current->type == GDK_KEY_PRESS || current->type == GDK_KEY_RELEASE);
    if (current) gdk_event_free(current);
    return key;
}
wxIntPtr NativeEditor::SendMsg(int message,wxUIntPtr w,wxIntPtr l) const {
    const auto result = scintilla_send_message(SCINTILLA(native_),message,w,l);
    if (message == SCI_SETBIDIRECTIONAL) {
        gtk_widget_set_direction(static_cast<GtkWidget *>(native_),
            w == SC_BIDIRECTIONAL_R2L ? GTK_TEXT_DIR_RTL : GTK_TEXT_DIR_LTR);
        applyDirectionKeys(w == SC_BIDIRECTIONAL_R2L);
    }
    return result;
}
void NativeEditor::defaultKey(wxKeyEvent &event) {
    // ConnectWidget runs wx handlers before the native class handler. Leave real
    // keys, dead keys and IME to that handler when the application skips them.
    GdkEvent *current = gtk_get_current_event();
    const bool realKey = current && current->type == GDK_KEY_PRESS;
    if (current) gdk_event_free(current);
    if (realKey) { event.Skip(); return; }
    guint key = 0;
    switch (event.GetKeyCode()) {
    case WXK_LEFT: key = GDK_KEY_Left; break;
    case WXK_RIGHT: key = GDK_KEY_Right; break;
    case WXK_UP: key = GDK_KEY_Up; break;
    case WXK_DOWN: key = GDK_KEY_Down; break;
    case WXK_HOME: key = GDK_KEY_Home; break;
    case WXK_END: key = GDK_KEY_End; break;
    case WXK_PAGEUP: key = GDK_KEY_Page_Up; break;
    case WXK_PAGEDOWN: key = GDK_KEY_Page_Down; break;
    case WXK_DELETE: key = GDK_KEY_Delete; break;
    case WXK_INSERT: key = GDK_KEY_Insert; break;
    case WXK_BACK: key = GDK_KEY_BackSpace; break;
    case WXK_RETURN: key = GDK_KEY_Return; break;
    case WXK_TAB: key = GDK_KEY_Tab; break;
    case WXK_ESCAPE: key = GDK_KEY_Escape; break;
    default: key = gdk_unicode_to_keyval(event.GetUnicodeKey() ? event.GetUnicodeKey() : event.GetKeyCode()); break;
    }
    if (!key || !gtk_widget_get_realized(m_widget)) { event.Skip(); return; }
    GdkEventKey native{};
    native.type = GDK_KEY_PRESS; native.window = gtk_widget_get_window(m_widget);
    native.send_event = TRUE; native.time = GDK_CURRENT_TIME; native.keyval = key;
    native.state = (event.ControlDown() ? GDK_CONTROL_MASK : 0) | (event.AltDown() ? GDK_MOD1_MASK : 0) |
        (event.ShiftDown() ? GDK_SHIFT_MASK : 0) | (event.MetaDown() ? GDK_MOD4_MASK : 0);
    GdkKeymapKey *keys = nullptr; gint count = 0;
    if (gdk_keymap_get_entries_for_keyval(gdk_keymap_get_for_display(gtk_widget_get_display(m_widget)),key,&keys,&count)) {
        if (count) { native.hardware_keycode = keys[0].keycode; native.group = keys[0].group; }
        g_free(keys);
    }
    GTK_WIDGET_GET_CLASS(m_widget)->key_press_event(m_widget,&native);
}
wxString NativeEditor::nativeFontFace(const wxFont &font) const {
    auto face = font.GetFaceName();
    if (face.empty() && font.GetNativeFontInfo()) face = font.GetNativeFontInfo()->GetFaceName();
    return face;
}
int NativeEditor::FormatRange(bool draw,int begin,int end,wxDC *dc,wxDC *measure,wxRect render,wxRect page) {
    const auto context = [](wxDC *value) -> void * {
        return value && value->GetGraphicsContext() ? value->GetGraphicsContext()->GetNativeContext() :
            value ? value->GetHandle() : nullptr;
    };
    Sci_RangeToFormatFull range{context(dc),context(measure),
        {render.x,render.y,render.GetRight()+1,render.GetBottom()+1},
        {page.x,page.y,page.GetRight()+1,page.GetBottom()+1},{begin,end}};
    return SendMsg(SCI_FORMATRANGEFULL,draw,reinterpret_cast<intptr_t>(&range));
}
