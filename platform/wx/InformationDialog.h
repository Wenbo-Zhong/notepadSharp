#pragma once
#include <wx/wx.h>
#include <wx/clipbrd.h>
#include "DialogLanguage.h"
#include "NativeMessageDialog.h"

class InformationDialog final : public LanguageDialog {
public:
    InformationDialog(wxWindow *parent,const wxString &title,const wxString &content,
        const EditorSettings &settings = {},const std::string &resource = {})
        : LanguageDialog(parent,wxID_ANY,title,wxDefaultPosition,wxSize(780,580),wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER) {
        SetName("application_information");
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *text = new wxTextCtrl(this,wxID_ANY,content,wxDefaultPosition,wxDefaultSize,
            wxTE_READONLY|wxTE_MULTILINE|wxTE_DONTWRAP);
        text->SetName("information_text");
        text->SetFont(wxFontInfo(11).Family(wxFONTFAMILY_TELETYPE));
        root->Add(text,1,wxALL|wxEXPAND,12);
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        auto *copy = new wxButton(this,wxID_COPY,"复制全部");
        copy->SetName("information_copy");
        copy->Bind(wxEVT_BUTTON,[this,content](wxCommandEvent &) {
            if (!wxTheClipboard->Open()) {
                showInterfaceMessage(this,"无法打开剪贴板，请重试。","复制信息",wxOK|wxICON_ERROR); return;
            }
            wxTheClipboard->SetData(new wxTextDataObject(content)); wxTheClipboard->Close();
        });
        buttons->Add(copy,0,wxALL,6);
        auto *close = new wxButton(this,wxID_OK,"关闭"); close->SetDefault();
        if (!resource.empty()) {
            language_.title(this,resource); language_.label(copy,resource,1752); language_.label(close,resource,1);
        }
        buttons->Add(close,0,wxALL,6);
        root->Add(buttons,0,wxALIGN_RIGHT|wxRIGHT|wxBOTTOM,6);
        SetSizer(root); language_.apply(this,settings); SetMinSize(wxSize(480,300)); CentreOnParent();
    }
private:
    DialogLanguage language_;
};
