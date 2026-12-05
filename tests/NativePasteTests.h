#pragma once

inline void runNativePasteTests(wxWindow *parent) {
    const std::string source = "a\t中文 tail\r\nb\r\nxy\r\nmore text\r\n";
    for (bool each : {false,true}) for (bool typing : {false,true})
        for (int shape : {0,1,2}) for (const std::string payload : {std::string(),std::string("中\r\nZ")}) {
            EditorBridge actual(parent),reference(parent);
            const auto send = [&](unsigned m,uintptr_t w,intptr_t l) { return actual.send(m,w,l); };
            for (auto *view : {&actual,&reference}) {
                view->send(SCI_SETCODEPAGE,SC_CP_UTF8);
                view->send(SCI_ADDTEXT,source.size(),reinterpret_cast<intptr_t>(source.data()));
                view->send(SCI_SETMULTIPLESELECTION,1); view->send(SCI_SETADDITIONALSELECTIONTYPING,typing);
                view->send(SCI_SETMULTIPASTE,each ? SC_MULTIPASTE_EACH : SC_MULTIPASTE_ONCE);
                view->send(SCI_SETVIRTUALSPACEOPTIONS,SCVS_USERACCESSIBLE|SCVS_RECTANGULARSELECTION);
                view->send(SCI_SETEOLMODE,SC_EOL_CRLF);
                if (shape == 0) {
                    DiskSelections state; state.ranges = {{8,2},{14,14,2,2},{21,17}}; state.main = 1;
                    restoreDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return view->send(m,w,l); },
                        [](uint64_t p) { return intptr_t(p); },state);
                } else if (shape == 1) {
                    view->send(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
                    view->send(SCI_SETRECTANGULARSELECTIONANCHOR,view->send(SCI_GETLINEENDPOSITION,2));
                    view->send(SCI_SETRECTANGULARSELECTIONCARET,1);
                    view->send(SCI_SETRECTANGULARSELECTIONANCHORVIRTUALSPACE,4);
                } else {
                    view->send(SCI_SETSEL,14,14);
                    view->send(SCI_SETSELECTIONNANCHORVIRTUALSPACE,0,4);
                    view->send(SCI_SETSELECTIONNCARETVIRTUALSPACE,0,2);
                }
            }
            require(wxTheClipboard->Open(),"open native paste reference clipboard");
            require(wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(payload))),"set native paste payload");
            wxTheClipboard->Close();
            require(wxTheClipboard->Open(),"read native clipboard translation");
            std::string clipboard;
            require(NativePaste::clipboardText(clipboard),"capture actual platform clipboard text");
            wxTheClipboard->Close();
            const auto frozen = DiskEditorUI::utf8(wxTextBuffer::Translate(
                wxString::FromUTF8(clipboard.data(),clipboard.size()),wxTextFileType_Dos));
            reference.send(SCI_PASTE);
            std::string error;
            require(NativePaste::apply(send,frozen,false,1024*1024,[] { return true; },error),error.c_str());
            const auto label = "paste each="+std::to_string(each)+" typing="+std::to_string(typing)+
                " shape="+std::to_string(shape)+" payload="+std::to_string(payload.size());
            if (actual.GetText() != reference.GetText())
                std::fprintf(stderr,"[paste-text] %s actual=%s expected=%s\n",label.c_str(),
                    actual.GetText().ToUTF8().data(),reference.GetText().ToUTF8().data());
            require(actual.GetText() == reference.GetText(),("native adapter text "+label).c_str());
            const auto a = captureDiskSelections(send,[](intptr_t p) { return uint64_t(p); });
            const auto e = captureDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return reference.send(m,w,l); },
                [](intptr_t p) { return uint64_t(p); });
            if (a.mode != e.mode || a.main != e.main || a.ranges.size() != e.ranges.size())
                std::fprintf(stderr,"[paste-shape] %s actual=%d/%zu/%zu expected=%d/%zu/%zu\n",label.c_str(),
                    a.mode,a.main,a.ranges.size(),e.mode,e.main,e.ranges.size());
            require(a.mode == e.mode && a.main == e.main && a.ranges.size() == e.ranges.size(),
                ("native adapter selection shape "+label).c_str());
            for (size_t n = 0;n < a.ranges.size();++n) {
                if (a.ranges[n].anchor != e.ranges[n].anchor || a.ranges[n].caret != e.ranges[n].caret ||
                    a.ranges[n].anchorSpace != e.ranges[n].anchorSpace || a.ranges[n].caretSpace != e.ranges[n].caretSpace)
                    std::fprintf(stderr,"[paste] %s range=%zu actual=%llu/%llu:%llu/%llu expected=%llu/%llu:%llu/%llu\n",
                        label.c_str(),n,(unsigned long long)a.ranges[n].anchor,(unsigned long long)a.ranges[n].anchorSpace,
                        (unsigned long long)a.ranges[n].caret,(unsigned long long)a.ranges[n].caretSpace,
                        (unsigned long long)e.ranges[n].anchor,(unsigned long long)e.ranges[n].anchorSpace,
                        (unsigned long long)e.ranges[n].caret,(unsigned long long)e.ranges[n].caretSpace);
                require(a.ranges[n].anchor == e.ranges[n].anchor && a.ranges[n].caret == e.ranges[n].caret &&
                    a.ranges[n].anchorSpace == e.ranges[n].anchorSpace && a.ranges[n].caretSpace == e.ranges[n].caretSpace,
                    ("native adapter endpoints "+label+" range="+std::to_string(n)).c_str());
            }
        }
    {
        TestHost host; App app(host); host.observer = &app; app.start();
        host.text("  c\n b\na\nTAIL\n");
        DiskSelections state; state.ranges = {{0,7},{13,9},{14,14,3,3}}; state.main = 0;
        restoreDiskSelections([&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); },
            [](uint64_t p) { return intptr_t(p); },state);
        app.onCommand(CmdTrimLeading);
        require(host.text() == "c\nb\na\nTAIL\n" && host.sci(SCI_GETSELECTIONS) == 3 && host.sci(SCI_GETMAINSELECTION) == 0 &&
            host.sci(SCI_GETSELECTIONNANCHOR,1) == 10 && host.sci(SCI_GETSELECTIONNCARET,1) == 6 &&
            host.sci(SCI_GETSELECTIONNANCHORVIRTUALSPACE,2) == 3 && host.sci(SCI_GETSELECTIONNCARETVIRTUALSPACE,2) == 3,
            "ordinary line transforms retain auxiliary directions and native virtual endpoint affinity");
    }
}
