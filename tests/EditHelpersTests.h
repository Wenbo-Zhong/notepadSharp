#pragma once
#include "Redaction.h"

inline void runEditHelpersTests(const std::filesystem::path &root) {
    TestHost host; App app(host); host.observer = &app; app.start();
    const std::string original = "A中😀\r\nB\nuntouched\nXY";
    host.text(original.c_str()); host.sci(SCI_EMPTYUNDOBUFFER);
    host.sci(SCI_SETSELECTION,11,0);
    host.sci(SCI_ADDSELECTION,host.sci(SCI_GETLENGTH),host.sci(SCI_GETLENGTH)-2);
    app.onCommand(CmdRedact);
    const std::string blocks = "███\r\n█\nuntouched\n██";
    require(host.text() == blocks,"redaction masks one Unicode scalar and preserves CR LF across multiple selections");
    app.onCommand(CmdUndo);
    require(host.text() == original && !host.sci(SCI_CANUNDO),"redaction has one undo across all selections");
    host.sci(SCI_SETSEL,0,11); app.onCommand(CmdRedactBullet);
    require(host.text() == "●●●\r\n●\nuntouched\nXY","explicit bullet command shares original Shift behavior");
    host.sci(SCI_UNDO);
    host.sci(SCI_SETSEL,0,11);
    std::string error;
    require(!redactSelection([&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); },false,3,error) &&
        host.text() == original,"redaction output budget fails before editing");
    for (const auto &[id,cmd] : std::vector<std::pair<int,int>>{
        {42106,CmdRedact},{42038,CmdPasteHtml},{42039,CmdPasteRtf},{42087,CmdCopyAllNames},{42088,CmdCopyAllPaths}}) {
        require(nppCommandId(id) == cmd,"original helper menu IDs map to shared commands");
        MacroStep step; step.kind = 1; step.message = cmd;
        require(App::validateMacroSteps({step}),"original helper action can import and replay as a menu macro");
    }

    const auto command = [](MainFrame &frame,int id) {
        wxCommandEvent event(wxEVT_MENU,id); frame.GetEventHandler()->ProcessEvent(event);
    };
    const auto a = root/"clipboard-a.txt",b = root/"clipboard-b.txt";
    require(writeFileAtomic(a.u8string(),"plain",error) && writeFileAtomic(b.u8string(),"second",error),"write clipboard file fixtures");
    MainFrame frame((root/"clipboard-main-state").u8string()); frame.Show();
    // Save the named fixtures without an interactive confirmation, including
    // assertion unwinding, before MainFrame runs its real close path.
    struct FinishMain {
        MainFrame &frame;
        ~FinishMain() { frame.app_.saveAll(false); }
    } finishMain{frame};
    frame.app_.openPath(a.u8string());
    auto *editor = frame.docs_.at(frame.app_.activeDocument())->primary();
    const auto putFormat = [](bool html,const std::string &bytes) {
#ifdef __WXOSX__
        wxDataFormat format(html ? "public.html" : "public.rtf");
#elif defined(__WXMSW__)
        wxDataFormat format(html ? "HTML Format" : "Rich Text Format");
#else
        wxDataFormat format(html ? "text/html" : "text/rtf");
#endif
        auto *data = new wxCustomDataObject(format); data->SetData(bytes.size(),bytes.data());
        require(wxTheClipboard->Open(),"open real rich clipboard");
        const bool saved = wxTheClipboard->SetData(data); wxTheClipboard->Close();
        require(saved,"publish actual rich clipboard format");
    };
    const std::string html = "Version:1.0\r\n<html><b>原始</b></html>";
    std::fprintf(stderr,"[edit-helpers] native rich clipboard\n");
    putFormat(true,html); editor->send(SCI_SELECTALL); command(frame,CmdPasteHtml);
    require(frame.app_.textSnapshot(frame.app_.activeDocument()) == html,"HTML paste inserts complete source payload including header");
    const std::string rtf = "{\\rtf1\\ansi {\\b raw} \\u20013?}";
    putFormat(false,rtf); editor->send(SCI_SELECTALL); command(frame,CmdPasteRtf);
    require(frame.app_.textSnapshot(frame.app_.activeDocument()) == rtf,"RTF paste inserts raw control words without rendering");
    command(frame,CmdUndo);
    require(frame.app_.textSnapshot(frame.app_.activeDocument()) == html,"raw payload paste is undoable");
    frame.app_.openPath(b.u8string()); command(frame,CmdCloneOtherView);
    std::fprintf(stderr,"[edit-helpers] bulk names and paths\n");
    command(frame,CmdCopyAllNames);
    std::string copied;
    require(wxTheClipboard->Open(),"open actual copied file list");
    const bool received = NativePaste::clipboardText(copied); wxTheClipboard->Close();
    require(received && copied == "clipboard-a.txt\r\nclipboard-b.txt\r\n",
        "bulk names follow main then secondary tab order, omit decorations and deduplicate clones");
    command(frame,CmdCopyAllPaths);
    require(wxTheClipboard->Open(),"read full paths"); const bool pathsReceived = NativePaste::clipboardText(copied); wxTheClipboard->Close();
    require(pathsReceived && copied == a.u8string()+"\r\n"+b.u8string()+"\r\n",
        "bulk paths use original trailing CRLF and include each document once");

    wxFrame parent(nullptr,wxID_ANY,"Remote redaction"); parent.Show();
    std::fprintf(stderr,"[edit-helpers] remote paged edits\n");
    const std::string remote = "ab\r\ncd\n"+std::string(70000,'x')+"\n中😀\r\nZ";
    const auto path = root/"redact-remote.txt";
    require(writeFileAtomic(path.u8string(),remote,error),"write remote multi-selection redaction fixture");
    DiskEditorFrame disk(&parent,path.u8string(),(root/"redact-cache").u8string(),false,false,0,1,&app);
    awaitDiskEditorFrame(disk);
    DiskSelections selection;
    selection.ranges = {{0,7,0,0},{70008,remote.size(),0,0}};
    auto state = disk.sessionState(); state.views[0].selections = selection;
    state.views[0].anchor = 0; state.views[0].caret = 7;
    disk.restoreSession(state); awaitDiskEditorFrame(disk);
    disk.dispatchCommand(CmdRedactBullet); awaitDiskEditorFrame(disk);
    std::string result; DiskDocument::Progress progress;
    require(disk.document()->readText(0,disk.document()->size(),200000,result,progress,error) &&
        result == "●●\r\n●●\n"+std::string(70000,'x')+"\n●●\r\n●",
        "paged redaction covers remote disjoint selections while preserving unselected bytes");
    disk.dispatchCommand(CmdUndo); awaitDiskEditorFrame(disk);
    require(disk.document()->readText(0,disk.document()->size(),200000,result,progress,error) && result == remote,
        "paged redaction undoes as one document operation");
    putFormat(true,html); disk.setSelection(70008,remote.size()); awaitDiskEditorFrame(disk);
    disk.dispatchCommand(CmdPasteHtml); awaitDiskEditorFrame(disk);
    require(disk.document()->readText(0,disk.document()->size(),200000,result,progress,error) &&
        result == remote.substr(0,70008)+html,"paged HTML paste replaces global selection with exact source payload");
}
