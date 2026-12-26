#pragma once
inline void runAutomationTests(const std::filesystem::path &temp) {
    {
        TestHost h; App a(h); h.observer=&a; a.start();
        h.sci(SCI_SETEOLMODE,SC_EOL_LF);
        h.text("b  \na  \n"); a.onCommand(CmdMacroStart);
        a.onCommand(CmdTrimTrailing); a.onCommand(CmdSortAsc); a.onCommand(CmdMacroStop);
        require(h.text()=="a\nb\n","recorded application editing commands execute");
        h.text("z  \nx  \n"); a.onCommand(CmdMacroPlay);
        require(h.text()=="x\nz\n","macro replays application commands against new contents");
        a.onCommand(CmdUndo); require(h.text()=="z  \nx  \n","compound application macro is one undo");
    }
    const auto state=temp/"automation-state";
    std::filesystem::remove_all(state);
    {
        TestHost h; h.configPath=state.u8string(); App a(h); h.observer=&a; a.start();
        h.text("x1 x2"); a.onCommand(CmdMacroStart);
        h.request={}; h.request.cancelled=false; h.request.regex=true; h.request.find="(\\d+)";
        h.request.replace="[$1]"; h.request.action=FindAction::ReplaceAll;
        a.onCommand(CmdReplace); a.onCommand(CmdMacroStop);
        require(h.text()=="x[1] x[2]","search action recording uses real replacement");
        require(a.saveNamedMacro("括号编号"),"save named macro with Unicode name and search parameters");
        require(!a.saveNamedMacro("\n") && a.macroNames()==std::vector<std::string>{"括号编号"},"invalid macro name leaves library intact");
        h.text("y3 y4"); require(a.runNamedMacro("括号编号"),"run named search macro");
        require(h.text()=="y[3] y[4]","named macro retains regex capture replacement");
        a.onCommand(CmdUndo); require(h.text()=="y3 y4","search macro is one undo");
        h.savePath=(temp/"search-action.nsm").u8string(); a.onCommand(CmdMacroSave);
    }
    {
        TestHost h; h.configPath=state.u8string(); App a(h); h.observer=&a; a.start();
        require(a.macroNames()==std::vector<std::string>{"括号编号"},"named macro library survives restart");
        h.text("item5"); require(a.runNamedMacro("括号编号") && h.text()=="item[5]","restarted named search macro works");
        h.openPath=(temp/"search-action.nsm").u8string(); a.onCommand(CmdMacroLoad);
        h.text("item6"); a.onCommand(CmdMacroPlay); require(h.text()=="item[6]","exported application macro reloads");
        h.openPath=(temp/"unsafe-action.nsm").u8string();
        std::ofstream(h.openPath)<<"NotepadSharpMacro2\n1\n1 "<<CmdExit<<" 0 0 \"\"\n";
        a.onCommand(CmdMacroLoad);
        h.text("item7"); a.onCommand(CmdMacroPlay);
        require(h.text()=="item[7]","macro rejects exit, which is not in the original recorder allowlist, and keeps the previous macro");
        h.openPath=(temp/"legacy-action.nsm").u8string();
        std::ofstream(h.openPath,std::ios::binary)<<"NotepadSharpMacro1\r\n1\r\n"<<SCI_REPLACESEL<<" 0 0 \"legacy\"\r\n";
        a.onCommand(CmdMacroLoad); h.text(""); a.onCommand(CmdMacroPlay);
        require(h.text()=="legacy","version 1 macro remains compatible");
        require(a.deleteNamedMacro("括号编号") && a.macroNames().empty(),"named macro deletion persists");
    }
    {
        TestHost h; h.configPath=state.u8string(); App a(h); a.start();
        require(a.macroNames().empty(),"deleted macro stays deleted after restart");
    }
    {
        TestHost h; App a(h); h.observer=&a; a.start();
        h.text("x\nx\nx"); h.sci(SCI_SETSELECTION,1,0); h.sci(SCI_ADDSELECTION,3,2); h.sci(SCI_ADDSELECTION,5,4);
        ColumnRequest c; c.cancelled=false; c.start=1; c.width=3;
        a.insertColumn(c); require(h.text()=="001\n002\n003","column numbering replaces multiple selected ranges in document order");
        a.onCommand(CmdUndo); require(h.text()=="x\nx\nx","column insertion is one undo action");
        h.text("a\nb"); h.sci(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
        h.sci(SCI_SETRECTANGULARSELECTIONANCHOR,1); h.sci(SCI_SETRECTANGULARSELECTIONANCHORVIRTUALSPACE,2);
        h.sci(SCI_SETRECTANGULARSELECTIONCARET,3); h.sci(SCI_SETRECTANGULARSELECTIONCARETVIRTUALSPACE,2);
        c.width=0; a.insertColumn(c); require(h.text()=="a  1\nb  2","rectangular virtual space padding is retained");
        h.text("ab\n中\nabcd"); h.sci(SCI_SETSELECTIONMODE,SC_SEL_STREAM); h.sci(SCI_SETSEL,1,h.sci(SCI_GETLENGTH));
        c.start=7; c.step=2; c.width=3; a.insertColumn(c);
        require(h.text()=="a007b\n中009\na011bcd","ordinary multiline selection inserts at the same Unicode column");
        h.text("x\nx"); h.sci(SCI_SETSELECTION,1,0); h.sci(SCI_ADDSELECTION,3,2);
        c.start=std::numeric_limits<int64_t>::max(); c.step=1; a.insertColumn(c);
        require(h.text()=="x\nx","column integer overflow preflight preserves every line");
        h.sci(SCI_CLEARSELECTIONS); h.sci(SCI_SETSEL,0,1); c.start=std::numeric_limits<int64_t>::min(); c.width=0;
        a.insertColumn(c); require(h.text()=="-9223372036854775808\nx","column handles minimum signed integer without overflow");
    }
    {
        TestHost h; App a(h); h.observer=&a; a.start();
        h.text("one\r\ntwo\nthree\r\n"); h.sci(SCI_MARKERADD,0,0); h.sci(SCI_MARKERADD,2,0);
        a.onCommand(CmdBookmarkCopy);
        require(wxTheClipboard->Open(),"clipboard opens for bookmark verification");
        wxTextDataObject copied; const bool clipboardRead=wxTheClipboard->GetData(copied); wxTheClipboard->Close();
        const auto copiedValue=copied.GetText().utf8_string();
        require(clipboardRead && (copiedValue=="one\r\nthree\r\n" || copiedValue=="one\nthree\n") &&
                h.lastCopy=="one\r\nthree\r\n","bookmark copy includes complete lines and native clipboard content");
        h.clipboard="新内容"; a.onCommand(CmdBookmarkPaste);
        require(h.text()=="新内容\r\ntwo\n新内容\r\n","bookmark paste preserves mixed line endings");
        a.onCommand(CmdUndo); require(h.text()=="one\r\ntwo\nthree\r\n","bookmark paste is one undo");
        a.onCommand(CmdBookmarkDelete); require(h.text()=="two\n","bookmark delete removes entire marked lines");
        a.onCommand(CmdUndo); h.sci(SCI_MARKERDELETEALL,0); h.sci(SCI_MARKERADD,0,0); h.sci(SCI_MARKERADD,2,0);
        a.onCommand(CmdBookmarkKeep); require(h.text()=="one\r\nthree\r\n","keep marked lines removes unmarked lines");
        h.sci(SCI_MARKERDELETEALL,0); const auto before=h.text(); a.onCommand(CmdBookmarkKeep);
        require(h.text()==before,"keep without bookmarks does not erase document");
        h.sci(SCI_SETREADONLY,1); a.onCommand(CmdBookmarkDelete); require(h.text()==before,"readonly bookmark operation preserves text");
    }
    {
        std::vector<std::string> lines={"2","1000000000000000000000000000000","-10","-2","0002","invalid"};
        sortTextLines(lines,LineOrder::Integer,false);
        require(lines==std::vector<std::string>({"-10","-2","0002","2","1000000000000000000000000000000","invalid"}),
                "original integer chunks retain arbitrary precision and leading-zero tie ordering");
        lines={"1e500","0.001","-2.5","1e-500","1.000","junk","nan"};
        sortTextLines(lines,LineOrder::Decimal,true);
        require(lines==std::vector<std::string>({"1e500","1e-500","1.000","0.001","-2.5","junk","nan"}),
                "original decimal admissible prefixes and empty prepared lines retain stable order");
        lines={"File10","file2","FILE02","file1","ä10","Ä2"};
        sortTextLines(lines,LineOrder::Natural,false);
        require(lines==std::vector<std::string>({"file1","file2","FILE02","File10","Ä2","ä10"}),"natural sorting folds Unicode and retains equal-number order");
        require(unicodeFold("Straße")=="strasse","line sorting uses full Unicode case folding");
    }
    {
        const std::string text="def send(target, message='a,b', options=None):\n  pass\nsend('x,y', dict(a=1, b=2), ";
        const auto tip=functionCallTip(text,text.size(),"python");
        require(tip.text=="send(target, message='a,b', options=None)" &&
                tip.text.substr(tip.highlightStart,tip.highlightEnd-tip.highlightStart)=="options=None",
                "call tip locates local signature and counts nested commas correctly");
        const std::string nested="send(len(";
        require(functionCallTip(nested,nested.size(),"python").text==
            "len()\nlen(object) -> integer\n\nReturn the number of items of a sequence or mapping.",
            "nested function uses the original shipped Python API signature and description");
        require(functionCallTip("len(x)",6,"python").text.empty(),"closing parenthesis dismisses tip");
        require(validateApiSignatures("# UTF-8 API\n自定义(value, flag=true)\n") && !validateApiSignatures("no signature"),
                "API validation accepts UTF8 and refuses invalid lines");
        require(functionCallTip("custom(",7,"text","custom(first, second)\n").text=="custom(first, second)","imported API provides signatures");
        TestHost h; App a(h); h.observer=&a; a.start(); a.onCommand(static_cast<Command>(CmdLanguageBase+3));
        h.text("len("); h.sci(SCI_GOTOPOS,4); a.onCommand(CmdCallTip);
        a.waitBackground();
        require(h.sci(SCI_CALLTIPACTIVE),"shared application shows real Scintilla call tip");
        h.type('x'); h.type(')'); a.waitBackground(); require(!h.sci(SCI_CALLTIPACTIVE),"real typing dismisses completed call tip");
        a.onCommand(CmdAutoComplete); h.text("len("); h.sci(SCI_GOTOPOS,4); a.onCommand(CmdCallTip);
        a.waitBackground();
        SCNotification update{}; update.nmhdr.code=SCN_UPDATEUI; a.onNotify(h.current,&update);
        require(h.sci(SCI_CALLTIPACTIVE),"manual call tips remain available with automatic completion disabled");
    }
    {
        const auto apiState=temp/"api-state"; std::filesystem::remove_all(apiState);
        const auto apiFile=temp/"custom.api"; std::ofstream(apiFile)<<"custom(value, flag=true)\n";
        {
            TestHost h; h.configPath=apiState.u8string(); App a(h); h.observer=&a; a.start();
            h.openPath=apiFile.u8string(); a.onCommand(CmdImportApi);
            h.text("custom("); h.sci(SCI_GOTOPOS,7); a.onCommand(CmdCallTip);
            a.waitBackground();
            require(h.sci(SCI_CALLTIPACTIVE),"API import connects to actual Scintilla call tip");
            std::ofstream(apiFile)<<"invalid"; a.onCommand(CmdImportApi);
        }
        {
            TestHost h; h.configPath=apiState.u8string(); App a(h); h.observer=&a; a.start();
            h.text("custom("); h.sci(SCI_GOTOPOS,7); a.onCommand(CmdCallTip);
            a.waitBackground();
            require(h.sci(SCI_CALLTIPACTIVE),"valid API signatures survive restart and invalid import");
        }
    }
    {
        TestHost h; App a(h); a.start();
        wxTheApp->CallAfter([&] {
            auto *start=dynamic_cast<wxTextCtrl*>(wxWindow::FindWindowByName("column_start",h.parent));
            require(start!=nullptr,"column dialog has actual signed-number input"); start->SetValue("-12");
            auto *step=dynamic_cast<wxTextCtrl*>(wxWindow::FindWindowByName("column_step",h.parent)); step->SetValue("3");
            wxCommandEvent confirm(wxEVT_BUTTON,wxID_OK); start->GetParent()->GetEventHandler()->ProcessEvent(confirm);
        });
        ColumnDialog dialog(h.parent);
        require(dialog.ShowModal()==wxID_OK && !dialog.result().cancelled && dialog.result().start==-12 && dialog.result().step==3,
                "column modal dialog returns confirmed values");
    }
}
