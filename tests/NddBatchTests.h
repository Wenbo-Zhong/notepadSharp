#pragma once
#include "NddBatch.h"
#include "NddBatchDialog.h"
#include <wx/dnd.h>
#include <wx/modalhook.h>
#include <wx/dcmemory.h>
#include <wx/dcclient.h>

inline void runNddBatchTests(const std::filesystem::path &temp) {
    static_assert(CmdBatchRules > wxID_HIGHEST && CmdBatchEncoding < 10000,
        "batch menus must not overlap wxWidgets stock command IDs");
    namespace fs = std::filesystem;
    using namespace notepadsharp::wxui;
    const auto root = temp/"ndd-batch"; fs::create_directories(root);
    auto read = [&](const fs::path &path) {
        std::string bytes,error;
        require(readFileBounded(path.u8string(),1024*1024,bytes,error),"read batch fixture"); return bytes;
    };
    auto write = [&](const fs::path &path,const std::string &text) {
        std::string error; require(writeFileAtomic(path.u8string(),text,error),"write batch fixture");
    };
    std::string error,ini,after; std::vector<NddBatch::Rule> imported;
    const std::vector<NddBatch::Rule> rules{{"猫","dog"},{"dog","done"},{"x",""},{"$a","$1\\b"}};
    require(NddBatch::exportRules(rules,ini,error) && NddBatch::importRules(ini,imported,error) &&
        imported.size() == rules.size(),"Notepad-- INI export and import");
    for (size_t n = 0;n < rules.size();++n) require(imported[n].find == rules[n].find &&
        imported[n].replace == rules[n].replace,"INI preserves literal replacement text and empty fields");
    require(NddBatch::importRules("[General]\nfind=cat, dog\nreplace=dog, \"\"\n",imported,error) &&
        imported.size() == 2 && imported[1].find == "dog" && imported[1].replace.empty(),"read QSettings list fixture");
    const std::vector<NddBatch::Rule> escaped{{"a,b","quoted \"x\""},{"a\nb","@name"},{" spaced ","\\"}};
    require(NddBatch::exportRules(escaped,ini,error) && NddBatch::importRules(ini,imported,error) &&
        imported[0].find == "a,b" && imported[0].replace == "quoted \"x\"" &&
        imported[1].find == "a\nb" && imported[1].replace == "@name" && imported[2].find == " spaced ",
        "INI quotes, commas, whitespace and escaped at signs round trip");
    require(!NddBatch::importRules("[General]\nfind=a,b\nreplace=c\n",imported,error),"reject unequal imported columns");
    std::vector<std::string> words;
    require(NddBatch::splitKeywords(" 猫\t dog\r\n中　end ",words,error) &&
        words == std::vector<std::string>({"猫","dog","中","end"}),"upstream Unicode whitespace splitting");
    std::vector<NddBatch::Match> matches; uint64_t count = 0;
    require(NddBatch::processText(rules,"猫 x $a Cat",true,after,matches,count,error) &&
        after == "done  $1\\b Cat" && count == 4,"ordered literal replacement cascades, deletes and counts");
    require(NddBatch::processText({{"aa",""}},"aaa AAA",false,after,matches,count,error) &&
        matches.size() == 1 && matches[0].begin == 0 && matches[0].end == 2,"find is literal, case sensitive and nonoverlapping");
    after = "unchanged";
    require(!NddBatch::processText(rules,"猫",true,after,matches,count,error,[] { return true; }) &&
        after == "unchanged","cancelled transform does not publish a partial result");
    require(!NddBatch::processText({{"a","aaaa"}},"aaa",true,after,matches,count,error,{},4),
        "text growth budget prevents publication");
    require(!NddBatch::processText({{"a",""}},"aaa",false,after,matches,count,error,{},8,2),
        "aggregate match limit refuses incomplete results");
    require(NddBatch::newName((root/"many.parts.txt").u8string(),NddBatch::Operation::AddSuffix,"_v") ==
        (root/"many.parts_v.txt").u8string(),"rename preserves the complete multi-dot stem");
    require(NddBatch::newName((root/"README").u8string(),NddBatch::Operation::AddPrefix,"pre_") ==
        (root/"pre_README").u8string(),"extensionless rename does not add a trailing dot");
    require(NddBatch::newName((root/"Straße.TXT").u8string(),NddBatch::Operation::Upper,"") ==
        (root/"STRASSE.TXT").u8string(),"Unicode case expansion preserves suffix");
    require(NddBatch::newName((root/"only.txt").u8string(),NddBatch::Operation::DeletePrefix,"only").empty(),
        "upstream rule prevents removing an entire stem");
    require(NddBatch::newName((root/"README").u8string(),NddBatch::Operation::Extension,"md").empty(),
        "upstream extension operation skips extensionless files");
    const auto files = root/"files"; fs::create_directories(files/"child");
    write(files/"a.txt","alpha"); write(files/"b.txt","beta"); write(files/"child"/"c.txt","child");
    write(files/"ignored.bin","binary");
    NddBatch::Request request; request.directory = files.u8string(); request.filters = "*.txt";
    request.value = "pre_";
    auto plan = NddBatch::preview(request);
    require(plan.error.empty() && plan.files.size() == 2,"nonrecursive directory scan filters by extension");
    NddBatch::execute(plan);
    require(read(files/"pre_a.txt") == "alpha" && read(files/"pre_b.txt") == "beta" &&
        !fs::exists(files/"a.txt") && fs::exists(files/"child"/"c.txt"),"batch renames files and preserves unselected content");
    request.recursive = true; request.operation = NddBatch::Operation::Extension; request.value = ".md";
    plan = NddBatch::preview(request); require(plan.files.size() == 3,"recursive scan includes matching child files");
    write(files/"pre_a.md","existing");
    NddBatch::execute(plan);
    require(read(files/"pre_a.md") == "existing" && read(files/"pre_a.txt") == "alpha" &&
        read(files/"child"/"c.md") == "child","execution refuses a target introduced after preview");
    request.recursive = false; request.filters = "pre_a.txt"; request.operation = NddBatch::Operation::AddPrefix; request.value = "x_";
    plan = NddBatch::preview(request); const auto stamp = fs::last_write_time(files/"pre_a.txt");
    write(files/"pre_a.txt","ALPHA"); fs::last_write_time(files/"pre_a.txt",stamp);
    NddBatch::execute(plan);
    require(!plan.files[0].applied && read(files/"pre_a.txt") == "ALPHA" &&
        !fs::exists(files/"x_pre_a.txt"),"content digest catches a same-size change with restored timestamp");
    plan = NddBatch::preview(request,{},[](const auto &) { return true; });
    require(!plan.files[0].ready,"opened files are excluded at preview");
    plan = NddBatch::preview(request); NddBatch::execute(plan,{},[](const auto &) { return true; });
    require(!plan.files[0].applied && fs::exists(files/"pre_a.txt"),"opened files are rechecked at execution");
    plan = NddBatch::preview(request); NddBatch::execute(plan,[] { return true; });
    require(plan.cancelled && !plan.files[0].applied && fs::exists(files/"pre_a.txt"),"cancel leaves unexecuted sources intact");
    const auto cancelled = NddBatch::preview(request,[] { return true; });
    require(cancelled.cancelled,"directory scan supports cancellation");
    request.entryLimit = 1; plan = NddBatch::preview(request); NddBatch::execute(plan);
    require(plan.limited && !plan.executed,"incomplete directory scan cannot execute");
    request.entryLimit = 20000; request.fileLimit = 2; plan = NddBatch::preview(request);
    require(!plan.files[0].ready,"oversized files carry a per-file failure");
    request.fileLimit = 16*1024*1024;
    const auto encoding = root/"encoding"; fs::create_directories(encoding);
    std::string bytes;
    require(TextEncoding::encode("中文\n","UTF-16 LE",bytes,error),"create BOM input");
    write(encoding/"text.txt",bytes);
    request = {}; request.directory = encoding.u8string(); request.filters = "*.txt";
    request.operation = NddBatch::Operation::Encoding; request.value = "UTF-8";
    plan = NddBatch::preview(request); require(plan.error.empty() && plan.files[0].ready,"scan BOM encoding and prepare conversion");
    NddBatch::execute(plan);
    require(plan.files[0].applied && read(encoding/"text.txt") == "中文\n","convert UTF16 BOM to strict UTF8");
    request.value = "Latin-1";
    plan = NddBatch::preview(request);
    require(!plan.files[0].ready && read(encoding/"text.txt") == "中文\n","lossy target is rejected without touching source");
    request.value = "UTF-8"; plan = NddBatch::preview(request);
    require(!plan.files[0].ready,"unchanged encoding is reported as skipped");
    const auto casing = root/"casing"; fs::create_directories(casing); write(casing/"lower.txt","case");
    request = {}; request.directory = casing.u8string(); request.operation = NddBatch::Operation::Upper;
    plan = NddBatch::preview(request); NddBatch::execute(plan);
    bool uppercase = false;
    for (const auto &item : fs::directory_iterator(casing)) uppercase |= item.path().filename() == "LOWER.txt";
    require(plan.files[0].applied && uppercase && read(casing/"LOWER.txt") == "case",
        "case-only rename works on the current filesystem");
    const auto duplicates = root/"duplicates"; fs::create_directories(duplicates);
    write(duplicates/"same.txt","text"); write(duplicates/"same.md","markdown");
    request = {}; request.directory = duplicates.u8string(); request.operation = NddBatch::Operation::Extension; request.value = "out";
    plan = NddBatch::preview(request); NddBatch::execute(plan);
    require(plan.files.size() == 2 && !plan.files[0].applied && !plan.files[1].applied &&
        !fs::exists(duplicates/"same.out"),"all conflicting mappings are excluded rather than taking the first file");
    write(encoding/"legacy.txt",std::string("caf\xe9",4));
    request = {}; request.directory = encoding.u8string(); request.filters = "legacy.txt";
    request.operation = NddBatch::Operation::Encoding; request.sourceEncoding = "Latin-1"; request.value = "UTF-8";
    plan = NddBatch::preview(request); NddBatch::execute(plan);
    require(plan.files.size() == 1 && plan.files[0].applied && read(encoding/"legacy.txt") == "café",
        "manual source encoding converts legacy data without heuristic guesses");
#ifndef _WIN32
    fs::create_directory_symlink(encoding,files/"linked");
    request = {}; request.directory = files.u8string(); request.recursive = true; request.value = "z_";
    plan = NddBatch::preview(request);
    for (const auto &file : plan.files) require(file.source.find("/linked/") == std::string::npos,"scan never follows directory symlinks");
#endif
    MainFrame frame((root/"state").u8string(),false); frame.Show();
    struct Clean {
        MainFrame &frame;
        ~Clean() {
            for (const auto &doc : frame.app_.documents()) frame.send(doc.id,SCI_SETSAVEPOINT,0,0);
            for (const auto &[id,disk] : frame.diskDocs_) disk->detachSession(false);
        }
    } clean{frame};
    const auto id = frame.app_.activeDocument(); frame.send(id,SCI_SETTEXT,0,reinterpret_cast<intptr_t>("猫 x $a Cat"));
    frame.send(id,SCI_EMPTYUNDOBUFFER,0,0);
    frame.send(id,SCI_SETSEL,2,2);
    NddRulesDialog dialog(&frame,[&](const auto &rules,auto action,uint64_t &count,std::string &error) {
        return frame.RunBatchRules(rules,action,count,error);
    },frame.app_.settings());
    dialog.setRules(rules);
    auto *replace = wxWindow::FindWindowByName("ndd_replace",&dialog);
    require(replace && dialog.rules().size() == 4,"real rules grid and execution button exist");
    wxCommandEvent clicked(wxEVT_BUTTON,replace->GetId()); clicked.SetEventObject(replace);
    replace->GetEventHandler()->ProcessEvent(clicked);
    require(frame.app_.textSnapshot(id) == "done  $1\\b Cat","real rules button transforms current editor");
    frame.app_.onCommand(CmdUndo);
    require(frame.app_.textSnapshot(id) == "猫 x $a Cat","one ordinary undo restores the entire batch");
    require(frame.RunBatchRules({{"猫",""}},NddRulesDialog::Action::Mark,count,error) &&
        frame.send(id,SCI_INDICATORVALUEAT,markIndicator(5),0) != 0,"ordinary mark reaches the editor indicator");
    require(frame.RunBatchRules({},NddRulesDialog::Action::Clear,count,error) &&
        frame.send(id,SCI_INDICATORVALUEAT,markIndicator(5),0) == 0,"ordinary clear removes batch marks");
    require(frame.RunBatchRules({{"猫",""}},NddRulesDialog::Action::Find,count,error) &&
        frame.app_.searchResults().size() == 1,"batch find publishes navigable search results");
    auto *disk = frame.OpenDiskEditor((encoding/"text.txt").u8string(),false); require(disk,"open paged batch fixture");
    auto wait = [&] { awaitDiskEditorFrame(*disk); };
    wait();
    require(frame.RunBatchRules({{"中文","done"},{"done","end"}},NddRulesDialog::Action::Replace,count,error),
        "paged batch applies checked transformed snapshot");
    wait(); DiskDocument::Progress progress;
    require(disk->document()->readText(0,disk->document()->size(),1024,after,progress,error) && after == "end\n",
        "paged replacement uses ordered rules across the complete document");
    require(disk->dispatchCommand(CmdUndo),"paged batch has one undo entry"); wait();
    require(disk->document()->readText(0,disk->document()->size(),1024,after,progress,error) && after == "中文\n",
        "one paged undo restores the entire batch");
    disk->refreshAdoptedPage(); wait();
    require(frame.RunBatchRules({{"中文",""}},NddRulesDialog::Action::Mark,count,error) && disk->marks().size() == 1,
        "paged batch marks retain original byte coordinates");
    require(frame.RunBatchRules({},NddRulesDialog::Action::Clear,count,error) && disk->marks().empty(),
        "paged batch marks can be cleared");
    struct MenuHook : wxModalDialogHook {
        int seen = 0;
        int Enter(wxDialog *dialog) override {
            if (dynamic_cast<NddRulesDialog *>(dialog) || dynamic_cast<NddDirectoryDialog *>(dialog)) { ++seen; return wxID_CANCEL; }
            return wxID_CANCEL;
        }
    } hook;
    hook.Register();
    for (const int command : {CmdBatchRules,CmdBatchRename,CmdBatchEncoding}) {
        require(frame.GetMenuBar()->FindItem(command),"batch tool has a main menu item");
        wxCommandEvent event(wxEVT_MENU,command); frame.OnMenu(event);
    }
    hook.Unregister(); require(hook.seen == 3,"all three menus open real dialogs from a paged tab");
    const auto uiFiles = root/"ui-files"; fs::create_directories(uiFiles); write(uiFiles/"a.txt","ui");
    NddDirectoryDialog rename(&frame,false,frame.BatchBlockedFiles(),frame.app_.settings());
    auto *directory = dynamic_cast<wxTextCtrl *>(wxWindow::FindWindowByName("ndd_directory",&rename));
    auto *value = dynamic_cast<wxTextCtrl *>(wxWindow::FindWindowByName("ndd_rename_value",&rename));
    auto *results = dynamic_cast<wxListCtrl *>(wxWindow::FindWindowByName("ndd_file_results",&rename));
    auto *apply = wxWindow::FindWindowByName("ndd_execute",&rename);
    require(directory && value && results && apply,"real directory form exposes directory and rule fields");
    auto drop = [](wxWindow *window,const std::vector<fs::path> &paths) {
        auto *target = dynamic_cast<wxFileDropTarget *>(window->GetDropTarget());
        require(target && target->OnDragOver(0,0,wxDragMove) == wxDragCopy,"batch drop never moves the directory");
        wxArrayString entries;
        for (const auto &path : paths) entries.Add(W(path.u8string()));
        return target->OnDropFiles(0,0,entries);
    };
    value->SetValue("ui_");
    require(!drop(results,{uiFiles/"a.txt"}) && !drop(directory,{uiFiles,encoding}) &&
        directory->GetValue().empty() && !apply->IsEnabled(),"reject files and ambiguous multi-directory drops");
    require(drop(results,{uiFiles}) && directory->GetValue() == W(uiFiles.u8string()),"list accepts directory drops");
    value->SetValue("new_"); wxTheApp->ProcessPendingEvents();
    require(rename.plan().files.empty() && !apply->IsEnabled(),"editing rules invalidates a queued drop preview");
    value->SetValue("ui_");
    require(drop(directory,{uiFiles}),"directory input accepts drops");
    wxTheApp->ProcessPendingEvents();
    require(rename.plan().files.size() == 1 && rename.plan().files[0].ready && apply->IsEnabled() &&
        rename.resultPath(-1).empty() && rename.resultPath(1).empty() &&
        rename.resultPath(0) == fs::canonical(uiFiles/"a.txt").u8string() && !fs::exists(uiFiles/"ui_a.txt"),
        "dropped directory only previews and reveal points to source until execution");
    value->ChangeValue("other_"); rename.execute();
    require(!apply->IsEnabled() && rename.resultPath(0).empty() && read(uiFiles/"a.txt") == "ui",
        "silent input changes cannot apply or reveal a stale preview");
    value->SetValue("ui_"); rename.preview(); rename.execute();
    require(read(uiFiles/"ui_a.txt") == "ui" && rename.resultPath(0) == fs::canonical(uiFiles/"ui_a.txt").u8string(),
        "successful rename reveals the actual target");
    rename.preview(); write(uiFiles/"ui_ui_a.txt","conflict"); rename.execute();
    require(!rename.plan().files.at(0).applied && rename.resultPath(0) == fs::canonical(uiFiles/"ui_a.txt").u8string(),
        "failed rename still reveals the unchanged source");
    const auto uiEncoding = root/fs::u8path("转码 目录"); fs::create_directories(uiEncoding);
    write(uiEncoding/"bom.txt",bytes);
    NddDirectoryDialog convert(&frame,true,frame.BatchBlockedFiles(),frame.app_.settings());
    require(drop(&convert,{uiEncoding}),"encoding dialog accepts Unicode directory drops");
    wxTheApp->ProcessPendingEvents();
    const auto original = fs::canonical(uiEncoding/"bom.txt").u8string();
    require(convert.resultPath(0) == original && read(uiEncoding/"bom.txt") == bytes,"drop previews without transcoding");
    convert.execute();
    require(convert.resultPath(0) == original && read(uiEncoding/"bom.txt") == "中文\n","transcoding keeps reveal path");
}
