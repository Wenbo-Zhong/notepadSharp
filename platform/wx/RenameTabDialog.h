#pragma once
#include "NativeLanguage.h"
#include "LanguageWindow.h"
#include <wx/textdlg.h>

inline bool promptNativeTabName(wxWindow *parent,const EditorSettings &settings,
    const std::string &suggested,std::string &name) {
    LanguageWindow<wxTextEntryDialog> dialog(parent,wxString::FromUTF8(nativeMiscString(settings,"tabrename-newname","新名称")),
        wxString::FromUTF8(nativeMiscString(settings,"tabrename-title","重命名当前标签")),wxString::FromUTF8(suggested));
    dialog.SetLayoutDirection(nativeInterfaceRightToLeft(settings) ? wxLayout_RightToLeft : wxLayout_LeftToRight);
    dialog.SetMaxLength(63);
    wxTextValidator validator(wxFILTER_EXCLUDE_CHAR_LIST);
    validator.SetCharExcludes("<>:\"/\\|?*\t\r\n"); dialog.SetTextValidator(validator);
    if (dialog.ShowModal() != wxID_OK) return false;
    name = dialog.GetValue().utf8_string(); return true;
}
