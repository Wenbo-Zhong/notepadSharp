#pragma once
#include "DocumentTitle.h"
#include "DelimiterSelection.h"
#include "EditorTextCursor.h"
#include "DiskNavigation.h"

inline void checkDelimiterAlgorithm() {
    struct Cursor {
        struct Scalar { uint32_t cp; uint64_t begin,end; };
        std::string value;
        uint64_t first() const { return 0; }
        uint64_t end() const { return value.size(); }
        Scalar at(uint64_t p) { return p >= end() ? Scalar{0,end(),end()} :
            Scalar{static_cast<unsigned char>(value[p]),p,p+1}; }
        Scalar before(uint64_t p) { return p ? at(p-1) : Scalar{0,0,0}; }
        uint64_t lineStart(uint64_t p) { while (p && value[p-1] != '\n') --p; return p; }
        uint64_t afterLine(uint64_t p) { while (p < end() && value[p++] != '\n') {} return p; }
    };
    // Exhaustively compare all small parenthesis sequences with the upstream
    // stack rule. This covers unmatched delimiters and clicks on either end.
    for (size_t length = 1;length <= 8;++length) for (size_t bits = 0;bits < (size_t(1)<<length);++bits) {
        Cursor text{std::string(length,'(')};
        for (size_t n = 0;n < length;++n) if (bits&(size_t(1)<<n)) text.value[n] = ')';
        for (size_t click = 0;click < length;++click) {
            DelimiterSelection expected;
            std::vector<size_t> opens;
            for (size_t n = 0;n < length;++n) {
                if (text.value[n] == '(') opens.push_back(n);
                else if (!opens.empty()) {
                    const auto left = opens.back(); opens.pop_back();
                    if (left <= click && n >= click && (!expected.found || left+1 > expected.anchor))
                        expected = {left+1,n,true};
                }
            }
            const auto actual = selectDelimitedText(text,click,'(',')',true);
            require(actual.found == expected.found && (!actual.found ||
                (actual.anchor == expected.anchor && actual.caret == expected.caret)),
                "streamed delimiter algorithm matches original nested pair rule");
        }
    }
    Cursor quoted{"\"a\\\"b\\\\\"c\""};
    const auto escaped = selectDelimitedText(quoted,4,'"','"',true);
    require(escaped.found && escaped.anchor == 1 && escaped.caret == 9,
        "quotes respect the original immediate-backslash escape rule");
    const auto onQuote = selectDelimitedText(quoted,0,'"','"',true);
    require(onQuote.found && onQuote.anchor == 1 && onQuote.caret == 0,
        "clicking an identical delimiter preserves original reverse selection");
    Cursor multiline{"(\nbody\n)"};
    require(!selectDelimitedText(multiline,3,'(',')',false).found &&
        selectDelimitedText(multiline,3,'(',')',true).found,"line scope and document scope differ as configured");
    Cursor nul{std::string("(ok)\0(later)",12)};
    require(selectDelimitedText(nul,2,'(',')',true).found &&
        !selectDelimitedText(nul,9,'(',')',true).found,
        "original NUL termination prevents selecting pairs beyond the first NUL");
    nul.value = std::string("(unfinished\0)",13);
    require(!selectDelimitedText(nul,4,'(',')',true).found,
        "original NUL termination stops matching a closing delimiter");
    Cursor high{"ébody中"};
    const auto bytePair = selectDelimitedText(high,4,0xc3,0xad,true);
    require(bytePair.found && bytePair.anchor == 1 && bytePair.caret == 8,
        "non-ASCII delimiter preferences match UTF8 bytes rather than Unicode scalars");
}

inline void runAdditionalParityTests(const std::filesystem::path &temp) {
    checkDelimiterAlgorithm();
    namespace fs = std::filesystem;
    const auto root = temp/"additional-parity"; fs::create_directories(root);
    std::string error;
    const auto config = root/"config.xml";
    require(writeFileAtomic(config.u8string(),R"XML(<NotepadPlus><GUIConfigs>
        <GUIConfig name="titleBar" short="yes"/>
        <GUIConfig name="delimiterSelection" leftmostDelimiter="91" rightmostDelimiter="93" delimiterSelectionOnEntireDocument="yes"/>
        </GUIConfigs></NotepadPlus>)XML",error),"write original short-title configuration");
    EditorSettings settings; NppImportReport report;
    require(readNppConfiguration(config.u8string(),settings,error,nullptr,&report) &&
        settings.shortTitleBar && settings.leftDelimiter == '[' && settings.rightDelimiter == ']' &&
        settings.delimiterEntireDocument && report.omitted.empty(),"original title and delimiter preferences import without omissions");
    const auto saved = root/"settings.nsp"; EditorSettings reopened;
    require(saveSettings(saved.u8string(),settings) && loadSettings(saved.u8string(),reopened) &&
        reopened.shortTitleBar && reopened.leftDelimiter == '[' && reopened.rightDelimiter == ']' &&
        reopened.delimiterEntireDocument,"title and delimiter preferences survive restart");
    {
        TestHost host; host.configPath = (root/"named-state").u8string();
        App app(host); host.observer = &app; app.start(false);
        require(app.documents()[0].name == "new 1","first untitled buffer uses original numbering");
        const auto first = app.activeDocument();
        app.onCommand(CmdNew); const auto second = app.activeDocument();
        app.onCommand(CmdNew); const auto third = app.activeDocument();
        require(app.documents()[1].name == "new 2" && app.documents()[2].name == "new 3",
            "concurrent untitled buffers have distinct original names");
        app.onTabChanged(second); app.onCommand(CmdClose); app.onCommand(CmdNew);
        require(app.documents().back().name == "new 2","closing an untitled tab releases its smallest number");
        app.onTabChanged(first); host.text("int retained;\n"); host.type('!');
        const auto before = host.text(); const auto undo = host.sci(SCI_CANUNDO);
        host.renameTabName = "  重命名😀.cpp  "; host.acceptTabRename = true;
        app.onCommand(CmdRenameFile);
        require(app.toolContext().file.empty() && app.toolContext().bufferName == "重命名😀.cpp" &&
            host.text() == before && host.sci(SCI_CANUNDO) == undo && app.documents()[0].modified &&
            app.documentSyntax(first).lexer == "cpp",
            "actual rename command changes buffer identity and automatic language without changing data or undo");
        require(app.renameActiveTab("new 1.cpp"),"rename keeps a numbered prefix with an extension");
        app.onCommand(CmdNew);
        require(app.toolContext().bufferName == "new 4","renamed numbered prefix reserves its original used number");
        app.onCommand(CmdClose); app.onTabChanged(first);
        require(app.renameActiveTab("重命名😀.cpp"),"restore the original renamed buffer identity");
        std::string emojis;
        for (int n = 0;n < 31;++n) emojis += "😀";
        require(!app.renameActiveTab(emojis+"😀") && app.renameActiveTab(emojis+"a") &&
            app.renameActiveTab("重命名😀.cpp"),"rename length follows the original 63 UTF16-unit limit");
        for (const auto &[name,lexer] : std::vector<std::pair<std::string,std::string>>{
            {"GNUmakefile","makefile"},{"CMAKELists.txt","cmake"},{"SConstruct","python"},
            {"SConscript","python"},{"wscript","python"},{"Rakefile","ruby"},{"Vagrantfile","ruby"},
            {"crontab","bash"},{"PKGBUILD","bash"},{"APKBUILD","bash"}})
            require(app.renameActiveTab(name) && app.documentSyntax(first).lexer == lexer,
                ("original special filename selects the correct automatic language: "+name).c_str());
        require(app.renameActiveTab("重命名😀.cpp"),"restore the named C++ buffer after special-name language checks");
        ExternalTool original; original.name = "variables";
        original.commandLine = "program \"$(FULL_CURRENT_PATH)\" \"$(FILE_NAME)\" \"$(NAME_PART)\" \"$(EXT_PART)\" \"$(CURRENT_DIRECTORY)\"";
        ToolInvocation invocation;
        require(expandTool(original,app.toolContext(),invocation,error) && invocation.argv ==
            std::vector<std::string>{"program","重命名😀.cpp","重命名😀.cpp","重命名😀",".cpp",""},
            "renamed unsaved buffer supplies all original file variables");
        app.onCommand(CmdCopyFileName);
        require(host.lastCopy == "重命名😀.cpp","copy filename includes the renamed unsaved identity");
        app.onTabChanged(third);
        require(!app.renameActiveTab("重命名😀.CPP") && !app.renameActiveTab(" \t ") &&
            !app.renameActiveTab("reserved?.txt") && !app.renameActiveTab(std::string(64,'a')),
            "rename rejects case-insensitive duplicates, empty names, reserved characters and excessive length");
        require(app.renameActiveTab("Ä.PY"),"rename supports non-ASCII names");
        app.onCommand(static_cast<Command>(CmdLanguageBase+languageChoiceForIdentity("java")));
        require(app.renameActiveTab("manual.py") && app.documentSyntax(third).lexer == "cpp" &&
            app.documents()[1].language == "java","renaming preserves a language explicitly selected from the menu");
        app.onCommand(CmdLanguageBase);
        require(app.renameActiveTab("Ä.PY") && app.documentSyntax(third).lexer == "python",
            "automatic language follows the renamed buffer after returning to automatic mode");
        app.onTabChanged(first);
        require(!app.renameActiveTab("ä.py") && app.toolContext().bufferName == "重命名😀.cpp",
            "duplicate names use Unicode case comparison independently of filesystem case rules");
        host.acceptTabRename = false; host.renameTabName = "cancelled.txt"; app.onCommand(CmdRenameFile);
        require(app.toolContext().bufferName == "重命名😀.cpp","cancelled rename preserves the complete buffer identity");
        host.savePath = (root/"named-session.nss").u8string(); app.onCommand(CmdSaveSession);
        require(fs::is_regular_file(fs::u8path(host.savePath)),"save renamed unsaved buffers in a portable session");
        host.openPath = host.savePath; app.onCommand(CmdLoadSession);
        require(app.documents().size() == 3 && app.toolContext().bufferName == "重命名😀.cpp" &&
            host.text() == before && app.documentSyntax(app.activeDocument()).lexer == "cpp",
            "portable session restores unsaved names, selected buffer, content and automatic language");
        host.savePath = (root/"saved-name.cpp").u8string(); app.onCommand(CmdSave);
        require(host.lastSaveSuggestion == "重命名😀.cpp" && app.toolContext().bufferName == "saved-name.cpp" &&
            app.toolContext().file == host.savePath && !app.documents()[0].modified,
            "first save suggests the current buffer name then replaces it with the real saved identity");
        auto translated = app.settings();
        translated.dialogTranslations["MiscStrings/tab-untitled-string"].attributes["value"] = "新文件";
        require(app.setSettings(translated),"apply original localized untitled prefix");
        app.onCommand(CmdNew);
        require(app.toolContext().bufferName == "新文件1","new buffers use the current original MiscStrings prefix");
        auto defaults = app.settings(); defaults.defaultLanguage = languageChoiceForIdentity("java");
        require(app.setSettings(defaults),"select a default language for newly created buffers");
        app.onCommand(CmdNew);
        require(app.documents().back().language == "java" && app.renameActiveTab("default-language.py") &&
            app.documentSyntax(app.activeDocument()).lexer == "python",
            "default new-document language does not override original automatic detection after renaming");
        app.onCommand(static_cast<Command>(CmdLanguageBase+languageChoiceForIdentity("java")));
        require(app.renameActiveTab("manual-language.txt") && app.documents().back().language == "java",
            "explicit menu language remains distinct from the new-document default");
        std::ostringstream oldSession;
        oldSession << "NotepadSharpSession8\n12 400 0 0 0 1 0 0\n1 1 0\n"
            "\"\" \"UTF-8\" 0 0 2 -1 \"\" 0 0 -1 \"backward compatible\" 0\n"
            "AutoComplete 1\nRecentFiles 0\nPagedViews9 0\nOrdinaryViews1 1\n";
        SessionViews oldViews;
        for (auto &view : oldViews.views) view.selections.push_back({});
        require(writeCustomLanguages(oldSession,{},app.settings().resources) && writeSessionViews(oldSession,oldViews),
            "construct the previous session version with its original view format");
        host.openPath = (root/"old-session.nss").u8string();
        require(writeFileAtomic(host.openPath,oldSession.str(),error),"write previous-version session fixture");
        app.onCommand(CmdLoadSession);
        require(app.documents().size() == 1 && app.toolContext().bufferName == "新文件1" &&
            host.text() == "backward compatible","previous unnamed sessions still restore and receive an original localized name");
        const auto duplicate = root/"duplicate-session.nss";
        require(writeFileAtomic(duplicate.u8string(),
            "NotepadSharpSession9\n12 400 0 0 0 1 0 0\n1 2 0\n"
            "\"\" \"UTF-8\" 0 0 2 -1 \"\" 0 0 -1 \"first\" 0 \"duplicate\" 1\n"
            "\"\" \"UTF-8\" 0 0 2 -1 \"\" 0 0 -1 \"second\" 0 \"DUPLICATE\" 1\n",error),
            "write a session with colliding unnamed identities");
        host.openPath = duplicate.u8string(); app.onCommand(CmdLoadSession);
        require(app.documents().size() == 1 && host.text() == "backward compatible" &&
            app.toolContext().bufferName == "新文件1","invalid duplicate-name session leaves current work unchanged");
    }
    settings.dialogTranslations["Preference/MISC"].items[6331] = "Translated short title";
    settings.dialogTranslations["Preference/Delimiter"].items[6256] = "Translated multiline";
    {
        SettingsDialog dialog(nullptr,settings,{});
        auto *check = dynamic_cast<wxCheckBox *>(dialog.FindWindowByName("short_title_bar",&dialog));
        require(check && check->GetValue() && check->GetLabel() == "Translated short title",
            "short-title graphical control uses original language identity");
        check->SetValue(false);
        require(!dialog.result().shortTitleBar,"graphical short-title control updates the saved setting");
        auto *left = dynamic_cast<wxTextCtrl *>(dialog.FindWindowByName("delimiter_open",&dialog));
        auto *right = dynamic_cast<wxTextCtrl *>(dialog.FindWindowByName("delimiter_close",&dialog));
        auto *entire = dynamic_cast<wxCheckBox *>(dialog.FindWindowByName("delimiter_entire_document",&dialog));
        require(left && right && entire && left->GetValue() == "[" && right->GetValue() == "]" &&
            entire->GetLabel() == "Translated multiline","delimiter controls load original settings and language IDs");
        left->SetValue("("); right->SetValue(")"); entire->SetValue(false);
        const auto edited = dialog.result();
        require(edited.leftDelimiter == '(' && edited.rightDelimiter == ')' && !edited.delimiterEntireDocument,
            "graphical delimiter controls update independently");
    }
    {
        MainFrame named((root/"named-window-state").u8string(),false); named.Show();
        named.timer_.Stop(); named.checkpoint_.Stop();
        struct FailedNamedWindow {
            MainFrame &frame; int exceptions = std::uncaught_exceptions();
            ~FailedNamedWindow() { if (std::uncaught_exceptions() > exceptions) frame.closing_ = true; }
        } failed{named};
        auto settings = named.app_.settings();
        settings.dialogTranslations["MiscStrings/tabrename-title"].attributes["value"] = "Translated rename";
        settings.dialogTranslations["MiscStrings/tabrename-newname"].attributes["value"] = "Translated name";
        settings.dialogTranslations["@NativeLanguage"].attributes["RTL"] = "yes";
        require(named.app_.setSettings(settings),"translate the real rename-tab window");
        struct RenameHook final : wxModalDialogHook {
            std::string expected,value;
            int action = wxID_OK,entered = 0;
            int Enter(wxDialog *dialog) override {
                auto *entry = dynamic_cast<wxTextEntryDialog *>(dialog);
                if (!entry || entry->GetTitle() != "Translated rename" || entry->GetValue() != W(expected) ||
                    entry->GetLayoutDirection() != wxLayout_RightToLeft ||
                    entry->GetTextValidator()->GetCharExcludes().Find('?') == wxNOT_FOUND)
                    std::fprintf(stderr,"[rename-window] title=%s expected=%s value=%s direction=%d filter-count=%zu question=%d\n",
                        U(dialog->GetTitle()).c_str(),expected.c_str(),entry ? U(entry->GetValue()).c_str() : "<not text>",
                        dialog->GetLayoutDirection(),entry ? entry->GetTextValidator()->GetCharExcludes().size() : 0,
                        entry ? entry->GetTextValidator()->GetCharExcludes().Find('?') : -1);
                require(entry && entry->GetTitle() == "Translated rename" &&
                    entry->GetValue() == W(expected) && entry->GetLayoutDirection() == wxLayout_RightToLeft &&
                    entry->GetTextValidator()->GetCharExcludes().Find('?') != wxNOT_FOUND,
                    "actual rename window loads translated title, current name, RTL and reserved-character filter");
                entry->SetValue(W(value)); ++entered; return action;
            }
        } hook;
        const auto id = named.app_.activeDocument();
        named.send(id,SCI_SETTEXT,0,reinterpret_cast<intptr_t>("int preserved;\n"));
        hook.expected = "new 1"; hook.value = "  renamed.cpp  "; hook.Register();
        wxCommandEvent rename(wxEVT_MENU,CmdRenameFile); named.GetEventHandler()->ProcessEvent(rename);
        require(named.app_.toolContext().file.empty() && named.app_.toolContext().bufferName == "renamed.cpp" &&
            named.app_.activeText() == "int preserved;\n" && named.GetTitle() == "*renamed.cpp - NotepadSharp",
            "real File Rename menu renames an unsaved tab and preserves its content and dirty title");
        hook.expected = "renamed.cpp"; hook.value = "cancelled"; hook.action = wxID_CANCEL;
        named.GetEventHandler()->ProcessEvent(rename);
        require(hook.entered == 2 && named.app_.toolContext().bufferName == "renamed.cpp",
            "real rename menu cancellation preserves the tab name");
        named.send(id,SCI_SETSAVEPOINT,0,0);
        const auto backup = root/"paged-unnamed-backup";
        const auto session = root/"paged-unnamed.xml";
        std::string large = "int preserved;\n"; large.append(700000,' ');
        require(writeFileAtomic(backup.u8string(),large,error) &&
            writeFileAtomic(session.u8string(),"<NotepadPlus><Session><mainView><File filename=\"paged-draft.cpp\" "
                "backupFilePath=\"paged-unnamed-backup\" lang=\"C++\" untitleTabRenamed=\"yes\"/></mainView></Session></NotepadPlus>",error),
            "create large original unnamed GUI session");
        settings = named.app_.settings(); settings.resources.sessionMetadataMiB = 1;
        require(named.app_.setSettings(settings) && named.app_.importNppSession(session.u8string(),true,error),
            ("restore a large unnamed buffer through the real main window: "+error).c_str());
        const auto await = [&] {
            const auto until = std::chrono::steady_clock::now()+std::chrono::seconds(30);
            while (std::any_of(named.diskDocs_.begin(),named.diskDocs_.end(),[](const auto &item) { return item.second->busy(); }) &&
                std::chrono::steady_clock::now() < until) {
                wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            require(std::none_of(named.diskDocs_.begin(),named.diskDocs_.end(),[](const auto &item) { return item.second->busy(); }),
                "unnamed paged GUI operation completes");
        };
        await(); auto *disk = named.ActiveDisk();
        require(disk && disk->path().empty() && disk->bufferName() == "paged-draft.cpp" &&
            named.GetTitle() == "*paged-draft.cpp [分页] - NotepadSharp" &&
            named.CurrentToolContext(error).bufferName == "paged-draft.cpp" && error.empty(),
            "actual paged title and Run variables retain an unnamed buffer identity");
        hook.expected = "paged-draft.cpp"; hook.value = "paged-renamed.py"; hook.action = wxID_OK;
        named.GetEventHandler()->ProcessEvent(rename); await();
        require(disk->path().empty() && disk->bufferName() == "paged-renamed.py" &&
            disk->sessionState().tabRenamed && disk->sessionState().syntax.lexer == "python",
            "real paged Rename menu updates the name, session and language without writing a source file");
        wxCommandEvent manual(wxEVT_MENU,CmdLanguageBase+languageChoiceForIdentity("java"));
        named.GetEventHandler()->ProcessEvent(manual); await();
        hook.expected = "paged-renamed.py"; hook.value = "manual-paged.txt";
        named.GetEventHandler()->ProcessEvent(rename); await();
        require(disk->sessionState().syntax.lexer == "cpp" && disk->apiLanguage() == "java",
            "paged renaming preserves a language explicitly selected from its actual menu");
        wxCommandEvent automatic(wxEVT_MENU,CmdLanguageBase);
        named.GetEventHandler()->ProcessEvent(automatic); await();
        hook.expected = "manual-paged.txt"; hook.value = "paged-renamed.py";
        named.GetEventHandler()->ProcessEvent(rename); await();
        require(disk->sessionState().syntax.lexer == "python","paged automatic language follows its current unsaved name");
        hook.Unregister();
        const auto archive = root/"unnamed-paged.nss";
        named.fileDialogHandler_ = [&](const auto &request) {
            require(request.save,"paged portable session uses the save workflow");
            WorkflowDialogResult result; result.accepted = true; result.paths = {archive.u8string()}; return result;
        };
        named.app_.onCommand(CmdSaveSession);
        require(fs::is_regular_file(archive),"portable session writes large unnamed buffer and its current name");
        const auto target = root/"saved-paged.py";
        named.fileDialogHandler_ = [&](const auto &request) {
            require(request.save && request.name == "paged-renamed.py",
                "first paged save suggests the renamed unsaved buffer identity");
            WorkflowDialogResult result; result.accepted = true; result.paths = {target.u8string()}; return result;
        };
        disk->save(); await();
        require(disk->path() == target.u8string() && disk->bufferName() == "saved-paged.py" &&
            !disk->hasUnsavedChanges() && fs::file_size(target) == large.size(),
            "first paged save writes the complete buffer and switches to its actual saved path");
        named.fileDialogHandler_ = [&](const auto &request) {
            require(!request.save,"load portable session uses the open workflow");
            WorkflowDialogResult result; result.accepted = true; result.paths = {archive.u8string()}; return result;
        };
        named.app_.onCommand(CmdLoadSession); await(); disk = named.ActiveDisk();
        require(disk && disk->path().empty() && disk->bufferName() == "paged-renamed.py" &&
            disk->hasUnsavedChanges() && disk->document()->size() == large.size() &&
            disk->sessionState().tabRenamed && disk->sessionState().syntax.lexer == "python",
            "portable session reload restores the large unsaved renamed buffer and language");
        disk->detachSession(false);
    }
    MainFrame frame((root/"state").u8string(),false); frame.Show();
    struct Clean {
        MainFrame &frame;
        ~Clean() { for (const auto &doc : frame.app_.documents()) frame.send(doc.id,SCI_SETSAVEPOINT,0,0); }
    } clean{frame};
    frame.startupTitle_ = "Additional title";
    const auto unnamed = frame.app_.activeDocument();
    frame.send(unnamed,SCI_SETTEXT,0,reinterpret_cast<intptr_t>("未保存内容"));
    frame.app_.onCommand(CmdPinTab);
    const auto context = frame.CurrentToolContext(error);
    require(error.empty() && context.file.empty() && context.bufferName == "new 1",
        "actual modified pinned tab supplies a plain unsaved buffer identity");
    ExternalTool tool; tool.name = "Run"; tool.commandLine =
        "\"$(NPP_FULL_FILE_PATH)\" --external-tool-fixture \"$(FULL_CURRENT_PATH)\" \"$(FILE_NAME)\" "
        "\"$(NAME_PART)\" \"$(EXT_PART)\" \"$(CURRENT_DIRECTORY)\"";
    ToolInvocation invocation;
    require(expandTool(tool,context,invocation,error) &&
        invocation.argv.size() == 7 && invocation.argv[2] == "new 1" && invocation.argv[3] == "new 1" &&
        invocation.argv[4] == "new 1" && invocation.argv[5].empty() && invocation.argv[6].empty(),
        "real unsaved tab expands all five original file variables");
    ToolSession session;
    require(session.start(invocation,error),"launch original Run with actual unsaved tab variables");
    const auto until = std::chrono::steady_clock::now()+std::chrono::seconds(10);
    while (!session.finished() && std::chrono::steady_clock::now() < until) {
        wxYieldIfNeeded(); session.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    require(session.finished() && session.exitCode() == 7 && session.output().find("new 1") != std::string::npos,
        "actual Run child receives unsaved identity without requiring a saved file");
    require(frame.GetTitle() == "*new 1 - NotepadSharp - Additional title",
        "unsaved window title keeps dirty prefix and additional title without pinned tab decoration");
    const auto path = root/"ordinary file.txt";
    require(writeFileAtomic(path.u8string(),"ordinary\n",error),"write ordinary title fixture");
    frame.app_.openPath(path.u8string()); const auto ordinary = frame.app_.activeDocument();
    require(frame.GetTitle() == W(path.u8string()+" - NotepadSharp - Additional title"),
        "ordinary full title shows the actual saved path");
    const auto tab = frame.tabTitles_.at(ordinary);
    settings = frame.app_.settings(); settings.shortTitleBar = true;
    require(frame.app_.setSettings(settings) &&
        frame.GetTitle() == "ordinary file.txt - NotepadSharp - Additional title" && frame.tabTitles_.at(ordinary) == tab,
        "ordinary title changes immediately while tab name stays unchanged");
    frame.send(ordinary,SCI_APPENDTEXT,1,reinterpret_cast<intptr_t>("!"));
    require(frame.GetTitle().StartsWith("*ordinary file.txt"),"ordinary title keeps the dirty prefix");
    auto *disk = frame.OpenDiskEditor(path.u8string(),false);
    require(disk,"open paged title fixture");
    const auto ready = std::chrono::steady_clock::now()+std::chrono::seconds(30);
    while (disk->busy() && std::chrono::steady_clock::now() < ready) {
        wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
    require(!disk->busy() && frame.GetTitle() == "ordinary file.txt [分页] - NotepadSharp - Additional title",
        "paged short title uses the same preference and additional title");
    settings.shortTitleBar = false;
    require(frame.app_.setSettings(settings) &&
        frame.GetTitle() == W(path.u8string()+" [分页] - NotepadSharp - Additional title"),
        "paged title switches immediately to full path");
    frame.SelectDocument(ordinary);
    require(frame.GetTitle() == W("*"+path.u8string()+" - NotepadSharp - Additional title"),
        "switching back to ordinary tab preserves full path, dirty flag and extra title");
    settings = frame.app_.settings();
    settings.leftDelimiter = '('; settings.rightDelimiter = ')'; settings.delimiterEntireDocument = true;
    require(frame.app_.setSettings(settings),"enable full document delimiter selection");
    const std::string nested = "前缀(outer\n(inner中文)\ntail)后缀";
    frame.send(ordinary,SCI_SETTEXT,0,reinterpret_cast<intptr_t>(nested.c_str()));
    const auto inner = nested.find("(inner"),innerEnd = nested.find(')',inner);
    auto *ordinaryView = frame.docs_.at(ordinary)->activeView();
    ordinaryView->send(SCI_SETSELECTION,0,1);
    ordinaryView->send(SCI_ADDSELECTION,3,2);
    ordinaryView->send(SCI_SETMAINSELECTION,0);
    wxStyledTextEvent clicked(wxEVT_STC_DOUBLECLICK,ordinaryView->GetId());
    clicked.SetEventObject(ordinaryView); clicked.SetModifiers(SCMOD_CTRL); clicked.SetPosition(inner+3);
    ordinaryView->GetEventHandler()->ProcessEvent(clicked);
    require(frame.send(ordinary,SCI_GETANCHOR,0,0) == static_cast<intptr_t>(inner+1) &&
        frame.send(ordinary,SCI_GETCURRENTPOS,0,0) == static_cast<intptr_t>(innerEnd),
        "real ordinary double click selects the nearest nested delimiters");
    require(ordinaryView->send(SCI_GETSELECTIONS) == 2 &&
        ordinaryView->send(SCI_GETSELECTIONNSTART,1) == 2 &&
        ordinaryView->send(SCI_GETSELECTIONNEND,1) == 3,
        "ordinary delimiter selection updates only the main selection");
    clicked.SetPosition(-1); frame.send(ordinary,SCI_GOTOPOS,nested.find("tail"),0);
    ordinaryView->GetEventHandler()->ProcessEvent(clicked);
    require(frame.send(ordinary,SCI_GETANCHOR,0,0) == static_cast<intptr_t>(nested.find('(')+1) &&
        frame.send(ordinary,SCI_GETCURRENTPOS,0,0) == static_cast<intptr_t>(nested.rfind(')')),
        "negative click position uses caret and selects across ordinary lines");
    settings.delimiterEntireDocument = false; require(frame.app_.setSettings(settings),"restore single line delimiter scope");
    frame.send(ordinary,SCI_SETSEL,0,1);
    clicked.SetPosition(nested.find("tail")); ordinaryView->GetEventHandler()->ProcessEvent(clicked);
    require(frame.send(ordinary,SCI_GETANCHOR,0,0) == 0 && frame.send(ordinary,SCI_GETCURRENTPOS,0,0) == 1,
        "unmatched line selection preserves the ordinary selection");
    settings.delimiterEntireDocument = true; require(frame.app_.setSettings(settings),"enable paged delimiter scope");
    {
        settings.leftDelimiter = 0xc3; settings.rightDelimiter = 0xad;
        require(frame.app_.setSettings(settings),"enable original high-byte delimiters");
        const std::string value = "ébody中";
        frame.send(ordinary,SCI_SETTEXT,0,reinterpret_cast<intptr_t>(value.c_str()));
        clicked.SetPosition(4); ordinaryView->GetEventHandler()->ProcessEvent(clicked);
        require(frame.send(ordinary,SCI_GETANCHOR,0,0) == 1 && frame.send(ordinary,SCI_GETCURRENTPOS,0,0) == 8,
            "actual ordinary editor retains original UTF8 byte selection endpoints");
        settings.leftDelimiter = '('; settings.rightDelimiter = ')';
        require(frame.app_.setSettings(settings),"restore parentheses for paged selection");
        const std::string valueWithNul("(ok)\0(later)",12);
        frame.send(ordinary,SCI_CLEARALL,0,0);
        frame.send(ordinary,SCI_APPENDTEXT,valueWithNul.size(),reinterpret_cast<intptr_t>(valueWithNul.data()));
        frame.send(ordinary,SCI_SETSEL,0,3);
        clicked.SetPosition(9); ordinaryView->GetEventHandler()->ProcessEvent(clicked);
        require(frame.send(ordinary,SCI_GETANCHOR,0,0) == 0 && frame.send(ordinary,SCI_GETCURRENTPOS,0,0) == 3,
            "actual ordinary editor preserves selection for a click after NUL");
    }
    const auto awaitDisk = [&](DiskEditorFrame *target) {
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (target->busy() && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(!target->busy(),"paged delimiter operation completes");
    };
    {
        settings.leftDelimiter = 0xc3; settings.rightDelimiter = 0xad;
        require(frame.app_.setSettings(settings),"enable high byte delimiters for the actual paged editor");
        const auto file = root/"delimiter-high-byte.txt";
        require(writeFileAtomic(file.u8string(),"ébody中",error),"write UTF8 byte delimiter fixture");
        auto *target = frame.OpenDiskEditor(file.u8string(),false); require(target,"open UTF8 byte delimiter fixture");
        awaitDisk(target); auto *view = target->views()->activeView();
        wxStyledTextEvent event(wxEVT_STC_DOUBLECLICK,view->GetId());
        event.SetEventObject(view); event.SetModifiers(SCMOD_CTRL); event.SetPosition(4);
        view->GetEventHandler()->ProcessEvent(event); awaitDisk(target);
        require(target->selectionAnchor() == 1 && target->selectionCaret() == 8 &&
            view->send(SCI_GETANCHOR) == 1 && view->send(SCI_GETCURRENTPOS) == 8,
            "actual UTF8 paged editor preserves byte endpoints inside multibyte characters");
        settings.leftDelimiter = '('; settings.rightDelimiter = ')';
        require(frame.app_.setSettings(settings),"restore parentheses after high byte paged selection");
    }
    for (const auto &encoding : {"UTF-8","UTF-16 LE","UTF-32 LE"}) {
        std::string bytes; DiskDocument::Progress progress;
        const std::string text = "("+std::string(80000,'a')+")";
        require(TextEncoding::encode(text,encoding,bytes,error),"encode bounded source-coordinate delimiter fixture");
        const auto file = root/(std::string("delimiter-coordinate-")+encoding+".txt");
        require(writeFileAtomic(file.u8string(),bytes,error),"write bounded source-coordinate delimiter fixture");
        auto document = DiskDocument::open(file.u8string(),(root/"coordinate-cache").u8string(),progress,error);
        require(document != nullptr,"open bounded source-coordinate delimiter fixture");
        uint64_t rawClick = 0,rawEnd = 0;
        require(document->sourcePosition(50000,rawClick,progress,error) &&
            document->sourcePosition(80001,rawEnd,progress,error),"map cross-window encoded click and closing delimiter");
        DelimiterSelection selected;
        require(diskDelimiterSelection(*document,rawClick,'(',')',true,selected,progress,error) && selected.found &&
            selected.caret == rawEnd,"bounded UTF8 window covers a click in UTF8 UTF16 and UTF32 source coordinates");
        std::string nulBytes;
        require(TextEncoding::encode(std::string("(ok)\0(after)",12),encoding,nulBytes,error) &&
            document->replace(document->contentStart(),document->size()-document->contentStart(),
                nulBytes.substr(document->contentStart()),error),"prepare encoded NUL selection fixture");
        require(document->sourcePosition(9,rawClick,progress,error) &&
            diskDelimiterSelection(*document,rawClick,'(',')',true,selected,progress,error) && !selected.found,
            "encoded paged selection respects original NUL termination");
    }
    for (const auto &encoding : std::vector<std::string>{"UTF-8","UTF-16 LE","Windows-1252"}) {
        const auto text = encoding == "Windows-1252" ? std::string("préfixe(outer\n(inner)\ntail)suffix") : nested;
        std::string bytes;
        require(TextEncoding::encode(text,encoding,bytes,error),"encode paged delimiter fixture");
        const auto file = root/("delimiter-"+std::to_string(bytes.size())+".txt");
        require(writeFileAtomic(file.u8string(),bytes,error),"write paged encoded delimiter fixture");
        auto *target = frame.OpenDiskEditor(file.u8string(),false); require(target,"open paged encoded delimiter fixture");
        awaitDisk(target);
        if (encoding == "Windows-1252") { target->reinterpretAs(encoding); awaitDisk(target); }
        auto *view = target->views()->activeView();
        const auto secondary = text.find("outer");
        view->send(SCI_SETSELECTION,0,1);
        view->send(SCI_ADDSELECTION,secondary+2,secondary); view->send(SCI_SETMAINSELECTION,0);
        wxStyledTextEvent event(wxEVT_STC_DOUBLECLICK,view->GetId());
        event.SetEventObject(view); event.SetModifiers(SCMOD_CTRL); event.SetPosition(text.find("(inner")+3);
        view->GetEventHandler()->ProcessEvent(event); awaitDisk(target);
        std::string prefix,through;
        const auto begin = text.find("(inner")+1,end = text.find(')',begin);
        require(encodeDiskFragment(text.substr(0,begin),target->document()->encoding(),prefix,error) &&
            encodeDiskFragment(text.substr(0,end),target->document()->encoding(),through,error),
            "map delimiter UTF8 positions to original encoded bytes");
        const auto bom = target->document()->contentStart();
        require(target->selectionAnchor() == bom+prefix.size() && target->selectionCaret() == bom+through.size(),
            ("real paged double click maps selection for "+encoding).c_str());
        require(view->send(SCI_GETSELECTIONS) == 2 && view->send(SCI_GETSELECTIONNSTART,1) == static_cast<intptr_t>(secondary) &&
            view->send(SCI_GETSELECTIONNEND,1) == static_cast<intptr_t>(secondary+2),
            ("paged delimiter selection preserves the secondary selection for "+encoding).c_str());
        view->send(SCI_CLEARSELECTIONS);
        view->send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>("(draft changed)\n"));
        event.SetPosition(5); view->GetEventHandler()->ProcessEvent(event); awaitDisk(target);
        require(encodeDiskFragment("(draft changed",target->document()->encoding(),through,error) &&
            encodeDiskFragment("(",target->document()->encoding(),prefix,error),
            "map uncommitted page delimiter positions");
        require(target->selectionAnchor() == bom+prefix.size() && target->selectionCaret() == bom+through.size(),
            "paged double click includes the uncommitted page draft");
    }
    const auto spanningFile = root/"delimiter-across-pages.txt";
    const std::string spanning = "("+std::string(DiskDocument::PageBytes*3,'a')+")";
    require(writeFileAtomic(spanningFile.u8string(),spanning,error),"write cross-page delimiter fixture");
    auto *spanningDisk = frame.OpenDiskEditor(spanningFile.u8string(),false); require(spanningDisk,"open cross-page delimiter fixture");
    awaitDisk(spanningDisk);
    spanningDisk->navigate(DiskDocument::PageBytes+20); awaitDisk(spanningDisk);
    auto *spanningView = spanningDisk->views()->activeView();
    wxStyledTextEvent spanningClick(wxEVT_STC_DOUBLECLICK,spanningView->GetId());
    spanningClick.SetEventObject(spanningView); spanningClick.SetModifiers(SCMOD_CTRL);
    spanningClick.SetPosition(spanningView->send(SCI_GETCURRENTPOS));
    spanningView->GetEventHandler()->ProcessEvent(spanningClick); awaitDisk(spanningDisk);
    require(spanningDisk->selectionAnchor() == 1 && spanningDisk->selectionCaret() == spanning.size()-1,
        "paged delimiter selection spans three pages without a full document buffer");
    DiskDocument::Progress cancelled; cancelled.cancel = true;
    DelimiterSelection retained{4,7,true};
    require(!diskDelimiterSelection(*spanningDisk->document(),10,'(',')',true,retained,cancelled,error) &&
        retained.anchor == 4 && retained.caret == 7,"cancelled delimiter scan never publishes a partial result");
    {
        struct CancelHost : TestHost {
            std::function<void()> duringScan;
            bool selectionProgress(uint64_t,bool finished) override {
                if (finished) return true;
                if (duringScan) { const auto action = std::move(duringScan); action(); }
                return false;
            }
        } host;
        App app(host); host.observer = &app; app.start();
        host.text("(original)"); host.sci(SCI_SETSEL,2,4);
        SCNotification click{}; click.nmhdr.code = SCN_DOUBLECLICK; click.modifiers = SCMOD_CTRL; click.position = 3;
        app.onNotify(app.activeDocument(),&click);
        require(host.sci(SCI_GETANCHOR) == 2 && host.sci(SCI_GETCURRENTPOS) == 4,
            "ordinary cancelled scan preserves the existing selection");
        host.duringScan = [&] { host.text("(changed)"); host.sci(SCI_SETSEL,5,6); };
        app.onNotify(app.activeDocument(),&click);
        require(app.activeText() == "(changed)" && host.sci(SCI_GETANCHOR) == 5 && host.sci(SCI_GETCURRENTPOS) == 6,
            "ordinary scan does not publish stale positions after an edit during progress");
    }
    for (const auto &doc : frame.app_.documents()) frame.send(doc.id,SCI_SETSAVEPOINT,0,0);
    require(frame.app_.onCloseRequested(),"additional parity window closes cleanly");
    frame.finishSessionReplacement({});
    std::puts("Additional parity tests passed");
}
