#pragma once
#include "App.h"
#include "SearchHistory.h"
#include "DialogLanguage.h"
#include <wx/wx.h>
#include <wx/timer.h>

class IncrementalFindBar final : public LanguagePanel {
public:
    using Search = std::function<void(const FindRequest &,int)>;
    IncrementalFindBar(wxWindow *parent,Search search,std::function<void()> close)
        : LanguagePanel(parent),search_(std::move(search)),close_(std::move(close)),timer_(this) {
        auto *row = new wxBoxSizer(wxHORIZONTAL);
        auto *label = new wxStaticText(this,wxID_ANY,"增量搜索");
        language_.label(label,"IncrementalFind",1681); row->Add(label,0,wxALIGN_CENTER_VERTICAL|wxALL,5);
        text_ = new wxTextCtrl(this,wxID_ANY,{},wxDefaultPosition,wxSize(220,-1),wxTE_PROCESS_ENTER);
        text_->SetName("incremental_text");
        row->Add(text_,1,wxALIGN_CENTER_VERTICAL|wxALL,4);
        for (int direction : {-1,1}) {
            auto *button = new wxButton(this,wxID_ANY,direction < 0 ? "上一个" : "下一个");
            row->Add(button,0,wxALIGN_CENTER_VERTICAL|wxALL,3);
            button->Bind(wxEVT_BUTTON,[this,direction](wxCommandEvent &) { Run(direction); });
        }
        matchCase_ = new wxCheckBox(this,wxID_ANY,"区分大小写");
        highlight_ = new wxCheckBox(this,wxID_ANY,"标记全部");
        count_ = new wxCheckBox(this,wxID_ANY,"计数"); count_->SetValue(true);
        matchCase_->SetName("incremental_match_case"); highlight_->SetName("incremental_highlight");
        count_->SetName("incremental_count"); language_.label(count_,"IncrementalFind",1691);
        language_.label(matchCase_,"IncrementalFind",1685); language_.label(highlight_,"IncrementalFind",1690);
        row->Add(matchCase_,0,wxALIGN_CENTER_VERTICAL|wxALL,4);
        row->Add(highlight_,0,wxALIGN_CENTER_VERTICAL|wxALL,4);
        row->Add(count_,0,wxALIGN_CENTER_VERTICAL|wxALL,4);
        feedback_ = new wxStaticText(this,wxID_ANY,"");
        feedback_->SetName("incremental_feedback");
        row->Add(feedback_,0,wxALIGN_CENTER_VERTICAL|wxALL,4);
        auto *closeButton = new wxButton(this,wxID_ANY,"关闭");
        row->Add(closeButton,0,wxALIGN_CENTER_VERTICAL|wxALL,3); SetSizer(row);
        text_->Bind(wxEVT_TEXT,[this](wxCommandEvent &) { timer_.StartOnce(150); });
        text_->Bind(wxEVT_TEXT_ENTER,[this](wxCommandEvent &) { Run(1); });
        text_->Bind(wxEVT_KEY_DOWN,[this](wxKeyEvent &e) {
            if (e.GetKeyCode() == WXK_ESCAPE) close_();
            else if (e.GetKeyCode() == WXK_RETURN && e.ShiftDown()) Run(-1);
            else e.Skip();
        });
        Bind(wxEVT_TIMER,[this](wxTimerEvent &) { Run(0); });
        for (auto *check : {matchCase_,highlight_,count_})
            check->Bind(wxEVT_CHECKBOX,[this](wxCommandEvent &) {
                if (optionsChanged_) optionsChanged_(matchCase_->GetValue(),highlight_->GetValue(),count_->GetValue());
                Run(0);
            });
        closeButton->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { close_(); });
        Hide();
    }
    void Open(const std::string &selected) {
        if (!selected.empty()) text_->ChangeValue(wxString::FromUTF8(selected));
        Show(); text_->SetFocus(); text_->SelectAll(); if (!text_->IsEmpty()) Run(0);
    }
    void Feedback(const std::string &message) { feedback_->SetLabel(wxString::FromUTF8(message)); Layout(); }
    void ConfigureLanguage(const EditorSettings &settings) { language_.apply(this,settings); }
    bool highlight() const { return highlight_->GetValue(); }
    bool count() const { return count_->GetValue(); }
    void ConfigureOptions(const SearchHistory &history) {
        matchCase_->SetValue(history.incrementalMatchCase); highlight_->SetValue(history.incrementalHighlight);
        count_->SetValue(history.incrementalCount);
    }
    void ConfigureOptionsChanged(std::function<void(bool,bool,bool)> changed) { optionsChanged_ = std::move(changed); }
    void FocusInput() { text_->SetFocus(); }
    void Run(int direction) {
        timer_.Stop();
        FindRequest query; query.cancelled = false;
        query.find = text_->GetValue().utf8_string();
        query.matchCase = matchCase_->GetValue(); query.backwards = direction < 0;
        search_(query,direction);
    }
    void Close() { timer_.Stop(); Hide(); }
private:
    DialogLanguage language_;
    Search search_; std::function<void()> close_; wxTimer timer_;
    wxTextCtrl *text_; wxCheckBox *matchCase_,*highlight_,*count_; wxStaticText *feedback_;
    std::function<void(bool,bool,bool)> optionsChanged_;
};
