#pragma once
#include "NppSearchHistory.h"
#include "SearchHistoryPublication.h"
#include "SearchFilters.h"
#include "FolderFilters.h"
#ifdef __APPLE__
#include <objc/message.h>
#include <objc/runtime.h>
#include <cmath>
#endif

inline void runSearchHistoryTests(const std::filesystem::path &temp) {
    std::fprintf(stderr,"[search-history] models and real dropdowns\n");
    namespace fs = std::filesystem;
    const auto root = temp/"search-history"; fs::create_directories(root);
    std::string error,bytes;
    const auto read = [&](const fs::path &path) {
        std::string text;
        require(readFileBounded(path.u8string(),8*1024*1024,text,error),"read actual configuration bytes");
        return text;
    };
    const auto historyXml = R"XML(<FindHistory nbMaxFindHistoryFind="99" nbMaxFindHistoryReplace="30"
        nbMaxFindHistoryPath="30" nbMaxFindHistoryFilter="99" transparency="150" transparencyMode="2"
        searchMode="2" regexBackward4PowerUser="no" matchWord="yes" matchCase="yes"
        wrap="no" directionDown="no" dotMatchesNewline="yes" fifRecuisive="no"
        fifInHiddenFolder="yes" fifProjectPanel1="yes" fifProjectPanel3="yes" fifFilterFollowsDoc="yes"
        isSearch2ButtonsMode="yes" bookmarkLine="yes" purge="yes" incrementalMatchCase="yes"
        incrementalHighlightAll="yes" incrementalCount="no">
        <Find name="first"/><Find name="second"/><Replace name=""/><Replace name="value"/>
        <Filter name=""/><Filter name="*.cpp"/><Path name="/one"/><Path name="/two"/></FindHistory>)XML";
    pugi::xml_document xml; require(xml.load_string(historyXml),"parse complete original history fixture");
    SearchHistory history; size_t translated = 0;
    require(readNppSearchHistory(xml.document_element(),history,translated,error) && history.maxFind == 30 &&
        history.maxFilters == 20 && history.projectMask == 5 && history.replace.front().empty() &&
        history.filters.front().empty() && history.paths.size() == 2 && !history.incrementalCount,
        "original four lists, empty initial fields, panel mask and all search options import");
    require(serializeSearchHistory(history,bytes,error),"serialize original search state");
    SearchHistory restored;
    require(parseSearchHistory(bytes,restored) && restored.paths == history.paths && restored.filters == history.filters &&
        restored.transparencyMode == 2 && restored.syntax == 2,"native state round trips all original history groups");
    require(parseSearchHistory("NSSEARCH 1\n72 0\n2\n\"中文\"\n\"next\"\n1\n\"old\"\n",restored) &&
        restored.transparency == 183 && restored.transparencyMode == 2 && restored.maxFind == 20,
        "legacy percentage converts once to alpha without losing original list capacity");
    std::vector<std::string> items;
    for (int n = 0;n < 40;++n) rememberSearch(items,std::to_string(n),30);
    require(items.size() == 30 && items.front() == "39" && items.back() == "10","thirty recent candidates remain available");
    rememberSearch(items,"",30,true);
    require(items.size() == 31 && items.front().empty(),"empty replacement remains a separate initial input");
    std::string emoji;
    for (int n = 0;n < 1023;++n) emoji += u8"😀";
    rememberSearch(items,emoji,30);
    require(items.front() == emoji,"2046 Windows wchar units fit original history limit");
    const auto previous = items; emoji += u8"😀"; rememberSearch(items,emoji,30);
    require(items == previous,"2048 Windows wchar units are not collected");
    xml.reset(); xml.load_string("<FindHistory nbMaxFindHistoryFind=\"2\"/>");
    for (int n = 0;n < 40;++n) xml.document_element().append_child("Find").append_attribute("name") =
        std::to_string(n).c_str();
    SearchHistory capped;
    require(readNppSearchHistory(xml.document_element(),capped,translated,error) && capped.find.size() == 30 &&
        capped.maxFind == 2,"original XML reads hard maximum independently of the later display capacity");
    xml.reset(); xml.load_string("<FindHistory nbMaxFindHistoryFind=\"-1\"><Find name=\"skip\"/></FindHistory>");
    require(readNppSearchHistory(xml.document_element(),capped,translated,error) && capped.find.empty() && capped.maxFind == 0,
        "nonpositive capacity disables original list import");
    EditorSettings preferences;
    preferences.defaultLanguageExtensions = {{"cpp","cc h"}};
    preferences.userLanguageExtensions = {{"cpp","custom cc"}};
    require(languageSearchFilter(preferences,"cpp") == "*.cc *.h *.custom" &&
        languageSearchFilter(preferences,"notepadsharp_custom","foo .bar",true) == "*.foo *.bar" &&
        languageSearchFilter(preferences,"searchResult") == "*.*",
        "document filter uses complete language default/custom extensions and original empty-language fallback");
    FolderRequest filters; applyOriginalFolderFilters("*.cc *.h !*.bak !\\generated",filters);
    require(folderPathMatches("source.cpp.cc",filters.include) && folderPathMatches("path/header.h",filters.include) &&
        folderPathMatches("path/generated/code.cc",filters.exclude) && folderPathMatches("copy.bak",filters.exclude),
        "original whitespace and exclusion filters reach actual file matching");
    {
        SearchFrame frame(nullptr); frame.ConfigureHistory(root.u8string(),true); frame.SetHistory(history);
        const auto combo = [&](const char *name) { return dynamic_cast<wxComboBox *>(frame.FindWindowByName(name,&frame)); };
        auto *find = combo("search_find"),*replace = combo("search_replace"),*directory = combo("search_directory"),*filter = combo("search_include");
        require(find && replace && directory && filter && find->GetCount() == 2 && find->GetValue() == "first" &&
            replace->GetCount() == 1 && replace->GetValue().empty() && filter->GetCount() == 1 && filter->GetValue().empty() &&
            directory->GetCount() == 2 && directory->GetValue() == "/one","actual four dropdowns restore original order and empty initial inputs");
        auto *whole = dynamic_cast<wxCheckBox *>(frame.FindWindowByName("search_whole_word",&frame));
        auto *back = dynamic_cast<wxCheckBox *>(frame.FindWindowByName("search_backwards",&frame));
        auto *power = dynamic_cast<wxCheckBox *>(frame.FindWindowByName("search_regex_backward",&frame));
        require(whole && !whole->IsEnabled() && !whole->GetValue() && back && !back->IsEnabled() && !back->GetValue(),
            "restored regular-expression UI clears whole-word and blocks default reverse search");
        power->SetValue(true); wxCommandEvent enable(wxEVT_CHECKBOX,power->GetId()); power->GetEventHandler()->ProcessEvent(enable);
        require(back->IsEnabled() && frame.FindWindow(2)->IsEnabled(),"expert checkbox enables both reverse controls");
        auto *alpha = dynamic_cast<wxSlider *>(frame.FindWindowByName("search_opacity",&frame));
        auto *always = dynamic_cast<wxRadioButton *>(frame.FindWindowByName("search_always",&frame));
        require(alpha && alpha->GetMin() == 20 && alpha->GetMax() == 200 && alpha->GetValue() == 150 && always && always->GetValue(),
            "original alpha slider and always-transparent radio are real actionable controls");
#ifdef __APPLE__
        if (frame.CanSetTransparent()) {
            std::fprintf(stderr,"[search-history] actual Cocoa transparency\n");
            frame.Show();
            const auto window = reinterpret_cast<id (*)(id,SEL)>(objc_msgSend)(
                reinterpret_cast<id>(frame.GetHandle()),sel_registerName("window"));
            require(window != nullptr,"actual search dialog owns a Cocoa window");
            const auto actualAlpha = [&] {
                return reinterpret_cast<double (*)(id,SEL)>(objc_msgSend)(window,sel_registerName("alphaValue"));
            };
            require(std::fabs(actualAlpha()-150.0/255.0) < 0.002,"persistent original alpha reaches actual Cocoa window");
            auto inactive = history; inactive.transparencyMode = 1; frame.SetHistory(inactive);
            wxActivateEvent gained(wxEVT_ACTIVATE,true,frame.GetId()); frame.GetEventHandler()->ProcessEvent(gained);
            require(std::fabs(actualAlpha()-1.0) < 0.002,"inactive-only mode restores actual opacity on activation");
            wxActivateEvent lost(wxEVT_ACTIVATE,false,frame.GetId()); frame.GetEventHandler()->ProcessEvent(lost);
            require(std::fabs(actualAlpha()-150.0/255.0) < 0.002,"inactive-only mode applies actual alpha after focus loss");
        }
#endif
        SearchHistory legacy;
        require(parseSearchHistory("NSSEARCH 1\n100 1\n0\n0\n",legacy),"read legacy opaque history");
        frame.SetHistory(legacy);
        wxActivateEvent activate(wxEVT_ACTIVATE,true,frame.GetId()); frame.GetEventHandler()->ProcessEvent(activate);
        require(frame.history().transparency == 255 && frame.history().transparencyMode == 0 && alpha->GetValue() == 200,
            "opening or activating a legacy window preserves exact alpha even when slider display is clamped");
        frame.ConfigureDocumentFilter([] { return "*.cc *.h"; });
        auto *follow = dynamic_cast<wxCheckBox *>(frame.FindWindowByName("search_filter_follow",&frame));
        follow->SetValue(true); wxCommandEvent check(wxEVT_CHECKBOX,follow->GetId()); follow->GetEventHandler()->ProcessEvent(check);
        require(filter->GetValue() == "*.cc *.h","document filter checkbox immediately fills the actual field");
        frame.ConfigureProjectPanels([](size_t panel) {
            WorkspaceProject project; project.name = "Same name"; project.roots = {"/panel-"+std::to_string(panel)};
            return std::vector<WorkspaceProject>{project};
        });
        FolderRequest captured;
        frame.ConfigureFolders([] { return std::vector<WorkspaceProject>{}; },
            [&](const FolderRequest &request) { captured = request; },[] { return std::string(); });
        frame.SetHistory(history);
        frame.ShowFolder(searchRequestFromHistory(history),false,true);
        wxCommandEvent searchProjects(wxEVT_BUTTON,11); frame.GetEventHandler()->ProcessEvent(searchProjects);
        require(captured.roots == std::vector<std::string>({"/panel-0","/panel-2"}) &&
            captured.recursive && captured.hidden,
            "panel mask searches distinct panel sources even when both projects have identical names");
        frame.Hide();
        std::fprintf(stderr,"[search-history] dropdowns and project scopes finished\n");
    }
    {
        std::fprintf(stderr,"[search-history] graphical compound rollback\n");
        const auto state = root/"failed-main"; fs::create_directories(state);
        ToolSettings tools; std::string oldTools,oldContext;
        require(serializeToolSettings(tools,oldTools,error),"serialize initial tools for failed main import");
        oldTools += "\n \n";
        require(writeFileAtomic((state/"tools.nst").u8string(),oldTools,error) &&
            CommandTrust::approve((state/"tools.nst").u8string(),oldTools,error),"write exact reviewed original tools");
        EditorSettings initial;
        require(serializeNppContextMenu(initial,tools,oldContext,error) &&
            writeFileAtomic((state/"contextMenu.xml").u8string(),oldContext,error),"write initial original context menu");
        const std::string oldSearch = "NSSEARCH 1\n72 0\n1\n\"old\"\n0\n \n";
        require(writeFileAtomic((state/"search.nsh").u8string(),oldSearch,error),"write exact original main history");
        MainFrame frame(state.u8string(),false); frame.Show();
        const auto oldSettings = read(state/"settings.nsp");
        const auto originalMode = frame.app_.settings().customContextMenu;
        fs::create_directory(state/"macros.nsl.hmac");
        const auto path = root/"failed-main.xml";
        require(writeFileAtomic(path.u8string(),std::string("<NotepadPlus>")+historyXml+
            "<Macros><Macro name=\"append\" Ctrl=\"no\" Alt=\"no\" Shift=\"no\" Key=\"0\">"
            "<Action type=\"1\" message=\"2170\" wParam=\"0\" lParam=\"0\" sParam=\"!\"/></Macro></Macros>"
            "<ScintillaContextMenu><Item id=\"41006\"/></ScintillaContextMenu></NotepadPlus>",error),
            "write compound original graphical import");
        NppImportReport report;
        require(!frame.importNppConfiguration(path.u8string(),report,error) &&
            read(state/"settings.nsp") == oldSettings && read(state/"tools.nst") == oldTools &&
            read(state/"contextMenu.xml") == oldContext && read(state/"search.nsh") == oldSearch &&
            !fs::exists(state/"macros.nsl") && frame.app_.macroNames().empty() &&
            frame.app_.searchRequest().find == "old" && frame.search_->history().find.front() == "old" &&
            frame.app_.settings().customContextMenu == originalMode,
            "failure after publishing restores exact settings/tools/context/history, missing macro and actual runtime UI state");
    }
    {
        std::fprintf(stderr,"[search-history] compound publication rollback\n");
        const auto state = root/"failed-core"; fs::create_directories(state);
        TestHost host; host.configPath = state.u8string(); App app(host); host.observer = &app; app.start();
        auto candidate = app.settings(); require(saveSettings((state/"settings.nsp").u8string(),candidate),"write initial settings");
        const auto originalSettings = read(state/"settings.nsp");
        const std::string originalHistory = "NSSEARCH 1\n72 0\n1\n\"before\"\n0\n  \n";
        require(writeFileAtomic((state/"search.nsh").u8string(),originalHistory,error),"write exact old history bytes");
        fs::create_directory(state/"macros.nsl.hmac");
        const auto path = root/"failed-compound.xml";
        require(writeFileAtomic(path.u8string(),std::string("<NotepadPlus>")+historyXml+
            "<Macros><Macro name=\"append\" Ctrl=\"no\" Alt=\"no\" Shift=\"no\" Key=\"0\">"
            "<Action type=\"1\" message=\"2170\" wParam=\"0\" lParam=\"0\" sParam=\"!\"/></Macro></Macros></NotepadPlus>",error),
            "write valid search and macro import");
        require(readNppConfiguration(path.u8string(),candidate,error) && !app.importNppConfiguration(path.u8string(),candidate,error) &&
            read(state/"settings.nsp") == originalSettings && read(state/"search.nsh") == originalHistory &&
            !fs::exists(state/"macros.nsl") && app.macroNames().empty() && app.searchRequest().find.empty(),
            "macro confirmation write failure restores exact settings/history, absent macro file and all runtime state");
    }
    {
        std::fprintf(stderr,"[search-history] graphical import and incremental persistence\n");
        const auto state = root/"main-state"; fs::create_directories(state);
        const auto path = root/"complete.xml";
        require(writeFileAtomic(path.u8string(),std::string("<NotepadPlus>")+historyXml+"</NotepadPlus>",error),"write history-only original configuration");
        {
            MainFrame frame(state.u8string(),false); frame.Show();
            NppImportReport report;
            require(frame.importNppConfiguration(path.u8string(),report,error) && report.searchHistoryPresent && report.searchHistoryApplied &&
                frame.app_.searchRequest().find == "first" && frame.app_.searchRequest().regex && frame.app_.searchRequest().matchCase &&
                !frame.app_.searchRequest().wholeWord && !frame.app_.searchRequest().backwards,
                "main import accepts history-only configuration and restores shared startup/F3 query without executing a search");
            require(frame.search_->history().paths == history.paths && frame.search_->history().projectMask == 5 &&
                frame.incremental_->highlight() && !frame.incremental_->count(),"main callback applies lists, panel selection and incremental options");
            auto *text = dynamic_cast<wxTextCtrl *>(frame.incremental_->FindWindowByName("incremental_text",frame.incremental_));
            auto *count = dynamic_cast<wxCheckBox *>(frame.incremental_->FindWindowByName("incremental_count",frame.incremental_));
            auto *feedback = dynamic_cast<wxStaticText *>(frame.incremental_->FindWindowByName("incremental_feedback",frame.incremental_));
            frame.send(frame.SelectedId(),SCI_SETTEXT,0,reinterpret_cast<intptr_t>("foo FOO foo"));
            frame.send(frame.SelectedId(),SCI_SETSAVEPOINT,0,0);
            require(frame.SelectedId() == frame.app_.activeDocument() && frame.app_.activeText() == "foo FOO foo",
                "incremental fixture is stored in the actual active document");
            frame.send(frame.SelectedId(),SCI_SETSEL,0,0); frame.showIncrementalFind(); text->ChangeValue("foo");
            const auto await = [&] {
                const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
                while (frame.app_.incrementalPending() && std::chrono::steady_clock::now() < deadline) {
                    wxYieldIfNeeded(); frame.app_.pollBackground(); wxMilliSleep(2);
                }
                require(!frame.app_.incrementalPending(),"incremental query finishes");
            };
            frame.incremental_->Run(0); await();
            std::fprintf(stderr,"[search-history] incremental feedback='%s' highlight=%d indicator=%lld selection=%lld..%lld\n",
                feedback ? std::string(feedback->GetLabel().utf8_string()).c_str() : "<missing>",
                int(frame.incremental_->highlight()),static_cast<long long>(frame.send(frame.SelectedId(),SCI_INDICATORVALUEAT,20,0)),
                static_cast<long long>(frame.send(frame.SelectedId(),SCI_GETSELECTIONSTART,0,0)),
                static_cast<long long>(frame.send(frame.SelectedId(),SCI_GETSELECTIONEND,0,0)));
            require(feedback && feedback->GetLabel().empty() && frame.send(frame.SelectedId(),SCI_INDICATORVALUEAT,20,0),
                "count off hides numeric feedback while highlight remains active");
            count->SetValue(true); wxCommandEvent enabled(wxEVT_CHECKBOX,count->GetId()); count->GetEventHandler()->ProcessEvent(enabled); await();
            require(feedback->GetLabel().Contains("2") && frame.app_.searchHistory().incrementalCount &&
                frame.app_.searchHistory().find == history.find,"incremental count toggle changes feedback without overwriting normal search history");
            frame.CloseIncremental(); frame.send(frame.SelectedId(),SCI_SETSAVEPOINT,0,0);
        }
        {
            MainFrame frame(state.u8string(),false); frame.Show();
            require(frame.app_.searchRequest().find == "first" && frame.app_.searchRequest().regex &&
                frame.incremental_->count() && frame.incremental_->highlight() &&
                frame.search_->history().replace.front().empty(),"actual main-window restart restores imported search and later incremental changes");
        }
    }
}
