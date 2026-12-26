#pragma once
#include "DocumentTitle.h"
#include "DelimiterSelection.h"
#include "EditorTextCursor.h"
#include "DiskNavigation.h"
#include "UpdateWorkflow.h"
#include "LanguagePrintPreview.h"
#include "UpdateDialog.h"
#include <wx/modalhook.h>
#include "sha256.h"
#include "AppleDesignTests.h"
#include "NddBatchTests.h"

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
    runNddBatchTests(temp);
    checkDelimiterAlgorithm();
    runAppleDesignTests();
    namespace fs = std::filesystem;
    const auto root = temp/"additional-parity"; fs::create_directories(root);
    std::string error;
    const auto wait = [](const auto &ready) {
        const auto end = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (!ready() && std::chrono::steady_clock::now() < end) {
            // The synchronous runner has no outer event loop for deferred window destruction.
            wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents(); wxTheApp->ProcessIdle();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(ready(),"four-gap asynchronous operation completes");
    };
    {
        struct Hook final : wxModalDialogHook {
            std::vector<int> choices;
            size_t projectQuestions = 0;
            int other = wxID_CANCEL;
            int Enter(wxDialog *dialog) override {
                if (dialog->GetTitle().StartsWith("PROJECT-CLOSE")) {
                    const auto n = projectQuestions++;
                    return n < choices.size() ? choices[n] : wxID_CANCEL;
                }
                return other;
            }
        } hook;
        hook.Register();
        const auto setup = [&](MainFrame &window,bool unnamed = false) {
            window.Show();
            auto preferences = window.app_.settings();
            preferences.snapshotMode = false; preferences.backupMode = 0;
            preferences.dialogTranslations["MessageBox/ProjectPanelChanged"].attributes =
                {{"title","PROJECT-CLOSE $STR_REPLACE$"},{"message","Save project workspace?"}};
            require(window.app_.setSettings(preferences),"configure real project close questions");
            for (size_t i=0;i<3;++i) {
                auto *panel = window.projectPanels_[i];
                require(panel->model().addProject("saved-"+std::to_string(i),error),"create saved project");
                if (!unnamed) require(panel->saveWorkspace((root/("workspace-"+std::to_string(i)+".xml")).u8string()),
                    "save original project source");
                require(panel->model().addProject("draft-"+std::to_string(i),error),"create project draft");
                panel->updated(true);
            }
        };
        wxWeakRef<MainFrame> window(new MainFrame((root/"project-close-cancel").u8string()));
        setup(*window);
        std::string cached;
        require(readFileBounded(window->ProjectSettingsPath(0),65536,cached,error),"read persisted project draft");
        hook.choices = {wxID_NO,wxID_CANCEL};
        window->Close();
        require(window && !window->preparingClose_ && window->projectPanels_[0]->dirty() &&
            !window->discardProjectOnClose_[0] && hook.projectQuestions == 2,
            "real exit asks each project and later Cancel preserves the first discarded draft");
        std::string retained;
        require(readFileBounded(window->ProjectSettingsPath(0),65536,retained,error) && cached == retained,
            "project cancellation keeps private draft cache unchanged");
        window->send(window->SelectedId(),SCI_APPENDTEXT,5,reinterpret_cast<intptr_t>("draft"));
        hook.projectQuestions = 0; hook.choices = {wxID_NO,wxID_NO,wxID_NO};
        window->Close();
        wait([&] { return !window->preparingClose_; });
        require(window && window->projectPanels_[0]->dirty() && !window->discardProjectOnClose_[0] &&
            window->app_.activeText() == "draft","ordinary document cancellation retains all project No decisions");
        window->send(window->SelectedId(),SCI_SETSAVEPOINT,0,0);
        const auto paged = root/"project-close-paged.txt";
        require(writeFileAtomic(paged.u8string(),"source\n",error),"write project close paged fixture");
        auto *disk = window->OpenDiskEditor(paged.u8string(),false); require(disk,"open project close paged fixture");
        awaitDiskEditorFrame(*disk);
        disk->views()->activeView()->send(SCI_APPENDTEXT,5,reinterpret_cast<intptr_t>("draft"));
        hook.projectQuestions = 0; window->Close();
        wait([&] {
            if (window && window->preparingClose_) disk->poll();
            return !window || !window->preparingClose_;
        });
        require(window && disk->hasUnsavedChanges() && window->projectPanels_[0]->dirty() &&
            !window->discardProjectOnClose_[0],"paged document cancellation retains all project drafts");
        window->finishSessionReplacement({});
        window->Destroy(); wait([&] { return !window; });
        hook.projectQuestions = 0;
        wxWeakRef<MainFrame> discard(new MainFrame((root/"project-close-discard").u8string()));
        setup(*discard);
        discard->Close(); wait([&] { return !discard; });
        {
            MainFrame reopened((root/"project-close-discard").u8string());
            for (auto *panel : reopened.projectPanels_)
                require(!panel->dirty() && panel->workspace().projects().size() == 1,
                    "No at actual exit reopens the saved source without resurrecting cached draft");
            require(reopened.projectPanels_[0]->model().addProject("new draft after No",error),
                "edit the freshly reopened source after a previous No decision");
            reopened.projectPanels_[0]->updated(true);
        }
        {
            MainFrame recovered((root/"project-close-discard").u8string());
            require(recovered.projectPanels_[0]->dirty() && recovered.projectPanels_[0]->workspace().projects().size() == 2,
                "a later draft replaces the old No marker and remains recoverable before another normal exit");
        }
        hook.projectQuestions = 0;
        wxWeakRef<MainFrame> unnamed(new MainFrame((root/"project-close-unnamed").u8string()));
        setup(*unnamed,true); unnamed->Close(); wait([&] { return !unnamed; });
        {
            MainFrame reopened((root/"project-close-unnamed").u8string());
            for (auto *panel : reopened.projectPanels_)
                require(!panel->dirty() && panel->workspace().projects().empty(),
                    "No at actual exit reopens an empty workspace for an unnamed project");
        }
        hook.projectQuestions = 0; hook.choices = {wxID_YES,wxID_YES,wxID_YES};
        wxWeakRef<MainFrame> save(new MainFrame((root/"project-close-save").u8string()));
        setup(*save); save->activeProjectPanel_ = 2;
        save->Close(); wait([&] { return !save; });
        {
            MainFrame reopened((root/"project-close-save").u8string());
            for (auto *panel : reopened.projectPanels_)
                require(!panel->dirty() && panel->workspace().projects().size() == 2,
                    "Yes saves the specified project panel independently of the active panel");
        }
        hook.projectQuestions = 0;
        wxWeakRef<MainFrame> failed(new MainFrame((root/"project-close-save-fail").u8string()));
        setup(*failed);
        const auto blocked = fs::u8path(failed->projectPanels_[0]->source());
        fs::remove(blocked); fs::create_directory(blocked);
        failed->Close();
        require(failed && failed->projectPanels_[0]->dirty() && !failed->preparingClose_,
            "failed project save vetoes actual exit and retains unsaved project");
        fs::remove(blocked);
        failed->Destroy(); wait([&] { return !failed; });
        hook.projectQuestions = 0; hook.choices = {wxID_NO,wxID_NO,wxID_NO}; hook.other = wxID_OK;
        wxWeakRef<MainFrame> stateFailed(new MainFrame((root/"project-close-state-fail").u8string()));
        setup(*stateFailed);
        const auto protectedState = root/"protected-window.ini";
        require(writeFileAtomic(protectedState.u8string(),"[window]\n",error),"write protected close settings");
        const auto settingsPath = fs::u8path(stateFailed->WindowSettingsPath());
        fs::remove(settingsPath);
        std::error_code linkError;
        fs::create_symlink(protectedState,settingsPath,linkError);
        // MinGW can report ENOSYS, and Windows may not allow symlink creation.
        // In either case a directory at the target also blocks atomic publication.
        if (linkError) require(fs::create_directory(settingsPath),"block publishing window settings");
        stateFailed->Close(); wait([&] { return !stateFailed->preparingClose_; });
        require(stateFailed && stateFailed->projectPanels_[0]->dirty() && !stateFailed->discardProjectOnClose_[0] &&
            fs::exists(fs::u8path(stateFailed->ProjectSettingsPath(0))),
            "failed atomic window settings publication vetoes exit and preserves discarded project cache");
        stateFailed->Destroy(); wait([&] { return !stateFailed; });
        hook.Unregister();
    }
    {
        const std::string package = "verified package";
        const auto digest = SHA256{}(package);
        const auto xml = "<NotepadSharpUpdate version=\"1.2.0\"><Package platform=\""+UpdateClient::platform()+
            "\" architecture=\""+UpdateClient::architecture()+"\" bytes=\""+std::to_string(package.size())+
            "\" extension=\".zip\" sha256=\""+digest+"\" url=\"https://example.test/release.zip\"/></NotepadSharpUpdate>";
        std::vector<std::string> proxies;
        UpdateClient client([&](const auto &url,const auto &proxy,uint64_t,const auto &sink,auto &progress,auto &) {
            proxies.push_back(proxy);
            const auto &bytes = url.find("release.zip") != std::string::npos ? package : xml;
            return !progress.cancel && sink(bytes.data(),bytes.size());
        });
        UpdateRelease release; DiskDocument::Progress progress;
        require(client.check(UpdateClient::Manifest,"http://localhost:3128","1.0.0",release,progress,error) &&
            release.available && release.version == "1.2.0","update checks use a numeric version and exact platform asset");
        const auto target = root/"verified-update.zip";
        require(client.download(release,"http://localhost:3128",target.u8string(),progress,error) &&
            proxies == std::vector<std::string>{"http://localhost:3128","http://localhost:3128"},
            "configured proxy is shared by manifest and streamed package downloads");
        fs::remove(target);
        release.sha256.assign(64,'0');
        require(!client.download(release,"",target.u8string(),progress,error) && !fs::exists(target),
            "checksum mismatch never publishes an installation package");
        release.sha256 = digest; ++release.bytes;
        require(!client.download(release,"",target.u8string(),progress,error) && !fs::exists(target),
            "short package never publishes an installation package");
        progress.cancel = true;
        require(!client.download(release,"",target.u8string(),progress,error) && !fs::exists(target),
            "cancelled package never publishes an installation package");
        UpdateRelease unchanged; unchanged.version = "retained";
        require(!UpdateClient::parse("<NotepadSharpUpdate version=\"1.2.0\"/>","1.0.0","macos","arm64",unchanged,error) &&
            unchanged.version == "retained","missing platform package preserves the previous update result");
        require(UpdateClient::parse("<NotepadSharpUpdate version=\"1.0.0\"/>","1.0.0","macos","arm64",unchanged,error) &&
            !unchanged.available,"current release needs no package download");
        require(!UpdateClient::validProxy("http://host\nHeader: injected") &&
            !UpdateClient::validProxy("socks://host") && UpdateClient::validProxy(""),"proxy format rejects malformed input");
        require(nppCommandId(47006) == CmdCheckUpdate && nppCommandId(47009) == CmdUpdateProxy,
            "both original update menu commands map to implemented workflows");
    }
    {
        MainFrame parent((root/"four-gap-language").u8string()); parent.Show();
        const auto initial = parent.app_.settings();
        const auto languageFile = root/"own-language.xml";
        require(writeFileAtomic(languageFile.u8string(),R"XML(<NotepadPlus><Native-Langue name="English" RTL="yes" editZoneRTL="no">
            <NotepadSharp><Text source="文件比较与合并" value="Compare and merge files"/>
            <Text source="保存左侧" value="CUSTOM save left"/>
            <Text source="同步模式" value="CUSTOM sync mode"/>
            <Text source="复制信息" value="CUSTOM copy information"/></NotepadSharp>
            <MiscStrings><notepadsharp-refresh value="CUSTOM refresh"/>
            <notepadsharp-preview-title value="CUSTOM print preview"/></MiscStrings>
            </Native-Langue></NotepadPlus>)XML",error),"write separate catalogue for own window text");
        std::string markdown = "# Retained document\n";
        MarkdownPreview preview(&parent,"document.md",[&](std::string &text,std::string &) {
            text = markdown; return true;
        },{}, {},initial);
        preview.Show();
        const auto before = preview.exportHtml();
        ComparisonDialog comparison(&parent,{"left",{},"left text"},{"right",{},"right text"});
        auto *hunks = dynamic_cast<wxListBox *>(comparison.FindWindow("comparison_hunks"));
        auto *compareStatus = comparison.FindWindow("comparison_status");
        require(hunks && compareStatus && hunks->GetSelection() == 0 &&
            compareStatus->GetLabel() == "1 个差异块","actual comparison exposes its selected hunk and count");
        auto *left = dynamic_cast<wxButton *>(comparison.FindWindowByLabel("保存左侧",&comparison));
        require(left,"find own comparison save action");
        auto *refresh = dynamic_cast<wxButton *>(preview.FindWindowByName("markdown_refresh",&preview));
        auto *live = dynamic_cast<wxCheckBox *>(preview.FindWindowByName("markdown_live",&preview));
        require(refresh && live,"find actual Markdown controls");
        live->SetValue(false);
        EditorSettings translated = initial; NppImportReport migration;
        require(readNppConfiguration(languageFile.u8string(),translated,error,nullptr,&migration) &&
            translated.dialogTranslations.count("NotepadSharp/Text/保存左侧"),"import self-owned text independently of original resources");
        require(parent.app_.setSettings(translated),"publish interface language to actual existing windows");
        require(preview.GetTitle() == "Markdown preview — document.md" && refresh->GetLabel() == "CUSTOM refresh" &&
            preview.GetLayoutDirection() == wxLayout_RightToLeft && preview.exportHtml() == before && !live->GetValue() &&
            comparison.GetTitle() == "Compare and merge files" && left->GetLabel() == "CUSTOM save left",
            "live language change translates own title and buttons without modifying preview or comparison data");
        require(compareStatus->GetLabel() == "Difference blocks: 1" &&
            hunks->GetString(0).StartsWith("Left line 1") && hunks->GetSelection() == 0 &&
            comparison.leftText() == "left text" && comparison.rightText() == "right text",
            "dynamic hunk rows and counts translate without refreshing either editor or changing selection");
        require(parent.app_.setSettings(initial) && refresh->GetLabel() == "刷新" && left->GetLabel() == "保存左侧" &&
            preview.GetLayoutDirection() == wxLayout_LeftToRight && preview.exportHtml() == before,
            "switching back restores original labels and direction without losing state");
        struct ProxyHook final : wxModalDialogHook {
            MainFrame &parent;
            const EditorSettings &translated;
            int count = 0;
            ProxyHook(MainFrame &p,const EditorSettings &s) : parent(p),translated(s) {}
            int Enter(wxDialog *dialog) override {
                auto *proxy = dynamic_cast<UpdateProxyDialog *>(dialog);
                require(proxy,"original update proxy menu opens its actual editable dialog");
                auto *input = dynamic_cast<wxTextCtrl *>(proxy->FindWindowByName("update_proxy_url",proxy));
                require(input,"proxy dialog exposes a native text input");
                if (!count++) {
                    input->SetValue("http://127.0.0.1:3128");
                    require(parent.app_.setSettings(translated) && input->GetValue() == "http://127.0.0.1:3128",
                        "proxy input survives a live interface language change");
                    return wxID_OK;
                }
                require(input->GetValue() == "http://127.0.0.1:3128","proxy menu reopens its durably saved configuration");
                input->SetValue("http://127.0.0.1:9999"); return wxID_CANCEL;
            }
        } proxyHook(parent,translated);
        proxyHook.Register();
        wxCommandEvent proxyCommand(wxEVT_MENU,CmdUpdateProxy);
        parent.GetEventHandler()->ProcessEvent(proxyCommand);
        parent.GetEventHandler()->ProcessEvent(proxyCommand);
        proxyHook.Unregister();
        wxFileConfig proxyConfig({}, {},wxString::FromUTF8(
            (fs::u8path(parent.stateDirectory())/"updater.ini").u8string()),{},wxCONFIG_USE_LOCAL_FILE);
        require(proxyConfig.Read("proxy","") == "http://127.0.0.1:3128" && proxyHook.count == 2,
            "cancelled update proxy editing keeps the previously saved proxy");
        require(parent.app_.setSettings(initial),"restore initial language before testing print preview");
        struct Printout final : wxPrintout {
            Printout() : wxPrintout("print probe") {}
            bool OnPrintPage(int page) override { return page == 1; }
            bool HasPage(int page) override { return page == 1; }
            void GetPageInfo(int *minimum,int *maximum,int *from,int *to) override {
                *minimum = *maximum = *from = *to = 1;
            }
        };
        auto *print = new wxPrintPreview(new Printout,new Printout);
        require(print->IsOk(),"create actual system print preview");
        LanguagePrintPreview printFrame(print,&parent,initial,wxSize(900,700));
        printFrame.InitializeWithModality(wxPreviewFrame_NonModal); printFrame.Show(); printFrame.Layout();
        auto *bar = printFrame.GetControlBar();
        auto *close = bar->FindWindow(wxID_PREVIEW_CLOSE);
        require(close && close->GetLabel() == "关闭","print preview localizes its actual native Close button");
        const auto zoom = bar->GetZoomControl();
        require(print->RenderPage(1) && printFrame.GetStatusBar()->GetStatusText() == "第 1 页，共 1 页",
            "actual native page rendering reports the page in the current application language");
        const auto ltrX = close->GetScreenPosition().x;
        require(parent.app_.setSettings(translated),"publish language to actual system print preview");
        require(printFrame.GetTitle() == "CUSTOM print preview" && printFrame.GetLayoutDirection() == wxLayout_RightToLeft &&
            close->GetLabel() == "Close" && bar->GetZoomControl() == zoom && close->GetScreenPosition().x != ltrX &&
            printFrame.GetStatusBar()->GetStatusText() == "Page 1 of 1",
            "print preview title, native control text and sizer geometry change together without changing zoom");
        auto statusLanguage = translated;
        statusLanguage.dialogTranslations["MiscStrings/notepadsharp-preview-status-pages"].attributes["value"] =
            "CUSTOM $PAGES$ total / $PAGE$ current %s";
        require(parent.app_.setSettings(statusLanguage) &&
            printFrame.GetStatusBar()->GetStatusText() == "CUSTOM 1 total / 1 current %s" &&
            bar->GetZoomControl() == zoom && print->GetCurrentPage() == 1,
            "custom page status can reorder literal tokens while retaining native page and zoom state");
        require(parent.app_.setSettings(initial) && close->GetLabel() == "关闭" && bar->GetZoomControl() == zoom &&
            printFrame.GetStatusBar()->GetStatusText() == "第 1 页，共 1 页",
            "print preview restores language while preserving native print state");
    }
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
    for (const auto &example : std::vector<std::pair<std::string,std::string>>{
        {".profile",".profile"},{"draft.a b",""}}) {
        MainFrame variables((root/("file-variable-state-"+example.first)).u8string(),false);
        variables.Show(); variables.timer_.Stop(); variables.checkpoint_.Stop();
        struct FailedVariableWindow {
            MainFrame &frame; int exceptions = std::uncaught_exceptions();
            ~FailedVariableWindow() { if (std::uncaught_exceptions() > exceptions) frame.closing_ = true; }
        } failed{variables};
        const auto name = example.second.empty() ? example.first : std::string();
        const auto check = [&](const ToolContext &context) {
            ExternalTool tool; tool.name = "Original file variables"; tool.commandLine =
                "\"$(NPP_FULL_FILE_PATH)\" --external-tool-fixture \"$(FULL_CURRENT_PATH)\" "
                "\"$(FILE_NAME)\" \"$(NAME_PART)\" \"$(EXT_PART)\" \"$(CURRENT_DIRECTORY)\"";
            const auto full = context.file.empty() ? example.first : context.file;
            const auto directory = context.file.empty() ? std::string() : fs::u8path(context.file).parent_path().u8string();
            ToolInvocation invocation;
            require(expandTool(tool,context,invocation,error) && invocation.argv ==
                std::vector<std::string>{context.appPath,"--external-tool-fixture",full,example.first,name,example.second,directory},
                "actual ordinary and paged contexts expand original special filename variables");
            ToolSession child;
            require(child.start(invocation,error),"launch real child with original special filename arguments");
            const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
            while (!child.finished() && std::chrono::steady_clock::now() < deadline) {
                wxYieldIfNeeded(); child.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            std::string expected;
            for (const auto &argument : {full,example.first,name,example.second,directory})
                expected += std::to_string(argument.size())+":"+argument+"\n";
            require(child.finished() && child.exitCode() == 7 && child.output().find(expected) != std::string::npos,
                "real child retains the exact special filename arguments including empty parts");
        };
        require(variables.app_.renameActiveTab(example.first),"rename actual unsaved tab to special filename");
        check(variables.CurrentToolContext(error));
        const auto directory = root/"file.variables"/"directory with spaces"; fs::create_directories(directory);
        const auto file = directory/fs::u8path(example.first);
        require(writeFileAtomic(file.u8string(),"source text\n",error),"write actual special filename fixture");
        variables.app_.openPath(file.u8string()); check(variables.CurrentToolContext(error));
        auto *disk = variables.OpenDiskEditor(file.u8string(),false);
        require(disk,"open actual special filename through the paged editor");
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (disk->busy() && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(!disk->busy(),"paged special filename fixture finishes loading");
        check(variables.CurrentToolContext(error)); disk->detachSession(false);
    }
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
    for (const auto &encoding : {"UTF-16 LE","UTF-32 LE","Windows-1252"}) {
        const std::string text = std::string(encoding) == "Windows-1252" ? "ébody€" : "ébody中";
        settings.leftDelimiter = 0xc3;
        settings.rightDelimiter = std::string(encoding) == "Windows-1252" ? 0xac : 0xad;
        require(frame.app_.setSettings(settings),"enable internal UTF8 byte delimiters in encoded editor");
        std::string bytes;
        require(TextEncoding::encode(text,encoding,bytes,error),"encode internal UTF8 byte delimiter fixture");
        const auto file = root/("delimiter-internal-"+std::string(encoding)+".txt");
        require(writeFileAtomic(file.u8string(),bytes,error),"write internal UTF8 byte delimiter fixture");
        auto *target = frame.OpenDiskEditor(file.u8string(),false); require(target,"open internal byte fixture");
        awaitDisk(target);
        if (std::string(encoding) == "Windows-1252") { target->reinterpretAs(encoding); awaitDisk(target); }
        auto *view = target->views()->activeView();
        view->send(SCI_SETSELECTION,0,0); view->send(SCI_ADDSELECTION,4,3); view->send(SCI_SETMAINSELECTION,0);
        wxStyledTextEvent event(wxEVT_STC_DOUBLECLICK,view->GetId());
        event.SetEventObject(view); event.SetModifiers(SCMOD_CTRL); event.SetPosition(4);
        view->GetEventHandler()->ProcessEvent(event); awaitDisk(target);
        const auto end = 8;
        require(view->send(SCI_GETSELECTIONNANCHOR,0) == 1 && view->send(SCI_GETSELECTIONNCARET,0) == end &&
            view->send(SCI_GETSELECTIONNANCHOR,1) == 3 && view->send(SCI_GETSELECTIONNCARET,1) == 4,
            "actual encoded paged editor preserves internal UTF8 endpoints and the secondary range");
        const auto global = target->globalSelections();
        require(global.ranges[0].anchorByte == 1 && global.ranges[0].caretByte > 0,
            "encoded internal offsets are retained in the shared global selection");
        target->setDual(true); awaitDisk(target);
        target->activatePane(true); awaitDisk(target);
        target->activatePane(false); awaitDisk(target);
        view = target->views()->activeView();
        require(view->send(SCI_GETSELECTIONNANCHOR,0) == 1 && view->send(SCI_GETSELECTIONNCARET,0) == end,
            "changing native editor panes preserves internal byte endpoints");
        std::string copied; DiskDocument::Progress progress;
        require(readDiskSelectionText(*target->document(),global.ranges[0],65536,copied,progress,error) &&
            copied == text.substr(1,end-1),"encoded selection reads the same UTF8 bytes as the ordinary editor");
        DiskNavigationRequest copyRequest; copyRequest.message = SCI_COPY;
        auto mainOnly = global; mainOnly.ranges = {global.ranges[0]}; mainOnly.main = 0;
        DiskClipboardPlan clipboard;
        require(prepareDiskClipboard(*target->document(),mainOnly,copyRequest,clipboard,settings.resources,progress,error) &&
            clipboard.publish && clipboard.text == copied,"streamed clipboard uses exact internal UTF8 selection endpoints");
        TestHost archiveHost; App archiveApp(archiveHost); archiveHost.observer = &archiveApp; archiveApp.start();
        auto state = target->sessionState(true);
        state.archiveSource = target->document()->snapshot(error);
        require(state.archiveSource != nullptr,"capture the real encoded document for a portable session");
        archiveHost.paged = {state};
        archiveHost.savePath = (root/("internal-endpoint-"+std::string(encoding)+".nss")).u8string();
        archiveApp.onCommand(CmdSaveSession);
        require(fs::exists(fs::u8path(archiveHost.savePath)) && archiveHost.lastAlert.empty() &&
            archiveApp.loadSession(archiveHost.savePath,false) && archiveHost.restoredPaged.size() == 1,
            "save and reload the real encoded selection in a portable session");
        const auto &restored = archiveHost.restoredPaged[0].views[0].selections.ranges;
        require(restored.size() == global.ranges.size() && restored[0].anchorByte == global.ranges[0].anchorByte &&
            restored[0].caretByte == global.ranges[0].caretByte,"portable session preserves internal UTF8 endpoint bytes");
        target->restoreSession(archiveHost.restoredPaged[0]); awaitDisk(target);
        view = target->views()->activeView();
        require(view->send(SCI_GETSELECTIONNANCHOR,0) == 1 && view->send(SCI_GETSELECTIONNCARET,0) == end,
            "restoring the saved session republishes the exact native selection endpoints");
    }
    settings.leftDelimiter = '('; settings.rightDelimiter = ')';
    require(frame.app_.setSettings(settings),"restore delimiter settings after encoded byte endpoint tests");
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
