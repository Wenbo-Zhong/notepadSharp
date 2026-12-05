#pragma once
#include "DiskBrace.h"

template <class Await>
inline void runDiskBraceTests(const std::filesystem::path &root,wxWindow *parent,const Await &await) {
    const std::string text = "void test() {\n  call(\"}\", /* } */ [1]);\n"+
        std::string(150000,'x')+"\n}\n)(";
    const auto path = (root/"brace.cpp").u8string(),cache = (root/"brace-cache").u8string();
    TestHost host; App app(host); host.observer = &app; app.start();
    const auto configuration = app.syntaxForPath(path);
    host.text(text.c_str());
    app.configureSyntaxEditor([&](unsigned m,uintptr_t w,intptr_t l) { return host.sci(m,w,l); },configuration);
    for (const auto &encoding : {"UTF-8","UTF-16 LE","GB18030"}) {
        std::string bytes,error; DiskDocument::Progress progress;
        require(TextEncoding::encode(text,encoding,bytes,error) && writeFileAtomic(path,bytes,error),"write brace fixture");
        auto document = DiskDocument::open(path,cache,progress,error);
        require(!!document,"open brace fixture");
        auto snapshot = StreamArtifacts::PrintSnapshot::create(*document,false,progress,error);
        auto syntax = DiskSyntax::create(snapshot,configuration,{},progress,error);
        require(!!syntax,"build brace styles");
        for (uint64_t caret : {uint64_t(12),uint64_t(13),uint64_t(text.find("[1]")),
                uint64_t(text.find("[1]")+3),uint64_t(text.size()-1),uint64_t(text.size())}) {
            auto brace = caret;
            auto match = host.sci(SCI_BRACEMATCH,caret);
            if (match < 0 && caret) { brace = caret-1; match = host.sci(SCI_BRACEMATCH,brace); }
            DiskBraceResult result;
            require(matchDiskBrace(*snapshot,syntax.get(),caret,result,progress,error) &&
                result.found == (match >= 0) && (!result.found || (result.brace == brace && result.match == static_cast<uint64_t>(match))),
                "stream brace matching agrees with native style and fallback semantics");
        }
        DiskBraceResult untouched{true,44,55}; progress.cancel = true;
        require(!matchDiskBrace(*snapshot,syntax.get(),12,untouched,progress,error) &&
            untouched.brace == 44 && untouched.match == 55,"cancelled brace match never publishes");
        document->discard();
        DiskEditorFrame frame(parent,path,cache); frame.Show(); await(frame);
        frame.rebuildSyntax(configuration); await(frame);
        uint64_t brace = 0,interior = 0,match = 0;
        progress.cancel = false;
        require(snapshot->sourcePosition(12,brace,progress,error) && snapshot->sourcePosition(13,interior,progress,error) &&
            snapshot->sourcePosition(text.find("\n}\n")+1,match,progress,error),"map brace source coordinates");
        frame.setSelection(brace,brace);
        frame.braceCommand(CmdGotoBrace); await(frame);
        require(frame.selectionCaret() == match,"brace UI jumps across pages and encoded coordinates");
        MacroStep select; select.kind = 1; select.message = CmdSelectBrace;
        require(frame.setMacro({select}),"import brace macro");
        frame.playMacro(); await(frame);
        require(frame.macroError().empty() && frame.selectionAnchor() == interior && frame.selectionCaret() == match,
            "brace macro selects full interior using raw boundaries");
        frame.finishShutdown();
    }
}
