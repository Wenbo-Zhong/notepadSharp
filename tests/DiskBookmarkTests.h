#pragma once
#include "DiskBookmarks.h"

inline void runDiskBookmarkTests(const fs::path &root) {
    LineBookmarks set;
    require(set.add(2,3) && set.add(7,9) && set.invert(1000000000),"invert huge logical line set");
    require(set.ranges().size() == 3 && set.contains(1) && !set.contains(2) && set.contains(1000000000),
        "inversion uses three intervals for a billion lines");
    require(set.toggle(500000000) && !set.contains(500000000) && set.next(499999999,false) == 500000001 &&
        set.next(1,true) == 1000000000,"interval split and wrap navigation");
    require(set.invert(1000000000) && set.contains(2) && set.contains(500000000) && !set.contains(1),
        "double inversion restores toggled set");
    {
        LineBookmarks limited(2);
        require(limited.add(1,1) && limited.add(3,3) && !limited.add(5,5) && limited.ranges().size() == 2,
            "bookmark budget rejects a new independent interval without dropping previous markers");
        limited.setRangeLimit(3);
        require(limited.add(5,5) && limited.invert(6) && limited.rangeLimit() == 3 &&
            limited.ranges().size() == 3 && limited.contains(2) && limited.contains(6),
            "raising the bookmark budget permits new intervals and survives inversion");
        LineBookmarks many(100001);
        for (uint64_t line = 1;line <= 200001;line += 2)
            require(many.add(line,line),"raised budget permits more than 100000 independent bookmark intervals");
        require(many.ranges().size() == 100001 && !many.add(200003,200003) && many.contains(200001),
            "configured bookmark budget remains exact above the former fixed cap");
    }
    DiskDocument::Progress progress; std::string error,bytes,copied;
    const auto path = root/"bookmarks.txt";
    const std::string longLine(140000,'x');
    const auto source = "first\r\n"+longLine+"\n中😀\rlast";
    for (const std::string encoding : {"UTF-8 BOM","UTF-16 LE","UTF-32 BE","GB18030"}) {
        require(TextEncoding::encode(source,encoding,bytes,error),error); write(path,bytes);
        auto doc = DiskDocument::open(path.u8string(),(root/"bookmarks-cache").u8string(),progress,error);
        require(!!doc,error);
        require(doc->reinterpretEncoding(encoding,progress,error),error);
        LineBookmarks bookmarks; bookmarks.add(2,3);
        require(editDiskBookmarks(*doc,CmdBookmarkCopy,bookmarks,{},copied,progress,error) &&
            copied == longLine+"\n中😀\r" && all(*doc) == bytes,
            "copy spans pages and preserves mixed line endings "+encoding+" "+error+" size "+std::to_string(copied.size()));
        require(editDiskBookmarks(*doc,CmdBookmarkPaste,bookmarks,"替换",copied,progress,error),error);
        std::string expected; require(TextEncoding::encode("first\r\n替换\n替换\rlast",encoding,expected,error),error);
        require(all(*doc) == expected && bookmarks.contains(2) && bookmarks.contains(3),"paste replaces bodies and retains line endings");
        require(doc->undo(error) && all(*doc) == bytes,"bookmark paste has one disk undo");
        progress.cancel = true;
        require(!editDiskBookmarks(*doc,CmdBookmarkDelete,bookmarks,{},copied,progress,error) && all(*doc) == bytes &&
            bookmarks.contains(2),"cancelled bookmark delete preserves bytes and markers");
        progress.cancel = false;
        require(editDiskBookmarks(*doc,CmdBookmarkKeep,bookmarks,{},copied,progress,error),error);
        require(TextEncoding::encode(longLine+"\n中😀\r",encoding,expected,error),error);
        require(all(*doc) == expected && bookmarks.contains(1) && bookmarks.contains(2) && !bookmarks.contains(3),
            "keep remaps surviving bookmarks and preserves BOM");
        require(doc->undo(error),error);
        bookmarks.clear(); bookmarks.add(2,3);
        require(editDiskBookmarks(*doc,CmdBookmarkDelete,bookmarks,{},copied,progress,error),error);
        require(TextEncoding::encode("first\r\nlast",encoding,expected,error),error);
        require(all(*doc) == expected && bookmarks.empty(),"delete removes marked lines atomically");
        doc->discard();
    }
    {
        for (const std::string source : {"","a\r","a\n","a\r\n"}) {
            write(path,source);
            auto doc = DiskDocument::open(path.u8string(),(root/"ending-bookmark-cache").u8string(),progress,error);
            require(doc && doc->buildLineIndex(progress,error),error);
            LineBookmarks bookmarks; bookmarks.add(doc->lineCount(),doc->lineCount());
            require(editDiskBookmarks(*doc,CmdBookmarkPaste,bookmarks,"tail",copied,progress,error) &&
                all(*doc) == source+"tail","bookmark paste includes the final empty line for every line ending");
            doc->discard();
        }
    }
    {
        write(path,std::string("a\0b\nc",6));
        auto doc = DiskDocument::open(path.u8string(),(root/"nul-bookmark-cache").u8string(),progress,error);
        require(doc && doc->reinterpretEncoding("UTF-8",progress,error),error);
        LineBookmarks bookmarks; bookmarks.add(1,1);
        require(!editDiskBookmarks(*doc,CmdBookmarkCopy,bookmarks,{},copied,progress,error) && !doc->modified(),
            "NUL clipboard rejection never mutates source");
        doc->discard();
    }
    {
        write(path,"a\nb\nc\nd\ne\nf\ng\nh\ni\n");
        auto doc = DiskDocument::open(path.u8string(),(root/"budget-bookmark-cache").u8string(),progress,error);
        require(!!doc,error);
        LineBookmarks bookmarks; bookmarks.add(1,9); const auto original = all(*doc);
        ResourceLimits limits; limits.selectionTextMiB = 8;
        require(!editDiskBookmarks(*doc,CmdBookmarkPaste,bookmarks,std::string(1024*1024,'x'),copied,progress,error,limits) &&
            all(*doc) == original && !doc->modified() && bookmarks.contains(9),
            "expansion limit aborts complete rewrite without publishing partial output");
        limits.selectionTextMiB = 10;
        require(editDiskBookmarks(*doc,CmdBookmarkPaste,bookmarks,std::string(1024*1024,'x'),copied,progress,error,limits) &&
            doc->size() == 9*1024*1024+9,"raised bookmark budget permits complete expansion");
        limits.selectionTextMiB = 8;
        require(!editDiskBookmarks(*doc,CmdBookmarkCopy,bookmarks,{},copied,progress,error,limits),
            "bookmark clipboard uses chosen text budget");
        limits.selectionTextMiB = 10;
        require(editDiskBookmarks(*doc,CmdBookmarkCopy,bookmarks,{},copied,progress,error,limits) && copied.size() == doc->size(),
            "raised bookmark clipboard budget permits complete output");
        require(doc->undo(error) && all(*doc) == original,"budgeted bookmark expansion has one undo");
        doc->discard();
    }
}
