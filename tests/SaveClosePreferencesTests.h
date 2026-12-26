#pragma once
#include <wx/modalhook.h>

inline void runSaveClosePreferencesTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    std::fprintf(stderr,"[save-close-preferences] actual Save All cancellation\n");
    const auto root = temp/"save-close-preferences"; fs::create_directories(root);
    std::string error;
    const auto first = (root/"first.txt").u8string(),second = (root/"second.txt").u8string();
    require(writeFileAtomic(first,"first\n",error) && writeFileAtomic(second,"second\n",error),
        "write Save All source documents");
    struct Hook final : wxModalDialogHook {
        int questions = 0,closeQuestions = 0,unexpected = 0,answer = wxID_CANCEL;
        int Enter(wxDialog *dialog) override {
            if (dialog->GetTitle() == "全部保存") { ++questions; return answer; }
            if (dialog->GetTitle() == "NotepadSharp" || dialog->GetTitle() == "未保存修改") {
                ++closeQuestions; return wxID_CANCEL;
            }
            ++unexpected; return wxID_CANCEL;
        }
    } hook;
    hook.Register();
    MainFrame frame((root/"cancel-state").u8string()); frame.Show();
    auto settings = frame.app_.settings(); settings.snapshotMode = false; settings.backupMode = 0;
    require(frame.app_.setSettings(settings),"configure Save All test window");
    frame.OpenInput(first); const int firstId = frame.SelectedId();
    frame.OpenInput(second); const int secondId = frame.SelectedId();
    frame.send(firstId,SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("a"));
    frame.send(secondId,SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("b"));
    wxCommandEvent command(wxEVT_MENU,CmdSaveAll); frame.GetEventHandler()->ProcessEvent(command);
    const bool retained = frame.app_.textSnapshot(firstId) == "first\na" &&
        frame.app_.textSnapshot(secondId) == "second\nb" &&
        frame.send(firstId,SCI_GETMODIFY,0,0) && frame.send(secondId,SCI_GETMODIFY,0,0);
    std::ifstream inFirst(fs::u8path(first)),inSecond(fs::u8path(second));
    const std::string bytesFirst((std::istreambuf_iterator<char>(inFirst)),{}),
        bytesSecond((std::istreambuf_iterator<char>(inSecond)),{});
    inFirst.close(); inSecond.close();
    frame.send(firstId,SCI_SETSAVEPOINT,0,0); frame.send(secondId,SCI_SETSAVEPOINT,0,0);
    require(hook.questions == 1 && !hook.unexpected && retained &&
        bytesFirst == "first\n" && bytesSecond == "second\n",
        "cancel one global Save All confirmation leaves both files and dirty editors unchanged");

    const auto dispatch = [](MainFrame &window,Command id) {
        wxCommandEvent event(wxEVT_MENU,id); window.GetEventHandler()->ProcessEvent(event);
    };
    const auto await = [](const auto &ready) {
        const auto until = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (!ready() && std::chrono::steady_clock::now() < until) {
            wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        require(ready(),"save/close preference asynchronous operation completes");
    };
    const auto read = [](const std::string &path) {
        std::ifstream in(fs::u8path(path),std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)),{});
    };
    std::fprintf(stderr,"[save-close-preferences] current, other, clones and paged tabs\n");
    frame.send(firstId,SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("c"));
    frame.SelectDocument(firstId);
    dispatch(frame,CmdSaveAll);
    require(hook.questions == 1 && read(first) == "first\nac" && !frame.send(firstId,SCI_GETMODIFY,0,0),
        "sole current dirty document saves without confirmation");
    frame.send(firstId,SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("d"));
    frame.SelectDocument(secondId);
    dispatch(frame,CmdSaveAll);
    require(hook.questions == 2 && frame.send(firstId,SCI_GETMODIFY,0,0) && read(first) == "first\nac",
        "sole noncurrent dirty document still requires confirmation");
    frame.SelectDocument(firstId); dispatch(frame,CmdCloneOtherView);
    dispatch(frame,CmdSaveAll);
    require(hook.questions == 3 && frame.send(firstId,SCI_GETMODIFY,0,0),
        "one shared dirty buffer in both views counts as two dirty tabs");
    hook.answer = wxID_YES; dispatch(frame,CmdSaveAll);
    require(hook.questions == 4 && read(first) == "first\nacd","confirmed clone saves its shared buffer once");
    dispatch(frame,CmdClose);
    require(frame.docs_.count(firstId) && !frame.docs_.at(firstId)->externalSecondary(),
        "closing a clone retains the source without quitting");
    const auto paged = (root/"paged.txt").u8string();
    require(writeFileAtomic(paged,"paged\n",error),"write paged Save All source");
    auto *disk = frame.OpenDiskEditor(paged,false);
    await([&] { return disk && disk->document() && !disk->busy(); });
    disk->editor()->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("p"));
    await([&] { return !disk->busy() && disk->hasUnsavedChanges(); });
    frame.SelectDocument(firstId); frame.send(firstId,SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("e"));
    hook.answer = wxID_CANCEL; const int previous = hook.questions;
    dispatch(frame,CmdSaveAll);
    require(hook.questions == previous+1 && read(first) == "first\nacd" && read(paged) == "paged\n" &&
        frame.send(firstId,SCI_GETMODIFY,0,0) && disk->hasUnsavedChanges() && !frame.tabGroupBusy_,
        "one cancelled mixed confirmation preserves ordinary and paged dirty state");
    hook.answer = wxID_NO; dispatch(frame,CmdSaveAll);
    await([&] { return !frame.tabGroupBusy_ && !disk->busy(); });
    require(hook.questions == previous+2 && !frame.app_.settings().saveAllConfirm &&
        read(first) == "first\nacde" && read(paged) == "paged\np" && !disk->hasUnsavedChanges(),
        "save without asking saves both projections and retires future confirmations");
    EditorSettings persisted;
    require(loadSettings((root/"cancel-state"/"settings.nsp").u8string(),persisted) && !persisted.saveAllConfirm,
        "dialog preference change survives a settings reload");
    dispatch(frame,CmdNew); const int blankId = frame.SelectedId();
    dispatch(frame,CmdSaveAll);
    require(frame.docs_.count(blankId) && frame.app_.documentLength(blankId) == 0 && !hook.unexpected,
        "clean untitled tab never opens Save As in Save All");

    const auto config = (root/"config.xml").u8string();
    require(writeFileAtomic(config,R"XML(<NotepadPlus><GUIConfigs>
        <GUIConfig name="SaveAllConfirm">no</GUIConfig>
        <GUIConfig name="TabBar" quitOnEmpty="yes"/>
        </GUIConfigs></NotepadPlus>)XML",error),"write original save/close preferences");
    EditorSettings imported; NppImportReport report;
    require(readNppConfiguration(config,imported,error,nullptr,&report) && report.omitted.empty() &&
        !imported.saveAllConfirm && imported.quitOnEmpty,"original SaveAllConfirm and quitOnEmpty migrate");
    SettingsDialog preferences(&frame,imported,{});
    auto *saveCheck = dynamic_cast<wxCheckBox *>(preferences.FindWindowByName("save_all_confirm",&preferences));
    auto *quitCheck = dynamic_cast<wxCheckBox *>(preferences.FindWindowByName("tab_quit_on_empty",&preferences));
    require(saveCheck && quitCheck && !saveCheck->GetValue() && quitCheck->GetValue(),
        "graphical save/close controls show imported values");
    saveCheck->SetValue(true); quitCheck->SetValue(false);
    require(preferences.result().saveAllConfirm && !preferences.result().quitOnEmpty,
        "graphical save/close controls publish edited values");
    {
        TestHost h; h.configPath = (root/"core-state").u8string(); App app(h); h.observer = &app; app.start();
        auto policy = app.settings(); policy.snapshotMode = false; policy.quitOnEmpty = true;
        require(app.setSettings(policy),"set core quit-on-empty preference");
        app.openPath(first); app.openPath(second); app.onCommand(CmdClose);
        require(!h.quitRequests && app.documents().size() == 1,"closing one of two ordinary tabs retains the app");
        h.text("unsaved"); h.choice = SaveChoice::Cancel; app.onCommand(CmdClose);
        require(!h.quitRequests && app.documents().size() == 1 && app.activeText() == "unsaved",
            "cancelled last-tab close never quits or discards its edits");
        h.choice = SaveChoice::Discard; app.onCommand(CmdClose);
        require(h.quitRequests == 1 && app.documents().size() == 1 && app.activeText().empty(),
            "accepted last-tab close creates the original blank workspace and requests quit once");
        h.quitRequests = 0; app.onCommand(CmdNew); app.onCommand(CmdCloseAll);
        require(h.quitRequests == 1 && app.documents().size() == 1,"Close All requests quit after the last ordinary tab");
        policy.quitOnEmpty = false; require(app.setSettings(policy),"disable quit-on-empty");
        h.quitRequests = 0; app.onCommand(CmdClose);
        require(!h.quitRequests && app.documents().size() == 1,"disabled last-tab exit keeps a blank tab open");
        app.onCommand(CmdSaveAll);
        require(!h.savePathQuestions && !h.saveAllQuestions,"clean blank workspace requires no save dialogs");
        h.text("unnamed"); const int unnamed = app.activeDocument();
        app.openPath(second); h.text("second saved after cancelled Save As");
        app.onCommand(CmdSaveAll);
        require(h.savePathQuestions == 1 && h.saveAllQuestions == 1 &&
            read(second) == "second saved after cancelled Save As" &&
            app.textSnapshot(unnamed) == "unnamed" && h.send(unnamed,SCI_GETMODIFY,0,0),
            "cancelled individual Save As retains that document and still saves subsequent named documents");
    }
    std::fprintf(stderr,"[save-close-preferences] actual last paged tab and close cancellation\n");
    wxWeakRef<MainFrame> exitWindow(new MainFrame((root/"exit-state").u8string()));
    exitWindow->Show();
    auto exitSettings = exitWindow->app_.settings(); exitSettings.snapshotMode = false;
    exitSettings.quitOnEmpty = true; require(exitWindow->app_.setSettings(exitSettings),"enable actual last-tab quit");
    const int initialBlank = exitWindow->SelectedId();
    auto *lastDisk = exitWindow->OpenDiskEditor(paged,false);
    await([&] { return lastDisk && lastDisk->document() && !lastDisk->busy(); });
    const int lastDiskId = exitWindow->SelectedId();
    exitWindow->SelectDocument(initialBlank); dispatch(*exitWindow,CmdClose);
    require(exitWindow && exitWindow->app_.documents().empty() && exitWindow->diskDocs_.size() == 1,
        "closing the final ordinary tab retains a paged source without making a replacement blank");
    exitWindow->SelectDocument(lastDiskId);
    lastDisk->editor()->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("q"));
    await([&] { return !lastDisk->busy() && lastDisk->hasUnsavedChanges(); });
    dispatch(*exitWindow,CmdClose);
    await([&] { return exitWindow && !exitWindow->tabGroupBusy_; });
    require(exitWindow && !exitWindow->IsClosing() && lastDisk->hasUnsavedChanges() && hook.closeQuestions == 1,
        "actual paged close cancellation leaves application and unsaved source alive");
    lastDisk->save(false); await([&] { return !lastDisk->busy() && !lastDisk->hasUnsavedChanges(); });
    dispatch(*exitWindow,CmdClose);
    await([&] { return !exitWindow; });
    require(read(paged) == "paged\npq" && !hook.unexpected,"accepted final paged close exits after saved bytes are durable");

    wxWeakRef<MainFrame> mixedWindow(new MainFrame((root/"close-all-state").u8string()));
    mixedWindow->Show(); require(mixedWindow->app_.setSettings(exitSettings),"enable mixed Close All quit");
    mixedWindow->OpenInput(first); dispatch(*mixedWindow,CmdCloneOtherView);
    auto *mixedDisk = mixedWindow->OpenDiskEditor(paged,false);
    await([&] { return mixedDisk->document() && !mixedDisk->busy(); });
    dispatch(*mixedWindow,CmdCloseAll);
    await([&] { return !mixedWindow; });
    require(!hook.unexpected,"mixed ordinary clone and paged Close All exits without duplicate save confirmations");
}
