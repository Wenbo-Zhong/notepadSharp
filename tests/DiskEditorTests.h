#pragma once
#include "DiskEditor.h"
#include "DiskComparisonFrame.h"
#include "DiskMacroTests.h"
#include "DiskLineTests.h"
#include "DiskBookmarkEditorTests.h"
#include "DiskNavigationTests.h"
#include "DiskDisplayTests.h"
#include "DiskBraceTests.h"
#include "DiskSelectionTests.h"
#include "DiskCommandTests.h"

inline void waitForDiskEditorFrame(DiskEditorFrame &frame,void (*pumpEvents)()) {
    const auto started = std::chrono::steady_clock::now();
    // The 300-input regression drains a sequence of native transactions.
    // Use the same aggregate deadline for isolated and full-suite execution.
    const auto deadline = started+std::chrono::seconds(30);
    while (frame.busy() && std::chrono::steady_clock::now() < deadline) {
        pumpEvents(); frame.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();
    if (frame.busy() || elapsed >= 5) std::fprintf(stderr,
        "[disk-ui-wait] input=%s elapsed=%.2fs busy=%d syntax=%d worker-done=%d\n",
        frame.input().c_str(),elapsed,frame.busy(),frame.analysingSyntax(),frame.backgroundDone());
    require(!frame.busy(),"disk frame finishes background task without blocking GUI");
}

inline void awaitDiskEditorFrame(DiskEditorFrame &frame) {
    waitForDiskEditorFrame(frame,[] { wxYieldIfNeeded(); });
}

inline void runDiskEditorTests(const std::filesystem::path &temp,bool navigationOnly = false,bool publicationOnly = false,
    bool bookmarksOnly = false,bool hiddenEditsOnly = false,bool operationsOnly = false) {
    namespace fs = std::filesystem;
    const auto root = temp/"disk-ui";
    fs::create_directories(root);
    const auto await = awaitDiskEditorFrame;
    auto click = [](DiskEditorFrame &frame,const wxString &label) {
        for (auto *child : frame.GetChildren()) if (auto *button = dynamic_cast<wxButton *>(child)) {
            if (button->GetLabel() != label) continue;
            wxCommandEvent event(wxEVT_BUTTON,button->GetId());
            button->GetEventHandler()->ProcessEvent(event); return;
        }
        require(false,"disk editor command button exists");
    };
    const auto textPath = root/"long.txt";
    {
        std::ofstream out(textPath,std::ios::binary);
        out << std::string(200000,'x') << "中😀tail";
    }
    wxFrame parent(nullptr,wxID_ANY,"Disk UI tests");
    parent.SetClientSize(1000,730); parent.Show();
    if (navigationOnly) { runDiskNavigationTests(root,&parent,await,click,true); return; }
    if (bookmarksOnly) { runDiskBookmarkEditorTests(root,&parent,await,click); return; }
    const auto group = [&](const char *name,const auto &run) {
        const auto start = std::chrono::steady_clock::now();
        std::fprintf(stderr,"[disk-ui] %s start\n",name);
#ifdef __APPLE__
        @autoreleasepool {
#endif
        run();
#ifdef __APPLE__
        wxTheApp->ProcessPendingEvents();
        }
#endif
        std::fprintf(stderr,"[disk-ui] %s %.2fs\n",name,
            std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count());
    };
    if (!publicationOnly && !hiddenEditsOnly && !operationsOnly) {
        group("commands",[&] { runDiskCommandTests(root,&parent,await); });
        group("display",[&] { runDiskDisplayTests(root,&parent,await); });
        group("braces",[&] { runDiskBraceTests(root,&parent,await); });
        group("selections",[&] { runDiskSelectionTests(root,&parent,await,click); });
        group("navigation",[&] { runDiskNavigationTests(root,&parent,await,click); });
        group("bookmarks",[&] { runDiskBookmarkEditorTests(root,&parent,await,click); });
        group("macros",[&] { runDiskMacroTests(root,&parent,await,click); });
    }
    if (!hiddenEditsOnly && !operationsOnly) {
    std::fprintf(stderr,"[disk-ui] publication start\n");
    {
        const auto path = root/"independent-views.txt";
        const std::string original = "first\n"+std::string(150000,'x')+"\nlast\n";
        { std::ofstream out(path,std::ios::binary); out << original; }
        PagedSession saved;
        uint64_t secondaryBegin = 0;
        {
            DiskEditorFrame frame(&parent,path.u8string(),(root/"views-cache").u8string());
            frame.Show(); await(frame);
            bool prepared = false;
            frame.prepareShutdown([&](bool accepted) { prepared = accepted; });
            require(prepared && frame.editor()->send(SCI_GETREADONLY),
                "shutdown preparation freezes a clean view without destroying it");
            frame.cancelShutdown();
            require(!frame.editor()->send(SCI_GETREADONLY) && frame.document(),
                "cancelled shutdown restores editing and retains the document");
            MacroStep upper; upper.kind = 1; upper.message = CmdUpperCase;
            MacroStep following; following.message = SCI_REPLACESEL; following.text = "must-not-run";
            require(frame.setMacro({upper,following}),"accept publication cancellation fixture");
            frame.selectAll(); await(frame);
            frame.playMacro();
            const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(20);
            // Native edits first prepare a context, then publish from a second
            // worker. The document API is intentionally unavailable while busy.
            const auto completedWorker = [&] {
                while (!frame.backgroundDone() && std::chrono::steady_clock::now() < deadline)
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                require(frame.backgroundDone(),"native publication stage finishes before cancellation");
            };
            completedWorker(); frame.poll(); completedWorker();
            click(frame,"取消后台任务"); frame.poll(); await(frame);
            std::string checked,checkError;
            require(!frame.macroError().empty() && frame.document()->read(0,5,checked,checkError) &&
                checked == "FIRST" && frame.editor()->GetText().StartsWith("FIRST"),
                "late cancellation refreshes a published transform and prevents subsequent macro input");
            click(frame,"撤销整页"); await(frame);
            require(frame.editor()->GetText().StartsWith("first"),
                "late cancelled transform remains exactly one undo operation");
            frame.setSelection(0,5);
            frame.setDual(true); await(frame);
            require(frame.views()->primary()->GetDocPointer() != frame.views()->secondary()->GetDocPointer(),
                "paged dual views have independent bounded Scintilla documents");
            frame.activatePane(true); await(frame);
            frame.navigate(140000); await(frame); frame.setSelection(140002,140006);
            secondaryBegin = frame.page().begin;
            require(secondaryBegin <= 140000 && frame.page().end > 140006 &&
                frame.page().bytes.size() <= DiskDocument::PageBytes,
                "remote wrapped projection contains the requested byte and selection within its page budget");
            frame.activatePane(false); await(frame);
            require(frame.page().begin == 0 && frame.selectionRange().begin == 0 && frame.selectionRange().end == 5,
                "switching panes restores original page and full selection");
            frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("FIRST"));
            frame.activatePane(true); await(frame);
            std::string bytes,error;
            require(frame.document()->read(0,5,bytes,error) && bytes == "FIRST" && frame.page().begin == secondaryBegin &&
                frame.selectionRange().begin == 140002 && frame.selectionRange().end == 140006,
                "switch commits outgoing draft and refreshes incoming page without moving selection");
            frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("TAIL"));
            frame.activatePane(false); await(frame);
            require(frame.document()->read(140002,4,bytes,error) && bytes == "TAIL" &&
                frame.editor()->GetText().StartsWith("FIRST"),
                "secondary edits use secondary raw extent and appear in shared disk history");
            click(frame,"撤销整页"); await(frame);
            frame.activatePane(true); await(frame);
            require(frame.page().begin == secondaryBegin &&
                frame.editor()->GetText().substr(140002-secondaryBegin,4) == "xxxx",
                "disk undo invalidates and refreshes inactive page");
            frame.setSelection(140001,140009);
            saved = frame.sessionState();
            require(saved.dual && saved.secondary && saved.views[1].begin == secondaryBegin && saved.views[1].anchor == 140001,
                "session captures both bounded viewports and active pane");
        }
        {
            DiskEditorFrame frame(&parent,saved.recovery,(root/"views-cache").u8string(),false,true);
            require(frame.sessionState().path.empty(),
                "in-flight recovery does not serialize its manifest as a text file");
            frame.restoreSession(saved);
            require(frame.sessionState().path == saved.path && frame.sessionState().secondary,
                "in-flight restoration preserves the requested stable session metadata");
            frame.Show(); await(frame);
            require(frame.views()->dual() && frame.editor() == frame.views()->secondary() &&
                frame.page().begin == secondaryBegin && frame.selectionRange().end == 140009,
                "recovery restores independent views after asynchronous document open");
            frame.activatePane(false); await(frame);
            require(frame.editor()->GetText().StartsWith("FIRST"),"session recovery retains unsaved edits from other pane");
            saved.views[1].hex = true;
            frame.restoreSession(saved); await(frame);
            require(frame.editor() == frame.views()->secondary() && frame.page().bytes.size() == 4096 &&
                frame.editor()->GetText().StartsWith("78 78") && !frame.sessionState().views[0].hex,
                "dual view session supports independent text and hexadecimal modes");
            frame.setDual(false); await(frame);
            require(!frame.views()->dual() && frame.editor() == frame.views()->primary() &&
                frame.editor()->GetText().StartsWith("FIRST"),
                "closing split keeps active pane state and editor routing coherent");
            frame.finishShutdown();
        }
    }
    std::fprintf(stderr,"[disk-ui] publication complete\n");
    if (publicationOnly) return;
    }
    if (!operationsOnly) {
    std::fprintf(stderr,"[disk-ui] hidden edits start\n");
    {
        const auto path = root/"global-selection.txt";
        const std::string original = "prefix"+std::string(180000,'x')+"tail";
        { std::ofstream out(path,std::ios::binary); out << original; }
        DiskEditorFrame frame(&parent,path.u8string(),(root/"selection-cache").u8string());
        frame.Show(); await(frame);
        frame.selectAll(); await(frame);
        require(frame.selectionRange().begin == 0 && frame.selectionRange().end == original.size(),
            "select all retains the complete disk range");
        frame.setSelection(6,6);
        frame.navigate(80000,true); await(frame);
        require(frame.selectionRange().begin == 6 && frame.selectionRange().end == 80000,
            "extending navigation retains the original anchor");
        frame.navigate(150000,true); await(frame);
        require(frame.selectionRange().begin == 6 && frame.selectionRange().end == 150000 && frame.page().begin > 0,
            "repeated selection extension advances the viewport across pages");
        frame.selectAll(); await(frame);
        frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("replacement"));
        await(frame);
        bool applied = false; frame.applyPage([&] { applied = true; }); await(frame);
        std::string bytes,error;
        const auto originalRestored = [&] {
            if (frame.document()->size() != original.size()) return false;
            for (size_t pos = 0;pos < original.size();) {
                const auto count = std::min(DiskDocument::PageBytes,original.size()-pos);
                if (!frame.document()->read(pos,count,bytes,error) || bytes != original.substr(pos,count)) return false;
                pos += count;
            }
            return true;
        };
        require(applied && frame.document()->size() == 11 && frame.document()->read(0,11,bytes,error) && bytes == "replacement",
            "native replace selection consumes hidden pages too");
        click(frame,"撤销整页"); await(frame);
        require(frame.document()->size() == original.size(),"global selection replacement undo restores entire document");
        frame.navigate(70000); await(frame);
        frame.setSelection(6,180006);
        frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("middle"));
        frame.editor()->send(SCI_UNDO); await(frame);
        require(originalRestored(),
            "native undo during hidden publication restores every original byte");
        frame.editor()->send(SCI_REDO);
        await(frame); frame.applyPage([] {}); await(frame);
        require(frame.document()->size() == 16 && frame.document()->read(0,16,bytes,error) && bytes == "prefixmiddletail",
            "cross-page native undo redo preserves hidden selection extents");
        click(frame,"撤销整页"); await(frame);
        frame.navigate(0); await(frame);
        frame.setSelection(6,180006);
        frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("discard"));
        wxKeyEvent undoKey(wxEVT_KEY_DOWN); undoKey.m_keyCode = 'Z';
        undoKey.SetControlDown(true);
        frame.editor()->GetEventHandler()->ProcessEvent(undoKey);
        await(frame); frame.applyPage([] {}); await(frame);
        require(originalRestored(),
            "immediate undo restores visible and hidden text");
        frame.dispatchCommand(CmdRedo);
        frame.dispatchCommand(CmdUndo); await(frame);
        require(originalRestored(),
            "queued menu redo and undo preserve the full document in input order");
        frame.navigate(frame.document()->size()); await(frame);
        const auto tailBegin = frame.page().begin;
        require(!frame.page().bytes.empty() && frame.page().end == original.size(),
            "wrapped EOF navigation retains the final screen row");
        frame.selectAll(); await(frame);
        require(frame.page().begin == tailBegin && frame.selectionRange().begin == 0 &&
            frame.selectionRange().end == original.size(),
            "select all from a wrapped tail retains its viewport and full endpoints");
        frame.editor()->send(SCI_SETWRAPMODE,SC_WRAP_NONE);
        frame.navigate(frame.document()->size()); await(frame);
        require(frame.page().begin == original.size() && frame.page().bytes.empty(),
            "unwrapped EOF navigation exposes an empty projection");
        frame.selectAll(); await(frame);
        require(frame.page().begin == 0 && frame.selectionRange().end == original.size(),
            "select all from empty EOF page exposes an editable projection");
        frame.exportSelection((root/"selected-export.txt").u8string()); await(frame);
        std::ifstream exported(root/"selected-export.txt",std::ios::binary);
        require(std::string(std::istreambuf_iterator<char>(exported),{}) == original,
            "selection export streams hidden pages without loading them into the control");
        frame.setSelection(6,180006);
        DiskSearchRequest query; query.inSelection = true; query.pattern = "x+";
        query.options.regex = true; query.action = DiskSearchRequest::Action::Mark;
        frame.search(query,false); await(frame);
        require(frame.marks().size() == 1 && frame.marks()[0].end == 180006,
            "selection-only search stores full cross-page mark range");
        frame.navigate(70000); await(frame);
        require(frame.editor()->send(SCI_INDICATORVALUEAT,8,10) != 0,"marks project into subsequent pages");
        frame.setSelection(6,180006);
        query.pattern = "x+"; query.replacement = "selected"; query.action = DiskSearchRequest::Action::ReplaceAll;
        frame.search(query,false); await(frame);
        require(frame.document()->read(0,18,bytes,error) && bytes == "prefixselectedtail",
            "selection-only replacement updates full selected range");
    }
    {
        const std::string text = "前缀"+std::string(80000,'x')+"中😀后缀";
        for (const auto &encoding : {"UTF-16 LE","UTF-32 BE","UTF-8 BOM"}) {
            const auto path = root/"selection-encoded";
            std::string encoded,error,expected;
            require(TextEncoding::encode(text,encoding,encoded,error),"encode global selection fixture");
            { std::ofstream out(path,std::ios::binary); out.write(encoded.data(),encoded.size()); }
            DiskEditorFrame frame(&parent,path.u8string(),(root/"selection-encoded-cache").u8string());
            frame.Show(); await(frame);
            // UTF-32 opens as binary until explicitly decoded.
            if (frame.page().text.find("前缀") != 0) {
                frame.gotoLine(1); await(frame);
            }
            frame.navigate(65000); await(frame);
            frame.selectAll(); await(frame);
            require(frame.selectionRange().begin == frame.document()->contentStart() &&
                frame.selectionRange().end == encoded.size(),"global text select-all excludes the source BOM");
            frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("替换😀"));
            await(frame); frame.applyPage([] {}); await(frame);
            std::string bytes;
            require(TextEncoding::encode("替换😀",encoding,expected,error) &&
                frame.document()->read(0,frame.document()->size(),bytes,error) && bytes == expected,
                "cross-page native typing preserves BOM and encodes full selection replacement");
            click(frame,"撤销整页"); await(frame);
            require(frame.document()->size() == encoded.size(),"encoded selection undo restores original size");
            for (size_t pos = 0;pos < encoded.size();) {
                const auto count = std::min(DiskDocument::PageBytes,encoded.size()-pos);
                require(frame.document()->read(pos,count,bytes,error) && bytes == encoded.substr(pos,count),
                    "encoded selection undo restores every original byte");
                pos += count;
            }
        }
    }
    std::fprintf(stderr,"[disk-ui] hidden edits complete\n");
    if (hiddenEditsOnly) return;
    }
    std::fprintf(stderr,"[disk-ui] operations start\n");
    {
        const auto path = root/"folder-draft.txt";
        { std::ofstream out(path,std::ios::binary); out << "saved cat tail"; }
        DiskEditorFrame frame(&parent,path.u8string(),(root/"folder-draft-cache").u8string());
        frame.Show(); await(frame);
        frame.editor()->send(SCI_SETTARGETRANGE,0,5);
        frame.editor()->send(SCI_REPLACETARGET,5,reinterpret_cast<intptr_t>("draft"));
        FolderSnapshot snapshot; std::string error;
        require(frame.captureFolderSnapshot(snapshot,error) && frame.document()->modified(),
            "folder capture includes uncommitted current page without saving original");
        FolderRequest request; request.root = root.u8string(); request.include = "folder-draft.txt";
        request.query.find = "draft"; request.query.replace = "updated";
        request.replacement = true; request.query.cancelled = request.cancelled = false;
        std::atomic<bool> cancel{false};
        const auto report = searchFolder(request,{snapshot},cancel);
        require(report.error.empty() && report.replacements.size() == 1,"draft directory search returns native replacement");
        frame.gotoResult(report.hits[0]); await(frame);
        require(frame.editor()->GetSelectedText() == "draft","dirty source result navigates by snapshot version");
        const auto &file = report.replacements[0];
        frame.editor()->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
        require(!frame.validateFolderSnapshot(file,error),"later page typing invalidates directory preview");
        frame.editor()->send(SCI_UNDO);
        require(frame.validateFolderSnapshot(file,error),"undoing page input restores the captured version");
        auto prepared = frame.prepareFolderSnapshot(file,error);
        require(prepared && frame.applyFolderSnapshot(*prepared,error),error.c_str());
        await(frame);
        require(frame.page().text == "updated cat tail","paged folder apply refreshes native view");
        click(frame,"撤销整页"); await(frame);
        require(frame.page().text == "draft cat tail","paged folder undo retains preceding unsaved draft");
        click(frame,"重做整页"); await(frame);
        require(frame.page().text == "updated cat tail","paged folder redo restores replacement");
    }
    {
        const auto path = root/"folder-result.txt";
        const std::string text = std::string(70000,'x')+"\r\n猫42 tail";
        std::string raw,error;
        require(TextEncoding::encode(text,"UTF-16 BE",raw,error),"encode folder navigation fixture");
        { std::ofstream out(path,std::ios::binary); out.write(raw.data(),raw.size()); }
        FolderRequest request; request.root = root.u8string(); request.include = "folder-result.txt";
        request.query.find = "猫42"; request.cancelled = request.query.cancelled = false;
        std::atomic<bool> cancel{false};
        const auto report = searchFolder(request,{},cancel);
        require(report.error.empty() && report.hits.size() == 1,"folder search produces encoded native result");
        DiskEditorFrame frame(&parent,path.u8string(),(root/"folder-result-cache").u8string());
        frame.gotoResult(report.hits.front());
        frame.Show(); await(frame);
        require(frame.editor()->GetSelectedText() == "猫42" && frame.page().begin == report.hits.front().start,
            "result arriving during async open selects raw encoded range beyond first page");
    }
    {
        const auto path = root/"full-search.txt";
        const std::string initial = "cat scatter CAT\r\n"+std::string(70000,'x')+"中😀 cat";
        { std::ofstream out(path,std::ios::binary); out << initial; }
        DiskEditorFrame frame(&parent,path.u8string(),(root/"search-cache").u8string());
        frame.Show(); await(frame);
        DiskSearchRequest request; request.pattern = "cat"; request.options.wholeWord = true;
        frame.search(request,false); await(frame);
        require(frame.searchResult().found && frame.searchResult().match.begin == 0 &&
            frame.editor()->GetSelectedText() == "cat","real disk find selects complete first match");
        frame.search(request,false); await(frame);
        require(frame.searchResult().match.begin == 12 && frame.editor()->GetSelectedText() == "CAT",
            "repeat search skips selected match and respects case/word options");
        require(frame.page().begin < frame.searchResult().match.begin &&
            frame.selectionRange().begin == 12 && frame.selectionRange().end == 15,
            "repeat search retains a full match inside its wrapped projection");
        request.action = DiskSearchRequest::Action::Previous;
        frame.search(request,false); await(frame);
        require(frame.searchResult().match.begin == 0,"real backward command selects prior match");
        frame.search(request,false); await(frame);
        require(frame.searchResult().wrapped && frame.searchResult().match.begin == initial.rfind("cat"),
            "backward command wraps across pages");
        request.action = DiskSearchRequest::Action::Count;
        frame.search(request,false); await(frame);
        require(frame.searchResult().count == 3 && frame.searchResult().matches.empty(),"real count dispatch scans entire file");
        request.action = DiskSearchRequest::Action::All;
        frame.search(request,false); await(frame);
        require(frame.searchResult().matches.size() == 3,"real all-results dispatch retains complete ranges");
        frame.selectMatch(frame.searchResult().matches[1]); await(frame);
        require(frame.editor()->GetSelectedText() == "CAT","result activation opens matching full-file range");
        request.action = DiskSearchRequest::Action::ReplaceOne; request.replacement = "dog";
        frame.search(request,false); await(frame);
        std::string checked,checkError;
        const std::string replacedPrefix = "cat scatter dog\r\n";
        require(frame.document()->modified() && frame.document()->read(0,replacedPrefix.size(),checked,checkError) &&
            checked == replacedPrefix && frame.selectionRange().begin == initial.rfind("cat") &&
            frame.editor()->GetSelectedText() == "cat",
            "replace-one edits only the selected occurrence and selects the next match");
        frame.convertEncoding("UTF-16 BE"); await(frame);
        std::string encodedPrefix;
        require(frame.document()->encoding() == "UTF-16 BE" &&
            TextEncoding::encode(replacedPrefix,"UTF-16 BE",encodedPrefix,checkError) &&
            frame.document()->read(0,encodedPrefix.size(),checked,checkError) && checked == encodedPrefix,
            "real whole-file conversion preserves the exact replacement bytes and encoding");
        click(frame,"撤销整页"); await(frame);
        require(frame.document()->encoding() == "UTF-8","real undo restores source encoding");
        click(frame,"重做整页"); await(frame);
        require(frame.document()->encoding() == "UTF-16 BE","real redo restores converted encoding");
        request.action = DiskSearchRequest::Action::ReplaceAll; request.replacement = "fox";
        frame.search(request,false); await(frame);
        request.pattern = "fox"; request.action = DiskSearchRequest::Action::Count;
        frame.search(request,false); await(frame);
        require(frame.searchResult().count == 2,"full replace-all preserves whole-word criteria after conversion");
        DiskSearchResults results(&frame,frame.searchResult());
        DiskSearchDialog dialog(&frame,request);
        bool regex = false,word = false,loop = false;
        for (auto *child : dialog.GetChildren()) if (auto *box = dynamic_cast<wxCheckBox *>(child)) {
            if (box->GetLabel() == "正则表达式") { box->SetValue(true); regex = true; }
            if (box->GetLabel() == "整词") { box->SetValue(false); word = true; }
            if (box->GetLabel() == "循环查找") { box->SetValue(false); loop = true; }
        }
        require(regex && word && loop && dialog.request().options.regex && !dialog.request().options.wholeWord &&
            !dialog.request().options.wrap,"actual full-file search controls produce requested settings");
    }
    {
        const auto path = root/"replace-semantics.txt";
        const std::string original = "cat dog cat\n";
        { std::ofstream out(path,std::ios::binary); out << original; }
        TestHost host; host.configPath = (root/"replace-settings").u8string();
        App app(host); host.observer = &app; app.start();
        auto settings = app.settings(); settings.replaceStops = true;
        require(app.setSettings(settings),"enable replace-without-next preference");
        DiskEditorFrame frame(&parent,path.u8string(),(root/"replace-cache").u8string(),false,false,0,1,&app);
        frame.Show(); await(frame);
        DiskSearchRequest request; request.pattern = "cat"; request.replacement = "kitten";
        request.action = DiskSearchRequest::Action::ReplaceOne;
        std::string bytes,error;
        const auto equals = [&](const std::string &expected) {
            return frame.document()->size() == expected.size() &&
                frame.document()->read(0,expected.size(),bytes,error) && bytes == expected;
        };
        frame.setSelection(0,3); frame.search(request,false); await(frame);
        require(equals("kitten dog cat\n") && frame.selectionAnchor() == 6 && frame.selectionCaret() == 6,
            "replaceStops keeps the caret after the replacement without selecting another match");
        click(frame,"撤销整页"); await(frame);
        require(equals(original),"selected replacement is exactly one disk undo");
        frame.setSelection(4,4);
        const auto undoCount = frame.document()->undoCount();
        frame.search(request,false); await(frame);
        require(equals(original) && frame.document()->undoCount() == undoCount &&
            frame.selectionRange().begin == 8 && frame.selectionRange().end == 11,
            "replace on a nonmatch first selects the next occurrence without changing text");
        frame.setUserReadOnly(true);
        request.action = DiskSearchRequest::Action::ReplaceAll; frame.search(request,false); await(frame);
        require(equals(original) && frame.document()->undoCount() == undoCount,
            "read-only text search cannot publish replacements");
        frame.setUserReadOnly(false);
        settings.replaceStops = false;
        require(app.setSettings(settings),"restore replace-and-find-next preference");
        request.action = DiskSearchRequest::Action::ReplaceOne;
        frame.setSelection(0,3); frame.search(request,false); await(frame);
        require(equals("kitten dog cat\n") && frame.selectionRange().begin == 11 &&
            frame.selectionRange().end == 14,
            "replacement growth shifts and selects the next original occurrence");
        click(frame,"撤销整页"); await(frame);
        request.options.regex = true; request.pattern = "(c)(at)"; request.replacement = "$2$1";
        frame.setSelection(0,3); frame.search(request,false); await(frame);
        require(equals("atc dog cat\n") && frame.selectionRange().begin == 8 &&
            frame.selectionRange().end == 11,
            "selected regex replacement expands captures and finds the next match");
    }
    {
        const auto path = root/"hash-draft.txt";
        std::string encoded,error;
        require(TextEncoding::encode("original","UTF-16 LE",encoded,error),"encode real hashing control fixture");
        { std::ofstream out(path,std::ios::binary); out.write(encoded.data(),encoded.size()); }
        DiskEditorFrame frame(&parent,path.u8string(),(root/"hash-cache").u8string());
        frame.Show(); await(frame);
        const std::string draft = "draft\r\n中😀";
        frame.editor()->send(SCI_CLEARALL); frame.editor()->send(SCI_ADDTEXT,draft.size(),reinterpret_cast<intptr_t>(draft.data()));
        std::string value;
        bool completed = false;
        frame.computeHash(StreamArtifacts::Hash::Sha256,[&](const std::string &hash,const std::string &e) {
            completed = true; value = hash; error = e;
        });
        require(frame.busy() && frame.editor()->send(SCI_GETREADONLY),"draft file hash runs in worker with editor held stable");
        await(frame);
        require(completed && error.empty() && value == "f50bf3d14a35edb83ef43fc48fe3ea79eaf6d601cbd74d0ff13d3d59e9dd7892" &&
            frame.document()->modified(),"real full-file hash includes previously unapplied UTF16 draft and BOM");
        std::ifstream input(path,std::ios::binary);
        const std::string disk((std::istreambuf_iterator<char>(input)),{});
        require(disk == encoded,"hash operation leaves original saved file untouched");
        input.close();
        frame.editor()->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
        std::shared_ptr<StreamArtifacts::PrintSnapshot> source;
        frame.preparePrintSnapshot([&](auto snapshot,const std::string &e) { source = std::move(snapshot); error = e; });
        await(frame);
        std::string text;
        require(source && error.empty() && source->window(0,65536,text,error) && text == draft+"!",
            "actual full print workflow applies draft before making immutable spool");
        frame.editor()->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("?"));
        require(source->window(0,65536,text,error) && text == draft+"!",
            "future page input does not mutate existing print preview snapshot");
    }
    {
        const auto a = root/"comparison-left",b = root/"comparison-right";
        const auto left = std::string("prefix\n")+std::string(180000,'L')+"中😀\nend";
        const auto right = std::string("prefix\nshort\nend");
        std::ofstream(a,std::ios::binary) << left; std::ofstream(b,std::ios::binary) << right;
        DiskComparisonFrame frame(&parent,a.u8string(),b.u8string(),(root/"compare-cache").u8string());
        frame.Show();
        auto wait = [&] {
            const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(20);
            while (frame.busy() && std::chrono::steady_clock::now() < deadline) {
                wxYieldIfNeeded(); frame.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            require(!frame.busy(),"disk comparison background task completes while GUI dispatches");
        };
        require(frame.busy() && frame.editor(0)->send(SCI_GETREADONLY),"comparison snapshots load asynchronously into read-only pages");
        int heartbeat = 0; wxTheApp->CallAfter([&] { ++heartbeat; }); wait();
        require(heartbeat == 1 && frame.comparison() && frame.comparison()->hunks().size() == 1 &&
            frame.pageData(0).begin == 7 && frame.editor(0)->send(SCI_GETLENGTH) == 65536,
            "real comparison displays only the bounded selected-hunk page");
        frame.page(0,true); wait();
        require(frame.pageData(0).begin == 65543 && frame.editor(0)->send(SCI_GETLENGTH) == 65536,
            "real comparison can browse a hunk longer than a page");
        frame.select(0); wait();
        auto press = [&](const wxString &label) {
            for (auto *child : frame.GetChildren()) if (auto *button = dynamic_cast<wxButton *>(child)) {
                if (button->GetLabel() != label) continue;
                wxCommandEvent e(wxEVT_BUTTON,button->GetId()); button->GetEventHandler()->ProcessEvent(e); return;
            }
            require(false,"comparison command button exists");
        };
        press("选定块 左 → 右"); wait();
        require(frame.comparison()->hunks().empty() && frame.comparison()->document(1).modified(),
            "real selected-hunk button merges full text beyond the loaded page");
        press("撤销右侧"); wait(); require(frame.comparison()->hunks().size() == 1,"real comparison undo restores differences");
        press("重做右侧"); wait(); require(frame.comparison()->hunks().empty(),"real comparison redo restores merged snapshot");
        press("保存右侧"); wait();
        std::ifstream input(b,std::ios::binary); const std::string saved(std::istreambuf_iterator<char>(input),{});
        require(saved == left && !frame.comparison()->document(1).modified(),"real comparison save publishes exact merged bytes");
        std::string current = "before\nend",baseline = current;
        DiskComparisonFrame virtualFrame(&parent,"当前文档",b.u8string(),(root/"virtual-cache").u8string(),
            [&](const std::string &expected,const std::string &text,std::string &error) {
                if (expected != current) { error = "current buffer changed"; return false; }
                current = text; return true;
            },baseline);
        virtualFrame.Show();
        auto waitVirtual = [&] {
            const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(20);
            while (virtualFrame.busy() && std::chrono::steady_clock::now() < deadline) {
                wxYieldIfNeeded(); virtualFrame.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            require(!virtualFrame.busy() && virtualFrame.comparison(),"virtual-buffer comparison finishes");
        };
        waitVirtual(); virtualFrame.action("全部 右 → 左"); waitVirtual(); virtualFrame.action("保存左侧"); waitVirtual();
        require(current == left && !virtualFrame.comparison()->document(0).modified(),"large comparison applies snapshot to its owning current editor");
        virtualFrame.action("撤销左侧"); waitVirtual();
        current = "external buffer edit"; virtualFrame.action("保存左侧"); waitVirtual();
        require(current == "external buffer edit" && virtualFrame.comparison()->document(0).modified(),
            "current-buffer compare refuses to overwrite later editor changes");
    }
    {
        DiskEditorFrame frame(&parent,textPath.u8string(),(root/"cache").u8string());
        frame.Show();
        require(frame.busy() && frame.editor()->send(SCI_GETREADONLY),"load runs in worker and editing is disabled until completion");
        int heartbeat = 0;
        wxTheApp->CallAfter([&] { ++heartbeat; });
        await(frame);
        require(heartbeat == 1 && frame.document() && !frame.page().bytes.empty() &&
            frame.page().bytes.size() <= DiskDocument::PageBytes,
            "GUI event executes during background loading and only one bounded page is installed");
        require(frame.editor()->send(SCI_GETLENGTH) == static_cast<intptr_t>(frame.page().bytes.size()) &&
            frame.editor()->send(SCI_GETWRAPMODE) == SC_WRAP_CHAR,
                "real editor bounds very long lines and wraps text");
        frame.editor()->send(SCI_SETWRAPMODE,SC_WRAP_NONE); frame.navigate(0); await(frame);
        require(frame.page().begin == 0 && frame.page().bytes.size() == DiskDocument::PageBytes,
            "unwrapped paging installs exactly one raw page for byte-navigation regressions");
        const auto text = std::string("中 edited\n")+std::string(65530,'y');
        frame.editor()->send(SCI_CLEARALL); frame.editor()->send(SCI_ADDTEXT,text.size(),reinterpret_cast<intptr_t>(text.data()));
        bool applied = false;
        frame.applyPage([&] { applied = true; });
        await(frame);
        std::string bytes,error;
        require(applied && frame.document()->modified() && frame.document()->read(0,13,bytes,error) &&
                bytes == text.substr(0,13),"actual page edit commits to disk extents");
        require(fs::exists(fs::u8path(frame.document()->manifest())),"page application creates crash recovery before GUI success");
        click(frame,"撤销整页"); await(frame);
        require(frame.page().text == std::string(65536,'x'),"real page undo command restores initial disk contents");
        click(frame,"重做整页"); await(frame);
        require(frame.page().text.find("中 edited\n") == 0,"real page redo command restores edited extents");
        frame.gotoLine(2,3); await(frame);
        require(frame.page().begin == 13 && frame.page().text.front() == 'y',"real global line/Unicode-column jump loads noninitial page");
        click(frame,"双视图"); await(frame);
        require(frame.views()->dual() && frame.views()->secondary()->GetDocPointer() != frame.editor()->GetDocPointer(),
            "disk page dual views hold separate page buffers");
        const auto originalPage = frame.page().text;
        click(frame,"录制宏");
        frame.editor()->send(SCI_GOTOPOS,0);
        frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("M"));
        click(frame,"停止录制");
        frame.editor()->send(SCI_UNDO);
        click(frame,"回放宏");
        await(frame);
        require(frame.macroError().empty() && frame.document()->read(13,1,bytes,error) && bytes == "M" &&
            frame.selectionCaret() == 14,"page navigation records global coordinates and replays owned text at that coordinate");
        click(frame,"撤销整页"); await(frame);
        frame.navigate(13); await(frame);
        require(frame.editor()->GetText().utf8_string() == originalPage,"navigation macro playback is one disk undo action");
        frame.navigate(65536); await(frame);
        require(frame.page().begin == 65536 && frame.editor()->send(SCI_GETLENGTH) == 65536,"real next-page navigation reads edited document range");
        frame.findBytes("中😀",0); await(frame);
        require(frame.page().text.find("中😀") == 0 && frame.page().begin > 190000,"background full-file search jumps to nonloaded text");
        click(frame,"保存"); await(frame);
        require(!frame.document()->modified() && fs::exists(root/"long.txt.bak"),"real save command streams edited file and creates backup");
        frame.editor()->send(SCI_GOTOPOS,0);
        const std::string more = "extra";
        frame.editor()->send(SCI_INSERTTEXT,0,reinterpret_cast<intptr_t>(more.data()));
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(3);
        while (std::chrono::steady_clock::now() < deadline && (!frame.document() || !frame.document()->modified())) {
            wxYieldIfNeeded(); frame.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        await(frame);
        require(frame.document()->modified() && fs::exists(fs::u8path(frame.document()->manifest())),
            "unapplied current-page input automatically becomes durable recovery");
        // Scope teardown retains the modified recovery; no UI save/discard prompt is invoked.
    }
    wxYieldIfNeeded();
    const auto recovered = DiskDocument::recoveryFiles((root/"cache").u8string());
    require(recovered.size() == 1,"actual window teardown retains unsaved disk recovery");
    std::string error;
    auto disk = DiskDocument::recover(recovered[0],error);
    std::string restored; uint64_t offset = 0;
    DiskDocument::Progress progress;
    require(!!disk && disk->find("extra",0,offset,progress,error) && offset != std::numeric_limits<uint64_t>::max(),
        "actual window restart recovers automatically saved current input");
    disk->discard(); disk.reset();
    const auto gotoPath = root/"goto.txt";
    {
        std::ofstream out(gotoPath,std::ios::binary);
        out << "first\r\n中😀 third\nlast";
    }
    {
        DiskEditorFrame frame(&parent,gotoPath.u8string(),(root/"cache").u8string(),false,false,2,2);
        frame.Show(); await(frame);
        require(frame.selectionCaret() == 10 && frame.page().begin <= 10 && frame.page().end > 14 &&
            frame.editor()->send(SCI_GETCURRENTPOS) == static_cast<intptr_t>(10-frame.page().begin) &&
            frame.page().text.substr(10-frame.page().begin).find("😀 third") == 0,
            "startup line and column apply after asynchronous disk opening");
        frame.replaceRegex("third","changed"); await(frame);
        require(frame.page().text.find("changed") != std::string::npos && frame.document()->modified(),
            "real full-regex UI dispatch publishes and refreshes current page");
    }
    const auto hexPath = root/"bytes.bin";
    {
        std::ofstream out(hexPath,std::ios::binary); const std::string data("\xff\0AB",4); out.write(data.data(),data.size());
    }
    {
        DiskEditorFrame frame(&parent,hexPath.u8string(),(root/"cache").u8string());
        frame.Show(); await(frame);
        require(frame.document() && frame.page().text == "FF 00 41 42" && frame.editor()->send(SCI_GETWRAPMODE) == SC_WRAP_NONE,
                "binary file opens editable hex bytes with absolute offsets");
        const std::string hex = "FE 00 41 42";
        frame.editor()->send(SCI_CLEARALL); frame.editor()->send(SCI_ADDTEXT,hex.size(),reinterpret_cast<intptr_t>(hex.data()));
        bool applied = false; frame.applyPage([&] { applied = true; }); await(frame);
        std::string bytes;
        require(applied && frame.document()->read(0,4,bytes,error) && bytes == std::string("\xfe\0AB",4),
                "actual hex edit writes exact binary including NUL");
        frame.findBytes(std::string("\0A",2),0); await(frame);
        require(frame.page().begin == 1 && frame.page().text == "00 41 42","hex search jumps to exact raw-byte offset");
        DiskByteRequest query; query.pattern = "?? 41"; query.options.wrap = true;
        query.action = DiskSearchRequest::Action::Count;
        frame.searchBytes(query,false); await(frame);
        require(frame.searchResult().count == 1 && frame.searchResult().matches.empty(),"hex UI count scans raw bytes");
        query.action = DiskSearchRequest::Action::Previous;
        frame.searchBytes(query,false); await(frame);
        require(frame.searchResult().found && frame.selectionAnchor() == 1 && frame.selectionCaret() == 3,
            "reverse hex search selects complete raw-byte match");
        query.action = DiskSearchRequest::Action::ReplaceOne; query.replacement = "EE FF";
        frame.searchBytes(query,false); await(frame);
        require(frame.document()->read(0,4,bytes,error) && bytes == std::string("\xfe\xee\xff""B",4),
            "replace current hex match does not skip to the following candidate");
        click(frame,"撤销整页"); await(frame); frame.setSelection(1,3); await(frame);
        query.inSelection = true; query.pattern = "00";
        query.action = DiskSearchRequest::Action::ReplaceAll; query.replacement = "DE AD";
        frame.searchBytes(query,false); await(frame);
        require(frame.document()->read(0,5,bytes,error) && bytes == std::string("\xfe\xde\xad""AB",5),
            "hex selection replacement preserves outside bytes and allows growth");
        click(frame,"撤销整页"); await(frame);
        require(frame.document()->read(0,4,bytes,error) && bytes == std::string("\xfe\0AB",4),
            "hex query replacement is one disk undo");
        query.inSelection = false; query.hex = false; query.encoding = "UTF-8";
        query.pattern = "AB"; query.replacement = "中"; query.action = DiskSearchRequest::Action::ReplaceOne;
        frame.navigate(0); await(frame); frame.searchBytes(query,false); await(frame);
        require(frame.document()->read(0,5,bytes,error) && bytes == std::string("\xfe\0",2)+"中",
            "hex text replacement encodes explicit UTF-8 without BOM");
    }
    wxYieldIfNeeded();
    std::string bytes;
    require(!DiskEditorUI::parseHex("0 F",bytes,error) && !DiskEditorUI::parseHex("GG",bytes,error) &&
            DiskEditorUI::parseHex("00 ff\r\n41",bytes,error) && bytes == std::string("\0\xff""A",3),
            "hex parser rejects partial or invalid bytes and accepts whitespace");
    struct RoutedHost : TestHost {
        std::vector<std::string> routed;
        OpenRoute routeOpen(const std::string &path,bool) override {
            if (!needsDiskDocument(path)) return OpenRoute::Ordinary;
            routed.push_back(path); return OpenRoute::Handled;
        }
    };
    {
        RoutedHost host; App app(host); host.observer = &app; app.start();
        app.openPath(hexPath.u8string());
        require(host.routed.size() == 1 && host.text().empty() && app.documents().size() == 1 &&
                app.recentFiles().front() == hexPath.u8string(),"shared open dispatch routes binary away from normal whole-file editor");
    }
    fs::remove_all(root);
    std::fprintf(stderr,"[disk-ui] operations complete\n");
}
