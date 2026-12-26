#pragma once
#include "BinaryClipboardTests.h"
#include <wx/modalhook.h>

template<class Await>
inline void runRemainingParityTests(const std::filesystem::path &root,wxWindow *parent,const Await &await) {
    runBinaryClipboardTests(root,parent,await);
    std::string error;
    {
        struct SummaryHost : TestHost {
            NativeMessage summary;
            void alertMessage(const NativeMessage &message) override { summary = message; }
        } host;
        App app(host); host.observer = &app; app.start();
        auto settings = app.settings();
        const std::pair<const char *,const char *> labels[] = {
            {"summary","Translated summary"},{"summary-nbchar","Characters:"},{"summary-nbword","Words:"},
            {"summary-nbline","Lines:"},{"summary-nbbyte","Length:"},
            {"summary-nbsel1"," chars ("},{"summary-nbsel2"," bytes) in "},{"summary-nbrange"," ranges"}
        };
        for (const auto &[key,value] : labels) settings.dialogTranslations[std::string("MiscStrings/")+key].attributes["value"] = value;
        require(app.setSettings(settings),"apply original summary miscellaneous labels");
        host.text(u8"foo,bar\r\n中😀\tend");
        host.sci(SCI_SETMULTIPLESELECTION,1); host.sci(SCI_SETSELECTION,0,3); host.sci(SCI_ADDSELECTION,16,9);
        app.onCommand(CmdStatistics);
        require(host.summary.title == "Translated summary" &&
            host.summary.body == "Characters:13\nWords:4\nLines:2\nLength:20\n5 chars (10 bytes) in 2 ranges",
            "actual ordinary summary uses original delimiters, excludes document EOL and totals all selected ranges");
        host.sci(SCI_CLEARSELECTIONS); host.sci(SCI_SETSEL,0,0); app.onCommand(CmdStatistics);
        require(host.summary.body.find("0 chars (0 bytes) in 0 ranges") != std::string::npos,
            "ordinary summary reports no selection for an empty caret");
        host.text("abcd\n1234"); host.sci(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
        host.sci(SCI_SETRECTANGULARSELECTIONANCHOR,1); host.sci(SCI_SETRECTANGULARSELECTIONCARET,8);
        app.onCommand(CmdStatistics);
        require(host.summary.body.find("4 chars (4 bytes) in 1 ranges") != std::string::npos,
            "ordinary rectangle sums row pieces and reports one selected area");
        const std::string encodedText = u8"中😀\r\nfoo";
        for (const auto &encoding : {"UTF-8","UTF-16 LE","UTF-16 BE"}) {
            std::string bytes;
            const auto path = root/(std::string("summary-original-")+encoding+".txt");
            require(TextEncoding::encode(encodedText,encoding,bytes,error) && writeFileAtomic(path.u8string(),bytes,error),
                "write original encoding summary fixture");
            app.openPath(path.u8string()); host.sci(SCI_SETEOLMODE,SC_EOL_CRLF); host.sci(SCI_SETSEL,0,host.sci(SCI_GETLENGTH));
            app.onCommand(CmdStatistics);
            const bool utf8 = std::string(encoding) == "UTF-8";
            require(host.summary.body.find(utf8 ? "Characters:5\n" : "Characters:10\n") != std::string::npos &&
                host.summary.body.find(utf8 ? "5 chars (12 bytes) in 1 ranges" : "20 chars (12 bytes) in 1 ranges") != std::string::npos,
                "actual ordinary summary follows original UTF8 versus Unicode-mode internal byte branches");
            const auto times = summaryFileTimes(path.u8string());
            require(times.exists && !times.modified.empty() && host.summary.body.find(path.u8string()) != std::string::npos &&
                host.summary.body.find(times.modified) != std::string::npos,
                "actual file summary displays live original path and local modification time");
#ifdef __APPLE__
            require(!times.created.empty() && host.summary.body.find(times.created) != std::string::npos,
                "actual macOS file summary displays filesystem birth time");
#endif
        }
        require(summaryNumber(1234567890) == "1,234,567,890" && summaryNumber(0) == "0",
            "summary uses original comma grouping for all numeric fields");
        for (const auto &encoding : {"Big5","GBK","Windows-1252"}) {
            const std::string text = std::string(encoding) == "Windows-1252" ? u8"é\r\nfoo" : u8"中\r\nfoo";
            for (int scenario = 0;scenario < 2;++scenario) {
                const auto path = root/(std::string("summary-charset-")+encoding+"-"+std::to_string(scenario)+".txt");
                const auto content = scenario ? std::string("ab__xyz\n") : text;
                std::string bytes;
                require(TextEncoding::encode(content,encoding,bytes,error) && writeFileAtomic(path.u8string(),bytes,error),
                    "write explicit original charset summary fixture");
                app.openPath(path.u8string());
                int command = 0;
                for (int id = CmdOriginalEncodingBase;id <= CmdOriginalEncodingBase+68;++id) {
                    const auto action = nppEncodingCommand(id,settings);
                    if (action.reload && action.encoding == encoding) { command = id; break; }
                }
                require(command != 0,"original charset has actual reload menu command");
                app.onCommand(static_cast<Command>(command));
                host.sci(SCI_SETEOLMODE,SC_EOL_CRLF); host.sci(SCI_SETMULTIPLESELECTION,1);
                host.sci(SCI_CLEARSELECTIONS); host.sci(SCI_SETSELECTION,scenario ? 2 : content.size(),0);
                if (scenario) host.sci(SCI_ADDSELECTION,7,4);
                app.onCommand(CmdStatistics);
                const std::string selected = "4 chars ("+std::to_string(scenario ? 5 : content.size())+" bytes)";
                require(host.summary.body.find(scenario ? "Characters:7\n" : "Characters:4\n") != std::string::npos &&
                    host.summary.body.find(selected) != std::string::npos,
                    "actual original charset command uses UTF8 summary including first selected segment per physical line");
                DiskEditorFrame frame(parent,path.u8string(),(root/(std::string("summary-charset-cache-")+encoding+
                    "-"+std::to_string(scenario))).u8string(),false,false,0,1,&app);
                frame.Show(); await(frame); frame.reinterpretAs(encoding,true); await(frame);
                auto *editor = frame.editor(); editor->send(SCI_SETEOLMODE,SC_EOL_CRLF);
                editor->send(SCI_SETMULTIPLESELECTION,1); editor->send(SCI_CLEARSELECTIONS);
                editor->send(SCI_SETSELECTION,scenario ? 2 : content.size(),0);
                if (scenario) editor->send(SCI_ADDSELECTION,7,4);
                TextStatistics value; bool reported = false;
                frame.computeStatistics([&](const TextStatistics &stats,uint64_t,const std::string &failure) {
                    require(failure.empty(),"explicit charset paged summary completes"); value = stats; reported = true;
                }); await(frame);
                require(reported && value.summarySelectedKnown && value.summarySelectedCharacters == 4,
                    "paged explicit charset computes original UTF8 selected-character semantics");
                struct CharsetSummaryHook : wxModalDialogHook {
                    std::string body;
                    int Enter(wxDialog *dialog) override {
                        auto *message = dynamic_cast<wxMessageDialog *>(dialog);
                        require(message != nullptr,"explicit charset summary opens actual native message window");
                        body = std::string(message->GetMessage().utf8_string()); return wxID_OK;
                    }
                } hook;
                hook.Register(); frame.dispatchCommand(CmdStatistics); await(frame);
                require(hook.body.find(selected) != std::string::npos,
                    "actual paged charset summary displays original UTF8 selected-character count");
                const_cast<DiskDocument *>(frame.document())->discard();
            }
        }
        require(!summaryFileTimes((root/"missing-summary-file").u8string()).exists,
            "missing summary file does not invent filesystem metadata");
        app.onCommand(CmdNew); host.text("ab__xyz\n");
        host.sci(SCI_SETMULTIPLESELECTION,1); host.sci(SCI_SETSELECTION,2,0); host.sci(SCI_ADDSELECTION,7,4);
        uint64_t originalSelectedCharacters = 0;
        for (intptr_t n = 0;n < host.sci(SCI_GETSELECTIONS);++n) {
            const auto first = host.sci(SCI_LINEFROMPOSITION,host.sci(SCI_GETSELECTIONNSTART,n));
            const auto last = host.sci(SCI_LINEFROMPOSITION,host.sci(SCI_GETSELECTIONNEND,n));
            for (auto line = first;line <= last;++line) {
                const auto begin = host.sci(SCI_GETLINESELSTARTPOSITION,line),end = host.sci(SCI_GETLINESELENDPOSITION,line);
                if (begin >= 0) originalSelectedCharacters += host.sci(SCI_COUNTCHARACTERS,begin,end);
            }
        }
        app.onCommand(CmdStatistics);
        require(originalSelectedCharacters == 4 && host.summary.body.find("4 chars (5 bytes) in 2 ranges") != std::string::npos,
            "actual UTF8 summary follows original first selected segment per line for same-line multiple selections");
        for (int scenario = 0;scenario < 2;++scenario) {
            const auto path = root/("summary-selected-paged-"+std::to_string(scenario)+".txt");
            const std::string text = scenario ? u8"中😀\r\nfoo" : "ab__xyz\n";
            require(writeFileAtomic(path.u8string(),text,error),"write original UTF8 paged selection summary fixture");
            DiskEditorFrame frame(parent,path.u8string(),(root/("summary-selected-cache-"+std::to_string(scenario))).u8string(),
                false,false,0,1,&app);
            frame.Show(); await(frame);
            auto *editor = frame.editor(); editor->send(SCI_SETMULTIPLESELECTION,1);
            editor->send(SCI_SETSELECTION,scenario ? text.size() : 2,0);
            if (!scenario) editor->send(SCI_ADDSELECTION,7,4);
            TextStatistics value; bool reported = false;
            frame.computeStatistics([&](const TextStatistics &stats,uint64_t,const std::string &failure) {
                require(failure.empty(),"original UTF8 paged selection summary completes"); value = stats; reported = true;
            }); await(frame);
            require(reported && value.summarySelectedKnown && value.summarySelectedCharacters == (scenario ? 5 : 4) &&
                value.selectedUtf8Bytes == (scenario ? 12 : 5),
                "actual paged UTF8 summary preserves original first-segment and no-EOL selection semantics");
            struct SelectedSummaryHook final : wxModalDialogHook {
                std::string body; int enters = 0;
                int Enter(wxDialog *dialog) override {
                    auto *message = dynamic_cast<wxMessageDialog *>(dialog);
                    require(message != nullptr,"UTF8 paged summary opens actual native window");
                    body = std::string(message->GetMessage().utf8_string()); ++enters; return wxID_OK;
                }
            } hook;
            hook.Register(); frame.dispatchCommand(CmdStatistics); await(frame);
            require(hook.enters == 1 && hook.body.find(scenario ? "5 chars (12 bytes) in 1 ranges" : "4 chars (5 bytes) in 2 ranges") != std::string::npos,
                "actual paged summary displays original selected-character totals");
        }
    }
    {
        TestHost host; App app(host); host.observer = &app; app.start();
        const std::vector<std::tuple<Command,std::string,std::string>> cases = {
            {CmdProperCaseForce,"dON'T l’été foo42BAR","Don't L’été Foo42bar"},
            {CmdProperCaseBlend,"dON'T fooBAR","DON'T FooBAR"},
            {CmdSentenceCaseForce,"hELLO. wORLD v1.2X!next\nsingle\n\nnEW i am","Hello. World v1.2x!next\nsingle\n\nNew I am"},
            {CmdSentenceCaseBlend,"hELLO. wORLD","HELLO. WORLD"},
            {CmdInvertCase,"aB Éé 中😀","Ab éÉ 中😀"}
        };
        for (const auto &[command,input,expected] : cases) {
            host.text(input.c_str()); host.sci(SCI_SETSEL,input.size(),0);
            app.onCommand(command);
            require(host.text() == expected,"original case conversion rules");
            require(host.sci(SCI_GETCURRENTPOS) == 0 && host.sci(SCI_GETANCHOR) == static_cast<intptr_t>(expected.size()),
                "case conversion preserves reverse selection");
            app.onCommand(CmdUndo); require(host.text() == input,"case conversion is one undo");
        }
        host.text("AbC 12中😀"); host.sci(SCI_SETSEL,0,host.sci(SCI_GETLENGTH)); app.onCommand(CmdRandomCase);
        require(host.text().substr(3) == " 12中😀","random case changes letters only");
        host.text("abc"); host.sci(SCI_GOTOPOS,1); app.onCommand(CmdProperCaseForce);
        require(host.text() == "abc","case conversion without selection is unchanged");
        const auto path = root/"original-comments.cpp"; { std::ofstream out(path,std::ios::binary); out << "// one\n two\n\nthree\n"; }
        app.openPath(path.u8string());
        require(host.text() == "// one\n two\n\nthree\n","open language comment fixture");
        host.sci(SCI_SETSEL,0,host.sci(SCI_GETLENGTH)); app.onCommand(CmdToggleComment);
        require(host.text() == "one\n // two\n\n// three\n","mixed comment selection toggles every line");
        app.onCommand(CmdUncommentLine);
        require(host.text() == "one\n two\n\nthree\n","explicit uncomment ignores ordinary lines");
        host.sci(SCI_SETSEL,0,3); app.onCommand(CmdStreamComment);
        require(host.text().find("/* one */") == 0 && app.activeSelection() == "one","stream comment keeps inner selection");
        host.sci(SCI_GOTOPOS,4); app.onCommand(CmdStreamUncomment);
        require(host.text() == "one\n two\n\nthree\n","stream uncomment finds enclosing pair around caret");
        DiskDocument::Progress progress;
        auto disk = DiskDocument::open(path.u8string(),(root/"comments-core-cache").u8string(),progress,error);
        require(bool(disk),"open stream comment disk fixture");
        DiskTransformRequest request; request.lexer = "cpp"; request.command = CmdToggleComment; request.end = disk->size();
        DiskDocument::Match range;
        require(disk->transform(request,range,progress,error),"disk mixed comments transform");
        std::string actual;
        require(disk->readText(0,disk->size(),1024,actual,progress,error) && actual == "one\n // two\n\n// three\n",
            "ordinary and disk mixed line comments agree");
        request.command = CmdStreamComment; request.begin = 0; request.end = 3;
        require(disk->transform(request,range,progress,error),"disk stream insert");
        request.command = CmdStreamUncomment; request.begin = request.end = 4;
        require(disk->transform(request,range,progress,error) &&
            disk->readText(0,disk->size(),1024,actual,progress,error) && actual == "one\n // two\n\n// three\n",
            "disk stream uncomment finds pair outside empty selection");
        disk->discard();
    }
    {
        TestHost host; App app(host); host.observer = &app; app.start();
        auto custom = std::make_shared<CustomLanguage>(); custom->name = "原版注释"; custom->extensions = "custom";
        custom->lineComment = "##"; custom->blockOpen = "(*"; custom->blockClose = "*)";
        SyntaxConfiguration configuration; configuration.lexer = "notepadsharp_custom"; configuration.custom = custom;
        MacroStep step; step.kind = 1; step.message = CmdCommentLine;
        host.text("text"); host.sci(SCI_SETSEL,0,4);
        require(App::executeEditorMacro(step,[&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); },
            "source.txt",app.settings(),error,&configuration) && host.text() == "## text",
            "borrowed macro uses current custom-language comment syntax");
        step.message = CmdStreamComment; host.text("text"); host.sci(SCI_SETSEL,0,4);
        require(App::executeEditorMacro(step,[&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); },
            "source.txt",app.settings(),error,&configuration) && host.text() == "(* text *)",
            "borrowed macro preserves current custom-language block comments");
        const std::string input = "one\n"+std::string(70000,' ')+"\ntwo\n";
        for (const auto &codec : {"UTF-8","UTF-16 LE","UTF-16 BE"}) {
            std::string encoded;
            require(TextEncoding::encode(input,codec,encoded,error),"encode cross-page custom comment input");
            const auto path = (root/("selected-language-"+std::string(codec)+".txt")).u8string();
            require(writeFileAtomic(path,encoded,error),"write cross-page comment fixture");
            DiskEditorFrame frame(parent,path,(root/"selected-language-cache").u8string(),false,false,0,1,&app);
            frame.Show(); await(frame); frame.rebuildSyntax(configuration); await(frame);
            frame.setSelection(frame.document()->contentStart(),frame.document()->size()); await(frame);
            frame.dispatchCommand(CmdCommentLine); await(frame);
            DiskDocument::Progress progress; std::string text;
            require(frame.document()->readText(frame.document()->contentStart(),frame.document()->size(),1024*1024,text,progress,error) &&
                text == "## one\n"+std::string(70000,' ')+"\n## two\n",
                "cross-page comments follow selected language rather than file extension");
            frame.dispatchCommand(CmdUndo); await(frame);
            require(frame.document()->readText(frame.document()->contentStart(),frame.document()->size(),1024*1024,text,progress,error) &&
                text == input,"cross-page custom comment is one undo");
            frame.setSelection(frame.document()->contentStart(),frame.document()->contentStart()+6); await(frame);
            frame.dispatchCommand(CmdStreamComment); await(frame);
            require(frame.document()->readText(frame.document()->contentStart(),frame.document()->size(),1024*1024,text,progress,error) &&
                text.find("(* ") == 0 && text.find(" *)") != std::string::npos,
                "stream comments keep selected custom syntax across encoded disk transforms");
            const_cast<DiskDocument *>(frame.document())->discard();
        }
    }
    Workspace workspace;
    {
        Workspace names; std::string chinese;
        for (int n = 0;n < 100;++n) chinese += "名";
        require(names.addProject(chinese,error) && names.renameProject(0,chinese+"新",error),
            "project name within original UTF16 range is not rejected by old 256 UTF8-byte cap");
        const auto file = (root/"unicode-project.xml").u8string();
        require(names.save(file,error),"save multibyte project name");
        Workspace restored;
        require(restored.load(file,error) && restored.projects().size() == 1 &&
            restored.projects()[0].name == chinese+"新","Unicode project name round trips completely");
        auto budget = names.resourceLimits(); budget.workspaceMiB = 1; names.setResourceLimits(budget);
        const auto retainedName = names.projects()[0].name;
        require(!names.renameProject(0,std::string(1024*1024,'x'),error) &&
            names.projects()[0].name == retainedName,"oversize project rename obeys metadata budget atomically");
    }
    for (int i = 0;i < 70;++i)
        require(workspace.addProject("project-"+std::to_string(i),error),"workspace accepts more than 64 projects");
    for (int i = 0;i < 300;++i)
        require(workspace.addRoot(0,(root/("directory-"+std::to_string(i))).u8string(),error),"workspace accepts more than 256 roots");
    const auto workspacePath = (root/"expanded-workspace.xml").u8string();
    Workspace loaded;
    require(workspace.save(workspacePath,error) && loaded.load(workspacePath,error) &&
        loaded.projects().size() == 70 && loaded.projects()[0].roots.size() == 300,"expanded workspace survives save and load");
    ResourceLimits limits; limits.workspaceMiB = 1;
    workspace.setResourceLimits(limits);
    int added = 0;
    for (;added < 10000;++added)
        if (!workspace.addProject(std::string(200,'n')+std::to_string(added),error)) break;
    require(added > 64 && added < 10000,"workspace stops at memory budget rather than project count");
    const auto retained = workspace.projects().size();
    limits.workspaceMiB = 2; workspace.setResourceLimits(limits);
    require(workspace.addProject("after-budget-increase",error) && workspace.projects().size() == retained+1,
        "raising workspace budget permits the rejected operation");

    MacroStep move; move.message = SCI_CHARLEFT;
    std::vector<MacroStep> deep(10001,move);
    require(App::validateMacroSteps(deep),"macro has no fixed 10000-step recording limit");
    MacroStep text; text.message = SCI_REPLACESEL; text.text = std::string(5*1024*1024,'x');
    limits.macroMemoryMiB = 1;
    require(!App::validateMacroSteps({text},limits),"macro memory budget rejects complete oversized action");
    limits.macroMemoryMiB = 8;
    require(App::validateMacroSteps({text},limits),"macro text over old 4 MiB limit works with raised budget");
    TestHost host; host.configPath = (root/"remaining-macro-state").u8string();
    App app(host); host.observer = &app; app.start();
    for (int i = 0;i < 70;++i) require(app.saveNamedMacro("macro-"+std::to_string(i),{move}),"shared macro library accepts more than 64 macros");
    require(app.macroNames().size() == 70,"shared macro library stores all names");
    host.text(std::string(10005,'x').c_str()); host.sci(SCI_GOTOPOS,10005);
    require(app.runNamedMacro("macro-0",10005) && host.sci(SCI_GETCURRENTPOS) == 0,
        "macro repetition beyond old 10000 limit follows configured action budget");
    host.text("abc"); app.onCommand(CmdMacroStart);
    for (int i = 0;i < 10005;++i) host.sci(SCI_CHARLEFT);
    app.onCommand(CmdMacroStop);
    std::vector<MacroStep> recorded;
    require(app.saveNamedMacro("deep-recording") && app.namedMacro("deep-recording",recorded) && recorded.size() == 10005,
        "real Scintilla recording preserves more than 10000 movement actions");
    {
        TestHost reader; reader.configPath = host.configPath; App reopened(reader); reopened.start();
        require(reopened.macroNames().size() == 71,"expanded shared macro library reloads all entries");
    }
    std::string words;
    for (int i = 0;i < 20000;++i) words += "budget"+std::to_string(i)+std::string(65,'x')+' ';
    const TextEncoding::ByteReader wordReader = [&](uint64_t pos,size_t n,std::string &bytes,std::string &) {
        bytes = words.substr(static_cast<size_t>(pos),n); return true;
    };
    std::vector<std::string> candidates{"unchanged"}; DiskDocument::Progress wordProgress;
    limits.completionMemoryMiB = 1;
    require(!documentWordCandidates(wordReader,words.size(),"budget","",limits,wordProgress,candidates,error) &&
        candidates == std::vector<std::string>{"unchanged"},"candidate memory failure publishes no partial list");
    limits.completionMemoryMiB = 8;
    require(documentWordCandidates(wordReader,words.size(),"budget","",limits,wordProgress,candidates,error) &&
        candidates.size() == 20000,"raised completion budget publishes every candidate");
    wordProgress.cancel = true; candidates = {"unchanged"};
    require(!documentWordCandidates(wordReader,words.size(),"budget","",limits,wordProgress,candidates,error) &&
        candidates == std::vector<std::string>{"unchanged"},"cancelled completion preserves old result");

    const auto xmlPath = (root/"shortcuts.xml").u8string();
    const std::string xml = R"XML(<?xml version="1.0" encoding="UTF-8"?>
<NotepadPlus><Macros>
<Macro name="Unicode edit"><Action type="1" message="2170" wParam="0" lParam="0" sParam="中😀"/><Action type="2" message="0" wParam="42016" lParam="0" sParam=""/></Macro>
<Macro name="Regex replace">
<Action type="3" message="1700" wParam="0" lParam="0" sParam=""/>
<Action type="3" message="1601" wParam="0" lParam="0" sParam="([a-z])([0-9])"/>
<Action type="3" message="1625" wParam="0" lParam="2" sParam=""/>
<Action type="3" message="1602" wParam="0" lParam="0" sParam="$1[$2]"/>
<Action type="3" message="1702" wParam="0" lParam="770" sParam=""/>
<Action type="3" message="1701" wParam="0" lParam="1609" sParam=""/>
</Macro></Macros><UserDefinedCommands/></NotepadPlus>)XML";
    require(writeFileAtomic(xmlPath,xml,error),"create original-format shortcuts fixture");
    std::vector<NamedMacro> imported;
    require(App::readMacroFile(xmlPath,imported,error) && imported.size() == 2 &&
        imported[0].steps[0].text == "中😀" && imported[1].steps.size() == 1 &&
        imported[1].steps[0].query.regex && !imported[1].steps[0].query.unicode,
        "XML import decodes Unicode entities and folds original search state into one semantic action");
    require(app.saveNamedMacro("original-regex",imported[1].steps),"persist original search macro");
    host.text("a1 b2"); require(app.runNamedMacro("original-regex") && host.text() == "a[1] b[2]",
        "original regex macro executes in ordinary editor");
    auto unsupported = xml; const auto command = unsupported.find("42016");
    unsupported.replace(command,5,"49999");
    require(writeFileAtomic(xmlPath,unsupported,error) && !App::readMacroFile(xmlPath,imported,error) &&
        imported.size() == 2 && imported[0].name == "Unicode edit" && error.find("49999") != std::string::npos,
        "unsupported XML command leaves previously imported macros intact and identifies action");

    const auto macroPath = root/"original-macro.txt";
    const std::string macroInput = "a1\n"+std::string(70000,' ')+"\nb2\n";
    { std::ofstream out(macroPath,std::ios::binary); out << macroInput; }
    DiskEditorFrame macro(parent,macroPath.u8string(),(root/"original-macro-cache").u8string(),false,false,0,1,&app);
    macro.Show(); await(macro);
    require(macro.setMacro(imported[1].steps),"original search macro loads into paged editor");
    macro.playMacro(); await(macro);
    std::string actual;
    DiskDocument::Progress macroProgress;
    require(macro.document()->readText(0,macro.document()->size(),1024*1024,actual,macroProgress,error),"read original XML macro output");
    if (!macro.macroError().empty() || actual != "a[1]\n"+std::string(70000,' ')+"\nb[2]\n")
        throw std::runtime_error("original regex macro output: "+macro.macroError()+" bytes="+std::to_string(actual.size())+
            " prefix="+actual.substr(0,20)+" suffix="+actual.substr(actual.size() > 20 ? actual.size()-20 : 0));
    macro.dispatchCommand(CmdUndo); await(macro);
    require(macro.document()->readText(0,macro.document()->size(),1024*1024,actual,macroProgress,error) && actual == macroInput,
        "original XML macro remains a single whole-document undo");

    const auto completionPath = root/"distant-completion.py";
    std::string source = "def remote(first, second):\n    pass\n";
    for (int i = 0;i < 300;++i) source += "parityWord"+std::to_string(1000+i)+" ";
    source += '\n';
    for (int i = 0;i < 6000;++i) source += '#'+std::string(998,' ')+'\n';
    source += "remote(\n";
    for (int i = 0;i < 700;++i) source += std::string(999,' ')+'\n';
    source += "1,\nparity";
    { std::ofstream out(completionPath,std::ios::binary); out << source; }
    DiskEditorFrame complete(parent,completionPath.u8string(),(root/"distant-completion-cache").u8string(),false,false,0,1,&app);
    complete.Show(); await(complete);
    for (auto *child : complete.GetChildren()) if (auto *box = dynamic_cast<wxCheckBox *>(child))
        if (box->GetLabel() == "输入停顿 1 秒自动写入恢复区") box->SetValue(false);
    complete.navigate(source.size()-6); await(complete);
    complete.editor()->send(SCI_GOTOPOS,complete.editor()->send(SCI_GETLENGTH));
    require(complete.editor()->GetText().EndsWith("parity"),"completion fixture shows prefix in actual control");
    auto waitCompletion = [&] {
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(60);
        do { wxYieldIfNeeded(); complete.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
        while (complete.completionPending() && std::chrono::steady_clock::now() < deadline);
        require(!complete.completionPending(),"whole-document completion finishes");
    };
    waitCompletion();
    complete.dispatchCommand(CmdCompleteWord); waitCompletion();
    require(complete.editor()->send(SCI_AUTOCACTIVE),"word completion finds candidates more than 5 MiB away");
    complete.editor()->send(SCI_AUTOCSELECT,0,reinterpret_cast<intptr_t>("parityWord1299"));
    std::string selected(100,0);
    complete.editor()->send(SCI_AUTOCGETCURRENTTEXT,0,reinterpret_cast<intptr_t>(selected.data()));
    require(std::string(selected.c_str()) == "parityWord1299","real popup includes candidate beyond old 200 limit");
    complete.editor()->send(SCI_AUTOCCANCEL);
    complete.dispatchCommand(CmdCallTip); waitCompletion();
    require(complete.editor()->send(SCI_CALLTIPACTIVE),"call tip finds definition and opening parenthesis across distant pages");
    require(complete.syntaxCurrent(),"call tip reference has current whole-document syntax");
    CallTip tip; DiskDocument::Progress tipProgress;
    require(functionCallTip(*complete.document(),*complete.syntax()->source(),source.size(),"python","",limits,tipProgress,tip,error) &&
        tip.text == "remote(first, second)" &&
        tip.text.substr(tip.highlightStart,tip.highlightEnd-tip.highlightStart) == "second",
        "whole-document call tip returns distant declaration and highlights actual second argument");
    complete.editor()->send(SCI_CALLTIPCANCEL);
    const auto beforeVersion = complete.document()->version();
    complete.editor()->AppendText("DraftOnly parityDraft");
    const auto caret = complete.editor()->send(SCI_GETLENGTH)-5;
    complete.editor()->send(SCI_GOTOPOS,caret); complete.dispatchCommand(CmdCompleteWord); waitCompletion();
    require(complete.document()->version() == beforeVersion && complete.hasUnsavedChanges(),
        "completion uses draft snapshot without committing content or undo history");
    complete.editor()->send(SCI_AUTOCCANCEL);

    const auto statsPath = root/"statistics-utf16.txt"; std::string encoded;
    const std::string statsText = "中😀\r\nfoo";
    require(TextEncoding::encode(statsText,"UTF-16 LE",encoded,error) && writeFileAtomic(statsPath.u8string(),encoded,error),
        "create encoded statistics fixture");
    DiskEditorFrame stats(parent,statsPath.u8string(),(root/"statistics-cache").u8string());
    stats.Show(); await(stats); stats.editor()->AppendText("\tbar");
    TextStatistics result; bool reported = false;
    stats.computeStatistics([&](const TextStatistics &value,uint64_t,const std::string &failure) {
        require(failure.empty(),"paged statistics completes"); result = value; reported = true;
    }); await(stats);
    require(reported && result.characters == 9 && result.words == 3 && result.lines == 2 &&
        result.utf8Bytes == statsText.size()+4,"paged statistics includes draft, Unicode and original encoding");
    const auto unicodeBegin = stats.document()->contentStart();
    stats.setSelection(unicodeBegin,unicodeBegin+6); await(stats);
    reported = false;
    stats.computeStatistics([&](const TextStatistics &value,uint64_t selected,const std::string &failure) {
        require(failure.empty() && selected == 6,"paged summary keeps original encoded selection byte count");
        result = value; reported = true;
    }); await(stats);
    require(reported && result.selectedCharacters == 2 && result.selectedUtf8Bytes == 7 && result.selectedRanges == 1,
        "paged UTF16 summary counts selected Unicode scalars and UTF8 bytes separately from source bytes");
    {
        struct SummaryHook final : wxModalDialogHook {
            std::string body; int enters = 0;
            int Enter(wxDialog *dialog) override {
                auto *message = dynamic_cast<wxMessageDialog *>(dialog);
                require(message != nullptr,"paged summary uses actual native message window");
                body = std::string(message->GetMessage().utf8_string()); ++enters; return wxID_OK;
            }
        } hook;
        hook.Register(); stats.editor()->send(SCI_SETEOLMODE,SC_EOL_CRLF); stats.dispatchCommand(CmdStatistics); await(stats);
        require(hook.enters == 1 && hook.body.find("字符数（不含换行）：14\n") != std::string::npos &&
            hook.body.find("14 个选中字符（7 字节）") != std::string::npos && hook.body.find(statsPath.u8string()) != std::string::npos,
            "actual UTF16 paged summary follows original internal-byte count branch and includes source metadata");
    }
    std::string hash,expectedHash; bool hashed = false;
    stats.computeHash(StreamArtifacts::Hash::Sha256,[&](const std::string &value,const std::string &failure) {
        require(failure.empty(),"UTF-8 selection hash completes"); hash = value; hashed = true;
    },true); await(stats);
    require(DocumentTools::transform(DocumentTools::Operation::Sha256,"中😀",4,expectedHash,error) && hashed && hash == expectedHash,
        "paged menu hash matches ordinary UTF-8 selection semantics for original UTF-16 bytes");
    const std::string boundary = std::string(65535,' ')+"中😀\r\nfoo";
    DiskDocument::Progress progress;
    require(textStatistics([&](uint64_t pos,size_t n,std::string &bytes,std::string &) {
        bytes = boundary.substr(static_cast<size_t>(pos),n); return true;
    },boundary.size(),progress,result,error) && result.characters == 65540 && result.words == 2 && result.lines == 2,
        "stream statistics preserves scalars and words at reader boundaries");
    const_cast<DiskDocument *>(macro.document())->discard();
    const_cast<DiskDocument *>(complete.document())->discard();
    const_cast<DiskDocument *>(stats.document())->discard();
    std::puts("Remaining menu, completion, macro, budget and statistics tests passed");
}
