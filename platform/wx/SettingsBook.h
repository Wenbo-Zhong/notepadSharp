#pragma once
#include <wx/simplebook.h>
#include <wx/listbox.h>

// Page labels remain authoritative for translation and direct page navigation.
class SettingsBook final : public wxSimplebook {
    wxListBox *sidebar_ = nullptr;
    void syncSelection() {
        if (sidebar_) sidebar_->SetSelection(GetSelection());
    }
public:
    explicit SettingsBook(wxWindow *parent) : wxSimplebook(parent,wxID_ANY) {}
    wxListBox *createSidebar(wxWindow *parent) {
        wxArrayString labels;
        for (size_t n = 0;n < GetPageCount();++n) labels.Add(GetPageText(n));
        sidebar_ = new wxListBox(parent,wxID_ANY,wxDefaultPosition,wxDefaultSize,
            labels,wxLB_SINGLE | wxBORDER_NONE);
        sidebar_->SetName("settings_sidebar");
        sidebar_->SetMinSize(parent->FromDIP(wxSize(180,-1)));
        sidebar_->SetMaxSize(parent->FromDIP(wxSize(180,-1)));
        syncSelection();
        sidebar_->Bind(wxEVT_LISTBOX,[this](wxCommandEvent &event) {
            SetSelection(static_cast<size_t>(event.GetSelection()));
            // Keep arrow-key navigation in the sidebar after showing a page.
            sidebar_->SetFocus();
        });
        return sidebar_;
    }
    bool SetPageText(size_t n,const wxString &text) override {
        if (!wxSimplebook::SetPageText(n,text)) return false;
        if (sidebar_) sidebar_->SetString(static_cast<unsigned>(n),text);
        return true;
    }
    int SetSelection(size_t n) override {
        const auto previous = wxSimplebook::SetSelection(n);
        syncSelection(); return previous;
    }
    int ChangeSelection(size_t n) override {
        const auto previous = wxSimplebook::ChangeSelection(n);
        syncSelection(); return previous;
    }
};
