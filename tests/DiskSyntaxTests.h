#pragma once
#include "DiskSyntax.h"
#include <atomic>
#include <thread>

inline void runDiskSyntaxTests(const std::filesystem::path &temp) {
    TestHost host; App app(host); host.observer = &app; app.start();
    const auto path = (temp/"syntax.cpp").u8string(),cache = (temp/"syntax-cache").u8string();
    const auto build = [&](const std::string &text,const SyntaxConfiguration &configuration,
        const DiskSyntax::Options &options = DiskSyntax::Options{},const std::shared_ptr<DiskSyntax> &previous = std::shared_ptr<DiskSyntax>{}) {
        std::string error;
        require(writeFileAtomic(path,text,error),"write syntax fixture");
        DiskDocument::Progress progress;
        auto document = DiskDocument::open(path,cache,progress,error);
        require(!!document,("open syntax fixture: "+error).c_str());
        auto source = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
        require(!!source,("create syntax source: "+error).c_str());
        auto result = DiskSyntax::create(source,configuration,options,progress,error,previous);
        require(!!result,("build disk syntax: "+configuration.lexer+": "+error).c_str());
        document->discard(); return result;
    };
    const auto compare = [&](const std::string &text,const SyntaxConfiguration &configuration,
        const DiskSyntax::Options &options = DiskSyntax::Options{}) {
        std::fprintf(stderr,"[disk-syntax] %s %zu bytes\n",configuration.lexer.c_str(),text.size());
        host.sci(SCI_CLEARALL); host.sci(SCI_ADDTEXT,text.size(),reinterpret_cast<intptr_t>(text.data()));
        app.configureSyntaxEditor([&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); },configuration);
        require(host.sci(SCI_GETSTATUS) == SC_STATUS_OK,"reference lexer succeeds");
        auto syntax = build(text,configuration,options);
        std::string error;
        require(syntax->size() == text.size() && syntax->lineCount() == static_cast<uint64_t>(host.sci(SCI_GETLINECOUNT)),
            ("disk syntax lines match actual control: "+configuration.lexer).c_str());
        for (uint64_t begin = 0;begin < syntax->size();) {
            const auto count = static_cast<size_t>(std::min<uint64_t>(65536,syntax->size()-begin));
            std::string styles;
            require(syntax->styles(begin,count,styles,error),"read bounded styles");
            std::string actual(count*2+2,'\0');
            Sci_TextRange range{{static_cast<Sci_Position>(begin),static_cast<Sci_Position>(begin+count)},actual.data()};
            host.sci(SCI_GETSTYLEDTEXT,0,reinterpret_cast<intptr_t>(&range));
            for (size_t n = 0;n < count;++n) if (styles[n] != actual[n*2+1])
                require(false,("disk syntax matches actual style at "+std::to_string(begin+n)+" for "+configuration.lexer).c_str());
            begin += count;
        }
        for (uint64_t n = 0;n < syntax->lineCount();++n) {
            uint64_t begin = 0,end = 0; int level = 0;
            require(syntax->line(n,begin,end,level,error) && begin == static_cast<uint64_t>(host.sci(SCI_POSITIONFROMLINE,n)) &&
                level == host.sci(SCI_GETFOLDLEVEL,n),("actual fold record: "+configuration.lexer+" line "+std::to_string(n)+
                    " disk "+std::to_string(level)+" native "+std::to_string(host.sci(SCI_GETFOLDLEVEL,n))).c_str());
            uint64_t found = 0;
            require(syntax->lineFromPosition(begin,found,error) && found == n,"line position index is exact");
        }
        return syntax;
    };
    for (const int width : {33,64,256}) {
        auto python = app.syntaxForPath("wide-tabs.py"); python.tabWidth = width;
        compare("def first():\n\tpass\n"+std::string(width,' ')+"pass\ndef second():\n\tpass\n",python);
    }
    {
        std::string chinese;
        for (int n = 0;n < 100;++n) chinese += "中";
        const std::vector<std::string> keywords{
            std::string(255,'a'),std::string(256,'b'),std::string(257,'c'),
            std::string(300,'d'),std::string(1000,'e'),chinese
        };
        std::string text,wordList;
        std::vector<std::pair<size_t,int>> expected;
        for (const auto &token : keywords) {
            expected.emplace_back(text.size(),5);
            expected.emplace_back(text.size()+token.size()-1,5);
            text += token+'\n'; wordList += token+' ';
        }
        for (const auto bytes : {size_t(262),size_t(8)*1024*1024}) {
            expected.emplace_back(text.size(),11);
            expected.emplace_back(text.size()+bytes-1,11);
            text += std::string(256,'b')+std::string(bytes-256,'x')+'\n';
        }
        for (const auto *lexer : {"cpp","go","swift","kotlin"}) {
            SyntaxConfiguration configuration; configuration.lexer = lexer;
            configuration.keywords[0] = wordList;
            DiskSyntax::Options options; options.maxTokenBytes = text.size();
            auto syntax = compare(text,configuration,options);
            for (const auto &entry : expected) {
                std::string styles,error;
                require(host.sci(SCI_GETSTYLEAT,entry.first) == entry.second &&
                    syntax->styles(entry.first,1,styles,error) && styles[0] == entry.second,
                    ("complete long keyword and non-keyword prefix have original styles: "+std::string(lexer)).c_str());
            }
        }
        SyntaxConfiguration swift; swift.lexer = "swift";
        swift.keywords[0] = wordList;
        const std::string expression = "return /[a/b]+/\nreturnxx / count\n";
        compare(expression,swift);
        require(host.sci(SCI_GETSTYLEAT,expression.find('/')) == 14 &&
            host.sci(SCI_GETSTYLEAT,expression.rfind('/')) == 10,
            "bounded keyword collection preserves Swift expression and division decisions");
        swift.keywords[0].clear();
        compare("return /x/\nidentifier / count\n",swift);
        require(host.sci(SCI_GETSTYLEAT,7) == 14 && host.sci(SCI_GETSTYLEAT,22) == 10,
            "resetting keyword list preserves intrinsic Swift expression words");
    }
    const std::string mixed = "/* 中文😀 multi\n comment */\r\nint main() {\r\n\tif (true) {\n"
        "    print(\"value\", 42); // comment\n  }\r}\n\n# heading\n"
        "key: [true, 3.14]\n<div id=\"x\">value</div>\n";
    for (int language = 0;language < languageChoiceCount;++language)
        compare(mixed,app.syntaxForPath(path,language));
    auto cpp = compare(mixed,app.syntaxForPath(path));
    const std::vector<std::pair<std::string,std::string>> grammars{
        {"go","package main\nvar raw = `/* literal */\nfunc fake() {}`\nvar rune = '\\''\nfunc real() { println(raw) }\n"},
        {"kotlin","/* outer\n/* inner */\n outer */\nval s = \"\"\"literal ${if (true) { \"nested\" } else { \"other\" }}\"\"\"\nfun `odd name`() = \"$s\"\n"},
        {"swift","/* outer\n/* inner */\nouter */\nlet s = ##\"\"\"literal \\##(f(\"nested\"))\n\"\"\"##\n#if DEBUG\nfunc real() { let a = #\"raw \\#(x)\"# }\n#endif\nlet pattern = /[a/b]+\\d/\nlet extended = #/ a / b /#\nlet divided = total / count\n"}
    };
    for (const auto &grammar : grammars) {
        auto configuration = app.syntaxForPath("file."+std::string(grammar.first == "kotlin" ? "kt" : grammar.first));
        require(configuration.lexer == grammar.first,"dedicated language lexer selected by extension");
        auto grammarSyntax = compare(grammar.second,configuration);
        const std::vector<std::pair<std::string,int>> expected = grammar.first == "go" ?
            std::vector<std::pair<std::string,int>>{{"/* literal */",6},{"func fake",6},{"func real",5},{"'\\''",7}} :
            grammar.first == "kotlin" ? std::vector<std::pair<std::string,int>>{{"outer */",1},{"literal",6},{"if",5},{"nested",6},{"odd name",8}} :
            std::vector<std::pair<std::string,int>>{{"outer */",1},{"literal",6},{"nested",6},{"#if",9},{"raw",6},
                {"[a/b]",14},{" a / b ",14},{"total /",11},{" / count",0}};
        for (const auto &token : expected) {
            const auto position = grammar.second.find(token.first); std::string style,error;
            require(position != std::string::npos && grammarSyntax->styles(position,1,style,error) &&
                static_cast<unsigned char>(style[0]) == token.second,"language grammar token has expected style");
        }
        const auto prefix = std::string(70000,' ')+"\n"+grammar.second;
        auto original = build(prefix+"// tail\n",configuration);
        std::string retained,error;
        require(original->styles(0,1024,retained,error),"retain immutable prefix styles");
        auto changed = build(prefix+"/* tail\n nested */\n",configuration,{},original);
        auto fresh = build(prefix+"/* tail\n nested */\n",configuration);
        require(changed->restartPosition() > 0,"incremental lexing preserves an unchanged prefix");
        for (uint64_t p = 0;p < fresh->size();) {
            std::string a,b; const auto count = static_cast<size_t>(std::min<uint64_t>(65536,fresh->size()-p));
            require(changed->styles(p,count,a,error) && fresh->styles(p,count,b,error) && a == b,
                "incremental styles equal independent full analysis");
            p += count;
        }
        for (uint64_t n = 0;n < fresh->lineCount();++n) {
            uint64_t a = 0,b = 0,c = 0,d = 0; int x = 0,y = 0;
            require(changed->line(n,a,b,x,error) && fresh->line(n,c,d,y,error) && a == c && b == d && x == y,
                "incremental folds equal independent full analysis");
        }
        std::string after;
        require(original->styles(0,1024,after,error) && after == retained,"incremental analysis leaves older styles immutable");
        DiskDocument::Progress cancelled; cancelled.cancel = true;
        require(!DiskSyntax::create(fresh->source(),configuration,{},cancelled,error,changed),
            "cancelled incremental analysis publishes no syntax object");
    }
    uint64_t header = 0,begin = 0,end = 0; std::string error;
    require(cpp->nextHeader(0,false,header,error) && cpp->foldRange(header,begin,end,error) && end > begin,
        "fold navigation finds complete document interval");
    std::string oldStyles; require(cpp->styles(0,32,oldStyles,error),"retain syntax version");
    require(writeFileAtomic(path,"changed source\n",error),"change original source");
    std::string retained,text;
    require(cpp->styles(0,32,retained,error) && retained == oldStyles &&
        cpp->source()->window(0,65536,text,error) && text == mixed,"syntax and text remain pinned after source replacement");

    CustomLanguage custom; custom.name = "Huge"; custom.extensions = ".cpp"; custom.keywords = "LAST";
    custom.foldOpen = "BEGIN"; custom.foldClose = "END"; custom.foldComments = true;
    require(app.setCustomLanguages({custom}),"set full-document UDL");
    const auto config = app.syntaxForPath(path);
    for (const auto &configuration : std::vector<SyntaxConfiguration>{app.syntaxForPath(path,2),
        app.syntaxForPath("file.py",3),app.syntaxForPath("file.rs",5),config}) {
        const std::string prefix = "// prefix\n"+std::string(70000,' ')+"\n";
        const std::string before = prefix+"auto value = R\"tag(first\nsecond\n)tag\";\n/* outer\nLAST\n*/\n";
        const std::string after = prefix+"auto value = R\"tag(first\nchanged\n)tag\";\n/* outer\nEND\n*/\n";
        auto original = build(before,configuration);
        auto incremental = build(after,configuration,{},original);
        auto independent = build(after,configuration);
        require(incremental->restartPosition() > 0,"built-in and UDL lexers reuse safe prefix state");
        for (uint64_t p = 0;p < independent->size();) {
            const auto count = static_cast<size_t>(std::min<uint64_t>(65536,independent->size()-p));
            std::string a,b,error;
            require(incremental->styles(p,count,a,error) && independent->styles(p,count,b,error) && a == b,
                "built-in raw strings and UDL continuation match fresh analysis after editing");
            p += count;
        }
        for (uint64_t n = 0;n < independent->lineCount();++n) {
            uint64_t a = 0,b = 0,c = 0,d = 0; int x = 0,y = 0; std::string error;
            require(incremental->line(n,a,b,x,error) && independent->line(n,c,d,y,error) && a == c && b == d && x == y,
                "built-in and UDL incremental folding matches fresh analysis");
        }
    }
    for (const auto &encoding : {"UTF-8","UTF-16 LE","GB18030"}) {
        for (const auto &configuration : {app.syntaxForPath("file.go"),
            app.syntaxForPath("file.swift"),app.syntaxForPath("file.kt"),app.syntaxForPath(path,2),config}) {
            std::string originalText;
            for (int n = 0;n < 24000;++n) originalText += "var value = 1; // 中😀\r\n";
            const auto offset = originalText.find("value",originalText.size()/3);
            std::string encoded,error;
            DiskDocument::Progress progress;
            require(TextEncoding::encode(originalText,encoding,encoded,error) && writeFileAtomic(path,encoded,error),
                "write encoded incremental fixture");
            auto document = DiskDocument::open(path,cache,progress,error);
            require(!!document,"open encoded incremental fixture");
            auto source = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
            auto before = DiskSyntax::create(source,configuration,{},progress,error);
            require(!!before,("initial incremental syntax: "+error).c_str());
            uint64_t rawBegin = 0,rawEnd = 0;
            require(source->sourcePosition(offset,rawBegin,progress,error) &&
                source->sourcePosition(offset+5,rawEnd,progress,error),"map edited scalar boundaries");
            const std::string replacement = "changed\r\nvar second";
            std::string bytes;
            require(encodeDiskFragment(replacement,encoding,bytes,error),"encode local replacement");
            auto draft = document->snapshotWithEdit(rawBegin,rawEnd-rawBegin,bytes,progress,error);
            require(!!draft,"create local overlay without rewriting document");
            auto changedSource = StreamArtifacts::PrintSnapshot::create(*draft,false,progress,error,source);
            require(changedSource && changedSource->storedBytes() == replacement.size(),
                "incremental UTF8 snapshot stores only replaced bytes");
            auto changed = DiskSyntax::create(changedSource,configuration,{},progress,error,before);
            require(changed && changed->indexedBytes() < 4096,
                ("local line indexing skips unchanged prefix and suffix: "+error).c_str());
            require(changed->analysedEnd() < changed->size()*3/4,
                ("matching styles and line states stop analysis before distant tail: "+configuration.lexer+" "+encoding+
                " restart="+std::to_string(changed->restartPosition())+" end="+std::to_string(changed->analysedEnd())+
                " size="+std::to_string(changed->size())).c_str());
            const auto expectedText = originalText.substr(0,offset)+replacement+originalText.substr(offset+5);
            if (std::string(encoding) == "UTF-8" && configuration.lexer == "go") {
                DiskNativeSearchResult hit; uint64_t expected = 0;
                require(changedSource->sourcePosition(offset+replacement.find("var second"),expected,progress,error) &&
                    searchDiskNative(*draft,*changedSource,"^var second",SCFIND_REGEXP|SCFIND_MATCHCASE,
                        rawBegin,false,hit,progress,error) && hit.found && hit.match.begin == expected,
                    "native regex reads virtual UTF8 segments instead of the local spool path");
            }
            auto fresh = build(expectedText,configuration);
            for (uint64_t p = 0;p < changed->size();) {
                const auto n = static_cast<size_t>(std::min<uint64_t>(65536,changed->size()-p));
                std::string a,b,text;
                require(changed->styles(p,n,a,error) && fresh->styles(p,n,b,error) && a == b &&
                    changedSource->read(p,n,text,error) && text == expectedText.substr(p,n),
                    "incremental styles and virtual text match independent full analysis");
                p += n;
            }
            for (uint64_t n = 0;n < fresh->lineCount();++n) {
                uint64_t a = 0,b = 0,c = 0,d = 0; int x = 0,y = 0;
                require(changed->line(n,a,b,x,error) && fresh->line(n,c,d,y,error) && a == c && b == d && x == y,
                    "shifted suffix line starts and folds match independent analysis");
            }
            uint64_t raw = 0,utf8 = 0;
            const auto tail = expectedText.rfind("value");
            require(changedSource->sourcePosition(tail,raw,progress,error) &&
                changedSource->utf8Position(raw,utf8,progress,error) && utf8 == tail,
                "virtual suffix retains exact legacy-encoding coordinate mapping");
            const std::string nextReplacement = "third";
            require(encodeDiskFragment(nextReplacement,encoding,bytes,error),"encode next draft");
            auto nextDraft = document->snapshotWithEdit(rawBegin,rawEnd-rawBegin,bytes,progress,error);
            auto nextSource = StreamArtifacts::PrintSnapshot::create(*nextDraft,false,progress,error,changedSource);
            std::string nextText;
            require(nextSource && nextSource->storedBytes() == nextReplacement.size() &&
                nextSource->read(offset,nextReplacement.size()+16,nextText,error) &&
                nextText == nextReplacement+originalText.substr(offset+5,16),
                "successive drafts replace the previous draft length instead of the baseline page length");
            std::string applied;
            require(encodeDiskFragment(replacement,encoding,applied,error) &&
                document->replace(rawBegin,rawEnd-rawBegin,applied,error,false),"commit the analysed draft");
            auto committedSource = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error,changedSource);
            require(committedSource && committedSource->storedBytes() == 0 &&
                committedSource->read(offset,replacement.size()+16,nextText,error) &&
                nextText == replacement+originalText.substr(offset+5,16),
                "promoted live snapshot represents committed bytes rather than its old baseline identity");
            auto afterCommit = document->snapshotWithEdit(rawBegin,applied.size(),bytes,progress,error);
            auto afterCommitSource = StreamArtifacts::PrintSnapshot::create(*afterCommit,false,progress,error,changedSource);
            require(afterCommitSource && afterCommitSource->storedBytes() == nextReplacement.size() &&
                afterCommitSource->read(offset,nextReplacement.size()+16,nextText,error) &&
                nextText == nextReplacement+originalText.substr(offset+5,16),
                "editing after draft publication still converts only the new local bytes");
            document->discard();
        }
    }
    const auto equalSyntax = [&](const std::shared_ptr<DiskSyntax> &actual,const std::shared_ptr<DiskSyntax> &expected) {
        require(actual && expected && actual->size() == expected->size() &&
            actual->lineCount() == expected->lineCount(),"syntax comparison has complete text and line counts");
        std::string error;
        for (uint64_t p = 0;p < expected->size();) {
            const auto n = static_cast<size_t>(std::min<uint64_t>(65536,expected->size()-p));
            std::string a,b;
            require(actual->styles(p,n,a,error) && expected->styles(p,n,b,error) && a == b,
                "all retained styles match independent full analysis");
            p += n;
        }
        for (uint64_t n = 0;n < expected->lineCount();++n) {
            uint64_t a = 0,b = 0,c = 0,d = 0; int x = 0,y = 0;
            require(actual->line(n,a,b,x,error) && expected->line(n,c,d,y,error) && a == c && b == d && x == y,
                "all retained line positions and folds match independent full analysis");
        }
    };
    {
        const auto configuration = app.syntaxForPath("file.go");
        std::string original;
        for (int n = 0;n < 4000;++n) original += "var value = 1; // 中😀\r\n";
        const auto offset = original.find("value",original.size()/2);
        std::string error; DiskDocument::Progress progress;
        require(writeFileAtomic(path,original,error),"write long-lived syntax fixture");
        auto document = DiskDocument::open(path,cache,progress,error);
        require(!!document,"open long-lived syntax fixture");
        auto source = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
        auto current = DiskSyntax::create(source,configuration,{},progress,error);
        require(!!current,"create initial long-lived syntax");
        const auto retained = current;
        std::weak_ptr<DiskSyntax> retired;
        std::weak_ptr<const StreamArtifacts::PrintSnapshot> retiredSource;
        std::string expected = original;
        unsigned materialized = 0;
        for (int n = 1;n <= 130;++n) {
            const auto token = "name"+std::to_string(n%10);
            require(document->replace(offset,5,token,error,false),"publish successive local syntax edit");
            auto nextSource = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error,source);
            require(!!nextSource,"create successive local syntax source");
            auto next = DiskSyntax::create(nextSource,configuration,{},progress,error,current);
            require(!!next,"analyse successive local syntax edit");
            current = std::move(next); source = std::move(nextSource);
            expected.replace(offset,5,token);
            if (n == 1 || n == 66) { retired = current; retiredSource = source; }
            if (source->storedBytes() == source->size()) {
                ++materialized;
                require(retired.expired() && retiredSource.expired(),
                    "periodic materialization releases obsolete syntax and UTF8 layers");
            } else require(source->storedBytes() == token.size(),"local updates continue storing only edited bytes");
        }
        std::string text;
        require(materialized == 2 && source->read(0,expected.size(),text,error) && text == expected,
            "two cache compactions retain every successive edit");
        uint64_t raw = 0,utf8 = 0;
        const auto tail = expected.rfind("value");
        require(source->sourcePosition(tail,raw,progress,error) &&
            source->utf8Position(raw,utf8,progress,error) && utf8 == tail,
            "compacted source retains exact UTF8 coordinate mappings");
        require(retained->source()->read(0,original.size(),text,error) && text == original,
            "explicitly retained old source remains immutable across cache compaction");
        document->discard();
        equalSyntax(current,build(expected,configuration));
        equalSyntax(retained,build(original,configuration));
    }
    {
        const auto configuration = app.syntaxForPath(path,2);
        std::string original = "#define ACTIVE 1\n#if ACTIVE\n";
        for (int n = 0;n < 8000;++n) original += "auto value = R\"tag(/* text */)tag\";\n";
        original += "#endif\n";
        std::string error; DiskDocument::Progress progress;
        require(writeFileAtomic(path,original,error),"write concurrent syntax branches fixture");
        auto document = DiskDocument::open(path,cache,progress,error);
        require(!!document,"open concurrent syntax branches fixture");
        auto source = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
        const auto initial = DiskSyntax::create(source,configuration,{},progress,error);
        require(!!initial,"create shared syntax branch baseline");
        std::array<std::string,2> expected{original,original};
        const std::array<size_t,2> offsets{original.find('1'),original.find("value",original.size()/2)};
        const std::array<std::string,2> replacement{"0","other"};
        std::array<std::shared_ptr<StreamArtifacts::PrintSnapshot>,2> branches;
        for (size_t n = 0;n < branches.size();++n) {
            auto draft = document->snapshotWithEdit(offsets[n],replacement[n].size(),replacement[n],progress,error);
            require(!!draft,"create independent concurrent syntax draft");
            branches[n] = StreamArtifacts::PrintSnapshot::create(*draft,false,progress,error,source);
            require(!!branches[n],"create independent concurrent syntax source");
            expected[n].replace(offsets[n],replacement[n].size(),replacement[n]);
        }
        std::array<std::shared_ptr<DiskSyntax>,2> results;
        std::array<std::string,2> errors;
        std::array<DiskDocument::Progress,2> progresses;
        std::atomic<unsigned> ready{0}; std::atomic<bool> start{false};
        const auto worker = [&](size_t n) {
            ++ready;
            while (!start.load()) std::this_thread::yield();
            results[n] = DiskSyntax::create(branches[n],configuration,{},progresses[n],errors[n],initial);
        };
        std::thread first(worker,0),second(worker,1);
        while (ready.load() != 2) std::this_thread::yield();
        start = true; first.join(); second.join();
        document->discard();
        for (size_t n = 0;n < results.size();++n) {
            require(!!results[n],("concurrent syntax branch completed: "+errors[n]).c_str());
            equalSyntax(results[n],build(expected[n],configuration));
        }
        equalSyntax(initial,build(original,configuration));
    }
    for (const auto &grammar : std::vector<std::pair<std::string,std::string>>{
        {"go","var raw = `first\nsecond\n`\n"},
        {"kotlin","/* outer\n/* nested */\n*/\n"},
        {"swift","let pattern = #/first\nsecond/#\n"},
        {"cpp","auto raw = R\"tag(first\nsecond\n)tag\";\n"},
        {"notepadsharp_custom","/* first\nsecond */\n"}}) {
        const auto configuration = grammar.first == "notepadsharp_custom" ? config :
            app.syntaxForPath("file."+std::string(grammar.first == "kotlin" ? "kt" : grammar.first == "cpp" ? "cxx" : grammar.first));
        std::string original = std::string(70000,' ')+"\n"+grammar.second;
        for (int n = 0;n < 12000;++n) original += "var value = 1;\n";
        const auto marker = grammar.first == "go" ? original.find("`\n") :
            grammar.first == "swift" ? original.find("/#") :
            grammar.first == "cpp" ? original.find(")tag\"") : original.rfind("*/",70000+grammar.second.size()+1);
        std::string error;
        require(marker != std::string::npos && writeFileAtomic(path,original,error),"write multiline propagation fixture");
        DiskDocument::Progress progress;
        auto document = DiskDocument::open(path,cache,progress,error);
        auto source = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
        auto before = DiskSyntax::create(source,configuration,{},progress,error);
        require(before && document->replace(marker,1,"x",error,false),"remove multiline terminator as a composed page edit");
        auto changedSource = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error,source);
        auto changed = DiskSyntax::create(changedSource,configuration,{},progress,error,before);
        original.replace(marker,1,"x");
        auto fresh = build(original,configuration);
        require(changed && changed->indexedBytes() < 4096 && changed->analysedEnd() == changed->size(),
            "changed multiline state propagates through the entire affected suffix");
        for (uint64_t p = 0;p < fresh->size();) {
            const auto n = static_cast<size_t>(std::min<uint64_t>(65536,fresh->size()-p));
            std::string a,b;
            require(changed->styles(p,n,a,error) && fresh->styles(p,n,b,error) && a == b,
                "unterminated multiline styles match independent full lexing");
            p += n;
        }
        document->discard();
    }
    compare("BEGIN\n/* "+std::string(2*1024*1024,'x')+"\n still comment */ LAST\nEND\n",config);
    compare("// "+std::string(2*1024*1024,' ')+"\nLAST\n",config);
    compare("BEGIN\rLAST\rEND\r",config);
    compare(std::string("BEGIN\n\0\nEND\n",12),config);
    compare("",config);
    // Limit failures do not expose a partially styled object.
    auto source = cpp->source();
    DiskSyntax::Options small; small.maxStorageBytes = 16;
    DiskDocument::Progress progress;
    require(!DiskSyntax::create(source,app.syntaxForPath(path,0),small,progress,error) &&
        error.find("限额") != std::string::npos,"storage budget rejects before allocating style file");
    progress.cancel = true;
    require(!cpp->nextHeader(1,false,header,error,&progress) && error.find("取消") != std::string::npos,
        "short header navigation honours initial cancellation");
    require(!DiskSyntax::create(source,config,{},progress,error) && error.find("取消") != std::string::npos,
        "cancelled syntax leaves no published result");
    progress.cancel = false; small = {}; small.maxLines = 1;
    require(!DiskSyntax::create(source,config,small,progress,error),"line budget is enforced");
    const std::string hugeToken(2*1024*1024,'x');
    require(writeFileAtomic(path,hugeToken,error),"write oversized lexer token");
    auto tokenDocument = DiskDocument::open(path,cache,progress,error);
    require(!!tokenDocument,"open oversized lexer token");
    auto tokenSource = StreamArtifacts::PrintSnapshot::create(*tokenDocument,false,progress,error);
    require(!!tokenSource,"snapshot oversized lexer token");
    small = {}; small.maxTokenBytes = 65536;
    require(!DiskSyntax::create(tokenSource,app.syntaxForPath(path,2),small,progress,error) &&
        error.find("标记") != std::string::npos,"bundled lexer rejects token allocation before resizing");
    tokenDocument->discard();

    // Native styled printing verifies both continuation state and rendered pixels.
    const std::string printedText = "LAST first = 1;\n/* "+std::string(90000,'x')+" */\nLAST last = 2;\n";
    const auto printConfig = app.syntaxForPath(path);
    auto printedSyntax = build(printedText,printConfig);
    host.text("int first = 1;");
    app.configureSyntaxEditor([&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); },printConfig);
    host.sci(SCI_STYLESETFORE,2,0x0000ff); // UDL keyword red.
    const auto palette = PrintSyntax::capturePalette([&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); });
    wxBitmap bitmap(794,1123,24); wxMemoryDC dc(bitmap); dc.SetBackground(*wxWHITE_BRUSH); dc.Clear();
    StreamingTextPrintout print(host.parent,"styled full document",printedSyntax->source(),printSetup({}),false,{},
        printedSyntax,&palette);
    print.SetDC(&dc); print.SetPageSizePixels(794,1123); print.SetPageSizeMM(210,297);
    print.SetPPIScreen(96,96); print.SetPPIPrinter(96,96); print.SetPaperRectPixels(wxRect(0,0,794,1123));
    print.OnPreparePrinting();
    require(print.error().empty() && print.pageCount() > 1 && print.pageOffsets().back() == printedText.size(),
        ("styled full printing covers long line: "+print.error()).c_str());
    require(print.OnPrintPage(1),"draw first styled page");
    dc.SelectObject(wxNullBitmap);
    const auto image = bitmap.ConvertToImage();
    size_t red = 0;
    for (int y = 0;y < image.GetHeight();++y) for (int x = 0;x < image.GetWidth();++x)
        if (image.GetRed(x,y) > 140 && image.GetGreen(x,y) < 100 && image.GetBlue(x,y) < 100) ++red;
    require(red > 10,"native print output contains red syntax glyphs");
    dc.SelectObject(bitmap);
    require(print.OnPrintPage(2) && print.snapshot()->send(SCI_GETSTYLEAT,0) == 1,
        "printed continuation page retains comment context");
    print.SetDC(nullptr);
    StreamingTextPrintout mismatch(host.parent,"mismatch",cpp->source(),printSetup({}),false,{},printedSyntax,&palette);
    mismatch.SetDC(&dc); mismatch.OnPreparePrinting();
    require(!mismatch.error().empty() && !mismatch.HasPage(1),"printing rejects styles from another source");
    mismatch.SetDC(nullptr);

    int frameStage = 0;
    auto await = [&](DiskEditorFrame &frame) {
        std::fprintf(stderr,"[disk-syntax] frame stage %d\n",++frameStage);
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (frame.busy() && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); frame.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(!frame.busy(),("syntax frame finishes background work: stage "+std::to_string(frameStage)+
            " status="+DiskEditorUI::utf8(frame.statusText())).c_str());
    };
    for (const auto &encoding : {"UTF-8","UTF-16 LE","GB18030"}) {
        std::string text = "BEGIN\n";
        for (int n = 0;n < 8000;++n) text += "LAST 中😀 body\n";
        text += "END\nLAST tail\n";
        std::string bytes;
        require(TextEncoding::encode(text,encoding,bytes,error) && writeFileAtomic(path,bytes,error),"write paged syntax fixture");
        DiskEditorFrame frame(host.parent,path,cache,false,false,2,1,&app);
        frame.Show(); await(frame);
        require(frame.syntaxCurrent(),"command-line jump still initializes full syntax");
        auto raw = [&](uint64_t position) {
            uint64_t byte = 0; DiskDocument::Progress p;
            require(frame.syntax()->source()->sourcePosition(position,byte,p,error),error.c_str()); return byte;
        };
        frame.navigate(raw(0)); await(frame);
        require(frame.editor()->send(SCI_GETSTYLEAT,6) == 2,"first page projects custom keyword style");
        frame.setDual(true); await(frame);
        frame.toggleSyntaxFold(); await(frame);
        require(!frame.editor()->send(SCI_GETLINEVISIBLE,1),"primary pane hides folded body");
        frame.activatePane(true); await(frame);
        require(frame.editor()->send(SCI_GETLINEVISIBLE,1),"secondary folding is independent");
        frame.activatePane(false); await(frame);
        frame.navigate(raw(90000)); await(frame);
        require(!frame.editor()->send(SCI_GETLINEVISIBLE,1),"folded block remains hidden on another page");
        frame.gotoSyntaxHeader(true); await(frame);
        require(frame.selectionCaret() == frame.document()->contentStart(),"fold navigation maps across original encodings");
        auto previous = frame.syntax(); bool completed = true;
        frame.rebuildSyntax(config,[&](bool ok) { completed = ok; });
        require(!frame.editor()->send(SCI_GETREADONLY),"syntax analysis keeps the real editor writable");
        for (auto *child : frame.GetChildren()) if (auto *b = dynamic_cast<wxButton *>(child))
            if (b->GetLabel() == "取消后台任务") {
                wxCommandEvent event(wxEVT_BUTTON,b->GetId()); b->GetEventHandler()->ProcessEvent(event);
            }
        await(frame);
        require(!completed && frame.syntax() == previous,"cancelled rebuild retains previous immutable syntax");
        frame.editor()->send(SCI_INSERTTEXT,0,reinterpret_cast<intptr_t>("changed\n"));
        require(!frame.syntaxCurrent() && frame.editor()->send(SCI_GETLINEVISIBLE,1),"editing immediately invalidates hidden projection");
        frame.rebuildSyntax(config); await(frame);
        require(frame.syntaxCurrent(),("explicit rebuild includes unsaved edits: "+DiskEditorUI::utf8(frame.statusText())).c_str());
        previous = frame.syntax(); completed = true; bool observed = false;
        frame.rebuildSyntax(config,[&](bool ok) { completed = ok; observed = true; });
        frame.editor()->send(SCI_INSERTTEXT,0,reinterpret_cast<intptr_t>("// typed during analysis\n"));
        require(!frame.editor()->send(SCI_GETREADONLY) && frame.hasUnsavedChanges(),
            "real control accepts input while full syntax is running");
        const auto staleDeadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (!observed && std::chrono::steady_clock::now() < staleDeadline) {
            frame.poll(); wxYieldIfNeeded(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(observed,"obsolete syntax task reports completion");
        require(!completed && frame.syntax() == previous && !frame.syntaxCurrent(),
            "analysis captured before new input cannot publish stale syntax");
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
        while (!frame.syntaxCurrent() && std::chrono::steady_clock::now() < deadline) {
            frame.poll(); wxYieldIfNeeded(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(frame.syntaxCurrent(),"latest input eventually receives matching syntax");
        frame.finishShutdown();
    }
}
