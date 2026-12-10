#pragma once
#include <atomic>
#include <set>

struct ResultHost final : TestHost {
    std::vector<SearchResult> rows;
    std::string summary;
    bool preview = false, busy = false;
    int invalidations = 0;
    bool presentSearchResults(const std::string &value, const std::vector<SearchResult> &hits, bool replace) override {
        summary = value; rows = hits; preview = replace; return true;
    }
    void searchProgress(const std::string &,bool active) override { busy = active; }
    void invalidateSearchResults() override { ++invalidations; preview = false; }
};

inline void runSearchTests(const std::filesystem::path &temporary) {
    namespace fs = std::filesystem;
    {
        FindRequest request; request.cancelled = false; request.extended = true;
        request.find = R"(\b11111111\d999\o777\xE9\u4E2D\uD83D\uDE00\q\xG1\u12\)";
        request.replace = R"(\u4E2D)";
        PreparedSearch query; std::string error;
        require(prepareSearch(request,query,error,true) &&
            query.find == "ÿϧǿé中😀\\q\\xG1\\u12\\" && query.replace == "中",
            "original binary decimal octal hex Unicode and malformed extended escapes");
        request.find = "x"; request.extended = false; request.replace = "y";
        std::vector<TextMatch> matches;
        const std::string dense(12001,'x');
        require(scanSearchText(request,dense,matches,error) && matches.size() == dense.size(),
            "snapshot search has no hidden 10000 match limit");
        require(!scanSearchText(request,dense,matches,error,12000) && matches.empty() && !error.empty(),
            "replacement scan rejects result overflow without partial matches");
        bool limited = false; TextSearchBudget budget; budget.limited = &limited;
        require(!scanSearchText(request,dense,matches,error,12000,{},budget) && limited && matches.size() == 12000,
            "preview can explicitly retain a labelled incomplete result list");
        require(scanSearchText(request,std::string(12000,'x'),matches,error,12000) && matches.size() == 12000,
            "exact budget is complete when no further match exists");
        size_t calls = 0;
        require(!scanSearchText(request,dense,matches,error,SIZE_MAX,[&] { return ++calls > 12; }) &&
            matches.empty() && error.find("取消") != std::string::npos,"cancelled scan publishes no partial matches");
        request.regex = true; request.unicode = false; request.find = "(x+)+z";
        budget = {}; budget.timeMs = 1;
        require(!scanSearchText(request,dense,matches,error,SIZE_MAX,{},budget) && matches.empty(),
            "Boost matching inside one pathological candidate obeys time budget");
    }
    {
        ResultHost h; App a(h); a.start();
        h.text(std::string(12001,'x').c_str());
        FindRequest request; request.cancelled = false; request.find = "x"; request.action = FindAction::FindAllCurrent;
        a.performFind(request);
        require(h.rows.size() == 12001,"ordinary find-all exposes results beyond old 10000 cap");
        auto settings = a.settings(); settings.resources.searchResults = 2; a.setSettings(settings);
        a.performFind(request);
        require(h.rows.size() == 2 && h.summary.find("预算") != std::string::npos,
            "ordinary find-all labels configured result overflow");
        h.text("x\nx\nx"); h.sci(SCI_MARKERADD,2,0);
        settings.resources.searchReplacements = 2; a.setSettings(settings);
        request.action = FindAction::ReplaceAll; request.replace = "y";
        const auto original = h.text(); const bool couldUndo = h.sci(SCI_CANUNDO);
        require(!a.executeMacroSearch(request) && h.text() == original && h.sci(SCI_CANUNDO) == couldUndo,
            "macro replacement reports configured limit and preserves text and undo");
        settings.resources.searchReplacements = 8; a.setSettings(settings);
        require(a.executeMacroSearch(request) && h.text() == "y\ny\ny" && (h.sci(SCI_MARKERGET,2)&1),
            "raised replacement budget applies every match and retains unaffected bookmarks");
        h.sci(SCI_UNDO); require(h.text() == original,"staged replacements undo together");
        request.action = FindAction::MarkAll; request.purge = true;
        h.sci(SCI_SETINDICATORCURRENT,8); h.sci(SCI_INDICATORFILLRANGE,1,1);
        require(!a.executeMacroSearch(request) && h.sci(SCI_INDICATORVALUEAT,8,1) != 0,
            "over-budget mark-all preserves existing marks before purge");
    }
    {
        struct CancellingHost final : TestHost {
            bool sessionIO(const std::string &,const std::function<bool(DiskDocument::Progress &,std::string &)> &work,
                           std::string &error) override {
                DiskDocument::Progress progress; progress.cancel = true; return work(progress,error);
            }
        } h;
        App a(h); a.start(); h.text("keep keep");
        FindRequest request; request.cancelled = false; request.find = "keep"; request.replace = "changed";
        request.action = FindAction::ReplaceAll;
        require(!a.executeMacroSearch(request) && h.text() == "keep keep" && h.lastAlert.find("取消") != std::string::npos,
            "cancelled ordinary replacement retains source and reports why");
    }
    {
        TestHost h; App a(h); a.start();
        FindRequest request; request.cancelled = false; request.regex = true;
        request.find = "(?<=a)a"; request.replace = "b"; request.action = FindAction::ReplaceAll;
        for (bool unicode : {false,true}) {
            h.text("aaa"); request.unicode = unicode;
            require(a.executeMacroSearch(request) && h.text() == "aba",
                "replacement lookbehind sees earlier replacements exactly like original sequential batch");
            h.sci(SCI_UNDO); require(h.text() == "aaa","context-sensitive staged batch undo");
            h.text("abc"); request.find = "^."; request.replace = "\\n"; request.unicode = unicode;
            request.replace = "\n";
            require(a.executeMacroSearch(request) && h.text() == "\n\n\n",
                "replacement newlines change later beginning-of-line matches");
            request.find = "(?<=a)a"; request.replace = "b";
        }
    }
    {
        TestHost h; App a(h); a.start();
        const std::string dense(1000001,'x');
        h.text(dense.c_str());
        FindRequest request; request.cancelled = false; request.find = "x"; request.replace = "y";
        request.action = FindAction::ReplaceAll;
        require(a.executeMacroSearch(request) && h.text() == std::string(dense.size(),'y'),
            "ordinary replacement passes old one-million cap without partial success");
        h.sci(SCI_UNDO); require(h.text() == dense,"million-match replacement remains one undo action");
    }
    {
        TestHost h; App a(h); a.start();
        const std::string text = "Straße STRASSE ß s\r\n中文 中文x 🙂 é café CAFÉ .. . x\r\n";
        h.text(text.c_str());
        for (const auto &pattern : std::vector<std::string>{"strasse","s","ß","中文","🙂","café",".","^|$","x*","\\w+","(?<word>café)"}) {
            for (bool regex : {false,true}) for (bool whole : {false,true}) {
                FindRequest request; request.find = pattern; request.regex = regex; request.wholeWord = whole;
                request.replace = "$+{word}"; request.cancelled = false;
                if (regex && pattern == "🙂") request.unicode = true;
                std::vector<TextMatch> matches; std::string error;
                require(scanSearchText(request,text,matches,error),"snapshot search accepts valid query");
                PreparedSearch query;
                require(prepareSearch(request,query,error,true),"editor query compiles");
                query.allowEmptyAfterMatch = false;
                h.sci(SCI_SETSEARCHFLAGS,query.flags);
                intptr_t from = 0;
                std::vector<std::pair<size_t,size_t>> editor;
                while (from <= static_cast<intptr_t>(text.size())) {
                    h.sci(SCI_SETTARGETRANGE,from,text.size());
                    const auto found = searchInTarget(h,h.current,query);
                    if (found < 0) break;
                    const auto end = h.sci(SCI_GETTARGETEND);
                    editor.emplace_back(found,end);
                    if (end > found) from = end;
                    else if (end == static_cast<intptr_t>(text.size())) break;
                    else from = advanceSearchPosition(h,h.current,end);
                }
                bool equal = matches.size() == editor.size();
                for (size_t i = 0; equal && i < matches.size(); ++i)
                    equal = matches[i].start == editor[i].first && matches[i].end == editor[i].second;
                if (!equal) {
                    std::string detail;
                    for (const auto &m : matches) detail += " snapshot:"+std::to_string(m.start)+"-"+std::to_string(m.end);
                    for (const auto &m : editor) detail += " editor:"+std::to_string(m.first)+"-"+std::to_string(m.second);
                    throw std::runtime_error("snapshot/editor search mismatch: "+pattern+
                        " regex="+std::to_string(regex)+" whole="+std::to_string(whole)+detail);
                }
            }
        }
        FindRequest request; request.regex = true; request.find = "(?<name>猫)(\\d+)";
        request.replace = "$+{name}:$2"; request.matchCase = true;
        std::vector<TextMatch> matches; std::string error;
        require(scanSearchText(request,"猫42 猫7",matches,error) && matches.size()==2 &&
                matches[0].replacement=="猫:42" && matches[1].replacement=="猫:7","snapshot regex uses named/numeric replacement formatting");
        request.regex=false; request.extended=true; request.find="\\0"; request.replace="\\n";
        require(scanSearchText(request,std::string("a\0b",3),matches,error) && matches.size()==1 &&
                matches[0].start==1 && matches[0].end==2 && matches[0].replacement=="\n","snapshot extended search supports NUL and replacement escapes");
        request.regex=true; request.extended=false; request.find="[";
        require(!scanSearchText(request,"safe",matches,error) && matches.empty() && !error.empty(),"invalid snapshot regex reports error without partial matches");
    }
    const auto root = temporary/"background-search-tests";
    fs::create_directories(root/"nested"); fs::create_directories(root/"build");
    auto write = [](const fs::path &path,const std::string &value) {
        std::ofstream stream(path,std::ios::binary|std::ios::trunc);
        stream.write(value.data(),static_cast<std::streamsize>(value.size()));
    };
    auto read = [](const fs::path &path) {
        std::ifstream stream(path,std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(stream)),{});
    };
    write(root/"one.txt","needle one\r\n");
    write(root/"two.cpp","needle cpp");
    write(root/"nested/three.txt","中文 needle");
    write(root/"build/ignored.txt","needle ignored");
    write(root/".hidden.txt","needle hidden");
    write(root/"binary.txt",std::string("needle\0binary",13));
    std::error_code ec;
    fs::create_directory_symlink(root/"nested",root/"linked",ec);
    std::atomic<bool> cancel{false};
    FolderRequest request; request.cancelled=false; request.query.cancelled=false;
    request.root=root.u8string(); request.include="*.txt"; request.exclude="build/**";
    request.query.find="needle";
    auto report=searchFolder(request,{},cancel);
    require(report.hits.size()==2 && report.skipped==1,"folder include/exclude, binary and symlink filtering");
    require(folderPathMatches("nested/file.cpp"," *.h ; nested/*.cpp ") &&
            !folderPathMatches("nested/file.txt","*.cpp;*.h"),"path filters support semicolon lists and relative globs");
    request.recursive=false;
    report=searchFolder(request,{},cancel);
    require(report.hits.size()==1,"nonrecursive search skips subdirectories");
    request.hidden=true;
    report=searchFolder(request,{},cancel);
    require(report.hits.size()==2,"hidden files opt in");
    request.recursive=true; request.hidden=false;
    cancel.store(true); report=searchFolder(request,{},cancel);
    require(report.cancelled && report.files==0 && report.hits.empty(),"pre-cancelled search does not read files");
    cancel.store(false);
    report=searchFolder(request,{},cancel,[&](const std::string &) { cancel.store(true); });
    require(report.cancelled && report.files==1,"progress callback cancellation stops directory scan");
    cancel.store(false);
    {
        FolderSearchTask task(request,{});
        task.wait(); const auto result=task.take();
        require(task.done() && result.hits.size()==2,"worker completes independently of UI event loop");
    }
    {
        ResultHost h; App a(h); h.observer=&a; a.start(); h.text("active work");
        const auto document=a.activeDocument();
        a.beginFolderSearch(request);
        require(a.backgroundBusy() && h.busy && h.text()=="active work","directory search starts asynchronously without changing active buffer");
        a.waitBackground();
        require(!a.backgroundBusy() && !h.busy && h.rows.size()==2 && a.documents().size()==1 &&
                a.activeDocument()==document && h.text()=="active work","independent results do not create document tabs");
        a.selectSearchResult(0);
        require(h.text().substr(h.sci(SCI_GETSELECTIONSTART),6)=="needle","result row opens source and selects actual byte range");
        const auto history = h.rows[0];
        h.text("edited needle"); a.onCommand(CmdNextResult);
        require(!h.lastAlert.empty() && h.invalidations>0,"editing invalidates visible result positions");
        h.lastAlert.clear();
        require(!a.selectSearchResult(history) && !h.lastAlert.empty(),"historical result validates source fingerprint before selecting");
    }
    {
        const auto replacementRoot=temporary/"replace-preview-tests";
        fs::create_directories(replacementRoot);
        const auto disk=replacementRoot/"encoded.txt", memory=replacementRoot/"open.txt";
        std::string bytes,error;
        require(TextEncoding::encode("猫12\r\n猫7","UTF-16 BE",bytes,error),"create UTF16 replacement fixture");
        write(disk,bytes); write(memory,"猫1");
        FolderRequest replace; replace.cancelled=false; replace.query.cancelled=false;
        replace.root=replacementRoot.u8string(); replace.replacement=true; replace.query.regex=true;
        replace.query.find="(?<name>猫)(\\d+)"; replace.query.replace="$+{name}:$2";
        auto plan=searchFolder(replace,{},cancel);
        require(plan.replacements.size()==2 && read(disk)==bytes,"directory preview computes replacements without writing files");
        auto file=std::find_if(plan.replacements.begin(),plan.replacements.end(),[&](const auto &item) {
            return fs::u8path(item.path).filename()=="encoded.txt";
        });
        std::string text,encoding;
        std::string previewBytes;
        require(file!=plan.replacements.end() && file->spool &&
                file->spool->document->read(0,file->spool->document->size(),previewBytes,error) &&
                TextEncoding::decode(previewBytes,text,encoding,error) &&
                text=="猫:12\r\n猫:7" && encoding=="UTF-16 BE","preview preserves UTF16 BOM, replacement groups and mixed text");
        const auto permissions=fs::status(disk).permissions();
        const auto time=fs::last_write_time(disk);
        auto changed=bytes; changed.back()^=1; write(disk,changed); fs::last_write_time(disk,time);
        require(!replaceFileChecked(disk.u8string(),bytes,previewBytes,error) && read(disk)==changed,
                "same-size same-timestamp external edit fails exact byte guard");
        write(disk,bytes);
        require(replaceFileChecked(disk.u8string(),bytes,previewBytes,error) &&
                read(disk)==previewBytes && fs::status(disk).permissions()==permissions,"atomic replacement preserves reviewed bytes and file permissions");
        const auto link=replacementRoot/"alias.txt";
        fs::create_symlink(disk,link,ec);
        if (!ec) {
            require(!replaceFileChecked(link.u8string(),previewBytes,bytes,error) &&
                    read(disk)==previewBytes,"atomic replacement rejects symbolic link targets");
            fs::remove(link);
        }
        write(disk,bytes);
        ResultHost h; App a(h); h.observer=&a; a.start(); a.openPath(memory.u8string()); h.text("猫42 in memory");
        a.beginFolderSearch(replace); a.waitBackground();
        require(h.preview && h.rows.size()==3 && h.text()=="猫42 in memory","replacement preview uses dirty open buffer without changing it");
        std::vector<size_t> all; for(size_t i=0;i<h.rows.size();++i) all.push_back(i);
        h.sci(SCI_SETREADONLY,1); h.lastAlert.clear();
        a.applyFolderReplacement(all);
        require(!h.lastAlert.empty() && read(disk)==bytes && h.text()=="猫42 in memory",
                "read-only change after preview blocks buffer and disk writes");
        h.sci(SCI_SETREADONLY,0);
        h.text("changed after preview"); h.lastAlert.clear();
        a.applyFolderReplacement(all);
        require(!h.lastAlert.empty() && read(disk)==bytes && h.text()=="changed after preview","changed open buffer rejects entire editor application before disk writes");
        h.text("猫42 in memory"); a.beginFolderSearch(replace); a.waitBackground();
        all.clear(); for(size_t i=0;i<h.rows.size();++i) all.push_back(i);
        a.applyFolderReplacement(all); a.waitBackground();
        require(h.text()=="猫:42 in memory" && read(memory)=="猫:42 in memory" && !h.sci(SCI_GETMODIFY),
            "open document replacement immediately saves the captured dirty content");
        h.sci(SCI_UNDO);
        require(h.text()=="猫42 in memory" && h.sci(SCI_GETMODIFY) && read(memory)=="猫:42 in memory",
            "saved whole-document replacement is one editor undo without reverting the saved file");
        require(TextEncoding::decode(read(disk),text,encoding,error) && text=="猫:12\r\n猫:7" &&
                encoding=="UTF-16 BE","background disk replacement applies preserved encoding");
        for(const auto &entry:fs::directory_iterator(replacementRoot))
            require(entry.path().extension()!=".tmp","replacement cleans temporary files");
        write(disk,bytes);
        auto failing=searchFolder(replace,{},cancel);
        const auto changedPlan=failing.replacements;
        write(disk,changed);
        auto applied=replaceFolderFiles(changedPlan,cancel);
        require(applied.failed==1 && read(disk)==changed,"batch replacement reports stale file independently");
        cancel.store(true); applied=replaceFolderFiles(changedPlan,cancel); cancel.store(false);
        require(applied.cancelled && applied.applied==0,"cancelled replacement writes no files");
        write(disk,bytes);
        {
            ResultHost late; App editor(late); late.observer=&editor; editor.start();
            editor.beginFolderSearch(replace); editor.waitBackground();
            std::vector<size_t> selected;
            for(size_t i=0;i<late.rows.size();++i) if (fs::equivalent(fs::u8path(late.rows[i].path),disk)) selected.push_back(i);
            editor.openPath(disk.u8string());
            editor.applyFolderReplacement(selected); editor.waitBackground();
            require(late.text()=="猫:12\r\n猫:7" && !late.sci(SCI_GETMODIFY) &&
                TextEncoding::decode(read(disk),text,encoding,error) && text=="猫:12\r\n猫:7" && encoding=="UTF-16 BE",
                "unchanged file opened after streamed preview joins editor transaction and immediately saves its encoding");
            late.sci(SCI_UNDO);
            require(late.text()=="猫12\r\n猫7","late-open streamed preview is one editor undo");
        }
        write(disk,bytes);
        {
            ResultHost late; App editor(late); late.observer=&editor; editor.start();
            editor.beginFolderSearch(replace); editor.waitBackground();
            std::vector<size_t> selected;
            for(size_t i=0;i<late.rows.size();++i) selected.push_back(i);
            editor.openPath(disk.u8string()); late.text("new unsaved work");
            editor.applyFolderReplacement(selected);
            require(!late.lastAlert.empty() && late.text()=="new unsaved work" && read(disk)==bytes,
                    "file opened and edited after preview joins editor preflight and preserves disk");
        }
    }
    {
        const auto legacyRoot=temporary/"legacy-folder-search";
        fs::create_directories(legacyRoot);
        std::string raw,error;
        require(TextEncoding::encode("中文 needle","GB18030",raw,error),"create legacy encoding fixture");
        write(legacyRoot/"legacy.txt",raw);
        request.root=legacyRoot.u8string(); request.encoding="GB18030";
        request.query.find="中文"; request.query.replace="汉字"; request.replacement=true;
        report=searchFolder(request,{},cancel);
        require(report.hits.size()==1 && report.replacements.size()==1,"specified encoding supports legacy directory search");
        std::string decoded;
        std::string previewBytes;
        require(report.replacements[0].spool &&
                report.replacements[0].spool->document->read(0,report.replacements[0].spool->document->size(),previewBytes,error) &&
                TextEncoding::decodeAs(previewBytes,"GB18030",decoded,error) &&
                decoded=="汉字 needle","legacy replacement preserves original encoding");
        request.query.replace="🙂"; request.encoding="Latin-1"; request.query.find="needle";
        report=searchFolder(request,{},cancel);
        require(!report.error.empty(),"lossy directory replacement blocks complete preview");
        const auto limitRoot=temporary/"limited-folder-search";
        fs::create_directories(limitRoot);
        write(limitRoot/"many.txt",std::string(10001,'x'));
        request.root=limitRoot.u8string(); request.encoding.clear(); request.query.find="x"; request.query.replace="y";
        request.maxResults = 10000;
        ResultHost h; App a(h); a.start(); a.beginFolderSearch(request); a.waitBackground();
        require(h.rows.size()==10000 && !h.preview && h.summary.find("达到搜索预算")!=std::string::npos,
                "truncated search explicitly disables replacement application");
    }
    {
        const auto root=temporary/"encoded-result-spans";
        fs::create_directories(root);
        const auto source=std::string(70000,'x')+"\t中文 tail 中文\n";
        std::string bytes,error;
        require(TextEncoding::encode(source,"UTF-16 LE",bytes,error) &&
            writeFileAtomic((root/"unicode.txt").u8string(),bytes,error),"write UTF-16 long-line search source");
        FolderRequest request; request.cancelled=false; request.query.cancelled=false;
        request.root=root.u8string(); request.query.find="中文"; request.query.matchCase=true;
        std::atomic<bool> cancel{false};
        const auto report=searchFolder(request,{},cancel);
        require(report.error.empty() && report.hits.size()==2,"encoded long-line search produces all real matches");
        for (const auto &hit:report.hits)
            require(hit.rawOffsets && hit.start>DiskDocument::PageBytes &&
                hit.snippet.substr(hit.snippetMatchBegin,hit.snippetMatchEnd-hit.snippetMatchBegin)=="中文",
                "raw UTF-16 source bytes map to exact UTF-8 result highlight beyond first page and line prefix");
    }
    {
        const auto path=temporary/"historical-open-result.txt";
        std::string error;
        require(writeFileAtomic(path.u8string(),"original needle\n",error),"write historical ordinary search source");
        ResultHost h; App a(h); a.start(); a.openPath(path.u8string());
        FindRequest request; request.cancelled=false; request.find="needle"; request.action=FindAction::FindAllCurrent;
        a.performFind(request); require(h.rows.size()==1,"ordinary search captures historical source");
        const auto hit=h.rows.front(); a.onCommand(CmdClose);
        require(a.selectSearchResult(hit) && h.text().substr(h.sci(SCI_GETSELECTIONSTART),6)=="needle",
                "closed ordinary source reopens and validates historical result without relying on latest indices");
    }
    {
        wxFrame frame(nullptr,wxID_ANY,"Search results tests");
        size_t selected=SIZE_MAX;
        auto *panel=new SearchResultsPanel(&frame,[&](const SearchResult &hit) { selected=hit.start; },[](const auto &) {},[] {},[] {});
        std::vector<SearchResult> rows{{1,0,1,"a.cpp",1,1,1,"a.cpp","first","x",true},
            {2,7,13,"b.txt",2,2,5,"b.txt","中文 needle needle","y",true},
            {2,14,20,"b.txt",2,2,12,"b.txt","中文 needle needle","z",true}};
        rows[0].snippetMatchEnd=1;
        rows[1].snippetMatchBegin=7; rows[1].snippetMatchEnd=13;
        rows[2].snippetMatchBegin=14; rows[2].snippetMatchEnd=20;
        panel->setResults("搜索：needle",rows,true);
        require(panel->visibleCount()==3 && panel->matchLineCount()==2 && panel->replacementEnabled(),
                "native result history groups multiple matches on the same source line");
        panel->filterControl()->SetValue("NEEDLE");
        require(panel->visibleCount()==2 && panel->matchLineCount()==1,"result filtering is case-insensitive");
        auto *control=panel->resultControl();
        auto content=std::string(control->GetText().ToUTF8());
        const auto matchPosition=content.find("中文 needle")+std::string("中文 ").size();
        require(control->SendMsg(SCI_GETSTYLEAT,matchPosition)==4 &&
            control->SendMsg(SCI_GETSTYLEAT,matchPosition+7)==4,"each Unicode match uses its exact UTF-8 highlight range");
        wxStyledTextEvent activate(wxEVT_STC_DOUBLECLICK,control->GetId()); activate.SetPosition(matchPosition+8);
        control->GetEventHandler()->ProcessEvent(activate);
        require(selected==14,"clicking second same-line match retains its own stable source range");
        panel->invalidate(); selected=SIZE_MAX;
        control->GetEventHandler()->ProcessEvent(activate);
        require(!panel->replacementEnabled() && selected==14,"invalidated preview still dispatches history through source-validation route");
        panel->filterControl()->SetValue("");
        panel->setResults("搜索：new",{{3,42,43,"c.txt",3,1,1,"c.txt","new",{}}},false);
        require(panel->batchCount()==2 && panel->visibleCount()==4 && !panel->replacementEnabled(),
                "new batch retains old history but never reuses its replacement preview");
        content=std::string(control->GetText().ToUTF8());
        const auto oldHeader=content.find("搜索：needle");
        const auto oldLine=control->SendMsg(SCI_LINEFROMPOSITION,oldHeader);
        require(!control->SendMsg(SCI_GETFOLDEXPANDED,oldLine) &&
            !control->SendMsg(SCI_GETLINEVISIBLE,oldLine+1),"previous search batch is actually folded in native control");
        wxStyledTextEvent fold(wxEVT_STC_MARGINCLICK,control->GetId()); fold.SetPosition(oldHeader); fold.SetMargin(0);
        control->GetEventHandler()->ProcessEvent(fold);
        require(control->SendMsg(SCI_GETFOLDEXPANDED,oldLine) &&
            control->SendMsg(SCI_GETLINEVISIBLE,oldLine+1),"native fold margin expands independent historical batch");
        const auto firstOldMatch=content.find("中文 needle")+std::string("中文 ").size();
        activate.SetPosition(firstOldMatch); control->GetEventHandler()->ProcessEvent(activate);
        require(selected==7,"old batch navigates its own source range after newer search");
        control->SendMsg(SCI_SETSEL,firstOldMatch,firstOldMatch);
        panel->navigateNext(true);
        require(selected==14,"F4 advances within active historical batch rather than latest search");
        control->SendMsg(SCI_SELECTALL);
        auto *copyPaths=wxWindow::FindWindowByName("search_copy_paths",panel);
        wxCommandEvent copy(wxEVT_BUTTON,copyPaths->GetId()); copyPaths->GetEventHandler()->ProcessEvent(copy);
        wxTextDataObject clipboard;
        require(wxTheClipboard->Open(),"open copied search paths clipboard");
        const bool copied=wxTheClipboard->GetData(clipboard); wxTheClipboard->Close();
        require(copied && clipboard.GetText()=="c.txt\na.cpp\nb.txt\n",
            "copy selected paths deduplicates historical files in their displayed order with single native line endings");
        panel->setProgress("running",true);
        require(!panel->replacementEnabled(),"running search prevents applying prior preview");
        panel->clearHistory();
        require(panel->batchCount()==0 && control->SendMsg(SCI_GETLENGTH)==0,"clear history releases data and native result text");
        EditorSettings limitedSettings; limitedSettings.resources.searchMemoryMiB=1;
        panel->setSettings(limitedSettings);
        std::vector<SearchResult> large(300,rows[0]);
        for (auto &hit:large) hit.snippet=std::string(1000,'a');
        panel->setResults("over budget",large,false);
        require(panel->batchCount()==0,"history memory budget rejects an oversized batch explicitly");
        FindRequest seed; seed.find="seed"; seed.cancelled=false;
        wxTheApp->CallAfter([&] {
            auto *field=dynamic_cast<wxTextCtrl *>(wxWindow::FindWindowByName("folder_find",&frame));
            auto *include=dynamic_cast<wxTextCtrl *>(wxWindow::FindWindowByName("folder_include",&frame));
            auto *recursive=dynamic_cast<wxCheckBox *>(wxWindow::FindWindowByName("folder_recursive",&frame));
            require(field && include && recursive,"directory dialog exposes actual editable options");
            field->SetValue("new query"); include->SetValue("*.cpp;*.h"); recursive->SetValue(false);
            auto *dialog=dynamic_cast<wxDialog *>(field->GetParent());
            dialog->EndModal(wxID_OK);
        });
        const auto chosen=promptFolderRequest(&frame,seed,false,root.u8string());
        require(!chosen.cancelled && chosen.query.find=="new query" && chosen.include=="*.cpp;*.h" &&
                !chosen.recursive && chosen.root==root.u8string(),"directory dialog returns confirmed search options");
        wxTheApp->CallAfter([&] {
            auto *field=wxWindow::FindWindowByName("folder_find",&frame);
            dynamic_cast<wxDialog *>(field->GetParent())->EndModal(wxID_CANCEL);
        });
        require(promptFolderRequest(&frame,seed,true,root.u8string()).cancelled,"directory dialog cancel leaves request inactive");
    }
}
