#pragma once

inline void runLanguagePreferencesTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"language-preferences"; fs::create_directories(root);
    std::string error;
    const auto write = [&](const char *name,const std::string &text) {
        const auto path = (root/name).u8string();
        require(writeFileAtomic(path,text,error),error.c_str()); return path;
    };
    {
        EditorSettings migrated; NppImportReport report;
        const auto file = write("custom-vocabulary.xml",R"(<NotepadPlus><Languages>
            <Language name="python" ext="py" commentLine="##" commentStart="/*" commentEnd="*/">
            <Keywords name="instre1">parityword</Keywords><Keywords name="substyle8">def</Keywords></Language></Languages></NotepadPlus>)");
        require(readNppConfiguration(file,migrated,error,nullptr,&report) && report.omitted.empty(),
            "langs.xml user vocabulary and comment delimiters migrate without being omitted");
        const auto state = (root/"vocabulary-settings.nsp").u8string(); EditorSettings reloaded;
        require(saveSettings(state,migrated) && loadSettings(state,reloaded) &&
            reloaded.languageDefinitions.at("python").keywords[0] == "parityword" &&
            reloaded.languageDefinitions.at("python").keywords[16] == "def" &&
            reloaded.languageDefinitions.at("python").lineComment == "##" &&
            reloaded.languageDefinitions.at("python").blockOpen == "/*",
            "all imported keyword groups and comment tokens survive settings restart");
        TestHost host; App app(host); host.observer = &app; app.start();
        require(app.setSettings(reloaded),"apply custom langs.xml vocabulary");
        const auto source = write("vocabulary.py","parityword def\n");
        app.openPath(source); host.sci(SCI_COLOURISE,0,-1);
        require(host.sci(SCI_GETSTYLEAT,0) == 5 && (host.sci(SCI_GETSTYLEAT,11)&255) == 135,
            "langs.xml keywords replace built-in words in the actual ordinary editor");
        app.onCommand(CmdCommentLine);
        require(host.text() == "## parityword def\n","ordinary line comment uses imported token");
        app.onCommand(CmdUndo); host.sci(SCI_SETSEL,0,10); app.onCommand(CmdStreamComment);
        require(host.text() == "/* parityword */ def\n","ordinary block comment uses imported pair");
        app.onCommand(CmdUndo);
        DiskEditorFrame disk(host.parent,source,(root/"vocabulary-cache").u8string(),false,false,0,1,&app);
        disk.Show(); awaitDiskEditorFrame(disk);
        require(disk.editor()->send(SCI_GETSTYLEAT,0) == 5 && (disk.editor()->send(SCI_GETSTYLEAT,11)&255) == 135,
            "paged editor applies imported keyword replacement");
        require(disk.dispatchCommand(CmdCommentLine),"dispatch paged imported comment");
        awaitDiskEditorFrame(disk);
        DiskDocument::Progress progress; std::string text;
        require(disk.document()->readText(0,disk.document()->size(),1000,text,progress,error) &&
            text == "## parityword def\n","paged transform uses imported line token");
        disk.dispatchCommand(CmdUndo); awaitDiskEditorFrame(disk);
        disk.setSelection(0,10); awaitDiskEditorFrame(disk);
        require(disk.dispatchCommand(CmdStreamComment),"dispatch paged imported block comment");
        awaitDiskEditorFrame(disk);
        require(disk.document()->readText(0,disk.document()->size(),1000,text,progress,error) &&
            text == "/* parityword */ def\n","paged transform uses imported block pair");
        disk.dispatchCommand(CmdUndo); awaitDiskEditorFrame(disk);
        require(disk.dispatchCommand(CmdLanguageBase+languageChoiceForIdentity("python")),"select manual Python on paged tab");
        awaitDiskEditorFrame(disk);
        reloaded.languageDefinitions["python"].keywords[0] = "def";
        require(app.setSettings(reloaded),"update native vocabulary on open documents");
        disk.refreshAppearance(); awaitDiskEditorFrame(disk);
        require(disk.editor()->send(SCI_GETSTYLEAT,0) != 5 && disk.editor()->send(SCI_GETSTYLEAT,11) == 5,
            "manual paged syntax refresh also replaces imported keyword rules");
        auto invalidSettings = reloaded;
        invalidSettings.languageDefinitions["python"].keywords[0] = std::string("bad\0word",8);
        require(!validateSettings(invalidSettings),"embedded NUL keyword settings are rejected atomically");
        const auto empty = write("empty-vocabulary.xml",R"(<NotepadPlus><Languages>
            <Language name="python" ext="py"><Keywords name="instre1"/></Language></Languages></NotepadPlus>)");
        require(readNppConfiguration(empty,reloaded,error) && reloaded.languageDefinitions.at("python").keywords[0].empty() &&
            reloaded.languageDefinitions.at("python").lineComment.empty(),"empty and omitted groups in a supplied language clear previous rules");
        const auto unknown = write("unknown-vocabulary.xml",R"(<NotepadPlus><Languages>
            <Language name="python"><Keywords name="unknown">word</Keywords></Language></Languages></NotepadPlus>)");
        require(!readNppConfiguration(unknown,reloaded,error) && reloaded.languageDefinitions.at("python").keywords[0].empty(),
            "unknown keyword group is explicitly refused without partially changing settings");
        const auto groups = write("group-vocabulary.xml",R"(<NotepadPlus><Languages>
            <Language name="cpp"><Keywords name="instre1">cppword</Keywords><Keywords name="type2">docword</Keywords></Language>
            <Language name="java"><Keywords name="0">javaword</Keywords><Keywords name="1">ClassWord</Keywords>
                <Keywords name="2">TypeWord</Keywords><Keywords name="0"/><Keywords name="0">lastword</Keywords></Language>
            <Language name="objc"><Keywords name="instre1">objword</Keywords><Keywords name="instre2">directive</Keywords>
                <Keywords name="type1">objtype</Keywords><Keywords name="type2">qualifier</Keywords></Language>
            <Language name="javascript"><Keywords name="instre1">embeddedword</Keywords></Language>
            <Language name="javascript.js"><Keywords name="instre1">standaloneword</Keywords></Language>
            <Language name="html"><Keywords name="instre1">customtag</Keywords><Keywords name="instre2">CUSTOMDOCTYPE</Keywords></Language>
            <Language name="vb"><Keywords name="instre1">vbword</Keywords></Language>
            <Language name="php"><Keywords name="instre1">phpword</Keywords></Language>
            <Language name="tcl"><Keywords name="instre1">first</Keywords><Keywords name="instre2">second</Keywords>
                <Keywords name="type1">third</Keywords></Language>
            <Language name="json"><Keywords name="instre1">jsonword</Keywords></Language>
            <Language name="xml"><Keywords name="instre1">XMLWORD</Keywords></Language>
            </Languages></NotepadPlus>)");
        require(readNppConfiguration(groups,reloaded,error),error.c_str());
        const auto java = lexerKeywordDefaults("cpp","java",&reloaded);
        require(java.size() == 4 && java[0] == "lastword" && java[1] == "TypeWord" && java[2] == "docword" &&
            java[3] == "ClassWord","numeric aliases, repeated groups, and C-family slot mapping match original");
        const auto objc = lexerKeywordDefaults("cpp","objc",&reloaded);
        require(objc.size() == 5 && objc[0] == "objword" && objc[1] == "objtype" && objc[2] == "docword" &&
            objc[3] == "directive" && objc[4] == "qualifier","Objective-C keeps directives and qualifiers in separate native lists");
        const auto html = lexerKeywordDefaults("hypertext","html",&reloaded);
        require(html.size() == 6 && html[0] == "customtag" && html[1] == "embeddedword" && html[2] == "vbword" &&
            html[3].empty() && html[4] == "phpword" && html[5] == "CUSTOMDOCTYPE",
            "HTML resolves all embedded language sources without borrowing standalone JavaScript");
        require(lexerKeywordDefaults("cpp","javascript.js",&reloaded)[0] == "standaloneword" &&
            lexerKeywordDefaults("tcl","tcl",&reloaded)[1] == "third" &&
            lexerKeywordDefaults("tcl","tcl",&reloaded)[2] == "second" &&
            lexerKeywordDefaults("json","json5",&reloaded)[0] == "jsonword" &&
            lexerKeywordDefaults("xml","xml",&reloaded)[5] == "XMLWORD",
            "standalone JS, Tcl, JSON5 and XML honor their original group sources");
        LanguageStyle style; style.lexer = "cpp"; style.language = "java"; style.keywordClass = 2; style.keywords = "styleword";
        reloaded.styles = {style};
        require(lexerKeywordDefaults("cpp","java",&reloaded)[1] == "styleword TypeWord",
            "style user keywords supplement imported langs.xml words in the remapped type slot");
        reloaded.languageDefinitions["java"].lineComment = "JAVA:";
        reloaded.languageDefinitions["cpp"].lineComment = "CPP:";
        require(app.setSettings(reloaded),"apply shared lexer dialect comments");
        const auto javaSyntax = app.syntaxForPath("renamed.txt",languageChoiceForIdentity("java"));
        require(syntaxThemeLanguage(javaSyntax.properties,javaSyntax.lexer) == "java","borrowed macro fixture uses explicit Java selection");
        MacroStep comment; comment.kind = 1; comment.message = CmdCommentLine;
        host.text("value"); host.sci(SCI_GOTOPOS,0);
        require(App::executeEditorMacro(comment,[&](unsigned m,uintptr_t w,intptr_t p) { return host.sci(m,w,p); },
            "renamed.txt",reloaded,error,&javaSyntax) && host.text() == "JAVA: value",
            "borrowed page editor macro keeps explicit language identity when several languages share C++ lexer");
        host.sci(SCI_UNDO); host.sci(SCI_SETSAVEPOINT);
        auto budget = reloaded; budget.resources.sessionMetadataMiB = 1;
        budget.languageDefinitions["java"].keywords[0].assign(1024*1024,'k');
        require(!validateSettings(budget),"language vocabulary uses adjustable settings metadata budget");
        const auto oldPath = (root/"old-vocabulary-settings.nsp").u8string();
        std::ifstream input(std::filesystem::u8path(state),std::ios::binary);
        const std::string saved(std::istreambuf_iterator<char>(input),{});
        const auto section = saved.find("LanguageDefinitions2\n");
        require(section != std::string::npos && writeFileAtomic(oldPath,saved.substr(0,section),error) &&
            loadSettings(oldPath,reloaded) && reloaded.languageDefinitions.empty(),
            "older settings without language definitions retain built-in defaults");
        std::ostringstream legacy; legacy << saved.substr(0,section) << "LanguageDefinitions1\n1\n\"python\" \"#\" \"\" \"\"";
        for (int group = 0;group < 9;++group) legacy << ' ' << std::quoted(group == 0 ? "legacyword" : "");
        legacy << '\n';
        require(writeFileAtomic(oldPath,legacy.str(),error) && loadSettings(oldPath,reloaded) &&
            reloaded.languageDefinitions.at("python").keywords[0] == "legacyword" &&
            reloaded.languageDefinitions.at("python").keywords[16].empty(),
            "nine-group settings remain readable with empty added substyle lists");
    }
    EditorSettings settings; settings.tabWidth = 7; settings.useTabs = true;
    require(effectiveLanguageIndent(settings,"python").tabWidth == 4 && !effectiveLanguageIndent(settings,"python").useTabs &&
        effectiveLanguageIndent(settings,"yaml").tabWidth == 4 && !effectiveLanguageIndent(settings,"yaml").useTabs,
        "Python and YAML preserve original langs.model.xml default four-space indentation");
    for (const auto *name : {"normal","actionscript","ada","asm","asn1","asp","autoit","avs","baanc","bash","batch",
        "blitzbasic","c","caml","cmake","cobol","csound","coffeescript","cpp","cs","css","d","diff","erlang",
        "errorlist","escseq","escript","forth","fortran","fortran77","freebasic","go","gui4cli","haskell","hollywood",
        "html","ini","inno","ihex","java","javascript","javascript.js","json","json5","jsp","kix","lisp","latex","lua",
        "makefile","matlab","mssql","mmixal","nim","nncrontab","nfo","nsis","oscript","objc","pascal","perl","php",
        "postscript","powershell","props","purebasic","python","gdscript","r","raku","rebol","registry","rc","ruby",
        "rust","sas","scheme","smalltalk","fcST","spice","sql","srec","swift","tcl","tehex","tex","toml","vb",
        "txt2tags","typescript","verilog","vhdl","visualprolog","xml","yaml","searchResult"})
        require(languageChoiceForIdentity(name) >= 0,("all pinned original language settings are recognized: "+std::string(name)).c_str());
    const auto langs = write("langs.xml",R"(<NotepadPlus><Languages>
        <Language name="python" ext="py pyx shared" tabSettings="131" backspaceUnindent="yes"/>
        <Language name="cpp" ext="cpp h shared" tabSettings="8" backspaceUnindent="no"/>
        <Language name="java" ext="java" tabSettings="128" backspaceUnindent="yes"/>
        </Languages></NotepadPlus>)");
    require(readNppConfiguration(langs,settings,error),error.c_str());
    const auto internal = write("internal-languages.xml",R"(<NotepadPlus><Languages>
        <Language name="javascript" ext="" tabSettings="2"/>
        <Language name="javascript.js" ext="js" tabSettings="132"/>
        <Language name="searchResult" ext=""/>
        </Languages></NotepadPlus>)");
    require(readNppConfiguration(internal,settings,error) && settings.languageIndent.at("javascript").tabWidth == 2 &&
        settings.languageIndent.at("javascript.js").tabWidth == 4,"original embedded and standalone JavaScript settings remain independent");
    require(effectiveLanguageIndent(settings,"python").tabWidth == 3 &&
        !effectiveLanguageIndent(settings,"python").useTabs && effectiveLanguageIndent(settings,"python").backspaceUnindent &&
        effectiveLanguageIndent(settings,"cpp").tabWidth == 8 && effectiveLanguageIndent(settings,"cpp").useTabs &&
        effectiveLanguageIndent(settings,"java").tabWidth == 7 && !effectiveLanguageIndent(settings,"java").backspaceUnindent,
        "original low seven tab bits, space bit, backspace flag and zero-width inheritance migrate");
    require(languageForExtensions(settings,"file.shared","null") == "cpp",
        "last matching langs.xml language has original default-extension priority");
    const auto stylers = write("stylers.xml",R"(<NotepadPlus><LexerStyles>
        <LexerType name="python" ext="cpp extra"><WordsStyle name="DEFAULT" styleID="0"/></LexerType>
        <LexerType name="cpp" ext="extra"/>
        </LexerStyles></NotepadPlus>)");
    require(readNppConfiguration(stylers,settings,error) &&
        languageForExtensions(settings,"file.CPP","cpp") == "python" &&
        languageForExtensions(settings,"file.extra","null") == "python",
        "first matching user extension takes precedence over default extensions case-insensitively");
    EditorSettings retained = settings;
    const auto invalid = write("invalid.xml",R"(<NotepadPlus><Languages>
        <Language name="python" ext="py" tabSettings="260"/></Languages></NotepadPlus>)");
    require(!readNppConfiguration(invalid,retained,error) && retained.languageIndent.at("python").tabWidth == 3,
        "invalid language import never partially replaces saved preferences");
    const auto persisted = (root/"settings.nsp").u8string(); EditorSettings loaded;
    require(saveSettings(persisted,settings) && loadSettings(persisted,loaded) &&
        loaded.userLanguageExtensions == settings.userLanguageExtensions &&
        loaded.defaultLanguageExtensions == settings.defaultLanguageExtensions &&
        loaded.languageIndent.at("python").backspaceUnindent,"language settings and both ordered extension lists survive restart");
    TestHost host; App app(host); host.observer = &app; app.start();
    require(app.setSettings(loaded),"apply imported language preferences");
    const auto path = write("override.cpp","      value\n");
    app.openPath(path);
    require(app.documents().back().language == "python" && host.sci(SCI_GETTABWIDTH) == 3 &&
        host.sci(SCI_GETINDENT) == 3 && !host.sci(SCI_GETUSETABS) && host.sci(SCI_GETBACKSPACEUNINDENTS),
        "ordinary extension override selects Python and all three language indentation options");
    host.sci(SCI_GOTOPOS,6); host.sci(SCI_DELETEBACK);
    require(host.text() == "   value\n","ordinary Backspace removes one language-specific indent level");
    app.onCommand(static_cast<Command>(CmdLanguageBase+languageChoiceForIdentity("cpp")));
    require(host.sci(SCI_GETTABWIDTH) == 8 && host.sci(SCI_GETUSETABS) && !host.sci(SCI_GETBACKSPACEUNINDENTS),
        "manual language selection outranks extension association and changes the input group");
    app.onCommand(CmdLanguageBase); require(host.sci(SCI_GETTABWIDTH) == 3,"automatic language restores extension association");
    SettingsDialog dialog(host.parent,settings,{});
    const auto control = [&](const char *name) { return wxWindow::FindWindowByName(name,&dialog); };
    auto *choice = dynamic_cast<wxChoice *>(control("language_preferences_language"));
    auto *inherit = dynamic_cast<wxCheckBox *>(control("language_preferences_inherit"));
    auto *width = dynamic_cast<wxSpinCtrl *>(control("language_preferences_tab"));
    auto *extensions = dynamic_cast<wxTextCtrl *>(control("language_preferences_extensions"));
    require(choice && inherit && width && extensions,"language preferences have actual graphical controls");
    choice->SetStringSelection("Python"); wxCommandEvent select(wxEVT_CHOICE,choice->GetId());
    choice->GetEventHandler()->ProcessEvent(select);
    require(!inherit->GetValue() && width->GetValue() == 3 && extensions->GetValue() == "cpp extra",
        "graphical language page reads imported indentation and custom extensions");
    width->SetValue(64); extensions->SetValue("cpp extra pycustom");
    auto changed = dialog.result();
    require(changed.languageIndent.at("python").tabWidth == 64 &&
        languageForExtensions(changed,"file.pycustom","null") == "python",
        "graphical edits publish width 64 and custom extension without extra apply button");
    require(app.setSettings(changed) && host.sci(SCI_GETTABWIDTH) == 64,"ordinary settings refresh preserves language override");
    DiskEditorFrame disk(host.parent,path,(root/"cache").u8string(),false,false,0,1,&app);
    disk.Show(); awaitDiskEditorFrame(disk);
    require(disk.apiLanguage() == "python" && disk.symbolLanguage() == "python" &&
        disk.editor()->send(SCI_GETTABWIDTH) == 64 && !disk.editor()->send(SCI_GETUSETABS) &&
        disk.editor()->send(SCI_GETBACKSPACEUNINDENTS),"paged editor opens with same language identity and input options");
    changed.languageIndent["python"].tabWidth = 3; require(app.setSettings(changed),"update language width while paged file is open");
    disk.refreshAppearance(); awaitDiskEditorFrame(disk);
    require(disk.editor()->send(SCI_GETTABWIDTH) == 3 && disk.sessionState(false).syntax.tabWidth == 3,
        "paged input and full-document syntax rebuild together when language indentation changes");
    const auto state = disk.sessionState(false);
    disk.editor()->send(SCI_GOTOPOS,6); disk.editor()->send(SCI_DELETEBACK);
    require(disk.editor()->GetText() == "   value\n","paged Backspace uses language-specific indentation");
    disk.editor()->send(SCI_UNDO);
    changed.languageIndent["python"].tabWidth = 12; require(app.setSettings(changed),"change global application state before restore");
    disk.restoreSession(state); awaitDiskEditorFrame(disk);
    require(disk.editor()->send(SCI_GETTABWIDTH) == 3 && disk.editor()->send(SCI_GETBACKSPACEUNINDENTS),
        "restoring paged syntax restores its portable indentation group");
    inherit->SetValue(true); changed = dialog.result();
    require(!changed.languageIndent.count("python") && effectiveLanguageIndent(changed,"python").tabWidth == 7,
        "inherit checkbox removes language override and restores current global group");
}
