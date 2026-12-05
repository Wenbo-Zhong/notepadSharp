#pragma once
#include "NppImport.h"
inline void runNppImportTests(const std::filesystem::path &temp) {
    std::fprintf(stderr,"[npp-import] parse\n");
    namespace fs = std::filesystem;
    const auto root = temp/"npp-import"; fs::create_directories(root);
    const auto config = (root/"shortcuts.xml").u8string(); std::string error;
    const std::string xml = "<NotepadPlus><InternalCommands><Shortcut id=\"41006\" Ctrl=\"yes\" Alt=\"no\" Shift=\"yes\" Key=\"83\"/>"
        "</InternalCommands><ScintillaKeys><ScintKey ScintID=\"2306\" menuCmdID=\"0\" Ctrl=\"yes\" Alt=\"no\" Shift=\"no\" Key=\"75\">"
        "<NextKey Ctrl=\"no\" Alt=\"no\" Shift=\"no\" Key=\"117\"/></ScintKey></ScintillaKeys>"
        "<Macros><Macro name=\"追加\" Ctrl=\"no\" Alt=\"no\" Shift=\"no\" Key=\"118\">"
        "<Action type=\"1\" message=\"2170\" wParam=\"0\" lParam=\"0\" sParam=\"!\"/></Macro></Macros></NotepadPlus>";
    require(writeFileAtomic(config,xml,error),"create original shortcuts migration fixture");
    EditorSettings preferences;
    require(readNppConfiguration(config,preferences,error) && preferences.shortcuts[CmdSave] == "Ctrl+Shift+S" &&
        preferences.importedShortcuts.size() == 3 && preferences.importedShortcuts[1].keys.size() == 2,
        "original menu, editor keys, NextKey and macro bindings parse");
    {
        const auto path = (root/"run-dialog.xml").u8string();
        require(writeFileAtomic(path,"<NotepadPlus><InternalCommands><Shortcut id=\"49000\" Ctrl=\"no\" Alt=\"no\" Shift=\"no\" Key=\"116\"/>"
            "</InternalCommands><ScintillaContextMenu><Item MenuEntryName=\"Run\" MenuItemName=\"Run...\"/></ScintillaContextMenu>"
            "</NotepadPlus>",error),"write original Run dialog shortcut");
        auto value = preferences;
        require(readNppConfiguration(path,value,error) && value.shortcuts[CmdExternalTools] == "F5" &&
            value.contextMenu[0].command == CmdExternalTools,"original Run dialog F5 and context entry migrate");
    }
    const auto settings = (root/"settings.nsp").u8string(); EditorSettings restored;
    require(saveSettings(settings,preferences) && loadSettings(settings,restored) &&
        restored.importedShortcuts[1].keys[1] == "F6","imported multiple bindings persist");
    {
        const auto runs = (root/"run.xml").u8string();
        require(writeFileAtomic(runs,"<NotepadPlus><UserDefinedCommands>"
            "<Command name=\"打印当前行\" Ctrl=\"yes\" Alt=\"yes\" Shift=\"yes\" Key=\"81\" FolderName=\"检查\">"
            "printf &quot;$(CURRENT_LINESTR)&quot;</Command></UserDefinedCommands><ScintillaContextMenu>"
            "<Item id=\"21000\"/><Item MenuEntryName=\"Run\" MenuItemName=\"打印当前行\"/>"
            "</ScintillaContextMenu></NotepadPlus>",error),"write original Run fixture");
        ToolSettings tools; auto value = preferences;
        require(readNppConfiguration(runs,value,error,&tools) && tools.tools.size() == 1 &&
            tools.tools[0].folder == "检查" && tools.tools[0].commandLine == "printf \"$(CURRENT_LINESTR)\"" &&
            value.importedShortcuts.size() == 1 && value.importedShortcuts[0].tool == "打印当前行" &&
            value.contextMenu[0].tool == "打印当前行" && value.contextMenu[1].tool == "打印当前行",
            ("original Run command keys folders and numeric/name context references migrate: "+error).c_str());
        require(saveSettings(settings,value) && loadSettings(settings,restored) &&
            restored.importedShortcuts[0].tool == "打印当前行" && restored.contextMenu[0].tool == "打印当前行",
            "Run references persist by tool name");
        {
            const auto state = root/"run-ui-state"; fs::create_directories(state);
            require(saveToolSettings((state/"tools.nst").u8string(),tools,error),"persist original Run tools before restart");
            MainFrame frame(state.u8string()); frame.Show();
            std::vector<ProjectTreePanel *> panels;
            std::function<void(wxWindow *)> collect = [&](wxWindow *window) {
                if (auto *panel = dynamic_cast<ProjectTreePanel *>(window)) panels.push_back(panel);
                for (auto *child : window->GetChildren()) collect(child);
            };
            collect(&frame); require(panels.size() == 3,"actual main window owns three independent project panels");
            std::vector<std::vector<std::string>> expectedRoots;
            for (size_t n = 0;n < panels.size();++n) {
                const auto file = (root/("panel-"+std::to_string(n)+".txt")).u8string();
                require(writeFileAtomic(file,"panel "+std::to_string(n),error) &&
                    panels[n]->model().addProject("Panel "+std::to_string(n),error) &&
                    panels[n]->model().addFile(0,SIZE_MAX,file,error),"seed independent project panel file");
                expectedRoots.push_back({fs::weakly_canonical(fs::u8path(file)).u8string()});
            }
            require(frame.projectSearchRoots() == expectedRoots,
                "original project-search flags address complete independent panels");
            auto runSettings = frame.app_.settings();
            require(readNppConfiguration(runs,runSettings,error,&tools) &&
                frame.app_.importNppConfiguration(runs,runSettings,error),
                "apply original Run library and references in actual main window");
            auto *view = frame.docs_.at(frame.app_.activeDocument())->primary();
            view->send(SCI_SETSAVEPOINT);
            view->SetText("Run 中文"); view->send(SCI_GOTOPOS,4);
            view->send(SCI_SETSAVEPOINT);
            const auto awaitOutput = [&](const std::string &phase) {
                ToolOutputFrame *output = nullptr;
                for (auto *child : frame.GetChildren()) if (auto *tool = dynamic_cast<ToolOutputFrame *>(child)) output = tool;
                require(output != nullptr,("Run "+phase+" opens actual tool output window").c_str());
                wxNotebook *tabs = nullptr;
                for (auto *child : output->GetChildren()) if (auto *book = dynamic_cast<wxNotebook *>(child)) tabs = book;
                require(tabs && tabs->GetPageCount() == 2,"tool output window exposes stdout and stderr");
                auto *stdoutView = dynamic_cast<EditorBridge *>(tabs->GetPage(0));
                const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
                while (stdoutView->GetText() != "Run 中文" && std::chrono::steady_clock::now() < deadline) {
                    wxYield(); wxMilliSleep(2);
                }
                require(stdoutView->GetText() == "Run 中文","Run UI executes placeholder-expanded current line");
                delete output;
            };
            wxMenu *runMenu = nullptr;
            require(frame.GetMenuBar()->FindItem(CmdExternalTools,&runMenu) && runMenu,
                "actual main window has Run menu");
            wxMenu *folderMenu = nullptr;
            for (auto *item : runMenu->GetMenuItems())
                if (item->GetSubMenu() && item->GetItemLabelText() == wxString::FromUTF8(tools.tools[0].folder))
                    folderMenu = item->GetSubMenu();
            require(runMenu->FindItem(CmdValidateCommands) && folderMenu && folderMenu->GetMenuItemCount() == 1,
                "Run menu retains imported FolderName and direct execution entry");
            const auto id = folderMenu->FindItemByPosition(0)->GetId();
            wxCommandEvent click(wxEVT_MENU,id); frame.GetEventHandler()->ProcessEvent(click); awaitOutput("menu");
            wxAcceleratorEntry shortcut;
            require(shortcutEntry(runSettings.importedShortcuts[0].keys[0],id,shortcut),"resolve imported Run shortcut on this platform");
            wxKeyEvent key(wxEVT_KEY_DOWN); key.m_keyCode = shortcut.GetKeyCode();
            key.m_controlDown = (shortcut.GetFlags() & wxACCEL_CTRL) != 0;
            key.m_altDown = (shortcut.GetFlags() & wxACCEL_ALT) != 0; key.m_shiftDown = (shortcut.GetFlags() & wxACCEL_SHIFT) != 0;
#ifdef __WXOSX__
            key.m_rawControlDown = (shortcut.GetFlags() & wxACCEL_RAW_CTRL) != 0;
#endif
            view->GetEventHandler()->ProcessEvent(key); wxTheApp->ProcessPendingEvents(); awaitOutput("shortcut");
            wxMenu menu; require(view->populateContextMenu(menu) && menu.GetMenuItemCount() == 2,
                "Run tools appear in actual imported context menu");
            wxCommandEvent context(wxEVT_MENU,menu.FindItemByPosition(0)->GetId()); menu.ProcessEvent(context); awaitOutput("context");
            view->send(SCI_SETSAVEPOINT);
        }
        require(writeFileAtomic(runs,"<NotepadPlus><UserDefinedCommands><Command name=\"坏命令\" Ctrl=\"maybe\" Key=\"81\">"
            "program</Command></UserDefinedCommands></NotepadPlus>",error),"write invalid Run fixture");
        require(!readNppConfiguration(runs,value,error,&tools) && tools.tools.size() == 1 &&
            tools.tools[0].name == "打印当前行","invalid Run import keeps previous library intact");
    }
    auto commands = std::vector<ShortcutCommand>{{CmdSave,"save","Ctrl+S"},{5555,"right",""}};
    commands[1].importedIndex = 1; commands[1].retiredKeys = {"Right"};
    require(!shortcutConflicts(commands,preferences),"all imported bindings pass conflict validation");
    wxKeyEvent event(wxEVT_KEY_DOWN); event.m_keyCode = WXK_F6; int executed = 0;
    require(routeEditorShortcut(commands,preferences,event,[&](int id) { executed = id; }) && executed == 5555,
        "NextKey dispatches the same editor action");
    preferences.importedShortcuts[1].keys.clear(); event.m_keyCode = WXK_RIGHT; executed = 0;
    require(routeEditorShortcut(commands,preferences,event,[&](int id) { executed = id; }) && !executed,
        "disabled original editor key does not reach Scintilla default keymap");
    auto defaults = preferences; defaults.importedShortcuts.clear(); defaults.shortcuts.clear();
    require(!routeEditorShortcut(commands,defaults,event,[&](int id) { executed = id; }),
        "resetting imported editor keys restores Scintilla default keymap");
    const auto menuPath = (root/"contextMenu.xml").u8string();
    require(writeFileAtomic(menuPath,"<NotepadPlus><ScintillaContextMenu>"
        "<Item id=\"42016\" ItemNameAs=\"转大写\" FolderName=\"文本\"/><Item id=\"0\"/>"
        "<Item MenuEntryName=\"Edit\" MenuItemName=\"Copy\" ItemNameAs=\"复制\"/>"
        "</ScintillaContextMenu></NotepadPlus>",error),"create context-menu migration fixture");
    require(readNppConfiguration(menuPath,restored,error) && restored.customContextMenu &&
        restored.contextMenu.size() == 3 && restored.contextMenu[0].command == CmdUpperCase &&
        restored.contextMenu[2].command == CmdCopy,"original context menus retain labels, folders, separators and names");
    {
        const auto path = (root/"named-context.xml").u8string();
        require(writeFileAtomic(path,"<NotepadPlus><ScintillaContextMenu>"
            "<Item MenuEntryName=\"edit\" MenuItemName=\"sort lines by length ascending\"/>"
            "<Item MenuEntryName=\"Search\" MenuItemName=\"Remove Non-Bookmarked Lines\"/>"
            "<Item MenuEntryName=\"Encoding\" MenuItemName=\"Convert to UTF-16 LE BOM\"/>"
            "<Item MenuEntryName=\"Macro\" MenuItemName=\"Playback\"/>"
            "</ScintillaContextMenu></NotepadPlus>",error),"create nested original name fixture");
        auto named = restored;
        require(readNppConfiguration(path,named,error) && named.contextMenu.size() == 4 &&
            named.contextMenu[0].command == CmdSortLengthAsc && named.contextMenu[1].command == CmdBookmarkKeep &&
            named.contextMenu[2].command == CmdEncodingUtf16LE && named.contextMenu[3].command == CmdMacroPlay,
            "case-insensitive original names resolve nested edit, bookmark, encoding and macro entries");
    }
    {
        std::fprintf(stderr,"[npp-import] main-window\n");
        MainFrame frame((root/"ui-state").u8string()); frame.Show();
        auto candidate = frame.app_.settings();
        // Retire conflicting existing defaults before importing a deliberately different Save binding.
        candidate.shortcuts[CmdSaveAll] = ""; candidate.shortcuts[CmdSaveAs] = "";
        require(readNppConfiguration(config,candidate,error) && frame.app_.importNppConfiguration(config,candidate,error),
            ("apply original shortcuts and macros in real main window: "+error).c_str());
        std::fprintf(stderr,"[npp-import] keys\n");
        auto *view = frame.docs_.at(frame.app_.activeDocument())->primary();
        view->SetText("abc"); view->send(SCI_GOTOPOS,0);
        wxKeyEvent key(wxEVT_KEY_DOWN); key.m_keyCode = WXK_F6; view->GetEventHandler()->ProcessEvent(key);
        wxTheApp->ProcessPendingEvents();
        require(view->send(SCI_GETCURRENTPOS) == 1,"real ordinary control executes imported NextKey");
        key.m_keyCode = WXK_F7; view->GetEventHandler()->ProcessEvent(key); wxTheApp->ProcessPendingEvents();
        require(view->GetText() == "a!bc","real imported macro key executes its migrated library");
        require(readNppConfiguration(menuPath,candidate,error) && frame.app_.importNppConfiguration(menuPath,candidate,error),
            "apply context menu in main window");
        std::fprintf(stderr,"[npp-import] context\n");
        view->send(SCI_SETSEL,0,1); wxMenu menu;
        require(view->populateContextMenu(menu) && menu.GetMenuItemCount() == 3 &&
            menu.FindItemByPosition(0)->GetSubMenu(),"real ordinary context menu has imported folder");
        auto *folder = menu.FindItemByPosition(0)->GetSubMenu();
        wxCommandEvent click(wxEVT_MENU,folder->FindItemByPosition(0)->GetId()); folder->ProcessEvent(click);
        require(view->GetText() == "A!bc","imported context menu executes the actual command");
        view->send(SCI_SETSAVEPOINT);
        const auto pagedPath = (root/"paged-ui.txt").u8string();
        require(writeFileAtomic(pagedPath,"abc\n",error),"create real paged key fixture");
        PagedSession paged; paged.path = pagedPath; paged.encoding = "UTF-8"; paged.selected = true;
        frame.restorePagedSessions({paged});
        auto *disk = frame.diskDocs_.begin()->second;
        auto await = [&] {
            const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
            do {
                wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents(); disk->poll();
                if (!disk->busy()) return;
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            } while (std::chrono::steady_clock::now() < deadline);
            require(false,"paged imported operation completes");
        };
        await(); disk->setSelection(0,0); await();
        auto *pagedView = disk->editor();
        key.m_keyCode = WXK_F6; pagedView->GetEventHandler()->ProcessEvent(key); wxTheApp->ProcessPendingEvents();
        require(pagedView->send(SCI_GETCURRENTPOS) == 1,"real paged control executes imported NextKey");
        key.m_keyCode = WXK_F7; pagedView->GetEventHandler()->ProcessEvent(key); wxTheApp->ProcessPendingEvents(); await();
        require(pagedView->GetText() == "a!bc\n","real paged macro shortcut executes migrated library");
        disk->setSelection(0,1); await();
        wxMenu pagedMenu;
        require(pagedView->populateContextMenu(pagedMenu) && pagedMenu.FindItemByPosition(0)->GetSubMenu(),
            "paged context menu retains migrated folders");
        auto *pagedFolder = pagedMenu.FindItemByPosition(0)->GetSubMenu();
        wxCommandEvent pagedClick(wxEVT_MENU,pagedFolder->FindItemByPosition(0)->GetId());
        pagedFolder->ProcessEvent(pagedClick); await();
        std::string changed;
        require(disk->document()->read(0,5,changed,error) && changed == "A!bc\n",
            "real paged context command changes the complete disk document");
        auto reset = frame.app_.settings(); reset.shortcuts.clear(); reset.importedShortcuts.clear();
        require(frame.app_.setSettings(reset),"reset imported shortcuts in main window");
        const auto *save = frame.GetMenuBar()->FindItem(CmdSave);
        require(save && save->GetItemLabel().AfterFirst('\t') == "Ctrl+S",
            "reset restores initial Save binding after repeated menu updates");
        pagedView->send(SCI_GOTOPOS,0); key.m_keyCode = WXK_RIGHT;
        pagedView->GetEventHandler()->ProcessEvent(key); wxTheApp->ProcessPendingEvents();
        require(pagedView->send(SCI_GETCURRENTPOS) == 1,"reset returns default arrow key to real paged editor");
        disk->detachSession(false);
    }
    std::fprintf(stderr,"[npp-import] sessions\n");
    auto retained = restored;
    require(writeFileAtomic(config,"<NotepadPlus><ScintillaKeys><ScintKey ScintID=\"2001\" menuCmdID=\"0\" Key=\"65\"/>"
        "</ScintillaKeys></NotepadPlus>",error) && !readNppConfiguration(config,restored,error) &&
        restored.contextMenu.size() == retained.contextMenu.size(),"pointer-bearing key import refuses atomically");
    const auto session = (root/"session.xml").u8string();
    const auto original = (root/"source.cpp").u8string(),backup = (root/"backup.cpp").u8string();
    require(writeFileAtomic(original,"int old;\n",error) && writeFileAtomic(backup,"int changed;\n{\n x;\n}\n",error),
        "create original and unsaved session backup");
    auto sessionXml = [&](intptr_t end) {
        return "<NotepadPlus><Session activeView=\"1\"><mainView activeIndex=\"0\"><File filename=\"source.cpp\" "
            "backupFilePath=\"backup.cpp\" lang=\"C++\" encoding=\"-1\" startPos=\"0\" endPos=\"3\" "
            "userReadOnly=\"yes\" tabPinned=\"yes\" tabColourId=\"2\"><Mark line=\"2\"/><Fold line=\"1\"/></File>"
            "</mainView><subView activeIndex=\"0\"><File filename=\"source.cpp\" backupFilePath=\"backup.cpp\" "
            "lang=\"C++\" encoding=\"-1\" startPos=\"4\" endPos=\""+std::to_string(end)+"\"/>"
            "</subView></Session></NotepadPlus>";
    };
    require(writeFileAtomic(session,sessionXml(11),error),"create original dual-view session XML");
    TestHost host; host.configPath = (root/"session-state").u8string();
    App app(host); host.observer = &app; app.start(); host.text("retained");
    require(app.importNppSession(session,true,error) && host.text() == "int changed;\n{\n x;\n}\n" &&
        app.documents()[0].modified && app.documents()[0].pinned &&
        app.documents()[0].tabColor == TabColours::palette(2) && host.sci(SCI_GETREADONLY) &&
        host.sci(SCI_MARKERNEXT,0,1) == 2,"session backup, language, readonly, pin, colour and bookmarks migrate");
    host.sci(SCI_SETREADONLY,0); host.text("retained");
    require(writeFileAtomic(session,sessionXml(9999),error) && !app.importNppSession(session,true,error) &&
        host.text() == "retained","invalid selection never replaces existing work");
    require(writeFileAtomic(session,sessionXml(11),error),"restore valid session fixture");
    std::string large = "int changed;\n{\n x;\n}\n"; large.append(700000,' ');
    require(writeFileAtomic(backup,large,error),"create disk-sized unsaved backup");
    auto small = app.settings(); small.resources.sessionMetadataMiB = 1; require(app.setSettings(small),"lower normal-session memory budget");
    require(app.importNppSession(session,true,error) && host.restoredPaged.size() == 1 &&
        host.restoredPaged[0].dual && host.restoredPaged[0].secondary &&
        host.restoredPaged[0].tabColor == TabColours::palette(2) &&
        host.restoredPaged[0].views[0].folds.size() == 1 && host.restoredPaged[0].views[1].anchor == 4,
        ("original session stages paged backup and independent main/sub views: "+error).c_str());
    const auto &state = host.restoredPaged[0];
    auto recovered = DiskDocument::recover(state.recovery,error);
    std::string bytes;
    require(recovered && recovered->read(0,20,bytes,error) && bytes == large.substr(0,20) &&
        recovered->modified() && recovered->path() == original,"paged recovery retains unsaved source identity and data");
    recovered->discard();
    {
        const auto source = (root/"typed.txt").u8string();
        require(writeFileAtomic(source,"class Example {}\n",error),"create manually typed language fixture");
        for (const auto &language : {"C","Java","C#"}) {
            require(writeFileAtomic(session,"<NotepadPlus><Session><mainView><File filename=\"typed.txt\" lang=\""+
                std::string(language)+"\"/></mainView></Session></NotepadPlus>",error) &&
                app.importNppSession(session,true,error) && app.documents().size() == 1 &&
                app.documents()[0].language == (std::string(language) == "Java" ? "java" :
                    std::string(language) == "C#" ? "csharp" : "c"),
                "original C-family session language remains explicit on unrelated file extension");
        }
    }
    {
        std::fprintf(stderr,"[npp-import] absent files\n");
        const auto path = (root/"absent-session.xml").u8string();
        const auto source = (root/"available.txt").u8string();
        require(writeFileAtomic(source,"available\n",error) &&
            writeFileAtomic(path,"<NotepadPlus><Session><mainView><File filename=\"missing-a.txt\"/>"
                "<File filename=\"available.txt\" backupFilePath=\"missing-backup.txt\"/>"
                "<File filename=\"missing-b.txt\"/></mainView></Session></NotepadPlus>",error),
            "create unavailable session entries and stale backup reference");
        TestHost h; h.configPath = (root/"absent-state").u8string();
        App a(h); h.observer = &a; a.start();
        require(a.importNppSession(path,true,error) && a.documents().size() == 1 && h.text() == "available\n" &&
            !a.documents()[0].modified && h.absentSessionQuestions == 0,
            ("absent session entries default to skipping while a stale backup falls back to the source: "+error).c_str());
        auto settings = a.settings(); settings.keepSessionAbsentFileEntries = true;
        settings.fileDetectionScope = 1; settings.fileAutoReload = true;
        require(a.setSettings(settings),"enable original absent session policy");
        h.keepAbsentSessionFiles = true;
        require(a.importNppSession(path,true,error) && a.documents().size() == 3 && h.absentSessionQuestions == 1,
            "one restore asks once for all absent entries");
        const int absent = a.documents()[0].id,otherAbsent = a.documents()[2].id;
        a.onTabChanged(absent);
        require(h.text().empty() && h.sci(SCI_GETREADONLY) && !a.documents()[0].modified &&
            a.systemReadOnly(absent),"absent placeholder is named empty clean and system readonly");
        a.setUserReadOnly(absent,false);
        require(h.sci(SCI_GETREADONLY),"user readonly toggle cannot unlock absent placeholder");
        a.onCommand(CmdSave);
        require(!fs::exists(root/"missing-a.txt"),"saving placeholder never creates or overwrites the inaccessible source");
        require(writeFileAtomic((root/"missing-a.txt").u8string(),"returned 中文\n",error),"restore absent source externally");
        a.pollFiles();
        require(h.text() == "returned 中文\n" && !h.sci(SCI_GETREADONLY) && !a.documents()[0].modified &&
            !a.systemReadOnly(absent) && h.reloadQuestions == 0,
            "returned clean placeholder loads actual source using normal automatic detection");
        a.onTabChanged(otherAbsent);
        require(h.text().empty() && h.sci(SCI_GETREADONLY) && !a.documents()[2].modified,
            "other absent entry stays empty clean readonly during repeated detection");
        h.keepAbsentSessionFiles = false;
        require(a.importNppSession(path,true,error) && a.documents().size() == 2 && h.absentSessionQuestions == 2,
            "declining a subsequent restore skips only absent entries and asks once again");
        std::string xml;
        require(readFileBounded(path,65536,xml,error) && xml.find("missing-b.txt") != std::string::npos,
            "manual session source retains declined entries");
        h.keepAbsentSessionFiles = true;
        require(a.importNppSession(path,true,error) && a.documents().size() == 3,
            "restore absent placeholder before saving it under another name");
        a.onTabChanged(a.documents()[2].id);
        h.savePath = (root/"placeholder-copy.txt").u8string(); a.onCommand(CmdSaveAs);
        require(fs::is_regular_file(fs::u8path(h.savePath)) && a.documents()[2].path == h.savePath &&
            !h.sci(SCI_GETREADONLY) && !a.systemReadOnly(a.documents()[2].id) && !fs::exists(root/"missing-b.txt"),
            "saving placeholder as a new file releases placeholder readonly without creating the old source");
        const int questions = h.absentSessionQuestions;
        require(writeFileAtomic(path,"<NotepadPlus><Session><mainView><File filename=\"missing-c.txt\" "
            "backupFilePath=\"available.txt\"/></mainView></Session></NotepadPlus>",error) &&
            a.importNppSession(path,true,error) && h.absentSessionQuestions == questions &&
            a.documents().size() == 1 && h.text() == "available\n" && a.documents()[0].modified &&
            !h.sci(SCI_GETREADONLY),"usable original backup restores real unsaved contents without an absent-file prompt");
    }
    std::fprintf(stderr,"[npp-import] finished\n");
}
