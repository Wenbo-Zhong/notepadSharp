#pragma once
#include "UdlFileDialogTests.h"
#include "UdlDuplicateImportTests.h"
inline void runUdlTests(const std::filesystem::path &temp) {
    runUdlDuplicateImportTests(temp);
    runUdlFileDialogTests(temp);
    {
        TestHost host; App app(host); host.observer = &app; app.start();
        const auto token = [](char kind,int branch) { return std::string("[")+kind+std::to_string(1000+branch)+"]"; };
        for (int kind = 0;kind < 4;++kind) {
            const auto name = "ManyBranches"+std::to_string(kind);
            std::string fields;
            const auto append = [&](const std::string &prefix,const std::string &value) {
                if (!fields.empty()) fields += ' ';
                fields += prefix+value;
            };
            for (int branch = 0;branch < 300;++branch) {
                if (kind == 3) append("",token('O',branch));
                else {
                    append(kind == 1 ? "03" : "00","(("+token('O',branch)+" "+token('A',branch)+"))");
                    append(kind == 1 ? "04" : "02",token('C',branch));
                    if (kind == 0) append("01",token('E',branch));
                }
            }
            const auto field = kind == 0 ? "Delimiters" : kind == 3 ? "Operators1" : "Comments";
            const std::string xml = "<NotepadPlus><UserLang name=\""+name+"\" ext=\"many"+std::to_string(kind)+
                "\" udlVersion=\"2.1\"><Settings><Global/></Settings><KeywordLists><Keywords name=\""+field+"\">"+
                fields+"</Keywords></KeywordLists><Styles/></UserLang></NotepadPlus>";
            std::vector<CustomLanguage> loaded; std::string error,exported;
            require(parseUdlXml(xml,loaded,error),"original UDL accepts 300 paired branches or forward tokens");
            require(serializeUdlXml(loaded,exported,error) && parseUdlXml(exported,loaded,error),
                "300 UDL branches survive original XML roundtrip");
            std::stringstream library;
            require(writeCustomLanguages(library,loaded) && readCustomLanguages(library,loaded),
                "300 UDL branches survive native language library roundtrip");
            require(app.setCustomLanguages(loaded) && app.chooseCustomLanguage(name),"select 300-branch UDL");
            std::string text; std::vector<int> expected;
            const auto styled = [&](const std::string &value,int style) {
                text += value; expected.insert(expected.end(),value.size(),style);
            };
            const int style = kind == 0 ? 4 : kind == 1 ? 1 : kind == 2 ? 20 : 6;
            for (int branch : {0,255,256,299}) {
                styled(token('O',branch),style);
                if (kind != 3) {
                    styled(" body "+token('C',(branch+1)%300)+" body ",style);
                    if (kind == 0) styled(token('E',branch)+token('C',branch)+" body\n",style);
                    styled(token('C',branch),style);
                }
                styled(" tail\n",0);
                if (kind != 3) {
                    styled(token('A',branch)+" alternate "+token('C',branch),style);
                    styled(" tail\n",0);
                }
            }
            host.text(text.c_str()); host.sci(SCI_COLOURISE,0,-1);
            for (size_t position = 0;position < expected.size();++position)
                require(host.sci(SCI_GETSTYLEAT,position) == expected[position],
                    "ordinary UDL retains late branches, alternatives, escapes and paired closing identity");
            const auto path = (temp/(name+".many"+std::to_string(kind))).u8string();
            require(writeFileAtomic(path,text,error),"write 300-branch paged fixture");
            DiskEditorFrame paged(host.parent,path,(temp/(name+"-cache")).u8string(),false,false,0,1,&app);
            paged.Show(); awaitDiskEditorFrame(paged);
            for (size_t position = 0;position < expected.size();++position)
                require(paged.editor()->send(SCI_GETSTYLEAT,position) == expected[position],
                    "paged UDL retains every late branch and its multiline closing state");
            auto overBudget = loaded;
            overBudget[0].operatorTokens.assign(1024*1024,'x');
            ResourceLimits limited; limited.udlLibraryMiB = 1;
            require(!validateCustomLanguages(overBudget,limited),"many branches remain subject to whole-library budget");
        }
    }
    {
        TestHost host; App app(host); host.observer = &app; app.start();
        const std::string token(5000,'x');
        for (int field = 0;field < 4;++field) {
            const auto name = "LongField"+std::to_string(field);
            const std::string keyword = field == 0 ? "Folders in code1 open" : field == 1 ? "Operators1" :
                field == 2 ? "Delimiters" : "Comments";
            const std::string value = field == 2 ? "00"+token+" 01 02end" :
                field == 3 ? "00 01 02 03"+token+" 04end" : token;
            const std::string xml = "<NotepadPlus><UserLang name=\""+name+"\" ext=\"longfield\" udlVersion=\"2.1\">"
                "<Settings><Global/></Settings><KeywordLists><Keywords name=\""+keyword+"\">"+value+
                "</Keywords></KeywordLists><Styles/></UserLang></NotepadPlus>";
            std::vector<CustomLanguage> loaded; std::string error,exported;
            require(parseUdlXml(xml,loaded,error),"original XML field above 4096 bytes imports");
            require(serializeUdlXml(loaded,exported,error) && parseUdlXml(exported,loaded,error),
                "long original UDL field survives XML roundtrip");
            std::stringstream library;
            require(writeCustomLanguages(library,loaded) && readCustomLanguages(library,loaded),
                "long UDL field survives native library roundtrip");
            require(app.setCustomLanguages(loaded) && app.chooseCustomLanguage(name),"select long UDL fields");
            const std::string text = token+" body end tail\n";
            host.text(text.c_str()); host.sci(SCI_COLOURISE,0,-1);
            const int style = field == 0 ? 21 : field == 1 ? 6 : field == 2 ? 4 : 1;
            require(host.sci(SCI_GETSTYLEAT,0) == style && host.sci(SCI_GETSTYLEAT,token.size()-1) == style &&
                host.sci(SCI_GETSTYLEAT,token.size()+1) == (field >= 2 ? style : 0) &&
                host.sci(SCI_GETSTYLEAT,text.find("tail")) == 0,
                "ordinary lexer matches the entire long field and closes paired constructs");
            const auto path = (temp/(name+".longfield")).u8string();
            require(writeFileAtomic(path,text,error),"write long UDL field paged fixture");
            DiskEditorFrame paged(host.parent,path,(temp/(name+"-cache")).u8string(),false,false,0,1,&app);
            paged.Show(); awaitDiskEditorFrame(paged);
            require(paged.editor()->send(SCI_GETSTYLEAT,0) == style &&
                paged.editor()->send(SCI_GETSTYLEAT,token.size()-1) == style &&
                paged.editor()->send(SCI_GETSTYLEAT,token.size()+1) == (field >= 2 ? style : 0) &&
                paged.editor()->send(SCI_GETSTYLEAT,text.find("tail")) == 0,
                "paged editor matches long original UDL fields and their closing boundaries");
            auto invalid = loaded; invalid[0].foldOpen = std::string(1024*1024,'x');
            ResourceLimits limited; limited.udlLibraryMiB = 1;
            require(!validateCustomLanguages(invalid,limited),"long UDL fields still count toward whole-library budget");
            invalid = loaded; invalid[0].delimiters[0].open = std::string("x\0y",3);
            require(!validateCustomLanguages(invalid),"long-field validation still rejects embedded NUL");
        }
    }
    {
        auto language = emptyCustomLanguageTemplate();
        language.name.clear();
        for (int n = 0;n < 63;++n) language.name += "中";
        language.extensions = "longudl"; language.keywords = "visible";
        require(validateCustomLanguages({language}),"original 63-character Chinese UDL name exceeds old 128-byte cap");
        std::string xml,error;
        std::vector<CustomLanguage> loaded;
        require(serializeUdlXml({language},xml,error) && parseUdlXml(xml,loaded,error) &&
            loaded.size() == 1 && loaded[0].name == language.name,"long Unicode UDL name survives original XML roundtrip");
        std::stringstream library;
        require(writeCustomLanguages(library,loaded) && readCustomLanguages(library,loaded) &&
            loaded[0].name == language.name,"long Unicode UDL name survives native library roundtrip");
        TestHost host; App app(host); host.observer = &app; app.start();
        require(app.setCustomLanguages(loaded) && app.chooseCustomLanguage(language.name),"select Unicode UDL name in ordinary editor");
        host.text("visible other"); host.sci(SCI_COLOURISE,0,-1);
        require(host.sci(SCI_GETSTYLEAT,0) == 2,"long-name language applies actual ordinary highlighting");
        host.savePath = (temp/"unicode-udl-name.nss").u8string(); host.openPath = host.savePath;
        app.onCommand(CmdSaveSession); app.onCommand(CmdNew);
        host.text("unrelated"); app.onCommand(CmdLoadSession); host.sci(SCI_COLOURISE,0,-1);
        require(host.text() == "visible other" && app.syntaxForDocument(app.activeDocument()).custom &&
            app.syntaxForDocument(app.activeDocument()).custom->name == language.name && host.sci(SCI_GETSTYLEAT,0) == 2,
            "ordinary portable session restores long Unicode UDL identity and syntax");
        const auto path = (temp/"unicode-name.longudl").u8string();
        require(writeFileAtomic(path,"visible other",error),"write paged Unicode-name fixture");
        DiskEditorFrame paged(host.parent,path,(temp/"unicode-name-cache").u8string(),false,false,0,1,&app);
        paged.Show(); awaitDiskEditorFrame(paged);
        require(paged.editor()->send(SCI_GETSTYLEAT,0) == 2 && paged.sessionState().syntax.custom &&
            paged.sessionState().syntax.custom->name == language.name,"paged syntax and session retain long Unicode UDL identity");
        auto invalid = language; invalid.name += '\0';
        require(!validateCustomLanguages({invalid}),"embedded NUL in a UDL name still fails validation");
        ResourceLimits limited; limited.udlLibraryMiB = 1;
        invalid = language; invalid.name.assign(1024*1024,'x');
        require(!validateCustomLanguages({invalid},limited),"UDL name still counts toward configured whole-library budget");
    }
    {
        const std::string xml = R"xml(<NotepadPlus><UserLang name="Transparent" ext=".profile masked" udlVersion="2.1">
          <Settings><Global/></Settings><KeywordLists><Keywords name="Keywords1">one</Keywords></KeywordLists><Styles>
          <WordsStyle name="DEFAULT" fgColor="123456" bgColor="abcdef" fontName="Courier" fontSize="19"/>
          <WordsStyle name="KEYWORDS1" fgColor="ff0000" bgColor="00ff00" colorStyle="0"/>
          </Styles></UserLang></NotepadPlus>)xml";
        std::vector<CustomLanguage> loaded; std::string error,exported;
        require(parseUdlXml(xml,loaded,error),"parse original transparent UDL fixture");
        TestHost host; App app(host); host.observer = &app; app.start();
        require(app.setCustomLanguages(loaded) && app.chooseCustomLanguage("Transparent"),"select transparent UDL");
        host.text("one two"); host.sci(SCI_COLOURISE,0,-1);
        require(host.sci(SCI_STYLEGETFORE,2) == host.sci(SCI_STYLEGETFORE,STYLE_DEFAULT) &&
            host.sci(SCI_STYLEGETBACK,2) == host.sci(SCI_STYLEGETBACK,STYLE_DEFAULT),
            "disabled UDL colorStyle inherits default editor colours");
        require(host.sci(SCI_STYLEGETFORE,0) == 0x563412 &&
            host.sci(SCI_STYLEGETSIZE,2) == host.sci(SCI_STYLEGETSIZE,STYLE_DEFAULT),
            "UDL style zero does not overwrite global default style or other token fonts");
        require(!loaded[0].foldCompact,"missing original foldCompact defaults to false");
        require(loaded[0].colorStyle[2] == 0 && loaded[0].colours[2] == 0x0000ff &&
            !loaded[0].stylePresent[3] && loaded[0].inheritFontStyle[2],"UDL preserves inactive color values and absent styles");
        std::stringstream library;
        require(writeCustomLanguages(library,loaded) && readCustomLanguages(library,loaded) &&
            loaded[0].literalExtensions && loaded[0].colorStyle[2] == 0 && !loaded[0].stylePresent[3],
            "portable NSU keeps XML extension semantics and all style switches");
        require(serializeUdlXml(loaded,exported,error) && parseUdlXml(exported,loaded,error) &&
            customLanguageFor(loaded,"/root/.profile") && !customLanguageFor(loaded,"/root/foo.profile"),
            "UDL hidden complete filename survives XML roundtrip without becoming an extension");
        const auto file = (temp/"color-style.masked").u8string();
        require(writeFileAtomic(file,"one two",error),"write paged color fixture");
        DiskEditorFrame paged(host.parent,file,(temp/"color-style-cache").u8string(),false,false,0,1,&app);
        paged.Show(); awaitDiskEditorFrame(paged);
        for (int mask = 0; mask <= 3; ++mask) {
            loaded[0].colorStyle[2] = mask;
            require(app.setCustomLanguages(loaded),"update foreground and background switches");
            paged.refreshAppearance(); awaitDiskEditorFrame(paged);
            for (auto *view : {static_cast<EditorBridge *>(nullptr),paged.editor()}) {
                const auto sci = [&](unsigned m,uintptr_t w = 0,intptr_t p = 0) { return view ? view->send(m,w,p) : host.sci(m,w,p); };
                require(sci(SCI_STYLEGETFORE,2) == ((mask&1) ? 0x0000ff : sci(SCI_STYLEGETFORE,STYLE_DEFAULT)) &&
                    sci(SCI_STYLEGETBACK,2) == ((mask&2) ? 0x00ff00 : sci(SCI_STYLEGETBACK,STYLE_DEFAULT)),
                    "all four UDL color switches apply to ordinary and paged editors");
            }
        }
        UdlRulesDialog dialog(host.parent,loaded[0]);
        wxTheApp->CallAfter([&] {
            auto *foreground = dynamic_cast<wxCheckBox *>(dialog.FindWindow("启用前景色"));
            auto *background = dynamic_cast<wxCheckBox *>(dialog.FindWindow("启用背景色"));
            require(foreground && background,"actual UDL style dialog exposes independent color switches");
            foreground->SetValue(false); background->SetValue(false);
            wxCommandEvent ok(wxEVT_BUTTON,wxID_OK); dialog.GetEventHandler()->ProcessEvent(ok);
        });
        require(dialog.ShowModal() == wxID_OK && dialog.language().colorStyle[0] == 0 &&
            dialog.language().colours[0] == 0x563412 && dialog.language().backgrounds[0] == 0xefcdab,
            "disabling colors through the real dialog preserves stored RGB values");
        loaded[0].colorStyle[2] = 0;
        require(app.setCustomLanguages(loaded),"restore transparent colors for actual preview");
        CustomLanguagesPanel previewDialog(host.parent,app);
        wxListBox *list = nullptr; EditorBridge *preview = nullptr;
        for (auto *child : previewDialog.GetChildren())
            if (auto *box = dynamic_cast<wxListBox *>(child)) list = box;
        auto *keyword = previewDialog.FindWindowByName("udl_field_2",&previewDialog);
        if (keyword) for (auto *field : keyword->GetParent()->GetChildren())
            if (auto *editor = dynamic_cast<EditorBridge *>(field)) preview = editor;
        require(list && preview,"actual UDL preview and language picker are available");
        list->SetSelection(1); wxCommandEvent selection(wxEVT_LISTBOX,list->GetId()); selection.SetInt(1);
        list->GetEventHandler()->ProcessEvent(selection);
        require(preview->send(SCI_STYLEGETFORE,2) == host.sci(SCI_STYLEGETFORE,2) &&
            preview->send(SCI_STYLEGETBACK,2) == host.sci(SCI_STYLEGETBACK,2) &&
            preview->send(SCI_STYLEGETSIZE,2) == host.sci(SCI_STYLEGETSIZE,2),
            "UDL preview uses the same default font and color inheritance as the document");
        auto invalid = loaded; invalid[0].colorStyle[2] = 4;
        require(!validateCustomLanguages(invalid),"unknown colorStyle bits cannot silently enter the language library");
        require(parseUdlXml(R"(<NotepadPlus><UserLang name="Absent"><Styles>
            <WordsStyle name="DEFAULT" fontSize="-1" fontStyle="-1"/></Styles></UserLang></NotepadPlus>)",loaded,error) &&
            loaded[0].colours[0] == 0xffffff && loaded[0].backgrounds[0] == 0xffffff && loaded[0].fontSizes[0] == 0 &&
            loaded[0].inheritFontStyle[0],"original missing COLORREF values render white and negative font sentinels inherit");
        CustomLanguage legacy; legacy.name = "Native"; legacy.extensions = ".native";
        require(serializeUdlXml({legacy},exported,error) && parseUdlXml(exported,loaded,error) &&
            customLanguageFor(loaded,"example.native") && loaded[0].colorStyle[0] == 0,
            "legacy .ext and native theme sentinels preserve their meaning through XML migration");
    }
    {
        CustomLanguage first; first.name = "Shared light"; first.extensions = ".shared";
        auto second = first; second.name = "Shared alternative";
        require(validateCustomLanguages({first,second}),"original UDL permits shared extensions for theme variants");
        first.extensions = "shared CMakeLists.txt";
        const std::vector<CustomLanguage> languages{first};
        require(validateCustomLanguages(languages) && customLanguageFor(languages,"/src/demo.shared") &&
            customLanguageFor(languages,"/src/CMakeLists.txt") && !customLanguageFor(languages,"/src/other.txt"),
            "original UDL accepts bare extensions and dotted complete filenames");
        second.darkModeTheme = true; first.extensions = "shared";
        const std::vector<CustomLanguage> variants{second,first};
        require(customLanguageFor(variants,"a.shared",{},false)->name == first.name &&
            customLanguageFor(variants,"a.shared",{},true)->name == second.name &&
            customLanguageFor(variants,"a.shared",first.name,true)->name == first.name,
            "automatic UDL selects matching theme while manual language stays explicit");
        second.darkModeTheme = false; first.extensions += " .profile"; first.literalExtensions = true;
        const std::vector<CustomLanguage> fallback{first,second};
        require(customLanguageFor(fallback,"a.shared",{},true)->name == second.name &&
            customLanguageFor(fallback,"/root/.profile")->name == first.name,
            "original UDL falls back to the last match and recognizes dotted hidden filenames");
    }
    {
        TestHost host; App app(host); host.observer = &app; app.start();
        require(nppCommandId(46180) == CmdDefaultCustomLanguage && nppCommandId(46300) == CmdOpenUdlDirectory &&
            nppCommandId(46301) == CmdUdlCollection,"original template and directory menu IDs are distinct");
        app.onCommand(CmdDefaultCustomLanguage);
        host.text("template // comment \"text\""); host.sci(SCI_COLOURISE,0,-1);
        require(app.customLanguages().empty() && app.syntaxForDocument(app.activeDocument()).custom &&
            app.syntaxForDocument(app.activeDocument()).custom->keywords.empty() && app.syntaxForDocument(app.activeDocument()).custom->lineComment.empty() &&
            host.sci(SCI_GETSTYLEAT,9) == 0,"default UDL command selects empty ephemeral rules without opening a picker");
        CustomLanguagesPanel dialog(host.parent,app);
        auto *name = dialog.FindWindowByName("udl_field_0",&dialog);
        auto *extensions = dialog.FindWindowByName("udl_field_1",&dialog);
        auto *keywords = dynamic_cast<wxTextCtrl *>(dialog.FindWindowByName("udl_field_2",&dialog));
        require(name && !name->IsEnabled() && extensions && !extensions->IsEnabled() && keywords,
            "template editor exposes locked identity fields and an editable keyword list");
        keywords->SetValue("template");
        require(dialog.flush() && app.customLanguages().empty(),
            "actual UDL panel edits its first template without persisting a fake example language");
        host.sci(SCI_COLOURISE,0,-1);
        require(host.sci(SCI_GETSTYLEAT,0) == 2,"edited template immediately updates the selected ordinary document");
        const auto file = (temp/"udl-template.txt").u8string(); std::string error;
        require(writeFileAtomic(file,"template // comment",error),"write paged template fixture");
        DiskEditorFrame paged(host.parent,file,(temp/"udl-template-cache").u8string(),false,false,0,1,&app);
        paged.Show(); awaitDiskEditorFrame(paged);
        require(paged.dispatchCommand(CmdDefaultCustomLanguage),"paged template menu command dispatches");
        awaitDiskEditorFrame(paged);
        require(paged.editor()->send(SCI_GETSTYLEAT,0) == 2,"paged template uses current ephemeral rules");
        auto changed = app.customLanguageTemplate(); changed.keywords = "comment";
        require(app.setCustomLanguageTemplate(changed),"update active template again");
        paged.refreshAppearance(); awaitDiskEditorFrame(paged);
        require(paged.editor()->send(SCI_GETSTYLEAT,0) == 0 && paged.editor()->send(SCI_GETSTYLEAT,12) == 2,
            "paged language refresh follows template changes instead of retaining stale custom rules");
        host.savePath = (temp/"udl-template-session.nss").u8string(); host.openPath = host.savePath;
        app.onCommand(CmdSaveSession);
        app.onCommand(CmdNew); app.onCommand(CmdLoadSession);
        require(app.syntaxForDocument(app.activeDocument()).custom &&
            app.syntaxForDocument(app.activeDocument()).custom->keywords == "comment" && app.customLanguages().empty(),
            "ordinary session restores template selection without adding it to the installed library");
    }
    {
        const auto state = temp/"ephemeral-udl-state"; std::filesystem::create_directories(state);
        {
            TestHost host; host.configPath = state.u8string(); App app(host); host.observer = &app; app.start();
            auto draft = app.customLanguageTemplate(); draft.keywords = "ephemeral";
            require(app.setCustomLanguageTemplate(draft),"set unsaved default UDL template");
            app.onCommand(CmdDefaultCustomLanguage); host.text("ephemeral"); app.checkpoint();
        }
        {
            TestHost host; host.configPath = state.u8string(); App app(host); host.observer = &app; app.start();
            require(app.customLanguages().empty() && app.syntaxForDocument(app.activeDocument()).custom &&
                app.syntaxForDocument(app.activeDocument()).custom->keywords.empty(),
                "application restart resets the draft without losing document template selection");
        }
    }
    const auto path = (temp/"advanced-udl.xml").u8string();
    std::string error;
    const std::string xml = R"xml(<NotepadPlus><UserLang name="Advanced DSL" ext="adv" udlVersion="2.1">
      <Settings><Global caseIgnored="yes" forcePureLC="2" allowFoldOfComments="no" foldCompact="yes" decimalSeparator="0"/>
        <Prefix Keywords1="yes"/></Settings><KeywordLists>
      <Keywords name="Keywords1">pre</Keywords><Keywords name="Keywords8">LAST</Keywords>
      <Keywords name="Operators1">+ == ;</Keywords><Keywords name="Operators2">AND</Keywords>
      <Keywords name="Folders in code1 open">{</Keywords><Keywords name="Folders in code1 close">}</Keywords>
      <Keywords name="Folders in code2 open">BEGIN2</Keywords><Keywords name="Folders in code2 middle">ELSE2</Keywords>
      <Keywords name="Folders in code2 close">END2</Keywords>
      <Keywords name="Folders in comment open">#region</Keywords><Keywords name="Folders in comment close">#endregion</Keywords>
      <Keywords name="Numbers, prefix1">$</Keywords><Keywords name="Numbers, prefix2">0x</Keywords>
      <Keywords name="Numbers, extras1">A B C D E F</Keywords><Keywords name="Numbers, extras2">A B C D F</Keywords>
      <Keywords name="Numbers, suffix1">h</Keywords><Keywords name="Numbers, suffix2">UL</Keywords><Keywords name="Numbers, range">..</Keywords>
      <Keywords name="Comments">00// 00# 01\ 02 03/* 03&lt;!-- 04*/ 04--&gt;</Keywords>
      <Keywords name="Delimiters">00' 00&quot; 01\ 01\ 02' 02&quot; 03[[ 04\ 05]] 06@ 07 08((END EOL)) 09 10 11 12 13 14 15 16 17 18 19 20 21 22 23</Keywords>
      </KeywordLists><Styles>
      <WordsStyle name="DEFAULT" fgColor="223344" fontName="Courier" fontSize="13"/>
      <WordsStyle name="COMMENTS" fgColor="123456" bgColor="f0f1f2" fontStyle="1"/>
      <WordsStyle name="LINE COMMENTS" fgColor="654321" fontStyle="4" nesting="0"/>
      <WordsStyle name="KEYWORDS1" fgColor="aa0011" fontName="Courier" fontSize="14" fontStyle="7"/>
      <WordsStyle name="DELIMITERS2" fgColor="abcdef" nesting="67109889"/>
      <WordsStyle name="FOLDER IN CODE1" fgColor="001122"/>
      <WordsStyle name="FOLDER IN CODE2" fgColor="223344"/>
      <WordsStyle name="FOLDER IN COMMENT" fgColor="445566"/>
      </Styles></UserLang></NotepadPlus>)xml";
    require(writeFileAtomic(path,xml,error),"write independent advanced UDL fixture");
    std::vector<CustomLanguage> loaded;
    require(importUdlXml(path,loaded,error) && loaded.size() == 1,"advanced UDL imports without dropping rules");
    auto l = loaded[0];
    require(l.keywordPrefixes[0] && l.pureLineComment == 2 && l.lineContinue == "\\" &&
        l.blockOpen == "/* <!--" && l.delimiters[0].open == "' \"" && l.delimiters[2].close == "((END EOL))" &&
        l.nesting[13] == 67109889 && l.fonts[2] == "Courier" && l.underline[2] && l.fontSizes[2] == 14,
        "UDL retains paired alternatives prefixes continuation nesting and fonts");
    TestHost h; App a(h); h.observer = &a; a.start();
    require(a.setCustomLanguages({l}) && a.chooseCustomLanguage(l.name),"advanced language selects actual lexer");
    const auto testStyle = [&](const std::string &token,int expected) {
        const auto p = h.text().find(token);
        const auto actual = p == std::string::npos ? -1 : h.sci(SCI_GETSTYLEAT,p);
        require(actual == expected,("advanced UDL style: "+token+" expected "+std::to_string(expected)+" got "+std::to_string(actual)).c_str());
    };
    h.text("PreThing xpreThing LAST AND == =\n"
        "$123 0xFACE ABCDh 12UL 1.25e-3 0xA..0xF $FACE FACE 1.2.3\n"
        "[[outer 'nested' preName 0xA]] LAST\n"
        "@body END LAST\n@body\nLAST\n"
        "/* one --> still\n two */ LAST\n<!-- second */ still --> LAST\n"
        "code // not-comment\n   // continued \\\n preNext\nLAST\n"
        "{\nBEGIN2\nELSE2\nEND2\n}\n"
        "  # #region\n  # body\n  # #endregion\nLAST\n");
    h.sci(SCI_COLOURISE,0,-1);
    for (const auto &t : {"$123","0xFACE","ABCDh","12UL","1.25e-3","0xA..0xF"}) testStyle(t,5);
    for (const auto &t : {"xpreThing","$FACE","FACE 1","1.2.3"}) testStyle(t,0);
    testStyle("PreThing",2); testStyle("LAST",12); testStyle("AND",6); testStyle("==",6);
    testStyle("'nested'",4); testStyle("preName",2); testStyle("outer",13); testStyle("@body",14);
    testStyle("one --> still",1); testStyle("second */ still",1); testStyle("not-comment",0);
    testStyle("continued",20); testStyle("preNext",20); testStyle("#region",23);
    testStyle("BEGIN2",22);
    const auto foldLevel = [&](const std::string &t) { return h.sci(SCI_GETFOLDLEVEL,h.sci(SCI_LINEFROMPOSITION,h.text().find(t))); };
    require((foldLevel("BEGIN2")&SC_FOLDLEVELNUMBERMASK) == SC_FOLDLEVELBASE+1 &&
        (foldLevel("BEGIN2")&SC_FOLDLEVELHEADERFLAG) && (foldLevel("ELSE2")&SC_FOLDLEVELHEADERFLAG) &&
        (foldLevel("#region")&SC_FOLDLEVELHEADERFLAG) &&
        (foldLevel("#endregion")&SC_FOLDLEVELNUMBERMASK) == SC_FOLDLEVELBASE,
        "separate code2 and comment folding groups retain nesting and middle rules");
    require(h.sci(SCI_STYLEGETFORE,1) == 0x563412 && h.sci(SCI_STYLEGETFORE,20) == 0x214365 &&
        h.sci(SCI_STYLEGETUNDERLINE,2) && h.sci(SCI_STYLEGETSIZE,2) == 14 &&
        h.sci(SCI_STYLEGETBOLD,2) && h.sci(SCI_STYLEGETITALIC,2),"independent real UDL styles and fonts apply");
    char font[128]{}; h.sci(SCI_STYLEGETFONT,2,reinterpret_cast<intptr_t>(font));
    require(std::string(font) == "Courier","UDL actual font family applies");
    h.sci(SCI_STYLEGETFONT,12,reinterpret_cast<intptr_t>(font));
    char defaultFont[128]{}; h.sci(SCI_STYLEGETFONT,STYLE_DEFAULT,reinterpret_cast<intptr_t>(defaultFont));
    require(std::string(font) == defaultFont && h.sci(SCI_STYLEGETSIZE,12) == h.sci(SCI_STYLEGETSIZE,STYLE_DEFAULT) &&
        h.sci(SCI_STYLEGETFORE,12) == h.sci(SCI_STYLEGETFORE,STYLE_DEFAULT) && !h.sci(SCI_STYLEGETITALIC,12),
        "omitted UDL styles retain the global default without inheriting style zero");
    const auto close = h.text().find("]]");
    h.sci(SCI_SETTARGETRANGE,close,close+2); h.sci(SCI_REPLACETARGET,0,reinterpret_cast<intptr_t>(""));
    h.sci(SCI_COLOURISE,close,close+1);
    testStyle("not-comment",13);
    a.onCommand(CmdUndo); h.sci(SCI_COLOURISE,close,close+1); testStyle("not-comment",0);
    require(h.sci(SCI_GETSTATUS) == SC_STATUS_OK,"incremental nested state has no lexer errors");
    require(exportUdlXml(path,{l},error) && importUdlXml(path,loaded,error) &&
        loaded[0].folders == l.folders && loaded[0].numbers == l.numbers && loaded[0].nesting == l.nesting &&
        loaded[0].fonts == l.fonts && loaded[0].underline == l.underline && loaded[0].delimiters[0].open == l.delimiters[0].open,
        "advanced UDL export reimport preserves semantics");
    const auto native = (temp/"advanced.nsu").u8string();
    require(saveCustomLanguages(native,loaded) && loadCustomLanguages(native,loaded) &&
        loaded[0].keywordPrefixes == l.keywordPrefixes && loaded[0].nesting == l.nesting &&
        loaded[0].fontSizes == l.fontSizes && loaded[0].lineContinue == l.lineContinue,"Languages3 persistent rules and styles");

    l.foldComments = true; l.folders = {}; l.foldOpen.clear(); l.foldClose.clear();
    require(a.setCustomLanguages({l}),"configure automatic comment folding");
    h.text("/* block\n body\n*/\n// one\n// two\nLAST\n"); h.sci(SCI_COLOURISE,0,-1);
    require((h.sci(SCI_GETFOLDLEVEL,0)&SC_FOLDLEVELHEADERFLAG) &&
        (h.sci(SCI_GETFOLDLEVEL,1)&SC_FOLDLEVELNUMBERMASK) == SC_FOLDLEVELBASE+1 &&
        (h.sci(SCI_GETFOLDLEVEL,2)&SC_FOLDLEVELNUMBERMASK) == SC_FOLDLEVELBASE &&
        (h.sci(SCI_GETFOLDLEVEL,3)&SC_FOLDLEVELHEADERFLAG) &&
        (h.sci(SCI_GETFOLDLEVEL,4)&SC_FOLDLEVELNUMBERMASK) == SC_FOLDLEVELBASE+1 &&
        (h.sci(SCI_GETFOLDLEVEL,5)&SC_FOLDLEVELNUMBERMASK) == SC_FOLDLEVELBASE,"automatic block and line comment folding balances");
    const auto second = h.text().find("// two");
    h.sci(SCI_SETTARGETRANGE,second,second+2); h.sci(SCI_REPLACETARGET,0,reinterpret_cast<intptr_t>(""));
    h.sci(SCI_COLOURISE,second,second+1);
    require(!(h.sci(SCI_GETFOLDLEVEL,3)&SC_FOLDLEVELHEADERFLAG),"editing following line removes previous comment fold header");
    UdlRulesDialog dialog(h.parent,l);
    require(dialog.GetSizer() && dialog.FindWindow("数字前缀 2（允许额外字符 1）") &&
        dialog.FindWindow("分隔符 8 结束"),"advanced rules expose real editable numeric and delimiter controls");
    auto invalid = l; invalid.nesting[4] = 0x8000000;
    require(!validateCustomLanguages({invalid}),"unknown UDL nesting bits rejected");
    l.foldComments = false; l.extraKeywords[0] = "\"long phrase\" 'same line'";
    l.extraKeywords[1] = "\"call with\""; l.keywordPrefixes[3] = true;
    require(a.setCustomLanguages({l}),"configure UDL multipart keywords");
    h.text("long \t\r\n phrase\nsame\t line\nsame\nline\ncall with argument\ncall withy\n");
    h.sci(SCI_COLOURISE,0,-1);
    testStyle("long",7); testStyle("phrase",7); testStyle("same\t",7);
    testStyle("same\n",0); testStyle("argument",8); testStyle("withy",0);
    const auto phrase = h.text().find("phrase");
    h.sci(SCI_SETTARGETRANGE,phrase,phrase+6); h.sci(SCI_REPLACETARGET,9,reinterpret_cast<intptr_t>("different"));
    h.sci(SCI_COLOURISE,phrase,phrase+1); testStyle("long",0); testStyle("different",0);
    a.onCommand(CmdUndo); h.sci(SCI_COLOURISE,phrase,phrase+1); testStyle("long",7); testStyle("phrase",7);
    require(exportUdlXml(path,{l},error) && importUdlXml(path,loaded,error) && loaded[0].extraKeywords == l.extraKeywords,
        "UDL quoted multipart rules round trip unchanged");
    {
        const std::string distant = "long\n"+std::string(150000,' ')+"\nphrase\n";
        h.text(distant.c_str()); h.sci(SCI_COLOURISE,0,-1);
        testStyle("long",7); testStyle("phrase",7);
        const auto position = distant.find("phrase");
        h.sci(SCI_SETTARGETRANGE,position,position+6); h.sci(SCI_REPLACETARGET,6,reinterpret_cast<intptr_t>("broken"));
        h.sci(SCI_COLOURISE,position,position+1); testStyle("long",0); testStyle("broken",0);
        h.sci(SCI_SETTARGETRANGE,position,position+6); h.sci(SCI_REPLACETARGET,6,reinterpret_cast<intptr_t>("phrase"));
        h.sci(SCI_COLOURISE,position,position+1); testStyle("long",7); testStyle("phrase",7);
        // Failed lookahead is also a dependency: changes beyond the old 64 KiB
        // boundary must turn an earlier unmatched first word into a keyword.
        h.text(("long\n"+std::string(150000,' ')+"\nbroken\n").c_str()); h.sci(SCI_COLOURISE,0,-1);
        h.sci(SCI_SETTARGETRANGE,position,position+6); h.sci(SCI_REPLACETARGET,6,reinterpret_cast<intptr_t>("phrase"));
        h.sci(SCI_COLOURISE,position,position+1); testStyle("long",7); testStyle("phrase",7);
    }
    {
        auto unpaired = l;
        unpaired.blockOpen = "/* <!--"; unpaired.blockClose = "*/";
        unpaired.delimiters[0] = {"' @","\\","'"};
        require(validateCustomLanguages({unpaired}) && a.setCustomLanguages({unpaired}),
            "UDL accepts unmatched branch counts using native empty close lists");
        h.text("/* closed */ LAST\n<!-- continues\nLAST"); h.sci(SCI_COLOURISE,0,-1);
        require(h.sci(SCI_GETSTYLEAT,h.text().rfind("LAST")) == 1,"unmatched block branch continues to EOF");
        h.text("'closed' LAST\n@continues\nLAST"); h.sci(SCI_COLOURISE,0,-1);
        require(h.sci(SCI_GETSTYLEAT,h.text().rfind("LAST")) == 4,"unmatched delimiter branch continues to EOF");
        require(exportUdlXml(path,{unpaired},error) && importUdlXml(path,loaded,error) &&
            loaded[0].blockClose == "*/" && loaded[0].delimiters[0].close == "'",
            "unmatched close branches survive original UDL XML round trip");
        unpaired.delimiters[0] = {"<","",">"};
        unpaired.nesting[4] = 1;
        require(a.setCustomLanguages({unpaired}),"configure deep nested UDL");
        h.text((std::string(600,'<')+"text"+std::string(600,'>')+" LAST").c_str());
        h.sci(SCI_SETSTATUS,SC_STATUS_OK); h.sci(SCI_COLOURISE,0,-1);
        require(h.sci(SCI_GETSTATUS) == SC_STATUS_OK && h.sci(SCI_GETSTYLEAT,603) == 4 &&
            h.sci(SCI_GETSTYLEAT,1205) == 12,"UDL nesting above 256 levels closes every original branch");
    }

    // Read old libraries independently of the new writer.
    const auto old = (temp/"old-languages.nsu").u8string();
    const std::string v1 = "NotepadSharpLanguages1\n1\n\"Legacy\" \".legacy\" \"if\" \"\" \"+\" \"//\" \"/*\" \"*/\" \"\\\"'\" 0 -1 32768 16711680 -1 -1 -1 -1\n";
    require(writeFileAtomic(old,v1,error) && loadCustomLanguages(old,loaded) &&
        loaded[0].name == "Legacy" && !loaded[0].separateLineStyle,"original seven-style library remains readable");
    std::ostringstream v2;
    v2 << "NotepadSharpLanguages2\n1\n\"Legacy2\" \".legacy2\" \"if\" \"\" \"+\" \"//\" \"/*\" \"*/\" \"\\\"'\" 0";
    for (int i = 0; i < 20; ++i) v2 << " -1";
    v2 << "\n\"begin\" \"else\" \"end\" \"\" \"\" ";
    for (int i = 0; i < 6; ++i) v2 << "\"\" ";
    for (int i = 0; i < 8; ++i) v2 << "\"\" \"\" \"\" ";
    for (int i = 0; i < 20; ++i) v2 << "-1 ";
    for (int i = 0; i < 40; ++i) v2 << "0 ";
    require(writeFileAtomic(old,v2.str(),error) && loadCustomLanguages(old,loaded) &&
        loaded[0].foldOpen == "begin" && loaded[0].colours[20] == 0x008000,"twenty-style library remains readable");

    {
        // Parameters.cpp converts six delimiter bytes only for an absent UDL
        // version. Prefix migration has a different test and only four groups.
        for (const auto *version : {"","1.0","1.1","2.1"}) {
            const bool modern = std::string(version) == "2.1";
            const std::string encoded = version[0] ? "00&quot; 01 02&quot;" : "&quot;00&quot;00";
            const std::string xml = std::string("<NotepadPlus><UserLang name=\"Versioned\" ext=\"versioned\"")+
                (version[0] ? std::string(" udlVersion=\"")+version+"\"" : "")+
                "><Settings><Prefix words1=\"yes\" words5=\"yes\" Keywords1=\"yes\" Keywords5=\"yes\"/></Settings>"
                "<KeywordLists><Keywords name=\"Words1\">pre</Keywords><Keywords name=\"Keywords5\">fifth</Keywords>"
                "<Keywords name=\"Delimiters\">"+encoded+"</Keywords></KeywordLists><Styles/></UserLang></NotepadPlus>";
            std::vector<CustomLanguage> versioned;
            require(parseUdlXml(xml,versioned,error) && versioned.size() == 1 &&
                versioned[0].delimiters[0].open == "\"" && versioned[0].delimiters[0].close == "\"" &&
                versioned[0].keywordPrefixes[0] && versioned[0].keywordPrefixes[4] == modern,
                "old prefix groups and explicit UDL version delimiter conversion match original independent tests");
            require(a.setCustomLanguages(versioned) && a.chooseCustomLanguage("Versioned"),"versioned UDL selects actual lexer");
            const std::string text = "preTail fifthTail \"inside\"";
            h.text(text.c_str()); h.sci(SCI_COLOURISE,0,-1);
            require(h.sci(SCI_GETSTYLEAT,0) == 2 &&
                h.sci(SCI_GETSTYLEAT,text.find("fifthTail")) == (modern ? 9 : 0) &&
                h.sci(SCI_GETSTYLEAT,text.find("inside")) == 4,
                "versioned delimiter and prefix semantics color actual native editor");
            const auto label = version[0] ? std::string(version) : "unversioned";
            const auto source = temp/("udl-"+label+".versioned");
            require(writeFileAtomic(source.u8string(),text,error),"write versioned paged UDL fixture");
            DiskEditorFrame frame(h.parent,source.u8string(),(temp/("udl-version-cache-"+label)).u8string(),
                false,false,0,1,&a);
            frame.Show(); awaitDiskEditorFrame(frame);
            require(frame.editor()->send(SCI_GETSTYLEAT,0) == 2 &&
                frame.editor()->send(SCI_GETSTYLEAT,text.find("fifthTail")) == (modern ? 9 : 0) &&
                frame.editor()->send(SCI_GETSTYLEAT,text.find("inside")) == 4 &&
                frame.sessionState().syntax.custom &&
                frame.sessionState().syntax.custom->keywordPrefixes[4] == modern,
                "versioned import applies identical delimiter and prefix rules to actual paged editor and session");
            std::string exported; std::vector<CustomLanguage> reopened;
            require(serializeUdlXml(versioned,exported,error) && parseUdlXml(exported,reopened,error) &&
                reopened[0].keywordPrefixes == versioned[0].keywordPrefixes &&
                reopened[0].delimiters[0].open == versioned[0].delimiters[0].open,
                "old version import survives canonical modern XML roundtrip");
        }
    }
    const std::string legacy = R"xml(<NotepadPlus><UserLang name="Old XML" ext="oldxml">
      <Settings><Global caseIgnored="yes"/><Prefix words1="yes" words4="yes"/></Settings>
      <KeywordLists><Keywords name="Words1">pre</Keywords><Keywords name="Words4">LAST</Keywords>
        <Keywords name="Folder+">{</Keywords><Keywords name="Folder-">}</Keywords>
        <Keywords name="Operators">+ =</Keywords><Keywords name="Comment">0// 0# 1/* 2*/</Keywords>
        <Keywords name="Delimiters">&quot;'0&quot;'0</Keywords></KeywordLists>
      <Styles><WordsStyle name="KEYWORD1" fgColor="123456" fontName="Menlo" fontSize="17" fontStyle="7"/>
        <WordsStyle name="COMMENT LINE" fgColor="654321"/><WordsStyle name="DELIMINER2" fgColor="abcdef"/>
        <WordsStyle name="FOLDEROPEN" fgColor="112233"/><WordsStyle name="FOLDERCLOSE" fgColor="445566"/>
      </Styles></UserLang></NotepadPlus>)xml";
    require(writeFileAtomic(path,legacy,error) && importUdlXml(path,loaded,error) &&
        loaded[0].keywordPrefixes[0] && loaded[0].keywordPrefixes[3] &&
        loaded[0].lineComments == "// #" && loaded[0].blockOpen == "/*" &&
        loaded[0].delimiters[0].open == "\"" && loaded[0].delimiters[1].close == "'" &&
        loaded[0].colours[21] == 0x665544,"pre-2.0 fields and original legacy style aliases convert");
    const auto oldXmlLanguage = loaded[0];
    require(a.setCustomLanguages(loaded) && a.chooseCustomLanguage("Old XML"),"legacy XML selects real lexer");
    const std::string legacyText = "preThing LAST { 'quoted' // comment\n/* block */ }\n";
    h.text(legacyText.c_str()); h.sci(SCI_COLOURISE,0,-1);
    require(h.sci(SCI_GETSTYLEAT,0) == 2 && h.sci(SCI_GETSTYLEAT,legacyText.find("LAST")) == 8 &&
        h.sci(SCI_GETSTYLEAT,legacyText.find("quoted")) == 13 &&
        h.sci(SCI_GETSTYLEAT,legacyText.find("comment")) == 20 &&
        h.sci(SCI_GETSTYLEAT,legacyText.find("block")) == 1 &&
        h.sci(SCI_STYLEGETSIZE,2) == 17 && h.sci(SCI_STYLEGETUNDERLINE,2),
        "converted legacy rules and font fields color actual native text");
    require(exportUdlXml(path,loaded,error) && importUdlXml(path,loaded,error) &&
        loaded[0].delimiters[1].open == oldXmlLanguage.delimiters[1].open &&
        loaded[0].extraKeywords == oldXmlLanguage.extraKeywords,"legacy semantics survive modern XML roundtrip");
    const auto legacyFile = temp/"legacy.oldxml";
    require(writeFileAtomic(legacyFile.u8string(),legacyText,error),"write legacy paged fixture");
    DiskEditorFrame legacyFrame(h.parent,legacyFile.u8string(),(temp/"legacy-paged-cache").u8string(),false,false,0,1,&a);
    legacyFrame.Show(); awaitDiskEditorFrame(legacyFrame);
    require(legacyFrame.editor()->send(SCI_GETSTYLEAT,legacyText.find("quoted")) == 13 &&
        legacyFrame.sessionState().syntax.custom && legacyFrame.sessionState().syntax.custom->name == "Old XML",
        "legacy lexer and identity apply in actual paged editor and session");
    std::vector<CustomLanguage> many(140,oldXmlLanguage);
    for (size_t i = 0;i < many.size();++i) {
        auto &item = many[i]; item.name = "Library "+std::to_string(i); item.extensions = ".library"+std::to_string(i);
        item.keywords = item.keywords2 = std::string(20000,'k'); item.extraKeywords.fill(std::string(20000,'k'));
    }
    ResourceLimits small; small.udlLibraryMiB = 1;
    require(validateCustomLanguages(many) && !validateCustomLanguages(many,small),
        "language count above 64 uses total memory budget");
    require(saveCustomLanguages(native,many) && std::filesystem::file_size(native) > 20*1024*1024 &&
        loadCustomLanguages(native,loaded) && loaded.size() == many.size(),"native library above 20 MiB persists");
    require(!loadCustomLanguages(native,loaded,small) && loaded.size() == many.size(),"native budget failure preserves current library");
    require(exportUdlXml(path,many,error) && std::filesystem::file_size(path) > 20*1024*1024 &&
        importUdlXml(path,loaded,error) && loaded.size() == many.size(),"original XML library above 20 MiB imports");
    require(!importUdlXml(path,loaded,error,small) && loaded.size() == many.size(),"XML budget failure preserves current library");
    {
        const auto root = temp/"udl-directory", folder = root/"userDefineLangs";
        std::filesystem::create_directories(folder);
        CustomLanguage light; light.name = "Directory Light"; light.extensions = "theme CMakeLists.txt"; light.keywords = "first";
        auto dark = light; dark.name = "Directory Dark"; dark.darkModeTheme = true; dark.keywords = "dark";
        const auto main = (root/"userDefineLang.xml").u8string(), side = (folder/"dark.xml").u8string();
        require(exportUdlXml(main,{light},error) && exportUdlXml(side,{dark},error),"create original UDL directory layout");
        {
            TestHost host; host.configPath = root.u8string(); App app(host); host.observer = &app; app.start();
            require(app.customLanguages().size() == 2 && app.syntaxForPath("CMakeLists.txt").custom->name == light.name,
                "startup reads default and individual original UDL files");
            require(app.chooseCustomLanguage(light.name),"select original directory language");
            host.text("first"); app.checkpoint();
            const auto automatic = app.syntaxForPath("a.theme").custom;
            const auto explicitVariant = app.syntaxForPath("a.theme",-1,dark.name).custom;
            require(automatic && automatic->name == light.name && explicitVariant && explicitVariant->name == dark.name,
                "automatic UDL uses the light variant while explicit legacy language choices still work");
            auto next = app.customLanguages();
            next[1].name = "Renamed Dark"; next[1].keywords = "updated";
            CustomLanguage created; created.name = "Created"; created.extensions = "created"; next.push_back(created);
            require(app.setCustomLanguages(next),"save edited and newly created original languages");
            std::vector<CustomLanguage> read;
            require(importUdlXml(side,read,error) && read.size() == 1 && read[0].name == "Renamed Dark" &&
                read[0].darkModeTheme && read[0].keywords == "updated","renamed directory language writes back to its own source");
            require(importUdlXml(main,read,error) && read.size() == 2 && read[1].name == "Created",
                "new language writes to shared default XML");
            std::string before;
            require(readFileBounded(main,1024*1024,before,error),"capture unaffected XML");
            auto external = next[1]; external.keywords = "external";
            require(exportUdlXml(side,{external},error),"simulate external UDL edit");
            require(!app.setCustomLanguages(next) && host.lastAlert.find("外部修改") != std::string::npos,
                "external directory edit rejects stale save with explicit explanation");
            std::string after;
            require(readFileBounded(main,1024*1024,after,error) && after == before,
                "stale multi-file save leaves earlier source untouched");
            require(app.reloadCustomLanguages(error) && app.customLanguages().back().keywords == "external",
                "reload incorporates external source without restart");
            auto remaining = app.customLanguages();
            remaining.erase(std::remove_if(remaining.begin(),remaining.end(),[](const auto &language) {
                return language.name == "Renamed Dark";
            }),remaining.end());
            require(app.setCustomLanguages(remaining) && !std::filesystem::exists(side),
                "deleting last language removes its original XML");
            // Preserve an older embedded session and then change the installed definition.
            PagedSession archived;
            archived.path = (root/"old.theme").u8string(); archived.encoding = "UTF-8"; archived.hasSyntax = true;
            require(writeFileAtomic(archived.path,"first fresh",error),"create paged UDL recovery source");
            archived.syntax = app.syntaxForPath(archived.path,-1,light.name);
            archived.views[0].hex = archived.views[1].hex = false;
            host.paged = {archived};
            app.checkpoint();
        }
        light.keywords = "fresh";
        require(exportUdlXml(main,{light},error),"edit original language after session checkpoint");
        {
            TestHost host; host.configPath = root.u8string(); App app(host); host.observer = &app; app.start();
            require(app.customLanguages().size() == 1 && app.customLanguages()[0].keywords == "fresh",
                "automatic session cannot overwrite XML changes or resurrect removed languages");
            require(host.restoredPaged.size() == 1 && host.restoredPaged[0].syntax.custom &&
                host.restoredPaged[0].syntax.custom->keywords == "fresh",
                "paged recovery also refreshes embedded UDL rules from the installed XML");
            require(app.setCustomLanguages({}) && !std::filesystem::exists(main),"delete final default definition");
        }
        {
            TestHost host; host.configPath = root.u8string(); App app(host); host.observer = &app; app.start();
            require(app.customLanguages().empty(),"empty library survives restart without stale NSU or session resurrection");
        }
    }
    many.resize(70); for (auto &item : many) { item.keywords = "pre"; item.keywords2.clear(); item.extraKeywords.fill({}); }
    require(a.setCustomLanguages(many) && a.chooseCustomLanguage(many.back().name),"select language beyond old count limit");
    h.text("pre"); h.savePath = (temp/"legacy-library-session.nss").u8string(); h.openPath = h.savePath;
    a.onCommand(CmdSaveSession); require(a.setCustomLanguages({}),"clear language library before portable restore");
    a.onCommand(CmdLoadSession); h.sci(SCI_COLOURISE,0,-1);
    require(a.customLanguages().size() == 70 && h.sci(SCI_GETSTYLEAT,0) == 2,
        "portable ordinary session preserves full library and chosen language beyond 64");
    auto malformed = legacy; malformed.replace(malformed.find("&quot;'0&quot;'0"),15,"abc");
    require(writeFileAtomic(path,malformed,error) && !importUdlXml(path,loaded,error) && loaded.size() == 140,
        "malformed legacy delimiters fail without replacing library");
}
