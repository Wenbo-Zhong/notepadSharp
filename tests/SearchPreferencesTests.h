#pragma once
#include "SearchPreferences.h"
#include "SearchWindowPosition.h"
#include <wx/display.h>

inline void runSearchPreferencesTests(const std::filesystem::path &temp) {
    std::fprintf(stderr,"[search-preferences] original configuration and character thresholds\n");
    namespace fs = std::filesystem;
    const auto root = temp/"search-preferences"; fs::create_directories(root);
    std::string error;
    const auto xml = (root/"config.xml").u8string();
    require(writeFileAtomic(xml,R"XML(<NotepadPlus><GUIConfigs>
      <GUIConfig name="Searching" monospacedFontFindDlg="yes" fillFindFieldWithSelected="yes"
        fillFindFieldSelectCaret="yes" findDlgAlwaysVisible="yes" confirmReplaceInAllOpenDocs="no"
        replaceStopsWithoutFindingNext="yes" inSelectionAutocheckThreshold="3"
        fillFindWhatThreshold="3" fillDirFieldFromActiveDoc="yes" incrementalSearchBarAtTop="yes"/>
      <GUIConfig name="FinderConfig" wrappedLines="yes" purgeBeforeEverySearch="yes"
        showOnlyOneEntryPerFoundLine="no" FiF_ignoreunsavedChangesInOpenedFiles="yes"/>
    </GUIConfigs></NotepadPlus>)XML",error),"write all original search preference attributes");
    EditorSettings settings; NppImportReport report;
    require(readNppConfiguration(xml,settings,error,nullptr,&report) && report.omitted.empty() &&
        report.preferences == 14 && settings.monospacedFind && settings.findAlwaysVisible &&
        !settings.confirmReplaceAllOpen && settings.inSelectionThreshold == 3 && settings.fillFindThreshold == 3 &&
        settings.fillDirectoryFromActive && settings.finderWrap && settings.finderPurge &&
        !settings.finderOneEntryPerLine && settings.folderPreferDisk,
        "all original Searching and FinderConfig attributes migrate without omission");
    const auto persisted = (root/"settings.nsp").u8string(); EditorSettings restored;
    require(saveSettings(persisted,settings) && loadSettings(persisted,restored) &&
        restored.monospacedFind && restored.findAlwaysVisible && !restored.confirmReplaceAllOpen &&
        restored.fillFindThreshold == 3 && restored.inSelectionThreshold == 3 && restored.folderPreferDisk &&
        restored.finderWrap && restored.finderPurge && !restored.finderOneEntryPerLine,
        "new search behavior and thresholds survive native settings restart");
    settings.inSelectionThreshold = 1025;
    require(!validateSettings(settings),"selection threshold rejects values above original maximum");
    settings.inSelectionThreshold = 0; settings.fillFindThreshold = 16384;
    require(!validateSettings(settings),"find-fill threshold rejects values above original field length");
    require(writeFileAtomic(xml,R"XML(<NotepadPlus><GUIConfigs><GUIConfig name="Searching"
        monospacedFontFindDlg="no" inSelectionAutocheckThreshold="1025"/></GUIConfigs></NotepadPlus>)XML",error),
        "write invalid search preference after valid first attribute");
    const auto before = restored;
    require(!readNppConfiguration(xml,restored,error) && restored.monospacedFind == before.monospacedFind &&
        restored.inSelectionThreshold == before.inSelectionThreshold,
        "invalid original threshold rejects the complete import atomically");
    struct SearchHost : TestHost {
        FindRequest seed;
        int confirmations = 0;
        int folderAdoptions = 0;
        int externalSaveQuestions = 0;
        std::string summary;
        bool acceptReplace = false;
        bool acceptExternalSave = false;
        std::vector<SearchResult> found;
        bool showFindDialog(const FindRequest &value,bool,const std::function<void(const FindRequest &)> &) override {
            seed = value; return true;
        }
        bool confirmReplaceAllOpen() override { ++confirmations; return acceptReplace; }
        bool presentSearchResults(const std::string &message,const std::vector<SearchResult> &rows,bool) override {
            summary = message; found = rows; return true;
        }
        bool askOverwriteExternal(const std::string &) override {
            ++externalSaveQuestions; return acceptExternalSave;
        }
        bool applyFolderSnapshots(std::vector<FolderReplacement> &,size_t &,std::string &,bool = false) override {
            ++folderAdoptions; return true;
        }
    };
    {
        SearchHost host; App app(host); host.observer = &app; app.start();
        auto preferences = app.settings(); preferences.fillFindThreshold = preferences.inSelectionThreshold = 3;
        preferences.fillFindSelection = preferences.fillFindCaret = true; app.setSettings(preferences);
        host.text(u8"中😀é tail");
        FindRequest query; query.find = "retained"; query.action = FindAction::Count; query.cancelled = false;
        app.performFind(query);
        host.sci(SCI_SETSEL,0,std::string(u8"中😀é").size()); app.onCommand(CmdFind);
        require(host.seed.find == u8"中😀é" && host.seed.inSelection && host.seed.selectionAvailable,
            "Unicode and emoji thresholds count three characters rather than nine UTF-8 bytes");
        preferences.fillFindThreshold = 2; preferences.inSelectionThreshold = 4; app.setSettings(preferences);
        app.onCommand(CmdFind);
        require(host.seed.find == "retained" && !host.seed.inSelection,
            "oversized automatic text preserves prior pattern and larger scope threshold remains unchecked");
        preferences.fillFindThreshold = 3; preferences.inSelectionThreshold = 0; app.setSettings(preferences);
        auto seed = query; seed.inSelection = true;
        seed = nativeFindDialogSeed(seed,preferences,[&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); });
        require(seed.inSelection,"zero threshold keeps manually chosen selection scope");
        host.text("a\nb"); host.sci(SCI_SETSEL,0,3); app.onCommand(CmdFind);
        require(host.seed.find == "a\nb","multiline selection fills the original find field");
        host.text("token tail"); host.sci(SCI_SETSEL,2,2);
        preferences.fillFindThreshold = 8; app.setSettings(preferences); app.onCommand(CmdFind);
        require(host.seed.find == "token" && host.sci(SCI_GETSELECTIONSTART) == 0 &&
            host.sci(SCI_GETSELECTIONEND) == 5,"caret option expands the actual word selection before filling");
        preferences.fillFindSelection = false; app.setSettings(preferences);
        host.sci(SCI_SETSEL,8,8); app.onCommand(CmdFind);
        require(host.seed.find == "retained" && host.sci(SCI_GETSELECTIONEMPTY),
            "fill-selection master switch disables caret expansion too");
        preferences.inSelectionThreshold = 1; app.setSettings(preferences);
        host.sci(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
        host.sci(SCI_SETRECTANGULARSELECTIONANCHOR,0); host.sci(SCI_SETRECTANGULARSELECTIONCARET,5);
        app.onCommand(CmdFind);
        require(!host.seed.inSelection && !host.seed.selectionAvailable,
            "rectangle cannot automatically enable ordinary selection search");
        preferences.fillFindSelection = true; preferences.fillFindThreshold = 32; app.setSettings(preferences);
        host.text("abcde\n12345");
        host.sci(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
        host.sci(SCI_SETRECTANGULARSELECTIONANCHOR,1); host.sci(SCI_SETRECTANGULARSELECTIONCARET,9);
        const auto selectedLength = host.sci(SCI_GETSELTEXT,0,0);
        std::string selected(size_t(selectedLength)+1,'\0');
        host.sci(SCI_GETSELTEXT,0,reinterpret_cast<intptr_t>(selected.data()));
        selected.resize(size_t(selectedLength));
        if (!selected.empty() && selected.back() == '\0') selected.pop_back();
        app.onCommand(CmdFind);
        require(host.seed.find == selected && host.seed.find != "bcde\n123" &&
            !host.seed.selectionAvailable,"rectangular find text follows original selected pieces, not its enclosing range");
    }
    {
        std::fprintf(stderr,"[search-preferences] cancellation and disk-content source policy\n");
        SearchHost host; App app(host); host.observer = &app; app.start();
        const auto first = (root/"first.txt").u8string(),second = (root/"second.txt").u8string();
        require(writeFileAtomic(first,"foo",error) && writeFileAtomic(second,"foo",error),"write replace confirmation sources");
        app.openPath(first); const int firstId = app.activeDocument();
        app.openPath(second); const int secondId = app.activeDocument();
        const auto text = [&](int id) {
            const auto size = host.send(id,SCI_GETLENGTH,0,0);
            std::string value(size_t(size)+1,'\0');
            host.send(id,SCI_GETTEXT,value.size(),reinterpret_cast<intptr_t>(value.data()));
            value.resize(size_t(size)); return value;
        };
        FindRequest request; request.find = "foo"; request.replace = "bar";
        request.action = FindAction::ReplaceAllOpen; request.cancelled = false;
        app.performFind(request);
        require(host.confirmations == 1 && text(firstId) == "foo" && text(secondId) == "foo",
            "cancel all-document replace leaves every editor untouched");
        auto preferences = app.settings(); preferences.confirmReplaceAllOpen = false; app.setSettings(preferences);
        app.performFind(request);
        require(host.confirmations == 1 && text(firstId) == "bar" && text(secondId) == "bar",
            "disabled confirmation replaces all documents without opening a prompt");
        host.text("unsaved");
        preferences.folderPreferDisk = true; app.setSettings(preferences);
        FolderRequest folder; folder.root = second; folder.include = "*"; folder.exclude.clear();
        folder.query = request; folder.query.find = "foo"; folder.query.action = FindAction::FindFiles;
        folder.cancelled = false;
        app.beginFolderSearch(folder); app.waitBackground();
        require(host.found.size() == 1 && host.text() == "unsaved",
            "disk-content search finds saved bytes while preserving unsaved editor text");
        preferences.folderPreferDisk = false; app.setSettings(preferences);
        app.beginFolderSearch(folder); app.waitBackground();
        require(host.found.empty(),"open-buffer source policy searches the unsaved content");
        preferences.folderPreferDisk = true; app.setSettings(preferences);
        folder.replacement = true; folder.query.replace = "baz";
        const auto savedBytes = [&] {
            std::ifstream input(fs::u8path(second),std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>());
        };
        host.sci(SCI_SETSEL,5,2);
        const auto undoAvailable = host.sci(SCI_CANUNDO);
        app.beginFolderSearch(folder); app.waitBackground();
        // The policy belongs to this preview even when settings change later.
        preferences.folderPreferDisk = false; app.setSettings(preferences);
        app.applyFolderReplacement({0}); app.waitBackground();
        require(savedBytes() == "baz" && host.text() == "unsaved" &&
            host.sci(SCI_GETANCHOR) == 5 && host.sci(SCI_GETCURRENTPOS) == 2 &&
            host.sci(SCI_CANUNDO) == undoAvailable && host.folderAdoptions == 0 &&
            host.summary.find("失败：0") != std::string::npos,
            "disk-first preview writes saved bytes and preserves dirty editor, selection, undo and paged adoption");
        folder.query.find = "baz"; folder.query.replace = "next";
        preferences.folderPreferDisk = true; app.setSettings(preferences);
        app.beginFolderSearch(folder); app.waitBackground();
        app.setGlobalReadOnly(false,true); host.lastAlert.clear();
        app.applyFolderReplacement({0});
        require(savedBytes() == "baz" && !host.lastAlert.empty(),
            "instance save prohibition blocks disk-first replacement before publication");
        app.setGlobalReadOnly(false,false);
        app.applyFolderReplacement({0}); app.waitBackground();
        require(savedBytes() == "next" && host.text() == "unsaved",
            "blocked preview remains usable after explicitly removing save prohibition");
        folder.query.find = "next"; folder.query.replace = "last";
        app.beginFolderSearch(folder); app.waitBackground();
        require(writeFileAtomic(second,"external",error),"change disk file after disk-first preview");
        app.applyFolderReplacement({0}); app.waitBackground();
        require(savedBytes() == "external" && host.text() == "unsaved" &&
            host.summary.find("失败：1") != std::string::npos,
            "disk-first publication rejects changed source bytes without altering disk or editor");
        // The reverse setting change must not turn an open-buffer preview into
        // a disk-only operation: it still operates on the captured dirty text.
        app.onCommand(CmdClearReadOnlyAll);
        preferences.folderPreferDisk = false; app.setSettings(preferences);
        folder.query.find = "unsaved"; folder.query.replace = "edited";
        app.beginFolderSearch(folder); app.waitBackground();
        preferences.folderPreferDisk = true; app.setSettings(preferences);
        host.acceptExternalSave = true;
        app.applyFolderReplacement({0}); app.waitBackground();
        require(host.text() == "edited" && savedBytes() == "edited" && host.folderAdoptions == 1 &&
            host.externalSaveQuestions == 1 && !host.sci(SCI_GETMODIFY),
            "open-buffer preview retains source policy, confirms external overwrite and immediately saves its result");
        app.onTabChanged(firstId); host.sci(SCI_UNDO); app.onTabChanged(secondId);
        host.text("foo"); host.sci(SCI_SETSAVEPOINT);
    }
    {
        std::fprintf(stderr,"[search-preferences] actual mixed ordinary, encoded paged and closed folder saves\n");
        const auto directory = root/"mixed-folder"; fs::create_directories(directory);
        const auto ordinary = (directory/"ordinary.txt").u8string();
        const auto paged = (directory/"paged.txt").u8string();
        const auto closed = (directory/"closed.txt").u8string();
        std::string raw;
        require(TextEncoding::encode("saved foo","UTF-16 LE",raw,error) &&
            writeFileAtomic(ordinary,"saved foo",error) && writeFileAtomic(paged,raw,error) &&
            writeFileAtomic(closed,"closed foo",error),"write actual mixed folder replacement sources");
        MainFrame frame((root/"mixed-state").u8string(),false); frame.Show();
        auto preferences = frame.app_.settings(); preferences.folderPreferDisk = false;
        preferences.fileDetectionScope = 0; frame.app_.setSettings(preferences);
        frame.OpenInput(ordinary); const int ordinaryId = frame.SelectedId();
        frame.send(ordinaryId,SCI_SETTARGETRANGE,0,5);
        frame.send(ordinaryId,SCI_REPLACETARGET,5,reinterpret_cast<intptr_t>("draft"));
        auto *disk = frame.OpenDiskEditor(paged,false); awaitDiskEditorFrame(*disk);
        disk->editor()->send(SCI_SETTARGETRANGE,0,5);
        disk->editor()->send(SCI_REPLACETARGET,5,reinterpret_cast<intptr_t>("draft"));
        FolderRequest request; request.root = directory.u8string(); request.include = "*.txt"; request.exclude.clear();
        request.query.find = "foo"; request.query.replace = "bar";
        request.query.cancelled = request.cancelled = false; request.replacement = true;
        frame.app_.beginFolderSearch(request); frame.app_.waitBackground();
        // Apply the source policy captured by this preview, even after changing the preference.
        preferences.folderPreferDisk = true; frame.app_.setSettings(preferences);
        frame.app_.applyFolderReplacement({0,1,2}); frame.app_.waitBackground(); awaitDiskEditorFrame(*disk);
        const auto bytes = [&](const std::string &path) {
            std::ifstream input(fs::u8path(path),std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>());
        };
        require(TextEncoding::encode("draft bar","UTF-16 LE",raw,error) &&
            bytes(ordinary) == "draft bar" && bytes(paged) == raw && bytes(closed) == "closed bar" &&
            !frame.send(ordinaryId,SCI_GETMODIFY,0,0) && !disk->hasUnsavedChanges(),
            "default folder replacement immediately saves normal and encoded paged drafts plus closed files");
        frame.send(ordinaryId,SCI_UNDO,0,0); disk->dispatchCommand(CmdUndo); awaitDiskEditorFrame(*disk);
        require(frame.send(ordinaryId,SCI_GETMODIFY,0,0) && disk->hasUnsavedChanges() &&
            disk->page().text == "draft foo" && bytes(ordinary) == "draft bar" && bytes(paged) == raw,
            "saved folder replacement remains undoable and undo changes editors without rewriting saved files");
        const auto version = disk->document()->version();
        const auto undo = disk->document()->undoCount();
        disk->setSelection(2,7); awaitDiskEditorFrame(*disk);
        const auto selection = disk->selectionRange();
        request.query.find = "bar"; request.query.replace = "disk";
        frame.app_.beginFolderSearch(request); frame.app_.waitBackground();
        preferences.folderPreferDisk = false; frame.app_.setSettings(preferences);
        frame.app_.applyFolderReplacement({0,1,2}); frame.app_.waitBackground(); awaitDiskEditorFrame(*disk);
        require(TextEncoding::encode("draft disk","UTF-16 LE",raw,error) &&
            bytes(ordinary) == "draft disk" && bytes(paged) == raw && bytes(closed) == "closed disk" &&
            disk->page().text == "draft foo" && disk->document()->version() == version &&
            disk->document()->undoCount() == undo && disk->selectionRange().begin == selection.begin &&
            disk->selectionRange().end == selection.end && frame.send(ordinaryId,SCI_GETMODIFY,0,0),
            "disk-first preview updates all saved sources while retaining dirty ordinary and paged state and selections");
        frame.send(ordinaryId,SCI_SETSAVEPOINT,0,0);
    }
    {
        std::fprintf(stderr,"[search-preferences] paged rectangular selected pieces\n");
        SearchHost host; App app(host); host.observer = &app; app.start();
        auto preferences = app.settings(); preferences.fillFindThreshold = 32;
        preferences.fillFindSelection = true; app.setSettings(preferences);
        const auto path = (root/"rectangle.txt").u8string();
        require(writeFileAtomic(path,"abcde\n12345",error),"write rectangular paged find source");
        DiskEditorFrame disk(host.parent,path,(root/"rectangle-pages").u8string(),false,false,0,1,&app);
        disk.Show(); awaitDiskEditorFrame(disk);
        host.text("abcde\n12345");
        host.sci(SCI_SETEOLMODE,disk.editor()->send(SCI_GETEOLMODE));
        const auto select = [](const auto &send) {
            send(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE,0);
            send(SCI_SETRECTANGULARSELECTIONANCHOR,1,0);
            send(SCI_SETRECTANGULARSELECTIONCARET,9,0);
        };
        select([&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); });
        select([&](unsigned m,uintptr_t w,intptr_t l) { return disk.editor()->send(m,w,l); });
        const auto length = host.sci(SCI_GETSELTEXT,0,0);
        std::string expected(size_t(length)+1,'\0');
        host.sci(SCI_GETSELTEXT,0,reinterpret_cast<intptr_t>(expected.data()));
        expected.resize(size_t(length));
        if (!expected.empty() && expected.back() == '\0') expected.pop_back();
        bool prepared = false; FindRequest seed;
        disk.prepareSearchSeed([&](const FindRequest &value) { prepared = true; seed = value; });
        awaitDiskEditorFrame(disk);
        if (!prepared || seed.find != expected || seed.selectionAvailable || disk.hasUnsavedChanges())
            std::fprintf(stderr,"[search-preferences-rectangle] prepared=%d available=%d modified=%d mode=%lld selections=%lld expected=[%s] actual=[%s]\n",
                prepared,seed.selectionAvailable,disk.hasUnsavedChanges(),
                static_cast<long long>(disk.editor()->send(SCI_GETSELECTIONMODE)),
                static_cast<long long>(disk.editor()->send(SCI_GETSELECTIONS)),expected.c_str(),seed.find.c_str());
        require(prepared && seed.find == expected && !seed.selectionAvailable &&
            !disk.hasUnsavedChanges(),"paged find copies actual rectangular pieces without clipboard or document changes");
    }
    {
        std::fprintf(stderr,"[search-preferences] transfers, compact layout and active directory\n");
        const auto state = root/"search-layout";
        fs::create_directories(state);
        const auto active = state/fs::u8path("内容 😀.txt");
        require(writeFileAtomic(active.u8string(),"sample",error),"create active search document");
        const auto press = [](SearchFrame &frame,const char *name) {
            auto *button = dynamic_cast<wxButton *>(frame.FindWindow(name));
            require(button && button->IsShown() && button->IsEnabled(),"locate visible search shortcut");
            wxCommandEvent event(wxEVT_BUTTON,button->GetId());
            event.SetEventObject(button);
            button->GetEventHandler()->ProcessEvent(event);
        };
        {
            SearchFrame frame(nullptr);
            frame.ConfigureHistory(state.u8string(),true);
            auto *find = dynamic_cast<wxComboBox *>(frame.FindWindow("search_find"));
            auto *replacement = dynamic_cast<wxComboBox *>(frame.FindWindow("search_replace"));
            auto *folder = dynamic_cast<wxComboBox *>(frame.FindWindow("search_directory"));
            auto *syntax = dynamic_cast<wxChoice *>(frame.FindWindow("search_syntax"));
            require(find && replacement && folder && syntax,"typed search controls present");
            FindRequest seed; seed.find = "中文😀"; seed.replace = R"(\1$2)"; seed.regex = true;
            int actions = 0;
            frame.ShowFor(seed,true,[&](const FindRequest &) { ++actions; });
            press(frame,"search_swap");
            require(find->GetValue() == wxString::FromUTF8(seed.replace) &&
                replacement->GetValue() == wxString::FromUTF8(seed.find),"swap preserves exact Unicode and escapes");
            press(frame,"search_copy_to_find");
            require(find->GetValue() == wxString::FromUTF8(seed.find) && find->GetValue() == replacement->GetValue(),
                "copy replacement to find");
            replacement->ChangeValue("");
            press(frame,"search_copy_to_find");
            require(find->GetValue() == wxString::FromUTF8(seed.find),"empty source cannot erase copied input");
            press(frame,"search_swap");
            require(find->GetValue().empty() && replacement->GetValue() == wxString::FromUTF8(seed.find),
                "swap permits empty replacement");
            find->ChangeValue("new");
            press(frame,"search_copy_to_replace");
            require(replacement->GetValue() == "new" && actions == 0 && frame.history().find.empty(),
                "transfer changes fields without executing or adding history");
            const int fullHeight = frame.GetClientSize().y;
            press(frame,"search_compact");
            require(!syntax->IsShown() && syntax->GetSelection() == 2 && !frame.FindWindow(8)->IsShown() &&
                frame.FindWindow(7)->IsShown() && frame.GetClientSize().y < fullHeight &&
                find->GetValue() == "new" && replacement->GetValue() == "new",
                "compact replacement keeps current mode and inputs and fits visible actions");
            frame.ShowFor(seed,false,{});
            require(!replacement->IsShown() && !frame.FindWindow("search_swap")->IsShown() &&
                frame.FindWindow(3)->IsShown() && !frame.FindWindow(4)->IsShown(),"compact find shows only relevant actions");
            std::string activePath = active.u8string();
            frame.ConfigureActiveDocumentPath([&] { return activePath; });
            frame.ShowFolder(seed,false,false);
            folder->ChangeValue("manual");
            press(frame,"search_directory_from_document");
            require(folder->GetValue() == wxString::FromUTF8(fs::absolute(state).u8string()),
                "explicit folder action works without automatic directory fill");
            activePath.clear(); folder->ChangeValue("manual");
            press(frame,"search_directory_from_document");
            require(folder->GetValue()=="manual","unnamed document leaves search root untouched");
            frame.Hide();
        }
        {
            SearchFrame readOnly(nullptr);
            readOnly.ConfigureHistory(state.u8string(),false);
            require(!readOnly.FindWindow("search_syntax")->IsShown(),"compact mode restored on restart");
            press(readOnly,"search_compact");
            require(readOnly.FindWindow("search_syntax")->IsShown(),"read-only instance can expand locally");
        }
        {
            SearchFrame restarted(nullptr);
            restarted.ConfigureHistory(state.u8string(),true);
            require(!restarted.FindWindow("search_syntax")->IsShown(),"read-only toggle did not persist");
            press(restarted,"search_compact");
            SearchFrame expanded(nullptr);
            expanded.ConfigureHistory(state.u8string(),false);
            require(expanded.FindWindow("search_syntax")->IsShown(),"expanded mode also persists");
        }
    }
    {
        std::fprintf(stderr,"[search-preferences] FindWindowPosition and search field keys\n");
        using namespace SearchWindowPosition;
        const std::vector<wxRect> screens{{0,40,1600,900},{-1280,0,1280,800}};
        const wxSize minimum(700,300);
        require(viewable(fromEdges(-1200,50,-300,660),minimum,32,screens) == wxRect(-1200,50,900,300),
            "negative monitor coordinates and width survive while current content determines height");
        require(viewable(fromEdges(-3000,200,-2200,500),minimum,32,screens) == wxRect(-1040,250,800,300),
            "disconnected display uses the nearest work area");
        require(viewable(fromEdges(250,20,1050,400),minimum,32,screens) == wxRect(400,340,800,300),
            "title hidden behind the top taskbar is recentered");
        require(viewable(fromEdges(-90,100,120,400),minimum,32,screens).width == minimum.x &&
            viewable(fromEdges(7000,0,14000,400),minimum,32,screens) == wxRect(0,340,1600,300),
            "width is bounded by the current controls and work area");
        require(fromEdges(INT32_MIN,0,INT32_MAX,200).IsEmpty() && fromEdges(5,30,4,120).IsEmpty() &&
            fromEdges(0,0,0,0).IsEmpty(),"reject overflowing, reversed and default window rectangles");
        const auto state = root/"find-position";
        fs::create_directories(state);
        const auto imported = (state/"config.xml").u8string();
        require(writeFileAtomic(imported,R"XML(<NotepadPlus><GUIConfigs>
            <GUIConfig name="FindWindowPosition" left="-40000" top="0" right="-39000" bottom="610" isLessModeOn="yes"/>
        </GUIConfigs></NotepadPlus>)XML",error),"create original find window configuration");
        EditorSettings prefs;
        require(readNppConfiguration(imported,prefs,error) && prefs.findWindowImported && prefs.findWindowLessMode &&
            prefs.findWindowLeft == -40000 && prefs.findWindowRight == -39000 && prefs.findWindowBottom == 610,
            "import original signed find window coordinates and compact mode");
        const auto layoutPath = (state/"search-layout.ini").u8string();
        std::string persistedLayout;
        wxRect saved;
        {
            SearchFrame frame(nullptr);
            frame.ConfigureLanguage(prefs); frame.ConfigureHistory(state.u8string(),true);
            FindRequest query; query.find = "needle";
            std::vector<FindAction> actions;
            frame.ShowFor(query,true,[&](const FindRequest &q) { actions.push_back(q.action); });
            require(!frame.FindWindow("search_syntax")->IsShown() &&
                wxDisplay::GetFromWindow(&frame) != wxNOT_FOUND,"imported off-screen window reappears in compact mode");
            auto *field = dynamic_cast<wxComboBox *>(frame.FindWindow("search_find"));
            require(field,"find history combo box");
            auto key = [&](int code,bool shift = false) {
                wxKeyEvent event(wxEVT_CHAR_HOOK); event.m_keyCode = code; event.SetShiftDown(shift);
                event.SetEventObject(field); field->GetEventHandler()->ProcessEvent(event);
            };
            key(WXK_RETURN); key(WXK_NUMPAD_ENTER,true);
            require(actions == std::vector<FindAction>{FindAction::Next,FindAction::Previous} &&
                frame.history().directionDown,"Enter and Shift+Enter use opposite directions without changing preferences");
            auto h = frame.history(); h.find = {"first","second","third"}; frame.SetHistory(h);
            field->SetSelection(1);
            wxCommandEvent opened(wxEVT_COMBOBOX_DROPDOWN,field->GetId());
            opened.SetEventObject(field); field->GetEventHandler()->ProcessEvent(opened);
            key(WXK_DELETE);
            require(frame.history().find == std::vector<std::string>{"first","third"} && field->GetCount() == 2 &&
                field->GetValue() == "third" && actions.size() == 2,"Delete removes only the highlighted dropdown entry");
            wxCommandEvent closed(wxEVT_COMBOBOX_CLOSEUP,field->GetId());
            closed.SetEventObject(field); field->GetEventHandler()->ProcessEvent(closed);
            h = frame.history(); h.syntax = 2; h.regexBackward = false; frame.SetHistory(h);
            key(WXK_RETURN,true);
            require(actions.size() == 2,"Shift+Enter respects reverse regular expression restrictions");
            const auto area = wxDisplay(&frame).GetClientArea();
            frame.Move(area.GetPosition()+wxPoint(15,12)); saved = frame.GetRect(); frame.Hide();
            require(readFileBounded(layoutPath,128,persistedLayout,error),"closing search saves local layout");
        }
        {
            SearchFrame reopened(nullptr);
            reopened.ConfigureLanguage(prefs); reopened.ConfigureHistory(state.u8string(),false);
            require(reopened.history().find == std::vector<std::string>{"first","third"},
                "single history deletion persists on restart");
            reopened.ShowFor(FindRequest{},true,{});
#ifdef __WXMSW__
            require(reopened.GetPosition() == saved.GetPosition() && reopened.GetSize().x == saved.width,
                "local position and width take priority over the imported preset on restart");
#endif
            reopened.Move(saved.GetPosition()+wxPoint(10,10)); reopened.Hide();
            std::string unchanged;
            require(readFileBounded(layoutPath,128,unchanged,error) && unchanged == persistedLayout,
                "read-only process leaves saved position untouched");
        }
    }
    {
        std::fprintf(stderr,"[search-preferences] real search controls and result grouping\n");
        SearchFrame frame(nullptr);
        auto *field = dynamic_cast<wxComboBox *>(frame.FindWindowByName("search_find",&frame));
        auto *selection = dynamic_cast<wxCheckBox *>(frame.FindWindowByName("search_selection",&frame));
        auto *directory = dynamic_cast<wxComboBox *>(frame.FindWindowByName("search_directory",&frame));
        require(field && selection && directory,"search preferences use actual editable controls");
        const wxFont original = field->GetFont();
        auto preferences = EditorSettings{}; preferences.monospacedFind = true;
        frame.ConfigureLanguage(preferences);
        // MSW maps TELETYPE to FF_MODERN. Verify the actual pitch selected by the OS.
        require(field->GetFont().IsFixedWidth(),"monospaced find font reaches the real input field");
        preferences.monospacedFind = false; frame.ConfigureLanguage(preferences);
        require(field->GetFont() == original,"turning off monospaced find restores the original native input font");
        std::string activeDirectory = "/tmp/one";
        frame.ConfigureFolders([] { return std::vector<WorkspaceProject>{}; },[](const FolderRequest &) {},
            [&] { return activeDirectory; });
        FindRequest seed; seed.find = "same"; seed.cancelled = false;
        frame.ShowFor(seed,false,{});
        directory->SetValue("/tmp/manual"); activeDirectory = "/tmp/two";
        seed.inSelection = true; frame.ShowFor(seed,false,{});
        require(directory->GetValue() == "/tmp/manual" && selection->GetValue(),
            "reopening same search refreshes selection scope while preserving a manually chosen directory");
        preferences.fillDirectoryFromActive = true; frame.ConfigureLanguage(preferences); frame.ShowFor(seed,false,{});
        require(directory->GetValue() == "/tmp/two","active-file directory preference updates the existing search field");
        preferences.inSelectionThreshold = 0; frame.ConfigureLanguage(preferences);
        selection->SetValue(true); seed.selectionSeed = true; seed.inSelection = false;
        frame.ShowFor(seed,false,{});
        require(selection->GetValue(),"zero threshold preserves a manual scope checkbox even before any action was run");
        seed.selectionAvailable = false; frame.ShowFor(seed,false,{});
        require(!selection->IsEnabled(),"page visibility does not reenable selection search without a valid range");
        preferences.inSelectionThreshold = 3; frame.ConfigureLanguage(preferences);
        std::function<void(const FindRequest &)> finishSelection;
        frame.ConfigureSelectionRefresh([&](const std::function<void(const FindRequest &)> &finish) {
            finishSelection = finish;
        });
        int performed = 0;
        frame.SetDocumentAction([&](const FindRequest &) { ++performed; });
        wxActivateEvent activated(wxEVT_ACTIVATE,true,frame.GetId());
        frame.GetEventHandler()->ProcessEvent(activated);
        wxCommandEvent count(wxEVT_BUTTON,3); frame.GetEventHandler()->ProcessEvent(count);
        require(performed == 0 && bool(finishSelection),"activation delays scoped actions until current selection is known");
        seed.selectionAvailable = true; seed.inSelection = false; finishSelection(seed);
        require(selection->IsEnabled() && !selection->GetValue() && field->GetValue() == "same",
            "activation updates selection scope without changing the user's find text");
        frame.GetEventHandler()->ProcessEvent(count);
        require(performed == 1,"scoped action runs after completed activation review");
        frame.Hide();
        wxFrame parent(nullptr,wxID_ANY,"Search result preference acceptance"); parent.Show();
        SearchResultsPanel results(&parent,[](const SearchResult &) {},[](const std::vector<size_t> &) {},[] {},[] {});
        std::vector<SearchResult> rows(3);
        for (size_t n = 0;n < rows.size();++n) {
            rows[n].path = "same.txt"; rows[n].line = 1; rows[n].snippet = "foo foo foo";
            rows[n].snippetMatchBegin = 4*n; rows[n].snippetMatchEnd = 4*n+3;
        }
        results.setResults("搜索：foo",rows,false);
        require(results.matchLineCount() == 1 && results.visibleCount() == 3,"default result preference merges one source line");
        rows.back().snippetSourceBegin = 10000;
        results.clearHistory();
        results.setResults("搜索：far",rows,false);
        require(results.matchLineCount() == 2 && results.visibleCount() == 3,
            "distant snippets from one long line remain independently visible");
        preferences.finderOneEntryPerLine = false; preferences.finderWrap = true; results.setSettings(preferences);
        require(results.matchLineCount() == 3 && results.visibleCount() == 3 &&
            results.resultControl()->SendMsg(SCI_GETWRAPMODE) == SC_WRAP_WORD,
            "independent result entries and wrapping preserve all three matches");
        preferences.finderPurge = true; results.setSettings(preferences); results.setResults("搜索：next",rows,false);
        require(results.batchCount() == 1,"purge preference removes prior batches before new results");
    }
    {
        std::fprintf(stderr,"[search-preferences] shared ordinary and paged search window\n");
        const auto file = (root/"paged.txt").u8string();
        require(writeFileAtomic(file,u8"中😀é\nfoo\n"+std::string(100000,'x'),error),"write remote paged threshold fixture");
        MainFrame frame((root/"main-state").u8string(),false); frame.Show();
        auto preferences = frame.app_.settings(); preferences.fillFindThreshold = preferences.inSelectionThreshold = 3;
        preferences.fillFindCaret = true; preferences.findAlwaysVisible = true; frame.app_.setSettings(preferences);
        const auto ordinary = (root/"ordinary.txt").u8string();
        require(writeFileAtomic(ordinary,"foo",error),"write ordinary shared-search source");
        frame.OpenInput(ordinary); const auto ordinaryId = frame.SelectedId();
        const auto originalCaret = frame.send(ordinaryId,SCI_GETCURRENTPOS,0,0);
        FindRequest initial; initial.find = "foo"; initial.cancelled = false;
        frame.showFindDialog(initial,false,{});
        auto *disk = frame.OpenDiskEditor(file,false); awaitDiskEditorFrame(*disk);
        auto *input = dynamic_cast<wxComboBox *>(frame.search_->FindWindowByName("search_find",frame.search_));
        input->SetValue("foo");
        wxCommandEvent next(wxEVT_BUTTON,1); frame.search_->GetEventHandler()->ProcessEvent(next);
        awaitDiskEditorFrame(*disk);
        require(disk->selectionRange().begin == std::string(u8"中😀é\n").size() &&
            frame.send(ordinaryId,SCI_GETCURRENTPOS,0,0) == originalCaret,
            "existing ordinary search window follows the active paged document without reopening");
        disk->setSelection(0,std::string(u8"中😀é").size());
        awaitDiskEditorFrame(*disk);
        require(disk->selectionRange().begin == 0 && disk->selectionRange().end == std::string(u8"中😀é").size(),
            "paged selection finishes loading its source page before invoking Ctrl-F");
        wxCommandEvent find(wxEVT_MENU,CmdFind); frame.GetEventHandler()->ProcessEvent(find);
        awaitDiskEditorFrame(*disk); wxYieldIfNeeded();
        auto *field = dynamic_cast<wxComboBox *>(frame.search_->FindWindowByName("search_find",frame.search_));
        auto *selection = dynamic_cast<wxCheckBox *>(frame.search_->FindWindowByName("search_selection",frame.search_));
        require(frame.search_->IsShown() && field && field->GetValue() == u8"中😀é" &&
            selection && selection->GetValue(),"paged Ctrl-F opens shared translated search with scalar thresholds");
        disk->selectAll();
        awaitDiskEditorFrame(*disk);
        frame.GetEventHandler()->ProcessEvent(find); awaitDiskEditorFrame(*disk); wxYieldIfNeeded();
        require(field->GetValue() == u8"中😀é" && selection->GetValue() &&
            disk->editor()->send(SCI_GETLENGTH) <= DiskDocument::PageBytes,
            "huge paged selection preserves previous pattern, enables scope, and keeps bounded projection");
        struct CancelReplace : wxModalDialogHook {
            int count = 0;
            int Enter(wxDialog *dialog) override {
                if (dynamic_cast<wxMessageDialog *>(dialog)) { ++count; return wxID_CANCEL; }
                return wxID_NONE;
            }
        } cancel;
        cancel.Register();
        field->SetValue("foo");
        auto *replacement = dynamic_cast<wxComboBox *>(frame.search_->FindWindowByName("search_replace",frame.search_));
        replacement->SetValue("BAR");
        wxCommandEvent all(wxEVT_BUTTON,8); frame.search_->GetEventHandler()->ProcessEvent(all);
        cancel.Unregister();
        require(cancel.count == 1 && !disk->hasUnsavedChanges() && !frame.send(ordinaryId,SCI_GETMODIFY,0,0),
            "shared paged all-document button ignores local scope and cancellation preserves both editor types");
        frame.search_->Hide();
        SearchResult hit; hit.path = file; hit.line = 1; hit.snippet = "hit";
        frame.search_->ShowFor({},false,{});
        frame.presentSearchResults("搜索：hit",{hit},false);
        require(frame.search_->IsShown(),"always-visible preference retains shared search after nonempty results");
        preferences.findAlwaysVisible = false; frame.app_.setSettings(preferences);
        frame.presentSearchResults("搜索：none",{},false);
        require(frame.search_->IsShown(),"zero results retain shared search for correction");
        frame.presentSearchResults("搜索：hit",{hit},false);
        require(!frame.search_->IsShown(),"nonempty results hide shared search when always-visible is off");
    }
}
