#pragma once
#include "NativeLanguage.h"
#include "LanguageWindow.h"
#include <wx/dirdlg.h>

inline std::string chooseNativeDirectory(wxWindow *parent,const EditorSettings &settings,
    const std::string &message,const std::string &initial = {}) {
    LanguageWindow<wxDirDialog> dialog(parent,wxString::FromUTF8(message),wxString::FromUTF8(initial));
    dialog.SetLayoutDirection(nativeInterfaceRightToLeft(settings) ? wxLayout_RightToLeft : wxLayout_LeftToRight);
    return dialog.ShowModal() == wxID_OK ? std::string(dialog.GetPath().utf8_string()) : std::string();
}
