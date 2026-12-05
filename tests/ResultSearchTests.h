#pragma once
inline void runResultSearchTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"result-search"; fs::create_directories(root);
    const std::string input = "old "+std::string(1000,' ')+"needle END\nneedle elsewhere\nNEEDLE wordsNeedle\n";
    const auto file = root/"source.txt",hidden = root/".hidden.txt",other = root/"other.txt";
    std::string error;
    require(writeFileAtomic(file.u8string(),input,error) && writeFileAtomic(hidden.u8string(),"needle\n",error) &&
        writeFileAtomic(other.u8string(),"needle\n",error),"write exact result source fixtures");
    FolderRequest request; request.cancelled = false; request.query.cancelled = false;
    request.resultSearch = true; request.query.find = "needle";
    request.resultSources = {{0,file.u8string(),"source",{1}}};
    std::atomic<bool> cancel{false};
    const auto run = [&](const std::vector<FolderSnapshot> &snapshots = std::vector<FolderSnapshot>{}) {
        return searchFolder(request,snapshots,cancel);
    };
    auto report = run();
    require(report.error.empty() && !report.limited && report.files == 1 && report.hits.size() == 1 &&
        report.hits[0].line == 1 && report.hits[0].start == 1004 &&
        report.summary.find("只搜索原结果行") != std::string::npos &&
        report.summary.find("文件夹：") == std::string::npos,
        "result search scans full source beyond displayed snippet and accepts original found lines");
    request.resultSources.push_back({0,file.u8string(),"source",{2}});
    report = run(); require(report.files == 1 && report.hits.size() == 2,"duplicate source files merge line sets once");
    request.resultSources = {{0,file.u8string(),"source",{3}}}; request.query.wholeWord = true;
    report = run(); require(report.hits.size() == 1 && report.hits[0].line == 3,"result search shares whole-word and case folding");
    request.query.matchCase = true;
    report = run(); require(report.hits.empty(),"case-sensitive result search rejects uppercase");
    request.query.matchCase = false; request.query.wholeWord = false;
    request.resultSources[0].lines = {1}; request.query.extended = true; request.query.find = "END\\nneedle";
    report = run(); require(report.hits.size() == 1 && report.hits[0].line == 1,
        "extended cross-line search is filtered by match start line with full source context");
    request.query.extended = false; request.query.regex = true; request.query.find = "END.*elsewhere";
    report = run(); require(report.hits.empty(),"regex without dot-all preserves line boundary");
    request.query.dotMatchesNewline = true;
    report = run(); require(report.hits.size() == 1,"dot-all regex sees context outside found line");
    request.query = {}; request.query.cancelled = false; request.query.find = "needle"; request.maxResults = 1;
    FolderSnapshot snapshot; snapshot.doc = 77; snapshot.path = file.u8string();
    snapshot.text = std::string("needle\n")+std::string("needle needle needle needle needle\n")+"needle\n";
    request.resultSources[0].lines = {3};
    report = run({snapshot});
    require(report.error.empty() && !report.limited && report.hits.size() == 1 && report.hits[0].line == 3 &&
        report.hits[0].doc == 77,"rejected snapshot matches do not consume result count budget");
    request.maxResults = 100000; request.foundLinesOnly = false; request.resultSources.push_back({0,hidden.u8string(),"hidden",{1}});
    report = run(); require(report.files == 2 && report.hits.size() == 5,"all-source mode includes hidden source and excludes unrelated file");
    request.resultSources = {{88,"","untitled",{1}}}; request.foundLinesOnly = true;
    snapshot.doc = 88; snapshot.path.clear(); snapshot.text = "needle\nother\n";
    report = run({snapshot});
    require(report.hits.size() == 1 && report.hits[0].doc == 88 && report.hits[0].path.empty(),
        "untitled result source searches current snapshot without inventing disk path");
    request.resultSources = {{77,file.u8string(),"source",{1}}}; snapshot.doc = 77; snapshot.path = file.u8string();
    snapshot.text = "needle changed\n";
    report = run({snapshot}); require(report.hits.size() == 1 && report.hits[0].doc == 77 && report.hits[0].start == 0,
        "result search uses unsaved opened source");
    request.diskOnly = true; report = run({snapshot});
    require(report.hits.size() == 1 && report.hits[0].doc == 0 && report.hits[0].start == 1004,
        "disk preference consistently ignores unsaved result source");
    request.diskOnly = false;
    const auto utf16 = root/"utf16.txt"; std::string bytes;
    require(TextEncoding::encode(input,"UTF-16 LE",bytes,error) && writeFileAtomic(utf16.u8string(),bytes,error),
        "write encoded result source");
    request.resultSources = {{0,utf16.u8string(),"utf16",{1}}}; request.encoding = "UTF-16 LE";
    report = run();
    std::string prefix; require(TextEncoding::encode(input.substr(0,1004),"UTF-16 LE",prefix,error),"encode expected BOM-aware source prefix");
    require(report.hits.size() == 1 && report.hits[0].rawOffsets && report.hits[0].start == static_cast<intptr_t>(prefix.size()) &&
        report.hits[0].snippetMatchEnd > report.hits[0].snippetMatchBegin,"encoded result search retains byte navigation and match styling");
    request.query.regex = true; request.query.find = "(";
    report = run(); require(!report.error.empty() && report.hits.empty(),"invalid result regex returns explicit failure");
    request.query.regex = false; request.query.find = "needle"; cancel = true;
    report = run(); require(report.cancelled && report.hits.empty(),"cancelled result search stops before reading sources");
    cancel = false;
    {
        std::fprintf(stderr,"[result-search] actual-modal-dialog-and-independent-panes\n");
        MainFrame frame((root/"main-state").u8string(),false); frame.Show();
        struct CleanOrdinary {
            MainFrame &frame;
            ~CleanOrdinary() { for (const auto &doc : frame.app_.documents()) frame.send(doc.id,SCI_SETSAVEPOINT,0,0); }
        } clean{frame};
        const int ordinary = frame.app_.activeDocument();
        frame.send(ordinary,SCI_SETTEXT,0,reinterpret_cast<intptr_t>(input.c_str()));
        SearchResult hit; hit.doc = ordinary; hit.line = 1; hit.label = "untitled"; hit.start = 0; hit.end = 3;
        searchSnippet(hit,input,0,0,3);
        frame.results_->setResults("original old",{hit},false);
        FindInResultsDialog *dialog = nullptr;
        wxComboBox *query = nullptr;
        wxCheckBox *lines = nullptr,*word = nullptr,*dot = nullptr;
        wxRadioBox *mode = nullptr;
        const auto click = [&](int id) {
            wxCommandEvent event(wxEVT_BUTTON,id); dialog->GetEventHandler()->ProcessEvent(event);
        };
        const auto openDialog = [&](SearchResultsPanel *source,const std::function<void()> &configure) {
            auto *button = dynamic_cast<wxButton *>(source->FindWindowByName("find_in_results_button",source));
            require(button != nullptr,"each result pane exposes direct graphical search entry");
            std::exception_ptr failure;
            frame.CallAfter([&] {
                try {
                    dialog = frame.resultFind_;
                    require(dialog && dialog->IsShown() && dialog->IsModal(),"original result search uses modal input window");
                    configure();
                } catch (...) {
                    failure = std::current_exception();
                    if (dialog && dialog->IsModal()) dialog->EndModal(wxID_CANCEL);
                }
            });
            wxCommandEvent open(wxEVT_BUTTON,button->GetId()); button->GetEventHandler()->ProcessEvent(open);
            if (failure) std::rethrow_exception(failure);
            require(!dialog->IsModal() && !dialog->IsShown(),"accepted or cancelled result input closes before searching");
        };
        openDialog(frame.results_,[&] {
            query = dynamic_cast<wxComboBox *>(dialog->FindWindowByName("result_find_query",dialog));
            lines = dynamic_cast<wxCheckBox *>(dialog->FindWindowByName("result_find_lines",dialog));
            mode = dynamic_cast<wxRadioBox *>(dialog->FindWindowByName("result_find_mode",dialog));
            word = dynamic_cast<wxCheckBox *>(dialog->FindWindowByName("result_find_word",dialog));
            dot = dynamic_cast<wxCheckBox *>(dialog->FindWindowByName("result_find_dotall",dialog));
            require(query && lines && mode && word && dot && lines->GetValue(),"actual original result-search controls exist");
            query->SetValue("needle"); click(wxID_OK);
        });
        const auto awaitSearch = [&] {
            const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
            while (frame.app_.backgroundBusy() && std::chrono::steady_clock::now() < deadline) {
                wxYieldIfNeeded(); frame.app_.pollBackground(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            require(!frame.app_.backgroundBusy(),"actual result search completes in background");
        };
        awaitSearch();
        require(frame.app_.searchResults().size() == 1 && frame.app_.searchResults()[0].start == 1004 &&
            frame.results_->batchCount() == 1 && frame.resultFinders_.size() == 1,
            "real search reads full source into a new independent pane without changing original history");
        auto *first = frame.resultFinders_.back();
        require(first->batchCount() == 1 && first->visibleCount() == 1 &&
            frame.projectManager_.GetPane(first).IsShown() && !first->replacementEnabled(),
            "derived result pane is independently docked and has no replacement preview");
        require(frame.app_.selectSearchResult(frame.app_.searchResults()[0]) &&
            frame.send(ordinary,SCI_GETSELECTIONSTART,0,0) == 1004,"new result navigates to true source offset");
        openDialog(first,[&] { lines->SetValue(false); click(wxID_OK); }); awaitSearch();
        require(frame.app_.searchResults().size() == 4 && frame.resultFinders_.size() == 2 &&
            first->visibleCount() == 1,"all-source nested search preserves launcher and creates another result pane");
        auto *second = frame.resultFinders_.back();
        openDialog(second,[&] { lines->SetValue(true); query->SetValue("elsewhere"); click(wxID_OK); }); awaitSearch();
        require(frame.app_.searchResults().size() == 1 && frame.app_.searchResults()[0].line == 2 &&
            frame.resultFinders_.size() == 3 && second->visibleCount() == 4,
            "nested result search takes found lines from its own launcher pane");
        auto *third = frame.resultFinders_.back();
        auto &floating = frame.projectManager_.GetPane(second);
        floating.Float(); frame.projectManager_.Update(); wxYieldIfNeeded();
        require(frame.projectManager_.GetPane(second).IsFloating(),"result pane floats independently");
        frame.projectManager_.GetPane(second).Dock(); frame.projectManager_.Update(); wxYieldIfNeeded();
        require(frame.projectManager_.GetPane(second).IsDocked(),"result pane docks independently");
        openDialog(first,[&] {
            query->SetValue("discard this cancelled query");
            mode->SetSelection(2); wxCommandEvent change(wxEVT_RADIOBOX,mode->GetId());
            mode->GetEventHandler()->ProcessEvent(change);
            require(!word->IsEnabled() && dot->IsEnabled(),"regex disables whole word and enables dot-all");
            click(wxID_CANCEL);
        });
        require(frame.resultFinders_.size() == 3 && frame.results_->batchCount() == 1,
            "Cancel preserves all independent results and original source");
        EditorSettings settings = frame.app_.settings();
        const auto language = root/"nativeLang.xml";
        require(writeFileAtomic(language.u8string(),R"XML(<NotepadPlus><Native-Langue RTL="yes"><Dialog>
          <FindInFinder title="Translated result search"><Item id="1" name="Search translated"/>
            <Item id="1717" name="Normal translated"/><Item id="1718" name="Extended translated"/>
            <Item id="1719" name="Regex translated"/></FindInFinder>
          </Dialog><MiscStrings><find-result-caption value="Translated results"/></MiscStrings>
          </Native-Langue></NotepadPlus>)XML",error) && readNppConfiguration(language.u8string(),settings,error) &&
            frame.app_.setSettings(settings),"apply original result-search language");
        const auto *previousDialog = dialog;
        openDialog(first,[&] {
            require(dialog == previousDialog && dialog->GetTitle() == "Translated result search" &&
                mode->GetString(2) == "Regex translated" && dialog->FindWindow(wxID_OK)->GetLabel() == "Search translated" &&
                dialog->GetLayoutDirection() == wxLayout_RightToLeft &&
                query->GetValue() == "elsewhere" && mode->GetSelection() == 0,
                "result dialog restores accepted options after Cancel and uses original translations with RTL");
            click(wxID_CANCEL);
        });
        require(frame.projectManager_.GetPane(first).caption == "Translated results" &&
            frame.projectManager_.GetPane(third).caption == "Translated results",
            "existing independent result panes follow original caption translations");
        wxAuiManagerEvent closePane(wxEVT_AUI_PANE_CLOSE); closePane.SetPane(&frame.projectManager_.GetPane(second));
        frame.GetEventHandler()->ProcessEvent(closePane); wxYieldIfNeeded();
        require(frame.resultFinders_.size() == 2 && first->visibleCount() == 1 && third->visibleCount() == 1 &&
            frame.results_->batchCount() == 1,"closing one derived pane preserves source and other independent results");
        openDialog(first,[&] { mode->SetSelection(2); query->SetValue("("); click(wxID_OK); }); wxYieldIfNeeded();
        require(!frame.app_.backgroundBusy() && frame.resultFinders_.size() == 2,
            "invalid result query does not retain an empty destination pane");
        openDialog(first,[&] {
            mode->SetSelection(0); query->SetValue("needle"); click(wxID_OK);
        });
        require(frame.app_.backgroundBusy() && frame.pendingResultFinder_,"accepted search owns a separate pending result pane");
        frame.RemoveResultFinder(frame.pendingResultFinder_); awaitSearch(); wxYieldIfNeeded();
        require(frame.resultFinders_.size() == 2 && !frame.pendingResultFinder_ && !frame.discardResultSearch_,
            "closing pending pane cancels its task without recreating a destination or changing source results");
        {
            std::fprintf(stderr,"[result-search] paged-draft-and-navigation\n");
            const auto pagedPath = root/"paged-source.txt";
            const std::string leading = "first\n"+std::string(70000,'q');
            const std::string original = leading+" tail\nneedle another\n";
            std::string originalBytes,prefix;
            require(TextEncoding::encode(original,"UTF-16 LE",originalBytes,error) &&
                TextEncoding::encode(leading,"UTF-16 LE",prefix,error) &&
                writeFileAtomic(pagedPath.u8string(),originalBytes,error),"write paged result source");
            PagedSession session; session.path = pagedPath.u8string(); session.encoding = "UTF-16 LE";
            session.selected = true;
            frame.restorePagedSessions({session}); auto *disk = frame.ActiveDisk();
            require(disk != nullptr,"result search opens paged source"); awaitDiskEditorFrame(*disk);
            struct CleanPaged {
                MainFrame &frame;
                ~CleanPaged() { frame.finishSessionReplacement({}); }
            } cleanPaged{frame};
            disk->navigate(prefix.size()); awaitDiskEditorFrame(*disk);
            disk->editor()->send(SCI_REPLACESEL,0,reinterpret_cast<intptr_t>("needle "));
            require(disk->editor()->send(SCI_GETMODIFY),"result source has an unapplied page draft");
            FindRequest search; search.cancelled = false; search.find = "needle";
            frame.app_.beginResultSearch({{0,pagedPath.u8string(),"paged",{2}}},search,true);
            awaitSearch(); awaitDiskEditorFrame(*disk);
            require(frame.app_.searchResults().size() == 1,"result search includes pending page input on original found line");
            const auto pagedHit = frame.app_.searchResults().front();
            require(pagedHit.rawOffsets && !pagedHit.diskVersion.empty() && pagedHit.line == 2 &&
                pagedHit.start == static_cast<intptr_t>(prefix.size()) &&
                pagedHit.snippet.substr(pagedHit.snippetMatchBegin,pagedHit.snippetMatchEnd-pagedHit.snippetMatchBegin) == "needle",
                "paged result retains source version, encoded offset and full match styling");
            disk->navigate(0); awaitDiskEditorFrame(*disk);
            require(frame.app_.selectSearchResult(pagedHit),"paged result navigates through shared application");
            awaitDiskEditorFrame(*disk);
            require(disk->selectionCaret() == static_cast<uint64_t>(pagedHit.end) &&
                disk->selectionRange().begin == static_cast<uint64_t>(pagedHit.start),
                "result navigation selects encoded source beyond the first page");
            std::string unchanged;
            require(readFileBounded(pagedPath.u8string(),1000000,unchanged,error) && unchanged == originalBytes,
                "result search leaves original disk bytes unchanged");
        }
        require(frame.diskDocs_.empty(),"result search removes its paged fixture and recovery");
        frame.SelectDocument(ordinary);
        FindRequest mainSearch; mainSearch.cancelled = false; mainSearch.find = "END";
        mainSearch.action = FindAction::FindAllCurrent; frame.app_.performFind(mainSearch);
        require(frame.activeResultFinder_ == frame.results_,"ordinary new search restores main result navigation");
        frame.app_.onCommand(CmdNextResult);
        const auto begin = frame.send(ordinary,SCI_GETSELECTIONSTART,0,0);
        const auto end = frame.send(ordinary,SCI_GETSELECTIONEND,0,0);
        require(frame.app_.activeText().substr(begin,end-begin) == "END",
            "global F4 follows new main search after independent result queries");
        for (const auto &doc : frame.app_.documents()) frame.send(doc.id,SCI_SETSAVEPOINT,0,0);
        require(frame.app_.onCloseRequested(),"result-search test closes ordinary documents"); frame.finishSessionReplacement({});
    }
    std::puts("Result source search parity tests passed");
}
