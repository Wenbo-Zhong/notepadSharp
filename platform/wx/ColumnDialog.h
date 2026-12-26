#pragma once
#include "App.h"
#include "DialogLanguage.h"
#include <wx/wx.h>

class ColumnDialog final : public LanguageDialog {
public:
    explicit ColumnDialog(wxWindow *parent,const EditorSettings &settings = {})
        : LanguageDialog(parent,wxID_ANY,"列编辑",wxDefaultPosition,wxDefaultSize,wxDEFAULT_DIALOG_STYLE),
          state_(settings.columnEditor) {
        language_.title(this,"ColumnEditor");
        auto *root = new wxBoxSizer(wxVERTICAL);
        root->Add(new wxStaticText(this,wxID_ANY,"从光标所在行插入到文件末尾；矩形和多重选区逐项替换。"),0,wxALL,12);
        auto *grid = new wxFlexGridSizer(2,8,12); grid->AddGrowableCol(1);
        auto add = [&](const wxString &label,wxWindow *field,int id) {
            auto *caption = new wxStaticText(this,wxID_ANY,label);
            if (id) language_.label(caption,"ColumnEditor",id);
            grid->Add(caption,0,wxALIGN_CENTER_VERTICAL); grid->Add(field,1,wxEXPAND);
        };
        mode_ = new wxChoice(this,wxID_ANY); mode_->SetName("column_mode");
        mode_->Append("编号"); mode_->Append("文字"); mode_->SetSelection(state_.numbers ? 0 : 1);
        language_.choices(mode_,"ColumnEditor",{2033,2023}); add("内容",mode_,0);
        text_ = new wxTextCtrl(this,wxID_ANY,wxString::FromUTF8(state_.text)); text_->SetName("column_text"); add("文字",text_,2023);
        prefix_ = new wxTextCtrl(this,wxID_ANY,wxString::FromUTF8(state_.prefix));
        prefix_->SetName("column_prefix"); prefix_->SetMaxLength(256);
        prefix_->SetHint("例如 ID- 或 0x"); add("编号前缀",prefix_,0);
        start_ = new wxTextCtrl(this,wxID_ANY); start_->SetName("column_start"); add("起始编号",start_,2030);
        step_ = new wxTextCtrl(this,wxID_ANY); step_->SetName("column_step"); add("递增量",step_,2031);
        repeat_ = new wxTextCtrl(this,wxID_ANY); repeat_->SetName("column_repeat"); add("重复次数",repeat_,2036);
        format_ = new wxChoice(this,wxID_ANY); format_->SetName("column_format");
        for (const auto &label : {"十进制","十六进制","八进制","二进制"}) format_->Append(label);
        format_->SetSelection(state_.format == 4 ? 1 : state_.format);
        language_.choices(format_,"ColumnEditor",{2024,2026,2025,2027}); add("格式",format_,2032);
        hexCase_ = new wxChoice(this,wxID_ANY); hexCase_->SetName("column_hex_case");
        hexCase_->Append("a–f"); hexCase_->Append("A–F"); hexCase_->SetSelection(state_.format == 4 ? 1 : 0);
        add("十六进制字母",hexCase_,0);
        leading_ = new wxChoice(this,wxID_ANY); leading_->SetName("column_leading");
        for (const auto &label : {"无","补零","补空格"}) leading_->Append(label);
        leading_->SetSelection(state_.leading); language_.combo(leading_,"ColumnEditor",2039);
        add("前导",leading_,2038);
        root->Add(grid,1,wxEXPAND|wxLEFT|wxRIGHT,12);
        error_ = new wxStaticText(this,wxID_ANY,""); error_->SetName("column_error"); error_->SetForegroundColour(*wxRED);
        root->Add(error_,0,wxEXPAND|wxALL,12);
        root->Add(CreateSeparatedButtonSizer(wxOK|wxCANCEL),0,wxEXPAND|wxALL,12);
        language_.label(FindWindow(wxID_OK),"ColumnEditor",1);
        language_.label(FindWindow(wxID_CANCEL),"ColumnEditor",2);
        SetSizerAndFit(root); language_.apply(this,settings); Fit(); SetMinSize(GetSize()); CentreOnParent();
        renderNumbers();
        mode_->Bind(wxEVT_CHOICE,[this](wxCommandEvent &) { state_.numbers = mode_->GetSelection() == 0; updateMode(); });
        prefix_->Bind(wxEVT_TEXT,[this](wxCommandEvent &) { state_.prefix = prefix_->GetValue().utf8_string(); });
        text_->Bind(wxEVT_TEXT,[this](wxCommandEvent &) { state_.text = text_->GetValue().utf8_string(); updateMode(); });
        for (const auto &entry : std::vector<std::pair<wxTextCtrl *,int32_t *>>{
            {start_,&state_.initial},{step_,&state_.increase},{repeat_,&state_.repeat}}) {
            auto *field = entry.first; auto *value = entry.second;
            field->Bind(wxEVT_TEXT,[this,field,value](wxCommandEvent &) {
                const auto text = field->GetValue().utf8_string();
                int32_t parsed;
                if (text.empty()) *value = -1;
                else if (parseColumnNumber(text,state_.format,parsed) && (field != repeat_ || parsed >= 0)) {
                    // wxMSW can send a second event after a rejected edit restores the old value.
                    if (*value != parsed) error_->SetLabel("");
                    *value = parsed;
                } else {
                    renderNumbers(); error_->SetLabel("请输入当前进制的有效整数；重复次数须为非负数。"); Layout();
                }
            });
        }
        const auto changeFormat = [this](wxCommandEvent &) {
            state_.format = format_->GetSelection();
            if (state_.format == 1 && hexCase_->GetSelection() == 1) state_.format = 4;
            renderNumbers(); updateMode();
        };
        format_->Bind(wxEVT_CHOICE,changeFormat); hexCase_->Bind(wxEVT_CHOICE,changeFormat);
        leading_->Bind(wxEVT_CHOICE,[this](wxCommandEvent &) { state_.leading = leading_->GetSelection(); });
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            if (!readRequest()) return;
            EndModal(wxID_OK);
        },wxID_OK);
        updateMode();
    }
    ColumnRequest result() const { return result_; }
    ColumnEditorSettings state() const { return state_; }
    bool readRequest() {
        ColumnRequest request; request.original = true; request.numbers = state_.numbers;
        request.text = text_->GetValue().utf8_string(); request.format = state_.format; request.leading = state_.leading;
        if (request.numbers) {
            state_.prefix = prefix_->GetValue().utf8_string();
            request.prefix = state_.prefix;
            int32_t start,step,repeat;
            if (!parseColumnNumber(start_->GetValue().utf8_string(),state_.format,start) ||
                !parseColumnNumber(step_->GetValue().utf8_string(),state_.format,step) ||
                !parseColumnNumber(repeat_->GetValue().utf8_string(),state_.format,repeat) || repeat < 0) {
                error_->SetLabel("请输入当前进制的有效整数；重复次数须为非负数。"); Layout(); return false;
            }
            request.start = start; request.step = step; request.repeat = repeat ? uint64_t(repeat) : 1;
        }
        if (!validColumnRequest(request) || (!request.numbers && request.text.empty())) {
            error_->SetLabel("请输入单行文字或有效编号。"); Layout(); return false;
        }
        request.cancelled = false; result_ = std::move(request); return true;
    }
private:
    void renderNumbers() {
        for (const auto &[field,value] : std::vector<std::pair<wxTextCtrl *,int32_t>>{
            {start_,state_.initial},{step_,state_.increase},{repeat_,state_.repeat}}) {
            const auto text = value == -1 ? std::string{} : state_.format == 0 ? std::to_string(value) :
                columnDigits(uint64_t(value),state_.format);
            field->ChangeValue(wxString::FromUTF8(text));
        }
    }
    void updateMode() {
        const bool numbers = mode_->GetSelection() == 0;
        prefix_->Enable(numbers); text_->Enable(!numbers); start_->Enable(numbers); step_->Enable(numbers); repeat_->Enable(numbers);
        format_->Enable(numbers); leading_->Enable(numbers); hexCase_->Enable(numbers && format_->GetSelection() == 1);
        FindWindow(wxID_OK)->Enable(numbers || !text_->GetValue().empty());
    }
    wxChoice *mode_,*format_,*hexCase_,*leading_;
    wxTextCtrl *prefix_,*text_,*start_,*step_,*repeat_;
    wxStaticText *error_;
    ColumnEditorSettings state_;
    ColumnRequest result_;
    DialogLanguage language_;
};
