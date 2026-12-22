#pragma once
#include "ILexer.h"
#include "Lexilla.h"
#include "NppImport.h"
#include "NppPreferences.h"
#include "../platform/wx/HashDialog.h"
#include "CommandTrustTests.h"
#include "FileVariableTests.h"
inline void runToolsTests(const std::filesystem::path &temp) {
    runFileVariableTests();
    runCommandTrustTests(temp);
    namespace fs = std::filesystem;
    using Op = DocumentTools::Operation;
    std::string output,error;
    {
        ResourceLimits limits;
        const std::string abc = "900150983cd24fb0d6963f7d28e17f72";
        require(generateTextHash("",false,StreamArtifacts::Hash::Md5,limits,output,error) && output.empty(),
            "original generator clears empty input rather than hashing it");
        require(generateTextHash("\nabc\r\n\n",true,StreamArtifacts::Hash::Md5,limits,output,error) &&
            output == "\r\n"+abc+"\r\n\r\n","original per-line hashes retain blank lines and final CRLF");
        std::string bareCR;
        require(DocumentTools::transform(Op::Md5,"a\rb",4,bareCR,error) &&
            generateTextHash("a\rb\r",true,StreamArtifacts::Hash::Md5,limits,output,error) &&
            output == bareCR+"\r\n","original per-line splits LF only and removes just terminal CR");
        wxFrame parent(nullptr,wxID_ANY,"Hash acceptance"); parent.Show();
        auto *dialog = showTextHashGenerator(&parent,StreamArtifacts::Hash::Md5,limits);
        dialog->input->SetValue("abc");
        require(dialog->output->GetValue() == abc,"native hash generator updates on typing");
        dialog->perLine->SetValue(true);
        wxCommandEvent toggle(wxEVT_CHECKBOX,dialog->perLine->GetId()); toggle.SetEventObject(dialog->perLine);
        dialog->perLine->GetEventHandler()->ProcessEvent(toggle);
        require(dialog->output->GetValue().StartsWith(abc) && dialog->output->GetValue().EndsWith("\n"),
            "native checkbox updates result including trailing line ending");
        dialog->Close();
        require(!dialog->IsShown() &&
            showTextHashGenerator(&parent,StreamArtifacts::Hash::Md5,limits) == dialog &&
            dialog->input->GetValue() == "abc" && dialog->perLine->GetValue(),
            "modeless generator retains input and checkbox after reopening");
        dialog->input->SetValue(""); require(dialog->output->GetValue().empty(),"native empty input clears old digest");
        const auto first = temp/"哈希 abc.txt",second = temp/"哈希 empty.txt";
        require(writeFileAtomic(first.u8string(),"abc",error) && writeFileAtomic(second.u8string(),"",error),
            "write multi-file hash fixture");
        auto *files = showFileHashDialog(&parent,StreamArtifacts::Hash::Md5);
        wxArrayString names; names.Add(wxString::FromUTF8(first.u8string())); names.Add(wxString::FromUTF8(second.u8string()));
        require(files->loadFiles(names,error) &&
            files->output->GetValue().Find(wxString::FromUTF8(abc+"  哈希 abc.txt")) != wxNOT_FOUND &&
            files->output->GetValue().Find("d41d8cd98f00b204e9800998ecf8427e  哈希 empty.txt") != wxNOT_FOUND &&
            files->paths->GetValue().Find(wxString::FromUTF8(first.u8string())) != wxNOT_FOUND,
            "native file hash shows two digests with basenames and separate full paths");
        files->Close();
        require(showFileHashDialog(&parent,StreamArtifacts::Hash::Md5) == files &&
            !files->output->GetValue().empty(),"modeless file hashes retain previous results");
    }
    const std::string json = R"({"n":123456789012345678901234567890,"n":1e999,"text":"\uD83D\uDE00","a":[true,null,{"x":"中"}]})";
    require(DocumentTools::transform(Op::Json,json,2,output,error),"format valid JSON");
    require(output.find("123456789012345678901234567890") != std::string::npos &&
            output.find("1e999") != std::string::npos && output.find(R"("\uD83D\uDE00")") != std::string::npos &&
            output.find("\n  \"n\":") != std::string::npos,"JSON preserves numeric lexemes duplicate keys Unicode and indentation");
    const auto formatted = output;
    require(DocumentTools::transform(Op::Json,formatted,2,output,error) && output == formatted,"JSON formatting is stable");
    for (const std::string bad : {"", "{\"x\":}", "[1,]", "{\"x\":1,}", "01", "+1", "1e", "1.",
                                 R"("\uD800")",R"("\uDC00")",R"("\q")","true false","[NaN]","{\"x\" 1}"}) {
        output = "unchanged";
        require(!DocumentTools::transform(Op::Json,bad,2,output,error) && output == "unchanged","invalid JSON is rejected without output mutation");
    }
    const std::string tooDeep = std::string(258,'[') + "0" + std::string(258,']');
    require(!DocumentTools::transform(Op::Json,tooDeep,2,output,error),"JSON depth guard");
    require(DocumentTools::transform(Op::Xml,"<?xml version=\"1.0\"?><根><a>  </a><b>中 &amp; 文</b><!-- note --></根>",2,output,error) &&
            output.find("\n  <a>  </a>") != std::string::npos && output.find("中 &amp; 文") != std::string::npos,"XML formats element-only content and preserves text");
    require(DocumentTools::transform(Op::Xml,"<r>before <b>bold</b> after<![CDATA[<&>]]></r>",2,output,error) &&
            output == "<r>before <b>bold</b> after<![CDATA[<&>]]></r>","XML mixed content CDATA preserved");
    require(DocumentTools::transform(Op::Xml,"<r xml:space=\"preserve\"> <a/> \n <b/> </r>",2,output,error) &&
            output.find("> <a/> \n <b/> </r>") != std::string::npos,"xml:space retains whitespace");
    for (const std::string bad : {"<r><a></r>","<a/><b/>","<1/>","<r a=\"1\" a=\"2\"/>","<r>&unknown;</r>",
                                 "<!DOCTYPE r SYSTEM \"file:///private\"><r/>","<r>&#0;</r>","<r>&#x110000;</r>",
                                 "<r>\x01</r>","<r><!-- a--b --></r>","<r a=\"a < b\"/>",
                                 "<r>bad ]]></r>","<r/><?xml version=\"1.0\"?>","<![CDATA[a]]><r/>"}) {
        output = "unchanged";
        require(!DocumentTools::transform(Op::Xml,bad,2,output,error) && output == "unchanged","invalid or unsupported XML is rejected");
    }
    const auto unicode = std::string("\xEF\xBB\xBF中\0😀",11);
    require(DocumentTools::transform(Op::Base64Encode,unicode,4,output,error),"Base64 encode Unicode NUL BOM");
    const auto base64 = output;
    require(DocumentTools::transform(Op::Base64Decode,base64,4,output,error) && output == unicode,"Base64 Unicode NUL BOM roundtrip");
    require(DocumentTools::transform(Op::Base64Decode," TQ==\r\n",4,output,error) && output == "M","Base64 accepts transport whitespace");
    for (const std::string bad : {"A","====","TQ=x","TR==","TWF=","/w==","abcd="})
        require(!DocumentTools::transform(Op::Base64Decode,bad,4,output,error),"Base64 rejects bad padding invalid UTF8");
    require(DocumentTools::transform(Op::UrlEncode,"中 +/%",4,output,error) && output == "%E4%B8%AD%20%2B%2F%25","URL percent encodes UTF8 component bytes");
    require(DocumentTools::transform(Op::UrlDecode,output,4,output,error) && output == "中 +/%","URL roundtrip accepts input/output alias");
    require(DocumentTools::transform(Op::UrlDecode,"a+b%00",4,output,error) && output == std::string("a+b\0",4),"URL plus remains literal and NUL is retained");
    require(!DocumentTools::transform(Op::UrlDecode,"%GG",4,output,error) && !DocumentTools::transform(Op::UrlDecode,"%FF",4,output,error),"URL invalid escapes and UTF8 rejected");
    require(DocumentTools::transform(Op::Sha256,"abc",4,output,error) &&
            output == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","SHA256 standard vector");
    require(DocumentTools::transform(Op::Sha256,"",4,output,error) &&
            output == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","SHA256 empty vector");
    for (const auto &[operation,expected] : std::vector<std::pair<Op,std::string>>{
             {Op::Md5,"900150983cd24fb0d6963f7d28e17f72"},
             {Op::Sha1,"a9993e364706816aba3e25717850c26c9cd0d89d"},
             {Op::Sha3,"3a985da74fe225b2045c172d6bd390bd855f086e3e9d525b46bfe24511431532"},
             {Op::Crc32,"352441c2"}})
        require(DocumentTools::transform(operation,"abc",4,output,error) && output == expected,"additional hashes standard abc vectors");
    std::string binary;
    for (int i = 0; i < 1000; ++i) binary.append("a\0\xff",3);
    for (const auto &[operation,expected] : std::vector<std::pair<Op,std::string>>{
             {Op::Md5,"9d1768280bf71f47e76153e18708263c"},
             {Op::Sha1,"d3c478679c5c114892c6c397c997b398dc64ae3b"},
             {Op::Sha3,"50016db417973e8a14ffdc20cf4ed745d1f167e005867790c4c2990166136a99"},
             {Op::Crc32,"846cca3b"}})
        require(DocumentTools::transform(operation,binary,4,output,error) && output == expected,"multi-block binary hashes match independent hashlib/zlib vectors");
    const std::string js = "function f(){return\n{x:1}}\nconst regex=/a\\/b/gi;const text=`中 ${1+2}`;const ratio=10/2/5; // keep\nconst view=<div title=\"中\">{ratio}</div>";
    const bool jsOk = DocumentTools::transform(Op::Javascript,js,2,output,error);
    require(jsOk,("parser formats JavaScript regex templates JSX and ASI: "+error).c_str());
    require(output.find("return;") != std::string::npos && output.find("/a\\/b/gi") != std::string::npos &&
            output.find("`中 ${1 + 2}`") != std::string::npos && output.find("10 / 2 / 5") != std::string::npos &&
            output.find("// keep") != std::string::npos && output.find("<div") != std::string::npos,
            "JavaScript formatter retains grammar-sensitive constructs");
    const auto formattedJs = output;
    require(DocumentTools::transform(Op::Javascript,formattedJs,2,output,error) && output == formattedJs,"JavaScript format is idempotent");
    output = "unchanged";
    require(!DocumentTools::transform(Op::Javascript,"const x = ;",2,output,error) && output == "unchanged" && !error.empty(),
            "JavaScript syntax errors preserve output");
    require(DocumentTools::transform(Op::Javascript,"const x=1",2,output,error),"formatter context recovers after syntax error");
    require(DocumentTools::markdown("# 标题\n\n**strong** and `code`\n\n- a\n- b\n\n<script>alert(1)</script>\n\n![alt](https://invalid.example/image.png)\n\n[x](javascript:bad)",output,error) &&
            output.find("<h1>标题</h1>") != std::string::npos && output.find("<strong>strong</strong>") != std::string::npos &&
            output.find("<ul>") != std::string::npos && output.find("<script>") == std::string::npos &&
            output.find("<img") != std::string::npos && output.find("javascript:") == std::string::npos,"Markdown renders structure and image references while filtering active content");
    const bool markdownOk = DocumentTools::markdown("| a | b |\n|---|---|\n| 中 | 2 |\n\n- [x] done\n- [ ] todo\n\n~~removed~~ https://example.org\n\nnote[^1]\n\n[^1]: footnote\n\n$x_1+\\frac{1}{2}$\n\n$$\\sum_{i=1}^n i$$",output,error);
    require(markdownOk,("Markdown extensions render: "+error).c_str());
    require(
            output.find("<table") != std::string::npos && output.find("☑") != std::string::npos &&
            output.find("☐") != std::string::npos && output.find("<del>removed</del>") != std::string::npos &&
            output.find("footnote") != std::string::npos && output.find("<svg") != std::string::npos &&
            output.find("<path") != std::string::npos && output.find("https://example.org") != std::string::npos,
            "GFM tables tasks footnotes autolinks and actual vector math render");
    require(DocumentTools::markdown("`$x$`\n\n```js\n$x$\n```\n\n\\$literal\\$ and $5 then $10",output,error) &&
            output.find("<svg") == std::string::npos && output.find("$literal$") != std::string::npos,
            "Markdown code escapes and currency never become math");
    {
        TestHost h; App a(h); a.start(); h.observer = &a;
        h.sci(SCI_SETEOLMODE,SC_EOL_LF);
        h.text("prefix {\"x\":1} suffix"); h.sci(SCI_SETSEL,7,14); a.onCommand(CmdFormatJson);
        require(h.text() == "prefix {\n    \"x\": 1\n} suffix","JSON command replaces selected range only");
        a.onCommand(CmdUndo); require(h.text() == "prefix {\"x\":1} suffix","formatting is one undo action");
        h.text("{\"bad\":}"); a.onCommand(CmdFormatJson);
        require(h.text() == "{\"bad\":}" && !h.lastAlert.empty(),"invalid formatting preserves editor");
        h.text("中😀"); h.sci(SCI_SETSEL,0,7); a.onCommand(CmdBase64Encode); a.onCommand(CmdBase64Decode);
        require(h.text() == "中😀","actual editor Base64 selection roundtrip");
        h.sci(SCI_SETREADONLY,1); a.onCommand(CmdUrlEncode); require(h.text() == "中😀","read-only transformation blocked");
        a.onCommand(CmdSha256); require(h.lastCopy.size() == 64 && h.text() == "中😀","hash copies result without editing read-only source");
        h.sci(SCI_SETREADONLY,0); h.text("abc"); h.sci(SCI_SETSEL,0,0); h.lastCopy = "keep";
        a.onCommand(CmdCopyMd5Hash); require(h.lastCopy == "keep","empty original selection leaves clipboard unchanged");
        h.sci(SCI_SETSEL,0,3); a.onCommand(CmdCopyMd5Hash);
        require(h.lastCopy == "900150983cd24fb0d6963f7d28e17f72","original selected MD5 hashes selected text");
        h.sci(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE); h.sci(SCI_SETSELECTION,3,0);
        h.sci(SCI_SETVIRTUALSPACEOPTIONS,SCVS_RECTANGULARSELECTION);
        h.sci(SCI_SETSELECTIONNCARETVIRTUALSPACE,0,2);
        const auto selectionSize = h.sci(SCI_GETSELTEXT);
        std::string selection(selectionSize+1,'\0');
        h.sci(SCI_GETSELTEXT,0,reinterpret_cast<intptr_t>(selection.data())); selection.resize(selection.find('\0'));
        std::string expected; require(DocumentTools::transform(Op::Md5,selection,4,expected,error),"hash native rectangle expected bytes");
        a.onCommand(CmdCopyMd5Hash);
        require(h.lastCopy == expected,"original hash uses native single-row rectangle text including virtual space");
        h.sci(SCI_SETSELECTIONMODE,SC_SEL_STREAM);
        h.sci(SCI_SETREADONLY,0); h.text("{\"x\":1}"); h.sci(SCI_SETEOLMODE,SC_EOL_CRLF); a.onCommand(CmdFormatJson);
        require(h.text() == "{\r\n    \"x\": 1\r\n}","formatting respects output EOL");
        h.text("{\"x\":1}"); a.onCommand(CmdMacroStart); a.onCommand(CmdFormatJson); a.onCommand(CmdMacroStop);
        h.text("{\"x\":2}"); a.onCommand(CmdMacroPlay);
        require(h.text().find("\"x\": 2") != std::string::npos && h.text().find("\r\n") != std::string::npos,"formatting macro stores application operation");
        a.onCommand(CmdUndo); require(h.text() == "{\"x\":2}","format macro is one undo action");
        h.text("const x={a:1}"); a.onCommand(CmdFormatJavascript);
        require(h.text().find("const x =") != std::string::npos && h.text().find("\r\n") != std::string::npos,
                "JavaScript command respects document EOL");
        a.onCommand(CmdUndo); require(h.text() == "const x={a:1}","JavaScript formatting is one undo operation");
        a.onCommand(CmdMacroStart); a.onCommand(CmdFormatJavascript); a.onCommand(CmdMacroStop);
        h.text("const y={b:2}"); a.onCommand(CmdMacroPlay);
        require(h.text().find("const y =") != std::string::npos,"JavaScript formatting replays as a macro command");
    }
    {
        ToolSettings settings;
        settings.tools.push_back({"中文工具","program", "{dir}",{"--file","{file}","{selection}","{{literal}}","{line}:{column}",""}});
        settings.print.landscape = true; settings.print.left = 23; settings.print.syntaxColours = false;
        settings.print.colourMode = 4; settings.print.formFeedPageBreak = true; settings.print.lineNumbers = false;
        settings.print.header = {"$(FILE_NAME)","中文","$(CURRENT_PRINTING_PAGE)","Courier",3,17};
        settings.print.footer = {"$(SHORT_DATE)","","$(TIME)","",0,0};
        const auto path = (temp/"tools.nst").u8string();
        require(saveToolSettings(path,settings,error),"save tools and print settings");
        ToolSettings loaded;
        require(loadToolSettings(path,loaded) && loaded.tools[0].arguments == settings.tools[0].arguments &&
                loaded.tools[0].name == "中文工具" && loaded.print.landscape && loaded.print.left == 23 &&
                !loaded.print.syntaxColours && loaded.print.colourMode == 4 && loaded.print.formFeedPageBreak &&
                !loaded.print.lineNumbers && loaded.print.header.middle == "中文" && loaded.print.header.style == 3 &&
                loaded.print.header.size == 17 && loaded.print.footer.right == "$(TIME)",
                "tools and complete printing settings persist after restart");
        ToolContext context; context.file = (temp/"目录 with spaces"/"a.cpp").u8string(); context.selection = "a\"b;$(echo bad)\n中";
        context.line = 7; context.column = 9;
        ToolInvocation invocation;
        require(expandTool(settings.tools[0],context,invocation,error) && invocation.argv[2] == context.file &&
                invocation.argv[3] == context.selection && invocation.argv[4] == "{literal}" && invocation.argv[5] == "7:9" &&
                invocation.argv[6].empty(),"tool placeholders keep arguments independent including shell-looking selection and empty args");
        context.file.clear(); require(!expandTool(settings.tools[0],context,invocation,error),"saved-file placeholder requires saved file");
        context.bufferName = "未命名"; context.workspace = temp.u8string();
        auto original = settings.tools[0]; original.arguments = {
            "$(FULL_CURRENT_PATH)","$(FILE_NAME)","$(NAME_PART)","$(EXT_PART)","$(CURRENT_DIRECTORY)","{dir}"};
        require(expandTool(original,context,invocation,error) &&
            invocation.argv == std::vector<std::string>{original.executable,"未命名","未命名","未命名","","",temp.u8string()},
            "unsaved original file variables use buffer name and empty parent without workspace fallback");
        context.bufferName = "临时.测试.cpp";
        require(expandTool(original,context,invocation,error) && invocation.argv[1] == "临时.测试.cpp" &&
            invocation.argv[2] == "临时.测试.cpp" && invocation.argv[3] == "临时.测试" && invocation.argv[4] == ".cpp",
            "original unsaved buffer variables retain Unicode name and split extension");
        original.commandLine = "program \"$(FULL_CURRENT_PATH)\" \"$(FILE_NAME)\" \"$(NAME_PART)\" \"$(EXT_PART)\" \"$(CURRENT_DIRECTORY)\"";
        original.executable.clear(); original.arguments.clear();
        require(expandTool(original,context,invocation,error) && invocation.argv ==
            std::vector<std::string>{"program","临时.测试.cpp","临时.测试.cpp","临时.测试",".cpp",""},
            "original Run command line accepts unsaved buffer variables");
        require(!expandTool(settings.tools[0],context,invocation,error),
            "unsaved buffer identity does not satisfy saved-file placeholders");
        auto tool = settings.tools[0]; tool.arguments = {"{unknown}"}; require(!expandTool(tool,context,invocation,error),"unknown tool placeholder rejected");
        tool.arguments = {"{selection}"}; context.selection = std::string("a\0b",3);
        require(!expandTool(tool,context,invocation,error),"tool arguments reject NUL");
        context.selection.assign(32761,'x');
        require(expandTool(tool,context,invocation,error) && invocation.argv[1] == context.selection,
            "tool command is no longer truncated at 32 KiB");
        ResourceLimits budget; budget.externalCommandKiB = 1;
        require(!expandTool(tool,context,invocation,error,budget),"configured expansion budget is enforced");
        std::ofstream(path,std::ios::binary) << "NotepadSharpTools1\n3 0 15 15 15 15\n999\n";
        require(!loadToolSettings(path,loaded) && loaded.tools[0].name == "中文工具","corrupt tool file keeps current settings");
    }
    {
        TestHost host; App app(host); app.start();
        const auto id = app.activeDocument();
        host.send(id,SCI_SETTEXT,0,reinterpret_cast<intptr_t>("unsaved content"));
        app.onCommand(CmdPinTab);
        const auto context = app.toolContext(temp.u8string());
        require(context.file.empty() && context.bufferName == "new 1",
            "actual modified pinned unsaved tab provides undecorated identity while file remains empty");
    }
    {
        ToolSettings settings;
        for (int i = 0;i < 300;++i) settings.tools.push_back({"tool "+std::to_string(i),"program","",{}});
        require(validateToolSettings(settings) && saveToolSettings((temp/"many-tools.nst").u8string(),settings,error),
            "external tools are not limited to 64");
        ToolSettings restored;
        require(loadToolSettings((temp/"many-tools.nst").u8string(),restored) && restored.tools.size() == 300,
            "large tool library survives persistence");
        ToolContext context; context.file = (temp/"directory with spaces"/"name.cpp").u8string();
        context.appPath = std::string(wxStandardPaths::Get().GetExecutablePath().utf8_string());
        context.line = 8; context.column = 4; toolContextText("abc current_word tail",10,context);
        ExternalTool original; original.name = "Run";
        original.commandLine = "\"$(NPP_FULL_FILE_PATH)\" --external-tool-fixture \"$(FULL_CURRENT_PATH)\" \"$(CURRENT_DIRECTORY)\" "
            "\"$(FILE_NAME)\" \"$(NAME_PART)\" \"$(EXT_PART)\" \"$(CURRENT_WORD)\" \"$(CURRENT_LINESTR)\" "
            "\"$(CURRENT_LINE):$(CURRENT_COLUMN)\" \"$(NPP_DIRECTORY)\"" R"( "" "a\"b")";
        ToolInvocation invocation;
        require(expandTool(original,context,invocation,error) && invocation.argv.size() == 13 &&
            invocation.argv[2] == context.file && invocation.argv[4] == "name.cpp" && invocation.argv[5] == "name" &&
            invocation.argv[6] == ".cpp" && invocation.argv[7] == "current_word" &&
            invocation.argv[8] == "abc current_word tail" && invocation.argv[9] == "7:3" &&
            invocation.argv[11].empty() && invocation.argv[12] == R"(a"b)",
            ("original Run placeholders and quote parsing: "+error).c_str());
        ToolSession session;
        require(session.start(invocation,error),"launch expanded original Run command");
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while (!session.finished() && std::chrono::steady_clock::now() < deadline) { wxYield(); session.poll(); wxMilliSleep(2); }
        require(session.finished() && session.exitCode() == 7 && session.output().find("name.cpp") != std::string::npos &&
            session.output().find("current_word") != std::string::npos && session.output().find(R"(a"b)") != std::string::npos,
            "expanded original Run command preserves arguments in real child process");
        context.selection = "chosen text";
        require(expandTool(original,context,invocation,error) && invocation.argv[7] == "chosen text",
            "original CURRENT_WORD prefers selection over caret word");
        auto extraction = original;
        extraction.commandLine = "$(NPP_FULL_FILE_PATH) \"$(UNKNOWN_VARIABLE)\" \"$(UNFINISHED\" \"$(CURRENT_WORD)\"";
        auto spacedContext = context; spacedContext.appPath = "/Applications/Editor With Spaces/editor";
        require(expandTool(extraction,spacedContext,invocation,error) &&
            invocation.argv == std::vector<std::string>{spacedContext.appPath,"$(UNKNOWN_VARIABLE)","$(UNFINISHED","chosen text"},
            "original executable extraction precedes expansion and preserves unrecognized variable text");
        extraction.commandLine = "program $(CURRENT_WORD)";
        require(expandTool(extraction,context,invocation,error) &&
            invocation.argv == std::vector<std::string>{"program","chosen","text"},
            "original argument variables still expand before argument parsing");
        const auto fixtureDirectory = temp/"run executable with spaces"; fs::create_directories(fixtureDirectory);
        const auto fixture = fixtureDirectory/fs::u8path(context.appPath).filename();
#ifdef _WIN32
        fs::copy_file(fs::u8path(context.appPath),fixture);
#else
        fs::create_symlink(fs::u8path(context.appPath),fixture);
#endif
        spacedContext.appPath = fixture.u8string();
        extraction.commandLine = "$(NPP_FULL_FILE_PATH) --external-tool-fixture \"$(UNKNOWN_VARIABLE)\" \"$(CURRENT_WORD)\"";
        require(expandTool(extraction,spacedContext,invocation,error),"expand real executable path with spaces");
        ToolSession extractedSession;
        require(extractedSession.start(invocation,error),"launch real extracted executable without splitting its path");
        const auto extractedDeadline = std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while (!extractedSession.finished() && std::chrono::steady_clock::now() < extractedDeadline) {
            wxYield(); extractedSession.poll(); wxMilliSleep(2);
        }
        require(extractedSession.finished() && extractedSession.exitCode() == 7 &&
            extractedSession.output().find("$(UNKNOWN_VARIABLE)") != std::string::npos &&
            extractedSession.output().find("chosen text") != std::string::npos,
            "actual child receives literal unknown variable and complete selected-text argument");
        context.selection.clear(); toolContextText("first\r\ncurrent word\r\nlast",11,context);
        require(context.lineText == "current word\r\n","original CURRENT_LINESTR includes actual EOL");
        ToolInvocation many; many.argv = {context.appPath,"--external-tool-fixture"};
        for (int n = 0;n < 200;++n) many.argv.push_back("argument-"+std::to_string(n));
#ifndef _WIN32
        many.argv.push_back(std::string(70000,'x'));
#endif
        ToolSession large;
        require(large.start(many,error),"real launcher supports more than 128 arguments within budget");
        const auto until = std::chrono::steady_clock::now()+std::chrono::seconds(10);
        while (!large.finished() && std::chrono::steady_clock::now() < until) { wxYield(); large.poll(); wxMilliSleep(2); }
        require(large.finished() && large.exitCode() == 7 && large.output().find("argument-199") != std::string::npos,
            "real child receives final argument beyond former argument cap");
#ifndef _WIN32
        require(large.output().find("70000:") != std::string::npos,"real child receives argument beyond former 32 KiB cap");
#endif
    }
    {
        TestHost h; App a(h); a.start();
        auto *preview = new MarkdownPreview(h.parent,"sample",[](std::string &text,std::string &) { text = "# 可见标题\n\n**正文**"; return true; });
        preview->Show(); wxYield();
        const auto visible = preview->window()->SelectionToText(); (void)visible;
        require(preview->window()->ToText().Contains("可见标题") && preview->window()->ToText().Contains("正文"),"actual Markdown preview contains rendered heading and text");
        wxString redirect;
        require(preview->window()->OnOpeningURL(wxHTML_URL_IMAGE,"file:///private",&redirect) == wxHTML_BLOCK,"Markdown UI blocks implicit resources");
        delete preview;
        wxImage image(8,8); image.SetRGB(wxRect(0,0,8,8),255,0,0);
        const auto imagePath = (temp/"preview image.png").u8string();
        require(image.SaveFile(wxString::FromUTF8(imagePath),wxBITMAP_TYPE_PNG),"write real Markdown image fixture");
        std::string markdown = "# live\n\n![图片](preview%20image.png)\n\n$x^2$";
        auto *rich = new MarkdownPreview(h.parent,"rich",[&](std::string &text,std::string &) { text = markdown; return true; },temp.u8string());
        rich->Show(); wxYield();
        require(rich->imageCount() == 2 && rich->exportHtml().find("data:image/png;base64,") != std::string::npos &&
                rich->exportHtml().find("data:image/svg+xml;base64,") != std::string::npos &&
                rich->exportHtml().find("memory:") == std::string::npos,"actual preview renders local image/math and exports self-contained images");
        markdown += "\n\nupdated";
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(3);
        while (!rich->window()->ToText().Contains("updated") && std::chrono::steady_clock::now() < deadline) {
            wxYield(); wxMilliSleep(2);
        }
        require(rich->window()->ToText().Contains("updated") && rich->imageCount() == 2,
                "actual Markdown timer refreshes edited text and keeps image resources");
        delete rich;
        wxBitmap bitmap(794,1123); wxMemoryDC dc(bitmap); dc.SetBackground(*wxWHITE_BRUSH); dc.Clear();
        const auto setup = printSetup(PrintSettings{});
        std::string text;
        for (int i = 0; i < 500; ++i) text += "中 line " + std::to_string(i) + "\n";
        TextPrintout print(h.parent,"document",text,"Courier",12,setup);
        print.SetDC(&dc); print.SetPageSizePixels(794,1123); print.SetPageSizeMM(210,297);
        print.SetPPIScreen(96,96); print.SetPPIPrinter(96,96); print.SetPaperRectPixels(wxRect(0,0,794,1123));
        print.OnPreparePrinting();
        require(print.pageCount() > 1 && print.HasPage(1) && !print.HasPage(static_cast<int>(print.pageCount()+1)),"print snapshot paginates real Scintilla content");
        require(print.OnPrintPage(1) && print.OnPrintPage(static_cast<int>(print.pageCount())),"actual first and last print pages render into memory DC");
#ifdef __WXOSX_COCOA__
        const auto lastBegin = static_cast<size_t>(print.pageOffsets()[print.pageCount()-1]);
        require(print.snapshot()->send(NS_SCI_GETPRINTLINECONTEXT) ==
            std::count(text.begin(),text.begin()+lastBegin,'\n'),"last bounded print page retains global source line numbers");
        PrintContext selectionContext; selectionContext.sourceLineOffset = 8000; selectionContext.sourceContinuation = true;
        TextPrintout selection(h.parent,"selection","tail of line\nnext line\n","Courier",12,setup,nullptr,true,{},PrintSettings{},selectionContext);
        selection.SetDC(&dc); selection.SetPageSizePixels(794,1123); selection.SetPageSizeMM(210,297);
        selection.SetPPIScreen(96,96); selection.SetPPIPrinter(96,96); selection.SetPaperRectPixels(wxRect(0,0,794,1123));
        selection.OnPreparePrinting(); require(selection.OnPrintPage(1) &&
            selection.snapshot()->send(NS_SCI_GETPRINTLINECONTEXT) == 8000 &&
            selection.snapshot()->send(NS_SCI_GETPRINTLINECONTEXT,1),
            "selection printing starts with its source line offset and suppresses a continued line numeral");
        selection.SetDC(nullptr);
#endif
        print.SetDC(nullptr);
        h.text("int value = 42; // comment");
        h.sci(SCI_SETILEXER,0,reinterpret_cast<intptr_t>(CreateLexer("cpp")));
        h.sci(SCI_SETKEYWORDS,0,reinterpret_cast<intptr_t>("int"));
        h.sci(SCI_STYLESETFORE,5,0x0000ff); h.sci(SCI_STYLESETBOLD,5,1);
        const auto syntax = PrintSyntax::capture([&](unsigned msg,uintptr_t w,intptr_t l) {
            return h.sci(msg,w,l);
        },0,static_cast<int>(h.sci(SCI_GETLENGTH)));
        TextPrintout coloured(h.parent,"coloured","int value = 42; // comment","Courier",12,setup,&syntax);
        require(coloured.snapshot()->send(SCI_GETSTYLEAT,0) == 5 &&
                coloured.snapshot()->send(SCI_STYLEGETFORE,5) == 0x0000ff &&
                coloured.snapshot()->send(SCI_STYLEGETBOLD,5) == 1,"print snapshot copies source lexer colours and font styles");
        h.text("changed source");
        require(coloured.snapshot()->GetText().Contains("int value"),"printing snapshot remains independent after source edit");
        dc.Clear();
        coloured.SetDC(&dc); coloured.SetPageSizePixels(794,1123); coloured.SetPageSizeMM(210,297);
        coloured.SetPPIScreen(96,96); coloured.SetPPIPrinter(96,96); coloured.SetPaperRectPixels(wxRect(0,0,794,1123));
        coloured.OnPreparePrinting(); require(coloured.OnPrintPage(1),"colour print renders to memory DC");
        dc.SelectObject(wxNullBitmap);
        const auto printed = bitmap.ConvertToImage(); size_t red = 0;
        for (int y = 0; y < printed.GetHeight(); ++y) for (int x = 0; x < printed.GetWidth(); ++x)
            if (printed.GetRed(x,y) > printed.GetGreen(x,y)+40 && printed.GetRed(x,y) > printed.GetBlue(x,y)+40) ++red;
        require(red > 0,"rendered print page contains actual red syntax pixels");
        coloured.SetDC(nullptr);
    }
    {
        std::fprintf(stderr,"[print-parity] settings import and native page layout\n");
        const auto config = temp/"print-config.xml";
        require(writeFileAtomic(config.u8string(),
            "<NotepadPlus><GUIConfigs><GUIConfig name=\"Print\" lineNumber=\"no\" formFeedPageBreak=\"yes\" printOption=\"4\""
            " headerLeft=\"$(FILE_NAME)\" headerMiddle=\"中间\" headerRight=\"$(CURRENT_PRINTING_PAGE)\""
            " headerFontName=\"Courier\" headerFontStyle=\"3\" headerFontSize=\"18\" footerRight=\"$(TIME)\""
            " margeLeft=\"10\" margeTop=\"12\" margeRight=\"11\" margeBottom=\"13\"/></GUIConfigs></NotepadPlus>",error),
            "write original print configuration");
        EditorSettings editor; ToolSettings tools; NppImportReport report;
        require(readNppConfiguration(config.u8string(),editor,error,&tools,&report) && report.omitted.empty() &&
            !tools.print.lineNumbers && tools.print.formFeedPageBreak && tools.print.colourMode == 4 &&
            tools.print.header.size == 18 && tools.print.header.style == 3 && tools.print.top == 12,
            "original print XML imports all fields without omitted preferences");
        PrintContext context; context.file = "/tmp/中文.txt"; context.time = wxDateTime(1,wxDateTime::Dec,2026,13,24);
        require(context.expand("$(FILE_NAME) $(CURRENT_PRINTING_PAGE) $(TIME)",7) == "中文.txt 7 13:24",
            "print variables expand real file identity current page and stable print time");
        wxFrame parent(nullptr,wxID_ANY,"print parity");
        wxBitmap bitmap(794,1123,24); wxMemoryDC dc(bitmap);
        const auto device = [&](wxPrintout &print,wxDC *target = nullptr) {
            print.SetDC(target ? target : &dc); print.SetPageSizePixels(794,1123); print.SetPageSizeMM(210,297);
            print.SetPPIScreen(96,96); print.SetPPIPrinter(96,96); print.SetPaperRectPixels(wxRect(0,0,794,1123));
        };
        const std::string text = "before中\fafter😀\f\flast";
        auto setup = printSetup(tools.print);
        TextPrintout ordinary(&parent,"print",text,"Courier",12,setup,nullptr,true,{},tools.print,context);
        device(ordinary); ordinary.OnPreparePrinting();
        require(ordinary.pageOffsets() == std::vector<int>({0,10,20,21,25}),
            "form feed ends ordinary page after complete Unicode scalar and consumes consecutive FF");
        require(ordinary.snapshot()->send(SCI_GETPRINTCOLOURMODE) == 4 && ordinary.snapshot()->send(SCI_GETMARGINWIDTHN,0) == 0,
            "actual print editor uses selected original colour mode and disables line numbers");
        dc.SetBackground(*wxWHITE_BRUSH); dc.Clear(); require(ordinary.OnPrintPage(1),"print custom page bands through actual native range formatter");
        const auto body = ordinary.bodyRect();
        const int bodyTop = dc.LogicalToDeviceY(body.y),bodyBottom = dc.LogicalToDeviceY(body.GetBottom());
        dc.SelectObject(wxNullBitmap); const auto image = bitmap.ConvertToImage(); size_t above = 0,below = 0;
        for (int y = 0;y < image.GetHeight();++y) for (int x = 0;x < image.GetWidth();++x)
            if (image.GetRed(x,y) < 200 || image.GetGreen(x,y) < 200 || image.GetBlue(x,y) < 200) {
                if (y < bodyTop) ++above; if (y > bodyBottom) ++below;
            }
        require(above > 20 && below > 20,"rendered page contains visible custom header and footer pixels");
        dc.SelectObject(bitmap);
        for (const auto &example : std::vector<std::pair<std::string,bool>>{{".profile",true},{"draft.a b",false}}) {
            auto bands = tools.print; bands.header.left = "$(EXT_PART)"; bands.footer.left = "$(NAME_PART)";
            bands.header.middle.clear(); bands.header.right.clear(); bands.footer.middle.clear(); bands.footer.right.clear();
            auto special = context; special.file = example.first;
            wxRect region; int top = 0,bottom = 0;
            const auto render = [&](const PrintContext &value,bool reference) {
                // Each page owns its drawing state and pixels; clearing a reused
                // print DC must not carry clipping or old text into the comparison.
                wxBitmap page(794,1123,24); wxMemoryDC drawing(page);
                drawing.SetBackground(*wxWHITE_BRUSH); drawing.Clear();
                TextPrintout print(&parent,"file variables","body\n","Courier",12,setup,nullptr,true,{},bands,value);
                device(print,&drawing); print.OnPreparePrinting();
                require(print.OnPrintPage(1),"render original special filename variables in actual page bands");
                if (reference) require(print.bodyRect() == region,
                    "blank variable reference keeps the same bands and separator lines");
                else {
                    region = print.bodyRect();
                    top = drawing.LogicalToDeviceY(region.y); bottom = drawing.LogicalToDeviceY(region.GetBottom());
                }
                print.SetDC(nullptr); drawing.SelectObject(wxNullBitmap);
                return page.ConvertToImage();
            };
            const auto pixels = render(special,false);
            auto empty = special; empty.file.clear();
            const auto blank = render(empty,true);
            size_t header = 0,footer = 0;
            for (int y = 0;y < pixels.GetHeight();++y) for (int x = 0;x < pixels.GetWidth();++x)
                if (pixels.GetRed(x,y) != blank.GetRed(x,y) || pixels.GetGreen(x,y) != blank.GetGreen(x,y) ||
                    pixels.GetBlue(x,y) != blank.GetBlue(x,y)) {
                    if (y < top) ++header; if (y > bottom) ++footer;
                }
            const bool matched = example.second ? header > 20 && footer == 0 : header == 0 && footer > 20;
            if (!matched) std::fprintf(stderr,"[file-variable-print] file=%s header=%zu footer=%zu top=%d bottom=%d\n",
                example.first.c_str(),header,footer,top,bottom);
            require(matched,
                "dotfile prints only EXT_PART and spaced extension prints only NAME_PART");
        }
        auto noBands = tools.print; noBands.header = {}; noBands.footer = {};
        TextPrintout blankBands(&parent,"print",text,"Courier",12,setup,nullptr,true,{},noBands,context);
        device(blankBands); blankBands.OnPreparePrinting();
        require(blankBands.bodyRect().height > body.height && blankBands.bodyRect().y < body.y,
            "empty page bands release reserved body space");
        const auto sourcePath = temp/"print-formfeed.txt";
        require(writeFileAtomic(sourcePath.u8string(),text,error),"write full print formfeed fixture");
        DiskDocument::Progress progress;
        auto document = DiskDocument::open(sourcePath.u8string(),(temp/"formfeed-cache").u8string(),progress,error);
        auto source = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
        StreamingTextPrintout streaming(&parent,"print",source,setup,false,{},nullptr,nullptr,true,{},tools.print,context);
        device(streaming); streaming.OnPreparePrinting();
        require(streaming.error().empty() && streaming.pageOffsets() == std::vector<uint64_t>({0,10,20,21,25}) &&
            streaming.OnPrintPage(1) && streaming.OnPrintPage(3) && streaming.OnPrintPage(4),
            "streaming native printing uses identical FF page boundaries and renders consecutive blank page");
        ordinary.SetDC(nullptr); blankBands.SetDC(nullptr); streaming.SetDC(nullptr); document->discard();
    }
    {
        const auto path = temp/"stream-print.txt";
        std::string text;
        for (int row = 0;row < 1800;++row) text += "中😀 printing row "+std::to_string(row)+"\r\n";
        const auto longBegin = text.size(),longEnd = longBegin+70000;
        text += std::string(70000,'x')+"中😀\r\nFINAL PRINT PAGE";
        { std::ofstream out(path,std::ios::binary); out << text; }
        DiskDocument::Progress progress;
        auto document = DiskDocument::open(path.u8string(),(temp/"print-cache").u8string(),progress,error);
        require(!!document,"open immutable full print fixture");
        auto source = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
        require(!!source,"create full print spool");
        const auto spoolPath = source->path();
        TestHost host;
        wxBitmap bitmap(794,1123,24); wxMemoryDC dc(bitmap);
        const auto setup = printSetup({});
        auto device = [&](StreamingTextPrintout &print) {
            print.SetDC(&dc); print.SetPageSizePixels(794,1123); print.SetPageSizeMM(210,297);
            print.SetPPIScreen(96,96); print.SetPPIPrinter(96,96); print.SetPaperRectPixels(wxRect(0,0,794,1123));
        };
        {
            StreamingTextPrintout print(host.parent,"full document",source,setup,false);
            device(print); print.OnPreparePrinting();
            require(print.error().empty() && print.pageCount() > 10 &&
                print.pageOffsets().front() == 0 && print.pageOffsets().back() == text.size(),
                "streaming print pagination covers complete source including data beyond editor page");
            TextPrintout reference(host.parent,"reference",text,"Courier",12,setup);
            reference.SetDC(&dc); reference.SetPageSizePixels(794,1123); reference.SetPageSizeMM(210,297);
            reference.SetPPIScreen(96,96); reference.SetPPIPrinter(96,96); reference.SetPaperRectPixels(wxRect(0,0,794,1123));
            reference.OnPreparePrinting();
            require(std::vector<uint64_t>(reference.pageOffsets().begin(),reference.pageOffsets().end()) == print.pageOffsets(),
                "disk and ordinary printing have identical complete page coverage for Unicode CRLF and wrapped long lines");
            // The native range API can double-count an already printed wrapped-line prefix.
            // Uniform ASCII continuation must consume the same number of bytes per full page.
            uint64_t continuation = 0;
            for (size_t page = 1;page < print.pageOffsets().size();++page) {
                const auto begin = print.pageOffsets()[page-1],end = print.pageOffsets()[page];
                if (begin < longBegin || end > longEnd) continue;
                if (!continuation) continuation = end-begin;
                require(end-begin == continuation,"wrapped long-line continuation never skips a previously printed prefix");
            }
            reference.SetDC(nullptr);
            for (size_t page = 1;page < print.pageOffsets().size();++page) {
                const auto end = static_cast<size_t>(print.pageOffsets()[page]);
                require(end > print.pageOffsets()[page-1] && end-print.pageOffsets()[page-1] <= StreamingTextPrintout::WindowLimit,
                    "print page ranges advance with bounded text windows");
                require(end == text.size() || (static_cast<unsigned char>(text[end])&0xc0) != 0x80,
                    "physical print pages never split Unicode scalars");
                require(end == text.size() || text[end-1] != '\r' || text[end] != '\n',
                    "physical print pages never split CRLF");
            }
#ifdef __WXOSX_COCOA__
            const auto wrappedPage = std::find_if(print.pageOffsets().begin(),print.pageOffsets().end(),
                [&](uint64_t begin) { return begin > longBegin && begin < longEnd; });
            require(wrappedPage != print.pageOffsets().end(),"find remote wrapped print page");
            const int page = std::distance(print.pageOffsets().begin(),wrappedPage)+1;
            require(print.OnPrintPage(page) && print.snapshot()->send(NS_SCI_GETPRINTLINECONTEXT,1),
                "streamed mid-line print window suppresses repeated native line numbers");
            uint64_t lines = 0; char previous = 0;
            for (size_t n = 0;n < *wrappedPage;++n) {
                if (text[n] == '\r' || (text[n] == '\n' && previous != '\r')) ++lines;
                previous = text[n];
            }
            require(print.snapshot()->send(NS_SCI_GETPRINTLINECONTEXT) == static_cast<intptr_t>(lines),
                "streamed continuation retains global Unicode CRLF source line count");
#endif
            require(document->replace(0,document->size(),"later editor content",error),
                "edit original after print pagination");
#ifdef __APPLE__
            {
                wxPrintDialogData data(setup.GetPrintData());
                auto *preview = new wxPrintPreview(
                    new StreamingTextPrintout(host.parent,"native preview",source,setup,false),
                    new StreamingTextPrintout(host.parent,"native printer",source,setup,false),&data);
                require(preview->IsOk(),"native macOS full-file preview initializes");
                wxPreviewFrame frame(preview,host.parent,"Full print preview",wxDefaultPosition,wxSize(900,700));
                frame.Initialize(); frame.Show(); wxYieldIfNeeded();
                require(preview->RenderPage(1) && preview->GetMaxPage() > 10 &&
                    preview->RenderPage(preview->GetMaxPage()),"native macOS preview renders complete first and last pages");
            }
#endif
            source.reset();
            require(fs::exists(fs::u8path(spoolPath)),"print object retains shared spool after producer releases it");
            require(print.OnPrintPage(1) && print.OnPrintPage(static_cast<int>(print.pageCount()/2)) &&
                print.OnPrintPage(static_cast<int>(print.pageCount())),
                "full print first middle and last pages draw using real Scintilla into memory DC");
            require(print.snapshot()->GetText().Contains("FINAL PRINT PAGE") &&
                print.snapshot()->GetTextLength() <= static_cast<int>(StreamingTextPrintout::WindowLimit),
                "last page renders original immutable text in bounded control");
            int first = 0,last = 0,from = 0,to = 0;
            print.GetPageInfo(&first,&last,&from,&to);
            require(first == 1 && last == static_cast<int>(print.pageCount()) && !print.HasPage(last+1),
                "native printer page range reflects full spool");
            print.SetDC(nullptr);
        }
        require(!fs::exists(fs::u8path(spoolPath)),"print lifetime releases entire spool");
        source = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
        StreamingTextPrintout cancelled(host.parent,"cancel",source,setup,false,[](uint64_t,size_t) { return false; });
        device(cancelled); cancelled.OnPreparePrinting();
        require(cancelled.pageCount() == 0 && !cancelled.HasPage(1) && !cancelled.error().empty(),
            "cancelled pagination cannot print partial page list");
        cancelled.SetDC(nullptr);
        require(document->replace(0,document->size(),{},error),"make empty print source");
        auto empty = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
        StreamingTextPrintout blank(host.parent,"empty",empty,setup,false);
        device(blank); blank.OnPreparePrinting();
        require(blank.pageCount() == 1 && blank.OnPrintPage(1),"empty full document prints one page");
        blank.SetDC(nullptr); document->discard();
    }
    {
        const auto executable = std::string(wxStandardPaths::Get().GetExecutablePath().utf8_string());
        ToolInvocation invocation; invocation.argv = {executable,"--external-tool-fixture","a b",R"(x";$(bad))","中文",""};
        invocation.directory = temp.u8string();
        auto wait = [](ToolSession &session) {
            const auto until = std::chrono::steady_clock::now()+std::chrono::seconds(10);
            while (!session.finished() && std::chrono::steady_clock::now() < until) { wxYield(); session.poll(); wxMilliSleep(2); }
            require(session.finished(),"external tool completes without UI blocking");
        };
        ToolSession session;
        require(session.start(invocation,error),"start actual asynchronous external tool");
        wait(session);
        require(session.exitCode() == 7 && session.output().find("a b") != std::string::npos &&
                session.output().find("中文") != std::string::npos && session.output().find(R"(x";$(bad))") != std::string::npos &&
                session.output().find("0:\n") != std::string::npos && session.errors() == std::string("error\0tail\n",11),
                "actual process captures exit code stdout stderr Unicode empty and shell-looking argv");
        ToolSession stopped;
        invocation.argv = {executable,"--external-tool-fixture","hold"};
        const auto stopStart = std::chrono::steady_clock::now();
        require(stopped.start(invocation,error) && stopped.stop(),"stop actual long-running tool");
        wait(stopped); require(stopped.stopped() && stopped.exitCode() != 0 &&
                              std::chrono::steady_clock::now()-stopStart < std::chrono::seconds(2),
                              "stopped tool actually terminates before natural completion");
        ToolSession running;
        require(running.start(invocation,error),"start observable running tool");
        const auto readyUntil = std::chrono::steady_clock::now()+std::chrono::seconds(2);
        while (running.output().empty() && std::chrono::steady_clock::now() < readyUntil) { wxYield(); running.poll(); wxMilliSleep(2); }
        require(running.output() == "ready\n" && running.stop(),"stop tool after observing running child");
        const auto startedStop = std::chrono::steady_clock::now();
        wait(running);
        require(running.exitCode() != 0 && std::chrono::steady_clock::now()-startedStop < std::chrono::seconds(2),
                "observed tool terminates promptly after stop");
        ToolSession flood;
        invocation.argv = {executable,"--external-tool-fixture","flood"};
        require(flood.start(invocation,error),"start output-limited tool"); wait(flood);
        require(flood.truncated() && flood.exitCode() != 0 && flood.output().size()+flood.errors().size() == ToolSession::limit,"output cap stops process and keeps bounded raw bytes");
    }
}
