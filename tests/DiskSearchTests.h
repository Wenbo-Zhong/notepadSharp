#pragma once
inline void runDiskSearchTests(const std::filesystem::path &root) {
    DiskDocument::Progress progress;
    std::string error,raw;
    const std::string input = "one cat scatter CAT\r\n中😀 word_word\n"+std::string(66000,'x')+"BEGIN中😀END\ncat\n";
    write(root/"search-text",input);
    auto doc = DiskDocument::open((root/"search-text").u8string(),(root/"search-cache").u8string(),progress,error);
    require(!!doc,error);
    DiskDocument::SearchOptions options;
    DiskDocument::SearchResult result;
    require(doc->searchText("cat",options,0,result,progress,error) && result.found && result.match.begin == 4 && result.match.end == 7,
        "full text search returns raw-byte range");
    options.wholeWord = true;
    require(doc->searchText("cat",options,7,result,progress,error) && result.match.begin == 16,
        "case-insensitive whole-word search skips embedded word");
    options.backwards = true; options.wrap = false;
    require(doc->searchText("cat",options,15,result,progress,error) && result.match.begin == 4,
        "backward whole-word search finds closest prior result");
    options.wrap = true;
    require(doc->searchText("cat",options,0,result,progress,error) && result.wrapped &&
        result.match.begin == input.rfind("cat"),"backward search wraps to final match");
    options.backwards = false;
    require(doc->searchText("cat",options,doc->size(),result,progress,error) && result.wrapped && result.match.begin == 4,
        "forward search wraps to first match");
    require(doc->searchText("cat",options,0,result,progress,error,true,0) && result.count == 3 && result.matches.empty(),
        "whole-file count does not retain per-match memory");
    require(doc->searchText("cat",options,0,result,progress,error,true,2) && result.limited && result.matches.size() == 2,
        "find-all reports truncated result budget");
    options.wholeWord = false; options.regex = true;
    require(doc->searchText("(?<=BEGIN)中😀(?=END)",options,0,result,progress,error) &&
        result.match.begin == input.find("BEGIN")+5 && result.match.end-result.match.begin == 7,
        "disk regex lookbehind crosses chunks and maps Unicode to original bytes");
    require(doc->searchText("\\A|\\z",options,0,result,progress,error,true) && result.count == 2 &&
        result.matches[0].begin == 0 && result.matches[1].begin == input.size(),"file anchors and zero-width positions");
    const auto cr = input.find('\r');
    require(doc->searchText("(?=\\n)",options,0,result,progress,error,true) &&
        std::none_of(result.matches.begin(),result.matches.end(),[&](auto m) { return m.begin == cr+1; }),
        "zero-width results never split CRLF");
    uint64_t zeroReplacements = 0;
    require(doc->replaceText("(?=\\n)","!",options,zeroReplacements,progress,error) &&
        zeroReplacements == result.count && all(*doc).find("CAT\r\n") != std::string::npos,
        "replacement uses the same zero-width CRLF boundaries as counting");
    require(doc->undo(error),"undo boundary replacement");
    options.skipBegin = 0;
    require(doc->searchText("\\A",options,0,result,progress,error) && !result.found,
        "skip previous zero-width hit prevents wrap rediscovery");
    options.skipBegin = UINT64_MAX;
    require(!doc->searchText("(",options,0,result,progress,error) && !result.found && !error.empty(),
        "invalid regex does not publish results");
    progress.cancel = true;
    require(!doc->searchText("cat",options,0,result,progress,error) && !result.found,"cached searches honor cancellation");
    progress.cancel = false;
    options = {}; options.matchCase = true;
    require(doc->replace(4,3,"dog",error) && doc->searchText("cat",options,0,result,progress,error) &&
        result.match.begin == 9,"piece edit invalidates decoded search cache");
    require(doc->undo(error) && doc->searchText("cat",options,0,result,progress,error) && result.match.begin == 4,
        "undo invalidates search cache");
    doc->discard(); doc.reset();

    write(root/"search-range","aba cat outside cat ababa cat");
    doc = DiskDocument::open((root/"search-range").u8string(),(root/"search-cache").u8string(),progress,error);
    for (bool unicode : {false,true}) {
        options = {}; options.regex = true; options.unicode = unicode;
        options.rangeBegin = 4; options.rangeEnd = 19;
        require(doc->searchText("cat",options,0,result,progress,error,true) && result.count == 2,
            "selection count excludes occurrences outside the raw range");
        options.backwards = true;
        require(doc->searchText("cat",options,4,result,progress,error) && result.match.begin == 4,
            "selection backward search keeps included boundary");
        options.skipBegin = 4;
        require(doc->searchText("cat",options,4,result,progress,error) && result.wrapped && result.match.begin == 16,
            "selection backward wrap stays inside selected bytes");
        uint64_t count = 0;
        require(doc->replaceText("(?<= )cat","dog",options,count,progress,error) && count == 2 &&
            all(*doc) == "aba dog outside dog ababa cat","range rewrite retains outside context and leaves outside bytes intact");
        require(doc->undo(error),"undo selection-only rewrite");
    }
    doc->discard(); doc.reset();

    write(root/"search-overlap","ababa");
    doc = DiskDocument::open((root/"search-overlap").u8string(),(root/"search-cache").u8string(),progress,error);
    options = {}; options.backwards = true; options.regex = true; options.wrap = false;
    for (const bool unicode : {false,true}) {
        options.unicode = unicode;
        require(doc && doc->searchText("aba",options,4,result,progress,error) && result.match.begin == 2,
            "both engines include overlapping candidates in backward search");
        options.backwards = false;
        require(doc->searchText("aba",options,1,result,progress,error) && result.match.begin == 2,
            "forward search starts at requested offset while preserving full subject context");
        options.backwards = true;
    }
    uint64_t replacements = 0;
    auto only = result.match;
    require(doc->replaceText("(a)(ba)","$2$1",options,replacements,progress,error,&only) &&
        replacements == 1 && all(*doc) == "abbaa","single regex replacement honors exact whole-file match and captures");
    require(doc->undo(error) && all(*doc) == "ababa","single search replacement is undoable");
    options = {};
    require(doc->replaceText("aba","$1\\n",options,replacements,progress,error) && replacements == 1 &&
        all(*doc) == "$1\\nba","literal replacement preserves dollar signs and backslashes");
    doc->discard(); doc.reset();

    const std::string text = "甲\r\nStraße 中😀\n\357\273\277末尾";
    for (const auto &encoding : {"UTF-16 LE","UTF-16 BE","UTF-32 LE","GB18030","UTF-8 BOM"}) {
        require(TextEncoding::encode(text,encoding,raw,error),error);
        write(root/"search-encoded",raw);
        doc = DiskDocument::open((root/"search-encoded").u8string(),(root/"search-cache").u8string(),progress,error);
        require(doc && doc->reinterpretEncoding(encoding,progress,error),error);
        options = {};
        std::string prefix,needle;
        require(TextEncoding::encode("甲\r\nStraße ",encoding,prefix,error) &&
            encodeDiskFragment("中😀",encoding,needle,error),error);
        require(doc->searchText("中😀",options,0,result,progress,error) &&
            result.match.begin == prefix.size() && result.match.end == prefix.size()+needle.size(),
            "UTF16 UTF32 GB18030 search positions map to encoded bytes including BOM");
        require(doc->searchText("STRASSE",options,0,result,progress,error) && result.found,
            "case-insensitive literal search supports Unicode full folding");
        require(doc->searchText("中😀",options,prefix.size()+1,result,progress,error) && result.wrapped,
            "unaligned start rounds forward before matching and wraps safely");
        const auto original = raw;
        require(doc->convertEncoding("UTF-8",progress,error) && doc->encoding() == "UTF-8" &&
            doc->contentStart() == 0 && all(*doc) == text,"streaming conversion changes bytes and encoding together");
        require(doc->undo(error) && all(*doc) == original && doc->encoding() == encoding,
            "conversion undo restores source BOM encoding and bytes");
        require(doc->redo(error) && all(*doc) == text && doc->encoding() == "UTF-8",
            "conversion redo restores target encoding and bytes");
        require(doc->convertEncoding("UTF-16 BE",progress,error),error);
        require(TextEncoding::encode(text,"UTF-16 BE",raw,error) && all(*doc) == raw,
            "conversion writes one leading BOM and preserves embedded BOM");
        const auto manifest = doc->manifest(); doc.reset();
        doc = DiskDocument::recover(manifest,error);
        require(doc && doc->encoding() == "UTF-16 BE" && doc->contentStart() == 2 && all(*doc) == raw,
            "converted encoding and bytes survive crash recovery");
        require(doc->searchText("中😀",options,0,result,progress,error) && result.found,
            "recovered converted file can build correct search cache");
        require(doc->replaceText("中😀","中文",options,replacements,progress,error,&result.match) && replacements == 1,
            "single match replacement works on original UTF16 raw offsets");
        require(doc->undo(error),"undo encoded one-match replacement");
        const auto before = all(*doc);
        require(!doc->convertEncoding("Latin-1",progress,error) && all(*doc) == before &&
            doc->encoding() == "UTF-16 BE","unrepresentable conversion preserves draft and encoding");
        progress.cancel = true;
        require(!doc->convertEncoding("UTF-8",progress,error) && all(*doc) == before &&
            doc->encoding() == "UTF-16 BE","cancelled conversion publishes neither bytes nor metadata");
        progress.cancel = false;
        doc->discard(); doc.reset();
    }
    const auto bigText = std::string(9*1024*1024,'a')+"中😀";
    write(root/"convert-large",bigText);
    doc = DiskDocument::open((root/"convert-large").u8string(),(root/"search-cache").u8string(),progress,error);
    require(doc && doc->convertEncoding("UTF-16 LE",progress,error),error);
    require(TextEncoding::encode(bigText,"UTF-16 LE",raw,error) && all(*doc) == raw &&
        doc->save((root/"converted-output").u8string(),progress,error) && readFile(root/"converted-output") == raw,
        "conversion beyond ordinary tool limit saves exact full-file bytes");
    doc->discard();
}
