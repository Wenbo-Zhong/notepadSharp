#pragma once
#include "WorkspaceFileTests.h"
#include "PathCompletion.h"
#include "StartupOptions.h"
#include "SearchHistory.h"
#include "Workspace.h"
#include "ProjectTreePanel.h"
#include <wx/combobox.h>
inline void runUsabilityTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = fs::weakly_canonical(temp)/"usability"; fs::create_directories(root);
    runWorkspaceFileTests(root);
    auto write = [](const fs::path &path,const std::string &bytes) { std::ofstream out(path,std::ios::binary); out.write(bytes.data(),bytes.size()); };
    {
        TestHost h; App a(h); h.observer = &a; a.start();
        a.onCommand(CmdPinTab); a.setTabColor(0x5a8bcd);
        const auto pinned = a.activeDocument(); a.onCommand(CmdNew);
        a.onCommand(CmdCloseButPinned);
        require(a.documents().size() == 1 && a.activeDocument() == pinned && a.documents()[0].pinned &&
                a.documents()[0].tabColor == 0x5a8bcd,"close-all-but-pinned preserves fixed tabs and color");
        h.savePath = (root/"pinned.nss").u8string(); a.onCommand(CmdSaveSession);
        TestHost restored; App b(restored); restored.observer = &b; b.start();
        restored.openPath = h.savePath; b.onCommand(CmdLoadSession);
        require(b.documents().size() == 1 && b.documents()[0].pinned && b.documents()[0].tabColor == 0x5a8bcd,
                "pinned tab and RGB color survive new session version");
        b.onCommand(CmdClose);
        require(b.documents().size() == 1 && !b.documents()[0].pinned,"original direct close permits pinned tab and creates empty document");
        b.onCommand(CmdPinTab); b.onCommand(CmdCloseAll);
        require(b.documents().size() == 1 && !b.documents()[0].pinned,"original close-all includes pinned tabs");
        a.onCommand(CmdPinTab); h.text("first\n中文😀\nlast");
        a.gotoLine(2,3);
        require(h.sci(SCI_LINEFROMPOSITION,h.sci(SCI_GETCURRENTPOS)) == 1 && h.sci(SCI_GETCOLUMN,h.sci(SCI_GETCURRENTPOS)) == 2,
                "startup line and column use Scintilla character columns");
        a.gotoLine(UINT64_MAX,UINT64_MAX);
        require(h.sci(SCI_GETCURRENTPOS) == h.sci(SCI_GETLENGTH),"line and column clamp to document bounds");
    }
    {
        struct FileHost : TestHost {
            bool confirmDelete = false; std::function<void()> beforeDelete;
            bool askDeleteFile(const std::string &) override { if (beforeDelete) beforeDelete(); return confirmDelete; }
        } h;
        const auto source = root/"source.txt",target = root/"renamed.py";
        write(source,"saved"); App a(h); h.observer = &a; a.start(); a.openPath(fs::relative(source,fs::current_path()).u8string());
        h.text("unsaved editor work");
        require(a.renameActiveFile(target.u8string()) && !fs::exists(source) && fs::exists(target) &&
                h.text() == "unsaved editor work" && a.documents()[0].modified && a.documents()[0].language == "python",
                "rename retains unsaved text, changes actual name and language");
        require(a.recentFiles().size() == 1 && a.recentFiles()[0] == target.u8string(),"relative input rename removes stale normalized recent path");
        write(source,"other");
        require(!a.renameActiveFile(source.u8string()) && fs::exists(target),"rename never overwrites existing target");
        require(!a.deleteActiveFile() && fs::exists(target),"file deletion requires explicit UI confirmation");
        const auto stamp = fs::last_write_time(target);
        h.confirmDelete = true;
        h.beforeDelete = [&] { write(target,"race!"); };
        require(!a.deleteActiveFile() && fs::exists(target),"file changed during deletion confirmation is preserved");
        write(target,"saved"); fs::last_write_time(target,stamp); h.beforeDelete = {};
        const auto deleted = a.activeDocument();
        a.onCommand(CmdPinTab);
        h.choice = SaveChoice::Cancel;
        require(a.deleteActiveFile() && !fs::exists(target) && a.activeDocument() != deleted &&
                h.text().empty() && a.documents()[0].path.empty() && !a.documents()[0].modified,
                "confirmed trash closes pinned dirty file without a second save prompt");
        const auto recoverable = root/"trash-recoverable.txt";
        write(recoverable,"saved bytes");
        std::string error,trashed;
        require(!trashFileChecked(recoverable.u8string(),"changed",error,&trashed) && fs::exists(recoverable),
            "trash content validation preserves changed files");
        require(trashFileChecked(recoverable.u8string(),"saved bytes",error,&trashed) && !fs::exists(recoverable),
            "validated file moves to system trash");
#ifdef __APPLE__
        std::string saved;
        require(!trashed.empty() && readFileBounded(trashed,1024,saved,error) && saved == "saved bytes",
            "macOS system wastebasket contains recoverable original bytes");
        fs::remove(fs::u8path(trashed));
#endif
    }
    {
        StartupOptions options; std::string error;
        require(parseStartupOptions({"--state-dir","config","--line","23","--column=7","中文.txt","-n9","other","--","--literal"},options,error) &&
                options.files.size() == 3 && options.files[0].line == 9 && options.files[0].column == 7 &&
                options.files[1].line == 9 && options.files[2].path == "--literal","startup options preserve Unicode, positions and literal filenames");
        const auto previous = options.files.size();
        require(!parseStartupOptions({"--line","0","a"},options,error) && options.files.size() == previous &&
                !parseStartupOptions({"--column=18446744073709551616"},options,error) &&
                !parseStartupOptions({"--unknown"},options,error),"invalid startup options fail without partial mutation");
        require(parseStartupOptions({"first.txt","-multiInst","-nosession","-ro","-monitor","-lpython","-n5","-c3",
            "-p0","-x-20","-y40","-notabbar","-alwaysOnTop","-settingsDir=目录","second.txt"},options,error) &&
            options.files[0].line == 5 && options.files[1].column == 3 && options.files[0].position == 0 &&
            options.multiInstance && options.noSession && options.readOnly && options.monitor &&
            options.language == "python" && options.hasX && options.x == -20 && options.hasY && options.y == 40 &&
            options.hideTabbar && options.alwaysOnTop && options.stateDirectory == "目录",
            "original startup flags apply to files before and after flags, including zero byte offset and signed coordinates");
        fs::create_directories(root/"src path");
        write(root/"src path"/"中文.txt",""); write(root/"src path"/"中图.txt","");
        fs::create_directories(root/"src path"/"中目录");
        const auto completion = completeFilePath("\"./src path/中",root.u8string(),true);
        require(completion.prefixBytes == 3 && completion.candidates.size() == 3 &&
                std::find(completion.candidates.begin(),completion.candidates.end(),"中目录/") != completion.candidates.end(),
                "path completion respects quoted spaces and Unicode byte length");
        require(completeFilePath("ordinaryword",root.u8string(),false).candidates.empty(),"automatic path detection does not hijack word completion");
        TestHost h; App a(h); h.observer = &a; a.start();
        write(root/"document.txt",""); a.openPath((root/"document.txt").u8string());
        h.text("\"./src path/中"); h.sci(SCI_GOTOPOS,h.sci(SCI_GETLENGTH)); a.onCommand(CmdCompletePath);
        a.onCommand(CmdCompletePath);
        a.waitBackground();
        require(h.sci(SCI_AUTOCACTIVE),"repeated path command keeps pending completion menu");
        const std::string item = "中文.txt";
        h.sci(SCI_AUTOCSELECT,0,reinterpret_cast<intptr_t>(item.c_str())); h.sci(SCI_AUTOCCOMPLETE);
        require(h.text() == "\"./src path/中文.txt","actual completion inserts filename without replacing directory");
        const auto longPrefix = std::string(90000,'x')+" \"./src path/中";
        h.text(longPrefix.c_str()); h.sci(SCI_GOTOPOS,h.sci(SCI_GETLENGTH)); a.onCommand(CmdCompletePath);
        require(a.completionPending(),"long-line path scan runs in background");
        a.waitBackground(); require(h.sci(SCI_AUTOCACTIVE),"path command works past old 8 KiB cutoff");
        h.sci(SCI_AUTOCCANCEL);
        h.text(longPrefix.c_str()); h.sci(SCI_GOTOPOS,h.sci(SCI_GETLENGTH)); a.onCommand(CmdCompletePath);
        h.sci(SCI_GOTOPOS,0); a.waitBackground();
        require(!h.sci(SCI_AUTOCACTIVE),"outdated background path candidates are discarded");
        const auto c = a.syntaxForPath("example.c"),java = a.syntaxForPath("example.java"),
            cs = a.syntaxForPath("example.cs"),cpp = a.syntaxForPath("example.cpp");
        const auto word = [](const auto &configuration,const std::string &text) {
            // Original setCppLexer keeps instruction and type vocabularies in
            // separate lists; documentation commands are not language keywords.
            return (" "+configuration.keywords[0]+" "+configuration.keywords[1]+" ").find(" "+text+" ") != std::string::npos;
        };
        require(word(c,"_Generic") && !word(c,"class") && word(java,"implements") && !word(java,"namespace") &&
            word(cs,"delegate") && !word(cs,"template") && word(cpp,"requires") && !word(cpp,"delegate"),
            "C, Java, C# and C++ use independent original vocabularies");
    }
    {
        const auto aRoot = root/"project-a", bRoot = root/"project-b";
        fs::create_directories(aRoot/"nested"); fs::create_directories(bRoot);
        write(aRoot/"one.txt","disk needle"); write(aRoot/"nested"/"two.txt","second needle");
        write(bRoot/"three.txt","third needle");
        Workspace workspace; std::string error;
        require(workspace.addProject("项目 A",error) && workspace.addRoot(0,aRoot.u8string(),error) &&
                workspace.addRoot(0,(aRoot/"nested").u8string(),error) && workspace.addProject("项目 B",error) &&
                workspace.addRoot(1,bRoot.u8string(),error) && workspace.addRoot(1,aRoot.u8string(),error),
                "projects contain independent roots and overlapping directories");
        require(!workspace.addRoot(0,(aRoot/".").u8string(),error) && !workspace.renameProject(1,"项目 A",error),
                "normalized duplicate directory and duplicate project names are rejected");
        require(workspace.searchRoots().size() == 3 && workspace.searchRoots({1}).size() == 2,"project selection deduplicates equal roots");
        const auto config = root/"workspace.nsw";
        require(workspace.save(config.u8string(),error),"workspace XML saves atomically");
        Workspace restored;
        require(restored.load(config.u8string(),error) && restored.projects().size() == 2 &&
                restored.searchRoots() == workspace.searchRoots(),"workspace XML restores project names and roots");
        write(config,"<NotepadSharpWorkspace version='1'><Project name='坏'><Root path='x'/></Project><Unexpected/></NotepadSharpWorkspace>");
        require(!restored.load(config.u8string(),error) && restored.projects().size() == 2,"malformed workspace never partially replaces current projects");
        write(config,"<NotepadSharpWorkspace version='1'><Project name='relative'><Root path='project-a'/></Project></NotepadSharpWorkspace>");
        require(restored.load(config.u8string(),error) && restored.searchRoots()[0] == aRoot.u8string(),"import resolves directories relative to workspace file");
        std::atomic<bool> cancel{false}; FolderRequest request;
        request.query.find = "needle"; request.query.replace = "changed"; request.query.cancelled = request.cancelled = false;
        request.roots = workspace.searchRoots(); request.replacement = true;
        auto report = searchFolder(request,{{77,(aRoot/"one.txt").u8string(),"unsaved needle needle",false}},cancel);
        require(report.hits.size() == 4 && report.files == 3 && report.replacements.size() == 3 &&
                std::count_if(report.hits.begin(),report.hits.end(),[](const auto &hit) { return hit.doc == 77; }) == 2,
                "multi-root search uses dirty snapshots and never scans overlap twice");
        for (const auto &replacement : report.replacements)
            for (auto index : replacement.results)
                require(index < report.hits.size() && report.hits[index].path == replacement.path && report.hits[index].replaceable,
                        "multi-root replacement indices remain attached to their source file");
        cancel.store(true); report = searchFolder(request,{},cancel);
        require(report.cancelled && report.files == 0,"multi-root cancellation applies across all roots");
        cancel.store(false); request.roots.push_back((root/"missing-root").u8string());
        report = searchFolder(request,{},cancel);
        require(!report.error.empty() && report.files == 0,"invalid project directory blocks search before any partial preview");
        request.roots = {aRoot.u8string(),bRoot.u8string()}; write(aRoot/"one.txt",std::string(10001,'x'));
        request.query.find = "x"; request.maxResults = 10000; report = searchFolder(request,{},cancel);
        require(report.limited && report.hits.size() == 10000,"multi-root search shares one global result limit");
        wxFrame owner(nullptr,wxID_ANY,"Project search tests"); SearchFrame frame(&owner);
        FolderRequest chosen; size_t performed = 0;
        frame.ConfigureFolders([&] { return workspace.projects(); },[&](const FolderRequest &q) { chosen = q; ++performed; },[&] { return aRoot.u8string(); });
        frame.ShowFolder(request.query,false,true,1);
        auto *tabs = dynamic_cast<wxNotebook *>(wxWindow::FindWindowByName("search_tabs",&frame));
        auto *projects = dynamic_cast<wxCheckListBox *>(wxWindow::FindWindowByName("search_projects",&frame));
        auto *find = dynamic_cast<wxComboBox *>(wxWindow::FindWindowByName("search_find",&frame));
        require(tabs && tabs->GetPageCount() == 5 && tabs->GetSelection() == 4 && projects && !projects->IsChecked(0) && projects->IsChecked(1),
                "actual project search tab selects requested project");
        find->SetValue("needle"); wxCommandEvent action(wxEVT_BUTTON,12); frame.GetEventHandler()->ProcessEvent(action);
        require(performed == 1 && !chosen.cancelled && chosen.replacement && chosen.roots == workspace.searchRoots({1}),
                "project search button returns checked roots and replacement preview request");
        projects->Check(1,false); frame.GetEventHandler()->ProcessEvent(action);
        require(performed == 1,"empty project selection never starts a background search");
        projects->Check(1,true);
        require(workspace.removeRoot(1,1),"remove overlapping root while project search is open");
        frame.GetEventHandler()->ProcessEvent(action);
        require(performed == 2 && chosen.roots == std::vector<std::string>{bRoot.u8string()},
                "project search uses current root references after workspace edits");
        frame.ShowFolder(request.query,false,false); find->SetValue("disk");
        wxCommandEvent search(wxEVT_BUTTON,11); frame.GetEventHandler()->ProcessEvent(search);
        require(performed == 3 && chosen.root == aRoot.u8string() && chosen.roots.empty() && !chosen.replacement,
                "file search tab sends editable single-directory search request");
        auto *panel = new WorkspacePanel(&owner,[](const auto &) {},[](int) {},[](size_t) {},[](const auto &) {});
        require(panel->addProject("tree project") && panel->addRoot(0,bRoot.u8string()) && panel->renameProject(0,"renamed"),
                "workspace panel project CRUD updates shared model");
        require(panel->removeRoot(0,0) && panel->workspace().searchRoots().empty() && panel->removeProject(0) &&
                panel->workspace().projects().empty(),"workspace panel removes references without deleting files");
        require(fs::exists(bRoot/"three.txt"),"project removal preserves disk content");
    }
    {
        const auto directory=root/"explicit-project"; fs::create_directories(directory);
        write(directory/"listed.cpp","needle"); write(directory/"unlisted.cpp","needle");
        const auto config=root/"original-project.xml";
        write(config,"<?xml version='1.0'?><NotepadPlus><Project name='Native'><Folder name='virtual'>"
            "<Folder name='nested'><File name='explicit-project\\listed.cpp'/></Folder>"
            "<Folder name='empty'/></Folder></Project></NotepadPlus>");
        Workspace workspace; std::string error;
        require(workspace.load(config.u8string(),error) && workspace.projects()[0].nodes.size()==4 &&
            workspace.projects()[0].nodes[1].parent==0 && workspace.projects()[0].nodes[2].parent==1,
            "original project XML preserves nested and empty virtual folders");
        require(workspace.searchRoots()==std::vector<std::string>{(directory/"listed.cpp").u8string()},
            "project searches contain explicit files rather than parent directories");
        FolderRequest request; request.cancelled=request.query.cancelled=false; request.query.find="needle";
        request.roots=workspace.searchRoots(); std::atomic<bool> cancel{false};
        auto report=searchFolder(request,{},cancel);
        require(report.error.empty() && report.files==1 && report.hits.size()==1 &&
            folderContainsPath(request,(directory/"listed.cpp").u8string()) &&
            !folderContainsPath(request,(directory/"unlisted.cpp").u8string()),
            "explicit project file search never includes unlisted siblings");
        require(workspace.moveNode(0,3,-1) && workspace.projects()[0].nodes[3].name=="nested" &&
            workspace.projects()[0].nodes[2].parent==3,"sibling reorder preserves child ownership");
        require(workspace.renameNode(0,0,"renamed",error) && workspace.save(config.u8string(),error),
            "virtual folder rename and original XML save succeed");
        Workspace restored;
        require(restored.load(config.u8string(),error) && restored.projects()[0].nodes[0].name=="renamed" &&
            restored.searchRoots()==workspace.searchRoots(),"original project XML roundtrips node hierarchy and relative file paths");
        write(config,"<NotepadPlus><Project name='Bad'><File name='x'><Folder name='illegal'/></File></Project></NotepadPlus>");
        require(!restored.load(config.u8string(),error) && restored.projects()[0].name=="Native",
            "invalid original project import leaves existing workspace intact");
        wxFrame owner(nullptr,wxID_ANY,"Independent project panels"); std::string opened;
        auto *first=new ProjectTreePanel(&owner,[&](const auto &p) { opened=p; },[] {},[] {},[](const auto &) {});
        auto *second=new ProjectTreePanel(&owner,[](const auto &) {},[] {},[] {},[](const auto &) {});
        auto *third=new ProjectTreePanel(&owner,[](const auto &) {},[] {},[] {},[](const auto &) {});
        first->model()=workspace; first->render();
        require(second->model().addProject("Second",error) && third->model().addProject("Third",error),
            "three panels own independent project models");
        second->render(); third->render();
        require(first->workspace().projects()[0].name=="Native" && second->workspace().projects()[0].name=="Second" &&
            third->workspace().projects()[0].name=="Third","editing one project panel leaves the other two intact");
        auto *tree=first->tree(); wxTreeItemIdValue cookie;
        const auto project=tree->GetFirstChild(tree->GetRootItem(),cookie);
        const auto group=tree->GetFirstChild(project,cookie);
        auto nested=tree->GetFirstChild(group,cookie); nested=tree->GetNextSibling(nested);
        const auto file=tree->GetFirstChild(nested,cookie);
        wxTreeEvent activate(wxEVT_TREE_ITEM_ACTIVATED,tree,file); tree->GetEventHandler()->ProcessEvent(activate);
        require(opened==(directory/"listed.cpp").u8string(),"project file activation opens the referenced file");
        require(workspace.removeNode(0,0) && workspace.projects()[0].nodes.empty() &&
            fs::exists(directory/"listed.cpp"),"removing a virtual subtree never deletes disk files");
    }
    {
        SearchHistory history; std::string error;
        rememberSearch(history.find,"中文"); rememberSearch(history.find,"next"); rememberSearch(history.find,"中文");
        history.transparency = 184; history.transparencyMode = 2;
        const auto file = root/"search.nsh";
        require(saveSearchHistory(file.u8string(),history,error),"persist search history");
        SearchHistory restored;
        require(loadSearchHistory(file.u8string(),restored) && restored.find == std::vector<std::string>({"中文","next"}) &&
                restored.transparency == 184 && restored.transparencyMode == 2,"history and alpha roundtrip without duplicates");
        write(file,"NSSEARCH 1\n20 1\n0\n0\n");
        require(!loadSearchHistory(file.u8string(),restored) && restored.transparency == 184,"damaged history does not replace existing state");
        fs::create_directories(root/"search-config");
        wxFrame owner(nullptr,wxID_ANY,"Search history tests");
        {
            SearchFrame frame(&owner); frame.ConfigureHistory((root/"search-config").u8string(),true);
            int performed = 0; FindRequest seed; frame.ShowFor(seed,false,[&](const FindRequest &q) { if (q.find == "中文") ++performed; });
            auto *find = dynamic_cast<wxComboBox *>(wxWindow::FindWindowByName("search_find",&frame));
            require(find != nullptr,"search UI uses editable history dropdown");
            find->SetValue("中文"); wxCommandEvent action(wxEVT_BUTTON,1); frame.GetEventHandler()->ProcessEvent(action);
            require(performed == 1 && find->GetCount() == 1 && find->GetString(0) == "中文","search action records actual dropdown history");
        }
        {
            SearchFrame frame(&owner); frame.ConfigureHistory((root/"search-config").u8string(),false);
            auto *find = dynamic_cast<wxComboBox *>(wxWindow::FindWindowByName("search_find",&frame));
            require(find && find->GetCount() == 1 && find->GetString(0) == "中文","new window restores search history");
        }
    }
    fs::remove_all(root);
}
