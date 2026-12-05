#pragma once
inline void runRecoveryTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    auto write = [](const fs::path &path,const std::string &bytes,bool append = false) {
        std::ofstream out(path,std::ios::binary | (append ? std::ios::app : std::ios::trunc));
        out.write(bytes.data(),bytes.size()); require(static_cast<bool>(out),"write recovery fixture");
    };
    auto read = [](const fs::path &path) {
        std::ifstream in(path,std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)),{});
    };
    {
        const auto directory = temp/"version-store";
        VersionHistory store(directory.u8string());
        HistoryPolicy policy{2,30,64};
        std::string error, bytes;
        require(store.capture("中文.txt","key","UTF-8","one",false,policy,error),"capture old version");
        require(store.capture("中文.txt","key","UTF-8","one",false,policy,error) && store.list().size()==1,
                "duplicate content has only one version");
        require(store.capture("中文.txt","key","UTF-8","two",false,policy,error) &&
                store.capture("中文.txt","key","UTF-8","three",false,policy,error),"capture multiple versions");
        require(store.list().size()==2,"retention limits per-document backup count");
        const auto newest = store.list().front();
        VersionHistory restarted(directory.u8string());
        HistoryEntry entry;
        require(restarted.read(newest.id,entry,bytes,error) && bytes=="three" && entry.source=="中文.txt",
                "history persists content and metadata across restart");
        require(store.capture("未命名","key","UTF-8",std::string("draft\0tail",10),true,policy,error) &&
                store.list().size()==3,"recovery versions are separate from backup retention");
        require(!store.read("../escape",entry,bytes,error) && !store.remove("../escape",error),
                "history IDs cannot escape version directory");
        const auto broken = store.list().front().id;
        write(directory/(broken+".nsv"),"NotepadSharpVersion1\n100 0 999 \"x\" \"key\" \"UTF-8\"\nshort");
        require(!store.read(broken,entry,bytes,error),"truncated history payload is rejected");
        write(directory/"1.nsv","NotepadSharpVersion1\n1 0 3 \"expired\" \"expired\" \"UTF-8\"\nold");
        require(store.prune(policy,error) && !fs::exists(directory/"1.nsv"),"retention removes expired versions");
        require(store.remove(newest.id,error),"delete managed history version");
    }
    {
        const auto source = temp/"backup-modes.txt";
        write(source,"original");
        TestHost host; host.configPath = (temp/"backup-modes-state").u8string();
        App app(host); host.observer = &app; app.start(); app.openPath(source.u8string());
        host.text("simple"); app.onCommand(CmdSave);
        require(read(fs::u8path(source.u8string()+".bak")) == "original",
            "simple backup uses original filename.bak and preserves exact previous bytes");
        auto settings = app.settings(); settings.backupMode = 2;
        require(app.setSettings(settings),"enable timestamp backups");
        host.text("timestamp"); app.onCommand(CmdSave);
        bool timestamp = false;
        for (const auto &file : fs::directory_iterator(temp/"nppBackup")) {
            const auto name = file.path().filename().u8string();
            if (name.rfind("backup-modes.txt.",0) == 0 && file.path().extension() == ".bak" &&
                read(file.path()) == "simple") timestamp = true;
        }
        require(timestamp,"verbose backup uses nppBackup and timestamp filename");
        settings.backupUseDirectory = true; settings.backupDirectory = (temp/"custom-backups").u8string();
        require(app.setSettings(settings),"choose a custom backup directory");
        host.text("custom"); app.onCommand(CmdSave);
        bool custom = false;
        for (const auto &file : fs::directory_iterator(temp/"custom-backups"))
            custom |= read(file.path()) == "timestamp";
        require(custom,"custom directory receives exact previous content");
        EditorSettings restored;
        require(loadSettings((fs::u8path(host.configPath)/"settings.nsp").u8string(),restored) &&
            restored.backupMode == 2 && restored.backupUseDirectory && restored.backupDirectory == settings.backupDirectory,
            "backup mode and directory persist across restart");
    }
    {
        const auto state = temp/"recovery-history-app";
        const auto source = temp/"backup-中文.txt";
        std::string original, error;
        require(TextEncoding::encode("原始\r\n","UTF-16 LE",original,error),"encode backup fixture");
        write(source,original);
        std::string backupId, draftId;
        {
            TestHost h; h.configPath=state.u8string();
            App a(h); h.observer=&a; a.start(); a.openPath(source.u8string());
            h.text("新版\r\n"); a.onCommand(CmdSave);
            auto entries = a.historyEntries();
            const auto found = std::find_if(entries.begin(),entries.end(),[](const auto &e){return !e.recovery;});
            require(found!=entries.end() && found->encoding=="UTF-16 LE","save captures original encoded file");
            backupId=found->id;
            std::string text;
            require(a.historyText(backupId,text,error) && text=="原始\r\n","backup preview decodes original encoding");
            a.onCommand(CmdNew);
            const std::string draft = std::string("\xef\xbb\xbf草稿\0尾",13);
            h.sci(SCI_ADDTEXT,draft.size(),reinterpret_cast<intptr_t>(draft.data()));
            a.checkpoint(); const auto count=a.historyEntries().size(); a.checkpoint();
            require(a.historyEntries().size()==count,"unchanged checkpoint does not duplicate draft");
            for (const auto &e:a.historyEntries()) if (e.recovery) {
                require(a.historyText(e.id,text,error),"read recovery draft");
                if (text==draft) draftId=e.id;
            }
            require(!draftId.empty(),"recovery preserves leading BOM scalar and embedded NUL");
            auto settings=a.settings(); settings.historyVersions=3; settings.historyDays=7; settings.historyMiB=64;
            require(a.setSettings(settings),"history retention settings accepted");
            HistoryDialog dialog(h.parent,a);
            require(dialog.list()->GetItemCount()==static_cast<long>(a.historyEntries().size()),
                    "actual history dialog displays persistent versions");
            wxListEvent selected(wxEVT_LIST_ITEM_SELECTED,dialog.list()->GetId());
            dialog.list()->GetEventHandler()->ProcessEvent(selected);
            require(!dialog.preview()->GetValue().empty(),"actual history dialog renders version preview");
            require(a.restoreVersion(backupId) && h.text()=="原始\r\n" &&
                    a.documents().back().path.empty() && a.documents().back().modified,
                    "restore backup opens modified unsaved copy");
            std::string changed;
            require(TextEncoding::encode("新版\r\n","UTF-16 LE",changed,error) && read(source)==changed,
                    "restoring history never overwrites source");
            require(a.onCloseRequested(),"close recovery fixture saves configuration");
        }
        {
            TestHost h; h.configPath=state.u8string();
            App a(h); h.observer=&a; a.start();
            require(a.settings().historyVersions==3 && a.settings().historyDays==7 &&
                    a.settings().historyMiB==64,"history settings survive restart");
            require(a.restoreVersion(draftId) && h.text()==std::string("\xef\xbb\xbf草稿\0尾",13),
                    "draft restore survives clean restart");
            require(a.deleteVersion(backupId),"history manager deletion persists");
            std::string text;
            require(!a.historyText(backupId,text,error),"deleted backup no longer loads");
        }
    }
    {
        const auto source=temp/"same-metadata-save.txt";
        write(source,"first");
        TestHost h; App a(h); h.observer=&a; a.start(); a.openPath(source.u8string());
        const auto time=fs::last_write_time(source);
        write(source,"other"); fs::last_write_time(source,time);
        h.text("draft"); a.onCommand(CmdSave);
        require(h.overwriteQuestions==1 && read(source)=="other",
                "normal save protects same-size same-timestamp external rewrite");
        h.overwriteExternal=true; a.onCommand(CmdSave);
        require(read(source)=="draft","confirmed same-metadata overwrite uses atomic writer");
    }
    {
        // Every encoding is decoded one byte at a time, using its own independent converter state.
        for (const auto &encoding:TextEncoding::choices()) {
            std::string bytes,error;
            const std::string sample = encoding.find("UTF-")==0 ? "中🙂é\n" :
                (encoding=="GB18030" || encoding=="GBK" || encoding=="Big5") ? "中文\n" :
                (encoding=="Shift_JIS" || encoding=="EUC-JP") ? "日本\n" :
                encoding=="EUC-KR" ? "한국\n" : "ASCII\n";
            require(TextEncoding::encode(sample,encoding,bytes,error),"encode incremental fixture");
            const auto path=temp/("follow-"+encoding+".txt");
            write(path,bytes);
            FileFollower follower; require(follower.start(path.u8string(),encoding,error),"start encoded file follower");
            std::string addition;
            require(TextEncoding::encode(sample,encoding,addition,error),"encode appended fixture");
            if (encoding=="UTF-8 BOM") addition.erase(0,3);
            else if (encoding=="UTF-16 LE" || encoding=="UTF-16 BE") addition.erase(0,2);
            else if (encoding=="UTF-32 LE" || encoding=="UTF-32 BE") addition.erase(0,4);
            std::string combined;
            for (char byte:addition) {
                write(path,std::string(1,byte),true);
                auto update=follower.poll();
                require(update.error.empty() && !update.reset && update.bytesRead==1,
                        "append reads only added byte and retains partial encoded character");
                combined+=update.text;
            }
            require(combined==sample,"incremental encoded append matches full text");
            require(follower.poll().bytesRead==0,"unchanged follow does not reload file");
        }
    }
    {
        const auto path=temp/"bounded-follow.txt"; std::string error;
        write(path,"start");
        FileFollower follower; require(follower.start(path.u8string(),"UTF-8",error),"start bounded follower");
        write(path,std::string(25000,'x'),true);
        std::string combined; size_t iterations=0;
        do {
            const auto update=follower.poll(1024); require(update.error.empty() && update.bytesRead<=1024,
                                                         "follow imposes read budget per tick");
            combined+=update.text; ++iterations;
            if (!update.pending) break;
        } while(iterations<30);
        require(combined==std::string(25000,'x') && iterations==25,"follow drains append across bounded ticks");
        write(path,"truncated");
        auto update=follower.poll(); require(update.reset && update.text=="truncated","truncation resets followed text");
        const auto old=temp/"bounded-follow.old"; fs::rename(path,old); write(path,"rotated\n");
        update=follower.poll(); require(update.reset && update.text=="rotated\n","file identity detects rotation");
        write(path,std::string("\xff",1),true); update=follower.poll();
        require(!update.error.empty() && update.text.empty(),"invalid appended encoding stops without replacement bytes");
    }
    {
        const auto path=temp/"rotating-encoding.txt"; std::string error;
        write(path,"original");
        FileFollower follower; require(follower.start(path.u8string(),"UTF-8",error),"start BOM rotation follower");
        write(path,std::string("\xff",1));
        auto update=follower.poll();
        require(update.reset && update.pending && update.text.empty(),"partial replacement BOM waits for later byte");
        write(path,std::string("\xfe",1),true); update=follower.poll();
        require(update.pending && update.text.empty(),"UTF-16 BOM waits to disambiguate UTF-32");
        std::string encoded;
        require(TextEncoding::encode("中🙂","UTF-16 LE",encoded,error),"encode rotating UTF-16 fixture");
        write(path,encoded.substr(2),true); update=follower.poll();
        require(update.encoding=="UTF-16 LE" && update.text=="中🙂" && !update.pending,
                "rotation recognizes new BOM after split writes");
        require(TextEncoding::encode("﻿尾","UTF-16 LE",encoded,error),"encode embedded BOM fixture");
        write(path,encoded.substr(2),true); update=follower.poll();
        require(update.text=="﻿尾","mid-stream U+FEFF remains a character");
    }
    {
        const auto path=temp/"follow-scroll.txt"; write(path,"one\ntwo\nthree\n");
        TestHost h; App a(h); h.observer=&a; a.start(); a.openPath(path.u8string()); a.onCommand(CmdMonitorFile);
        h.sci(SCI_GOTOPOS,0); write(path,"four\n",true); a.pollFiles();
        require(h.text()=="one\ntwo\nthree\nfour\n" && h.sci(SCI_GETCURRENTPOS)==0 && h.sci(SCI_GETMODIFY)==0 &&
                h.sci(SCI_GETREADONLY)==1,"monitor preserves reader position and shared read-only savepoint");
        h.sci(SCI_DOCUMENTEND); write(path,"five\n",true); a.pollFiles();
        require(h.sci(SCI_GETCURRENTPOS)==h.sci(SCI_GETLENGTH),"monitor follows EOF when reader stays at end");
        const auto previous=h.text(); write(path,std::string("\xff",1),true); a.pollFiles();
        require(!a.monitoring() && h.text()==previous && h.sci(SCI_GETREADONLY)==0 &&
                !h.lastAlert.empty(),"invalid live append preserves buffer and restores writable state");
    }
    {
        const auto path=temp/"partial-follow-stop.txt"; write(path,"saved");
        TestHost h; App a(h); h.observer=&a; a.start(); a.openPath(path.u8string()); a.onCommand(CmdMonitorFile);
        write(path,std::string("\xe4",1),true); a.pollFiles(); a.onCommand(CmdMonitorFile); a.onCommand(CmdSave);
        require(h.overwriteQuestions==1 && read(path)==std::string("saved\xe4",6),
                "stopping with incomplete appended character does not allow silent overwrite");
    }
}
