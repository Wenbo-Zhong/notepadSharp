#pragma once
#include "FileFollower.h"

inline void runDiskFollowTests(const fs::path &root) {
    const auto dir = root/"follow"; fs::create_directories(dir);
    const auto path = dir/"log.txt";
    const auto cache = (dir/"cache").u8string();
    auto append = [&](const std::string &s) {
        std::ofstream out(path,std::ios::binary|std::ios::app);
        out.write(s.data(),s.size()); require(!!out,"append followed log");
    };
    DiskDocument::Progress progress; std::string error; FollowUpdate update;
    std::string model;
    for (int n = 0;n < 70000;++n) model += "日志 line "+std::to_string(n)+"\n";
    model += "last\r";
    write(path,model);
    auto doc = DiskDocument::open(path.u8string(),cache,progress,error); require(!!doc,error);
    append("\n中🙂\n"); // Added after opening, before enabling follow.
    require(doc->beginFollow(progress,error),error);
    auto frozen = doc->snapshot(error); require(!!frozen,error);
    require(doc->pollFollow(update,progress,error,2) && !update.reset,error);
    progress.bytes = 0;
    require(doc->buildLineIndex(progress,error) && doc->lineCount() == 70002,
        "incremental index pairs old EOF CR with newly appended LF");
    require(progress.bytes < DiskDocument::PageBytes,"small append does not rescan multi-megabyte line index");
    for (int n = 0;n < 10 && update.pending;++n) require(doc->pollFollow(update,progress,error,2),error);
    require(all(*doc) == model+"\n中🙂\n" && !doc->modified(),"catch up from original snapshot EOF with split UTF-8");
    require(doc->buildLineIndex(progress,error) && doc->lineCount() == 70003,"incremental Unicode line count");
    DiskDocument::Location at;
    require(doc->linePosition(70003,1,at,progress,error) && at.byte == doc->size(),"incremental final line coordinates");
    require(all(*frozen) == model,"append never changes captured snapshot");
    require(!doc->replace(0,0,"edit",error) && !doc->undo(error) &&
        !doc->save(path.u8string(),progress,error,false),"core mutation guard during follow");
    append("cancelled\n");
    const auto before = all(*doc);
    progress.cancel = true;
    require(!doc->pollFollow(update,progress,error) && all(*doc) == before,"cancelled follow does not consume data");
    progress.cancel = false;
    require(doc->pollFollow(update,progress,error) && all(*doc) == before+"cancelled\n","retry receives cancelled bytes once");

    // Make publication fail after the durable append, then retry without skipping source bytes.
    append("retry\n");
    const auto manifest = fs::u8path(doc->manifest()),oldManifest = dir/"old-manifest";
    fs::rename(manifest,oldManifest); fs::create_directory(manifest);
    const auto oldSize = doc->size();
    require(!doc->pollFollow(update,progress,error) && doc->size() == oldSize,"failed publication preserves visible extents");
    fs::remove(manifest); fs::rename(oldManifest,manifest);
    require(doc->pollFollow(update,progress,error) && all(*doc) == before+"cancelled\nretry\n",
        "failed publication retries raw bytes exactly once");
    // Exceed the block rollover threshold with a snapshot retaining the old edit inode.
    auto beforeRollover = doc->snapshot(error); require(!!beforeRollover,error);
    const auto frozenBytes = all(*beforeRollover);
    for (int n = 0;n < 1030;++n) {
        append("x"); require(doc->pollFollow(update,progress,error),error);
    }
    require(doc->pieceCount() <= 2 && all(*beforeRollover) == frozenBytes,
        "long-running follow compacts clean storage and preserves old edit snapshots");
    size_t files = 0;
    for (const auto &entry : fs::directory_iterator(manifest.parent_path())) { (void)entry; ++files; }
    require(files <= 4,"compaction removes obsolete private storage names");
    doc->stopFollow();
    require(doc->save(path.u8string(),progress,error,false),"incremental raw SHA baseline matches complete external file");
    require(doc->replace(doc->size(),0,"manual",error),error);
    doc.reset();
    doc = DiskDocument::recover(manifest.u8string(),error); require(!!doc,error);
    require(all(*doc) == frozenBytes+std::string(1030,'x')+"manual","rotated edit storage remains recoverable");
    require(!doc->beginFollow(progress,error),"unsaved modifications cannot enable follow");
    doc->discard(); doc.reset(); frozen.reset(); beforeRollover.reset();

    for (const auto &codec : {"UTF-8 BOM","UTF-16 LE","UTF-16 BE","UTF-32 LE","UTF-32 BE","GB18030"}) {
        std::string seed,addition;
        require(TextEncoding::encode("起\r",codec,seed,error) &&
            encodeDiskFragment("\n中🙂\n",codec,addition,error),error);
        write(path,seed);
        doc = DiskDocument::open(path.u8string(),cache,progress,error); require(!!doc,error);
        if (doc->encoding() != codec) require(doc->reinterpretEncoding(codec,progress,error),error);
        require(doc->beginFollow(progress,error),error);
        for (char c : addition) {
            append(std::string(1,c));
            require(doc->pollFollow(update,progress,error) && doc->buildLineIndex(progress,error),error);
        }
        require(all(*doc) == seed+addition && doc->lineCount() == 3,"all encodings preserve raw bytes and split CRLF");
        doc->stopFollow(); require(doc->save(path.u8string(),progress,error,false),error); doc.reset();
    }

    write(path,"original\n");
    doc = DiskDocument::open(path.u8string(),cache,progress,error); require(!!doc,error);
    require(doc->beginFollow(progress,error),error);
    fs::rename(path,dir/"rotated.log"); write(path,std::string("\xff",1));
    require(doc->pollFollow(update,progress,error) && all(*doc) == "original\n",
        "rotation with split BOM retains old projection until encoding is known");
    require(doc->pollFollow(update,progress,error,0) && all(*doc) == "original\n",
        "zero-byte poll cannot publish unresolved replacement BOM");
    append(std::string("\xfe",1)); require(doc->pollFollow(update,progress,error),error);
    std::string encoded; require(TextEncoding::encode("新🙂\n","UTF-16 LE",encoded,error),error);
    append(encoded.substr(2));
    require(doc->pollFollow(update,progress,error) && update.reset && all(*doc) == encoded &&
        doc->encoding() == "UTF-16 LE" && doc->contentStart() == 2,"pending rotation publishes BOM and new codec together");
    write(path,"");
    require(doc->pollFollow(update,progress,error) && update.reset && doc->size() == 0,
        "empty truncation publishes clean empty document");
    require(TextEncoding::encode("再开\n","UTF-8 BOM",encoded,error),error); write(path,encoded);
    require(doc->pollFollow(update,progress,error) && all(*doc) == encoded && doc->encoding() == "UTF-8 BOM",
        "BOM appended to empty replacement is detected");
    append(std::string("\xe4",1)); require(doc->pollFollow(update,progress,error),error);
    doc->stopFollow();
    require(!doc->save(path.u8string(),progress,error,false) && readFile(path) == encoded+std::string("\xe4",1),
        "stopping with incomplete tail cannot silently overwrite source");
    write(path,"different");
    require(!doc->beginFollow(progress,error),"changed source prefix refuses follow");
    doc.reset();
    write(path,"unchanged");
    doc = DiskDocument::open(path.u8string(),cache,progress,error); require(!!doc,error);
    require(doc->beginFollow(progress,error),error); fs::remove(path);
    require(!doc->pollFollow(update,progress,error) && update.missing && all(*doc) == "unchanged",
        "missing source retains last complete projection");
    write(path,"replacement\n");
    require(doc->pollFollow(update,progress,error) && update.reset && all(*doc) == "replacement\n",
        "core can retry a missing source without losing rotation");
    append(std::string("\xff",1));
    require(!doc->pollFollow(update,progress,error) && all(*doc) == "replacement\n",
        "invalid encoding does not publish partial decoded output");
    doc->stopFollow();
}
