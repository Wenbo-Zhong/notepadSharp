#pragma once
#include "Workspace.h"
#include "App.h"
#include "DialogTranslations.h"
#include "NativeLanguage.h"
#include "LanguageWindow.h"
#include <wx/treectrl.h>
#include <wx/button.h>
#include <wx/sizer.h>
#include <wx/menu.h>
#include <wx/artprov.h>
#include <wx/imaglist.h>
#include <wx/filename.h>
#include <functional>
#include <optional>
#include <unordered_set>

class ProjectTreePanel final : public LanguagePanel {
public:
    ProjectTreePanel(wxWindow *parent,std::function<void(const std::string &)> open,
                     std::function<void()> activated,std::function<void()> changed,
                     std::function<void(const std::string &)> feedback)
        : LanguagePanel(parent),open_(std::move(open)),feedback_(std::move(feedback)),
          activated_(std::move(activated)),changed_(std::move(changed)) {
        tree_=new wxTreeCtrl(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxTR_HAS_BUTTONS|wxTR_LINES_AT_ROOT);
        const auto size=FromDIP(wxSize(16,16));
        auto *images=new wxImageList(size.x,size.y,true);
        for (const auto &art : {wxART_HARDDISK,wxART_FILE_SAVE,wxART_FOLDER,wxART_NORMAL_FILE})
            images->Add(wxArtProvider::GetBitmap(art,wxART_OTHER,size));
        tree_->AssignImageList(images);
        manage_=new wxButton(this,wxID_ANY,"工作区 / 项目…");
        manage_->SetName("project_manage");
        auto *sizer=new wxBoxSizer(wxVERTICAL);
        sizer->Add(manage_,0,wxEXPAND|wxALL,4); sizer->Add(tree_,1,wxEXPAND); SetSizer(sizer);
        manage_->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { if (activated_) activated_(); showMenu(); });
        tree_->Bind(wxEVT_TREE_SEL_CHANGED,[this](wxTreeEvent &e) { if (!rendering_ && activated_) activated_(); e.Skip(); });
        tree_->Bind(wxEVT_TREE_ITEM_RIGHT_CLICK,[this](wxTreeEvent &e) { tree_->SelectItem(e.GetItem()); showMenu(); });
        tree_->Bind(wxEVT_TREE_ITEM_ACTIVATED,[this](wxTreeEvent &e) {
            if (!openItem(e.GetItem())) e.Skip();
        });
        tree_->Bind(wxEVT_TREE_BEGIN_DRAG,[this](wxTreeEvent &event) {
            dragged_.reset(); draggedIdentities_.clear();
            const auto *entry=itemEntry(event.GetItem());
            if (!entry || entry->project>=workspace_.projects().size() ||
                entry->node>=workspace_.projects()[entry->project].nodes.size()) { event.Veto(); return; }
            dragged_=std::make_pair(entry->project,entry->node); event.Allow();
            draggedIdentities_=treeIdentities(event.GetItem());
            if (activated_) activated_();
        });
        tree_->Bind(wxEVT_TREE_END_DRAG,[this](wxTreeEvent &event) {
            const auto dragged=dragged_; dragged_.reset();
            const auto recreated=std::move(draggedIdentities_); draggedIdentities_.clear();
            if (!dragged) return;
            if (event.GetItem().IsOk()) tree_->SelectItem(event.GetItem());
            else tree_->Unselect();
            const auto *entry=itemEntry(event.GetItem());
            if (!entry) return;
            const auto project=entry->project;
            auto parent=entry->node;
            std::string error;
            const auto success=workspace_.moveNodeTo(dragged->first,dragged->second,project,parent,error);
            updated(success,error,project,parent,recreated);
        });
#if wxCHECK_VERSION(3,3,4)
        tree_->Bind(wxEVT_ACCELERATOR_KEY,[](wxAcceleratorKeyEvent &event) {
            if (!ownsKey(event)) event.Skip();
        });
#endif
        tree_->Bind(wxEVT_TREE_KEY_DOWN,[this](wxTreeEvent &event) {
            const auto &key=event.GetKeyEvent();
            const auto project=selectedProject(),node=selectedNode();
            int command=0;
            if (key.GetKeyCode()==WXK_RETURN || key.GetKeyCode()==WXK_NUMPAD_ENTER) {
                const auto item=tree_->GetSelection();
                if (item.IsOk() && !openItem(item)) tree_->Toggle(item);
                return;
            }
            if (project < workspace_.projects().size()) {
                if (key.GetKeyCode()==WXK_DELETE) command=node==SIZE_MAX ? CmdProjectRemove : CmdProjectRemoveNode;
                else if (key.GetKeyCode()==WXK_F2) command=node==SIZE_MAX ? CmdProjectRename : CmdProjectRenameNode;
                else if (key.ControlDown() && key.GetKeyCode()==WXK_UP) command=CmdProjectMoveUp;
                else if (key.ControlDown() && key.GetKeyCode()==WXK_DOWN) command=CmdProjectMoveDown;
            }
            if (!command) { if (!ownsKey(key)) event.Skip(); return; }
            if (activated_) activated_();
            wxCommandEvent action(wxEVT_MENU,command); action.SetEventObject(this);
            GetEventHandler()->ProcessEvent(action);
        });
        render();
    }
    const Workspace &workspace() const { return workspace_; }
    Workspace &model() { return workspace_; }
    wxTreeCtrl *tree() const { return tree_; }
    void ConfigureLanguage(const EditorSettings &settings) {
        language_.dialogTranslations.clear();
        for (const auto &[key,value] : settings.dialogTranslations)
            if (key.compare(0,21,"Panels/ProjectManager") == 0 || key == "@NativeLanguage")
                language_.dialogTranslations.emplace(key,value);
        refreshRoot();
        manage_->SetLabel(wxString::FromUTF8(dialogItem(settings,"Panels/ProjectManager/Menus/Entries",0,"工作区")+
            " / "+dialogItem(settings,"Panels/ProjectManager/Menus/Entries",1,"项目")+"…"));
        SetLayoutDirection(nativeInterfaceRightToLeft(settings) ? wxLayout_RightToLeft : wxLayout_LeftToRight);
        Layout();
    }
    std::string commandLabel(int command,const std::string &fallback) const {
        const auto project = selectedProject(),node = selectedNode();
        std::string scope = "ProjectMenu";
        if (project < workspace_.projects().size() && node < workspace_.projects()[project].nodes.size())
            scope = workspace_.projects()[project].nodes[node].path.empty() ? "FolderMenu" : "FileMenu";
        int original = 0;
        switch (command) {
        case CmdProjectNew: scope = "WorkspaceMenu"; original = 3121; break;
        case CmdWorkspaceImport: scope = "WorkspaceMenu"; original = 3123; break;
        case CmdWorkspaceSave: scope = "WorkspaceMenu"; original = 3125; break;
        case CmdWorkspaceNew: scope = "WorkspaceMenu"; original = 3122; break;
        case CmdWorkspaceReload: scope = "WorkspaceMenu"; original = 3124; break;
        case CmdWorkspaceSaveAs: scope = "WorkspaceMenu"; original = 3126; break;
        case CmdWorkspaceSaveCopy: scope = "WorkspaceMenu"; original = 3127; break;
        case CmdFindInProject: scope = "WorkspaceMenu"; original = 3128; break;
        case CmdProjectRename: case CmdProjectRenameNode: original = 3111; break;
        case CmdProjectAddFolder: original = 3112; break;
        case CmdProjectAddFile: original = 3113; break;
        case CmdProjectAddDirectory: original = 3117; break;
        case CmdProjectModifyFilePath: original = 3116; break;
        case CmdProjectRemove: original = 3114; break;
        case CmdProjectRemoveNode: original = scope == "FileMenu" ? 3115 : 3114; break;
        case CmdProjectMoveUp: original = 3118; break;
        case CmdProjectMoveDown: original = 3119; break;
        default: return fallback;
        }
        return dialogItem(language_,"Panels/ProjectManager/Menus/"+scope,original,fallback);
    }
    void setResourceLimits(const ResourceLimits &limits) { workspace_.setResourceLimits(limits); }
    size_t selectedProject() const { const auto *e=selected(); return e ? e->project : SIZE_MAX; }
    size_t selectedNode() const { const auto *e=selected(); return e ? e->node : SIZE_MAX; }
    size_t selectedFolder() const {
        const auto p=selectedProject(),n=selectedNode();
        if (p>=workspace_.projects().size() || n==SIZE_MAX) return SIZE_MAX;
        const auto &node=workspace_.projects()[p].nodes[n];
        return node.path.empty() ? n : node.parent;
    }
    bool loadWorkspace(const std::string &path) {
        return restoreWorkspace(path,path,false);
    }
    bool restoreWorkspace(const std::string &path,const std::string &source,std::optional<bool> dirty) {
        std::string error;
        if (!workspace_.load(path,error)) { feedback_(error); return false; }
        source_=source;
        if (dirty) dirty_=*dirty;
        else if (source.empty()) dirty_=!workspace_.projects().empty();
        else {
            Workspace saved; saved.setResourceLimits(workspace_.resourceLimits());
            dirty_=!saved.load(source,error) || !workspace_.sameContent(saved);
        }
        corrupt_=false; render(); return true;
    }
    bool saveWorkspace(const std::string &path,bool copy = false) {
        std::string error;
        if (!workspace_.save(path,error)) { feedback_(error); return false; }
        if (!copy) { source_=path; dirty_=false; corrupt_=false; refreshRoot(); }
        return true;
    }
    void newWorkspace() {
        Workspace empty; empty.setResourceLimits(workspace_.resourceLimits());
        workspace_=std::move(empty); source_.clear(); dirty_=false; corrupt_=false;
        render(); if (changed_) changed_();
    }
    const std::string &source() const { return source_; }
    bool dirty() const { return dirty_; }
    bool corrupt() const { return corrupt_; }
    void setCorrupt(bool value) { corrupt_=value; }
    std::vector<uint64_t> recreatedByMove(size_t project,size_t node,int direction) const {
        if (project>=workspace_.projects().size()) return {};
        const auto sibling=node==SIZE_MAX ?
            (direction<0 ? (project ? project-1 : SIZE_MAX) :
                (project+1<workspace_.projects().size() ? project+1 : SIZE_MAX)) :
            workspace_.siblingNode(project,node,direction);
        if (!direction || sibling==SIZE_MAX) return {};
        std::vector<uint64_t> identities;
        std::vector<wxTreeItemId> pending{tree_->GetRootItem()};
        while (!pending.empty()) {
            const auto item=pending.back(); pending.pop_back();
            const auto *entry=itemEntry(item);
            const bool moved=entry && (node==SIZE_MAX ? entry->node==SIZE_MAX &&
                (entry->project==project || entry->project==sibling) :
                entry->project==project && (entry->node==node || entry->node==sibling));
            if (moved) {
                const auto subtree=treeIdentities(item); identities.insert(identities.end(),subtree.begin(),subtree.end());
            } else appendChildren(item,pending);
        }
        return identities;
    }
    void updated(bool success,const std::string &error={},size_t project=SIZE_MAX,size_t node=SIZE_MAX,
            const std::vector<uint64_t> &recreated={}) {
        if (!success) { if (!error.empty()) feedback_(error); return; }
        dirty_=true; render(project,node,recreated); if (changed_) changed_();
    }
    void render(size_t project=SIZE_MAX,size_t node=SIZE_MAX,const std::vector<uint64_t> &recreated={}) {
        dragged_.reset(); draggedIdentities_.clear();
        const auto *previous=selected();
        const auto selectedIdentity=project==SIZE_MAX && previous ? previous->identity : 0;
        std::unordered_set<uint64_t> known,expanded,reset(recreated.begin(),recreated.end());
        const auto oldRoot=tree_->GetRootItem();
        const bool expandRoot=!oldRoot.IsOk() || !tree_->ItemHasChildren(oldRoot) || tree_->IsExpanded(oldRoot);
        std::vector<wxTreeItemId> pendingItems;
        if (oldRoot.IsOk()) pendingItems.push_back(oldRoot);
        while (!pendingItems.empty()) {
            const auto item=pendingItems.back(); pendingItems.pop_back();
            if (const auto *entry=itemEntry(item)) {
                known.insert(entry->identity);
                if (tree_->IsExpanded(item) && !reset.count(entry->identity)) expanded.insert(entry->identity);
            }
            appendChildren(item,pendingItems);
        }
        rendering_=true; tree_->Freeze(); tree_->DeleteAllItems();
        const auto root=tree_->AddRoot(rootName(),dirty_ ? 1 : 0,dirty_ ? 1 : 0);
        wxTreeItemId selection=root;
        std::vector<wxTreeItemId> toExpand;
        for (size_t p=0;p<workspace_.projects().size();++p) {
            const auto &entry=workspace_.projects()[p];
            const auto item=tree_->AppendItem(root,wxString::FromUTF8(entry.name),2,2,new Entry(p,SIZE_MAX,entry.identity));
            if (project==p || selectedIdentity==entry.identity) selection=item;
            if (expanded.count(entry.identity) || (!known.count(entry.identity) && !reset.count(entry.identity))) toExpand.push_back(item);
            std::vector<std::vector<size_t>> children(entry.nodes.size()+1);
            for (size_t n=0;n<entry.nodes.size();++n) {
                const auto parent=entry.nodes[n].parent;
                children[parent==SIZE_MAX ? entry.nodes.size() : parent].push_back(n);
            }
            struct Pending { size_t node; wxTreeItemId parent; };
            std::vector<Pending> pending;
            for (auto i=children.back().rbegin();i!=children.back().rend();++i) pending.push_back({*i,item});
            while (!pending.empty()) {
                const auto current=pending.back(); pending.pop_back();
                const auto &entryNode=entry.nodes[current.node];
                const auto image=entryNode.path.empty() ? 2 : 3;
                const auto child=tree_->AppendItem(current.parent,wxString::FromUTF8(entryNode.name),image,image,
                    new Entry(p,current.node,entryNode.identity));
                if ((project==p && node==current.node) || selectedIdentity==entryNode.identity) selection=child;
                if (expanded.count(entryNode.identity)) toExpand.push_back(child);
                for (auto i=children[current.node].rbegin();i!=children[current.node].rend();++i) pending.push_back({*i,child});
            }
        }
        if (expandRoot) tree_->Expand(root);
        for (const auto &item : toExpand) tree_->Expand(item);
        tree_->SelectItem(selection); tree_->EnsureVisible(selection); tree_->Thaw(); rendering_=false;
    }
private:
    void appendChildren(const wxTreeItemId &item,std::vector<wxTreeItemId> &pending) const {
        wxTreeItemIdValue cookie;
        for (auto child=tree_->GetFirstChild(item,cookie);child.IsOk();child=tree_->GetNextChild(item,cookie)) pending.push_back(child);
    }
    std::vector<uint64_t> treeIdentities(const wxTreeItemId &root) const {
        std::vector<uint64_t> identities;
        std::vector<wxTreeItemId> pending{root};
        while (!pending.empty()) {
            const auto item=pending.back(); pending.pop_back();
            if (const auto *entry=itemEntry(item)) identities.push_back(entry->identity);
            appendChildren(item,pending);
        }
        return identities;
    }
    static bool ownsKey(const wxKeyEvent &key) {
        return key.GetKeyCode()==WXK_F2 || key.GetKeyCode()==WXK_DELETE ||
            key.GetKeyCode()==WXK_RETURN || key.GetKeyCode()==WXK_NUMPAD_ENTER ||
            (key.ControlDown() && (key.GetKeyCode()==WXK_UP || key.GetKeyCode()==WXK_DOWN));
    }
    wxString rootName() const {
        return source_.empty() ? wxString::FromUTF8(dialogAttribute(language_,
            "Panels/ProjectManager/WorkspaceRootName","name","工作区")) : wxFileName(wxString::FromUTF8(source_)).GetFullName();
    }
    void refreshRoot() {
        const auto root=tree_->GetRootItem();
        if (!root.IsOk()) return;
        tree_->SetItemText(root,rootName());
        tree_->SetItemImage(root,dirty_ ? 1 : 0); tree_->SetItemImage(root,dirty_ ? 1 : 0,wxTreeItemIcon_Selected);
    }
    bool openItem(const wxTreeItemId &item) {
        const auto *entry=static_cast<Entry *>(tree_->GetItemData(item));
        if (!entry || entry->project>=workspace_.projects().size() ||
            entry->node>=workspace_.projects()[entry->project].nodes.size()) return false;
        const auto path=workspace_.projects()[entry->project].nodes[entry->node].path;
        if (path.empty()) return false;
        if (activated_) activated_();
        if (open_) open_(path);
        return true;
    }
    struct Entry final : wxTreeItemData {
        size_t project,node;
        uint64_t identity;
        Entry(size_t p,size_t n,uint64_t id):project(p),node(n),identity(id) {}
    };
    const Entry *selected() const {
        return itemEntry(tree_->GetSelection());
    }
    const Entry *itemEntry(const wxTreeItemId &item) const {
        return item.IsOk() ? static_cast<Entry *>(tree_->GetItemData(item)) : nullptr;
    }
public:
    void buildMenu(wxMenu &menu) const {
        const auto append = [&](int id,const char *fallback) {
            menu.Append(id,wxString::FromUTF8(commandLabel(id,fallback)));
        };
        append(CmdProjectNew,"新建项目…");
        if (selectedProject()<workspace_.projects().size()) {
            const bool node = selectedNode()!=SIZE_MAX;
            const bool file = node && !workspace_.projects()[selectedProject()].nodes[selectedNode()].path.empty();
            if (!node) {
                append(CmdProjectRename,"重命名项目…"); append(CmdProjectRemove,"移除项目");
            } else {
                append(CmdProjectRenameNode,"重命名节点…"); append(CmdProjectRemoveNode,"移除此节点");
                if (file) append(CmdProjectModifyFilePath,"修改文件引用路径…");
            }
            append(CmdProjectMoveUp,"上移"); append(CmdProjectMoveDown,"下移");
            const auto project=selectedProject(),selected=selectedNode();
            menu.Enable(CmdProjectMoveUp,node ? workspace_.siblingNode(project,selected,-1)!=SIZE_MAX : project>0);
            menu.Enable(CmdProjectMoveDown,node ? workspace_.siblingNode(project,selected,1)!=SIZE_MAX :
                project+1<workspace_.projects().size());
            if (!file) {
                append(CmdProjectAddFolder,"添加虚拟文件夹…"); append(CmdProjectAddFile,"添加文件…");
                append(CmdProjectAddDirectory,"递归添加目录中的文件…");
            }
            append(CmdFindInProject,"搜索项目…");
        }
        menu.AppendSeparator(); append(CmdWorkspaceNew,"新建工作区");
        append(CmdWorkspaceImport,"打开工作区 XML…"); append(CmdWorkspaceReload,"重新载入工作区");
        append(CmdWorkspaceSave,"保存工作区 XML"); append(CmdWorkspaceSaveAs,"工作区另存为…");
        append(CmdWorkspaceSaveCopy,"保存工作区副本…");
    }
private:
    void showMenu() {
        if (activated_) activated_();
        wxMenu menu; buildMenu(menu);
        PopupMenu(&menu);
    }
    Workspace workspace_;
    wxTreeCtrl *tree_=nullptr;
    wxButton *manage_=nullptr;
    EditorSettings language_;
    std::string source_;
    bool corrupt_=false,dirty_=false,rendering_=false;
    std::optional<std::pair<size_t,size_t>> dragged_;
    std::vector<uint64_t> draggedIdentities_;
    std::function<void(const std::string &)> open_,feedback_;
    std::function<void()> activated_,changed_;
};
