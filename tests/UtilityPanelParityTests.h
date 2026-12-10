#pragma once
#include <wx/modalhook.h>
#include "ProjectTreeInteractionTests.h"
#include "ProjectTreeDragTests.h"

#ifdef __WXOSX_COCOA__
void activateCocoaTestWindow(wxFrame &frame);
#endif

inline void runUtilityPanelParityTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"utility-panel-parity"; fs::create_directories(root);
    auto command = [](MainFrame &frame,int id) {
        wxCommandEvent e(wxEVT_MENU,id); frame.GetEventHandler()->ProcessEvent(e);
    };
    auto await = [](auto ready,const char *message="utility panel operation completes") {
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (!ready() && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        require(ready(),message);
    };
    MainFrame frame((root/"state").u8string());
    frame.SetTitle("NotepadSharp utility focus regression"); frame.Show();
    frame.timer_.Stop();
    // Finish native close/activation events from earlier test frames first.
    wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
#ifdef __WXOSX_COCOA__
    activateCocoaTestWindow(frame);
#else
    frame.Raise();
#endif
    await([&] { return frame.IsActive(); },"actual utility test frame becomes the active key window");
    struct CleanOrdinary {
        MainFrame &frame;
        ~CleanOrdinary() { for (const auto &[id,view] : frame.docs_) view->send(SCI_SETSAVEPOINT); }
    } clean{frame};
    for (int index = 0;index < 6;++index) {
        const int focus = CmdFocusProjectPanel1+index;
        wxWindow *panel = index < 3 ? static_cast<wxWindow *>(frame.projectPanels_[index]) :
            index == 3 ? static_cast<wxWindow *>(frame.workspace_) :
            index == 4 ? frame.workspace_->functionPanel() : frame.workspace_->documentPanel();
        wxWindow *target = index < 3 ? static_cast<wxWindow *>(frame.projectPanels_[index]->tree()) :
            index == 3 ? static_cast<wxWindow *>(frame.workspace_->tree()) :
            index == 4 ? static_cast<wxWindow *>(frame.workspace_->symbolList()) : frame.workspace_->documentList();
        require(nppCommandId(44104+index) == focus && frame.GetMenuBar()->FindItem(focus),
            "original focus command has its own graphical menu entry");
        frame.projectManager_.GetPane(panel).Hide(); frame.projectManager_.Update();
        for (int repeat = 0;repeat < 2;++repeat) {
            frame.docs_.at(frame.app_.activeDocument())->primary()->SetFocus();
            wxAuiNotebookEvent changed(wxEVT_AUINOTEBOOK_PAGE_CHANGED,frame.tabs_->GetId());
            changed.SetEventObject(frame.tabs_); frame.OnPageChanged(changed);
            command(frame,focus); wxYieldIfNeeded();
            if (!frame.projectManager_.GetPane(panel).IsShown() || !target->HasFocus())
                std::fprintf(stderr,"[utility-pane-focus] index=%d repeat=%d shown=%d active=%d focused=%s target=%s serial=%llu\n",
                    index,repeat,frame.projectManager_.GetPane(panel).IsShown(),frame.IsActive(),
                    wxWindow::FindFocus() ? U(wxWindow::FindFocus()->GetName()).c_str() : "<none>",
                    U(target->GetName()).c_str(),static_cast<unsigned long long>(frame.tabChangeSerial_));
            require(frame.projectManager_.GetPane(panel).IsShown() && target->HasFocus(),
                "focus command shows a hidden panel and refocuses a shown panel without toggling it closed");
        }
        frame.projectManager_.GetPane(panel).Hide(); frame.projectManager_.Update(); frame.UpdateViewMenu();
    }
    {
        auto *panel = frame.projectPanels_[1]; frame.activeProjectPanel_ = 1;
        std::string error;
        require(panel->model().addProject("Before save",error),"prepare a modified project workspace");
        panel->updated(true);
        const auto input = root/"project-input";
        fs::create_directories(input/"nested");
        require(writeFileAtomic((input/"first.cpp").u8string(),"first source",error) &&
            writeFileAtomic((input/"nested"/"second.cpp").u8string(),"second source",error),
            "prepare real project directory input");
        struct NodeHook final : wxModalDialogHook {
            std::string path,initial,value; int count = 0,answer = wxID_OK;
            int Enter(wxDialog *dialog) override {
                ++count;
                if (auto *directory = dynamic_cast<wxDirDialog *>(dialog)) {
                    directory->SetPath(wxString::FromUTF8(path)); return answer;
                }
                auto *entry = dynamic_cast<wxTextEntryDialog *>(dialog);
                require(entry && entry->GetValue() == wxString::FromUTF8(initial),
                    "project path or rename dialog loads the selected node's original value");
                entry->SetValue(wxString::FromUTF8(value)); return answer;
            }
        } nodeHook;
        nodeHook.path = input.u8string(); nodeHook.Register();
        command(frame,CmdProjectAddDirectory);
        require(nodeHook.count == 1 && panel->workspace().projects()[0].nodes.size() == 3 &&
            panel->workspace().searchRoots().size() == 2,"actual recursive-add command imports the selected directory hierarchy");
        const auto selectNode = [&](const wxString &name) {
            auto *tree = panel->tree(); wxTreeItemId selected;
            std::vector<wxTreeItemId> pending{tree->GetRootItem()};
            while (!pending.empty()) {
                const auto item = pending.back(); pending.pop_back();
                if (tree->GetItemText(item) == name) { selected = item; break; }
                wxTreeItemIdValue cookie;
                for (auto child = tree->GetFirstChild(item,cookie); child.IsOk(); child = tree->GetNextChild(item,cookie))
                    pending.push_back(child);
            }
            require(selected.IsOk(),"project tree contains the requested real node");
            tree->SelectItem(selected);
        };
        selectNode("first.cpp"); nodeHook.initial = "first.cpp"; nodeHook.value = "renamed.cpp";
        command(frame,CmdProjectRenameNode);
        require(fs::exists(input/"first.cpp") && !fs::exists(input/"renamed.cpp") &&
            panel->workspace().projects()[0].nodes.back().name == "renamed.cpp",
            "actual project file rename changes its reference while preserving disk content");
        selectNode("renamed.cpp");
        nodeHook.initial = panel->workspace().projects()[0].nodes[panel->selectedNode()].path;
        nodeHook.value = (input/"nested"/"second.cpp").u8string();
        command(frame,CmdProjectModifyFilePath);
        require(panel->workspace().projects()[0].nodes.back().name == "second.cpp" &&
            fs::equivalent(fs::u8path(panel->workspace().projects()[0].nodes.back().path),input/"nested"/"second.cpp"),
            "actual modify-path command updates the selected file reference and display name");
        selectNode("second.cpp"); const auto selected = panel->selectedNode();
        nodeHook.initial = panel->workspace().projects()[0].nodes[selected].path;
        nodeHook.value = (input/"cancelled.cpp").u8string(); nodeHook.answer = wxID_CANCEL;
        command(frame,CmdProjectModifyFilePath); nodeHook.Unregister();
        require(nodeHook.count == 4 && panel->workspace().projects()[0].nodes[selected].path == nodeHook.initial,
            "cancelled project path edit preserves the original reference");
        const auto source = root/"workspace.xml",copy = root/"copy.xml",renamed = root/"renamed.xml";
        int files = 0; bool accepted = true; auto destination = source;
        frame.fileDialogHandler_ = [&](const WorkflowDialogRequest &) {
            ++files; return WorkflowDialogResult{{destination.u8string()},root.u8string(),{},accepted};
        };
        for (int id : {CmdWorkspaceNew,CmdWorkspaceReload,CmdWorkspaceSaveAs,CmdWorkspaceSaveCopy}) {
            wxMenu menu; panel->buildMenu(menu);
            require(frame.GetMenuBar()->FindItem(id) && menu.FindItem(id),
                "workspace lifecycle commands exist in both main and actual project menus");
        }
        command(frame,CmdWorkspaceSave);
        Workspace loaded;
        require(files == 1 && panel->source() == source.u8string() && !panel->dirty() &&
            loaded.load(source.u8string(),error) && loaded.projects()[0].name == "Before save",
            "first workspace save picks a file and clears modification state after publication");
        require(panel->model().renameProject(0,"Saved directly",error),"modify saved workspace");
        panel->updated(true); command(frame,CmdWorkspaceSave);
        require(files == 1 && !panel->dirty() && loaded.load(source.u8string(),error) &&
            loaded.projects()[0].name == "Saved directly","subsequent workspace save uses its source without another picker");
        require(panel->model().renameProject(0,"Pending copy",error),"modify workspace before save-copy");
        panel->updated(true); destination = copy; command(frame,CmdWorkspaceSaveCopy);
        require(files == 2 && panel->dirty() && panel->source() == source.u8string() &&
            loaded.load(copy.u8string(),error) && loaded.projects()[0].name == "Pending copy" &&
            loaded.load(source.u8string(),error) && loaded.projects()[0].name == "Saved directly",
            "save-copy publishes current data while preserving source, dirty state and original XML");
        accepted = false; destination = renamed; command(frame,CmdWorkspaceSaveAs);
        require(files == 3 && panel->dirty() && panel->source() == source.u8string() && !fs::exists(renamed),
            "cancelled workspace save-as preserves unsaved changes and source");
        accepted = true; command(frame,CmdWorkspaceSaveAs);
        require(files == 4 && !panel->dirty() && panel->source() == renamed.u8string() && fs::exists(renamed),
            "successful workspace save-as adopts the published file");
        const auto originalSettings = frame.app_.settings(); auto translated = originalSettings;
        translated.dialogTranslations["@NativeLanguage"].attributes["RTL"] = "yes";
        for (const auto &key : {"ProjectPanelNewDoSaveDirtyWsOrNot","ProjectPanelOpenDoSaveDirtyWsOrNot",
            "ProjectPanelReloadDirty","ProjectPanelReloadError","ProjectPanelOpenFailed","ProjectPanelSaveError"}) {
            auto &item = translated.dialogTranslations[std::string("MessageBox/")+key];
            item.attributes["title"] = "Translated workspace";
            item.attributes["message"] = key;
        }
        require(frame.app_.setSettings(translated),"apply original project workspace messages");
        struct WorkspaceHook final : wxModalDialogHook {
            std::vector<std::pair<std::string,int>> expected; size_t index = 0;
            int Enter(wxDialog *dialog) override {
                auto *notice = dynamic_cast<wxMessageDialog *>(dialog);
                require(index < expected.size() && notice && notice->GetTitle() == "Translated workspace" &&
                    notice->GetMessage() == wxString::FromUTF8(expected[index].first) &&
                    notice->GetLayoutDirection() == wxLayout_RightToLeft,
                    "workspace lifecycle uses actual original translated confirmations and RTL");
                return expected[index++].second;
            }
            void expect(std::initializer_list<std::pair<std::string,int>> values) { expected = values; index = 0; }
        } hook;
        hook.Register();
        require(panel->model().renameProject(0,"Before new",error),"modify workspace before replacing it");
        panel->updated(true); hook.expect({{"ProjectPanelNewDoSaveDirtyWsOrNot",wxID_CANCEL}});
        command(frame,CmdWorkspaceNew);
        require(hook.index == 1 && panel->dirty() && panel->workspace().projects()[0].name == "Before new",
            "cancelled new workspace preserves the entire modified model");
        hook.expect({{"ProjectPanelNewDoSaveDirtyWsOrNot",wxID_YES}}); command(frame,CmdWorkspaceNew);
        require(hook.index == 1 && panel->workspace().projects().empty() && panel->source().empty() && !panel->dirty() &&
            files == 4 && loaded.load(renamed.u8string(),error) && loaded.projects()[0].name == "Before new",
            "new workspace saves approved changes to the previous source before clearing the model");
        require(panel->model().addProject("Unsaved",error),"prepare modified unnamed workspace");
        panel->updated(true); hook.expect({{"ProjectPanelOpenDoSaveDirtyWsOrNot",wxID_NO}});
        destination = source; command(frame,CmdWorkspaceImport);
        require(hook.index == 1 && files == 5 && !panel->dirty() && panel->source() == source.u8string() &&
            panel->workspace().projects()[0].name == "Saved directly",
            "open workspace can discard approved changes and load the selected source");
        require(panel->model().renameProject(0,"Before reload",error),"modify before reload confirmation");
        panel->updated(true); hook.expect({{"ProjectPanelReloadDirty",wxID_NO}}); command(frame,CmdWorkspaceReload);
        require(panel->dirty() && panel->workspace().projects()[0].name == "Before reload",
            "rejected reload preserves workspace changes");
        hook.expect({{"ProjectPanelReloadDirty",wxID_YES}}); command(frame,CmdWorkspaceReload);
        require(!panel->dirty() && panel->workspace().projects()[0].name == "Saved directly" && files == 5,
            "approved reload restores the existing source without a picker");
        require(panel->model().renameProject(0,"Retained after failure",error),"prepare reload failure protection");
        panel->updated(true);
        require(writeFileAtomic(source.u8string(),"<NotepadPlus><Project",error),"write invalid external workspace");
        hook.expect({{"ProjectPanelReloadDirty",wxID_YES},{"ProjectPanelOpenFailed",wxID_OK}});
        command(frame,CmdWorkspaceReload);
        require(hook.index == 2 && panel->dirty() && panel->workspace().projects()[0].name == "Retained after failure" &&
            panel->source() == source.u8string(),"invalid reload preserves source and dirty model");
        fs::remove(source);
        hook.expect({{"ProjectPanelReloadDirty",wxID_YES},{"ProjectPanelReloadError",wxID_OK}});
        command(frame,CmdWorkspaceReload);
        require(hook.index == 2 && panel->dirty() && panel->workspace().projects()[0].name == "Retained after failure",
            "missing reload source gives the original error and preserves the model");
        destination = root/"missing-parent"/"failed.xml"; hook.expect({{"ProjectPanelSaveError",wxID_OK}});
        command(frame,CmdWorkspaceSaveAs); hook.Unregister();
        require(hook.index==1 && panel->dirty() && panel->source() == source.u8string() && !fs::exists(destination),
            "failed workspace save-as preserves source and modification state");
        frame.SaveWindowSettings();
        {
            MainFrame restored((root/"state").u8string()); restored.timer_.Stop();
            require(restored.projectPanels_[1]->source() == source.u8string() && restored.projectPanels_[1]->dirty() &&
                restored.projectPanels_[1]->workspace().projects()[0].name == "Retained after failure" &&
                restored.projectPanels_[0]->workspace().projects().empty() && restored.projectPanels_[2]->workspace().projects().empty(),
                "cached workspace restoration preserves the real source and unsaved state in the correct panel");
        }
        {
            wxFileConfig legacy({}, {},wxString::FromUTF8(frame.WindowSettingsPath()),{},wxCONFIG_USE_LOCAL_FILE);
            legacy.Write("projectSource1",wxString::FromUTF8(copy.u8string())); legacy.DeleteEntry("projectDirty1");
            require(legacy.Flush(),"prepare legacy workspace cache metadata without a dirty flag");
        }
        {
            MainFrame migrated((root/"state").u8string()); migrated.timer_.Stop();
            require(migrated.projectPanels_[1]->source() == copy.u8string() && migrated.projectPanels_[1]->dirty() &&
                migrated.projectPanels_[1]->workspace().projects()[0].name == "Retained after failure",
                "legacy cached modifications are detected by comparing the actual user XML");
        }
        require(loaded.load(copy.u8string(),error) && loaded.save(frame.ProjectSettingsPath(1),error),
            "prepare unchanged legacy cache matching its actual source");
        {
            MainFrame migrated((root/"state").u8string()); migrated.timer_.Stop();
            require(migrated.projectPanels_[1]->source() == copy.u8string() && !migrated.projectPanels_[1]->dirty() &&
                migrated.projectPanels_[1]->workspace().projects()[0].name == "Pending copy",
                "legacy unchanged cache restores its user source without inventing modifications");
        }
        require(!fs::exists(source),"internal workspace checkpoint never publishes unsaved changes to the user XML");
        require(frame.app_.setSettings(originalSettings),"restore utility settings after workspace verification");
        frame.fileDialogHandler_ = {}; panel->newWorkspace();
    }
    const auto beforeProjectKeyboard=frame.app_.activeDocument();
    command(frame,CmdFocusProjectPanel3);
    runProjectTreeInteractionTests(*frame.projectPanels_[2],root,[&](int id) { command(frame,id); },
        [&](const std::string &path) {
            const auto documents=frame.app_.documents();
            return std::any_of(documents.begin(),documents.end(),[&](const auto &doc) {
                std::error_code error;
                return !doc.path.empty() && fs::equivalent(fs::u8path(doc.path),fs::u8path(path),error) && !error;
            });
        });
    frame.SelectDocument(beforeProjectKeyboard);
    runProjectTreeDragTests(*frame.projectPanels_[2],root);
    runProjectTreeStateTests(*frame.projectPanels_[2],root);
    require(nppCommandId(50005) == CmdMacroStart,"original toggle-recording shortcut maps to the shared macro state machine");
    const auto toggleRecording = [&](EditorBridge *view) {
        wxKeyEvent key(wxEVT_KEY_DOWN); key.m_keyCode = 'R'; key.SetControlDown(true); key.SetShiftDown(true);
        view->GetEventHandler()->ProcessEvent(key); wxTheApp->ProcessPendingEvents();
    };
    auto *ordinaryMacroView = frame.docs_.at(frame.app_.activeDocument())->primary();
    toggleRecording(ordinaryMacroView);
    require(frame.app_.macroRecording(),"original Ctrl+Shift+R starts recording in the real ordinary control");
    ordinaryMacroView->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("recorded"));
    toggleRecording(ordinaryMacroView);
    require(!frame.app_.macroRecording() && frame.app_.recordedMacro().size() == 1 &&
        frame.app_.recordedMacro()[0].text == "recorded",
        "the same ordinary key stops recording and retains exactly the inserted action");
    ordinaryMacroView->send(SCI_UNDO);
    ordinaryMacroView->send(SCI_SETSAVEPOINT);
    CharacterPanel *characters = nullptr; ClipboardHistoryPanel *history = nullptr; wxButton *restore = nullptr;
    std::function<void(wxWindow *)> find = [&](wxWindow *parent) {
        for (auto *child : parent->GetChildren()) {
            if (auto *panel = dynamic_cast<CharacterPanel *>(child)) characters = panel;
            if (auto *panel = dynamic_cast<ClipboardHistoryPanel *>(child)) history = panel;
            if (auto *button = dynamic_cast<wxButton *>(child); button && button->GetLabel() == "恢复完整界面") restore = button;
            find(child);
        }
    };
    find(&frame);
    require(characters && history && restore,"actual utility docks and clickable restore entry exist");
    for (const auto &pair : {std::pair<int,int>{42051,CmdCharacterPanel},{42052,CmdClipboardHistory},
        {44011,CmdDistractionFree},{44020,CmdIndentGuides},{44041,CmdWrapSymbols},{41024,CmdCloseUnchanged},
        {41026,CmdCloseButPinned},{42102,CmdReadOnlyAll},{42103,CmdClearReadOnlyAll}})
        require(nppCommandId(pair.first) == pair.second,"original utility command is importable");
    command(frame,CmdCharacterPanel);
    require(frame.GetMenuBar()->IsChecked(CmdCharacterPanel) && characters->IsShown() &&
        characters->table()->GetNumberRows() == 256 && characters->table()->GetNumberCols() == 6,"character menu shows complete table");
    require(characters->table()->GetCellValue(0,2) == "NULL" && characters->table()->GetCellValue(127,2) == "DEL" &&
        characters->table()->GetCellValue(128,3) == "&euro;" && characters->table()->GetCellValue(45,4) == "&#8722;" &&
        characters->table()->GetCellValue(255,5) == "&#xff;","control labels and original HTML mappings are rendered");
    const int ordinary = frame.app_.activeDocument();
    frame.send(ordinary,SCI_SETTEXT,0,reinterpret_cast<intptr_t>("abc"));
    frame.send(ordinary,SCI_SETSEL,1,2);
    wxGridEvent doubleClick(characters->table()->GetId(),wxEVT_GRID_CELL_LEFT_DCLICK,characters->table(),128,3);
    characters->table()->GetEventHandler()->ProcessEvent(doubleClick);
    require(frame.app_.activeText() == "a&euro;c","doubleclick inserts selected representation and replaces selection");
    frame.send(ordinary,SCI_UNDO,0,0);
    frame.send(ordinary,SCI_SETSEL,1,2); characters->table()->SetGridCursor(0,0);
    wxKeyEvent enter(wxEVT_KEY_DOWN); enter.m_keyCode = WXK_RETURN;
    characters->table()->GetEventHandler()->ProcessEvent(enter);
    require(frame.app_.activeText() == std::string("a\0c",3),"Enter inserts NUL byte rather than control label");
    frame.send(ordinary,SCI_SETSEL,0,3); command(frame,CmdCopy);
    command(frame,CmdClipboardHistory); history->capture();
    if (history->entries().empty() || history->entries().front() != std::string("a\0c",3)) {
        std::fprintf(stderr,"[utility-parity] binary history entries=%zu first bytes=%zu\n",history->entries().size(),
            history->entries().empty() ? 0 : history->entries().front().size());
    }
    require(!history->entries().empty() && history->entries().front() == std::string("a\0c",3),
        "system clipboard private format preserves binary historical payload");
    frame.send(ordinary,SCI_UNDO,0,0);
    const std::string longText = std::string(17000,'x')+"中文尾部";
    auto external = [&](const std::string &text) {
        require(wxTheClipboard->Open(),"external clipboard opens");
        wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(text)));
        wxTheClipboard->Close(); history->capture();
    };
    external(longText); external("second"); external(longText);
    if (history->entries().size() < 2 || history->entries().front() != longText || history->entries()[1] != "second")
        for (const auto &entry : history->entries()) std::fprintf(stderr,"[utility-parity] history bytes=%zu prefix=%s\n",
            entry.size(),entry.substr(0,12).c_str());
    require(history->entries().size() >= 2 && history->entries().front() == longText && history->entries()[1] == "second" &&
        std::count(history->entries().begin(),history->entries().end(),longText) == 1,"history retains full payload and promotes duplicates");
    command(frame,CmdClipboardHistory); external("closed panel still tracks");
    require(history->entries().front() == "closed panel still tracks","closing dock retains tracking");
    external(longText);
    frame.send(ordinary,SCI_SETSEL,0,3); history->insertRow(0);
    require(frame.app_.activeText() == longText,"history insertion uses complete payload beyond display preview");
    command(frame,CmdUndo); frame.send(ordinary,SCI_SETSAVEPOINT,0,0);
    const auto binaryEntry = std::find(history->entries().begin(),history->entries().end(),std::string("a\0c",3));
    require(binaryEntry != history->entries().end(),"binary clipboard entry remains after subsequent text updates");
    const int binaryRow = static_cast<int>(binaryEntry-history->entries().begin());
    frame.send(ordinary,SCI_SETSEL,0,3); history->insertRow(binaryRow);
    require(frame.app_.activeText() == std::string("a\0c",3),"binary history inserts full counted payload in ordinary editor");
    command(frame,CmdUndo); frame.send(ordinary,SCI_SETSAVEPOINT,0,0);
    const auto diskPath = root/"paged.txt"; { std::ofstream out(diskPath); out << "paged text\n"; }
    PagedSession state; state.path = diskPath.u8string(); state.encoding = "UTF-8"; state.selected = true;
    frame.restorePagedSessions({state}); auto *disk = frame.diskDocs_.begin()->second;
    await([&] { return !disk->busy(); });
    disk->setSelection(0,5); characters->insertCell(128,2); await([&] { return !disk->busy(); });
    std::string bytes,error;
    require(disk->document()->read(0,7,bytes,error) && bytes == "€ tex","character panel inserts into active paged document");
    command(frame,CmdUndo); await([&] { return !disk->busy(); });
    disk->setSelection(0,5); history->insertRow(0); await([&] { return !disk->busy(); });
    require(disk->document()->read(0,longText.size(),bytes,error) && bytes == longText,"history inserts full payload into paged document");
    command(frame,CmdUndo); await([&] { return !disk->busy(); });
    disk->setSelection(0,5); await([&] { return !disk->busy(); });
    history->insertRow(binaryRow); await([&] { return !disk->busy(); });
    require(disk->document()->read(0,3,bytes,error) && bytes == std::string("a\0c",3),
        "binary history inserts NUL payload in paged editor");
    command(frame,CmdUndo); await([&] { return !disk->busy(); });
    command(frame,CmdSave); await([&] { return !disk->busy() && !disk->hasUnsavedChanges(); });
    toggleRecording(disk->editor());
    require(frame.app_.macroRecording(),"original Ctrl+Shift+R also starts shared recording in the real paged control");
    disk->editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("paged recorded"));
    toggleRecording(disk->editor());
    require(!frame.app_.macroRecording() && frame.app_.recordedMacro().size() == 1 &&
        frame.app_.recordedMacro()[0].text == "paged recorded",
        "the same paged key stops shared recording without recording its own control action");
    command(frame,CmdUndo); await([&] { return !disk->busy(); });
    command(frame,CmdSave); await([&] { return !disk->busy() && !disk->hasUnsavedChanges(); });
    command(frame,CmdIndentGuides); command(frame,CmdWrapSymbols);
    require(frame.send(ordinary,SCI_GETINDENTATIONGUIDES,0,0) == SC_IV_LOOKFORWARD &&
        disk->editor()->send(SCI_GETINDENTATIONGUIDES) == SC_IV_LOOKBOTH &&
        disk->views()->secondary()->send(SCI_GETWRAPVISUALFLAGS) == SC_WRAPVISUALFLAG_END,
        "global view flags retain original C++ and plain-text indentation modes across ordinary and paged projections");
    command(frame,CmdReadOnlyAll);
    require(frame.send(ordinary,SCI_GETREADONLY,0,0) && disk->editor()->send(SCI_GETREADONLY),"bulk readonly reaches both document types");
    command(frame,CmdClearReadOnlyAll);
    require(!frame.send(ordinary,SCI_GETREADONLY,0,0) && !disk->editor()->send(SCI_GETREADONLY),"bulk clear restores editability");
    command(frame,CmdCloneOtherView); await([&] { return !disk->busy(); });
    command(frame,CmdClipboardHistory); command(frame,CmdProjectPanel1);
    auto *splitter = dynamic_cast<wxSplitterWindow *>(frame.tabGroup(0)->GetParent()->GetParent());
    require(splitter && splitter->IsSplit(),"dual view is ready before distraction");
    const int sash = splitter->GetSashPosition(),left = disk->editor()->send(SCI_GETMARGINLEFT);
    command(frame,CmdDistractionFree);
    require(frame.IsFullScreen() && restore->IsShown() && !splitter->IsSplit() &&
        !characters->IsShown() && !history->IsShown() && disk->editor()->send(SCI_GETMARGINLEFT) > left,
        "distraction hides other group and docks and centers active text");
    wxCommandEvent click(wxEVT_BUTTON,restore->GetId()); restore->GetEventHandler()->ProcessEvent(click);
    require(!frame.IsFullScreen() && !restore->IsShown() && splitter->IsSplit() &&
        characters->IsShown() && history->IsShown() && splitter->GetSashPosition() == sash &&
        disk->editor()->send(SCI_GETMARGINLEFT) == left,"restore button restores exact dock, split and padding state");
    command(frame,CmdClose); await([&] { return !disk->busy(); });
    const int other = frame.app_.activeDocument();
    frame.app_.onCommand(CmdNew); const int moved = frame.app_.activeDocument(); command(frame,CmdMoveOtherView);
    command(frame,CmdSwitchView);
    command(frame,CmdCloseUnchanged);
    await([&] { return frame.diskDocs_.empty(); });
    require(frame.docs_.count(moved) && !frame.docs_.count(ordinary),"close unchanged removes only current group");
    command(frame,CmdSwitchView); command(frame,CmdPinTab);
    frame.app_.onCommand(CmdNew); command(frame,CmdCloseButPinned);
    require(frame.docs_.size() == 1 && frame.docs_.count(moved),"close all but pinned keeps pinned buffer across both groups");
    command(frame,CmdCloseUnchanged);
    require(!frame.docs_.count(moved) && frame.docs_.size() == 1,"original close unchanged also closes unchanged pinned buffer");
    (void)other;
    const auto settingsFile = (root/"preferences.nss").u8string(); EditorSettings loaded;
    require(saveSettings(settingsFile,frame.app_.settings()) && loadSettings(settingsFile,loaded) &&
        loaded.indentGuides && loaded.wrapSymbols,"global view preferences survive portable persistence");
}
