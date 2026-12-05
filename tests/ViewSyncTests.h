#pragma once
#include "ZoomPreferencesTests.h"

inline void runViewSyncTests(const std::filesystem::path &root) {
    runZoomPreferencesTests(root);
    const auto command = [](MainFrame &frame,int id) {
        wxCommandEvent event(wxEVT_MENU,id); frame.GetEventHandler()->ProcessEvent(event);
    };
    const auto update = [](EditorBridge *view,int flags) {
        wxStyledTextEvent event(wxEVT_STC_UPDATEUI,view->GetId()); event.SetUpdated(flags);
        view->GetEventHandler()->ProcessEvent(event);
    };
    const auto sender = [](EditorBridge *view) -> ViewSyncSend {
        return [view](unsigned m,uintptr_t w,intptr_t l) { return view->send(m,w,l); };
    };
    std::string text;
    for (int n = 0;n < 3000;++n) text += std::string(200,'x')+"\n";
    const auto a = root/"sync-main.txt",b = root/"sync-sub.txt";
    std::string error;
    require(writeFileAtomic(a.u8string(),text,error) && writeFileAtomic(b.u8string(),text,error),"write long sync fixtures");
    MainFrame frame((root/"sync-state").u8string()); frame.Show();
    frame.app_.openPath(a.u8string()); const int mainId = frame.app_.activeDocument();
    frame.app_.openPath(b.u8string()); command(frame,CmdMoveOtherView);
    auto *main = frame.docs_.at(mainId)->primary();
    auto *sub = frame.docs_.at(frame.app_.activeDocument())->primary();
    for (auto *view : {main,sub}) {
        view->send(SCI_SETWRAPMODE,SC_WRAP_NONE); view->send(SCI_SETSCROLLWIDTH,8000);
    }
    main->send(SCI_SETZOOM,0); sub->send(SCI_SETZOOM,5);
    command(frame,CmdSwitchView); main->SetFocus(); wxYieldIfNeeded();
    main->send(SCI_SETFIRSTVISIBLELINE,100); sub->send(SCI_SETFIRSTVISIBLELINE,40);
    main->send(SCI_SETXOFFSET,10*viewColumnWidth(sender(main)));
    sub->send(SCI_SETXOFFSET,4*viewColumnWidth(sender(sub)));
    std::fprintf(stderr,"[view-sync] capture main=%ld sub=%ld\n",
        long(main->send(SCI_GETFIRSTVISIBLELINE)),long(sub->send(SCI_GETFIRSTVISIBLELINE)));
    command(frame,CmdSyncScroll);
    main->send(SCI_SETFIRSTVISIBLELINE,130); update(main,SC_UPDATE_V_SCROLL);
    std::fprintf(stderr,"[view-sync] vertical main=%ld sub=%ld col=%ld focus=%d active=%d\n",
        long(main->send(SCI_GETFIRSTVISIBLELINE)),long(sub->send(SCI_GETFIRSTVISIBLELINE)),
        long(viewColumn(sender(sub))),main->HasFocus(),frame.app_.activeDocument());
    require(sub->send(SCI_GETFIRSTVISIBLELINE) == 70 &&
        viewColumn(sender(sub)) == 4,"vertical sync preserves display-line offset and independent horizontal viewport");
    command(frame,CmdSyncHorizontal);
    main->send(SCI_SETXOFFSET,15*viewColumnWidth(sender(main))); update(main,SC_UPDATE_H_SCROLL);
    require(viewColumn(sender(sub)) == 9,"horizontal sync preserves whole-column offset across different font widths");
    command(frame,CmdSyncScroll);
    main->send(SCI_SETFIRSTVISIBLELINE,180); update(main,SC_UPDATE_V_SCROLL);
    require(sub->send(SCI_GETFIRSTVISIBLELINE) == 70,"turning off vertical sync retains horizontal sync");
    command(frame,CmdZoomIn);
    require(main->send(SCI_GETZOOM) == 1 && sub->send(SCI_GETZOOM) == 5,"zoom command changes only active view");
    command(frame,CmdSyncZoom);
    require(main->send(SCI_GETZOOM) == sub->send(SCI_GETZOOM),"enabling zoom sync aligns secondary to active view");
    command(frame,CmdZoomIn);
    require(main->send(SCI_GETZOOM) == 2 && sub->send(SCI_GETZOOM) == 2,"zoom sync follows subsequent zoom commands");
    command(frame,CmdSyncZoom); command(frame,CmdZoomReset);
    require(main->send(SCI_GETZOOM) == 0 && sub->send(SCI_GETZOOM) == 2,"disabling zoom sync restores independent zoom");
    const auto state = frame.sessionViews(mainId);
    std::ostringstream encoded; writeSessionViews(encoded,state);
    std::istringstream input(encoded.str()); SessionViews restored;
    require(readSessionViews(input,restored,frame.app_.settings().resources) &&
        !restored.synchronization.vertical && restored.synchronization.horizontal &&
        !restored.synchronization.zoom && restored.synchronization.columnDelta == 6 &&
        restored.views[0].zoom == 0,"session serializes independent sync settings and original column offset");
    require(nppCommandId(44035) == CmdSyncScroll && nppCommandId(44036) == CmdSyncHorizontal &&
        nppCommandId(44027) == CmdSyncZoom,"original synchronization IDs have distinct routes");

    wxFrame parent(nullptr,wxID_ANY,"Paged synchronization"); parent.SetClientSize(1100,820); parent.Show();
    DiskEditorFrame disk(&parent,a.u8string(),(root/"sync-paged-cache").u8string(),false,false,0,1,&frame.app_);
    awaitDiskEditorFrame(disk); disk.setDual(true); awaitDiskEditorFrame(disk);
    for (auto *view : {disk.views()->primary(),disk.views()->secondary()}) {
        view->send(SCI_SETWRAPMODE,SC_WRAP_CHAR);
        view->send(SCI_ENSUREVISIBLE,100);
        require(view->send(SCI_VISIBLEFROMDOCLINE,100) > 100,"sync fixture has measured wrapped display-line heights");
        view->send(SCI_SETWRAPMODE,SC_WRAP_NONE);
    }
    // Request the viewport immediately, before a paint can retire old heights.
    disk.synchronizeViewport(disk.views()->primary(),100,0); awaitDiskEditorFrame(disk);
    std::fprintf(stderr,"[view-sync] after primary scroll=%ld secondary=%ld\n",
        long(disk.visibleViewportLine(disk.views()->primary())),long(disk.visibleViewportLine(disk.views()->secondary())));
    require(disk.visibleViewportLine(disk.views()->primary()) == 100,
        "paged viewport resolves native wrap heights before reusing its current page");
    disk.synchronizeViewport(disk.views()->secondary(),500,0); awaitDiskEditorFrame(disk);
    require(disk.visibleViewportLine(disk.views()->secondary()) == 500,"paged secondary reaches requested global line");
    disk.setSynchronization(true,false,false);
    std::fprintf(stderr,"[view-sync] global primary=%ld secondary=%ld delta=%ld\n",
        long(disk.visibleViewportLine(disk.views()->primary())),long(disk.visibleViewportLine(disk.views()->secondary())),
        long(disk.synchronization().lineDelta));
    require(disk.synchronization().lineDelta == -400,"paged sync captures global position difference");
    disk.synchronizeViewport(disk.views()->primary(),600,0); awaitDiskEditorFrame(disk);
    disk.poll(); awaitDiskEditorFrame(disk);
    require(disk.visibleViewportLine(disk.views()->secondary()) == 1000 &&
        disk.views()->secondary()->send(SCI_GETLENGTH) <= DiskDocument::PageBytes,
        "paged vertical sync keeps global offset across remote bounded projections");
}
