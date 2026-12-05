#pragma once
#include "SessionArchive.h"

inline bool sessionDocumentBytes(const DiskDocument &doc,std::string &bytes,std::string &error) {
    bytes.clear();
    for (uint64_t offset = 0;offset < doc.size();) {
        std::string part;
        if (!doc.read(offset,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,doc.size()-offset)),part,error)) return false;
        offset += part.size(); bytes += part;
    }
    return true;
}

inline void runDiskSessionTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"portable-sessions"; fs::create_directories(root);
    const auto await = [](DiskEditorFrame &frame) {
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (frame.busy() && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); frame.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(!frame.busy(),"session pane finishes background work");
    };
    struct SessionHost final : TestHost {
        std::vector<std::unique_ptr<DiskEditorFrame>> frames;
        int closeRequests = 0;
        bool refuseClose = false,cancelIO = false;
        std::vector<PagedSession> pagedSessions(bool snapshot) override {
            std::vector<PagedSession> result;
            for (const auto &frame : frames) result.push_back(frame->sessionState(snapshot));
            return result;
        }
        bool capturePagedArchive(std::vector<PagedSession> &states,std::string &error) override {
            for (const auto &frame : frames) {
                FolderSnapshot snapshot;
                if (!frame->captureFolderSnapshot(snapshot,error)) return false;
                auto state = frame->sessionState(true); state.archiveSource = std::move(snapshot.disk);
                states.push_back(std::move(state));
            }
            return true;
        }
        std::string folderSnapshotDirectory() const override { return (fs::u8path(configPath)/"pages").u8string(); }
        bool prepareSessionReplacement() override { ++closeRequests; return !refuseClose; }
        void finishSessionReplacement(const std::vector<PagedSession> &states) override {
            for (const auto &frame : frames) {
                const auto *doc = frame->document();
                frame->detachSession(doc && std::any_of(states.begin(),states.end(),[&](const auto &s) {
                    return s.recovery == doc->manifest();
                }));
            }
            frames.clear();
        }
        void restorePagedSessions(const std::vector<PagedSession> &states) override {
            restoredPaged = states;
            for (const auto &state : states) {
                frames.push_back(std::make_unique<DiskEditorFrame>(parent,
                    state.recovery.empty() ? state.path : state.recovery,folderSnapshotDirectory(),
                    state.views[0].hex,!state.recovery.empty(),0,1,observer));
                frames.back()->Show(); frames.back()->restoreSession(state);
            }
        }
        bool sessionIO(const std::string &,const std::function<bool(DiskDocument::Progress &,std::string &)> &work,
                       std::string &error) override {
            DiskDocument::Progress progress; progress.cancel = cancelIO; return work(progress,error);
        }
    };
    SessionHost h; h.configPath = (root/"state").u8string();
    std::fprintf(stderr,"[session-tests] create\n");
    App app(h); h.observer = &app; app.start();
    auto wideTabs = app.settings(); wideTabs.tabWidth = 64;
    require(app.setSettings(wideTabs) && h.sci(SCI_GETTABWIDTH) == 64,"wide TAB setting reaches ordinary editor");
    const auto path = root/"中文.cpp";
    const std::string text = "int f() {\n  // 中文\n  return 1;\n}\n"+std::string(80000,' ')+"\nint g() {\n  return 2;\n}\n";
    std::string raw,error; DiskDocument::Progress progress;
    require(TextEncoding::encode(text,"UTF-16 LE",raw,error) && createFileExclusive(path.u8string(),raw,error),
        "create encoded session document");
    h.frames.push_back(std::make_unique<DiskEditorFrame>(h.parent,path.u8string(),h.folderSnapshotDirectory(),false,false,0,1,&app));
    auto &frame = *h.frames.back(); frame.Show(); await(frame);
    std::fprintf(stderr,"[session-tests] opened\n");
    SyntaxConfiguration config = app.syntaxForPath(path.u8string());
    bool syntaxReady = false; frame.rebuildSyntax(config,[&](bool ok) { syntaxReady = ok; }); await(frame);
    require(syntaxReady,"session fixture has complete syntax");
    std::fprintf(stderr,"[session-tests] syntax\n");
    frame.gotoLine(1); await(frame); frame.toggleSyntaxFold(); await(frame);
    frame.editor()->send(SCI_SETSEL,0,3); frame.occurrenceCommand(CmdSelectAllOccurrences); await(frame);
    std::fprintf(stderr,"[session-tests] occurrences\n");
    require(frame.globalSelections().ranges.size() == 2,"session fixture has distant selections");
    frame.setDual(true,true); await(frame); frame.activatePane(true); await(frame);
    std::fprintf(stderr,"[session-tests] dual\n");
    frame.gotoLine(6); await(frame); frame.toggleSyntaxFold(); await(frame);
    auto saved = frame.sessionState(true);
    std::fprintf(stderr,"[session-tests] capture\n");
    require(saved.dual && saved.horizontal && saved.secondary && !saved.views[0].folds.empty() &&
        !saved.views[1].folds.empty(),"session captures independent folds in both panes");
    saved.pinned = true; saved.tabColor = 0x2468ac; saved.readOnly = true; saved.autoComplete = false;
    const auto hiddenBegin = text.find("  return 2;");
    saved.views[1].hidden = {{hiddenBegin,text.find('\n',hiddenBegin)+1}};
    frame.restoreSession(saved); await(frame); saved = frame.sessionState();
    require(saved.pinned && saved.tabColor == 0x2468ac && saved.readOnly && !saved.autoComplete &&
        saved.views[1].hidden.size() == 1,"paged metadata and manual hidden range enter real view state");
    const auto selection = saved.views[0].selections;
    h.savePath = (root/"session.nss").u8string();
    app.onCommand(CmdSaveSession);
    require(fs::exists(fs::u8path(h.savePath)) && h.lastAlert.empty(),"save actual paged session archive");
    const auto archivePath = h.savePath;
    const auto copyPath = root/"copied-session.nss";
    fs::copy_file(fs::u8path(archivePath),copyPath);
    const auto oldManifest = frame.document()->manifest();
    frame.detachSession(false); h.frames.clear();
    require(!fs::exists(fs::u8path(oldManifest)),"source cache removed before archive recovery");
    fs::remove(path);
    {
        std::ostringstream diagnostic; writeSessionViews(diagnostic,h.sessionViews(h.current));
        std::istringstream checked(diagnostic.str()); SessionViews state;
        require(readSessionViews(checked,state,app.settings().resources,h.sci(SCI_GETLENGTH),h.sci(SCI_GETLINECOUNT)),
            "ordinary empty view accepts native unset rectangular endpoint sentinels");
    }
    h.openPath = copyPath.u8string(); app.onCommand(CmdLoadSession);
    std::fprintf(stderr,"[session-tests] restored archive\n");
    require(h.frames.size() == 1 && h.lastAlert.empty(),"load relocated portable archive without source files");
    auto &restored = *h.frames[0]; await(restored);
    auto actual = restored.sessionState();
    require(actual.hasSyntax && actual.dual && actual.horizontal && actual.secondary &&
        actual.syntax.tabWidth == 64 &&
        actual.views[0].folds.size() == saved.views[0].folds.size() &&
        actual.views[1].folds.size() == saved.views[1].folds.size() &&
        actual.views[0].selections.ranges.size() == selection.ranges.size(),
        "portable archive restores syntax, both pane folds and hidden global selections");
    require(actual.pinned && actual.tabColor == saved.tabColor && actual.readOnly && !actual.autoComplete &&
        restored.editor()->send(SCI_GETREADONLY) && actual.views[1].hidden.size() == 1 &&
        actual.views[1].hidden[0].begin == saved.views[1].hidden[0].begin &&
        actual.views[1].hidden[0].end == saved.views[1].hidden[0].end,
        "portable archive restores pin colour read-only completion and manual hidden ranges");
    restored.dispatchCommand(CmdReadOnly);
    std::string bytes;
    require(sessionDocumentBytes(*restored.document(),bytes,error) && bytes == raw && !restored.document()->modified(),
        "portable archive preserves clean encoded bytes");
    restored.activatePane(false); await(restored);
    require(restored.globalSelections().ranges.size() == selection.ranges.size(),
        "switching restored panes retains independent multiselections");
    // A local page draft must be included even before the periodic commit fires.
    restored.gotoLine(1); await(restored);
    std::fprintf(stderr,"[session-tests] draft\n");
    restored.editor()->send(SCI_SETSEL,0,0);
    restored.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("// draft\n"));
    h.savePath = (root/"modified.nss").u8string(); app.onCommand(CmdSaveSession);
    require(h.lastAlert.empty(),"manual capture commits bounded pending page draft");
    h.openPath = h.savePath; app.onCommand(CmdLoadSession); await(*h.frames[0]);
    std::fprintf(stderr,"[session-tests] restored draft\n");
    require(h.frames[0]->document()->modified(),"manual archive retains unsaved modified state");
    require(h.frames[0]->sessionState().hasSyntax && h.frames[0]->sessionState().syntax.lexer == config.lexer,
        "dirty archived document retains its selected language and rebuilds syntax");
    std::string prefix;
    require(h.frames[0]->document()->read(2,18,prefix,error) && prefix.substr(0,4) == std::string("/\0/\0",4),
        "pending encoded page draft survives portable session");
    {
        auto custom = std::make_shared<CustomLanguage>();
        custom->name = "PortableCustom"; custom->extensions = ".portable"; custom->keywords = "int return";
        custom->foldOpen = "{"; custom->foldClose = "}"; custom->colours[0] = 0x123456;
        custom->fonts[0] = "Courier"; custom->fontSizes[0] = 14;
        SyntaxConfiguration udl; udl.lexer = "notepadsharp_custom"; udl.custom = custom;
        udl.keywords[0] = custom->keywords; udl.tabWidth = 7; udl.properties = {{"fold","1"},{"fold.compact","0"}};
        bool ready = false; h.frames[0]->rebuildSyntax(udl,[&](bool ok) { ready = ok; }); await(*h.frames[0]);
        require(ready,"build session-only custom language");
        auto &paged = *h.frames[0];
        paged.activatePane(false); await(paged); paged.gotoLine(1); await(paged);
        auto *editor = paged.editor();
        editor->send(SCI_SETVIRTUALSPACEOPTIONS,SCVS_USERACCESSIBLE|SCVS_RECTANGULARSELECTION);
        editor->send(SCI_SETMULTIPASTE,SC_MULTIPASTE_EACH); editor->send(SCI_SETADDITIONALSELECTIONTYPING,0);
        editor->send(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
        editor->send(SCI_SETRECTANGULARSELECTIONANCHOR,editor->send(SCI_GETLINEENDPOSITION,2));
        editor->send(SCI_SETRECTANGULARSELECTIONCARET,1);
        editor->send(SCI_SETRECTANGULARSELECTIONANCHORVIRTUALSPACE,4);
        editor->send(SCI_SETSELECTIONMODE,SC_SEL_THIN);
        const auto shaped = paged.sessionState();
        require(shaped.views[0].selections.mode == SC_SEL_THIN && shaped.views[0].selections.virtualSpace(),
            "portable fixture retains thin rectangle and virtual columns");
        h.savePath = (root/"custom.nss").u8string(); app.onCommand(CmdSaveSession);
        h.openPath = h.savePath; app.onCommand(CmdLoadSession); await(*h.frames[0]);
        const auto actual = h.frames[0]->sessionState();
        require(actual.hasSyntax && actual.syntax.custom && actual.syntax.custom->name == custom->name &&
            actual.syntax.custom->colours[0] == 0x123456 && actual.syntax.custom->fonts[0] == "Courier" &&
            actual.syntax.custom->fontSizes[0] == 14 && actual.syntax.tabWidth == 7 &&
            actual.syntax.properties == udl.properties,"custom syntax rules and styles travel inside archive without installed language");
        const auto &a = actual.views[0].selections,&e = shaped.views[0].selections;
        require(a.mode == e.mode && a.main == e.main && a.ranges.size() == e.ranges.size() &&
            actual.views[0].virtualSpace == shaped.views[0].virtualSpace &&
            actual.views[0].multiPaste == SC_MULTIPASTE_EACH && !actual.views[0].multipleTyping,
            "portable encoded session preserves thin shape and per-view input options");
        for (size_t n = 0;n < a.ranges.size();++n)
            require(a.ranges[n].anchor == e.ranges[n].anchor && a.ranges[n].caret == e.ranges[n].caret &&
                a.ranges[n].anchorSpace == e.ranges[n].anchorSpace && a.ranges[n].caretSpace == e.ranges[n].caretSpace,
                "portable session retains every source-byte and virtual endpoint");
    }
    {
        const auto manifest = h.frames[0]->document()->manifest();
        app.checkpoint();
        h.openPath = (fs::u8path(h.configPath)/"recovery.nss").u8string();
        require(fs::exists(fs::u8path(h.openPath)) && fs::file_size(fs::u8path(h.openPath)) < raw.size(),
            "periodic recovery keeps lightweight metadata instead of embedding paged content");
        app.onCommand(CmdLoadSession);
        require(h.frames.size() == 1,"legacy cached session reopens one paged frame");
        await(*h.frames[0]);
        require(h.frames[0]->document() && h.frames[0]->document()->manifest() == manifest &&
            h.frames[0]->document()->modified(),"legacy cached reference survives source-frame replacement and releases old cache lock");
    }
    // Corruption and cancellation must fail before any request to close current work.
    std::string archiveBytes;
    require(readFileBounded(h.savePath,1024*1024,archiveBytes,error),"read session corruption fixture");
    const auto badPath = root/"bad.nss";
    for (const auto offset : {size_t(100),archiveBytes.size()/2,archiveBytes.size()-10}) {
        auto corrupt = archiveBytes; corrupt[offset] ^= 1;
        require(writeFileAtomic(badPath.u8string(),corrupt,error),"write corrupted session");
        const auto before = h.closeRequests; const auto current = h.frames[0].get();
        h.openPath = badPath.u8string(); app.onCommand(CmdLoadSession);
        require(h.closeRequests == before && h.frames[0].get() == current,
            "corrupted metadata, payload or checksum leaves current session intact");
    }
    h.cancelIO = true; h.openPath = h.savePath;
    const auto before = h.closeRequests; app.onCommand(CmdLoadSession);
    require(h.closeRequests == before,"cancelled archive import never requests session closure");
    const auto keep = root/"existing.nss"; require(createFileExclusive(keep.u8string(),"keep",error),"create cancellation save target");
    h.savePath = keep.u8string(); app.onCommand(CmdSaveSession);
    require(readFileBounded(keep.u8string(),100,bytes,error) && bytes == "keep","cancelled archive save preserves existing target");
    h.cancelIO = false; h.refuseClose = true; h.openPath = (root/"modified.nss").u8string();
    const auto current = h.frames[0].get(); app.onCommand(CmdLoadSession);
    require(h.frames[0].get() == current,"declined session replacement retains existing paged frame");
    // Missing-source snapshots retain exclusive-create protection on later saves.
    auto missing = DiskDocument::create((root/"never-created.bin").u8string(),h.folderSnapshotDirectory(),progress,error);
    require(missing && missing->replace(0,0,"abc",error),"create missing-source archive fixture");
    PagedSession state; state.modified = true; state.archiveSource = missing->snapshot(error);
    ResourceLimits limits;
    require(SessionArchive::write((root/"raw.nss").u8string(),"metadata",{state},limits,progress,error),"write missing-source archive");
    SessionArchive::Loaded loaded;
    require(SessionArchive::read((root/"raw.nss").u8string(),h.folderSnapshotDirectory(),loaded,limits,progress,error) &&
        loaded.documents[0]->sourceMissing(),"archive retains missing-source state");
    require(createFileExclusive(missing->path(),"external",error) &&
        !loaded.documents[0]->save(missing->path(),progress,error,false),"import never overwrites newly appeared missing source");
    missing->discard();
    {
        ResourceLimits small; small.sessionMetadataMiB = 1;
        const auto capped = root/"capped.nss";
        require(!SessionArchive::write(capped.u8string(),std::string(1024*1024+1,'x'),{},small,progress,error) &&
            !fs::exists(capped),"metadata budget refuses archive before writing a target");
        const auto largePath = root/"large.txt";
        auto large = DiskDocument::create(largePath.u8string(),h.folderSnapshotDirectory(),progress,error);
        const std::string block(65536,'z');
        require(large && large->rewrite([&](const FileByteSink &sink,std::string &) {
            for (int i = 0;i < 272;++i) if (!sink(block.data(),block.size())) return false;
            return true;
        },progress,error),"create 17 MiB archive source without full-file input buffer");
        PagedSession item; item.modified = true; item.archiveSource = large->snapshot(error);
        require(SessionArchive::write((root/"large.nss").u8string(),"metadata",{item},limits,progress,error),
            "stream paged archive beyond normal editor size");
        item.archiveSource.reset(); large->discard(); large.reset();
        SessionArchive::Loaded largeLoaded;
        require(SessionArchive::read((root/"large.nss").u8string(),h.folderSnapshotDirectory(),largeLoaded,limits,progress,error) &&
            largeLoaded.documents[0]->size() == 17*1024*1024 &&
            largeLoaded.documents[0]->read(17*1024*1024-65536,65536,bytes,error) && bytes == block,
            "large archive survives cache removal and restores its last block");
    }
    for (const auto &f : h.frames) f->detachSession(false);
}
