#pragma once

template<class Await>
inline void runEolModeTests(const std::filesystem::path &root,wxWindow *parent,const Await &await) {
    TestHost host; host.configPath = (root/"eol-mode-state").u8string();
    App app(host); host.observer = &app; app.start();
    auto settings = app.settings(); settings.defaultEol = SC_EOL_CR;
    require(app.setSettings(settings),"apply explicit default EOL for ordinary and paged tests");
    const std::vector<std::tuple<std::string,std::string,int>> cases = {
        {"first\nlater\r\n","UTF-8",SC_EOL_LF},
        {"first\rlater\n","UTF-8",SC_EOL_CR},
        {"first\r\nlater\n","UTF-8",SC_EOL_CRLF},
        {std::string(70000,'a')+"\nremote\r\n","UTF-8",SC_EOL_LF},
        {std::string(65535,'a')+"\r\nnext\n","UTF-8",SC_EOL_CRLF},
        {u8"中文\nlater\r\n","UTF-16 LE",SC_EOL_LF},
        {u8"中文\rlater\r\n","UTF-16 BE",SC_EOL_CR},
        {"no newline","UTF-8",SC_EOL_CR},
        {"","UTF-8",SC_EOL_CR}
    };
    size_t differences = 0,index = 0;
    std::string error;
    for (const auto &[text,encoding,expected] : cases) {
        std::string encoded;
        const auto path = root/("eol-mode-"+std::to_string(index)+".txt");
        require(TextEncoding::encode(text,encoding,encoded,error) && writeFileAtomic(path.u8string(),encoded,error),
            "write first-EOL parity input");
        app.openPath(path.u8string());
        const auto normal = host.sci(SCI_GETEOLMODE);
        DiskEditorFrame frame(parent,path.u8string(),(root/("eol-cache-"+std::to_string(index))).u8string(),
            false,false,0,1,&app);
        frame.Show(); await(frame);
        const auto paged = frame.editor()->send(SCI_GETEOLMODE);
        std::fprintf(stderr,"[eol-mode] case=%zu encoding=%s expected=%d ordinary=%ld paged=%ld\n",
            index,encoding.c_str(),expected,long(normal),long(paged));
        differences += normal != expected; differences += paged != expected;
        if (paged == expected) {
            frame.gotoLine(1); await(frame);
            frame.editor()->send(SCI_GOTOPOS,0); frame.editor()->send(SCI_NEWLINE); frame.applyPage([] {}); await(frame);
            const std::string newline = expected == SC_EOL_CRLF ? "\r\n" : expected == SC_EOL_CR ? "\r" : "\n";
            std::string prefix;
            DiskDocument::Progress progress;
            require(frame.document()->readText(frame.document()->contentStart(),frame.document()->size(),
                1024*1024,prefix,progress,error) && prefix == newline+text,
                "actual paged newline input uses first detected document EOL");
            frame.dispatchCommand(CmdUndo); await(frame);
            require(frame.document()->readText(frame.document()->contentStart(),frame.document()->size(),
                1024*1024,prefix,progress,error) && prefix == text,"EOL input is one reversible paged edit");
            const_cast<DiskDocument *>(frame.document())->discard();
        }
        ++index;
    }
    require(differences == 0,"ordinary and paged EOL modes follow the first sequence and explicit no-EOL default");
    {
        const auto path = root/"eol-clone-conversion.txt";
        require(writeFileAtomic(path.u8string(),"first\r\nsecond\r\n",error),"write shared EOL conversion fixture");
        DiskEditorFrame frame(parent,path.u8string(),(root/"eol-clone-cache").u8string(),false,false,0,1,&app);
        frame.Show(); await(frame); frame.setDual(true); await(frame);
        frame.dispatchCommand(CmdEolLF); await(frame);
        require(frame.views()->primary()->send(SCI_GETEOLMODE) == SC_EOL_LF &&
            frame.views()->secondary()->send(SCI_GETEOLMODE) == SC_EOL_LF,
            "whole-document EOL conversion updates both paged views");
        const_cast<DiskDocument *>(frame.document())->discard();
    }
    std::puts("EOL mode tests passed");
}
