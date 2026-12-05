#pragma once
#include <wx/modalhook.h>

inline void runAbsentSessionTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    std::fprintf(stderr,"[absent-session] native and actual window\n");
    const auto root = temp/"absent-session"; fs::create_directories(root);
    const auto available = (root/"available.txt").u8string();
    const auto ordinary = (root/"ordinary.txt").u8string();
    const auto paged = (root/"paged.cpp").u8string();
    const auto directory = (root/"native-state").u8string();
    std::string error;
    require(writeFileAtomic(available,"available snapshot\n",error) &&
        writeFileAtomic(ordinary,"ordinary before removal\n",error) &&
        writeFileAtomic(paged,"int removed;\n",error),"create native session sources");
    {
        TestHost h; h.configPath = directory;
        App a(h); h.observer = &a; a.start();
        auto settings = a.settings(); settings.snapshotMode = false;
        settings.keepSessionAbsentFileEntries = true; settings.fileDetectionScope = 1; settings.fileAutoReload = true;
        require(a.setSettings(settings),"persist native absent-file policy");
        a.openPath(available); a.openPath(ordinary);
        PagedSession state; state.path = paged; state.encoding = "UTF-8";
        state.dual = true; state.secondary = true; state.selected = true;
        state.tabs.present = true; state.tabs.group = 1; state.tabs.index = 0; state.tabs.cloneIndex = 1;
        state.tabs.activeGroup = 1; state.tabs.selected[0] = state.tabs.selected[1] = true;
        state.tabIndex = 2; state.pinned = true; state.tabColor = 0x2468ac;
        state.views[0].zoom = 3; state.views[1].zoom = 7;
        h.paged = {state};
        require(a.onCloseRequested(),"persist mixed ordinary and paged native session");
    }
    require(fs::remove(fs::u8path(ordinary)) && fs::remove(fs::u8path(paged)),"remove both session sources externally");
    struct DialogHook final : wxModalDialogHook {
        int questions = 0,unexpected = 0;
        int Enter(wxDialog *dialog) override {
            if (dialog->GetTitle() == "会话文件无法访问") { ++questions; return wxID_YES; }
            ++unexpected; return wxID_CANCEL;
        }
    };
    {
        DialogHook hook; hook.Register();
        MainFrame frame(directory); frame.Show();
        require(hook.questions == 1 && !hook.unexpected && frame.app_.documents().size() == 3 && frame.diskDocs_.empty(),
            "actual startup asks once and restores unavailable ordinary and paged entries as ordinary placeholders");
        int ordinaryId = 0,pagedId = 0;
        for (const auto &doc : frame.app_.documents()) {
            if (doc.path == ordinary) ordinaryId = doc.id;
            if (doc.path == paged) pagedId = doc.id;
        }
        require(ordinaryId && pagedId && frame.app_.activeDocument() == pagedId,
            "absent native paged entry retains selected source identity");
        auto *views = frame.docs_.at(pagedId);
        const auto layout = frame.sessionViews(pagedId);
        require(layout.tabs.group == 1 && layout.tabs.cloneIndex >= 0 && layout.tabs.activeGroup == 1 &&
            layout.views[0].zoom == 3 && layout.views[1].zoom == 7 &&
            views->primary()->send(SCI_GETREADONLY) && views->secondary()->send(SCI_GETREADONLY) &&
            frame.app_.systemReadOnly(pagedId),"absent paged fallback preserves both groups and independent zoom");
        for (const auto &doc : frame.app_.documents())
            require(!doc.modified,"native absent placeholders never gain an unsaved star");
        frame.app_.pollFiles();
        require(hook.questions == 1 && frame.docs_.at(ordinaryId)->send(SCI_GETREADONLY),
            "repeated absent-file detection neither asks again nor unlocks placeholder");
        require(writeFileAtomic(paged,"int returned;\n",error),"return missing paged source");
        frame.app_.pollFiles();
        require(views->primary()->GetText() == "int returned;\n" && views->secondary()->GetText() == "int returned;\n" &&
            !views->primary()->send(SCI_GETREADONLY) && !views->secondary()->send(SCI_GETREADONLY) &&
            frame.app_.activeDocument() == pagedId && hook.questions == 1,
            "returned source reloads both actual cloned views without stealing focus or repeating confirmation");
        SettingsDialog dialog(&frame,frame.app_.settings(),{});
        auto *check = dynamic_cast<wxCheckBox *>(dialog.FindWindowByName("keep_session_absent_files"));
        require(check && check->GetValue(),"graphical settings expose original absent session preference");
        check->SetValue(false);
        require(!dialog.result().keepSessionAbsentFileEntries,"graphical absent policy reads edited value");
    }
    // Use the unchanged source session to verify the marker inside a portable snapshot.
    {
        TestHost h; h.configPath = (root/"snapshot-state").u8string(); h.keepAbsentSessionFiles = true;
        App a(h); h.observer = &a; a.start();
        auto settings = a.settings(); settings.keepSessionAbsentFileEntries = true;
        require(a.setSettings(settings),"enable portable placeholder round trip");
        h.openPath = (fs::u8path(directory)/"session.nss").u8string();
        a.onCommand(CmdLoadSession);
        require(a.documents().size() == 3 && h.absentSessionQuestions == 1,
            "manual native restore retains the remaining unavailable entry");
        h.savePath = (root/"portable.nss").u8string(); a.onCommand(CmdSaveSession);
        require(fs::is_regular_file(fs::u8path(h.savePath)),"save portable session containing a placeholder");
        settings.keepSessionAbsentFileEntries = false; require(a.setSettings(settings),"disable placeholder restore");
        h.openPath = h.savePath; a.onCommand(CmdLoadSession);
        const auto restored = a.documents();
        require(restored.size() == 2 && h.absentSessionQuestions == 1 &&
            std::none_of(restored.begin(),restored.end(),[&](const auto &doc) { return doc.path == ordinary; }),
            "persisted placeholder marker prevents an empty snapshot from bypassing disabled keep policy");
        require(fs::remove(fs::u8path(available)),"remove available file after capturing its real snapshot");
        a.onCommand(CmdLoadSession);
        int availableId = 0;
        for (const auto &doc : a.documents()) if (doc.path == available) availableId = doc.id;
        a.onTabChanged(availableId);
        require(availableId && h.text() == "available snapshot\n" && !h.sci(SCI_GETREADONLY),
            "real snapshot contents remain recoverable when their source disappears and keep policy is disabled");
        require(writeFileAtomic(ordinary,"ordinary returned\n",error),"return placeholder source before portable restore");
        a.onCommand(CmdLoadSession);
        int ordinaryId = 0;
        for (const auto &doc : a.documents()) if (doc.path == ordinary) ordinaryId = doc.id;
        a.onTabChanged(ordinaryId);
        require(a.documents().size() == 3 && ordinaryId && h.text() == "ordinary returned\n" &&
            !h.sci(SCI_GETREADONLY),"returned placeholder loads source bytes instead of its empty saved snapshot");
    }
}
