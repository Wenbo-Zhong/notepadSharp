#pragma once
#include "DialogLanguage.h"
#include <wx/weakref.h>

class FindInResultsDialog final : public LanguageDialog {
public:
    using Execute = std::function<void(const FindRequest &,bool)>;
    FindInResultsDialog(wxWindow *parent,Execute execute)
        : LanguageDialog(parent,wxID_ANY,"在搜索结果中查找"),execute_(std::move(execute)) {
        SetName("find_in_results");
        auto *root = new wxBoxSizer(wxVERTICAL);
        auto *label = new wxStaticText(this,wxID_ANY,"查找内容");
        language_.label(label,"FindInFinder",1711); root->Add(label,0,wxALL,10);
        find_ = new wxComboBox(this,wxID_ANY); find_->SetName("result_find_query");
        root->Add(find_,0,wxEXPAND|wxLEFT|wxRIGHT,10);
        auto check = [&](const char *text,const char *name,int id,bool value = false) {
            auto *control = new wxCheckBox(this,wxID_ANY,wxString::FromUTF8(text));
            control->SetName(name); control->SetValue(value); language_.label(control,"FindInFinder",id);
            root->Add(control,0,wxLEFT|wxRIGHT|wxTOP,10); return control;
        };
        foundLines_ = check("只在原结果的行中搜索","result_find_lines",1713,true);
        word_ = check("完整单词","result_find_word",1714);
        matchCase_ = check("区分大小写","result_find_case",1715);
        const wxString modes[] = {"普通","扩展转义（\\n、\\r、\\t、\\0、\\x…）","正则表达式"};
        mode_ = new wxRadioBox(this,wxID_ANY,"搜索模式",wxDefaultPosition,wxDefaultSize,3,modes,1);
        mode_->SetName("result_find_mode");
        language_.label(mode_,"FindInFinder",1716); language_.radioChoices(mode_,"FindInFinder",{1717,1718,1719});
        root->Add(mode_,0,wxEXPAND|wxALL,10);
        dotAll_ = check("点匹配换行","result_find_dotall",1720); dotAll_->Disable();
        auto *buttons = CreateStdDialogButtonSizer(wxOK|wxCANCEL);
        language_.label(FindWindow(wxID_OK),"FindInFinder",1);
        language_.label(FindWindow(wxID_CANCEL),"FindInFinder",2);
        root->Add(buttons,0,wxEXPAND|wxALL,10);
        language_.title(this,"FindInFinder"); SetSizer(root); Fit(); SetMinSize(GetSize()); CentreOnParent();
        mode_->Bind(wxEVT_RADIOBOX,[this](wxCommandEvent &) { updateMode(); });
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            FindRequest request; request.find = std::string(find_->GetValue().utf8_string());
            if (request.find.empty()) { find_->SetFocus(); return; }
            request.cancelled = false; request.regex = mode_->GetSelection() == 2;
            request.extended = mode_->GetSelection() == 1; request.matchCase = matchCase_->GetValue();
            request.wholeWord = !request.regex && word_->GetValue(); request.dotMatchesNewline = dotAll_->GetValue();
            if (find_->FindString(find_->GetValue()) == wxNOT_FOUND) find_->Append(find_->GetValue());
            const bool lines = foundLines_->GetValue();
            accepted_ = request; acceptedLines_ = lines;
            EndModal(wxID_OK);
        },wxID_OK);
        Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { EndModal(wxID_CANCEL); },wxID_CANCEL);
        Bind(wxEVT_CLOSE_WINDOW,[this](wxCloseEvent &) { EndModal(wxID_CANCEL); });
    }
    void Configure(const EditorSettings &settings) {
        find_->SetValue(wxString::FromUTF8(accepted_.find));
        foundLines_->SetValue(acceptedLines_);
        word_->SetValue(!accepted_.regex && accepted_.wholeWord);
        matchCase_->SetValue(accepted_.matchCase);
        mode_->SetSelection(accepted_.regex ? 2 : accepted_.extended ? 1 : 0);
        dotAll_->SetValue(accepted_.dotMatchesNewline);
        language_.apply(this,settings); updateMode(); Layout(); CentreOnParent();
    }
    int SearchModal() {
        // wxMSW treats a nonzero return code as EndModal during initialization.
        SetReturnCode(0);
        const int result = ShowModal();
        Hide();
        if (result == wxID_OK) execute_(accepted_,acceptedLines_);
        return result;
    }
private:
    DialogLanguage language_;
    Execute execute_;
    FindRequest accepted_;
    bool acceptedLines_ = true;
    wxComboBox *find_;
    wxCheckBox *foundLines_,*word_,*matchCase_,*dotAll_;
    wxRadioBox *mode_;
    void updateMode() {
        const bool regex = mode_->GetSelection() == 2;
        word_->Enable(!regex); dotAll_->Enable(regex);
    }
};
