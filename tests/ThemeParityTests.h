#pragma once

inline void runThemeParityTests(const std::filesystem::path &root) {
    std::fprintf(stderr,"[theme-parity] independent dialects, inheritance and keywords\n");
    std::string error;
    TestHost host; App app(host); host.observer = &app; app.start();
    auto settings = app.settings();
    settings.fontSize = 15; settings.italic = true;
    const auto syntaxStyle = [](const std::string &language,int id,int foreground,int group,const std::string &words) {
        LanguageStyle style{themeLexerForLanguage(language),id,foreground};
        style.language = language; style.keywordClass = group; style.keywords = words;
        style.inheritFontStyle = true;
        return style;
    };
    const std::vector<std::string> languages = {"cpp","c","java","cs","javascript.js","typescript"};
    for (size_t n = 0;n < languages.size();++n) {
        auto keyword = syntaxStyle(languages[n],5,0x503412+int(n)*0x10000,0,"customWord"+std::to_string(n));
        keyword.name = "KEYWORD"; keyword.background = 0x030201; keyword.colorStyle = 1;
        keyword.fontName = "Menlo"; keyword.fontSize = 19; keyword.inheritFontStyle = false;
        keyword.bold = keyword.italic = keyword.underline = true;
        auto string = syntaxStyle(languages[n],6,0xffffff,-1,"");
        string.name = "STRING"; string.background = 0; string.colorStyle = 0;
        auto user = syntaxStyle(languages[n],128,0xccbbaa,9,"userWord"+std::to_string(n));
        user.name = "USER KEYWORDS";
        settings.styles.insert(settings.styles.end(),{keyword,string,user});
    }
    LanguageStyle margin{"*",STYLE_LINENUMBER,0x404040}; margin.name = "Line number margin";
    margin.fontName = "Menlo"; margin.fontSize = 13; margin.underline = true;
    LanguageStyle mark{"*",25,-1,0x332211}; mark.name = "Mark Style 1";
    settings.styles.insert(settings.styles.end(),{margin,mark});
    require(app.setSettings(settings),"apply dialect and indicator styles");
    const std::vector<std::string> extensions = {"cpp","c","java","cs","js","ts"};
    wxFrame parent(nullptr,wxID_ANY,"Language styles"); parent.SetClientSize(1000,730); parent.Show();
    {
        auto substyleSettings = settings;
        substyleSettings.styles = {
            syntaxStyle("lua",128,0x302010,9,"luacustom"),
            syntaxStyle("gdscript",128,0x302010,9,"gdcustom"),
            syntaxStyle("python",128,0x302010,9,"pycustom"),
            syntaxStyle("bash",128,0x302010,9,"shellcustom"),
            syntaxStyle("bash",132,0x605040,13,"myvar"),
            syntaxStyle("xml",199,0x302010,16,"customattr"),
            syntaxStyle("html",192,0x302010,9,"customtag"),
            syntaxStyle("html",196,0x605040,13,"customattr"),
            syntaxStyle("javascript",47,0x332211,0,"embeddedkeyword"),
            syntaxStyle("javascript",200,0x302010,9,"jscustom"),
            syntaxStyle("php",121,0x665544,0,"phpkeyword"),
            syntaxStyle("php",208,0x302010,9,"phpcustom"),
            syntaxStyle("asp",216,0x302010,9,"aspCustom"),
        };
        require(app.setSettings(substyleSettings),"configure multi-base and embedded substyles");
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
                    (frame.editor()->send(SCI_GETSTYLEAT,position)&255) != 200,"live style update removes old embedded substyle identifiers");
                auto sparse = substyleSettings;
                sparse.styles.erase(std::remove_if(sparse.styles.begin(),sparse.styles.end(),
                    [](const auto &style) { return style.language != "php"; }),sparse.styles.end());
                require(app.setSettings(sparse),"apply only embedded PHP styles");
                frame.refreshAppearance(); awaitDiskEditorFrame(frame);
                const auto php = std::string(sample.text).find("phpcustom");
                require((host.sci(SCI_GETSTYLEAT,php)&255) == 208 &&
                    (frame.editor()->send(SCI_GETSTYLEAT,php)&255) == 208,"empty preceding groups do not shift PHP substyle IDs");
                require(app.setSettings(substyleSettings),"restore embedded styles");
            }
        }
        require(app.setSettings(settings),"restore dialect styles after substyles");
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
        require(host.sci(SCI_STYLEGETBACK,5) == host.sci(SCI_STYLEGETBACK,STYLE_DEFAULT) && host.sci(SCI_STYLEGETSIZE,6) == 15 &&
            host.sci(SCI_STYLEGETITALIC,6),"colorStyle and missing fontStyle inherit defaults");
        require(host.sci(SCI_GETSTYLEAT,0) == 5 &&
            (host.sci(SCI_GETSTYLEAT,input.find("userWord"))&255) == 128,"original keyword and substyle classes affect tokenization");
        require(host.sci(SCI_STYLEGETSIZE,33) == 13 && host.sci(SCI_STYLEGETUNDERLINE,33),"margin font fields apply");
        host.sci(SCI_SETSEL,0,input.find(' ')); app.onCommand(CmdMarkGroup1);
        require(host.sci(SCI_INDICGETFORE,25) == 0x332211,"ordinary mark action retains configured group color");
        DiskEditorFrame frame(&parent,file.u8string(),(root/"theme-paged-cache").u8string(),false,false,0,1,&app);
        frame.Show(); awaitDiskEditorFrame(frame);
        require(frame.syntaxCurrent() && frame.editor()->send(SCI_GETSTYLEAT,0) == 5 &&
            (frame.editor()->send(SCI_GETSTYLEAT,input.find("userWord"))&255) == 128 &&
            frame.editor()->send(SCI_STYLEGETFORE,5) == host.sci(SCI_STYLEGETFORE,5) &&
            frame.editor()->send(SCI_STYLEGETUNDERLINE,5) && frame.editor()->send(SCI_STYLEGETSIZE,5) == 19,
            "disk syntax and actual paged rendering use identical dialect fields and substyles");
        frame.setSelection(0,input.find(' ')); awaitDiskEditorFrame(frame);
        frame.dispatchCommand(CmdMarkGroup1); awaitDiskEditorFrame(frame);
        require(frame.editor()->send(SCI_INDICGETFORE,25) == 0x332211,"paged projection retains configured mark color");
        const auto session = frame.sessionState();
        require(session.hasSyntax && syntaxThemeLanguage(session.syntax.properties,session.syntax.lexer) == languages[n],
            "paged session preserves dialect identity");
    }
    const auto state = (root/"style-settings.nsp").u8string();
    EditorSettings restored;
    require(saveSettings(state,settings) && loadSettings(state,restored) &&
        restored.styles.size() == settings.styles.size() &&
        restored.styles[6].fontName == settings.styles[6].fontName &&
        restored.styles[6].keywords == settings.styles[6].keywords &&
        restored.styles[6].language == settings.styles[6].language &&
        restored.styles[6].inheritFontStyle == settings.styles[6].inheritFontStyle &&
        restored.styles[7].inheritFontStyle && restored.styles[7].colorStyle == 0,
        "settings preserve syntax styles and inheritance");
    const auto base = app.syntaxForPath("file.java");
    settings.styles.erase(std::remove_if(settings.styles.begin(),settings.styles.end(),[](const auto &s) {
        return s.language == "java"; }),settings.styles.end());
    require(app.setSettings(settings) && app.themedSyntax(base).keywords[0].find("customWord2") == std::string::npos,
        "removing a language style removes prior appended keywords");
    {
        const auto file = root/"theme-hex.cpp";
        require(writeFileAtomic(file.u8string(),"hexKeyword\n",error),"write hex syntax fixture");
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
        require(hexFrame.editor()->send(SCI_GETSTYLEAT,0) == 5,"text view analyzes latest language keywords after leaving hex");
        require(app.setSettings(settings),"restore language settings");
    }
    std::fprintf(stderr,"[theme-parity] resources and graphical controls\n");
    EditorSettings expanded;
    for (int n = 0;n < 5000;++n) {
        LanguageStyle style{"cpp",5,0x123456,-1,false,false}; style.language = "dialect-"+std::to_string(n);
        style.keywords = std::string(400,'k'); expanded.styles.push_back(std::move(style));
    }
    require(validateSettings(expanded),"more than 4096 styles fit the default style budget");
    expanded.resources.themeMiB = 1;
    require(!validateSettings(expanded),"style budget rejects excessive memory use");
    expanded.resources.themeMiB = 8;
    require(saveSettings(state,expanded) && std::filesystem::file_size(std::filesystem::u8path(state)) > 2*1024*1024 &&
        loadSettings(state,restored) && restored.styles.size() == 5000,
        "large style sets persist with configured budgets");
    LanguageStyle eol{"*",0,0x654321}; eol.name = "EOL custom color";
    settings.styles.insert(settings.styles.begin(),eol);
    SettingsDialog dialog(&parent,settings,{});
    std::set<wxString> labels;
    std::function<void(wxWindow *)> collect = [&](wxWindow *window) {
        if (auto *label = dynamic_cast<wxStaticText *>(window)) labels.insert(label->GetLabel());
        for (auto *child : window->GetChildren()) collect(child);
    };
    collect(&dialog);
    require(labels.count("字体（留空继承）") && labels.count("字号（0 继承）") && labels.count("附加关键字") &&
        labels.count("字形继承"),"graphical style editor exposes language-specific fields");
    require(!labels.count("主题") && !labels.count("主题交换"),"settings do not offer theme controls");
    auto *rows = dynamic_cast<wxListBox *>(dialog.FindWindowByName("language_style_rows",&dialog));
    auto *remove = dynamic_cast<wxButton *>(dialog.FindWindowByName("language_style_remove",&dialog));
    require(rows && remove && rows->GetCount() == settings.styles.size()-3 && rows->GetString(0).StartsWith("cpp"),
        "language list omits character and other editor colours");
    rows->SetSelection(0);
    wxCommandEvent click(wxEVT_BUTTON,remove->GetId()); click.SetEventObject(remove);
    remove->GetEventHandler()->ProcessEvent(click);
    const auto updated = dialog.result();
    require(updated.styles.size()+1 == settings.styles.size() && updated.styles[0].name == eol.name &&
        updated.styles[0].foreground == eol.foreground && updated.styles[1].style == 6,
        "deleting a language style preserves an earlier hidden character colour");
}
