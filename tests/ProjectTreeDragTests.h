#pragma once

inline void runProjectTreeDragTests(ProjectTreePanel &panel,const std::filesystem::path &temp) {
    namespace fs=std::filesystem;
    std::string error;
    const auto file=temp/"drag-reference.cpp",output=temp/"drag-workspace.xml";
    require(writeFileAtomic(file.u8string(),"int retained_disk_file;\n",error),"prepare a real project drag reference");
    panel.newWorkspace();
    require(panel.model().addProject("Drag source",error) && panel.model().addProject("Drag destination",error) &&
        panel.model().addFolder(0,SIZE_MAX,"Moved folder",error) &&
        panel.model().addFolder(0,0,"Moved child",error) &&
        panel.model().addFile(0,1,file.u8string(),error) &&
        panel.model().addFolder(0,SIZE_MAX,"Retained folder",error) &&
        panel.model().addFile(0,SIZE_MAX,file.u8string(),error) &&
        panel.model().addFolder(1,SIZE_MAX,"Destination folder",error) &&
        panel.model().addFolder(1,0,"Existing child",error),
        "prepare two projects with a nested subtree, retained source nodes and destination children");
    panel.updated(true);
    auto *tree=panel.tree();
    const auto find=[&](const wxString &name,const wxTreeItemId &root=wxTreeItemId{}) {
        std::vector<wxTreeItemId> pending{root.IsOk() ? root : tree->GetRootItem()};
        while (!pending.empty()) {
            const auto item=pending.back(); pending.pop_back();
            if (tree->GetItemText(item)==name) return item;
            wxTreeItemIdValue cookie;
            for (auto child=tree->GetFirstChild(item,cookie);child.IsOk();child=tree->GetNextChild(item,cookie))
                pending.push_back(child);
        }
        require(false,"actual project drag target exists"); return wxTreeItemId{};
    };
    const auto begin=[&](const wxTreeItemId &source) {
        wxTreeEvent event(wxEVT_TREE_BEGIN_DRAG,tree,source); event.Veto();
        tree->GetEventHandler()->ProcessEvent(event); return event.IsAllowed();
    };
    const auto end=[&](const wxTreeItemId &target) {
        wxTreeEvent event(wxEVT_TREE_END_DRAG,tree,target); tree->GetEventHandler()->ProcessEvent(event);
    };
    tree->Expand(find("Destination folder")); tree->Expand(find("Moved folder")); tree->Expand(find("Moved child"));
    require(tree->IsExpanded(find("Destination folder")) && tree->IsExpanded(find("Moved child")),
        "actual drag starts with expanded source descendants and destination children");
    require(begin(find("Moved folder")),"actual project tree allows dragging a virtual folder");
    end(find("Destination folder"));
    require(panel.workspace().projects()[0].nodes.size()==2 && panel.workspace().projects()[1].nodes.size()==5 &&
        panel.selectedProject()==1 && panel.selectedNode()==0 && panel.dirty(),
        "actual cross-project drop moves the whole subtree and selects its destination folder");
    const auto &destination=panel.workspace().projects()[1].nodes;
    require(destination[1].name=="Existing child" && destination[2].name=="Moved folder" &&
        destination[2].parent==0 && destination[3].parent==2 && destination[4].parent==3 &&
        fs::exists(file),"cross-project drop appends after existing children and preserves all nested references and disk files");
    require(tree->IsExpanded(find("Destination folder")) && !tree->IsExpanded(find("Moved folder")) &&
        !tree->IsExpanded(find("Moved child")),
        "drop preserves the untouched destination expansion and recreates the moved subtree collapsed like the original tree");
    require(panel.saveWorkspace(output.u8string()),"save the drag result as original workspace XML");
    Workspace restored;
    require(restored.load(output.u8string(),error) && restored.sameContent(panel.workspace()),
        "cross-project drag order and nested parents survive original XML restoration");
    require(!begin(tree->GetRootItem()) && !begin(find("Drag source")) && !panel.dirty(),
        "workspace and project roots cannot start a drag or become modified");
    const auto unchanged=panel.workspace();
    for (const auto &target : {wxString("Moved folder"),wxString("Moved child"),wxString("Destination folder"),
        wxString("drag-reference.cpp")}) {
        require(begin(find("Moved folder")),"valid folder remains draggable before an invalid drop");
        const auto item=find(target); end(item);
        require(!panel.dirty() && panel.workspace().sameContent(unchanged) && tree->GetSelection()==item,
            "invalid drops preserve the complete clean workspace and retain the original destination selection");
    }
    require(begin(find("Moved folder")),"folder can start a drag that ends outside any item");
    end({});
    require(!panel.dirty() && panel.workspace().sameContent(unchanged) && !tree->GetSelection().IsOk(),
        "empty drop target leaves all references intact and clears the destination selection");
    require(begin(find("Moved folder")),"folder can start a drag onto the workspace root");
    end(tree->GetRootItem());
    require(!panel.dirty() && panel.workspace().sameContent(unchanged) && tree->GetSelection()==tree->GetRootItem(),
        "workspace root rejects incoming drag without altering data and remains the selected destination");
    require(begin(find("Moved folder")),"folder can be moved within the same project");
    end(find("Existing child"));
    require(panel.selectedProject()==1 && panel.selectedNode()==1 &&
        panel.workspace().projects()[1].nodes[2].parent==1 && panel.workspace().projects()[1].nodes[3].parent==2 &&
        panel.workspace().projects()[1].nodes[4].parent==3,"same-project folder drop keeps all descendants and selects its destination");
    const auto source=find("Drag source"),reference=find("drag-reference.cpp",source);
    require(begin(reference),"a file reference can start an actual project drag");
    end(find("Retained folder"));
    require(panel.selectedProject()==0 && panel.selectedNode()==0 && panel.workspace().projects()[0].nodes[1].parent==0 &&
        fs::exists(file),"actual file drop reparents only the reference and selects the destination folder");
    require(begin(find("Moved folder")),"a folder can be moved to a different project root");
    end(find("Drag source"));
    require(panel.selectedProject()==0 && panel.selectedNode()==SIZE_MAX &&
        panel.workspace().projects()[0].nodes.size()==5 && panel.workspace().projects()[1].nodes.size()==2 &&
        panel.workspace().projects()[0].nodes[2].parent==SIZE_MAX &&
        panel.workspace().projects()[0].nodes[3].parent==2 && panel.workspace().projects()[0].nodes[4].parent==3,
        "project-root drop accepts a complete subtree and retains the destination project selection");
    panel.newWorkspace();
}

inline void runProjectTreeStateTests(ProjectTreePanel &panel,const std::filesystem::path &temp) {
    std::string error;
    panel.newWorkspace();
    require(panel.model().addProject("State first",error) && panel.model().addProject("State second",error) &&
        panel.model().addProject("State third",error) &&
        panel.model().addFolder(0,SIZE_MAX,"Duplicate",error) && panel.model().addFolder(0,0,"Child",error) &&
        panel.model().addFolder(0,1,"Leaf",error) &&
        panel.model().addFolder(0,SIZE_MAX,"Duplicate",error) && panel.model().addFolder(0,3,"Child",error) &&
        panel.model().addFolder(0,4,"Leaf",error) &&
        panel.model().addFolder(1,SIZE_MAX,"Other",error) && panel.model().addFolder(1,0,"Nested",error) &&
        panel.model().addFolder(2,SIZE_MAX,"Outside",error),
        "prepare distinct same-name folders with identical subtree labels and two untouched projects");
    panel.updated(true);
    auto *tree=panel.tree();
    const auto child=[&](wxTreeItemId parent,size_t index) {
        wxTreeItemIdValue cookie; auto item=tree->GetFirstChild(parent,cookie);
        while (index-- && item.IsOk()) item=tree->GetNextChild(parent,cookie);
        require(item.IsOk(),"state target exists at its actual sibling position"); return item;
    };
    const auto project=[&](size_t index) { return child(tree->GetRootItem(),index); };
    tree->Expand(child(project(0),0)); tree->Expand(child(child(project(0),0),0));
    tree->Collapse(child(project(0),1)); tree->Collapse(project(1)); tree->Collapse(project(2));
    tree->SelectItem(child(child(project(0),0),0));
    const auto selectedIdentity=panel.workspace().projects()[0].nodes[1].identity;
    require(panel.model().renameNode(0,0,"Renamed",error),"rename a branch while retaining its entity identity");
    panel.updated(true);
    require(tree->IsExpanded(child(project(0),0)) && tree->IsExpanded(child(child(project(0),0),0)) &&
        !tree->IsExpanded(child(project(0),1)) && !tree->IsExpanded(project(1)) && !tree->IsExpanded(project(2)) &&
        panel.workspace().projects()[0].nodes[panel.selectedNode()].identity==selectedIdentity,
        "renaming preserves selection and all untouched expanded or collapsed states, including identical subtree labels");
    require(panel.model().removeNode(0,2),"remove an unrelated leaf before another same-name subtree");
    panel.updated(true);
    require(tree->IsExpanded(child(project(0),0)) && !tree->IsExpanded(child(project(0),1)) &&
        !tree->IsExpanded(project(1)) && !tree->IsExpanded(project(2)) &&
        panel.workspace().projects()[0].nodes[panel.selectedNode()].identity==selectedIdentity,
        "array-index changes from removal preserve the same selected entity and do not transfer expansion to another same-name folder");
    require(panel.model().renameNode(0,0,"Duplicate",error),"restore the duplicate names before project movement");
    panel.updated(true);
    const auto recreated=panel.recreatedByMove(1,SIZE_MAX,1);
    require(panel.model().moveProject(1,1),"move two collapsed unrelated projects");
    panel.updated(true,{},2,SIZE_MAX,recreated);
    require(tree->IsExpanded(child(project(0),0)) && !tree->IsExpanded(child(project(0),1)) &&
        !tree->IsExpanded(project(1)) && !tree->IsExpanded(project(2)),
        "project sorting resets only recreated projects and retains independent same-name folder states");
    const auto saved=temp/"tree-state-workspace.xml";
    require(panel.saveWorkspace(saved.u8string()),"save the tree-state fixture in the original XML format");
    Workspace restored;
    require(restored.load(saved.u8string(),error) && restored.sameContent(panel.workspace()) &&
        restored.projects()[0].identity!=panel.workspace().projects()[0].identity &&
        restored.projects()[0].nodes[0].identity!=panel.workspace().projects()[0].nodes[0].identity,
        "freshly loaded in-memory identities do not alter original XML content comparison");
    std::string bytes;
    require(readFileBounded(saved.u8string(),1024*1024,bytes,error) && bytes.find("identity")==std::string::npos,
        "transient tree identities are absent from serialized workspace assets");
    panel.newWorkspace();
}
