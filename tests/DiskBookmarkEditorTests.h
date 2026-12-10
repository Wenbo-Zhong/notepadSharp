#pragma once

template<class Wait,class Click>
inline void runDiskBookmarkEditorTests(const std::filesystem::path &root,wxWindow *parent,Wait await,Click click) {
    const auto path = root/"bookmark-editor.txt";
    {
        const auto budgetPath = root/"bookmark-budget-editor.txt";
        { std::ofstream out(budgetPath,std::ios::binary); out << "one\ntwo\nthree\nfour\nfive\nsix"; }
        DiskEditorFrame limited(parent,budgetPath.u8string(),(root/"bookmark-budget-ui-cache").u8string());
        limited.Show(); await(limited);
        ResourceLimits limits; limits.bookmarkRanges = 2; limited.setResourceLimits(limits);
        for (uint64_t line : {1,3}) {
            limited.gotoLine(line); await(limited);
            limited.bookmarkCommand(CmdToggleBookmark); await(limited);
        }
        limited.gotoLine(5); await(limited);
        limited.bookmarkCommand(CmdToggleBookmark);
        require(limited.busy(),"bookmark command uses an asynchronous operation with a captured resource budget");
        limits.bookmarkRanges = 3; limited.setResourceLimits(limits);
        await(limited);
        require(limited.bookmarks().contains(1) && limited.bookmarks().contains(3) &&
            !limited.bookmarks().contains(5) && limited.bookmarks().ranges().size() == 2 &&
            limited.statusText().Contains("资源预算") && limited.bookmarks().rangeLimit() == 3,
            "in-flight bookmark command retains its captured budget while later settings preserve existing markers");
        limited.bookmarkCommand(CmdToggleBookmark); await(limited);
        require(limited.bookmarks().contains(5) && limited.bookmarks().rangeLimit() == 3,
            "raising real paged resource settings permits the previously refused bookmark");
        const auto state = limited.sessionState();
        limited.bookmarkCommand(CmdClearBookmarks); await(limited);
        limited.restoreSession(state); await(limited);
        require(limited.bookmarks().contains(5) && limited.bookmarks().rangeLimit() == 3,
            "restoring paged session markers retains the current configured range budget");
        limited.finishShutdown();
    }
    {
        EditorBridge reference(parent);
        const std::string source = "aa\r\nbb\ncc\rdd\n";
        struct Edit { size_t begin,end; std::string text; };
        const Edit edits[] = {{0,0,"prefix\n"},{4,4,"\n"},{5,5,"X\nY"},{2,7,""},{0,source.size(),"x\n"},
            {7,10,"tail\r\nmore\n"},{source.size(),source.size(),"last"}};
        unsigned serial = 0;
        for (const auto &edit : edits) {
            reference.send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(source.c_str()));
            for (int i = 0;i < 5;++i) reference.send(SCI_MARKERADD,i,0);
            reference.send(SCI_SETTARGETRANGE,edit.begin,edit.end);
            reference.send(SCI_REPLACETARGET,edit.text.size(),reinterpret_cast<intptr_t>(edit.text.data()));
            { std::ofstream out(path,std::ios::binary); out << source; }
            DiskDocument::Progress progress; std::string error;
            auto document = DiskDocument::open(path.u8string(),(root/"remap-cache").u8string(),progress,error);
            require(!!document,error.c_str());
            auto before = document->snapshot(error); require(!!before,error.c_str());
            LineBookmarks marks; marks.add(1,5);
            require(document->replace(edit.begin,edit.end-edit.begin,edit.text,error) &&
                remapDiskBookmarks(*before,*document,marks,progress,error),error.c_str());
            for (intptr_t i = 0;i < reference.send(SCI_GETLINECOUNT);++i)
                require(marks.contains(i+1) == !!(reference.send(SCI_MARKERGET,i)&1),
                    ("bookmark remap matches native marker movement fixture "+std::to_string(serial)+" line "+std::to_string(i+1)+
                        " native "+std::to_string(reference.send(SCI_MARKERGET,i)&1)+" disk "+std::to_string(marks.contains(i+1))).c_str());
            ++serial; document->discard();
        }
    }
    const auto source = "first\n"+std::string(70000,'x')+"\nlast\n";
    { std::ofstream out(path,std::ios::binary); out << source; }
    DiskEditorFrame frame(parent,path.u8string(),(root/"bookmark-ui-cache").u8string());
    frame.Show(); await(frame);
    frame.bookmarkCommand(CmdToggleBookmark); await(frame);
    frame.gotoLine(3); await(frame); frame.bookmarkCommand(CmdToggleBookmark); await(frame);
    require(frame.bookmarks().contains(1) && frame.bookmarks().contains(3),"bookmarks cover different pages");
    frame.bookmarkCommand(CmdNextBookmark); await(frame);
    require(frame.page().begin == 0 && (frame.editor()->send(SCI_MARKERGET,0)&1),"next bookmark wraps and paints global marker");
    frame.setDual(true); await(frame);
    frame.bookmarkCommand(CmdClearBookmarks); await(frame);
    require(!(frame.views()->primary()->send(SCI_MARKERGET,0)&1) && !(frame.views()->secondary()->send(SCI_MARKERGET,0)&1),
        "marker-only changes immediately refresh both views");
    click(frame,"录制宏"); frame.bookmarkCommand(CmdToggleBookmark); await(frame);
    frame.gotoLine(3); await(frame); frame.bookmarkCommand(CmdToggleBookmark); await(frame);
    click(frame,"停止录制");
    require(frame.macroSteps().size() == 3,"bookmarks and navigation each record one semantic macro action");
    frame.bookmarkCommand(CmdClearBookmarks); await(frame); frame.gotoLine(1); await(frame);
    frame.playMacro(); await(frame);
    require(frame.macroError().empty() && frame.bookmarks().contains(1) && frame.bookmarks().contains(3),
        "global bookmark macro replays across page boundary");
    frame.gotoLine(1); await(frame);
    frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("first\n"));
    require(!frame.bookmarks().contains(1) && frame.bookmarks().contains(2) && frame.bookmarks().contains(4),
        "identical line insertion uses native marker movement and shifts distant bookmarks");
    frame.editor()->send(SCI_UNDO);
    require(frame.bookmarks().contains(1) && frame.bookmarks().contains(3),"local undo remaps off-page bookmark positions");
    frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("prefix\n"));
    click(frame,"应用当前页"); await(frame);
    require(frame.bookmarks().contains(2) && frame.bookmarks().contains(4) &&
        !frame.bookmarks().contains(1),"committing a draft does not remap bookmarks twice");
    click(frame,"撤销整页"); await(frame);
    require(frame.bookmarks().contains(1) && frame.bookmarks().contains(3),"disk undo returns shifted bookmarks with their lines");
    const auto saved = frame.sessionState();
    frame.gotoLine(1); await(frame);
    frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("prefix\n"));
    frame.setSelection(0,source.find("last")+7); await(frame);
    frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("short\n"));
    click(frame,"应用当前页"); await(frame);
    require(!frame.bookmarks().contains(4) && frame.bookmarks().contains(2),
        "draft publication followed by hidden-range replacement remaps distant bookmark from latest revision");
    std::string replaced,replacementError;
    require(frame.document()->read(0,frame.document()->size(),replaced,replacementError) && replaced == "short\nlast\n",
        "single hidden selection publishes the complete replacement and preserves its unselected suffix");
    click(frame,"撤销整页"); await(frame);
    click(frame,"撤销整页"); await(frame);
    frame.restoreSession(saved); await(frame);
    frame.bookmarkCommand(CmdClearBookmarks); await(frame); frame.restoreSession(saved); await(frame);
    require(frame.bookmarks().contains(1) && frame.bookmarks().contains(3),"paged session restores global bookmarks");
    frame.bookmarkCommand(CmdBookmarkCopy); await(frame);
    require(wxTheClipboard->Open(),"open clipboard for bookmark verification");
    wxTextDataObject data; const bool copied = wxTheClipboard->GetData(data); wxTheClipboard->Close();
    require(copied && data.GetText() == "first\nlast\n","bookmark copy contains only complete marked lines");
    frame.bookmarkCommand(CmdBookmarkPaste,"replaced"); await(frame);
    std::string bytes,error;
    require(frame.document()->read(0,9,bytes,error) && bytes == "replaced\n" && frame.bookmarks().contains(3),
        "bookmark paste rewrites all marked line bodies");
    click(frame,"撤销整页"); await(frame);
    require(frame.document()->read(0,6,bytes,error) && bytes == "first\n","bookmark paste undoes as one disk edit");
    frame.bookmarkCommand(CmdClearBookmarks); await(frame);
    frame.gotoLine(1); await(frame); frame.bookmarkCommand(CmdToggleBookmark); await(frame);
    frame.bookmarkCommand(CmdBookmarkCut); await(frame);
    require(frame.document()->read(0,4,bytes,error) && bytes == "xxxx" && frame.bookmarks().empty(),
        "cut publishes clipboard before deleting the complete marked line");
    frame.finishShutdown();
}
