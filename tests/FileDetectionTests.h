#pragma once
#include <wx/choicdlg.h>
#include <wx/modalhook.h>
#include "FileAssociationTests.h"
#include "UpdateScheduleTests.h"
#include "SessionLargeSnapshotTests.h"
#include "VisualDecorations.h"
#ifdef _WIN32
#include "InstancePolicyTests.h"
#endif

inline void runFileDetectionTests(const std::filesystem::path &temp) {
    const auto root = temp/"file-detection"; std::filesystem::create_directories(root);
    runLargeSnapshotTests(root);
    std::string error;
    const auto first = (root/"first.txt").u8string(),second = (root/"second.txt").u8string();
    const auto write = [&](const std::string &path,const std::string &text) {
        require(writeFileAtomic(path,text,error),"write external detection fixture");
    };
    {
        const auto a = (root/"periodic-a.txt").u8string(),b = (root/"periodic-b.txt").u8string();
        write(a,"abc"); write(b,"xyz");
        TestHost host; App app(host); host.observer = &app; app.start();
        app.openPath(a); host.sci(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
        app.openPath(b); host.sci(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
        write(b,"external");
        app.onCommand(CmdNew); host.text("untitled");
        const auto selected = app.activeDocument();
        app.saveModifiedFilesOnTimer();
        std::string data;
        require(readFileBounded(a,100,data,error) && data == "abc!" &&
            readFileBounded(b,100,data,error) && data == "external" &&
            !host.savePathQuestions && !host.overwriteQuestions && app.activeDocument() == selected &&
            host.text() == "untitled","periodic save leaves external changes and untitled documents alone");
    }
    {
        struct RejectInsertion : TestHost {
            bool reject = true;
            intptr_t send(int doc,unsigned msg,uintptr_t w,intptr_t l) override {
                if (reject && msg == SCI_ADDTEXT && w) {
                    reject = false;
                    return TestHost::send(doc,SCI_SETSTATUS,SC_STATUS_BADALLOC,0);
                }
                return TestHost::send(doc,msg,w,l);
            }
        } host;
        const auto path = (root/"reject-insertion.txt").u8string();
        write(path,"previous");
        App app(host); host.observer = &app; app.start();
        app.openPath(path);
        require(!host.lastAlert.empty() && app.documents().size() == 1 && app.documents()[0].path.empty() &&
            host.text().empty() && app.recentFiles().empty(),"failed insert never binds the partial editor to the source file");
        host.lastAlert.clear();
        app.openPath(path);
        host.sci(SCI_GOTOPOS,3);
        write(path,"reloaded");
        host.reject = true;
        app.onCommand(CmdReload);
        require(!host.lastAlert.empty() && host.text() == "previous" && !app.documents()[0].modified &&
            !host.sci(SCI_GETREADONLY),"failed reload restores previous text and state even at equal size");
        host.lastAlert.clear();
        app.onCommand(CmdReload);
        require(host.text() == "reloaded" && !host.sci(SCI_CANUNDO),"successful retry clears old undo");
        std::filesystem::resize_file(std::filesystem::u8path(path),App::fullTextLimit+1);
        app.onCommand(CmdReload);
        require(host.lastAlert.find("128 MiB") != std::string::npos && host.text() == "reloaded",
            "external growth past whole-text limit cannot replace the open buffer");
    }
    {
        const std::string text = "HTTPS://abc.test/a(b)"+std::string(10000,')')+" FooBar/name";
        const auto urls = clickableUrls(text,"fooBar/");
        require(urls.size() == 2 && text.substr(urls[0].begin,urls[0].end-urls[0].begin) == "HTTPS://abc.test/a(b)" &&
            text.substr(urls[1].begin) == "FooBar/name" && clickableUrls("FooBar/name","foobar/").size() == 1,
            "long punctuation tails keep balanced URLs and custom prefixes without a colon");
    }
    {
        // A timing threshold would depend on the machine. Check the scroll
        // requests that used to force layout before the first paint instead.
        struct LayoutHost : TestHost {
            int scrolls = 0;
            intptr_t send(int doc,unsigned msg,uintptr_t w,intptr_t l) override {
                if (msg == SCI_GOTOPOS || msg == SCI_SCROLLCARET) ++scrolls;
                return TestHost::send(doc,msg,w,l);
            }
        } host;
        App app(host); host.observer = &app; app.start();
        const auto path = (root/"long-line.txt").u8string();
        std::string line;
        for (int i = 0;i < 4096;++i) line += std::string(88,'a') + "中😀\\n";
        write(path,line);
        host.scrolls = 0;
        app.openPath(path);
        app.gotoLine(1,1);
        require(!host.scrolls && host.sci(SCI_GETCURRENTPOS) == 0 && host.sci(SCI_GETLINECOUNT) == 1 &&
            host.text() == line,"opening at the origin avoids pre-paint caret scrolling without truncating text");
        app.gotoLine(1,91);
        require(host.sci(SCI_GETCURRENTPOS) == 95 && host.scrolls == 1,
            "explicit Unicode column navigation ensures visibility once");
        host.sci(SCI_SETXOFFSET,100);
        app.gotoLine(1,1);
        require(host.sci(SCI_GETXOFFSET) == 0 && host.sci(SCI_GETCURRENTPOS) == 0 && host.scrolls == 2,
            "a scrolled long line still returns to the visible origin");
        const auto threads = host.sci(SCI_GETLAYOUTTHREADS);
        require(threads >= 1 && threads <= 4,"bounded parallel layout");
        for (const auto &encoding : {"UTF-8","UTF-8 BOM","UTF-16 LE","UTF-16 BE"}) {
            std::string bytes,decoded,detected;
            require(TextEncoding::encode(line,encoding,bytes,error) &&
                TextEncoding::decode(bytes,decoded,detected,error) && decoded == line && detected == encoding,
                "long Unicode line round trips through scalar validation and encoding");
            require(!TextEncoding::encode(line+"\xf0\x80\x80\x80",encoding,bytes,error) && bytes.empty(),
                "invalid scalar after long text cannot publish partial bytes");
        }
    }
    write(first,"first original"); write(second,"second original");
    {
        TestHost host; App app(host); host.observer = &app; app.start();
        app.openPath(first); app.enableMonitoringMode();
        require(app.monitoring() && host.sci(SCI_GETREADONLY),"monitoring mode covers existing files");
        app.openPath(second);
        require(app.monitoring() && host.sci(SCI_GETREADONLY),"monitoring mode follows later opens");
    }
    const auto pagePath = (root/"paging.txt").u8string();
    write(pagePath,std::string(1024*1024+1,'a'));
    require(!needsDiskDocument(pagePath) && needsDiskDocument(pagePath,ResourceLimits::mib(1)),
        "user paging threshold may be lower than the hard ordinary editor limit");
    {
#ifdef _WIN32
        runFileAssociationTests();
        runInstancePolicyTests();
#endif
        runUpdateScheduleTests();
        std::fprintf(stderr,"[file-detection] open modes and folder drop\n");
        MainFrame frame((root/"open-modes-state").u8string(),false); frame.Show();
#ifdef _WIN32
        require(frame.MenuBar()->FindItem(CmdFileAssociations),"Windows association dialog is reachable");
#endif
        auto prefs = frame.app_.settings();
        require(!prefs.askLargeFileMode && !prefs.folderDropOpenFiles,"automatic paging and workspace defaults");
        const auto xml = (root/"other-settings.xml").u8string();
        write(xml,R"(<NotepadPlus><GUIConfigs><GUIConfig name="MISC" isFolderDroppedOpenFiles="yes" backSlashIsEscapeCharacterForSql="no"/></GUIConfigs></NotepadPlus>)");
        NppImportReport report;
        require(readNppConfiguration(xml,prefs,error,nullptr,&report) && report.omitted.empty() &&
            prefs.folderDropOpenFiles && !prefs.sqlBackslashEscapes,"import folder drops and SQL escape preference");
        prefs.resources.ordinaryOpenMiB = 1;
        prefs.askLargeFileMode = true;
        const auto config = (root/"open-modes.settings").u8string();
        EditorSettings roundTrip;
        require(saveSettings(config,prefs) && loadSettings(config,roundTrip) && roundTrip.askLargeFileMode &&
            roundTrip.folderDropOpenFiles && !roundTrip.sqlBackslashEscapes && frame.app_.setSettings(roundTrip),
            "persist and apply open modes");
        auto sql = frame.app_.syntaxForPath("test.sql");
        require(std::count(sql.properties.begin(),sql.properties.end(),
            std::make_pair(std::string("sql.backslash.escapes"),std::string("0"))) == 1,"SQL lexer sees the escape policy");
        const auto directory = root/"drop"; std::filesystem::create_directories(directory/"nested");
        write((directory/"f1.txt").u8string(),"first"); write((directory/"f2.txt").u8string(),"second");
        write((directory/"nested"/"ignored.txt").u8string(),"nested");
        wxArrayString paths; paths.Add(wxString::FromUTF8(directory.u8string()));
        require(frame.OpenDroppedFiles(paths) && frame.app_.documents().size() == 2,
            "drop opens only the immediate files in the directory");
        prefs.folderDropOpenFiles = false;
        require(frame.app_.setSettings(prefs) && frame.OpenDroppedFiles(paths) &&
            frame.workspace_->workspace().searchRoots().size() == 1 && frame.app_.documents().size() == 2,
            "workspace mode adds a root without opening files");
        struct ModeHook : wxModalDialogHook {
            int selection = -1,count = 0;
            int Enter(wxDialog *dialog) override {
                auto *choice = dynamic_cast<wxSingleChoiceDialog *>(dialog);
                if (!choice || choice->GetTitle() != "选择大文件打开方式") return wxID_CANCEL;
                ++count;
                if (selection < 0) return wxID_CANCEL;
                choice->SetSelection(selection); return wxID_OK;
            }
        } hook;
        hook.Register();
        const auto recent = frame.app_.recentFiles();
        frame.OpenInput(pagePath);
        require(hook.count == 1 && frame.app_.recentFiles() == recent && !frame.ActiveDisk() &&
            frame.app_.documents().size() == 2,"cancelling a large file never affects history or tabs");
        for (int mode : {0,1,2}) {
            hook.selection = mode;
            const auto path = (root/("mode-"+std::to_string(mode)+".txt")).u8string();
            write(path,std::string(1024*1024+1,'b'));
            frame.OpenInput(path);
            auto *disk = frame.ActiveDisk(); require(disk,"large file opens paged"); awaitDiskEditorFrame(*disk);
            require(disk->userReadOnly() == (mode == 1) && disk->binaryMode() == (mode == 2),
                "selected paged, read-only and hex modes are distinct");
            frame.OpenInput(path);
            require(frame.ActiveDisk() == disk && hook.count == mode+2,"reopening a tab bypasses the large file question");
        }
        hook.selection = 3;
        frame.OpenInput(pagePath);
        require(!frame.ActiveDisk() && frame.CurrentFilePath() == pagePath && hook.count == 5,
            "whole-file selection bypasses the custom threshold");
        const auto reopen = (root/"mode-restore.txt").u8string();
        write(reopen,std::string(1024*1024+1,'c'));
        frame.app_.openPath(reopen,false);
        require(hook.count == 5 && frame.ActiveDisk(),"recovery does not ask interactive questions");
        awaitDiskEditorFrame(*frame.ActiveDisk());
        hook.Unregister();
    }
    {
        std::fprintf(stderr,"[file-detection] startup preferences and local update schedule\n");
        const auto directory = root/"launch-state";
        const auto config = (directory/"settings.nsp").u8string();
        const auto xml = (root/"launch.xml").u8string();
        write(xml,R"XML(<NotepadPlus><GUIConfigs>
            <GUIConfig name="TrayIcon">3</GUIConfig>
            <GUIConfig name="multiInst" setting="2"/>
            <GUIConfig name="noUpdate" autoUpdateMode="1" intervalDays="-15" nextUpdateDate="20240228">yes</GUIConfig>
            </GUIConfigs></NotepadPlus>)XML");
        EditorSettings prefs;
        require(!prefs.updateMode && !prefs.trayMode && !prefs.multiInstanceMode,"launch features are opt-in");
        NppImportReport report;
        require(readNppConfiguration(xml,prefs,error,nullptr,&report) && report.omitted.empty() &&
            prefs.trayMode == 3 && prefs.multiInstanceMode == 2 && prefs.updateMode == 1 &&
            prefs.updateIntervalDays == 15 && prefs.nextUpdateDate == 20240228,
            "original noUpdate mode supersedes legacy text and imports tray and multi-instance modes");
        MainFrame frame(directory.u8string(),false); frame.Show();
        SettingsDialog dialog(&frame,prefs,{});
        auto *mode = dynamic_cast<wxChoice *>(dialog.FindWindow("update_mode"));
        auto *interval = dynamic_cast<wxSpinCtrl *>(dialog.FindWindow("update_interval_days"));
        require(mode && mode->GetSelection() == 1 && interval && interval->GetValue() == 15,
            "check interval and update mode reach preferences");
        interval->SetValue(7);
        require(dialog.result().nextUpdateDate == 0,"changing the interval clears the stale due date");
#ifdef _WIN32
        auto *windows = dynamic_cast<wxChoice *>(dialog.FindWindow("multi_instance_mode"));
        require(windows && windows->GetSelection() == 2,"multi-instance preference available on Windows");
#if wxUSE_TASKBARICON
        auto *tray = dynamic_cast<wxChoice *>(dialog.FindWindow("tray_mode"));
        require(tray && tray->GetSelection() == 3,"all tray choices are represented");
#endif
#endif
        // Inject a manifest-only transport. This test must never contact a release server.
        int calls = 0;
        bool fail = false;
        frame.updateTransport_ = [&](const std::string &url,const std::string &,uint64_t,
                                     const FileByteSink &sink,DiskDocument::Progress &,std::string &failure) {
            ++calls;
            if (fail || url != UpdateClient::Manifest) { failure = "offline"; return false; }
            const std::string sample = R"(<NotepadSharpUpdate version="0.0.0"/>)";
            return sink(sample.data(),sample.size());
        };
        require(frame.app_.setSettings(prefs),"enable scheduled manifest checks");
        frame.CheckUpdates(UpdateSchedule::Exit);
        require(!calls,"exit skips startup-only checks");
        frame.ApplyStartup(StartupOptions{});
        wxTimerEvent tick(frame.backgroundTimer_); frame.OnTimer(tick); frame.OnTimer(tick);
        EditorSettings persisted;
        require(calls == 1 && loadSettings(config,persisted) && persisted.nextUpdateDate > 20240228 &&
            persisted.multiInstanceMode == 2 && persisted.trayMode == 3 && persisted.updateMode == 1,
            "startup timer checks once, stores its next day and preserves instance options");
        frame.CheckUpdates(UpdateSchedule::Startup);
        require(calls == 1,"an early check does not fetch");
        prefs.updateMode = 2; prefs.nextUpdateDate = 0; prefs.trayMode = 0;
        require(frame.app_.setSettings(prefs),"switch to exit mode");
        frame.automaticRun_ = true; frame.CheckUpdates(UpdateSchedule::Exit);
        require(calls == 1,"headless print and export never fetch updates");
        frame.automaticRun_ = false; fail = true;
        frame.CheckUpdates(UpdateSchedule::Exit);
        require(calls == 2 && frame.app_.settings().nextUpdateDate == 0,"failed checks leave the schedule due");
        fail = false; frame.CheckUpdates(UpdateSchedule::Exit);
        require(calls == 3 && frame.app_.settings().nextUpdateDate > 0,"exit mode checks a due release");
        prefs.updateMode = 0;
        require(frame.app_.setSettings(prefs),"restore manual-only updates");
        frame.updateTransport_ = {};
    }
    EditorSettings settings;
    require(settings.fileDetectionScope == 2 && !settings.fileAutoReload && !settings.fileReloadGoEnd,
        "file detection starts with original current-files and confirmation defaults");
    for (const auto &entry : {std::pair<const char *,int>{"no",0},{"yes",2},{"auto",2},{"Update2End",2},
        {"autoUpdate2End",2},{"yesOld",1},{"autoOld",1},{"Update2EndOld",1},{"autoUpdate2EndOld",1}}) {
        const auto config = (root/"detection.xml").u8string();
        write(config,"<NotepadPlus><GUIConfigs><GUIConfig name=\"Auto-detection\">"+
            std::string(entry.first)+"</GUIConfig></GUIConfigs></NotepadPlus>");
        NppImportReport report;
        require(readNppConfiguration(config,settings,error,nullptr,&report) && report.omitted.empty() &&
            settings.fileDetectionScope == entry.second &&
            settings.fileAutoReload == (std::string(entry.first).find("auto") == 0) &&
            settings.fileReloadGoEnd == (std::string(entry.first).find("Update2End") != std::string::npos),
            "all nine original Auto-detection mode names migrate without omitted fields");
        EditorSettings restored;
        const auto path = (root/"detection.nsp").u8string();
        require(saveSettings(path,settings) && loadSettings(path,restored) &&
            restored.fileDetectionScope == settings.fileDetectionScope &&
            restored.fileAutoReload == settings.fileAutoReload && restored.fileReloadGoEnd == settings.fileReloadGoEnd,
            "detection scope and both independent options survive native persistence");
    }
    {
        TestHost host; App app(host); host.observer = &app; app.start();
        app.openPath(first); const int firstId = app.activeDocument();
        app.openPath(second); const int secondId = app.activeDocument();
        const auto modified = [&] {
            for (const auto &doc : app.documents()) if (doc.id == firstId) return doc.modified;
            return false;
        };
        write(first,"first changed outside");
        app.pollFiles();
        require(host.reloadQuestions == 0 && app.activeDocument() == secondId,
            "default detection leaves a hidden document untouched");
        app.onTabChanged(firstId); app.pollFiles();
        require(host.reloadQuestions == 1 && modified(),
            "declining external reload marks the visible editor copy unsaved");
        app.pollFiles();
        require(host.reloadQuestions == 1,"declined version is not asked about on every timer tick");
        host.sci(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("x")); host.sci(SCI_UNDO);
        require(modified(),
            "returning to the native savepoint does not erase disk-unsynchronized state");
        app.onCommand(CmdEncodingUtf16LE); app.onCommand(CmdEncodingUtf8);
        require(modified(),"changing output encoding back does not erase disk-unsynchronized state");
        host.choice = SaveChoice::Cancel;
        app.onCommand(CmdClose);
        require(app.activeDocument() == firstId,"closing an unsynchronized copy still asks to save");
        app.onCommand(CmdCloseUnchanged);
        require(app.activeDocument() == firstId,"close-unchanged retains a disk-unsynchronized copy");
    }
    {
        write(first,"first initial"); write(second,"second initial");
        TestHost host; App app(host); host.observer = &app; app.start();
        app.openPath(first); const int firstId = app.activeDocument();
        app.openPath(second); const int secondId = app.activeDocument();
        settings = app.settings(); settings.fileDetectionScope = 0; settings.fileAutoReload = true;
        require(app.setSettings(settings),"disable automatic detection");
        write(first,"off first"); write(second,"off second"); app.pollFiles();
        require(host.reloadQuestions == 0 && app.activeText() == "second initial",
            "disabled detection leaves active and background files untouched");
        settings.fileDetectionScope = 2; require(app.setSettings(settings),"enable current-file auto reload");
        host.visibleIDs = {firstId,secondId}; app.pollFiles();
        require(host.reloadQuestions == 0 && app.activeDocument() == secondId && app.activeText() == "off second" &&
            host.editors[firstId-1]->send(SCI_GETLENGTH) == 9,
            "both current visible files automatically reload without changing the active tab");
        host.text("unsaved second draft"); write(second,"external second after draft");
        app.pollFiles();
        require(host.reloadQuestions == 1 && app.activeText() == "unsaved second draft",
            "auto reload still asks before discarding dirty content");
        write(first,"another clean first");
        host.visibleIDs = {secondId}; app.pollFiles();
        require(host.editors[firstId-1]->send(SCI_GETLENGTH) == 9,
            "current-file detection ignores files outside both visible views");
        host.editors[firstId-1]->send(SCI_SETSEL,3,5);
        settings.fileDetectionScope = 1; settings.fileReloadGoEnd = true;
        require(app.setSettings(settings),"enable detection of every open file");
        app.pollFiles();
        require(host.editors[firstId-1]->send(SCI_GETLENGTH) == 9 && app.activeDocument() == secondId &&
            app.activeText() == "unsaved second draft","all-file auto reload defers hidden buffers and preserves active dirty content");
        require(host.editors[firstId-1]->send(SCI_GETANCHOR) == 3 &&
            host.editors[firstId-1]->send(SCI_GETCURRENTPOS) == 5,
            "deferred reload leaves hidden document positions untouched");
        write(first,"latest first before activation");
        app.onTabChanged(firstId);
        require(app.activeText() == "latest first before activation" &&
            host.sci(SCI_GETCURRENTPOS) == host.sci(SCI_GETLENGTH) && host.sci(SCI_GETSELECTIONEMPTY),
            "activation reloads the latest hidden version and applies the current EOF preference");
        app.onTabChanged(secondId);
        host.reloadExternal = true;
        // Same-size writes may share a timestamp on Windows. Model a later external edit.
        const auto previous = std::filesystem::last_write_time(std::filesystem::u8path(second));
        write(second,"confirmed dirty replacement");
        std::filesystem::last_write_time(std::filesystem::u8path(second),previous+std::chrono::seconds(1));
        app.pollFiles();
        require(host.reloadQuestions == 2 && app.activeText() == "confirmed dirty replacement",
            "dirty file reloads only after explicit confirmation");
        std::filesystem::remove(std::filesystem::u8path(second)); app.pollFiles();
        require(app.activeText() == "confirmed dirty replacement" && !host.lastAlert.empty(),
            "external removal preserves editor bytes");
        const int questions = host.reloadQuestions;
        app.pollFiles(); require(host.reloadQuestions == questions,"absent version does not repeat prompts");
        write(second,"recreated file"); app.pollFiles();
        require(app.activeText() == "recreated file" && host.reloadQuestions == questions+1,
            "a previously removed file is detected again when it reappears");
        settings.fileDetectionScope = 0; require(app.setSettings(settings),"disable detection before explicit following");
        app.onCommand(CmdMonitorFile);
        require(app.monitoring(),"explicit file monitoring remains available with global detection disabled");
        write(second,"recreated file\nfollowed append"); app.pollFiles();
        require(app.activeText() == "recreated file\nfollowed append" && host.reloadQuestions == questions+1,
            "explicit ordinary following remains independent of global detection");
        app.onCommand(CmdMonitorFile);
    }
    {
        std::string lines;
        for (int n = 0;n < 1000;++n) lines += "row "+std::to_string(n)+" long enough for horizontal scrolling\n";
        write(first,lines);
        TestHost host; App app(host); host.observer = &app; app.start(); app.openPath(first);
        settings = app.settings(); settings.wrap = false; settings.fileAutoReload = true;
        require(app.setSettings(settings),"enable clean reload with preserved viewport");
        wxYieldIfNeeded();
        host.sci(SCI_SETSEL,3500,3530); host.sci(SCI_SETFIRSTVISIBLELINE,70); host.sci(SCI_SETXOFFSET,12);
        const auto before = host.sessionViews(app.activeDocument());
        write(first,lines+"appended"); app.pollFiles();
        const auto after = host.sessionViews(app.activeDocument());
        require(after.views[0].selections[0].anchor == before.views[0].selections[0].anchor &&
            after.views[0].selections[0].caret == before.views[0].selections[0].caret &&
            after.views[0].firstLine == before.views[0].firstLine && after.views[0].xOffset == before.views[0].xOffset,
            "ordinary external reload preserves directional selection and both viewport axes");
        settings.fileReloadGoEnd = true; require(app.setSettings(settings),"enable post-reload EOF navigation");
        write(first,lines+"new final tail"); app.pollFiles();
        require(host.sci(SCI_GETCURRENTPOS) == host.sci(SCI_GETLENGTH) && host.sci(SCI_GETSELECTIONEMPTY),
            "go-to-end option runs after automatic reload");
    }
    {
        std::string lines;
        for (int n = 0;n < 6000;++n) lines += "paged row "+std::to_string(n)+" abcdefghijklmnop\n";
        const auto path = (root/"paged.txt").u8string(); write(path,lines);
        TestHost host; App app(host); host.observer = &app; app.start();
        wxFrame parent(nullptr,wxID_ANY,"Paged external detection",wxDefaultPosition,wxSize(1100,820)); parent.Show();
        DiskEditorFrame disk(&parent,path,(root/"paged-cache").u8string(),false,false,0,1,&app);
        disk.Show(); awaitDiskEditorFrame(disk);
        settings = app.settings(); settings.fileAutoReload = true;
        require(app.setSettings(settings),"enable paged clean auto reload");
        disk.setDual(true); awaitDiskEditorFrame(disk);
        disk.scrollTo(80); awaitDiskEditorFrame(disk); disk.setSelection(3500,3530);
        disk.activatePane(true); awaitDiskEditorFrame(disk); disk.scrollTo(3500); awaitDiskEditorFrame(disk);
        disk.setSelection(120000,120040); disk.activatePane(false); awaitDiskEditorFrame(disk);
        const auto before = disk.sessionState();
        write(path,lines+"outside append"); disk.pollExternalChanges(false);
        require(!disk.busy() && disk.document()->size() == lines.size(),
            "hidden paged document is excluded from current-file detection");
        disk.pollExternalChanges(true); awaitDiskEditorFrame(disk);
        const auto after = disk.sessionState();
        require(disk.document()->size() == lines.size()+14 && !disk.hasUnsavedChanges() && host.reloadQuestions == 0 &&
            after.secondary == before.secondary && after.dual &&
            after.views[0].anchor == before.views[0].anchor && after.views[0].caret == before.views[0].caret &&
            after.views[1].anchor == before.views[1].anchor && after.views[1].caret == before.views[1].caret &&
            after.views[0].firstLine == before.views[0].firstLine && after.views[1].firstLine == before.views[1].firstLine,
            "paged external reload preserves both pane selections, scroll positions and active pane");
        disk.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("local"));
        awaitDiskEditorFrame(disk);
        require(disk.hasUnsavedChanges(),"paged draft is dirty before external change");
        write(path,lines+"outside dirty"); disk.pollExternalChanges(true);
        require(host.reloadQuestions == 1 && disk.hasUnsavedChanges(),"paged auto reload asks before losing a page draft");
        disk.pollExternalChanges(true); require(host.reloadQuestions == 1,"paged rejected version prompts once");
        disk.dispatchCommand(CmdUndo); awaitDiskEditorFrame(disk);
        require(disk.hasUnsavedChanges(),"paged undo cannot erase disk-unsynchronized state");
        {
            const auto recoveryPath = (root/"recover-unsynchronized.txt").u8string(); write(recoveryPath,"original");
            DiskDocument::Progress progress; std::string recoveryError;
            auto source = DiskDocument::open(recoveryPath,(root/"recovery-cache").u8string(),progress,recoveryError);
            require(source && source->markUnsynchronized(recoveryError),"mark standalone paged copy unsynchronized");
            const auto manifest = source->manifest(); source->retainRecovery(); source.reset();
            auto recovered = DiskDocument::recover(manifest,recoveryError);
            require(recovered && recovered->modified(),"unsynchronized paged state is persisted in the recovery manifest");
            recovered->discard();
        }
        host.reloadExternal = true; write(path,"short replacement"); disk.pollExternalChanges(true);
        awaitDiskEditorFrame(disk);
        require(disk.document()->size() == 17 && !disk.hasUnsavedChanges() &&
            disk.selectionCaret() <= 17 && disk.page().begin < 17,
            "confirmed shortened paged replacement clamps old page and selection coordinates");
        settings.fileReloadGoEnd = true; require(app.setSettings(settings),"enable paged EOF navigation");
        write(path,"short replacement\nnew tail");
        // Explicitly target the active pane. Without a target, cloned views prefer the primary pane.
        disk.pollExternalChanges(true,disk.editor()); awaitDiskEditorFrame(disk);
        require(disk.selectionCaret() == disk.document()->size() && disk.selectionAnchor() == disk.document()->size(),
            "paged EOF option runs after both asynchronous pane restorations");
        settings.fileDetectionScope = 0; require(app.setSettings(settings),"disable paged automatic detection");
        disk.dispatchCommand(CmdMonitorFile); awaitDiskEditorFrame(disk);
        write(path,"short replacement\nnew tail\nfollowing");
        disk.pollFollowing(true); awaitDiskEditorFrame(disk);
        require(disk.following() && disk.document()->size() == 36,
            "explicit paged following remains independent of disabled global detection");
        disk.setFollowing(false);
        settings.fileDetectionScope = 2; require(app.setSettings(settings),"reenable detection after following stops");
        const auto questions = host.reloadQuestions; disk.pollExternalChanges(true);
        require(!disk.busy() && host.reloadQuestions == questions,
            "stopping paged following does not redetect changes already incorporated by the follower");
        disk.finishShutdown();
    }
    {
        std::string text;
        for (int n = 0;n < 3000;++n) text += "行 "+std::to_string(n)+" 中文 abcdefghijklmnop\n";
        std::string encoded;
        require(TextEncoding::encode(text,"UTF-16 LE",encoded,error),"encode external reload fixture");
        const auto path = (root/"encoded-paged.txt").u8string(); write(path,encoded);
        TestHost host; App app(host); host.observer = &app; app.start();
        wxFrame parent(nullptr,wxID_ANY,"Encoded external reload",wxDefaultPosition,wxSize(1100,820)); parent.Show();
        DiskEditorFrame disk(&parent,path,(root/"encoded-cache").u8string(),false,false,0,1,&app);
        disk.Show(); awaitDiskEditorFrame(disk); disk.setDual(true); awaitDiskEditorFrame(disk);
        disk.setSelection(20,40); awaitDiskEditorFrame(disk);
        disk.editor()->send(SCI_ADDSELECTION,60,50);
        disk.activatePane(true); awaitDiskEditorFrame(disk);
        disk.scrollTo(1500); awaitDiskEditorFrame(disk); disk.setSelection(88000,88040); awaitDiskEditorFrame(disk);
        const auto before = disk.sessionState();
        std::array<std::pair<uint64_t,uint64_t>,2> expected;
        DiskDocument::Progress progress;
        for (size_t n = 0;n < 2;++n) {
            require(disk.document()->utf8Position(before.views[n].anchor,expected[n].first,progress,error) &&
                disk.document()->utf8Position(before.views[n].caret,expected[n].second,progress,error),
                "derive original Scintilla UTF-8 positions from the saved encoded snapshot");
        }
        std::array<std::vector<std::pair<uint64_t,uint64_t>>,2> expectedRanges;
        for (size_t n = 0;n < 2;++n) for (const auto &range : before.views[n].selections.ranges) {
            uint64_t anchor = 0,caret = 0;
            require(disk.document()->utf8Position(range.anchor,anchor,progress,error) &&
                disk.document()->utf8Position(range.caret,caret,progress,error),"map every original multiple selection");
            expectedRanges[n].push_back({anchor,caret});
        }
        settings = app.settings(); settings.fileAutoReload = true; app.setSettings(settings);
        write(path,text); disk.pollExternalChanges(true); awaitDiskEditorFrame(disk);
        const auto after = disk.sessionState();
        require(disk.document()->encoding() == "UTF-8" && after.secondary &&
            after.views[0].anchor == expected[0].first && after.views[0].caret == expected[0].second &&
            after.views[1].anchor == expected[1].first && after.views[1].caret == expected[1].second,
            "encoding replacement preserves both views in original UTF-8 coordinates rather than old encoded byte offsets");
        for (size_t n = 0;n < 2;++n) {
            require(after.views[n].selections.ranges.size() == expectedRanges[n].size(),
                "encoding replacement retains the full multiple selection vector");
            for (size_t k = 0;k < expectedRanges[n].size();++k)
                require(after.views[n].selections.ranges[k].anchor == expectedRanges[n][k].first &&
                    after.views[n].selections.ranges[k].caret == expectedRanges[n][k].second,
                    "every directional multiple selection maps independently across the encoding change");
        }
        const auto prefixSize = [&](uint64_t position) {
            std::string prefix;
            require(TextEncoding::encode(text.substr(0,position),"UTF-32 BE",prefix,error),
                "derive new source position independently by encoding the original text prefix");
            return prefix.size();
        };
        require(TextEncoding::encode(text,"UTF-32 BE",encoded,error),"encode UTF-32 replacement");
        write(path,encoded); disk.pollExternalChanges(true); awaitDiskEditorFrame(disk);
        const auto reverse = disk.sessionState();
        require(disk.document()->encoding() == "UTF-32 BE" && reverse.secondary,
            "external replacement also detects the wider new source encoding");
        for (size_t n = 0;n < 2;++n) {
            require(reverse.views[n].anchor == prefixSize(expected[n].first) &&
                reverse.views[n].caret == prefixSize(expected[n].second),
                "UTF-8 positions map into UTF-32 source bytes including the new BOM");
            for (size_t k = 0;k < expectedRanges[n].size();++k)
                require(reverse.views[n].selections.ranges[k].anchor == prefixSize(expectedRanges[n][k].first) &&
                    reverse.views[n].selections.ranges[k].caret == prefixSize(expectedRanges[n][k].second),
                    "widening the encoding preserves all multiple selections");
        }
        settings.fileDetectionScope = 1; settings.fileReloadGoEnd = true; app.setSettings(settings);
        const auto oldSize = disk.document()->size();
        write(path,text+"hidden tail"); disk.pollExternalChanges(false);
        require(!disk.busy() && disk.document()->size() == oldSize && !disk.hasUnsavedChanges(),
            "hidden paged auto reload remains clean and defers replacing the snapshot");
        write(path,text+"latest hidden tail");
        disk.pollExternalChanges(true); awaitDiskEditorFrame(disk);
        require(disk.document()->size() == text.size()+18 &&
            disk.selectionCaret() == disk.document()->size() && disk.selectionAnchor() == disk.document()->size(),
            "paged activation reloads the latest deferred version and sends EOF to the activated view");
        const auto secondaryBefore = disk.sessionState().views[1];
        write(path,text+"visible tail"); disk.pollExternalChanges(true); awaitDiskEditorFrame(disk);
        const auto visible = disk.sessionState();
        require(visible.secondary && visible.views[0].caret == disk.document()->size() &&
            visible.views[0].anchor == disk.document()->size() &&
            visible.views[1].caret == std::min(secondaryBefore.caret,disk.document()->size()),
            "visible cloned paged reload prefers primary EOF and retains the active secondary view");
        disk.finishShutdown();
    }
    {
        write(first,"main first"); write(second,"main second");
        MainFrame frame((root/"main-state").u8string()); frame.Show(); frame.timer_.Stop();
        frame.OpenInput(first); const int firstId = frame.SelectedId();
        frame.OpenInput(second); const int secondId = frame.SelectedId();
        frame.TransferView(false);
        frame.tabs_ = frame.tabGroups_[0]; frame.SelectDocument(firstId);
        settings = frame.app_.settings(); settings.fileAutoReload = true;
        require(frame.app_.setSettings(settings),"enable auto reload in actual main window");
        const auto visible = frame.visibleDocumentIDs();
        require(visible.size() == 2 && std::find(visible.begin(),visible.end(),firstId) != visible.end() &&
            std::find(visible.begin(),visible.end(),secondId) != visible.end(),
            "actual main window reports both current tab groups");
        write(first,"reloaded first"); write(second,"reloaded second"); frame.app_.pollFiles();
        require(frame.SelectedId() == firstId && frame.app_.activeText() == "reloaded first" &&
            frame.docs_.at(secondId)->primary()->send(SCI_GETLENGTH) == 15,
            "actual dual-tab reload changes both documents without switching focus");
        frame.TransferView(true);
        auto *cloned = frame.docs_.at(firstId);
        cloned->primary()->send(SCI_SETSEL,1,3); cloned->secondary()->send(SCI_SETSEL,2,4);
        settings.fileReloadGoEnd = true; frame.app_.setSettings(settings);
        write(first,"reloaded cloned document"); frame.app_.pollFiles();
        require(frame.tabs_ == frame.tabGroups_[1] && cloned->activeView() == cloned->secondary() &&
            cloned->primary()->send(SCI_GETCURRENTPOS) == cloned->primary()->send(SCI_GETLENGTH) &&
            cloned->secondary()->send(SCI_GETANCHOR) == 2 && cloned->secondary()->send(SCI_GETCURRENTPOS) == 4,
            "original cloned reload sends EOF to the primary visible view while preserving secondary focus and selection");
        frame.CloseView(firstId);
        settings.fileReloadGoEnd = false; frame.app_.setSettings(settings);
        SettingsDialog dialog(&frame,settings,{});
        auto *scope = dynamic_cast<wxChoice *>(dialog.FindWindowByName("file_detection_scope"));
        auto *automatic = dynamic_cast<wxCheckBox *>(dialog.FindWindowByName("file_auto_reload"));
        auto *end = dynamic_cast<wxCheckBox *>(dialog.FindWindowByName("file_reload_go_end"));
        require(scope && automatic && end,"actual preferences window exposes the complete detection policy");
        scope->SetSelection(1); automatic->SetValue(false); end->SetValue(true);
        const auto result = dialog.result();
        require(result.fileDetectionScope == 1 && !result.fileAutoReload && result.fileReloadGoEnd,
            "graphical file-detection controls publish their edited values");
        const auto pagedPath = (root/"main-paged.txt").u8string(); write(pagedPath,"paged main");
        PagedSession paged; paged.path = pagedPath; paged.encoding = "UTF-8"; paged.selected = true;
        frame.restorePagedSessions({paged}); auto *disk = frame.ActiveDisk();
        require(disk,"paged source becomes active in actual main window"); awaitDiskEditorFrame(*disk);
        write(pagedPath,"paged changed by another process");
        wxTimerEvent tick(frame.timer_); frame.OnTimer(tick); awaitDiskEditorFrame(*disk);
        require(disk->document()->size() == 32 && frame.ActiveDisk() == disk && frame.app_.activeDocument() == 0,
            "actual main timer dispatches detection to visible paged document");
        settings.fileDetectionScope = 0; frame.app_.setSettings(settings);
        frame.tabs_ = frame.tabGroups_[0]; frame.SelectDocument(firstId); frame.TransferView(false);
        frame.CloseTabs(frame.GroupOrder(frame.tabGroups_[0]),0,frame.tabGroups_[0]);
        wxTheApp->ProcessPendingEvents();
        require(!frame.viewSplitter_->IsSplit() && frame.viewSplitter_->GetWindow1() == frame.tabContainers_[1],
            "fixture leaves only the secondary tab group visible");
        frame.tabs_ = frame.tabGroups_[1]; frame.SelectDocument(secondId);
        require(frame.visibleDocumentIDs() == std::vector<int>{secondId},
            "current-file detection includes a secondary-only visible group");
        settings.fileDetectionScope = 2; frame.app_.setSettings(settings);
        write(second,"secondary-only reload"); frame.app_.pollFiles();
        require(frame.SelectedId() == secondId && frame.app_.activeText() == "secondary-only reload",
            "secondary-only current document reloads through the actual main window");
        frame.app_.onCommand(CmdEncodingUtf16LE);
        require(!frame.docs_.at(secondId)->primary()->send(SCI_GETMODIFY),
            "output encoding changes do not alter the native text savepoint");
        wxUpdateUIEvent saveState(CmdSave); frame.UpdateToolbarAction(saveState);
        require(saveState.GetEnabled(),
            "save toolbar uses unsaved document state in a secondary-only group even at native text savepoint");
        frame.app_.onCommand(CmdEncodingUtf8);
        const auto documents = frame.app_.documents();
        require(std::none_of(documents.begin(),documents.end(),[](const auto &doc) { return doc.modified; }),
            "restore fixture output encoding before the main window requests close");
    }
}
