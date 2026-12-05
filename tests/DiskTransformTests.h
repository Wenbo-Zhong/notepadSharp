#pragma once
#include "DiskTransforms.h"
#include <set>

void runDiskTransformTests(const fs::path &root) {
    const auto path = root/"transforms.txt";
    std::string error;
    DiskDocument::Progress progress;
    auto open = [&](const std::string &text,const std::string &encoding) {
        std::string bytes; require(TextEncoding::encode(text,encoding,bytes,error),error); write(path,bytes);
        auto doc = DiskDocument::open(path.u8string(),(root/"transform-cache").u8string(),progress,error);
        require(!!doc,error); return doc;
    };
    auto expect = [&](DiskDocument &doc,const std::string &text,const std::string &label) {
        std::string bytes; require(TextEncoding::encode(text,doc.encoding(),bytes,error),error);
        require(all(doc) == bytes,label);
    };
    std::string source;
    std::vector<std::string> rows;
    for (int i = 0;i < 6000;++i) {
        const auto row = std::to_string((6000-i)%137)+" row"+std::to_string(i);
        rows.push_back(row); source += row+(i%3 == 0 ? "\r\n" : i%3 == 1 ? "\r" : "\n");
    }
    for (const auto &encoding : {"UTF-8 BOM","UTF-16 LE","UTF-32 BE","GB18030"}) {
        auto doc = open(source,encoding);
        DiskTransformRequest request; request.command = CmdSortIntegerAsc; request.runBytes = 4096; request.eol = "\r\n";
        DiskDocument::Match result;
        require(doc->transform(request,result,progress,error),error);
        auto ordered = rows;
        std::stable_sort(ordered.begin(),ordered.end(),[](const auto &a,const auto &b) {
            const auto firstA = std::stoi(a),firstB = std::stoi(b);
            return firstA == firstB ? std::stoi(a.substr(a.find("row")+3)) < std::stoi(b.substr(b.find("row")+3)) :
                firstA < firstB;
        });
        std::string expected; for (const auto &row : ordered) expected += row+"\r\n";
        expect(*doc,expected,"external integer merge sort is stable across runs and source encodings");
        require(result.begin == doc->contentStart() && result.end == doc->size(),"sorted global range uses encoded bytes");
        require(doc->undo(error),error); expect(*doc,source,"whole external sort undoes original byte endings and BOM");
        require(doc->redo(error),error); expect(*doc,expected,"whole external sort redo");
        require(doc->undo(error),error);
        request.command = CmdReverseLines; request.eol = "\n";
        require(doc->transform(request,result,progress,error),error);
        expected.clear(); for (auto it = rows.rbegin();it != rows.rend();++it) expected += *it+"\n";
        expect(*doc,expected,"external reverse preserves line contents and final newline");
        require(doc->undo(error),error);
        progress.cancel = true;
        require(!doc->transform(request,result,progress,error),"cancelled transform refused");
        progress.cancel = false; expect(*doc,source,"cancelled transform leaves source bytes unchanged");
        doc->discard();
    }
    {
        std::vector<std::string> data; std::string input,expected; std::set<std::string> seen;
        for (int i = 0;i < 7000;++i) {
            const auto row = "v"+std::to_string((i*13)%127); input += row+"\n";
            if (seen.insert(row).second) expected += row+"\n";
        }
        auto doc = open(input,"UTF-8"); DiskTransformRequest request;
        request.command = CmdUniqueLines; request.runBytes = 1024;
        DiskDocument::Match result;
        require(doc->transform(request,result,progress,error),error);
        expect(*doc,expected,"global duplicate removal retains first occurrence order across external runs");
        const auto manifest = doc->manifest(); doc.reset();
        doc = DiskDocument::recover(manifest,error); require(!!doc,error);
        expect(*doc,expected,"transformed output is crash recoverable");
        doc->discard();
    }
    {
        auto doc = open("keep\r\nb10\r\nB02\nb2\rb1\nTAIL","UTF-16 BE");
        DiskTransformRequest request; request.command = CmdSortNaturalAsc; request.begin = 14; request.end = doc->size()-8;
        request.runBytes = 64; request.eol = "\r\n";
        DiskDocument::Match result;
        require(doc->transform(request,result,progress,error),error);
        expect(*doc,"keep\r\nb1\r\nB02\r\nb2\r\nb10\r\nTAIL","selected external natural sort preserves prefix/suffix and stable equal keys");
        doc->discard();
    }
    {
        const auto initial = " \tα  \r\n B\t \r\n \rEND  ";
        auto doc = open(initial,"UTF-8 BOM"); DiskTransformRequest request; DiskDocument::Match result;
        request.begin = 9; request.end = 9; request.command = CmdTrimTrailing;
        require(doc->transform(request,result,progress,error),error);
        expect(*doc," \tα\r\n B\r\n\rEND","trailing trim applies to full file and preserves mixed line endings");
        require(doc->undo(error),error);
        request.begin = doc->contentStart(); request.end = doc->size(); request.command = CmdTrimAndJoin;
        require(doc->transform(request,result,progress,error),error);
        expect(*doc,"α B  END","trim/join has exactly the ordinary blank-line and final-EOL semantics");
        doc->discard();
    }
    {
        auto doc = open("éa\n中\tb\nz\n","UTF-32 LE"); DiskTransformRequest request; DiskDocument::Match result;
        request.column = true; request.begin = doc->contentStart()+4; request.end = doc->size();
        request.insertion.cancelled = false; request.insertion.start = -2; request.insertion.step = 2; request.insertion.width = 3;
        require(doc->transform(request,result,progress,error),error);
        expect(*doc,"é-002a\n中000\tb\nz002\n","column numbering aligns Unicode and preserves tabs/endings");
        require(doc->undo(error),error);
        request.insertion.start = INT64_MAX; request.insertion.step = 1;
        require(!doc->transform(request,result,progress,error),"column integer overflow refuses publication");
        expect(*doc,"éa\n中\tb\nz\n","column failure leaves full source unchanged");
        doc->discard();
    }
    {
        auto doc = open(std::string(180000,'x')+"\n","UTF-8"); DiskTransformRequest request; DiskDocument::Match result;
        request.maxLineBytes = 65536; request.command = CmdSortAsc;
        require(!doc->transform(request,result,progress,error),"overbudget line refuses sort without truncation");
        expect(*doc,std::string(180000,'x')+"\n","line budget failure leaves source unchanged");
        request.maxLineBytes = 200000; request.command = CmdUpperCase; request.end = doc->size();
        require(doc->transform(request,result,progress,error),error);
        expect(*doc,std::string(180000,'X')+"\n","case conversion handles a selection and line spanning several pages");
        require(doc->undo(error),error);
        request.command = CmdDuplicateLine;
        require(doc->transform(request,result,progress,error),error);
        expect(*doc,std::string(180000,'x')+"\n"+std::string(180000,'x')+"\n","duplicate streams entire cross-page selection");
        doc->discard();
    }
    {
        for (const auto &encoding : {"UTF-8 BOM","UTF-16 LE","UTF-32 BE","GB18030"}) {
            auto doc = open("keep\nab\nx\n",encoding);
            DiskDocument::Location caret;
            require(doc->linePosition(2,2,caret,progress,error),error);
            DiskTransformRequest request; request.column = true;
            request.begin = doc->contentStart(); request.end = request.caret = caret.byte;
            auto &column = request.insertion; column.cancelled = false; column.original = true;
            column.start = 9; column.step = 1; column.repeat = 1; column.leading = 1;
            DiskDocument::Match result;
            require(doc->transform(request,result,progress,error),error);
            expect(*doc,"keep\na09b\nx10\n 11","original column uses caret row through EOF and automatic leading width");
            require(result.begin == doc->contentStart(),"ordinary selection anchor before column scope is preserved");
            require(doc->undo(error),error);
            expect(*doc,"keep\nab\nx\n","original encoded column restores the entire original document in one undo");
            request.resources.selectionCount = 2;
            require(!doc->transform(request,result,progress,error),"overbudget original column refuses whole-file publication");
            expect(*doc,"keep\nab\nx\n","original column budget failure keeps all original encoded bytes");
            doc->discard();
        }
        for (const auto &[input,expected] : std::vector<std::pair<std::string,std::string>>{
            {"","9"},{"a","9a"},{"a\r","09a\r10"},{"a\n","09a\n10"},{"a\r\n","09a\r\n10"}}) {
            auto doc = open(input,"UTF-8");
            DiskTransformRequest request; request.column = true;
            request.begin = request.end = request.caret = 0;
            auto &column = request.insertion; column.cancelled = false; column.original = true;
            column.start = 9; column.leading = 1;
            DiskDocument::Match result;
            require(doc->transform(request,result,progress,error),error);
            expect(*doc,expected,"original empty and terminal-line column targets use complete document line count");
            doc->discard();
        }
        auto doc = open("a\tb\n\tc\n","UTF-8");
        DiskTransformRequest request; request.column = true;
        request.begin = request.end = request.caret = 1;
        auto &column = request.insertion; column.cancelled = false; column.original = true;
        column.start = 9; column.leading = 1;
        DiskDocument::Match result;
        require(doc->transform(request,result,progress,error),error);
        expect(*doc,"a09\tb\n10\tc\n 11","original FindColumn inserts before a tab without padding inside the tab");
        doc->discard();
    }
}
