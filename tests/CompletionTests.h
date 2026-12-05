#pragma once
#include "NppCommands.h"
#include "BundledApis.h"

inline void runCompletionTests(const std::filesystem::path &root) {
    std::string error;
    for (const auto &environment : {std::string(),std::string("<Environment/>")}) {
        const auto implicit = "<NotepadPlus><AutoComplete>"+environment+
            "<KeyWord name=\"OriginalCase\" func=\"yes\"><Overload><Param name=\"value\"/></Overload></KeyWord>"
            "</AutoComplete></NotepadPlus>";
        const auto tip = functionCallTip("originalcase(",13,"text",implicit);
        require(tip.text == "OriginalCase(value)","original API XML defaults to case-insensitive names");
    }
    require(bundledApiLanguages().size() == 34,"all pinned original API files are bundled");
    for (const auto &language : bundledApiLanguages()) {
        ApiDefinitions definitions;
        require(parseApiDefinitions(bundledApi(language),definitions,error) && !definitions.keywords.empty(),
            ("bundled original API parses without dropping language: "+language+" "+error).c_str());
    }
    {
        const std::string source = "def remote(first, second):\n    pass\nremote(1, ";
        const auto tip = functionCallTip(source,source.size(),"python","");
        require(tip.text == "remote(first, second)" &&
            tip.text.substr(tip.highlightStart,tip.highlightEnd-tip.highlightStart) == "second",
            "original Python function-list display signature remains usable by ordinary call tips without imported API");
        const std::string unicode = "def 远程(第一, 第二):\n    pass\n远程(1, ";
        const auto unicodeTip = functionCallTip(unicode,unicode.size(),"python","");
        require(unicodeTip.text == "远程(第一, 第二)" &&
            unicodeTip.text.substr(unicodeTip.highlightStart,unicodeTip.highlightEnd-unicodeTip.highlightStart) == "第二",
            "display signatures preserve Unicode callable names and highlighted parameters");
        const auto path = (root/"display-signature.py").u8string();
        std::string bytes,error; DiskDocument::Progress progress;
        require(TextEncoding::encode(unicode,"UTF-16 BE",bytes,error) && writeFileAtomic(path,bytes,error),
            "create encoded declaration with original display name");
        auto document = DiskDocument::open(path,(root/"display-signature-cache").u8string(),progress,error);
        auto snapshot = document ? StreamArtifacts::PrintSnapshot::create(*document,false,progress,error) : nullptr;
        CallTip diskTip;
        require(snapshot && functionCallTip(*document,*snapshot,unicode.size(),"python","",{},progress,diskTip,error) &&
            diskTip.text == unicodeTip.text && diskTip.highlightStart == unicodeTip.highlightStart &&
            diskTip.highlightEnd == unicodeTip.highlightEnd,
            "encoded disk call tips use original signature names while retaining UTF-8 highlight coordinates");
    }
    ApiDefinitions cppDefaults,pythonDefaults;
    require(parseApiDefinitions(bundledApi("cpp"),cppDefaults,error) && cppDefaults.keywords.size() == 1253 &&
        parseApiDefinitions(bundledApi("python"),pythonDefaults,error) && pythonDefaults.keywords.size() == 261,
        "bundled keyword counts match pinned original resources");
    require(functionCallTip("originalcase(",13,"text",
        "<NotepadPlus><AutoComplete><Environment ignoreCase=\"no\"/><KeyWord name=\"OriginalCase\" func=\"yes\">"
        "<Overload/></KeyWord></AutoComplete></NotepadPlus>").text.empty(),
        "explicit case-sensitive API remains case-sensitive");
    std::string xml = "<NotepadPlus><AutoComplete><Environment ignoreCase=\"yes\" additionalWordChar=\".\"/>"
        "<KeyWord name=\"parityType\"/><KeyWord name=\"remote\" func=\"yes\">";
    for (int n = 0;n < 8;++n)
        xml += "<Overload retVal=\"Result"+std::to_string(n)+"\" descr=\"description\"><Param name=\"first\"/><Param name=\"second"+
            std::to_string(n)+"\"/></Overload>";
    xml += "</KeyWord></AutoComplete></NotepadPlus>";
    ApiDefinitions api;
    require(parseApiDefinitions(xml,api,error) && api.ignoreCase && api.keywords.size() == 2 &&
        api.keywords[1].signatures.size() == 8,"original API XML preserves types and all overloads");
    const auto retained = api.keywords.size();
    require(!parseApiDefinitions("<NotepadPlus><AutoComplete><KeyWord/></AutoComplete></NotepadPlus>",api,error) &&
        api.keywords.size() == retained,"invalid XML preserves parsed API definitions");
    require(!parseApiDefinitions(std::string("invalid(\xff)",10),api,error) && api.keywords.size() == retained,
        "binary editor support must not weaken strict UTF-8 API validation");
    auto tip = functionCallTip("remote(1, ",10,"text",xml);
    require(tip.overloads.size() == 8 && tip.text.find("1/8") != std::string::npos &&
        tip.text.substr(tip.highlightStart,tip.highlightEnd-tip.highlightStart) == "second0",
        "XML call tip highlights current argument of first overload");
    tip.select(-1);
    require(tip.selected == 7 && tip.text.find("8/8") != std::string::npos &&
        tip.text.substr(tip.highlightStart,tip.highlightEnd-tip.highlightStart) == "second7","call-tip arrows wrap across all overloads");
    const std::string customXml = "<NotepadPlus><AutoComplete><Environment startFunc=\"[\" stopFunc=\"]\" paramSeparator=\";\"/>"
        "<KeyWord name=\"custom\" func=\"yes\"><Overload><Param name=\"one\"/><Param name=\"two\"/></Overload></KeyWord>"
        "</AutoComplete></NotepadPlus>";
    tip = functionCallTip("custom[1; ",10,"text",customXml);
    require(tip.text == "custom[one; two]" && tip.text.substr(tip.highlightStart,tip.highlightEnd-tip.highlightStart) == "two",
        "original API environment controls function and parameter delimiters");
    tip = functionCallTip("REMOTE(1, ",10,"text",xml);
    require(tip.overloads.size() == 8,"XML ignoreCase controls string call-tip lookup");
    require(functionCallTip("remote(1; next",14,"text",xml).text.empty(),
        "original API terminal cancels unfinished call context");

    EditorSettings settings; settings.completion.triggerLength = 4; settings.completion.mode = 1;
    settings.completion.acceptEnter = false; settings.completion.customPairs[0] = {"「","」"};
    const auto settingsPath = (root/"completion-settings.nsp").u8string();
    EditorSettings restored;
    require(saveSettings(settingsPath,settings) && loadSettings(settingsPath,restored) &&
        restored.completion.triggerLength == 4 && restored.completion.mode == 1 && !restored.completion.acceptEnter &&
        restored.completion.customPairs[0].second == "」","completion preferences and Unicode pairs survive restart");

    TestHost host; host.configPath = (root/"completion-state").u8string();
    App app(host); host.observer = &app; app.start();
    std::string loadedApi;
    require(app.apiForLanguage("c",loadedApi,error) && loadedApi == bundledApi("c") && loadedApi != bundledApi("cpp"),
        "C loads its original API independently from C++");
    require(app.apiForLanguage("typescript",loadedApi,error) && loadedApi == bundledApi("typescript") &&
        loadedApi != bundledApi("javascript"),"TypeScript loads its original API independently from JavaScript");
    std::filesystem::create_directories(std::filesystem::path(host.configPath)/"api");
    require(writeFileAtomic((std::filesystem::path(host.configPath)/"api"/"python.api").u8string(),"<invalid/>",error),
        "create corrupt imported API fixture");
    require(!app.apiForLanguage("python",loadedApi,error) && loadedApi.empty() && !error.empty(),
        "corrupt imported API returns an explicit failure without silently using bundled definitions");
    app.onCommand(static_cast<Command>(CmdLanguageBase+3));
    const auto xmlPath = (root/"python.xml").u8string();
    require(writeFileAtomic(xmlPath,xml,error) && app.importApiForLanguage("python",xmlPath,error),"import original API XML into real language state");
    std::string source = "def remote(first, second):\n    pass\n";
    for (int n = 0;n < 300;++n) source += "parityWord"+std::to_string(1000+n)+" ";
    source += "\n"+std::string(6*1024*1024,' ')+"\nparity";
    host.text(source.c_str()); host.sci(SCI_DOCUMENTEND);
    app.onCommand(CmdCompleteWord); app.waitBackground();
    require(host.sci(SCI_AUTOCACTIVE),"ordinary completion scans words more than 5 MiB away");
    host.sci(SCI_AUTOCSELECT,0,reinterpret_cast<intptr_t>("parityWord1299"));
    char selected[256]{}; host.sci(SCI_AUTOCGETCURRENTTEXT,0,reinterpret_cast<intptr_t>(selected));
    require(std::string(selected) == "parityWord1299","ordinary popup preserves candidates beyond old 200 cap");
    host.sci(SCI_AUTOCCANCEL);
    source.resize(source.size()-6); source += "remote(1, ";
    host.text(source.c_str()); host.sci(SCI_DOCUMENTEND); app.onCommand(CmdCallTip); app.waitBackground();
    require(host.sci(SCI_CALLTIPACTIVE) && app.activeCallTip().overloads.size() == 9,
        "ordinary call tips include distant declaration plus every XML overload beyond old 5 MiB gate");
    SCNotification clicked{}; clicked.nmhdr.code = SCN_CALLTIPCLICK; clicked.position = 2;
    app.onNotify(host.current,&clicked);
    require(app.activeCallTip().selected == 1 && app.activeCallTip().text.find("Result0") != std::string::npos,
        "real call-tip click switches ordinary signature");
    app.onCommand(static_cast<Command>(nppCommandId(50010)));
    require(app.activeCallTip().selected == 0,"original previous-overload menu updates ordinary call tip");
    app.onCommand(static_cast<Command>(nppCommandId(50011)));
    require(app.activeCallTip().selected == 1,"original next-overload menu updates ordinary call tip");
    host.sci(SCI_CALLTIPCANCEL); host.text("parity"); host.sci(SCI_DOCUMENTEND);
    app.onCommand(CmdCompleteWord); host.text("changed"); host.sci(SCI_DOCUMENTEND); app.waitBackground();
    require(!host.sci(SCI_AUTOCACTIVE),"editing discards stale ordinary completion result");
    host.text("parity"); host.sci(SCI_DOCUMENTEND); app.onCommand(CmdCompleteWord);
    auto cancelledPreferences = app.settings(); cancelledPreferences.completion.ignoreCase = true;
    require(app.setSettings(cancelledPreferences),"change settings while completion is pending");
    app.waitBackground(); require(!host.sci(SCI_AUTOCACTIVE),"settings cancellation never publishes completed old job");
    {
        auto preferences = app.settings(); preferences.completion.mode = 2;
        require(app.setSettings(preferences),"set automatic completion to document words only");
        host.text("parityDocument parity"); host.sci(SCI_DOCUMENTEND);
        app.onCommand(static_cast<Command>(nppCommandId(50000))); app.waitBackground();
        host.sci(SCI_AUTOCSELECT,0,reinterpret_cast<intptr_t>("parityType"));
        host.sci(SCI_AUTOCGETCURRENTTEXT,0,reinterpret_cast<intptr_t>(selected));
        require(host.sci(SCI_AUTOCACTIVE) && std::string(selected) == "parityType" &&
            app.settings().completion.mode == 2 && app.settings().autoComplete == preferences.autoComplete,
            "original Function Completion opens API candidates without toggling or changing automatic mode");
        host.sci(SCI_AUTOCCANCEL); preferences.completion.mode = 1;
        require(app.setSettings(preferences),"set automatic completion to API only");
        app.onCommand(static_cast<Command>(nppCommandId(50001))); app.waitBackground();
        host.sci(SCI_AUTOCSELECT,0,reinterpret_cast<intptr_t>("parityDocument"));
        host.sci(SCI_AUTOCGETCURRENTTEXT,0,reinterpret_cast<intptr_t>(selected));
        require(host.sci(SCI_AUTOCACTIVE) && std::string(selected) == "parityDocument" &&
            app.settings().completion.mode == 1,"original Word Completion uses document words independently of automatic mode");
        host.sci(SCI_AUTOCCANCEL);
    }
    require(writeFileAtomic(xmlPath,customXml,error) && app.importApiForLanguage("python",xmlPath,error),
        "import custom API delimiters for automatic typing");
    host.text("custom"); host.sci(SCI_DOCUMENTEND); host.type('['); app.waitBackground();
    require(host.sci(SCI_CALLTIPACTIVE) && app.activeCallTip().text == "custom[one; two]",
        "custom XML start delimiter triggers real automatic call tip");
    host.sci(SCI_CALLTIPCANCEL);
    require(writeFileAtomic(xmlPath,xml,error),"restore overload fixture for paged completion");

    auto preferences = app.settings(); preferences.completion.pairs.fill(true);
    preferences.completion.customPairs[0] = {"「","」"}; preferences.completion.tagClosing = true;
    preferences.autoComplete = false;
    require(app.setSettings(preferences),"enable actual automatic input preferences");
    host.text(""); host.sci(SCI_GOTOPOS,0); host.type('(');
    require(host.text() == "()" && host.sci(SCI_GETCURRENTPOS) == 1,"typing opening bracket inserts close and keeps caret inside");
    host.type('x'); host.type(')');
    require(host.text() == "(x)" && host.sci(SCI_GETCURRENTPOS) == 3,"typing tracked close skips over automatic bracket");
    host.text("word"); host.sci(SCI_DOCUMENTEND); host.type('\'');
    require(host.text() == "word'","quote pairing respects original word context");
    host.text(""); host.sci(SCI_GOTOPOS,0); host.type(0x300c);
    require(host.text() == "「」" && host.sci(SCI_GETCURRENTPOS) == 3,"custom Unicode pair inserts one complete scalar");
    host.type(0x300d); require(host.text() == "「」","custom Unicode closer skips duplicate");
    const auto choose = [&](const char *example) {
        for (int n = 0;n < languageChoiceCount;++n)
            if (std::string(languageChoices[n].example) == example) { app.onCommand(static_cast<Command>(CmdLanguageBase+n)); return; }
        require(false,"automatic-input language exists");
    };
    choose("file.xml"); host.text("<node attribute=\"x>y\""); host.sci(SCI_DOCUMENTEND); host.type('>');
    require(host.text() == "<node attribute=\"x>y\"></node>","XML close handles greater-than inside attribute string");
    host.text("<node /"); host.sci(SCI_DOCUMENTEND); host.type('>');
    require(host.text() == "<node />","XML self-closing tag remains single");
    choose("file.html"); host.text("<br"); host.sci(SCI_DOCUMENTEND); host.type('>');
    require(host.text() == "<br>","HTML void tag has no closing tag");
    host.text("<section"); host.sci(SCI_DOCUMENTEND); host.type('>');
    require(host.text() == "<section></section>","HTML tag closes through real typing");

    const auto pagedPath = (root/"completion-page.xml").u8string();
    require(writeFileAtomic(pagedPath,"",error),"create paged automatic-input fixture");
    DiskEditorFrame frame(host.parent,pagedPath,(root/"completion-page-cache").u8string(),false,false,0,1,&app);
    frame.Show(); awaitDiskEditorFrame(frame);
    const auto type = [&](int character) {
        wxKeyEvent event(wxEVT_CHAR); event.m_keyCode = character; event.m_uniChar = character;
        frame.editor()->GetEventHandler()->ProcessEvent(event);
    };
    type('('); type('x'); type(')');
    require(frame.editor()->GetText() == "(x)","paged editor shares pair insertion and tracked skip-over");
    frame.editor()->SetText("<item"); frame.editor()->send(SCI_DOCUMENTEND); type('>');
    require(frame.editor()->GetText() == "<item></item>","paged XML editor shares automatic tag closing");
    frame.editor()->SetText("remote(1, "); frame.editor()->send(SCI_DOCUMENTEND);
    // API is associated with XML for this pane, independently of the ordinary active tab.
    require(app.importApiForLanguage("xml",xmlPath,error),"import XML-pane API");
    frame.dispatchCommand(CmdCallTip);
    const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(60);
    do { frame.poll(); wxYieldIfNeeded(); std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
    while (frame.completionPending() && std::chrono::steady_clock::now() < deadline);
    require(frame.editor()->send(SCI_CALLTIPACTIVE) && frame.activeCallTip().overloads.size() == 8,
        "paged draft uses original API XML and all overloads");
    wxStyledTextEvent event(wxEVT_STC_CALLTIP_CLICK,frame.editor()->GetId()); event.SetPosition(2);
    frame.editor()->GetEventHandler()->ProcessEvent(event);
    require(frame.activeCallTip().selected == 1,"real paged call-tip click switches overload");
    frame.dispatchCommand(nppCommandId(50010));
    require(frame.activeCallTip().selected == 0,"original previous-overload menu updates paged call tip");
    frame.dispatchCommand(nppCommandId(50011));
    require(frame.activeCallTip().selected == 1,"original next-overload menu updates paged call tip");
    frame.editor()->send(SCI_CALLTIPCANCEL);
    frame.editor()->SetText("parityDocument parity"); frame.editor()->send(SCI_DOCUMENTEND);
    auto automatic = app.settings(); automatic.completion.mode = 2;
    require(app.setSettings(automatic),"set paged automatic completion source");
    frame.dispatchCommand(nppCommandId(50000));
    const auto apiDeadline = std::chrono::steady_clock::now()+std::chrono::seconds(60);
    do { frame.poll(); wxYieldIfNeeded(); std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
    while (frame.completionPending() && std::chrono::steady_clock::now() < apiDeadline);
    frame.editor()->send(SCI_AUTOCSELECT,0,reinterpret_cast<intptr_t>("parityType"));
    frame.editor()->send(SCI_AUTOCGETCURRENTTEXT,0,reinterpret_cast<intptr_t>(selected));
    require(frame.editor()->send(SCI_AUTOCACTIVE) && std::string(selected) == "parityType" &&
        app.settings().completion.mode == 2,"original Function Completion opens paged API popup without changing preferences");
}
