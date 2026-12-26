#pragma once
#include <wx/wx.h>
#include "App.h"
#include "SearchHistory.h"
#include <wx/textentry.h>
#include <wx/notebook.h>
#include <wx/checklst.h>
#include <wx/combobox.h>
#include <wx/slider.h>
#include "Workspace.h"
#include "DialogLanguage.h"

class SearchFrame final : public LanguageDialog {
public:
    explicit SearchFrame(wxWindow *owner,bool parametersOnly = false);
    ~SearchFrame() override;
    bool Show(bool show = true) override;
    void ShowFor(const FindRequest &seed,bool replaceMode,
                 const std::function<void(const FindRequest &)> &perform);
    void SetFeedback(const wxString &message) { status_->SetLabel(message); }
    void ConfigureHistory(const std::string &directory,bool writable);
    void SetHistory(const SearchHistory &history);
    const SearchHistory &history() const { return history_; }
    void ConfigureHistoryCallback(std::function<void(const SearchHistory &)> changed) { historyChanged_ = std::move(changed); }
    void UpdateIncrementalOptions(bool matchCase,bool highlight,bool count);
    void ConfigureDocumentFilter(std::function<std::string()> filter) { getDocumentFilter_ = std::move(filter); }
    void ConfigureActiveDocumentPath(std::function<std::string()> path) { getActiveDocumentPath_ = std::move(path); }
    void ConfigureProjectPanels(std::function<std::vector<WorkspaceProject>(size_t)> projects) {
        getPanelProjects_ = std::move(projects);
    }
    void ConfigureLanguage(const EditorSettings &settings);
    void SetDocumentAction(const std::function<void(const FindRequest &)> &perform) { perform_ = perform; }
    using SelectionRefresh = std::function<void(const std::function<void(const FindRequest &)> &)>;
    void ConfigureSelectionRefresh(SelectionRefresh refresh) { selectionRefresh_ = std::move(refresh); }
    void ConfigureFolders(const std::function<std::vector<WorkspaceProject>()> &projects,
                          const std::function<void(const FolderRequest &)> &perform,
                          const std::function<std::string()> &directory);
    void ShowFolder(const FindRequest &seed,bool replaceMode,bool projectMode,size_t project = SIZE_MAX,size_t panel = SIZE_MAX,
        const std::string &directory = {});
private:
    bool parametersOnly_;
    bool initialized_ = false;
    DialogLanguage language_;
    EditorSettings languageSettings_;
    std::vector<std::pair<wxWindow *,wxFont>> originalFonts_;
    wxNotebook *page_;
    wxButton *compactButton_ = nullptr;
    wxStaticText *replaceLabel_ = nullptr, *compactOptions_ = nullptr;
    wxSizer *transferButtons_ = nullptr, *options_ = nullptr, *modeRow_ = nullptr, *appearance_ = nullptr;
    bool compact_ = false;
    wxRect savedRect_;
    wxComboBox *openCombo_ = nullptr;
    int layoutPage_ = wxNOT_FOUND;
    wxChoice *syntax_ = nullptr, *encoding_ = nullptr;
    wxTextEntry *find_, *replace_;
    wxCheckBox *matchCase_, *wholeWord_, *wrap_, *backwards_, *selection_, *dot_, *unicode_;
    wxStaticText *status_;
    FindRequest request_;
    std::function<void(const FindRequest &)> perform_;
    SelectionRefresh selectionRefresh_;
    bool selectionPending_ = false, scopeReviewRequired_ = false;
    void OnActivate(wxActivateEvent &event);
    SearchHistory history_;
    std::string historyPath_, layoutPath_;
    bool writableHistory_ = false;
    bool corruptHistory_ = false;
    wxPanel *folderOptions_ = nullptr, *directoryRow_ = nullptr;
    wxComboBox *directory_ = nullptr, *include_ = nullptr;
    wxTextCtrl *exclude_ = nullptr;
    wxCheckListBox *projects_ = nullptr;
    wxCheckBox *recursive_ = nullptr, *hidden_ = nullptr;
    wxCheckBox *filterFollow_ = nullptr,*twoButtons_ = nullptr,*regexBackward_ = nullptr;
    wxCheckBox *markLine_ = nullptr,*purge_ = nullptr,*transparency_ = nullptr;
    wxRadioButton *inactive_ = nullptr,*always_ = nullptr;
    wxSlider *opacity_ = nullptr;
    std::function<void(const SearchHistory &)> historyChanged_;
    std::vector<WorkspaceProject> projectData_;
    std::vector<size_t> projectSources_;
    wxPanel *projectPanelRow_ = nullptr;
    wxCheckBox *projectPanels_[3]{};
    std::function<std::vector<WorkspaceProject>(size_t)> getPanelProjects_;
    std::function<std::string()> getDocumentFilter_;
    std::function<std::vector<WorkspaceProject>()> getProjects_;
    std::function<std::string()> getDirectory_;
    std::function<std::string()> getActiveDocumentPath_;
    std::function<void(const FolderRequest &)> folderPerform_;
    FolderRequest folderLimits_;
    void RefreshHistory();
    void PersistHistory();
    void StoreOptions();
    void ApplyTransparency(bool active);
    void ToggleCompactMode();
    void SaveLayout();
    void RestorePosition();
    void BindHistoryKeys(wxComboBox *combo,std::vector<std::string> &items);
    void UseActiveDirectory();
    void UpdateLayout(int page);
    void RefreshProjects();
    void OnAction(wxCommandEvent &event);
    void OnSyntax(wxCommandEvent &event);
    wxDECLARE_EVENT_TABLE();
};
FindRequest promptFindRequest(wxWindow *owner,const FindRequest &seed,bool replaceMode,
    const EditorSettings *settings = nullptr);
