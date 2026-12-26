#include "SearchDialog.h"
#include "SearchWindowPosition.h"
#include "NativeDirectoryDialog.h"
#include "WxStrings.h"
#include "FolderLimitsDialog.h"
#include <wx/combobox.h>
#include <wx/slider.h>
#include <wx/dirdlg.h>
#include <wx/display.h>
#include <wx/weakref.h>
#include "AtomicFile.h"
#include "TextEncoding.h"
#include "SearchPreferences.h"
#include "FolderFilters.h"
#include <filesystem>
#include <sstream>
namespace {
using notepadsharp::wxui::W;
using notepadsharp::wxui::U;
}
wxBEGIN_EVENT_TABLE(SearchFrame, wxDialog)
    EVT_BUTTON(wxID_ANY, SearchFrame::OnAction)
    EVT_CHOICE(wxID_ANY, SearchFrame::OnSyntax)
wxEND_EVENT_TABLE()

SearchFrame::SearchFrame(wxWindow *owner,bool parametersOnly)
    : LanguageDialog(owner,wxID_ANY,"查找与替换",wxDefaultPosition,wxDefaultSize,wxDEFAULT_DIALOG_STYLE|wxRESIZE_BORDER),
      parametersOnly_(parametersOnly) {
    auto *root=new wxBoxSizer(wxVERTICAL);
    page_=new wxNotebook(this,wxID_ANY); page_->SetName("search_tabs");
    const char *titles[] = {"titleFind","titleReplace","titleMark","titleFindInFiles","titleFindInProjects"};
    size_t tab = 0;
    for (const auto *label : {"查找","替换","标记","文件搜索","项目搜索"}) {
        page_->AddPage(new wxPanel(page_),label); language_.page(page_,tab,"Find",titles[tab]); ++tab;
    }
    page_->SetSelection(0);
    root->Add(page_,0,wxEXPAND|wxALL,8); page_->Show(!parametersOnly);
    page_->Bind(wxEVT_NOTEBOOK_PAGE_CHANGED,[this](wxBookCtrlEvent &) { wxCommandEvent event; OnSyntax(event); });
    auto *inputs = new wxBoxSizer(wxHORIZONTAL);
    auto *grid=new wxFlexGridSizer(0,2,FromDIP(6),FromDIP(8));
    auto *findLabel = new wxStaticText(this,wxID_ANY,"查找目标：");
    language_.label(findLabel,"Find",1620); grid->Add(findLabel,0,wxALIGN_CENTER_VERTICAL);
    wxControl *findControl = parametersOnly ? static_cast<wxControl *>(new wxTextCtrl(this,wxID_ANY)) :
        static_cast<wxControl *>(new wxComboBox(this,wxID_ANY));
    find_ = dynamic_cast<wxTextEntry *>(findControl); findControl->SetName("search_find"); grid->Add(findControl,1,wxEXPAND);
    replaceLabel_ = new wxStaticText(this,wxID_ANY,"替换为：");
    language_.label(replaceLabel_,"Find",1611); grid->Add(replaceLabel_,0,wxALIGN_CENTER_VERTICAL);
    wxControl *replaceControl = parametersOnly ? static_cast<wxControl *>(new wxTextCtrl(this,wxID_ANY)) :
        static_cast<wxControl *>(new wxComboBox(this,wxID_ANY));
    replace_ = dynamic_cast<wxTextEntry *>(replaceControl); replaceControl->SetName("search_replace"); grid->Add(replaceControl,1,wxEXPAND);
    grid->AddGrowableCol(1,1);
    inputs->Add(grid,1,wxEXPAND);
    if (!parametersOnly) {
        transferButtons_ = new wxBoxSizer(wxHORIZONTAL);
        const auto transfer = [&](const char *name,const char *label,int direction) {
            auto *button = new wxButton(this,wxID_ANY,W(label),wxDefaultPosition,wxDefaultSize,wxBU_EXACTFIT);
            button->SetName(name);
            button->SetMinSize(wxSize(FromDIP(direction ? 32 : 54),-1));
            transferButtons_->Add(button,0,wxLEFT,FromDIP(4));
            button->Bind(wxEVT_BUTTON,[this,direction](wxCommandEvent &) {
                const auto find = find_->GetValue(), replace = replace_->GetValue();
                if (find == replace) return;
                // A one-way copy never clears the destination. Swapping permits either side to be empty.
                if (direction == 0 || (direction < 0 && !replace.empty())) find_->ChangeValue(replace);
                if (direction == 0 || (direction > 0 && !find.empty())) replace_->ChangeValue(find);
            });
        };
        transfer("search_swap","交换",0);
        transfer("search_copy_to_replace","↓",1);
        transfer("search_copy_to_find","↑",-1);
        inputs->Add(transferButtons_,0,wxALIGN_CENTER_VERTICAL);
    }
    root->Add(inputs,0,wxEXPAND|wxLEFT|wxRIGHT,FromDIP(8));
    auto *opts=new wxFlexGridSizer(3,3,2,12);
    matchCase_=new wxCheckBox(this,wxID_ANY,"匹配大小写");wholeWord_=new wxCheckBox(this,wxID_ANY,"全词匹配");
    matchCase_->SetName("search_match_case"); wholeWord_->SetName("search_whole_word");
    wrap_=new wxCheckBox(this,wxID_ANY,"循环查找");backwards_=new wxCheckBox(this,wxID_ANY,"反向查找");
    wrap_->SetName("search_wrap"); backwards_->SetName("search_backwards");
    selection_=new wxCheckBox(this,wxID_ANY,"选区范围"); selection_->SetName("search_selection");
    dot_=new wxCheckBox(this,wxID_ANY,". 匹配换行");
    for (const auto &entry : {std::pair<wxWindow *,int>{matchCase_,1604},{wholeWord_,1603},{wrap_,1606},
        {backwards_,1722},{selection_,1632},{dot_,1703}}) language_.label(entry.first,"Find",entry.second);
    for(auto *c:{matchCase_,wholeWord_,wrap_,backwards_,selection_,dot_})opts->Add(c,0,wxALL,3);
    root->Add(opts,0,wxALL,6);
    options_ = opts;
    if (!parametersOnly) {
        folderOptions_ = new wxPanel(this);
        auto *folder = new wxBoxSizer(wxVERTICAL);
        directoryRow_ = new wxPanel(folderOptions_);
        auto *row = new wxBoxSizer(wxHORIZONTAL);
        auto *directoryLabel = new wxStaticText(directoryRow_,wxID_ANY,"目录");
        language_.label(directoryLabel,"Find",1655); row->Add(directoryLabel,0,wxALIGN_CENTER_VERTICAL|wxRIGHT,6);
        directory_ = new wxComboBox(directoryRow_,wxID_ANY); directory_->SetName("search_directory");
        row->Add(directory_,1,wxEXPAND);
        auto *browse = new wxButton(directoryRow_,wxID_ANY,"浏览…"); row->Add(browse,0,wxLEFT,6);
        browse->SetName("search_browse");
        auto *activeDir = new wxButton(directoryRow_,wxID_ANY,"当前文件目录",wxDefaultPosition,wxDefaultSize,wxBU_EXACTFIT);
        activeDir->SetName("search_directory_from_document");
        activeDir->SetToolTip("使用当前文档所在目录");
        language_.tooltip(activeDir,"find-in-files-dir-from-active-doc-tip","使用当前文档所在目录");
        activeDir->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { UseActiveDirectory(); });
        row->Add(activeDir,0,wxLEFT,FromDIP(6));
        directoryRow_->SetSizer(row); folder->Add(directoryRow_,0,wxEXPAND|wxBOTTOM,6);
        browse->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            const auto path = chooseNativeDirectory(this,languageSettings_,
                nativeMiscString(languageSettings_,"find-in-files-select-folder","选择搜索目录"),U(directory_->GetValue()));
            if (!path.empty()) directory_->SetValue(W(path));
        });
        projectPanelRow_ = new wxPanel(folderOptions_);
        auto *panelFlags = new wxBoxSizer(wxHORIZONTAL);
        for (size_t n = 0;n < 3;++n) {
            projectPanels_[n] = new wxCheckBox(projectPanelRow_,wxID_ANY,wxString::Format("项目面板 %zu",n+1));
            projectPanels_[n]->SetName(wxString::Format("search_project_panel_%zu",n+1));
            language_.label(projectPanels_[n],"Find",1662+int(n));
            panelFlags->Add(projectPanels_[n],0,wxRIGHT,12);
            projectPanels_[n]->Bind(wxEVT_CHECKBOX,[this](wxCommandEvent &) { StoreOptions(); RefreshProjects(); });
        }
        projectPanelRow_->SetSizer(panelFlags); folder->Add(projectPanelRow_,0,wxEXPAND|wxBOTTOM,6);
        projects_ = new wxCheckListBox(folderOptions_,wxID_ANY,wxDefaultPosition,wxSize(-1,90)); projects_->SetName("search_projects");
        folder->Add(projects_,0,wxEXPAND|wxBOTTOM,6);
        auto *fields = new wxFlexGridSizer(2,6,8); fields->AddGrowableCol(1);
        include_ = new wxComboBox(folderOptions_,wxID_ANY,"*"); include_->SetName("search_include");
        exclude_ = new wxTextCtrl(folderOptions_,wxID_ANY,".git/**;node_modules/**"); exclude_->SetName("search_exclude");
        auto *filterLabel = new wxStaticText(folderOptions_,wxID_ANY,"过滤器（空格/分号分隔）");
        language_.label(filterLabel,"Find",1654); fields->Add(filterLabel,0,wxALIGN_CENTER_VERTICAL); fields->Add(include_,1,wxEXPAND);
        for (auto *control : std::vector<wxWindow *>{filterLabel,include_})
            language_.tooltip(control,"find-in-files-filter-tip",
                "示例：*.cpp *.h；!*.exe 排除文件，!\\tests 排除目录，!+\\log* 递归排除目录。");
        fields->Add(new wxStaticText(folderOptions_,wxID_ANY,"排除（相对路径）"),0,wxALIGN_CENTER_VERTICAL); fields->Add(exclude_,1,wxEXPAND);
        encoding_ = new wxChoice(folderOptions_,wxID_ANY); encoding_->Append("自动检测");
        for (const auto &name : TextEncoding::choices()) encoding_->Append(W(name));
        encoding_->SetSelection(0);
        fields->Add(new wxStaticText(folderOptions_,wxID_ANY,"读取编码"),0,wxALIGN_CENTER_VERTICAL); fields->Add(encoding_,1,wxEXPAND);
        folder->Add(fields,0,wxEXPAND);
        auto *flags = new wxBoxSizer(wxHORIZONTAL);
        recursive_ = new wxCheckBox(folderOptions_,wxID_ANY,"包含子目录"); recursive_->SetValue(true);
        hidden_ = new wxCheckBox(folderOptions_,wxID_ANY,"包含隐藏文件");
        language_.label(recursive_,"Find",1658); language_.label(hidden_,"Find",1659);
        flags->Add(recursive_,0,wxRIGHT,12); flags->Add(hidden_);
        filterFollow_ = new wxCheckBox(folderOptions_,wxID_ANY,"过滤器随当前语言更新");
        filterFollow_->SetName("search_filter_follow");
        flags->Add(filterFollow_,0,wxLEFT,12);
        auto *budgets = new wxButton(folderOptions_,wxID_ANY,"搜索预算…"); budgets->SetName("search_budgets");
        flags->AddStretchSpacer(); flags->Add(budgets,0,wxLEFT,12);
        budgets->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { editFolderLimits(this,folderLimits_); });
        folder->Add(flags,0,wxTOP,6); folderOptions_->SetSizer(folder);
        root->Add(folderOptions_,0,wxEXPAND|wxLEFT|wxRIGHT,8); folderOptions_->Hide();
    }
    auto *modeRow=new wxBoxSizer(wxHORIZONTAL);
    modeRow_ = modeRow;
    syntax_=new wxChoice(this,wxID_ANY);syntax_->Append("普通");syntax_->Append("扩展");syntax_->Append("正则");
    syntax_->SetSelection(0); syntax_->SetName("search_syntax"); modeRow->Add(syntax_,0,wxRIGHT,12);
    language_.choices(syntax_,"Find",{1625,1626,1605});
    unicode_=new wxCheckBox(this,wxID_ANY,"完整 Unicode（ICU 属性、折叠、字素簇）");
    modeRow->Add(unicode_,0,wxALIGN_CENTER_VERTICAL);root->Add(modeRow,0,wxALL,8);
    if (!parametersOnly) {
        auto *extra = new wxBoxSizer(wxHORIZONTAL);
        twoButtons_ = new wxCheckBox(this,wxID_ANY,"分别显示向上/向下查找");
        regexBackward_ = new wxCheckBox(this,wxID_ANY,"允许反向正则查找");
        markLine_ = new wxCheckBox(this,wxID_ANY,"标记所在行");
        purge_ = new wxCheckBox(this,wxID_ANY,"先清除旧标记");
        twoButtons_->SetName("search_two_buttons"); regexBackward_->SetName("search_regex_backward");
        markLine_->SetName("search_mark_line"); purge_->SetName("search_purge");
        language_.misc(twoButtons_,"two-find-buttons-tip");
        language_.tooltip(twoButtons_,"two-find-buttons-tip","2 find buttons mode");
        language_.label(markLine_,"Find",1616);
        language_.label(purge_,"Find",1618);
        for (auto *control : {twoButtons_,regexBackward_,markLine_,purge_})
            extra->Add(control,0,wxALL,4);
        root->Add(extra,0,wxEXPAND|wxLEFT|wxRIGHT,8);
    }
    auto *feedback = new wxBoxSizer(wxHORIZONTAL);
    status_=new wxStaticText(this,wxID_ANY,"正则替换支持 \\1、$1、$+{name}。",
                             wxDefaultPosition,wxDefaultSize,wxST_ELLIPSIZE_END);
    status_->SetName("search_status");
    feedback->Add(status_,1,wxALIGN_CENTER_VERTICAL);
    if (!parametersOnly) {
        compactOptions_ = new wxStaticText(this,wxID_ANY,"");
        compactOptions_->SetName("search_compact_options");
        compactOptions_->Hide();
        root->Add(compactOptions_,0,wxLEFT|wxRIGHT|wxTOP,FromDIP(8));
        compactButton_ = new wxButton(this,wxID_ANY,"精简",wxDefaultPosition,wxDefaultSize,wxBU_EXACTFIT);
        compactButton_->SetName("search_compact");
        compactButton_->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { ToggleCompactMode(); });
        feedback->Add(compactButton_,0,wxLEFT|wxALIGN_CENTER_VERTICAL,FromDIP(6));
    }
    root->Add(feedback,0,wxEXPAND|wxLEFT|wxRIGHT|wxTOP,FromDIP(8));
    if(parametersOnly) root->Add(CreateStdDialogButtonSizer(wxOK|wxCANCEL),0,wxEXPAND|wxALL,8);
    else {
        auto *actions=new wxBoxSizer(wxHORIZONTAL);
        const struct{const char*name;int tag;} acts[]={{"查找下一个",1},{"查找上一个",2},{"计数",3},
            {"查找当前文档",4},{"查找所有文档",5},{"替换",6},{"全部替换",7},{"替换打开文档",8},{"标记全部",9},{"清除标记",10},
            {"开始搜索",11},{"替换预览",12}};
        const int resources[] = {1,-1,1614,1641,1636,1608,1609,1635,1615,1633,1656,-1};
        for(auto a:acts) {
            auto *button = new wxButton(this,a.tag,W(a.name)); actions->Add(button,1,wxEXPAND|wxLEFT|wxRIGHT,FromDIP(2));
            if (resources[a.tag-1] >= 0) language_.label(button,"Find",resources[a.tag-1]);
            if (a.tag==1) language_.tooltip(button,"shift-change-direction-tip","按 Shift+Enter 反向查找。");
        }
        root->Add(actions,0,wxEXPAND|wxALL,8);
        auto *appearance = new wxBoxSizer(wxHORIZONTAL);
        appearance_ = appearance;
        auto *transparencyLabel = new wxStaticText(this,wxID_ANY,"不透明度");
        appearance->Add(transparencyLabel,0,wxALIGN_CENTER_VERTICAL|wxRIGHT,6);
        opacity_ = new wxSlider(this,wxID_ANY,150,20,200); opacity_->SetName("search_opacity");
        transparency_ = new wxCheckBox(this,wxID_ANY,"启用透明度"); transparency_->SetName("search_transparency");
        transparency_->SetValue(true); language_.label(transparency_,"Find",1686);
        inactive_ = new wxRadioButton(this,wxID_ANY,"失去焦点",wxDefaultPosition,wxDefaultSize,wxRB_GROUP);
        inactive_->SetValue(true); inactive_->SetName("search_inactive");
        always_ = new wxRadioButton(this,wxID_ANY,"始终"); always_->SetName("search_always");
        language_.label(inactive_,"Find",1687);
        language_.label(always_,"Find",1688);
        auto *clear = new wxButton(this,wxID_ANY,"清空历史");
        appearance->Add(opacity_,1,wxRIGHT,6); appearance->Add(transparency_,0,wxALIGN_CENTER_VERTICAL|wxRIGHT,6);
        appearance->Add(inactive_,0,wxALIGN_CENTER_VERTICAL|wxRIGHT,6);
        appearance->Add(always_,0,wxALIGN_CENTER_VERTICAL|wxRIGHT,6); appearance->Add(clear);
        root->Add(appearance,0,wxEXPAND|wxALL,8);
        opacity_->Bind(wxEVT_SLIDER,[this](wxCommandEvent &) {
            history_.transparency = opacity_->GetValue(); PersistHistory(); ApplyTransparency(true);
        });
        const auto transparencyChanged = [this](wxCommandEvent &) {
            history_.transparencyMode = transparency_->GetValue() ? (inactive_->GetValue() ? 1 : 2) : 0;
            PersistHistory(); ApplyTransparency(true);
        };
        transparency_->Bind(wxEVT_CHECKBOX,transparencyChanged);
        inactive_->Bind(wxEVT_RADIOBUTTON,transparencyChanged); always_->Bind(wxEVT_RADIOBUTTON,transparencyChanged);
        Bind(wxEVT_ACTIVATE,[this](wxActivateEvent &event) { ApplyTransparency(event.GetActive()); event.Skip(); });
        clear->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            corruptHistory_ = false;
            history_.find.clear(); history_.replace.clear(); history_.paths.clear(); history_.filters.clear();
            RefreshHistory(); PersistHistory();
        });
    }
    for (auto *control : {matchCase_,wholeWord_,wrap_,backwards_,dot_,recursive_,hidden_,
                           filterFollow_,twoButtons_,regexBackward_,markLine_,purge_})
        if (control) control->Bind(wxEVT_CHECKBOX,[this,control](wxCommandEvent &) {
            if (control == filterFollow_ && filterFollow_->GetValue() && getDocumentFilter_)
                include_->ChangeValue(W(getDocumentFilter_()));
            wxCommandEvent event; OnSyntax(event); StoreOptions();
        });
    for (auto *field : {dynamic_cast<wxWindow *>(find_),dynamic_cast<wxWindow *>(replace_),
                       static_cast<wxWindow *>(directory_),static_cast<wxWindow *>(include_)})
        if (field) originalFonts_.push_back({field,field->GetFont()});
    SetSizer(root);
    if (parametersOnly) {
        const auto minimum = GetSizer()->CalcMin();
        const wxSize size(std::max(FromDIP(480),minimum.x),minimum.y);
        SetMinClientSize(size);
        SetClientSize(size);
    } else {
        BindHistoryKeys(dynamic_cast<wxComboBox *>(find_),history_.find);
        BindHistoryKeys(dynamic_cast<wxComboBox *>(replace_),history_.replace);
        BindHistoryKeys(directory_,history_.paths);
        BindHistoryKeys(include_,history_.filters);
        Bind(wxEVT_DISPLAY_CHANGED,[this](wxDisplayChangedEvent &event) {
            event.Skip();
            if (IsShown() && !IsIconized()) { savedRect_ = GetRect(); RestorePosition(); }
        });
        ConfigureLanguage(languageSettings_);
    }
    CentreOnParent();
    Bind(wxEVT_ACTIVATE,&SearchFrame::OnActivate,this);
    wxCommandEvent event; OnSyntax(event);
}
SearchFrame::~SearchFrame() {
    if (!parametersOnly_ && IsShown()) SaveLayout();
}
bool SearchFrame::Show(bool show) {
    if (!parametersOnly_ && show != IsShown()) {
        if (show) RestorePosition();
        else SaveLayout();
    }
    return LanguageDialog::Show(show);
}
void SearchFrame::BindHistoryKeys(wxComboBox *combo,std::vector<std::string> &items) {
    combo->Bind(wxEVT_COMBOBOX_DROPDOWN,[this,combo](wxCommandEvent &e) { openCombo_ = combo; e.Skip(); });
    combo->Bind(wxEVT_COMBOBOX_CLOSEUP,[this](wxCommandEvent &e) { openCombo_ = nullptr; e.Skip(); });
    combo->Bind(wxEVT_CHAR_HOOK,[this,combo,&items](wxKeyEvent &e) {
        if (openCombo_ == combo) {
            // Delete only a highlighted history entry. A closed combo keeps
            // its native editing keys and Enter accepts a popup selection.
            if (e.GetKeyCode() != WXK_DELETE || e.HasAnyModifiers()) { e.Skip(); return; }
            const int index = combo->GetCurrentSelection();
            if (index == wxNOT_FOUND) { e.Skip(); return; }
            const auto it = std::find(items.begin(),items.end(),U(combo->GetString(index)));
            if (it == items.end()) return;
            items.erase(it);
            combo->Delete(index);
            if (combo->GetCount()) combo->SetSelection(std::min(index,int(combo->GetCount())-1));
            else combo->ChangeValue({});
            PersistHistory();
            return;
        }
        if ((e.GetKeyCode() != WXK_RETURN && e.GetKeyCode() != WXK_NUMPAD_ENTER) ||
            (e.GetModifiers() != wxMOD_NONE && e.GetModifiers() != wxMOD_SHIFT)) { e.Skip(); return; }
        const int page = page_->GetSelection();
        if (page >= 2 && e.ShiftDown()) { e.Skip(); return; }
        const int action = page < 2 ? (e.ShiftDown() ? 2 : 1) : (page == 2 ? 9 : 11);
        wxCommandEvent command(wxEVT_BUTTON,action);
        OnAction(command);
    });
}
void SearchFrame::OnActivate(wxActivateEvent &event) {
    event.Skip();
    if (!event.GetActive() || parametersOnly_ || !selectionRefresh_ || selectionPending_) return;
    const bool before = selection_->GetValue();
    const auto *focus = wxWindow::FindFocus();
    const int action = focus && focus->GetParent() == this ? focus->GetId() : 0;
    selectionPending_ = true;
    wxWeakRef<SearchFrame> window(this);
    selectionRefresh_([window,before,action](const FindRequest &seed) {
        if (!window) return;
        auto *frame = window.get();
        frame->selectionPending_ = false;
        frame->request_.selectionAvailable = seed.selectionAvailable;
        if (frame->languageSettings_.inSelectionThreshold != 0) frame->selection_->SetValue(seed.inSelection);
        frame->request_.inSelection = frame->selection_->GetValue();
        frame->scopeReviewRequired_ = before != frame->request_.inSelection &&
            (action == 3 || action == 4 || action == 7 || action == 9 || action == 10);
        wxCommandEvent syntax; frame->OnSyntax(syntax);
    });
}
void SearchFrame::ConfigureLanguage(const EditorSettings &settings) {
    const bool imported = !parametersOnly_ && settings.findWindowImported &&
        (!languageSettings_.findWindowImported || settings.findWindowLeft != languageSettings_.findWindowLeft ||
         settings.findWindowTop != languageSettings_.findWindowTop || settings.findWindowRight != languageSettings_.findWindowRight ||
         settings.findWindowBottom != languageSettings_.findWindowBottom || settings.findWindowLessMode != languageSettings_.findWindowLessMode);
    if (imported) {
        savedRect_ = SearchWindowPosition::fromEdges(settings.findWindowLeft,settings.findWindowTop,
            settings.findWindowRight,settings.findWindowBottom);
        compact_ = settings.findWindowLessMode;
        layoutPage_ = wxNOT_FOUND;
    }
    languageSettings_ = settings;
    for (const auto &[field,font] : originalFonts_) {
        field->SetFont(font);
    }
    language_.apply(this,settings);
    // Interface styling can adjust the native font during the initial layout.
    // Save that resolved font before temporarily overriding its family.
    for (auto &[field,font] : originalFonts_) {
        font = field->GetFont();
        if (settings.monospacedFind)
            field->SetFont(wxFont(wxFontInfo(font.GetPointSize()).Family(wxFONTFAMILY_TELETYPE)));
    }
    if (parametersOnly_) {
        SetTitle(W(dialogAttribute(settings,"Find","title","查找与替换")));
    } else {
        const char *labels[] = {"交换查找和替换的内容","把查找内容复制到替换框","把替换内容复制到查找框"};
        for (int i=0;i<3;++i)
            transferButtons_->GetItem(size_t(i))->GetWindow()->SetToolTip(
                W(dialogItem(settings,"Find/Menu",1726+i,labels[i])));
        wxCommandEvent event; OnSyntax(event);
        if (imported && IsShown()) RestorePosition();
    }
}
void SearchFrame::UseActiveDirectory() {
    const auto file = std::filesystem::u8path(getActiveDocumentPath_ ? getActiveDocumentPath_() : std::string());
    std::error_code ec;
    const auto path = file.empty() ? std::filesystem::path() : std::filesystem::absolute(file,ec);
    if (ec || path.empty() || !std::filesystem::is_regular_file(path,ec)) {
        SetFeedback("当前文档尚未保存或文件已不存在，搜索目录保持不变。");
        return;
    }
    directory_->ChangeValue(W(path.parent_path().u8string()));
    directory_->SetInsertionPointEnd();
    SetFeedback("已使用当前文档所在目录。");
}
void SearchFrame::ToggleCompactMode() {
    compact_ = !compact_;
    layoutPage_ = wxNOT_FOUND;
    wxCommandEvent event;
    OnSyntax(event);
    SaveLayout();
}
void SearchFrame::SaveLayout() {
    if (IsShown() && !IsIconized() && !IsMaximized()) savedRect_ = GetRect();
    if (writableHistory_ && !layoutPath_.empty()) {
        std::string layout = compact_ ? "compact\n" : "expanded\n", error;
        if (!savedRect_.IsEmpty()) {
            layout += std::to_string(savedRect_.x)+" "+std::to_string(savedRect_.y)+" "+
                std::to_string(savedRect_.x+savedRect_.width)+" "+std::to_string(savedRect_.y+savedRect_.height)+"\n";
        }
        if (!writeFileAtomic(layoutPath_,layout,error))
            SetFeedback(W("查找窗口布局未保存。"+error));
    }
}
void SearchFrame::RestorePosition() {
    if (savedRect_.IsEmpty()) { CentreOnParent(); return; }
    std::vector<wxRect> areas;
    for (unsigned i = 0; i < wxDisplay::GetCount(); ++i) {
        const wxDisplay display(i);
        if (display.IsOk()) areas.push_back(display.GetClientArea());
    }
    const auto rect = SearchWindowPosition::viewable(savedRect_,GetMinSize(),FromDIP(32),areas);
    if (rect.IsEmpty()) CentreOnParent();
    else SetSize(rect,wxSIZE_ALLOW_MINUS_ONE);
}
void SearchFrame::UpdateLayout(int page) {
    const bool replace = page == 1 || page >= 3;
    replaceLabel_->Show(replace);
    dynamic_cast<wxWindow *>(replace_)->Show(replace);
    transferButtons_->ShowItems(replace);
    options_->ShowItems(!compact_);
    modeRow_->ShowItems(!compact_);
    appearance_->ShowItems(!compact_);
    markLine_->Show(!compact_ && page == 2); purge_->Show(!compact_ && page == 2);
    twoButtons_->Show(!compact_ && page < 2); regexBackward_->Show(!compact_ && page < 2);
    compactButton_->SetLabel(Translate(compact_ ? "展开" : "精简"));
    compactOptions_->Show(compact_);
    if (compact_) {
        // Keep search scope visible even when the option controls are collapsed.
        wxString summary = syntax_->GetStringSelection();
        const auto showOption = [&](wxCheckBox *option) {
            if (option->IsEnabled() && option->GetValue()) summary += " · " + option->GetLabelText();
        };
        if (syntax_->GetSelection() == 2 && unicode_->GetValue()) summary += " · ICU";
        for (auto *option : {matchCase_,wholeWord_,wrap_,backwards_,selection_,dot_}) showOption(option);
        if (page == 2) { showOption(markLine_); showOption(purge_); }
        compactOptions_->SetLabelText(summary);
    }
    folderOptions_->Layout();
    const auto minimum = GetSizer()->CalcMin();
    const wxSize required(std::max(FromDIP(620),minimum.x),minimum.y);
    SetMinClientSize(required);
    const auto current = GetClientSize();
    const int height = layoutPage_ != page ? required.y : std::max(required.y,current.y);
    const wxSize target(std::max(required.x,current.x),height);
    layoutPage_ = page;
    if (target != current) SetClientSize(target);
    Layout();
}
void SearchFrame::ShowFor(const FindRequest &seed,bool replaceMode,const std::function<void(const FindRequest &)> &perform) {
    perform_=perform;
    if (!parametersOnly_) {
        if (getDirectory_ && (languageSettings_.fillDirectoryFromActive || directory_->GetValue().empty()))
            directory_->SetValue(W(getDirectory_()));
        if (filterFollow_->GetValue() && getDocumentFilter_) include_->ChangeValue(W(getDocumentFilter_()));
        RefreshProjects();
    }
    const bool scope = initialized_ && seed.selectionSeed && languageSettings_.inSelectionThreshold == 0 ?
        selection_->GetValue() : seed.inSelection;
    request_.selectionAvailable = seed.selectionAvailable;
    request_.inSelection = scope;
    selection_->SetValue(scope); selection_->Enable(seed.selectionAvailable);
    if (!initialized_ || (!seed.selectionSeed && (!IsShown() || seed.find != request_.find))) {
        request_=seed;find_->SetValue(W(seed.find));replace_->SetValue(W(seed.replace));
        matchCase_->SetValue(seed.matchCase);wholeWord_->SetValue(seed.wholeWord);wrap_->SetValue(seed.wrapAround);
        backwards_->SetValue(seed.backwards);selection_->SetValue(seed.inSelection);dot_->SetValue(seed.dotMatchesNewline);
        unicode_->SetValue(seed.unicode);syntax_->SetSelection(seed.regex?2:seed.extended?1:0);
        if (!parametersOnly_) { markLine_->SetValue(seed.markLine); purge_->SetValue(seed.purge); }
    } else if (seed.selectionSeed && seed.autoFilled) {
        request_.find = seed.find; find_->SetValue(W(seed.find));
    }
    initialized_ = true;
    page_->SetSelection(replaceMode?1:0);
    if (parametersOnly_)
        SetTitle(W(dialogAttribute(languageSettings_,"Find",replaceMode ? "titleReplace" : "titleFind",U(GetTitle()))));
    wxCommandEvent event; OnSyntax(event);
    if(!parametersOnly_) { Show(); Raise(); }
    if (auto *control = dynamic_cast<wxWindow *>(find_)) control->SetFocus();
    find_->SelectAll();
}
void SearchFrame::OnSyntax(wxCommandEvent &event) {
    if (!syntax_) return;
    const auto mode=syntax_->GetSelection();dot_->Enable(mode==2);unicode_->Enable(mode==2);
    if (parametersOnly_) return;
    wholeWord_->Enable(mode != 2);
    if (mode == 2) wholeWord_->SetValue(false);
    const bool allowBackwards = mode != 2 || regexBackward_->GetValue();
    if (!allowBackwards) backwards_->SetValue(false);
    const auto page = page_->GetSelection();
    SetTitle(page_->GetPageText(page));
    if (auto *button = FindWindow(12))
        button->SetLabel(W(dialogItem(languageSettings_,"Find",page == 4 ? 1665 : 1660,"替换预览")));
    folderOptions_->Show(page >= 3); directoryRow_->Show(page == 3); projects_->Show(page == 4);
    projectPanelRow_->Show(page == 4 && bool(getPanelProjects_));
    selection_->Enable(page < 3 && request_.selectionAvailable && !selectionPending_);
    wrap_->Enable(page < 3); backwards_->Enable(page < 3 && allowBackwards);
    for (int id = 1; id <= 12; ++id) if (auto *button = FindWindow(id)) {
        const bool show = page == 0 ? id <= 5 : page == 1 ? (id <= 2 || (id >= 6 && id <= 8)) :
            page == 2 ? (id == 9 || id == 10) : id >= 11;
        const bool extra = id == 4 || id == 5 || id == 8;
        button->Show(show && (id != 2 || twoButtons_->GetValue()) && !(compact_ && extra));
        if (id == 2) button->Enable(allowBackwards);
    }
    UpdateLayout(page);
    if (event.GetEventType() == wxEVT_CHOICE) StoreOptions();
}
void SearchFrame::ConfigureFolders(const std::function<std::vector<WorkspaceProject>()> &projects,
                                  const std::function<void(const FolderRequest &)> &perform,
                                  const std::function<std::string()> &directory) {
    getProjects_ = projects; folderPerform_ = perform; getDirectory_ = directory;
}
void SearchFrame::ShowFolder(const FindRequest &seed,bool replaceMode,bool projectMode,size_t project,size_t panel,
    const std::string &directory) {
    if (projectMode && panel < 3) {
        for (size_t n = 0;n < 3;++n) projectPanels_[n]->SetValue(n == panel);
        StoreOptions();
    }
    ShowFor(seed,replaceMode,perform_);
    if (!directory.empty()) directory_->SetValue(W(directory));
    for (size_t i = 0; i < projectData_.size(); ++i) {
        projects_->Check(i,project == SIZE_MAX || i == project);
    }
    page_->SetSelection(projectMode ? 4 : 3);
    wxCommandEvent event; OnSyntax(event);
}
void SearchFrame::RefreshProjects() {
    std::vector<std::pair<size_t,std::string>> unchecked;
    for (size_t n = 0;n < projectData_.size();++n)
        if (n < projects_->GetCount() && !projects_->IsChecked(n)) unchecked.push_back({projectSources_[n],projectData_[n].name});
    projectData_.clear(); projectSources_.clear(); projects_->Clear();
    const auto append = [&](const std::vector<WorkspaceProject> &items,size_t panel) {
        for (const auto &item : items) {
            projectData_.push_back(item); projectSources_.push_back(panel);
            projects_->Append(panel < 3 ? wxString::Format("项目面板 %zu / ",panel+1)+W(item.name) : W(item.name));
            projects_->Check(projects_->GetCount()-1,
                std::find(unchecked.begin(),unchecked.end(),std::make_pair(panel,item.name)) == unchecked.end());
        }
    };
    if (getPanelProjects_) {
        for (size_t n = 0;n < 3;++n) if (projectPanels_[n]->GetValue()) append(getPanelProjects_(n),n);
    } else append(getProjects_ ? getProjects_() : std::vector<WorkspaceProject>{},SIZE_MAX);
}
void SearchFrame::OnAction(wxCommandEvent &event) {
    if(event.GetId()==wxID_CANCEL) { event.Skip(); return; }
    if(parametersOnly_ && event.GetId()!=wxID_OK) return;
    if(!parametersOnly_ && (event.GetId()<1||event.GetId()>12)) return;
    const int actionId = event.GetId();
    if (!parametersOnly_ && actionId == 2 && syntax_->GetSelection() == 2 && !regexBackward_->GetValue()) {
        SetFeedback("请先启用允许反向正则查找。"); return;
    }
    const bool scopedAction = actionId == 3 || actionId == 4 || actionId == 7 || actionId == 9 || actionId == 10;
    if (!parametersOnly_ && scopedAction && (selectionPending_ || scopeReviewRequired_)) {
        scopeReviewRequired_ = false;
        SetFeedback(selectionPending_ ? "正在核对当前选区，请等待后重新操作。" :
            W(nativeMessage(languageSettings_,"FindAutoChangeOfInSelectionWarning","查找警告",
                "选区范围已自动改变，请核对选区范围后重新操作。").body));
        return;
    }
    request_.find=U(find_->GetValue());request_.replace=U(replace_->GetValue());request_.matchCase=matchCase_->GetValue();
    request_.wholeWord=wholeWord_->GetValue();request_.wrapAround=wrap_->GetValue();request_.backwards=backwards_->GetValue();
    request_.inSelection=selection_->IsEnabled() && selection_->GetValue();
    request_.dotMatchesNewline=dot_->GetValue();request_.unicode=unicode_->GetValue();
    request_.regex=syntax_->GetSelection()==2;request_.extended=syntax_->GetSelection()==1;
    if (!parametersOnly_) {
        request_.markLine = markLine_->GetValue(); request_.purge = purge_->GetValue();
        if (twoButtons_->GetValue() && actionId <= 2) request_.backwards = false;
    }
    if(!parametersOnly_ && event.GetId() <= 10) {
        const FindAction actions[]={FindAction::Next,FindAction::Previous,FindAction::Count,FindAction::FindAllCurrent,
            FindAction::FindAllOpen,FindAction::ReplaceOne,FindAction::ReplaceAll,FindAction::ReplaceAllOpen,FindAction::MarkAll,FindAction::ClearMarks};
        request_.action=actions[event.GetId()-1];
        if (request_.action == FindAction::FindAllOpen || request_.action == FindAction::ReplaceAllOpen)
            request_.inSelection = false;
    }
    request_.cancelled=request_.find.empty() && (event.GetId() >= 11 || request_.action!=FindAction::ClearMarks);
    if(request_.cancelled) { SetFeedback("请输入查找内容。"); return; }
    if (!parametersOnly_) {
        rememberSearch(history_.find,request_.find,history_.maxFind);
        rememberSearch(history_.replace,request_.replace,history_.maxReplace,true);
        if (actionId >= 11) {
            rememberSearch(history_.paths,U(directory_->GetValue()),history_.maxPaths);
            rememberSearch(history_.filters,U(include_->GetValue()),history_.maxFilters,true);
        }
        StoreOptions();
        RefreshHistory();
    }
    if (!parametersOnly_ && event.GetId() >= 11) {
        if (!folderPerform_) { SetFeedback("文件搜索未连接。"); return; }
        FolderRequest folder = folderLimits_; folder.query = request_; folder.query.inSelection = false;
        folder.exclude = U(exclude_->GetValue());
        applyOriginalFolderFilters(U(include_->GetValue()),folder);
        folder.recursive = recursive_->GetValue(); folder.hidden = hidden_->GetValue(); folder.replacement = event.GetId() == 12;
        if (encoding_->GetSelection() > 0) folder.encoding = U(encoding_->GetStringSelection());
        if (page_->GetSelection() == 4) {
            folder.recursive = true; folder.hidden = true;
            folder.roots.clear();
            for (size_t i = 0; i < projectData_.size(); ++i) if (projects_->IsChecked(i)) {
                const auto current = getPanelProjects_ ? getPanelProjects_(projectSources_[i]) :
                    getProjects_ ? getProjects_() : projectData_;
                const auto found = std::find_if(current.begin(),current.end(),[&](const auto &p) { return p.name == projectData_[i].name; });
                if (found == current.end()) { SetFeedback("项目已更改，请重新打开项目搜索。"); return; }
                for (const auto &path : found->roots)
                    if (std::find(folder.roots.begin(),folder.roots.end(),path)==folder.roots.end()) folder.roots.push_back(path);
                for (const auto &node:found->nodes) if (!node.path.empty() &&
                    std::find(folder.roots.begin(),folder.roots.end(),node.path)==folder.roots.end()) folder.roots.push_back(node.path);
            }
            if (folder.roots.empty()) { SetFeedback("请选择至少一个包含文件或目录的项目。"); return; }
        } else {
            folder.root = U(directory_->GetValue());
            if (folder.root.empty()) { SetFeedback("请选择搜索目录。"); return; }
        }
        folder.cancelled = false; folderPerform_(folder); return;
    }
    if(perform_) perform_(request_);
}
void SearchFrame::ConfigureHistory(const std::string &directory,bool writable) {
    if (parametersOnly_ || directory.empty()) return;
    historyPath_ = (std::filesystem::u8path(directory)/"search.nsh").u8string(); writableHistory_ = writable;
    layoutPath_ = (std::filesystem::u8path(directory)/"search-layout.ini").u8string();
    std::string layout,error;
    if (readFileBounded(layoutPath_,128,layout,error)) {
        std::istringstream input(layout);
        std::string mode;
        if (input >> mode && (mode == "compact" || mode == "expanded")) {
            compact_ = mode == "compact";
            int left,top,right,bottom;
            if (input >> left >> top >> right >> bottom)
                savedRect_ = SearchWindowPosition::fromEdges(left,top,right,bottom);
        }
    }
    layoutPage_ = wxNOT_FOUND;
    std::error_code ec;
    corruptHistory_ = std::filesystem::exists(std::filesystem::u8path(historyPath_),ec) && !loadSearchHistory(historyPath_,history_);
    if (corruptHistory_)
        SetFeedback("搜索历史损坏，已保留原文件。");
    SetHistory(history_);
}
void SearchFrame::SetHistory(const SearchHistory &history) {
    if (parametersOnly_ || !validSearchHistory(history)) return;
    history_ = history; request_ = searchRequestFromHistory(history); initialized_ = true;
    find_->ChangeValue(W(request_.find)); replace_->ChangeValue(W(request_.replace));
    if (!history.paths.empty()) directory_->ChangeValue(W(history.paths.front()));
    if (!history.filters.empty()) include_->ChangeValue(W(history.filters.front()));
    matchCase_->SetValue(request_.matchCase); wholeWord_->SetValue(request_.wholeWord);
    wrap_->SetValue(request_.wrapAround); backwards_->SetValue(request_.backwards); dot_->SetValue(request_.dotMatchesNewline);
    recursive_->SetValue(history.recursive); hidden_->SetValue(history.hidden);
    filterFollow_->SetValue(history.filterFollowsDocument); twoButtons_->SetValue(history.twoButtons);
    regexBackward_->SetValue(history.regexBackward); markLine_->SetValue(history.markLine); purge_->SetValue(history.purge);
    for (size_t n = 0;n < 3;++n) projectPanels_[n]->SetValue((history.projectMask&(1u<<n)) != 0);
    RefreshProjects();
    syntax_->SetSelection(history.syntax);
    opacity_->SetValue(std::clamp(history.transparency,20,200));
    transparency_->SetValue(history.transparencyMode != 0); inactive_->SetValue(history.transparencyMode != 2);
    always_->SetValue(history.transparencyMode == 2);
    RefreshHistory(); wxCommandEvent event; OnSyntax(event); ApplyTransparency(IsActive());
}
void SearchFrame::ApplyTransparency(bool active) {
    if (parametersOnly_) return;
    const int value = history_.transparencyMode == 0 || (history_.transparencyMode == 1 && active) ?
        255 : history_.transparency;
    opacity_->Enable(history_.transparencyMode != 0); inactive_->Enable(history_.transparencyMode != 0);
    always_->Enable(history_.transparencyMode != 0);
    if (CanSetTransparent()) SetTransparent(static_cast<wxByte>(value));
    else if (value != 255) SetFeedback("当前窗口系统不支持透明度。");
}
void SearchFrame::StoreOptions() {
    if (parametersOnly_) return;
    history_.syntax = syntax_->GetSelection(); history_.matchWord = wholeWord_->GetValue();
    history_.matchCase = matchCase_->GetValue(); history_.wrap = wrap_->GetValue();
    history_.directionDown = !backwards_->GetValue(); history_.dotAll = dot_->GetValue();
    history_.recursive = recursive_->GetValue(); history_.hidden = hidden_->GetValue();
    history_.filterFollowsDocument = filterFollow_->GetValue(); history_.twoButtons = twoButtons_->GetValue();
    history_.regexBackward = regexBackward_->GetValue(); history_.markLine = markLine_->GetValue(); history_.purge = purge_->GetValue();
    history_.projectMask = 0;
    for (size_t n = 0;n < 3;++n) if (projectPanels_[n]->GetValue()) history_.projectMask |= 1u<<n;
    PersistHistory();
}
void SearchFrame::UpdateIncrementalOptions(bool matchCase,bool highlight,bool count) {
    history_.incrementalMatchCase = matchCase; history_.incrementalHighlight = highlight; history_.incrementalCount = count;
    PersistHistory();
}
void SearchFrame::RefreshHistory() {
    for (auto entry : {std::make_pair(find_,&history_.find),std::make_pair(replace_,&history_.replace),
                      std::make_pair(static_cast<wxTextEntry *>(directory_),&history_.paths),
                      std::make_pair(static_cast<wxTextEntry *>(include_),&history_.filters)}) {
        if (auto *combo = dynamic_cast<wxComboBox *>(entry.first)) {
            const auto value = combo->GetValue(); combo->Clear();
            for (const auto &text : *entry.second) if (!text.empty()) combo->Append(W(text));
            combo->ChangeValue(value);
        }
    }
}
void SearchFrame::PersistHistory() {
    if (historyChanged_) historyChanged_(history_);
    if (!writableHistory_ || corruptHistory_ || historyPath_.empty()) return;
    std::string error; if (!saveSearchHistory(historyPath_,history_,error)) SetFeedback(W(error));
}
FindRequest promptFindRequest(wxWindow *owner,const FindRequest &seed,bool replaceMode,const EditorSettings *settings) {
    SearchFrame dialog(owner,true);
    if (settings) dialog.ConfigureLanguage(*settings);
    FindRequest result=seed; result.cancelled=true;
    dialog.ShowFor(seed,replaceMode,[&](const FindRequest &request){result=request;dialog.EndModal(wxID_OK);});
    dialog.ShowModal();
    return result;
}
