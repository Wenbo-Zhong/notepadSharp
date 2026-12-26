#pragma once
#include "AppleDesign.h"
#include "DialogLanguage.h"
#include "EditorBridge.h"
#include "SettingsDialog.h"
#include "Toolbar.h"

inline void runAppleDesignTests() {
    LanguageDialog dialog(nullptr,wxID_ANY,"Interface design",wxDefaultPosition,wxSize(760,520));
    auto *root = new wxBoxSizer(wxVERTICAL);
    auto *text = new wxTextCtrl(&dialog,wxID_ANY,"Retained query 中文😀");
    auto *choice = new wxChoice(&dialog,wxID_ANY);
    choice->Append("first"); choice->Append("second"); choice->SetSelection(1);
    auto *button = new wxButton(&dialog,wxID_OK,"Apply");
    auto *editor = new EditorBridge(&dialog);
    editor->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>("retained document\n"));
    editor->send(SCI_SETSEL,2,7);
    const auto editorBackground = editor->send(SCI_STYLEGETBACK,STYLE_DEFAULT);
    root->Add(text,0,wxEXPAND|wxALL,8); root->Add(choice,0,wxEXPAND|wxALL,8);
    root->Add(editor,1,wxEXPAND); root->Add(button,0,wxALL,8);
    dialog.SetSizer(root); dialog.Layout();
    EditorSettings light;
    dialog.ApplyInterfaceText(light); dialog.Layout();
    require(button->GetMinSize().y >= dialog.FromDIP(28) &&
        text->GetMinSize().y >= dialog.FromDIP(28),"interface controls retain comfortable desktop hit regions");
    const auto dimensions = button->GetMinSize();
    auto refreshed = light; refreshed.tabWidth = 7;
    dialog.ApplyInterfaceText(refreshed); dialog.Layout();
    require(dialog.GetBackgroundColour() == ApplePalette::current().surface &&
        ApplePalette::current().dark == wxSystemSettings::GetAppearance().IsDark() &&
        text->GetValue() == "Retained query 中文😀" && choice->GetSelection() == 1 &&
        editor->send(SCI_GETANCHOR) == 2 && editor->send(SCI_GETCURRENTPOS) == 7 &&
        editor->send(SCI_STYLEGETBACK,STYLE_DEFAULT) == editorBackground &&
        button->GetMinSize() == dimensions,
        "appearance updates preserve input, choices, editor selection, syntax colours and control sizing");
    DialogFont font;
    refreshed.dialogFontSize = 18; font.apply(&dialog,refreshed); dialog.ApplyInterfaceText(refreshed); dialog.Layout();
    require(text->GetFont().GetPointSize() == 18,"shared interface styling respects an explicit dialog font");
    refreshed.dialogFontSize = 0; font.apply(&dialog,refreshed); dialog.ApplyInterfaceText(refreshed); dialog.Layout();
    require(text->GetFont().GetPointSize() >= 13,"clearing a dialog font restores readable system typography");
    SettingsDialog settings(&dialog,light,{});
    auto *book = dynamic_cast<wxBookCtrlBase *>(settings.FindWindow("settings_navigation"));
    require(book && book->GetPageCount() == 12 && book->GetPageText(0) == "常规" &&
        book->GetPageText(11) == "排序与日期","settings expose all existing categories through a native sidebar");
    book->SetSelection(book->GetPageCount()-1);
    auto *sidebar = dynamic_cast<wxListBox *>(settings.FindWindow("settings_sidebar"));
    require(sidebar && sidebar->GetCount() == book->GetPageCount() &&
        sidebar->GetSelection() == book->GetSelection(),
        "direct settings page navigation synchronizes the sidebar");
    book->SetPageText(11,"Translated category");
    require(sidebar->GetString(11) == "Translated category",
        "translated settings page labels stay synchronized with the sidebar");
    sidebar->SetSelection(2);
    wxCommandEvent select(wxEVT_LISTBOX,sidebar->GetId());
    select.SetInt(2); select.SetEventObject(sidebar);
    sidebar->GetEventHandler()->ProcessEvent(select);
    require(book->GetSelection() == 2 && book->GetPage(2)->IsShown() &&
        !book->GetPage(11)->IsShown(),"sidebar selection displays its settings page");
    book->SetSelection(book->GetPageCount()-1);
    auto before = settings.result();
    settings.ApplyInterfaceText(refreshed); settings.Layout();
    require(book->GetSelection() == int(book->GetPageCount()-1) &&
        settings.result().fontSize == before.fontSize && settings.result().tabWidth == before.tabWidth,
        "settings appearance refresh retains its selected category and unsaved preferences");
#ifdef __APPLE__
    for (const auto &item : originalToolbar()) if (item.originalCommand) {
        const auto normal = appleToolbarSymbol(item.originalCommand,32,2,false,false);
        const auto disabled = appleToolbarSymbol(item.originalCommand,32,2,true,true);
        require(normal.IsOk() && disabled.IsOk() && normal.GetLogicalWidth() == 16 &&
            disabled.GetLogicalWidth() == 16,("default toolbar native symbol retains both scaled states: "+
                std::to_string(item.originalCommand)).c_str());
    }
#endif
}
