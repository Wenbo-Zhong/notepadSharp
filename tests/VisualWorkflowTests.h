#pragma once
#include "InformationDialog.h"
#include "ToolbarImages.h"
#include "ToolbarArt.h"
#include <wx/aui/auibar.h>
#include "VisualDecorations.h"
#ifdef __WXOSX_COCOA__
bool nativeEditorIsFirstResponder(NativeEditor *editor);
#endif

inline void runVisualWorkflowTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"visual-workflows"; fs::create_directories(root);
    std::string error;
    const auto write = [&](const char *name,const std::string &text) {
        const auto path = (root/name).u8string();
        require(writeFileAtomic(path,text,error),error.c_str()); return path;
    };
    StartupOptions options;
    require(parseStartupOptions({"-fullReadOnlySavingForbidden","-export=functionList","-quickPrint",
        "-monitoringMode","sample.py"},options,error) && options.savingForbidden && options.exportFunctionList &&
        options.quickPrint && options.monitoringMode && !options.monitor,"all four original startup flags are parsed independently");
    require(serializeFunctionList("空\".cpp",{{"free",0,0,{}},{"one",0,0,"Class"},{"two",0,0,"Class"}}) ==
        "{\"root\":\"空\\\".cpp\",\"leaves\":[\"free\"],\"nodes\":[{\"name\":\"Class\",\"leaves\":[\"one\",\"two\"]}]}",
        "function export matches original root/leaves/nodes schema and escapes UTF-8 names");
    require(serializeFunctionList("empty.py",{}) == "{\"root\":\"empty.py\"}",
        "original empty export omits absent arrays");
    EditorSettings settings;
    const auto config = write("config.xml",R"XML(<NotepadPlus><GUIConfigs>
        <GUIConfig name="SmartHighLight" matchCase="yes" wholeWordOnly="no" useFindSettings="yes" onAnotherView="yes">yes</GUIConfig>
        <GUIConfig name="TagsMatchHighLight" TagAttrHighLight="no" HighLightNonHtmlZone="yes">yes</GUIConfig>
        <GUIConfig name="URL">4</GUIConfig><GUIConfig name="uriCustomizedSchemes">ssh:// custom:</GUIConfig>
        <GUIConfig name="searchEngine" searchEngineChoice="5" searchEngineCustom="https://example.test/?q=$(CURRENT_WORD)"/>
        <GUIConfig name="wordCharList" useDefault="no" charsAdded="-"/>
        <GUIConfig name="ScintillaPrimaryView" rightClickKeepsSelection="yes" edgeMultiColumnPos="80 120 160" isEdgeBgMode="no"/>
        <GUIConfig name="ToolBar" visible="yes">text</GUIConfig><GUIConfig name="MenuBar">hide</GUIConfig>
        <GUIConfig name="MISC" fileSwitcherWithoutExtColumn="no" fileSwitcherExtWidth="94"
            fileSwitcherWithoutPathColumn="no" fileSwitcherPathWidth="177" sortFunctionList="yes"/>
        </GUIConfigs></NotepadPlus>)XML");
    NppImportReport report;
    require(readNppConfiguration(config,settings,error,nullptr,&report) && report.omitted.empty() &&
        settings.smartUseFind && settings.smartOtherView && settings.smartMatchCase && !settings.tagAttributes &&
        settings.tagNonHtml && settings.urlStyle == 4 && !settings.wordCharsDefault && settings.toolbarStyle == 5 &&
        settings.rightClickKeepsSelection && settings.edgeColumns == "80 120 160" && !settings.menuVisible &&
        settings.documentExtWidth == 94 && settings.documentPathWidth == 177 && settings.documentPathColumn && settings.functionSort,
        ("original visual preferences are consumed and applied: "+error).c_str());
    const auto translated = write("nativeLang.xml",R"XML(<NotepadPlus><Native-Langue name="English">
        <Menu><Main><Entries><Item menuId="file" name="&amp;File"/>
        <Item menuId="settings" name="&amp;Settings"/><Item menuId="tools" name="&amp;Tools"/>
        <Item menuId="encoding" name="&amp;Encoding"/><Item menuId="macro" name="&amp;Macro"/></Entries>
        <SubEntries><Item subMenuId="file-openFolder" name="Containing Folder"/>
        <Item subMenuId="edit-indent" name="Indent"/><Item subMenuId="view-project" name="Projects"/>
        <Item subMenuId="encoding-chinese" name="Chinese"/><Item subMenuId="window-sortby" name="Sort By"/>
        <Item subMenuId="file-recentFiles" name="Recent Files"/></SubEntries>
        <Commands><Item id="41006" name="&amp;Save"/><Item id="42008" name="Indent More"/>
        <Item id="11001" name="Windows..."/><Item id="49000" name="Execute..."/></Commands>
        </Main></Menu></Native-Langue></NotepadPlus>)XML");
    require(readNppConfiguration(translated,settings,error) && settings.menuTranslations.at(0) == "&File" &&
        settings.commandTranslations.at(CmdSave) == "&Save" &&
        settings.menuTranslations.at(nppMenuIdentity("settings")) == "&Settings" &&
        settings.menuTranslations.at(nppMenuIdentity("tools")) == "&Tools" &&
        settings.submenuTranslations.at("edit-indent") == "Indent",
        "original menu identities remain distinct and submenu language keys are imported");
    EditorSettings restored;
    require(saveSettings((root/"settings.nsp").u8string(),settings) &&
        loadSettings((root/"settings.nsp").u8string(),restored) && restored.smartOtherView && restored.urlStyle == 4 &&
        restored.uriSchemes == settings.uriSchemes && restored.commandTranslations == settings.commandTranslations &&
        restored.submenuTranslations == settings.submenuTranslations &&
        restored.documentExtWidth == 94 && restored.documentPathWidth == 177,
        "new visual and translation settings survive strict atomic settings roundtrip");
    {
        EditorSettings menuSettings;
        menuSettings.customContextMenu = menuSettings.customTabContextMenu = true;
        ToolSettings tools; ExternalTool tool;
        tool.name = "Compile & 检查"; tool.commandLine = "echo checked"; tools.tools.push_back(tool);
        menuSettings.contextMenu = {{CmdCopy,0,"复制 & 检查","编辑",{}},
            {0,0,{},"编辑",{}},{CmdMenuIndent,0,{},{},{}},{0,0,"构建",{},tool.name}};
        menuSettings.tabContextMenu = {{CmdCloseOthers,0,"关闭其它",{},{}}};
        std::string bytes = "unchanged";
        require(serializeNppContextMenu(menuSettings,tools,bytes,error),error.c_str());
        const auto menuPath = write("roundtrip-context.xml",bytes);
        EditorSettings actual;
        require(readNppContextMenu(menuPath,actual,tools,error) &&
            actual.contextMenu.size() == 4 && actual.contextMenu[0].command == CmdCopy &&
            actual.contextMenu[0].label == "复制 & 检查" && actual.contextMenu[0].folder == "编辑" &&
            !actual.contextMenu[1].command && actual.contextMenu[2].command == CmdMenuIndent &&
            actual.contextMenu[3].tool == tool.name && actual.tabContextMenu[0].command == CmdCloseOthers,
            "context XML roundtrip preserves original IDs, Unicode labels, folders, separators and Run names");
        menuSettings.contextMenu[0].command = CmdCompareFiles;
        bytes = "unchanged";
        require(!serializeNppContextMenu(menuSettings,tools,bytes,error) && bytes == "unchanged" &&
            error.find("XML 编号") != std::string::npos,
            "export cannot silently omit an application-only context command");
        const auto noShortcutRun = write("run-context.xml",
            "<NotepadPlus><ScintillaContextMenu><Item id=\"21000\"/></ScintillaContextMenu></NotepadPlus>");
        require(readNppContextMenu(noShortcutRun,actual,tools,error) && actual.contextMenu[0].tool == tool.name,
            "Run context IDs use the loaded tool order without requiring a shortcut binding");
        const auto invalid = write("invalid-context.xml","<NotepadPlus><ScintillaContextMenu><Item id=\"99999\"/></ScintillaContextMenu></NotepadPlus>");
        require(!readNppContextMenu(invalid,actual,tools,error) && actual.contextMenu[0].tool == tool.name,
            "unsupported context commands preserve the complete previous settings");
        require(!readNppContextMenu(write("non-menu-context.xml",
            "<NotepadPlus><ScintillaContextMenu/><GUIConfigs/></NotepadPlus>"),actual,tools,error) &&
            actual.contextMenu[0].tool == tool.name,
            "startup context configuration cannot import unrelated preferences");
    }
    {
        auto toolbarSettings = settings;
        const auto toolbarConfig = write("toolbarButtonsConf.xml",R"XML(<NotepadPlus>
            <ToolbarButtons><Standard hideAll="no">
                <Button index="2" id="41006" hide="yes"/>
                <Button index="7" id="0" hide="yes"/>
                <Button index="3" id="41006" hide="yes"/>
            </Standard></ToolbarButtons><ToolBarIcons icoFolderName="my-icons"/>
            </NotepadPlus>)XML");
        require(readNppConfiguration(toolbarConfig,toolbarSettings,error) &&
            toolbarSettings.toolbarHidden == std::vector<int>({2,7}) &&
            toolbarSettings.toolbarIconDirectory == (root/"toolbarIcons"/"my-icons").u8string(),
            "original toolbar config checks both index and command, and resolves custom icon directory");
        require(saveSettings((root/"toolbar-settings.nsp").u8string(),toolbarSettings) &&
            loadSettings((root/"toolbar-settings.nsp").u8string(),restored) &&
            restored.toolbarHidden == toolbarSettings.toolbarHidden &&
            restored.toolbarIconDirectory == toolbarSettings.toolbarIconDirectory,
            "toolbar visibility and custom directory survive atomic settings roundtrip");
        require(readNppConfiguration(write("toolbar-all-hidden.xml",
            "<NotepadPlus><ToolbarButtons><Standard hideAll=\"yes\"/></ToolbarButtons></NotepadPlus>"),
            toolbarSettings,error) && toolbarSettings.toolbarHidden.size() == 41,
            "original hideAll also hides the nine standard separators");
        toolbarSettings.toolbarHidden.push_back(41);
        require(!validateSettings(toolbarSettings),"invalid toolbar index is rejected");
        size_t actions = 0,separators = 0;
        for (const auto &button : originalToolbar()) {
            if (!button.originalCommand) { ++separators; continue; }
            ++actions;
            require(nppCommandId(button.originalCommand) != 0,"every original toolbar command has a real application route");
            for (size_t n = 0;n < button.resources.size();++n) {
                const auto bytes = bundledToolbarAsset(button.resources[n]);
                require(!bytes.empty() && ToolbarImages::decode(bytes,n == 8,16).IsOk() &&
                    ToolbarImages::decode(bytes,n == 8,32).IsOk(),
                    ("embedded original icon decodes at both original sizes: "+std::string(button.resources[n])).c_str());
            }
        }
        require(actions == 32 && separators == 9,"original toolbar inventory contains 32 actions and nine separators");
    }
    const auto urls = clickableUrls("(https://example.test/a(b)?x=1&y=2), ssh://host/path custom:abc \"https://two.test/\"","ssh:// custom:");
    require(urls.size() == 4 && urls[0].end == std::string("(https://example.test/a(b)?x=1&y=2").size(),
        "URLs retain balanced parentheses and queries, remove enclosing punctuation and accept custom schemes");
    settings.searchEngine = 0;
    require(internetSearchUrl("中 文&x",settings) == "https://example.test/?q=%E4%B8%AD%20%E6%96%87%26x",
        "internet search substitutes percent-encoded UTF-8 selection as one URL argument");
    settings.searchEngine = 3;
    require(internetSearchUrl("hello",settings) == "https://duckduckgo.com/?q=hello",
        "pinned original Bing choice preserves its DuckDuckGo endpoint");
    const auto xml = std::string("<x first='>' second=\"<x>\">")+std::string(150000,' ') +
        "<!-- </x> --><![CDATA[<x>]]><x inner='yes'>nested</x></x>";
    size_t maxRead = 0;
    const TextEncoding::ByteReader read = [&](uint64_t p,size_t n,std::string &bytes,std::string &) {
        maxRead = std::max(maxRead,n); bytes = xml.substr(size_t(p),n); return true;
    };
    DiskDocument::Progress progress; MarkupDecoration match;
    require(matchMarkup(read,xml.size(),4,true,false,match,progress,error) && match.tags.size() == 3 &&
        match.tags.back().begin == xml.rfind("</x>") && match.attributes.size() == 2 && maxRead <= 65536,
        "streaming tag matcher crosses page boundaries and ignores quotes, comments, CDATA and nested same-name tags");
    require(matchMarkup(read,xml.size(),xml.size()-3,true,false,match,progress,error) && match.tags.front().begin == 0,
        "closing tag locates its corresponding outer opening tag");
    progress.cancel = true;
    require(!matchMarkup(read,xml.size(),4,true,false,match,progress,error) && !error.empty(),
        "tag scan cancellation reports failure without publishing a partial match");
    {
        const std::string script = "<script>\"<x></x>\"</script>"; progress.cancel = false;
        const TextEncoding::ByteReader input = [&](uint64_t p,size_t n,std::string &bytes,std::string &) {
            bytes = script.substr(size_t(p),n); return true;
        };
        require(matchMarkup(input,script.size(),10,false,false,match,progress,error) && match.tags.empty(),
            "HTML script contents do not invent markup matches");
        require(matchMarkup(input,script.size(),10,false,true,match,progress,error) && match.tags.size() == 3,
            "non-HTML highlighting preference explicitly permits markup matching inside code");
    }
    {
        TestHost host; App app(host); app.start(); host.observer = &app;
        host.text("word WORD wordy word\n");
        host.sci(SCI_SETSEL,0,4);
        const DecorationSend send = [&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); };
        host.sci(SCI_SETTARGETRANGE,5,9); host.sci(SCI_SETSEARCHFLAGS,SCFIND_MATCHCASE);
        app.refreshDecorations(send,app.activeDocument());
        require(host.sci(SCI_INDICATORVALUEAT,SmartIndicator,5) &&
            !host.sci(SCI_INDICATORVALUEAT,SmartIndicator,10) && host.sci(SCI_INDICATORVALUEAT,SmartIndicator,16) &&
            host.sci(SCI_GETTARGETSTART) == 5 && host.sci(SCI_GETTARGETEND) == 9 &&
            host.sci(SCI_GETSEARCHFLAGS) == SCFIND_MATCHCASE,"real smart highlight respects whole words and preserves search target");
        host.text("https://example.test/a\n");
        app.refreshDecorations(send,app.activeDocument());
        require(host.sci(SCI_INDICATORVALUEAT,UrlIndicator,5),"real control displays clickable URL indicator");
        auto view = app.settings(); view.wordCharsDefault = false; view.wordChars = "-";
        view.edgeColumns = "80 120"; view.rightClickKeepsSelection = true;
        require(app.setSettings(view) && host.sci(SCI_GETEDGEMODE) == EDGE_MULTILINE &&
            host.sci(SCI_GETMULTIEDGECOLUMN,1) == 120 &&
            host.sci(NS_SCI_GETRIGHTCLICKKEEPSSELECTION),"real native edge and context settings apply");
        host.text("one-two"); require(host.sci(SCI_WORDENDPOSITION,0,true) == 7,"custom word characters change native word boundaries");
        app.setGlobalReadOnly(true,false); app.onCommand(CmdReadOnly);
        require(!host.sci(SCI_GETREADONLY),"ordinary fullReadOnly permits original manual unlock");
        host.savePath = (root/"unlocked-session.nss").u8string(); app.onCommand(CmdSaveSession);
        app.setGlobalReadOnly(true,true); app.onCommand(CmdReadOnly); app.onCommand(CmdClearReadOnlyAll);
        host.openPath = host.savePath; app.onCommand(CmdLoadSession);
        require(host.sci(SCI_GETREADONLY),"loading an editable saved session retains instance-wide readonly mode");
        host.savePath = (root/"forbidden.txt").u8string(); app.onCommand(CmdSaveAs); app.onCommand(CmdSaveCopy);
        require(host.sci(SCI_GETREADONLY) && !fs::exists(host.savePath),"saving-forbidden mode blocks unlock, save-as and save-copy");
        app.onCommand(CmdNew); require(host.sci(SCI_GETREADONLY),"global mode applies to newly created documents");
        host.observer = nullptr;
    }
    {
        const auto state = root/"command-review-state"; fs::remove_all(state);
        MainFrame frame(state.u8string(),false); frame.Show();
        ToolSettings initial; ExternalTool tool;
        tool.name="reviewed tool"; tool.executable="echo"; tool.arguments={"initial"};
        initial.tools.push_back(tool);
        require(frame.PersistTools(initial),"main window saves signed tool configuration");
        auto changed=initial; changed.tools[0].arguments={"reviewed"};
        require(saveToolSettings(frame.ToolSettingsPath(),changed,error),"external replacement fixture");
        const auto previous=frame.toolsSignature_;
        wxTheApp->CallAfter([&] {
            auto *dialog=dynamic_cast<wxDialog*>(wxWindow::FindWindowByName("command_configuration_review"));
            require(dialog != nullptr,"Run command opens native configuration review dialog");
            auto *text=dynamic_cast<wxTextCtrl*>(wxWindow::FindWindowByName("command_configuration_bytes",dialog));
            require(text && !text->IsEditable() && text->GetValue().Find("reviewed") != wxNOT_FOUND,
                "approval displays the exact latest configuration as readonly text");
            dialog->EndModal(wxID_CANCEL);
        });
        require(!frame.ApproveCommands(error) && error.empty() && frame.toolsSignature_==previous &&
            frame.tools_.tools[0].arguments==std::vector<std::string>{"initial"},
            "cancelling review retains old commands and does not bless replacement");
        wxTheApp->CallAfter([&] {
            auto *dialog=dynamic_cast<wxDialog*>(wxWindow::FindWindowByName("command_configuration_review"));
            require(dialog!=nullptr,"mapped Run menu opens configuration confirmation");
            dialog->EndModal(wxID_OK);
        });
        wxCommandEvent confirm(wxEVT_MENU,nppCommandId(49001)); frame.GetEventHandler()->ProcessEvent(confirm);
        require(frame.tools_.tools[0].arguments==std::vector<std::string>{"reviewed"} &&
            frame.toolsSignature_!=previous && frame.VerifyTools(),
            "original 49001 menu route approves and reloads actual native tools configuration");
        require(frame.runMenu_->FindItem(CmdValidateCommands)!=nullptr,"Run menu exposes confirmation directly");
    }
    {
        MainFrame frame((root/"udl-panel-state").u8string(),false); frame.Show();
        auto &app = frame.app_;
        CustomLanguage one; one.name = "Live one"; one.extensions = "liveone"; one.literalExtensions = true; one.keywords = "before";
        CustomLanguage two = one; two.name = "Live two"; two.extensions = "livetwo";
        require(app.setCustomLanguages({one,two}),"install live UDL panel fixtures");
        const auto path = write("editable.liveone","before after");
        frame.OpenInput(path); auto *editor = frame.GroupEditor(false);
        wxCommandEvent open(wxEVT_MENU,CmdCustomLanguages); frame.GetEventHandler()->ProcessEvent(open);
        auto *panel = frame.customLanguages_;
        auto &pane = frame.projectManager_.GetPane(panel);
        require(pane.IsShown() && pane.IsFloating() && frame.IsEnabled() && !panel->IsTopLevel(),
            "actual UDL menu opens a floating nonmodal panel and keeps the main editor enabled");
        wxListBox *list = nullptr;
        for (auto *child : panel->GetChildren()) if (auto *box = dynamic_cast<wxListBox *>(child)) list = box;
        require(list && list->GetCount() == 3,"nonmodal UDL panel loads current template and named languages");
        const auto select = [&](int index) {
            list->SetSelection(index); wxCommandEvent event(wxEVT_LISTBOX,list->GetId()); event.SetInt(index);
            list->GetEventHandler()->ProcessEvent(event);
        };
        auto *keywords = dynamic_cast<wxTextCtrl *>(panel->FindWindowByName("udl_field_2"));
        auto *name = dynamic_cast<wxTextCtrl *>(panel->FindWindowByName("udl_field_0"));
        require(keywords && name,"actual UDL panel exposes named editing fields");
        select(1); keywords->SetValue("after");
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(3);
        while (app.customLanguages()[0].keywords != "after" && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        editor->send(SCI_COLOURISE,0,-1);
        require(app.customLanguages()[0].keywords == "after" && editor->send(SCI_GETSTYLEAT,0) == 0 &&
            editor->send(SCI_GETSTYLEAT,7) == 2 && !panel->hasDraft(),
            "typing keywords automatically updates persisted rules and actual editor without an OK action");
        const auto revision = app.customLanguageRevision();
        require(panel->flush() && app.customLanguageRevision() == revision,"unchanged panel flush does not save or recolor repeatedly");
        keywords->SetValue("before"); select(2);
        require(app.customLanguages()[0].keywords == "before" && app.customLanguages()[1].keywords == "before" &&
            list->GetSelection() == 2,"switching UDL entries flushes the old entry before reading the new one");
        name->SetValue(""); select(1);
        require(list->GetSelection() == 2 && name->GetValue().empty() && panel->hasDraft() &&
            app.customLanguages()[1].name == "Live two","invalid partial input stays on the old entry without overwriting either language");
        wxCommandEvent close(wxEVT_BUTTON,wxID_CLOSE);
        panel->FindWindow(wxID_CLOSE)->GetEventHandler()->ProcessEvent(close);
        require(pane.IsShown() && panel->hasDraft(),"close preserves invalid pending input and leaves a repairable panel visible");
        panel->synchronize(true);
        require(!panel->hasDraft() && name->GetValue() == "Live two","explicit draft discard restores the saved entry");
        select(1); keywords->SetValue("local draft");
        auto changed = app.customLanguages(); changed[0].keywords = "external";
        require(app.setCustomLanguages(changed) && !panel->flush() && keywords->GetValue() == "local draft" &&
            app.customLanguages()[0].keywords == "external","a concurrent language update cannot be overwritten by a stale panel");
        panel->synchronize(true);
        require(keywords->GetValue() == "external","discarding a conflicting draft reloads the latest language library");
        wxButton *dock = nullptr;
        for (auto *child : panel->GetChildren())
            if (auto *button = dynamic_cast<wxButton *>(child); button && button->GetLabel() == "停靠 / 浮动") dock = button;
        require(dock,"modeless UDL panel provides the original dock toggle");
        wxCommandEvent toggle(wxEVT_BUTTON,dock->GetId()); dock->GetEventHandler()->ProcessEvent(toggle);
        require(pane.IsDocked() && pane.IsShown(),"actual dock toggle embeds the live panel");
        const auto perspective = frame.projectManager_.SavePerspective();
        dock->GetEventHandler()->ProcessEvent(toggle);
        require(pane.IsFloating() && frame.projectManager_.LoadPerspective(perspective) && pane.IsDocked(),
            "UDL dock state participates in persisted window perspective");
        panel->FindWindow(wxID_CLOSE)->GetEventHandler()->ProcessEvent(close);
        require(!pane.IsShown(),"valid close hides the modeless panel");
        frame.GetEventHandler()->ProcessEvent(open);
        require(pane.IsShown() && keywords->GetValue() == "external","reopening the same panel preserves current values");
        std::vector<CustomLanguage> reloaded; std::vector<CustomLanguageSource> sources;
        require(loadUdlDirectory((root/"udl-panel-state").u8string(),reloaded,sources,error) &&
            reloaded.size() == 2 && reloaded[0].keywords == "external","live UDL edits survive a fresh directory read");
        frame.projectManager_.GetPane(panel).Hide(); frame.projectManager_.Update();
    }
    {
        MainFrame frame((root/"main-state").u8string(),false); frame.Show();
        struct CloseGuard {
            std::function<void()> close;
            ~CloseGuard() { close(); }
        } closeGuard{[&frame] { frame.closing_ = true; }};
        const auto path = write("preview.html","word word\nhttps://example.test/\n");
        frame.OpenInput(path);
        auto *view = frame.GroupEditor(false);
        std::string launched,browser;
        frame.setWebLauncher([&](const std::string &url,const std::string &program,std::string &) {
            launched = url; browser = program; return true;
        });
        const auto highlightPath = write("highlights.txt","word\n"+std::string(150,'\n')+"WORD\n");
        frame.OpenInput(highlightPath); const int highlighted = frame.SelectedId();
        frame.TransferView(true);
        frame.tabs_ = frame.tabGroups_[0]; frame.SelectDocument(highlighted);
        auto *first = frame.GroupEditor(false),*second = frame.GroupEditor(true);
        require(first && second,"clone supplies two actual visible editor controls");
        first->send(SCI_SETSEL,0,4); first->send(SCI_SETFIRSTVISIBLELINE,0);
        second->send(SCI_SETFIRSTVISIBLELINE,151);
        auto highlightSettings = frame.app_.settings(); highlightSettings.smartOtherView = true;
        require(frame.app_.setSettings(highlightSettings),"enable original other-view highlight");
        frame.app_.refreshDecorations([first](unsigned m,uintptr_t w,intptr_t l) { return first->send(m,w,l); },highlighted);
        require(first->send(SCI_INDICATORVALUEAT,SmartIndicator,0) &&
            second->send(SCI_INDICATORVALUEAT,SmartIndicator,155),
            "shared-document clone keeps the union of both visible highlight ranges");
        highlightSettings.smartOtherView = false; frame.app_.setSettings(highlightSettings);
        frame.app_.refreshDecorations([first](unsigned m,uintptr_t w,intptr_t l) { return first->send(m,w,l); },highlighted);
        require(!second->send(SCI_INDICATORVALUEAT,SmartIndicator,155),
            "disabling other-view highlighting restores current-view-only scope");
        frame.SelectDocument(frame.app_.documents().front().id);
        frame.OpenInput(path); view = frame.GroupEditor(false);
        view->send(SCI_SETSEL,0,4); frame.BrowserCommand(CmdInternetSearch);
        require(launched == "https://www.google.com/search?q=word","actual main menu uses selected text for internet search");
        auto s = frame.app_.settings(); s.browserPath = "/Applications/Browser Name.app";
        s.menuTranslations = settings.menuTranslations; s.commandTranslations = settings.commandTranslations;
        s.submenuTranslations = settings.submenuTranslations;
        s.toolbarStyle = 5;
        s.recentFilesInSubMenu = true;
        require(frame.app_.setSettings(s) && frame.MenuBar()->GetMenuLabelText(0) == "File",
            "actual menu uses imported visible language");
        require(frame.menuIdentities_ == std::vector<int>({0,1,2,3,9,6,4,10,11,5,8,12}),
            "non-plugin top menus follow original order, including Help after Window");
        const auto top = [&](const char *key) {
            const auto it = std::find(frame.menuIdentities_.begin(),frame.menuIdentities_.end(),nppMenuIdentity(key));
            require(it != frame.menuIdentities_.end(),"expected original menu is present");
            return frame.MenuBar()->GetMenu(size_t(it-frame.menuIdentities_.begin()));
        };
        require(top("file")->FindItem(CmdSave) && top("file")->FindItem(CmdLoadSession) &&
            top("macro")->FindItem(CmdMacroStart) && top("encoding")->FindItem(CmdEncodingUtf8) &&
            top("settings")->FindItem(CmdSettings) && top("tools")->FindItem(CmdGenerateSha256) &&
            top("edit")->FindItem(CmdUpperCase) && top("search")->FindItem(CmdToggleBookmark),
            "shared original commands have their original top-level parents");
        require(frame.MenuBar()->GetMenuLabelText(6) == "Settings" && frame.MenuBar()->GetMenuLabelText(7) == "Tools",
            "settings and tools language entries cannot overwrite one another");
        const auto submenu = [&](const char *key) -> wxMenuItem * {
            for (const auto &[id,identity] : frame.submenuKeys_) if (identity == key) return frame.MenuBar()->FindItem(id);
            return nullptr;
        };
        require(submenu("file-openFolder") && submenu("file-openFolder")->GetItemLabelText() == "Containing Folder" &&
            submenu("edit-indent") && submenu("edit-indent")->GetSubMenu()->FindItem(nppMenuCommand(42008)) &&
            submenu("encoding-chinese") && submenu("encoding-chinese")->GetItemLabelText() == "Chinese" &&
            submenu("file-recentFiles") && submenu("file-recentFiles")->GetSubMenu() == frame.recentMenu_,
            "nested source menus and live recent-files parent use original language identities");
        wxCommandEvent indent(wxEVT_MENU,nppMenuCommand(42008));
        view->send(SCI_SETTABWIDTH,4); view->send(SCI_SETINDENT,2); view->send(SCI_SETUSETABS,0);
        view->send(SCI_SETSEL,2,2); frame.GetEventHandler()->ProcessEvent(indent);
        require(frame.app_.activeText() == "    word word\nhttps://example.test/\n" &&
            view->send(SCI_GETANCHOR) == 6 && view->send(SCI_GETCURRENTPOS) == 6,
            "original indent menu shifts the whole line by tab width and retains a caret inside the word");
        wxCommandEvent undoIndent(wxEVT_MENU,CmdUndo); frame.GetEventHandler()->ProcessEvent(undoIndent);
        wxMenuEvent windowOpened(wxEVT_MENU_OPEN,0,frame.windowMenu_);
        frame.GetEventHandler()->ProcessEvent(windowOpened); frame.GetEventHandler()->ProcessEvent(windowOpened);
        require(submenu("window-sortby")->GetItemLabelText() == "Sort By" &&
            frame.windowMenu_->FindItem(CmdWindowManager)->GetItemLabelText() == "Windows...",
            "rebuilding the live window list preserves translated static actions and sort menu");
        frame.RefreshRunMenu();
        require(frame.runMenu_->FindItem(CmdExternalTools)->GetItemLabelText() == "Execute...",
            "rebuilding Run tools preserves translated command text");
        frame.ShowResults(false);
        wxCommandEvent focusResults(wxEVT_MENU,CmdFocusSearchResults); frame.GetEventHandler()->ProcessEvent(focusResults);
        auto *resultsEditor = dynamic_cast<NativeEditor *>(wxWindow::FindWindowByName("search_result_history",&frame));
        wxTheApp->ProcessPendingEvents();
        const bool focused = resultsEditor &&
#ifdef __WXOSX_COCOA__
            nativeEditorIsFirstResponder(resultsEditor);
#else
            resultsEditor->HasFocus();
#endif
        require(frame.resultsSplitter_->IsSplit() && focused,
            "original search-results command shows the panel and focuses its results editor");
        frame.GetEventHandler()->ProcessEvent(focusResults);
        require(frame.resultsSplitter_->IsSplit(),"focusing an already visible results panel does not hide it");
        frame.ShowResults(false); view->SetFocus();
        for (const auto &entry : extraCommands)
            require(frame.MenuBar()->FindItem(entry.command),
                ("original regrouping retains existing command "+std::to_string(entry.command)).c_str());
        {
            SettingsDialog styleDialog(&frame,s,frame.shortcutCommands_,"语言样式");
            SettingsDialog shortcutDialog(&frame,s,frame.shortcutCommands_,"快捷键");
            const auto selectedPage = [](wxDialog &dialog) {
                for (auto *child : dialog.GetChildren()) if (auto *book = dynamic_cast<wxBookCtrlBase *>(child))
                    return book->GetPageText(book->GetSelection());
                return wxString();
            };
            require(selectedPage(styleDialog) == "语言样式" && selectedPage(shortcutDialog) == "快捷键",
                "independent style and shortcut menus open their requested graphical settings page");
        }
        bool menuPrinted = false;
        frame.setQuickPrintAction([&](int id,bool prompt) { menuPrinted = id == frame.SelectedId() && !prompt; });
        wxCommandEvent printNow(wxEVT_MENU,CmdPrintNow); frame.GetEventHandler()->ProcessEvent(printNow);
        require(menuPrinted,"original Print Now menu uses immediate printing without an options dialog");
        frame.setQuickPrintAction({});
        require(frame.toolbar_->FindTool(CmdSave)->GetLabel() == "Save",
            "actual toolbar uses translated text without menu mnemonic marker");
        {
            require(frame.toolbar_->GetToolCount() == 41,"actual toolbar exposes all original actions and separators");
            size_t index = 0;
            for (const auto &button : originalToolbar()) {
                const auto *tool = frame.toolbar_->FindToolByIndex(int(index++));
                require(tool && (button.originalCommand ? tool->GetId() == nppCommandId(button.originalCommand) : tool->GetKind() == wxITEM_SEPARATOR),
                    "actual toolbar retains original command and separator order");
            }
            const auto imageHash = [](const wxBitmap &bitmap) {
                const auto image = bitmap.ConvertToImage();
                return std::hash<std::string_view>{}(std::string_view(
                    reinterpret_cast<const char *>(image.GetData()),size_t(image.GetWidth())*image.GetHeight()*3));
            };
            auto appearance = s; appearance.toolbarStyle = 1; frame.app_.setSettings(appearance);
            const auto regular = imageHash(frame.toolbar_->GetToolBitmap(CmdSave));
            {
                auto *save = frame.toolbar_->FindTool(CmdSave);
                const auto normal = save->GetBitmapFor(frame.toolbar_);
                save->SetState(save->GetState() | wxAUI_BUTTON_STATE_DISABLED);
                require(imageHash(save->GetCurrentBitmapFor(frame.toolbar_)) != imageHash(normal) &&
                    imageHash(save->GetCurrentBitmapFor(frame.toolbar_)) ==
                        imageHash(save->GetDisabledBitmapFor(frame.toolbar_)),
                    "disabled toolbar uses original disabled artwork instead of tinting normal artwork");
                wxBitmap rendered(normal.GetLogicalWidth()+8,normal.GetLogicalHeight()+8,32);
                wxMemoryDC dc(rendered); dc.SetBackground(*wxWHITE_BRUSH); dc.Clear();
                frame.toolbar_->GetArtProvider()->DrawButton(dc,frame.toolbar_,*save,
                    wxRect(0,0,rendered.GetLogicalWidth(),rendered.GetLogicalHeight()));
                dc.SelectObject(wxNullBitmap);
                require(rendered.ConvertToImage().IsOk(),"disabled toolbar artwork is drawn through actual toolbar art");
            }
            appearance.toolbarStyle = 3; frame.app_.setSettings(appearance);
            const auto filled = imageHash(frame.toolbar_->GetToolBitmap(CmdSave));
            require(regular != filled,"filled toolbar uses separate original artwork");
            const auto &saveButton = originalToolbar()[2];
            const auto variant = wxSystemSettings::GetAppearance().IsDark() ? 6 : 2;
            const auto bitmap = frame.toolbar_->GetToolBitmap(CmdSave);
            const auto expected = ToolbarImages::decode(bundledToolbarAsset(saveButton.resources[variant]),false,bitmap.GetWidth());
            require(saveButton.originalCommand == 41006 && expected.IsOk() && filled == imageHash(wxBitmap(expected)),
                "filled toolbar uses the original save icon matching the system appearance");
            appearance.toolbarStyle = 4; frame.app_.setSettings(appearance);
            require(frame.toolbar_->GetToolBitmap(CmdSave).GetLogicalSize() == frame.FromDIP(wxSize(32,32)),
                "large toolbar uses 32 logical pixels");
            frame.toolbar_->SetSize(0,0,220,50);
            require(frame.toolbar_->GetOverflowVisible() && !frame.toolbar_->GetToolFits(CmdMacroName),
                "narrow toolbar exposes overflow for commands outside visible width");
            frame.Layout();
            appearance.toolbarStyle = 0; appearance.toolbarHidden = {2,7}; frame.app_.setSettings(appearance);
            require(frame.toolbar_->GetToolCount() == 39 && !frame.toolbar_->FindTool(CmdSave) &&
                frame.toolbar_->GetToolBitmap(CmdNew).GetLogicalSize() == frame.FromDIP(wxSize(16,16)),
                "visibility removes the requested action and separator; standard bitmap remains 16 logical pixels");
            wxImage icons(16,16); icons.SetRGB(wxRect(0,0,16,16),233,17,59);
            icons.InitAlpha();
            const auto iconFolder = root/"custom-toolbar"; fs::create_directories(iconFolder);
            require(icons.SaveFile(wxString::FromUTF8((iconFolder/"new.ico").u8string()),wxBITMAP_TYPE_ICO),
                "create partial custom icon set");
            appearance.toolbarHidden.clear(); appearance.toolbarStyle = 1; appearance.toolbarIconDirectory = iconFolder.u8string();
            frame.app_.setSettings(appearance);
            const auto custom = frame.toolbar_->GetToolBitmap(CmdNew).ConvertToImage();
            require(custom.GetRed(0,0) == 233 && custom.GetGreen(0,0) == 17 && custom.GetBlue(0,0) == 59 &&
                frame.toolbar_->GetToolBitmap(CmdSave).IsOk(),
                ("partial custom icon set overrides present ICO and retains remaining built-ins: "+
                    std::to_string(custom.GetRed(0,0))+","+std::to_string(custom.GetGreen(0,0))+","+
                    std::to_string(custom.GetBlue(0,0))).c_str());
            SettingsDialog preferences(&frame,appearance,frame.shortcutCommands_);
            auto *visible = dynamic_cast<wxCheckListBox *>(preferences.FindWindowByName("toolbar_buttons"));
            require(visible && visible->GetCount() == 41,"toolbar configuration is available in the graphical settings");
            visible->Check(0,false);
            require(preferences.result().toolbarHidden == std::vector<int>({0}),
                "graphical toolbar visibility controls produce persisted settings");
            frame.app_.setSettings(s);
            auto enabled = [&](int command) {
                wxUpdateUIEvent event(command); frame.UpdateToolbarAction(event); return event.GetEnabled();
            };
            view->send(SCI_SETSEL,0,0);
            require(!enabled(CmdCopy) && !enabled(CmdMacroStop) && enabled(CmdMacroStart),
                "toolbar disables empty copy and inactive stop recording");
            view->send(SCI_SETSEL,0,4);
            require(enabled(CmdCopy),"toolbar enables copy for actual selection");
            wxCommandEvent wrap(wxEVT_TOOL,CmdWrap); frame.GetEventHandler()->ProcessEvent(wrap);
            wxUpdateUIEvent wrapState(CmdWrap); frame.UpdateToolbarAction(wrapState);
            require(wrapState.GetChecked() == !s.wrap && frame.app_.settings().wrap == !s.wrap,
                "real toolbar action reaches shared command and reflects checked state");
            frame.app_.setSettings(s);
        }
        frame.BrowserCommand(CmdBrowserPreview);
        require(launched == path && browser == s.browserPath,"browser preview keeps program path and file as separate arguments");
        SCNotification click{}; click.nmhdr.code = SCN_DOUBLECLICK; click.position = 15;
        frame.app_.refreshDecorations([view](unsigned m,uintptr_t w,intptr_t l) { return view->send(m,w,l); },frame.SelectedId());
        frame.app_.onNotify(frame.SelectedId(),&click);
        require(launched == "https://example.test/" && view->send(SCI_GETSELECTIONSTART) == 15 &&
            view->send(SCI_GETSELECTIONEND) == 15,"unmodified double click opens URL and clears transient word selection");
        s.menuVisible = false; frame.app_.setSettings(s);
        require(frame.wxFrame::GetMenuBar() == nullptr && frame.restoreView_->IsShown(),
            "hidden menu retains a usable restore button");
        s.menuVisible = true; frame.app_.setSettings(s);
        for (const auto &entry : {std::pair<int,int>{44100,CmdBrowserFirefox},{44101,CmdBrowserChrome},
            {44102,CmdBrowserEdge},{44103,CmdBrowserIE},{42075,CmdInternetSearch},{42076,CmdSearchEngine}})
            require(nppCommandId(entry.first) == entry.second,"original browser and engine commands migrate");
        const auto source = write("export.py","def sample():\n pass\n");
        frame.OpenInput(source);
        frame.QueueFunctionExport(frame.SelectedId(),source);
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(15);
        while (!frame.startupExports_.empty()) {
            frame.PollStartupAutomation(); wxTheApp->Yield(true);
            require(std::chrono::steady_clock::now() < deadline,"function export completes");
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        std::string output; require(readFileBounded(source+".result.json",1024,output,error) &&
            output == "{\"root\":\"export.py\",\"leaves\":[\"sample()\"]}",
            "actual startup exporter writes original filename, Python name and JSON schema");
        const auto mapSource = root/"export-map-source"; fs::create_directories(mapSource);
        require(writeFileAtomic((mapSource/"tasks.xml").u8string(),R"XML(<NotepadPlus><functionList>
            <parser id="mapped"><function mainExpr="TASK\s+\K\w+"/></parser></functionList></NotepadPlus>)XML",error),error.c_str());
        require(writeFileAtomic((mapSource/"overrideMap.xml").u8string(),R"XML(<NotepadPlus><functionList>
            <associationMap><association langID="22" id="tasks.xml"/></associationMap></functionList></NotepadPlus>)XML",
            error),error.c_str());
        require(frame.workspace_->importFunctionMap((mapSource/"overrideMap.xml").u8string(),error),error.c_str());
        fs::remove_all(mapSource);
        const auto mapped = write("export-mapped.py","TASK mapped\n");
        frame.OpenInput(mapped); frame.QueueFunctionExport(frame.SelectedId(),mapped);
        const auto mappedDeadline = std::chrono::steady_clock::now()+std::chrono::seconds(15);
        while (!frame.startupExports_.empty()) {
            frame.PollStartupAutomation(); wxTheApp->Yield(true);
            require(std::chrono::steady_clock::now() < mappedDeadline,"mapped function export completes");
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(readFileBounded(mapped+".result.json",1024,output,error) &&
            output == "{\"root\":\"export-mapped.py\",\"leaves\":[\"mapped\"]}",
            "actual exporter shares the graphical overrideMap import and copied rule resolver");
        bool printed = false; frame.setQuickPrintAction([&](int,bool prompt) { printed = !prompt; });
        frame.QuickPrint(frame.SelectedId()); require(printed,"quick print dispatch suppresses print dialog");
        frame.closing_ = true;
    }
    {
        TestHost host; App app(host); app.start();
        const auto path = write("paged.xml",xml);
        auto *disk = new DiskEditorFrame(host.parent,path,(root/"paged-cache").u8string(),false,false,0,1,&app);
        const auto await = [&](const std::function<bool()> &done) {
            const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(45);
            do {
                disk->poll(); wxTheApp->Yield(true);
                require(std::chrono::steady_clock::now() < deadline,"paged decoration finishes without blocking editing");
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            } while (!done());
        };
        await([&] { return !disk->busy() && disk->syntaxCurrent(); });
        disk->navigate(4); await([&] { return !disk->busy() && disk->markupReady(); });
        require(disk->editor()->send(SCI_INDICATORVALUEAT,TagIndicator,1) &&
            disk->editor()->send(SCI_INDICATORVALUEAT,AttributeIndicator,4),"paged opening tag and its attributes are highlighted");
        disk->navigate(xml.size()-3); await([&] { return !disk->busy() && disk->markupReady(); });
        const auto local = disk->editor()->send(SCI_GETCURRENTPOS);
        require(disk->editor()->send(SCI_INDICATORVALUEAT,TagIndicator,local),
            "far closing tag highlights its pair outside the current page");
        app.setGlobalReadOnly(true,true); disk->setUserReadOnly(true); disk->dispatchCommand(CmdReadOnly);
        require(disk->editor()->send(SCI_GETREADONLY),"paged editor cannot unlock a saving-forbidden instance");
        bool saved = true; disk->save(false,[&](bool success) { saved = success; });
        require(!saved,"paged direct save entrypoint enforces saving-forbidden mode");
        disk->detachSession(false); disk->Destroy(); wxTheApp->Yield(true);
    }
    {
        const auto state = root/"context-state";
        const auto menuPath = (state/"contextMenu.xml").u8string();
        {
            MainFrame frame(state.u8string(),false); frame.Show();
            wxCommandEvent edit(wxEVT_MENU,nppCommandId(48018)); frame.GetEventHandler()->ProcessEvent(edit);
            require(frame.CurrentFilePath() == menuPath && fs::exists(menuPath) &&
                frame.app_.activeText().find("ScintillaContextMenu") != std::string::npos,
                "actual settings menu creates and opens the effective contextMenu.xml");
            require(!frame.app_.settings().customContextMenu,
                "opening the context file does not apply unsaved menu edits");
            const std::string replacement = "<NotepadPlus><ScintillaContextMenu>"
                "<Item id=\"42003\" ItemNameAs=\"撤回修改\"/><Item id=\"42007\"/>"
                "</ScintillaContextMenu></NotepadPlus>";
            frame.GroupEditor(false)->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(replacement.c_str()));
            wxCommandEvent save(wxEVT_MENU,CmdSave); frame.GetEventHandler()->ProcessEvent(save);
            std::string disk;
            require(readFileBounded(menuPath,8192,disk,error) && disk == replacement &&
                !frame.app_.settings().customContextMenu,"saving context XML waits until the next startup to apply");
            frame.closing_ = true;
        }
        wxTheApp->ProcessPendingEvents();
        {
            MainFrame frame(state.u8string(),false); frame.Show();
            const auto &entries = frame.app_.settings().contextMenu;
            require(frame.app_.settings().customContextMenu && entries.size() == 2 &&
                entries[0].command == CmdUndo && entries[0].label == "撤回修改",
                "a fresh application instance reads saved context XML automatically");
            wxMenu menu;
            require(frame.BuildContextMenu(menu) && menu.GetMenuItemCount() == 2 &&
                menu.FindItemByPosition(0)->GetItemLabelText() == "撤回修改",
                "actual editor context menu uses the restarted configuration");
            frame.GroupEditor(false)->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>("hello"));
            wxCommandEvent selectAll(wxEVT_MENU,menu.FindItemByPosition(1)->GetId());
            menu.ProcessEvent(selectAll);
            require(frame.GroupEditor(false)->send(SCI_GETSELECTIONEND) == 5,
                "reloaded context menu dispatches the requested editor command");
            frame.GroupEditor(false)->send(SCI_SETSAVEPOINT);
            require(frame.MenuBar()->FindItem(CmdAbout)->GetItemLabelText() == "关于 NotepadSharp" &&
                frame.MenuBar()->FindItem(CmdCommandLineHelp) && frame.MenuBar()->FindItem(CmdDebugInfo),
                "Help exposes real application information commands with its own branding");
            for (const auto &link : std::vector<std::pair<int,std::string>>{
                {47001,"https://notepad-plus-plus.org/"},
                {47002,"https://github.com/notepad-plus-plus/notepad-plus-plus/"},
                {46301,"https://github.com/notepad-plus-plus/userDefinedLanguages"},
                {47003,"https://npp-user-manual.org/"},{47004,"https://community.notepad-plus-plus.org/"}}) {
                std::string url;
                frame.setWebLauncher([&](const std::string &target,const std::string &browser,std::string &) {
                    url = target; return browser.empty();
                });
                wxCommandEvent open(wxEVT_MENU,nppCommandId(link.first)); frame.GetEventHandler()->ProcessEvent(open);
                require(url == link.second,"Help links retain verified upstream destinations");
                frame.setWebLauncher({});
            }
            std::string udlFolder;
            frame.setFileLauncher([&](bool reveal,const std::string &path,std::string &) {
                if (!reveal) udlFolder = path; return !reveal;
            });
            wxCommandEvent directory(wxEVT_MENU,nppCommandId(46300)); frame.GetEventHandler()->ProcessEvent(directory);
            require(udlFolder == (state/"userDefineLangs").u8string() && fs::is_directory(fs::u8path(udlFolder)),
                "original UDL directory menu creates and opens the actual loaded directory");
            frame.setFileLauncher({});
            const auto checkDialog = [&](int command,const std::string &expected) {
                std::string contents,clipboard; bool readOnly = false;
                wxTheApp->CallAfter([&] {
                    auto *dialog = dynamic_cast<InformationDialog *>(
                        wxWindow::FindWindowByName("application_information",&frame));
                    if (!dialog) return;
                    auto *text = dynamic_cast<wxTextCtrl *>(wxWindow::FindWindowByName("information_text",dialog));
                    if (text) { contents = U(text->GetValue()); readOnly = !text->IsEditable(); }
                    if (auto *copy = dialog->FindWindow(wxID_COPY)) {
                        wxCommandEvent copied(wxEVT_BUTTON,wxID_COPY); copy->GetEventHandler()->ProcessEvent(copied);
                        if (wxTheClipboard->Open()) {
                            wxTextDataObject data;
                            if (wxTheClipboard->GetData(data)) clipboard = U(data.GetText());
                            wxTheClipboard->Close();
                        }
                    }
                    dialog->EndModal(wxID_OK);
                });
                wxCommandEvent event(wxEVT_MENU,command); frame.GetEventHandler()->ProcessEvent(event);
                require(readOnly && contents.find(expected) != std::string::npos && clipboard == contents,
                    "actual Help dialog displays read-only information and copies its complete contents");
            };
            checkDialog(CmdCommandLineHelp,startupHelpText());
            checkDialog(CmdDebugInfo,"Configuration: "+state.u8string());
            checkDialog(CmdAbout,"NotepadSharp " NOTEPADSHARP_VERSION);
            const auto path = write("help-paged.txt","paged help\n");
            auto *disk = frame.OpenDiskEditor(path,false);
            const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(45);
            while (disk->busy()) {
                disk->poll(); wxTheApp->Yield(true);
                require(std::chrono::steady_clock::now() < deadline,"paged Help target becomes ready");
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            checkDialog(CmdDebugInfo,"Paged documents: 1");
            checkDialog(CmdCommandLineHelp,"--line N / --line=N");
            require(writeFileAtomic(menuPath,"<broken context",error),error.c_str());
            require(!frame.LoadContextMenuConfiguration(error) &&
                frame.app_.settings().contextMenu[0].label == "撤回修改",
                "invalid startup XML preserves the last valid menu");
            require(frame.EditContextMenu(error) && frame.CurrentFilePath() == menuPath &&
                frame.app_.activeText() == "<broken context",
                "editing from a paged document opens the existing broken XML for repair without replacing it");
            const auto imported = write("import-replacement-context.xml",
                "<NotepadPlus><ScintillaContextMenu><Item id=\"42002\" ItemNameAs=\"新复制\"/>"
                "</ScintillaContextMenu></NotepadPlus>");
            frame.GroupEditor(false)->send(SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
            NppImportReport menuReport;
            require(!frame.importNppConfiguration(imported,menuReport,error) &&
                error.find("未保存") != std::string::npos,
                "import does not overwrite an effective menu file being edited");
            frame.GroupEditor(false)->send(SCI_UNDO);
            require(frame.importNppConfiguration(imported,menuReport,error) && menuReport.contextMenus,
                "context import synchronizes an already-created effective XML");
            EditorSettings importedSettings;
            require(readNppContextMenu(menuPath,importedSettings,{},error) &&
                importedSettings.contextMenu.size() == 1 && importedSettings.contextMenu[0].label == "新复制",
                "imported menu cannot be replaced by stale XML on the following restart");
            for (const auto &[id,page] : frame.diskDocs_) page->detachSession(false);
            frame.closing_ = true;
        }
    }
    std::puts("Visual and startup workflow tests passed");
}
