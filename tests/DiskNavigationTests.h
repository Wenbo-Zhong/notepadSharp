#pragma once
#include "DiskNavigation.h"
#include "DiskNativeSearch.h"

inline void runDiskNativeSearchTests(const std::filesystem::path &root,wxWindow *parent) {
    EditorBridge reference(parent);
    reference.send(SCI_SETCODEPAGE,SC_CP_UTF8);
    const std::string source = "alpha ALPHA alphabet 中a 😀\r\nx aaab aab\nlast alpha\n";
    const auto path = root/"native-search.txt";
    struct Query { std::string pattern; unsigned flags; };
    const Query queries[] = {
        {"alpha",0},{"ALPHA",SCFIND_MATCHCASE},{"alpha",SCFIND_WHOLEWORD},
        {"a",SCFIND_WORDSTART},{"中",SCFIND_MATCHCASE},{"😀",0},{"",0},{"missing",0},
        {"a+b",SCFIND_REGEXP|SCFIND_MATCHCASE},{"^.*",SCFIND_REGEXP},
        {"$",SCFIND_REGEXP},{"\\(a+\\)b",SCFIND_REGEXP},
        {"(a+)b",SCFIND_REGEXP|SCFIND_POSIX},{"\\<alpha\\>",SCFIND_REGEXP},
        {"中.",SCFIND_REGEXP},{"a.*a",SCFIND_REGEXP},{"[a-z]+",SCFIND_REGEXP},
        {"(a+)b",SCFIND_REGEXP|SCFIND_CXX11REGEX},{"😀.",SCFIND_REGEXP|SCFIND_CXX11REGEX},
        {"^.*$",SCFIND_REGEXP|SCFIND_CXX11REGEX},{"[[:upper:]]+",SCFIND_REGEXP|SCFIND_CXX11REGEX}
    };
    for (const auto &encoding : {"UTF-8","UTF-16 LE","GB18030"}) {
        std::string original,error; DiskDocument::Progress progress;
        require(TextEncoding::encode(source,encoding,original,error),error.c_str());
        { std::ofstream out(path,std::ios::binary); out.write(original.data(),original.size()); }
        auto document = DiskDocument::open(path.u8string(),(root/"native-search-cache").u8string(),progress,error);
        require(!!document,error.c_str());
        require(document->reinterpretEncoding(encoding,progress,error),error.c_str());
        auto snapshot = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
        require(!!snapshot,error.c_str());
        auto raw = [&](uint64_t p) {
            uint64_t value = 0;
            require(snapshot->sourcePosition(p,value,progress,error),error.c_str());
            return value;
        };
        unsigned totalMismatches = 0;
        for (const auto &query : queries) {
            std::cerr << "[native-search] " << encoding << " flags " << query.flags << " pattern " << query.pattern << std::endl;
            unsigned mismatches = 0;
            for (uint64_t p = 0;p <= source.size();++p) {
                if (p < source.size() && (static_cast<unsigned char>(source[p])&0xc0) == 0x80) continue;
                for (bool backwards : {false,true}) {
                    reference.send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(source.c_str()));
                    reference.send(SCI_SETSEL,p,p); reference.send(SCI_SEARCHANCHOR);
                    const auto actualAnchor = reference.send(SCI_GETSELECTIONSTART);
                    const auto at = reference.send(backwards ? SCI_SEARCHPREV : SCI_SEARCHNEXT,query.flags,
                        reinterpret_cast<intptr_t>(query.pattern.c_str()));
                    DiskNativeSearchResult actual;
                    require(searchDiskNative(*document,*snapshot,query.pattern,query.flags,raw(actualAnchor),backwards,actual,progress,error),
                        error.c_str());
                    if (actual.found != (at >= 0) || (actual.found &&
                        (actual.match.begin != raw(reference.send(SCI_GETCURRENTPOS)) ||
                         actual.match.end != raw(reference.send(SCI_GETANCHOR)))))
                    {
                        if (++mismatches <= 12) std::cerr << "native search "+query.pattern+" "+encoding+" flags "+std::to_string(query.flags)+
                            " position "+std::to_string(p)+" backwards "+std::to_string(backwards)+
                            " anchor "+std::to_string(actualAnchor)+" expected "+std::to_string(at)+
                            " line "+std::to_string(reference.send(SCI_LINEFROMPOSITION,actualAnchor))+
                            " end "+std::to_string(reference.send(SCI_GETANCHOR))+
                            " actual "+std::to_string(actual.found ? actual.match.begin : UINT64_MAX)+
                            ":"+std::to_string(actual.match.end) << std::endl;
                    }
                }
            }
            totalMismatches += mismatches;
        }
        require(!totalMismatches,"native search differs from actual control");
        progress.cancel = true;
        DiskNativeSearchResult unchanged; unchanged.match.begin = 123;
        require(!searchDiskNative(*document,*snapshot,"alpha",0,0,false,unchanged,progress,error) &&
            unchanged.match.begin == 123,"cancelled native search does not publish selection");
        document->discard();
    }
}

inline void runDiskNativeTextTests(const std::filesystem::path &root,wxWindow *parent) {
    EditorBridge reference(parent);
    reference.send(SCI_SETCODEPAGE,SC_CP_UTF8);
    const std::string source = "A中\r\n😀 tail";
    const std::string insertion("Z\0中",5);
    const unsigned messages[] = {SCI_ADDTEXT,SCI_INSERTTEXT,SCI_APPENDTEXT,SCI_REPLACESEL,SCI_NEWLINE,SCI_FORMFEED};
    const auto path = root/"native-text.txt";
    for (const auto &encoding : {"UTF-8","UTF-16 LE"}) {
        std::string original,error; DiskDocument::Progress progress;
        require(TextEncoding::encode(source,encoding,original,error),error.c_str());
        { std::ofstream out(path,std::ios::binary); out.write(original.data(),original.size()); }
        auto document = DiskDocument::open(path.u8string(),(root/"native-text-cache").u8string(),progress,error);
        require(!!document,error.c_str());
        const auto bom = document->contentStart();
        auto raw = [&](const std::string &text,size_t position) {
            while (position < text.size() && (static_cast<unsigned char>(text[position])&0xc0) == 0x80) ++position;
            std::string bytes;
            require(encodeDiskFragment(text.substr(0,position),encoding,bytes,error),error.c_str());
            return bom+bytes.size();
        };
        const size_t positions[] = {0,1,4,6,10,source.size()};
        for (auto message : messages) {
            std::cerr << "[native-text] " << encoding << " command " << message << std::endl;
            for (int eol = 0;eol < 3;++eol) for (bool overtype : {false,true})
                for (auto p : positions) for (auto anchor : {p,size_t(0),source.size()}) {
                    reference.send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(source.c_str()));
                    reference.send(SCI_SETEOLMODE,eol); reference.send(SCI_SETOVERTYPE,overtype);
                    reference.send(SCI_SETSEL,anchor,p);
                    const auto w = message == SCI_INSERTTEXT ? (p%2 ? uintptr_t(-1) : uintptr_t(1)) : insertion.size();
                    reference.send(message,w,reinterpret_cast<intptr_t>(insertion.c_str()));
                    const auto length = reference.send(SCI_GETLENGTH);
                    std::string expected(static_cast<size_t>(length)+1,0);
                    reference.send(SCI_GETTEXT,expected.size(),reinterpret_cast<intptr_t>(expected.data()));
                    expected.resize(length);
                    DiskNavigationRequest request; request.message = message; request.position = w;
                    request.text = insertion; request.anchor = raw(source,anchor); request.caret = raw(source,p);
                    request.eol = eol == SC_EOL_CRLF ? "\r\n" : eol == SC_EOL_CR ? "\r" : "\n";
                    request.overtype = overtype;
                    DiskNavigationResult result; const auto version = document->version();
                    require(executeDiskTextEdit(*document,request,result,progress,error),error.c_str());
                    std::string bytes,expectedBytes;
                    require(document->read(0,document->size(),bytes,error),error.c_str());
                    require(TextEncoding::encode(expected,encoding,expectedBytes,error),error.c_str());
                    const auto expectedAnchor = raw(expected,reference.send(SCI_GETANCHOR));
                    const auto expectedCaret = raw(expected,reference.send(SCI_GETCURRENTPOS));
                    if (bytes != expectedBytes || result.anchor != expectedAnchor || result.caret != expectedCaret)
                        throw std::runtime_error("native text "+std::to_string(message)+" "+encoding+
                            " selection "+std::to_string(anchor)+":"+std::to_string(p)+
                            " expected "+std::to_string(expectedAnchor)+":"+std::to_string(expectedCaret)+
                            " actual "+std::to_string(result.anchor)+":"+std::to_string(result.caret)+
                            " text "+(bytes == expectedBytes ? "matches" : "differs"));
                    if (document->version() != version) require(document->undo(error),error.c_str());
                }
        }
        progress.cancel = true;
        DiskNavigationRequest cancelled; cancelled.message = SCI_NEWLINE;
        DiskNavigationResult unchanged; unchanged.caret = 123;
        const auto version = document->version();
        require(!executeDiskTextEdit(*document,cancelled,unchanged,progress,error) &&
            unchanged.caret == 123 && document->version() == version,"cancelled native text preserves document and selection");
        document->discard();
    }
}

inline void runDiskNativeEditTests(const std::filesystem::path &root,wxWindow *parent) {
    const auto path = root/"native-lines.txt";
    EditorBridge reference(parent);
    reference.send(SCI_SETCODEPAGE,SC_CP_UTF8);
    const std::string source = "\t  A中\r\n    b\n\n tail";
    const unsigned messages[] = {SCI_TAB,SCI_BACKTAB,SCI_DELETEBACK,SCI_DELETEBACKNOTLINE,
        SCI_LINEDUPLICATE,SCI_SELECTIONDUPLICATE,SCI_LINETRANSPOSE};
    for (const auto &encoding : {"UTF-8","UTF-16 LE"}) {
        std::string original,error; DiskDocument::Progress progress;
        require(TextEncoding::encode(source,encoding,original,error),error.c_str());
        { std::ofstream out(path,std::ios::binary); out.write(original.data(),original.size()); }
        auto document = DiskDocument::open(path.u8string(),(root/"native-lines-cache").u8string(),progress,error);
        require(!!document,error.c_str());
        const auto bom = document->contentStart();
        auto raw = [&](const std::string &text,size_t position) {
            std::string bytes;
            require(encodeDiskFragment(text.substr(0,position),encoding,bytes,error),error.c_str());
            return bom+bytes.size();
        };
        std::vector<size_t> positions{0};
        for (size_t p = 1;p <= source.size();++p)
            if (p == source.size() || (static_cast<unsigned char>(source[p])&0xc0) != 0x80) positions.push_back(p);
        unsigned edits = 0;
        for (int config = 0;config < 4;++config) for (auto message : messages) {
            std::cerr << "[native-lines] " << encoding << " config " << config << " command " << message << std::endl;
            for (auto p : positions) for (auto anchor : {p,size_t(0),source.size()}) {
                reference.send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(source.c_str()));
                reference.send(SCI_SETTABWIDTH,4); reference.send(SCI_SETINDENT,config&1 ? 3 : 4);
                reference.send(SCI_SETUSETABS,config&1); reference.send(SCI_SETTABINDENTS,!(config&2));
                reference.send(SCI_SETBACKSPACEUNINDENTS,1); reference.send(SCI_SETEOLMODE,SC_EOL_CRLF);
                reference.send(SCI_SETSEL,anchor,p); reference.send(message);
                const auto expected = reference.GetText().utf8_string();
                DiskNavigationRequest request; request.message = message; request.tabWidth = 4;
                request.indentWidth = config&1 ? 3 : 4; request.useTabs = config&1;
                request.tabIndents = !(config&2); request.backspaceUnindents = true; request.eol = "\r\n";
                request.anchor = raw(source,anchor); request.caret = raw(source,p);
                DiskNavigationResult result; const auto version = document->version();
                require(executeDiskNativeEdit(*document,request,result,progress,error),error.c_str());
                std::string actual,expectedBytes;
                require(document->read(0,static_cast<size_t>(document->size()),actual,error),error.c_str());
                require(TextEncoding::encode(expected,encoding,expectedBytes,error),error.c_str());
                const auto expectedAnchor = raw(expected,reference.send(SCI_GETANCHOR));
                const auto expectedCaret = raw(expected,reference.send(SCI_GETCURRENTPOS));
                if (actual != expectedBytes || result.anchor != expectedAnchor || result.caret != expectedCaret)
                    throw std::runtime_error("native edit "+std::to_string(message)+" "+encoding+
                        " config "+std::to_string(config)+" selection "+std::to_string(anchor)+":"+std::to_string(p)+
                        " expected "+std::to_string(expectedAnchor)+":"+std::to_string(expectedCaret)+
                        " actual "+std::to_string(result.anchor)+":"+std::to_string(result.caret)+
                        " text "+(actual == expectedBytes ? "matches" : "differs"));
                if (document->version() != version) {
                    require(document->undo(error),error.c_str());
                    if (++edits%32 == 0) {
                        document->discard();
                        document = DiskDocument::open(path.u8string(),(root/"native-lines-cache").u8string(),progress,error);
                        require(!!document,error.c_str());
                    }
                }
            }
        }
        progress.cancel = true; DiskNavigationRequest cancelled; cancelled.message = SCI_TAB;
        DiskNavigationResult unchanged; unchanged.caret = 123;
        require(!executeDiskNativeEdit(*document,cancelled,unchanged,progress,error) &&
            unchanged.caret == 123,"cancelled native line edit does not publish output or selection");
        document->discard();
    }
    {
        std::cerr << "[native-lines] explicit commands" << std::endl;
        const std::string input = "first\r\nsecond\n尾",reversed = "尾\r\nsecond\nfirst";
        { std::ofstream out(path,std::ios::binary); out << input; }
        std::string error,bytes; DiskDocument::Progress progress;
        auto document = DiskDocument::open(path.u8string(),(root/"native-reverse-cache").u8string(),progress,error);
        require(!!document,error.c_str());
        DiskNavigationRequest request; request.message = SCI_LINEREVERSE; request.caret = input.size();
        DiskNavigationResult result;
        require(executeDiskNativeEdit(*document,request,result,progress,error),error.c_str());
        require(document->read(0,document->size(),bytes,error) && bytes == reversed &&
            result.anchor == reversed.size() && result.caret == 0,
            "line reverse preserves destination CRLF/LF and selects all affected lines backwards");
        require(document->undo(error),error.c_str());
        request.message = SCI_LINEINDENT; request.tabWidth = request.indentWidth = 4; request.useTabs = false;
        request.anchor = request.caret = 2;
        require(executeDiskNativeEdit(*document,request,result,progress,error),error.c_str());
        require(document->read(0,document->size(),bytes,error) && bytes == "    first\r\nsecond\n尾" &&
            result.anchor == 11 && result.caret == 0,"explicit single-line indent selects the whole affected line");
        require(document->undo(error),error.c_str());
        request.anchor = request.caret = 0;
        const auto version = document->version();
        require(executeDiskNativeEdit(*document,request,result,progress,error) && document->version() == version &&
            result.anchor == 0 && result.caret == 0,"empty selection at line start preserves native explicit-indent semantics");
        document->discard();
    }
    std::cerr << "[native-lines] complete" << std::endl;
}

template<class Wait,class Click>
inline void runDiskNavigationTests(const std::filesystem::path &root,wxWindow *parent,Wait await,Click click,
    bool includeNativeCore = false) {
    if (includeNativeCore) {
        runDiskNativeSearchTests(root,parent);
        runDiskNativeTextTests(root,parent);
        runDiskNativeEditTests(root,parent);
    }
    {
        std::cerr << "[native-search] cross-page macro and encoding" << std::endl;
        const auto path = root/"native-search-ui.txt";
        const auto source = std::string(150000,'x')+"\nalpha one\nalpha two\n";
        { std::ofstream out(path,std::ios::binary); out << source; }
        DiskEditorFrame frame(parent,path.u8string(),(root/"native-search-ui-cache").u8string());
        frame.Show(); await(frame);
        frame.nativeNavigation(SCI_GOTOPOS,150001); await(frame);
        MacroStep anchor; anchor.message = SCI_SEARCHANCHOR;
        frame.nativeSearch(anchor); await(frame);
        frame.convertEncoding("UTF-16 LE"); await(frame);
        MacroStep next; next.message = SCI_SEARCHNEXT; next.text = "alpha"; next.w = SCFIND_MATCHCASE;
        frame.nativeSearch(next); await(frame);
        require(frame.selectionCaret() == 300004 && frame.selectionAnchor() == 300014,
            "native search anchor keeps UTF-8 coordinate across full-file encoding conversion");
        MacroStep start; start.message = SCI_DOCUMENTSTART;
        MacroStep locate; locate.message = SCI_GOTOPOS; locate.w = 150001;
        MacroStep newline; newline.message = SCI_NEWLINE;
        MacroStep append; append.message = SCI_APPENDTEXT; append.text = std::string(270000,'q'); append.w = append.text.size();
        MacroStep insert; insert.message = SCI_INSERTTEXT; insert.w = 0; insert.text = "HEAD";
        const std::vector<MacroStep> steps{start,locate,anchor,next,next,newline,append,insert};
        EditorBridge reference(parent);
        reference.send(SCI_SETCODEPAGE,SC_CP_UTF8);
        reference.send(SCI_SETEOLMODE,frame.editor()->send(SCI_GETEOLMODE));
        reference.send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(source.c_str()));
        for (const auto &step : steps)
            reference.send(step.message,step.w,App::macroTextMessage(step.message) ? reinterpret_cast<intptr_t>(step.text.c_str()) : step.l);
        const auto expected = reference.GetText().utf8_string();
        require(frame.setMacro(steps),"shared native search and large text macro imports");
        frame.playMacro(); await(frame);
        require(frame.macroError().empty(),frame.macroError().c_str());
        std::string bytes,error,expectedBytes;
        for (uint64_t p = 0;p < frame.document()->size();) {
            std::string part;
            require(frame.document()->read(p,std::min<uint64_t>(DiskDocument::PageBytes,frame.document()->size()-p),part,error),error.c_str());
            p += part.size(); bytes += part;
        }
        require(TextEncoding::encode(expected,"UTF-16 LE",expectedBytes,error),error.c_str());
        require(bytes == expectedBytes,"native search retains anchor and text macro edits complete file above 256 KiB");
        click(frame,"撤销整页"); await(frame);
        require(frame.document()->size() == 2+source.size()*2,
            "native search, newline, large append and absolute insert share one disk undo");
        frame.finishShutdown();
    }
    const auto path = root/"navigation.txt";
    EditorBridge reference(parent);
    reference.send(SCI_SETCODEPAGE,SC_CP_UTF8);
    const std::string source = "  alphaBeta_AB12 ++\r\n中😀é é\tZ\n \t\r\nlast";
    const unsigned messages[] = {
        SCI_CHARLEFT,SCI_CHARRIGHT,SCI_CHARLEFTEXTEND,SCI_CHARRIGHTEXTEND,
        SCI_WORDLEFT,SCI_WORDRIGHT,SCI_WORDLEFTEXTEND,SCI_WORDRIGHTEXTEND,
        SCI_WORDLEFTEND,SCI_WORDRIGHTEND,SCI_WORDLEFTENDEXTEND,SCI_WORDRIGHTENDEXTEND,
        SCI_WORDPARTLEFT,SCI_WORDPARTRIGHT,SCI_WORDPARTLEFTEXTEND,SCI_WORDPARTRIGHTEXTEND,
        SCI_HOME,SCI_HOMEEXTEND,SCI_VCHOME,SCI_VCHOMEEXTEND,SCI_LINEEND,SCI_LINEENDEXTEND,
        SCI_DOCUMENTSTART,SCI_DOCUMENTEND,SCI_DOCUMENTSTARTEXTEND,SCI_DOCUMENTENDEXTEND,
        SCI_PARAUP,SCI_PARADOWN,SCI_PARAUPEXTEND,SCI_PARADOWNEXTEND,SCI_GOTOPOS,SCI_GOTOLINE,
        SCI_DELETEBACK,SCI_DELETEBACKNOTLINE,SCI_CLEAR,SCI_CLEARALL,
        SCI_DELWORDLEFT,SCI_DELWORDRIGHT,SCI_DELWORDRIGHTEND,SCI_DELLINELEFT,SCI_DELLINERIGHT
    };
    for (const auto &encoding : {"UTF-8","UTF-16 LE"}) {
        std::string original,error; DiskDocument::Progress progress;
        require(TextEncoding::encode(source,encoding,original,error),error.c_str());
        { std::ofstream out(path,std::ios::binary); out.write(original.data(),original.size()); }
        auto document = DiskDocument::open(path.u8string(),(root/"navigation-cache").u8string(),progress,error);
        require(!!document,error.c_str());
        const auto bom = document->contentStart();
        auto raw = [&](const std::string &text,size_t position) {
            std::string bytes;
            require(encodeDiskFragment(text.substr(0,position),encoding,bytes,error),error.c_str());
            return bom+bytes.size();
        };
        std::vector<size_t> positions{0};
        for (size_t p = 1;p <= source.size();++p)
            if (p == source.size() || (static_cast<unsigned char>(source[p])&0xc0) != 0x80) positions.push_back(p);
        for (auto message : messages) for (auto p : positions) for (auto anchor : {p,size_t(0),source.size()}) {
            reference.send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(source.c_str()));
            reference.send(SCI_SETSEL,anchor,p);
            reference.send(message,p);
            const auto expected = reference.GetText().ToStdString(wxConvUTF8);
            DiskNavigationRequest request; request.message = message; request.position = p;
            request.anchor = raw(source,anchor); request.caret = raw(source,p);
            DiskNavigationResult result;
            require(planDiskNavigation(*document,request,result,progress,error),error.c_str());
            auto actual = original;
            actual.erase(static_cast<size_t>(result.erase.begin),static_cast<size_t>(result.erase.end-result.erase.begin));
            std::string expectedBytes;
            require(TextEncoding::encode(expected,encoding,expectedBytes,error),error.c_str());
            const auto expectedAnchor = raw(expected,reference.send(SCI_GETANCHOR));
            const auto expectedCaret = raw(expected,reference.send(SCI_GETCURRENTPOS));
            if (actual != expectedBytes || result.anchor != expectedAnchor || result.caret != expectedCaret)
                throw std::runtime_error("navigation message "+std::to_string(message)+" "+encoding+
                    " selection "+std::to_string(anchor)+":"+std::to_string(p)+
                    " expected "+std::to_string(expectedAnchor)+":"+std::to_string(expectedCaret)+
                    " actual "+std::to_string(result.anchor)+":"+std::to_string(result.caret)+
                    " text "+(actual == expectedBytes ? "matches" : "differs"));
        }
        progress.cancel = true;
        DiskNavigationRequest request; request.message = SCI_DOCUMENTEND;
        DiskNavigationResult result; result.caret = 123;
        require(!planDiskNavigation(*document,request,result,progress,error) && result.caret == 123 && !document->modified(),
            "cancelled navigation keeps output and document intact");
        document->discard();
    }
    const auto input = "first\n"+std::string(150000,'x')+"中😀 last\n";
    std::cerr << "[native-navigation] long-line window" << std::endl;
    { std::ofstream out(path,std::ios::binary); out << input; }
    DiskEditorFrame frame(parent,path.u8string(),(root/"navigation-ui-cache").u8string());
    frame.Show(); await(frame);
    frame.nativeNavigation(SCI_GOTOPOS,140000); await(frame);
    require(frame.selectionCaret() == 140000,"native goto uses full-file UTF-8 byte coordinate");
    frame.nativeNavigation(SCI_HOME); await(frame);
    require(frame.selectionCaret() == 6,"home scans full long line across hidden pages");
    frame.nativeNavigation(SCI_WORDRIGHTEXTEND); await(frame);
    require(frame.selectionAnchor() == 6 && frame.selectionCaret() == 150009,
        "word extension traverses long word and adjacent Unicode letter without loading full text");
    frame.nativeNavigation(SCI_WORDRIGHTEXTEND); await(frame);
    require(frame.selectionAnchor() == 6 && frame.selectionCaret() == 150014,
        "second word extension preserves hidden anchor across emoji and whitespace");
    MacroStep start; start.message = SCI_DOCUMENTSTART;
    MacroStep next; next.message = SCI_WORDRIGHT;
    MacroStep remove; remove.message = SCI_DELWORDRIGHT;
    MacroStep typed; typed.message = SCI_REPLACESEL; typed.text = "replacement";
    require(frame.setMacro({start,next,next,remove,typed}),"native full-file navigation macro imports");
    frame.playMacro(); await(frame);
    require(frame.macroError().empty(),"native full-file navigation macro completes");
    std::string bytes,error;
    require(frame.document()->read(0,static_cast<size_t>(frame.document()->size()),bytes,error) && bytes == "first\nreplacement😀 last\n",
        "native word deletion macro replaces complete hidden word");
    click(frame,"撤销整页"); await(frame);
    require(frame.document()->size() == input.size(),"navigation and edit macro remains one disk undo");
    frame.nativeNavigation(SCI_GOTOPOS,140000); await(frame);
    frame.nativeNavigation(SCI_LINECOPY); await(frame);
    require(wxTheClipboard->Open(),"open clipboard for full-line navigation verification");
    wxTextDataObject copied; const bool read = wxTheClipboard->GetData(copied); wxTheClipboard->Close();
    require(read && copied.GetText().utf8_string() == input.substr(6) && frame.selectionCaret() == 140000,
        "line copy includes full hidden long line and preserves cursor");
    frame.nativeNavigation(SCI_LINECUT); await(frame);
    require(frame.document()->size() == 6 && frame.selectionCaret() == 6,
        "line cut copies before deleting full hidden line");
    click(frame,"撤销整页"); await(frame);
    require(frame.document()->size() == input.size(),"line cut is one disk undo action");
    frame.nativeNavigation(SCI_GOTOPOS,140000); await(frame);
    wxKeyEvent end(wxEVT_KEY_DOWN); end.m_keyCode = WXK_END;
    frame.editor()->GetEventHandler()->ProcessEvent(end); await(frame);
    require(frame.selectionCaret() == input.size()-1,"End key reaches full long line end beyond current page");
    wxKeyEvent home(wxEVT_KEY_DOWN); home.m_keyCode = WXK_HOME; home.m_shiftDown = true;
    frame.editor()->GetEventHandler()->ProcessEvent(home); await(frame);
    require(frame.selectionAnchor() == input.size()-1 && frame.selectionCaret() == 6,
        "Shift Home key retains hidden anchor while extending to full line start");
    frame.setSelection(0,5); await(frame);
    click(frame,"录制宏");
    frame.copySelection(); await(frame);
    frame.replaceSelectionText("changed"); await(frame);
    click(frame,"停止录制");
    require(frame.macroSteps().size() == 2 && frame.macroSteps()[0].kind == 1 &&
        frame.macroSteps()[0].message == CmdCopy && frame.macroSteps()[1].message == SCI_REPLACESEL,
        "selection menu clipboard and replacement record one owned macro step each");
    click(frame,"撤销整页"); await(frame);
    frame.setSelection(0,5); await(frame); frame.playMacro(); await(frame);
    require(frame.macroError().empty() && frame.document()->read(0,7,bytes,error) && bytes == "changed",
        "recorded selection clipboard and replacement replay globally");
    click(frame,"撤销整页"); await(frame);
    frame.setSelection(0,5); await(frame);
    {
        std::cerr << "[native-navigation] duplicate and keyboard indent" << std::endl;
        auto expectFull = [&](const std::string &expected) {
            require(frame.document()->size() == expected.size(),"native long-line output size");
            for (size_t p = 0;p < expected.size();p += DiskDocument::PageBytes) {
                const auto n = std::min(DiskDocument::PageBytes,expected.size()-p);
                require(frame.document()->read(p,n,bytes,error) && bytes == expected.substr(p,n),
                    "native edit matches every output byte across hidden pages");
            }
        };
        frame.setSelection(6,150009); await(frame);
        frame.nativeNavigation(SCI_SELECTIONDUPLICATE); await(frame);
        expectFull(input.substr(0,150009)+input.substr(6,150003)+input.substr(150009));
        require(frame.selectionAnchor() == 6 && frame.selectionCaret() == 150009,
            "duplicate preserves original hidden selection instead of selecting inserted content");
        click(frame,"撤销整页"); await(frame);
        frame.editor()->send(SCI_SETTABWIDTH,4); frame.editor()->send(SCI_SETINDENT,4);
        frame.editor()->send(SCI_SETUSETABS,0); frame.setSelection(0,input.size()); await(frame);
        click(frame,"录制宏");
        wxKeyEvent tab(wxEVT_KEY_DOWN); tab.m_keyCode = WXK_TAB;
        frame.editor()->GetEventHandler()->ProcessEvent(tab); await(frame);
        wxKeyEvent backtab(wxEVT_KEY_DOWN); backtab.m_keyCode = WXK_TAB; backtab.m_shiftDown = true;
        frame.editor()->GetEventHandler()->ProcessEvent(backtab); await(frame);
        click(frame,"停止录制"); expectFull(input);
        std::cerr << "[native-navigation] replay keyboard indent" << std::endl;
        require(frame.macroSteps().size() == 2 && frame.macroSteps()[0].message == SCI_TAB &&
            frame.macroSteps()[1].message == SCI_BACKTAB,"keyboard indent and dedent record exactly one global step each");
        frame.playMacro(); await(frame);
        require(frame.macroError().empty(),"recorded whole-file indentation macro replays globally");
        expectFull(input); click(frame,"撤销整页"); await(frame); expectFull(input);
        frame.setSelection(0,5); await(frame);
    }
    require(wxTheClipboard->Open(),"open clipboard for cancellation sentinel");
    wxTheClipboard->SetData(new wxTextDataObject("keep")); wxTheClipboard->Close();
    auto waitWithoutCallbacks = [&] {
        const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(20);
        while (!frame.backgroundDone() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        require(frame.backgroundDone(),"clipboard worker completes before delayed cancellation");
    };
    MacroStep cut; cut.message = SCI_LINECUT;
    require(frame.setMacro({cut}),"accept delayed line cut cancellation fixture");
    frame.playMacro(); waitWithoutCallbacks(); click(frame,"取消后台任务"); frame.poll(); await(frame);
    require(!frame.macroError().empty() && frame.document()->size() == input.size(),
        "cancellation after line-range planning prevents clipboard publication and deletion");
    frame.copySelection(true); waitWithoutCallbacks(); click(frame,"取消后台任务"); frame.poll(); await(frame);
    require(frame.document()->size() == input.size(),"cancellation after clipboard preparation prevents cut deletion");
    require(frame.statusText().Contains("已取消"),
        "explicit clipboard cancellation reports completion without a modal dialog");
    require(wxTheClipboard->Open(),"open clipboard after delayed cancellation");
    wxTextDataObject sentinel; const bool kept = wxTheClipboard->GetData(sentinel); wxTheClipboard->Close();
    require(kept && sentinel.GetText() == "keep","delayed cancelled cut preserves existing clipboard");
    frame.finishShutdown();
    std::cerr << "[native-navigation] complete" << std::endl;
}
