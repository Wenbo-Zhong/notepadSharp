#pragma once
#include "Workspace.h"
#include "App.h"
#include <wx/treectrl.h>
#include <wx/button.h>
#include <wx/sizer.h>
#include <wx/menu.h>
#include <functional>

class ProjectTreePanel final : public wxPanel {
public:
    ProjectTreePanel(wxWindow *parent,std::function<void(const std::string &)> open,
                     std::function<void()> activated,std::function<void()> changed,
                     std::function<void(const std::string &)> feedback)
        : wxPanel(parent),open_(std::move(open)),activated_(std::move(activated)),
          changed_(std::move(changed)),feedback_(std::move(feedback)) {
        tree_=new wxTreeCtrl(this,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxTR_HAS_BUTTONS|wxTR_LINES_AT_ROOT);
        auto *manage=new wxButton(this,wxID_ANY,"工作区 / 项目…");
        auto *sizer=new wxBoxSizer(wxVERTICAL);
        sizer->Add(manage,0,wxEXPAND|wxALL,4); sizer->Add(tree_,1,wxEXPAND); SetSizer(sizer);
        manage->Bind(wxEVT_BUTTON,[this](wxCommandEvent &) { if (activated_) activated_(); showMenu(); });
        tree_->Bind(wxEVT_TREE_SEL_CHANGED,[this](wxTreeEvent &e) { if (activated_) activated_(); e.Skip(); });
        tree_->Bind(wxEVT_TREE_ITEM_RIGHT_CLICK,[this](wxTreeEvent &e) { tree_->SelectItem(e.GetItem()); showMenu(); });
        tree_->Bind(wxEVT_TREE_ITEM_ACTIVATED,[this](wxTreeEvent &e) {
            auto *entry=static_cast<Entry *>(tree_->GetItemData(e.GetItem()));
            if (entry && entry->node!=SIZE_MAX) {
                const auto &path=workspace_.projects()[entry->project].nodes[entry->node].path;
                if (!path.empty() && open_) open_(path);
            }
        });
        render();
    }
    const Workspace &workspace() const { return workspace_; }
    Workspace &model() { return workspace_; }
    wxTreeCtrl *tree() const { return tree_; }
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
        std::string error;
        if (!workspace_.load(path,error)) { feedback_(error); return false; }
        source_=path; corrupt_=false; render(); return true;
    }
    bool saveWorkspace(const std::string &path) {
        std::string error;
        if (!workspace_.save(path,error)) { feedback_(error); return false; }
        source_=path; corrupt_=false; return true;
    }
    const std::string &source() const { return source_; }
    bool corrupt() const { return corrupt_; }
    void setCorrupt(bool value) { corrupt_=value; }
    void updated(bool success,const std::string &error={}) {
        if (!success) { if (!error.empty()) feedback_(error); return; }
        render(); if (changed_) changed_();
    }
    void render() {
        tree_->Freeze(); tree_->DeleteAllItems();
        const auto root=tree_->AddRoot("工作区");
        for (size_t p=0;p<workspace_.projects().size();++p) {
            const auto &project=workspace_.projects()[p];
            const auto item=tree_->AppendItem(root,wxString::FromUTF8(project.name),-1,-1,new Entry(p));
            std::vector<std::vector<size_t>> children(project.nodes.size()+1);
            for (size_t n=0;n<project.nodes.size();++n) {
                const auto parent=project.nodes[n].parent;
                children[parent==SIZE_MAX ? project.nodes.size() : parent].push_back(n);
            }
            struct Pending { size_t node; wxTreeItemId parent; };
            std::vector<Pending> pending;
            for (auto i=children.back().rbegin();i!=children.back().rend();++i) pending.push_back({*i,item});
            while (!pending.empty()) {
                const auto current=pending.back(); pending.pop_back();
                const auto &node=project.nodes[current.node];
                const auto child=tree_->AppendItem(current.parent,wxString::FromUTF8(node.name),-1,-1,new Entry(p,current.node));
                for (auto i=children[current.node].rbegin();i!=children[current.node].rend();++i) pending.push_back({*i,child});
            }
            tree_->Expand(item);
        }
        tree_->Expand(root); tree_->Thaw();
    }
private:
    struct Entry final : wxTreeItemData {
        size_t project,node;
        Entry(size_t p,size_t n=SIZE_MAX):project(p),node(n) {}
    };
    const Entry *selected() const {
        const auto item=tree_->GetSelection();
        return item.IsOk() ? static_cast<Entry *>(tree_->GetItemData(item)) : nullptr;
    }
    void showMenu() {
        if (activated_) activated_();
        wxMenu menu;
        menu.Append(CmdProjectNew,"新建项目…");
        if (selectedProject()<workspace_.projects().size()) {
            menu.Append(CmdProjectRename,"重命名项目…"); menu.Append(CmdProjectRemove,"移除项目");
            menu.Append(CmdProjectAddFolder,"添加虚拟文件夹…"); menu.Append(CmdProjectAddFile,"添加文件…");
            if (selectedNode()!=SIZE_MAX) {
                menu.Append(CmdProjectRenameNode,"重命名虚拟文件夹…"); menu.Append(CmdProjectRemoveNode,"移除此节点");
                menu.Append(CmdProjectMoveUp,"上移"); menu.Append(CmdProjectMoveDown,"下移");
            }
            menu.Append(CmdFindInProject,"搜索项目…");
        }
        menu.AppendSeparator(); menu.Append(CmdWorkspaceImport,"打开工作区 XML…"); menu.Append(CmdWorkspaceSave,"保存工作区 XML…");
        PopupMenu(&menu);
    }
    Workspace workspace_;
    wxTreeCtrl *tree_=nullptr;
    std::string source_;
    bool corrupt_=false;
    std::function<void(const std::string &)> open_,feedback_;
    std::function<void()> activated_,changed_;
};
