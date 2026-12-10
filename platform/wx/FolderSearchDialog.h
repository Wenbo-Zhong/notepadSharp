#pragma once
#include "App.h"
#include "TextEncoding.h"
#include "FolderLimitsDialog.h"
#include "LanguageWindow.h"
#include <wx/wx.h>
#include <wx/dirdlg.h>
#include <wx/wrapsizer.h>

inline FolderRequest promptFolderRequest(wxWindow *parent, const FindRequest &seed, bool replaceMode,
                                         const std::string &workspace) {
    LanguageDialog dialog(parent,wxID_ANY,replaceMode?"文件夹替换预览":"在文件夹中查找",
                    wxDefaultPosition,wxDefaultSize,wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto *root = new wxBoxSizer(wxVERTICAL);
    FolderRequest result;
    auto *fields = new wxFlexGridSizer(2,dialog.FromDIP(8),dialog.FromDIP(8));
    fields->AddGrowableCol(1,1);
    auto add = [&](const wxString &label,wxWindow *control) {
        fields->Add(new wxStaticText(&dialog,wxID_ANY,label),0,wxALIGN_CENTER_VERTICAL);
        fields->Add(control,1,wxEXPAND);
    };
    auto *directory = new wxTextCtrl(&dialog,wxID_ANY,wxString::FromUTF8(workspace));
    directory->SetName("folder_root");
    auto *directoryRow = new LanguagePanel(&dialog);
    directory->Reparent(directoryRow);
    auto *directorySizer = new wxBoxSizer(wxHORIZONTAL);
    directorySizer->Add(directory,1,wxEXPAND);
    auto *browse = new wxButton(directoryRow,wxID_ANY,"浏览…");
    directorySizer->Add(browse,0,wxLEFT,dialog.FromDIP(5)); directoryRow->SetSizer(directorySizer);
    add("文件夹",directoryRow);
    auto *find = new wxTextCtrl(&dialog,wxID_ANY,wxString::FromUTF8(seed.find));
    find->SetName("folder_find");
    add("查找",find);
    auto *replacement = new wxTextCtrl(&dialog,wxID_ANY,wxString::FromUTF8(seed.replace));
    if (replaceMode) add("替换为",replacement); else replacement->Hide();
    auto *include = new wxTextCtrl(&dialog,wxID_ANY,"*");
    include->SetName("folder_include");
    auto *exclude = new wxTextCtrl(&dialog,wxID_ANY,".git/**;node_modules/**");
    add("包含（分号分隔）",include); add("排除（相对路径）",exclude);
    auto *encoding = new wxChoice(&dialog,wxID_ANY);
    encoding->SetName("folder_encoding");
    encoding->Append("自动检测");
    for (const auto &name : TextEncoding::choices()) encoding->Append(wxString::FromUTF8(name));
    encoding->SetSelection(0); add("读取编码",encoding);
    root->Add(fields,1,wxEXPAND|wxALL,dialog.FromDIP(12));
    auto *options = new wxWrapSizer(wxHORIZONTAL);
    auto checkbox = [&](const wxString &label,bool checked) {
        auto *box = new wxCheckBox(&dialog,wxID_ANY,label); box->SetValue(checked);
        options->Add(box,0,wxRIGHT|wxBOTTOM,dialog.FromDIP(10)); return box;
    };
    auto *matchCase = checkbox("区分大小写",seed.matchCase);
    auto *wholeWord = checkbox("完整单词",seed.wholeWord);
    auto *regex = checkbox("正则表达式",seed.regex);
    auto *extended = checkbox("扩展转义",seed.extended);
    auto *unicode = checkbox("ICU Unicode",seed.unicode);
    auto *dotAll = checkbox("点匹配换行",seed.dotMatchesNewline);
    auto *recursive = checkbox("子目录",true);
    recursive->SetName("folder_recursive");
    auto *hidden = checkbox("隐藏文件",false);
    root->Add(options,0,wxEXPAND|wxLEFT|wxRIGHT,dialog.FromDIP(12));
    auto *budgets = new wxButton(&dialog,wxID_ANY,"搜索预算…");
    root->Add(budgets,0,wxLEFT|wxBOTTOM,dialog.FromDIP(12));
    budgets->Bind(wxEVT_BUTTON,[&](wxCommandEvent &) { editFolderLimits(&dialog,result); });
    root->Add(new wxStaticText(&dialog,wxID_ANY,"示例：*.cpp;*.h；排除 build/**。\n符号链接不跟随。替换先预览，再确认应用。"),
              0,wxLEFT|wxRIGHT|wxBOTTOM,dialog.FromDIP(12));
    auto *buttons = dialog.CreateSeparatedButtonSizer(wxOK|wxCANCEL);
    root->Add(buttons,0,wxEXPAND|wxALL,dialog.FromDIP(12));
    if (auto *ok = dynamic_cast<wxButton *>(dialog.FindWindow(wxID_OK))) ok->SetLabel(replaceMode?"生成预览":"开始搜索");
    browse->Bind(wxEVT_BUTTON,[&](wxCommandEvent &) {
        LanguageWindow<wxDirDialog> choose(&dialog,"选择搜索目录",directory->GetValue());
        if (choose.ShowModal()==wxID_OK) directory->SetValue(choose.GetPath());
    });
    dialog.SetSizerAndFit(root); dialog.SetMinSize(dialog.FromDIP(wxSize(640,410))); dialog.CentreOnParent();
    if (dialog.ShowModal() != wxID_OK) return result;
    auto utf8 = [](const wxString &value) { auto bytes=value.ToUTF8(); return std::string(bytes.data(),bytes.length()); };
    result.root = utf8(directory->GetValue());
    result.include = utf8(include->GetValue()); result.exclude = utf8(exclude->GetValue());
    if (result.include.empty()) result.include = "*";
    if (encoding->GetSelection()>0) result.encoding = utf8(encoding->GetStringSelection());
    result.query = seed; result.query.find = utf8(find->GetValue()); result.query.replace = utf8(replacement->GetValue());
    result.query.matchCase = matchCase->GetValue(); result.query.wholeWord = wholeWord->GetValue();
    result.query.regex = regex->GetValue(); result.query.extended = extended->GetValue();
    result.query.unicode = unicode->GetValue(); result.query.dotMatchesNewline = dotAll->GetValue();
    result.query.inSelection = false; result.query.cancelled = false;
    result.replacement = replaceMode; result.recursive = recursive->GetValue(); result.hidden = hidden->GetValue();
    result.cancelled = result.root.empty() || result.query.find.empty();
    return result;
}
