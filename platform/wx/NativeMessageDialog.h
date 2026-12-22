#pragma once
#include "NativeLanguage.h"
#include "DialogTranslations.h"
#include "LanguageWindow.h"

class NativeMessageDialog : public LanguageWindow<wxMessageDialog> {
public:
    using LanguageWindow<wxMessageDialog>::LanguageWindow;
#ifdef __WXOSX_COCOA__
    int ShowModal() override;
private:
    void *createNativeAlert();
    friend struct NativeMessageCocoaTestAccess;
#endif
};

inline int showNativeMessage(wxWindow *parent,const NativeMessage &message,long style = wxOK|wxICON_INFORMATION) {
    NativeMessageDialog dialog(parent,wxString::FromUTF8(message.body),wxString::FromUTF8(message.title),style);
    dialog.SetLayoutDirection(message.rightToLeft ? wxLayout_RightToLeft : wxLayout_LeftToRight);
    return dialog.ShowModal();
}

// Application-specific messages follow the current window's direction without
// inventing a translation key in the imported Notepad++ language catalogue.
inline int showInterfaceMessage(wxWindow *parent,const wxString &body,const wxString &title,
        long style = wxOK|wxICON_INFORMATION) {
    const EditorSettings *settings = nullptr;
    for (auto *p=parent;p && !settings;p=p->GetParent())
        if (auto *layout = dynamic_cast<LanguageLayout *>(p)) settings = layout->InterfaceSettings();
    const auto translated = [&](const wxString &value) {
        return settings ? wxString::FromUTF8(interfaceText(*settings,std::string(value.utf8_string()))) : value;
    };
    NativeMessageDialog dialog(parent,translated(body),translated(title),style);
    dialog.SetLayoutDirection(interfaceLayoutDirection(parent));
    return dialog.ShowModal();
}

inline int showNativePrintError(wxWindow *parent,const EditorSettings &settings) {
    return showNativeMessage(parent,nativeMessage(settings,"PrintError","错误","无法启动打印文档。"),wxOK|wxICON_ERROR);
}

inline int askNativeDocumentSave(wxWindow *parent,const EditorSettings &settings,const std::string &name) {
    auto body = dialogItem(settings,"DoSaveOrNot",1761,"是否保存对“$STR_REPLACE$”的更改？");
    replaceNativeLanguageToken(body,"$STR_REPLACE$",name);
    NativeMessageDialog dialog(parent,wxString::FromUTF8(body),
        wxString::FromUTF8(dialogAttribute(settings,"DoSaveOrNot","title","NotepadSharp")),
        wxYES_NO|wxCANCEL|wxICON_QUESTION);
    dialog.SetLayoutDirection(nativeInterfaceRightToLeft(settings) ? wxLayout_RightToLeft : wxLayout_LeftToRight);
    dialog.SetYesNoCancelLabels(wxString::FromUTF8(dialogItem(settings,"DoSaveOrNot",6,"保存")),
        wxString::FromUTF8(dialogItem(settings,"DoSaveOrNot",7,"不保存")),
        wxString::FromUTF8(dialogItem(settings,"DoSaveOrNot",2,"取消")));
    return dialog.ShowModal();
}
