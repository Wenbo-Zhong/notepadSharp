#pragma once
#include "GlobalStyleOverride.h"
#include "WorkflowFiles.h"
#include "AssociatedArguments.h"
#ifdef __APPLE__
void runNativeWorkflowDialogTests(const std::filesystem::path &root);
#endif

inline void runSixGapTests(const std::filesystem::path &temp) {
    const auto require = [](bool ok,const auto &message) { if (!ok) throw std::runtime_error(message); };
    namespace fs = std::filesystem;
    const auto root = temp/"six-gaps"; fs::create_directories(root);
#ifdef __APPLE__
    runNativeWorkflowDialogTests(root);
#endif
    std::string error;
    std::fprintf(stderr,"[six-gaps] preferences and graphical entries\n");
    const auto config = root/"config.xml";
    require(writeFileAtomic(config.u8string(),R"XML(<NotepadPlus><GUIConfigs>
      <GUIConfig name="globalOverride" fg="yes" bg="yes" font="yes" fontSize="yes" bold="yes" italic="yes" underline="yes"/>
      <GUIConfig name="DialogFont" size="18" fontName="Menlo"/>
      <GUIConfig name="openSaveDir" value="1" defaultDirPath="/custom" lastUsedDirPath="/last"/>
      <GUIConfig name="sessionExt">.NSSESSION</GUIConfig><GUIConfig name="workspaceExt">nspROJECT</GUIConfig>
    </GUIConfigs></NotepadPlus>)XML",error),error);
    EditorSettings preferences; NppImportReport report;
    require(readNppConfiguration(config.u8string(),preferences,error,nullptr,&report) &&
        report.omitted == std::vector<std::string>{"globalOverride"},error);
    require(!preferences.overrideForeground && !preferences.overrideBackground && !preferences.overrideFont &&
        !preferences.overrideFontSize && !preferences.overrideBold && !preferences.overrideItalic && !preferences.overrideUnderline &&
        preferences.dialogFontFace == "Menlo" && preferences.dialogFontSize == 18 &&
        preferences.openSaveDirectoryMode == 1 && preferences.lastDialogDirectory == "/last" &&
        preferences.sessionExtension == ".NSSESSION" && preferences.workspaceExtension == "nspROJECT",
        "non-theme preferences migrate while global colour and font overrides are ignored");
    const auto saved = root/"settings.nsp"; EditorSettings restored;
    require(saveSettings(saved.u8string(),preferences) && loadSettings(saved.u8string(),restored) &&
        !restored.overrideUnderline && restored.dialogFontSize == 18 && restored.sessionExtension == ".NSSESSION",
        "new preference fields survive restart");
    {
        SettingsDialog dialog(nullptr,restored,{}); dialog.Show();
        for (const auto *name : {"dialog_font_face","dialog_font_size","open_save_directory_mode","default_dialog_directory",
            "session_extension","workspace_extension"})
            require(dialog.FindWindowByName(name,&dialog),"every supported preference has a real graphical control");
        for (const auto *name : {"override_foreground","override_background","override_font","override_font_size",
            "override_bold","override_italic","override_underline"})
            require(!dialog.FindWindowByName(name,&dialog),"settings hide retired global override controls");
        auto *size = dynamic_cast<wxSpinCtrl *>(dialog.FindWindowByName("dialog_font_size",&dialog));
        auto *ext = dynamic_cast<wxTextCtrl *>(dialog.FindWindowByName("session_extension",&dialog));
        size->SetValue(16); ext->SetValue("portable");
        require(dialog.result().dialogFontSize == 16 && dialog.result().sessionExtension == "portable",
            "graphical edits publish actual preferences");
    }
    {
        LanguageDialog dialog(nullptr,wxID_ANY,"Dialog font"); auto *label = new wxStaticText(&dialog,wxID_ANY,"Font");
        auto *editor = new NativeEditor(&dialog,wxID_ANY); editor->SendMsg(SCI_STYLESETSIZE,STYLE_DEFAULT,12);
        DialogLanguage language; language.apply(&dialog,EditorSettings{});
        const auto original = label->GetFont();
        auto displayPreferences = preferences;
#ifdef __WXMSW__
        // Keep the Menlo import check above. Render with a Windows font present here.
        displayPreferences.dialogFontFace = "Consolas";
#endif
        language.apply(&dialog,displayPreferences);
        require(label->GetFont().GetPointSize() == 18 &&
            label->GetFont().GetFaceName() == wxString::FromUTF8(displayPreferences.dialogFontFace) &&
            editor->SendMsg(SCI_STYLEGETSIZE,STYLE_DEFAULT) == 12,"dialog font applies to controls while preserving editor font");
        language.apply(&dialog,EditorSettings{});
        require(label->GetFont() == original,"clearing dialog font restores original system font");
    }
    std::fprintf(stderr,"[six-gaps] global style rendering\n");
    {
        TestHost host; App app(host); host.observer = &app; app.start();
        auto settings = app.settings();
        LanguageStyle global; global.lexer = "*"; global.name = "Global override"; global.style = 0;
        global.foreground = 0x123456; global.background = 0x654321; global.fontName = "Menlo"; global.fontSize = 17;
        global.bold = true; global.italic = true; global.underline = true;
        LanguageStyle keyword; keyword.lexer = "cpp"; keyword.style = 5; keyword.foreground = 0x010203;
        keyword.background = 0x040506; keyword.fontSize = 13;
        LanguageStyle margin; margin.lexer = "*"; margin.style = STYLE_LINENUMBER; margin.name = "Line number margin";
        margin.foreground = 0x777777; margin.fontSize = 11;
        settings.styles = {global,keyword,margin};
        settings.overrideForeground = settings.overrideBackground = settings.overrideFont = settings.overrideFontSize =
            settings.overrideBold = settings.overrideItalic = settings.overrideUnderline = true;
        require(app.setSettings(settings),error);
        const auto path = root/"styles.cpp";
        require(writeFileAtomic(path.u8string(),"int value;\n",error),error); app.openPath(path.u8string());
        const auto check = [&](const auto &send) {
            require(send(SCI_STYLEGETFORE,5) == 0x123456 && send(SCI_STYLEGETBACK,5) == 0x654321 &&
                send(SCI_STYLEGETSIZE,5) == 17 && send(SCI_STYLEGETBOLD,5) && send(SCI_STYLEGETITALIC,5) &&
                send(SCI_STYLEGETUNDERLINE,5),"seven overrides reach the actual syntax style");
            require(send(SCI_STYLEGETFORE,STYLE_LINENUMBER) == 0x777777 && send(SCI_STYLEGETSIZE,STYLE_LINENUMBER) == 11,
                "global override preserves special line number style");
        };
        check([&](unsigned m,int s) { return host.sci(m,s); });
        DiskEditorFrame frame(host.parent,path.u8string(),(root/"pages").u8string(),false,false,0,1,&app);
        frame.Show(); awaitDiskEditorFrame(frame);
        check([&](unsigned m,int s) { return frame.editor()->send(m,s); });
        settings.styles[0].colorStyle = 0; settings.styles[0].fontName.clear(); settings.styles[0].fontSize = 0;
        settings.styles[0].inheritFontStyle = true;
        require(app.setSettings(settings),error); frame.refreshAppearance(); awaitDiskEditorFrame(frame);
        for (NativeEditor *editor : {static_cast<NativeEditor *>(host.editors.at(host.current-1)),
            static_cast<NativeEditor *>(frame.editor())}) {
            require(editor->SendMsg(SCI_STYLEGETFORE,5) == editor->SendMsg(SCI_STYLEGETFORE,STYLE_DEFAULT) &&
                editor->SendMsg(SCI_STYLEGETBACK,5) == editor->SendMsg(SCI_STYLEGETBACK,STYLE_DEFAULT) &&
                editor->SendMsg(SCI_STYLEGETSIZE,5) == 13,
                "transparent override inherits default colours; invalid font values preserve language font");
        }
        LanguageStyle inherited; inherited.inheritFontStyle = true;
        settings.styles[0].inheritFontStyle = false; settings.styles[0].bold = false;
        settings.overrideItalic = settings.overrideUnderline = false;
        const auto resolved = globalOverrideStyle(inherited,settings);
        require(!resolved.inheritFontStyle && !resolved.bold && resolved.italic && resolved.underline,
            "partial override obeys original fontStyle minus-one bit operations");
        LanguageStyle normal; normal.lexer = "*"; normal.style = STYLE_DEFAULT; normal.name = "Default Style";
        normal.foreground = 0x101112; normal.background = 0x131415; normal.colorStyle = 0;
        settings.styles.push_back(normal);
        require(app.setSettings(settings),error);
        require(host.sci(SCI_STYLEGETFORE,STYLE_DEFAULT) == 0x101112 &&
            host.sci(SCI_STYLEGETBACK,STYLE_DEFAULT) == 0x131415,
            "original default style forces both colours even when its configuration is transparent");
        settings.styles[0] = global;
        settings.overrideItalic = settings.overrideUnderline = true;
        LanguageStyle nfoStyle; nfoStyle.lexer = "null"; nfoStyle.language = "nfo"; nfoStyle.style = STYLE_DEFAULT;
        nfoStyle.foreground = 0x202122; nfoStyle.background = 0x232425; nfoStyle.fontName = "Monaco";
        nfoStyle.fontSize = 11; nfoStyle.inheritFontStyle = true;
        settings.styles.push_back(nfoStyle); require(app.setSettings(settings),error);
        SyntaxConfiguration nfo; nfo.lexer = "null"; nfo.properties = {{"notepadsharp.theme.language","nfo"}};
        const auto verifyNfo = [&](const auto &send) {
            app.themeSyntaxEditor(send,nfo);
            require(send(SCI_STYLEGETFORE,STYLE_DEFAULT,0) == 0x202122 &&
                send(SCI_STYLEGETBACK,STYLE_DEFAULT,0) == 0x232425 && send(SCI_STYLEGETSIZE,0,0) == 11 &&
                send(SCI_STYLEGETBOLD,STYLE_DEFAULT,0) && send(SCI_STYLEGETITALIC,0,0),
                "NFO keeps its special colours and size while inheriting unspecified global font bits");
        };
        verifyNfo([&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); });
        verifyNfo([&](unsigned m,uintptr_t w,intptr_t l) { return frame.editor()->send(m,w,l); });
        settings.styles.back().fontName.clear(); settings.styles.back().fontSize = 19;
        settings.styles.back().inheritFontStyle = false;
        require(app.setSettings(settings),error);
        const auto verifyNfoDefault = [&](const auto &send) {
            app.themeSyntaxEditor(send,nfo);
            char face[128]{};
            send(SCI_STYLEGETFONT,STYLE_DEFAULT,reinterpret_cast<intptr_t>(face));
            require(std::string(face) == "Lucida Console" && send(SCI_STYLEGETSIZE,0,0) == 10 &&
                send(SCI_STYLEGETBOLD,0,0) && send(SCI_STYLEGETITALIC,0,0),
                "NFO without a configured font uses its original font and size, retaining inherited font bits");
        };
        verifyNfoDefault([&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); });
        verifyNfoDefault([&](unsigned m,uintptr_t w,intptr_t l) { return frame.editor()->send(m,w,l); });
    }
    std::fprintf(stderr,"[six-gaps] directory modes, association arguments and workflow routing\n");
    const auto current = root/"current",last = root/"last",custom = root/"custom";
    fs::create_directories(current); fs::create_directories(last); fs::create_directories(custom);
    {
        const auto previousCwd = fs::current_path();
        struct RestoreCwd { fs::path path; ~RestoreCwd() { std::error_code ec; fs::current_path(path,ec); } } cwd{previousCwd};
        MainFrame frame((root/"main-state").u8string()); frame.Show();
        const auto file = current/"document.txt"; require(writeFileAtomic(file.u8string(),"text",error),error);
        frame.app_.openPath(file.u8string());
        auto settings = frame.app_.settings(); settings.openSaveDirectoryMode = 0;
        require(frame.app_.setSettings(settings),error);
        WorkflowDialogRequest request;
        frame.fileDialogHandler_ = [&](const auto &value) {
            request = value; WorkflowDialogResult result; result.directory = last.u8string(); return result;
        };
        frame.promptOpenPaths();
        require(request.directory == current.u8string(),"current-file mode uses active document directory");
        settings.openSaveDirectoryMode = 1; settings.lastDialogDirectory = current.u8string();
        require(frame.app_.setSettings(settings),error); frame.promptSavePath("copy.txt");
        require(frame.app_.settings().lastDialogDirectory == last.u8string() && fs::equivalent(fs::current_path(),last),
            "Cancel retains actual browsing folder and original working-directory side effect");
        frame.promptOpenPath(); require(request.directory == last.u8string(),"next open uses canceled dialog browsing folder");
        settings = frame.app_.settings(); settings.openSaveDirectoryMode = 2; settings.defaultDialogDirectory = custom.u8string();
        require(frame.app_.setSettings(settings),error); frame.promptOpenPaths();
        require(request.directory == custom.u8string(),"custom mode reaches native dialog request");
        ExternalTool tool; tool.name = "association"; tool.commandLine = "fixture";
        const std::vector<std::string> arguments = {"argument with spaces","\"quoted\"","$HOME","`literal`",""};
        std::string target; std::vector<std::string> actual;
        frame.associationLauncher_ = [&](const auto &path,const auto &args,const auto &directory,std::string &) {
            target = path; actual = args; return directory == custom.u8string();
        };
        for (const auto &path : {file.u8string(),custom.u8string(),std::string("https://example.invalid/"),std::string("mailto:a@example.invalid")}) {
            ToolInvocation invocation; invocation.argv = {path}; invocation.argv.insert(invocation.argv.end(),arguments.begin(),arguments.end());
            invocation.directory = custom.u8string();
            require(frame.LaunchRunInvocation(tool,invocation,error) && target == path && actual == arguments,
                "file, folder and protocol Run commands preserve spaces, quoting, shell characters and empty argv");
        }
        settings.sessionExtension = ".portable"; settings.workspaceExtension = "project";
        require(frame.app_.setSettings(settings),error);
        auto sessionPath = root/"saved.PORTABLE";
        frame.fileDialogHandler_ = [&](const auto &value) {
            request = value; return WorkflowDialogResult{{sessionPath.u8string()},custom.u8string(),{},true};
        };
        frame.app_.onCommand(CmdSaveSession);
        require(fs::exists(sessionPath) && request.name == "session.portable" && request.filter.find("*.portable") != std::string::npos,
            "session save dialog receives custom filter and default extension");
        frame.app_.onCommand(CmdNew); frame.app_.openPath(sessionPath.u8string());
        require(frame.app_.documents().size() == 1 && frame.app_.documents()[0].path == file.u8string(),
            "ordinary Open routes custom extension case-insensitively into session restoration");
        const auto project = root/"workspace.PROJECT";
        require(writeFileAtomic(project.u8string(),"<NotepadPlus><Project name=\"Custom project\"/></NotepadPlus>",error),error);
        frame.app_.openPath(project.u8string());
        require(frame.ActiveProjectPanel()->workspace().projects().size() == 1 &&
            frame.ActiveProjectPanel()->workspace().projects()[0].name == "Custom project",
            "ordinary Open recognizes custom project XML extension");
        require(matchesWorkflowExtension("file.PORTABLE","portable") && matchesWorkflowExtension("file.PROJECT",".project") &&
            matchesWorkflowExtension("file.SÉANCE","séance") &&
            workflowSavePath("file","portable",".nss") == "file.portable" &&
            !matchesWorkflowExtension("file.portable.txt","portable"),"extensions match the original final-extension rule");
        frame.fileDialogHandler_ = {}; frame.associationLauncher_ = {};
    }
    {
        AssociatedApplicationFields fields{"/tmp/target %f.txt","/tmp/target %f.txt","Viewer name","viewer icon",
            "/tmp/viewer.desktop"};
        std::vector<std::string> argv;
        require(associatedApplicationArguments({"viewer","%i","%c","%k","100%%","%d","%U"},fields,{"","$HOME"},argv,error) &&
            argv == std::vector<std::string>{"viewer","--icon","viewer icon","Viewer name","/tmp/viewer.desktop",
                "100%","/tmp/target %f.txt","","$HOME"},
            "desktop fields expand once, preserve spaces and empty arguments, and omit deprecated fields");
        fields.icon.clear();
        require(associatedApplicationArguments({"viewer","%i","%F"},fields,{},argv,error) &&
            argv == std::vector<std::string>{"viewer","/tmp/target %f.txt"},"missing desktop icon contributes no arguments");
        require(!associatedApplicationArguments({"viewer","%x"},fields,{},argv,error) &&
            !associatedApplicationArguments({"viewer","%F","%u"},fields,{},argv,error),
            "invalid or repeated desktop file fields are rejected explicitly");
    }
    std::fprintf(stderr,"[six-gaps] ordinary charset session restoration\n");
    {
        TestHost host; host.configPath = (root/"charset-state").u8string();
        App app(host); host.observer = &app; app.start();
        auto settings = app.settings(); settings.detectEncoding = false; settings.ansiEncoding = "Windows-1252";
        require(app.setSettings(settings),error);
        const auto path = root/"legacy.txt"; require(writeFileAtomic(path.u8string(),"café\n",error),error);
        app.openPath(path.u8string()); host.encodingChoice = "Windows-1252"; app.onCommand(CmdReopenEncoding);
        host.savePath = (root/"legacy-session.nss").u8string(); app.onCommand(CmdSaveSession);
        host.openPath = host.savePath; app.onCommand(CmdLoadSession);
        require(host.text() == "cafÃ©\n","ordinary charset survives portable session with exact text");
        app.onCommand(static_cast<Command>(nppCommandId(45008)));
        require(host.text() == "café\n",
            "restored explicit charset changes mode by rereading source bytes, unlike ANSI conversion");
        host.encodingChoice = "Windows-1252"; app.onCommand(CmdReopenEncoding);
        std::string bomText;
        require(TextEncoding::encode("café\n","UTF-16 LE",bomText,error) &&
            writeFileAtomic(path.u8string(),bomText,error),error);
        app.onCommand(CmdReload);
        require(host.text() == "café\n" && app.documentEncoding(app.activeDocument()) == "UTF-16 LE",
            "new source BOM takes precedence over the retained explicit charset during ordinary reload");
        require(writeFileAtomic(path.u8string(),"café\n",error),error);
        std::string manifest;
        PagedSession stale;
        {
            DiskEditorFrame paged(host.parent,path.u8string(),(root/"charset-pages").u8string(),false,false,0,1,&app);
            paged.Show(); awaitDiskEditorFrame(paged);
            require(!paged.document()->originalCharset() && paged.editor()->GetText() == "cafÃ©\n",
                "configured ANSI opens without explicit original charset");
            paged.dispatchCommand(CmdReload); awaitDiskEditorFrame(paged);
            require(!paged.document()->originalCharset() && paged.editor()->GetText() == "cafÃ©\n",
                "normal paged reload reuses the configured ANSI policy");
            stale = paged.sessionState(true);
            paged.reinterpretAs("Windows-1252",true); awaitDiskEditorFrame(paged);
            paged.dispatchCommand(CmdReload); awaitDiskEditorFrame(paged);
            require(paged.document()->originalCharset() && paged.editor()->GetText() == "cafÃ©\n",
                "explicit charset also survives source reload");
            require(writeFileAtomic(path.u8string(),bomText,error),error);
            paged.dispatchCommand(CmdReload); awaitDiskEditorFrame(paged);
            require(!paged.document()->originalCharset() && paged.document()->encoding() == "UTF-16 LE" &&
                paged.editor()->GetText() == "café\n","new source BOM clears explicit charset during paged reload");
            require(writeFileAtomic(path.u8string(),"café\n",error),error);
            paged.dispatchCommand(CmdReload); awaitDiskEditorFrame(paged);
            paged.reinterpretAs("Windows-1252",true); awaitDiskEditorFrame(paged);
            paged.setDual(true,true); awaitDiskEditorFrame(paged); paged.activatePane(true); awaitDiskEditorFrame(paged);
            require(paged.sessionState().originalCharset && paged.document()->originalCharset() &&
                paged.editor()->GetText() == "cafÃ©\n","paged dual views share authoritative charset state");
            manifest = paged.document()->manifest(); paged.detachSession(true);
        }
        stale.recovery = manifest;
        DiskEditorFrame recovered(host.parent,manifest,(root/"charset-pages").u8string(),false,true,0,1,&app);
        recovered.Show(); awaitDiskEditorFrame(recovered); recovered.restoreSession(stale); awaitDiskEditorFrame(recovered);
        require(recovered.document()->originalCharset() && recovered.document()->encoding() == "Windows-1252",
            "newer recovery charset overrides stale periodic view checkpoint");
        recovered.finishShutdown();
    }
    std::puts("Six gap acceptance tests passed");
}
