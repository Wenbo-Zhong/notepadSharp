#pragma once

inline void runDiskLineCacheTests(const fs::path &root) {
    std::string text;
    std::vector<size_t> starts;
    for (int n = 0;n < 1100;++n) {
        starts.push_back(text.size());
        if (n%4) text += n%2 ? "中😀 x" : "\t";
        text += n%3 == 0 ? "\r\n" : n%3 == 1 ? "\n" : "\r";
    }
    starts.push_back(text.size());
    for (const auto &encoding : {"UTF-8","UTF-16 LE","UTF-32 BE","GB18030"}) {
        std::string bytes,error; DiskDocument::Progress progress;
        require(TextEncoding::encode(text,encoding,bytes,error),error);
        const auto path = root/"line-cache.txt"; write(path,bytes);
        auto doc = DiskDocument::open(path.u8string(),(root/"line-cache").u8string(),progress,error);
        require(doc && doc->reinterpretEncoding(encoding,progress,error),error);
        for (int pass = 0;pass < 3;++pass) for (size_t n = 0;n < starts.size();++n) {
            const auto index = pass == 0 ? n : pass == 1 ? starts.size()-1-n : n*761%starts.size();
            std::string prefix;
            require(TextEncoding::encode(text.substr(0,starts[index]),encoding,prefix,error),error);
            DiskDocument::Location at;
            require(doc->linePosition(index+1,1,at,progress,error) && at.byte == prefix.size() &&
                at.line == index+1 && at.column == 1,"cached line start matches independent encoded prefix");
        }
        progress.cancel = true; DiskDocument::Location unchanged; unchanged.byte = 123;
        require(!doc->linePosition(1,1,unchanged,progress,error) && unchanged.byte == 123,"cached query still honours cancellation");
        progress.cancel = false;
        std::string insertion; require(encodeDiskFragment("new\n",encoding,insertion,error),error);
        require(doc->replace(doc->contentStart(),0,insertion,error),error);
        DiskDocument::Location at;
        require(doc->linePosition(2,1,at,progress,error) && at.byte == doc->contentStart()+insertion.size(),
            "edit invalidates cached starts before index rebuild");
        require(doc->undo(error) && doc->linePosition(2,1,at,progress,error),error);
        std::string prefix; require(TextEncoding::encode(text.substr(0,starts[1]),encoding,prefix,error) &&
            at.byte == prefix.size(),"undo invalidates cached starts");
        doc->discard();
    }
}
