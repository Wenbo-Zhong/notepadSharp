#pragma once

template<class Wait>
void runSharedClipboardTests(const std::filesystem::path &root,wxWindow *parent,Wait await) {
    const std::string source = "abc\nxyz\n",target = "12\n34\n";
    EditorBridge ordinary(parent);
    uint64_t budget = 1024*1024;
    std::string error;
    ordinary.enableSharedClipboard([&] { return budget; },[&](const std::string &e) { error = e; });
    const auto path = (root/"clipboard-interop.txt").u8string();
    require(writeFileAtomic(path,target,error),"create clipboard interchange file");
    DiskEditorFrame disk(parent,path,(root/"clipboard-interop-cache").u8string()); disk.Show(); await(disk);
    for (auto *view : {&ordinary,disk.editor()}) {
        view->send(SCI_SETCODEPAGE,SC_CP_UTF8); view->send(SCI_SETEOLMODE,SC_EOL_LF);
        view->send(SCI_STYLESETFONT,STYLE_DEFAULT,reinterpret_cast<intptr_t>("Courier"));
        view->send(SCI_STYLESETSIZE,STYLE_DEFAULT,12); view->send(SCI_STYLECLEARALL);
    }
    const auto rectangle = [](EditorBridge &view) {
        view.send(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
        view.send(SCI_SETRECTANGULARSELECTIONANCHOR,1); view.send(SCI_SETRECTANGULARSELECTIONCARET,6);
    };
    ordinary.send(SCI_ADDTEXT,source.size(),reinterpret_cast<intptr_t>(source.data()));
    rectangle(ordinary); ordinary.send(SCI_COPY);
    require(wxTheClipboard->Open(),"inspect normal rectangle marker");
    require(NativePaste::rectangularClipboard(),"ordinary copy publishes shared rectangular format"); wxTheClipboard->Close();
    disk.setSelection(1,1); disk.editor()->send(SCI_PASTE); await(disk);
    std::string bytes;
    require(disk.document()->read(0,disk.document()->size(),bytes,error) && bytes == "1b2\n3y4\n",
        "ordinary rectangle pastes as columns into paged document on every platform");
    rectangle(*disk.editor()); disk.copySelection(); await(disk);
    ordinary.send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(target.c_str())); ordinary.send(SCI_SETSEL,1,1);
    ordinary.send(SCI_EMPTYUNDOBUFFER);
    ordinary.send(SCI_STARTRECORD); ordinary.send(SCI_PASTE); ordinary.send(SCI_STOPRECORD);
    if (ordinary.GetText() != "1b2\n3y4\n")
        std::fprintf(stderr,"[shared-clipboard] actual=%s error=%s\n",ordinary.GetText().ToUTF8().data(),error.c_str());
    require(ordinary.GetText() == "1b2\n3y4\n","paged rectangle pastes as columns into ordinary document");
    ordinary.send(SCI_UNDO); require(ordinary.GetText() == target,"ordinary staged rectangle paste has one undo");
    ordinary.send(SCI_SETSEL,0,1);
    require(wxTheClipboard->Open(),"seed budgeted ordinary paste");
    wxTheClipboard->SetData(new wxTextDataObject("too large")); wxTheClipboard->Close();
    budget = 2; error.clear(); ordinary.send(SCI_PASTE);
    require(!error.empty() && ordinary.GetText() == target && ordinary.send(SCI_GETSELECTIONSTART) == 0 &&
        ordinary.send(SCI_GETSELECTIONEND) == 1,"ordinary paste input budget preserves content and selection");
    budget = 8; error.clear();
    ordinary.send(SCI_SETMULTIPLESELECTION,1); ordinary.send(SCI_SETMULTIPASTE,SC_MULTIPASTE_EACH);
    // Cocoa filters additional ranges unless their typing preference is enabled.
    // Keep both targets active so five bytes at each exceeds the eight-byte budget.
    ordinary.send(SCI_SETADDITIONALSELECTIONTYPING,1);
    ordinary.send(SCI_SETSELECTION,1,0); ordinary.send(SCI_ADDSELECTION,4,3);
    require(wxTheClipboard->Open(),"seed cumulative ordinary paste");
    wxTheClipboard->SetData(new wxTextDataObject("12345")); wxTheClipboard->Close();
    ordinary.send(SCI_PASTE);
    require(!error.empty() && ordinary.GetText() == target && ordinary.send(SCI_GETSELECTIONS) == 2,
        "ordinary staged output budget rejects cumulative growth without partial deletion");
    budget = 1024; error.clear();
    wxKeyEvent key(wxEVT_KEY_DOWN); key.m_keyCode = 'V';
    key.m_controlDown = true;
    ordinary.GetEventHandler()->ProcessEvent(key);
    require(error.empty() && ordinary.GetText() == "123452\n123454\n",
        "ordinary keyboard paste uses the same shared atomic path");
}
