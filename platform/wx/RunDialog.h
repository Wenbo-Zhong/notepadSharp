#pragma once
#include "DialogLanguage.h"
#include <wx/combobox.h>
#include <wx/filedlg.h>
#include <wx/accel.h>
#include <array>
#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

inline bool originalRunShortcutValid(int key,bool ctrl,bool alt) {
    const bool needsModifier = (key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9') ||
        key == WXK_SPACE || key == WXK_CAPITAL || key == WXK_BACK || key == WXK_RETURN;
    return !needsModifier || ctrl || alt;
}

class ShortcutSaveDialog final : public LanguageDialog {
    DialogLanguage language_;
    wxTextCtrl *name_;
    wxCheckBox *ctrl_,*alt_,*shift_;
    wxChoice *key_;
    std::vector<int> keyCodes_;
    wxStaticText *status_;
    std::function<bool(const std::string &,const std::string &,std::string &)> save_;
    std::function<wxString(const std::string &)> conflicts_;
    bool validShortcut() const {
        const int selection = key_->GetSelection();
        return selection >= 0 && static_cast<size_t>(selection) < keyCodes_.size() &&
            originalRunShortcutValid(keyCodes_[selection],ctrl_->GetValue(),alt_->GetValue());
    }
    std::string shortcut() const {
        if (key_->GetSelection() <= 0) return {};
        int flags = 0;
        if (ctrl_->GetValue()) flags |= wxACCEL_CTRL;
        if (alt_->GetValue()) flags |= wxACCEL_ALT;
        if (shift_->GetValue()) flags |= wxACCEL_SHIFT;
        const wxAcceleratorEntry entry(flags,keyCodes_[key_->GetSelection()],wxID_ANY);
        return std::string(entry.ToString().utf8_string());
    }
    void updateSave() {
        FindWindow(wxID_OK)->Enable(!name_->GetValue().empty() && validShortcut());
        if (conflicts_) { status_->SetLabel(conflicts_(shortcut())); Layout(); }
    }
public:
    ShortcutSaveDialog(wxWindow *parent,const EditorSettings &settings,
        std::function<bool(const std::string &,const std::string &,std::string &)> save,
        std::function<wxString(const std::string &)> conflicts = {},const wxString &title = "保存运行命令")
        : LanguageDialog(parent,wxID_ANY,title),save_(std::move(save)),conflicts_(std::move(conflicts)) {
        SetName("run_save");
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *label = new wxStaticText(this,wxID_ANY,"名称");
        language_.title(this,"ShortcutMapperSubDialg"); language_.label(label,"ShortcutMapperSubDialg",5006);
        root->Add(label,0,wxALL,10);
        name_ = new wxTextCtrl(this,wxID_ANY); name_->SetName("run_save_name");
        root->Add(name_,0,wxEXPAND|wxLEFT|wxRIGHT,10);
        auto *keys = new wxBoxSizer(wxHORIZONTAL);
        ctrl_ = new wxCheckBox(this,wxID_ANY,"Ctrl"); alt_ = new wxCheckBox(this,wxID_ANY,"Alt");
        shift_ = new wxCheckBox(this,wxID_ANY,"Shift");
        ctrl_->SetName("run_save_ctrl"); alt_->SetName("run_save_alt"); shift_->SetName("run_save_shift");
        int id = 5001;
        for (auto *control : {ctrl_,alt_,shift_}) {
            language_.label(control,"ShortcutMapperSubDialg",id++); keys->Add(control,0,wxALIGN_CENTER_VERTICAL|wxRIGHT,8);
        }
        key_ = new wxChoice(this,wxID_ANY); key_->SetName("run_save_key");
        const auto appendKey = [&](const wxString &name,int code) { key_->Append(name); keyCodes_.push_back(code); };
        appendKey("None",WXK_NONE);
        for (const auto &[name,code] : std::initializer_list<std::pair<const char *,int>>{
            {"Backspace",WXK_BACK},{"Tab",WXK_TAB},{"Enter",WXK_RETURN},{"Esc",WXK_ESCAPE},{"Spacebar",WXK_SPACE},
            {"Page up",WXK_PAGEUP},{"Page down",WXK_PAGEDOWN},{"End",WXK_END},{"Home",WXK_HOME},
            {"Left",WXK_LEFT},{"Up",WXK_UP},{"Right",WXK_RIGHT},{"Down",WXK_DOWN},
            {"INS",WXK_INSERT},{"DEL",WXK_DELETE}}) appendKey(name,code);
        for (char c = '0';c <= '9';++c) appendKey(wxString(c),c);
        for (char c = 'A';c <= 'Z';++c) appendKey(wxString(c),c);
        for (int n = 0;n <= 9;++n) appendKey(wxString::Format("Numpad %d",n),WXK_NUMPAD0+n);
        for (const auto &[name,code] : std::initializer_list<std::pair<const char *,int>>{
            {"Num *",WXK_MULTIPLY},{"Num +",WXK_ADD},{"Num -",WXK_SUBTRACT},
            {"Num .",WXK_DECIMAL},{"Num /",WXK_DIVIDE}}) appendKey(name,code);
        for (int n = 1;n <= 24;++n) appendKey(wxString::Format("F%d",n),WXK_F1+n-1);
        appendKey("~",'`');
        for (const char c : std::string("-=[];'\\,./")) appendKey(wxString(c),c);
        key_->SetSelection(0); keys->Add(key_,1);
        root->Add(keys,0,wxEXPAND|wxALL,10);
        status_ = new wxStaticText(this,wxID_ANY,{}); status_->SetName("run_save_status");
        root->Add(status_,0,wxEXPAND|wxLEFT|wxRIGHT,10);
        auto *buttons = CreateStdDialogButtonSizer(wxOK|wxCANCEL);
        language_.label(FindWindow(wxID_OK),"ShortcutMapperSubDialg",1);
        language_.label(FindWindow(wxID_CANCEL),"ShortcutMapperSubDialg",2);
        root->Add(buttons,0,wxEXPAND|wxALL,10);
        SetSizer(root); language_.apply(this,settings); Fit(); SetMinSize(FromDIP(wxSize(420,180))); CentreOnParent();
        name_->Bind(wxEVT_TEXT,[this](wxCommandEvent &) { updateSave(); });
        key_->Bind(wxEVT_CHOICE,[this](wxCommandEvent &) { updateSave(); });
        for (auto *control : {ctrl_,alt_,shift_})
            control->Bind(wxEVT_CHECKBOX,[this](wxCommandEvent &) { updateSave(); });
        updateSave();
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            const auto name = std::string(name_->GetValue().utf8_string());
            std::string error;
            if (name.empty()) { status_->SetLabel("请填写名称。"); name_->SetFocus(); return; }
            if (!validShortcut()) {
                status_->SetLabel("字母、数字、空格、退格和回车快捷键需要 Ctrl 或 Alt。"); updateSave(); return;
            }
            const auto key = shortcut();
            if (!save_(name,key,error)) { status_->SetLabel(wxString::FromUTF8(error)); Layout(); return; }
            EndModal(wxID_OK);
        },wxID_OK);
    }
};

class RunDialog final : public LanguageDialog {
public:
    using Run = std::function<bool(const std::string &,std::string &)>;
    using Save = std::function<bool(const std::string &,const std::string &,const std::string &,std::string &)>;
    inline static constexpr std::array<const char *,11> variables{
        "FULL_CURRENT_PATH","CURRENT_DIRECTORY","FILE_NAME","NAME_PART","EXT_PART","CURRENT_WORD",
        "NPP_DIRECTORY","NPP_FULL_FILE_PATH","CURRENT_LINE","CURRENT_COLUMN","CURRENT_LINESTR"};
    RunDialog(wxWindow *parent,Run run,Save save,std::function<wxString(const std::string &)> conflicts = {})
        : LanguageDialog(parent,wxID_ANY,"运行..."),run_(std::move(run)),save_(std::move(save)),conflicts_(std::move(conflicts)) {
        SetName("run_dialog");
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *caption = new wxStaticBoxSizer(wxVERTICAL,this,"要运行的程序");
        language_.label(caption->GetStaticBox(),"Run",1903);
        auto *row = new wxBoxSizer(wxHORIZONTAL);
        command_ = new wxComboBox(this,wxID_ANY,{},wxDefaultPosition,FromDIP(wxSize(560,-1)),0,nullptr,wxCB_DROPDOWN|wxCB_SORT);
        command_->SetName("run_command");
        auto *browse = new wxButton(this,wxID_ANY,"...",wxDefaultPosition,FromDIP(wxSize(36,-1)));
        auto *variablesButton = new wxButton(this,wxID_ANY,"+",wxDefaultPosition,FromDIP(wxSize(36,-1)));
        browse->SetName("run_browse"); variablesButton->SetName("run_variables");
        row->Add(command_,1,wxRIGHT,6); row->Add(browse,0,wxRIGHT,6); row->Add(variablesButton);
        caption->Add(row,0,wxEXPAND|wxALL,8); root->Add(caption,0,wxEXPAND|wxALL,10);
        status_ = new wxStaticText(this,wxID_ANY,{}); status_->SetName("run_status");
        root->Add(status_,0,wxEXPAND|wxLEFT|wxRIGHT,10);
        auto *buttons = new wxBoxSizer(wxHORIZONTAL); buttons->AddStretchSpacer();
        auto *runButton = new wxButton(this,wxID_OK,"运行");
        auto *saveButton = new wxButton(this,wxID_SAVE,"保存...");
        auto *cancel = new wxButton(this,wxID_CANCEL,"取消");
        for (auto *button : {runButton,saveButton,cancel}) buttons->Add(button,0,wxRIGHT,8);
        buttons->AddStretchSpacer(); root->Add(buttons,0,wxEXPAND|wxALL,10);
        language_.title(this,"Run"); language_.label(runButton,"Run",1);
        language_.label(saveButton,"Run",1904); language_.label(cancel,"Run",2);
        SetSizer(root); Fit(); SetMinSize(GetSize()); runButton->SetDefault();
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            const auto command = std::string(command_->GetValue().utf8_string()); std::string error;
            if (command.empty()) { command_->SetFocus(); return; }
            if (run_(command,error)) { remember(command); status_->SetLabel({}); Hide(); }
            else {
                const int existing = command_->FindString(wxString::FromUTF8(command),false);
                if (existing != wxNOT_FOUND) command_->Delete(existing);
                command_->SetValue(wxString::FromUTF8(command)); status_->SetLabel(wxString::FromUTF8(error)); Layout();
            }
        },wxID_OK);
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { Hide(); },wxID_CANCEL);
        Bind(wxEVT_CLOSE_WINDOW,[this](wxCloseEvent &event) { Hide(); if (event.CanVeto()) event.Veto(); else event.Skip(); });
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            const auto command = std::string(command_->GetValue().utf8_string());
            if (command.empty()) { command_->SetFocus(); return; }
            ShortcutSaveDialog dialog(this,settings_,[this,command](const std::string &name,const std::string &key,std::string &error) {
                return save_(command,name,key,error);
            },conflicts_);
            dialog.ShowModal();
        },wxID_SAVE);
        browse->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            wxFileDialog dialog(this,"选择要运行的程序",{},{},"所有文件|*",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
            if (dialog.ShowModal() == wxID_OK) selectProgram(std::string(dialog.GetPath().utf8_string()));
        });
        variablesButton->Bind(wxEVT_BUTTON,[this,variablesButton](wxCommandEvent &) {
            wxMenu menu;
            for (size_t n = 0;n < variables.size();++n) {
                menu.Append(1960+static_cast<int>(n),wxString::FromUTF8(variables[n]));
                menu.Bind(wxEVT_MENU,[this,n](wxCommandEvent &) { insertVariable(n); },1960+static_cast<int>(n));
            }
            PopupMenu(&menu,variablesButton->GetPosition()+wxPoint(0,variablesButton->GetSize().y));
        });
    }
    void Configure(const EditorSettings &settings,bool centre = true) {
        settings_ = settings; language_.apply(this,settings); if (centre) CentreOnParent();
    }
    void FocusCommand() { command_->SetFocus(); command_->SetInsertionPointEnd(); }
    void insertVariable(size_t index) {
        if (index < variables.size()) command_->SetValue(command_->GetValue()+"$("+wxString::FromUTF8(variables[index])+")");
    }
    void selectProgram(const std::string &path) {
        remember(path.find(' ') == std::string::npos ? path : "\""+path+"\"");
    }
private:
    DialogLanguage language_;
    EditorSettings settings_;
    wxComboBox *command_;
    wxStaticText *status_;
    Run run_;
    Save save_;
    std::function<wxString(const std::string &)> conflicts_;
    void remember(const std::string &command) {
        const auto value = wxString::FromUTF8(command);
        int existing = command_->FindString(value,false);
        if (existing == wxNOT_FOUND) {
            command_->Append(value);
            existing = command_->FindString(value,false);
        }
        command_->SetSelection(existing);
    }
};
