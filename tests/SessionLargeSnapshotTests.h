#pragma once

inline void runLargeSnapshotTests(const std::filesystem::path &root) {
    namespace fs = std::filesystem;
    const auto state = fs::absolute(root/"mixed-recovery");
    fs::create_directories(state);
    const auto path = (state/"large.txt").u8string();
    const auto recovery = (state/"recovery.nss").u8string();
    const auto old = (state/"legacy.nss").u8string();
    const std::string text(1024*1024+17,'a');
    std::string error,legacy,mixed;
    require(writeFileAtomic(path,text,error),"create clean large snapshot source");
    {
        TestHost host; host.configPath = state.u8string();
        App app(host); host.observer = &app; app.start();
        auto settings = app.settings();
        settings.resources.ordinaryOpenMiB = settings.resources.sessionMetadataMiB = 1;
        settings.recoveryVersions = false;
        settings.snapshotMode = settings.restoreSession = true;
        require(app.setSettings(settings),"apply small automatic checkpoint budget");
        host.text("kept draft");
        app.checkpoint();
        require(readFileBounded(recovery,1024*1024,legacy,error) &&
            legacy.rfind("NotepadSharpSession9\n",0) == 0 && writeFileAtomic(old,legacy,error),
            "ordinary recovery still uses v9");
        app.openPath(path);
        require(host.text() == text,"load large ordinary document");
        host.sci(SCI_GOTOPOS,37);
        app.checkpoint();
        require(readFileBounded(recovery,1024*1024,mixed,error) &&
            mixed.rfind("NotepadSharpSession10\n",0) == 0 && mixed.size() < 65536 &&
            mixed.find("kept draft") != std::string::npos,"mixed recovery stores only clean large file by path");

        std::string untouched;
        const auto stamp = fs::last_write_time(fs::u8path(path));
        require(writeFileAtomic(path,std::string(text.size(),'b'),error),"simulate external edit");
        fs::last_write_time(fs::u8path(path),stamp);
        host.lastAlert.clear();
        app.checkpoint();
        require(!host.lastAlert.empty() && readFileBounded(recovery,1024*1024,untouched,error) &&
            untouched == mixed,"same-size external changes cannot be treated as a clean source");
        require(writeFileAtomic(path,text,error),"restore clean large fixture");
        fs::last_write_time(fs::u8path(path),stamp);
        app.checkpoint();
        host.lastAlert.clear();
        host.sci(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
        app.checkpoint();
        require(!host.lastAlert.empty() && host.sci(SCI_GETMODIFY) &&
            readFileBounded(recovery,1024*1024,untouched,error) && untouched == mixed,
            "over-budget modified text warns and retains the previous recovery");
    }
    {
        TestHost host; host.configPath = state.u8string();
        App app(host); host.observer = &app; app.start();
        const auto docs = app.documents();
        require(docs.size() == 2 && docs[0].modified && !docs[1].modified &&
            docs[1].path == path && host.text() == text && host.sci(SCI_GETCURRENTPOS) == 37,
            "restore clean source and its caret alongside a modified draft");
        app.onTabChanged(docs[0].id);
        require(host.text() == "kept draft","automatic recovery keeps unsaved text");
        auto malformed = mixed;
        const auto marker = malformed.find(" 1\nAutoComplete ");
        require(marker != std::string::npos,"find recovery path marker");
        malformed[marker+1] = '2';
        const auto invalid = (state/"invalid.nss").u8string();
        require(writeFileAtomic(invalid,malformed,error) && !app.loadSession(invalid) &&
            host.text() == "kept draft","reject invalid recovery marker before closing existing work");
        require(app.loadSession(old) && app.documents().size() == 1 && host.text() == "kept draft",
            "restore previous v9 checkpoint");
        const auto missing = (state/"missing.nss").u8string();
        require(writeFileAtomic(missing,mixed,error) && fs::remove(fs::u8path(path)) &&
            app.loadSession(missing) && app.documents().size() == 1 && host.text() == "kept draft",
            "missing source does not discard the other recovered drafts");
    }
}
