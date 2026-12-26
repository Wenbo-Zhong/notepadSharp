#pragma once

#ifdef _WIN32
#include "FileAssociations.h"
#include "LanguageWindow.h"
#include "OriginalLanguageExtensions.h"
#include <wx/wx.h>
#include <wx/stdpaths.h>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <set>
#include <sstream>

namespace NotepadSharpAssociations {
class UserClasses {
    struct Key {
        HKEY handle = nullptr;
        ~Key() { if (handle) RegCloseKey(handle); }
    };
public:
    State state(const Entry &e) const {
        Key k;
        auto rc = RegOpenKeyExW(HKEY_CURRENT_USER,e.key.c_str(),0,KEY_QUERY_VALUE,&k.handle);
        if (rc == ERROR_FILE_NOT_FOUND) return State::Missing;
        if (rc != ERROR_SUCCESS) return State::Error;
        DWORD type = 0,bytes = 0;
        rc = RegQueryValueExW(k.handle,e.name.c_str(),nullptr,&type,nullptr,&bytes);
        if (rc == ERROR_FILE_NOT_FOUND) return State::Missing;
        if (rc != ERROR_SUCCESS) return State::Error;
        if (e.marker) return type == REG_NONE && !bytes ? State::Matching : State::Foreign;
        if (type != REG_SZ || bytes != (e.value.size()+1)*sizeof(wchar_t)) return State::Foreign;
        std::vector<wchar_t> data(e.value.size()+1);
        if (RegQueryValueExW(k.handle,e.name.c_str(),nullptr,&type,reinterpret_cast<BYTE *>(data.data()),
                             &bytes) != ERROR_SUCCESS) return State::Error;
        return type == REG_SZ && bytes == data.size()*sizeof(wchar_t) && !data.back() &&
               e.value == data.data() ? State::Matching : State::Foreign;
    }

    bool list(const std::wstring &key,std::vector<std::wstring> &names) const {
        Key k;
        const auto rc = RegOpenKeyExW(HKEY_CURRENT_USER,key.c_str(),0,KEY_QUERY_VALUE,&k.handle);
        if (rc == ERROR_FILE_NOT_FOUND) return true;
        if (rc != ERROR_SUCCESS) return false;
        for (DWORD i = 0;i < 65536;++i) {
            wchar_t name[256]; DWORD n = 256;
            const auto status = RegEnumValueW(k.handle,i,name,&n,nullptr,nullptr,nullptr,nullptr);
            if (status == ERROR_NO_MORE_ITEMS) return true;
            if (status != ERROR_SUCCESS) return false;
            names.emplace_back(name,n);
        }
        return false;
    }

    bool apply(const Entry &e,bool add) const {
        Key k;
        const auto rc = add ?
            RegCreateKeyExW(HKEY_CURRENT_USER,e.key.c_str(),0,nullptr,0,KEY_SET_VALUE,nullptr,&k.handle,nullptr) :
            RegOpenKeyExW(HKEY_CURRENT_USER,e.key.c_str(),0,KEY_SET_VALUE,&k.handle);
        if (rc != ERROR_SUCCESS || state(e) != (add ? State::Missing : State::Matching)) return false;
        if (!add) return RegDeleteValueW(k.handle,e.name.c_str()) == ERROR_SUCCESS;
        return RegSetValueExW(k.handle,e.name.c_str(),0,e.marker ? REG_NONE : REG_SZ,
            e.marker ? nullptr : reinterpret_cast<const BYTE *>(e.value.c_str()),
            e.marker ? 0 : static_cast<DWORD>((e.value.size()+1)*sizeof(wchar_t))) == ERROR_SUCCESS;
    }
};
} // namespace NotepadSharpAssociations

class FileAssociationDialog final : public LanguageDialog {
    NotepadSharpAssociations::UserClasses store_;
    NotepadSharpAssociations::Association association_{wxStandardPaths::Get().GetExecutablePath().ToStdWstring()};
    wxListBox *available_,*registered_;
    wxTextCtrl *input_;
    wxStaticText *status_;
    wxButton *remove_;

    void refresh() {
        using namespace NotepadSharpAssociations;
        available_->Clear(); registered_->Clear(); remove_->Disable();
        std::vector<std::wstring> names;
        if (!store_.list(association_.index(),names)) {
            status_->SetLabel("无法读取当前用户的文件关联。"); return;
        }
        std::set<std::wstring> candidates,known;
        for (const auto &group : originalLanguageExtensions) {
            std::istringstream words(group.second);
            for (std::string word; words >> word;) {
                const auto ext = extension(std::wstring(word.begin(),word.end()));
                if (!ext.empty()) candidates.insert(ext);
            }
        }
        for (const auto *ext : {L".log",L".md",L".csv",L".tsv",L".rst",L".env",L".config",L".manifest",
                               L".props",L".vsprops",L".xht",L".shtm"}) candidates.insert(ext);
        for (const auto &name : names) {
            const auto ext = extension(name);
            if (!ext.empty() && store_.state(association_.mapping(ext)) == State::Matching) {
                known.insert(ext); candidates.erase(ext);
            }
        }
        for (const auto &ext : known) registered_->Append(ext);
        for (const auto &ext : candidates) available_->Append(ext);
    }

    void update(bool add) {
        using namespace NotepadSharpAssociations;
        const auto input = add ? input_->GetValue() : registered_->GetStringSelection();
        const auto result = association_.change(store_,input.ToStdWstring(),add);
        switch (result) {
        case Result::Invalid: status_->SetLabel("请输入单个后缀，可用英文字母、数字、加号、井号、短横线和下划线。"); return;
        case Result::Conflict: status_->SetLabel("发现不属于本程序的关联值，已保留原设置。"); return;
        case Result::Error: status_->SetLabel("关联更新失败，请检查当前用户的注册表访问权限。"); return;
        case Result::RollbackFailed: status_->SetLabel("未能完全回退，请检查当前用户的关联设置。"); break;
        case Result::Success:
            status_->SetLabel(add ? "已加入当前用户的“打开方式”候选列表。" : "已解除候选关联，系统默认选择保持不变。");
            input_->Clear(); break;
        }
        SHChangeNotify(SHCNE_ASSOCCHANGED,SHCNF_IDLIST,nullptr,nullptr);
        refresh();
    }
public:
    explicit FileAssociationDialog(wxWindow *parent)
        : LanguageDialog(parent,wxID_ANY,"文件关联",wxDefaultPosition,wxDefaultSize,
                         wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER) {
        SetName("file_associations");
        auto *root = new wxBoxSizer(wxVERTICAL);
        root->Add(new wxStaticText(this,wxID_ANY,
            "仅管理当前用户的“打开方式”候选项。更改立即生效，默认应用由你在 Windows 设置中选择。"),
            0,wxALL,FromDIP(12));
        auto *row = new wxBoxSizer(wxHORIZONTAL);
        auto list = [&](wxListBox *&box,const wxString &label,const wxString &name) {
            auto *column = new wxBoxSizer(wxVERTICAL);
            column->Add(new wxStaticText(this,wxID_ANY,label),0,wxBOTTOM,FromDIP(6));
            box = new wxListBox(this,wxID_ANY,wxDefaultPosition,FromDIP(wxSize(185,235)));
            box->SetName(name); column->Add(box,1,wxEXPAND);
            row->Add(column,1,wxEXPAND);
        };
        list(available_,"可注册后缀","association_available");
        auto *actions = new wxBoxSizer(wxVERTICAL);
        actions->Add(new wxStaticText(this,wxID_ANY,"选中或输入后缀"),0,wxBOTTOM,FromDIP(6));
        input_ = new wxTextCtrl(this,wxID_ANY);
        input_->SetName("association_extension"); input_->SetHint(".txt"); input_->SetMaxLength(65);
        actions->Add(input_,0,wxEXPAND|wxBOTTOM,FromDIP(10));
        auto *add = new wxButton(this,wxID_ANY,"注册 →");
        add->SetName("association_add"); actions->Add(add,0,wxEXPAND|wxBOTTOM,FromDIP(8));
        remove_ = new wxButton(this,wxID_ANY,"← 解除");
        remove_->SetName("association_remove"); actions->Add(remove_,0,wxEXPAND);
        row->Add(actions,0,wxALIGN_CENTER_VERTICAL|wxLEFT|wxRIGHT,FromDIP(16));
        list(registered_,"本程序已注册后缀","association_registered");
        root->Add(row,1,wxLEFT|wxRIGHT|wxEXPAND,FromDIP(12));
        status_ = new wxStaticText(this,wxID_ANY,"",wxDefaultPosition,wxDefaultSize,wxST_NO_AUTORESIZE);
        status_->SetMinSize(wxSize(-1,status_->GetCharHeight()+FromDIP(4)));
        root->Add(status_,0,wxALL|wxEXPAND,FromDIP(12));
        auto *buttons = new wxBoxSizer(wxHORIZONTAL);
        auto *system = new wxButton(this,wxID_ANY,"打开 Windows 默认应用设置…");
        system->SetName("association_defaults"); buttons->Add(system);
        buttons->AddStretchSpacer();
        buttons->Add(new wxButton(this,wxID_CANCEL,"关闭"));
        root->Add(buttons,0,wxLEFT|wxRIGHT|wxBOTTOM|wxEXPAND,FromDIP(12));
        available_->Bind(wxEVT_LISTBOX,[this](wxCommandEvent &) { input_->ChangeValue(available_->GetStringSelection()); });
        registered_->Bind(wxEVT_LISTBOX,[this](wxCommandEvent &) { remove_->Enable(registered_->GetSelection() != wxNOT_FOUND); });
        add->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { update(true); });
        remove_->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { update(false); });
        system->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(reinterpret_cast<HWND>(GetHandle()),L"open",
                    L"ms-settings:defaultapps",nullptr,nullptr,SW_SHOWNORMAL)) <= 32)
                status_->SetLabel("无法打开设置，请在系统设置或控制面板中选择默认应用。");
        });
        SetSizerAndFit(root); SetMinSize(GetSize()); CentreOnParent(); refresh();
    }
};
#endif
