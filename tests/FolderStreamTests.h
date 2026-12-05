#pragma once
#include "FolderSearch.h"
#include "SearchOptions.h"
inline void runFolderStreamTests(const fs::path &root) {
    const auto source = root/"stream-source.txt",cache = root/"stream-cache";
    std::string error;
    DiskDocument::Progress progress;
    {
        const auto path = root/"paged-draft.txt";
        write(path,"saved cat tail");
        auto original = DiskDocument::open(path.u8string(),cache.u8string(),progress,error);
        require(original && original->replace(0,5,"draft",error),error);
        FolderSnapshot snapshot; snapshot.path = path.u8string(); snapshot.diskVersion = original->version();
        snapshot.disk = original->snapshot(error);
        require(snapshot.disk != nullptr,error);
        FolderRequest request; request.root = root.u8string(); request.include = "paged-draft.txt";
        request.query.find = "draft"; request.query.replace = "updated"; request.replacement = true;
        request.query.cancelled = request.cancelled = false;
        std::atomic<bool> cancel{false};
        const auto report = searchFolder(request,{snapshot},cancel);
        require(report.error.empty() && report.hits.size() == 1 && report.replacements.size() == 1 &&
            report.hits[0].diskVersion == snapshot.diskVersion &&
            report.replacements[0].diskVersion == original->version(),"folder preview uses unsaved paged snapshot with version");
        auto prepared = original->prepareAdoption(*report.replacements[0].spool->document,progress,error);
        require(prepared && original->adopt(*prepared,error),error);
        std::string raw;
        require(original->read(0,original->size(),raw,error) && raw == "updated cat tail","adopted preview keeps unsaved result in editor");
        require(readFile(path) == "saved cat tail","paged folder apply leaves source file unchanged");
        require(original->undo(error) && original->read(0,original->size(),raw,error) && raw == "draft cat tail",
            "folder replacement is one undo step restoring prior unsaved draft");
        require(original->redo(error) && original->read(0,original->size(),raw,error) && raw == "updated cat tail",
            "folder replacement redo restores full output");
        require(original->replace(0,7,"later",error),error);
        original->discard(); original.reset();
        require(snapshot.disk->read(0,snapshot.disk->size(),raw,error) && raw == "draft cat tail",
            "fixed snapshot survives append edits, rewrite, undo and source close");
        const auto again = searchFolder(request,{snapshot},cancel);
        require(again.error.empty() && again.hits.size() == 1,"captured draft searchable after source closes");
        require(replaceFolderFiles(again.replacements,cancel).failed == 1,
            "paged snapshot cannot accidentally publish to a closed source file");
    }
    const std::string text = "猫12\r\nStraße SS 中😀 word_word !! !\n"+std::string(65520,'x')+
        "\nBEGIN猫42😀END\r\ncat scatter CAT\n";
    for (const auto &encoding : {"UTF-8","UTF-16 BE","UTF-32 LE","GB18030"}) {
        std::string raw; require(TextEncoding::encode(text,encoding,raw,error),error); write(source,raw);
        auto document = DiskDocument::open(source.u8string(),cache.u8string(),progress,error);
        require(document && !document->binary(),"BOM text including UTF32 is detected as text");
        require(document && document->reinterpretEncoding(encoding,progress,error),error);
        for (const bool unicode : {false,true}) {
            for (const auto &pattern : {"(?<name>猫)(\\d+)","(?<=BEGIN)猫42😀(?=END)","\\A|\\z","(?=\\n)","cat|$","猫12|(?=\\r)","\\p{Han}+"}) {
                FindRequest query; query.find = pattern; query.regex = true; query.unicode = unicode;
                if (!unicode && query.find == "\\p{Han}+") query.find = "\\p{L}{1,3}(?=42)";
                query.replace = "[$0]";
                if (query.find == "(?<name>猫)(\\d+)") query.replace = "$+{name}:\\2";
                std::vector<TextMatch> expected;
                const bool referenceOk = scanSearchText(query,text,expected,error);
                require(referenceOk,std::string(encoding)+"/"+query.find+"/"+std::to_string(unicode)+": "+error);
                size_t index = 0;
                require(document->scanSearch(query,true,[&](const auto &range,const auto &replacement) {
                    require(index < expected.size(),"disk enumeration has no extra matches");
                    std::string a,b;
                    require(TextEncoding::encode(text.substr(0,expected[index].start),encoding,a,error) &&
                        TextEncoding::encode(text.substr(0,expected[index].end),encoding,b,error),error);
                    require(range.begin == a.size() && range.end == b.size() && replacement == expected[index].replacement,
                        std::string("disk query matches normal engine ranges/format: ")+encoding+"/"+pattern);
                    ++index; return true;
                },progress,error),error);
                require(index == expected.size(),"disk and normal engines enumerate same count");
                DiskDocument::SearchOptions options;
                options.regex = true; options.unicode = unicode;
                DiskDocument::SearchResult result;
                require(document->searchText(query.find,options,0,result,progress,error,true) &&
                    result.count == expected.size(),"paged search uses same engine enumeration as normal editor");
                std::string expectedText; size_t copied = 0;
                for (const auto &hit : expected) {
                    expectedText.append(text,copied,hit.start-copied); expectedText += hit.replacement; copied = hit.end;
                }
                expectedText.append(text,copied,std::string::npos);
                uint64_t replaced = 0; std::string expectedBytes;
                require(TextEncoding::encode(expectedText,encoding,expectedBytes,error),error);
                require(document->replaceText(query.find,query.replace,options,replaced,progress,error) &&
                    replaced == expected.size() && all(*document) == expectedBytes,
                    std::string("paged replacement preserves ordinary captures and formatting: ")+encoding+"/"+pattern);
                if (replaced) require(document->undo(error) && all(*document) == raw,"paged oracle replacement has one exact undo");
            }
        }
        for (const auto &pattern : {"STRASSE","ss","中😀","!","cat"}) {
            FindRequest query; query.find = pattern; query.wholeWord = true;
            std::vector<TextMatch> expected;
            require(scanSearchText(query,text,expected,error),error);
            size_t index = 0;
            require(document->scanSearch(query,false,[&](const auto &range,const auto &) {
                require(index < expected.size(),"literal disk enumeration has no extra matches");
                std::string a,b;
                require(TextEncoding::encode(text.substr(0,expected[index].start),encoding,a,error) &&
                    TextEncoding::encode(text.substr(0,expected[index].end),encoding,b,error),error);
                require(range.begin == a.size() && range.end == b.size(),"stream literal folding and word boundaries");
                ++index; return true;
            },progress,error),error);
            require(index == expected.size(),"stream literal count matches editor");
        }
        FindRequest expanded; expanded.find = "\\A"; expanded.regex = true; expanded.replace = "$'";
        require(!document->scanSearch(expanded,true,[](const auto &,const auto &) { return true; },progress,error,32) &&
            error.find("预算") != std::string::npos,"replacement suffix expansion is bounded before allocating whole file");
        expanded.find = "猫";
        std::atomic<bool> cancelled{true}; progress.cancel.external = &cancelled;
        require(!document->scanSearch(expanded,false,[](const auto &,const auto &) { return true; },progress,error),
            "cached spool checks external cancellation");
        progress.cancel.external = nullptr;
        document->discard(); document.reset();
        require(fs::is_empty(cache),"search spool and private snapshot directory cleaned");
    }
    const auto directory = root/"large-folder";
    fs::create_directories(directory);
    const auto path = directory/"large.txt";
    std::string large(17*1024*1024,'x');
    large.replace(65532,8,"BEGIN猫"); large += "\r\n猫42 END";
    write(path,large);
    FolderRequest query; query.root = directory.u8string(); query.query.find = "猫"; query.query.replace = "狗";
    query.replacement = true; query.cancelled = query.query.cancelled = false;
    std::atomic<bool> cancel{false};
    auto report = searchFolder(query,{},cancel);
    require(report.error.empty() && !report.limited && report.hits.size() == 2 && report.replacements.size() == 1,report.error);
    require(report.hits[0].rawOffsets && report.hits[1].line == 2 && report.hits[1].column == 1,
        "large results preserve source bytes and global lines");
    require(report.replacements[0].before.empty() && report.replacements[0].after.empty() && report.replacements[0].spool,
        "large preview retains no whole-file strings");
    auto modified = large; modified[0] = 'z'; const auto time = fs::last_write_time(path);
    write(path,modified); fs::last_write_time(path,time);
    auto applied = replaceFolderFiles(report.replacements,cancel);
    require(applied.failed == 1 && readFile(path) == modified,"stream apply rejects same-size same-time source changes");
    write(path,large);
    applied = replaceFolderFiles(report.replacements,cancel);
    std::string expected = large;
    for (size_t i = 0;(i = expected.find("猫",i)) != std::string::npos;i += 3) expected.replace(i,3,"狗");
    require(applied.applied == 1 && readFile(path) == expected,"stream preview publishes entire large file with exact bytes");
    query.maxFileBytes = 8*1024*1024;
    report = searchFolder(query,{},cancel);
    require(report.limited && !report.limitReason.empty() && report.replacements.empty(),"explicit input budget reports incompleteness");
    query.maxFileBytes = 0; query.query.find = "狗"; query.maxResults = 1;
    report = searchFolder(query,{},cancel);
    require(report.limited && report.hits.size() == 1 && report.replacements.empty() && !report.hits[0].replaceable,
        "partial result previews cannot be applied");
    query.maxResults = 100000; query.maxPreviewBytes = 1024; query.query.replace = "猫";
    report = searchFolder(query,{},cancel);
    require(report.limited && report.replacements.empty(),"disk preview budget is independent from source size");
}
