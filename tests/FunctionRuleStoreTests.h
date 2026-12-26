#pragma once
#include "FunctionRuleStore.h"
#include "BundledFunctions.h"
inline void runFunctionRuleStoreTests(const fs::path &root) {
    const auto source = root/"function-map-source",store = root/"function-map-store";
    fs::create_directories(source); fs::create_directories(store);
    const auto mapPath = source/"overrideMap.xml";
    const std::string rule = R"XML(<NotepadPlus><functionList><parser id="tasks">
        <function mainExpr="task\s+\K\w+"/></parser></functionList></NotepadPlus>)XML";
    const std::string originalMap = R"XML(<NotepadPlus><functionList><associationMap>
        <association langID="22" id="first.xml"/>
        <association langID="22" id="tasks.xml"/>
        <association userDefinedLangName="任务语言" id="tasks.xml"/>
        <association userDefinedLangName="任务语言" id="ignored.xml"/>
        <association langID="2" id="tasks.xml"/>
        <association langID="3" id="tasks.xml"/>
        <association langID="4" id="tasks.xml"/>
        <association langID="5" id="tasks.xml"/>
        <association langID="7" id="tasks.xml"/>
        <association langID="16" id="tasks.xml"/>
        <association langID="55" id="tasks.xml"/>
        <association langID="31" id="tasks.xml"/>
        <association langID="86" id="tasks.xml"/>
        </associationMap></functionList></NotepadPlus>)XML";
    write(mapPath,originalMap); write(source/"tasks.xml",rule);
    std::string error,retained;
    std::vector<FunctionAssociation> associations;
    require(parseFunctionAssociations(originalMap,associations,error),error);
    require(associations.size() == 11 && associations[0].file == "tasks.xml" &&
        associations[1].file == "tasks.xml","original numeric last-wins and named UDL first-wins precedence");
    std::vector<FunctionAssociation> negative;
    require(parseFunctionAssociations(R"XML(<NotepadPlus><functionList><associationMap>
        <association langID="-1" userDefinedLangName="任务语言" id="tasks.xml"/>
        </associationMap></functionList></NotepadPlus>)XML",negative,error) &&
        negative.size() == 1 && negative[0].languageId == -1 && negative[0].userLanguage == "任务语言",
        "original negative language sentinel preserves named UDL associations");
    require(importFunctionAssociations(mapPath.u8string(),store.u8string(),true,error),error);
    require(readFileBounded((store/"overrideMap.xml").u8string(),1024*1024,retained,error),error);
    require(retained.find("imported-") != std::string::npos,"import publishes copied rules through the original map format");
    size_t files = 0;
    for (const auto &entry : fs::directory_iterator(store)) if (entry.path().filename() != "overrideMap.xml") ++files;
    require(files == 1,"one shared rule is stored once for all effective associations");
    fs::remove_all(source); // Successful imports are independent of the source directory.
    for (const auto &language : {"python","udl:任务语言","c","cpp","csharp","objc","rc","asp","jsp","scheme","json5"}) {
        std::shared_ptr<FunctionParser> parser;
        require(loadConfiguredFunctionParser(store.u8string(),language,parser,error) && parser,error);
        const auto result = parseDocumentSymbols("task Imported\n",language,parser.get());
        require(result.error.empty() && result.symbols.size() == 1 && result.symbols[0].name == "Imported",
            std::string("numeric/name association correctly selects ")+language);
    }
    std::shared_ptr<FunctionParser> parser;
    require(loadConfiguredFunctionParser(store.u8string(),"python",parser,error),error);
    const auto previous = parser;
    std::string storedFile;
    require(parseFunctionAssociations(retained,associations,error),error);
    storedFile = associations[0].file;
    write(store/storedFile,"<broken/>");
    require(!loadConfiguredFunctionParser(store.u8string(),"python",parser,error) && !error.empty() && parser == previous,
        "invalid associated XML reports an error and does not replace the supplied parser");
    fs::remove(store/storedFile);
    require(!loadConfiguredFunctionParser(store.u8string(),"python",parser,error) && !error.empty(),
        "missing explicit mapping does not silently use a default parser");
    write(store/storedFile,rule);
    fs::create_directories(source);
    write(mapPath,R"XML(<NotepadPlus><functionList><associationMap>
        <association langID="22" id="missing.xml"/></associationMap></functionList></NotepadPlus>)XML");
    require(!importFunctionAssociations(mapPath.u8string(),store.u8string(),true,error),"missing source rule rejects import");
    std::string after;
    require(readFileBounded((store/"overrideMap.xml").u8string(),1024*1024,after,error) && after == retained,
        "failed import preserves the entire previous association map");
    write(mapPath,originalMap); write(source/"tasks.xml",rule);
    require(!importFunctionAssociations(mapPath.u8string(),store.u8string(),false,error),"read-only store rejects map changes");
    require(!setConfiguredFunctionRule(store.u8string(),"python",&rule,false,error),"read-only store rejects single-rule changes");
    require(setConfiguredFunctionRule(store.u8string(),"python",nullptr,true,error),error);
    require(loadConfiguredFunctionParser(store.u8string(),"python",parser,error) && !parser,"reset removes only this language mapping");
    require(loadConfiguredFunctionParser(store.u8string(),"udl:任务语言",parser,error) && parser,
        "reset preserves a rule shared by another language");
    require(fs::exists(store/storedFile),"reset never deletes a shared imported rule");
    require(setConfiguredFunctionRule(store.u8string(),"python",&rule,true,error),error);
    require(loadConfiguredFunctionParser(store.u8string(),"python",parser,error) && parser && parser->id == "tasks",
        "single language import remains available after map migration");
    require(loadConfiguredFunctionParser(store.u8string(),"java",parser,error) && !parser,
        "unmapped language uses its existing packaged default");
    write(store/"csharp.xml",rule); write(store/"cs.xml",rule);
    require(setConfiguredFunctionRule(store.u8string(),"csharp",nullptr,true,error),error);
    require(!fs::exists(store/"cs.xml") && !fs::exists(store/"csharp.xml") &&
        loadConfiguredFunctionParser(store.u8string(),"csharp",parser,error) && !parser,
        "reset clears native and legacy filenames without leaving a hidden alias override");
    const auto old = associations;
    for (const auto &node : {
        R"XML(<association langID="999" id="tasks.xml"/>)XML",
        R"XML(<association langID="15" id="tasks.xml"/>)XML",
        R"XML(<association langID="x" id="tasks.xml"/>)XML",
        R"XML(<association id="../tasks.xml" langID="22"/>)XML",
        R"XML(<association id="/tasks.xml" langID="22"/>)XML",
        R"XML(<association id="tasks.xml"/>)XML"}) {
        require(!parseFunctionAssociations(std::string("<NotepadPlus><functionList><associationMap>")+node+
            "</associationMap></functionList></NotepadPlus>",associations,error) && associations.size() == old.size(),
            "invalid mapping rejects the whole parse without partial replacement");
    }
    write(mapPath,R"XML(<NotepadPlus><functionList><associationMap>
        <association langID="22" id="python.xml"/></associationMap></functionList></NotepadPlus>)XML");
    require(importFunctionAssociations(mapPath.u8string(),store.u8string(),true,error),error);
    require(loadConfiguredFunctionParser(store.u8string(),"python",parser,error) && parser &&
        parser->functions[0].expression != "task\\s+\\K\\w+","mapped shipped file resolves by its exact filename");
    require(bundledFunctionFile("fortran77.xml") == bundledFunctionRule("f77") &&
        bundledFunctionFile("f77.xml").empty() && bundledFunctionFile("props.xml").empty(),
        "file resolution does not silently reinterpret missing filenames as language aliases");
    write(mapPath,R"XML(<NotepadPlus><functionList><associationMap>
        <association langID="59" id="fortran77.xml"/></associationMap></functionList></NotepadPlus>)XML");
    require(readFileBounded((store/"overrideMap.xml").u8string(),1024*1024,retained,error),error);
    const auto malformed = source/"fortran77.xml";
    write(malformed,R"XML(<NotepadPlus><functionList><parser id="invalid" commentExpr="(?m-s:(?:!|^[Cc*].*$)">
        <function mainExpr="foo"/></parser></functionList></NotepadPlus>)XML");
    require(!importFunctionAssociations(mapPath.u8string(),store.u8string(),true,error) && !error.empty(),
        "invalid user-supplied Fortran77 regex is not repaired or replaced by the bundled rule");
    require(readFileBounded((store/"overrideMap.xml").u8string(),1024*1024,after,error) && after == retained,
        "invalid mapped regex leaves previous mapping intact");
    fs::remove(malformed);
    require(importFunctionAssociations(mapPath.u8string(),store.u8string(),true,error),error);
    require(loadConfiguredFunctionParser(store.u8string(),"f77",parser,error) && parser,
        "the bundled Fortran77 rule is usable from overrideMap");
    require(readFileBounded((store/"overrideMap.xml").u8string(),1024*1024,retained,error),error);
    const auto blocked = root/"function-map-blocked";
    fs::create_directories(blocked/"overrideMap.xml");
    write(mapPath,originalMap);
    require(!importFunctionAssociations(mapPath.u8string(),blocked.u8string(),true,error),
        "unwritable map target rejects publication");
    size_t staged = 0; for (const auto &entry : fs::directory_iterator(blocked)) ++staged;
    require(staged == 1,"failed map publication removes newly staged copies");
    const auto large = source/"large.xml",large2 = source/"large2.xml";
    write(large,"<NotepadPlus><!--"+std::string(600*1024,'x')+
        "--><functionList><parser id=\"large\"><function mainExpr=\"task\\s+\\K\\w+\"/></parser></functionList></NotepadPlus>");
    write(large2,"<NotepadPlus><!--"+std::string(600*1024,'y')+
        "--><functionList><parser id=\"large2\"><function mainExpr=\"task\\s+\\K\\w+\"/></parser></functionList></NotepadPlus>");
    write(mapPath,R"XML(<NotepadPlus><functionList><associationMap><association langID="22" id="large.xml"/>
        <association langID="3" id="large2.xml"/></associationMap></functionList></NotepadPlus>)XML");
    ResourceLimits low; low.navigationXmlMiB = 1;
    require(!importFunctionAssociations(mapPath.u8string(),store.u8string(),true,error,low) &&
        error.find("总量") != std::string::npos,"aggregate imported rules respect an adjustable XML budget");
    require(readFileBounded((store/"overrideMap.xml").u8string(),1024*1024,after,error) && after == retained,
        "aggregate budget failure preserves the previous map");
    require(navigationLanguage("file.mm","cpp") == "objc" && navigationLanguage("file.rc","cpp") == "rc" &&
        navigationLanguage("file.asp","hypertext") == "asp" && navigationLanguage("file.jsp","hypertext") == "jsp" &&
        navigationLanguage("file.scm","lisp") == "scheme" && navigationLanguage("file.json5","json") == "json5",
        "shared lexer language routing preserves original map identities");
    std::puts("Function association store tests passed");
}
