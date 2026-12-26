#pragma once
#include "DiskClipboardTests.h"
#include "DiskWholeSelectionTests.h"
#include "DiskVirtualSelectionTests.h"
#include "NativePasteTests.h"
#include "SharedClipboardTests.h"
#ifdef __WXOSX_COCOA__
void nativeEditorSelectionClick(NativeEditor *editor,int x,int y,bool control,int clicks);
#endif
template<class Wait,class Click>
void runDiskSelectionTests(const std::filesystem::path &root,wxWindow *parent,Wait await,Click click) {
    runDiskClipboardTests(root,parent);
    runDiskWholeSelectionTests(root);
    runNativePasteTests(parent);
    runSharedClipboardTests(root,parent,await);
    runDiskVirtualSelectionTests(root,parent,await,click);
    const std::string initial = "word 中文 word\n"+std::string(70000,'x')+"\nword 中文 word\n";
    for (const auto *codec : {"UTF-8 BOM","UTF-16 LE","GB18030"}) {
        const auto path = root/(std::string("selection-")+codec+".txt");
        std::string bytes,error;
        require(TextEncoding::encode(initial,codec,bytes,error),"selection fixture encodes");
        { std::ofstream out(path,std::ios::binary); out.write(bytes.data(),bytes.size()); }
        DiskEditorFrame frame(parent,path.u8string(),(root/"selection-cache").u8string());
        frame.Show(); await(frame);
        if (frame.document()->encoding() != codec) { frame.reinterpretAs(codec); await(frame); }
        TestHost reference;
        reference.configPath = (root/(std::string("selection-reference-")+codec)).u8string();
        App app(reference); reference.observer = &app; app.start(); reference.text(initial.c_str());
        const auto read = [&](uint64_t from,uint64_t end,std::string &raw) {
            raw.clear();
            while (from < end) {
                std::string part;
                if (!frame.document()->read(from,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,end-from)),part,error)) return false;
                from += part.size(); raw += part;
            }
            return true;
        };
        const auto utf8 = [&](uint64_t position) {
            std::string raw,text; size_t consumed = 0;
            require(read(frame.document()->contentStart(),position,raw) &&
                TextEncoding::decodeAvailable(raw,codec,text,consumed,error),"selection source position decodes");
            return static_cast<intptr_t>(text.size());
        };
        const auto compare = [&] {
            const auto selection = frame.globalSelections();
            require(selection.ranges.size() == static_cast<size_t>(reference.sci(SCI_GETSELECTIONS)),
                "global occurrence count matches native control");
            for (size_t i = 0;i < selection.ranges.size();++i)
                require(utf8(selection.ranges[i].anchor) == reference.sci(SCI_GETSELECTIONNANCHOR,i) &&
                    utf8(selection.ranges[i].caret) == reference.sci(SCI_GETSELECTIONNCARET,i),
                    "global occurrence order direction and encoding offsets match native");
            require(selection.main == static_cast<size_t>(reference.sci(SCI_GETMAINSELECTION)),
                "global occurrence main selection matches native");
        };
        // Original Select All first expands an empty main selection, then selects each match.
        frame.occurrenceCommand(CmdSelectAllOccurrences); await(frame);
        app.onCommand(CmdSelectAllOccurrences); compare();
        frame.occurrenceCommand(CmdSelectAllOccurrences); await(frame);
        app.onCommand(CmdSelectAllOccurrences); compare();
        require(frame.globalSelections().ranges.size() == 4,"occurrences include both unloaded pages");
        frame.occurrenceCommand(CmdSelectNextOccurrence); await(frame);
        app.onCommand(CmdSelectNextOccurrence); compare();
        frame.occurrenceCommand(CmdSelectAllOccurrences); await(frame);
        app.onCommand(CmdSelectAllOccurrences); compare();
        frame.replaceSelectionText("替换");
        await(frame);
        reference.type(0x66ff); reference.type(0x6362);
        std::string raw,text; size_t consumed = 0;
        require(read(frame.document()->contentStart(),frame.document()->size(),raw) &&
            TextEncoding::decodeAvailable(raw,codec,text,consumed,error) && text == reference.text(),
            "multi replacement updates every page atomically in original encoding");
        compare();
        // ReplaceSel API is distinct from keyboard input: auxiliary ranges are cleared,
        // then only the main caret receives text.
        frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("API")); await(frame);
        reference.sci(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("API"));
        require(read(frame.document()->contentStart(),frame.document()->size(),raw) &&
            TextEncoding::decodeAvailable(raw,codec,text,consumed,error) && text == reference.text(),
            "ReplaceSel API retains native clear-all insert-at-main semantics");
        compare();
        click(frame,"撤销整页"); await(frame); reference.sci(SCI_UNDO);
        // Undo restores bytes; subsequent commands choose a new main selection.
        // Typing, deletion and horizontal movement use all global carets.
        frame.navigate(frame.document()->contentStart()); await(frame);
        frame.setSelection(frame.document()->contentStart(),frame.document()->contentStart()+
            (std::string(codec).compare(0,6,"UTF-16") == 0 ? 4 : std::string(codec) == "GB18030" ? 4 : 6));
        reference.sci(SCI_SETSEL,0,6);
        frame.occurrenceCommand(CmdSelectAllOccurrences); await(frame); app.onCommand(CmdSelectAllOccurrences);
        compare();
        frame.nativeNavigation(SCI_CHARLEFT); await(frame); reference.sci(SCI_CHARLEFT); compare();
        frame.nativeNavigation(SCI_DELETEBACK); await(frame); reference.sci(SCI_DELETEBACK);
        require(read(frame.document()->contentStart(),frame.document()->size(),raw) &&
            TextEncoding::decodeAvailable(raw,codec,text,consumed,error) && text == reference.text(),
            "multi backspace preserves native Unicode character boundaries");
        compare();
        click(frame,"撤销整页"); await(frame);
        reference.sci(SCI_UNDO);
        // Macro performs whole-file occurrences followed by replacement in one undo.
        frame.navigate(frame.document()->contentStart()); await(frame);
        click(frame,"撤销整页"); await(frame);
        reference.text(initial.c_str());
        frame.navigate(frame.document()->contentStart()); await(frame);
        MacroStep occurrence; occurrence.kind = 1; occurrence.message = CmdSelectAllOccurrences;
        MacroStep replacement; replacement.message = SCI_REPLACESEL; replacement.w = 1; replacement.text = "done";
        require(frame.setMacro({occurrence,occurrence,replacement}),"full occurrence macro imports");
        frame.playMacro(); await(frame);
        require(frame.macroError().empty(),"full occurrence macro completes");
        app.onCommand(CmdSelectAllOccurrences); app.onCommand(CmdSelectAllOccurrences);
        for (const char c : std::string("done")) reference.type(c);
        require(read(frame.document()->contentStart(),frame.document()->size(),raw) &&
            TextEncoding::decodeAvailable(raw,codec,text,consumed,error) && text == reference.text(),
            "kind1 occurrence macro edits whole document");
        const auto expected = text;
        reference.text(initial.c_str());
        require(app.saveNamedMacro("多选输入",{occurrence,occurrence,replacement}) && app.runNamedMacro("多选输入") &&
            reference.text() == expected,"shared typed-input macro preserves all selections in ordinary editor");
        click(frame,"撤销整页"); await(frame);
        require(read(0,frame.document()->size(),raw) && raw == bytes,
            "full multi-selection macro undo restores byte-identical original");
        const auto previousTyping = frame.editor()->send(SCI_GETADDITIONALSELECTIONTYPING);
        for (bool typing : {false,true}) for (auto message : {SCI_CUT,SCI_LINECUT}) {
            reference.text(initial.c_str());
            frame.navigate(frame.document()->contentStart()); await(frame);
            std::string wordBytes;
            require(encodeDiskFragment("word",codec,wordBytes,error),"clipboard GUI word encodes");
            frame.setSelection(frame.document()->contentStart(),frame.document()->contentStart()+wordBytes.size());
            reference.sci(SCI_SETSEL,0,4);
            frame.occurrenceCommand(CmdSelectAllOccurrences); await(frame); app.onCommand(CmdSelectAllOccurrences);
            frame.editor()->send(SCI_SETADDITIONALSELECTIONTYPING,typing);
            reference.sci(SCI_SETADDITIONALSELECTIONTYPING,typing);
            if (message == SCI_CUT) frame.copySelection(true); else frame.nativeNavigation(message);
            await(frame); reference.sci(message);
            require(read(frame.document()->contentStart(),frame.document()->size(),raw) &&
                TextEncoding::decodeAvailable(raw,codec,text,consumed,error) && text == reference.text(),
                "GUI staged ordinary and line cuts preserve native auxiliary typing semantics across pages");
            compare();
            click(frame,"撤销整页"); await(frame);
            require(read(0,frame.document()->size(),raw) && raw == bytes,
                "GUI staged clipboard cut has exactly one byte-identical undo");
        }
        frame.editor()->send(SCI_SETADDITIONALSELECTIONTYPING,previousTyping);
        reference.sci(SCI_SETADDITIONALSELECTIONTYPING,previousTyping);
        const auto completedWorker = [&] {
            const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(20);
            while (!frame.backgroundDone() && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            require(frame.backgroundDone(),"selection worker completes before deliberate delayed GUI callback");
        };
        reference.text(initial.c_str());
        frame.navigate(frame.document()->contentStart()); await(frame);
        std::string selectedWord;
        require(encodeDiskFragment("word",codec,selectedWord,error),"cancelled clipboard word encodes");
        frame.setSelection(frame.document()->contentStart(),frame.document()->contentStart()+selectedWord.size());
        reference.sci(SCI_SETSEL,0,4);
        frame.occurrenceCommand(CmdSelectAllOccurrences); await(frame); app.onCommand(CmdSelectAllOccurrences);
        const auto versionBeforeClipboard = frame.document()->version();
        require(wxTheClipboard->Open() && wxTheClipboard->SetData(new wxTextDataObject("cancel-before")),
            "clipboard cancel sentinel writes"); wxTheClipboard->Close();
        frame.copySelection(true); completedWorker();
        click(frame,"取消后台任务"); frame.poll(); await(frame);
        wxTextDataObject cancelledClipboard;
        require(wxTheClipboard->Open() && wxTheClipboard->GetData(cancelledClipboard),"cancelled clipboard reads"); wxTheClipboard->Close();
        require(cancelledClipboard.GetText() == "cancel-before" && frame.document()->version() == versionBeforeClipboard,
            "cancelling after staged cut completes preserves both document and system clipboard");
        compare();
        frame.transformText(CmdEolCRLF); completedWorker();
        click(frame,"取消后台任务"); frame.poll(); await(frame); app.onCommand(CmdEolCRLF);
        require(read(frame.document()->contentStart(),frame.document()->size(),raw) &&
            TextEncoding::decodeAvailable(raw,codec,text,consumed,error) && text == reference.text() &&
            frame.page().text.find("\r\n") != std::string::npos,
            "late cancellation refreshes completed whole conversion");
        compare();
        click(frame,"撤销整页"); await(frame);
        require(read(0,frame.document()->size(),raw) && raw == bytes,"late cancelled whole conversion has one undo");
        reference.text(initial.c_str());
        frame.navigate(frame.document()->contentStart()); await(frame);
        frame.setSelection(frame.document()->contentStart(),frame.document()->contentStart()+selectedWord.size());
        reference.sci(SCI_SETSEL,0,4);
        frame.occurrenceCommand(CmdSelectAllOccurrences); await(frame); app.onCommand(CmdSelectAllOccurrences);
        for (const auto &pair : {std::pair<unsigned,unsigned>{SCI_SETTABWIDTH,SCI_GETTABWIDTH},
                {SCI_SETINDENT,SCI_GETINDENT},{SCI_SETUSETABS,SCI_GETUSETABS},
                {SCI_SETTABINDENTS,SCI_GETTABINDENTS},{SCI_SETBACKSPACEUNINDENTS,SCI_GETBACKSPACEUNINDENTS}})
            reference.sci(pair.first,frame.editor()->send(pair.second));
        frame.nativeNavigation(SCI_TAB); completedWorker(); frame.poll(); completedWorker();
        click(frame,"取消后台任务"); frame.poll(); await(frame); reference.sci(SCI_TAB);
        require(read(frame.document()->contentStart(),frame.document()->size(),raw) &&
            TextEncoding::decodeAvailable(raw,codec,text,consumed,error),"late native edit output decodes");
        if (text != reference.text()) {
            const auto expected = reference.text();
            size_t mismatch = 0;
            while (mismatch < text.size() && mismatch < expected.size() && text[mismatch] == expected[mismatch]) ++mismatch;
            std::cerr << "late-native " << codec << " error " << frame.macroError() << " first mismatch " << mismatch
                << " actual " << text.substr(mismatch,30) << " expected " << expected.substr(mismatch,30)
                << " sizes " << text.size() << ',' << expected.size() << std::endl;
        }
        require(text == reference.text(),
            "late cancellation retains and refreshes published native multi edit");
        compare();
        click(frame,"撤销整页"); await(frame);
        require(read(0,frame.document()->size(),raw) && raw == bytes,"late cancelled native multi edit has one undo");
        DiskSelections one; one.ranges = {{frame.document()->contentStart(),frame.document()->contentStart()+4}};
        DiskSelections result; DiskDocument::Progress progress; ResourceLimits limits;
        limits.selectionCount = 1;
        require(!selectDiskOccurrences(*frame.document(),one,true,result,limits,progress,error) && result.empty(),
            "occurrence budget fails without publishing partial selections");
        progress.cancel = true;
        DiskNavigationRequest edit; edit.message = SCI_REPLACESEL; edit.text = "cancelled";
        require(!editDiskSelections(*const_cast<DiskDocument *>(frame.document()),one,edit,result,limits,progress,error) &&
            read(0,frame.document()->size(),raw) && raw == bytes,
            "cancelled multi-edit preserves exact source bytes");
        frame.navigate(frame.document()->contentStart()); await(frame);
        frame.occurrenceCommand(CmdSelectAllOccurrences); await(frame);
        frame.occurrenceCommand(CmdSelectAllOccurrences); await(frame);
        const auto primary = frame.globalSelections();
        frame.setDual(true); await(frame); frame.activatePane(true); await(frame);
        DiskSearchRequest query; query.pattern = "中文"; query.options.matchCase = true;
        frame.search(query,false); await(frame);
        frame.occurrenceCommand(CmdSelectAllOccurrences); await(frame);
        require(frame.globalSelections().ranges.size() == 2,"secondary pane has independent global selection");
        frame.activatePane(false); await(frame);
        require(frame.globalSelections().ranges.size() == primary.ranges.size() &&
            frame.selectionCaret() == primary.ranges[primary.main].caret,
            "switching panes retains primary full-document multi-selection and main caret");
        const auto type = [&](int character) {
            wxKeyEvent event(wxEVT_CHAR); event.m_keyCode = character; event.m_uniChar = character;
            frame.editor()->GetEventHandler()->ProcessEvent(event);
        };
        type('Q'); type('W'); await(frame);
        auto typed = initial;
        for (size_t p = 0;(p = typed.find("word",p)) != std::string::npos;p += 2) typed.replace(p,4,"QW");
        require(read(frame.document()->contentStart(),frame.document()->size(),raw) &&
            TextEncoding::decodeAvailable(raw,codec,text,consumed,error) && text == typed,
            "rapid multi-caret typing is queued in order while atomic edit is busy");
        click(frame,"撤销整页"); await(frame); click(frame,"撤销整页"); await(frame);
        require(read(0,frame.document()->size(),raw) && raw == bytes,"queued typed characters each remain undoable");
    }
    for (const auto *codec : {"UTF-8 BOM","UTF-16 LE","GB18030"}) {
        const auto path = root/(std::string("native-multiple-")+codec+".txt");
        const std::string middle = [&] {
            std::string text;
            for (int i = 0;i < 1000;++i) text += "untouched 中文 "+std::string(90,'x')+"\r\n";
            return text;
        }();
        const std::string initial = "  word 中文   \r\nhead\r\n"+middle+"tail\r\n  word 中文   \r\n";
        std::string bytes,error;
        require(TextEncoding::encode(initial,codec,bytes,error),"native multi fixture encodes");
        { std::ofstream out(path,std::ios::binary); out.write(bytes.data(),bytes.size()); }
        DiskEditorFrame frame(parent,path.u8string(),(root/"native-multi-cache").u8string());
        frame.Show(); await(frame);
        if (frame.document()->encoding() != codec) { frame.reinterpretAs(codec); await(frame); }
        TestHost reference; App app(reference); reference.observer = &app; app.start(); reference.text(initial.c_str());
        frame.editor()->send(SCI_SETEOLMODE,SC_EOL_CRLF); reference.sci(SCI_SETEOLMODE,SC_EOL_CRLF);
        for (auto *editor : {frame.editor(),reference.editors[reference.current-1]}) {
            editor->send(SCI_SETTABWIDTH,4); editor->send(SCI_SETINDENT,4); editor->send(SCI_SETUSETABS,0);
            editor->send(SCI_SETTABINDENTS,1); editor->send(SCI_SETBACKSPACEUNINDENTS,1);
            editor->send(SCI_SETWRAPMODE,SC_WRAP_NONE);
        }
        const auto readAll = [&](std::string &raw) {
            raw.clear();
            for (uint64_t p = 0;p < frame.document()->size();) {
                std::string part;
                if (!frame.document()->read(p,static_cast<size_t>(std::min<uint64_t>(
                        DiskDocument::PageBytes,frame.document()->size()-p)),part,error)) return false;
                raw += part; p += part.size();
            }
            return true;
        };
        const auto select = [&] {
            frame.navigate(frame.document()->contentStart()); await(frame);
            frame.setSelection(frame.document()->contentStart(),frame.document()->contentStart());
            DiskSearchRequest query; query.pattern = "word"; query.options.matchCase = true;
            frame.search(query,false); await(frame);
            frame.occurrenceCommand(CmdSelectAllOccurrences); await(frame);
            reference.sci(SCI_SETSEL,2,6); app.onCommand(CmdSelectAllOccurrences);
            reference.sci(SCI_CHOOSECARETX);
            require(frame.globalSelections().ranges.size() == 2,"native multi fixture selects unloaded second range");
        };
        unsigned currentCommand = 0;
        const auto compare = [&] {
            std::string raw,text; size_t consumed = 0;
            require(readAll(raw) &&
                TextEncoding::decodeAvailable(raw.substr(frame.document()->contentStart()),codec,text,consumed,error),
                "native multi edit output decodes");
            if (text != reference.text()) {
                const auto expected = reference.text();
                const auto diff = std::mismatch(text.begin(),text.end(),expected.begin(),expected.end()).first-text.begin();
                std::cerr << "native multi codec=" << codec << " command=" << currentCommand << " diff=" << diff <<
                    " actualSize=" << text.size() << " expectedSize=" << expected.size() << "\nactual=" <<
                    text.substr(diff,80) << "\nexpected=" << expected.substr(diff,80) << '\n';
            }
            require(text == reference.text(),"native multi edit matches full native document through source gaps");
            const auto selections = frame.globalSelections();
            if (selections.ranges.size() != static_cast<size_t>(reference.sci(SCI_GETSELECTIONS)) ||
                selections.main != static_cast<size_t>(reference.sci(SCI_GETMAINSELECTION)))
                std::fprintf(stderr,"[native-multi-shape] codec=%s command=%u actual=%zu/%zu expected=%ld/%ld extend=%d/%ld\n",
                    codec,currentCommand,selections.main,selections.ranges.size(),
                    long(reference.sci(SCI_GETMAINSELECTION)),long(reference.sci(SCI_GETSELECTIONS)),
                    selections.moveExtends,
                    long(reference.sci(SCI_GETMOVEEXTENDSSELECTION)));
            require(selections.ranges.size() == static_cast<size_t>(reference.sci(SCI_GETSELECTIONS)) &&
                selections.main == static_cast<size_t>(reference.sci(SCI_GETMAINSELECTION)),"native multi edit retains native main and count");
            require(selections.moveExtends == (reference.sci(SCI_GETMOVEEXTENDSSELECTION) != 0),
                "native multi edit preserves movement extension independently from selection shape");
            for (size_t i = 0;i < selections.ranges.size();++i) {
                auto utf8 = [&](uint64_t p) {
                    std::string decoded; size_t used = 0;
                    require(TextEncoding::decodeAvailable(raw.substr(frame.document()->contentStart(),
                        p-frame.document()->contentStart()),codec,decoded,used,error),"native multi caret decodes");
                    return static_cast<intptr_t>(decoded.size());
                };
                const auto actualAnchor = utf8(selections.ranges[i].anchor),actualCaret = utf8(selections.ranges[i].caret);
                if (actualAnchor != reference.sci(SCI_GETSELECTIONNANCHOR,i) ||
                    actualCaret != reference.sci(SCI_GETSELECTIONNCARET,i))
                    std::cerr << "native multi codec=" << codec << " command=" << currentCommand << " selection=" << i <<
                        " actual=" << actualAnchor << ',' << actualCaret << " expected=" <<
                        reference.sci(SCI_GETSELECTIONNANCHOR,i) << ',' << reference.sci(SCI_GETSELECTIONNCARET,i) << '\n';
                require(actualAnchor == reference.sci(SCI_GETSELECTIONNANCHOR,i) &&
                    actualCaret == reference.sci(SCI_GETSELECTIONNCARET,i),
                    "native multi edit maps endpoints after every encoded insertion and deletion");
            }
        };
        for (const auto message : {SCI_TAB,SCI_BACKTAB,SCI_LINEINDENT,SCI_LINEDEDENT,
                SCI_SELECTIONDUPLICATE,SCI_LINETRANSPOSE,SCI_LINEREVERSE}) {
            select();
            currentCommand = message;
            const auto version = frame.document()->version();
            frame.nativeNavigation(message); await(frame); reference.sci(message); compare();
            if (frame.document()->version() != version) { click(frame,"撤销整页"); await(frame); reference.sci(SCI_UNDO); }
            std::string restored;
            require(readAll(restored) && restored == bytes,
                "native multi undo keeps exact original source bytes");
            reference.text(initial.c_str());
        }
        for (const auto command : {CmdUpperCase,CmdLowerCase,CmdProperCaseForce,CmdProperCaseBlend,
                 CmdSentenceCaseForce,CmdSentenceCaseBlend,CmdInvertCase,CmdDeleteLine,CmdMoveLineUp,CmdMoveLineDown,
                CmdTrimTrailing,CmdEolCRLF,CmdEolLF,CmdEolCR}) {
            select(); const auto version = frame.document()->version();
            currentCommand = command;
            frame.transformText(command); await(frame); app.onCommand(command); compare();
            if (frame.document()->version() != version) { click(frame,"撤销整页"); await(frame); reference.sci(SCI_UNDO); }
            reference.text(initial.c_str());
        }
        select();
        for (const auto message : {SCI_LINEUPEXTEND,SCI_LINEDOWNEXTEND,SCI_LINEUP,SCI_LINEDOWN,
                SCI_HOMEDISPLAY,SCI_LINEENDDISPLAY,SCI_VCHOMEWRAPEXTEND}) {
            currentCommand = message;
            frame.displayNavigation(message); await(frame); reference.sci(message); compare();
        }
        select();
        for (const auto message : {SCI_DOCUMENTSTARTEXTEND,SCI_DOCUMENTENDEXTEND,
                SCI_PARAUPEXTEND,SCI_PARADOWNEXTEND,SCI_PARAUP,SCI_DOCUMENTEND}) {
            currentCommand = message;
            frame.nativeNavigation(message); await(frame); reference.sci(message); compare();
        }
        select();
        frame.editor()->send(SCI_SETMOVEEXTENDSSELECTION,1); reference.sci(SCI_SETMOVEEXTENDSSELECTION,1);
        currentCommand = SCI_DOCUMENTEND;
        frame.nativeNavigation(currentCommand); await(frame); reference.sci(currentCommand); compare();
        frame.editor()->send(SCI_SETMOVEEXTENDSSELECTION,0); reference.sci(SCI_SETMOVEEXTENDSSELECTION,0);
        select();
        const auto at = frame.editor()->send(SCI_GETCURRENTPOS)+1;
        const int x = frame.editor()->send(SCI_POINTXFROMPOSITION,0,at),y = frame.editor()->send(SCI_POINTYFROMPOSITION,0,at)+2;
        const auto mouse = [&](wxEventType type,bool control) {
            wxMouseEvent event(type); event.m_x = x; event.m_y = y; event.m_controlDown = control;
            event.m_leftDown = type == wxEVT_LEFT_DOWN;
            frame.editor()->GetEventHandler()->ProcessEvent(event);
        };
        mouse(wxEVT_LEFT_DOWN,true); mouse(wxEVT_LEFT_UP,true);
        require(frame.globalSelections().ranges.size() == 3,"Ctrl-click appends a caret while retaining the unloaded selection");
        mouse(wxEVT_LEFT_DOWN,false); mouse(wxEVT_LEFT_UP,false);
        require(frame.globalSelections().ranges.size() == 1,"plain click at the same projected point collapses global selections");
        select();
        // The preceding single-view clicks must not count toward this separate
        // two-view double-click trial (Scintilla's repeat interval is 500 ms).
        std::this_thread::sleep_for(std::chrono::milliseconds(550));
        const auto clickLocal = frame.editor()->send(SCI_GETSELECTIONNSTART,0)+1;
        size_t clickOriginal = 0;
        require(TextEncoding::originalPosition(frame.page().bytes,codec,clickLocal,clickOriginal,error),
            "map projected mouse point to source encoding");
        std::string mouseRaw,mousePrefix; size_t mouseConsumed = 0;
        require(readAll(mouseRaw) && TextEncoding::decodeAvailable(mouseRaw.substr(frame.document()->contentStart(),
            frame.page().begin+clickOriginal-frame.document()->contentStart()),codec,mousePrefix,mouseConsumed,error),
            "map source mouse point to full native document");
        const auto clickNative = static_cast<intptr_t>(mousePrefix.size());
        const auto nativeMouse = [&](wxEventType type) {
            currentCommand = static_cast<unsigned>(type);
            for (auto *control : {frame.editor(),reference.editors[reference.current-1]}) {
                const auto position = control == frame.editor() ? clickLocal : clickNative;
                control->send(SCI_SETFIRSTVISIBLELINE,control->send(SCI_VISIBLEFROMDOCLINE,control->send(SCI_LINEFROMPOSITION,position)));
                control->send(SCI_SETXOFFSET,0);
                wxMouseEvent event(type);
                event.m_x = control->send(SCI_POINTXFROMPOSITION,0,position);
                event.m_y = control->send(SCI_POINTYFROMPOSITION,0,position)+2;
                event.m_controlDown = true;
                event.m_leftDown = type != wxEVT_LEFT_UP;
#ifdef __WXOSX_COCOA__
                nativeEditorSelectionClick(control,event.m_x,event.m_y,true,type == wxEVT_LEFT_DCLICK ? 2 : 1);
#elif defined(__WXMSW__)
                // wx ProcessEvent alone bypasses Scintilla's native mouse handler.
                // Scintilla detects a double click from two consecutive downs.
                const auto hwnd = static_cast<HWND>(control->GetHandle());
                const auto point = MAKELPARAM(event.m_x,event.m_y);
                ::SendMessageW(hwnd,WM_LBUTTONDOWN,MK_CONTROL|MK_LBUTTON,point);
                ::SendMessageW(hwnd,WM_LBUTTONUP,MK_CONTROL,point);
#else
                control->GetEventHandler()->ProcessEvent(event);
                event.SetEventType(wxEVT_LEFT_UP); event.m_leftDown = false;
                control->GetEventHandler()->ProcessEvent(event);
#endif
            }
        };
#if defined(__WXOSX_COCOA__) || defined(__WXMSW__)
        // Align the native engines' word-selection anchor before this trial;
        // earlier isolated clicks ran only on the paged control.
        for (auto *control : {frame.editor(),reference.editors[reference.current-1]}) {
            const auto position = control == frame.editor() ? clickLocal : clickNative;
            control->send(SCI_SETFIRSTVISIBLELINE,control->send(SCI_VISIBLEFROMDOCLINE,control->send(SCI_LINEFROMPOSITION,position)));
#ifdef __WXMSW__
            control->send(SCI_SETXOFFSET,0);
            const auto hwnd = static_cast<HWND>(control->GetHandle());
            const auto point = MAKELPARAM(control->send(SCI_POINTXFROMPOSITION,0,position),
                control->send(SCI_POINTYFROMPOSITION,0,position)+2);
            ::SendMessageW(hwnd,WM_LBUTTONDOWN,MK_LBUTTON,point);
            ::SendMessageW(hwnd,WM_LBUTTONUP,0,point);
#else
            nativeEditorSelectionClick(control,control->send(SCI_POINTXFROMPOSITION,0,position),
                control->send(SCI_POINTYFROMPOSITION,0,position)+2,false,1);
#endif
        }
        select();
        std::this_thread::sleep_for(std::chrono::milliseconds(550));
#ifdef __WXMSW__
        wxYieldIfNeeded();  // Advance the message time used for double-click detection.
#endif
#endif
        nativeMouse(wxEVT_LEFT_DOWN);
        compare();
        nativeMouse(wxEVT_LEFT_DCLICK);
        compare();
        select();
        frame.replaceSelectionText("xx");
        const auto key = [&](int code,bool shift) {
            wxKeyEvent event(wxEVT_KEY_DOWN); event.m_keyCode = code; event.m_shiftDown = shift;
            event.m_controlDown = true;
            frame.editor()->GetEventHandler()->ProcessEvent(event);
        };
        key(WXK_LEFT,false); key(WXK_BACK,true); await(frame);
        reference.type('x'); reference.type('x');
        // The fixture contains many long 'x' words; App opens an autocomplete
        // list after typing. Test text navigation after dismissing that popup.
        reference.sci(SCI_AUTOCCANCEL);
#ifdef __WXMAC__
        reference.sci(SCI_VCHOME);
#else
        reference.sci(SCI_WORDLEFT);
#endif
        reference.sci(SCI_DELLINELEFT); currentCommand = SCI_DELLINELEFT; compare();
        for (int i = 0;i < 3;++i) { click(frame,"撤销整页"); await(frame); }
        reference.text(initial.c_str());
        select();
        ColumnRequest column; column.cancelled = false; column.start = 7; column.step = 3; column.width = 2;
        currentCommand = CmdColumnEditor;
        frame.insertColumn(column); await(frame); app.insertColumn(column); compare();
        click(frame,"撤销整页"); await(frame);
        std::string restored;
        require(readAll(restored) && restored == bytes,
            "native column insertion has one undo and keeps byte-identical encoded gaps");
        DiskNativeBuffer buffer; DiskDocument::Progress progress; ResourceLimits limits;
        auto selection = frame.globalSelections();
        require(buffer.prepare(*frame.document(),selection,limits,progress,error),"prepare native edit budget fixture");
        require(!buffer.insert(0,std::string(ResourceLimits::mib(limits.selectionTextMiB)+1,'x'),error) &&
            !buffer.changed(),"native output budget rejects before publishing");
        progress.cancel = true;
        DiskTransformRequest transform; transform.command = CmdTrimTrailing;
        DiskSelections cancelled;
        require(!transformDiskSelections(*const_cast<DiskDocument *>(frame.document()),selection,transform,cancelled,progress,error) &&
            readAll(restored) && restored == bytes,"cancelled full transform preserves document before selection mapping/adoption");
    }
    {
        const auto path = root/"native-alias.txt";
        const auto bytes = std::string("\x87\x90",2)+"x\n"+std::string("\x81\xe0",2);
        { std::ofstream out(path,std::ios::binary); out.write(bytes.data(),bytes.size()); }
        DiskDocument::Progress progress; std::string error;
        auto document = DiskDocument::open(path.u8string(),(root/"native-alias-cache").u8string(),progress,error);
        require(document && document->reinterpretEncoding("Shift_JIS",progress,error),"open noncanonical native source");
        DiskSelections selections; selections.ranges = {{2,3}};
        DiskNativeBuffer buffer; ResourceLimits limits;
        require(buffer.prepare(*document,selections,limits,progress,error) && buffer.erase(3,1,error) &&
            buffer.insert(3,"Y",error) && buffer.apply(*document,progress,error),"apply native event journal to legacy bytes");
        std::string raw;
        require(document->read(0,bytes.size(),raw,error) && raw == bytes.substr(0,2)+"Y"+bytes.substr(3),
            "native journal preserves unchanged noncanonical Shift_JIS bytes exactly");
        require(document->undo(error),"native event journal has a single undo");
        DiskTransformRequest transform; transform.command = CmdEolCRLF;
        DiskSelections transformed;
        require(transformDiskSelections(*document,selections,transform,transformed,progress,error) &&
            document->read(0,bytes.size()+1,raw,error) && raw == bytes.substr(0,3)+"\r\n"+bytes.substr(4),
            "whole EOL conversion preserves noncanonical legacy body bytes");
        require(document->undo(error) && document->replace(document->size(),0," \t",error),"prepare legacy trailing trim");
        transform.command = CmdTrimTrailing;
        require(transformDiskSelections(*document,selections,transform,transformed,progress,error) &&
            document->read(0,bytes.size(),raw,error) && raw == bytes,
            "whole trailing trim preserves noncanonical bytes and removes EOF whitespace");
        document->discard();
    }
    const auto dense = root/"dense-selections.txt";
    { std::ofstream out(dense,std::ios::binary); for (int i = 0;i < 10000;++i) out << "word "; }
    DiskDocument::Progress progress; std::string error;
    auto document = DiskDocument::open(dense.u8string(),(root/"dense-selection-cache").u8string(),progress,error);
    require(document != nullptr,"open many-occurrence fixture");
    ResourceLimits limits; limits.selectionCount = 10000;
    DiskSelections selection,result; selection.ranges = {{0,4}};
    require(selectDiskOccurrences(*document,selection,true,result,limits,progress,error) && result.ranges.size() == 10000,
        "many occurrences enumerate without per-match rescanning or unbounded result memory");
    selection = result;
    require(selectDiskOccurrences(*document,selection,true,result,limits,progress,error) && result.ranges.size() == 10000,
        "repeated dense occurrence command trims existing auxiliary ranges without quadratic scans");
    DiskNavigationRequest edit; edit.message = SCI_REPLACESEL; edit.text = "x"; edit.multipleTyping = true;
    require(editDiskSelections(*document,result,edit,selection,limits,progress,error) && document->size() == 20000 &&
        selection.ranges.size() == 10000,"dense multi-edit maps endpoints using prefix index");
    require(document->undo(error) && document->size() == 50000,"dense multi-edit has one disk undo");
    document->discard();
    DiskEditorFrame denseFrame(parent,dense.u8string(),(root/"dense-native-cache").u8string());
    denseFrame.Show(); await(denseFrame);
    denseFrame.occurrenceCommand(CmdSelectAllOccurrences); await(denseFrame);
    denseFrame.occurrenceCommand(CmdSelectAllOccurrences); await(denseFrame);
    require(denseFrame.globalSelections().ranges.size() == 10000 && denseFrame.editor()->send(SCI_GETSELECTIONS) == 10000,
        "native projection retains ten thousand visible selections without trimming");
    denseFrame.transformText(CmdUpperCase); await(denseFrame);
    std::string raw;
    require(denseFrame.document()->read(0,50000,raw,error) && raw == [&] {
        std::string expected; for (int i = 0;i < 10000;++i) expected += "WORD "; return expected;
    }() && denseFrame.globalSelections().ranges.size() == 10000,"dense native editing preserves every selection and encoded result");
    click(denseFrame,"撤销整页"); await(denseFrame);
}
