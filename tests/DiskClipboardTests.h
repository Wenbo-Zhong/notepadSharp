#pragma once

inline void runDiskClipboardTests(const std::filesystem::path &root,wxWindow *parent) {
    for (const std::string source : {std::string("a中文\r\nbb\nlast"),std::string(),std::string("\r\n")}) {
    const std::vector<DiskSelections> cases = source.size() > 10 ? std::vector<DiskSelections>{
        {{{0,0}},0}, {{{source.size(),source.size()}},0},
        {{{1,3+std::string("中文").size()}},0}, {{{10,1}},0},
        {{{0,1},{10,10}},1}, {{{0,1},{9,10}},0},
        {{{10,10},{1,1}},1}, {{{9,10},{0,1}},0},
        {{{8,8},{source.size(),source.size()}},0}
    } : std::vector<DiskSelections>{{{{0,0}},0},{{{source.size(),source.size()}},0},
        {{{0,source.size()}},0},{{{0,0},{source.size(),source.size()}},1}};
    const unsigned messages[] = {SCI_COPY,SCI_CUT,SCI_LINECOPY,SCI_LINECUT,SCI_COPYALLOWLINE,SCI_CUTALLOWLINE};
    EditorBridge native(parent); native.send(SCI_SETCODEPAGE,SC_CP_UTF8);
    ResourceLimits limits;
    for (const auto *codec : {"UTF-8 BOM","UTF-16 LE","GB18030"}) {
        std::string bytes,error;
        require(TextEncoding::encode(source,codec,bytes,error),"clipboard fixture encodes");
        const auto path = root/(std::string("clipboard-")+codec+".txt");
        { std::ofstream out(path,std::ios::binary); out.write(bytes.data(),bytes.size()); }
        DiskDocument::Progress progress;
        auto document = DiskDocument::open(path.u8string(),(root/"clipboard-cache").u8string(),progress,error);
        require(document && document->reinterpretEncoding(codec,progress,error),"clipboard fixture opens");
        const auto rawPosition = [&](uint64_t p) {
            std::string encoded;
            require(encodeDiskFragment(source.substr(0,p),codec,encoded,error),"clipboard position encodes");
            return document->contentStart()+encoded.size();
        };
        unsigned iterations = 0;
        for (unsigned message : messages) for (const auto &selection : cases)
            for (bool typing : {false,true}) for (int eol : {SC_EOL_CRLF,SC_EOL_CR,SC_EOL_LF}) {
                if (++iterations%32 == 0) {
                    document->discard(); document.reset();
                    document = DiskDocument::open(path.u8string(),(root/"clipboard-cache").u8string(),progress,error);
                    require(document && document->reinterpretEncoding(codec,progress,error),"reset clipboard matrix undo history");
                }
                native.send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(source.c_str()));
                native.send(SCI_SETMULTIPLESELECTION,1); native.send(SCI_SETADDITIONALSELECTIONTYPING,typing);
                native.send(SCI_SETEOLMODE,eol);
                std::vector<std::pair<intptr_t,intptr_t>> ranges;
                DiskSelections raw = selection;
                for (size_t i = 0;i < raw.ranges.size();++i) {
                    ranges.emplace_back(selection.ranges[i].anchor,selection.ranges[i].caret);
                    raw.ranges[i] = {rawPosition(selection.ranges[i].anchor),rawPosition(selection.ranges[i].caret)};
                }
                native.setSelectionRanges(ranges,selection.main);
                // Use normalized native ranges when Scintilla trims a CRLF endpoint.
                for (size_t i = 0;i < raw.ranges.size();++i)
                    raw.ranges[i] = {rawPosition(native.send(SCI_GETSELECTIONNANCHOR,i)),
                                     rawPosition(native.send(SCI_GETSELECTIONNCARET,i))};
                require(wxTheClipboard->Open(),"open clipboard sentinel");
                require(wxTheClipboard->SetData(new wxTextDataObject("clipboard-before")),"write clipboard sentinel");
                wxTheClipboard->Close();
                if (message == SCI_CUTALLOWLINE) {
                    // The wx Scintilla predates CUTALLOWLINE. The vendored implementation
                    // uses CopyAllowLine + LineDelete when all ranges are empty, else Cut.
                    bool empty = true;
                    for (const auto &r : selection.ranges) empty &= r.begin() == r.end();
                    if (empty) { native.send(SCI_COPYALLOWLINE); native.send(SCI_LINEDELETE); }
                    else native.send(SCI_CUT);
                } else native.send(message);
                wxTextDataObject clipboard;
                require(wxTheClipboard->Open() && wxTheClipboard->GetData(clipboard),"read native clipboard");
                wxTheClipboard->Close();
                DiskNavigationRequest request; request.message = message; request.multipleTyping = typing;
                request.eol = eol == SC_EOL_CRLF ? "\r\n" : eol == SC_EOL_CR ? "\r" : "\n";
                DiskClipboardPlan plan;
                const auto version = document->version();
                require(prepareDiskClipboard(*document,raw,request,plan,limits,progress,error),error.c_str());
                require(document->version() == version,"clipboard staging leaves original document unchanged");
                const auto expectedClipboard = DiskEditorUI::utf8(clipboard.GetText());
#ifdef __WXMSW__
                // Scintilla publishes the original line endings to CF_UNICODETEXT.
                // wxTextDataObject separately translates them all to LF on input.
                require(::OpenClipboard(nullptr),"inspect native clipboard line endings");
                const auto handle = ::GetClipboardData(CF_UNICODETEXT);
                const auto *nativeData = handle ? static_cast<const wchar_t *>(::GlobalLock(handle)) : nullptr;
                const auto planned = plan.publish ? DiskEditorUI::wide(plan.text) : wxString("clipboard-before");
                const bool exact = nativeData && planned == nativeData;
                if (nativeData) ::GlobalUnlock(handle);
                ::CloseClipboard();
                require(exact,"clipboard line endings match original native bytes");
                const auto actualClipboard = DiskEditorUI::utf8(wxTextBuffer::Translate(planned,wxTextFileType_Unix));
#else
                const auto actualClipboard = plan.publish && NativePaste::publishesClipboardText(plan.text) ?
                    DiskEditorUI::utf8(wxTextBuffer::Translate(DiskEditorUI::wide(plan.text))) : "clipboard-before";
#endif
                if (actualClipboard != expectedClipboard) {
                    std::cerr << "clipboard mismatch " << codec << " command " << message << " main " << selection.main
                        << " typing " << typing << " eol " << eol << std::endl;
                    std::cerr << "actual=" << std::quoted(actualClipboard) << " expected=" << std::quoted(expectedClipboard)
                        << " selection=" << std::quoted(plan.text) << '\n';
                }
                require(actualClipboard == expectedClipboard,"clipboard matches native text and EOF EOL");
                if ((message == SCI_COPYALLOWLINE || message == SCI_CUTALLOWLINE) &&
                    selection.ranges.size() == 1 && selection.ranges[0].caret == source.size() &&
                    selection.ranges[0].anchor == selection.ranges[0].caret)
                    require(plan.text == (source.size() > 10 ? "last" : "")+request.eol,
                        "EOF line copy appends current EOL before platform translation");
                if (plan.adoption) require(document->adopt(*plan.adoption,error),error.c_str());
                std::string actualBytes,actualText; size_t consumed = 0;
                require(document->read(document->contentStart(),document->size()-document->contentStart(),actualBytes,error) &&
                    TextEncoding::decodeAvailable(actualBytes,codec,actualText,consumed,error),"clipboard output decodes");
                std::string nativeText(static_cast<size_t>(native.send(SCI_GETLENGTH))+1,0);
                native.send(SCI_GETTEXT,nativeText.size(),reinterpret_cast<intptr_t>(nativeText.data())); nativeText.pop_back();
                require(actualText == nativeText,"clipboard deletion matches native text");
                require(plan.selection.ranges.size() == static_cast<size_t>(native.send(SCI_GETSELECTIONS)) &&
                    plan.selection.main == static_cast<size_t>(native.send(SCI_GETMAINSELECTION)),"clipboard selection count matches native");
                const auto utf8Position = [&](uint64_t p) {
                    std::string decoded; size_t used = 0;
                    require(TextEncoding::decodeAvailable(actualBytes.substr(0,p-document->contentStart()),codec,decoded,used,error),
                        "clipboard result position decodes");
                    return static_cast<intptr_t>(decoded.size());
                };
                for (size_t i = 0;i < plan.selection.ranges.size();++i)
                    require(utf8Position(plan.selection.ranges[i].anchor) == native.send(SCI_GETSELECTIONNANCHOR,i) &&
                        utf8Position(plan.selection.ranges[i].caret) == native.send(SCI_GETSELECTIONNCARET,i),
                        "clipboard endpoints match native");
                if (plan.adoption) require(document->undo(error),"staged clipboard edit has one undo");
            }
        DiskSelections selection; selection.ranges = {{document->contentStart(),document->size()}};
        DiskNavigationRequest request; request.message = SCI_CUT;
        DiskClipboardPlan cancelled; cancelled.text = "unchanged";
        progress.cancel = true;
        const auto version = document->version();
        require(!prepareDiskClipboard(*document,selection,request,cancelled,limits,progress,error) &&
            document->version() == version && cancelled.text == "unchanged" && !cancelled.adoption,
            "cancelled clipboard preparation preserves document and unpublished result");
        document->discard();
    }
    }
}
