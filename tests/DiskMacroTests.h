#pragma once
template<class Wait,class Click>
void runDiskMacroTests(const std::filesystem::path &root,wxWindow *parent,Wait await,Click click) {
    namespace fs = std::filesystem;
    const auto path = root/"macros.txt", state = root/"macro-state";
    const std::string initial = "needle\n"+std::string(70000,'x')+"\nneedle\n";
    auto contents = [](const DiskDocument &doc) {
        std::string result,part,error;
        for (uint64_t pos = 0;pos < doc.size();) {
            const auto count = static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,doc.size()-pos));
            require(doc.read(pos,count,part,error),"macro verification reads bounded chunks");
            result += part; pos += count;
        }
        return result;
    };
    { std::ofstream out(path,std::ios::binary); out << initial; }
    {
        TestHost h; h.configPath = state.u8string();
        App app(h); h.observer = &app; app.start();
        h.text(""); app.onCommand(CmdMacroStart); h.type(0x4e2d); h.type(0x1f600); app.onCommand(CmdMacroStop);
        require(app.saveNamedMacro("普通输入"),"normal macro stored in shared library");
        DiskEditorFrame frame(parent,path.u8string(),(root/"macro-cache").u8string(),false,false,0,1,&app);
        frame.Show(); await(frame);
        require(frame.runNamedMacro("普通输入"),"paged editor accepts normal named macro");
        await(frame);
        require(frame.editor()->GetText().StartsWith("中😀needle"),"normal named Unicode input replays in paged control");
        click(frame,"撤销整页"); await(frame);
        require(frame.editor()->GetText().StartsWith("needle"),"native text macro remains one disk undo");

        click(frame,"录制宏");
        DiskSearchRequest query; query.pattern = "needle"; query.options.matchCase = true; query.options.wrap = false;
        frame.search(query,false); await(frame);
        frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("first"));
        frame.gotoLine(3,1); await(frame);
        require(frame.macroRecording(),"global navigation and draft application retain macro recording");
        frame.search(query,false); await(frame);
        frame.editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("last"));
        click(frame,"停止录制");
        const auto recorded = frame.macroSteps();
        require(recorded.size() == 5 && recorded[0].kind == 2 && recorded[1].message == SCI_REPLACESEL &&
            recorded[2].kind == 4 && recorded[2].w == 3 && recorded[3].kind == 2 && recorded[4].message == SCI_REPLACESEL,
            "cross-page macro records semantic search/navigation once without internal page loading");
        require(frame.saveNamedMacro("跨页替换"),"paged recording saves in normal application library");
        h.text(initial.c_str()); h.sci(SCI_GOTOPOS,0);
        require(app.runNamedMacro("跨页替换"),"normal editor runs paged macro with global line navigation");
        const auto expected = "first\n"+std::string(70000,'x')+"\nlast\n";
        require(h.text() == expected,"paged to normal macro preserves search/edit order and line coordinates");
        app.onCommand(CmdUndo); require(h.text() == initial,"normal playback of paged macro is one undo");

        frame.applyPage([] {}); await(frame);
        click(frame,"撤销整页"); await(frame);
        click(frame,"撤销整页"); await(frame);
        frame.navigate(0); await(frame);
        require(contents(*frame.document()) == initial,"restore independent original before playback");
        require(frame.runNamedMacro("跨页替换"),"paged named cross-page playback starts");
        await(frame);
        require(frame.macroError().empty() && contents(*frame.document()) == expected,
            "named macro replays full-file search navigation and edits across pages");
        click(frame,"撤销整页"); await(frame);
        require(contents(*frame.document()) == initial,
            "cross-page macro is one disk undo action");
        click(frame,"重做整页"); await(frame);
        require(contents(*frame.document()) == expected,
            "cross-page macro redo includes all applied pages");
        click(frame,"撤销整页"); await(frame);
        frame.navigate(0); await(frame);

        MacroStep typed; typed.message = SCI_REPLACESEL; typed.text = "must-not-insert";
        MacroStep incompatible; incompatible.kind = 2; incompatible.query.cancelled = false;
        incompatible.query.regex = true; incompatible.query.find = "(";
        require(frame.setMacro({typed,incompatible}),"macro syntax is checked before playback");
        frame.playMacro(); await(frame);
        require(!frame.macroError().empty() && frame.editor()->GetText().StartsWith("needle"),
            "invalid final search step rejects whole macro before first edit");
        incompatible.query.action = FindAction::Next; incompatible.query.regex = false;
        incompatible.query.find = "absent"; incompatible.query.wrapAround = false;
        require(frame.setMacro({incompatible,typed}),"literal search workflow passes preflight");
        frame.playMacro(); await(frame);
        require(!frame.macroError().empty() && contents(*frame.document()) == initial,
            "failed search stops subsequent edit without touching source");
        MacroStep nav; nav.kind = 4; nav.w = 3; nav.l = 1;
        require(frame.setMacro({nav,typed}),"navigation macro accepts cancellation fixture");
        frame.playMacro(); click(frame,"取消后台任务"); await(frame);
        require(!frame.macroError().empty() && contents(*frame.document()) == initial,
            "cancelling pending navigation prevents following macro edit");

        MacroStep boost; boost.kind = 2; boost.query.cancelled = false;
        boost.query.regex = true; boost.query.unicode = false; boost.query.find = "(needle)";
        boost.query.replace = "\\U$1\\E"; boost.query.action = FindAction::ReplaceAll;
        require(frame.setMacro({boost}),"Boost replacement macro imports from normal editor");
        frame.playMacro(); await(frame);
        auto boostExpected = initial; size_t p = 0;
        while ((p = boostExpected.find("needle",p)) != std::string::npos) { boostExpected.replace(p,6,"NEEDLE"); p += 6; }
        require(frame.macroError().empty() && contents(*frame.document()) == boostExpected,
            "Boost full-file macro preserves ordinary engine and replacement formatting across pages");
        click(frame,"撤销整页"); await(frame);
        require(contents(*frame.document()) == initial,"Boost macro is one disk undo");

        MacroStep all; all.message = SCI_SELECTALL;
        MacroStep scoped = boost; scoped.query.inSelection = true; scoped.query.action = FindAction::MarkAll;
        scoped.query.find = "needle";
        require(frame.setMacro({all,scoped}),"selection and mark steps import into paged macro");
        frame.playMacro(); await(frame);
        require(frame.macroError().empty() && frame.marks().size() == 2,
            "macro all-selection and marking scan hidden pages");
        MacroStep clear = scoped; clear.query.action = FindAction::ClearMarks; clear.query.find.clear();
        require(frame.setMacro({clear}),"clear mark step can omit pattern");
        frame.playMacro(); await(frame);
        require(frame.marks().empty() && frame.macroError().empty(),"macro clears full-document marks");
        require(frame.setMacro({all,typed}),"whole-file replace selection macro imports");
        frame.playMacro(); await(frame);
        require(frame.macroError().empty() && contents(*frame.document()) == typed.text,
            "macro select-all replace consumes entire document");
        click(frame,"撤销整页"); await(frame);
        require(contents(*frame.document()) == initial,"global selection macro remains one disk undo");

        MacroStep invalid; invalid.message = SCI_SETTEXT; invalid.l = 1234;
        const auto old = frame.macroSteps();
        require(!frame.setMacro({invalid}) && frame.macroSteps().size() == old.size() &&
            !app.saveNamedMacro("unsafe",{invalid}),"shared validation refuses arbitrary pointer messages before persistence");
        TestHost reader; reader.configPath = state.u8string(); App second(reader); second.start();
        require(!second.saveNamedMacro("not-owner",{typed}),"paged library API preserves single writer state lock");
        const_cast<DiskDocument *>(frame.document())->discard();
    }
    {
        TestHost h; h.configPath = state.u8string(); App app(h); h.observer = &app; app.start();
        std::vector<MacroStep> steps;
        require(app.namedMacro("跨页替换",steps) && steps.size() == 5 && steps[2].kind == 4,
            "cross-page navigation format survives application restart");
        std::ostringstream out; App::writeMacroSteps(out,steps);
        std::istringstream in(out.str()); std::vector<MacroStep> imported;
        require(out.str().find("NotepadSharpMacro5\n") == 0 && App::readMacroSteps(in,imported) &&
            imported[2].w == 3 && imported[2].l == 1,"macro file preserves global line and Unicode column");
        h.text(initial.c_str()); require(app.runNamedMacro("跨页替换") &&
            h.text() == "first\n"+std::string(70000,'x')+"\nlast\n","restarted paged macro remains executable normally");

        const auto local = root/"macro-local.txt"; std::ofstream(local,std::ios::binary) << "z  \na  \n";
        DiskEditorFrame frame(parent,local.u8string(),(root/"macro-local-cache").u8string(),false,false,0,1,&app);
        frame.Show(); await(frame);
        MacroStep trim; trim.kind = 1; trim.message = CmdTrimTrailing;
        MacroStep sort; sort.kind = 1; sort.message = CmdSortAsc;
        MacroStep column; column.kind = 3; column.column.cancelled = false; column.column.start = 7;
        column.column.numbers = true; column.column.width = 2;
        require(frame.setMacro({trim,sort}),"shared application macro imports into paged editor");
        frame.playMacro(); await(frame);
        require(frame.macroError().empty() && frame.editor()->GetText() == "a\nz\n",
            "paged application steps reuse actual trim and sort implementations");
        click(frame,"撤销整页"); await(frame);
        require(frame.editor()->GetText() == "z  \na  \n","full-file text macro commands undo together");
        frame.editor()->send(SCI_SETSEL,0,0);
        require(frame.setMacro({column}),"column macro imports into paged editor");
        frame.playMacro(); await(frame);
        require(frame.editor()->GetText().StartsWith("07z"),"paged column macro uses common numeric column editor");
        click(frame,"撤销整页"); await(frame);
        frame.editor()->send(SCI_GOTOPOS,0);
        MacroStep text; text.message = SCI_ADDTEXT; text.text = std::string("M\0N",3); text.w = text.text.size();
        require(frame.setMacro({text}),"counted NUL text macro is accepted");
        frame.playMacro(2); await(frame);
        const auto actualLength = frame.editor()->send(SCI_GETLENGTH);
        std::string actual(static_cast<size_t>(actualLength)+1,0);
        frame.editor()->send(SCI_GETTEXT,actual.size(),reinterpret_cast<intptr_t>(actual.data())); actual.resize(actualLength);
        require(actual == std::string("M\0NM\0N",6)+"z  \na  \n",
            "repeated paged macro preserves owned NUL bytes");
        click(frame,"撤销整页"); await(frame);
        require(frame.editor()->GetText() == "z  \na  \n","repeat native text macro is one disk undo");
        click(frame,"重做整页"); await(frame); frame.editor()->send(SCI_SETSEL,6,6);
        DiskSearchRequest query; query.pattern = "M"; query.options.wrap = false;
        frame.search(query,false); await(frame);
        require(!frame.searchResult().found,"search after counted-text macro maps cursor past embedded NUL correctly");
        const_cast<DiskDocument *>(frame.document())->discard();
    }
    {
        const auto large = root/"macro-transform.cpp";
        const std::string input = "  b10 \r\n\tB02\nb2\rb1\n\n  \n2.50\n-2\n1e9\n// comment\n中😀\nΟΣ Straße İ ﬃ\n"+
            std::string(70000,'z')+"\nlast";
        { std::ofstream out(large,std::ios::binary); out << input; }
        TestHost h; App app(h); h.observer = &app; app.start(); h.openPath = large.u8string(); app.onCommand(CmdOpen);
        DiskEditorFrame frame(parent,large.u8string(),(root/"macro-transform-cache").u8string(),false,false,0,1,&app);
        frame.Show(); await(frame);
        const Command commands[] = {
            CmdSortAsc,CmdSortDesc,CmdSortIgnoreCaseAsc,CmdSortIgnoreCaseDesc,CmdSortLengthAsc,CmdSortLengthDesc,
            CmdSortIntegerAsc,CmdSortIntegerDesc,CmdSortDecimalAsc,CmdSortDecimalDesc,CmdSortNaturalAsc,CmdSortNaturalDesc,
            CmdUniqueLines,CmdUniqueAdjacent,CmdReverseLines,CmdRemoveEmptyLines,CmdRemoveBlankLines,
            CmdTrimLeading,CmdTrimTrailing,CmdTrimBoth,CmdTabsToSpaces,CmdSpacesToTabs,CmdIndentToTabs,
            CmdToggleComment,CmdTrimAndJoin,CmdEolsToSpaces,CmdEolCRLF,CmdEolLF,CmdEolCR,CmdUpperCase,CmdLowerCase,CmdDuplicateLine
        };
        for (auto command : commands) {
            h.lastAlert.clear(); h.text(input.c_str()); h.sci(SCI_SETTABWIDTH,4); h.sci(SCI_SETEOLMODE,SC_EOL_LF); h.sci(SCI_SELECTALL);
            app.onCommand(command);
            require(h.lastAlert.empty(),("ordinary transformation reference completed: "+h.lastAlert).c_str());
            frame.editor()->send(SCI_SETTABWIDTH,4); frame.editor()->send(SCI_SETEOLMODE,SC_EOL_LF);
            MacroStep all; all.message = SCI_SELECTALL;
            MacroStep action; action.kind = 1; action.message = command;
            require(frame.setMacro({all,action}),"full-file text transformation imports as ordinary application macro");
            frame.playMacro(); await(frame);
            require(frame.macroError().empty(),("full-file text macro completed: "+frame.macroError()).c_str());
            const auto actual = contents(*frame.document()),expected = h.text();
            if (actual != expected) {
                size_t mismatch = 0;
                while (mismatch < actual.size() && mismatch < expected.size() && actual[mismatch] == expected[mismatch]) ++mismatch;
                throw std::runtime_error("paged text command "+std::to_string(command)+" differs at "+std::to_string(mismatch)+
                    ": actual "+actual.substr(mismatch,30)+" expected "+expected.substr(mismatch,30));
            }
            click(frame,"撤销整页"); await(frame);
            require(contents(*frame.document()) == input,"full-file transform macro undoes hidden pages");
        }
        ColumnRequest column; column.cancelled = false; column.start = 9; column.width = 3;
        h.text(input.c_str()); h.sci(SCI_SETSEL,2,input.size()); app.insertColumn(column);
        h.sci(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("next"));
        frame.setSelection(2,input.size()); await(frame);
        MacroStep col; col.kind = 3; col.column = column;
        MacroStep next; next.message = SCI_REPLACESEL; next.text = "next";
        require(frame.setMacro({col,next}),"cross-page column macro imports");
        frame.playMacro(); await(frame);
        require(frame.macroError().empty() && contents(*frame.document()) == h.text(),
            "column numbering and subsequent input match ordinary column selection semantics");
        click(frame,"撤销整页"); await(frame);
        require(contents(*frame.document()) == input,"column plus following input share one disk undo");
        const_cast<DiskDocument *>(frame.document())->discard();
    }
}
