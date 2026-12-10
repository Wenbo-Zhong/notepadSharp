#pragma once
#include "NativeLanguage.h"
#include "DialogTranslations.h"
#include "TextEncoding.h"
#include "LanguageWindow.h"
#include <wx/choicdlg.h>

inline std::string chooseTextEncoding(wxWindow *parent,const EditorSettings &settings,
    const std::string &initial,bool reload,int command) {
    wxArrayString names;
    int selection = 0;
    for (const auto &name : TextEncoding::choices()) {
        if (name == initial) selection = static_cast<int>(names.size());
        names.Add(wxString::FromUTF8(name));
    }
    LanguageWindow<wxSingleChoiceDialog> dialog(parent,wxString::FromUTF8(dialogAttribute(settings,
        "EncodingChoice",reload ? "reloadMessage" : "convertMessage",
        reload ? "用指定编码重新读取磁盘文件" : "设置保存编码；转换后请保存文档")),
        wxString::FromUTF8(dialogAttribute(settings,"EncodingChoice",reload ? "reloadTitle" : "convertTitle",
            nativeCommandString(settings,command,reload ? "重新解码" : "转换编码"))),names);
    dialog.SetLayoutDirection(nativeInterfaceRightToLeft(settings) ? wxLayout_RightToLeft : wxLayout_LeftToRight);
    dialog.SetSelection(selection);
    return dialog.ShowModal() == wxID_OK ? std::string(dialog.GetStringSelection().utf8_string()) : std::string{};
}
