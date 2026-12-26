#pragma once
#include "DiskEditor.h"

inline void runDiskViewportTests(const std::filesystem::path &temp) {
    const auto root = temp/"viewport"; std::filesystem::create_directories(root);
    const auto path = root/"source.txt";
    { std::ofstream out(path); for (int n = 0;n < 16000;++n) out << "line " << n << " 中文 abc 0123456789\n"; }
    wxFrame parent(nullptr,wxID_ANY,"Whole document viewport");
    parent.SetClientSize(1100,820); parent.Show();
    auto await = [](DiskEditorFrame &frame,const std::function<bool()> &ready = {}) {
        const auto end = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        do {
            wxYieldIfNeeded(); frame.poll(); wxTheApp->ProcessPendingEvents();
            if (!frame.busy() && (!ready || ready())) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        } while (std::chrono::steady_clock::now() < end);
        require(false,"whole document viewport finishes background work");
    };
    DiskEditorFrame frame(&parent,path.u8string(),(root/"cache").u8string()); frame.Show(); await(frame);
    std::fprintf(stderr,"[layout] initial lines=%llu rows=%llu page=%llu/%llu status=%s\n",
        (unsigned long long)frame.document()->lineCount(),
        (unsigned long long)(frame.screenLayout() ? frame.screenLayout()->rowCount() : 0),
        (unsigned long long)frame.page().begin,(unsigned long long)frame.page().end,frame.statusText().ToUTF8().data());
    require(frame.document()->lineCount() == 16001,"global scrollbar uses full logical line count");
    frame.setSelection(0,4);
    frame.scrollTo(12000); await(frame);
    require(frame.viewportRow() == 12000 && frame.page().begin > DiskDocument::PageBytes &&
        frame.editor()->send(SCI_GETLENGTH) < 100000,"global scroll loads a bounded remote projection");
    require(frame.selectionRange().begin == 0 && frame.selectionRange().end == 4,
        "scroll preserves offscreen global selection");
    auto *bar = frame.views()->globalScrollbar(false);
    wxScrollEvent drag(wxEVT_SCROLL_THUMBTRACK,bar->GetId(),(bar->GetRange()-bar->GetThumbSize())/2,wxVERTICAL);
    bar->GetEventHandler()->ProcessEvent(drag);
    // A second drag is deliberately delivered while the first page is loading.
    wxScrollEvent last(wxEVT_SCROLL_THUMBTRACK,bar->GetId(),bar->GetRange()-bar->GetThumbSize(),wxVERTICAL);
    bar->GetEventHandler()->ProcessEvent(last); await(frame);
    require(frame.viewportRow() >= 15990,"thumb drag queues its newest whole-file target");
    frame.scrollTo(0); await(frame);
    require(frame.viewportRow() == 0 && frame.selectionRange().end == 4,"scroll returns to original selection without editing");
    frame.setMap(true); await(frame,[&] { return frame.overview()->source() != nullptr; });
    const auto map = frame.overview()->source();
    require(map->total == 16001 && !map->byteAxis && map->pixels[900*DiskOverview::Columns] != 0,
        "overview raster includes content beyond current page");
    wxMouseEvent mapClick(wxEVT_LEFT_UP); mapClick.SetPosition(wxPoint(50,frame.overview()->GetClientSize().y*3/4));
    frame.overview()->GetEventHandler()->ProcessEvent(mapClick); await(frame);
    require(frame.viewportRow() > 11500 && frame.viewportRow() < 12500,"real map click navigates global lines");
    frame.setDual(true); await(frame);
    frame.activatePane(true); await(frame); frame.scrollTo(100); await(frame);
    frame.activatePane(false); await(frame);
    const auto originalDelta = frame.visibleViewportLine(frame.views()->primary())-
        frame.visibleViewportLine(frame.views()->secondary());
    frame.setSyncScroll(true); frame.scrollTo(8000); await(frame);
    const auto state = frame.sessionState();
    DiskDocument::Progress progress; std::string error; DiskDocument::Location a,b;
    require(frame.document()->location(state.views[0].begin,a,progress,error) &&
        frame.document()->location(state.views[1].begin,b,progress,error) &&
        static_cast<intptr_t>(b.line)-1+frame.views()->secondary()->DocLineFromVisible(frame.views()->secondary()->GetFirstVisibleLine()) ==
        std::max<intptr_t>(0,static_cast<intptr_t>(a.line)-1+
            frame.views()->primary()->DocLineFromVisible(frame.views()->primary()->GetFirstVisibleLine())-originalDelta),
        "independent bounded panes retain original global line difference and clamp at document start");
    require(state.map && state.syncScroll && !frame.hasUnsavedChanges(),"viewport options persist without dirtying file");
    frame.setSyncScroll(false); frame.setMap(false); frame.restoreSession(state); await(frame);
    require(frame.mapShown() && frame.syncScroll(),"session restores whole-file map and synchronization");
    DiskOverview cancelled; progress.cancel = true;
    require(!cancelled.build(*frame.document(),progress,error) && !error.empty(),"overview cancellation rejects incomplete raster");

    const auto longPath = root/"single-line.txt";
    { std::ofstream out(longPath); out << std::string(300000,'x'); }
    DiskEditorFrame longLine(&parent,longPath.u8string(),(root/"long-cache").u8string()); await(longLine);
    require(longLine.screenLayout() && longLine.screenLayout()->rowCount() > 1000,
        "single huge line uses actual native screen rows");
    longLine.scrollTo(1500); await(longLine);
    uint64_t expected = 0;
    require(longLine.screenLayout()->rowAt(1500,expected,error) &&
        longLine.viewportRow() == 1500 && longLine.page().begin == expected &&
        longLine.editor()->send(SCI_GETLENGTH) <= DiskDocument::PageBytes,
        "single huge line scrolls to an exact wrapped row with bounded native geometry");

    // Measure against a real full native control, including the clipped
    // continuation's tab phase, wrap indent and Unicode scalar boundaries.
    std::string complex = "  \t";
    for (int n = 0;n < 7000;++n) complex += "alpha\t中😀 é beta gamma ";
    complex += "\r\nlast\n";
    const auto complexPath = root/"native-wrapped.txt";
    require(writeFileAtomic(complexPath.u8string(),complex,error),"write native wrap reference");
    DiskEditorFrame wrapped(&parent,complexPath.u8string(),(root/"wrap-cache").u8string()); await(wrapped);
    wxFrame referenceParent(nullptr,wxID_ANY,"Full native wrap reference");
    referenceParent.SetClientSize(wrapped.editor()->GetSize());
    auto *reference = new EditorBridge(&referenceParent); reference->SetSize(wrapped.editor()->GetSize());
    referenceParent.Show();
    reference->send(SCI_SETVSCROLLBAR,wrapped.editor()->send(SCI_GETVSCROLLBAR));
    reference->send(SCI_SETHSCROLLBAR,wrapped.editor()->send(SCI_GETHSCROLLBAR));
    for (auto *view : {wrapped.editor(),reference}) {
        view->send(SCI_STYLESETFONT,STYLE_DEFAULT,reinterpret_cast<intptr_t>("Courier"));
        view->send(SCI_STYLESETSIZE,STYLE_DEFAULT,12); view->send(SCI_STYLECLEARALL);
        view->send(SCI_SETWRAPMODE,SC_WRAP_WORD); view->send(SCI_SETWRAPINDENTMODE,SC_WRAPINDENT_INDENT);
        view->send(SCI_SETTABWIDTH,4); view->send(SCI_SETINDENT,4);
        view->send(SCI_SETMARGINLEFT,0,0); view->send(SCI_SETMARGINRIGHT,0,0);
    }
    reference->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(complex.data()));
    reference->Refresh(); wxYieldIfNeeded();
    wrapped.scrollTo(1300); await(wrapped);
    // The paged view recomputes its line-number margin after the font change.
    for (int margin = 0;margin < 5;++margin)
        reference->send(SCI_SETMARGINWIDTHN,margin,wrapped.editor()->send(SCI_GETMARGINWIDTHN,margin));
    NSLayoutStamp refStamp,diskStamp;
    reference->send(NS_SCI_GETLAYOUTSTAMP,0,reinterpret_cast<intptr_t>(&refStamp));
    wrapped.editor()->send(NS_SCI_GETLAYOUTSTAMP,0,reinterpret_cast<intptr_t>(&diskStamp));
    require(refStamp.width == diskStamp.width,"full and paged native controls have the same text width");
    // Complete pending wraps synchronously even if wxYield did not deliver a paint.
    reference->send(SCI_ENSUREVISIBLE,reference->send(SCI_GETLINECOUNT)-1);
    std::fprintf(stderr,"[layout] compare cache=%llu full=%ld+%ld+%ld widths=%d/%d stamps=%llu/%llu\n",
        (unsigned long long)wrapped.screenLayout()->rowCount(),
        long(reference->send(SCI_WRAPCOUNT,0)),long(reference->send(SCI_WRAPCOUNT,1)),long(reference->send(SCI_WRAPCOUNT,2)),
        diskStamp.width,refStamp.width,(unsigned long long)diskStamp.generation,(unsigned long long)refStamp.generation);
    require(wrapped.screenLayout()->rowCount() ==
        static_cast<uint64_t>(reference->send(SCI_WRAPCOUNT,0)+reference->send(SCI_WRAPCOUNT,1)+reference->send(SCI_WRAPCOUNT,2)),
        "full-document row count equals actual full native control");
    uint64_t begin = 0; require(wrapped.screenLayout()->rowAt(1300,begin,error),"read remote native row");
    reference->send(SCI_SETFIRSTVISIBLELINE,1300);
    require(wrapped.viewportRow() == 1300 && wrapped.page().begin == begin && begin > DiskDocument::PageBytes,
        "remote wrapped row retains global coordinates inside a giant logical line");
    for (intptr_t local : {intptr_t(0),intptr_t(7),intptr_t(13),intptr_t(24),intptr_t(50)}) {
        require(wrapped.editor()->send(SCI_POINTXFROMPOSITION,0,local) == reference->send(SCI_POINTXFROMPOSITION,0,begin+local) &&
            wrapped.editor()->send(SCI_POINTYFROMPOSITION,0,local) == reference->send(SCI_POINTYFROMPOSITION,0,begin+local),
            "clipped native page preserves full-control glyph positions and continuation indent");
    }
    for (auto *view : {wrapped.editor(),reference}) {
        const auto position = view == reference ? begin+5 : 5;
        view->send(SCI_SETSEL,position,position); view->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("Z"));
    }
    for (intptr_t local : {intptr_t(0),intptr_t(7),intptr_t(24),intptr_t(50)})
        require(wrapped.editor()->send(SCI_POINTXFROMPOSITION,0,local) ==
                reference->send(SCI_POINTXFROMPOSITION,0,begin+local) &&
            wrapped.editor()->send(SCI_POINTYFROMPOSITION,0,local) ==
                reference->send(SCI_POINTYFROMPOSITION,0,begin+local),
            "typing on a clipped continuation retains native tab origin and wrap indent");
    for (auto *view : {wrapped.editor(),reference}) view->SendMsg(SCI_UNDO);
    require(wrapped.editor()->send(SCI_POINTXFROMPOSITION,0,24) ==
        reference->send(SCI_POINTXFROMPOSITION,0,begin+24),"local undo restores full native clipped geometry");
    wrapped.setMap(true); await(wrapped,[&] { return wrapped.overview()->source() != nullptr; });
    require(wrapped.overview()->source()->total == wrapped.screenLayout()->rowCount() &&
        !wrapped.overview()->source()->byteAxis,"wrapped map uses exactly the scrollbar screen-row axis");
    wrapped.setMap(false);
    wrapped.setDual(true); await(wrapped);
    wrapped.views()->secondary()->send(SCI_STYLESETSIZE,STYLE_DEFAULT,16);
    wrapped.views()->secondary()->send(SCI_STYLECLEARALL);
    wrapped.views()->secondary()->send(SCI_SETZOOM,2);
    wrapped.synchronizeViewport(wrapped.views()->secondary(),700,0); await(wrapped);
    wrapped.synchronizeViewport(wrapped.views()->primary(),1300,0); await(wrapped);
    wrapped.setSynchronization(true,false,false);
    const auto delta = wrapped.synchronization().lineDelta;
    wrapped.synchronizeViewport(wrapped.views()->primary(),1800,0); await(wrapped); wrapped.poll(); await(wrapped);
    require(wrapped.visibleViewportLine(wrapped.views()->secondary()) == 1800-delta &&
        wrapped.views()->secondary()->send(SCI_GETZOOM) == 2,
        "wrapped remote panes preserve screen-row difference across different font size and zoom");
    wrapped.setSynchronization(false,false,false);
    wrapped.activatePane(false); await(wrapped);
    wrapped.setDual(false); await(wrapped);
    const auto old = wrapped.screenLayout();
    wrapped.editor()->send(SCI_SETZOOM,3); wrapped.scrollTo(1300); await(wrapped);
    require(wrapped.screenLayout() != old && wrapped.viewportRow() == 1300,
        "font zoom invalidates exact row cache without changing requested screen row");
    uint64_t topBeforeResize = 0;
    require(wrapped.screenLayout()->rowAt(wrapped.viewportRow(),topBeforeResize,error),"read top source position before resize");
    const auto layoutBeforeResize = wrapped.screenLayout();
    wrapped.SetClientSize(wrapped.GetClientSize().x-120,wrapped.GetClientSize().y); wxYieldIfNeeded();
    await(wrapped,[&] { return wrapped.screenLayout() != layoutBeforeResize; });
    uint64_t topAfterResize = 0,nextAfterResize = 0;
    require(wrapped.screenLayout()->rowAt(wrapped.viewportRow(),topAfterResize,error) &&
        wrapped.screenLayout()->rowAt(wrapped.viewportRow()+1,nextAfterResize,error) &&
        topAfterResize <= topBeforeResize && topBeforeResize < nextAfterResize,
        "automatic width invalidation keeps the same source location on the top screen row");
    NSLayoutStamp stamp; NSNativeLayoutPtr native;
    reference->send(NS_SCI_GETLAYOUTSTAMP,0,reinterpret_cast<intptr_t>(&stamp));
    reference->send(NS_SCI_CAPTURELAYOUT,0,reinterpret_cast<intptr_t>(&native));
    progress.cancel = true; error.clear();
    require(!DiskLayout::create(old->source(),{},native,ResourceLimits{},progress,error) &&
        error.find("取消") != std::string::npos,"cancelled layout publishes no incomplete global index");
    progress.cancel = false; error.clear(); ResourceLimits tiny; tiny.layoutLineMiB = 0;
    require(!DiskLayout::create(old->source(),{},native,tiny,progress,error) &&
        error.find("预算") != std::string::npos,"layout budget failure leaves the existing immutable cache available");
    progress.cancel = false; error.clear();
    DiskOverview foldedMap;
    uint64_t secondLine = 0;
    require(old->rowOfLine(1,secondLine,error) && old->overview(foldedMap,{{0,1}},progress,error) &&
        foldedMap.total == old->rowCount()-secondLine && foldedMap.total == 2,
        "hiding a giant wrapped logical line removes all of its screen rows from the map");

    // Styled layout uses the same realised fonts, hidden runs and case forcing
    // as the real native view, with custom tabstops in global line coordinates.
    std::string styled = "a\t",styles(2,0);
    for (int i = 0;i < 40;++i) {
        for (const auto &[word,style] : std::vector<std::pair<std::string,char>>{
                {"small ",0},{"Bold ",1},{"hidden ",2},{"ßé ",3}}) {
            styled += word; styles.append(word.size(),style);
        }
    }
    styled += "\n"; styles += char(0);
    reference->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(styled.c_str()));
    reference->send(SCI_SETZOOM,0); reference->send(SCI_SETWRAPINDENTMODE,SC_WRAPINDENT_FIXED);
    reference->send(SCI_SETWRAPSTARTINDENT,0);
    reference->send(SCI_STYLESETSIZE,1,18); reference->send(SCI_STYLESETBOLD,1,1);
    reference->send(SCI_STYLESETVISIBLE,2,0); reference->send(SCI_STYLESETCASE,3,SC_CASE_UPPER);
    reference->send(SCI_STARTSTYLING); reference->send(SCI_SETSTYLINGEX,styles.size(),reinterpret_cast<intptr_t>(styles.data()));
    reference->send(SCI_ADDTABSTOP,0,50); reference->send(SCI_ADDTABSTOP,0,150);
    reference->Refresh(); wxYieldIfNeeded();
    reference->send(NS_SCI_CAPTURELAYOUT,7,reinterpret_cast<intptr_t>(&native));
    reference->send(SCI_ENSUREVISIBLE,reference->send(SCI_GETLINECOUNT)-1);
    NSLineLayout measured; std::exception_ptr failed;
    std::thread measureWorker([&] { try { measured = native->measure(styled,styles,7); } catch (...) { failed = std::current_exception(); } });
    measureWorker.join(); if (failed) std::rethrow_exception(failed);
    require(measured.starts.size() == static_cast<size_t>(reference->send(SCI_WRAPCOUNT,0)) &&
        std::abs(measured.positions[2]-(reference->send(SCI_POINTXFROMPOSITION,0,2)-
            reference->send(SCI_POINTXFROMPOSITION,0,0))) < 1,
        "worker styled row count and global custom tabstop match actual full native control");

    const std::string extendedText = "a\xc2\x85" "b\xe2\x80\xa8" "c\xe2\x80\xa9" "d\r\nlast\r";
    reference->send(SCI_SETILEXER,0,reinterpret_cast<intptr_t>(CreateLexer("cpp")));
    reference->send(SCI_SETLINEENDTYPESALLOWED,SC_LINE_END_TYPE_UNICODE);
    reference->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(extendedText.c_str()));
    reference->send(NS_SCI_CAPTURELAYOUT,0,reinterpret_cast<intptr_t>(&native));
    const auto extendedPath = root/"unicode-ends.txt";
    require(writeFileAtomic(extendedPath.u8string(),extendedText,error),"write extended line-end layout fixture");
    auto extendedDocument = DiskDocument::open(extendedPath.u8string(),(root/"ends-cache").u8string(),progress,error);
    require(!!extendedDocument,error.c_str());
    auto extendedSource = StreamArtifacts::PrintSnapshot::create(*extendedDocument,false,progress,error);
    auto extendedLayout = DiskLayout::create(extendedSource,{},native,ResourceLimits{},progress,error);
    require(extendedLayout && native->unicodeLineEnds() &&
        extendedLayout->rowCount() == static_cast<uint64_t>(reference->send(SCI_GETLINECOUNT)),
        "active Unicode NEL LS PS and final CR produce actual native line boundaries");
    extendedDocument->discard();
}
