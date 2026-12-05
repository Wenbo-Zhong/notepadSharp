#pragma once
inline void runExtensionsTests(const std::filesystem::path &temp) {
    std::string error;
    CustomLanguage l; l.name = "测试 DSL"; l.extensions = ".dsl .流程";
    l.keywords = "if then 运行"; l.keywords2 = "ready"; l.ignoreCase = true;
    require(validateCustomLanguages({l}) && customLanguageFor({l},"x.DSL") != nullptr,"custom language extension matching");
    auto duplicate = l; duplicate.name = "other"; duplicate.extensions = ".DSL";
    require(validateCustomLanguages({l,duplicate}),"shared extensions allowed for original theme variants");
    duplicate.extensions = "dsl"; require(validateCustomLanguages({duplicate}),"bare original extensions accepted");
    duplicate = l; duplicate.blockClose.clear(); require(validateCustomLanguages({duplicate}),"open-ended comments remain valid through EOF");
    const auto languagesPath = (temp/"languages.nsu").u8string();
    require(saveCustomLanguages(languagesPath,{l}),"custom language library saved");
    std::vector<CustomLanguage> loaded;
    require(loadCustomLanguages(languagesPath,loaded) && loaded[0].name == l.name && loaded[0].keywords == l.keywords,"custom languages Unicode persistent");
    { std::ofstream out(std::filesystem::u8path(languagesPath),std::ios::app); out << "trailing garbage"; }
    require(!loadCustomLanguages(languagesPath,loaded) && loaded.size() == 1,"damaged language file preserves current configuration");
    const auto state = temp/"extensions-state"; std::filesystem::create_directories(state);
    {
        TestHost h; h.configPath = state.u8string(); App a(h); h.observer = &a; a.start();
        require(a.setCustomLanguages({l}) && a.chooseCustomLanguage(l.name),"select custom lexer");
        h.text("IF ready 运行 123 \"if\" // if\n/* one\n two */\nthen\n");
        h.sci(SCI_COLOURISE,0,-1);
        const auto s = h.text();
        require(h.sci(SCI_GETSTYLEAT,0) == 2 && h.sci(SCI_GETSTYLEAT,s.find("ready")) == 3 &&
            h.sci(SCI_GETSTYLEAT,s.find("运行")) == 2 && h.sci(SCI_GETSTYLEAT,s.find("123")) == 5 &&
            h.sci(SCI_GETSTYLEAT,s.find("\"if\"")) == 4 && h.sci(SCI_GETSTYLEAT,s.find("//")) == 1 &&
            h.sci(SCI_GETSTYLEAT,s.find("two")) == 1 && h.sci(SCI_GETSTYLEAT,s.find("then")) == 2,"real editor custom keyword Unicode number string multiline comment styling");
        const auto closing = s.find("*/"); h.sci(SCI_SETTARGETRANGE,closing,closing+2); h.sci(SCI_REPLACETARGET,0,reinterpret_cast<intptr_t>(""));
        h.sci(SCI_COLOURISE,closing,-1);
        require(h.sci(SCI_GETSTYLEAT,h.text().find("then")) == 1,"custom comment state propagates after closing delimiter deletion");
        a.onCommand(CmdUndo); h.sci(SCI_COLOURISE,closing,-1);
        require(h.sci(SCI_GETSTYLEAT,h.text().find("then")) == 2,"custom comment state restores after undo");
        CustomLanguagesPanel dialog(h.parent,a); require(dialog.GetSizer() != nullptr,"real custom language config and lexer preview controls");
        require(!dialog.IsTopLevel(),"UDL editor is an embeddable modeless dock panel");
        a.checkpoint();
    }
    {
        TestHost h; h.configPath = state.u8string(); App a(h); h.observer = &a; a.start();
        require(a.customLanguages().size() == 1 && h.sci(SCI_GETSTYLEAT,h.text().find("then")) == 2,"manual custom language and content restored from session");
        a.onCommand(static_cast<Command>(CmdLanguageBase+1));
        require(h.sci(SCI_GETSTYLEAT,0) == 0,"built-in language clears explicit custom language");
    }
    ScriptInput input{std::string("中\0ab😀",10),"/tmp/例.dsl",4,6};
    const std::string plugin = R"(return {api_version=1,run=function()
      local text,a,b=editor.selection()
      assert(editor.api_version==1 and editor.path()=="/tmp/例.dsl")
      editor.replace(a,b,string.upper(text))
      editor.log("处理完成")
    end})";
    auto result = runScriptPlugin(plugin,input);
    require(result.success && result.text == std::string("中\0AB😀",10) && result.start == 4 && result.end == 6 &&
        result.output == "处理完成\n","Lua plugin runs UTF8 NUL selection via real API");
    for (const auto &script : {
        "return {api_version=2,run=function() end}",
        "return {api_version=1,run=function() editor.replace(1,2,'x') end}",
        "return {api_version=1,run=function() editor.set_text(string.char(255)) end}",
        "return {api_version=1,run=function() editor.set_text('partial'); error('failed') end}",
        "return {api_version=1,run=function() while true do end end}",
        "return {api_version=1,run=function() local s=string.rep('x',100*1024*1024) end}",
        "return setmetatable({}, {__index=function() while true do end end})"}) {
        const auto before = std::chrono::steady_clock::now();
        result = runScriptPlugin(script,input);
        require(!result.success && !result.error.empty() && std::chrono::steady_clock::now()-before < std::chrono::seconds(2),"Lua invalid API UTF8 boundary runtime timeout memory and metatable failures bounded");
    }
    result = runScriptPlugin(R"(return {api_version=1,run=function()
      assert(io==nil and os==nil and package==nil and debug==nil and require==nil and load==nil)
      assert(pcall==nil and xpcall==nil and coroutine==nil)
      assert(string.find==nil and string.match==nil and string.gsub==nil)
    end})",input);
    require(result.success,"script runtime exposes only bounded document operations and standard libraries");
    const auto pluginsPath = (temp/"plugins.nse").u8string();
    require(saveScriptPlugins(pluginsPath,{{"测试插件",plugin}}),"save script library without execution");
    std::vector<ScriptPlugin> plugins;
    require(loadScriptPlugins(pluginsPath,plugins) && plugins[0].source == plugin,"persistent named script sources");
    {
        TestHost h; App a(h); h.observer = &a; a.start();
        h.text("ab 中"); h.sci(SCI_SETSEL,0,2); std::string out;
        const auto upper = "return {api_version=1,run=function() local s,a,b=editor.selection(); editor.replace(a,b,string.upper(s)) end}";
        require(a.runPlugin(upper,out,error) && h.text() == "AB 中","script modifies actual editor");
        a.onCommand(CmdUndo); require(h.text() == "ab 中","plugin edits are one undo action");
        require(!a.runPlugin("return {api_version=1,run=function() editor.set_text('partial'); error('failed') end}",out,error) && h.text() == "ab 中","runtime errors never partially edit source");
        h.sci(SCI_SETREADONLY,1);
        require(!a.runPlugin("return {api_version=1,run=function() editor.set_text('x') end}",out,error) && h.text() == "ab 中","script read-only source protection");
        h.sci(SCI_SETREADONLY,0);
        ScriptPluginsDialog dialog(h.parent,a); require(dialog.GetSizer() != nullptr,"real Lua plugin config controls");
        const auto original = h.text();
        CompareFile left{"current",{},original,"UTF-8",true},right{"file",{},"AB 中","UTF-8",true};
        ComparisonDialog compare(h.parent,left,right,[&](const std::string &expected,const std::string &text,std::string &e) { return a.replaceSnapshot(a.activeDocument(),expected,text,e); });
        require(compare.hunks().size() == 1,"real comparison window displays hunk");
        compare.action("选定块 右 → 左"); require(compare.leftText() == "AB 中","real GUI hunk merge");
        compare.action("保存左侧"); require(h.text() == "AB 中","comparison applies buffer snapshot");
        a.onCommand(CmdUndo); require(h.text() == original,"comparison merge one undo action");
        require(!a.replaceSnapshot(a.activeDocument(),"stale","x",error) && h.text() == original,"stale comparison refuses overwriting newer edits");
    }
    // Reconstruct every small pair with reverse-order hunk application; verifies offsets and mixed EOLs.
    const std::vector<std::string> samples = {"","a","a\n","a\r\n","中\r😀\n","a\nb\nc\n","a\nx\nc\n","x\na\nb\n","a\na\nb\n","b\nc\n"};
    for (const auto &left : samples) for (const auto &right : samples) {
        std::vector<DiffHunk> hunks;
        require(compareText(left,right,hunks,error),"small exact line diff");
        auto merged = left;
        for (auto it = hunks.rbegin(); it != hunks.rend(); ++it)
            merged.replace(it->leftStart,it->leftEnd-it->leftStart,right.substr(it->rightStart,it->rightEnd-it->rightStart));
        require(merged == right,"diff hunk reconstruction exact including empty Unicode and EOL");
        require((left == right) == hunks.empty(),"identical text has no differences");
    }
    {
        std::string a,b;
        for (int i = 0;i < 12000;++i) {
            a += "line"+std::to_string(i)+"\n";
            b += (i%2 ? "changed" : "line")+std::to_string(i)+"\n";
        }
        std::vector<DiffHunk> hunks;
        require(compareText(a,b,hunks,error) && hunks.size() == 6000,"unique anchors support thousands of distant exact edits");
        auto merged = a;
        for (auto it = hunks.rbegin();it != hunks.rend();++it) merged.replace(it->leftStart,it->leftEnd-it->leftStart,b.substr(it->rightStart,it->rightEnd-it->rightStart));
        require(merged == b,"anchored diff reconstructs independently generated 12000-line document");
    }
    {
        std::string a,b;
        for (int i = 0; i < 5000; ++i) { a += "a"+std::to_string(i)+"\n"; b += "b"+std::to_string(i)+"\n"; }
        std::vector<DiffHunk> hunks; require(!compareText(a,b,hunks,error) && hunks.empty(),"diff budget reports explicit failure without fabricated hunks");
    }
    const auto leftDir = temp/"compare-left",rightDir = temp/"compare-right";
    std::filesystem::create_directories(leftDir/"nested"); std::filesystem::create_directories(rightDir/"nested");
    require(writeFileAtomic((leftDir/"same").u8string(),std::string("a\0b",3),error) &&
        writeFileAtomic((rightDir/"same").u8string(),std::string("a\0b",3),error),"binary comparison fixtures");
    require(writeFileAtomic((leftDir/"nested"/"不同").u8string(),"left\n",error) &&
        writeFileAtomic((rightDir/"nested"/"不同").u8string(),"right\n",error) &&
        writeFileAtomic((leftDir/"only").u8string(),"new\n",error),"different and unilateral fixtures");
    DirectoryComparison directory(leftDir.u8string(),rightDir.u8string()); directory.wait();
    const auto entries = directory.results(error);
    auto status = [&](const std::string &path) { for (const auto &e : entries) if (e.relative == path) return e.status; return std::string(); };
    require(error.empty() && status("same") == "相同" && status("nested/不同") == "内容不同" && status("only") == "仅左侧","background directory comparison recursive Unicode binary and missing files");
    DirectoryComparison cancelled(leftDir.u8string(),rightDir.u8string()); cancelled.cancel(); cancelled.wait();
    cancelled.results(error); require(error.find("取消") != std::string::npos,"directory comparison cancellation");
    CompareFile file;
    const auto disk = (rightDir/"nested"/"不同").u8string();
    require(readCompareFile(disk,file,error) && file.text == "right\n","read comparison file");
    require(writeFileAtomic(disk,"stale\n",error) && !saveCompareFile(file,"merged\n",error),"comparison rejects external same-size modification");
    require(readCompareFile(disk,file,error) && saveCompareFile(file,"merged\n",error),"comparison atomically saves checked merged file");
    require(readCompareFile((rightDir/"new").u8string(),file,error) && !file.exists && saveCompareFile(file,"created\n",error),"missing comparison side created exclusively");
    CompareFile missing;
    require(readCompareFile((rightDir/"race").u8string(),missing,error) &&
        writeFileAtomic(missing.path,"other\n",error) && !saveCompareFile(missing,"replacement\n",error),"missing file race preserves newly created target");
    DirectorySyncProgress syncProgress; DirectorySyncPlan plan; DirectorySyncResult syncResult;
    require(prepareDirectorySync(leftDir.u8string(),rightDir.u8string(),{"same","nested/不同","only"},plan,syncProgress,error) &&
        plan.files.size() == 2,"directory sync preview hashes both sides and omits unchanged files");
    require(writeFileAtomic((leftDir/"nested"/"不同").u8string(),"changed source\n",error) &&
        !applyDirectorySync(plan,syncProgress,syncResult) && syncResult.completed.empty(),
        "directory sync source changes after preview prevent writes");
    require(writeFileAtomic((leftDir/"nested"/"不同").u8string(),"left\n",error) &&
        prepareDirectorySync(leftDir.u8string(),rightDir.u8string(),{"nested/不同","only"},plan,syncProgress,error),error.c_str());
    require(writeFileAtomic((rightDir/"nested"/"不同").u8string(),"newer target\n",error) &&
        !applyDirectorySync(plan,syncProgress,syncResult) && syncResult.completed.empty(),
        "directory sync refuses newer target even when a preview exists");
    require(prepareDirectorySync(leftDir.u8string(),rightDir.u8string(),{"nested/不同","only"},plan,syncProgress,error) &&
        applyDirectorySync(plan,syncProgress,syncResult) && syncResult.completed.size() == 2,
        "reviewed batch streams overwrite and exclusive creation");
    std::string copied;
    require(readFileBounded((rightDir/"nested"/"不同").u8string(),1024,copied,error) && copied == "left\n" &&
        readFileBounded((rightDir/"only").u8string(),1024,copied,error) && copied == "new\n","directory sync preserves exact reviewed file bytes");
    require(!prepareDirectorySync(leftDir.u8string(),leftDir.u8string(),{"same"},plan,syncProgress,error) &&
        !prepareDirectorySync(leftDir.u8string(),(leftDir/"nested").u8string(),{"same"},plan,syncProgress,error) &&
        !prepareDirectorySync(leftDir.u8string(),rightDir.u8string(),{"../same"},plan,syncProgress,error),
        "directory sync rejects self/nested roots and escaped relative paths");
    const auto batchSource = temp/"batch-source",batchTarget = temp/"batch-target";
    std::filesystem::create_directories(batchSource/"目录"); std::filesystem::create_directories(batchTarget);
    require(writeFileAtomic((batchSource/"目录"/"二进制").u8string(),std::string("a\0中",5),error),error.c_str());
    {
        DirectoryComparisonFrame frame(nullptr,batchSource.u8string(),batchTarget.u8string(),{},temp.u8string());
        frame.Show();
        const auto until = std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while (!frame.comparisonComplete() && std::chrono::steady_clock::now() < until) { wxYield(); frame.poll(); wxMilliSleep(2); }
        require(frame.comparisonComplete(),"real directory window completes comparison");
        frame.prepareSync(true);
        int heartbeat = 0; wxTheApp->CallAfter([&] { ++heartbeat; });
        while (frame.syncBusy() && std::chrono::steady_clock::now() < until) { wxYield(); frame.poll(); wxMilliSleep(2); }
        require(!frame.syncBusy() && frame.syncPlan().files.size() == 1 && heartbeat == 1 &&
            !std::filesystem::exists(batchTarget/"目录"),"real sync preview stays asynchronous and performs no target writes");
        frame.applySync();
        while (frame.syncBusy() && std::chrono::steady_clock::now() < until) { wxYield(); frame.poll(); wxMilliSleep(2); }
        require(!frame.syncBusy() && readFileBounded((batchTarget/"目录"/"二进制").u8string(),1024,copied,error) &&
            copied == std::string("a\0中",5),"real sync application creates parents and preserves binary Unicode bytes");
        frame.rollbackSync();
        while (frame.syncBusy() && std::chrono::steady_clock::now() < until) { wxYield(); frame.poll(); wxMilliSleep(2); }
        require(!frame.syncBusy() && !std::filesystem::exists(batchTarget/"目录"),
            "real directory UI rolls back the entire copied directory");
        require(writeFileAtomic((batchTarget/"obsolete").u8string(),"old",error),error.c_str());
        frame.setSyncMode(DirectorySyncMode::Mirror); frame.prepareSync(true);
        while (frame.syncBusy() && std::chrono::steady_clock::now() < until) { wxYield(); frame.poll(); wxMilliSleep(2); }
        require(!frame.syncBusy() && frame.syncPlan().files.size() == 2,"mirror UI previews deletion and subtree creation");
        frame.applySync();
        while (frame.syncBusy() && std::chrono::steady_clock::now() < until) { wxYield(); frame.poll(); wxMilliSleep(2); }
        require(!std::filesystem::exists(batchTarget/"obsolete"),"mirror UI publishes deletion");
        require(writeFileAtomic((batchSource/"目录"/"二进制").u8string(),"left winner",error) &&
            writeFileAtomic((batchTarget/"目录"/"二进制").u8string(),"right version",error),error.c_str());
        frame.setSyncMode(DirectorySyncMode::TwoWay); frame.prepareSync(true);
        while (frame.syncBusy() && std::chrono::steady_clock::now() < until) { wxYield(); frame.poll(); wxMilliSleep(2); }
        require(frame.syncPlan().files.size() == 1 && frame.syncPlan().files[0].choice == DirectorySyncChoice::Conflict,
            "two-way UI uses persisted baseline and exposes both-side conflict");
        frame.applySync();
        require(!frame.syncBusy(),"unresolved UI conflict cannot start publication");
        frame.resolveSync(0,DirectorySyncChoice::Left); frame.applySync();
        while (frame.syncBusy() && std::chrono::steady_clock::now() < until) { wxYield(); frame.poll(); wxMilliSleep(2); }
        require(readFileBounded((batchTarget/"目录"/"二进制").u8string(),1024,copied,error) && copied == "left winner",
            "UI conflict resolution chooses the reviewed winner");
    }
    wxYieldIfNeeded();
    {
        DirectoryComparisonFrame frame(nullptr,batchSource.u8string(),batchTarget.u8string(),{},temp.u8string());
        const auto until = std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while (!frame.comparisonComplete() && std::chrono::steady_clock::now() < until) { wxYield(); frame.poll(); wxMilliSleep(2); }
        frame.rollbackSync();
        while (frame.syncBusy() && std::chrono::steady_clock::now() < until) { wxYield(); frame.poll(); wxMilliSleep(2); }
        require(readFileBounded((batchTarget/"目录"/"二进制").u8string(),1024,copied,error) && copied == "right version",
            "reopened directory UI discovers durable transaction and restores pre-conflict contents");
        frame.setSyncMode(DirectorySyncMode::Mirror); frame.prepareSync(false);
        while (frame.syncBusy() && std::chrono::steady_clock::now() < until) { wxYield(); frame.poll(); wxMilliSleep(2); }
        require(frame.syncPlan().files.size() == 1 && frame.syncPlan().files[0].choice == DirectorySyncChoice::Right &&
            directorySyncDescription(frame.syncPlan().files[0]).find("右 → 左") == 0,"reverse preview labels retain visual side identity");
        frame.applySync();
        while (frame.syncBusy() && std::chrono::steady_clock::now() < until) { wxYield(); frame.poll(); wxMilliSleep(2); }
        require(readFileBounded((batchSource/"目录"/"二进制").u8string(),1024,copied,error) && copied == "right version",
            "reverse mirror updates the visual left directory");
    }
    {
        std::ofstream out(batchSource/"large",std::ios::binary); const std::string block(65536,'x');
        for (size_t i = 0;i < 144;++i) out.write(block.data(),block.size()); out.close();
        require(prepareDirectorySync(batchSource.u8string(),batchTarget.u8string(),{"large"},plan,syncProgress,error),error.c_str());
        DirectorySyncJob job(plan);
        const auto until = std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while (!job.done() && job.progress.bytes <= 9*1024*1024+65536 && std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        job.cancel();
        while (!job.done() && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        require(job.done() && !job.result().error.empty() && job.result().completed.empty() &&
            !std::filesystem::exists(batchTarget/"large"),"cancel during streaming copy leaves new file unpublished");
    }
#ifndef _WIN32
    std::filesystem::create_symlink(leftDir/"same",rightDir/"link");
    require(!readCompareFile((rightDir/"link").u8string(),file,error),"file comparison refuses symlink");
    std::filesystem::create_symlink(batchSource/"目录",batchTarget/"linked");
    require(!prepareDirectorySync(batchSource.u8string(),batchTarget.u8string(),{"linked/file"},plan,syncProgress,error),
        "sync preview rejects target symlink parents");
#endif
}
