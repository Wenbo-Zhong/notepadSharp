#pragma once
#include "NativeLanguage.h"
#include <wx/wx.h>

inline int showNativeMessage(wxWindow *parent,const NativeMessage &message,long style = wxOK|wxICON_INFORMATION) {
    wxMessageDialog dialog(parent,wxString::FromUTF8(message.body),wxString::FromUTF8(message.title),style);
    dialog.SetLayoutDirection(message.rightToLeft ? wxLayout_RightToLeft : wxLayout_LeftToRight);
    return dialog.ShowModal();
}
