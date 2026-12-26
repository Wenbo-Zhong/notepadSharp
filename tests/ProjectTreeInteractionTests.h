#pragma once
#include <wx/modalhook.h>

inline void runProjectTreeInteractionTests(ProjectTreePanel &panel,const std::filesystem::path &temp,
        const std::function<void(int)> &command,const std::function<bool(const std::string &)> &opened) {
    namespace fs = std::filesystem;
    std::string error;
    const auto directory=temp/"project-keyboard"; fs::create_directories(directory);
    const auto file=directory/"original.cpp",source=directory/"named-workspace.xml",copy=directory/"copy.xml";
    require(writeFileAtomic(file.u8string(),"int project_keyboard;\n",error),"prepare a project keyboard file");
    panel.newWorkspace();
    auto *tree=panel.tree();
    const auto rootImage=[&] { return tree->GetItemImage(tree->GetRootItem()); };
    const auto cleanImage=rootImage();
    require(panel.model().addProject("Alpha",error) && panel.model().addProject("Beta",error) &&
        panel.model().addProject("Gamma",error) && panel.model().addFolder(0,SIZE_MAX,"Parent",error) &&
        panel.model().addFolder(0,0,"Child",error) && panel.model().addFile(0,1,file.u8string(),error) &&
        panel.model().addFolder(0,SIZE_MAX,"Sibling",error),"prepare three projects and nested keyboard targets");
    panel.updated(true);
    require(rootImage()!=cleanImage,"unsaved workspace has a distinct visible root icon");
    const auto select=[&](const wxString &name) {
        std::vector<wxTreeItemId> pending{tree->GetRootItem()};
        while (!pending.empty()) {
            const auto item=pending.back(); pending.pop_back();
            if (tree->GetItemText(item)==name) { tree->SelectItem(item); tree->EnsureVisible(item); return item; }
            wxTreeItemIdValue cookie;
            for (auto child=tree->GetFirstChild(item,cookie);child.IsOk();child=tree->GetNextChild(item,cookie))
                pending.push_back(child);
        }
        require(false,"keyboard target exists in the actual project tree");
        return wxTreeItemId{};
    };
    const auto key=[&](int code,bool control=false) {
        wxKeyEvent event(wxEVT_KEY_DOWN); event.m_keyCode=code; event.SetControlDown(control); event.SetEventObject(tree);
#ifdef __WXMSW__
        // wxTreeCtrl converts native WM_KEYDOWN to a tree event before dispatch.
        wxTreeEvent treeEvent(wxEVT_TREE_KEY_DOWN,tree);
        treeEvent.SetKeyEvent(event);
        tree->GetEventHandler()->ProcessEvent(treeEvent);
#else
        tree->GetEventHandler()->ProcessEvent(event);
#endif
        wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
    };
    select("Alpha");
#if defined(__WXOSX_COCOA__) && wxCHECK_VERSION(3,3,4)
    {
        wxKeyEvent event(wxEVT_KEY_DOWN); event.m_keyCode=WXK_F2;
        wxAcceleratorKeyEvent accelerator(event,CmdNextBookmark);
        const bool handled=tree->GetEventHandler()->ProcessEvent(accelerator);
        require(handled && !accelerator.ShouldUseAccelerator(),
            "actual Cocoa accelerator event reserves F2 for the focused project tree instead of the bookmark command");
    }
#endif
    {
        wxMenu menu; panel.buildMenu(menu);
        require(menu.FindItem(CmdProjectMoveUp) && menu.FindItem(CmdProjectMoveDown) &&
            !menu.IsEnabled(CmdProjectMoveUp) && menu.IsEnabled(CmdProjectMoveDown),
            "project roots expose original move commands with sibling boundary states");
    }
    key(WXK_DOWN,true);
    require(panel.selectedProject()==1 && panel.selectedNode()==SIZE_MAX &&
        panel.workspace().projects()[1].name=="Alpha" && panel.workspace().projects()[1].nodes.size()==4,
        "Ctrl+Down moves the whole project and retains its selection and descendants");
    key(WXK_DOWN,true);
    require(panel.selectedProject()==2 && panel.workspace().projects()[2].name=="Alpha",
        "repeated Ctrl+Down keeps moving the same selected project");
    require(panel.saveWorkspace(source.u8string()) && rootImage()==cleanImage &&
        tree->GetItemText(tree->GetRootItem())=="named-workspace.xml","saving adopts the source filename and clean root icon");
    key(WXK_DOWN,true);
    require(!panel.dirty() && panel.selectedProject()==2,"moving beyond the final sibling does not invent modifications");
    command(CmdProjectMoveUp);
    require(panel.selectedProject()==1 && panel.workspace().projects()[1].name=="Alpha" && rootImage()!=cleanImage,
        "main menu move also retains the project selection and updates its modification icon");
    require(panel.saveWorkspace(copy.u8string(),true) && panel.source()==source.u8string() && panel.dirty() &&
        tree->GetItemText(tree->GetRootItem())=="named-workspace.xml" && rootImage()!=cleanImage,
        "saving a copy preserves both the source label and visible unsaved state");
    EditorSettings translated;
    translated.dialogTranslations["Panels/ProjectManager/WorkspaceRootName"].attributes["name"]="Translated empty workspace";
    panel.ConfigureLanguage(translated);
    require(tree->GetItemText(tree->GetRootItem())=="named-workspace.xml","language changes preserve a saved workspace filename");
    struct RenameHook final : wxModalDialogHook {
        std::string before,after; int count=0;
        int Enter(wxDialog *dialog) override {
            auto *entry=dynamic_cast<wxTextEntryDialog *>(dialog);
            require(entry && entry->GetValue()==wxString::FromUTF8(before),"F2 edits the actual selected project or file name");
            entry->SetValue(wxString::FromUTF8(after)); ++count; return wxID_OK;
        }
    } rename;
    rename.before="Alpha"; rename.after="Renamed Alpha"; rename.Register(); key(WXK_F2);
    require(rename.count==1 && panel.workspace().projects()[1].name=="Renamed Alpha" && panel.selectedProject()==1,
        "F2 renames the selected project through the normal menu workflow");
    select("original.cpp"); rename.before="original.cpp"; rename.after="reference.cpp"; key(WXK_F2); rename.Unregister();
    require(rename.count==2 && fs::exists(file) && !fs::exists(directory/"reference.cpp") &&
        panel.workspace().projects()[1].nodes[panel.selectedNode()].name=="reference.cpp",
        "file F2 changes only its project reference and preserves selection and disk content");
    select("Parent"); key(WXK_DOWN,true);
    const auto &nodes=panel.workspace().projects()[1].nodes;
    require(panel.selectedNode()==3 && nodes[3].name=="Parent" && nodes[1].parent==3 && nodes[2].parent==1,
        "moving a folder preserves all nested parent references and its selected item");
    command(CmdProjectMoveUp);
    require(panel.selectedNode()==0 && nodes[0].name=="Parent" && nodes[1].parent==0 && nodes[2].parent==1,
        "folder movement in the other direction restores the same hierarchy");
    auto folder=select("Parent"); const bool expanded=tree->IsExpanded(folder); key(WXK_RETURN);
    require(tree->IsExpanded(folder)!=expanded,"Enter toggles a selected folder");
    key(WXK_RETURN);
    require(tree->IsExpanded(folder)==expanded,"a second Enter reverses the folder expansion");
    select("Sibling"); key(WXK_DELETE);
    require(nodes.size()==3 && std::none_of(nodes.begin(),nodes.end(),[](const auto &node) { return node.name=="Sibling"; }) &&
        fs::exists(file),"Delete removes an empty virtual folder without touching disk files");
    require(panel.model().setFilePath(1,2,file.u8string(),error),"restore a live project reference for Enter");
    panel.updated(true); select("original.cpp"); key(WXK_RETURN);
    require(opened(file.u8string()),"Enter on a file opens it through the real application callback");
    struct DeleteHook final : wxModalDialogHook {
        int count=0,answer=wxID_NO;
        int Enter(wxDialog *dialog) override {
            require(dynamic_cast<wxMessageDialog *>(dialog)!=nullptr,"Delete uses the regular file removal confirmation");
            ++count; return answer;
        }
    } removal;
    select("original.cpp"); removal.Register(); key(WXK_DELETE);
    require(removal.count==1 && nodes.size()==3,"cancelled keyboard deletion preserves the project reference");
    removal.answer=wxID_YES; key(WXK_DELETE); removal.Unregister();
    require(removal.count==2 && nodes.size()==2 && fs::exists(file),"approved keyboard deletion removes only the reference");
    tree->SelectItem(tree->GetRootItem()); key(WXK_DELETE);
    require(panel.workspace().projects().size()==3,"Delete on the workspace root leaves all projects intact");
    panel.newWorkspace();
    require(tree->GetItemText(tree->GetRootItem())=="Translated empty workspace" && rootImage()==cleanImage,
        "a new workspace restores its translated root label and clean icon");
    panel.ConfigureLanguage(EditorSettings{});
}
