#pragma once

inline void runUtilityPanelParityTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"utility-panel-parity"; fs::create_directories(root);
    auto command = [](MainFrame &frame,int id) {
        wxCommandEvent e(wxEVT_MENU,id); frame.GetEventHandler()->ProcessEvent(e);
    };
    auto await = [](auto ready) {
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (!ready() && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        require(ready(),"utility panel operation completes");
    };
    MainFrame frame((root/"state").u8string()); frame.Show();
    struct CleanOrdinary {
        MainFrame &frame;
        ~CleanOrdinary() { for (const auto &[id,view] : frame.docs_) view->send(SCI_SETSAVEPOINT); }
    } clean{frame};
    CharacterPanel *characters = nullptr; ClipboardHistoryPanel *history = nullptr; wxButton *restore = nullptr;
    std::function<void(wxWindow *)> find = [&](wxWindow *parent) {
        for (auto *child : parent->GetChildren()) {
            if (auto *panel = dynamic_cast<CharacterPanel *>(child)) characters = panel;
            if (auto *panel = dynamic_cast<ClipboardHistoryPanel *>(child)) history = panel;
            if (auto *button = dynamic_cast<wxButton *>(child); button && button->GetLabel() == "恢复完整界面") restore = button;
            find(child);
        }
    };
    find(&frame);
    require(characters && history && restore,"actual utility docks and clickable restore entry exist");
    for (const auto &pair : {std::pair<int,int>{42051,CmdCharacterPanel},{42052,CmdClipboardHistory},
        {44011,CmdDistractionFree},{44020,CmdIndentGuides},{44041,CmdWrapSymbols},{41024,CmdCloseUnchanged},
        {41026,CmdCloseButPinned},{42102,CmdReadOnlyAll},{42103,CmdClearReadOnlyAll}})
        require(nppCommandId(pair.first) == pair.second,"original utility command is importable");
    command(frame,CmdCharacterPanel);
    require(frame.GetMenuBar()->IsChecked(CmdCharacterPanel) && characters->IsShown() &&
        characters->table()->GetNumberRows() == 256 && characters->table()->GetNumberCols() == 6,"character menu shows complete table");
    require(characters->table()->GetCellValue(0,2) == "NULL" && characters->table()->GetCellValue(127,2) == "DEL" &&
        characters->table()->GetCellValue(128,3) == "&euro;" && characters->table()->GetCellValue(45,4) == "&#8722;" &&
        characters->table()->GetCellValue(255,5) == "&#xff;","control labels and original HTML mappings are rendered");
    const int ordinary = frame.app_.activeDocument();
    frame.send(ordinary,SCI_SETTEXT,0,reinterpret_cast<intptr_t>("abc"));
    frame.send(ordinary,SCI_SETSEL,1,2);
    wxGridEvent doubleClick(characters->table()->GetId(),wxEVT_GRID_CELL_LEFT_DCLICK,characters->table(),128,3);
    characters->table()->GetEventHandler()->ProcessEvent(doubleClick);
    require(frame.app_.activeText() == "a&euro;c","doubleclick inserts selected representation and replaces selection");
    frame.send(ordinary,SCI_UNDO,0,0);
    frame.send(ordinary,SCI_SETSEL,1,2); characters->table()->SetGridCursor(0,0);
    wxKeyEvent enter(wxEVT_KEY_DOWN); enter.m_keyCode = WXK_RETURN;
    characters->table()->GetEventHandler()->ProcessEvent(enter);
    require(frame.app_.activeText() == std::string("a\0c",3),"Enter inserts NUL byte rather than control label");
    frame.send(ordinary,SCI_SETSEL,0,3); command(frame,CmdCopy);
    command(frame,CmdClipboardHistory); history->capture();
    if (history->entries().empty() || history->entries().front() != std::string("a\0c",3)) {
        std::fprintf(stderr,"[utility-parity] binary history entries=%zu first bytes=%zu\n",history->entries().size(),
            history->entries().empty() ? 0 : history->entries().front().size());
    }
    require(!history->entries().empty() && history->entries().front() == std::string("a\0c",3),
        "system clipboard private format preserves binary historical payload");
    frame.send(ordinary,SCI_UNDO,0,0);
    const std::string longText = std::string(17000,'x')+"中文尾部";
    auto external = [&](const std::string &text) {
        require(wxTheClipboard->Open(),"external clipboard opens");
        wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(text)));
        wxTheClipboard->Close(); history->capture();
    };
    external(longText); external("second"); external(longText);
    if (history->entries().size() < 2 || history->entries().front() != longText || history->entries()[1] != "second")
        for (const auto &entry : history->entries()) std::fprintf(stderr,"[utility-parity] history bytes=%zu prefix=%s\n",
            entry.size(),entry.substr(0,12).c_str());
    require(history->entries().size() >= 2 && history->entries().front() == longText && history->entries()[1] == "second" &&
        std::count(history->entries().begin(),history->entries().end(),longText) == 1,"history retains full payload and promotes duplicates");
    command(frame,CmdClipboardHistory); external("closed panel still tracks");
    require(history->entries().front() == "closed panel still tracks","closing dock retains tracking");
    external(longText);
    frame.send(ordinary,SCI_SETSEL,0,3); history->insertRow(0);
    require(frame.app_.activeText() == longText,"history insertion uses complete payload beyond display preview");
    command(frame,CmdUndo); frame.send(ordinary,SCI_SETSAVEPOINT,0,0);
    const auto binaryEntry = std::find(history->entries().begin(),history->entries().end(),std::string("a\0c",3));
    require(binaryEntry != history->entries().end(),"binary clipboard entry remains after subsequent text updates");
    const int binaryRow = static_cast<int>(binaryEntry-history->entries().begin());
    frame.send(ordinary,SCI_SETSEL,0,3); history->insertRow(binaryRow);
    require(frame.app_.activeText() == std::string("a\0c",3),"binary history inserts full counted payload in ordinary editor");
    command(frame,CmdUndo); frame.send(ordinary,SCI_SETSAVEPOINT,0,0);
    const auto diskPath = root/"paged.txt"; { std::ofstream out(diskPath); out << "paged text\n"; }
    PagedSession state; state.path = diskPath.u8string(); state.encoding = "UTF-8"; state.selected = true;
    frame.restorePagedSessions({state}); auto *disk = frame.diskDocs_.begin()->second;
    await([&] { return !disk->busy(); });
    disk->setSelection(0,5); characters->insertCell(128,2); await([&] { return !disk->busy(); });
    std::string bytes,error;
    require(disk->document()->read(0,7,bytes,error) && bytes == "€ tex","character panel inserts into active paged document");
    command(frame,CmdUndo); await([&] { return !disk->busy(); });
    disk->setSelection(0,5); history->insertRow(0); await([&] { return !disk->busy(); });
    require(disk->document()->read(0,longText.size(),bytes,error) && bytes == longText,"history inserts full payload into paged document");
    command(frame,CmdUndo); await([&] { return !disk->busy(); });
    disk->setSelection(0,5); await([&] { return !disk->busy(); });
    history->insertRow(binaryRow); await([&] { return !disk->busy(); });
    require(disk->document()->read(0,3,bytes,error) && bytes == std::string("a\0c",3),
        "binary history inserts NUL payload in paged editor");
    command(frame,CmdUndo); await([&] { return !disk->busy(); });
    command(frame,CmdSave); await([&] { return !disk->busy() && !disk->hasUnsavedChanges(); });
    command(frame,CmdIndentGuides); command(frame,CmdWrapSymbols);
    require(frame.send(ordinary,SCI_GETINDENTATIONGUIDES,0,0) == SC_IV_LOOKBOTH &&
        disk->editor()->send(SCI_GETINDENTATIONGUIDES) == SC_IV_LOOKBOTH &&
        disk->views()->secondary()->send(SCI_GETWRAPVISUALFLAGS) == SC_WRAPVISUALFLAG_END,"new global view flags affect all projections");
    command(frame,CmdReadOnlyAll);
    require(frame.send(ordinary,SCI_GETREADONLY,0,0) && disk->editor()->send(SCI_GETREADONLY),"bulk readonly reaches both document types");
    command(frame,CmdClearReadOnlyAll);
    require(!frame.send(ordinary,SCI_GETREADONLY,0,0) && !disk->editor()->send(SCI_GETREADONLY),"bulk clear restores editability");
    command(frame,CmdCloneOtherView); await([&] { return !disk->busy(); });
    command(frame,CmdClipboardHistory); command(frame,CmdProjectPanel1);
    auto *splitter = dynamic_cast<wxSplitterWindow *>(frame.tabGroup(0)->GetParent()->GetParent());
    require(splitter && splitter->IsSplit(),"dual view is ready before distraction");
    const int sash = splitter->GetSashPosition(),left = disk->editor()->send(SCI_GETMARGINLEFT);
    command(frame,CmdDistractionFree);
    require(frame.IsFullScreen() && restore->IsShown() && !splitter->IsSplit() &&
        !characters->IsShown() && !history->IsShown() && disk->editor()->send(SCI_GETMARGINLEFT) > left,
        "distraction hides other group and docks and centers active text");
    wxCommandEvent click(wxEVT_BUTTON,restore->GetId()); restore->GetEventHandler()->ProcessEvent(click);
    require(!frame.IsFullScreen() && !restore->IsShown() && splitter->IsSplit() &&
        characters->IsShown() && history->IsShown() && splitter->GetSashPosition() == sash &&
        disk->editor()->send(SCI_GETMARGINLEFT) == left,"restore button restores exact dock, split and padding state");
    command(frame,CmdClose); await([&] { return !disk->busy(); });
    const int other = frame.app_.activeDocument();
    frame.app_.onCommand(CmdNew); const int moved = frame.app_.activeDocument(); command(frame,CmdMoveOtherView);
    command(frame,CmdSwitchView);
    command(frame,CmdCloseUnchanged);
    await([&] { return frame.diskDocs_.empty(); });
    require(frame.docs_.count(moved) && !frame.docs_.count(ordinary),"close unchanged removes only current group");
    command(frame,CmdSwitchView); command(frame,CmdPinTab);
    frame.app_.onCommand(CmdNew); command(frame,CmdCloseButPinned);
    require(frame.docs_.size() == 1 && frame.docs_.count(moved),"close all but pinned keeps pinned buffer across both groups");
    command(frame,CmdCloseUnchanged);
    require(!frame.docs_.count(moved) && frame.docs_.size() == 1,"original close unchanged also closes unchanged pinned buffer");
    (void)other;
    const auto settingsFile = (root/"preferences.nss").u8string(); EditorSettings loaded;
    require(saveSettings(settingsFile,frame.app_.settings()) && loadSettings(settingsFile,loaded) &&
        loaded.indentGuides && loaded.wrapSymbols,"global view preferences survive portable persistence");
}
