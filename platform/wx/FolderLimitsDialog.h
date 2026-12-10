#pragma once
#include "App.h"
#include "LanguageWindow.h"
#include <wx/wx.h>
#include <array>
inline bool editFolderLimits(wxWindow *parent,FolderRequest &request) {
    LanguageDialog dialog(parent,wxID_ANY,"目录搜索预算",wxDefaultPosition,wxDefaultSize,wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER);
    auto *root = new wxBoxSizer(wxVERTICAL);
    root->Add(new wxStaticText(&dialog,wxID_ANY,"文件数量和输入大小填 0 表示不限制；达到预算时会显示原因，并停用不完整的替换预览。"),
        0,wxALL,12);
    auto *grid = new wxFlexGridSizer(2,8,12); grid->AddGrowableCol(1);
    constexpr uint64_t MiB = 1024*1024;
    const std::array<const char *,8> labels{{"文件数量","单文件大小（MiB）","输入总量（MiB）","结果条数",
        "结果内存（MiB）","打开文档内存（MiB）","替换预览磁盘（MiB）","目录深度"}};
    std::array<wxTextCtrl *,8> controls{};
    const std::array<uint64_t,8> values{{request.maxFiles,request.maxFileBytes/MiB,request.maxInputBytes/MiB,
        request.maxResults,request.maxResultBytes/MiB,request.maxSnapshotBytes/MiB,request.maxPreviewBytes/MiB,request.maxDepth}};
    for (size_t i = 0;i < controls.size();++i) {
        grid->Add(new wxStaticText(&dialog,wxID_ANY,wxString::FromUTF8(labels[i])),0,wxALIGN_CENTER_VERTICAL);
        controls[i] = new wxTextCtrl(&dialog,wxID_ANY,wxString::Format("%llu",static_cast<unsigned long long>(values[i])));
        grid->Add(controls[i],1,wxEXPAND);
    }
    root->Add(grid,1,wxEXPAND|wxLEFT|wxRIGHT,12);
    auto *status = new wxStaticText(&dialog,wxID_ANY,""); root->Add(status,0,wxEXPAND|wxALL,12);
    root->Add(dialog.CreateStdDialogButtonSizer(wxOK|wxCANCEL),0,wxEXPAND|wxALL,12);
    dialog.SetSizerAndFit(root);
    dialog.Bind(wxEVT_BUTTON,[&](wxCommandEvent &) {
        std::array<uint64_t,8> parsed{};
        for (size_t i = 0;i < controls.size();++i) {
            unsigned long long value = 0;
            if (!controls[i]->GetValue().ToULongLong(&value) || value > 1000000000 ||
                (i >= 3 && !value) ||
                ((i == 4 || i == 5) && value > SIZE_MAX/MiB)) {
                status->SetLabel("请输入有效的非负整数；结果和内存预算、目录深度必须大于 0。"); dialog.Layout(); return;
            }
            parsed[i] = value;
        }
        request.maxFiles = parsed[0]; request.maxFileBytes = parsed[1]*MiB; request.maxInputBytes = parsed[2]*MiB;
        request.maxResults = parsed[3]; request.maxResultBytes = parsed[4]*MiB; request.maxSnapshotBytes = parsed[5]*MiB;
        request.maxPreviewBytes = parsed[6]*MiB; request.maxDepth = parsed[7]; dialog.EndModal(wxID_OK);
    },wxID_OK);
    return dialog.ShowModal() == wxID_OK;
}
