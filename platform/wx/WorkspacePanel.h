#pragma once
#include "App.h"
#include "DialogTranslations.h"
#include "LanguageWindow.h"
#include "Navigator.h"
#include "BundledFunctions.h"
#include "FunctionRuleStore.h"
#include "Workspace.h"
#include "TabColours.h"
#include <wx/treectrl.h>
#include <wx/listctrl.h>
#include <wx/checkbox.h>
#include <wx/srchctrl.h>
#include <wx/sizer.h>
#include <wx/menu.h>
#include <wx/button.h>
#include <wx/filedlg.h>
#include <wx/stattext.h>
#include <filesystem>
#include <functional>
#include <set>

class WorkspacePanel final : public LanguagePanel {
public:
    WorkspacePanel(wxWindow *parent, std::function<void(const std::string &)> open,
                   std::function<void(int)> select, std::function<void(size_t)> jump,
                   std::function<void(const std::string &)> feedback,
                   std::function<void()> changed = {})
        : LanguagePanel(parent), open_(std::move(open)), select_(std::move(select)),
          jump_(std::move(jump)), feedback_(std::move(feedback)), changed_(std::move(changed)) {
        SetMinSize(wxSize(240, -1));
        tree_ = new wxTreeCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTR_HAS_BUTTONS | wxTR_LINES_AT_ROOT);
        documentPanel_ = new wxPanel(this);
        documentPanel_->SetName("document_list_panel");
        documents_ = new wxListCtrl(documentPanel_, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT);
        documents_->SetName("document_list");
        documents_->Bind(wxEVT_LIST_COL_END_DRAG,[this](wxListEvent &e) {
            e.Skip();
            if (!updating_) CallAfter([this] { if (preferencesChanged_) preferencesChanged_(); });
        });
        auto *documentSizer = new wxBoxSizer(wxVERTICAL);
        auto *documentButtons = new wxBoxSizer(wxHORIZONTAL);
        auto *save = new wxButton(documentPanel_,wxID_ANY,"保存所选");
        auto *close = new wxButton(documentPanel_,wxID_ANY,"关闭所选");
        save->SetName("save_selected_documents"); close->SetName("close_selected_documents");
        documentButtons->Add(save,1,wxALL,3); documentButtons->Add(close,1,wxALL,3);
        documentSizer->Add(documentButtons,0,wxEXPAND); documentSizer->Add(documents_,1,wxEXPAND);
        documentPanel_->SetSizer(documentSizer);
        functionPanel_ = new wxPanel(this);
        functionPanel_->SetName("function_list_panel");
        filter_ = new wxSearchCtrl(functionPanel_, wxID_ANY);
        filter_->SetDescriptiveText("筛选函数 / 标题");
        symbols_ = new wxTreeCtrl(functionPanel_, wxID_ANY,wxDefaultPosition,wxDefaultSize,
            wxTR_HAS_BUTTONS|wxTR_LINES_AT_ROOT|wxTR_HIDE_ROOT);
        symbols_->SetName("function_list_tree");
        auto *functionSizer = new wxBoxSizer(wxVERTICAL);
        functionSizer->Add(filter_, 0, wxEXPAND | wxALL, 4);
        sortFunctions_ = new wxCheckBox(functionPanel_,wxID_ANY,"按名称排序");
        sortFunctions_->SetName("sort_function_list");
        functionSizer->Add(sortFunctions_,0,wxALL,4);
        sortFunctions_->Bind(wxEVT_CHECKBOX,[this](wxCommandEvent &) {
            renderSymbols(); if (preferencesChanged_) preferencesChanged_();
        });
        auto *rules = new wxButton(functionPanel_,wxID_ANY,"解析规则…");
        rules->SetName("function_parser_rules");
        functionSizer->Add(rules,0,wxEXPAND|wxLEFT|wxRIGHT,4);
        symbolStatus_ = new wxStaticText(functionPanel_,wxID_ANY,"");
        functionSizer->Add(symbolStatus_,0,wxEXPAND|wxALL,4);
        functionSizer->Add(symbols_, 1, wxEXPAND);
        functionPanel_->SetSizer(functionSizer);
        documentPanel_->Hide(); functionPanel_->Hide();
        auto *sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(tree_, 1, wxEXPAND);
        SetSizer(sizer);
        tree_->Bind(wxEVT_TREE_ITEM_EXPANDING, [this](wxTreeEvent &e) { populate(e.GetItem()); e.Skip(); });
        tree_->Bind(wxEVT_TREE_ITEM_ACTIVATED, [this](wxTreeEvent &e) {
            auto *data = static_cast<Entry *>(tree_->GetItemData(e.GetItem()));
            if (data && data->kind == Kind::File) open_(data->path.u8string());
        });
        tree_->Bind(wxEVT_TREE_ITEM_RIGHT_CLICK, [this](wxTreeEvent &e) {
            tree_->SelectItem(e.GetItem());
            wxMenu menu;
            buildProjectMenu(menu);
            menu.Bind(wxEVT_MENU,[this](wxCommandEvent &event) { dispatchProjectCommand(event.GetId()); });
            PopupMenu(&menu);
        });
        documents_->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent &e) {
            if (!updating_ && !wxGetKeyState(WXK_CONTROL) && !wxGetKeyState(WXK_SHIFT) &&
                documents_->GetSelectedItemCount() == 1 && e.GetIndex() >= 0)
                select_(static_cast<int>(documents_->GetItemData(e.GetIndex())));
        });
        save->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { if (saveDocuments_) saveDocuments_(selectedDocuments()); });
        close->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { if (closeDocuments_) closeDocuments_(selectedDocuments()); });
        documents_->Bind(wxEVT_LIST_ITEM_RIGHT_CLICK,[this](wxListEvent &e) {
            if (e.GetIndex() < 0) return;
            const int clicked = static_cast<int>(documents_->GetItemData(e.GetIndex()));
            auto ids = selectedDocuments();
            if (std::find(ids.begin(),ids.end(),clicked) == ids.end()) ids = {clicked};
            wxMenu menu;
            const auto action = [&](const wxString &label,auto callback) {
                const int id = menu.Append(wxID_ANY,label)->GetId();
                menu.Bind(wxEVT_MENU,[callback](wxCommandEvent &) { callback(); },id);
            };
            action("保存所选",[&] { if (saveDocuments_) saveDocuments_(ids); });
            action("关闭所选",[&] { if (closeDocuments_) closeDocuments_(ids); });
            if (closeOthers_) action("关闭其他文件",[&] { closeOthers_(ids); });
            if (copyDocuments_) {
                menu.AppendSeparator();
                action("复制所选文件名",[&] { copyDocuments_(ids,false); });
                action("复制所选完整路径",[&] { copyDocuments_(ids,true); });
            }
            documents_->PopupMenu(&menu);
        });
        documents_->Bind(wxEVT_LIST_COL_CLICK,[this](wxListEvent &e) {
            documentAscending_ = documentSort_ == e.GetColumn() ? !documentAscending_ : true;
            documentSort_ = e.GetColumn(); renderDocuments();
        });
        filter_->Bind(wxEVT_TEXT, [this](wxCommandEvent &) { renderSymbols(); });
        rules->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) {
            auto menu = functionRulesMenu(); PopupMenu(menu.get());
        });
        symbols_->Bind(wxEVT_TREE_SEL_CHANGED, [this](wxTreeEvent &e) {
            auto *data = e.GetItem().IsOk() ? static_cast<SymbolEntry *>(symbols_->GetItemData(e.GetItem())) : nullptr;
            if (data && data->index < symbolData_.size()) jump_(symbolData_[data->index].position);
        });
        configureLists(EditorSettings{});
    }
    void setFolder(const std::string &path) {
        std::error_code ec;
        const auto folder = std::filesystem::u8path(path);
        if (!std::filesystem::is_directory(folder, ec)) { feedback_("无法打开工作区文件夹：" + path); return; }
        Workspace replacement; replacement.setResourceLimits(workspace_.resourceLimits()); std::string error;
        auto name = folder.filename().u8string(); if (name.empty()) name = path;
        if (!replacement.addProject(name,error) || !replacement.addRoot(0,path,error)) { feedback_(error); return; }
        workspace_ = std::move(replacement); renderProjects();
        wxTreeItemIdValue cookie;
        const auto project = tree_->GetFirstChild(tree_->GetRootItem(),cookie);
        const auto root = tree_->GetFirstChild(project,cookie);
        populate(root); tree_->Expand(root);
        if (changed_) changed_();
    }
    const Workspace &workspace() const { return workspace_; }
    void setResourceLimits(const ResourceLimits &limits) { workspace_.setResourceLimits(limits); }
    size_t selectedProject() const {
        const auto item = tree_->GetSelection();
        auto *data = item.IsOk() ? static_cast<Entry *>(tree_->GetItemData(item)) : nullptr;
        return data ? data->project : SIZE_MAX;
    }
    size_t selectedRoot() const {
        const auto item = tree_->GetSelection();
        auto *data = item.IsOk() ? static_cast<Entry *>(tree_->GetItemData(item)) : nullptr;
        return data ? data->root : SIZE_MAX;
    }
    void dispatchProjectCommand(int command) {
        wxCommandEvent event(wxEVT_MENU,command); event.SetEventObject(this);
        GetEventHandler()->ProcessEvent(event);
    }
    void buildProjectMenu(wxMenu &menu) const {
        const auto item = tree_->GetSelection();
        const auto *data = item.IsOk() ? static_cast<Entry *>(tree_->GetItemData(item)) : nullptr;
        const auto append = [&](int command,const char *path,int original,const char *fallback) {
            menu.Append(command,wxString::FromUTF8(dialogItem(paletteSettings_,path,original,fallback)));
        };
        append(CmdProjectNew,"Panels/ProjectManager/Menus/WorkspaceMenu",3121,"新建项目…");
        if (data && data->project < workspace_.projects().size()) {
            append(CmdProjectRename,"Panels/ProjectManager/Menus/ProjectMenu",3111,"重命名项目…");
            append(CmdProjectAddRoot,"Panels/FolderAsWorkspace/Menu",3513,"添加目录…");
            append(CmdFindInProject,"Panels/FolderAsWorkspace/Menu",3517,"在此目录查找…");
            if (data->root < workspace_.projects()[data->project].roots.size())
                append(CmdProjectRemoveRoot,"Panels/FolderAsWorkspace/Menu",3511,"移除这个目录");
            append(CmdProjectRemove,"Panels/ProjectManager/Menus/ProjectMenu",3114,"移除项目");
        }
        menu.AppendSeparator();
        append(CmdWorkspaceSave,"Panels/ProjectManager/Menus/WorkspaceMenu",3125,"保存工作区…");
        append(CmdWorkspaceImport,"Panels/ProjectManager/Menus/WorkspaceMenu",3123,"导入工作区…");
    }
    std::string selectedDirectory() const {
        const auto item = tree_->GetSelection();
        const auto *data = item.IsOk() ? static_cast<Entry *>(tree_->GetItemData(item)) : nullptr;
        if (!data) return {};
        if (data->kind == Kind::File) return data->path.parent_path().u8string();
        if (data->kind == Kind::Directory) return data->path.u8string();
        return data->project < workspace_.projects().size() && !workspace_.projects()[data->project].roots.empty() ?
            workspace_.projects()[data->project].roots.front() : std::string{};
    }
    bool addProject(const std::string &name) { std::string error; return update(workspace_.addProject(name,error),error); }
    bool renameProject(size_t index,const std::string &name) { std::string error; return update(workspace_.renameProject(index,name,error),error); }
    bool removeProject(size_t index) { return update(workspace_.removeProject(index),"请选择项目。"); }
    bool addRoot(size_t index,const std::string &path) { std::string error; return update(workspace_.addRoot(index,path,error),error); }
    bool removeRoot(size_t index,size_t root) { return update(workspace_.removeRoot(index,root),"请选择项目目录。"); }
    bool loadWorkspace(const std::string &path,bool notify = true) {
        std::string error;
        if (!workspace_.load(path,error)) { feedback_(error); return false; }
        renderProjects(); if (notify && changed_) changed_(); return true;
    }
    const std::string &folder() const { return folder_; }
    wxTreeCtrl *tree() const { return tree_; }
    wxPanel *documentPanel() const { return documentPanel_; }
    wxPanel *functionPanel() const { return functionPanel_; }
    wxListCtrl *documentList() const { return documents_; }
    wxTreeCtrl *symbolList() const { return symbols_; }
    const std::vector<wxTreeItemId> &symbolItems() const { return displayed_; }
    wxSearchCtrl *symbolFilter() const { return filter_; }
    void refreshFolder() { renderProjects(); }
    void configureSelectionActions(std::function<void(const std::vector<int> &)> others,
        std::function<void(const std::vector<int> &,bool)> copy) {
        closeOthers_ = std::move(others); copyDocuments_ = std::move(copy);
    }
    void configureDocumentActions(std::function<void(const std::vector<int> &)> save,
        std::function<void(const std::vector<int> &)> close,std::function<void()> preferences = {}) {
        saveDocuments_ = std::move(save); closeDocuments_ = std::move(close); preferencesChanged_ = std::move(preferences);
    }
    bool functionsSorted() const { return sortFunctions_->GetValue(); }
    void readListPreferences(EditorSettings &settings) const {
        settings.functionSort = functionsSorted();
        if (showExt_) settings.documentExtWidth = ToDIP(documents_->GetColumnWidth(1));
        if (showPath_) settings.documentPathWidth = ToDIP(documents_->GetColumnWidth(showExt_ ? 2 : 1));
    }
    void configureLists(const EditorSettings &settings) {
        paletteSettings_ = settings;
        if (tree_->GetRootItem().IsOk()) tree_->SetItemText(tree_->GetRootItem(),wxString::FromUTF8(
            dialogAttribute(settings,"Panels/ProjectManager/WorkspaceRootName","name","工作区")));
        SetLayoutDirection(nativeInterfaceRightToLeft(settings) ? wxLayout_RightToLeft : wxLayout_LeftToRight);
        const bool changed = showExt_ != settings.documentExtColumn || showPath_ != settings.documentPathColumn ||
            extWidth_ != settings.documentExtWidth || pathWidth_ != settings.documentPathWidth ||
            documents_->GetColumnCount() == 0;
        showExt_ = settings.documentExtColumn; showPath_ = settings.documentPathColumn;
        extWidth_ = settings.documentExtWidth; pathWidth_ = settings.documentPathWidth;
        if (changed) {
            const auto selected = selectedDocuments();
            updating_ = true; documents_->ClearAll();
            documents_->InsertColumn(0,"名称",wxLIST_FORMAT_LEFT,FromDIP(160));
            if (showExt_) documents_->InsertColumn(documents_->GetColumnCount(),"扩展名",wxLIST_FORMAT_LEFT,FromDIP(extWidth_));
            if (showPath_) documents_->InsertColumn(documents_->GetColumnCount(),"路径",wxLIST_FORMAT_LEFT,FromDIP(pathWidth_));
            documentSort_ = -1; updating_ = false; renderDocuments(&selected);
        }
        const auto column = [&](int index,const char *key,const char *fallback) {
            wxListItem item; item.SetMask(wxLIST_MASK_TEXT);
            item.SetText(wxString::FromUTF8(dialogAttribute(settings,std::string("Panels/DocList/")+key,"name",fallback)));
            documents_->SetColumn(index,item);
        };
        column(0,"ColumnName","名称");
        if (showExt_) column(1,"ColumnExt","扩展名");
        if (showPath_) column(showExt_ ? 2 : 1,"ColumnPath","路径");
        sortFunctions_->SetLabel(wxString::FromUTF8(dialogAttribute(settings,
            "Panels/FunctionList/PreferencesInitialSort","name","按名称排序")));
        if (functionsSorted() != settings.functionSort) { sortFunctions_->SetValue(settings.functionSort); renderSymbols(); }
        if (!changed) renderDocuments();
    }
    std::vector<int> selectedDocuments() const {
        std::vector<int> ids;
        for (long i = documents_->GetNextItem(-1,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED); i != -1;
            i = documents_->GetNextItem(i,wxLIST_NEXT_ALL,wxLIST_STATE_SELECTED))
            ids.push_back(static_cast<int>(documents_->GetItemData(i)));
        return ids;
    }
    void updateDocuments(const std::vector<DocumentInfo> &docs, int active) {
        bool changed = documentData_.size() != docs.size();
        for (size_t i = 0; !changed && i < docs.size(); ++i)
            changed = documentData_[i].id != docs[i].id || documentData_[i].name != docs[i].name ||
                documentData_[i].path != docs[i].path || documentData_[i].modified != docs[i].modified ||
                documentData_[i].tabColor != docs[i].tabColor || documentData_[i].pinned != docs[i].pinned;
        if (changed) { documentData_ = docs; renderDocuments(); }
        if (active != lastActive_ || selectedDocuments().empty()) {
            updating_ = true;
            for (long i = 0;i < documents_->GetItemCount();++i)
                documents_->SetItemState(i,documents_->GetItemData(i) == static_cast<unsigned long>(active) ?
                    wxLIST_STATE_SELECTED|wxLIST_STATE_FOCUSED : 0,wxLIST_STATE_SELECTED|wxLIST_STATE_FOCUSED);
            updating_ = false;
        }
        lastActive_ = active;
    }
    void updateSymbols(const std::string &text, const std::string &language) {
        invalidateSymbols(); lastLanguage_ = language;
        publishSymbols(parseDocumentSymbols(text,language));
    }
    void configureNavigation(const std::string &stateDirectory,bool writable,std::function<void()> changed) {
        ruleDirectory_ = (std::filesystem::u8path(stateDirectory)/"functionList").u8string();
        writableRules_ = writable; rulesChanged_ = std::move(changed);
    }
    std::unique_ptr<wxMenu> functionRulesMenu() {
        auto menu = std::make_unique<wxMenu>();
        const int import = wxWindow::NewControlId(),original = wxWindow::NewControlId(),reset = wxWindow::NewControlId();
        const bool writable = !lastLanguage_.empty() && !ruleDirectory_.empty() && writableRules_;
        menu->Append(import,"导入此语言的 Notepad++ 函数列表 XML…");
        menu->Append(original,"使用此语言的原版随包规则");
        menu->Append(reset,"此语言恢复默认解析");
        menu->Enable(import,writable); menu->Enable(reset,writable);
        menu->Enable(original,writable && !bundledFunctionRule(lastLanguage_).empty());
        menu->Bind(wxEVT_MENU,[this](wxCommandEvent &) {
            wxFileDialog dialog(this,"导入函数列表规则",{},{},"函数列表 XML (*.xml)|*.xml",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
            if (dialog.ShowModal() != wxID_OK) return;
            const auto path = dialog.GetPath().utf8_string(); std::string xml,error;
            const auto limits = workspace_.resourceLimits();
            if (!readFileBounded(path,ResourceLimits::mib(limits.navigationXmlMiB),xml,error) ||
                !installFunctionRule(xml,error)) feedback_(error);
        },import);
        menu->Bind(wxEVT_MENU,[this](wxCommandEvent &) {
            std::string error;
            if (!installFunctionRule(bundledFunctionRule(lastLanguage_),error)) feedback_(error);
        },original);
        menu->Bind(wxEVT_MENU,[this](wxCommandEvent &) {
            if (!writableRules_ || ruleDirectory_.empty() || lastLanguage_.empty()) return;
            std::string error;
            if (!setConfiguredFunctionRule(ruleDirectory_,lastLanguage_,nullptr,writableRules_,error,workspace_.resourceLimits())) {
                feedback_(error); return;
            }
            invalidateSymbols(); if (rulesChanged_) rulesChanged_();
        },reset);
        menu->AppendSeparator();
        const int importMap = wxWindow::NewControlId();
        menu->Append(importMap,"导入原版 overrideMap.xml 及关联规则…");
        menu->Enable(importMap,!ruleDirectory_.empty() && writableRules_);
        menu->Bind(wxEVT_MENU,[this](wxCommandEvent &) {
            wxFileDialog dialog(this,"导入函数列表语言映射",{},"overrideMap.xml",
                "函数列表映射 XML (*.xml)|*.xml",wxFD_OPEN|wxFD_FILE_MUST_EXIST);
            if (dialog.ShowModal() == wxID_OK) {
                const auto path = dialog.GetPath().utf8_string(); std::string error;
                if (!importFunctionMap(path,error)) feedback_(error);
            }
        },importMap);
        return menu;
    }
    bool importFunctionMap(const std::string &path,std::string &error) {
        if (!importFunctionAssociations(path,ruleDirectory_,writableRules_,error,workspace_.resourceLimits())) return false;
        invalidateSymbols(); if (rulesChanged_) rulesChanged_();
        return true;
    }
    void invalidateSymbols() {
        ++symbolRevision_;
        if (symbolJob_) symbolJob_->cancel();
        pendingSymbols_.reset(); symbolData_.clear(); renderSymbols();
        symbolStatus_->SetLabel("等待更新");
    }
    void requestSymbols(std::string text,const std::string &language,const ResourceLimits &limits) {
        invalidateSymbols(); lastLanguage_ = language;
        pendingSymbols_ = std::make_unique<SymbolRequest>();
        pendingSymbols_->text = std::move(text); pendingSymbols_->limits = limits;
        pollSymbols();
    }
    void requestSymbols(std::unique_ptr<DiskDocument> document,const std::string &language,const ResourceLimits &limits) {
        invalidateSymbols(); lastLanguage_ = language;
        pendingSymbols_ = std::make_unique<SymbolRequest>();
        pendingSymbols_->disk = std::move(document); pendingSymbols_->limits = limits;
        pollSymbols();
    }
    void pollSymbols() {
        if (symbolJob_) {
            if (!symbolJob_->done()) return;
            if (jobRevision_ == symbolRevision_) publishSymbols(symbolJob_->result());
            symbolJob_.reset();
        }
        if (!pendingSymbols_) return;
        auto request = std::move(pendingSymbols_);
        std::shared_ptr<FunctionParser> parser;
        std::string error;
        if (!loadConfiguredFunctionParser(ruleDirectory_,lastLanguage_,parser,error,request->limits)) {
            publishSymbols({{},error,false}); return;
        }
        jobRevision_ = symbolRevision_;
        if (request->disk) symbolJob_ = std::make_unique<NavigationJob>(std::move(request->disk),lastLanguage_,parser,request->limits);
        else symbolJob_ = std::make_unique<NavigationJob>(std::move(request->text),lastLanguage_,parser,request->limits);
        symbolStatus_->SetLabel("正在解析完整文档…");
    }
    bool symbolsBusy() const { return symbolJob_ || pendingSymbols_; }
private:
    bool installFunctionRule(const std::string &xml,std::string &error) {
        if (!writableRules_ || ruleDirectory_.empty() || lastLanguage_.empty()) {
            error = "当前配置只读或没有活动语言。"; return false;
        }
        if (!setConfiguredFunctionRule(ruleDirectory_,lastLanguage_,&xml,writableRules_,error,workspace_.resourceLimits())) return false;
        invalidateSymbols(); if (rulesChanged_) rulesChanged_();
        return true;
    }
    struct SymbolRequest { std::string text; std::unique_ptr<DiskDocument> disk; ResourceLimits limits; };
    std::unique_ptr<SymbolRequest> pendingSymbols_;
    std::unique_ptr<NavigationJob> symbolJob_;
    uint64_t symbolRevision_ = 0,jobRevision_ = 0;
    std::string ruleDirectory_;
    bool writableRules_ = false;
    std::function<void()> rulesChanged_;
    void publishSymbols(const NavigationResult &result) {
        symbolData_ = result.symbols;
        if (!result.error.empty()) {
            symbolStatus_->SetLabel(result.cancelled ? "已取消" : "解析未完成（悬停查看原因）");
            symbolStatus_->SetToolTip(wxString::FromUTF8(result.error));
            feedback_(result.error);
        } else {
            symbolStatus_->SetLabel(wxString::FromUTF8(std::to_string(symbolData_.size())+" 项"));
            symbolStatus_->UnsetToolTip();
        }
        renderSymbols();
    }
    enum class Kind { Workspace, Project, Directory, File };
    struct Entry final : wxTreeItemData {
        Entry(std::filesystem::path p, Kind k, size_t projectIndex = SIZE_MAX, size_t rootIndex = SIZE_MAX)
            : path(std::move(p)), kind(k), project(projectIndex), root(rootIndex) {}
        std::filesystem::path path;
        Kind kind;
        size_t project, root;
        bool loaded = false;
    };
    Workspace workspace_;
    wxTreeCtrl *tree_;
    wxPanel *documentPanel_, *functionPanel_;
    wxListCtrl *documents_;
    wxTreeCtrl *symbols_;
    wxCheckBox *sortFunctions_;
    wxSearchCtrl *filter_;
    wxStaticText *symbolStatus_;
    std::vector<DocumentInfo> documentData_;
    EditorSettings paletteSettings_;
    int lastActive_ = 0, documentSort_ = -1;
    int extWidth_ = 50,pathWidth_ = 50;
    bool documentAscending_ = true,showExt_ = true,showPath_ = true;
    std::function<void(const std::vector<int> &)> saveDocuments_,closeDocuments_,closeOthers_;
    std::function<void(const std::vector<int> &,bool)> copyDocuments_;
    std::function<void()> preferencesChanged_;
    std::vector<DocumentSymbol> symbolData_;
    std::vector<wxTreeItemId> displayed_;
    struct SymbolEntry final : wxTreeItemData {
        explicit SymbolEntry(size_t i) : index(i) {} size_t index;
    };
    std::string folder_, lastLanguage_;
    bool updating_ = false;
    std::function<void(const std::string &)> open_;
    std::function<void(int)> select_;
    std::function<void(size_t)> jump_;
    std::function<void(const std::string &)> feedback_;
    std::function<void()> changed_;
    bool update(bool success,const std::string &error) {
        if (!success) { feedback_(error); return false; }
        renderProjects(); if (changed_) changed_(); return true;
    }
    void renderProjects() {
        tree_->DeleteAllItems(); folder_.clear();
        const auto top = tree_->AddRoot(wxString::FromUTF8(
            dialogAttribute(paletteSettings_,"Panels/ProjectManager/WorkspaceRootName","name","工作区")),
            -1,-1,new Entry({},Kind::Workspace));
        for (size_t i = 0; i < workspace_.projects().size(); ++i) {
            const auto &p = workspace_.projects()[i];
            const auto item = tree_->AppendItem(top,wxString::FromUTF8(p.name),-1,-1,new Entry({},Kind::Project,i));
            for (size_t j = 0; j < p.roots.size(); ++j) {
                if (folder_.empty()) folder_ = p.roots[j];
                std::error_code ec;
                const auto path = std::filesystem::u8path(p.roots[j]);
                auto label = wxString::FromUTF8(p.roots[j]);
                if (!std::filesystem::is_directory(path,ec)) label += "（不可用）";
                const auto root = tree_->AppendItem(item,label,-1,-1,new Entry(path,Kind::Directory,i,j));
                tree_->SetItemHasChildren(root);
            }
            tree_->Expand(item);
        }
        tree_->Expand(top);
    }
    void populate(wxTreeItemId item) {
        auto *data = static_cast<Entry *>(tree_->GetItemData(item));
        if (!data || data->kind != Kind::Directory || data->loaded) return;
        std::error_code ec;
        std::vector<std::pair<std::filesystem::path, bool>> children;
        for (std::filesystem::directory_iterator it(data->path, ec), end; !ec && it != end; it.increment(ec)) {
            const auto status = it->symlink_status(ec);
            if (ec) break;
            if (std::filesystem::is_directory(status) || std::filesystem::is_regular_file(status))
                children.emplace_back(it->path(), std::filesystem::is_directory(status));
        }
        if (ec) { feedback_("读取文件夹失败：" + data->path.u8string() + "：" + ec.message()); return; }
        std::sort(children.begin(), children.end(), [](const auto &a, const auto &b) {
            return a.second != b.second ? a.second > b.second : a.first.filename() < b.first.filename();
        });
        tree_->DeleteChildren(item); data->loaded = true;
        for (const auto &[path, directory] : children) {
            const auto child = tree_->AppendItem(item, wxString::FromUTF8(path.filename().u8string()), -1, -1,
                new Entry(path,directory ? Kind::Directory : Kind::File,data->project,data->root));
            if (directory) tree_->SetItemHasChildren(child);
        }
    }
    void renderSymbols() {
        const auto filter = filter_->GetValue().Lower();
        symbols_->Freeze(); symbols_->DeleteAllItems(); displayed_.clear();
        const auto root = symbols_->AddRoot("函数");
        std::vector<size_t> indices;
        for (size_t i = 0;i < symbolData_.size();++i) indices.push_back(i);
        if (functionsSorted()) std::stable_sort(indices.begin(),indices.end(),[this](size_t a,size_t b) {
            return wxString::FromUTF8(symbolData_[a].name).CmpNoCase(wxString::FromUTF8(symbolData_[b].name)) < 0;
        });
        std::map<std::string,wxTreeItemId> containers;
        for (const size_t i : indices) {
            const auto &symbol = symbolData_[i];
            const auto name = wxString::FromUTF8(symbol.container.empty() ? symbol.name : symbol.container+"::"+symbol.name);
            if (!filter.empty() && !name.Lower().Contains(filter)) continue;
            if (symbol.isContainer) {
                auto found = containers.find(symbol.name);
                if (found == containers.end()) found = containers.emplace(symbol.name,
                    symbols_->AppendItem(root,wxString::FromUTF8(symbol.name))).first;
                symbols_->SetItemData(found->second,new SymbolEntry(i)); displayed_.push_back(found->second); continue;
            }
            auto parent = root;
            if (!symbol.container.empty()) {
                auto found = containers.find(symbol.container);
                if (found == containers.end()) found = containers.emplace(symbol.container,
                    symbols_->AppendItem(root,wxString::FromUTF8(symbol.container))).first;
                parent = found->second;
            }
            displayed_.push_back(symbols_->AppendItem(parent,wxString::FromUTF8(symbol.name+"  :"+
                std::to_string(symbol.line+1)),-1,-1,new SymbolEntry(i)));
        }
        if (functionsSorted()) symbols_->SortChildren(root);
        for (const auto &entry : containers) symbols_->Expand(entry.second);
        // The hidden root is always expanded and cannot be expanded on wxMSW.
        symbols_->Thaw();
    }
    void renderDocuments(const std::vector<int> *preserved = nullptr) {
        const auto selected = preserved ? *preserved : selectedDocuments();
        auto rows = documentData_;
        const auto columnText = [this](const DocumentInfo &doc,int col) {
            const auto path = std::filesystem::u8path(doc.path);
            if (!col) return doc.path.empty() ? doc.name : showExt_ ? path.stem().u8string() : path.filename().u8string();
            if (showExt_ && col == 1) return path.extension().u8string();
            return path.parent_path().u8string();
        };
        if (documentSort_ >= 0) std::stable_sort(rows.begin(),rows.end(),[&](const auto &a,const auto &b) {
            const int compare = wxString::FromUTF8(columnText(a,documentSort_)).CmpNoCase(wxString::FromUTF8(columnText(b,documentSort_)));
            return documentAscending_ ? compare < 0 : compare > 0;
        });
        updating_ = true; documents_->Freeze(); documents_->DeleteAllItems();
        for (const auto &doc : rows) {
            const long row = documents_->InsertItem(documents_->GetItemCount(),wxString::FromUTF8(columnText(doc,0))+
                (doc.modified ? " *" : ""));
            documents_->SetItemData(row,doc.id);
            const int colour = TabColours::resolve(doc.tabColor,paletteSettings_);
            if (colour >= 0) {
                documents_->SetItemBackgroundColour(row,wxColour((colour>>16)&255,(colour>>8)&255,colour&255));
                documents_->SetItemTextColour(row,*wxBLACK);
            }
            for (int c = 1;c < documents_->GetColumnCount();++c) documents_->SetItem(row,c,wxString::FromUTF8(columnText(doc,c)));
            if (std::find(selected.begin(),selected.end(),doc.id) != selected.end())
                documents_->SetItemState(row,wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);
        }
        documents_->Thaw(); updating_ = false;
    }
};
