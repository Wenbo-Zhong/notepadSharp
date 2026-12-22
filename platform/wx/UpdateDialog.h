#pragma once
#include "DialogLanguage.h"
#include "NativeMessageDialog.h"
#include "UpdateWorkflow.h"

class UpdateProxyDialog final : public LanguageDialog {
    wxTextCtrl *proxy_;
    DialogLanguage language_;
public:
    UpdateProxyDialog(wxWindow *parent,const std::string &proxy,const EditorSettings &settings)
        : LanguageDialog(parent,wxID_ANY,"设置更新代理服务器") {
        SetName("update_proxy");
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *label = new wxStaticText(this,wxID_ANY,"代理地址（http://服务器:端口；留空直接连接）");
        proxy_ = new wxTextCtrl(this,wxID_ANY,wxString::FromUTF8(proxy),wxDefaultPosition,wxSize(460,-1));
        proxy_->SetName("update_proxy_url");
        root->Add(label,0,wxALL,12); root->Add(proxy_,0,wxEXPAND|wxLEFT|wxRIGHT,12);
        root->Add(CreateStdDialogButtonSizer(wxOK|wxCANCEL),0,wxALL|wxALIGN_RIGHT,12);
        language_.title(this,"NotepadSharp/UpdateProxy");
        language_.misc(label,"notepadsharp-update-proxy-label");
        SetSizerAndFit(root); language_.apply(this,settings); CentreOnParent();
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            if (!UpdateClient::validProxy(value())) {
                showInterfaceMessage(this,"请输入 http:// 或 https:// 代理地址，或留空直接连接。","更新代理",wxOK|wxICON_ERROR);
                return;
            }
            EndModal(wxID_OK);
        },wxID_OK);
    }
    std::string value() const { return std::string(proxy_->GetValue().utf8_string()); }
};
