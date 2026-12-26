#pragma once
#include "pugixml.hpp"
#include "NppImportTests.h"
inline void runMacroWorkflowTests(const std::filesystem::path &temp,bool includeImport) {
    if (includeImport) runNppImportTests(temp);
    std::fprintf(stderr,"[macro-workflow] original-commands\n");
    namespace fs = std::filesystem;
    const auto root = temp/"npp-macros"; fs::create_directories(root/"nested");
    fs::create_directories(root/".hidden");
    const auto xmlPath = (root/"shortcuts.xml").u8string();
    auto macro = [&](int execution,int flags,const std::string &find,const std::string &replace,
        const std::string &directory = "",const std::string &filters = "*") {
        pugi::xml_document xml;
        auto node = xml.append_child("NotepadPlus").append_child("Macros").append_child("Macro");
        node.append_attribute("name") = "原版搜索";
        auto action = [&](int message,int value,const std::string &text = "") {
            auto a = node.append_child("Action"); a.append_attribute("type") = 3;
            a.append_attribute("message") = message; a.append_attribute("wParam") = 0;
            a.append_attribute("lParam") = value; a.append_attribute("sParam") = text.c_str();
        };
        action(1700,0); action(1601,0,find); action(1602,0,replace); action(1625,0);
        action(1653,0,directory); action(1652,0,filters); action(1702,flags); action(1701,execution);
        require(xml.save_file(xmlPath.c_str()),"save real Npp search XML fixture");
        std::vector<NamedMacro> macros; std::string error;
        require(App::readMacroFile(xmlPath,macros,error),("read Npp search macro: "+error).c_str());
        std::ostringstream out; App::writeMacroSteps(out,macros[0].steps);
        std::istringstream in(out.str()); std::vector<MacroStep> steps;
        require(App::readMacroSteps(in,steps),"Npp search semantics round-trip through native file");
        return steps;
    };
    const auto commandStep = [](Command command) {
        MacroStep step; step.kind = 1; step.message = command; return step;
    };
    const auto textStep = [](const std::string &text) {
        MacroStep step; step.message = SCI_REPLACESEL; step.text = text; return step;
    };
    const auto messageStep = [](unsigned message) { MacroStep step; step.message = message; return step; };
    {
        pugi::xml_document xml;
        auto node = xml.append_child("NotepadPlus").append_child("Macros").append_child("Macro");
        node.append_attribute("name") = "原版跨文档命令";
        const std::vector<int> ids = {41001,41003,41004,41005,41009,41018,41024,41026,
            41006,41007,41014,42003,42004,10001,10002,10005,10006,44095,44096,
            50003,50004,43002,43010,44100,44101,44102,44103};
        for (int id : ids) {
            auto action = node.append_child("Action");
            action.append_attribute("type") = 2; action.append_attribute("message") = 0;
            action.append_attribute("wParam") = id; action.append_attribute("lParam") = 0;
            action.append_attribute("sParam") = "";
        }
        require(xml.save_file(xmlPath.c_str()),"write original cross-document menu macro XML");
        std::vector<NamedMacro> imported; std::string error;
        require(App::readMacroFile(xmlPath,imported,error) && imported.size() == 1 &&
            imported[0].steps.size() == ids.size(),"original file, view, browser and document-cycle commands import without being discarded");
        for (size_t n = 0;n < ids.size();++n)
            require(imported[0].steps[n].kind == 1 && imported[0].steps[n].message == unsigned(nppCommandId(ids[n])),
                "original cross-document command IDs retain their exact command mapping");
    }
    {
        std::fprintf(stderr,"[macro-workflow] normal-recording\n");
        TestHost h; h.configPath = (root/"multi-record").u8string(); App app(h); h.observer = &app; app.start();
        const int first = app.activeDocument();
        app.onCommand(CmdMacroStart); h.type('a'); app.onCommand(CmdNew); h.type('b');
        const int second = app.activeDocument();
        app.onCommand(CmdPrevTab); h.type('c'); app.onCommand(CmdMacroStop);
        require(app.textSnapshot(first) == "ac" && app.textSnapshot(second) == "b" &&
            app.recordedMacro().size() == 5,"recording continues across new and previous-tab commands without duplicate steps");
        require(app.saveNamedMacro("跨文档录制"),"save the full cross-document recording");
        app.onCommand(CmdNew); const int replayFirst = app.activeDocument();
        require(app.runNamedMacro("跨文档录制"),"replay a recorded cross-document macro");
        const int replaySecond = app.documents().back().id;
        require(app.macroPlaybackError().empty() && app.textSnapshot(replayFirst) == "ac" &&
            app.textSnapshot(replaySecond) == "b","later macro steps follow the selected document");
        app.onCommand(CmdUndo); require(h.text().empty(),"returning to first document retains one macro undo group");
        app.onTabChanged(replaySecond); app.onCommand(CmdUndo);
        require(h.text().empty(),"newly created document also has exactly one macro undo group");
        h.type('z'); app.onCommand(CmdUndo);
        require(h.text().empty(),"all affected undo groups are closed after playback");
        app.onCommand(CmdMacroStart); app.onCommand(CmdClose); h.type('x'); app.onCommand(CmdMacroStop);
        require(app.recordedMacro().size() == 2 && h.text() == "x","closing the recorded tab transfers recording to the next live document");
    }
    {
        TestHost h; h.configPath = (root/"multi-play").u8string(); App app(h); h.observer = &app; app.start();
        const int first = app.activeDocument(); app.onCommand(CmdNew); const int second = app.activeDocument();
        std::vector<MacroStep> steps = {textStep("b"),commandStep(CmdPrevTab),textStep("a"),commandStep(CmdNextTab)};
        require(app.playMacroSteps(steps,3) && h.text() == "bbb" && app.textSnapshot(first) == "aaa",
            "repeated macros visit each document and preserve one undo group across repetitions");
        app.onCommand(CmdUndo); require(h.text().empty(),"repeated second-document edits undo together");
        app.onTabChanged(first); app.onCommand(CmdUndo); require(h.text().empty(),"repeated first-document edits undo together");
        app.onTabChanged(second);
        require(app.playMacroSteps({commandStep(CmdClose),textStep("kept")}) && h.text() == "kept",
            "playback never ends an undo action on a destroyed editor");
        app.onCommand(CmdUndo); require(h.text().empty(),"surviving document is undoable after closing another document");
        const auto settings = app.settings(); auto limited = settings; limited.resources.macroSteps = 3;
        require(app.setSettings(limited),"set cancellation fixture action budget");
        app.onCommand(CmdNew);
        require(!app.playMacroSteps(steps,3) && !app.macroPlaying(),"cross-document macro reports an exhausted action budget");
        h.type('z'); app.onCommand(CmdUndo);
        require(h.text() == "a","budget stop closes the affected undo group before subsequent typing");
    }
    {
        TestHost h; h.configPath = (root/"reload-record").u8string(); App app(h); h.observer = &app; app.start();
        const auto path = root/"reload-record.txt"; std::ofstream(path) << "saved";
        app.openPath(path.u8string());
        app.onCommand(CmdMacroStart); app.onCommand(CmdReload); app.onCommand(CmdNew);
        app.onCommand(CmdCloseOthers); h.type('q'); app.onCommand(CmdMacroStop);
        require(app.recordedMacro().size() == 4 && h.text() == "q",
            "reload and close-other commands keep recording active without capturing internal reload text");
        auto settings = app.settings(); settings.resources.macroGrowthMiB = 1; app.setSettings(settings);
        h.text(std::string(2*1024*1024,'x').c_str()); const int large = app.activeDocument();
        app.onCommand(CmdNew);
        require(app.playMacroSteps({textStep("s"),commandStep(CmdPrevTab),textStep("l")}) &&
            app.activeDocument() == large && app.activeText().size() == 2*1024*1024+1,
            "growth budgets compare each document with its own baseline when switching to an existing large document");
    }
    {
        TestHost h; h.configPath = (root/"mark-state").u8string(); App app(h); h.observer = &app; app.start();
        h.text("old\nfoo\nbar\nfoo"); h.sci(SCI_MARKERADD,0,0);
        auto steps = macro(1615,2|4|16|256|512,"foo","");
        require(app.saveNamedMacro("标记",steps) && app.runNamedMacro("标记"),"run purge and mark-line search macro");
        require(h.sci(SCI_MARKERNEXT,0,1) == 1 && h.sci(SCI_MARKERNEXT,2,1) == 3 &&
            h.sci(SCI_INDICATORVALUEAT,8,4),"Npp purge clears old bookmarks and marks matching lines");
        steps = macro(1615,2|16|256|512,"bar","");
        require(app.saveNamedMacro("增加",steps) && app.runNamedMacro("增加") &&
            h.sci(SCI_MARKERNEXT,0,1) == 1 && h.sci(SCI_MARKERNEXT,2,1) == 2 &&
            h.sci(SCI_INDICATORVALUEAT,8,4) && h.sci(SCI_INDICATORVALUEAT,8,8),
            "Npp non-purge mark keeps earlier highlights and bookmarks");
        h.sci(SCI_SETSEL,4,7); steps = macro(1633,16|128,"","");
        require(app.saveNamedMacro("选区清除",steps) && app.runNamedMacro("选区清除") &&
            !h.sci(SCI_INDICATORVALUEAT,8,4) && h.sci(SCI_INDICATORVALUEAT,8,12) &&
            h.sci(SCI_MARKERNEXT,0,1) == 2,"Npp selected clear preserves out-of-scope marks and bookmarks");
        steps = macro(1633,16,"","");
        require(app.saveNamedMacro("清除",steps) && app.runNamedMacro("清除") &&
            h.sci(SCI_MARKERNEXT,0,1) == -1 && !h.sci(SCI_INDICATORVALUEAT,8,4),
            "Npp clear marks also clears bookmarks when requested");
        h.text("foo"); const auto first = app.activeDocument(); app.onCommand(CmdNew); h.text("foo foo");
        steps = macro(1635,2|128,"foo","done");
        require(!steps[0].query.inSelection && app.saveNamedMacro("全部替换",steps) && app.runNamedMacro("全部替换"),
            "all-open XML ignores single-document selection flag");
        require(app.textSnapshot(first) == "done" && h.text() == "done done","all-open macro replaces both editors");
        app.onCommand(CmdUndo); require(h.text() == "foo foo","cross-editor replacement remains undoable per editor");
        steps = macro(1636,2|128,"foo","");
        require(app.saveNamedMacro("全部搜索",steps) && app.runNamedMacro("全部搜索") &&
            app.searchResults().size() == 2,"Npp all-open find publishes real results");
    }
    {
        std::ofstream(root/"one.txt") << "foo";
        std::ofstream(root/"skip.cpp") << "foo";
        std::ofstream(root/"nested"/"two.txt") << "foo";
        std::ofstream(root/".hidden"/"three.txt") << "foo";
        struct ProjectHost : TestHost {
            std::vector<std::vector<std::string>> roots;
            std::vector<std::vector<std::string>> projectSearchRoots() const override { return roots; }
        } h;
        h.configPath = (root/"folder-state").u8string();
        h.roots = {{(root/"nested").u8string()},{(root/".hidden").u8string()}};
        App app(h); h.observer = &app; app.start(); h.text("");
        auto steps = macro(1656,2,"foo","",root.u8string(),"*.txt *.cpp !skip.cpp");
        require(app.saveNamedMacro("目录搜索",steps) && app.runNamedMacro("目录搜索") &&
            app.searchResults().size() == 1,"Npp nonrecursive filters exclude subdirectories");
        steps = macro(1666,2|256,"foo","","","*.txt");
        require(steps[0].query.projectMask == 2 && !steps[0].query.inSelection,
            "project XML flags have correct scope");
        require(app.saveNamedMacro("项目搜索",steps) && app.runNamedMacro("项目搜索"),"project XML macro starts");
        if (app.searchResults().size() != 1 || app.searchResults()[0].path.find(".hidden") == std::string::npos)
            std::fprintf(stderr,"[npp-project] hits=%zu error=%s feedback=%s\n",app.searchResults().size(),
                app.macroSearchError().c_str(),h.lastAlert.c_str());
        require(
            app.searchResults().size() == 1 && app.searchResults()[0].path.find(".hidden") != std::string::npos,
            "project flags select their project rather than setting wrap or direction");
        steps = macro(1656,2|32|64,"foo","",root.u8string(),"*.txt !\\nested");
        require(app.saveNamedMacro("排除目录",steps) && app.runNamedMacro("排除目录") &&
            app.searchResults().size() == 2,"Npp filters exclude directories while retaining allowed hidden directories");
        steps = macro(1660,2|32|64,"foo","done",root.u8string(),"*.txt");
        MacroStep append; append.message = SCI_REPLACESEL; append.text = "after";
        steps.push_back(append);
        require(app.saveNamedMacro("目录替换",steps) && app.runNamedMacro("目录替换") && h.text() == "after" &&
            !app.backgroundBusy(),"folder macro applies preview before its following editor action");
        for (const auto &file : {root/"one.txt",root/"nested"/"two.txt",root/".hidden"/"three.txt"}) {
            std::ifstream in(file); std::string text; in >> text; require(text == "done","folder macro saves matching closed files");
        }
        std::ifstream untouched(root/"skip.cpp"); std::string text; untouched >> text;
        require(text == "foo","folder XML filters preserve excluded files");
    }
    {
        std::fprintf(stderr,"[macro-workflow] mixed-editors\n");
        MainFrame frame((root/"main-state").u8string()); frame.Show();
        struct ClearFixtureDirty {
            MainFrame &frame;
            ~ClearFixtureDirty() {
                // Assertions must fail directly, without a teardown save dialog
                // hiding the failure until the test runner's timeout.
                for (const auto &doc : frame.app_.documents()) frame.send(doc.id,SCI_SETSAVEPOINT,0,0);
            }
        } clearFixture{frame};
        const auto diskPath = root/"paged.txt"; std::ofstream(diskPath,std::ios::binary) << "old\nfoo\nbar\nfoo\n";
        PagedSession state; state.path = diskPath.u8string(); state.encoding = "UTF-8"; state.selected = true;
        frame.restorePagedSessions({state}); auto *disk = frame.diskDocs_.begin()->second; awaitDiskEditorFrame(*disk);
        auto steps = macro(1615,2|4|16|256|512,"foo","");
        require(disk->setMacro(steps),"paged accepts original marking macro"); disk->playMacro(); awaitDiskEditorFrame(*disk);
        require(disk->macroError().empty() && disk->marks().size() == 2 && disk->bookmarks().contains(2) &&
            disk->bookmarks().contains(4),"paged marking imports full-file highlights and line bookmarks");
        disk->setSelection(4,7); steps = macro(1633,16|128,"","");
        require(disk->setMacro(steps),"paged accepts selected mark clearing");
        disk->playMacro(); awaitDiskEditorFrame(*disk);
        require(disk->marks().size() == 1 && !disk->bookmarks().contains(2) && disk->bookmarks().contains(4),
            "paged selected clear preserves marks and bookmarks outside selection");
        steps = macro(1635,2,"foo","done");
        require(disk->setMacro(steps),"paged accepts original cross-open replacement");
        disk->playMacro(); awaitDiskEditorFrame(*disk);
        std::string text,error;
        require(disk->macroError().empty() && disk->document()->read(0,disk->document()->size(),text,error) &&
            text == "old\ndone\nbar\ndone\n","paged macro replaces its own snapshot through main all-open route");
        wxCommandEvent undo(wxEVT_MENU,CmdUndo); frame.GetEventHandler()->ProcessEvent(undo); awaitDiskEditorFrame(*disk);
        require(disk->document()->read(0,disk->document()->size(),text,error) && text == "old\nfoo\nbar\nfoo\n",
            "paged all-open macro replacement is one document undo");
        steps = {commandStep(CmdTab1),textStep("A"),commandStep(CmdTab2),
            messageStep(SCI_DOCUMENTEND),textStep("B"),commandStep(CmdTab1),
            messageStep(SCI_DOCUMENTEND),textStep("C"),commandStep(CmdTab2),
            messageStep(SCI_DOCUMENTEND),textStep("D")};
        require(frame.app_.playMacroSteps(steps,2),"mixed normal/paged playback completes both iterations");
        const int ordinary = frame.app_.documents().front().id;
        require(frame.app_.textSnapshot(ordinary) == "ACAC" &&
            disk->document()->read(0,disk->document()->size(),text,error) && text == "old\nfoo\nbar\nfoo\nBDBD",
            "every mixed macro step lands on the current selected tab");
        disk->dispatchCommand(CmdUndo); awaitDiskEditorFrame(*disk);
        require(disk->document()->read(0,disk->document()->size(),text,error) && text == "old\nfoo\nbar\nfoo\n",
            "all repeated paged steps share one document undo action");
        frame.app_.onTabChanged(ordinary); frame.app_.onCommand(CmdUndo);
        require(frame.app_.textSnapshot(ordinary).empty(),"mixed macro ordinary edits share one undo action");
        wxCommandEvent startRecording(wxEVT_MENU,CmdMacroStart); frame.GetEventHandler()->ProcessEvent(startRecording);
        wxCommandEvent nextTab(wxEVT_MENU,CmdNextTab); frame.GetEventHandler()->ProcessEvent(nextTab);
        disk->views()->activeView()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("paged-record"));
        wxCommandEvent previousTab(wxEVT_MENU,CmdPrevTab); frame.GetEventHandler()->ProcessEvent(previousTab);
        frame.send(ordinary,SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("normal-record"));
        wxCommandEvent stopRecording(wxEVT_MENU,CmdMacroStop); frame.GetEventHandler()->ProcessEvent(stopRecording);
        require(frame.app_.recordedMacro().size() == 4 && !disk->macroRecording(),
            "normal and paged recording use one ordered macro and stop together");
        steps = {commandStep(CmdTab2),commandStep(CmdSave),commandStep(CmdClose),textStep("after-close")};
        std::fprintf(stderr,"[macro-workflow] paged-save-close\n");
        require(frame.app_.playMacroSteps(steps) && frame.diskDocs_.empty() &&
            frame.app_.activeText().find("after-close") != std::string::npos,
            "macro waits for paged save and asynchronous close before executing the following ordinary step");
        std::ifstream saved(diskPath); const std::string savedText((std::istreambuf_iterator<char>(saved)),{});
        require(savedText.find("paged-record") != std::string::npos,"paged save macro persists its draft before close");
        state.path = diskPath.u8string(); frame.restorePagedSessions({state});
        disk = frame.diskDocs_.begin()->second; awaitDiskEditorFrame(*disk);
        steps = {commandStep(CmdReload),textStep("first"),textStep("second")};
        std::fprintf(stderr,"[macro-workflow] paged-reload\n");
        require(frame.app_.playMacroSteps(steps),"macro can reload a paged source then edit the replacement document");
        disk->dispatchCommand(CmdUndo); awaitDiskEditorFrame(*disk);
        require(disk->document()->read(0,disk->document()->size(),text,error) && text == savedText &&
            !disk->hasUnsavedChanges(),"edits after paged reload undo to its clean savepoint");
        require(disk->setMacro({commandStep(CmdClose),textStep("caller-closed")}),
            "load a macro that closes its initiating paged editor");
        wxWeakRef<DiskEditorFrame> closed(disk); disk->playMacro();
        std::fprintf(stderr,"[macro-workflow] caller-closed\n");
        wxTheApp->ProcessPendingEvents();
        require(frame.diskDocs_.empty() && (!closed || closed->IsBeingDeleted()) &&
            frame.app_.activeText().find("caller-closed") != std::string::npos,
            "the initiating paged editor can close before host macro playback returns");
        auto settings = frame.app_.settings(); settings.documentSwitcher = false; frame.app_.setSettings(settings);
        wxCommandEvent newTab(wxEVT_MENU,CmdNew); frame.GetEventHandler()->ProcessEvent(newTab);
        require(frame.app_.playMacroSteps({commandStep(static_cast<Command>(nppCommandId(50003))),textStep("cycled")}) &&
            frame.app_.activeDocument() == ordinary && frame.app_.activeText().find("cycled") != std::string::npos,
            "original previous-document macro follows the configured document switcher order");
        settings.documentSwitcher = true; frame.app_.setSettings(settings);
        std::fprintf(stderr,"[macro-workflow] modal-switcher\n");
        frame.GetEventHandler()->ProcessEvent(newTab);
        bool picked = false;
        wxEvtHandler pickerEvents; wxTimer picker(&pickerEvents);
        pickerEvents.Bind(wxEVT_TIMER,[&](wxTimerEvent &) {
            for (auto *window : wxTopLevelWindows)
                if (auto *dialog = dynamic_cast<DocumentSwitcherDialog *>(window); dialog && dialog->IsModal()) {
                    picked = true; picker.Stop(); dialog->commit(); break;
                }
        });
        picker.Start(10);
        require(frame.app_.playMacroSteps({commandStep(CmdDocumentSwitcher),textStep("modal-cycled")}) &&
            picked && frame.app_.activeDocument() == ordinary && frame.app_.activeText().find("modal-cycled") != std::string::npos,
            "modal document-switcher macro waits for its chosen document before the next edit");
        frame.GetEventHandler()->ProcessEvent(startRecording);
        std::fprintf(stderr,"[macro-workflow] real-new-recording\n");
        frame.GetEventHandler()->ProcessEvent(newTab);
        frame.send(frame.app_.activeDocument(),SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("new-record"));
        frame.GetEventHandler()->ProcessEvent(previousTab);
        frame.send(frame.app_.activeDocument(),SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("previous-record"));
        frame.GetEventHandler()->ProcessEvent(stopRecording);
        require(frame.app_.recordedMacro().size() == 4,"real notebook creation starts recording only after its editor is registered");
        for (const auto &document : frame.app_.documents()) frame.send(document.id,SCI_SETSAVEPOINT,0,0);
        frame.restorePagedSessions({state}); disk = frame.diskDocs_.begin()->second; awaitDiskEditorFrame(*disk);
        wxCommandEvent moveFirst(wxEVT_MENU,CmdTabMoveFirst); frame.GetEventHandler()->ProcessEvent(moveFirst);
        frame.GetEventHandler()->ProcessEvent(startRecording);
        std::fprintf(stderr,"[macro-workflow] close-all ordinary=%zu disk-dirty=%d\n",
            frame.app_.documents().size(),disk->hasUnsavedChanges());
        wxCommandEvent closeAll(wxEVT_MENU,CmdCloseAll); frame.GetEventHandler()->ProcessEvent(closeAll);
        const auto closeDeadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
        require(frame.waitMacroReady([&] { return std::chrono::steady_clock::now() < closeDeadline; },error),
            "recorded close-all waits for all asynchronous paged continuations");
        frame.send(frame.app_.activeDocument(),SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("after-all"));
        frame.GetEventHandler()->ProcessEvent(stopRecording);
        require(frame.app_.recordedMacro().size() == 2 &&
            frame.app_.recordedMacro()[0].message == CmdCloseAll && frame.app_.activeText() == "after-all",
            "async close-all records one command and resumes capture in the automatically created document");
        frame.send(frame.app_.activeDocument(),SCI_SETSAVEPOINT,0,0);
        require(frame.app_.onCloseRequested(),"Npp main macro test closes ordinary work"); frame.finishSessionReplacement({});
        std::fprintf(stderr,"[macro-workflow] finished\n");
    }
}
inline void runNppMacroTests(const std::filesystem::path &temp) { runMacroWorkflowTests(temp,true); }
