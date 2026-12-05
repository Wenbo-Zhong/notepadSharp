#pragma once
#include "DialogLanguage.h"
#include "MacroRunRequest.h"
#include <wx/valtext.h>
#include <wx/weakref.h>
#include <charconv>

class MacroRunnerDialog final : public LanguageDialog {
public:
    using Execute = std::function<std::string(const MacroRunRequest &)>;
    MacroRunnerDialog(wxWindow *parent,Execute execute)
        : LanguageDialog(parent,wxID_ANY,"运行宏多次"),execute_(std::move(execute)) {
        SetName("macro_runner");
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *label = new wxStaticText(this,wxID_ANY,"要运行的宏");
        language_.label(label,"MultiMacro",8006); root->Add(label,0,wxALL,10);
        macros_ = new wxChoice(this,wxID_ANY); macros_->SetName("macro_runner_choices");
        root->Add(macros_,0,wxEXPAND|wxLEFT|wxRIGHT,10);
        const wxString options[] = {"运行指定次数","运行至文件末尾"};
        mode_ = new wxRadioBox(this,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,2,options,1);
        mode_->SetName("macro_runner_mode"); language_.radioChoices(mode_,"MultiMacro",{8001,8002});
        root->Add(mode_,0,wxEXPAND|wxALL,10);
        auto *times = new wxBoxSizer(wxHORIZONTAL);
        count_ = new wxTextCtrl(this,wxID_ANY,"1",wxDefaultPosition,wxDefaultSize,0,wxTextValidator(wxFILTER_DIGITS));
        count_->SetName("macro_runner_count"); count_->SetMaxLength(4);
        auto *suffix = new wxStaticText(this,wxID_ANY,"次"); language_.label(suffix,"MultiMacro",8005);
        times->Add(count_,1,wxRIGHT,8); times->Add(suffix,0,wxALIGN_CENTER_VERTICAL);
        root->Add(times,0,wxEXPAND|wxLEFT|wxRIGHT,10);
        status_ = new wxStaticText(this,wxID_ANY,{}); status_->SetName("macro_runner_status");
        root->Add(status_,0,wxEXPAND|wxALL,10);
        auto *buttons = CreateStdDialogButtonSizer(wxOK|wxCANCEL);
        language_.label(FindWindow(wxID_OK),"MultiMacro",1); language_.label(FindWindow(wxID_CANCEL),"MultiMacro",2);
        root->Add(buttons,0,wxEXPAND|wxALL,10);
        language_.title(this,"MultiMacro"); SetSizer(root); Fit(); SetMinSize(GetSize()); CentreOnParent();
        mode_->Bind(wxEVT_RADIOBOX,[this](wxCommandEvent &) { count_->Enable(mode_->GetSelection() == 0); });
        count_->Bind(wxEVT_KILL_FOCUS,[this](wxFocusEvent &event) { normalizeCount(); event.Skip(); });
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            const auto selected = macros_->GetSelection();
            if (selected < 0) return;
            normalizeCount();
            MacroRunRequest request; request.untilEnd = mode_->GetSelection() == 1; request.repetitions = countValue();
            request.current = current_ && selected == 0;
            if (!request.current) request.name = names_.at(selected-(current_ ? 1 : 0));
            const auto execute = execute_; wxWeakRef<MacroRunnerDialog> live(this);
            FindWindow(wxID_OK)->Enable(false); macros_->Enable(false); mode_->Enable(false); count_->Enable(false);
            const auto error = execute(request);
            if (live) {
                status_->SetLabel(wxString::FromUTF8(error.empty() ? "宏运行完成。" : error));
                FindWindow(wxID_OK)->Enable(true); macros_->Enable(true); mode_->Enable(true);
                count_->Enable(mode_->GetSelection() == 0); Layout();
            }
        },wxID_OK);
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { Hide(); },wxID_CANCEL);
        Bind(wxEVT_CLOSE_WINDOW,[this](wxCloseEvent &event) { Hide(); if (event.CanVeto()) event.Veto(); else event.Skip(); });
    }
    void Configure(const std::vector<std::string> &names,bool current,const EditorSettings &settings) {
        names_ = names; current_ = current; macros_->Clear();
        if (current) macros_->Append("当前录制的宏");
        for (const auto &name : names) macros_->Append(wxString::FromUTF8(name));
        if (macros_->GetCount()) macros_->SetSelection(0);
        FindWindow(wxID_OK)->Enable(macros_->GetCount() != 0);
        language_.apply(this,settings); Layout(); CentreOnParent();
    }
private:
    DialogLanguage language_;
    Execute execute_;
    wxChoice *macros_;
    wxRadioBox *mode_;
    wxTextCtrl *count_;
    wxStaticText *status_;
    std::vector<std::string> names_;
    bool current_ = false;
    int countValue() const {
        const auto value = std::string(count_->GetValue().utf8_string()); int count = 0;
        const auto parsed = std::from_chars(value.data(),value.data()+value.size(),count);
        return parsed.ec == std::errc() && parsed.ptr == value.data()+value.size() ? std::clamp(count,1,9999) : 1;
    }
    void normalizeCount() { count_->ChangeValue(wxString::Format("%d",countValue())); }
};
