#pragma once
#include "SessionArchive.h"

inline void runDiskCharsetTests(const std::filesystem::path &root) {
    const auto path = root/"charset.txt",cache = root/"charset-cache";
    const std::string raw = "caf\xe9\n";
    write(path,raw);
    std::string error;
    DiskDocument::Progress progress;
    auto doc = DiskDocument::open(path.u8string(),cache.u8string(),progress,error);
    require(!!doc,error);
    require(doc->originalCharset(),"legacy detection establishes charset mode");
    auto detectedManifest = doc->manifest(); const auto detectedEncoding = doc->encoding();
    doc->retainRecovery(); doc.reset();
    doc = DiskDocument::recover(detectedManifest,error,&progress);
    require(doc && doc->originalCharset() && doc->encoding() == detectedEncoding,
        "initial detected charset is published before the first edit");
    require(doc->reinterpretEncoding("Windows-1252",progress,error,false) && !doc->originalCharset(),
        "configured ANSI has no explicit charset even with same codec");
    auto manifest = doc->manifest();
    doc->retainRecovery(); doc.reset();
    doc = DiskDocument::recover(manifest,error,&progress);
    require(doc && !doc->originalCharset() && doc->encoding() == "Windows-1252","clean ANSI recovery retains mode");
    require(doc->reinterpretEncoding("Windows-1252",progress,error,true) && doc->originalCharset() && !doc->modified(),
        "explicit charset selection is independent of output encoding and content dirtiness");
    auto snapshot = doc->snapshot(error);
    require(snapshot && snapshot->originalCharset(),"snapshot carries authoritative charset");
    const auto before = all(*doc);
    progress.cancel = true;
    require(!doc->convertEncoding("UTF-16 LE",progress,error) && doc->originalCharset() && all(*doc) == before,
        "cancelled conversion preserves charset and bytes");
    progress.cancel = false;
    require(doc->convertEncoding("UTF-16 LE",progress,error) && !doc->originalCharset(),"conversion clears charset");
    std::string expected;
    require(TextEncoding::encode("café\n","UTF-16 LE",expected,error) && all(*doc) == expected,
        "conversion agrees with independently encoded Unicode fixture");
    doc->historyMemoryBudget(1);
    require(doc->compactStorage(progress,error) && doc->undo(error) && doc->originalCharset() && all(*doc) == raw,
        "compacted and spilled undo restores charset with legacy bytes");
    require(doc->redo(error) && !doc->originalCharset() && all(*doc) == expected,
        "redo restores Unicode mode and bytes");
    auto prepared = doc->prepareAdoption(*snapshot,progress,error);
    require(prepared && doc->adopt(*prepared,error) && doc->originalCharset() && all(*doc) == raw,
        "adoption carries charset from fixed snapshot");
    PagedSession state;
    state.path = path.u8string(); state.encoding = doc->encoding(); state.modified = doc->modified();
    state.originalCharset = doc->originalCharset(); state.archiveSource = doc->snapshot(error);
    const auto archive = root/"charset.nss";
    require(SessionArchive::write(archive.u8string(),"metadata",{state},ResourceLimits{},progress,error),error);
    SessionArchive::Loaded loaded;
    require(SessionArchive::read(archive.u8string(),cache.u8string(),loaded,ResourceLimits{},progress,error) &&
        loaded.documents.size() == 1 && loaded.documents[0]->originalCharset() && all(*loaded.documents[0]) == raw,
        "portable archive retains charset without original cache");
    manifest = doc->manifest(); doc.reset();
    doc = DiskDocument::recover(manifest,error,&progress);
    require(doc && doc->originalCharset() && all(*doc) == raw,"dirty crash recovery carries charset");
    require(doc->save(path.u8string(),progress,error) && doc->originalCharset(),"save retains charset mode");
    require(doc->changeEncodingMode("Windows-1252",progress,error) && !doc->originalCharset(),
        "mode command consults recovered charset rather than guessing from codec");
    doc->discard();
}
