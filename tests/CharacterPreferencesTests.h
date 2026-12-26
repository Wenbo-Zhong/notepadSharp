#pragma once
#ifdef __WXOSX_COCOA__
wxRect nativeEditorInk(NativeEditor *editor,const std::string &path);
#endif

inline void runCharacterPreferencesTests(const std::filesystem::path &temp) {
    const auto root = temp/"character-preferences";
    std::filesystem::create_directories(root);
    const auto path = (root/"config.xml").u8string();
    std::string error;
    require(writeFileAtomic(path,R"XML(<NotepadPlus><GUIConfigs>
        <GUIConfig name="ScintillaPrimaryView" eolMode="3" npcMode="2"
            npcCustomColor="yes" npcIncludeCcUniEOL="yes" npcShow="show" ccShow="yes"/>
        </GUIConfigs></NotepadPlus>)XML",error),"write original character appearance preferences");
    EditorSettings settings; NppImportReport report;
    require(readNppConfiguration(path,settings,error,nullptr,&report) && report.omitted.empty(),
        "original character appearance preferences migrate without omissions");
    require(settings.eolDisplayMode == 3 && settings.nonPrintingMode == 2 &&
        settings.nonPrintingCustomColour && settings.nonPrintingIncludeControls && settings.nonPrinting,
        "original character appearance values keep their distinct meanings");
    const auto saved = (root/"settings.nsp").u8string(); EditorSettings loaded;
    require(saveSettings(saved,settings) && loadSettings(saved,loaded) && loaded.eolDisplayMode == 3 &&
        loaded.nonPrintingMode == 2 && loaded.nonPrintingCustomColour && loaded.nonPrintingIncludeControls,
        "all character appearance options survive restart");
    const auto invalid = path+".invalid";
    require(writeFileAtomic(invalid,R"XML(<NotepadPlus><GUIConfigs>
        <GUIConfig name="ScintillaPrimaryView" eolMode="4" npcMode="2"/>
        </GUIConfigs></NotepadPlus>)XML",error),"write out-of-range original character preference");
    require(!readNppConfiguration(invalid,loaded,error) && loaded.eolDisplayMode == 3,
        "invalid character appearance rejects import without publishing partial preferences");
    settings.eolVisible = true; settings.backupOnSave = false;
    LanguageStyle npc; npc.lexer = "*"; npc.name = "Non-printing characters custom color"; npc.foreground = 0x0000ff;
    LanguageStyle eol; eol.lexer = "*"; eol.name = "EOL custom color"; eol.foreground = 0xff0000;
    settings.styles = {npc,eol};
    MainFrame frame((root/"state").u8string()); frame.Show();
    struct Cleanup {
        MainFrame &frame;
        ~Cleanup() { for (const auto &[id,views] : frame.docs_) views->send(SCI_SETSAVEPOINT); }
    } cleanup{frame};
    require(frame.app_.setSettings(settings),"publish migrated character preferences in real main window");
    const int id = frame.app_.activeDocument();
    auto *ordinary = frame.docs_.at(id)->activeView();
    const auto textPath = root/"characters.txt";
    require(writeFileAtomic(textPath.u8string(),"x\xE2\x80\x8B\x01\r\nnext\n",error),"write native character rendering fixture");
    PagedSession state; state.path = textPath.u8string(); state.encoding = "UTF-8"; state.selected = true;
    frame.restorePagedSessions({state});
    require(!frame.diskDocs_.empty(),"open actual paged character editor");
    auto *disk = frame.diskDocs_.rbegin()->second; awaitDiskEditorFrame(*disk);
    require(ordinary->send(SCI_GETVIEWEOL) && disk->editor()->send(SCI_GETVIEWEOL),
        "migrated EOL visibility is actually enabled in both ordinary and paged projections");
    frame.app_.onCommand(CmdEol); awaitDiskEditorFrame(*disk);
    require(!ordinary->send(SCI_GETVIEWEOL) && !disk->editor()->send(SCI_GETVIEWEOL),
        "ordinary EOL menu updates both projections and settings");
    disk->dispatchCommand(CmdEol); awaitDiskEditorFrame(*disk);
    require(ordinary->send(SCI_GETVIEWEOL) && disk->editor()->send(SCI_GETVIEWEOL) &&
        frame.app_.settings().eolVisible,"paged EOL menu updates ordinary projection and persistent preference");
    disk->dispatchCommand(CmdWhitespace); awaitDiskEditorFrame(*disk);
    require(ordinary->send(SCI_GETVIEWWS) == SCWS_VISIBLEALWAYS && disk->editor()->send(SCI_GETVIEWWS) == SCWS_VISIBLEALWAYS &&
        frame.app_.settings().whitespace,"paged whitespace menu publishes global display preference");
    frame.app_.onCommand(CmdWhitespace); awaitDiskEditorFrame(*disk);
    require(ordinary->send(SCI_GETVIEWWS) == SCWS_INVISIBLE && disk->editor()->send(SCI_GETVIEWWS) == SCWS_INVISIBLE,
        "ordinary whitespace menu clears both projections");
    const auto publish = [&] {
        require(frame.app_.setSettings(settings),"apply character options to both real editors");
        awaitDiskEditorFrame(*disk);
    };
    const auto label = [](EditorBridge *view,const char *character) {
        char text[64]{};
        view->send(SCI_GETREPRESENTATION,reinterpret_cast<uintptr_t>(character),reinterpret_cast<intptr_t>(text));
        return std::string(text);
    };
    const auto appearance = [](EditorBridge *view,const char *character) {
        return view->send(SCI_GETREPRESENTATIONAPPEARANCE,reinterpret_cast<uintptr_t>(character));
    };
    const auto colour = [](EditorBridge *view,const char *character) {
        return static_cast<uint32_t>(view->send(SCI_GETREPRESENTATIONCOLOUR,reinterpret_cast<uintptr_t>(character)));
    };
    for (auto *view : {ordinary,disk->editor()}) {
        require(label(view,"\xE2\x80\x8B") == "U+200B" && label(view,"\x01") == "U+0001" &&
            label(view,"\xE2\x80\xA8") == "U+2028","ordinary and paged controls render Unicode codepoint labels");
        require(appearance(view,"\xE2\x80\x8B") == (SC_REPRESENTATION_BLOB|SC_REPRESENTATION_COLOUR) &&
            appearance(view,"\x01") == (SC_REPRESENTATION_BLOB|SC_REPRESENTATION_COLOUR) &&
            colour(view,"\x01") == UINT32_C(0xff0000ff) && colour(view,"\n") == UINT32_C(0xffff0000),
            "real representations share requested colours with opaque alpha in COLORREF order");
    }
    settings.nonPrintingIncludeControls = false; publish();
    for (auto *view : {ordinary,disk->editor()})
        require(label(view,"\x01") == "SOH" && label(view,"\xE2\x80\xA8") == "LS" &&
            appearance(view,"\x01") == SC_REPRESENTATION_BLOB,
            "disabling shared control formatting restores original abbreviations and clears colour appearance");
    settings.nonPrintingIncludeControls = true; settings.nonPrintingCustomColour = false; publish();
    for (auto *view : {ordinary,disk->editor()})
        require(appearance(view,"\xE2\x80\x8B") == SC_REPRESENTATION_BLOB &&
            appearance(view,"\x01") == SC_REPRESENTATION_BLOB,
            "disabling NPC custom colour clears previously active colour flags");
    settings.nonPrintingMode = 0; publish();
    for (auto *view : {ordinary,disk->editor()})
        require(label(view,"\xE2\x80\x8B") == "\xE2\x80\x8B" && label(view,"\x01") == "\x01",
            "legacy identity mode keeps original raw-character representation");
    settings.nonPrintingMode = 1; publish();
    for (auto *view : {ordinary,disk->editor()})
        require(label(view,"\xE2\x80\x8B") == "ZWSP" && label(view,"\x01") == "SOH",
            "abbreviation mode replaces legacy identity representations");
    const int expectedEol[] = {SC_REPRESENTATION_PLAIN,SC_REPRESENTATION_BLOB,
        SC_REPRESENTATION_PLAIN|SC_REPRESENTATION_COLOUR,SC_REPRESENTATION_BLOB|SC_REPRESENTATION_COLOUR};
    for (int mode = 0;mode < 4;++mode) {
        settings.eolDisplayMode = mode; publish();
        for (auto *view : {ordinary,disk->editor()})
            require(appearance(view,"\r") == expectedEol[mode] && appearance(view,"\n") == expectedEol[mode],
                "all four original CR LF appearances replace preceding state in both projections");
    }
    settings.nonPrinting = false; settings.controlCharacters = false; publish();
    for (auto *view : {ordinary,disk->editor()}) {
        for (const auto &character : nonPrintingCharacters)
            require(label(view,character[0]).empty(),"disabling NPC removes every custom character representation");
        for (const auto &character : controlCharacters)
            require(label(view,character[0]) == "\xE2\x80\x8B" && appearance(view,character[0]) == SC_REPRESENTATION_PLAIN,
                "hidden control characters use zero-width plain text without residual boxes");
        require(appearance(view,"\n") == expectedEol[3],"hiding NPC and controls preserves selected CR LF appearance");
    }
    SettingsDialog dialog(&frame,settings,{});
    auto *eolChoice = dynamic_cast<wxChoice *>(wxWindow::FindWindowByName("character_eol_mode",&dialog));
    auto *npcChoice = dynamic_cast<wxChoice *>(wxWindow::FindWindowByName("character_non_printing_mode",&dialog));
    auto *include = dynamic_cast<wxCheckBox *>(wxWindow::FindWindowByName("character_include_controls",&dialog));
    auto *picker = dynamic_cast<wxColourPickerCtrl *>(wxWindow::FindWindowByName("EOL custom color",&dialog));
    require(eolChoice && npcChoice && include && picker && npcChoice->GetCount() == 2,
        "graphical character settings provide original abbreviation and codepoint choices");
    eolChoice->SetSelection(0); npcChoice->SetSelection(1); include->SetValue(false);
    wxCommandEvent change(wxEVT_CHOICE,npcChoice->GetId()); change.SetEventObject(npcChoice);
    npcChoice->GetEventHandler()->ProcessEvent(change);
    picker->SetColour(wxColour(12,34,56));
    wxColourPickerEvent pick(picker,picker->GetId(),picker->GetColour()); picker->GetEventHandler()->ProcessEvent(pick);
    const auto result = dialog.result();
    require(result.eolDisplayMode == 0 && result.nonPrintingMode == 2 && !result.nonPrintingIncludeControls &&
        std::any_of(result.styles.begin(),result.styles.end(),[](const auto &style) {
            return style.name == "EOL custom color" && style.foreground == 0x38220c;
        }),"actual graphical controls publish display mode and original custom style colour");
    settings.nonPrintingMode = 0;
    SettingsDialog legacy(&frame,settings,{});
    require(legacy.result().nonPrintingMode == 0,"opening settings preserves legacy identity until user changes the format");
#ifdef __WXOSX_COCOA__
    settings.nonPrinting = settings.controlCharacters = settings.nonPrintingCustomColour = true;
    settings.nonPrintingMode = 2; publish();
    for (const auto &entry : {std::pair<EditorBridge *,const char *>{ordinary,"ordinary-colours.png"},
        {disk->editor(),"paged-colours.png"}}) {
        auto *view = entry.first;
        if (view == ordinary) {
            frame.showEditor(id); frame.app_.onTabChanged(id);
            view->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>("x\xE2\x80\x8B\x01\r\nnext\n"));
        } else {
            frame.focusSpecialFile(textPath.u8string());
        }
        view->send(SCI_SETSEL,0,0); view->Refresh(); view->Update(); wxYieldIfNeeded();
        const auto imagePath = (root/entry.second).u8string();
        nativeEditorInk(view,imagePath);
        wxImage image(wxString::FromUTF8(imagePath),wxBITMAP_TYPE_PNG);
        require(image.IsOk(),"capture actual native character rendering");
        int red = 0,blue = 0;
        for (int y = 0;y < image.GetHeight();++y) for (int x = 0;x < image.GetWidth();++x) {
            red += image.GetRed(x,y) > 200 && image.GetGreen(x,y) < 100 && image.GetBlue(x,y) < 100;
            blue += image.GetBlue(x,y) > 200 && image.GetGreen(x,y) < 100 && image.GetRed(x,y) < 100;
        }
        std::fprintf(stderr,"[character-rendering] %s red=%d blue=%d eol=%ld\n",entry.second,red,blue,long(view->send(SCI_GETVIEWEOL)));
        require(red > 20 && blue > 20,"native pixels contain both NPC red and EOL blue custom representations");
    }
#endif
}
