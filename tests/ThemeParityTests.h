#pragma once

inline void runThemeParityTests(const std::filesystem::path &root) {
    std::fprintf(stderr,"[theme-parity] independent dialects, inheritance and keywords\n");
    std::string error;
    const auto path = (root/"dialect-theme.xml").u8string();
    std::string xml = R"xml(<NotepadPlus><LexerStyles>)xml";
    const std::vector<std::string> languages = {"cpp","c","java","cs","javascript.js","typescript"};
    for (size_t n = 0;n < languages.size();++n) {
        xml += "<LexerType name=\""+languages[n]+"\"><WordsStyle name=\"KEYWORD\" styleID=\"5\" fgColor=\"12345"+
            std::to_string(n)+"\" bgColor=\"010203\" colorStyle=\"1\" fontStyle=\"7\" fontName=\"Menlo\" fontSize=\"19\" "+
            "keywordClass=\"instre1\">customWord"+std::to_string(n)+"</WordsStyle>"+
            "<WordsStyle name=\"STRING\" styleID=\"6\" fgColor=\"FFFFFF\" bgColor=\"000000\" colorStyle=\"0\"/>"+
            "<WordsStyle name=\"USER KEYWORDS\" styleID=\"128\" fgColor=\"AABBCC\" keywordClass=\"substyle1\">userWord"+
            std::to_string(n)+"</WordsStyle></LexerType>";
    }
    xml += R"xml(</LexerStyles><GlobalStyles>
        <WidgetStyle name="Default Style" styleID="32" fgColor="102030" bgColor="E0E1E2" fontStyle="2" fontSize="15" fontName="Menlo"/>
        <WidgetStyle name="Line number margin" styleID="33" fgColor="404040" fontName="Menlo" fontSize="13" fontStyle="4"/>
        <WidgetStyle name="Mark Style 1" styleID="25" bgColor="112233"/>
        <WidgetStyle name="Mark Style 2" styleID="24" bgColor="445566"/>
        <WidgetStyle name="Find Mark Style" styleID="31" bgColor="A1B2C3"/>
        <WidgetStyle name="Incremental highlight all" styleID="28" bgColor="778899"/>
        <WidgetStyle name="Current line background colour" styleID="0" bgColor="EEEEEE"/>
        <WidgetStyle name="Caret colour" styleID="0" fgColor="123456"/>
        </GlobalStyles></NotepadPlus>)xml";
    require(writeFileAtomic(path,xml,error),"write dialect theme fixture");
    TestHost host; App app(host); host.observer = &app; app.start();
    auto settings = app.settings();
    require(importTheme(path,settings,error) && settings.styles.size() == languages.size()*3+8,
        "import preserves every dialect and distinct widgets sharing styleID0");
    require(app.setSettings(settings),"apply dialect theme");
    const std::vector<std::string> extensions = {"cpp","c","java","cs","js","ts"};
    wxFrame parent(nullptr,wxID_ANY,"Theme parity"); parent.SetClientSize(1000,730); parent.Show();
    {
        const auto substylePath = (root/"substyle-theme.xml").u8string();
        const std::string substyleXml = R"xml(<NotepadPlus><LexerStyles>
          <LexerType name="lua"><WordsStyle styleID="128" fgColor="102030" keywordClass="substyle1">luacustom</WordsStyle></LexerType>
          <LexerType name="gdscript"><WordsStyle styleID="128" fgColor="102030" keywordClass="substyle1">gdcustom</WordsStyle></LexerType>
          <LexerType name="python"><WordsStyle styleID="128" fgColor="102030" keywordClass="substyle1">pycustom</WordsStyle></LexerType>
          <LexerType name="bash">
            <WordsStyle styleID="128" fgColor="102030" keywordClass="substyle1">shellcustom</WordsStyle>
            <WordsStyle styleID="132" fgColor="405060" keywordClass="substyle5">myvar</WordsStyle></LexerType>
          <LexerType name="xml"><WordsStyle styleID="199" fgColor="102030" keywordClass="substyle8">customattr</WordsStyle></LexerType>
          <LexerType name="html">
            <WordsStyle styleID="192" fgColor="102030" keywordClass="substyle1">customtag</WordsStyle>
            <WordsStyle styleID="196" fgColor="405060" keywordClass="substyle5">customattr</WordsStyle></LexerType>
          <LexerType name="javascript">
            <WordsStyle styleID="47" fgColor="112233" keywordClass="instre1">embeddedkeyword</WordsStyle>
            <WordsStyle styleID="200" fgColor="102030" keywordClass="substyle1">jscustom</WordsStyle></LexerType>
          <LexerType name="php">
            <WordsStyle styleID="121" fgColor="445566" keywordClass="instre1">phpkeyword</WordsStyle>
            <WordsStyle styleID="208" fgColor="102030" keywordClass="substyle1">phpcustom</WordsStyle></LexerType>
          <LexerType name="asp"><WordsStyle styleID="216" fgColor="102030" keywordClass="substyle1">aspCustom</WordsStyle></LexerType>
          </LexerStyles><GlobalStyles/></NotepadPlus>)xml";
        auto substyleSettings = settings;
        require(writeFileAtomic(substylePath,substyleXml,error) && importTheme(substylePath,substyleSettings,error) &&
            app.setSettings(substyleSettings),"import original multi-base and embedded substyles");
        struct Sample { const char *extension,*text; std::vector<std::pair<std::string,int>> tokens; };
        const std::vector<Sample> samples{
            {"lua","luacustom()\n",{{"luacustom",128}}},
            {"gd","gdcustom()\n",{{"gdcustom",128}}},
            {"py","pycustom()\n",{{"pycustom",128}}},
            {"sh","shellcustom $myvar\n",{{"shellcustom",128},{"$myvar",132}}},
            {"xml","<customtag customattr=\"value\"/>\n",{{"customattr",199}}},
            {"html","<customtag customattr=\"value\"></customtag><script>jscustom(); embeddedkeyword;</script>"
                "<?php phpcustom(); phpkeyword; ?><% aspCustom %>\n",
                {{"customtag",192},{"customattr",196},{"jscustom",200},{"embeddedkeyword",47},
                 {"phpcustom",208},{"phpkeyword",121},{"aspCustom",216}}},
            {"php","<customtag customattr=\"value\"><?php phpcustom(); phpkeyword; ?></customtag>\n",
                {{"customtag",192},{"customattr",196},{"phpcustom",208},{"phpkeyword",121}}},
        };
        for (const auto &sample : samples) {
            const auto file = root/("substyles."+std::string(sample.extension));
            require(writeFileAtomic(file.u8string(),sample.text,error),"write substyle sample");
            app.openPath(file.u8string()); host.sci(SCI_COLOURISE,0,-1);
            DiskEditorFrame frame(&parent,file.u8string(),(root/"substyle-paged-cache").u8string(),false,false,0,1,&app);
            frame.Show(); awaitDiskEditorFrame(frame);
            for (const auto &[token,expected] : sample.tokens) {
                const auto position = std::string(sample.text).find(token);
                const auto ordinary = host.sci(SCI_GETSTYLEAT,position)&255;
                const auto paged = frame.editor()->send(SCI_GETSTYLEAT,position)&255;
                std::fprintf(stderr,"[substyles] %s %s expected=%d ordinary=%ld paged=%ld\n",
                    sample.extension,token.c_str(),expected,long(ordinary),long(paged));
                require(ordinary == expected && paged == expected,"ordinary and paged original substyle tokenization");
                const auto color = expected == 132 || expected == 196 ? 0x605040 :
                    expected == 47 ? 0x332211 : expected == 121 ? 0x665544 : 0x302010;
                require(host.sci(SCI_STYLEGETFORE,expected) == color &&
                    frame.editor()->send(SCI_STYLEGETFORE,expected) == color,"embedded and substyle colors apply in both editors");
            }
            if (std::string(sample.extension) == "html") {
                auto cleared = substyleSettings;
                for (auto &style : cleared.styles) style.keywords.clear();
                require(app.setSettings(cleared),"clear embedded style keyword lists");
                frame.refreshAppearance(); awaitDiskEditorFrame(frame);
                const auto position = std::string(sample.text).find("jscustom");
                require((host.sci(SCI_GETSTYLEAT,position)&255) != 200 &&
                    (frame.editor()->send(SCI_GETSTYLEAT,position)&255) != 200,"live theme update removes old embedded substyle identifiers");
                auto sparse = substyleSettings;
                sparse.styles.erase(std::remove_if(sparse.styles.begin(),sparse.styles.end(),
                    [](const auto &style) { return style.language != "php"; }),sparse.styles.end());
                require(app.setSettings(sparse),"apply theme containing only embedded PHP");
                frame.refreshAppearance(); awaitDiskEditorFrame(frame);
                const auto php = std::string(sample.text).find("phpcustom");
                require((host.sci(SCI_GETSTYLEAT,php)&255) == 208 &&
                    (frame.editor()->send(SCI_GETSTYLEAT,php)&255) == 208,"empty preceding groups do not shift PHP substyle IDs");
                require(app.setSettings(substyleSettings),"restore embedded theme");
            }
        }
        require(app.setSettings(settings),"restore dialect theme after substyles");
    }
    for (size_t n = 0;n < languages.size();++n) {
        const auto file = root/("theme-language."+extensions[n]);
        const auto input = "customWord"+std::to_string(n)+" userWord"+std::to_string(n)+" \"string\"\n";
        require(writeFileAtomic(file.u8string(),input,error),"write dialect syntax file");
        app.openPath(file.u8string()); host.sci(SCI_COLOURISE,0,-1);
        require(host.sci(SCI_STYLEGETFORE,5) == 0x503412+int(n)*0x10000 &&
            host.sci(SCI_STYLEGETSIZE,5) == 19 && host.sci(SCI_STYLEGETBOLD,5) &&
            host.sci(SCI_STYLEGETITALIC,5) && host.sci(SCI_STYLEGETUNDERLINE,5),
            "each dialect has independent color, font size and all font-style bits");
        require(host.sci(SCI_STYLEGETBACK,5) == 0xE2E1E0 && host.sci(SCI_STYLEGETSIZE,6) == 15 &&
            host.sci(SCI_STYLEGETITALIC,6),"colorStyle and missing fontStyle inherit defaults");
        require(host.sci(SCI_GETSTYLEAT,0) == 5 &&
            (host.sci(SCI_GETSTYLEAT,input.find("userWord"))&255) == 128,"original keyword and substyle classes affect tokenization");
        require(host.sci(SCI_STYLEGETSIZE,33) == 13 && host.sci(SCI_STYLEGETUNDERLINE,33),"margin font fields apply");
        host.sci(SCI_SETSEL,0,input.find(' ')); app.onCommand(CmdMarkGroup1);
        require(host.sci(SCI_INDICGETFORE,25) == 0x332211,"ordinary mark action retains imported group color");
        DiskEditorFrame frame(&parent,file.u8string(),(root/"theme-paged-cache").u8string(),false,false,0,1,&app);
        frame.Show(); awaitDiskEditorFrame(frame);
        require(frame.syntaxCurrent() && frame.editor()->send(SCI_GETSTYLEAT,0) == 5 &&
            (frame.editor()->send(SCI_GETSTYLEAT,input.find("userWord"))&255) == 128 &&
            frame.editor()->send(SCI_STYLEGETFORE,5) == host.sci(SCI_STYLEGETFORE,5) &&
            frame.editor()->send(SCI_STYLEGETUNDERLINE,5) && frame.editor()->send(SCI_STYLEGETSIZE,5) == 19,
            "disk syntax and actual paged rendering use identical dialect fields and substyles");
        frame.setSelection(0,input.find(' ')); awaitDiskEditorFrame(frame);
        frame.dispatchCommand(CmdMarkGroup1); awaitDiskEditorFrame(frame);
        require(frame.editor()->send(SCI_INDICGETFORE,25) == 0x332211,"paged projection retains imported mark color");
        const auto session = frame.sessionState();
        require(session.hasSyntax && syntaxThemeLanguage(session.syntax.properties,session.syntax.lexer) == languages[n],
            "paged session preserves theme identity");
    }
    const auto native = (root/"theme-full-roundtrip.xml").u8string(), state = (root/"theme-settings.nsp").u8string();
    EditorSettings restored;
    require(exportTheme(native,settings,error) && importTheme(native,restored,error) &&
        restored.styles.size() == settings.styles.size(),"complete native XML theme roundtrip");
    require(saveSettings(state,settings) && loadSettings(state,restored) &&
        restored.styles[8].fontName == settings.styles[8].fontName &&
        restored.styles[8].keywords == settings.styles[8].keywords &&
        restored.styles[8].language == settings.styles[8].language &&
        restored.styles[8].inheritFontStyle == settings.styles[8].inheritFontStyle,
        "settings preserve every style field");
    const auto base = app.syntaxForPath("file.java");
    settings.styles.erase(std::remove_if(settings.styles.begin(),settings.styles.end(),[](const auto &s) {
        return s.language == "java"; }),settings.styles.end());
    require(app.setSettings(settings) && app.themedSyntax(base).keywords[0].find("customWord2") == std::string::npos,
        "changing themes removes prior appended keywords");
    {
        const auto file = root/"theme-hex.cpp";
        require(writeFileAtomic(file.u8string(),"hexKeyword\n",error),"write hex theme fixture");
        DiskEditorFrame hexFrame(&parent,file.u8string(),(root/"theme-hex-cache").u8string(),true,false,0,1,&app);
        hexFrame.Show(); awaitDiskEditorFrame(hexFrame);
        auto changed = settings;
        const auto cppStyle = std::find_if(changed.styles.begin(),changed.styles.end(),[](const auto &style) {
            return style.language == "cpp" && style.style == 5;
        });
        require(cppStyle != changed.styles.end(),"fixture contains independent C++ keyword style");
        cppStyle->keywords = "hexKeyword";
        require(app.setSettings(changed),"change keywords while paged editor uses hexadecimal view");
        hexFrame.refreshAppearance(); awaitDiskEditorFrame(hexFrame);
        require(hexFrame.sessionState().syntax.keywords[0].find("hexKeyword") != std::string::npos,
            "hex view preserves newest syntax configuration for subsequent text view");
        auto *mode = static_cast<wxChoice *>(nullptr);
        for (auto *child : hexFrame.GetChildren()) if (auto *choice = dynamic_cast<wxChoice *>(child))
            if (choice->GetCount() == 2 && choice->GetString(0).StartsWith("文本")) mode = choice;
        require(mode != nullptr,"paged mode has real graphical switch");
        mode->SetSelection(0); wxCommandEvent event(wxEVT_CHOICE,mode->GetId());
        event.SetInt(0); mode->GetEventHandler()->ProcessEvent(event); awaitDiskEditorFrame(hexFrame);
        require(hexFrame.editor()->send(SCI_GETSTYLEAT,0) == 5,"text view analyzes latest theme keywords after leaving hex");
        require(app.setSettings(settings),"restore theme test settings");
    }
    std::fprintf(stderr,"[theme-parity] resources and graphical controls\n");
    EditorSettings expanded;
    for (int n = 0;n < 5000;++n) {
        LanguageStyle style{"cpp",5,0x123456,-1,false,false}; style.language = "dialect-"+std::to_string(n);
        style.keywords = std::string(400,'k'); expanded.styles.push_back(std::move(style));
    }
    require(validateSettings(expanded) && exportTheme(native,expanded,error) &&
        std::filesystem::file_size(native) > 2*1024*1024 && importTheme(native,restored,error) &&
        restored.styles.size() == 5002,"more than 4096 styles and 2MiB import successfully");
    restored.resources.themeMiB = 1;
    const auto retained = restored.styles.size();
    require(!importTheme(native,restored,error) && restored.styles.size() == retained,"theme budget rejection preserves settings");
    expanded.resources.themeMiB = 8;
    require(saveSettings(state,expanded) && loadSettings(state,restored) && restored.styles.size() == 5000,
        "large style sets persist with configured budgets");
    SettingsDialog dialog(&parent,settings,{});
    std::set<wxString> labels;
    std::function<void(wxWindow *)> collect = [&](wxWindow *window) {
        if (auto *label = dynamic_cast<wxStaticText *>(window)) labels.insert(label->GetLabel());
        for (auto *child : window->GetChildren()) collect(child);
    };
    collect(&dialog);
    require(labels.count("字体（留空继承）") && labels.count("字号（0 继承）") && labels.count("附加关键字") &&
        labels.count("字形继承"),"graphical style editor exposes imported fields");
}
