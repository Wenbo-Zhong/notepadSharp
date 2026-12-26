#pragma once
#ifdef __WXOSX_COCOA__
void nativeEditorInsert(NativeEditor *editor,const std::string &bytes);
void nativeEditorSelectionButton(NativeEditor *editor,int x,int y,bool control,int clicks,bool down);
#endif

inline void runInputPreferencesTests(const std::filesystem::path &temp) {
    const auto root = temp/"input-preferences"; std::filesystem::create_directories(root);
    const std::string controls("\x01\x7f",2);
    const auto key = [](EditorBridge *editor,int code) {
        wxKeyEvent event(wxEVT_KEY_DOWN); event.SetEventObject(editor); event.SetId(editor->GetId());
        event.m_keyCode = code; editor->GetEventHandler()->ProcessEvent(event);
    };
    const auto rectangle = [](EditorBridge *editor) {
        editor->send(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
        editor->send(SCI_SETRECTANGULARSELECTIONANCHOR,1);
        editor->send(SCI_SETRECTANGULARSELECTIONCARET,13);
    };
    TestHost host; App app(host); host.observer = &app; app.start();
    auto *editor = host.editors.at(host.current-1);
#ifdef __WXOSX_COCOA__
    host.text("");
    nativeEditorInsert(editor,controls);
    require(host.text().empty(),"default original preference blocks C0 and DEL only at native text input");
    auto inputSettings = app.settings(); inputSettings.blockControlCharacterInput = false;
    require(app.setSettings(inputSettings),"disable native input filter");
    nativeEditorInsert(editor,controls);
    require(host.text() == controls,"disabling control filter permits actual Cocoa text input");
    inputSettings.blockControlCharacterInput = true; require(app.setSettings(inputSettings),"restore native input filter");
#endif
    host.text("");
    std::string allControls; for (int n = 0;n <= 31;++n) allControls += char(n); allControls += char(127);
    editor->send(SCI_ADDTEXT,allControls.size(),reinterpret_cast<intptr_t>(allControls.data()));
    require(host.text() == allControls,"C0 keyboard filtering leaves counted API data including NUL unchanged");
    host.text("");
    require(wxTheClipboard->Open(),"open native control character clipboard");
    require(wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(controls))),
        "write original control characters to system clipboard");
    wxTheClipboard->Close(); editor->send(SCI_PASTE);
    require(host.text() == controls,"native paste retains control characters while keyboard filtering is enabled");
    host.text(""); editor->send(SCI_SETEOLMODE,SC_EOL_LF);
    key(editor,WXK_TAB); key(editor,WXK_RETURN);
    require(host.text() == "    \n","Tab expands configured spaces and Return works with C0 blocking enabled");
    host.text("abcd\nabcd\nabcd\n"); rectangle(editor);
    key(editor,WXK_LEFT);
    require(editor->send(SCI_GETSELECTIONMODE) == SC_SEL_STREAM && editor->send(SCI_GETSELECTIONS) == 3 &&
        !editor->send(SCI_GETMOVEEXTENDSSELECTION),"ordinary arrow converts column selection to independent carets");
    for (intptr_t n = 0;n < 3;++n)
        require(editor->send(SCI_GETSELECTIONNANCHOR,n) == 1+n*5 &&
            editor->send(SCI_GETSELECTIONNCARET,n) == 1+n*5,"converted column arrow collapses each row at its own start");
    rectangle(editor);
    const auto mainCaret = editor->send(SCI_GETSELECTIONNCARET,editor->send(SCI_GETMAINSELECTION));
    key(editor,WXK_ESCAPE);
    require(editor->send(SCI_GETSELECTIONS) == 1 && editor->send(SCI_GETSELECTIONMODE) == SC_SEL_STREAM &&
        editor->send(SCI_GETCURRENTPOS) == mainCaret,"Escape leaves exactly the original main column caret");

    const auto config = (root/"config.xml").u8string(); std::string error; NppImportReport report;
    require(writeFileAtomic(config,R"XML(<NotepadPlus><GUIConfigs>
        <GUIConfig name="ScintillaPrimaryView" npcNoInputC0="no" columnSel2MultiEdit="no"
            disableSelectedTextDragDrop="yes"/>
        </GUIConfigs></NotepadPlus>)XML",error),"write original input preferences");
    EditorSettings imported;
    require(readNppConfiguration(config,imported,error,nullptr,&report) && report.omitted.empty() &&
        !imported.blockControlCharacterInput && !imported.columnSelectionToMultiEdit && imported.disableSelectedTextDragDrop,
        "all three original input preferences import without lost attributes");
    const auto saved = (root/"settings.nsp").u8string(); EditorSettings loaded;
    require(saveSettings(saved,imported) && loadSettings(saved,loaded) && !loaded.blockControlCharacterInput &&
        !loaded.columnSelectionToMultiEdit && loaded.disableSelectedTextDragDrop,"input preferences survive restart");
    imported.multipleSelection = false; imported.columnSelectionToMultiEdit = true;
    require(app.setSettings(imported) && !(editor->send(NS_SCI_GETKEYBOARDOPTIONS)&NS_KEYBOARD_COLUMN_TO_MULTI),
        "disabling multi-selection prevents column-to-multi-edit even when its stored option is enabled");

    MainFrame frame((root/"state").u8string()); frame.Show();
    struct Cleanup {
        MainFrame &frame;
        ~Cleanup() {
            for (const auto &[id,views] : frame.docs_) views->send(SCI_SETSAVEPOINT);
            for (const auto &[id,disk] : frame.diskDocs_) disk->finishShutdown();
        }
    } cleanup{frame};
    EditorSettings settings; settings.backupOnSave = false; settings.autoComplete = false;
    require(frame.app_.setSettings(settings),"publish input preferences in real main window");
    auto *ordinary = frame.docs_.at(frame.app_.activeDocument())->activeView();
    const auto path = (root/"paged.txt").u8string();
    std::string pagedText = "abcd\nabcd\nabcd\n";
    for (int n = 0;n < 73;++n) pagedText += std::string(1000,'z')+"\n";
    require(writeFileAtomic(path,pagedText,error),"write multi-page input fixture");
    PagedSession state; state.path = path; state.encoding = "UTF-8"; state.selected = true;
    frame.restorePagedSessions({state}); auto *disk = frame.diskDocs_.rbegin()->second; awaitDiskEditorFrame(*disk);
    const auto publish = [&] { require(frame.app_.setSettings(settings),"publish input options to both projections"); awaitDiskEditorFrame(*disk); };
    for (auto *view : {ordinary,disk->editor()})
        require(view->send(NS_SCI_GETKEYBOARDOPTIONS) == (NS_KEYBOARD_BLOCK_C0|NS_KEYBOARD_COLUMN_TO_MULTI) &&
            view->send(NS_SCI_GETDRAGDROPENABLED),"default original input settings reach both real editor projections");
#ifdef __WXOSX_COCOA__
    disk->setSelection(0,0); awaitDiskEditorFrame(*disk);
    const auto version = disk->document()->version();
    nativeEditorInsert(disk->editor(),controls); awaitDiskEditorFrame(*disk);
    require(disk->document()->version() == version,"blocked paged native input never creates a disk draft");
    settings.blockControlCharacterInput = false; publish();
    nativeEditorInsert(disk->editor(),controls); awaitDiskEditorFrame(*disk);
    disk->applyPage([] {}); awaitDiskEditorFrame(*disk);
    DiskDocument::Progress progress; std::string actual;
    require(disk->document()->readText(0,2,1024,actual,progress,error) && actual == controls,
        "disabled input filter writes actual control characters to the paged document");
    disk->editor()->send(SCI_UNDO); awaitDiskEditorFrame(*disk);
    settings.blockControlCharacterInput = true; publish();
#endif
    // Native rectangle commands establish the global source-byte model as well as the projection.
    disk->setSelection(1,1); awaitDiskEditorFrame(*disk);
    disk->editor()->send(SCI_CHARRIGHTRECTEXTEND); awaitDiskEditorFrame(*disk);
    disk->editor()->send(SCI_CHARRIGHTRECTEXTEND); awaitDiskEditorFrame(*disk);
    disk->editor()->send(SCI_LINEDOWNRECTEXTEND); awaitDiskEditorFrame(*disk);
    disk->editor()->send(SCI_LINEDOWNRECTEXTEND); awaitDiskEditorFrame(*disk);
    require(disk->globalSelections().rectangular() && disk->globalSelections().ranges.size() == 3,
        "paged input fixture establishes three global rectangle rows");
    key(disk->editor(),WXK_LEFT); awaitDiskEditorFrame(*disk);
    const auto converted = disk->globalSelections();
    require(!converted.rectangular() && converted.ranges.size() == 3 && !converted.moveExtends,
        "paged keyboard conversion updates the global model before navigation");
    for (size_t n = 0;n < converted.ranges.size();++n)
        require(converted.ranges[n].anchor == 1+n*5 && converted.ranges[n].caret == 1+n*5,
            "paged converted carets keep all original row positions");
#ifdef __WXOSX_COCOA__
    disk->setSelection(1,1); awaitDiskEditorFrame(*disk);
    for (const auto command : {SCI_CHARRIGHTRECTEXTEND,SCI_CHARRIGHTRECTEXTEND,
        SCI_LINEDOWNRECTEXTEND,SCI_LINEDOWNRECTEXTEND}) {
        disk->editor()->send(command); awaitDiskEditorFrame(*disk);
    }
    settings.blockControlCharacterInput = false; publish();
    nativeEditorInsert(disk->editor(),controls); awaitDiskEditorFrame(*disk);
    DiskDocument::Progress rectangleProgress; std::string rectangleText;
    require(disk->document()->readText(0,15,1024,rectangleText,rectangleProgress,error) &&
        rectangleText == "a"+controls+"d\na"+controls+"d\na"+controls+"d\n",
        "disabled C0 filtering works through the native rectangular editing engine");
    disk->editor()->send(SCI_UNDO); awaitDiskEditorFrame(*disk);
    disk->editor()->send(SCI_UNDO); awaitDiskEditorFrame(*disk);
    settings.blockControlCharacterInput = true; publish();
#endif
    auto farState = disk->sessionState(false); auto &farView = farState.views[0]; farView.details = true;
    farView.begin = 0; farView.anchor = 1; farView.caret = 3; farView.wrap = SC_WRAP_NONE;
    auto &farSelection = farView.selections; farSelection = {};
    farSelection.mode = SC_SEL_RECTANGLE; farSelection.moveExtends = true;
    for (uint64_t lineStart : {0,5,10}) farSelection.ranges.push_back({lineStart+1,lineStart+3});
    for (uint64_t n = 0;n < 73;++n) farSelection.ranges.push_back({16+n*1001,18+n*1001});
    farSelection.rectangle = {1,farSelection.ranges.back().caret};
    farSelection.main = 0;
    disk->restoreSession(farState); awaitDiskEditorFrame(*disk);
    require(disk->globalSelections().ranges.back().caret > uint64_t(disk->editor()->send(SCI_GETLENGTH)),
        "restored rectangle includes actual source rows outside the loaded page");
    key(disk->editor(),WXK_LEFT); awaitDiskEditorFrame(*disk);
    const auto full = disk->globalSelections();
    require(!full.rectangular() && !full.moveExtends && full.ranges.size() == farSelection.ranges.size(),
        "column keyboard conversion retains every unloaded source row");
    for (size_t n = 0;n < full.ranges.size();++n)
        require(full.ranges[n].anchor == farSelection.ranges[n].anchor &&
            full.ranges[n].caret == farSelection.ranges[n].anchor,
            "every converted off-page caret moves in its own source row");
    disk->restoreSession(farState); awaitDiskEditorFrame(*disk); key(disk->editor(),WXK_ESCAPE); awaitDiskEditorFrame(*disk);
    require(disk->globalSelections().ranges.size() == 1 && !disk->globalSelections().rectangular() &&
        disk->globalSelections().ranges[0].caret == 3,
        "Escape discards all off-page rectangle rows and preserves the global main caret");
    SettingsDialog dialog(&frame,settings,{});
    auto *block = dynamic_cast<wxCheckBox *>(wxWindow::FindWindowByName("input_block_c0",&dialog));
    auto *column = dynamic_cast<wxCheckBox *>(wxWindow::FindWindowByName("input_column_to_multi",&dialog));
    auto *drag = dynamic_cast<wxCheckBox *>(wxWindow::FindWindowByName("input_disable_text_drag",&dialog));
    require(block && column && drag,"graphical settings provide all three original input options");
    block->SetValue(false); column->SetValue(false); drag->SetValue(true);
    const auto result = dialog.result();
    require(!result.blockControlCharacterInput && !result.columnSelectionToMultiEdit && result.disableSelectedTextDragDrop,
        "graphical settings read all three edited input values");
#ifdef __WXOSX_COCOA__
    for (auto *view : {ordinary,disk->editor()}) {
        for (const bool disabled : {false,true}) {
            settings.disableSelectedTextDragDrop = disabled; publish();
            if (view == ordinary) view->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>("abcd\n"));
            else { disk->setSelection(0,0); awaitDiskEditorFrame(*disk); }
            view->send(SCI_SETSELECTION,3,0);
            const auto x = view->send(SCI_POINTXFROMPOSITION,0,1),y = view->send(SCI_POINTYFROMPOSITION,0,1)+2;
            // Only mouse-down differentiates starting a drag from ordinary selection; mouse-up collapses both.
            std::this_thread::sleep_for(std::chrono::milliseconds(550));
            nativeEditorSelectionButton(view,x,y,false,1,true);
            const auto begin = view->send(SCI_GETSELECTIONSTART),end = view->send(SCI_GETSELECTIONEND);
            nativeEditorSelectionButton(view,x,y,false,1,false);
            require(disabled ? begin == end : begin == 0 && end == 3,
                "native mouse-down honours the selected-text drag preference in both actual editors");
        }
    }
#endif
}
