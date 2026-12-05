#pragma once
#include "DialogLanguage.h"
#include "GoToPosition.h"
#include <charconv>

class GoToDialog final : public LanguageDialog {
public:
    GoToDialog(wxWindow *parent,uint64_t currentLine,uint64_t lines,uint64_t currentOffset,uint64_t length,
        const EditorSettings &settings = {},bool offsetMode = false)
        : LanguageDialog(parent,wxID_ANY,"转到…"),currentLine_(currentLine),lines_(lines),
          currentOffset_(currentOffset),length_(length) {
        SetName("goto_position");
        auto *root = new wxBoxSizer(wxVERTICAL);
        const wxString modes[] = {"行号","字节偏移"};
        mode_ = new wxRadioBox(this,wxID_ANY,{},wxDefaultPosition,wxDefaultSize,2,modes,2);
        mode_->SetName("goto_mode"); mode_->SetSelection(offsetMode ? 1 : 0);
        language_.radioChoices(mode_,"GoToLine",{2007,2008});
        root->Add(mode_,0,wxEXPAND|wxALL,10);
        auto *grid = new wxFlexGridSizer(2,8,12); grid->AddGrowableCol(1);
        const auto row = [&](const char *label,int id,wxWindow *value) {
            auto *caption = new wxStaticText(this,wxID_ANY,wxString::FromUTF8(label));
            language_.label(caption,"GoToLine",id);
            grid->Add(caption,0,wxALIGN_CENTER_VERTICAL); grid->Add(value,0,wxEXPAND);
        };
        current_ = new wxStaticText(this,wxID_ANY,{}); current_->SetName("goto_current"); row("当前位置：",2004,current_);
        input_ = new wxTextCtrl(this,wxID_ANY,{}); input_->SetName("goto_value"); row("目标位置：",2005,input_);
        maximum_ = new wxStaticText(this,wxID_ANY,{}); maximum_->SetName("goto_maximum"); row("最后位置：",2006,maximum_);
        root->Add(grid,0,wxEXPAND|wxLEFT|wxRIGHT,10);
        root->Add(new wxStaticText(this,wxID_ANY,"行号从 1 开始，可填写“行号:列号”；字节偏移从 0 开始。"),0,wxALL,10);
        error_ = new wxStaticText(this,wxID_ANY,{}); error_->SetName("goto_error");
        root->Add(error_,0,wxEXPAND|wxLEFT|wxRIGHT,10);
        auto *buttons = CreateStdDialogButtonSizer(wxOK|wxCANCEL);
        language_.label(FindWindow(wxID_OK),"GoToLine",1);
        language_.label(FindWindow(wxID_CANCEL),"GoToLine",2);
        root->Add(buttons,0,wxEXPAND|wxALL,10);
        language_.title(this,"GoToLine");
        SetSizer(root); updateNumbers(); language_.apply(this,settings); Fit(); SetMinSize(GetSize()); CentreOnParent();
        mode_->Bind(wxEVT_RADIOBOX,[this](wxCommandEvent &) { updateNumbers(); });
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            const auto text = std::string(input_->GetValue().utf8_string());
            const auto colon = text.find(':');
            const auto number = [](const std::string &value,uint64_t &output) {
                const auto parsed = std::from_chars(value.data(),value.data()+value.size(),output);
                return !value.empty() && parsed.ec == std::errc() && parsed.ptr == value.data()+value.size();
            };
            GoToRequest value; value.offset = this->offsetMode();
            bool valid = number(text.substr(0,colon),value.position);
            if (colon != std::string::npos)
                valid = valid && !value.offset && number(text.substr(colon+1),value.column) && value.column > 0;
            if (!value.offset) valid = valid && value.position > 0;
            if (!valid) { error_->SetLabel("请输入有效的行号、行号:列号或非负字节偏移。"); Layout(); return; }
            value.cancelled = false; request_ = value; EndModal(wxID_OK);
        },wxID_OK);
        input_->SetFocus();
    }
    GoToRequest request() const { return request_; }
    bool offsetMode() const { return mode_->GetSelection() == 1; }
private:
    uint64_t currentLine_,lines_,currentOffset_,length_;
    wxRadioBox *mode_;
    wxStaticText *current_,*maximum_,*error_;
    wxTextCtrl *input_;
    DialogLanguage language_;
    GoToRequest request_;
    void updateNumbers() {
        const bool offset = offsetMode();
        current_->SetLabel(wxString::Format("%llu",static_cast<unsigned long long>(offset ? currentOffset_ : currentLine_)));
        maximum_->SetLabel(wxString::Format("%llu",static_cast<unsigned long long>(offset ? (length_ ? length_-1 : 0) : lines_)));
        Layout();
    }
};
