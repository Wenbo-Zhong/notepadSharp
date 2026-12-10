#pragma once
#include "LanguageWindow.h"
#include <wx/wx.h>
#include <wx/notebook.h>
#include <vector>
#include <utility>
#include <string>

class CommandReviewDialog final : public LanguageDialog {
public:
    CommandReviewDialog(wxWindow *parent,const std::vector<std::pair<std::string,std::string>> &files)
        : LanguageDialog(parent,wxID_ANY,"确认宏与工具配置",wxDefaultPosition,wxSize(820,600),
            wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER) {
        SetName("command_configuration_review");
        auto *root = new wxBoxSizer(wxVERTICAL);
        root->Add(new wxStaticText(this,wxID_ANY,
            "请核对各文件中的命令。确认后在本机启用，并重新载入这些配置。"),0,wxALL,12);
        auto *pages = new wxNotebook(this,wxID_ANY);
        for (const auto &[path,bytes] : files) {
            auto *panel = new LanguagePanel(pages);
            auto *body = new wxBoxSizer(wxVERTICAL);
            body->Add(new wxStaticText(panel,wxID_ANY,wxString::FromUTF8(path)),0,wxALL,6);
            auto *text = new wxTextCtrl(panel,wxID_ANY,wxString::FromUTF8(bytes),
                wxDefaultPosition,wxDefaultSize,wxTE_READONLY|wxTE_MULTILINE|wxTE_DONTWRAP);
            text->SetName("command_configuration_bytes");
            text->SetFont(wxFontInfo(11).Family(wxFONTFAMILY_TELETYPE));
            body->Add(text,1,wxEXPAND|wxALL,6); panel->SetSizer(body);
            pages->AddPage(panel,wxString::FromUTF8(path.substr(path.find_last_of("/\\")+1)));
        }
        root->Add(pages,1,wxEXPAND|wxLEFT|wxRIGHT,12);
        auto *buttons = CreateStdDialogButtonSizer(wxOK|wxCANCEL);
        FindWindow(wxID_OK)->SetLabel("确认本机配置");
        root->Add(buttons,0,wxEXPAND|wxALL,12);
        SetSizer(root); CentreOnParent();
    }
};
