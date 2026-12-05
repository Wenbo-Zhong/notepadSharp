#pragma once
#include "ChangeHistoryCommands.h"
#include "NotepadSharpExtensions.h"

inline void runChangeHistoryTests(const std::filesystem::path &root) {
    TestHost host; App app(host); host.observer = &app; app.start();
    const auto send = [&](unsigned m,uintptr_t w = 0,intptr_t l = 0) { return host.sci(m,w,l); };
    DiskDocument::Progress progress; std::string error;
    unsigned serial = 0;
    for (int deletion : {2,4}) {
        wxFrame parent(nullptr,wxID_ANY,"History page projection");
        EditorBridge full(&parent),page(&parent);
        const auto sendTo = [](EditorBridge &view,unsigned m,uintptr_t w = 0,intptr_t l = 0) { return view.send(m,w,l); };
        for (auto *view : {&full,&page}) {
            view->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>("abcdef\n"));
            view->send(SCI_EMPTYUNDOBUFFER); view->send(SCI_SETSAVEPOINT); view->send(SCI_SETCHANGEHISTORY,7);
        }
        full.send(SCI_INSERTTEXT,2,reinterpret_cast<intptr_t>("X"));
        full.send(SCI_DELETERANGE,deletion,1); full.send(SCI_SETSAVEPOINT); full.send(SCI_UNDO);
        const auto text = full.GetText().ToStdString();
        page.send(SCI_SETCHANGEHISTORY,0); page.SetText(wxString::FromUTF8(text));
        page.send(SCI_EMPTYUNDOBUFFER); page.send(SCI_SETSAVEPOINT); page.send(SCI_SETCHANGEHISTORY,7);
        std::vector<NSChangeHistorySpan> spans;
        for (intptr_t p = 0;p <= full.GetLength();++p) {
            const int edition = p < full.GetLength() ? full.send(NS_SCI_GETEDITIONAT,p) : 0;
            if (edition) spans.push_back({p,p+1,edition,false});
            const auto mask = full.send(NS_SCI_GETEDITIONDELETESAT,p);
            for (int e = 1;e <= 4;++e) if (mask&(1<<(e-1))) spans.push_back({p,p,e,true});
        }
        const NSChangeHistoryProjection projection{spans.data(),spans.size()};
        page.send(NS_SCI_SETCHANGEHISTORYPROJECTION,0,reinterpret_cast<intptr_t>(&projection));
        auto compare = [&](const char *stage) {
            require(full.GetText() == page.GetText(),stage);
            for (intptr_t p = 0;p <= full.GetLength();++p)
                require((p == full.GetLength() || full.send(NS_SCI_GETEDITIONAT,p) == page.send(NS_SCI_GETEDITIONAT,p)) &&
                    full.send(NS_SCI_GETEDITIONDELETESAT,p) == page.send(NS_SCI_GETEDITIONDELETESAT,p),
                    (std::string(stage)+" at "+std::to_string(p)+" full "+
                        std::to_string(full.send(NS_SCI_GETEDITIONAT,p))+"/"+std::to_string(full.send(NS_SCI_GETEDITIONDELETESAT,p))+
                        " page "+std::to_string(page.send(NS_SCI_GETEDITIONAT,p))+"/"+std::to_string(page.send(NS_SCI_GETEDITIONDELETESAT,p))).c_str());
        };
        compare("saved undo projection retains original reversion editions");
        for (auto *view : {&full,&page}) sendTo(*view,SCI_DELETERANGE,deletion,1);
        compare("local deletion retains reverted baseline");
        for (auto *view : {&full,&page}) sendTo(*view,SCI_UNDO);
        compare("local undo restores reverted baseline");
        for (auto *view : {&full,&page}) sendTo(*view,SCI_REDO);
        compare("local redo preserves earlier global reversions");
        for (auto *view : {&full,&page}) sendTo(*view,SCI_SETSAVEPOINT);
        compare("save clears projected reversions like the full native document");
    }
    {
        const auto file = root/"legacy-history.txt",cache = root/"legacy-history-cache";
        std::string encoded; require(TextEncoding::encode("abcd\n","UTF-16 BE",encoded,error),error.c_str());
        require(writeFileAtomic(file.u8string(),encoded,error),error.c_str());
        auto disk = DiskDocument::open(file.u8string(),cache.u8string(),progress,error); require(!!disk,error.c_str());
        require(disk->clearChangeHistory(error),error.c_str());
        const auto manifest = disk->manifest(); std::string contents;
        { std::ifstream in(manifest); contents.assign(std::istreambuf_iterator<char>(in),{}); }
        std::istringstream header(contents); std::string magic; int version = 0;
        require(bool(header >> magic >> version) && magic == "NSPAGED","parse recovery manifest version");
        const auto end = version >= 6 ? contents.rfind('\n',contents.size()-2)+1 : contents.size();
        const auto begin = contents.rfind('\n',end-2)+1;
        std::istringstream historyLine(contents.substr(begin,end-begin));
        bool enabled; std::string historyName,hash;
        require(bool(historyLine >> enabled >> std::quoted(historyName) >> std::quoted(hash)) && !historyName.empty(),
            "locate the history record before the version-six charset flag");
        const uint64_t events[]{0x4e53434849535431ULL,encoded.size(),3,1,4,2,3,0,0,2,0,0};
        const std::string journal(reinterpret_cast<const char *>(events),sizeof(events));
        require(writeFileAtomic((std::filesystem::u8path(manifest).parent_path()/historyName).u8string(),journal,error) &&
            DocumentTools::transform(DocumentTools::Operation::Sha256,journal,2,hash,error),error.c_str());
        std::ostringstream replacement; replacement << enabled << ' ' << std::quoted(historyName) << ' ' << std::quoted(hash) << '\n';
        contents.replace(begin,end-begin,replacement.str());
        require(writeFileAtomic(manifest,contents,error),error.c_str()); disk->retainRecovery(); disk.reset();
        disk = DiskDocument::recover(manifest,error,&progress); require(!!disk,error.c_str());
        const auto before = disk->changeTextSpans(0,5);
        require(!before.empty() && before.front().deletion && before.front().begin == 1 &&
            before.front().edition == 1,"legacy UTF-16 history recovers the mapped reverted deletion");
        require(disk->convertEncoding("UTF-8",progress,error),error.c_str());
        const auto after = disk->changeTextSpans(0,5);
        require(after.size() == before.size() && after.front().begin == before.front().begin &&
            after.front().edition == before.front().edition,"legacy history survives storage encoding conversion");
        disk->discard();
    }
    for (const auto *encoding : {"UTF-8","UTF-16 BE"}) {
        const auto path = root/(std::string("change-history-")+encoding+".txt");
        std::string baseline = "zero\none\nmiddle\nthree\nlast\n",encoded;
        require(TextEncoding::encode(baseline,encoding,encoded,error),error.c_str());
        require(writeFileAtomic(path.u8string(),encoded,error),error.c_str());
        auto disk = DiskDocument::open(path.u8string(),(root/"history-cache").u8string(),progress,error);
        require(!!disk,error.c_str());
        send(SCI_SETCHANGEHISTORY,0); host.text(baseline.c_str()); send(SCI_EMPTYUNDOBUFFER);
        send(SCI_SETSAVEPOINT); send(SCI_SETCHANGEHISTORY,7);
        const auto raw = [&](uint64_t p) {
            std::string bytes;
            require(encodeDiskFragment(host.text().substr(0,p),encoding,bytes,error),error.c_str());
            return disk->contentStart()+bytes.size();
        };
        auto compare = [&](const char *stage) {
            ++serial;
            const auto text = host.text();
            std::string expected,actual;
            require(TextEncoding::encode(text,encoding,expected,error) && disk->read(0,disk->size(),actual,error),error.c_str());
            require(expected == actual,stage);
            const auto spans = disk->changeSpans(disk->contentStart(),disk->size());
            for (size_t p = 0;p <= text.size();++p) {
                if (p < text.size() && (static_cast<unsigned char>(text[p])&0xc0) == 0x80) continue;
                int edition = 0; unsigned deletions = 0;
                for (const auto &s : spans) {
                    if (!s.deletion && s.begin <= raw(p) && raw(p) < s.end) edition = s.edition;
                    if (s.deletion && s.begin == raw(p)) deletions |= 1u<<(s.edition-1);
                }
                const auto nativeEdition = p < text.size() ? send(NS_SCI_GETEDITIONAT,p) : 0;
                const auto nativeDeletes = send(NS_SCI_GETEDITIONDELETESAT,p);
                require(edition == nativeEdition && deletions == nativeDeletes,
                    ("change history native edition parity "+std::to_string(serial)+" "+stage+" position "+
                        std::to_string(p)+" expected "+std::to_string(nativeEdition)+"/"+std::to_string(nativeDeletes)+
                        " actual "+std::to_string(edition)+"/"+std::to_string(deletions)).c_str());
            }
        };
        auto replace = [&](size_t begin,size_t count,const std::string &text) {
            std::string bytes; require(encodeDiskFragment(text,encoding,bytes,error),error.c_str());
            const auto rawBegin = raw(begin),rawCount = raw(begin+count)-rawBegin;
            send(SCI_BEGINUNDOACTION); send(SCI_SETTARGETSTART,begin); send(SCI_SETTARGETEND,begin+count);
            send(SCI_REPLACETARGET,text.size(),reinterpret_cast<intptr_t>(text.data())); send(SCI_ENDUNDOACTION);
            require(disk->replace(rawBegin,rawCount,bytes,error),error.c_str());
            compare("replace");
        };
        compare("initial");
        replace(5,0,"X\n"); replace(9,0,"中😀\n"); replace(18,3,"CH");
        require(disk->save(path.u8string(),progress,error,false),error.c_str()); send(SCI_SETSAVEPOINT); compare("saved");
        send(SCI_UNDO); require(disk->undo(error),error.c_str()); compare("undo saved replacement");
        send(SCI_UNDO); require(disk->undo(error),error.c_str()); compare("undo saved insertion");
        send(SCI_REDO); require(disk->redo(error),error.c_str()); compare("redo saved insertion");
        replace(0,0,"new\n"); // Branch before the old save point becomes unreachable.
        send(SCI_UNDO); require(disk->undo(error),error.c_str()); compare("undo detached insertion");
        send(SCI_REDO); require(disk->redo(error),error.c_str()); compare("redo detached insertion");
        require(disk->save(path.u8string(),progress,error,false),error.c_str()); send(SCI_SETSAVEPOINT); compare("resave detached");
        replace(9,4,""); send(SCI_UNDO); require(disk->undo(error),error.c_str()); compare("undo unsaved deletion");
        send(SCI_REDO); require(disk->redo(error),error.c_str()); compare("redo unsaved deletion");
        const auto manifest = disk->manifest(); disk.reset();
        disk = DiskDocument::recover(manifest,error,&progress);
        require(!!disk,error.c_str()); compare("recovery preserves all editions and deletion points");
        const auto position = send(SCI_GETCURRENTPOS);
        app.onCommand(CmdClearChangeHistory); require(disk->clearChangeHistory(error),error.c_str());
        require(send(SCI_GETCURRENTPOS) == position && !send(SCI_CANUNDO) && disk->undoCount() == 0,
            "clear original history preserves caret and empties undo");
        compare("clear");
        host.request = {}; host.request.cancelled = false; host.request.find = "e"; host.request.replace = "E";
        host.request.matchCase = true; host.request.action = FindAction::ReplaceAll;
        app.onCommand(CmdReplace);
        DiskDocument::SearchOptions search; search.matchCase = true; uint64_t matches = 0;
        require(disk->replaceText("e","E",search,matches,progress,error) && matches > 1,error.c_str());
        compare("batch replacement preserves untouched gaps");
        require(disk->compactStorage(progress,error),error.c_str()); compare("storage compaction preserves editions");
        send(SCI_UNDO); require(disk->undo(error),error.c_str()); compare("batch undo after storage compaction");
        host.request.regex = true; host.request.unicode = true; host.request.find = "[eo]"; host.request.replace = "X";
        app.onCommand(CmdReplace);
        require(disk->regexReplace("[eo]","X",{},matches,progress,error) && matches > 1,error.c_str());
        compare("streamed ICU regex replacement preserves untouched gaps");
        send(SCI_UNDO); require(disk->undo(error),error.c_str()); compare("streamed regex undo");
        host.request.regex = false; host.request.find = "e"; host.request.replace = "e"; app.onCommand(CmdReplace);
        require(disk->replaceText("e","e",search,matches,progress,error) && matches > 1,error.c_str());
        compare("original same-text replacement still records history");
        send(SCI_UNDO); require(disk->undo(error),error.c_str()); compare("same-text replacement undo");
        disk->discard();
    }
    for (const auto *encoding : {"UTF-8","UTF-16 LE","UTF-16 BE"}) {
        for (Command command : {CmdUpperCase,CmdLowerCase,CmdProperCaseForce,CmdEolCRLF,CmdEolLF,CmdEolCR,
                CmdTrimTrailing,CmdCommentLine,CmdStreamComment,CmdMoveLineUp,CmdMoveLineDown,CmdSortAsc,CmdDuplicateLine}) {
            const std::string baseline = " z a éß  \r\n middle 中😀 \n x b É\t\r\n";
            const auto path = root/("history-transform-"+std::to_string(++serial)+".cpp");
            std::string encoded;
            require(TextEncoding::encode(baseline,encoding,encoded,error) &&
                writeFileAtomic(path.u8string(),encoded,error),error.c_str());
            auto disk = DiskDocument::open(path.u8string(),(root/"history-transform-cache").u8string(),progress,error);
            require(!!disk,error.c_str());
            app.onCommand(CmdNew); app.onCommand(static_cast<Command>(CmdLanguageBase+2));
            send(SCI_SETCHANGEHISTORY,0); host.text(baseline.c_str()); send(SCI_EMPTYUNDOBUFFER);
            send(SCI_SETSAVEPOINT); send(SCI_SETCHANGEHISTORY,7); send(SCI_SETEOLMODE,SC_EOL_CRLF);
            const auto raw = [&](uint64_t p) {
                std::string prefix;
                require(encodeDiskFragment(host.text().substr(0,p),disk->encoding(),prefix,error),error.c_str());
                return disk->contentStart()+prefix.size();
            };
            const auto compare = [&](const char *stage) {
                std::string expected,actual;
                const auto text = host.text();
                require(TextEncoding::encode(text,disk->encoding(),expected,error) &&
                    disk->read(0,disk->size(),actual,error),error.c_str());
                require(expected == actual,("history transform text command "+std::to_string(command)+" "+stage).c_str());
                const auto spans = disk->changeSpans(disk->contentStart(),disk->size());
                const auto textSpans = disk->changeTextSpans(0,text.size());
                for (size_t p = 0;p <= text.size();++p) {
                    int edition = 0; unsigned deletions = 0;
                    for (const auto &s : textSpans) {
                        if (!s.deletion && s.begin <= p && p < s.end) edition = s.edition;
                        if (s.deletion && s.begin == p) deletions |= 1u<<(s.edition-1);
                    }
                    require(edition == (p < text.size() ? send(NS_SCI_GETEDITIONAT,p) : 0) &&
                        deletions == send(NS_SCI_GETEDITIONDELETESAT,p),
                        ("exact UTF-8 history byte command "+std::to_string(command)+" "+stage+
                            " position "+std::to_string(p)).c_str());
                }
                for (size_t p = 0;p <= text.size();++p) {
                    if (p < text.size() && (static_cast<unsigned char>(text[p])&0xc0) == 0x80) continue;
                    int edition = 0; unsigned deletions = 0;
                    const auto position = raw(p);
                    for (const auto &s : spans) {
                        if (!s.deletion && s.begin <= position && position < s.end) edition = s.edition;
                        if (s.deletion && s.begin == position) deletions |= 1u<<(s.edition-1);
                    }
                    const auto nativeEdition = p < text.size() ? send(NS_SCI_GETEDITIONAT,p) : 0;
                    const auto nativeDeletes = send(NS_SCI_GETEDITIONDELETESAT,p);
                    require(edition == nativeEdition && deletions == nativeDeletes,
                        ("history transform command "+std::to_string(command)+" "+stage+" position "+
                            std::to_string(p)+" native "+std::to_string(nativeEdition)+"/"+
                            std::to_string(nativeDeletes)+" disk "+std::to_string(edition)+"/"+
                            std::to_string(deletions)).c_str());
                }
            };
            const bool move = command == CmdMoveLineUp || command == CmdMoveLineDown;
            const auto begin = move ? baseline.find(" middle") : 0;
            const auto end = move ? baseline.find(" x b") : baseline.size();
            DiskTransformRequest request; request.command = command; request.lexer = "cpp"; request.language = "cpp";
            request.eol = "\r\n"; request.begin = raw(begin); request.end = raw(end);
            request.caret = request.end;
            send(SCI_SETSEL,begin,end); app.onCommand(command);
            auto staged = disk->snapshot(error); require(!!staged,error.c_str());
            DiskDocument::Match output;
            require(staged->transform(request,output,progress,error),error.c_str());
            auto adoption = disk->prepareAdoption(*staged,progress,error);
            require(adoption && disk->adopt(*adoption,error),error.c_str());
            compare("adopt exact transformed history");
            const auto originalEncoding = disk->encoding();
            require(disk->convertEncoding(originalEncoding == "UTF-8" ? "UTF-16 BE" : "UTF-8 BOM",progress,error),error.c_str());
            compare("conversion preserves unsaved history");
            require(disk->undo(error),error.c_str()); compare("undo encoding preserves history");
            require(disk->redo(error),error.c_str()); compare("redo encoding preserves history");
            require(disk->save(path.u8string(),progress,error,false),error.c_str()); send(SCI_SETSAVEPOINT);
            compare("save converted text");
            require(disk->undo(error),error.c_str()); compare("undo encoding after save preserves saved history");
            require(disk->undo(error),error.c_str()); send(SCI_UNDO); compare("undo transformed text crosses save");
            require(disk->redo(error),error.c_str()); send(SCI_REDO); compare("redo transformed text");
            require(disk->redo(error),error.c_str()); compare("redo storage conversion");
            require(!disk->modified(),"redo converted storage returns to its savepoint");
            const auto manifest = disk->manifest(); disk->retainRecovery(); disk.reset();
            disk = DiskDocument::recover(manifest,error,&progress);
            require(!!disk,error.c_str()); compare("recovered converted text preserves history");
            if (command == CmdUpperCase) {
                auto preferences = app.settings(); preferences.ansiEncoding = "Latin-1"; app.setSettings(preferences);
                app.onCommand(static_cast<Command>(CmdOriginalEncodingBase+4));
                require(disk->changeEncodingMode("Latin-1",progress,error),error.c_str());
                compare("changing encoding interpretation records the same full text replacement");
            }
            staged->discard(); disk->discard();
        }
    }
    auto settings = app.settings(); settings.changeHistory = 3;
    const auto config = root/"change-history.settings";
    EditorSettings loaded;
    require(saveSettings(config.u8string(),settings) && loadSettings(config.u8string(),loaded) &&
        loaded.changeHistory == 3,"save change history display settings");
    require(nppCommandId(43067) == CmdNextChange && nppCommandId(43068) == CmdPrevChange &&
        nppCommandId(43069) == CmdClearChangeHistory,"original history menu IDs use shared migration routes");
    for (const auto *value : {"0","1","2","3","yes"}) {
        pugi::xml_document xml;
        require(xml.load_string((std::string("<GUIConfigs><GUIConfig name=\"ScintillaPrimaryView\" isChangeHistoryEnabled=\"")+
            value+"\"/></GUIConfigs>").c_str()),"parse original history setting fixture");
        EditorSettings imported; NppImportReport report;
        require(readNppPreferences(xml.child("GUIConfigs"),imported,report,error) && report.omitted.empty() &&
            imported.changeHistory == (std::string(value) == "yes" ? 1 : std::stoi(value)),
            "original numeric and legacy yes history settings import exactly");
    }
    app.onCommand(CmdNew);
    const auto oldFlags = send(SCI_GETCHANGEHISTORY); app.setSettings(settings);
    require(send(SCI_GETCHANGEHISTORY) == oldFlags,"history activation setting waits for a new session");
    app.onCommand(CmdNew); require(send(SCI_GETCHANGEHISTORY) == 7,"new document uses configured margin and indicator history");
    {
        SharedViewHost shared; App sharedApp(shared); shared.observer = &sharedApp; sharedApp.start();
        auto *views = shared.views.at(shared.current-1);
        views->primary()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("changed"));
        require(views->primary()->send(SCI_GETCHANGEHISTORY) == views->secondary()->send(SCI_GETCHANGEHISTORY) &&
            (views->secondary()->send(SCI_MARKERGET,0)&changeHistoryMask),"cloned ordinary view displays shared history");
        sharedApp.onCommand(CmdClearChangeHistory);
        require(!(views->secondary()->send(SCI_MARKERGET,0)&changeHistoryMask),
            "clear history updates the cloned ordinary view");
    }

    const auto file = root/"change-history-opened.txt";
    require(writeFileAtomic(file.u8string(),"a\nb\nc\n",error),error.c_str());
    app.openPath(file.u8string());
    require(!(send(SCI_MARKERGET,0)&changeHistoryMask),"opening a file does not mark baseline text as changed");
    wxFrame parent(nullptr,wxID_ANY,"Global change history"); parent.Show();
    std::string text;
    for (int n = 0;n < 12000;++n) text += "line "+std::to_string(n)+"\n";
    const auto large = root/"change-history-paged.txt";
    require(writeFileAtomic(large.u8string(),text,error),error.c_str());
    DiskEditorFrame frame(&parent,large.u8string(),(root/"paged-history-cache").u8string(),false,false,0,1,&app);
    awaitDiskEditorFrame(frame);
    frame.editor()->send(SCI_SETSEL,2,2); frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("A"));
    frame.applyPage([]{}); awaitDiskEditorFrame(frame);
    require(frame.document()->changeSpans(0,frame.document()->size()).size() == 1 &&
        frame.document()->changeSpans(0,frame.document()->size())[0].begin == 2,
        "committing a page marks only the native insertion");
    frame.setSelection(100000,100000); awaitDiskEditorFrame(frame);
#ifdef __WXOSX_COCOA__
    nativeEditorInsert(frame.editor(),"B");
#else
    frame.navigate(100000); awaitDiskEditorFrame(frame);
    frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("B"));
#endif
    frame.applyPage([]{}); awaitDiskEditorFrame(frame);
    std::string inserted;
    require(frame.document()->read(100000,1,inserted,error) && inserted == "B","native typing edits the remote caret");
    frame.dispatchCommand(CmdNextChange); awaitDiskEditorFrame(frame);
    require(frame.selectionCaret() < 100,"next change wraps from a remote page to the first modified block");
    require(frame.editor()->send(SCI_MARKERGET,0)&changeHistoryMask,
        "page reload projects the original global history into the real native margin");
    frame.dispatchCommand(CmdPrevChange); awaitDiskEditorFrame(frame);
    require(frame.selectionCaret() > 90000,"previous change wraps to a remote modified block");
    frame.dispatchCommand(CmdClearChangeHistory); awaitDiskEditorFrame(frame);
    require(frame.document()->changeSpans(0,frame.document()->size()).empty() && !frame.document()->undoCount(),
        "clearing history clears remote editions and disk undo together");
}
