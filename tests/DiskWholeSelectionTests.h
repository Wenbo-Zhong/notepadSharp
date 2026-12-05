#pragma once

inline void runDiskWholeSelectionTests(const std::filesystem::path &root) {
    const std::string source = "a \t\r\n中文 \t\rb\nc \t";
    std::vector<uint64_t> positions{0};
    std::string error;
    require(TextEncoding::scan([&](uint64_t p,size_t n,std::string &out,std::string &) {
        out = source.substr(p,n); return true;
    },source.size(),0,"UTF-8",[&](uint32_t,uint64_t,uint64_t end) {
        positions.push_back(end); return true;
    },{},error),"whole selection fixture scans");
    std::vector<std::pair<intptr_t,intptr_t>> pairs;
    for (auto anchor : positions) for (auto caret : positions) pairs.emplace_back(anchor,caret);
    for (const auto *codec : {"UTF-8 BOM","UTF-16 LE","GB18030"}) {
        std::string bytes;
        require(TextEncoding::encode(source,codec,bytes,error),"whole selection fixture encodes");
        const auto path = root/(std::string("whole-selection-")+codec+".txt");
        { std::ofstream out(path,std::ios::binary); out.write(bytes.data(),bytes.size()); }
        DiskDocument::Progress progress;
        auto document = DiskDocument::open(path.u8string(),(root/"whole-selection-cache").u8string(),progress,error);
        require(document && document->reinterpretEncoding(codec,progress,error),"whole selection fixture opens");
        TestHost reference; reference.configPath = (root/"whole-selection-reference").u8string();
        App app(reference); reference.observer = &app; app.start();
        for (auto command : {CmdTrimTrailing,CmdEolCRLF,CmdEolLF,CmdEolCR}) {
            reference.text(source.c_str());
            reference.editors.back()->setSelectionRanges(pairs,pairs.size()/2);
            DiskSelections selection,result;
            selection.main = static_cast<size_t>(reference.sci(SCI_GETMAINSELECTION));
            const auto raw = [&](uint64_t p) {
                std::string encoded;
                require(encodeDiskFragment(source.substr(0,p),codec,encoded,error),"whole selection endpoint encodes");
                return document->contentStart()+encoded.size();
            };
            for (intptr_t i = 0;i < reference.sci(SCI_GETSELECTIONS);++i)
                selection.ranges.push_back({raw(reference.sci(SCI_GETSELECTIONNANCHOR,i)),
                                           raw(reference.sci(SCI_GETSELECTIONNCARET,i))});
            const auto version = document->version();
            DiskTransformRequest request; request.command = command;
            require(transformDiskSelections(*document,selection,request,result,progress,error),error.c_str());
            app.onCommand(command);
            std::string encoded,text; size_t used = 0;
            require(document->read(document->contentStart(),document->size()-document->contentStart(),encoded,error) &&
                TextEncoding::decodeAvailable(encoded,codec,text,used,error) && text == reference.text(),
                "whole conversion bytes match native including mixed EOL");
            require(result.main == selection.main && result.ranges.size() == pairs.size(),"whole conversion retains native selection vector");
            const auto utf8 = [&](uint64_t p) {
                std::string decoded; size_t used = 0;
                require(TextEncoding::decodeAvailable(encoded.substr(0,p-document->contentStart()),codec,decoded,used,error),
                    "whole conversion result endpoint decodes");
                return static_cast<intptr_t>(decoded.size());
            };
            for (size_t i = 0;i < result.ranges.size();++i) {
                const auto a = utf8(result.ranges[i].anchor),c = utf8(result.ranges[i].caret);
                if (a != reference.sci(SCI_GETSELECTIONNANCHOR,i) || c != reference.sci(SCI_GETSELECTIONNCARET,i))
                    std::cerr << "whole mapping " << codec << " command " << command << " input " << pairs[i].first << ','
                        << pairs[i].second << " actual " << a << ',' << c << " expected "
                        << reference.sci(SCI_GETSELECTIONNANCHOR,i) << ',' << reference.sci(SCI_GETSELECTIONNCARET,i) << std::endl;
                require(a == reference.sci(SCI_GETSELECTIONNANCHOR,i) && c == reference.sci(SCI_GETSELECTIONNCARET,i),
                    "whole conversion all forward/backward/empty CRLF internal endpoints match native");
            }
            if (version != document->version()) require(document->undo(error),"whole conversion has one undo");
        }
        document->discard();
    }
    const auto path = root/"whole-selection-dense.txt";
    { std::ofstream out(path,std::ios::binary); out << std::string(2*1024*1024,'x') << " \t\r\n"; }
    DiskDocument::Progress progress;
    auto document = DiskDocument::open(path.u8string(),(root/"whole-selection-dense-cache").u8string(),progress,error);
    require(document != nullptr,"dense whole mapping opens");
    DiskSelections selection,result; selection.main = 9999;
    for (uint64_t i = 0;i < 10000;++i) selection.ranges.push_back({i*200,i*200+1});
    DiskTransformRequest request; request.command = CmdTrimTrailing;
    const auto started = std::chrono::steady_clock::now();
    require(transformDiskSelections(*document,selection,request,result,progress,error) && document->size() == 2*1024*1024+2 &&
        result.main == selection.main && result.ranges.size() == selection.ranges.size(),"dense whole mapping scans one physical line");
    for (size_t i = 0;i < result.ranges.size();++i)
        require(result.ranges[i].anchor == selection.ranges[i].anchor && result.ranges[i].caret == selection.ranges[i].caret,
            "dense whole trim preserves every body endpoint");
    std::cerr << "[whole-selection-density] " <<
        std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count() << " seconds" << std::endl;
    require(document->undo(error),"dense whole conversion has one undo");
    document->discard();
}
