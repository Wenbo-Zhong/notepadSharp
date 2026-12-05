#pragma once
#include "Navigator.h"
#include "BundledFunctions.h"
#include "OriginalFunctionTests.h"
#include "FunctionRuleStoreTests.h"
inline void runNavigatorTests(const fs::path &root) {
    runOriginalFunctionTests();
    runFunctionRuleStoreTests(root);
    {
        std::string error;
        const auto languages = bundledFunctionLanguages();
        require(languages.size() == 47,"all pinned function-list parsers are packaged offline");
        for (const auto &language : languages) {
            FunctionParser parser;
            const bool loaded = parseFunctionParser(bundledFunctionRule(language),parser,error);
            require(loaded == (language != "fortran77"),language+": "+error);
            if (!loaded) require(!error.empty(),"invalid upstream Fortran77 rule explicitly reports its unmatched parenthesis");
        }
        require(bundledFunctionRule("go").empty() && bundledFunctionRule("props") == bundledFunctionRule("ini") &&
            bundledFunctionRule("udl:KRL") == bundledFunctionRule("krl"),"original defaults and UDL associations");
        struct Example { const char *language,*text; std::vector<std::string> expected; };
        const std::vector<Example> examples = {
            {"css","body {\n color: red;\n}\n.card {\n}\n",{"body ",".card "}},
            {"makefile","# ignored:\nall: build\n\ttrue\nbuild:\n\ttrue\n",{"all","build"}},
            {"props","; [hidden]\n[general]\nkey=value\n[network]\nport=3\n",{"general","network"}},
            {"toml","# [ignored]\n[package]\nname='x'\n[[bin]]\nname='a'\n",{"package","bin"}},
            {"batch","rem :ignored\n::hidden\n:entry\n echo hello\n:done\n exit\n",{"entry","done"}},
            {"xml","<!-- <hidden id=\"x\"> -->\n<root id=\"r\">\n<child name=\"x\"/>\n</root>\n",
                {"root id=\"r\"","child name=\"x\""}},
            {"au3","; Func hidden()\nFUNC Run($arg)\nEndFunc\n",{"Run"}},
            {"tex","% \\section{hidden}\n\\section{Visible}\n",{"\\section{Visible}"}}
        };
        for (const auto &example : examples) {
            const std::string text = example.text;
            const auto ordinary = parseDocumentSymbols(text,example.language);
            require(ordinary.error.empty() && ordinary.symbols.size() == example.expected.size(),
                std::string("bundled ")+example.language+" symbol count: "+std::to_string(ordinary.symbols.size())+" "+ordinary.error);
            for (size_t i = 0;i < ordinary.symbols.size();++i)
                require(ordinary.symbols[i].name == example.expected[i] &&
                    ordinary.symbols[i].position == text.find(example.expected[i]+
                        (std::string(example.language) == "makefile" ? ":" : "")),
                    std::string("bundled ")+example.language+" exact name and position");
            std::string encoded;
            require(TextEncoding::encode(text,"UTF-16 LE",encoded,error),error);
            const auto path = root/(std::string("bundled-")+example.language+".txt");
            write(path,encoded); DiskDocument::Progress progress;
            auto disk = DiskDocument::open(path.u8string(),(root/"bundled-functions-cache").u8string(),progress,error);
            require(!!disk,error);
            const auto paged = parseDocumentSymbols(*disk,example.language,progress);
            require(paged.error.empty() && paged.symbols.size() == ordinary.symbols.size(),
                std::string("bundled paged ")+example.language+": "+paged.error);
            for (size_t i = 0;i < paged.symbols.size();++i)
                require(paged.symbols[i].name == ordinary.symbols[i].name &&
                    paged.symbols[i].line == ordinary.symbols[i].line &&
                    paged.symbols[i].position == 2+2*ordinary.symbols[i].position,"bundled UTF16 source coordinates");
            disk->discard();
        }
        FunctionParser parser;
        require(parseFunctionParser(R"(<NotepadPlus><functionList><parser>
            <function mainExpr="TASK\s+\w+"><functionName><nameExpr expr="task\s+\K\w+"/></functionName></function>
            </parser></functionList></NotepadPlus>)",parser,error),error);
        const auto ignoredCase = parseDocumentSymbols("task Mixed\nTASK Second\n","test",&parser);
        require(ignoredCase.error.empty() && ignoredCase.symbols.size() == 2 &&
            ignoredCase.symbols[0].name == "Mixed","XML rules use original case-insensitive search default");
        require(parseFunctionParser(R"(<NotepadPlus><functionList><parser>
            <function mainExpr="(?-i:TASK)\s+\K\w+"/></parser></functionList></NotepadPlus>)",parser,error),error);
        const auto explicitCase = parseDocumentSymbols("task hidden\nTASK Visible\n","test",&parser);
        require(explicitCase.error.empty() && explicitCase.symbols.size() == 1 &&
            explicitCase.symbols[0].name == "Visible","XML inline case-sensitive opt-out is authoritative");
        ResourceLimits small; small.navigationSymbols = 1;
        const auto limited = parseDocumentSymbols(examples[0].text,"css",nullptr,small);
        require(!limited.error.empty() && limited.symbols.empty(),"bundled parsers honor result budget without partial results");
    }
    const std::vector<std::pair<std::string,std::string>> fixtures = {
        {"cpp","// fake() {}\nconst char *s=\"wrong() {}\";\nint prototype();\nint real(\n int x) const {\n if (x) {}\n}\n"},
        {"python","# def fake():\n\"\"\"def wrong():\npass\n\"\"\"\nclass 中文:\n  async def run(self):\n    pass\n"},
        {"javascript","function run() {}\nconst next = async (x) => x;\nclass Thing {}\n// function fake() {}"},
        {"go","package main\nfunc (r *Reader) Read(b []byte) int {}\ntype Reader struct {}\n"},
        {"java","public class Test {\n public int run(String value) {\n if (value == null) {}\n }\n}\n"},
        {"kotlin","class Box {}\nfun <T> Box.run(value: T) = value\n"},
        {"swift","struct Box {}\nfunc run(value: String) {}\n"},
        {"csharp","namespace Demo;\npublic class Box {\n public int Run() => 1;\n}\n"},
        {"phpscript","<?php\n// function fake() {}\nfunction &run() {}\nclass Box {}\n"},
        {"perl","package Test;\nsub run { }\n# sub fake { }\n"},
        {"r","run <- function(x) x\nnextOne = function() 2\n"},
        {"powershell","function Get-Value {}\nclass Box {}\n"},
        {"sql","-- create table Fake (x int)\nCREATE TABLE Items (id int);\nCREATE OR REPLACE FUNCTION run() RETURNS int;\n"},
        {"pascal","procedure Run;\nbegin end;\nfunction Next: Integer;\n"},
        {"vb","Public Class Box\n Public Function Run() As Integer\n End Function\nEnd Class"},
        {"fortran","module box\ncontains\nsubroutine run()\nend subroutine\nend module\n"},
        {"matlab","function [a,b] = run(x)\nend\nclassdef Box\nend\n"},
        {"rust","pub fn run<'a>() {}\n// fn fake() {}\nstruct Thing {}\n"},
        {"lua","--[==[ function fake() end ]==]\nfunction module.run() end\nfunction nextOne() end\n"},
    };
    for (size_t i = 0;i < fixtures.size();++i) {
        const auto &[language,text] = fixtures[i];
        auto parsed = parseDocumentSymbols(text,language);
        require(parsed.error.empty(),language+": "+parsed.error);
        const size_t count = language == "go" || language == "kotlin" || language == "swift" ||
            language == "r" || language == "matlab" || language == "lua" ? 2 :
            language == "csharp" || language == "sql" || language == "vb" || language == "rust" ? 0 : 1;
        require(parsed.symbols.size() == count,language+" symbol count: "+std::to_string(parsed.symbols.size()));
        for (const auto &symbol : parsed.symbols)
            require(text.compare(symbol.position,symbol.name.size(),symbol.name) == 0,language+" exact UTF8 offsets");
    }
    auto cpp = parseDocumentSymbols(fixtures[0].second,"cpp");
    require(cpp.symbols.front().line == 3,"function starts on the definition line");
    auto py = parseDocumentSymbols(fixtures[1].second,"python");
    require(py.symbols[0].container == "中文" && py.symbols[0].name == "run(self)",
        "original Python names retain parameters and Unicode class groups");
    const std::string raw = "auto s = R\"tag(fake() { })tag\";\nint real() {}\n";
    require(documentSymbols(raw,"cpp").size() == 1,"C++ raw strings do not leak definitions");
    {
        const std::string source =
            "Box Box::operator+(const Box &other) const { return *this; }\n"
            "int Box::operator()(void (*callback)(int)) noexcept(check(1)) { return 1; }\n"
            "Box::operator bool() const noexcept { return true; }\n"
            "template<class T> auto Box<T>::convert(T value) const && noexcept(check(value)) -> std::vector<T> { return {}; }\n"
            "Box::Box(int value) : member(value) {}\n"
            "Box::~Box() noexcept {}\n"
            "int prototype(int value);\n";
        const auto parsed = parseDocumentSymbols(source,"cpp");
        const std::vector<std::string> expected = {"operator+","operator bool"};
        require(parsed.error.empty() && parsed.symbols.size() == expected.size(),"complex C++ declarations: "+parsed.error);
        for (size_t n = 0;n < expected.size();++n)
            require(parsed.symbols[n].name == expected[n] && parsed.symbols[n].container == "Box" &&
                parsed.symbols[n].position == source.find(expected[n]),
                "operator name/offset expected "+expected[n]+" actual "+parsed.symbols[n].name);
        const auto longSource = "int long_parameters("+std::string(100000,' ')+") noexcept {}\n";
        const auto longParsed = parseDocumentSymbols(longSource,"cpp");
        require(longParsed.error.empty() && longParsed.symbols.size() == 1 &&
            longParsed.symbols[0].name == "long_parameters","C++ parameters exceed former 64 KiB cutoff");
        ResourceLimits small; small.navigationSignatureKiB = 1;
        const auto limited = parseDocumentSymbols(longSource,"cpp",nullptr,small);
        require(!limited.error.empty() && limited.symbols.empty(),"signature budget reports failure without partial publication");
    }
    require(documentSymbols("r###\" fn fake() {} \"###;\nfn real() {}","rust").size() == 1,"Rust raw strings");
    {
        const auto delimiter = std::string(400,'=');
        const auto lua = "--["+delimiter+"[ function hidden() end ]"+delimiter+"]\n"
            "local text = ["+delimiter+"[ function hidden2() end ]"+delimiter+"]\nfunction visible() end";
        const auto parsed = parseDocumentSymbols(lua,"lua");
        require(parsed.error.empty() && parsed.symbols.size() == 1 && parsed.symbols[0].name == "visible",
            "Lua arbitrary long-bracket delimiters mask comments and strings beyond former 256 cutoff");
    }
    require(documentSymbols("# A\r\n## B\r### C\n","markdown").size() == 3,"Markdown mixed EOL headings");
    {
        const auto name = std::string(20000,'n');
        const auto parsed = parseDocumentSymbols("def "+name+"():\n pass\n","python");
        require(parsed.error.empty() && parsed.symbols.size() == 1 && parsed.symbols[0].name == name+"()",
            "function name beyond former 16K extraction cap respects configurable signature budget: "+parsed.error);
        ResourceLimits low; low.navigationSignatureKiB = 8;
        const auto rejected = parseDocumentSymbols("# "+name+"\n","markdown",nullptr,low);
        require(!rejected.error.empty() && rejected.symbols.empty(),"heading names obey same budget without partial publication");
        low.navigationSignatureKiB = 64;
        const auto retry = parseDocumentSymbols("# "+name+"\n","markdown",nullptr,low);
        require(retry.error.empty() && retry.symbols.size() == 1 && retry.symbols[0].name == name,
            "raising extraction budget permits complete Markdown heading");
        std::string unicode; for (int n = 0;n < 400;++n) unicode += "中";
        low.navigationSignatureKiB = 1;
        const auto unicodeLimited = parseDocumentSymbols("# "+unicode+"\n","markdown",nullptr,low);
        require(!unicodeLimited.error.empty() && unicodeLimited.symbols.empty(),"name budget counts actual UTF8 bytes");
        low.navigationSignatureKiB = 2;
        const auto unicodeRetry = parseDocumentSymbols("# "+unicode+"\n","markdown",nullptr,low);
        require(unicodeRetry.error.empty() && unicodeRetry.symbols.size() == 1 && unicodeRetry.symbols[0].name == unicode,
            "raised name budget preserves complete multibyte title");
    }

    // Input extends past both the former 5 MiB cutoff and the internal disk cache.
    std::string large = "'''\n"+std::string(6*1024*1024,'x')+"\ndef fake():\n'''\r\ndef 中文():\r\n pass\rdef last():\n pass\n";
    const auto big = parseDocumentSymbols(large,"python");
    require(big.error.empty() && big.symbols.size() == 2,"large document parses across cache and multiline strings: "+big.error);
    require(big.symbols[0].position == large.find("中文") && big.symbols[1].line == 6,"large mixed-EOL byte/line positions");
    std::string many;
    for (int i = 0;i < 12001;++i) many += "def f"+std::to_string(i)+"():\n pass\n";
    const auto allSymbols = parseDocumentSymbols(many,"python");
    require(allSymbols.error.empty() && allSymbols.symbols.size() == 12001,"no silent 10000-symbol truncation");
    ResourceLimits limits; limits.navigationSymbols = 10;
    auto limited = parseDocumentSymbols(many,"python",nullptr,limits);
    require(!limited.error.empty() && limited.symbols.empty(),"symbol limit reports failure without a partial list");
    limits = {}; limits.navigationDiskMiB = 1;
    limited = parseDocumentSymbols(large,"python",nullptr,limits);
    require(!limited.error.empty() && limited.symbols.empty(),"disk budget checked before publication");
    std::atomic<bool> cancelled{true};
    auto stopped = parseDocumentSymbols(large,"python",nullptr,{},&cancelled);
    require(stopped.cancelled && stopped.symbols.empty(),"cancelled parse never publishes stale symbols");

    const std::string xml = R"XML(<NotepadPlus><functionList><parser id="sample" displayName="Sample"
      commentExpr="(?s:/\*.*?\*/)|(?m-s://.*?$)">
      <classRange mainExpr="\bclass\s+\w+\s*\{" openSymbole="\{" closeSymbole="\}">
        <className><nameExpr expr="class\s+\K\w+"/></className>
        <function mainExpr="\bfn\s+\w+\s*\([^)]*\)">
          <functionName><funcNameExpr expr="fn\s+\K\w+"/></functionName>
        </function>
      </classRange>
      <function mainExpr="\bfn\s+\w+\s*\([^)]*\)">
        <functionName><nameExpr expr="fn\s+\w+"/><nameExpr expr="\w+$"/></functionName>
      </function>
    </parser></functionList></NotepadPlus>)XML";
    FunctionParser parser; std::string error;
    require(parseFunctionParser(xml,parser,error),error);
    {
        const auto largeXml = xml+"<!--"+std::string(5*1024*1024,'x')+"-->";
        FunctionParser imported;
        require(parseFunctionParser(largeXml,imported,error) && imported.id == "sample",
            "function-list XML exceeds former 4 MiB cutoff");
        const auto path = (root/"large-function.xml").u8string(); write(path,largeXml);
        require(loadFunctionParser(path,imported,error),"large function-list file uses configured budget");
        ResourceLimits small; small.navigationXmlMiB = 1;
        require(!loadFunctionParser(path,imported,error,small) && imported.id == "sample",
            "XML budget rejection preserves previous parser");
    }
    const std::string source = "// fn fake()\r\nclass Box {\n fn run() { /* } fn fake() */ }\n class Child { fn nested() {} }\n}\nfn top("+
        std::string(100000,' ')+") {}\n";
    auto configured = parseDocumentSymbols(source,"custom",&parser);
    require(configured.error.empty() && configured.symbols.size() == 3,"imported class and function rules: "+configured.error);
    require(configured.symbols[0].name == "run" && configured.symbols[0].container == "Box" &&
        configured.symbols[1].name == "nested" && configured.symbols[1].container == "Box" &&
        configured.symbols[2].name == "top" && configured.symbols[2].container.empty(),
        "original outer class scan and independent extraction chains");
    require(serializeFunctionList("sample.cpp",configured.symbols) ==
        "{\"root\":\"sample.cpp\",\"leaves\":[\"top\"],\"nodes\":[{\"name\":\"Box\",\"leaves\":[\"run\",\"nested\"]}]}",
        "function export keeps parsed classes as containers without duplicating class labels as root functions");
    require(!parseFunctionParser("<NotepadPlus><functionList><parser><function mainExpr=\"(\"/></parser></functionList></NotepadPlus>",parser,error) &&
        parser.id == "sample","bad XML regex leaves existing rules intact");
    require(!parseFunctionParser("<NotepadPlus><functionList><parser><unknown/></parser></functionList></NotepadPlus>",parser,error),
        "unknown parser elements are rejected instead of silently ignored");
    FunctionParser multiline;
    require(parseFunctionParser(R"XML(<NotepadPlus><functionList><parser>
      <function mainExpr="(?x) # Match a complete declaration
        \bfn\s+ # declaration keyword
        \K\w+   # name
        (?=\s*\()
      "><functionName><nameExpr expr="\w+"/></functionName></function>
    </parser></functionList></NotepadPlus>)XML",multiline,error),error);
    const auto extended = parseDocumentSymbols("fn named() {}","custom",&multiline);
    require(extended.error.empty() && extended.symbols.size() == 1 && extended.symbols[0].name == "named",
        "original XML extended-mode regex comments retain physical line boundaries");
    for (const auto &encoding : {"UTF-8 BOM","UTF-16 LE","UTF-16 BE","GB18030"}) {
        const std::string decoded = "# 中文😀\r\nclass 中文:\r def run(self):\n  pass\n";
        std::string encoded;
        require(TextEncoding::encode(decoded,encoding,encoded,error),error);
        const auto path = root/("navigator-"+std::to_string(encoded.size())+".py");
        write(path,encoded); DiskDocument::Progress progress;
        auto disk = DiskDocument::open(path.u8string(),(root/"navigator-cache").u8string(),progress,error);
        require(!!disk,error);
        if (disk->encoding() != encoding) require(disk->reinterpretEncoding(encoding,progress,error),error);
        auto parsed = parseDocumentSymbols(*disk,"python",progress);
        require(parsed.error.empty() && parsed.symbols.size() == 1,"encoded disk symbols: "+parsed.error);
        require(parsed.symbols[0].container == "中文" && parsed.symbols[0].name == "run(self)" &&
            parsed.symbols[0].line == 2,"disk line mapping");
        for (const auto &symbol : parsed.symbols) {
            DiskDocument::Location location;
            require(disk->location(symbol.position,location,progress,error) && location.line == symbol.line+1,
                "symbol raw offset agrees with independent document line index");
        }
        disk->discard();
    }
    std::puts("Navigation parser tests passed");
}
