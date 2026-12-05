#pragma once

inline void runDiskLineTests(const std::filesystem::path &root,wxWindow *parent) {
    EditorBridge reference(parent);
    reference.send(SCI_SETCODEPAGE,SC_CP_UTF8);
    DiskDocument::Progress progress;
    std::string error;
    unsigned serial = 0;
    const std::pair<Command,unsigned> commands[] = {
        {CmdDeleteLine,SCI_LINEDELETE},{CmdMoveLineUp,SCI_MOVESELECTEDLINESUP},{CmdMoveLineDown,SCI_MOVESELECTEDLINESDOWN}
    };
    for (const std::string text : {"","a","a\n","a\nb","a\r\nbb\r\nccc","a\rb\ncc\r\n","a\n\nb\n"}) {
        std::vector<size_t> points{0,text.size()};
        for (size_t i = 0;i < text.size();++i)
            if (text[i] != '\n' || !i || text[i-1] != '\r') points.push_back(i);
        std::sort(points.begin(),points.end()); points.erase(std::unique(points.begin(),points.end()),points.end());
        for (const auto command : commands) for (auto a : points) for (auto c : points) {
            reference.send(SCI_SETTEXT,0,reinterpret_cast<intptr_t>(text.c_str()));
            reference.send(SCI_SETEOLMODE,SC_EOL_CRLF);
            reference.send(SCI_SETSEL,a,c); reference.send(command.second);
            const auto path = root/"native-line.txt";
            const std::string encoding = ++serial%2 ? "UTF-8" : "UTF-16 BE";
            std::string original,expected,bytes;
            require(TextEncoding::encode(text,encoding,original,error),error.c_str());
            { std::ofstream out(path,std::ios::binary); out << original; }
            auto document = DiskDocument::open(path.u8string(),(root/"line-cache").u8string(),progress,error);
            require(!!document,error.c_str());
            const auto unit = encoding == "UTF-8" ? 1 : 2;
            DiskTransformRequest request; request.command = command.first;
            request.begin = document->contentStart()+std::min(a,c)*unit;
            request.end = document->contentStart()+std::max(a,c)*unit;
            request.caret = document->contentStart()+c*unit; request.eol = "\r\n";
            DiskDocument::Match range;
            require(document->transform(request,range,progress,error),error.c_str());
            require(TextEncoding::encode(DiskEditorUI::utf8(reference.GetText()),encoding,expected,error),error.c_str());
            require(document->read(0,document->size(),bytes,error),error.c_str());
            require(bytes == expected,("native line text parity fixture "+std::to_string(serial)+" command "+
                std::to_string(command.first)+" selection "+std::to_string(a)+":"+std::to_string(c)+
                " expected "+DiskEditorUI::hexText(expected)+" actual "+DiskEditorUI::hexText(bytes)).c_str());
            require(range.begin == document->contentStart()+reference.send(SCI_GETSELECTIONSTART)*unit &&
                range.end == document->contentStart()+reference.send(SCI_GETSELECTIONEND)*unit,
                ("native line selection parity fixture "+std::to_string(serial)).c_str());
            document->discard();
        }
    }
}
