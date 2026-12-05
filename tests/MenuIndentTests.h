#pragma once

inline void runMenuIndentTests(const std::filesystem::path &root) {
    std::fprintf(stderr,"[editing-parity] original menu indentation\n");
    std::string error;
    const auto xmlPath = (root/"indent-shortcuts.xml").u8string();
    require(writeFileAtomic(xmlPath,R"XML(<NotepadPlus>
        <InternalCommands><Shortcut id="42008" Ctrl="yes" Alt="yes" Shift="no" Key="73"/></InternalCommands>
        <ScintillaContextMenu><Item id="42009" ItemNameAs="Less indent"/></ScintillaContextMenu>
        <Macros><Macro name="Indent" Ctrl="no" Alt="no" Shift="no" Key="0"><Action type="2" message="0" wParam="42008" lParam="0" sParam=""/></Macro></Macros>
        </NotepadPlus>)XML",error),"write original menu indent migration fixture");
    EditorSettings imported;
    std::vector<NamedMacro> macros;
    require(readNppConfiguration(xmlPath,imported,error) &&
        imported.shortcuts.count(CmdMenuIndent) && imported.contextMenu.front().command == CmdMenuUnindent &&
        App::readMacroFile(xmlPath,macros,error) && macros.size() == 1 && macros[0].steps.size() == 1 &&
        macros[0].steps[0].kind == 1 && macros[0].steps[0].message == CmdMenuIndent,
        "original indentation remains an application action in shortcuts, context menus and type-2 macros");
    TestHost host; App app(host); app.start(); host.observer = &app;
    auto settings = app.settings(); settings.tabWidth = 4; settings.useTabs = false;
    require(app.setSettings(settings),"configure original menu tab width");
    const std::string input = "  alpha\nbeta";
    struct Case { Command command; size_t anchor,caret; std::string expected; size_t a,c; };
    const std::vector<Case> cases = {
        {CmdMenuIndent,4,4,"      alpha\nbeta",8,8},
        {CmdMenuIndent,6,3,"      alpha\nbeta",7,10},
        {CmdMenuIndent,0,1,"      alpha\nbeta",0,1},
        {CmdMenuUnindent,6,3,"alpha\nbeta",1,4},
        {CmdMenuUnindent,1,0,"alpha\nbeta",0,0},
        {CmdMenuUnindent,0,0,"alpha\nbeta",0,0}
    };
    for (const auto *codec : {"UTF-8 BOM","UTF-16 LE","GB18030"}) {
        std::string encoded;
        const auto path = (root/(std::string("indent-")+codec+".txt")).u8string();
        require(TextEncoding::encode(input,codec,encoded,error) && writeFileAtomic(path,encoded,error),
            "write encoded menu indentation fixture");
        DiskEditorFrame frame(host.parent,path,(root/"indent-cache").u8string(),false,false,0,1,&app);
        frame.Show(); awaitDiskEditorFrame(frame);
        if (frame.document()->encoding() != codec) { frame.reinterpretAs(codec); awaitDiskEditorFrame(frame); }
        DiskDocument::Progress progress;
        const auto text = [&] {
            std::string value;
            require(frame.document()->readText(frame.document()->contentStart(),frame.document()->size(),
                1000000,value,progress,error),error.c_str());
            return value;
        };
        const auto raw = [&](const std::string &value,size_t at) {
            std::string bytes;
            require(encodeDiskFragment(value.substr(0,at),codec,bytes,error),error.c_str());
            return frame.document()->contentStart()+bytes.size();
        };
        const auto configure = [&] {
            for (const auto &[set,value] : {std::pair<unsigned,int>{SCI_SETTABWIDTH,4},
                {SCI_SETINDENT,2},{SCI_SETUSETABS,0},{SCI_SETTABINDENTS,0}}) {
                host.sci(set,value); frame.editor()->send(set,value);
            }
        };
        for (const auto &test : cases) {
            host.text(input.c_str()); host.sci(SCI_SETSEL,test.anchor,test.caret);
            frame.setSelection(raw(input,test.anchor),raw(input,test.caret)); awaitDiskEditorFrame(frame); configure();
            app.onCommand(test.command); frame.dispatchCommand(test.command); awaitDiskEditorFrame(frame);
            require(host.text() == test.expected && text() == test.expected &&
                host.sci(SCI_GETANCHOR) == intptr_t(test.a) && host.sci(SCI_GETCURRENTPOS) == intptr_t(test.c) &&
                frame.selectionAnchor() == raw(test.expected,test.a) && frame.selectionCaret() == raw(test.expected,test.c),
                "ordinary and streamed single-line menu indentation match source-defined text and ordered range");
            app.onCommand(CmdUndo); frame.dispatchCommand(CmdUndo); awaitDiskEditorFrame(frame);
            require(host.text() == input && text() == input,"menu indentation has one complete undo in both editors");
        }
        host.text(input.c_str()); host.sci(SCI_SETSEL,4,4);
        frame.setSelection(raw(input,4),raw(input,4)); awaitDiskEditorFrame(frame); configure();
        app.onCommand(CmdMacroStart); app.onCommand(CmdMenuIndent); app.onCommand(CmdMacroStop);
        require(app.recordedMacro().size() == 1 && app.recordedMacro()[0].kind == 1 &&
            app.recordedMacro()[0].message == CmdMenuIndent,"menu indent records one semantic action");
        require(frame.setMacro(macros.front().steps),"original indent macro can load in a paged document");
        frame.playMacro(); awaitDiskEditorFrame(frame);
        require(frame.macroError().empty() && text() == cases.front().expected &&
            frame.selectionCaret() == raw(cases.front().expected,8),"original menu macro preserves the caret in paged text");
        app.onCommand(CmdUndo); frame.dispatchCommand(CmdUndo); awaitDiskEditorFrame(frame);
        require(text() == input,"original menu macro is one paged undo");
        host.text(input.c_str()); host.sci(SCI_SETSEL,4,4); configure(); host.sci(SCI_SETUSETABS,1);
        app.onCommand(CmdMenuIndent);
        require(host.text() == "\t  alpha\nbeta" && host.sci(SCI_GETCURRENTPOS) == 5,
            "tab indentation retains tab remainder and moves by byte delta");
        frame.setSelection(raw(input,4),raw(input,4)); awaitDiskEditorFrame(frame);
        configure(); frame.editor()->send(SCI_SETUSETABS,1);
        frame.dispatchCommand(CmdMenuIndent); awaitDiskEditorFrame(frame);
        require(text() == "\t  alpha\nbeta" && frame.selectionCaret() == raw("\t  alpha\nbeta",5),
            "streamed indentation uses encoded byte delta when tabs replace spaces");
    }
    // Cross-page multiline actions still use the native Tab semantics, which
    // use indentWidth and select complete affected lines.
    const std::string wide = "  alpha\n"+std::string(150000,'x')+"\n  last";
    const auto path = (root/"indent-wide.txt").u8string();
    require(writeFileAtomic(path,wide,error),error.c_str());
    DiskEditorFrame frame(host.parent,path,(root/"indent-wide-cache").u8string(),false,false,0,1,&app);
    frame.Show(); awaitDiskEditorFrame(frame);
    host.text(wide.c_str()); host.sci(SCI_SETSEL,wide.size(),3);
    frame.setSelection(wide.size(),3); awaitDiskEditorFrame(frame);
    host.sci(SCI_SETINDENT,2); frame.editor()->send(SCI_SETINDENT,2);
    host.sci(SCI_SETUSETABS,0); frame.editor()->send(SCI_SETUSETABS,0);
    app.onCommand(CmdMenuIndent); frame.dispatchCommand(CmdMenuIndent); awaitDiskEditorFrame(frame);
    DiskDocument::Progress progress; std::string actual;
    const auto expected = "    alpha\n  "+std::string(150000,'x')+"\n    last";
    require(frame.document()->readText(0,frame.document()->size(),1000000,actual,progress,error) &&
        actual == expected && host.text() == expected &&
        frame.selectionAnchor() == uint64_t(host.sci(SCI_GETANCHOR)) &&
        frame.selectionCaret() == uint64_t(host.sci(SCI_GETCURRENTPOS)),
        "cross-page multiline menu indentation uses native indent width and backwards line selection");
    app.onCommand(CmdUndo); frame.dispatchCommand(CmdUndo); awaitDiskEditorFrame(frame);
    require(frame.document()->readText(0,frame.document()->size(),1000000,actual,progress,error) &&
        actual == wide,"cross-page menu indentation restores all lines in one undo");
    frame.setSelection(90000,90000); awaitDiskEditorFrame(frame);
    frame.editor()->send(SCI_SETINDENT,2); frame.editor()->send(SCI_SETTABWIDTH,4);
    frame.editor()->send(SCI_SETUSETABS,0);
    frame.dispatchCommand(CmdMenuIndent); awaitDiskEditorFrame(frame);
    require(frame.document()->readText(0,frame.document()->size(),1000000,actual,progress,error) &&
        actual == "  alpha\n    "+std::string(150000,'x')+"\n  last" &&
        frame.selectionAnchor() == 90004 && frame.selectionCaret() == 90004,
        "single-line menu indentation reaches the distant line start and keeps the global caret");
    frame.dispatchCommand(CmdUndo); awaitDiskEditorFrame(frame);
    require(frame.document()->readText(0,frame.document()->size(),1000000,actual,progress,error) &&
        actual == wide,"long-line menu indentation is a single complete undo");
    host.observer = nullptr;
}
