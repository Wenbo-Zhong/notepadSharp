#pragma once

inline void runSearchParityTests(const std::filesystem::path &root) {
    {
        TestHost host; App app(host); host.observer = &app; app.start();
        host.text("foo FOO food foo z");
        FindRequest query; query.find = "z"; query.matchCase = query.wholeWord = query.regex = true;
        query.wrapAround = false; query.cancelled = false; app.performFind(query);
        host.sci(SCI_SETSEL,0,3); app.onCommand(CmdVolatileFindNext);
        require(host.sci(SCI_GETSELECTIONSTART) == 4 && app.searchRequest().find == "z" &&
            app.searchRequest().regex && !app.searchRequest().wrapAround,"volatile find isolates saved dialog options");
        host.sci(SCI_SETSEL,0,3); app.onCommand(CmdSetFindNext);
        require(host.sci(SCI_GETSELECTIONSTART) == 13 && app.searchRequest().find == "foo" &&
            app.searchRequest().regex && app.searchRequest().wholeWord,"set-and-find retains options but searches literal selected text");
        host.sci(SCI_SETSEL,13,13); app.onCommand(CmdSetFindPrevious);
        require(host.sci(SCI_GETSELECTIONSTART) == 0,"set-and-find expands caret word and searches backwards");
        host.sci(SCI_SETSEL,0,0); app.onCommand(CmdVolatileFindNext);
        require(host.sci(SCI_GETSELECTIONEND) == 0,"volatile find with no selection is a no-op");
        host.text("A\nB\rC"); host.sci(SCI_GOTOPOS,0);
        CharacterRangeRequest range; range.first = range.last = 13; range.cancelled = false;
        app.findCharacterRange(range);
        require(host.sci(SCI_GETSELECTIONSTART) == 3 && host.sci(SCI_GETCURRENTPOS) == 4,
            "character-range finds unsigned byte and selects forwards");
        range.backwards = true; app.findCharacterRange(range);
        require(host.sci(SCI_GETCURRENTPOS) == 3 && host.sci(SCI_GETANCHOR) == 4,
            "character-range selects backwards with original caret semantics");
    }
    const auto path = root/"search-parity-encoded.txt";
    std::string error,bytes;
    DiskDocument::Progress progress;
    for (const auto &encoding : {"UTF-8","UTF-16 LE","GB18030"}) {
        require(TextEncoding::encode("é 中 😀 \\xG1 \\",encoding,bytes,error),"encode search parity fixture");
        require(writeFileAtomic(path.u8string(),bytes,error),"write search parity fixture");
        auto document = DiskDocument::open(path.u8string(),(root/"search-parity-cache").u8string(),progress,error);
        require(document && document->reinterpretEncoding(encoding,progress,error),"open encoded search parity fixture");
        DiskDocument::SearchOptions options; options.extended = true;
        for (const auto &pattern : {R"(\xE9)",R"(\u4E2D)",R"(\uD83D\uDE00)",R"(\xG1)",R"(\)"}) {
            DiskDocument::SearchResult result;
            require(document->searchText(pattern,options,0,result,progress,error) && result.found,
                "paged search uses original Unicode and malformed extended escape semantics");
        }
        uint64_t matches = 0;
        options.maxMatches = 1;
        const auto before = bytes;
        require(!document->replaceText(" ","x",options,matches,progress,error) && matches == 0 &&
            document->read(0,document->size(),bytes,error) && bytes == before,
            "paged replacement overflow publishes no text or match count");
        options.maxMatches = 10;
        require(document->replaceText(R"(\u4E2D)",R"(\u4E00)",options,matches,progress,error) &&
            matches == 1 && document->undo(error),"raised disk replacement budget supports extended replacement and undo");
        document->discard();
    }
    const auto densePath = root/"search-parity-dense.txt";
    const std::string dense(12001,'x');
    require(writeFileAtomic(densePath.u8string(),dense,error),"write paged result budget fixture");
    wxFrame parent(nullptr,wxID_ANY,"Search parity acceptance"); parent.Show();
    DiskEditorFrame frame(&parent,densePath.u8string(),(root/"search-parity-ui-cache").u8string());
    awaitDiskEditorFrame(frame);
    ResourceLimits limits; limits.searchResults = 2; frame.setResourceLimits(limits);
    DiskSearchRequest request; request.pattern = "x"; request.action = DiskSearchRequest::Action::All;
    frame.search(request,false); awaitDiskEditorFrame(frame);
    require(frame.searchResult().limited && frame.searchResult().matches.size() == 2,
        "paged GUI find-all obeys shared configurable result budget");
    limits.searchResults = 12002; frame.setResourceLimits(limits);
    frame.search(request,false); awaitDiskEditorFrame(frame);
    require(!frame.searchResult().limited && frame.searchResult().matches.size() == dense.size(),
        "paged GUI find-all accepts raised result budget");
    request.action = DiskSearchRequest::Action::ReplaceAll; request.replacement = "y";
    frame.search(request,false); awaitDiskEditorFrame(frame);
    require(frame.document()->read(0,frame.document()->size(),bytes,error) && bytes == std::string(dense.size(),'y'),
        "paged GUI replacement applies complete result set");
    frame.dispatchCommand(CmdUndo); awaitDiskEditorFrame(frame);
    require(frame.document()->read(0,frame.document()->size(),bytes,error) && bytes == dense,
        "paged GUI replacement has one shared document undo");
    const auto commandsPath = root/"search-actions.txt";
    require(writeFileAtomic(commandsPath.u8string(),"foo FOO food foo\n"+std::string(90000,'x')+"\rZ",error),
        "write whole-file search command fixture");
    DiskEditorFrame commands(&parent,commandsPath.u8string(),(root/"search-actions-cache").u8string());
    awaitDiskEditorFrame(commands);
    request = {}; request.pattern = "Z"; request.options.regex = request.options.matchCase = request.options.wholeWord = true;
    commands.search(request,false); awaitDiskEditorFrame(commands);
    commands.gotoLine(1); awaitDiskEditorFrame(commands); commands.setSelection(0,3);
    commands.dispatchCommand(CmdVolatileFindNext); awaitDiskEditorFrame(commands);
    require(commands.selectionRange().begin == 4,"paged volatile find uses private case-insensitive settings");
    commands.dispatchCommand(CmdFindNext); awaitDiskEditorFrame(commands);
    require(commands.selectionRange().begin > 90000,"paged volatile search preserves previous saved search");
    commands.gotoLine(1); awaitDiskEditorFrame(commands); commands.setSelection(0,3);
    commands.dispatchCommand(CmdSetFindNext); awaitDiskEditorFrame(commands);
    require(commands.selectionRange().begin == 13,"paged set-and-find keeps case and whole-word options");
    commands.setSelection(13,13);
    commands.dispatchCommand(CmdSetFindPrevious); awaitDiskEditorFrame(commands);
    require(commands.selectionRange().begin == 0 && commands.selectionRange().end == 3,
        "paged set-and-find previous expands the caret word and skips its selected occurrence");
    commands.setSelection(13,16);
    commands.dispatchCommand(CmdVolatileFindPrevious); awaitDiskEditorFrame(commands);
    require(commands.selectionRange().begin == 8 && commands.selectionRange().end == 11,
        "paged volatile previous skips the selection with private literal options");
    commands.dispatchCommand(CmdFindNext); awaitDiskEditorFrame(commands);
    require(commands.selectionRange().begin == 13,
        "paged volatile previous preserves the saved case and whole-word search");
    CharacterRangeRequest range; range.first = range.last = 13; range.cancelled = false;
    commands.findCharacterRange(range); awaitDiskEditorFrame(commands);
    require(commands.selectionRange().begin == 90017 && commands.editor()->send(SCI_GETLENGTH) <= DiskDocument::PageBytes,
        "paged character range scans remote bytes in bounded projection");
}
