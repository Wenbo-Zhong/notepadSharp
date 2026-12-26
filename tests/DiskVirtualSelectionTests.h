#pragma once

template<class Wait,class Click>
void runDiskVirtualSelectionTests(const std::filesystem::path &root,wxWindow *parent,Wait await,Click click) {
    const std::string initial = "a\t中文 tail\r\nb\r\nxy\r\nmore text\r\n"+std::string(70000,'z')+"\r\n";
    const auto clipboard = [] {
        require(wxTheClipboard->Open(),"open rectangle clipboard");
        wxTextDataObject data; const bool ok = wxTheClipboard->GetData(data); wxTheClipboard->Close();
        require(ok,"read rectangle clipboard"); return DiskEditorUI::utf8(data.GetText());
    };
    for (const auto *codec : {"UTF-8 BOM","UTF-16 LE","GB18030"}) {
        const auto path = root/(std::string("virtual-selection-")+codec+".txt");
        std::string bytes,error;
        require(TextEncoding::encode(initial,codec,bytes,error),"encode rectangular fixture");
        for (const auto message : {SCI_COPY,SCI_CUT,SCI_LINECUT,SCI_PASTE,SCI_UPPERCASE,SCI_DELETEBACK,SCI_NEWLINE,SCI_REPLACESEL,
                SCI_LINEDOWNEXTEND,SCI_LINEUP,SCI_CHARRIGHTRECTEXTEND,SCI_CHARLEFTRECTEXTEND,
                SCI_HOMERECTEXTEND,SCI_VCHOMERECTEXTEND,SCI_LINEENDRECTEXTEND,SCI_LINEDOWNRECTEXTEND,SCI_LINEUPRECTEXTEND}) {
            { std::ofstream out(path,std::ios::binary); out.write(bytes.data(),bytes.size()); }
            DiskEditorFrame frame(parent,path.u8string(),(root/"virtual-cache").u8string());
            frame.Show(); await(frame);
            if (frame.document()->encoding() != codec) { frame.reinterpretAs(codec); await(frame); }
            TestHost reference; App app(reference); reference.observer = &app; app.start(); reference.text(initial.c_str());
            // Measure the native operation itself: the app's status refresh can
            // invalidate font metrics and regenerate an already edited rectangle.
            reference.observer = nullptr;
            for (auto *editor : {frame.editor(),reference.editors[reference.current-1]}) {
                editor->send(SCI_STYLESETFONT,STYLE_DEFAULT,reinterpret_cast<intptr_t>("Courier"));
                editor->send(SCI_STYLESETSIZE,STYLE_DEFAULT,12); editor->send(SCI_STYLECLEARALL);
                editor->send(SCI_SETWRAPMODE,SC_WRAP_NONE); editor->send(SCI_SETTABWIDTH,4);
                editor->send(SCI_SETINDENT,4); editor->send(SCI_SETUSETABS,0);
                editor->send(SCI_SETVIRTUALSPACEOPTIONS,SCVS_USERACCESSIBLE|SCVS_RECTANGULARSELECTION);
                editor->send(SCI_SETADDITIONALSELECTIONTYPING,0); editor->send(SCI_SETEOLMODE,SC_EOL_CRLF);
                editor->send(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
                editor->send(SCI_SETRECTANGULARSELECTIONANCHOR,editor->send(SCI_GETLINEENDPOSITION,2));
                editor->send(SCI_SETRECTANGULARSELECTIONCARET,1);
                editor->send(SCI_SETRECTANGULARSELECTIONANCHORVIRTUALSPACE,4);
                editor->send(SCI_CHOOSECARETX);
            }
            require(frame.globalSelections().rectangular() && frame.globalSelections().virtualSpace(),
                "global model retains reversed rectangle and virtual columns");
            if (message == SCI_COPY || message == SCI_CUT || message == SCI_LINECUT) {
                reference.sci(message == SCI_LINECUT ? SCI_LINECUT : SCI_COPY); const auto expected = clipboard();
                frame.clipboardCommand(message); await(frame);
                if (clipboard() != expected) {
                    std::fprintf(stderr,"[rectangle-clipboard] codec=%s msg=%u actual=%s expected=%s\n",
                        codec,message,clipboard().c_str(),expected.c_str());
                    const auto actual = frame.globalSelections();
                    const auto native = captureDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return reference.sci(m,w,l); },
                        [](intptr_t p) { return uint64_t(p); });
                    for (const auto &r : actual.ranges)
                        std::fprintf(stderr,"[rectangle-clipboard] source=%llu:%llu space=%llu:%llu\n",
                            (unsigned long long)r.anchor,(unsigned long long)r.caret,
                            (unsigned long long)r.anchorSpace,(unsigned long long)r.caretSpace);
                    for (const auto &r : native.ranges)
                        std::fprintf(stderr,"[rectangle-clipboard] native=%llu:%llu space=%llu:%llu\n",
                            (unsigned long long)r.anchor,(unsigned long long)r.caret,
                            (unsigned long long)r.anchorSpace,(unsigned long long)r.caretSpace);
                }
                require(clipboard() == expected,("rectangle clipboard preserves native sorted rows and current EOL "+
                    std::string(codec)+" "+std::to_string(message)).c_str());
                if (message == SCI_CUT) reference.sci(SCI_CUT);
            } else if (message == SCI_PASTE) {
                require(wxTheClipboard->Open(),"open frozen paste clipboard");
                require(wxTheClipboard->SetData(new wxTextDataObject("中\nZ")),"set frozen paste payload");
                wxTheClipboard->Close();
                frame.editor()->send(SCI_SETMULTIPASTE,SC_MULTIPASTE_EACH);
                reference.sci(SCI_SETMULTIPASTE,SC_MULTIPASTE_EACH);
                reference.sci(SCI_PASTE); frame.editor()->send(SCI_PASTE);
                require(wxTheClipboard->Open(),"change clipboard during pending paste");
                require(wxTheClipboard->SetData(new wxTextDataObject("changed")),"replace external clipboard during paste");
                wxTheClipboard->Close(); await(frame);
                require(clipboard() == "changed","asynchronous paste never overwrites the external clipboard");
            } else if (message == SCI_UPPERCASE) { frame.transformText(CmdUpperCase); await(frame); reference.sci(message); }
            else if (message == SCI_REPLACESEL) { frame.replaceSelectionText("中"); await(frame); reference.type(0x4e2d); }
            else if (message == SCI_NEWLINE) {
                MacroStep step; step.message = message; frame.nativeTextEdit(step); await(frame); reference.sci(message);
            } else if (DiskDisplay::message(message)) {
                frame.displayNavigation(message); await(frame); reference.sci(message);
            } else { frame.nativeNavigation(message); await(frame); reference.sci(message); }
            std::string raw,text; size_t consumed = 0;
            for (uint64_t p = frame.document()->contentStart();p < frame.document()->size();) {
                std::string part;
                require(frame.document()->read(p,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,
                    frame.document()->size()-p)),part,error),"read rectangular output");
                raw += part; p += part.size();
            }
            require(TextEncoding::decodeAvailable(raw,codec,text,consumed,error) && text == reference.text(),
                ("rectangle edit matches native text: "+std::string(codec)+" "+std::to_string(message)).c_str());
            const auto utf8 = [&](uint64_t p) {
                std::string decoded; size_t consumed = 0;
                require(p >= frame.document()->contentStart() && TextEncoding::decodeAvailable(
                    raw.substr(0,static_cast<size_t>(p-frame.document()->contentStart())),codec,decoded,consumed,error),
                    "decode rectangular endpoint");
                return uint64_t(decoded.size());
            };
            auto actual = frame.globalSelections();
            const auto expected = captureDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return reference.sci(m,w,l); },
                [](intptr_t p) { return uint64_t(p); });
            if (actual.mode != expected.mode || actual.main != expected.main || actual.ranges.size() != expected.ranges.size())
                std::fprintf(stderr,"[rectangle-shape] msg=%u actual=%d/%zu/%zu expected=%d/%zu/%zu\n",
                    message,actual.mode,actual.main,actual.ranges.size(),expected.mode,expected.main,expected.ranges.size());
            require(actual.mode == expected.mode && actual.main == expected.main && actual.ranges.size() == expected.ranges.size(),
                ("rectangle mode main and count match native: "+std::string(codec)+" "+std::to_string(message)).c_str());
            for (size_t n = 0;n < actual.ranges.size();++n) {
                const auto &a = actual.ranges[n],&e = expected.ranges[n];
                if (utf8(a.anchor) != e.anchor || utf8(a.caret) != e.caret ||
                    a.anchorSpace != e.anchorSpace || a.caretSpace != e.caretSpace)
                    std::fprintf(stderr,"[rectangle] msg=%u range=%zu actual=%llu/%llu:%llu/%llu expected=%llu/%llu:%llu/%llu\n",
                        message,n,(unsigned long long)utf8(a.anchor),(unsigned long long)a.anchorSpace,
                        (unsigned long long)utf8(a.caret),(unsigned long long)a.caretSpace,
                        (unsigned long long)e.anchor,(unsigned long long)e.anchorSpace,
                        (unsigned long long)e.caret,(unsigned long long)e.caretSpace);
                require(utf8(a.anchor) == e.anchor && utf8(a.caret) == e.caret &&
                    a.anchorSpace == e.anchorSpace && a.caretSpace == e.caretSpace,
                    ("rectangle virtual endpoints match native: "+std::string(codec)+" "+std::to_string(message)).c_str());
            }
        }
    }
    {
        const auto path = (root/"mixed-font-rectangle.udl").u8string();
        const std::string source = "head 中文 head\nx\nhead another line\nshort\n"+std::string(70000,'z')+"\n";
        std::string bytes,error;
        require(TextEncoding::encode(source,"GB18030",bytes,error) && writeFileAtomic(path,bytes,error),
            "write encoded mixed font rectangle source");
        TestHost host; App app(host); host.observer = &app; app.start();
        auto language = std::make_shared<CustomLanguage>();
        language->name = "MixedRectangle"; language->keywords = "head"; language->fonts[0] = "Courier";
        language->fontSizes[0] = 12; language->fonts[2] = "Helvetica"; language->fontSizes[2] = 30;
        SyntaxConfiguration config; config.lexer = "notepadsharp_custom"; config.custom = language;
        config.keywords[0] = language->keywords;
        DiskEditorFrame frame(parent,path,(root/"mixed-font-cache").u8string(),false,false,0,1,&app); frame.Show(); await(frame);
        if (frame.document()->encoding() != "GB18030") { frame.reinterpretAs("GB18030"); await(frame); }
        frame.rebuildSyntax(config); await(frame); require(frame.syntaxCurrent(),"build complete mixed font syntax");
        EditorBridge reference(parent); reference.send(SCI_SETCODEPAGE,SC_CP_UTF8);
        reference.send(SCI_ADDTEXT,source.size(),reinterpret_cast<intptr_t>(source.data()));
        app.configureSyntaxEditor([&](unsigned m,uintptr_t w,intptr_t l) { return reference.send(m,w,l); },config);
        const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> from =
            [&](unsigned m,uintptr_t w,intptr_t l) { return frame.editor()->send(m,w,l); };
        const std::function<intptr_t(unsigned,uintptr_t,intptr_t)> to =
            [&](unsigned m,uintptr_t w,intptr_t l) { return reference.send(m,w,l); };
        NativePaste::copyStyles(from,to);
        require(frame.editor()->send(SCI_GETSTYLEAT,0) == reference.send(SCI_GETSTYLEAT,0) &&
            frame.editor()->send(SCI_STYLEGETSIZE,2) == 30,"keyword uses a distinct font and actual syntax style");
        for (auto *view : {frame.editor(),&reference}) {
            view->send(SCI_SETWRAPMODE,SC_WRAP_NONE); view->send(SCI_SETVIRTUALSPACEOPTIONS,SCVS_RECTANGULARSELECTION);
            view->send(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
            view->send(SCI_SETRECTANGULARSELECTIONANCHOR,view->send(SCI_GETLINEENDPOSITION,2));
            view->send(SCI_SETRECTANGULARSELECTIONCARET,1); view->send(SCI_CHOOSECARETX);
        }
        for (unsigned message : {SCI_CHARRIGHTRECTEXTEND,SCI_CHARLEFTRECTEXTEND,SCI_LINEENDRECTEXTEND}) {
            frame.nativeNavigation(message); await(frame); reference.send(message);
            const auto actual = frame.globalSelections();
            const auto expected = captureDiskSelections(to,[](intptr_t p) { return uint64_t(p); });
            require(actual.mode == expected.mode && actual.main == expected.main && actual.ranges.size() == expected.ranges.size(),
                "mixed-font rectangle keeps native selection shape");
            const auto raw = [&](uint64_t p) {
                size_t original = 0;
                require(TextEncoding::originalPosition(bytes,"GB18030",p,original,error),"map mixed-font original source bytes");
                return uint64_t(original);
            };
            for (size_t n = 0;n < actual.ranges.size();++n)
                require(actual.ranges[n].anchor == raw(expected.ranges[n].anchor) && actual.ranges[n].caret == raw(expected.ranges[n].caret) &&
                    actual.ranges[n].anchorSpace == expected.ranges[n].anchorSpace &&
                    actual.ranges[n].caretSpace == expected.ranges[n].caretSpace,
                    "bounded rectangle navigation uses per-token native font metrics");
        }
    }
    {
        const auto path = (root/"rectangle-paste.txt").u8string();
        std::string error,bytes;
        const std::string original = "abcd\nx\n12345\n\nlast\n";
        require(writeFileAtomic(path,original,error),"write rectangle paste source");
        DiskEditorFrame frame(parent,path,(root/"rectangle-paste-cache").u8string()); frame.Show(); await(frame);
        // DirectWrite substitutes a proportional face for legacy raster Courier.
        // The fixed-column paste below requires equal advances for letters and spaces.
#ifdef __WXMSW__
        constexpr auto columnFont = "Consolas";
#else
        constexpr auto columnFont = "Courier";
#endif
        frame.editor()->send(SCI_STYLESETFONT,STYLE_DEFAULT,reinterpret_cast<intptr_t>(columnFont));
        frame.editor()->send(SCI_STYLESETSIZE,STYLE_DEFAULT,12); frame.editor()->send(SCI_STYLECLEARALL);
        frame.setSelection(2,2);
        require(wxTheClipboard->Open(),"open rectangular clipboard payload");
        auto *data = new wxDataObjectComposite;
        data->Add(new wxTextDataObject("中\nY\nZ\nW\nK"),true); NativePaste::addRectangleFormat(*data);
        require(wxTheClipboard->SetData(data),"publish cross-platform rectangle marker"); wxTheClipboard->Close();
        frame.editor()->send(SCI_PASTE); await(frame);
        require(frame.document()->read(0,frame.document()->size(),bytes,error) &&
            bytes == "ab中cd\nx Y\n12Z345\n  W\nlaKst\n","rectangle paste pads short rows and preserves source columns");
        require(frame.selectionCaret() == 2 && frame.selectionAnchor() == 2,
            "rectangular paste retains native original insertion caret");
        bool undoSent = false;
        for (auto *child : frame.GetChildren()) if (auto *button = dynamic_cast<wxButton *>(child);
                button && button->GetLabel() == "撤销整页") {
            wxCommandEvent undo(wxEVT_BUTTON,button->GetId()); button->GetEventHandler()->ProcessEvent(undo); undoSent = true;
        }
        require(undoSent,"undo entire rectangular paste"); await(frame);
        frame.navigate(0); await(frame);
        ResourceLimits limits; limits.selectionTextMiB = 1; frame.setResourceLimits(limits);
        require(wxTheClipboard->Open(),"open over-budget paste clipboard");
        require(wxTheClipboard->SetData(new wxTextDataObject(wxString(1100000,'x'))),"set over-budget paste");
        wxTheClipboard->Close();
        MacroStep paste; paste.message = SCI_PASTE;
        require(frame.setMacro({paste}),"configure full-document paste macro"); frame.playMacro(); await(frame);
        require(!frame.macroError().empty() && frame.document()->read(0,frame.document()->size(),bytes,error) && bytes == original,
            "over-budget paste leaves document unchanged");
        limits.selectionTextMiB = 2; frame.setResourceLimits(limits);
        frame.playMacro();
        for (auto *child : frame.GetChildren()) if (auto *button = dynamic_cast<wxButton *>(child);
                button && button->GetLabel() == "取消后台任务") {
            wxCommandEvent cancel(wxEVT_BUTTON,button->GetId()); button->GetEventHandler()->ProcessEvent(cancel);
        }
        await(frame);
        require(frame.document()->read(0,frame.document()->size(),bytes,error) && bytes == original,
            "cancelled frozen paste publishes no partial deletion or text");
        frame.nativeNavigation(SCI_GOTOPOS,2); await(frame); click(frame,"录制宏");
        wxKeyEvent key(wxEVT_KEY_DOWN); key.m_keyCode = WXK_DOWN; key.m_shiftDown = true; key.m_altDown = true;
        frame.editor()->GetEventHandler()->ProcessEvent(key); await(frame); click(frame,"停止录制");
        require(frame.globalSelections().rectangular() && frame.globalSelections().ranges.size() == 2 &&
            frame.macroSteps().size() == 1 && frame.macroSteps()[0].message == SCI_LINEDOWNRECTEXTEND,
            "Alt Shift Down routes and records exactly one full-document rectangle operation");
        frame.setSelection(0,0);
        limits.selectionCount = 1; frame.setResourceLimits(limits);
        MacroStep home; home.message = SCI_DOCUMENTSTART;
        MacroStep down; down.message = SCI_LINEDOWNRECTEXTEND;
        require(frame.setMacro({home,down}),"configure over-budget rectangle expansion");
        frame.playMacro(); await(frame);
        require(!frame.macroError().empty() && frame.globalSelections().ranges.size() == 1 &&
            frame.document()->read(0,frame.document()->size(),bytes,error) && bytes == original,
            "rectangle output count is checked before selection or document publication");
    }
}
