#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "App.h"
#include <wx/evtloop.h>
#include "Scintilla.h"
#include "TextEncoding.h"
#include "SearchOptions.h"
#include "EditorBridge.h"
#include "SearchDialog.h"
#include "NotebookOrder.h"
#include "EditorViews.h"
#include "WorkspacePanel.h"
#include "SettingsDialog.h"
#include "FolderSearch.h"
#include "AtomicFile.h"
#include "SearchResultsPanel.h"
#include "FolderSearchDialog.h"
#include "ColumnDialog.h"
#include "CodeIntelligence.h"
#include "TextAlgorithms.h"
#include "VersionHistory.h"
#include "FileFollower.h"
#include "HistoryDialog.h"
#include "DocumentTools.h"
#include "ToolsDialog.h"
#include "MarkdownPreview.h"
#include "Printing.h"
#include "ExtensionsDialog.h"
#include "ComparisonDialog.h"
#include <chrono>
#include <thread>
#include <limits>
#include <wx/wx.h>
#include <wx/utils.h>
#include <wx/stdpaths.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif
#ifdef __APPLE__
#include <CoreText/CoreText.h>
#endif

struct TestHost : Host {
    std::vector<EditorBridge *> editors;
    wxFrame *parent = nullptr;
    App *observer = nullptr;
    int number = 3;
    bool reloadExternal = false, overwriteExternal = false;
    int reloadQuestions = 0, overwriteQuestions = 0;
    bool keepAbsentSessionFiles = false;
    int absentSessionQuestions = 0;
    bool askKeepAbsentSessionFiles(const std::string &,bool) override {
        ++absentSessionQuestions; return keepAbsentSessionFiles;
    }
    std::vector<int> visibleIDs;
    std::vector<int> visibleDocumentIDs() const override { return visibleIDs; }
    bool askReloadExternal(const std::string &) override {
        ++reloadQuestions;
        return reloadExternal;
    }
    bool askOverwriteExternal(const std::string &) override {
        ++overwriteQuestions;
        return overwriteExternal;
    }
    bool fullScreenState = false, topState = false;
    void setFullScreen(bool value) override { fullScreenState = value; }
    void setAlwaysOnTop(bool value) override { topState = value; }
    int promptNumber(const std::string &, int, int) override { return number; }
    int current = 0;
    FindRequest request;
    SaveChoice choice = SaveChoice::Discard;
    SaveAllChoice allChoice = SaveAllChoice::Save;
    int saveAllQuestions = 0,savePathQuestions = 0,quitRequests = 0;
    std::string openPath, savePath, configPath, lastAlert, folder, encodingChoice, lastStatus, clipboard, lastCopy;
    std::string renameTabName,lastSaveSuggestion;
    bool acceptTabRename = false;
    std::vector<PagedSession> paged, restoredPaged;
    std::vector<PagedSession> pagedSessions(bool) override { return paged; }
    bool capturePagedArchive(std::vector<PagedSession> &states,std::string &) override {
        states = paged;
        return std::all_of(states.begin(),states.end(),[](const PagedSession &s) { return s.archiveSource != nullptr; });
    }
    void restorePagedSessions(const std::vector<PagedSession> &states) override { restoredPaged = states; }
    std::string clipboardText() override { return clipboard; }
    std::string promptEncoding(const std::string &,bool) override { return encodingChoice; }
    ~TestHost() {
        observer = nullptr;
        delete parent;
    }
    intptr_t send(int doc, unsigned msg, uintptr_t w, intptr_t l) override {
        if (msg == SCI_COPYTEXT) lastCopy.assign(reinterpret_cast<const char *>(l),w);
        return editors.at(doc - 1)->send(msg, w, l);
    }
    int createEditor() override {
        if (!parent) {
            parent = new wxFrame(nullptr, wxID_ANY, "NotepadSharp behavior tests",wxDefaultPosition,wxSize(800,600));
            parent->Show();
        }
        const int id = static_cast<int>(editors.size() + 1);
        editors.push_back(new EditorBridge(parent, [this,id](const SCNotification &n) {
            if (observer) observer->onNotify(id, &n);
        }));
        editors.back()->SetSize(parent->GetClientSize());
        return static_cast<int>(editors.size());
    }
    void destroyEditor(int doc) override {
        delete editors.at(doc - 1);
        editors.at(doc - 1) = nullptr;
    }
    void showEditor(int doc) override {
        current = doc;
        for(size_t i=0;i<editors.size();++i) if(editors[i]) editors[i]->Show(static_cast<int>(i+1)==doc);
        editors.at(doc-1)->SetFocus();
    }
    void setWindowTitle(const std::string &) override {}
    void setStatus(const std::string &value) override { lastStatus=value; }
    void setTabTitle(int, const std::string &) override {}
    std::string promptDirectory() override { return folder; }
    std::string promptOpenPath() override { return openPath; }
    std::string promptSavePath(const std::string &suggested) override {
        ++savePathQuestions; lastSaveSuggestion = suggested; return savePath;
    }
    bool promptRenameTab(const std::string &,std::string &name) override {
        name = renameTabName; return acceptTabRename;
    }
    SaveChoice askSave(const std::string &) override { return choice; }
    SaveAllChoice askSaveAll(size_t) override { ++saveAllQuestions; return allChoice; }
    void alert(const std::string &message) override { lastAlert = message; }
    std::string stateDirectory() const override { return configPath; }
    FindRequest promptFind(const FindRequest &, bool) override { return request; }
    int promptGoto(int, int) override { return 1; }
    std::string monoFont() const override { return "Consolas"; }
    int defaultEol() const override { return SC_EOL_CRLF; }
    void quit() override { ++quitRequests; }
    intptr_t sci(unsigned msg, uintptr_t w = 0, intptr_t l = 0) { return send(current, msg, w, l); }
    void text(const char *value) { sci(SCI_SETTEXT, 0, reinterpret_cast<intptr_t>(value)); }
    void type(int character) {
        wxKeyEvent event(wxEVT_CHAR);
        event.m_keyCode = character; event.m_uniChar = character;
        editors.at(current - 1)->GetEventHandler()->ProcessEvent(event);
    }
    std::string text() {
        const auto length = sci(SCI_GETLENGTH);
        std::string value(length + 1, '\0');
        sci(SCI_GETTEXT, length + 1, reinterpret_cast<intptr_t>(value.data()));
        value.resize(length);
        return value;
    }
};
void require(bool ok, const char *message) {
    if (!ok) {
        std::fprintf(stderr,"Assertion failed: %s\n",message);
        throw std::runtime_error(message);
    }
}
#include "SearchTests.h"
#include "AutomationTests.h"
#include "RecoveryTests.h"
#include "ToolsTests.h"
#include "ExtensionsTests.h"
#include "DiskEditorTests.h"
#include "LanguageTests.h"
#include "SearchParityTests.h"
#include "UsabilityTests.h"
#include "DiskSyntaxTests.h"
#include "ResourceLimitTests.h"
#include "DiskSessionTests.h"
#include "SessionViewTests.h"

struct SharedViewHost final : TestHost {
    std::vector<EditorViews *> views;
    int modifications = 0;
    int createEditor() override {
        if (!parent) {
            parent = new wxFrame(nullptr,wxID_ANY,"Shared view tests",wxDefaultPosition,wxSize(900,600));
            parent->Show();
        }
        const int id = static_cast<int>(editors.size()+1);
        auto *view = new EditorViews(parent,[this,id](const SCNotification &n) {
            if (n.nmhdr.code == SCN_MODIFIED && (n.modificationType & (SC_MOD_INSERTTEXT|SC_MOD_DELETETEXT))) ++modifications;
            if (observer) observer->onNotify(id,&n);
        });
        view->SetSize(parent->GetClientSize());
        views.push_back(view); editors.push_back(view->primary());
        return id;
    }
    intptr_t send(int doc,unsigned msg,uintptr_t w,intptr_t l) override { return views.at(doc-1)->send(msg,w,l); }
    void destroyEditor(int doc) override {
        delete views.at(doc-1); views.at(doc-1) = nullptr; editors.at(doc-1) = nullptr;
    }
    void showEditor(int doc) override {
        current = doc;
        for (size_t i=0;i<views.size();++i) if (views[i]) views[i]->Show(static_cast<int>(i+1)==doc);
        views.at(doc-1)->focusEditor();
    }
    void typeInActiveView(int character) {
        wxKeyEvent event(wxEVT_CHAR); event.m_keyCode=character; event.m_uniChar=character;
        views.at(current-1)->activeView()->GetEventHandler()->ProcessEvent(event);
    }
};
#include "NavigationPanelTests.h"
#include "MainTabsTests.h"
#include "SearchPreferencesTests.h"
#include "SearchHistoryTests.h"
#include "VisualWorkflowTests.h"
#include "SelectionParityTests.h"
#include "ThemeParityTests.h"
#include "EditingParityTests.h"
#include "LanguageCommentParityTests.h"
#include "UtilityPanelParityTests.h"
#include "PreferencesParityTests.h"
#include "DiskViewportTests.h"
#include "DiskFollowEditorTests.h"
#include "CompletionTests.h"
#include "NppMacroTests.h"
#include "ViewParityTests.h"
#include "ViewSyncTests.h"
#include "EditHelpersTests.h"
#include "ChangeHistoryTests.h"
#include "ColumnEditingTests.h"
#include "NativeLanguageTests.h"
#include "GoToPositionTests.h"
#include "EolModeTests.h"
#include "MacroRunnerTests.h"
#include "ResultSearchTests.h"
#include "RunDialogTests.h"
#include "SixGapTests.h"
#include "AdditionalParityTests.h"
int runTests(bool diskOnly = false,bool navigationOnly = false,bool nativeCoreOnly = false,bool nativeLineOnly = false,
    bool syntaxOnly = false,bool displayOnly = false,bool limitsOnly = false,bool selectionOnly = false,bool sessionOnly = false,
    bool publicationOnly = false,bool udlOnly = false,bool symbolPanelOnly = false,bool extensionsOnly = false,bool mainTabsOnly = false,
    bool viewportOnly = false,bool followOnly = false,bool commandsOnly = false,bool completionOnly = false,bool nppOnly = false,
    bool toolsOnly = false,bool searchOnly = false,bool selectionParityOnly = false,bool themeParityOnly = false,bool editingParityOnly = false,
    bool panelsParityOnly = false,bool preferencesParityOnly = false,bool viewSyncOnly = false,bool fileParityOnly = false,
    bool directionOnly = false,bool changeHistoryOnly = false,bool bookmarksOnly = false,bool hiddenEditsOnly = false,
    bool diskOperationsOnly = false,bool visualWorkflowOnly = false,bool macroWorkflowOnly = false,bool dialogLanguageOnly = false,
    bool columnOnly = false,bool nativeLanguageOnly = false,bool gotoOnly = false,bool eolOnly = false,
    bool macroRunnerOnly = false,bool resultSearchOnly = false,bool runDialogOnly = false,bool sixGapsOnly = false,
    bool additionalParityOnly = false) {
    try {
        std::fprintf(stderr,"[editor-tests] base\n");
#ifdef __APPLE__
        const auto executable=std::filesystem::u8path(NS_PARITY_APP_EXECUTABLE);
        const auto fontDirectory=executable.parent_path().parent_path()/"Resources"/"Fonts";
        int registeredFonts=0;
        for (const auto &entry : std::filesystem::directory_iterator(fontDirectory)) {
            if (entry.path().extension()!=".ttf") continue;
            const auto path=entry.path().u8string();
            auto url=CFURLCreateFromFileSystemRepresentation(nullptr,reinterpret_cast<const UInt8 *>(path.data()),path.size(),false);
            CFErrorRef error=nullptr;
            const bool registered=CTFontManagerRegisterFontsForURL(url,kCTFontManagerScopeProcess,&error);
            const bool already=error && CFErrorGetCode(error)==kCTFontManagerErrorAlreadyRegistered;
            if (error) CFRelease(error);
            CFRelease(url);
            require(registered || already,"bundled macOS font registers with CoreText");
            ++registeredFonts;
        }
        require(registeredFonts==16,"macOS bundle contains all 16 fonts in required Fonts directory");
        auto font=CTFontCreateWithName(CFSTR("JetBrainsMono-Regular"),12,nullptr);
        auto family=CTFontCopyFamilyName(font);
        const bool resolved=CFEqual(family,CFSTR("JetBrains Mono"));
        CFRelease(family); CFRelease(font);
        require(resolved,"bundled macOS font resolves to actual JetBrains Mono family");
#endif
#ifdef _WIN32
        wchar_t executable[32768]{};
        GetModuleFileNameW(nullptr, executable, 32768);
        const auto appPath = std::filesystem::path(executable).parent_path() / L"notepadSharp.exe";
        HMODULE module = LoadLibraryExW(appPath.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
        require(module != nullptr, "load application resources");
        HRSRC manifestResource = FindResourceW(module, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(24));
        require(manifestResource != nullptr, "embedded manifest");
        const auto manifestData =
            static_cast<const char *>(LockResource(LoadResource(module, manifestResource)));
        std::string manifest(manifestData, SizeofResource(module, manifestResource));
        require(manifest.find("PerMonitorV2") != std::string::npos,
                "PerMonitorV2 manifest embedded correctly");
        std::vector<HANDLE> fonts;
        for (int id = 500; id < 516; ++id) {
            HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
            require(resource != nullptr, "all 16 font faces embedded");
            DWORD count = 0;
            HANDLE font = AddFontMemResourceEx(LockResource(LoadResource(module, resource)),
                                               SizeofResource(module, resource), nullptr, &count);
            require(font && count > 0, "register embedded font");
            fonts.push_back(font);
        }
        HDC dc = CreateCompatibleDC(nullptr);
        HFONT probe = CreateFontW(-20, 0, 0, 0, 500, TRUE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0,
                                  L"JetBrains Mono");
        auto oldFont = SelectObject(dc, probe);
        wchar_t face[128]{};
        GetTextFaceW(dc, 128, face);
        require(std::wstring(face) == L"JetBrains Mono", "embedded font resolves without installation");
        SelectObject(dc, oldFont);
        DeleteObject(probe);
        DeleteDC(dc);
        for (HANDLE font : fonts)
            RemoveFontMemResourceEx(font);
        FreeLibrary(module);
#endif
        TestHost host;
        App app(host);
        app.start();
        {
            wxAuiNotebook notebook(host.parent,wxID_ANY,wxDefaultPosition,wxDefaultSize,wxAUI_NB_TOP|wxAUI_NB_TAB_MOVE);
            std::map<int,wxWindow *> pages;
            for(int id=1;id<=3;++id) {
                auto *page=new wxPanel(&notebook); pages[id]=page;
                notebook.AddPage(page,wxString::Format("Tab %d",id),true);
            }
            notebook.GetActiveTabCtrl()->MovePage(pages[3],0);
            require(documentTabOrder(notebook,pages)==std::vector<int>({3,1,2}),
                    "actual AUI display order is used after dragging tabs");
        }
        {
            FindRequest seed; seed.find="old"; seed.action=FindAction::FindAllOpen;
            wxTheApp->CallAfter([&] {
                auto *field=dynamic_cast<wxTextCtrl*>(wxWindow::FindWindowByName("search_find",host.parent));
                require(field!=nullptr,"modal search has actual input field");
                field->SetValue("new pattern");
                wxCommandEvent confirm(wxEVT_BUTTON,wxID_OK);
                field->GetParent()->GetEventHandler()->ProcessEvent(confirm);
            });
            const auto result=promptFindRequest(host.parent,seed,false);
            require(!result.cancelled&&result.find=="new pattern"&&result.action==FindAction::FindAllOpen,
                    "modal search returns newly confirmed parameters and preserves requested action");
            wxTheApp->CallAfter([&] {
                auto *field=wxWindow::FindWindowByName("search_find",host.parent);
                wxCommandEvent cancel(wxEVT_BUTTON,wxID_CANCEL);
                field->GetParent()->GetEventHandler()->ProcessEvent(cancel);
            });
            require(promptFindRequest(host.parent,seed,false).cancelled,"modal search cancel does not execute stale seed");
        }
        host.text("a  \r\nb\t\r\nlast ");
        app.onCommand(CmdTrimTrailing);
        require(host.text() == "a\r\nb\r\nlast", "trim trailing whitespace");
        app.onCommand(CmdUndo);
        require(host.text() == "a  \r\nb\t\r\nlast ", "trim is one undo action");
        app.onCommand(CmdEolLF);
        require(host.text() == "a  \nb\t\nlast ", "LF conversion");
        app.onCommand(CmdEolCRLF);
        require(host.text() == "a  \r\nb\t\r\nlast ", "CRLF conversion");
        host.text("abc ABC abc");
        host.request.find = "abc";
        host.request.replace = "";
        host.request.action = FindAction::ReplaceAll;
        host.request.cancelled = false;
        app.onCommand(CmdReplace);
        require(host.text() == "  ", "replace all with empty string");
        app.onCommand(CmdUndo);
        require(host.text() == "abc ABC abc", "replace all undo");
        host.text("a1 b22 c333");
        host.request.regex = true;
        host.request.find = "([a-z])([0-9]+)";
        host.request.replace = "\\2-\\1";
        app.onCommand(CmdReplace);
        require(host.text() == "1-a 22-b 333-c", "regex capture replacement");
        host.text("ab");
        host.request.find = "(?=.)";
        host.request.replace = "";
        app.onCommand(CmdReplace);
        require(host.text() == "ab", "zero width regex terminates");
        host.sci(SCI_GOTOPOS, 0);
        host.request.action = FindAction::Next;
        app.onCommand(CmdFind);
        require(host.sci(SCI_GETCURRENTPOS) == 0, "zero width first match");
        app.onCommand(CmdFindNext);
        require(host.sci(SCI_GETCURRENTPOS) == 1, "zero width next match advances");
        host.request.find = "[";
        host.request.action = FindAction::ReplaceAll;
        app.onCommand(CmdReplace);
        require(host.text() == "ab", "invalid regex leaves text intact");
        host.text("abc ABC abc");
        host.sci(SCI_SETSEL, 0, 3);
        app.onCommand(CmdUpperCase);
        require(host.text() == "ABC ABC abc", "uppercase");
        app.onCommand(CmdLowerCase);
        require(host.text() == "abc ABC abc", "lowercase");
        host.text("one\ntwo\nthree");
        host.sci(SCI_GOTOLINE, 0);
        app.onCommand(CmdToggleBookmark);
        host.sci(SCI_GOTOLINE, 2);
        app.onCommand(CmdToggleBookmark);
        app.onCommand(CmdNextBookmark);
        require(host.sci(SCI_GETCURRENTPOS) == 0, "bookmark wraps forward");
        app.onCommand(CmdPrevBookmark);
        require(host.sci(SCI_LINEFROMPOSITION, host.sci(SCI_GETCURRENTPOS)) == 2, "bookmark wraps backward");
        app.onCommand(CmdClearBookmarks);
        require(host.sci(SCI_MARKERNEXT, 0, 1) == -1, "clear bookmarks");
        app.onCommand(static_cast<Command>(CmdFontSizeBase + 24));
        app.onCommand(static_cast<Command>(CmdFontWeightBase + 4));
        app.onCommand(CmdFontItalic);
        app.onCommand(CmdNew);
        require(host.sci(SCI_STYLEGETSIZE, STYLE_DEFAULT) == 24, "new tab inherits font size");
        require(host.sci(SCI_STYLEGETWEIGHT, STYLE_DEFAULT) == 500, "new tab inherits weight");
        require(host.sci(SCI_STYLEGETITALIC, STYLE_DEFAULT) == 1, "new tab inherits italic");
        require(host.sci(SCI_GETMULTIPLESELECTION) == 1, "multiple selections enabled");
        app.onCommand(CmdCloseAll);
        require(host.editors.size() == 3, "close all creates one empty tab");
        host.sci(SCI_SETEOLMODE, SC_EOL_LF);
        host.text("z\nb\na\nb\n");
        app.onCommand(CmdSortAsc);
        require(host.text() == "a\nb\nb\nz\n", "sort ascending preserves final newline");
        app.onCommand(CmdUniqueLines);
        require(host.text() == "a\nb\nz\n", "deduplicate keeps first occurrence");
        app.onCommand(CmdUndo);
        require(host.text() == "a\nb\nb\nz\n", "deduplicate undo");
        host.text("a\tb\n");
        app.onCommand(CmdTabsToSpaces);
        require(host.text() == "a   b\n", "tab stops expanded");
        const auto temp = std::filesystem::temp_directory_path() /
                          ("notepadsharp-tests-" + std::to_string(wxGetProcessId()));
        std::filesystem::create_directories(temp);
        struct Cleanup {
            std::filesystem::path path;
            ~Cleanup() {
                std::error_code ec;
                std::filesystem::remove_all(path, ec);
            }
        } cleanup{temp};
        if (sixGapsOnly) { runSixGapTests(temp); return 0; }
        if (additionalParityOnly) { runAdditionalParityTests(temp); return 0; }
        if (macroWorkflowOnly) { runMacroWorkflowTests(temp,false); return 0; }
        if (visualWorkflowOnly) { runVisualWorkflowTests(temp); return 0; }
        if (directionOnly) { runViewParityTests(temp); std::puts("Native direction tests passed"); return 0; }
        if (changeHistoryOnly) { runChangeHistoryTests(temp); std::puts("Change history tests passed"); return 0; }
        if (bookmarksOnly) { runDiskEditorTests(temp,false,false,true); std::puts("Paged bookmark tests passed"); return 0; }
        if (hiddenEditsOnly) { runDiskEditorTests(temp,false,false,false,true); std::puts("Hidden edit tests passed"); return 0; }
        if (diskOperationsOnly) { runDiskEditorTests(temp,false,false,false,false,true); std::puts("Paged operation tests passed"); return 0; }
        if (syntaxOnly) { runDiskSyntaxTests(temp); return 0; }
        if (selectionParityOnly) { runSelectionParityTests(temp); std::puts("Selection parity tests passed"); return 0; }
        if (themeParityOnly) { runLanguageTests(temp); runThemeParityTests(temp); std::puts("Theme parity tests passed"); return 0; }
        if (editingParityOnly) { runEditingParityTests(temp); runEditHelpersTests(temp); std::puts("Editing parity tests passed"); return 0; }
        if (panelsParityOnly) {
            runLanguageCommentParityTests(temp);
            runUtilityPanelParityTests(temp);
            std::puts("Utility panel parity tests passed"); return 0;
        }
        if (dialogLanguageOnly) { runDialogLanguageTests(temp); std::puts("Dialog language tests passed"); return 0; }
        if (columnOnly) { runColumnEditingTests(temp); return 0; }
        if (macroRunnerOnly) { runMacroRunnerTests(temp); return 0; }
        if (resultSearchOnly) { runResultSearchTests(temp); return 0; }
        if (runDialogOnly) { runRunDialogTests(temp); return 0; }
        if (nativeLanguageOnly) { runNativeLanguageTests(temp); return 0; }
        if (gotoOnly) {
            wxFrame parent(nullptr,wxID_ANY,"Go To position acceptance"); parent.SetClientSize(1000,730); parent.Show();
            runGoToPositionTests(temp,&parent,awaitDiskEditorFrame); return 0;
        }
        if (eolOnly) {
            wxFrame parent(nullptr,wxID_ANY,"EOL mode acceptance"); parent.SetClientSize(1000,730); parent.Show();
            runEolModeTests(temp,&parent,awaitDiskEditorFrame); return 0;
        }
        if (preferencesParityOnly) { runPreferencesParityTests(temp); std::puts("Preferences parity tests passed"); return 0; }
        if (toolsOnly) { runToolsTests(temp); std::puts("External tool tests passed"); return 0; }
        if (searchOnly) {
            runSearchPreferencesTests(temp); runSearchHistoryTests(temp); runSearchTests(temp); runSearchParityTests(temp);
            std::puts("Search compatibility tests passed"); return 0;
        }
        if (completionOnly) { runCompletionTests(temp); std::puts("Completion tests passed"); return 0; }
        if (nppOnly) {
            runViewParityTests(temp);
            runNppMacroTests(temp);
            runUsabilityTests(temp);
            wxFrame parent(nullptr,wxID_ANY,"Original feature acceptance");
            parent.SetClientSize(1000,730); parent.Show();
            runRemainingParityTests(temp,&parent,awaitDiskEditorFrame);
            std::puts("Npp compatibility tests passed"); return 0;
        }
        if (commandsOnly) {
            wxFrame parent(nullptr,wxID_ANY,"Paged command acceptance");
            parent.SetClientSize(1000,730); parent.Show();
            runDiskCommandTests(temp,&parent,awaitDiskEditorFrame); return 0;
        }
        if (mainTabsOnly) { runMainTabsTests(temp); return 0; }
        if (viewSyncOnly) { runViewSyncTests(temp); return 0; }
        if (fileParityOnly) { runUsabilityTests(temp); runFileOperationParityTests(temp); return 0; }
        if (viewportOnly) { runDiskViewportTests(temp); return 0; }
        if (followOnly) { runDiskFollowEditorTests(temp); return 0; }
        if (symbolPanelOnly) { runNavigationPanelTests(temp); return 0; }
        if (extensionsOnly) { runExtensionsTests(temp); return 0; }
        if (udlOnly) { runUdlTests(temp); runLanguageCommentParityTests(temp); std::puts("UDL and language comment compatibility tests passed"); return 0; }
        if (limitsOnly) { runResourceLimitTests(temp); runRecoveryTests(temp); std::puts("Resource limit and backup recovery tests passed"); return 0; }
        if (sessionOnly) { runSessionViewTests(temp); runDiskSessionTests(temp); std::puts("Portable session tests passed"); return 0; }
        if (selectionOnly) {
            wxFrame parent(nullptr,wxID_ANY,"Full-document selection tests");
            const auto await = [](DiskEditorFrame &frame) {
                const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
                while (frame.busy() && std::chrono::steady_clock::now() < deadline) {
                    wxYieldIfNeeded(); frame.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
                require(!frame.busy(),"selection frame finishes background work");
            };
            const auto click = [](DiskEditorFrame &frame,const wxString &label) {
                for (auto *child : frame.GetChildren()) if (auto *button = dynamic_cast<wxButton *>(child))
                    if (button->GetLabel() == label) {
                        wxCommandEvent event(wxEVT_BUTTON,button->GetId()); button->GetEventHandler()->ProcessEvent(event); return;
                    }
                require(false,"selection test command exists");
            };
            runDiskSelectionTests(temp,&parent,await,click); std::puts("Full-document selection tests passed"); return 0;
        }
        if (displayOnly) {
            wxFrame parent(nullptr,wxID_ANY,"Display navigation tests");
            parent.SetClientSize(1000,730); parent.Show();
            const auto await = [](DiskEditorFrame &frame) {
                const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
                while (frame.busy() && std::chrono::steady_clock::now() < deadline) {
                    wxYieldIfNeeded(); frame.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
                require(!frame.busy(),"display frame finishes background work");
            };
            std::fprintf(stderr,"[editor-tests] display\n"); runDiskDisplayTests(temp,&parent,await);
            std::fprintf(stderr,"[editor-tests] brace\n"); runDiskBraceTests(temp,&parent,await);
            std::puts("Disk display and brace tests passed"); return 0;
        }
        if (nativeCoreOnly) {
            wxFrame parent(nullptr,wxID_ANY,"Native macro core tests");
            runDiskNativeSearchTests(temp,&parent); runDiskNativeTextTests(temp,&parent); return 0;
        }
        if (nativeLineOnly) {
            wxFrame parent(nullptr,wxID_ANY,"Native line core tests");
            runDiskLineTests(temp,&parent); runDiskNativeEditTests(temp,&parent); return 0;
        }
        if (diskOnly || navigationOnly || publicationOnly) { runDiskEditorTests(temp,navigationOnly,publicationOnly); return 0; }
        const std::string unicode = "ASCII \xe4\xb8\xad\xe6\x96\x87 \xf0\x9f\x98\x80\r\n";
        for (const auto &encoding : {"UTF-8", "UTF-8 BOM", "UTF-16 LE", "UTF-16 BE"}) {
            std::string bytes, error, text, detected;
            require(TextEncoding::encode(unicode, encoding, bytes, error), "encode Unicode");
            require(TextEncoding::decode(bytes, text, detected, error) && text == unicode &&
                        detected == encoding,
                    "encoding round trip");
            auto file = temp / (std::string(encoding) + ".txt");
            {
                std::ofstream out(file, std::ios::binary);
                out.write(bytes.data(), bytes.size());
            }
            app.openPath(file.u8string());
            require(host.text() == unicode, "App opens Unicode");
            const auto before = host.editors.size();
            app.openPath(file.u8string());
            require(host.editors.size() == before, "opening same file activates existing tab");
            app.onCommand(CmdSave);
            std::ifstream in(file, std::ios::binary);
            std::string saved((std::istreambuf_iterator<char>(in)), {});
            require(saved == bytes, "save preserves encoding and BOM");
        }
        std::string bytes, error, text, detected;
        require(!TextEncoding::decode(std::string("\xff\xfe\x00\xd8", 4), text, detected, error),
                "reject unpaired UTF16 surrogate");
        require(!TextEncoding::encode(unicode, "Latin-1", bytes, error), "block lossy Latin1 conversion");
        require(TextEncoding::decode(std::string("\xc0\xaf", 2), text, detected, error) &&
                    detected == "Latin-1",
                "reject overlong UTF8 as UTF8");
        auto pythonFile = temp / "test.py";
        {
            std::ofstream out(pythonFile, std::ios::binary);
            out << "  x = 1\n  y = 2\n";
        }
        app.openPath(pythonFile.u8string());
        host.sci(SCI_SELECTALL);
        app.onCommand(CmdToggleComment);
        require(host.text() == "  # x = 1\n  # y = 2\n", "comment Python");
        app.onCommand(CmdToggleComment);
        require(host.text() == "  x = 1\n  y = 2\n", "uncomment Python");
        host.sci(SCI_GOTOPOS, 0);
        host.request.find = "x";
        host.request.regex = false;
        host.request.cancelled = false;
        app.onCommand(CmdMarkAll);
        require(host.sci(SCI_INDICATORVALUEAT, 8, 2) != 0, "mark all");
        app.onCommand(CmdClearMarks);
        require(host.sci(SCI_INDICATORVALUEAT, 8, 2) == 0, "clear marks");
        const int sourceDoc = host.current;
        app.onCommand(CmdFindAllOpen);
        require(host.sci(SCI_GETREADONLY) == 1, "search results read only");
        require(host.text().find("test.py:1:3") != std::string::npos,
                "search report has filename line column");
        app.onCommand(CmdNextResult);
        require(host.current == sourceDoc && host.sci(SCI_GETSELECTIONSTART) == 2, "result navigation");
        host.savePath = (temp / "manual.nss").u8string();
        app.onCommand(CmdSaveSession);
        app.onCommand(CmdNew);
        host.text("throwaway");
        host.openPath = host.savePath;
        app.onCommand(CmdLoadSession);
        require(host.text() == "  x = 1\n  y = 2\n", "manual session restores active document");
        {
            TestHost h; h.configPath = (temp/"paged-state").u8string(); App a(h); a.start();
            PagedSession state; state.path = (temp/"中文 file.bin").u8string();
            std::string raw,error; DiskDocument::Progress progress;
            require(TextEncoding::encode(std::string(50000,'x'),"UTF-16 LE",raw,error),"encode portable session fixture");
            require(createFileExclusive(state.path,raw,error),"create portable session source");
            auto disk = DiskDocument::open(state.path,(temp/"paged-state/pages").u8string(),progress,error);
            require(disk && disk->replace(2,2,std::string("y\0",2),error),"modify portable session source");
            raw.replace(2,2,std::string("y\0",2));
            state.recovery = disk->manifest(); state.modified = true; state.archiveSource = disk->snapshot(error);
            state.encoding = "UTF-16 LE"; state.dual = state.horizontal = state.secondary = true;
            state.views[0] = {400,402,90000,4,12,false}; state.views[1] = {90000,90002,91000,9,0,true};
            state.bookmarks.add(2,4); state.bookmarks.add(10000000,10000002);
            h.paged = {state};
            h.savePath = (temp/"paged-session.nss").u8string(); a.onCommand(CmdSaveSession);
            require(std::filesystem::file_size(std::filesystem::u8path(h.savePath)) > raw.size(),"manual session embeds complete paged bytes");
            h.paged[0].archiveSource.reset(); state.archiveSource.reset(); disk->discard(); disk.reset();
            std::filesystem::remove(std::filesystem::u8path(state.path));
            h.openPath = h.savePath; a.onCommand(CmdLoadSession);
            require(h.restoredPaged.size() == 1 && h.restoredPaged[0].path == state.path &&
                h.restoredPaged[0].recovery != state.recovery && !h.restoredPaged[0].recovery.empty() && h.restoredPaged[0].encoding == state.encoding &&
                h.restoredPaged[0].horizontal && h.restoredPaged[0].secondary &&
                h.restoredPaged[0].views[0].caret == 90000 && h.restoredPaged[0].views[1].hex &&
                h.restoredPaged[0].bookmarks.ranges().size() == 2 && h.restoredPaged[0].bookmarks.contains(10000001),
                "portable session restores paged bytes after deleting original sources and caches");
            {
                auto restored = DiskDocument::recover(h.restoredPaged[0].recovery,error);
                std::string bytes;
                require(restored && sessionDocumentBytes(*restored,bytes,error) && bytes == raw &&
                    restored->modified() && restored->encoding() == "UTF-16 LE","portable session retains encoded bytes and modified state");
                require(createFileExclusive(state.path,"external-new-data",error),"recreate externally changed source");
                require(!restored->save(state.path,progress,error,false),"portable session preserves original overwrite baseline");
                restored->discard();
            }
            require(a.onCloseRequested(),"clean session persistence accepts saved views");
            h.openPath = (temp/"paged-state/session.nss").u8string(); a.onCommand(CmdLoadSession);
            require(h.restoredPaged.size() == 1 && h.restoredPaged[0].recovery.empty() && h.restoredPaged[0].bookmarks.contains(3),
                "clean session stores paged source paths without recovery ownership");
            std::ifstream in(h.openPath,std::ios::binary);
            std::string invalid(std::istreambuf_iterator<char>(in),{});
            const auto position = invalid.find("90000 90002 91000 9 0 1");
            require(position != std::string::npos,"paged session fixture contains expected coordinates");
            invalid.replace(position,5,"-1");
            { std::ofstream out(h.openPath,std::ios::binary); out << invalid; }
            require(!a.activeDocument(),"paged-only session restores without an extra ordinary document");
            a.onCommand(CmdNew);
            h.text("retain-on-invalid-session"); a.onCommand(CmdLoadSession);
            require(h.text() == "retain-on-invalid-session","invalid paged coordinates reject entire session before closing documents");
        }
        std::string crashPagedManifest;
        {
            TestHost first;
            first.configPath = (temp / "state").u8string();
            App a(first);
            a.start();
            std::string error; DiskDocument::Progress progress;
            auto disk = DiskDocument::create((temp/"recover.bin").u8string(),
                (temp/"state/pages").u8string(),progress,error);
            require(disk && disk->replace(0,0,"recoverable paged content",error),
                "create real modified paged recovery fixture");
            crashPagedManifest = disk->manifest();
            PagedSession state; state.path = disk->path(); state.encoding = "UTF-8"; state.modified = true;
            state.recovery = crashPagedManifest; first.paged = {state};
            first.text("unsaved recovery \xe4\xb8\xad");
            SCNotification changed{};
            changed.nmhdr.code = SCN_SAVEPOINTLEFT;
            a.onNotify(first.current, &changed);
            a.onCommand(static_cast<Command>(CmdFontSizeBase + 18));
            a.checkpoint();
            require(std::filesystem::exists(temp / "state/recovery.nss"), "checkpoint written");
            TestHost second;
            second.configPath = first.configPath;
            App b(second);
            b.start();
            second.text("second instance");
            b.checkpoint();
        }
        {
            TestHost recovered;
            recovered.configPath = (temp / "state").u8string();
            App a(recovered);
            a.start();
            require(recovered.restoredPaged.size() == 1 &&
                recovered.restoredPaged[0].recovery == crashPagedManifest,
                "crash checkpoint retains paged recovery manifest references");
            std::string error,bytes;
            auto disk = DiskDocument::recover(crashPagedManifest,error);
            require(disk && sessionDocumentBytes(*disk,bytes,error) && bytes == "recoverable paged content",
                "retained crash manifest restores actual paged content");
            require(recovered.text() == "unsaved recovery \xe4\xb8\xad",
                    "crash recovery restores unsaved content; second instance cannot overwrite");
            require(a.fontSize() == 18, "font preferences restored");
            recovered.choice = SaveChoice::Cancel;
            require(!a.onCloseRequested(), "cancel closing recovered dirty buffer");
            recovered.choice = SaveChoice::Discard;
            require(a.onCloseRequested(), "discard recovered dirty buffer");
        }
        {
            TestHost clean;
            clean.configPath = (temp / "state").u8string();
            App a(clean);
            a.start();
            require(clean.text().empty(), "discarded buffer does not return");
        }
        {
            TestHost fileHost;
            App a(fileHost);
            a.start();
            fileHost.text("protected bytes");
            const auto target = temp / "protected.txt";
            fileHost.savePath = target.u8string();
            a.onCommand(CmdSave);
            fileHost.text(unicode.c_str());
            a.onCommand(CmdEncodingLatin1);
            require(!fileHost.lastAlert.empty(), "lossy encoding conversion is refused");
            std::ifstream in(target, std::ios::binary);
            std::string value((std::istreambuf_iterator<char>(in)), {});
            require(value == "protected bytes", "failed encoding conversion never truncates original file");
            a.onCommand(CmdEncodingUtf8);
            a.onCommand(CmdSave);
            fileHost.openPath = (temp / "corrupt.nss").u8string();
            {
                std::ofstream out(std::filesystem::u8path(fileHost.openPath));
                out << "NotepadSharpSession2\n12 400 0";
            }
            a.onCommand(CmdLoadSession);
            require(fileHost.text() == unicode, "malformed session leaves current work intact");
            const auto fileCount = fileHost.editors.size();
            auto malformed = temp / "bad-utf16.txt";
            {
                std::ofstream out(malformed, std::ios::binary);
                out.write("\xff\xfe\x00\xd8", 4);
            }
            a.openPath(malformed.u8string());
            require(fileHost.editors.size() == fileCount && fileHost.text() == unicode,
                    "invalid input encoding does not create or overwrite a tab");
        }
        {
            // Independent byte fixtures, not just encoder/decoder agreement.
            const struct { const char *name; const char *utf8; std::string bytes; } samples[]={
                {"GBK","中文",std::string("\xd6\xd0\xce\xc4",4)},
                {"GB18030","中文",std::string("\xd6\xd0\xce\xc4",4)},
                {"Big5","中文",std::string("\xa4\xa4\xa4\xe5",4)},
                {"Shift_JIS","日本",std::string("\x93\xfa\x96\x7b",4)},
                {"EUC-KR","한국",std::string("\xc7\xd1\xb1\xb9",4)},
                {"Windows-1252","€",std::string("\x80",1)}};
            for(const auto &sample:samples) {
                std::string text,bytes,error;
                require(TextEncoding::decodeAs(sample.bytes,sample.name,text,error)&&text==sample.utf8,
                        "legacy encoding decodes independent byte fixture");
                require(TextEncoding::encode(sample.utf8,sample.name,bytes,error)&&bytes==sample.bytes,
                        "legacy encoding produces expected bytes");
            }
            for(const auto &name:TextEncoding::choices()) {
                const std::string input("ASCII\0line\r\n",12);
                std::string bytes,text,error;
                require(TextEncoding::encode(input,name,bytes,error)&&
                        TextEncoding::decodeAs(bytes,name,text,error)&&text==input,
                        "every supported converter preserves NUL and line endings");
            }
            std::string bytes,text,error,detected;
            require(TextEncoding::encode(unicode,"GB18030",bytes,error)&&
                    TextEncoding::decodeAs(bytes,"GB18030",text,error)&&text==unicode,
                    "GB18030 preserves supplementary characters");
            require(!TextEncoding::encode("😀","GBK",bytes,error)&&bytes.empty(),"GBK refuses lossy emoji conversion");
            require(!TextEncoding::decodeAs(std::string("\x81",1),"GBK",text,error)&&text.empty(),
                    "truncated multibyte encoding is refused");
            for(const auto &name:{"UTF-32 LE","UTF-32 BE"}) {
                require(TextEncoding::encode(unicode,name,bytes,error)&&
                        TextEncoding::decode(bytes,text,detected,error)&&text==unicode&&detected==name,
                        "UTF32 auto detection precedes UTF16 BOM");
            }
            TestHost h; App a(h); h.observer=&a; a.start();
            const auto file=temp/"legacy-gbk.txt";
            { std::ofstream out(file,std::ios::binary); out.write("\xd6\xd0\xce\xc4",4); }
            a.openPath(file.u8string()); const int doc=h.current;
            h.encodingChoice="GBK"; a.onCommand(CmdReopenEncoding);
            require(h.current==doc&&h.text()=="中文","forced decode reuses document and corrects legacy bytes");
            a.onCommand(CmdSave);
            { std::ifstream in(file,std::ios::binary); std::string saved((std::istreambuf_iterator<char>(in)),{});
              require(saved==std::string("\xd6\xd0\xce\xc4",4),"saving forced decoded file preserves GBK bytes"); }
            h.savePath=(temp/"legacy.nss").u8string(); a.onCommand(CmdSaveSession);
            a.onCommand(CmdNew); h.openPath=h.savePath; a.onCommand(CmdLoadSession);
            require(h.text()=="中文","legacy encoding survives session restore");
            h.text("unsaved"); h.choice=SaveChoice::Cancel; h.encodingChoice="UTF-8"; a.onCommand(CmdReopenEncoding);
            require(h.text()=="unsaved","cancel forced reload preserves dirty document");
        }
        {
            TestHost h; App a(h); h.observer=&a; a.start();
            const int first=h.current; h.text("中文");
            a.onCommand(CmdNew); h.text("😀"); h.encodingChoice="GBK"; a.onCommand(CmdEncodingAll);
            require(h.lastStatus.find("UTF-8")!=std::string::npos,"failed batch encoding preserves current encoding");
            a.onTabChanged(first);
            require(h.lastStatus.find("UTF-8")!=std::string::npos,"failed batch encoding does not partly change earlier buffers");
            h.encodingChoice="GB18030"; a.onCommand(CmdEncodingAll);
            require(h.lastStatus.find("GB18030")!=std::string::npos,"successful batch encoding applies selected output encoding");
            a.onCommand(CmdNextTab);
            require(h.lastStatus.find("GB18030")!=std::string::npos,"batch encoding updates every editable document");
        }
        {
            TestHost h; App a(h); h.observer=&a; a.start();
            const int first=h.current; h.text("first");
            a.onCommand(CmdNew); const int second=h.current; h.text("second");
            a.onCommand(CmdNew); const int third=h.current; h.text("third");
            a.onTabOrderChanged({third,first,second}); a.onTabChanged(first); a.onCommand(CmdNextTab);
            require(h.current==second,"tab navigation follows dragged order");
            a.onTabChanged(first); a.onCommand(CmdCloseLeft);
            require(!h.editors[third-1]&&h.editors[first-1]&&h.editors[second-1],
                    "close left follows dragged order");
            a.onTabOrderChanged({first,first}); a.onCommand(CmdNextTab);
            require(h.current==second,"invalid tab order leaves document set intact");
        }
        {
            TestHost h; App a(h); h.observer=&a; a.start();
            a.onCommand(CmdMacroStart); h.type(0x4e2d); h.type(0x1f600); a.onCommand(CmdMacroStop);
            require(h.text()=="中😀","real wx Unicode character events insert intact text");
            a.onCommand(CmdMacroPlay); require(h.text()=="中😀中😀","macro captures owned Unicode text");
            a.onCommand(CmdUndo); require(h.text()=="中😀","Unicode macro playback is one undo action");
            h.text(""); a.onCommand(CmdMacroStart);
            const std::string input("a\0b",3);
            h.sci(SCI_ADDTEXT,input.size(),reinterpret_cast<intptr_t>(input.data()));
            a.onCommand(CmdMacroStop); a.onCommand(CmdMacroPlay);
            require(h.text()==input+input,"macro captures counted text with embedded NUL");
            h.sci(SCI_SETREADONLY,1); a.onCommand(CmdMacroPlay);
            require(h.text()==input+input,"macro cannot mutate a read-only document");
        }
        {
            TestHost persisted;
            persisted.configPath = (temp / "clean-state").u8string();
            App a(persisted);
            a.start();
            a.openPath(pythonFile.u8string());
            persisted.sci(SCI_GOTOPOS, 5);
            a.onCommand(CmdWrap);
            a.onCommand(CmdAutoComplete);
            a.onCommand(static_cast<Command>(CmdFontSizeBase + 16));
            require(a.onCloseRequested(), "normal exit persists session");
        }
        {
            TestHost persisted;
            persisted.configPath = (temp / "clean-state").u8string();
            App a(persisted);
            a.start();
            require(persisted.text() == "  x = 1\n  y = 2\n" && persisted.sci(SCI_GETCURRENTPOS) == 5,
                    "normal session restores disk file and cursor");
            require(a.wrap() && a.fontSize() == 16 && !a.autoComplete(),
                    "view settings survive normal restart");
            persisted.text("one\ttwo\r\nthree\tfour\n");
            a.onCommand(CmdTabsToSpaces);
            require(persisted.text() == "one two\r\nthree   four\n",
                    "tab conversion preserves mixed line endings");
            persisted.text("x = 1\ny = 2\n");
            persisted.sci(SCI_GOTOPOS, 0);
            a.onCommand(CmdToggleComment);
            require(persisted.text() == "# x = 1\ny = 2\n",
                    "comment without selection affects only current line");
        }
        {
            TestHost macroHost;
            App a(macroHost);
            macroHost.observer = &a;
            a.start();
            a.onCommand(CmdMacroStart);
            require(a.macroRecording(), "macro recording starts");
            macroHost.type('x');
            macroHost.sci(SCI_LINEEND);
            macroHost.type('y');
            a.onCommand(CmdMacroStop);
            require(!a.macroRecording() && macroHost.text() == "xy", "real typing is recorded");
            a.onCommand(CmdMacroPlay);
            require(macroHost.text() == "xyxy", "macro playback repeats typed text");
            a.onCommand(CmdUndo);
            require(macroHost.text() == "xy", "macro playback is one undo action");
            macroHost.savePath = (temp / "typed.nsm").u8string();
            a.onCommand(CmdMacroSave);
            a.onCommand(CmdMacroStart);
            a.onCommand(CmdMacroStop);
            macroHost.openPath = macroHost.savePath;
            a.onCommand(CmdMacroLoad);
            a.onCommand(CmdMacroPlay);
            require(macroHost.text() == "xyxy", "saved macro reloads and plays");
            macroHost.openPath = (temp / "bad.nsm").u8string();
            {
                std::ofstream out(std::filesystem::u8path(macroHost.openPath));
                out << "NotepadSharpMacro1\n1\n2181 0 123 \"\"\n";
            }
            a.onCommand(CmdMacroLoad);
            a.onCommand(CmdMacroPlay);
            require(macroHost.text() == "xyxyxy",
                    "invalid macro preserves previous macro and cannot execute arbitrary messages");
            a.onCommand(CmdMacroStart);
            a.onCommand(CmdNew);
            require(a.macroRecording() && a.recordedMacro().size() == 1 &&
                a.recordedMacro()[0].kind == 1 && a.recordedMacro()[0].message == CmdNew,
                "tab creation retains recording and captures the new-document command");
            macroHost.type('z'); a.onCommand(CmdMacroStop);
            require(a.recordedMacro().size() == 2 && a.recordedMacro()[1].text == "z",
                "recording moves to the new editor before subsequent typing");
            macroHost.text("alpha alphabet beta\nal");
            macroHost.sci(SCI_DOCUMENTEND);
            a.onCommand(CmdCompleteWord);
            a.waitBackground();
            require(macroHost.sci(SCI_AUTOCACTIVE) == 1, "word completion opens candidates");
            char candidate[256]{};
            macroHost.sci(SCI_AUTOCGETCURRENTTEXT, 0, reinterpret_cast<intptr_t>(candidate));
            require(std::string(candidate) == "alpha", "completion candidates are sorted");
            macroHost.sci(SCI_AUTOCCOMPLETE);
            require(macroHost.text() == "alpha alphabet beta\nalpha", "completion replaces prefix");
            a.onCommand(CmdAutoComplete);
            macroHost.text("alpha alphabet\nal");
            macroHost.sci(SCI_DOCUMENTEND);
            SCNotification added{};
            added.nmhdr.code = SCN_CHARADDED;
            added.ch = 'l';
            a.onNotify(macroHost.current, &added);
            require(macroHost.sci(SCI_AUTOCACTIVE) == 0, "automatic completion can be disabled");
            a.onCommand(CmdCompleteWord);
            a.waitBackground();
            require(macroHost.sci(SCI_AUTOCACTIVE) == 1, "manual completion remains available");
        }
        {
            const auto root = temp / "folder-search";
            std::filesystem::create_directories(root / "nested");
            std::filesystem::create_directories(root / ".git");
            {
                std::ofstream out(root / "a.txt", std::ios::binary);
                out << "needle one\n";
            }
            {
                std::ofstream out(root / "nested/b.txt", std::ios::binary);
                out << "second needle\n";
            }
            {
                std::ofstream out(root / ".git/ignored", std::ios::binary);
                out << "needle ignored";
            }
            {
                std::ofstream out(root / "binary.bin", std::ios::binary);
                out.write("needle\0binary", 13);
            }
            std::string encoded, error;
            TextEncoding::encode("UTF16 needle\n", "UTF-16 LE", encoded, error);
            {
                std::ofstream out(root / "utf16.txt", std::ios::binary);
                out.write(encoded.data(), encoded.size());
            }
            TestHost folderHost;
            App a(folderHost);
            folderHost.observer = &a;
            a.start();
            folderHost.folder = root.u8string();
            folderHost.request.find = "needle";
            folderHost.request.cancelled = false;
            a.onCommand(CmdFindInFolder);
            a.waitBackground();
            const auto report = folderHost.text();
            require(report.find("a.txt:1:1") != std::string::npos &&
                        report.find("b.txt:1:8") != std::string::npos &&
                        report.find("utf16.txt:1:7") != std::string::npos,
                    "folder search recursively finds UTF8 and UTF16");
            require(report.find("needle ignored") == std::string::npos &&
                        report.find("binary.bin:") == std::string::npos,
                    "folder search skips git and binary data");
            a.onCommand(CmdPrevResult);
            require(folderHost.sci(SCI_GETSELECTIONSTART) >= 0 &&
                        folderHost.text().find("needle") != std::string::npos,
                    "folder result opens file");
            a.onCommand(CmdNextResult);
            require(folderHost.sci(SCI_GETREADONLY) == 0,
                    "result navigation survives document load notifications");
            SCNotification modified{};
            modified.nmhdr.code = SCN_MODIFIED;
            modified.modificationType = SC_MOD_INSERTTEXT;
            a.onNotify(folderHost.current, &modified);
            folderHost.lastAlert.clear();
            a.onCommand(CmdNextResult);
            require(!folderHost.lastAlert.empty(), "source editing invalidates folder results");
        }
        {
            const auto root = temp / "changed-search";
            std::filesystem::create_directories(root);
            const auto file = root / "changed.txt";
            {
                std::ofstream out(file, std::ios::binary);
                out << "needle";
            }
            TestHost h;
            App a(h);
            h.observer = &a;
            a.start();
            h.folder = root.u8string();
            h.request.find = "needle";
            h.request.cancelled = false;
            a.onCommand(CmdFindInFolder);
            a.waitBackground();
            {
                std::ofstream out(file, std::ios::binary);
                out << "new contents";
            }
            h.lastAlert.clear();
            a.onCommand(CmdNextResult);
            require(!h.lastAlert.empty() && h.text() == "new contents",
                    "changed unopened file invalidates stale search positions");
            h.text("unsaved needle in memory");
            a.onCommand(CmdFindInFolder);
            a.waitBackground();
            require(h.text().find("unsaved needle in memory") != std::string::npos,
                    "folder search uses dirty open document content");
            a.onCommand(CmdNextResult);
            require(h.text() == "unsaved needle in memory" && h.sci(SCI_GETSELECTIONSTART) == 8,
                    "folder navigation preserves unsaved edits");
            h.request.regex = true;
            h.request.find = "[";
            a.onCommand(CmdFindInFolder);
            require(h.text() == "unsaved needle in memory", "invalid folder regex leaves work intact");
            const auto cpp = temp / "completion.cpp";
            {
                std::ofstream out(cpp, std::ios::binary);
                out << "ret";
            }
            a.openPath(cpp.u8string());
            h.sci(SCI_DOCUMENTEND);
            a.onCommand(CmdCompleteWord);
            a.waitBackground();
            char word[256]{};
            h.sci(SCI_AUTOCGETCURRENTTEXT, 0, reinterpret_cast<intptr_t>(word));
            require(std::string(word) == "return", "completion includes lexer keywords");
            a.onCommand(CmdMacroStart);
            a.onCommand(CmdMacroStart);
            require(!a.macroRecording(), "record shortcut toggles without clearing completed macro");
        }
        {
            TestHost h;
            App a(h);
            h.observer = &a;
            a.start();
            h.sci(SCI_SETEOLMODE, SC_EOL_LF);
            h.text("a\n\n \t\nb\na\na\n");
            a.onCommand(CmdRemoveEmptyLines);
            require(h.text() == "a\n \t\nb\na\na\n", "remove only empty lines");
            a.onCommand(CmdRemoveBlankLines);
            require(h.text() == "a\nb\na\na\n", "remove whitespace-only lines");
            a.onCommand(CmdUniqueAdjacent);
            require(h.text() == "a\nb\na\n", "remove only adjacent duplicates");
            a.onCommand(CmdReverseLines);
            require(h.text() == "a\nb\na\n", "reverse line ordering");
            h.text("bbbb\n\xe4\xb8\xad\nzz\n");
            a.onCommand(CmdSortLengthAsc);
            require(h.text() == "\xe4\xb8\xad\nzz\nbbbb\n", "line length sorting counts Unicode codepoints");
            h.text("z\nB\na\n");
            a.onCommand(CmdSortIgnoreCaseAsc);
            require(h.text() == "a\nB\nz\n", "ASCII ignore-case line sort");
            h.text("  a \r\n\tb\t\n");
            a.onCommand(CmdTrimBoth);
            require(h.text() == "a\r\nb\n", "trim both keeps mixed EOLs");
            a.onCommand(CmdUndo);
            require(h.text() == "  a \r\n\tb\t\n", "trim both one undo");
            h.text("(value)");
            h.sci(SCI_GOTOPOS, 0);
            a.onCommand(CmdSelectBrace);
            require(h.sci(SCI_GETSELECTIONSTART) == 1 && h.sci(SCI_GETSELECTIONEND) == 6,
                    "select brace contents");
            h.sci(SCI_GOTOPOS, 0);
            a.onCommand(CmdGotoBrace);
            require(h.sci(SCI_GETCURRENTPOS) == 6, "jump matching brace");
            h.text("foo foo foo");
            h.sci(SCI_SETSEL, 0, 3);
            a.onCommand(CmdSelectNextOccurrence);
            require(h.sci(SCI_GETSELECTIONS) == 2, "select next occurrence");
            h.sci(SCI_SETSEL, 0, 3);
            a.onCommand(CmdSelectAllOccurrences);
            require(h.sci(SCI_GETSELECTIONS) == 3, "select all occurrences");
            h.sci(SCI_SETSEL, 0, 0);
            a.onCommand(CmdReadOnly);
            h.sci(SCI_REPLACESEL, 0, reinterpret_cast<intptr_t>("blocked"));
            require(h.text() == "foo foo foo", "read-only prevents editing");
            a.onCommand(CmdReadOnly);
            require(h.sci(SCI_GETREADONLY) == 0, "read-only can be disabled");
            a.onCommand(CmdStatistics);
            require(h.lastAlert.find("11") != std::string::npos, "document statistics report bytes");
            auto file = temp / "reload.txt";
            {
                std::ofstream out(file, std::ios::binary);
                out << "original";
            }
            a.openPath(file.u8string());
            h.text("edited");
            h.savePath = (temp / "copy.txt").u8string();
            a.onCommand(CmdSaveCopy);
            {
                std::ifstream in(std::filesystem::u8path(h.savePath), std::ios::binary);
                std::string value((std::istreambuf_iterator<char>(in)), {});
                require(value == "edited", "save copy writes current contents");
            }
            require(h.sci(SCI_GETMODIFY) != 0, "save copy preserves original dirty state");
            {
                std::ofstream out(file, std::ios::binary);
                out << "external";
            }
            h.choice = SaveChoice::Cancel;
            a.onCommand(CmdReload);
            require(h.text() == "edited", "reload cancellation preserves edits");
            h.choice = SaveChoice::Discard;
            a.onCommand(CmdReload);
            require(h.text() == "external" && h.sci(SCI_GETMODIFY) == 0, "reload reads external content");
            h.text("saved to original");
            a.onCommand(CmdSave);
            {
                std::ifstream in(file, std::ios::binary);
                std::string value((std::istreambuf_iterator<char>(in)), {});
                require(value == "saved to original", "save copy did not change original path");
            }
        }
        {
            TestHost h;
            App a(h);
            h.observer = &a;
            a.start();
            const int left = h.current;
            h.text("dirty left");
            a.onCommand(CmdNew);
            const int middle = h.current;
            a.onCommand(CmdNew);
            const int right = h.current;
            a.onTabChanged(middle);
            h.choice = SaveChoice::Cancel;
            a.onCommand(CmdCloseOthers);
            require(h.editors[left - 1] && h.editors[right - 1], "cancel batch close keeps all tabs");
            a.onTabChanged(middle);
            h.choice = SaveChoice::Discard;
            a.onCommand(CmdCloseLeft);
            require(!h.editors[left - 1] && h.editors[middle - 1] && h.editors[right - 1],
                    "close left keeps active and right tabs");
            a.onCommand(CmdCloseRight);
            require(!h.editors[right - 1] && h.current == middle, "close right keeps active tab");
        }
        {
            TestHost h;
            App a(h);
            h.observer = &a;
            a.start();
            h.sci(SCI_SETEOLMODE, SC_EOL_LF);
            h.text("a  b\r\nc\rd\n");
            a.onCommand(CmdEolsToSpaces);
            require(h.text() == "a  b c d ", "EOL to space handles CRLF CR LF exactly once");
            a.onCommand(CmdUndo);
            require(h.text() == "a  b\r\nc\rd\n", "join is one undo action");
            h.text("  one  \r\n\ttwo\t\n");
            a.onCommand(CmdTrimAndJoin);
            require(h.text() == "one two ", "trim and join combines whitespace transforms");
            h.text("    a    b\r\n  x   y\n");
            a.onCommand(CmdIndentToTabs);
            require(h.text() == "\ta    b\r\n  x   y\n",
                    "indent conversion leaves interior spaces and mixed EOLs intact");
            a.onCommand(CmdUndo);
            a.onCommand(CmdSpacesToTabs);
            require(h.text() == "\ta\t b\r\n  x   y\n", "space conversion respects tab stops");
            h.text("");
            a.onCommand(CmdMacroStart);
            h.type('x');
            a.onCommand(CmdMacroStop);
            h.number = 3;
            a.onCommand(CmdMacroRepeat);
            require(h.text() == "xxxx", "repeat macro executes requested count");
            a.onCommand(CmdUndo);
            require(h.text() == "x", "all repetitions undo together");
            h.number = 0;
            a.onCommand(CmdMacroRepeat);
            require(h.text() == "x", "repeat cancellation leaves document intact");
            h.text("a\nb\nc");
            h.sci(SCI_GOTOPOS, 0);
            a.onCommand(CmdMacroStart);
            h.sci(SCI_LINEDOWN);
            a.onCommand(CmdMacroStop);
            h.sci(SCI_GOTOPOS, 0);
            a.onCommand(CmdMacroToEnd);
            require(h.sci(SCI_GETCURRENTPOS) == h.sci(SCI_GETLENGTH),
                    "run macro to EOF reaches last position");
            h.sci(SCI_GOTOPOS, 0);
            a.onCommand(CmdMacroStart);
            h.sci(SCI_HOME);
            a.onCommand(CmdMacroStop);
            h.lastAlert.clear();
            a.onCommand(CmdMacroToEnd);
            require(!h.lastAlert.empty(), "non advancing macro stops without an infinite loop");
            const int first = h.current;
            a.onCommand(CmdNew);
            const int second = h.current;
            a.onCommand(CmdPrevTab);
            require(h.current == first, "previous tab navigation");
            a.onCommand(CmdNextTab);
            require(h.current == second, "next tab navigation");
        }
        {
            TestHost h;
            App a(h);
            h.observer = &a;
            a.start();
            h.text("def example():\n    return 1\n\nprint(example())\n");
            a.onCommand(static_cast<Command>(CmdLanguageBase + 3));
            h.sci(SCI_COLOURISE, 0, -1);
            require(a.languageSelection() == 3 && h.sci(SCI_GETSTYLEAT, 0) == 5,
                    "manual Python language styles untitled code");
            h.sci(SCI_GOTOPOS, 0);
            a.onCommand(CmdFoldCurrent);
            require(h.sci(SCI_GETFOLDEXPANDED, 0) == 0, "fold current Python block");
            a.onCommand(CmdUnfoldCurrent);
            require(h.sci(SCI_GETFOLDEXPANDED, 0) != 0, "unfold current block");
            h.sci(SCI_SETSEL, h.sci(SCI_POSITIONFROMLINE, 1), h.sci(SCI_POSITIONFROMLINE, 3));
            a.onCommand(CmdHideLines);
            require(h.sci(SCI_GETLINEVISIBLE, 1) == 0 && h.sci(SCI_GETLINEVISIBLE, 0) != 0,
                    "hide selected lines preserves first line");
            a.onCommand(CmdShowAllLines);
            require(h.sci(SCI_GETLINEVISIBLE, 1) != 0, "show hidden lines");
            a.onCommand(CmdFullScreen);
            require(h.fullScreenState && a.fullScreen(), "fullscreen command delegated");
            a.onCommand(CmdFullScreen);
            require(!h.fullScreenState, "fullscreen restores");
            a.onCommand(CmdAlwaysOnTop);
            require(h.topState && a.alwaysOnTop(), "topmost delegated");
            a.onCommand(CmdAlwaysOnTop);
            require(!h.topState, "topmost toggles off");
            a.onCommand(CmdReadOnly);
            h.savePath = (temp / "language.nss").u8string();
            a.onCommand(CmdSaveSession);
            a.onCommand(CmdNew);
            h.openPath = h.savePath;
            a.onCommand(CmdLoadSession);
            require(a.languageSelection() == 3 && h.sci(SCI_GETREADONLY) == 1,
                    "language override and read-only survive snapshot session");
            a.onCommand(CmdReadOnly);
            a.onCommand(static_cast<Command>(CmdLanguageBase + 1));
            h.sci(SCI_COLOURISE, 0, -1);
            require(h.sci(SCI_GETSTYLEAT, 0) == 0, "plain text language clears highlighting");
            h.openPath = (temp / "legacy2.nss").u8string();
            {
                std::ofstream out(std::filesystem::u8path(h.openPath), std::ios::binary);
                out << "NotepadSharpSession2\n12 400 0 0 0 1 0 0\n1 1 0\n\"\" \"UTF-8\" 1 0 2 \"legacy "
                       "buffer\"\nAutoComplete 1\n";
            }
            a.onCommand(CmdLoadSession);
            require(h.text() == "legacy buffer" && a.languageSelection() == 0,
                    "previous session format remains readable");
        }
        {
            TestHost h;
            App a(h);
            h.observer = &a;
            a.start();
            const auto watched = temp / "watch.txt";
            {
                std::ofstream out(watched, std::ios::binary);
                out << "initial";
            }
            a.openPath(watched.u8string());
            h.text("unsaved draft");
            {
                std::ofstream out(watched, std::ios::binary);
                out << "external version changed";
            }
            a.pollFiles();
            require(h.text() == "unsaved draft" && h.reloadQuestions == 1,
                    "external change keeps unsaved work until reload confirmed");
            a.pollFiles();
            require(h.reloadQuestions == 1, "same disk version does not repeatedly prompt");
            a.onCommand(CmdSave);
            {
                std::ifstream in(watched, std::ios::binary);
                std::string text((std::istreambuf_iterator<char>(in)), {});
                require(text == "external version changed" && h.overwriteQuestions == 1,
                        "save cannot silently overwrite external content");
            }
            h.overwriteExternal = true;
            a.onCommand(CmdSave);
            require(h.sci(SCI_GETMODIFY) == 0, "explicit overwrite saves and resets change tracking");
            {
                std::ofstream out(watched, std::ios::binary);
                out << "accepted external reload";
            }
            h.reloadExternal = true;
            a.pollFiles();
            require(h.text() == "accepted external reload", "confirmed external reload updates buffer");
            const int questions = h.reloadQuestions;
            a.onCommand(CmdMonitorFile);
            require(a.monitoring() && h.sci(SCI_GETREADONLY) == 1, "monitoring locks buffer read only");
            {
                std::ofstream out(watched, std::ios::binary | std::ios::app);
                out << "\nnew log line";
            }
            a.pollFiles();
            require(h.text() == "accepted external reload\nnew log line" &&
                        h.sci(SCI_GETCURRENTPOS) == h.sci(SCI_GETLENGTH) && h.reloadQuestions == questions,
                    "monitoring reloads and follows EOF without prompting");
            a.onCommand(CmdMonitorFile);
            require(!a.monitoring() && h.sci(SCI_GETREADONLY) == 0,
                    "stopping monitoring restores read-only state");
            const auto second = temp / "second-watch.txt";
            {
                std::ofstream out(second);
                out << "second";
            }
            a.openPath(second.u8string());
            require(!a.recentFiles().empty() && a.recentFiles()[0] == second.u8string(),
                    "recent files are newest first");
            a.onCommand(CmdClose);
            a.onCommand(CmdReopenClosed);
            require(h.text() == "second", "reopen closed file restores its path");
            a.onCommand(static_cast<Command>(CmdRecentBase + 1));
            require(h.text().find("new log line") != std::string::npos,
                    "recent command activates matching file");
            require(a.documentNames().size() >= 2, "window list includes open documents");
            h.savePath = (temp / "recent-session.nss").u8string();
            a.onCommand(CmdSaveSession);
            h.openPath = h.savePath;
            a.onCommand(CmdLoadSession);
            require(a.recentFiles().size() >= 2, "recent list survives session round trip");
        }
        {
            TestHost h;
            App a(h);
            h.observer = &a;
            a.start();
            const auto missing = temp / "removed-watch.txt";
            {
                std::ofstream out(missing, std::ios::binary);
                out << "keep this text";
            }
            a.openPath(missing.u8string());
            a.onCommand(CmdMonitorFile);
            std::filesystem::remove(missing);
            a.pollFiles();
            require(h.text() == "keep this text" && !a.monitoring() && !h.lastAlert.empty(),
                    "removed monitored file preserves text and stops monitoring");
            a.onCommand(CmdSave);
            require(!std::filesystem::exists(missing), "recreating removed file requires confirmation");
            h.overwriteExternal = true;
            a.onCommand(CmdSave);
            require(std::filesystem::exists(missing), "confirmed recreation writes kept buffer");
            h.text("not yet saved");
            a.onCommand(CmdMonitorFile);
            require(!a.monitoring(), "dirty buffer cannot enter monitoring mode");
        }
        {
            TestHost h;
            App a(h);
            h.observer = &a;
            a.start();
            auto run = [&](FindAction action) {
                h.request.action = action;
                h.request.cancelled = false;
                a.performFind(h.request);
            };
            h.text("foo FOO foobar foo");
            h.sci(SCI_GOTOPOS, 0);
            h.request = {};
            h.request.find = "foo";
            h.request.matchCase = true;
            h.request.wholeWord = true;
            run(FindAction::Count);
            require(h.lastAlert == "匹配数量：2", "count honors case and whole-word without moving caret");
            require(h.sci(SCI_GETCURRENTPOS) == 0, "count preserves caret");
            run(FindAction::Next);
            require(h.sci(SCI_GETSELECTIONSTART) == 0, "find first exact word");
            a.onCommand(CmdFindNext);
            require(h.sci(SCI_GETSELECTIONSTART) == 15, "find skips other case and partial words");
            h.request.wrapAround = false;
            run(FindAction::Next);
            require(h.sci(SCI_GETSELECTIONSTART) == 15, "no-wrap stops at boundary");
            h.request.wrapAround = true;
            run(FindAction::Next);
            require(h.sci(SCI_GETSELECTIONSTART) == 0, "wrap returns to beginning");
            h.sci(SCI_DOCUMENTEND);
            h.request.backwards = true;
            run(FindAction::Next);
            require(h.sci(SCI_GETSELECTIONSTART) == 15, "backward checkbox reverses next");
            h.request = {};
            h.request.find = "\\r\\n";
            h.request.replace = "\\t";
            h.request.extended = true;
            h.text("a\r\nb\r\n");
            run(FindAction::ReplaceAll);
            require(h.text() == "a\tb\t", "extended replacements decode escaped newlines and tab");
            a.onCommand(CmdUndo);
            require(h.text() == "a\r\nb\r\n", "extended replace all is one undo action");
            h.request.find = "\\xGG";
            run(FindAction::ReplaceAll);
            require(h.text() == "a\r\nb\r\n", "invalid extended escape is non-destructive");
            h.request = {};
            h.request.find = "foo";
            h.request.replace = "longer";
            h.request.inSelection = true;
            h.text("foo | foo foo | foo");
            h.sci(SCI_SETSEL, 6, 13);
            run(FindAction::ReplaceAll);
            require(h.text() == "foo | longer longer | foo",
                    "selection replace tracks growing range and does not touch outside");
            h.request.replace = "";
            run(FindAction::ReplaceAll);
            require(h.text() == "foo | longer longer | foo", "selection search remains within saved bounds");
            h.request.inSelection = false;
            h.request.find = "longer";
            h.request.replace = "";
            run(FindAction::ReplaceAll);
            require(h.text() == "foo |   | foo", "deletion replacement makes progress");
            h.text("a\nb a.b");
            h.sci(SCI_GOTOPOS, 0);
            h.request = {};
            h.request.find = "a.b";
            h.request.regex = true;
            run(FindAction::Count);
            require(h.lastAlert == "匹配数量：1", "regex dot does not match newline by default");
            h.request.dotMatchesNewline = true;
            run(FindAction::Count);
            require(h.lastAlert == "匹配数量：2", "dot-all regex matches across newline");
            h.request.find = "a[.]b";
            run(FindAction::Count);
            require(h.lastAlert == "匹配数量：1", "dot-all preserves literal dots in classes");
            h.request = {};
            h.request.find = "foo";
            h.request.replace = "bar";
            h.request.wrapAround = false;
            h.text("foo foo");
            h.sci(SCI_GOTOPOS, 4);
            run(FindAction::ReplaceAll);
            require(h.text() == "foo bar", "no-wrap replace all starts at caret");
            h.text("foo foo");
            h.sci(SCI_GOTOPOS, 0);
            h.request.wrapAround = true;
            run(FindAction::ReplaceOne);
            require(h.text() == "foo foo" && h.sci(SCI_GETSELECTIONEND) == 3,
                    "replace one first finds text when no selection matches");
            run(FindAction::ReplaceOne);
            require(h.text() == "bar foo", "replace one replaces selected match then finds next");
            h.request = {};
            h.request.regex = true;
            h.request.find = "(?=.)";
            h.request.replace = "";
            h.text("ab");
            run(FindAction::Count);
            require(h.lastAlert == "匹配数量：2", "zero-width count terminates");
            a.onCommand(CmdReadOnly);
            run(FindAction::ReplaceAll);
            require(h.text() == "ab", "read-only replace all leaves contents intact");
            a.onCommand(CmdReadOnly);
            h.request = {};
            h.request.find = "a";
            h.text("alpha beta alpha");
            run(FindAction::FindAllCurrent);
            require(h.sci(SCI_GETREADONLY) && h.text().find("结果数：5") != std::string::npos,
                    "find-current action creates results without another prompt");
        }
        {
            TestHost h;
            App a(h);
            h.observer = &a;
            a.start();
            auto run = [&](FindAction action) {
                h.request.action = action;
                h.request.cancelled = false;
                a.performFind(h.request);
            };
            h.request.find = "(a.b)";
            h.request.replace = "\\1!";
            h.request.regex = true;
            h.request.dotMatchesNewline = true;
            h.text("a\nb a.b");
            run(FindAction::ReplaceAll);
            require(h.text() == "a\nb! a.b!", "multiline regex capture replacement updates cached text");
            a.onCommand(CmdUndo);
            require(h.text() == "a\nb a.b", "multiline regex all replacements undo together");
            h.request.find = "a.b";
            h.request.replace = "OK";
            h.text("a\xf0\x9f\x98\x80"
                   "b");
            run(FindAction::ReplaceAll);
            require(h.text() == "OK", "dot-all wildcard consumes one complete UTF8 scalar");

            h.request.dotMatchesNewline = false;
            h.request.find = R"((?<=前缀)(?<word>中文)\R\k<word>)";
            h.request.replace = R"($+{word}!)";
            h.text("前缀中文\r\n中文");
            run(FindAction::ReplaceAll);
            require(h.text() == "前缀中文!", "Boost lookbehind named captures linebreak and replacement");
            h.request.find = R"(foo\Kbar)";
            h.request.replace = "X";
            h.text("foobar foobar");
            run(FindAction::ReplaceAll);
            require(h.text() == "fooX fooX", "Boost reset match start preserves prefix");
            h.request.find = "(?s)a.b";
            h.request.replace = "X";
            h.text("a\nb");
            run(FindAction::ReplaceAll);
            require(h.text() == "X", "Boost inline dotall overrides checkbox default");
            h.request.find = "(?-s)a.b";
            h.request.dotMatchesNewline = true;
            h.text("a\nb a.b");
            run(FindAction::ReplaceAll);
            require(h.text() == "a\nb X", "Boost inline dotall off overrides checkbox");
            h.request.find = "中文";
            h.request.dotMatchesNewline = false;
            h.request.backwards = true;
            h.text("中文 abc 中文");
            h.sci(SCI_GOTOPOS, h.sci(SCI_GETLENGTH));
            run(FindAction::Next);
            require(h.sci(SCI_GETSELECTIONSTART) == 11 && h.sci(SCI_GETSELECTIONEND) == 17,
                    "Boost reverse search maps Unicode match to UTF8 byte positions");
            h.request.backwards = false;
            h.request.wholeWord = true;
            h.request.find = "cat";
            h.text("cat cats cat");
            run(FindAction::Count);
            require(h.lastAlert == "匹配数量：2", "Boost whole word honors editor boundaries");
            h.request = {};
            h.request.find = "foo";
            h.request.replace = "bar";
            h.text("foo one");
            const int first = h.current;
            a.onCommand(CmdNew);
            h.text("foo two");
            const int second = h.current;
            a.onCommand(CmdNew);
            h.text("foo locked");
            const int locked = h.current;
            a.onCommand(CmdReadOnly);
            run(FindAction::ReplaceAllOpen);
            a.onTabChanged(first);
            require(h.text() == "bar one", "all-open replaces first document");
            a.onTabChanged(second);
            require(h.text() == "bar two", "all-open replaces second document");
            a.onTabChanged(locked);
            require(h.text() == "foo locked" && h.sci(SCI_GETREADONLY), "all-open skips readonly documents");
            a.onTabChanged(second);
            h.request = {};
            h.request.find = "bar";
            h.request.inSelection = true;
            h.sci(SCI_SELECTALL);
            run(FindAction::Count);
            require(h.lastAlert == "匹配数量：1", "selection-only count");
            h.sci(SCI_GOTOPOS, 0);
            h.sci(SCI_REPLACESEL, 0, reinterpret_cast<intptr_t>("edit "));
            run(FindAction::Count);
            require(h.lastAlert.find("请先选中") != std::string::npos,
                    "manual edits invalidate old search scope");
            h.request = {};
            h.request.extended = true;
            h.request.find = "\\0";
            h.request.replace = "-";
            h.sci(SCI_CLEARALL);
            const std::string nul("ab\0cd", 5);
            h.sci(SCI_ADDTEXT, nul.size(), reinterpret_cast<intptr_t>(nul.data()));
            run(FindAction::ReplaceAll);
            require(h.text() == "ab-cd", "extended mode can replace NUL bytes");
        }
        {
            TestHost h;App a(h);h.observer=&a;a.start();h.text("foo");h.sci(SCI_GOTOPOS,1);h.request.find="foo";h.request.cancelled=false;
            a.performFind(h.request);require(h.sci(SCI_GETSELECTIONSTART)==0&&h.sci(SCI_GETSELECTIONEND)==3,"wrapped search can match across original caret");
            h.sci(SCI_GOTOPOS,2);h.request.backwards=true;a.performFind(h.request);require(h.sci(SCI_GETSELECTIONSTART)==0&&h.sci(SCI_GETSELECTIONEND)==3,"backward wrap can match across original caret");
        }

        {
            TestHost h;
            App a(h);
            h.observer = &a;
            a.start();
            auto search = [&](const std::string &pattern, const std::string &text, intptr_t from,
                              intptr_t to, bool matchCase = true) {
                h.text(text.c_str());
                FindRequest request;
                request.find = pattern;
                request.regex = true;
                request.matchCase = matchCase;
                PreparedSearch query;
                std::string error;
                require(prepareSearch(request, query, error), "Unicode/boundary test compiles");
                h.sci(SCI_SETSTATUS, SC_STATUS_OK);
                h.sci(SCI_SETSEARCHFLAGS, query.flags);
                h.sci(SCI_SETTARGETRANGE, from, to);
                auto found = searchInTarget(h, h.current, query);
                require(h.sci(SCI_GETSTATUS) != SC_STATUS_WARN_REGEX, "Unicode/boundary search has no runtime error");
                return std::pair<intptr_t, intptr_t>{found, found < 0 ? -1 : h.sci(SCI_GETTARGETEND)};
            };
#ifdef _WIN32
            // Independent oracle: Windows Unicode classification used by the original engine.
            const std::wstring samples = L"Aaz09_中éΩЖ\u0663\uFF15\u00A0\u3000\u0301!\t";
            struct Category { const char *pattern; WORD mask; bool underscore; };
            const Category categories[] = {{R"(\w)", C1_ALPHA | C1_DIGIT, true},
                {R"(\d)", C1_DIGIT, false}, {R"(\s)", C1_SPACE, false},
                {R"([[:alpha:]])", C1_ALPHA, false}, {R"([[:upper:]])", C1_UPPER, false},
                {R"([[:lower:]])", C1_LOWER, false}};
            for (wchar_t sample : samples) {
                WORD type = 0;
                require(GetStringTypeW(CT_CTYPE1, &sample, 1, &type) != 0, "native Unicode category oracle");
                char encoded[8]{};
                const int size = WideCharToMultiByte(CP_UTF8, 0, &sample, 1, encoded, sizeof encoded, nullptr, nullptr);
                for (const auto &category : categories) {
                    const bool expected = (type & category.mask) != 0 || (category.underscore && sample == L'_');
                    const auto result = search(category.pattern, std::string(encoded, size), 0, size);
                    require((result.first == 0 && result.second == size) == expected,
                            "Unicode regex classification equals native Windows tables");
                }
            }
#endif
            require(search("éωж", "ÉΩЖ", 0, 6, false) == std::make_pair<intptr_t,intptr_t>(0,6),
                    "native non-ASCII case-insensitive matching");
            const std::string emoji = "\xF0\x9F\x98\x80";
            require(search(R"(\W)", emoji, 0, 4) == std::make_pair<intptr_t,intptr_t>(0,4),
                    "negated Unicode word class consumes supplementary scalar");
            require(search(R"([^a])", emoji, 0, 4) == std::make_pair<intptr_t,intptr_t>(0,4),
                    "negated bracket class never splits a surrogate pair");

            const std::string grin = "\xF0\x9F\x98\x81";
            require(search("[" + emoji + "]", grin, 0, 4).first == -1,
                    "supplementary literal class distinguishes shared high surrogate");
            require(search("[^" + emoji + "]", grin, 0, 4).second == 4,
                    "negated supplementary class retains different emoji");
            require(search("[^" + emoji + "]", emoji, 0, 4).first == -1,
                    "negated supplementary class excludes exact scalar");
            require(search(emoji + "+", emoji + emoji, 0, 8).second == 8,
                    "literal supplementary quantifier repeats whole scalar");
            require(search("[a" + emoji + "]+", "a" + emoji + grin, 0, 9).second == 5,
                    "mixed BMP and supplementary class preserves alternatives");
            require(search("[" + emoji + "^]+", emoji + "^", 0, 5).second == 5,
                    "class literal caret does not become negation after scalar extraction");
            require(search(R"([\x{1F600}-\x{1F64F}]+)", emoji + grin, 0, 8).second == 8,
                    "supplementary hexadecimal range matches complete scalars");
            require(search(R"([\x{1F600}-\x{1F64F}])", "\xF0\x9F\x99\x90", 0, 4).first == -1,
                    "supplementary range excludes adjacent codepoint");
            require(search(R"([\x{103FF}-\x{10401}])", "\xF0\x90\x90\x80", 0, 4).second == 4,
                    "supplementary range crosses surrogate block boundary");
            require(search(R"([a-\x{1F600}])", emoji, 0, 4).second == 4,
                    "range can cross BMP and supplementary planes");

            require(search(R"([a-\x{1F600}])", grin, 0, 4).first == -1,
                    "cross-plane range does not leak through surrogate code units");
            require(search(R"([\x{0000}-\x{FFFF}])", emoji, 0, 4).first == -1,
                    "BMP-only scalar range excludes supplementary characters");
            require(search(R"([^\x{0000}-\x{FFFF}])", emoji, 0, 4).second == 4,
                    "complement of BMP range matches supplementary scalar");
            require(search(R"([\x61-\x{1F600}])", grin, 0, 4).first == -1,
                    "short hexadecimal range endpoint preserves scalar bound");
            require(search("\\Q" + emoji + "\\E+", emoji + emoji, 0, 8).second == 8,
                    "quantifier after quote repeats entire supplementary literal");
            require(search("(?x)\\Q[ # " + emoji + "\\E", "[ # " + emoji, 0, 8).second == 8,
                    "quoted spaces hash and brackets stay literal in extended mode");
            require(search("(?x)# [ ( ignored\r[" + emoji + "]", emoji, 0, 4).second == 4,
                    "extended comment terminates at CR as well as LF");
            require(search(R"(\x{1F600}{2})", emoji + emoji, 0, 8).second == 8,
                    "hexadecimal supplementary atom supports quantifier");
            require(search("(?<=[" + emoji + "])文", emoji + "文", 0, 7).first == 4,
                    "fixed-width supplementary class lookbehind");
            require(search("(?<![" + emoji + "])文", grin + "文", 0, 7).first == 4,
                    "negative supplementary class lookbehind distinguishes emoji");
            require(search("(?x)# [ ( . ignored\n" + emoji + "+", emoji + emoji, 0, 8).second == 8,
                    "extended-mode comment cannot consume later Unicode atoms");
            require(search("(?x:(?-x:[#]))[" + emoji + "]", "#" + emoji, 0, 5).second == 5,
                    "nested scoped extended mode restores enclosing mode");
            require(search("(?x: a # ] ( ignored\n ) [" + emoji + "]", "a " + emoji, 0, 6).second == 6,
                    "scoped comment does not alter group nesting");
            require(search("(?x)\\#" + emoji + "+", "#" + emoji + emoji, 0, 9).second == 9,
                    "escaped hash is literal under extended mode");
            require(search(R"(\Pd)", emoji, 0, 4).second == 4,
                    "one-letter negated Unicode property consumes scalar");
            require(search(R"((?<u>[^a])\k<u>)", emoji + emoji, 0, 8).second == 8,
                    "named backreference retains supplementary capture");
            require(search("e\xCC\x81", "é", 0, 2).first == -1,
                    "regex does not silently normalize canonical equivalents");
            require(search(R"(\Q.[]\E)", ".[]", 0, 3).first == 0, "quoted regex atoms stay literal");
            require(search(R"([]a.]+)", "]a.", 0, 3).second == 3, "leading closing bracket stays in class");

            require(search(R"((?<=\w)文)", "中文", 0, 6).first == 3,
                    "Unicode class in fixed-width lookbehind remains valid");
            require(search(R"((?<!\d)文)", "中文", 0, 6).first == 3,
                    "negated fixed-width lookbehind remains valid");
            require(search(R"((?# [. ignored)中文)", "中文", 0, 6).first == 0,
                    "regex comment does not alter scalar atom parsing");
            require(search("aba", "ababa", 5, 0) == std::make_pair<intptr_t,intptr_t>(2,5),
                    "reverse search finds overlapping rightmost match");
            require(search("a+", "aaa", 3, 0) == std::make_pair<intptr_t,intptr_t>(0,3),
                    "reverse tie retains longest match");
            require(search("abcd|bc", "abcd", 4, 0) == std::make_pair<intptr_t,intptr_t>(0,4),
                    "reverse chooses farthest end rather than latest start");
            require(search("^中文", "x中文\n中文", 1, 14).first == 8,
                    "caret in line does not create false start-of-line anchor");
            require(search(R"(\A中文)", "x中文", 1, 7).first == -1,
                    "range start is not document start");
            require(search(R"((?<=x)中文)", "x中文y", 1, 7).first == 1,
                    "lookbehind can inspect prefix before target range");
            require(search(R"(中文(?=y))", "x中文y", 1, 7).first == -1,
                    "lookahead stops at upper target boundary like original");
            require(search(R"(中文$)", "x中文y", 1, 7).second == 7,
                    "upper target boundary terminates line anchor like original");
            require(search(R"(中文\z)", "x中文y", 1, 7).second == 7,
                    "upper target boundary terminates buffer anchor like original");
            require(search(R"(\b中文)", "x中文", 1, 7).first == -1,
                    "word boundary sees preceding Unicode word character");
            require(search(R"($)", "a\r\nb", 0, 4).first == 1,
                    "line end anchor is before CRLF");
            auto run = [&](FindAction action) {
                h.request.action = action;
                h.request.cancelled = false;
                a.performFind(h.request);
            };
            h.request = {};
            h.request.regex = true;
            h.request.find = "(?s)(?=.|$)";
            h.request.wrapAround = false;
            h.text("a\r\nb");
            run(FindAction::Count);
            require(h.lastAlert == "匹配数量：4", "zero-width batch skips interior CRLF boundary");
            h.sci(SCI_GOTOPOS, 1);
            run(FindAction::Next);
            require(h.sci(SCI_GETSELECTIONSTART) == 1, "zero-width interactive finds CRLF start");
            run(FindAction::Next);
            require(h.sci(SCI_GETSELECTIONSTART) == 3, "next zero-width match skips whole CRLF");
            h.request.backwards = true;
            run(FindAction::Next);
            require(h.sci(SCI_GETSELECTIONSTART) == 1, "previous zero-width match skips whole CRLF");
            h.request.backwards = false;

            h.request.find = "(?<face>[" + emoji + "]+)";
            h.request.replace = "$+{face}!";
            h.request.wrapAround = true;
            h.text((emoji + emoji + grin).c_str());
            run(FindAction::ReplaceAll);
            require(h.text() == emoji + emoji + "!" + grin,
                    "supplementary named capture replacement preserves neighboring emoji");
            a.onCommand(CmdUndo);
            require(h.text() == emoji + emoji + grin, "complex Unicode replacements undo as one action");
            h.request.find = R"([\x{110000}])";
            run(FindAction::ReplaceAll);
            require(h.text() == emoji + emoji + grin && h.lastAlert.find("无效") != std::string::npos,
                    "invalid out-of-range codepoint is rejected before editing");

            h.request.find = "(?<=[a" + emoji + "])文";
            h.text("a文");
            run(FindAction::ReplaceAll);
            require(h.text() == "a文" && h.lastAlert.find("无效") != std::string::npos,
                    "mixed UTF16-width lookbehind is rejected without editing");
            h.request.find = "a*";
            h.text("ab");
            run(FindAction::Count);
            require(h.lastAlert == "匹配数量：2", "batch suppresses empty match immediately after nonempty match");
            h.request.wrapAround = true;
            h.request.replace = "X";
            run(FindAction::ReplaceAll);
            require(h.text() == "XbX", "batch replace shares empty continuation policy");
        }

        {
            TestHost h;
            App a(h);
            h.observer = &a;
            a.start();
            auto run = [&](FindAction action) {
                h.request.action = action;
                h.request.cancelled = false;
                a.performFind(h.request);
            };
            auto count = [&](const std::string &pattern, const std::string &text, int expected, bool matchCase = true) {
                h.text(text.c_str());
                h.request = {};
                h.request.regex = true;
                h.request.unicode = true;
                h.request.matchCase = matchCase;
                h.request.find = pattern;
                run(FindAction::Count);
                const auto wanted = "匹配数量：" + std::to_string(expected);
                if (h.lastAlert != wanted)
                    std::fprintf(stderr, "ICU pattern %s: expected %s, got %s\n", pattern.c_str(), wanted.c_str(), h.lastAlert.c_str());
                require(h.lastAlert == wanted, "ICU Unicode properties/folding/grapheme count");
            };
            count(R"(\p{L}+)", "中文 ΩЖ \xF0\x90\x90\x80 123", 3);
            count(R"(\p{Script=Han}+)", "中文ΩЖ", 1);
            count(R"(\p{scx=Hira}+)", "あーA", 1);
            count(R"(\p{Block=Basic_Latin}+)", "abc中文", 1);
            count(R"(\p{Extended_Pictographic})", "😀👩A", 2);
            count(R"(\p{White_Space}+)", "a\xC2\xA0\xE3\x80\x80"
                                            "b", 1);
            count(R"(\p{M}+)", "e\xCC\x81", 1);
            count(R"([\p{L}&&[^\p{Script=Latin}]]+)", "abc中文Ω", 1);
            count(R"(\p{L})", "\xF0\x90\x90\x80", 1);
            count("strasse", "Straße STRASSE straße", 3, false);
            count("straße", "STRASSE Straße", 2, false);
            count("ffi", "ﬃ FFI ffi", 3, false);
            count("σ", "Σ σ ς", 3, false);
            count("\xF0\x90\x90\xA8", "\xF0\x90\x90\x80", 1, false);
            count("strasse", "Straße", 0, true);
            count(R"((?-i:strasse))", "Straße", 0, false);
            count(R"((?i:strasse))", "Straße", 1, true);
            for (const auto &cluster : std::vector<std::string>{"e\xCC\x81", "👨‍👩‍👧‍👦", "👍🏽", "🇨🇳", "1️⃣", "\r\n", "가", "क्ष"})
                count(R"(\X)", cluster, 1);
            count(R"(\X{2})", "e\xCC\x81🇨🇳", 1);
            count(R"(\X)", "e\xCC\x81🇨🇳", 2);
            count(R"(e\x{301})", "é", 0);
            h.request = {};
            h.request.regex = h.request.unicode = true;
            h.request.find = "(?<word>strasse)";
            h.request.replace = "[$+{word}]";
            h.text("Straße STRASSE");
            run(FindAction::ReplaceAll);
            require(h.text() == "[Straße] [STRASSE]", "ICU full folding retains original capture and UTF8 positions");
            a.onCommand(CmdUndo);
            require(h.text() == "Straße STRASSE", "ICU full-fold replacement is one undo action");
            h.request.find = R"((?<cluster>\X))";
            h.request.replace = "<$+{cluster}>";
            h.text("e\xCC\x81🇨🇳");
            run(FindAction::ReplaceAll);
            require(h.text() == "<e\xCC\x81><🇨🇳>", "ICU grapheme named capture replacement retains original bytes");
            h.request.find = "strasse";
            h.request.backwards = true;
            h.request.wrapAround = false;
            h.text("Straße Straße");
            h.sci(SCI_GOTOPOS, h.sci(SCI_GETLENGTH));
            run(FindAction::Next);
            require(h.sci(SCI_GETSELECTIONSTART) == 8 && h.sci(SCI_GETSELECTIONEND) == 15,
                    "ICU reverse full folding returns original UTF8 byte range");
            h.request.backwards = false;
            h.request.inSelection = true;
            h.request.find = R"(\X)";
            h.sci(SCI_SETSEL, 8, 15);
            run(FindAction::Count);
            require(h.lastAlert == "匹配数量：6", "ICU grapheme count honors saved selection range");
            h.request.inSelection = false;
            h.request.wholeWord = true;
            h.request.find = "\xF0\x90\x90\xA8";
            h.text("\xF0\x90\x90\x80 \xF0\x90\x90\x80"
                   "a");
            run(FindAction::Count);
            require(h.lastAlert == "匹配数量：1", "ICU whole-word uses Unicode supplementary letter boundaries");
            h.request.wholeWord = false;
            h.request.find = R"(\p{NoSuchUnicodeProperty})";
            h.request.replace = "X";
            const auto original = h.text();
            run(FindAction::ReplaceAll);
            require(h.text() == original && h.lastAlert.find("无效") != std::string::npos,
                    "ICU invalid Unicode property leaves document untouched");
            h.request.find = R"(foo\Kbar)";
            run(FindAction::ReplaceAll);
            require(h.text() == original && h.lastAlert.find("无效") != std::string::npos,
                    "ICU mode rejects unsupported Boost escapes rather than matching literals");
            // Turning ICU off still preserves Boost-only syntax.
            h.request.unicode = false;
            h.request.find = R"(foo\Kbar)";
            h.text("foobar");
            h.request.wrapAround = true;
            run(FindAction::ReplaceAll);
            require(h.text() == "fooX", "Boost compatibility mode survives ICU integration");
        }
        {
            SharedViewHost h;
            App a(h); h.observer = &a; a.start();
            auto *view = h.views.at(h.current-1);
            h.text("alpha\nbeta\n");
            h.sci(SCI_EMPTYUNDOBUFFER); h.sci(SCI_SETSAVEPOINT);
            view->setDual(true); view->setMap(true);
            require(view->primary()->GetVirtualSpaceOptions()==SCVS_RECTANGULARSELECTION &&
                    view->secondary()->GetVirtualSpaceOptions()==SCVS_RECTANGULARSELECTION,
                    "both editing views support rectangular virtual columns");
            require(view->primary()->GetDocPointer()==view->secondary()->GetDocPointer() &&
                    view->primary()->GetDocPointer()==view->documentMap()->GetDocPointer(),
                    "both editors and minimap share actual Scintilla document");
            view->primary()->SetSelection(0,5);
            view->activateSecondary(); h.sci(SCI_SETSEL,6,10);
            require(view->primary()->GetSelectionStart()==0 && view->secondary()->GetSelectionStart()==6,
                    "dual views retain independent selections");
            const int before=h.modifications;
            h.sci(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("BETA"));
            require(h.text()=="alpha\nBETA\n" && view->primary()->GetText()=="alpha\nBETA\n",
                    "secondary replacement updates primary without copying");
            require(h.modifications==before+2,"shared edit forwards one delete and one insert notification");
            require(a.documents().front().modified,"secondary editing marks shared document modified");
            a.onCommand(CmdUndo);
            require(h.text()=="alpha\nbeta\n" && !a.documents().front().modified,
                    "shared undo restores save point from secondary");
            a.onCommand(CmdReadOnly);
            require(view->primary()->GetReadOnly() && view->secondary()->GetReadOnly() &&
                    view->documentMap()->GetReadOnly(),"read-only applies to both views and map");
            h.typeInActiveView('X');
            require(h.text()=="alpha\nbeta\n","secondary rejects typing while read-only");
            a.onCommand(CmdReadOnly);
            require(!view->primary()->GetReadOnly() && !view->secondary()->GetReadOnly(),"unlocking editors clears shared read-only");
            wxKeyEvent mapKey(wxEVT_CHAR); mapKey.m_keyCode='X'; mapKey.m_uniChar='X';
            view->documentMap()->GetEventHandler()->ProcessEvent(mapKey);
            require(h.text()=="alpha\nbeta\n","map input cannot edit unlocked shared document");
            view->secondary()->GotoPos(view->secondary()->GetLength());
            a.onCommand(CmdMacroStart); h.typeInActiveView(0x4e2d); a.onCommand(CmdMacroStop);
            a.onCommand(CmdMacroPlay);
            require(h.text()=="alpha\nbeta\n中中","macro records secondary keyboard input once");
            view->setDual(false);
            require(h.text()=="alpha\nbeta\n中中" && view->activeView()==view->primary(),
                    "closing secondary pane retains document reference and contents");
            view->setDual(true,true);
            const auto settings=a.settings();
            auto edited=settings;
            edited.tabWidth=8; edited.useTabs=true; edited.backspaceUnindent=true; edited.fontSize=15;
            edited.styles.push_back({"python",5,0x123456,-1,true,true});
            require(a.setSettings(edited),"valid settings accepted");
            require(view->primary()->GetTabWidth()==8 && view->secondary()->GetTabWidth()==8 &&
                    view->primary()->GetUseTabs() && view->secondary()->GetUseTabs() &&
                    view->primary()->send(SCI_GETBACKSPACEUNINDENTS) && view->secondary()->send(SCI_GETBACKSPACEUNINDENTS),
                    "global indentation applies to both views for an inheriting language");
            a.onCommand(static_cast<Command>(CmdLanguageBase+3));
            require(view->primary()->StyleGetBackground(STYLE_DEFAULT)==*wxWHITE &&
                    view->secondary()->StyleGetBackground(STYLE_DEFAULT)==*wxWHITE,
                    "both shared views keep the default light editor background");
            require(view->primary()->StyleGetForeground(5)==wxColour(0x56,0x34,0x12) &&
                    view->secondary()->StyleGetForeground(5)==wxColour(0x56,0x34,0x12),
                    "per-language style applies using lexer style number");
            require(view->primary()->GetTabWidth()==4 && view->secondary()->GetTabWidth()==4 &&
                    !view->primary()->GetUseTabs() && !view->secondary()->GetUseTabs() &&
                    !view->primary()->send(SCI_GETBACKSPACEUNINDENTS) && !view->secondary()->send(SCI_GETBACKSPACEUNINDENTS),
                    "original Python four-space defaults override global indentation in both views");
            edited.languageIndent.erase("python");
            require(a.setSettings(edited),"Python can inherit global indentation");
            require(view->primary()->GetTabWidth()==8 && view->secondary()->GetTabWidth()==8 &&
                    view->primary()->GetUseTabs() && view->secondary()->GetUseTabs() &&
                    view->primary()->send(SCI_GETBACKSPACEUNINDENTS) && view->secondary()->send(SCI_GETBACKSPACEUNINDENTS),
                    "removing Python override restores global indentation in both views");
            edited.languageIndent["python"]={6,false,false};
            require(a.setSettings(edited),"independent Python indentation accepted");
            require(view->primary()->GetTabWidth()==6 && view->secondary()->GetTabWidth()==6 &&
                    view->primary()->send(SCI_GETINDENT)==6 && view->secondary()->send(SCI_GETINDENT)==6 &&
                    !view->primary()->GetUseTabs() && !view->secondary()->GetUseTabs() &&
                    !view->primary()->send(SCI_GETBACKSPACEUNINDENTS) && !view->secondary()->send(SCI_GETBACKSPACEUNINDENTS),
                    "independent language width, spaces and backspace settings refresh both views");
            require(view->documentMap()->StyleGetSize(0)==2,"minimap retains compact font after language style changes");
            std::string lines;
            for (int i=0;i<300;++i) lines+="line "+std::to_string(i)+"\n";
            h.text(lines.c_str());
            view->focusEditor();
            wxYield();
            view->setSyncScroll(true);
            view->primary()->SetFirstVisibleLine(100);
            wxStyledTextEvent scroll(wxEVT_STC_UPDATEUI,view->primary()->GetId());
            scroll.SetUpdated(SC_UPDATE_V_SCROLL);
            view->primary()->GetEventHandler()->ProcessEvent(scroll);
            require(view->secondary()->GetFirstVisibleLine()==view->primary()->GetFirstVisibleLine(),
                    "sync scrolling follows logical document line");
            const auto directory=std::filesystem::temp_directory_path()/"notepadsharp-shared-views";
            std::filesystem::create_directories(directory);
            h.savePath=(directory/"shared.py").u8string();
            a.onCommand(CmdSaveAs);
            require(!a.documents().front().modified && !view->primary()->GetModify() &&
                    !view->secondary()->GetModify(),"save resets one shared save point");
            a.onCommand(CmdClose);
            require(a.documents().size()==1 && a.documents().front().path.empty(),"closing shared document removes all views");
            std::filesystem::remove_all(directory);
        }
        {
            const auto symbols=documentSymbols("// fake() {}\nconst char *s=\"wrong() {}\";\nint prototype();\nint real(\n int x) const {\n if (x) {}\n}\n","cpp");
            require(symbols.size()==1 && symbols[0].name=="real" && symbols[0].line==3,
                    "C++ navigation skips comments strings prototypes and control blocks");
            const std::string python="# def fake():\n\"\"\"def wrong():\npass\n\"\"\"\nclass 中文:\n  async def run(self):\n    pass\n";
            const auto py=documentSymbols(python,"python");
            require(py.size()==1 && py[0].container=="中文" && py[0].name=="run(self)" &&
                    python.substr(py[0].position,3)=="run","original Python navigation retains Unicode class and UTF8 offsets");
            require(documentSymbols("fn run() {}\n// fn fake() {}\nstruct Thing {}\n","rust").size()==1,
                    "original Rust definition navigation excludes comments and standalone struct rows");
            require(documentSymbols("# Heading\ntext\n## Details","markdown").size()==2,
                    "Markdown headings are navigable");
            const auto js=documentSymbols("function run() {}\nconst next = async (x) => x;\nclass Thing {}\n// function fake() {}","javascript");
            require(js.size()==1 && js[0].name=="run",
                    "original JavaScript rule controls recognized functions and class labels");
            const auto choices=lexerStyleChoices("python");
            require(std::any_of(choices.begin(),choices.end(),[](const auto &s) { return s.style==5 && s.name=="Keyword"; }),
                    "style settings use actual lexer style descriptions");
            EditorSettings s; s.fontFace="JetBrains Mono"; s.tabWidth=2;
            s.styles.push_back({"*",STYLE_DEFAULT,0x112233,0x111111});
            s.styles.push_back({"python",5,0x112233,0x445566,true,false});
            s.shortcuts[CmdFind]="Ctrl+Shift+K";
            const auto path=(std::filesystem::temp_directory_path()/"notepadsharp-settings-test.nsp").u8string();
            require(saveSettings(path,s),"settings file saves");
            EditorSettings loaded;
            require(loadSettings(path,loaded) && loaded.fontFace==s.fontFace &&
                    loaded.styles.size()==1 && loaded.styles[0].background==0x445566 &&
                    loaded.shortcuts==s.shortcuts,"legacy theme resets while language styles and shortcuts survive");
            std::ofstream broken(std::filesystem::u8path(path),std::ios::binary|std::ios::trunc); broken<<"invalid"; broken.close();
            const auto old=loaded;
            require(!loadSettings(path,loaded) && loaded.fontFace==old.fontFace && loaded.shortcuts==old.shortcuts && loaded.styles.size()==old.styles.size(),"malformed settings leave current values untouched");
            std::filesystem::remove(std::filesystem::u8path(path));
            const std::vector<ShortcutCommand> commands={{CmdFind,"Find","Ctrl+F"},{CmdSave,"Save","Ctrl+S"}};
            wxAcceleratorEntry entry;
            require(shortcutEntry("Ctrl+Shift+K",CmdFind,entry) && entry.GetCommand()==CmdFind &&
                    entry.GetKeyCode()=='K',"custom shortcut parses into correct command");
            require(!shortcutConflicts(commands,s),"distinct custom shortcut accepted");
            s.shortcuts[CmdFind]="Ctrl+S";
            require(shortcutConflicts(commands,s),"custom shortcut conflict is reported");
            s.shortcuts[CmdFind]="";
            require(!shortcutConflicts(commands,s),"empty custom shortcut disables binding");
            wxKeyEvent key(wxEVT_KEY_DOWN); key.m_keyCode='F'; key.SetControlDown(true);
            int performed=0;
            require(routeEditorShortcut(commands,s,key,[&](int id) { performed=id; }) && performed==0,
                    "disabled default shortcut is suppressed before editor keymap");
            s.shortcuts[CmdFind]="Ctrl+K"; key.m_keyCode='K';
            require(routeEditorShortcut(commands,s,key,[&](int id) { performed=id; }) && performed==CmdFind,
                    "custom shortcut routes real key event to assigned command");
            key.m_keyCode=WXK_RIGHT; key.SetControlDown(false);
            require(!routeEditorShortcut(commands,s,key,[&](int id) { performed=id; }),
                    "ordinary cursor keys pass through to editor");
            s.fontSize=100;
            require(!validateSettings(s),"out-of-range settings rejected");
        }
        {
            const auto directory=std::filesystem::temp_directory_path()/"notepadsharp-settings-startup";
            std::filesystem::remove_all(directory); std::filesystem::create_directories(directory);
            {
                TestHost h; h.configPath=directory.u8string();
                App a(h); h.observer=&a; a.start();
                auto s=a.settings(); s.tabWidth=7; s.useTabs=true; s.restoreSession=false;
                s.defaultEncoding="UTF-16 LE"; s.defaultEol=SC_EOL_LF;
                require(a.setSettings(s),"persist custom startup settings");
                h.text("unsaved work"); a.checkpoint();
            }
            {
                TestHost h; h.configPath=directory.u8string();
                App a(h); h.observer=&a; a.start();
                require(h.text().empty() && h.sci(SCI_STYLEGETBACK,STYLE_DEFAULT)==0xffffff && h.sci(SCI_GETTABWIDTH)==7 &&
                        h.sci(SCI_GETUSETABS) && h.sci(SCI_GETEOLMODE)==SC_EOL_LF,
                        "default appearance and custom startup settings survive with session restoration disabled");
                require(h.lastStatus.find("UTF-16 LE")!=std::string::npos,"default encoding applies to new document");
            }
            std::filesystem::remove_all(directory);
        }
        {
            wxFrame frame(nullptr,wxID_ANY,"Workspace tests");
            std::string opened,feedback; int selected=0; size_t jumped=0;
            auto *panel=new WorkspacePanel(&frame,[&](const auto &path) { opened=path; },
                [&](int id) { selected=id; },[&](size_t pos) { jumped=pos; },[&](const auto &s) { feedback=s; });
            const auto directory=std::filesystem::temp_directory_path()/"notepadsharp-workspace-tests";
            std::filesystem::remove_all(directory); std::filesystem::create_directories(directory/"a-dir");
            std::ofstream(directory/"z.py")<<"def run():\n  pass\n";
            std::ofstream(directory/"a-dir"/"nested.txt")<<"nested";
            panel->setFolder(directory.u8string());
            auto *tree=panel->tree();
            wxTreeItemIdValue cookie;
            const auto project=tree->GetFirstChild(tree->GetRootItem(),cookie);
            const auto root=tree->GetFirstChild(project,cookie);
            const auto child=tree->GetFirstChild(root,cookie);
            require(tree->GetItemText(child)=="a-dir" && tree->GetChildrenCount(child,false)==0,
                    "workspace directories sort first and load children lazily");
            wxTreeEvent expand(wxEVT_TREE_ITEM_EXPANDING,tree,child);
            tree->GetEventHandler()->ProcessEvent(expand);
            require(tree->GetChildrenCount(child,false)==1,"expanding workspace loads real nested file");
            const auto file=tree->GetNextChild(root,cookie);
            wxTreeEvent activate(wxEVT_TREE_ITEM_ACTIVATED,tree,file);
            tree->GetEventHandler()->ProcessEvent(activate);
            require(std::filesystem::equivalent(std::filesystem::u8path(opened),directory/"z.py"),"workspace file activation opens actual path");
            panel->updateDocuments({{7,"seven","p","python",false},{9,"nine*","q","cpp",true}},9);
            require(panel->selectedDocuments()==std::vector<int>{9},"document list follows active document");
            panel->documentList()->SetItemState(1,0,wxLIST_STATE_SELECTED);
            panel->documentList()->SetItemState(0,wxLIST_STATE_SELECTED,wxLIST_STATE_SELECTED);
            wxListEvent select(wxEVT_LIST_ITEM_SELECTED,panel->documentList()->GetId()); select.SetIndex(0);
            panel->documentList()->GetEventHandler()->ProcessEvent(select);
            require(selected==7,"document list selects by stable document id");
            panel->updateSymbols("def run():\n pass\ndef next():\n pass","python");
            panel->symbolFilter()->SetValue("NEXT");
            require(panel->symbolItems().size()==1 && panel->symbolList()->GetItemText(panel->symbolItems()[0]).Contains("next"),
                    "function filter is case-insensitive");
            wxTreeEvent jump(wxEVT_TREE_SEL_CHANGED,panel->symbolList(),panel->symbolItems()[0]);
            panel->symbolList()->GetEventHandler()->ProcessEvent(jump);
            require(jumped==21,"filtered function activation retains original byte offset");
            std::ofstream(directory/"new.txt")<<"new";
            panel->refreshFolder();
            const auto refreshedProject=tree->GetFirstChild(tree->GetRootItem(),cookie);
            const auto refreshedRoot=tree->GetFirstChild(refreshedProject,cookie);
            wxTreeEvent refreshedExpand(wxEVT_TREE_ITEM_EXPANDING,tree,refreshedRoot);
            tree->GetEventHandler()->ProcessEvent(refreshedExpand);
            require(tree->GetChildrenCount(refreshedRoot,false)==3,"refresh workspace observes newly created files");
            panel->setFolder((directory/"missing").u8string());
            require(!feedback.empty() && std::filesystem::equivalent(std::filesystem::u8path(panel->folder()),directory),"invalid workspace keeps previous tree");
            std::filesystem::remove_all(directory);
        }
        const auto group = [&](const char *name,const auto &run) {
            std::fprintf(stderr,"[editor-tests] %s\n",name);
#ifdef __APPLE__
            // This harness runs synchronously rather than through OnRun().
            // Release native views between groups, as a Cocoa event loop does.
            @autoreleasepool {
#endif
            run(temp);
#ifdef __APPLE__
            wxTheApp->ProcessPendingEvents();
            }
#endif
        };
        group("search",runSearchTests);
        group("search-parity",runSearchParityTests);
        group("search-preferences",runSearchPreferencesTests);
        group("search-history",runSearchHistoryTests);
        group("visual-workflows",runVisualWorkflowTests);
        group("view-parity",runViewParityTests);
        group("change-history",runChangeHistoryTests);
        group("automation",runAutomationTests);
        group("npp-macros",runNppMacroTests);
        group("completion",runCompletionTests);
        group("recovery",runRecoveryTests);
        group("tools",runToolsTests);
        group("extensions",runExtensionsTests);
        group("languages",runLanguageTests);
        group("theme-parity",runThemeParityTests);
        group("editing-parity",runEditingParityTests);
        group("column-editing",runColumnEditingTests);
        group("native-language",runNativeLanguageTests);
        group("macro-runner",runMacroRunnerTests);
        group("result-search",runResultSearchTests);
        group("run-dialog",runRunDialogTests);
        group("six-gaps",runSixGapTests);
        group("additional-parity",runAdditionalParityTests);
        group("goto-position",[&](const std::filesystem::path &root) {
            wxFrame parent(nullptr,wxID_ANY,"Go To position acceptance"); parent.SetClientSize(1000,730); parent.Show();
            runGoToPositionTests(root,&parent,awaitDiskEditorFrame);
        });
        group("eol-mode",[&](const std::filesystem::path &root) {
            wxFrame parent(nullptr,wxID_ANY,"EOL mode acceptance"); parent.SetClientSize(1000,730); parent.Show();
            runEolModeTests(root,&parent,awaitDiskEditorFrame);
        });
        group("language-comment-parity",runLanguageCommentParityTests);
        group("utility-panel-parity",runUtilityPanelParityTests);
        group("preferences-parity",runPreferencesParityTests);
        group("function list",runNavigationPanelTests);
        group("main-tabs",runMainTabsTests);
        group("view-sync",runViewSyncTests);
        group("edit-helpers",runEditHelpersTests);
        group("selection-parity",runSelectionParityTests);
        group("whole-file-viewport",runDiskViewportTests);
        group("paged-follow",runDiskFollowEditorTests);
        group("disk",[](const auto &path) { runDiskEditorTests(path); });
        group("sessions",runDiskSessionTests);
        group("ordinary-sessions",runSessionViewTests);
        group("usability",runUsabilityTests);
        group("file operations",runFileOperationParityTests);
        group("resource-limits",runResourceLimitTests);
        std::puts("Editor behavior tests passed");
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}

class TestApplication final : public wxApp {
public:
    bool OnInit() override {
        // GUI log flushing can open an unrelated modal dialog before the
        // dialog under test. Preserve every diagnostic in the runner's log.
        delete wxLog::SetActiveTarget(new wxLogStderr);
        return true;
    }
};
wxIMPLEMENT_APP_NO_MAIN(TestApplication);

int main(int argc,char **argv) {
    if (argc > 1 && std::string(argv[1]) == "--external-tool-fixture") {
        std::vector<std::string> arguments;
#ifdef _WIN32
        // Preserve counted bytes, including LF and embedded NUL, across the pipes.
        _setmode(_fileno(stdout),_O_BINARY);
        _setmode(_fileno(stderr),_O_BINARY);
        int count = 0; wchar_t **wide = CommandLineToArgvW(GetCommandLineW(),&count);
        if (!wide) return 3;
        for (int i = 2; i < count; ++i) {
            const wxString argument(wide[i]); const auto bytes = argument.ToUTF8();
            arguments.emplace_back(bytes.data(),bytes.length());
        }
        LocalFree(wide);
#else
        for (int i = 2; i < argc; ++i) arguments.emplace_back(argv[i]);
#endif
        if (!arguments.empty() && arguments[0] == "hold") {
            std::fwrite("ready\n",1,6,stdout); std::fflush(stdout);
            std::this_thread::sleep_for(std::chrono::seconds(8)); return 0;
        }
        if (!arguments.empty() && arguments[0] == "flood") {
            const std::string bytes(4096,'x');
            for (int i = 0; i < 4096; ++i) { std::fwrite(bytes.data(),1,bytes.size(),stdout); std::fwrite(bytes.data(),1,bytes.size(),stderr); }
            return 0;
        }
        for (const auto &argument : arguments) {
            const auto line = std::to_string(argument.size())+":"+argument+"\n";
            std::fwrite(line.data(),1,line.size(),stdout);
        }
        std::fwrite("error\0tail\n",1,11,stderr);
        return 7;
    }
    int result=2;
#ifdef __APPLE__
    struct TestExitReport {
        const char *path;
        int &result;
        ~TestExitReport() {
            if (path && *path) std::ofstream(path) << result << '\n';
        }
    } report{std::getenv("NS_EDITOR_TEST_RESULT"),result};
    if (report.path && *report.path) std::ofstream(std::string(report.path)+".pid") << wxGetProcessId() << '\n';
#endif
    if (!wxEntryStart(argc,argv) || !wxTheApp->CallOnInit()) return result;
#ifdef __WXMSW__
    // No OnRun() here. wxMSW Yield dispatches native events (including timers)
    // through the active loop, even when Yield created a temporary loop.
    {
    wxEventLoop testLoop;
    wxEventLoopActivator activate(&testLoop);
#endif
    result=runTests(argc > 1 && std::string(argv[1]) == "--disk-only",
        argc > 1 && std::string(argv[1]) == "--navigation-only",
        argc > 1 && std::string(argv[1]) == "--native-core-only",
        argc > 1 && std::string(argv[1]) == "--native-lines-only",
        argc > 1 && std::string(argv[1]) == "--syntax-only",
        argc > 1 && std::string(argv[1]) == "--display-only",
        argc > 1 && std::string(argv[1]) == "--limits-only",
        argc > 1 && std::string(argv[1]) == "--selections-only",
         argc > 1 && std::string(argv[1]) == "--sessions-only",
         argc > 1 && std::string(argv[1]) == "--publication-only",
         argc > 1 && std::string(argv[1]) == "--udl-only",
         argc > 1 && std::string(argv[1]) == "--symbol-panel-only",
         argc > 1 && std::string(argv[1]) == "--extensions-only",
         argc > 1 && std::string(argv[1]) == "--main-tabs-only",
          argc > 1 && std::string(argv[1]) == "--viewport-only",
           argc > 1 && std::string(argv[1]) == "--follow-only",
           argc > 1 && std::string(argv[1]) == "--commands-only",
           argc > 1 && std::string(argv[1]) == "--completion-only",
            argc > 1 && std::string(argv[1]) == "--npp-only",
            argc > 1 && std::string(argv[1]) == "--tools-only",
            argc > 1 && std::string(argv[1]) == "--search-only",
             argc > 1 && std::string(argv[1]) == "--selection-parity-only",
             argc > 1 && std::string(argv[1]) == "--theme-parity-only",
             argc > 1 && std::string(argv[1]) == "--editing-parity-only",
              argc > 1 && std::string(argv[1]) == "--panels-parity-only",
              argc > 1 && std::string(argv[1]) == "--preferences-parity-only",
              argc > 1 && std::string(argv[1]) == "--view-sync-only",
              argc > 1 && std::string(argv[1]) == "--file-parity-only",
              argc > 1 && std::string(argv[1]) == "--native-direction-only",
               argc > 1 && std::string(argv[1]) == "--change-history-only",
               argc > 1 && std::string(argv[1]) == "--bookmarks-only",
               argc > 1 && std::string(argv[1]) == "--hidden-edits-only",
               argc > 1 && std::string(argv[1]) == "--disk-operations-only",
               argc > 1 && std::string(argv[1]) == "--visual-workflow-only",
               argc > 1 && std::string(argv[1]) == "--macro-workflow-only",
               argc > 1 && std::string(argv[1]) == "--dialog-language-only",
               argc > 1 && std::string(argv[1]) == "--column-only",
               argc > 1 && std::string(argv[1]) == "--native-language-only",
               argc > 1 && std::string(argv[1]) == "--goto-only",
               argc > 1 && std::string(argv[1]) == "--eol-only",
               argc > 1 && std::string(argv[1]) == "--macro-runner-only",
               argc > 1 && std::string(argv[1]) == "--result-search-only",
               argc > 1 && std::string(argv[1]) == "--run-dialog-only",
               argc > 1 && std::string(argv[1]) == "--six-gaps-only",
               argc > 1 && std::string(argv[1]) == "--additional-parity-only");
#ifdef __WXMSW__
    }
#endif
    wxTheApp->OnExit();
    wxEntryCleanup();
    return result;
}
