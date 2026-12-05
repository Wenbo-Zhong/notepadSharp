#pragma once
#include "MacroLineRepeat.h"

inline void runMacroRunnerTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"macro-runner"; fs::create_directories(root);
    const auto serialized = [](const std::vector<MacroStep> &steps) {
        std::ostringstream bytes; App::writeMacroSteps(bytes,steps); return bytes.str();
    };
    const auto message = [](unsigned id,const std::string &text = {}) {
        MacroStep step; step.message = id; step.text = text; return step;
    };
    {
        std::fprintf(stderr,"[macro-runner] preservation-and-lines\n");
        TestHost host; host.configPath = (root/"core-state").u8string();
        App app(host); host.observer = &app; app.start();
        require(app.saveNamedMacro("saved-x",{message(SCI_REPLACESEL,"x")}),"save independent named macro");
        app.onCommand(CmdMacroStart); host.type('y'); app.onCommand(CmdMacroStop);
        const auto recording = serialized(app.recordedMacro());
        host.text("");
        require(app.runNamedMacro("saved-x",2) && host.text() == "xx" &&
            serialized(app.recordedMacro()) == recording,"ordinary named playback preserves last recording and repeats");
        app.onCommand(CmdUndo); require(host.text().empty(),"named repetitions share one undo action");
        require(app.playMacroSteps({message(SCI_REPLACESEL,"z")}) && host.text() == "z" &&
            serialized(app.recordedMacro()) == recording,"explicit steps preserve last recording");
        MacroRunRequest request; request.name = "saved-x"; request.repetitions = 3;
        host.text(""); require(app.runMacro(request) && host.text() == "xxx","shared runner executes selected named macro");
        request.current = true; request.repetitions = 2;
        host.text(""); require(app.runMacro(request) && host.text() == "yy","runner current choice uses last recorded macro");
        const auto until = [&](const char *name,const std::vector<MacroStep> &steps,
            const char *input,int position,const char *output,int caret) {
            require(app.saveNamedMacro(name,steps),"save original until-end case");
            host.text(input); host.sci(SCI_GOTOPOS,position);
            MacroRunRequest run; run.name = name; run.untilEnd = true;
            const bool ran = app.runMacro(run);
            std::fprintf(stderr,"[macro-runner] %s success=%d bytes=%zu expected=%zu caret=%lld expected=%d\n",
                name,ran,host.text().size(),std::strlen(output),static_cast<long long>(host.sci(SCI_GETCURRENTPOS)),caret);
            require(ran && host.text() == output && host.sci(SCI_GETCURRENTPOS) == caret &&
                serialized(app.recordedMacro()) == recording,"line-based runner agrees with original physical-line stopping");
        };
        until("same-line",{message(SCI_CHARRIGHT)},"abc\ndef",0,"abc\ndef",1);
        // The original runs again on the last physical line; native Down then
        // reaches its end before the unchanged-line condition stops playback.
        until("down",{message(SCI_LINEDOWN)},"a\nb\nc",0,"a\nb\nc",5);
        until("up",{message(SCI_LINEUP)},"a\nb\nc",4,"a\nb\nc",0);
        MacroStep remove; remove.kind = 1; remove.message = CmdDeleteLine;
        until("remove-lines",{remove},"a\nb\nc",0,"",0);
        until("growing-lines",{message(SCI_REPLACESEL,"\n")},"a\nb\nc",0,"\n\n\na\nb\nc",3);
        until("already-last",{message(SCI_REPLACESEL,"x")},"a",1,"ax",2);
        MacroStep search; search.kind = 2; search.query.find = "foo"; search.query.cancelled = false;
        search.query.wrapAround = true; search.query.action = FindAction::Next;
        until("direction-reversal",{search},"foo\nbar\nfoo\nbar\n",3,"foo\nbar\nfoo\nbar\n",11);
        request.current = false; request.name = "removed";
        const auto text = host.text();
        require(!app.runMacro(request) && host.text() == text,"stale runner choice refuses to execute another macro");
        request.name = "saved-x"; request.repetitions = 0;
        require(!app.runMacro(request) && host.text() == text,"invalid repetition preserves document");
        app.onCommand(CmdMacroStart); request.repetitions = 1;
        require(!app.runMacro(request) && app.macroRecording() && host.text() == text,
            "runner cannot interrupt an active recording");
        app.onCommand(CmdMacroStop);
    }
    {
        std::fprintf(stderr,"[macro-runner] actual-modeless-dialog\n");
        MainFrame frame((root/"main-state").u8string(),false); frame.Show();
        struct CleanOrdinary {
            MainFrame &frame;
            ~CleanOrdinary() { for (const auto &doc : frame.app_.documents()) frame.send(doc.id,SCI_SETSAVEPOINT,0,0); }
        } clean{frame};
        const auto menu = [&](int id) { wxCommandEvent event(wxEVT_MENU,id); frame.GetEventHandler()->ProcessEvent(event); };
        const auto click = [](wxWindow *window,int id) {
            wxCommandEvent event(wxEVT_BUTTON,id); window->GetEventHandler()->ProcessEvent(event);
        };
        const int ordinary = frame.app_.activeDocument();
        require(frame.app_.saveNamedMacro("saved-x",{message(SCI_REPLACESEL,"x")}),"real frame has named macro");
        menu(CmdMacroStart); frame.send(ordinary,SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("y")); menu(CmdMacroStop);
        const auto recording = serialized(frame.app_.recordedMacro());
        frame.send(ordinary,SCI_SETTEXT,0,reinterpret_cast<intptr_t>(""));
        menu(CmdMacroRepeat);
        auto *dialog = frame.macroRunner_;
        require(dialog && dialog->IsShown() && !dialog->IsModal(),"original multiple-run command opens modeless window");
        auto *choices = dynamic_cast<wxChoice *>(dialog->FindWindowByName("macro_runner_choices",dialog));
        auto *count = dynamic_cast<wxTextCtrl *>(dialog->FindWindowByName("macro_runner_count",dialog));
        auto *mode = dynamic_cast<wxRadioBox *>(dialog->FindWindowByName("macro_runner_mode",dialog));
        auto *status = dynamic_cast<wxStaticText *>(dialog->FindWindowByName("macro_runner_status",dialog));
        require(choices && count && mode && status && choices->GetCount() == 2 && count->GetValue() == "1",
            "runner exposes current and named macro, count and end mode");
        choices->SetSelection(1); count->ChangeValue("3"); click(dialog,wxID_OK);
        require(frame.app_.activeText() == "xxx" && dialog->IsShown() &&
            serialized(frame.app_.recordedMacro()) == recording,"real named run retains window and current recording");
        menu(CmdUndo); require(frame.app_.activeText().empty(),"real runner repeated changes undo together");
        choices->SetSelection(0); count->ChangeValue("2"); click(dialog,wxID_OK);
        require(frame.app_.activeText() == "yy","real current macro choice uses retained recording");
        click(dialog,wxID_CANCEL); require(!dialog->IsShown(),"Cancel hides runner");
        menu(CmdMacroRepeat); require(frame.macroRunner_ == dialog && count->GetValue() == "2",
            "reopening retains original modeless dialog and count");
        count->ChangeValue("0"); wxFocusEvent focus(wxEVT_KILL_FOCUS,count->GetId());
        count->GetEventHandler()->ProcessEvent(focus);
        require(count->GetValue() == "1","zero repetition normalizes to one on focus loss");
        mode->SetSelection(1); wxCommandEvent change(wxEVT_RADIOBOX,mode->GetId());
        mode->GetEventHandler()->ProcessEvent(change); require(!count->IsEnabled(),"end mode disables repetition input");
        frame.send(ordinary,SCI_SETTEXT,0,reinterpret_cast<intptr_t>("ab\nc")); frame.send(ordinary,SCI_GOTOPOS,0,0);
        click(dialog,wxID_OK);
        require(frame.app_.activeText() == "yab\nc","real end mode stops same-line macro after one iteration");

        EditorSettings translated = frame.app_.settings();
        std::string error;
        const auto native = root/"nativeLang.xml";
        require(writeFileAtomic(native.u8string(),R"XML(<NotepadPlus><Native-Langue RTL="yes"><Dialog>
          <MultiMacro title="Translated macro runner"><Item id="8006" name="Translated macro"/>
            <Item id="8001" name="Repeat translated"/><Item id="8002" name="Until translated"/>
            <Item id="8005" name="Times translated"/><Item id="1" name="Run translated"/>
            <Item id="2" name="Cancel translated"/></MultiMacro>
          </Dialog></Native-Langue></NotepadPlus>)XML",error) &&
            readNppConfiguration(native.u8string(),translated,error),"read original MultiMacro translation");
        require(frame.app_.setSettings(translated),"apply runner language settings"); menu(CmdMacroRepeat);
        require(dialog->GetTitle() == "Translated macro runner" && mode->GetString(0) == "Repeat translated" &&
            dialog->FindWindow(wxID_OK)->GetLabel() == "Run translated" &&
            dialog->GetLayoutDirection() == wxLayout_RightToLeft,"actual runner uses original language controls and RTL");
        mode->SetSelection(0); mode->GetEventHandler()->ProcessEvent(change); count->ChangeValue("1");
        choices->SetSelection(1); require(frame.app_.deleteNamedMacro("saved-x"),"delete selected macro while runner remains open");
        const auto before = frame.app_.activeText(); click(dialog,wxID_OK);
        require(frame.app_.activeText() == before && !status->GetLabel().empty(),"stale choice reports error without edits");
        click(dialog,wxID_CANCEL);

        require(frame.app_.saveNamedMacro("paged-x",{message(SCI_REPLACESEL,"x")}) &&
            frame.app_.saveNamedMacro("paged-down",{message(SCI_LINEDOWN)}),"save shared paged runner fixtures");
        const std::string input = "one\n"+std::string(70000,'q')+"\nthree\nlast";
        for (const auto *codec : {"UTF-8","UTF-16 LE"}) {
            std::fprintf(stderr,"[macro-runner] paged-%s\n",codec);
            std::string bytes; require(TextEncoding::encode(input,codec,bytes,error),"encode paged macro fixture");
            const auto path = root/(std::string("paged-")+codec+".txt");
            require(writeFileAtomic(path.u8string(),bytes,error),"write paged macro fixture");
            PagedSession session; session.path = path.u8string(); session.encoding = codec; session.selected = true;
            frame.restorePagedSessions({session}); auto *disk = frame.ActiveDisk();
            require(disk != nullptr,"paged runner target opens"); awaitDiskEditorFrame(*disk);
            require(disk->setMacro({message(SCI_REPLACESEL,"local-y")}),"set independent page recording");
            const auto local = serialized(disk->macroSteps());
            MacroRunRequest run; run.name = "paged-x"; run.repetitions = 2;
            require(frame.app_.runMacro(run) && serialized(frame.app_.recordedMacro()) == recording &&
                serialized(disk->macroSteps()) == local,"host paged steps preserve both recordings");
            std::string output; DiskDocument::Progress progress;
            require(disk->document()->readText(0,disk->document()->size(),1000000,output,progress,error) &&
                output == "xx"+input,"paged named runner repeats in source encoding");
            menu(CmdUndo); awaitDiskEditorFrame(*disk);
            require(disk->document()->readText(0,disk->document()->size(),1000000,output,progress,error) &&
                output == input,"paged repetitions share one disk undo");
            disk->navigate(0); awaitDiskEditorFrame(*disk);
            run.name = "paged-down"; run.untilEnd = true;
            disk->editor()->send(SCI_SETWRAPMODE,SC_WRAP_CHAR);
            require(frame.app_.runMacro(run),"wrapped line runner completes");
            DiskDocument::Location wrapped;
            require(disk->document()->location(disk->selectionCaret(),wrapped,progress,error) && wrapped.line == 2,
                "wrapped Down stops when it remains on the same physical source line");
            disk->editor()->send(SCI_SETWRAPMODE,SC_WRAP_NONE);
            disk->navigate(0); awaitDiskEditorFrame(*disk);
            require(frame.app_.runMacro(run),"original line runner completes across page boundary");
            DiskDocument::Location location;
            const bool located = disk->document()->location(disk->selectionCaret(),location,progress,error);
            std::fprintf(stderr,"[macro-runner] paged located=%d line=%llu caret=%llu app-recording=%d page-recording=%d\n",
                located,static_cast<unsigned long long>(location.line),static_cast<unsigned long long>(disk->selectionCaret()),
                serialized(frame.app_.recordedMacro()) == recording,serialized(disk->macroSteps()) == local);
            require(located && location.line == 4 &&
                serialized(frame.app_.recordedMacro()) == recording && serialized(disk->macroSteps()) == local,
                "paged end mode uses global physical line positions and retains recordings");
            require(disk->runNamedMacro("paged-x"),"paged named route executes"); awaitDiskEditorFrame(*disk);
            require(serialized(disk->macroSteps()) == local,"paged named route preserves local recording");
            menu(CmdUndo); awaitDiskEditorFrame(*disk);
            menu(CmdClose); const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
            require(frame.waitMacroReady([&] { return std::chrono::steady_clock::now() < deadline; },error),
                "paged macro test closes completed document");
        }
        for (const auto &doc : frame.app_.documents()) frame.send(doc.id,SCI_SETSAVEPOINT,0,0);
        require(frame.app_.onCloseRequested(),"macro runner test closes ordinary documents");
        frame.finishSessionReplacement({});
    }
    std::puts("Macro runner parity tests passed");
}
