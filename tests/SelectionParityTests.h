#pragma once
#include "MarkCommands.h"
#include "NppCommands.h"

inline void runSelectionParityTests(const std::filesystem::path &root) {
    std::fprintf(stderr,"[selection-parity] variants\n");
    const std::string text = "word WORD sword wordy word\n"+std::string(70000,'x')+"\nWord word\n";
    const std::pair<Command,size_t> variants[] = {
        {CmdSelectAllOccurrences,7},{CmdSelectAllCase,5},{CmdSelectAllWord,5},{CmdSelectAllCaseWord,3}};
    wxFrame parent(nullptr,wxID_ANY,"Selection parity"); parent.Show();
    const auto awaitIncremental = [](App &app) {
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while (app.incrementalPending() && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); app.pollBackground(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(!app.incrementalPending(),"ordinary incremental query completes");
    };
    for (const auto *codec : {"UTF-8 BOM","UTF-16 LE","GB18030"}) {
        const auto path = root/(std::string("selection-parity-")+codec+".txt");
        std::string bytes,error;
        require(TextEncoding::encode(text,codec,bytes,error) && writeFileAtomic(path.u8string(),bytes,error),"write occurrence parity fixture");
        DiskEditorFrame frame(&parent,path.u8string(),(root/"selection-parity-cache").u8string()); awaitDiskEditorFrame(frame);
        if (frame.document()->encoding() != codec) { frame.reinterpretAs(codec); awaitDiskEditorFrame(frame); }
        TestHost host; host.configPath = (root/(std::string("selection-parity-state-")+codec)).u8string();
        App app(host); host.observer = &app; app.start(); host.text(text.c_str());
        const auto raw = [&](intptr_t p) {
            std::string encoded; require(encodeDiskFragment(text.substr(0,size_t(p)),codec,encoded,error),"map native selection offset");
            return frame.document()->contentStart()+encoded.size();
        };
        const auto compare = [&] {
            const auto selected = frame.globalSelections();
            require(selected.ranges.size() == size_t(host.sci(SCI_GETSELECTIONS)),"paged and ordinary selection counts agree");
            require(selected.main == size_t(host.sci(SCI_GETMAINSELECTION)),"paged and ordinary main selections agree");
            for (size_t n = 0;n < selected.ranges.size();++n) {
                if (selected.ranges[n].anchor != raw(host.sci(SCI_GETSELECTIONNANCHOR,n)) ||
                    selected.ranges[n].caret != raw(host.sci(SCI_GETSELECTIONNCARET,n)))
                    std::fprintf(stderr,"[selection-parity] range %zu disk=%llu:%llu native=%llu:%llu\n",n,
                        static_cast<unsigned long long>(selected.ranges[n].anchor),static_cast<unsigned long long>(selected.ranges[n].caret),
                        static_cast<unsigned long long>(raw(host.sci(SCI_GETSELECTIONNANCHOR,n))),
                        static_cast<unsigned long long>(raw(host.sci(SCI_GETSELECTIONNCARET,n))));
                require(selected.ranges[n].anchor == raw(host.sci(SCI_GETSELECTIONNANCHOR,n)) &&
                    selected.ranges[n].caret == raw(host.sci(SCI_GETSELECTIONNCARET,n)),"paged selection encoding and order agree");
            }
        };
        for (const auto &[command,count] : variants) {
            host.sci(SCI_SETSEL,0,0); frame.setSelection(raw(0),raw(0));
            app.onCommand(command); frame.dispatchCommand(command); awaitDiskEditorFrame(frame); compare();
            require(frame.globalSelections().ranges.size() == count,"empty main expands word before original Select All variant");
            app.onCommand(CmdSelectUndo); frame.dispatchCommand(CmdSelectUndo); awaitDiskEditorFrame(frame); compare();
        }
        host.sci(SCI_SETSEL,0,4); frame.setSelection(raw(0),raw(4)); awaitDiskEditorFrame(frame);
        for (auto command : {CmdSelectNextCase,CmdSelectSkip,CmdSelectUndo,CmdSelectNextWord,CmdSelectSkip}) {
            app.onCommand(command); frame.dispatchCommand(command); awaitDiskEditorFrame(frame); compare();
        }
        host.sci(SCI_SETSEL,4,4); frame.setSelection(raw(4),raw(4));
        app.onCommand(CmdBeginEndSelection); frame.dispatchCommand(CmdBeginEndSelection);
        host.sci(SCI_SETSEL,text.size()-1,text.size()-1); frame.navigate(raw(text.size()-1)); awaitDiskEditorFrame(frame);
        app.onCommand(CmdBeginEndSelection); frame.dispatchCommand(CmdBeginEndSelection); awaitDiskEditorFrame(frame); compare();
        require(frame.selectionRange().end-frame.selectionRange().begin > DiskDocument::PageBytes,"begin end selection spans unloaded pages");
        std::fprintf(stderr,"[selection-parity] marks %s\n",codec);
        host.sci(SCI_SETSEL,0,4); frame.setSelection(raw(0),raw(4)); awaitDiskEditorFrame(frame);
        for (auto command : {CmdMarkGroup1,CmdMarkGroup2,CmdMarkOne3}) {
            app.onCommand(command); frame.dispatchCommand(command); awaitDiskEditorFrame(frame);
        }
        require(host.sci(SCI_INDICATORVALUEAT,markIndicator(0),0) && host.sci(SCI_INDICATORVALUEAT,markIndicator(1),5),
            "five groups use independent case insensitive whole word defaults");
        require(!host.sci(SCI_INDICATORVALUEAT,markIndicator(0),11),"group marks exclude substrings inside words");
        frame.dispatchCommand(CmdClearGroup2); awaitDiskEditorFrame(frame); app.onCommand(CmdClearGroup2);
        require(host.sci(SCI_INDICATORVALUEAT,markIndicator(0),0) && !host.sci(SCI_INDICATORVALUEAT,markIndicator(1),0),
            "clearing one group preserves another");
        frame.setSelection(raw(text.size()-1),raw(text.size()-1)); host.sci(SCI_SETSEL,text.size()-1,text.size()-1);
        awaitDiskEditorFrame(frame);
        std::fprintf(stderr,"[selection-parity] next group\n");
        app.onCommand(CmdNextGroup1); frame.dispatchCommand(CmdNextGroup1); awaitDiskEditorFrame(frame); compare();
        std::fprintf(stderr,"[selection-parity] previous group\n");
        app.onCommand(CmdPreviousGroup1); frame.dispatchCommand(CmdPreviousGroup1); awaitDiskEditorFrame(frame); compare();
        app.onCommand(CmdPreviousGroup1); frame.dispatchCommand(CmdPreviousGroup1); awaitDiskEditorFrame(frame); compare();
        require(frame.selectionRange().begin > DiskDocument::PageBytes,"previous colored mark wraps across unloaded pages");
        frame.navigate(raw(0)); awaitDiskEditorFrame(frame);
        require(frame.editor()->send(SCI_INDICATORVALUEAT,markIndicator(0),0) &&
            !frame.editor()->send(SCI_INDICATORVALUEAT,markIndicator(1),0),"paged visible projection preserves independent colors");
        frame.dispatchCommand(CmdCopyGroup1); awaitDiskEditorFrame(frame);
        require(wxTheClipboard->Open(),"read colored mark clipboard");
        wxTextDataObject clipboard; require(wxTheClipboard->GetData(clipboard),"colored marks copied");
        wxTheClipboard->Close();
        // wxMSW exports CRLF but wxTextDataObject normalizes it to LF on read.
        const wxString marked = "word\r\nWORD\r\nword\r\nWord\r\nword\r\n";
#ifdef __WXMSW__
        require(::OpenClipboard(nullptr),"inspect native marked text");
        const auto handle = ::GetClipboardData(CF_UNICODETEXT);
        const auto *native = handle ? static_cast<const wchar_t *>(::GlobalLock(handle)) : nullptr;
        const bool exact = native && marked == native;
        if (native) ::GlobalUnlock(handle);
        ::CloseClipboard();
        require(exact,"native marked copy preserves CRLF separators");
        require(clipboard.GetText() == wxTextBuffer::Translate(marked,wxTextFileType_Unix),
#else
        require(clipboard.GetText() == wxTextBuffer::Translate(marked),
#endif
            "marked copy preserves original separators through native clipboard newline conversion");
        FindRequest query; query.find = "WORD"; query.cancelled = false;
        app.incrementalFind(query,0,true); frame.incrementalFind(query,raw(0),true); awaitDiskEditorFrame(frame);
        awaitIncremental(app);
        compare(); require(host.sci(SCI_INDICATORVALUEAT,20,0) && frame.editor()->send(SCI_INDICATORVALUEAT,20,0),"live search owns separate indicators");
        app.clearIncrementalMarks(); frame.clearIncrementalMarks();
        require(!host.sci(SCI_INDICATORVALUEAT,20,0) && host.sci(SCI_INDICATORVALUEAT,markIndicator(0),0),
            "closing incremental search preserves colored marks");
        auto settings = app.settings(); settings.markCaseSensitive = true; settings.markWholeWord = false;
        require(app.setSettings(settings),"change mark matching preferences");
        const auto settingsPath = (root/(std::string("mark-settings-")+codec)).u8string();
        EditorSettings restored;
        require(saveSettings(settingsPath,settings) && loadSettings(settingsPath,restored) &&
            restored.markCaseSensitive && !restored.markWholeWord,"mark preferences survive settings persistence");
        host.sci(SCI_SETSEL,0,4); frame.setSelection(raw(0),raw(4)); awaitDiskEditorFrame(frame);
        std::vector<MacroStep> steps;
        for (auto command : {CmdSelectNextCaseWord,CmdSelectSkip,CmdMarkOne5,CmdSelectUndo}) {
            MacroStep step; step.kind = 1; step.message = command; steps.push_back(step);
        }
        require(app.saveNamedMacro("Selection variants",steps) && app.runNamedMacro("Selection variants"),
            "ordinary macro replays variants skip colored marking and selection undo");
        require(frame.setMacro(steps),"paged macro accepts selection and colored mark commands");
        frame.playMacro(); awaitDiskEditorFrame(frame);
        require(frame.macroError().empty(),"paged selection and colored mark macro completes");
        compare();
        app.incrementalFind(query,0,true); app.cancelBackground(); app.waitBackground();
        require(!app.incrementalPending() && !host.sci(SCI_INDICATORVALUEAT,20,0),"cancelled incremental query publishes no indicators");
        if (std::string(codec) == "UTF-8 BOM") {
            host.sci(SCI_SETSEL,0,0); frame.setSelection(raw(0),raw(0)); awaitDiskEditorFrame(frame);
            host.type('!');
            wxKeyEvent input(wxEVT_CHAR); input.m_keyCode = '!'; input.m_uniChar = '!';
            frame.editor()->GetEventHandler()->ProcessEvent(input);
            frame.applyPage([] {}); awaitDiskEditorFrame(frame);
            require(host.sci(SCI_INDICATORVALUEAT,markIndicator(0),1) &&
                frame.editor()->send(SCI_INDICATORVALUEAT,markIndicator(0),1),
                "native typing preserves colored mark positions through page publication");
        }
    }
    std::fprintf(stderr,"[selection-parity] rectangle\n");
    {
        const auto path = root/"selection-parity-rectangle.txt";
        const std::string rectangle = "ab\tcd\n"+std::string(70000,'x')+"\n12\t45\n";
        std::string error; require(writeFileAtomic(path.u8string(),rectangle,error),"write rectangle parity fixture");
        DiskEditorFrame frame(&parent,path.u8string(),(root/"rectangle-cache").u8string()); awaitDiskEditorFrame(frame);
        TestHost host; host.configPath = (root/"rectangle-state").u8string(); App app(host); host.observer = &app; app.start();
        host.text(rectangle.c_str());
        host.sci(SCI_SETTABWIDTH,4); frame.editor()->send(SCI_SETTABWIDTH,4);
        const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> diskStyles =
            [&](unsigned m,uintptr_t w,intptr_t l) { return frame.editor()->send(m,w,l); };
        const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> ordinaryStyles =
            [&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); };
        NativePaste::copyStyles(diskStyles,ordinaryStyles);
        host.sci(SCI_SETSEL,1,1); frame.setSelection(1,1); app.onCommand(CmdBeginEndRectangle); frame.dispatchCommand(CmdBeginEndRectangle);
        const size_t end = rectangle.size()-2;
        host.sci(SCI_SETSEL,end,end); frame.navigate(end); awaitDiskEditorFrame(frame);
        app.onCommand(CmdBeginEndRectangle); frame.dispatchCommand(CmdBeginEndRectangle); awaitDiskEditorFrame(frame);
        const auto shape = frame.globalSelections();
        require(shape.rectangular() && shape.ranges.size() == size_t(host.sci(SCI_GETSELECTIONS)),"begin end rectangle regenerates all native rows");
        require(!host.sci(SCI_GETMOVEEXTENDSSELECTION),"begin end rectangle preserves native non-extending movement state");
        for (size_t n = 0;n < shape.ranges.size();++n) {
            if (shape.ranges[n].anchor != uint64_t(host.sci(SCI_GETSELECTIONNANCHOR,n)) ||
                shape.ranges[n].caret != uint64_t(host.sci(SCI_GETSELECTIONNCARET,n)))
                std::fprintf(stderr,"[selection-parity] rectangle %zu disk=%llu:%llu native=%ld:%ld\n",n,
                    static_cast<unsigned long long>(shape.ranges[n].anchor),static_cast<unsigned long long>(shape.ranges[n].caret),
                    long(host.sci(SCI_GETSELECTIONNANCHOR,n)),long(host.sci(SCI_GETSELECTIONNCARET,n)));
            require(shape.ranges[n].anchor == uint64_t(host.sci(SCI_GETSELECTIONNANCHOR,n)) &&
                shape.ranges[n].caret == uint64_t(host.sci(SCI_GETSELECTIONNCARET,n)),"cross-page rectangle uses native tab geometry");
        }
    }
    require(nppCommandId(43032) == CmdClearMarkGroups && nppCommandId(43011) == CmdIncrementalFind &&
        nppCommandId(42099) == CmdSelectSkip && nppCommandId(42093) == CmdSelectAllCaseWord,
        "original menu IDs distinguish search marks colored groups and multi-selection variants");
    std::string error;
    require(joinMarkedText({"a\nb","c"},100,error) == "a\nb\r\n----\r\nc\r\n","multiline marked copies use original delimiter");
    std::fprintf(stderr,"[selection-parity] main menu and live bar\n");
    {
        MainFrame frame((root/"selection-main-state").u8string()); frame.Show();
        const auto doc = frame.docs_.begin()->first;
        frame.docs_.begin()->second->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>("cat CAT dog"));
        for (auto command : {CmdIncrementalFind,CmdSelectNextCaseWord,CmdMarkGroup5})
            require(frame.GetMenuBar()->FindItem(command),"parity commands have main graphical entries");
        wxCommandEvent event(wxEVT_MENU,CmdIncrementalFind); frame.GetEventHandler()->ProcessEvent(event);
        require(frame.incremental_ && frame.incremental_->IsShown(),"incremental menu opens bottom input bar");
        FindRequest query; query.find = "cat"; query.cancelled = false;
        frame.QueueIncremental(query,0);
        awaitIncremental(frame.app_);
        require(frame.docs_.at(doc)->send(SCI_GETSELECTIONSTART) == 0 && frame.docs_.at(doc)->send(SCI_GETSELECTIONEND) == 3,
            "incremental input selects live ordinary result");
        frame.QueueIncremental(query,1);
        awaitIncremental(frame.app_);
        require(frame.docs_.at(doc)->send(SCI_GETSELECTIONSTART) == 4,"incremental Next advances beyond current result");
        frame.CloseIncremental(); require(!frame.incremental_->IsShown(),"incremental close hides graphical bar");
        frame.docs_.at(doc)->send(SCI_SETSAVEPOINT);
    }
}
