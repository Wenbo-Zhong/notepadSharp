#pragma once
#include "ColumnEditing.h"
#include <sstream>

inline void runColumnEditingTests(const std::filesystem::path &temp) {
    namespace fs = std::filesystem;
    const auto root = temp/"column-editing"; fs::create_directories(root);
    std::string error,bytes;
    std::fprintf(stderr,"[column-editing] original numeric formats and old macro compatibility\n");
    for (const auto &[input,format,expected] : std::vector<std::tuple<std::string,int,int32_t>>{
        {"",0,0},{"  +42",0,42},{"ff",1,255},{"0X7F",4,127},{"17",2,15},{"101",3,5},
        {"-2",0,-2},{"2147483647",0,INT32_MAX},{"-2147483648",0,INT32_MIN}}) {
        int32_t number;
        require(parseColumnNumber(input,format,number) && number == expected,"current-base signed 32-bit original parsing");
    }
    for (const auto &[input,format] : std::vector<std::pair<std::string,int>>{
        {"-1",0},{"2147483648",0},{"42 ",0},{"8",2},{"2",3},{"xyz",1},{"+",0}}) {
        int32_t number; require(!parseColumnNumber(input,format,number),"invalid original column number is refused");
    }
    for (const auto &[format,start,step,repeat,leading,expected] :
        std::vector<std::tuple<int,int64_t,int64_t,uint64_t,int,std::vector<std::string>>>{
            {0,8,1,2,1,{"08","08","09","09","10","10","11"}},
            {1,15,1,1,1,{"0f","10","11"}},{4,15,1,1,2,{" F","10","11"}},
            {2,7,1,1,1,{"07","10","11"}},{3,6,1,1,1,{"0110","0111","1000","1001"}},
            {0,-2,2,1,0,{"18446744073709551614","0","2","4"}},
            {0,2,-2,1,0,{"2","0","18446744073709551614","18446744073709551612"}}}) {
        ColumnRequest request; request.cancelled = false; request.original = true;
        request.format = format; request.start = start; request.step = step; request.repeat = repeat; request.leading = leading;
        ColumnSequence sequence; require(sequence.prepare(request,expected.size(),error),error.c_str());
        for (size_t i = 0;i < expected.size();++i) {
            require(sequence.text(i,bytes,error) && bytes == expected[i],"original repeat, automatic width, base and modular arithmetic");
        }
    }
    ColumnRequest original; original.original = true; original.cancelled = false; original.start = 8;
    original.step = 1; original.repeat = 2; original.leading = 1;
    ColumnSequence prefixed;
    original.prefix = "编号-";
    require(prefixed.prepare(original,6,error) && prefixed.text(0,bytes,error) && bytes == "编号-08" &&
        prefixed.text(4,bytes,error) && bytes == "编号-10","prefix precedes padded numbers");
    MacroStep step; step.kind = 3; step.column = original;
    std::ostringstream macroBytes; App::writeMacroSteps(macroBytes,{step});
    std::istringstream macroInput(macroBytes.str()); std::vector<MacroStep> steps;
    require(App::readMacroSteps(macroInput,steps) && steps.size() == 1 && steps[0].column.original &&
        steps[0].column.prefix == original.prefix && steps[0].column.repeat == 2 && steps[0].column.leading == 1,"new macro version retains complete original column request");
    {
        EditorSettings saved,restored; saved.columnEditor.prefix = original.prefix;
        const auto config = (root/"prefixed.nsp").u8string();
        require(saveSettings(config,saved) && loadSettings(config,restored) &&
            restored.columnEditor.prefix == original.prefix,"Unicode column prefix survives restart");
        saved.columnEditor.prefix = "invalid\n";
        require(!validateSettings(saved),"column prefix must be single-line");
    }
    original.prefix.clear();
    std::istringstream oldMacro("NotepadSharpMacro4\n1\n3 0 0 0 \"\" \"legacy\" -2 2 3 1 0\n");
    require(App::readMacroSteps(oldMacro,steps) && !steps[0].column.original && steps[0].column.start == -2,
        "version four column retains signed numbering and selected-line behavior");
    {
        ColumnRequest overflow; overflow.cancelled = false; overflow.start = INT64_MAX; overflow.step = 1;
        ColumnSequence sequence;
        require(!sequence.prepare(overflow,2,error),"legacy positive overflow refuses before editing");
        overflow.start = INT64_MIN; overflow.step = -1;
        require(!sequence.prepare(overflow,2,error),"legacy negative overflow refuses before editing");
    }
    std::fprintf(stderr,"[column-editing] actual original configuration and dialog\n");
    EditorSettings settings;
    const auto config = root/"config.xml";
    require(writeFileAtomic(config.u8string(),R"XML(<NotepadPlus><ColumnEditor choice="number">
        <text content="中文"/><number initial="15" increase="1" repeat="2" formatChoice="hexuc"
        leadingChoice="spaces"/></ColumnEditor></NotepadPlus>)XML",error),error.c_str());
    require(readNppConfiguration(config.u8string(),settings,error) && settings.columnEditor.initial == 15 &&
        settings.columnEditor.repeat == 2 && settings.columnEditor.format == 4 && settings.columnEditor.leading == 2 &&
        settings.columnEditor.text == "中文","original ColumnEditor-only configuration migrates all saved parameters");
    settings.dialogTranslations["ColumnEditor"].attributes["title"] = "Translated column";
    settings.dialogTranslations["ColumnEditor"].items[2030] = "Translated initial";
    settings.dialogTranslations["ColumnEditor"].combos[2039] = {"Plain","Zero","Space"};
    require(saveSettings((root/"settings.nsp").u8string(),settings),"native column state saves with dialog language");
    EditorSettings restored;
    require(loadSettings((root/"settings.nsp").u8string(),restored) && restored.columnEditor.format == 4 &&
        restored.columnEditor.text == "中文" && restored.columnEditor.repeat == 2,"native column state restores after restart");
    require(serializeSettings(restored,bytes),"serialize column settings fixture");
    const auto previous = bytes.substr(0,bytes.find("ColumnEditor1 "));
    require(writeFileAtomic((root/"legacy.nsp").u8string(),previous,error) &&
        loadSettings((root/"legacy.nsp").u8string(),restored) && restored.columnEditor.initial == -1,
        "old settings without optional column state remain readable");
    TestHost host; App app(host); host.observer = &app; app.start();
    {
        ColumnDialog dialog(host.parent,settings);
        const auto field = [&](const char *name) { return dynamic_cast<wxTextCtrl *>(dialog.FindWindowByName(name,&dialog)); };
        auto *start = field("column_start"),*increase = field("column_step"),*repeat = field("column_repeat");
        auto *format = dynamic_cast<wxChoice *>(dialog.FindWindowByName("column_format",&dialog));
        auto *hexCase = dynamic_cast<wxChoice *>(dialog.FindWindowByName("column_hex_case",&dialog));
        auto *leading = dynamic_cast<wxChoice *>(dialog.FindWindowByName("column_leading",&dialog));
        require(start && increase && repeat && format && hexCase && leading && dialog.GetTitle() == "Translated column" &&
            start->GetValue() == "F" && increase->GetValue() == "1" && repeat->GetValue() == "2" &&
            leading->GetString(2) == "Space","actual translated dialog restores radix, case and independent repeat input");
        format->SetSelection(3); wxCommandEvent change(wxEVT_CHOICE,format->GetId()); format->GetEventHandler()->ProcessEvent(change);
        require(start->GetValue() == "1111" && repeat->GetValue() == "10","format change preserves numeric values and reformats every field");
        auto *prefix = dynamic_cast<wxTextCtrl *>(dialog.FindWindowByName("column_prefix",&dialog));
        require(prefix && prefix->IsEnabled(),"number mode exposes the prefix field");
        prefix->SetValue("编号-");
        repeat->SetValue("0");
        require(dialog.readRequest() && dialog.result().prefix == "编号-" && dialog.result().repeat == 1 && dialog.result().start == 15 &&
            dialog.result().format == 3,"zero repeat becomes one in actual column dialog");
        start->SetValue("2");
        auto *failure = dynamic_cast<wxStaticText *>(dialog.FindWindowByName("column_error",&dialog));
        require(start->GetValue() == "1111","restore last valid binary value");
        require(failure && !failure->GetLabel().empty(),
            "invalid binary input restores last valid number and explains the invalid field");
        require(app.rememberColumnEditor(dialog.state()),"remember actual dialog state without resetting document settings");
    }
    {
        ColumnDialog reopened(host.parent,app.settings());
        auto *format = dynamic_cast<wxChoice *>(reopened.FindWindowByName("column_format",&reopened));
        auto *start = dynamic_cast<wxTextCtrl *>(reopened.FindWindowByName("column_start",&reopened));
        require(format->GetSelection() == 3 && start->GetValue() == "1111","reopening the column dialog keeps changes made before close");
    }
    std::fprintf(stderr,"[column-editing] real ordinary and paged document output\n");
    const auto reset = [&](const std::string &text) {
        host.sci(SCI_CLEARSELECTIONS); host.sci(SCI_SETSELECTIONMODE,SC_SEL_STREAM);
        host.text(text.c_str()); host.sci(SCI_EMPTYUNDOBUFFER); host.lastAlert.clear();
    };
    {
        reset("p\nabcd\nx\nTAIL"); host.sci(SCI_SETSEL,0,4);
        TestHost reference; App referenceApp(reference); reference.observer = &referenceApp; referenceApp.start();
        reference.text("p\nabcd\nx\nTAIL"); reference.sci(SCI_SETSEL,0,4);
        size_t index = 0;
        for (const auto &row : {"ab8cd","x 8","TA9IL"}) {
            const auto line = ++index;
            reference.sci(SCI_SETTARGETRANGE,reference.sci(SCI_POSITIONFROMLINE,line),reference.sci(SCI_GETLINEENDPOSITION,line));
            reference.sci(SCI_REPLACETARGET,std::char_traits<char>::length(row),reinterpret_cast<intptr_t>(row));
        }
        auto request = original; request.leading = 0; app.insertColumn(request);
        require(host.text() == reference.text() && host.sci(SCI_GETCURRENTPOS) == reference.sci(SCI_GETCURRENTPOS) &&
            host.sci(SCI_GETANCHOR) == reference.sci(SCI_GETANCHOR),
            "ordinary column keeps actual original whole-line replacement caret and selection movement");
    }
    reset("unchanged\nab\nx\n");
    host.sci(SCI_SETSEL,0,11); // Caret is in line two; the ordinary selection is not the scope.
    ColumnRequest text; text.cancelled = false; text.original = true; text.numbers = false; text.text = "中";
    app.insertColumn(text);
    require(host.text() == "unchanged\na中b\nx中\n 中","ordinary column begins at caret and includes EOF empty line");
    app.onCommand(CmdUndo);
    require(host.text() == "unchanged\nab\nx\n" && !host.sci(SCI_CANUNDO),"original full-tail column has one complete undo");
    reset("a\tb\nab\n");
    host.sci(SCI_SETSEL,2,2); app.insertColumn(text);
    require(host.text() == "a\t中b\nab  中\n    中","original visual column follows tabs and pads short/EOF rows");
    reset("abcd\nabcd\nabcd");
    host.sci(SCI_SETSELECTION,12,11); host.sci(SCI_ADDSELECTION,2,1); host.sci(SCI_ADDSELECTION,6,7);
    host.sci(SCI_SETMAINSELECTION,1);
    original.start = 8; original.repeat = 1; original.leading = 1;
    app.insertColumn(original);
    require(host.text() == "a08cd\na09cd\na10cd" && host.sci(SCI_GETSELECTIONS) == 3 &&
        host.sci(SCI_GETMAINSELECTION) == 1,"numbering follows document order and preserves multi-selection order/main selection");
    require(host.sci(SCI_GETSELECTIONNANCHOR,0) == 13 && host.sci(SCI_GETSELECTIONNCARET,0) == 15 &&
        host.sci(SCI_GETSELECTIONNANCHOR,2) == 9 && host.sci(SCI_GETSELECTIONNCARET,2) == 7,
        "multi-selection inserted numbers retain forward and reverse directions");
    app.onCommand(CmdUndo); require(host.text() == "abcd\nabcd\nabcd","multi-selection numbering undoes as a group");
    reset("abcd\nabcd\n");
    original.start = 9;
    host.sci(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
    host.sci(SCI_SETRECTANGULARSELECTIONANCHOR,2); host.sci(SCI_SETRECTANGULARSELECTIONCARET,7);
    app.insertColumn(original);
    require(host.text() == "ab09cd\nab10cd\n" && host.sci(SCI_GETSELECTIONS) == 2 &&
        host.sci(SCI_SELECTIONISRECTANGLE),"actual rectangle remains rectangular after replacing its column numbers");
    reset("abcd");
    host.sci(SCI_SETSELECTIONMODE,SC_SEL_RECTANGLE);
    host.sci(SCI_SETRECTANGULARSELECTIONANCHOR,1); host.sci(SCI_SETRECTANGULARSELECTIONCARET,2);
    app.insertColumn(original);
    require(host.text() == "abcd","original one-row rectangle has no column-mode replacement positions");
    reset("a\nbb\nccc");
    original.start = 8;
    host.sci(SCI_SETVIRTUALSPACEOPTIONS,SCVS_USERACCESSIBLE|SCVS_RECTANGULARSELECTION);
    host.sci(SCI_SETSELECTION,1,1); host.sci(SCI_ADDSELECTION,4,4);
    host.sci(SCI_SETSELECTIONNANCHORVIRTUALSPACE,0,3); host.sci(SCI_SETSELECTIONNCARETVIRTUALSPACE,0,5);
    host.sci(SCI_SETSELECTIONNANCHORVIRTUALSPACE,1,2); host.sci(SCI_SETSELECTIONNCARETVIRTUALSPACE,1,4);
    app.insertColumn(original);
    require(host.text() == "a   8\nbb  9\nccc" && host.sci(SCI_GETSELECTIONS) == 2 &&
        !host.sci(SCI_GETSELECTIONNANCHORVIRTUALSPACE,0) && !host.sci(SCI_GETSELECTIONNCARETVIRTUALSPACE,1),
        "virtual-space selections are padded, replaced and preserved without leftover virtual coordinates");
    reset("a\nb\n");
    host.sci(SCI_SETSEL,0,0); original.start = 8; original.repeat = 2;
    app.insertColumn(original);
    require(host.text() == "8a\n8b\n9","original automatic width uses first/final number across EOF row");
    const auto nativeOutput = host.text();
    for (const auto &encoding : {"UTF-8 BOM","UTF-16 LE","UTF-32 BE","GB18030"}) {
        const auto path = root/("source-"+std::string(encoding)+".txt");
        require(TextEncoding::encode("a\nb\n",encoding,bytes,error) && writeFileAtomic(path.u8string(),bytes,error),error.c_str());
        DiskDocument::Progress progress;
        auto doc = DiskDocument::open(path.u8string(),(root/("cache-"+std::string(encoding))).u8string(),progress,error);
        require(bool(doc),error.c_str());
        DiskTransformRequest request; request.column = true; request.insertion = original;
        request.begin = request.end = request.caret = doc->contentStart();
        DiskDocument::Match result;
        require(doc->transform(request,result,progress,error),error.c_str());
        std::string actual;
        require(doc->read(0,size_t(doc->size()),actual,error) && TextEncoding::encode(nativeOutput,encoding,bytes,error) &&
            actual == bytes,"paged original column matches ordinary output and preserves each source encoding");
        require(doc->undo(error) && doc->read(0,size_t(doc->size()),actual,error) &&
            TextEncoding::encode("a\nb\n",encoding,bytes,error) && actual == bytes,"paged column has one original-byte undo");
        doc->discard();
    }
    for (const auto &input : {"","a\r","a\r\n","a"}) {
        reset(input); host.sci(SCI_SETSEL,0,0); app.insertColumn(original);
        const auto expected = host.text();
        const auto path = root/"terminal-lines.txt";
        require(writeFileAtomic(path.u8string(),input,error),"write EOF column fixture");
        DiskDocument::Progress progress;
        auto doc = DiskDocument::open(path.u8string(),(root/"terminal-cache").u8string(),progress,error);
        require(bool(doc),"open EOF column fixture");
        DiskTransformRequest request; request.column = true; request.insertion = original;
        request.begin = request.end = request.caret = doc->contentStart();
        DiskDocument::Match result;
        require(doc->transform(request,result,progress,error),"transform empty/CR/CRLF/non-EOL document");
        std::string actual;
        require(doc->read(0,size_t(doc->size()),actual,error) && actual == expected,
            "paged empty document and final CR/CRLF empty rows match actual ordinary control");
        doc->discard();
    }
    {
        const std::string input = "head\n"+std::string(70000,'x')+"\na\nb\n";
        original.prefix = "编号-";
        reset(input); host.sci(SCI_SETSEL,70006,70006);
        app.onCommand(CmdMacroStart); app.insertColumn(original); app.onCommand(CmdMacroStop);
        require(app.recordedMacro().size() == 1 && app.recordedMacro()[0].kind == 3 &&
            app.recordedMacro()[0].column.original && app.recordedMacro()[0].column.prefix == "编号-","actual column records one complete original-format macro step");
        const auto expected = host.text(); const auto expectedCaret = host.sci(SCI_GETCURRENTPOS);
        const auto path = root/"paged-ui.txt";
        require(writeFileAtomic(path.u8string(),input,error),"write cross-page column UI fixture");
        DiskEditorFrame frame(host.parent,path.u8string(),(root/"paged-ui-cache").u8string(),false,false,0,1,&app);
        frame.Show(); awaitDiskEditorFrame(frame); frame.setSelection(70006,70006); awaitDiskEditorFrame(frame);
        require(frame.setMacro(app.recordedMacro()),"ordinary original column macro loads in paged UI");
        frame.playMacro(); awaitDiskEditorFrame(frame);
        std::string actual;
        bool read = true;
        for (uint64_t position = 0;position < frame.document()->size();) {
            std::string part;
            const auto count = size_t(std::min<uint64_t>(DiskDocument::PageBytes,frame.document()->size()-position));
            if (!frame.document()->read(position,count,part,error)) { read = false; break; }
            actual += part; position += count;
        }
        if (!frame.macroError().empty() || !read || actual != expected || frame.selectionCaret() != uint64_t(expectedCaret))
            std::fprintf(stderr,"[column-paged-macro] error=%s read=%d size=%zu/%zu caret=%llu/%llu page=%llu:%llu actual-tail=%s expected-tail=%s\n",
                frame.macroError().c_str(),read,actual.size(),expected.size(),
                static_cast<unsigned long long>(frame.selectionCaret()),static_cast<unsigned long long>(expectedCaret),
                static_cast<unsigned long long>(frame.page().begin),static_cast<unsigned long long>(frame.page().end),
                actual.substr(actual.size() > 20 ? actual.size()-20 : 0).c_str(),
                expected.substr(expected.size() > 20 ? expected.size()-20 : 0).c_str());
        require(frame.macroError().empty() && read &&
            actual == expected && frame.selectionCaret() == uint64_t(expectedCaret),
            "actual paged macro edits hidden tail lines and keeps the same next-input caret as ordinary editor");
        const_cast<DiskDocument *>(frame.document())->discard();
    }
    reset("a\nb\n");
    ColumnRequest legacy; legacy.cancelled = false; legacy.start = -2; legacy.step = 2; legacy.width = 3;
    host.sci(SCI_SETSEL,0,0); app.insertColumn(legacy);
    require(host.text() == "-002a\nb\n","old column macro still inserts only at its existing single position");
    host.sci(SCI_SETSAVEPOINT);
    std::fprintf(stderr,"[column-editing] passed\n");
}
