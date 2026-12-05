#pragma once
inline void runRecentFileParityTests(const std::filesystem::path &temp) {
    const auto root = temp/"recent-file-parity"; std::filesystem::create_directories(root);
    std::string error,history;
    std::vector<std::string> paths;
    for (int n = 1;n <= recentFileMaximum;++n) {
        const auto path = (root/("file-"+std::to_string(n)+".txt")).u8string();
        require(writeFileAtomic(path,std::to_string(n),error),"write recent-file fixtures");
        paths.push_back(path);
        history += "<File filename=\"file-"+std::to_string(n)+".txt\"/>";
    }
    const auto config = (root/"history.xml").u8string();
    require(writeFileAtomic(config,"<NotepadPlus><History nbMaxFile=\"30\" customLength=\"0\" inSubMenu=\"yes\">"+
        history+"</History></NotepadPlus>",error),"write original oldest-first history");
    EditorSettings settings; NppImportReport report;
    require(settings.recentFileCount == 10 && settings.recentFileLength == -1 && !settings.recentFilesInSubMenu,
        "recent history starts with original defaults");
    require(readNppConfiguration(config,settings,error,nullptr,&report) && report.history &&
        report.recentFiles.size() == 30 && report.recentFiles.front() == paths.back() &&
        report.recentFiles.back() == paths.front() && settings.recentFileCount == 30 &&
        settings.recentFileLength == 0 && settings.recentFilesInSubMenu,"original history imports settings and reverses XML order");
    const auto preferences = (root/"settings.nsp").u8string(); EditorSettings loaded;
    require(saveSettings(preferences,settings) && loadSettings(preferences,loaded) &&
        loaded.recentFileCount == 30 && loaded.recentFileLength == 0 && loaded.recentFilesInSubMenu,
        "recent-file preferences survive native persistence");
    const auto malformed = (root/"invalid.xml").u8string();
    require(writeFileAtomic(malformed,"<NotepadPlus><History nbMaxFile=\"bad\"/></NotepadPlus>",error),
        "write invalid history");
    loaded = settings;
    require(!readNppConfiguration(malformed,loaded,error) && loaded.recentFileCount == 30,
        "invalid history cannot publish partial settings");
    const auto duplicates = (root/"duplicates.xml").u8string();
    require(writeFileAtomic(duplicates,"<NotepadPlus><History nbMaxFile=\"99\" customLength=\"-5\">"
        "<File filename=\"file-1.txt\"/><File filename=\"file-2.txt\"/><File filename=\"file-1.txt\"/>"
        "</History></NotepadPlus>",error) && readNppConfiguration(duplicates,loaded,error,nullptr,&report) &&
        loaded.recentFileCount == 30 && loaded.recentFileLength == -1 && !loaded.recentFilesInSubMenu &&
        report.recentFiles == std::vector<std::string>({paths[0],paths[1]}),
        "history clamps original numeric ranges and promotes duplicate paths");
    const auto missing = (root/"missing-history.xml").u8string();
    require(writeFileAtomic(missing,"<NotepadPlus><History><File filename=\"missing.txt\"/>"
        "<File filename=\"file-1.txt\"/></History><GUIConfigs><GUIConfig name=\"CheckHistoryFiles\">yes</GUIConfig>"
        "</GUIConfigs></NotepadPlus>",error) && readNppConfiguration(missing,loaded,error,nullptr,&report) &&
        loaded.checkHistoryFiles && report.recentFiles == std::vector<std::string>({paths[0]}),
        "original history file-check preference applies after all GUI settings regardless of XML section order");
    require(writeFileAtomic(missing,"<NotepadPlus><History><File filename=\"missing.txt\"/></History>"
        "<GUIConfigs><GUIConfig name=\"CheckHistoryFiles\">no</GUIConfig></GUIConfigs></NotepadPlus>",error) &&
        readNppConfiguration(missing,loaded,error,nullptr,&report) && !loaded.checkHistoryFiles &&
        report.recentFiles == std::vector<std::string>({(root/"missing.txt").u8string()}),
        "disabled history file-check retains temporarily absent paths");
    {
        TestHost host; App app(host); host.observer = &app; app.start();
        require(app.setSettings(settings),"set recent-file count to thirty");
        for (const auto &path : paths) app.openPath(path);
        const auto recent = app.recentFiles();
        require(recent.size() == 30 && recent.front() == paths.back() && recent.back() == paths.front(),
            "actual ordinary editor retains all thirty recent files");
        host.savePath = (root/"thirty.nss").u8string(); host.openPath = host.savePath;
        app.onCommand(CmdSaveSession); app.onCommand(CmdClearRecentFiles);
        require(app.recentFiles().empty(),"clear command removes recent-file records");
        app.onCommand(CmdLoadSession);
        require(app.recentFiles() == recent,"session reader restores thirty history entries");
        auto checked = settings; checked.checkHistoryFiles = true;
        require(app.setSettings(checked),"enable recent file existence checks");
        std::filesystem::remove(std::filesystem::u8path(paths[0]));
        app.onCommand(CmdLoadSession);
        require(app.recentFiles().size() == 29 &&
            std::find(app.recentFiles().begin(),app.recentFiles().end(),paths[0]) == app.recentFiles().end(),
            "native session restoration applies configured history file existence checks");
        require(writeFileAtomic(paths[0],"1",error) && app.setSettings(settings),"restore absent history fixture");
        app.onCommand(CmdLoadSession);
        auto limited = settings; limited.recentFileCount = 5;
        require(app.setSettings(limited) && app.recentFiles().size() == 5 && app.recentFiles().back() == paths[25],
            "reducing history length immediately drops oldest entries");
        limited.recentFileCount = 0;
        require(app.setSettings(limited) && app.recentFiles().empty(),"zero history count clears existing records");
        app.openPath(paths[0]);
        require(app.recentFiles().empty(),"zero history count stops recording already-open files");
        app.onCommand(CmdLoadSession);
        require(app.recentFiles().empty(),"session restoration respects disabled history");
        require(app.setSettings(settings),"reenable history");
        app.onCommand(CmdSaveSession);
        app.openPath(paths[0]);
        require(!app.recentFiles().empty(),"reenabled history records file");
        app.onCommand(CmdLoadSession);
        require(app.recentFiles().empty(),"explicit empty session history replaces nonempty current list");
        require(app.importNppConfiguration(config,settings,error),"core configuration applies original history");
        app.onCommand(CmdOpenAllRecentFiles);
        require(app.recentFiles().size() == 30,"open-all takes stable history snapshot while files move to front");
    }
    {
        MainFrame frame((root/"ui-state").u8string()); frame.Show();
        require(frame.importNppConfiguration(config,report,error),"graphical configuration imports original history");
        wxMenuEvent open(wxEVT_MENU_OPEN,0,frame.recentMenu_); frame.OnMenuOpen(open);
        auto *last = frame.recentMenu_->FindItem(CmdRecentBase+29);
        require(last && last->GetItemLabel() == "3&0: file-1.txt" &&
            !frame.detachedRecentEntry_,
            "submenu lists the thirtieth original numbered filename");
        wxCommandEvent click(wxEVT_MENU,CmdRecentBase+29); frame.GetEventHandler()->ProcessEvent(click);
        require(frame.app_.activeText() == "1","clicking thirtieth recent file opens actual document");
        auto inlineSettings = frame.app_.settings(); inlineSettings.recentFilesInSubMenu = false;
        inlineSettings.recentFileLength = -1;
        require(frame.app_.setSettings(inlineSettings),"switch recent files into file menu");
        require(frame.recentParent_->FindItem(CmdRecentBase+20) &&
            frame.recentMenu_->GetMenuItemCount() == 0 && frame.detachedRecentEntry_,
            "inline history moves records out of submenu without duplicate entries");
        const auto expected = frame.app_.recentFiles()[20];
        const auto pagedPath = (root/"paged.txt").u8string();
        require(writeFileAtomic(pagedPath,"paged",error),"write paged active-document fixture");
        PagedSession paged; paged.path = pagedPath; paged.encoding = "UTF-8"; paged.selected = true;
        frame.restorePagedSessions({paged});
        auto *disk = frame.diskDocs_.begin()->second; awaitDiskEditorFrame(*disk);
        click.SetId(CmdRecentBase+20); frame.GetEventHandler()->ProcessEvent(click);
        require(frame.app_.recentFiles().front() == expected && !frame.ActiveDisk(),
            "twenty-first recent command bypasses selected paged document and opens correct file");
        SettingsDialog dialog(&frame,inlineSettings,{});
        auto *count = dynamic_cast<wxSpinCtrl *>(dialog.FindWindowByName("recent_file_count"));
        auto *length = dynamic_cast<wxSpinCtrl *>(dialog.FindWindowByName("recent_file_length"));
        auto *submenu = dynamic_cast<wxCheckBox *>(dialog.FindWindowByName("recent_files_submenu"));
        auto *check = dynamic_cast<wxCheckBox *>(dialog.FindWindowByName("check_history_files"));
        require(count && length && submenu && check,"actual settings dialog exposes all recent-file preferences");
        count->SetValue(7); length->SetValue(18); submenu->SetValue(true); check->SetValue(true);
        const auto result = dialog.result();
        require(result.recentFileCount == 7 && result.recentFileLength == 18 && result.recentFilesInSubMenu && result.checkHistoryFiles,
            "graphical recent preferences read the edited values");
        const auto ampersand = recentFileMenuLabel("/root/a&b.txt",9,settings);
        require(ampersand == "1&0: a&&b.txt","recent filename ampersands are escaped independently of numbered accelerators");
        require(compactRecentPath("/root/long/folders/file.txt",18) == "/root/.../file.txt" &&
            compactRecentPath("abcdefghijkl.txt",6) == "abc..." &&
            compactRecentPath("/root/file.txt",3) == "...","custom recent path lengths preserve original compaction shape");
        click.SetId(CmdClearRecentFiles); frame.GetEventHandler()->ProcessEvent(click);
        frame.OnMenuOpen(open);
        require(frame.app_.recentFiles().empty() && !frame.recentParent_->FindItem(CmdRecentBase+20),
            "clearing history removes actual inline menu rows");
        require(nppCommandId(42040) == CmdOpenAllRecentFiles && nppCommandId(42041) == CmdClearRecentFiles,
            "original open-all and clear history menu IDs resolve");
    }
}
