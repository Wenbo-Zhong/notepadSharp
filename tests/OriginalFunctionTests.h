#pragma once
#include "Navigator.h"
#include "BundledFunctions.h"
inline void runOriginalFunctionTests() {
    const auto fixtures = fs::path(__FILE__).parent_path()/"fixtures"/"npp-function-list";
    size_t cases = 0,exact = 0,defaults = 0;
    for (const auto &entry : fs::recursive_directory_iterator(fixtures)) {
        if (entry.path().filename() != "expected.json") continue;
        ++cases;
        const auto relative = entry.path().parent_path().lexically_relative(fixtures);
        const auto language = relative.begin()->u8string();
        std::string expected,bytes,text,encoding,error;
        require(readFileBounded(entry.path().u8string(),1024*1024,expected,error),error);
        require(readFileBounded((entry.path().parent_path()/"input").u8string(),1024*1024,bytes,error),error);
        require(TextEncoding::decode(bytes,text,encoding,error),error);
        const auto key = language == "fortran77" ? "f77" :
            language == "udl-NppExec" ? "udl:NppExec" : language;
        FunctionParser parser;
        const bool loaded = language == "udl-regexGlobalTest" ?
            loadFunctionParser((entry.path().parent_path()/"parser.xml").u8string(),parser,error) :
            parseFunctionParser(bundledFunctionRule(key),parser,error);
        if (language == "fortran77") {
            require(!loaded && !error.empty(),"invalid original Fortran77 parser reports its regex error");
            require(!parseDocumentSymbols(text,key).error.empty(),"invalid default parser reports the same error");
            continue;
        }
        require(loaded,relative.u8string()+": "+error);
        const auto original = parseDocumentSymbols(text,key,&parser);
        require(original.error.empty(),relative.u8string()+": "+original.error);
        auto json = serializeFunctionList("unitTest",original.symbols);
        for (size_t at = 0;(at = json.find("\\r\\n",at)) != std::string::npos;) json.replace(at,4,"\\n");
        if (language == "bash") {
            require(original.symbols.size() == 5 &&
                std::none_of(original.symbols.begin(),original.symbols.end(),[](const auto &symbol) {
                    return symbol.name == "setenv";
                }),"Bash retains documented source/fixture boundary conflict without claiming an exact pass");
        } else {
            require(json == expected,relative.u8string()+" exact original names, class groups and discovery order");
            ++exact;
        }
        if (language != "udl-regexGlobalTest") {
            const auto standard = parseDocumentSymbols(text,key);
            require(standard.error.empty() && serializeFunctionList("unitTest",standard.symbols) ==
                serializeFunctionList("unitTest",original.symbols),relative.u8string()+" default selects the pinned parser");
            ++defaults;
        }
    }
    require(cases == 46 && exact == 44 && defaults == 44,"complete pinned fixture set is exercised");
    FunctionParser parser; std::string error;
    require(parseFunctionParser(R"XML(<NotepadPlus><functionList><parser id="boundary">
        <function mainExpr="TASK\s+\K\w+"/></parser></functionList></NotepadPlus>)XML",parser,error),error);
    auto result = parseDocumentSymbols("TASK first\nTASK last","test",&parser);
    require(result.error.empty() && result.symbols.size() == 1 && result.symbols[0].name == "first",
        "original function scan omits a match ending at the scope end");
    result = parseDocumentSymbols("TASK first\nTASK last\n","test",&parser);
    require(result.error.empty() && result.symbols.size() == 2 && result.symbols[1].name == "last",
        "a trailing character makes the final declaration eligible");
    require(parseFunctionParser(R"XML(<NotepadPlus><functionList><parser id="independent">
        <function mainExpr="TYPE\s+\w+">
          <functionName><nameExpr expr="does_not_match"/></functionName>
          <className><nameExpr expr="TYPE\s+\K\w+"/></className>
        </function></parser></functionList></NotepadPlus>)XML",parser,error),error);
    result = parseDocumentSymbols("TYPE Group\n","test",&parser);
    require(result.error.empty() && result.symbols.size() == 1 && result.symbols[0].name.empty() &&
        result.symbols[0].container == "Group","original name and class extraction are independent");
    std::puts("Original function fixtures: 44 exact, Bash boundary conflict, Fortran77 parser error");
}
