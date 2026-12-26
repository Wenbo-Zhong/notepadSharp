#pragma once
#include "SessionArchive.h"

inline void runResourceLimitTests(const std::filesystem::path &root) {
    {
        VersionHistory store((root/"over-64-mib-history").u8string());
        HistoryPolicy policy; policy.totalMiB = 256;
        const std::string original(65*1024*1024,'v');
        std::string error,restored; HistoryEntry entry;
        require(store.capture("large.txt","large","UTF-8",original,true,policy,error),
            ("ordinary history accepts a version within its configured budget: "+error).c_str());
        const auto entries = store.list();
        require(entries.size() == 1 && store.read(entries[0].id,entry,restored,error) && restored == original,
            "history above the former 64 MiB limit round-trips without truncation");
        VersionHistory small((root/"over-64-mib-history").u8string(),1024*1024);
        require(!small.capture("large.txt","large","UTF-8",original,true,policy,error) &&
            small.list().size() == 1,"history over chosen memory budget leaves existing versions intact");
        require(!small.read(entries[0].id,entry,restored,error),"history reads respect the same configurable budget");
    }
    {
        const std::string expression = "(?x)"+std::string(270000,' ')+"foo";
        const std::string xml = "<NotepadPlus><functionList><parser id=\"large-expression\"><function mainExpr=\""+
            expression+"\"/></parser></functionList></NotepadPlus>";
        FunctionParser parser; std::string error; ResourceLimits limits;
        limits.navigationExpressionKiB = 1;
        require(!parseFunctionParser(xml,parser,error,limits) && parser.id.empty(),
            "function expression over configured budget rejects import without publication");
        limits.navigationExpressionKiB = 1024;
        require(parseFunctionParser(xml,parser,error,limits),"expression beyond former 256 KiB ceiling imports");
        const auto found = parseDocumentSymbols("foo\n","cpp",&parser,limits);
        require(found.error.empty() && found.symbols.size() == 1 && found.symbols[0].name == "foo",
            "large function expression executes with its captured resource budget");
    }
    const auto path = (root/"resource-settings.nsp").u8string();
    EditorSettings settings; settings.resources.displayMiB = 3; settings.resources.diffWork = 12345;
    require(saveSettings(path,settings),"save resource settings");
    EditorSettings loaded;
    require(loadSettings(path,loaded) && loaded.resources == settings.resources,"resource settings round-trip");
    std::ifstream file(std::filesystem::u8path(path),std::ios::binary);
    const std::string saved((std::istreambuf_iterator<char>(file)),{});
    file.close(); // Windows needs the destination released for atomic replacement.
    const auto resourceStart = saved.find("\n"+std::to_string(std::size(resourceLimitFields))+"\n");
    require(resourceStart != std::string::npos,"locate start of new preference sections");
    std::vector<std::string> lines; std::istringstream input(saved.substr(0,resourceStart+1));
    for (std::string line;std::getline(input,line);) lines.push_back(line);
    for (int version : {3,2,1}) {
        lines.front() = "NotepadSharpSettings"+std::to_string(version);
        if (version < 3) lines.pop_back();
        std::string legacy; for (const auto &line : lines) legacy += line+"\n";
        std::string error;
        require(writeFileAtomic(path,legacy,error) && loadSettings(path,loaded) && loaded.resources == ResourceLimits{},
            "old preferences restore default resource limits");
    }
    auto invalid = settings; invalid.resources.scriptMemoryMiB = 0;
    require(!validateSettings(invalid) && !saveSettings(path,invalid),"invalid limits cannot be saved");
    auto broken = saved;
    const auto first = broken.find("\"toolInputMiB\"");
    require(first != std::string::npos,"resource keys are named");
    broken.replace(first,std::string("\"toolInputMiB\"").size(),"\"unknownBudget\"");
    std::string error;
    require(writeFileAtomic(path,broken,error) && !loadSettings(path,loaded) && loaded.resources == ResourceLimits{},
        "unknown resource field rejects entire file without publication");
    {
        auto large = settings; large.resources.sessionMetadataMiB = 8; large.customContextMenu = true;
        large.contextMenu.push_back({CmdCopy,0,std::string(2200000,'x'),""});
        require(saveSettings(path,large) && loadSettings(path,loaded) &&
            loaded.contextMenu[0].label == large.contextMenu[0].label,
            "migrated preferences round-trip beyond old fixed 2 MiB file cap");
    }

    ResourceLimits limits; limits.toolOutputMiB = 1;
    std::string output = "unchanged";
    const std::string spaces(400000,' ');
    require(!DocumentTools::transform(DocumentTools::Operation::UrlEncode,spaces,4,output,error,limits) &&
        output == "unchanged","output resource budget does not publish partial text");
    limits.toolOutputMiB = 2;
    require(DocumentTools::transform(DocumentTools::Operation::UrlEncode,spaces,4,output,error,limits) &&
        output.size() == 1200000,"raised tool output budget permits complete result");
    limits.toolInputMiB = 1; output = "unchanged";
    const std::string large(1100000,'x');
    require(!DocumentTools::transform(DocumentTools::Operation::Sha256,large,4,output,error,limits) &&
        output == "unchanged","tool input uses chosen resource limit");
    limits.toolInputMiB = 2;
    require(DocumentTools::transform(DocumentTools::Operation::Sha256,large,4,output,error,limits) && output.size() == 64,
        "raising input limit enables formerly rejected input");
    {
        ResourceLimits decode; decode.toolInputMiB = 4; decode.toolOutputMiB = 2;
        std::string encoded;
        require(DocumentTools::transform(DocumentTools::Operation::Base64Encode,large,4,encoded,error,decode),
            "encode valid large decoder fixture");
        decode.toolOutputMiB = 1; output = "unchanged";
        require(!DocumentTools::transform(DocumentTools::Operation::Base64Decode,encoded,4,output,error,decode) &&
            output == "unchanged","Base64 decode rejects oversized result before publication");
        std::string escaped; for (size_t n = 0;n < large.size();++n) escaped += "%78";
        require(!DocumentTools::transform(DocumentTools::Operation::UrlDecode,escaped,4,output,error,decode) &&
            output == "unchanged","URL decode enforces output budget while decoding");
        decode.toolOutputMiB = 2;
        require(DocumentTools::transform(DocumentTools::Operation::Base64Decode,encoded,4,output,error,decode) && output == large &&
            DocumentTools::transform(DocumentTools::Operation::UrlDecode,escaped,4,output,error,decode) && output == large,
            "raising decode budget allows both complete valid results");
    }
    limits.scriptMemoryMiB = 256;
    require(DocumentJavascript::format("const a={x:1};",4,output,error,limits),"format with explicit runtime limits");
    limits.scriptMemoryMiB = 128;
    const bool reloaded = DocumentJavascript::format("const a={x:1};",2,output,error,limits);
    require(reloaded,("runtime reload after limits change: "+error).c_str());
    require(output.find("x: 1") != std::string::npos,"runtime refreshes after limits change and retains format semantics");

    DocumentTools::MarkdownOptions markdown;
    markdown.resources.markdownInputMiB = 1; output = "unchanged";
    require(!DocumentTools::markdown(large,output,error,markdown) && output == "unchanged",
        "Markdown input budget preserves previous preview");
    markdown.resources.markdownInputMiB = 2; markdown.resources.markdownOutputMiB = 1;
    require(!DocumentTools::markdown(large,output,error,markdown) && output == "unchanged",
        "Markdown output budget preserves previous preview");
    markdown.resources.markdownOutputMiB = 2;
    require(DocumentTools::markdown(large,output,error,markdown) && output.size() > large.size(),
        "Markdown accepts raised budgets");

    std::vector<DiffHunk> hunks;
    limits.diffLines = 1;
    require(!compareText("a\nb\n","a\nc\n",hunks,error,limits),"comparison enforces line budget");
    limits.diffLines = 100; limits.diffWork = 1;
    require(!compareText("a\nb\n","a\nc\n",hunks,error,limits),"comparison enforces work budget");
    limits.diffWork = 1000;
    require(compareText("a\nb\n","a\nc\n",hunks,error,limits) && hunks.size() == 1,
        "comparison accepts raised work budget");

    {
        DiskDocument::Progress progress;
        const auto cache = (root/"archive-many-cache").u8string(),archive = (root/"archive-many.nss").u8string();
        auto doc = DiskDocument::create((root/"archive-many.txt").u8string(),cache,progress,error);
        require(doc && doc->replace(0,0,"kept",error),"create many-document portable fixture");
        PagedSession state; state.archiveSource = doc->snapshot(error); state.modified = true;
        std::vector<PagedSession> states(1001,state);
        const std::string metadata(800000,'x');
        ResourceLimits archiveLimits; archiveLimits.sessionMetadataMiB = 1;
        require(!SessionArchive::write(archive,metadata,states,archiveLimits,progress,error) &&
            !std::filesystem::exists(std::filesystem::u8path(archive)),
            "combined portable metadata and document structures obey configured budget");
        archiveLimits.sessionMetadataMiB = 8;
        require(SessionArchive::write(archive,metadata,states,archiveLimits,progress,error),
            "portable writer accepts more than 1000 documents with sufficient budget");
        SessionArchive::Loaded imported;
        auto small = archiveLimits; small.sessionMetadataMiB = 1;
        require(!SessionArchive::read(archive,cache,imported,small,progress,error) && imported.documents.empty(),
            "portable reader refuses structural budget before creating recovered documents");
        require(SessionArchive::read(archive,cache,imported,archiveLimits,progress,error) &&
            imported.documents.size() == 1001 && imported.metadata == metadata,
            "portable reader restores every document beyond old fixed count");
        std::string tail;
        require(imported.documents.back()->read(0,4,tail,error) && tail == "kept",
            "last recovered document preserves complete portable content");
        state.archiveSource.reset(); states.clear(); doc->discard();
    }
    TestHost host; App app(host); host.observer = &app; app.start();
    {
        std::ostringstream session;
        session << "NotepadSharpSession3\n12 400 0 0 0 1 0 0\n0 0 0\nAutoComplete 1\nRecentFiles 0\n"
                << std::string(1100000,' ') << "\nPagedViews1 1001\n";
        const auto sources = root/"session-many-sources"; std::filesystem::create_directories(sources);
        for (int n = 0;n < 1001;++n) {
            const auto source = (sources/(std::to_string(n)+".txt")).u8string();
            require(writeFileAtomic(source,"x",error),"create an accessible source for every high-count session tab");
            session << std::quoted(source) << " \"\" \"UTF-8\" 0 0 0\n"
                    << "0 0 0 0 0 0\n0 0 0 0 0 0\n";
        }
        host.openPath = (root/"session-over-1000.nss").u8string();
        require(writeFileAtomic(host.openPath,session.str(),error),"create session beyond old tab limit");
        auto preferences = app.settings(); preferences.resources.sessionMetadataMiB = 1;
        require(app.setSettings(preferences),"lower session metadata budget");
        host.text("retained"); app.onCommand(CmdLoadSession);
        require(host.text() == "retained" && host.restoredPaged.empty(),"session budget refusal preserves open work");
        preferences.resources.sessionMetadataMiB = 8;
        require(app.setSettings(preferences),"raise session metadata budget");
        host.lastAlert.clear(); app.onCommand(CmdLoadSession);
        require(host.restoredPaged.size() == 1001 && host.lastAlert.empty(),"session restores all tabs beyond fixed 1000 count");
        app.onCommand(CmdNew);
    }
    {
        const auto path = (root/"native-budget.swift").u8string();
        const std::string hashes(5000,'#'),source = "let s = "+hashes+"\"\"\"text\nmore\n\"\"\""+hashes+"\n";
        require(writeFileAtomic(path,source,error),"create Swift literal beyond old delimiter count");
        DiskDocument::Progress progress;
        auto document = DiskDocument::open(path,(root/"native-budget-cache").u8string(),progress,error);
        require(!!document,"open Swift budget fixture");
        auto text = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
        require(!!text,"snapshot Swift budget fixture");
        SyntaxConfiguration syntax; syntax.lexer = "swift";
        DiskSyntax::Options options;
        require(!DiskSyntax::create(text,syntax,options,progress,error),"default lexer nesting budget refuses full syntax");
        options.udl.nesting = 6000;
        auto result = DiskSyntax::create(text,syntax,options,progress,error);
        require(!!result,"raised lexer budget supports literal beyond old fixed 4096 cap");
        auto preferences = app.settings(); preferences.resources.udlNesting = 6000;
        require(app.setSettings(preferences),"raise ordinary lexer budget");
        host.text(source.c_str()); host.sci(SCI_SETSTATUS,SC_STATUS_OK);
        app.configureSyntaxEditor([&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); },syntax);
        std::string styles;
        require(host.sci(SCI_GETSTATUS) == SC_STATUS_OK &&
            result->styles(source.find("text"),1,styles,error) && styles[0] == host.sci(SCI_GETSTYLEAT,source.find("text")),
            "ordinary and paged native lexers use identical chosen resource limits");
        options.udl.states = 1;
        require(!DiskSyntax::create(text,syntax,options,progress,error),"lexer state budget rejects unpublished syntax");
        options.udl.states = 10;
        require(!!DiskSyntax::create(text,syntax,options,progress,error),"raising lexer state budget permits retry");
        document->discard();
    }
    auto preferences = app.settings(); preferences.resources.macroSteps = 2;
    host.text("");
    require(app.setSettings(preferences),"set shared macro limit");
    MacroStep append; append.message = SCI_ADDTEXT; append.text = "x"; append.w = 1;
    std::ostringstream macro; App::writeMacroSteps(macro,{append,append,append});
    host.openPath = (root/"resource-macro.nsm").u8string();
    require(writeFileAtomic(host.openPath,macro.str(),error),"write resource-limited macro");
    app.onCommand(CmdMacroLoad); app.onCommand(CmdMacroPlay);
    require(host.text() == "xx","ordinary macro honors configured action budget");
    {
        preferences.resources.selectionTextMiB = 1; preferences.resources.macroSteps = 100000;
        require(app.setSettings(preferences),"set ordinary selection text budget");
        host.text("a\nb\n"); host.sci(SCI_MARKERADD,0,0); host.sci(SCI_MARKERADD,1,0);
        host.clipboard.assign(600000,'x'); app.onCommand(CmdBookmarkPaste);
        require(host.text() == "a\nb\n","ordinary bookmark growth refuses before modifying any line");
        preferences.resources.selectionTextMiB = 2; require(app.setSettings(preferences),"raise ordinary bookmark budget");
        app.onCommand(CmdBookmarkPaste);
        require(host.text().size() == 1200002,"raised ordinary bookmark budget permits all rows");
        preferences.resources.selectionTextMiB = 1; require(app.setSettings(preferences),"lower ordinary bookmark copy budget");
        host.lastCopy = "clipboard retained"; app.onCommand(CmdBookmarkCopy);
        require(host.lastCopy == "clipboard retained","ordinary bookmark copy leaves clipboard on refusal");
        preferences.resources.selectionTextMiB = 2; require(app.setSettings(preferences),"raise ordinary bookmark copy budget");
        app.onCommand(CmdBookmarkCopy); require(host.lastCopy.size() == 1200002,"ordinary bookmark copy uses raised budget");
        host.text("a"); host.sci(SCI_SETSEL,1,1);
        ColumnRequest column; column.cancelled = false; column.numbers = false; column.text.assign(1100000,'y');
        preferences.resources.selectionTextMiB = 1; require(app.setSettings(preferences),"lower ordinary column budget");
        app.insertColumn(column); require(host.text() == "a","ordinary column text refuses chosen budget");
        preferences.resources.selectionTextMiB = 2; require(app.setSettings(preferences),"raise ordinary column budget");
        app.insertColumn(column); require(host.text().size() == 1100001,"ordinary column text accepts raised budget beyond old fixed cap");
    }
    {
        const auto path = root/"resource-single-copy.txt";
        const std::string text(2200000,'x');
        require(writeFileAtomic(path.u8string(),text,error),"create single clipboard budget fixture");
        DiskEditorFrame frame(host.parent,path.u8string(),(root/"resource-copy-cache").u8string());
        const auto await = [&] {
            const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
            while (frame.busy() && std::chrono::steady_clock::now() < deadline) {
                wxYieldIfNeeded(); frame.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            require(!frame.busy(),"single clipboard budget operation finishes");
        };
        frame.Show(); await(); frame.setSelection(0,frame.document()->size());
        require(wxTheClipboard->Open(),"seed single clipboard budget");
        wxTheClipboard->SetData(new wxTextDataObject("retained")); wxTheClipboard->Close();
        const auto clipboard = [&] {
            require(wxTheClipboard->Open(),"read single clipboard budget result");
            wxTextDataObject data; const bool ok = wxTheClipboard->GetData(data); wxTheClipboard->Close();
            require(ok,"clipboard budget result is text"); return DiskEditorUI::utf8(data.GetText());
        };
        ResourceLimits budget; budget.selectionTextMiB = 1; frame.setResourceLimits(budget);
        MacroStep copy; copy.kind = 1; copy.message = CmdCopy;
        require(frame.setMacro({copy}),"configure single copy command"); frame.playMacro(); await();
        require(!frame.macroError().empty() && clipboard() == "retained" && frame.document()->size() == text.size(),
            "single global copy uses lowered budget without clipboard or document publication");
        budget.selectionTextMiB = 3; frame.setResourceLimits(budget); frame.playMacro(); await();
        require(frame.macroError().empty() && clipboard() == text,"single global copy permits complete result after raising budget");
    }
    {
        const auto cpp = root/"resource-print.cpp";
        { std::ofstream out(cpp,std::ios::binary); for (int row = 0;row < 50000;++row) out << "int x = 1;\n"; }
        DiskEditorFrame frame(host.parent,cpp.u8string(),(root/"resource-print-cache").u8string(),false,false,0,1,&app);
        const auto await = [&] {
            const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(30);
            while (frame.busy() && std::chrono::steady_clock::now() < deadline) {
                wxYieldIfNeeded(); frame.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            require(!frame.busy(),"resource-limited print preparation finishes");
        };
        frame.Show(); await();
        PrintSettings print; print.syntaxColours = true; frame.setPrintSettings(print);
        ResourceLimits budget; budget.syntaxDiskMiB = 1; frame.setResourceLimits(budget);
        bool called = false;
        frame.prepareStyledPrintSnapshot([&](auto source,auto syntax,const std::string &error) {
            called = true;
            require(!source && !syntax && !error.empty(),"colour print refuses all output when syntax budget is exceeded");
        });
        // Preferences changed during source preparation must not change this job's options.
        budget.syntaxDiskMiB = 4; frame.setResourceLimits(budget); await();
        require(called,"failed colour print reports completion instead of exposing partial syntax");
        called = false;
        frame.prepareStyledPrintSnapshot([&](auto source,auto syntax,const std::string &error) {
            called = true;
            require(source && syntax && error.empty() && source->size() == 550000 && syntax->lineCount() == 50001,
                "raised print syntax budget prepares complete source and all style records");
        });
        await(); require(called,"successful colour print delivers a complete snapshot");
    }
    {
        ResourceLimits budget; budget.externalOutputMiB = 1;
        ToolSession session(budget);
        ToolInvocation invocation;
        invocation.argv = {std::string(wxStandardPaths::Get().GetExecutablePath().utf8_string()),"--external-tool-fixture","flood"};
        require(session.start(invocation,error),"start child for explicit external-output budget");
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while (!session.finished() && std::chrono::steady_clock::now() < deadline) {
            wxYieldIfNeeded(); session.poll(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        require(session.finished() && session.truncated() && session.output().size()+session.errors().size() == 1024*1024,
            "external tool enforces the combined configured stdout/stderr budget and stops its child");
    }
}
