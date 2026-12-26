#pragma once
#include "LanguagePreferencesTests.h"
#include "RecentFileParityTests.h"
#include "FileDetectionTests.h"
#include "AbsentSessionTests.h"
#include "CharacterPreferencesTests.h"
#include "InputPreferencesTests.h"
#include "SaveClosePreferencesTests.h"
#include "DialogLanguageTests.h"

inline void runPreferencesParityTests(const std::filesystem::path &temp) {
    runDialogLanguageTests(temp);
    runSaveClosePreferencesTests(temp);
    runInputPreferencesTests(temp);
    runCharacterPreferencesTests(temp);
    runFileDetectionTests(temp);
    runLanguagePreferencesTests(temp);
    runRecentFileParityTests(temp);
    runAbsentSessionTests(temp);
    namespace fs = std::filesystem;
    const auto root = temp/"preferences-parity"; fs::create_directories(root);
    auto write = [&](const char *name,const std::string &xml) {
        const auto path = root/name; std::ofstream out(path); out << xml; out.close(); return path.u8string();
    };
    const std::string gui = R"XML(<NotepadPlus><GUIConfigs>
        <GUIConfig name="ToolBar" visible="no">standard</GUIConfig>
        <GUIConfig name="StatusBar">hide</GUIConfig>
        <GUIConfig name="TabBar" hide="yes" dragAndDrop="no" closeButton="no" doubleClick2Close="yes"/>
        <GUIConfig name="RememberLastSession">no</GUIConfig>
        <GUIConfig name="KeepSessionAbsentFileEntries">yes</GUIConfig>
        <GUIConfig name="DetectEncoding">no</GUIConfig>
        <GUIConfig name="MaintainIndent">2</GUIConfig>
        <GUIConfig name="MarkAll" matchCase="yes" wholeWordOnly="no"/>
        <GUIConfig name="ScintillaViewsSplitter">horizontal</GUIConfig>
        <GUIConfig name="TabSetting" size="6" replaceBySpace="yes" backspaceUnindent="yes"/>
        <GUIConfig name="Caret" width="3" blinkRate="0"/>
        <GUIConfig name="NewDocDefaultSettings" format="1" encoding="3" lang="22" codepage="-1" openAnsiAsUTF8="yes"/>
        <GUIConfig name="Backup" action="0" isSnapshotMode="no" snapshotBackupTiming="7000"/>
        <GUIConfig name="auto-completion" autoCAction="1" triggerFromNbChar="7" autoCIgnoreNumbers="yes"
            insertSelectedItemUseENTER="no" insertSelectedItemUseTAB="yes" funcParams="no"/>
        <GUIConfig name="auto-insert" parentheses="yes" brackets="yes" curlyBrackets="no"
            doubleQuotes="yes" quotes="no" htmlXmlTag="yes"><UserDefinePair open="60" close="62"/></GUIConfig>
        <GUIConfig name="insertDateTime" customizedFormat="dd/MM/yyyy" reverseDefaultOrder="yes"/>
        <GUIConfig name="ScintillaPrimaryView" lineNumberMargin="hide" bookMarkMargin="hide" indentGuideLine="show"
            lineNumberDynamicWidth="no" folderMarkStyle="circle" selectedTextForegroundSingleColor="yes"
            whiteSpaceShow="show" eolShow="show" wrapSymbolShow="show" Wrap="yes" lineWrapMethod="aligned"
            virtualSpace="yes" scrollBeyondLastLine="yes" multiSelection="no" lineCopyCutWithoutSelection="no"
            zoom="3" paddingLeft="12" paddingRight="15" distractionFreeDivPart="5"
            currentLineIndicator="2" currentLineFrameWidth="2"/>
        <GUIConfig name="Searching" fillFindFieldWithSelected="no" fillFindFieldSelectCaret="yes"
            replaceStopsWithoutFindingNext="yes" incrementalSearchBarAtTop="yes"/>
        <GUIConfig name="MISC" docPeekOnTab="yes"/>
        <GUIConfig name="DarkMode" enable="yes"/>
        <GUIConfig name="AppPosition" x="300" y="200" width="1000" height="700"/>
        </GUIConfigs></NotepadPlus>)XML";
    const auto config = write("config.xml",gui);
    EditorSettings candidate; NppImportReport report; std::string error;
    require(readNppConfiguration(config,candidate,error,nullptr,&report),"original config.xml imports preferences");
    require(report.preferences > 40 && report.omitted == std::vector<std::string>{"DarkMode","AppPosition"},
        "migration reports every unhandled platform field");
    require(std::string(languageChoices[candidate.defaultLanguage].label) == "Python",
        "LangType uses original enum rather than menu offset");
    require(candidate.defaultEncoding == "UTF-16 LE" && candidate.defaultEol == SC_EOL_CR && candidate.tabWidth == 6 &&
        !candidate.useTabs && candidate.maintainIndent == 2 && !candidate.detectEncoding && candidate.openAnsiAsUtf8,
        "new-document enum and portable editing preferences migrate");
    require(candidate.completion.mode == 1 && candidate.completion.triggerLength == 7 && !candidate.completion.acceptEnter &&
        candidate.completion.acceptTab && !candidate.completion.callTips && candidate.completion.pairs[0] &&
        candidate.completion.pairs[3] && !candidate.completion.pairs[4] && candidate.completion.customPairs[0].first == "<",
        "original completion modes and quote ordering are preserved");
    require(candidate.docPeekOnTab && !candidate.toolbarVisible && !candidate.tabbarVisible &&
        candidate.wrapIndentMode == 1 && candidate.currentLineMode == 2 && candidate.currentLineFrame == 2 &&
        !candidate.lineNumberDynamicWidth && candidate.foldMarkerStyle == 2 && candidate.selectionSingleForeground &&
        candidate.incrementalAtTop && !candidate.fillFindSelection && candidate.fillFindCaret && candidate.replaceStops,
        "view and search preferences migrate");
    require(!candidate.snapshotMode && candidate.recoveryVersions && candidate.snapshotIntervalMs == 7000 &&
        candidate.keepSessionAbsentFileEntries,
        "automatic recovery snapshots stay separate from version history");
    const auto persisted = (root/"settings.nsp").u8string(); EditorSettings loaded;
    require(saveSettings(persisted,candidate) && loadSettings(persisted,loaded) && loaded.defaultLanguage == candidate.defaultLanguage &&
        loaded.caretBlink == 0 && loaded.tabDoubleClickClose && loaded.docPeekOnTab && loaded.wrapIndentMode == 1 &&
        !loaded.lineNumberDynamicWidth && loaded.foldMarkerStyle == 2 && loaded.selectionSingleForeground &&
        loaded.incrementalAtTop && loaded.ansiEncoding == candidate.ansiEncoding,"portable preferences survive restart");
    require(loaded.keepSessionAbsentFileEntries,"original absent session preference survives settings restart");
    std::string decoded,encoding;
    require(decodeWithPreferences(std::string("\xc3\xa9",2),candidate,decoded,encoding,error) && decoded == "é" && encoding == "UTF-8",
        "open ANSI as UTF-8 honors strict valid UTF-8 without statistics");
    auto ansi = candidate; ansi.openAnsiAsUtf8 = false; ansi.ansiEncoding = "Windows-1250";
    require(decodeWithPreferences(std::string("\xa3",1),ansi,decoded,encoding,error) && decoded == "Ł" && encoding == "Windows-1250",
        "disabled detection consumes configurable original ANSI codepage");
    require(decodeWithPreferences(std::string("\xff\xfe\x41\0",4),ansi,decoded,encoding,error) && decoded == "A" &&
        encoding == "UTF-16 LE","BOM takes priority over disabled detection");
    require(!nppCommandId(48006) && nppCommandId(46001) == CmdStyleSettings,
        "theme import is unavailable while language style configuration remains accessible");
    for (int original = 46002;original <= 46095;++original) {
        const int command = nppCommandId(original);
        require(command >= CmdLanguageBase+1 && command < CmdLanguageBase+languageChoiceCount,
            "every original built-in language menu resolves");
    }
    require(nppCommandId(46002) == CmdLanguageBase+nppLanguageIndex(2) &&
        nppCommandId(46003) == CmdLanguageBase+2 && nppCommandId(46016) == CmdLanguageBase+1 &&
        std::string(languageChoices[nppCommandId(46089)-CmdLanguageBase].label) == "Go" && !nppCommandId(46000),
        "language command IDs follow menuCmdID.h, including text and Go");
    for (int original = 45020;original <= 45068;++original) {
        if (original == 45038 || original == 45039 || original == 45043) continue;
        const auto command = nppCommandId(original);
        const auto action = nppEncodingCommand(command,candidate);
        if (!TextEncoding::decodeAs("A",action.encoding,decoded,error))
            std::fprintf(stderr,"[preferences-parity] codec %d %s: %s\n",original,action.encoding.c_str(),error.c_str());
        require(command && action.reload && decoded == "A" && error.empty(),"original legacy codec resolves to a working converter");
    }
    require(nppCommandId(45004) && nppCommandId(45009) && nppCommandId(45008) &&
        nppEncodingCommand(nppCommandId(45042),candidate).encoding == "ISO-8859-15" &&
        nppEncodingCommand(nppCommandId(45004),candidate).mode &&
        !nppEncodingCommand(nppCommandId(45009),candidate).mode,
        "original Unicode mode and legacy conversion identifiers remain distinct");
    require(nppCommandId(44019) == CmdAllSymbols && nppCommandId(44027) == CmdSyncZoom &&
        nppCommandId(44097) == CmdMonitorFile,"show-all symbols and monitoring use verified original view IDs");
    const auto names = write("contextMenu.xml",R"XML(<NotepadPlus><ScintillaContextMenu>
        <Item MenuEntryName="File" MenuItemName="Close All Unchanged"/>
        <Item MenuEntryName="View" MenuItemName="Show Indent Guide"/>
        <Item MenuEntryName="Language" MenuItemName="Objective-C"/>
        <Item MenuEntryName="Language" MenuItemName="JSON5"/>
        <Item MenuEntryName="Encoding" MenuItemName="Windows-1250"/>
        </ScintillaContextMenu></NotepadPlus>)XML");
    auto context = candidate;
    require(readNppConfiguration(names,context,error) && context.contextMenu.size() == 5 &&
        context.contextMenu[0].command == CmdCloseUnchanged && context.contextMenu[1].command == CmdIndentGuides &&
        context.contextMenu[2].command == nppCommandId(46014) && context.contextMenu[4].command == nppCommandId(45020),
        "actual resource names resolve new utility, dialect and character-set entries");
    const auto broken = write("invalid.xml",R"XML(<NotepadPlus><GUIConfigs>
        <GUIConfig name="Caret" width="2" blinkRate="0"/><GUIConfig name="TabSetting" size="broken"/>
        </GUIConfigs></NotepadPlus>)XML");
    auto unchanged = candidate;
    require(!readNppConfiguration(broken,unchanged,error) && unchanged.caretWidth == candidate.caretWidth &&
        unchanged.tabWidth == candidate.tabWidth,"malformed preferences cannot partially publish");
    const auto unsupported = write("unsupported.xml",R"XML(<NotepadPlus><GUIConfigs>
        <GUIConfig name="Caret" width="2"/></GUIConfigs><ScintillaContextMenu><Item id="49999"/>
        </ScintillaContextMenu></NotepadPlus>)XML");
    require(!readNppConfiguration(unsupported,unchanged,error) && unchanged.caretWidth == candidate.caretWidth,
        "unsupported commands fail entire mixed preferences import");

    MainFrame frame((root/"state").u8string()); frame.Show();
    struct Cleanup {
        MainFrame &frame;
        ~Cleanup() { for (const auto &[id,view] : frame.docs_) view->send(SCI_SETSAVEPOINT); }
    } cleanup{frame};
    const int originalDoc = frame.app_.activeDocument();
    require(frame.GetMenuBar()->FindItem(CmdImportNppConfiguration),"graphical import entry exists");
    require(frame.importNppConfiguration(config,report,error),"graphical import path publishes validated preferences");
    const auto recoveryFile = fs::path(frame.stateDirectory())/"recovery.nss";
    std::ifstream previousRecovery(recoveryFile);
    const std::string priorSnapshot((std::istreambuf_iterator<char>(previousRecovery)),{});
    frame.app_.checkpoint();
    std::ifstream currentRecovery(recoveryFile);
    require(std::string((std::istreambuf_iterator<char>(currentRecovery)),{}) == priorSnapshot,
        "disabled snapshot mode leaves previous automatic snapshot untouched");
    frame.app_.onCommand(CmdNew); const int id = frame.app_.activeDocument();
    auto *view = frame.docs_.at(id)->activeView();
    require(frame.app_.documentEncoding(id) == "UTF-16 LE" && view->send(SCI_GETEOLMODE) == SC_EOL_CR &&
        view->send(SCI_GETTABWIDTH) == 4 && !view->send(SCI_GETUSETABS) &&
        frame.FindWindowByName("editor_toolbar",&frame) && !frame.FindWindowByName("editor_toolbar",&frame)->IsShown() &&
        !frame.GetStatusBar()->IsShown() && frame.tabGroup(0)->GetTabCtrlHeight() == 0 &&
        !(frame.tabGroup(0)->GetWindowStyleFlag()&wxAUI_NB_TAB_MOVE),"new document and actual window consume migrated defaults");
    require(view->send(SCI_GETCARETWIDTH) == 3 && view->send(SCI_GETCARETPERIOD) == 0 &&
        view->send(SCI_GETWRAPINDENTMODE) == SC_WRAPINDENT_SAME && !view->send(SCI_GETMULTIPLESELECTION) &&
        view->send(SCI_GETMARGINWIDTHN,0) == 0 && view->send(SCI_GETMARGINWIDTHN,1) == 0 &&
        view->send(SCI_GETMARGINLEFT) == 12 && view->send(SCI_GETENDATLASTLINE) == 0,"ordinary projection consumes view options");
    require(view->send(SCI_GETCARETLINEFRAME) == 2,"ordinary current-line frame consumes original width");
    require(view->send(SCI_MARKERSYMBOLDEFINED,SC_MARKNUM_FOLDER) == SC_MARK_CIRCLEPLUS &&
        view->send(SCI_MARKERSYMBOLDEFINED,SC_MARKNUM_FOLDEREND) == SC_MARK_CIRCLEPLUSCONNECTED &&
        view->send(SCI_GETELEMENTISSET,SC_ELEMENT_SELECTION_TEXT) &&
        view->send(SCI_GETELEMENTISSET,SC_ELEMENT_SELECTION_ADDITIONAL_TEXT),
        "ordinary fold marker family and all selection foregrounds consume imported settings");
    const auto python = frame.app_.syntaxForPath("",candidate.defaultLanguage);
    require(python.lexer == "python","default language is applied to untitled documents");
    SettingsDialog settings(&frame,candidate,{});
    require(settings.result().defaultLanguage == candidate.defaultLanguage && settings.result().caretBlink == 0 &&
        settings.result().replaceStops && settings.result().tabDoubleClickClose,"settings controls preserve imported preferences");
    auto *foldChoice = dynamic_cast<wxChoice *>(wxWindow::FindWindowByName("fold_marker_style",&settings));
    require(foldChoice && foldChoice->GetSelection() == 2 && !settings.result().lineNumberDynamicWidth &&
        settings.result().selectionSingleForeground,"graphical view settings preserve newly imported values");
    foldChoice->SetSelection(4);
    require(settings.result().foldMarkerStyle == 4,"actual folding choice can hide folding margin");
    const auto path = root/"ordinary.cpp"; { std::ofstream out(path); out << "int value;\n"; }
    frame.app_.openPath(path.u8string());
    require(frame.app_.documents().back().language == "cpp","file extension retains authority over new-document language");
    auto await = [](auto ready) {
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (!ready() && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); wxTheApp->ProcessPendingEvents(); std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        require(ready(),"preference editor operation completes");
    };
    const auto pagedPath = root/"paged.txt"; { std::ofstream out(pagedPath); out << "one\ntwo\n"; }
    PagedSession state; state.path = pagedPath.u8string(); state.encoding = "UTF-8"; state.selected = true;
    frame.restorePagedSessions({state});
    require(!frame.diskDocs_.empty(),"paged preference fixture opens");
    auto *disk = frame.diskDocs_.rbegin()->second; await([&] { return disk->document() && !disk->busy(); });
    disk->refreshAppearance(); await([&] { return !disk->busy(); });
    auto *diskView = disk->editor();
    require(diskView->send(SCI_GETCARETWIDTH) == 3 && diskView->send(SCI_GETCARETPERIOD) == 0 &&
        diskView->send(SCI_GETMARGINWIDTHN,0) == 0 && diskView->send(SCI_GETMARGINWIDTHN,1) == 0 &&
        diskView->send(SCI_GETTABWIDTH) == 6 && !diskView->send(SCI_GETMULTIPLESELECTION),
        "paged projection consumes same migrated preferences");
    require(diskView->send(SCI_MARKERSYMBOLDEFINED,SC_MARKNUM_FOLDER) == SC_MARK_CIRCLEPLUS &&
        diskView->send(SCI_GETELEMENTISSET,SC_ELEMENT_SELECTION_TEXT),"paged markers and selection foreground match ordinary controls");
    const auto legacyDiskPath = root/"legacy-paged.txt";
    { std::ofstream out(legacyDiskPath,std::ios::binary); out << char(0xa3); }
    DiskEditorFrame legacyDisk(&frame,legacyDiskPath.u8string(),(root/"legacy-cache").u8string(),false,false,0,1,&frame.app_);
    await([&] { return legacyDisk.document() && !legacyDisk.busy(); });
    require(legacyDisk.document()->encoding() == "Windows-1252" && legacyDisk.editor()->GetText() == "£",
        "paged opening honors disabled detection and ANSI default");
    legacyDisk.dispatchCommand(nppCommandId(45020)); await([&] { return !legacyDisk.busy(); });
    require(legacyDisk.document()->encoding() == "Windows-1250" && legacyDisk.editor()->GetText() == "Ł",
        "original legacy command reinterprets paged bytes rather than converting characters");
    auto visible = frame.app_.settings(); visible.toolbarVisible = visible.statusbarVisible = visible.tabbarVisible = true;
    visible.multipleSelection = true; visible.currentLineMode = 1; frame.app_.setSettings(visible);
    await([&] { return !disk->busy(); });
    frame.showEditor(id); frame.app_.onTabChanged(id);
    wxCommandEvent clone(wxEVT_MENU,CmdCloneOtherView); frame.GetEventHandler()->ProcessEvent(clone);
    auto *splitter = dynamic_cast<wxSplitterWindow *>(frame.tabGroup(0)->GetParent()->GetParent());
    require(splitter && splitter->IsSplit() && splitter->GetSplitMode() == wxSPLIT_HORIZONTAL,
        "migrated splitter orientation drives real document groups");
    const auto settingsFile = fs::path(frame.stateDirectory())/"settings.nsp";
    // Release the read handle before each import so Windows can replace settings.nsp.
    const auto readSettingsBytes = [&] {
        std::ifstream in(settingsFile,std::ios::binary);
        require(in.is_open(),"open persisted settings for comparison");
        const std::string bytes((std::istreambuf_iterator<char>(in)),{});
        require(!in.bad(),"read persisted settings for comparison");
        return bytes;
    };
    const auto before = readSettingsBytes();
    require(!frame.importNppConfiguration(broken,report,error),"graphical import rejects malformed preferences");
    const auto after = readSettingsBytes();
    require(before == after && frame.app_.settings().caretWidth == 3,"failed GUI import preserves persisted settings");
    const auto shortcutFile = write("encoding-shortcut.xml",R"XML(<NotepadPlus><InternalCommands>
        <Shortcut id="45020" Ctrl="yes" Alt="yes" Shift="no" Key="123"/>
        </InternalCommands></NotepadPlus>)XML");
    const auto legacyPath = root/"legacy.txt"; { std::ofstream out(legacyPath,std::ios::binary); out << char(0xa3); }
    frame.app_.openPath(legacyPath.u8string());
    require(frame.app_.activeText() == "£","initial legacy text uses configured ANSI encoding");
    require(frame.importNppConfiguration(shortcutFile,report,error),"original legacy shortcut imports through GUI path");
    auto *legacyView = frame.docs_.at(frame.app_.activeDocument())->activeView();
    wxKeyEvent key(wxEVT_KEY_DOWN); key.m_keyCode = WXK_F12; key.SetControlDown(true); key.SetAltDown(true);
    key.SetEventObject(legacyView); legacyView->GetEventHandler()->ProcessEvent(key);
    await([&] { return frame.app_.activeText() == "Ł"; });
    require(frame.app_.documentEncoding(frame.app_.activeDocument()) == "Windows-1250",
        "imported shortcut actually reopens ordinary source in original legacy charset");
    frame.showEditor(id); frame.app_.onTabChanged(id);
    // Test the actual character notification used by typing Enter.
    auto s = frame.app_.settings(); s.maintainIndent = 2; frame.app_.setSettings(s);
    frame.send(id,SCI_SETEOLMODE,SC_EOL_CR,0);
    frame.send(id,SCI_SETTEXT,0,reinterpret_cast<intptr_t>("      text")); frame.send(id,SCI_GOTOPOS,10,0);
    frame.send(id,SCI_ADDTEXT,1,reinterpret_cast<intptr_t>("\r"));
    SCNotification n{}; n.nmhdr.code = SCN_CHARADDED; n.ch = '\r'; frame.app_.onNotify(id,&n);
    require(frame.send(id,SCI_GETLINEINDENTATION,1,0) == 6,"imported basic indentation changes typed newline");
    frame.send(id,SCI_SETSAVEPOINT,0,0); frame.send(originalDoc,SCI_SETSAVEPOINT,0,0);
    // The original advanced rules distinguish braces, single-line controls and Python operators.
    s.maintainIndent = 1;
    frame.app_.onCommand(static_cast<Command>(CmdLanguageBase+languageChoiceForIdentity("cpp")));
    const auto indentSend = [&](unsigned m,uintptr_t w,intptr_t l) { return frame.send(id,m,w,l); };
    frame.send(id,SCI_SETTEXT,0,reinterpret_cast<intptr_t>("if (ready) {\r}")); frame.send(id,SCI_GOTOPOS,13,0);
    error.clear(); maintainAutomaticIndent(indentSend,'\r',"cpp",s,error);
    require(error.empty() && frame.send(id,SCI_GETLINEINDENTATION,1,0) == 6 &&
        frame.send(id,SCI_GETLINECOUNT,0,0) == 3,"advanced brace indentation creates aligned closing line");
    frame.send(id,SCI_SETTEXT,0,reinterpret_cast<intptr_t>("if (ready)\r")); frame.send(id,SCI_GOTOPOS,11,0);
    maintainAutomaticIndent(indentSend,'\r',"cpp",s,error);
    require(frame.send(id,SCI_GETLINEINDENTATION,1,0) == 6,"single-line control gets original advanced indent");
    frame.send(id,SCI_SETSAVEPOINT,0,0);

    std::fprintf(stderr,"[preferences-parity] ANSI modes versus conversion, ordinary and paged bytes\n");
    {
        TestHost host; host.configPath = (root/"encoding-state").u8string();
        App app(host); host.observer = &app; app.start();
        auto modes = app.settings(); modes.defaultEncoding = "UTF-8"; modes.ansiEncoding = "Windows-1252";
        modes.detectEncoding = false; modes.openAnsiAsUtf8 = true;
        require(app.setSettings(modes),"apply encoding-mode preferences");
        for (const auto *sourceEncoding : {"UTF-8","UTF-8 BOM","UTF-16 LE","UTF-16 BE"}) {
            app.onCommand(CmdEncodingUtf8); host.text("é");
            if (std::string(sourceEncoding) == "UTF-8 BOM") app.onCommand(CmdEncodingUtf8Bom);
            else if (std::string(sourceEncoding) == "UTF-16 LE") app.onCommand(CmdEncodingUtf16LE);
            else if (std::string(sourceEncoding) == "UTF-16 BE") app.onCommand(CmdEncodingUtf16BE);
            app.onCommand(static_cast<Command>(nppCommandId(45004)));
            std::string raw;
            require(host.text() == "Ã©" && app.documentEncoding(app.activeDocument()) == "Windows-1252" &&
                TextEncoding::encode(host.text(),app.documentEncoding(app.activeDocument()),raw,error) && raw == "é",
                "ANSI mode reinterprets internal UTF-8 bytes, independent of Unicode output format");
            host.savePath = (root/"ordinary-mode-copy.txt").u8string(); app.onCommand(CmdSaveCopy);
            std::ifstream modeCopy(host.savePath,std::ios::binary);
            require(std::string((std::istreambuf_iterator<char>(modeCopy)),{}) == "é",
                "ordinary save-copy writes the original internal bytes after ANSI mode selection");
            app.onCommand(static_cast<Command>(nppCommandId(45008)));
            require(host.text() == "é" && app.documentEncoding(app.activeDocument()) == "UTF-8",
                "UTF-8 mode restores interpretation of unchanged internal bytes");

            std::string sourceBytes;
            require(TextEncoding::encode("é",sourceEncoding,sourceBytes,error),"encode mode source fixture");
            const auto modePath = root/("mode-"+std::string(sourceEncoding)+".txt");
            require(writeFileAtomic(modePath.u8string(),sourceBytes,error),"write mode source fixture");
            DiskEditorFrame paged(host.parent,modePath.u8string(),(root/"mode-cache").u8string(),false,false,0,1,&app);
            await([&] { return paged.document() && !paged.busy(); });
            paged.dispatchCommand(nppCommandId(45004)); await([&] { return !paged.busy(); });
            require(paged.editor()->GetText() == "Ã©" && paged.document()->encoding() == "Windows-1252" &&
                paged.document()->read(0,paged.document()->size(),raw,error) && raw == "é",
                "paged ANSI mode preserves internal UTF-8 bytes and omits storage BOM");
            paged.dispatchCommand(nppCommandId(45008)); await([&] { return !paged.busy(); });
            require(paged.editor()->GetText() == "é" && paged.document()->encoding() == "UTF-8",
                "paged UTF-8 mode restores characters");
            paged.dispatchCommand(nppCommandId(45009)); await([&] { return !paged.busy(); });
            require(paged.editor()->GetText() == "é" && paged.document()->encoding() == "Windows-1252" &&
                paged.document()->read(0,paged.document()->size(),raw,error) && raw == std::string("\xe9",1),
                "paged ANSI conversion preserves characters and actually transcodes output bytes");
            const auto before = paged.document()->version();
            DiskDocument::Progress progress;
            require(!const_cast<DiskDocument *>(paged.document())->changeEncodingMode("UTF-8",progress,error) &&
                paged.document()->version() == before && paged.document()->encoding() == "Windows-1252" &&
                paged.document()->read(0,1,raw,error) && raw == std::string("\xe9",1),
                "failed paged UTF-8 interpretation preserves bytes, encoding and undo version");
            paged.dispatchCommand(CmdUndo); await([&] { return !paged.busy(); });
            require(paged.editor()->GetText() == "é" && paged.document()->encoding() == "UTF-8",
                "one undo restores paged conversion content and encoding");
            paged.finishShutdown();
        }
        app.onCommand(static_cast<Command>(nppCommandId(45009)));
        std::string raw;
        require(host.text() == "é" && TextEncoding::encode(host.text(),app.documentEncoding(app.activeDocument()),raw,error) &&
            raw == std::string("\xe9",1),"ordinary ANSI conversion preserves characters with different bytes");
        host.savePath = (root/"ordinary-converted-copy.txt").u8string(); app.onCommand(CmdSaveCopy);
        std::ifstream convertedCopy(host.savePath,std::ios::binary);
        require(std::string((std::istreambuf_iterator<char>(convertedCopy)),{}) == std::string("\xe9",1),
            "ordinary save-copy writes transcoded bytes after ANSI conversion");
        host.lastAlert.clear(); app.onCommand(static_cast<Command>(nppCommandId(45008)));
        require(!host.lastAlert.empty() && host.text() == "é" && app.documentEncoding(app.activeDocument()) == "Windows-1252",
            "failed ordinary UTF-8 interpretation preserves buffer and encoding");
        app.onCommand(CmdEncodingUtf8);
        const auto explicitPath = root/"explicit-mode.txt";
        require(writeFileAtomic(explicitPath.u8string(),"é",error),"write original explicit-charset fixture");
        app.openPath(explicitPath.u8string());
        app.onCommand(static_cast<Command>(nppCommandId(45020)));
        require(host.text() != "é","explicit charset reload interprets original file bytes");
        app.onCommand(static_cast<Command>(nppCommandId(45008)));
        require(host.text() == "é","leaving explicit charset reloads source before selecting Unicode mode");
        DiskEditorFrame explicitPaged(host.parent,explicitPath.u8string(),(root/"explicit-cache").u8string(),false,false,0,1,&app);
        await([&] { return explicitPaged.document() && !explicitPaged.busy(); });
        explicitPaged.dispatchCommand(nppCommandId(45020)); await([&] { return !explicitPaged.busy(); });
        require(explicitPaged.editor()->GetText() != "é","paged explicit charset reinterprets original file bytes");
        explicitPaged.dispatchCommand(nppCommandId(45008)); await([&] { return !explicitPaged.busy(); });
        require(explicitPaged.editor()->GetText() == "é","paged Unicode mode resets explicit charset from source");
        explicitPaged.finishShutdown();
        host.sci(SCI_SETSAVEPOINT);
    }
    {
        const auto source = root/"margin-positions.txt";
        std::string text;
        for (int n = 0;n < 12000;++n) text += "row value\n";
        require(writeFileAtomic(source.u8string(),text,error),error.c_str());
        MainFrame margins((root/"margin-state").u8string()); margins.Show();
        margins.app_.openPath(source.u8string());
        const int doc = margins.app_.activeDocument();
        auto *views = margins.docs_.at(doc); views->setDual(true);
        wxTheApp->Yield(true);
        auto preferences = margins.app_.settings(); preferences.wrap = false;
        preferences.lineNumberDynamicWidth = false; preferences.foldMarkerStyle = 4;
        preferences.selectionSingleForeground = true;
        LanguageStyle selection; selection.lexer = "*"; selection.name = "Selected text colour"; selection.foreground = 0x563412;
        preferences.styles.push_back(selection);
        require(margins.app_.setSettings(preferences),"apply ordinary fixed margins and explicit foreground");
        const auto unit = views->primary()->send(SCI_TEXTWIDTH,STYLE_LINENUMBER,reinterpret_cast<intptr_t>("8"));
        require(views->primary()->send(SCI_GETMARGINWIDTHN,0) == 8+5*unit &&
            views->secondary()->send(SCI_GETMARGINWIDTHN,0) == 8+5*unit &&
            views->primary()->send(SCI_GETMARGINWIDTHN,3) == 0,"fixed margin uses full document digits and folding can be hidden");
        for (auto *pane : {views->primary(),views->secondary()})
            for (int element : {SC_ELEMENT_SELECTION_TEXT,SC_ELEMENT_SELECTION_INACTIVE_TEXT,SC_ELEMENT_SELECTION_ADDITIONAL_TEXT})
                require((uint32_t(pane->send(SCI_GETELEMENTCOLOUR,element))&0xffffff) == 0x563412,
                    "main inactive and additional selections use imported foreground in both clones");
        preferences.lineNumberDynamicWidth = true; preferences.selectionSingleForeground = false;
        require(margins.app_.setSettings(preferences),"switch to dynamic per-view margins");
        views->primary()->send(SCI_SETFIRSTVISIBLELINE,0); views->secondary()->send(SCI_SETFIRSTVISIBLELINE,11000);
        wxTheApp->Yield(true);
        require(views->primary()->send(SCI_GETMARGINWIDTHN,0) == 8+3*unit &&
            views->secondary()->send(SCI_GETMARGINWIDTHN,0) == 8+5*unit,
            "clones retain distinct margin widths for their visible source lines");
        for (auto *pane : {views->primary(),views->secondary()})
            for (int element : {SC_ELEMENT_SELECTION_TEXT,SC_ELEMENT_SELECTION_INACTIVE_TEXT,SC_ELEMENT_SELECTION_ADDITIONAL_TEXT})
                require(!pane->send(SCI_GETELEMENTISSET,element),"turning off uniform foreground restores syntax colors in every clone");
        const int symbols[]{SC_MARK_PLUS,SC_MARK_ARROW,SC_MARK_CIRCLEPLUS,SC_MARK_BOXPLUS,SC_MARK_BOXPLUS};
        for (int style = 0;style < 5;++style) {
            preferences.foldMarkerStyle = style;
            require(margins.app_.setSettings(preferences),"apply each original fold style");
            require(views->primary()->send(SCI_MARKERSYMBOLDEFINED,SC_MARKNUM_FOLDER) == symbols[style] &&
                (views->primary()->send(SCI_GETMARGINWIDTHN,3) == 0) == (style == 4),
                "all original marker styles and hide mode reach actual control");
        }
        DiskEditorFrame paged(&margins,source.u8string(),(root/"margin-paged-cache").u8string(),false,false,0,1,&margins.app_);
        paged.Show(); await([&] { return paged.document() && !paged.busy(); });
        paged.gotoLine(11001); await([&] { return !paged.busy(); }); wxTheApp->Yield(true);
        const auto pagedUnit = paged.editor()->send(SCI_TEXTWIDTH,STYLE_LINENUMBER,reinterpret_cast<intptr_t>("8"));
        require(paged.editor()->send(SCI_GETMARGINWIDTHN,0) == 8+5*pagedUnit &&
            paged.editor()->send(SCI_GETMARGINWIDTHN,3) == 0,"paged dynamic margin uses global line numbers and retains hidden folds");
        paged.gotoLine(1); await([&] { return !paged.busy(); }); wxTheApp->Yield(true);
        require(paged.editor()->send(SCI_GETMARGINWIDTHN,0) == 8+3*pagedUnit,"paged dynamic margin shrinks on return to first lines");
        preferences.lineNumberDynamicWidth = false;
        require(margins.app_.setSettings(preferences),"restore full-document margin width");
        paged.refreshAppearance(); wxTheApp->Yield(true);
        // Refreshing the appearance can change the line-number font.
        const auto fixedUnit = paged.editor()->send(SCI_TEXTWIDTH,STYLE_LINENUMBER,reinterpret_cast<intptr_t>("8"));
        require(paged.editor()->send(SCI_GETMARGINWIDTHN,0) == 8+5*fixedUnit,"paged fixed width is based on whole file");
        paged.finishShutdown();
    }
}
