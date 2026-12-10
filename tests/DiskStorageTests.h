#pragma once
#include "VersionHistory.h"

inline void runDiskSavePointTests(const fs::path &root) {
    const auto path = root/"savepoint.txt",cache = root/"savepoint-cache";
    write(path,"saved\n");
    DiskDocument::Progress progress; std::string error;
    auto doc = DiskDocument::open(path.u8string(),cache.u8string(),progress,error); require(!!doc,error);
    require(doc->replace(0,0,"A",error) && doc->modified(),error);
    require(doc->undo(error) && all(*doc) == "saved\n" && !doc->modified(),
        "undo to original disk savepoint clears modified state");
    require(doc->redo(error) && doc->modified() && doc->save(path.u8string(),progress,error,false),error);
    require(!doc->modified() && doc->undo(error) && doc->modified() && all(*doc) == "saved\n",
        "undo before a later savepoint remains dirty");
    require(doc->redo(error) && !doc->modified() && all(*doc) == "Asaved\n",
        "redo to the later savepoint clears modified state");
    doc->historyMemoryBudget(0);
    doc->beginUndoAction();
    require(doc->replace(0,0,"B",error) && doc->replace(doc->size(),0,"C",error),error);
    doc->endUndoAction();
    require(doc->compactStorage(progress,error) && doc->undo(error) && !doc->modified(),
        "grouped disk-spilled history preserves the savepoint across compaction");
    require(doc->redo(error) && doc->modified() && doc->undo(error) && !doc->modified(),error);
    require(doc->undo(error) && doc->modified() && doc->replace(0,0,"different",error) &&
        doc->undo(error) && doc->modified() && doc->redoCount() == 1,
        "a branch replacing the saved redo state cannot falsely report clean");
    require(doc->redo(error) && doc->modified(),error);
    require(doc->save(path.u8string(),progress,error,false),error);
    require(doc->convertEncoding("UTF-16 BE",progress,error) && doc->modified() &&
        doc->undo(error) && !doc->modified() && doc->encoding() == "UTF-8",
        "encoding conversion undo restores the saved bytes and clean status");
    require(doc->redo(error) && doc->modified() && doc->save(path.u8string(),progress,error,false) &&
        doc->undo(error) && doc->modified() && doc->redo(error) && !doc->modified(),
        "encoding conversion redo can return to a new savepoint");
    auto output = doc->snapshot(error); require(!!output,error);
    require(output->rewrite([](const FileByteSink &sink,std::string &) { return sink("adopted",7); },
        progress,error,"UTF-8"),error);
    auto adoption = doc->prepareAdoption(*output,progress,error); require(!!adoption,error);
    require(doc->adopt(*adoption,error) && doc->modified() && doc->undo(error) && !doc->modified(),
        "adopted background rewrite retains the live document savepoint");
    require(doc->redo(error) && doc->modified(),error);
    const auto dirtyManifest = doc->manifest(); doc.reset();
    doc = DiskDocument::recover(dirtyManifest,error); require(!!doc,error);
    require(doc->modified() && doc->replace(0,0,"recovery edit",error) && doc->undo(error) && doc->modified(),
        "loaded dirty recovery is not mistaken for a saved baseline after undo");
    require(doc->save(path.u8string(),progress,error,false) && !doc->modified(),error);
    require(doc->replace(0,0,"after-save",error),error);
    const auto manifest = fs::u8path(doc->manifest()),saved = root/"savepoint-manifest";
    fs::rename(manifest,saved); fs::create_directory(manifest);
    const auto undoCount = doc->undoCount();
    require(!doc->undo(error) && doc->modified() && doc->undoCount() == undoCount &&
        all(*doc) == "after-saveadopted","failed recovery publication does not advance the undo savepoint");
    fs::remove(manifest); fs::rename(saved,manifest);
    require(doc->undo(error) && !doc->modified(),error);
    doc->retainRecovery(); doc.reset();
    doc = DiskDocument::recover(manifest.u8string(),error);
    require(doc && !doc->modified() && doc->replace(0,0,"X",error) && doc->undo(error) && !doc->modified(),
        "clean recovery publication restores clean state and establishes a fresh saved baseline");
    const auto cleanManifest = doc->manifest(); doc.reset();
    require(!fs::exists(fs::u8path(cleanManifest)),"closing at a savepoint removes redundant recovery state");

    doc = DiskDocument::create((root/"new-savepoint.txt").u8string(),cache.u8string(),progress,error); require(!!doc,error);
    require(doc->replace(0,0,"new",error) && doc->undo(error) && doc->sourceMissing() && doc->modified(),
        "undo does not mark an unsynchronized missing source as saved");
    doc->discard();
    for (const bool dirty : {false,true}) {
        doc = DiskDocument::importArchive(cache.u8string(),path.u8string(),"UTF-8",std::string(64,'0'),false,dirty,false,7,0,
            [](const FileByteSink &sink,std::string &) { return sink("archive",7); },progress,error);
        require(!!doc,error);
        require(doc->replace(0,0,"X",error) && doc->undo(error) && doc->modified() == dirty,
            "archive import preserves its original clean or dirty baseline through undo");
        doc->discard();
    }
}

inline void runDiskStorageTests(const fs::path &root) {
    runDiskSavePointTests(root);
    const auto path = root/"storage-rotation.txt",cache = root/"storage-cache";
    write(path,"seed\n");
    DiskDocument::Progress progress; std::string error;
    auto doc = DiskDocument::open(path.u8string(),cache.u8string(),progress,error); require(!!doc,error);
    require(doc->replace(0,0,"first\n",error),error);
    require(doc->replace(doc->size(),0,"last\n",error),error);
    require(doc->undo(error),error); // Exercise both stacks while rotating the edit inode.
    auto frozen = doc->snapshot(error); require(!!frozen,error);
    const auto version = doc->version(),hash = doc->sourceHash(),before = all(*doc);
    auto preview = doc->snapshotWithEdit(0,5,"draft",progress,error);
    require(preview && all(*preview) == "draft\nseed\n" && all(*doc) == before && doc->version() == version,
        "live syntax preview changes only transient content and keeps owner history");
    preview->discard(); preview.reset();
    progress.cancel = true;
    require(!doc->compactStorage(progress,error) && doc->version() == version && all(*doc) == before,
        "cancelled compaction preserves content and version");
    progress.cancel = false;
    const auto manifest = fs::u8path(doc->manifest()),saved = root/"storage-manifest";
    fs::rename(manifest,saved); fs::create_directory(manifest);
    require(!doc->compactStorage(progress,error) && doc->version() == version && all(*doc) == before,
        "failed compaction manifest publication leaves all old storage live");
    fs::remove(manifest); fs::rename(saved,manifest);
    require(doc->compactStorage(progress,error) && doc->version() == version && doc->sourceHash() == hash &&
        all(*doc) == before && all(*frozen) == before && doc->modified(),
        "storage rotation preserves version, baseline, dirty state and immutable search snapshot");
    require(doc->redo(error) && all(*doc) == "first\nseed\nlast\n","redo survives compaction");
    require(doc->undo(error) && doc->undo(error) && all(*doc) == "seed\n","old edit history survives compaction");
    require(doc->redo(error) && all(*doc) == before,"undo states retain exact original bytes");
    for (int n = 0;n < 1030;++n) require(doc->replace(doc->size(),0,"x",error),error);
    require(all(*doc) == before+std::string(1030,'x') && doc->pieceCount() <= 2,
        "ordinary edits automatically rotate their exchange log");
    for (int n = 0;n < 75;++n) {
        const auto text = "rewrite "+std::to_string(n)+"\n";
        require(doc->rewrite([&](const FileByteSink &sink,std::string &) { return sink(text.data(),text.size()); },
            progress,error),error);
    }
    require(all(*doc) == "rewrite 74\n","more than 64 rewrites do not require reopening");
    size_t snapshots = 0;
    for (const auto &entry : fs::directory_iterator(manifest.parent_path()))
        if (entry.path().filename().u8string().compare(0,8,"rewrite-") == 0) ++snapshots;
    require(snapshots >= 75,"live rewrite snapshots remain available beyond 32 undo states");
    require(doc->undo(error) && all(*doc) == "rewrite 73\n" && doc->redo(error) && all(*doc) == "rewrite 74\n",
        "rewrite rotation keeps recent undo and redo");
    doc.reset();
    doc = DiskDocument::recover(manifest.u8string(),error); require(!!doc,error);
    require(all(*doc) == "rewrite 74\n" && all(*frozen) == before,"recovery and detached snapshot survive all rotations");
    doc->discard();

    write(root/"deep-history","seed");
    doc = DiskDocument::open((root/"deep-history").u8string(),cache.u8string(),progress,error); require(!!doc,error);
    doc->historyMemoryBudget(0);
    const std::string large(700000,'x');
    require(doc->replace(2,1,large,error) && all(*doc) == "se"+large+"d",
        "one page edit larger than 256 KiB publishes atomically");
    const auto largeManifest = doc->manifest();
    auto fixed = doc->snapshot(error); require(!!fixed,error);
    for (int n = 0;n < 150;++n) require(doc->replace(doc->size(),0,"z",error),error);
    require(doc->compactStorage(progress,error),error);
    for (int n = 0;n < 150;++n) require(doc->undo(error),error);
    require(all(*doc) == "se"+large+"d" && doc->undo(error) && all(*doc) == "seed",
        "disk-spilled undo retains every edit across compaction beyond 32 states");
    for (int n = 0;n < 151;++n) require(doc->redo(error),error);
    require(all(*doc) == "se"+large+"d"+std::string(150,'z') && all(*fixed) == "se"+large+"d",
        "deep redo restores all states while detached snapshot remains unchanged");
    doc.reset(); doc = DiskDocument::recover(largeManifest,error); require(!!doc,error);
    require(all(*doc) == "se"+large+"d"+std::string(150,'z'),"chunked large append recovery validates every block");
    doc->discard(); fixed->discard();

    VersionHistory store((root/"streamed-history").u8string());
    const std::string historyBlock(65536,'v');
    constexpr uint64_t historySize = 65ull*1024*1024;
    require(store.captureStream("large.txt","large.txt","UTF-8",historySize,
        [&](const FileByteSink &sink,std::string &) {
            for (uint64_t n = 0;n < historySize;n += historyBlock.size())
                if (!sink(historyBlock.data(),historyBlock.size())) return false;
            return true;
        },true,{2,30,128},error),error);
    const auto entry = store.list().front();
    require(store.captureStream("large.txt","large.txt","UTF-8",historySize,
        [&](const FileByteSink &sink,std::string &) {
            for (uint64_t n = 0;n < historySize;n += historyBlock.size())
                if (!sink(historyBlock.data(),historyBlock.size())) return false;
            return true;
        },true,{2,30,128},error) && store.list().size() == 1 && store.list().front().id == entry.id,
        "repeated large history capture retains the meaningful version without duplication");
    HistoryEntry readEntry; uint64_t readSize = 0;
    require(entry.size == historySize && entry.raw && store.stream(entry.id,readEntry,[&](const char *bytes,size_t n) {
        if (std::any_of(bytes,bytes+n,[](char c) { return c != 'v'; })) return false;
        readSize += n; return true;
    },error) && readSize == historySize,"history stream preserves payload above former 64 MiB limit without materializing it");

    const auto source = root/"storage-file-ops.txt",renamed = root/"storage-renamed.txt",copy = root/"storage-copy.txt";
    write(source,"original\n");
    doc = DiskDocument::open(source.u8string(),cache.u8string(),progress,error); require(!!doc,error);
    require(doc->replace(0,8,"draft",error),error);
    const auto operationVersion = doc->version(),operationBaseline = doc->sourceHash(),operationContent = all(*doc);
    require(doc->saveCopy(copy.u8string(),progress,error) && readFile(copy) == operationContent &&
        doc->path() == source.u8string() && doc->modified() && doc->version() == operationVersion,
        "save copy preserves document identity and unsaved history");
    require(!doc->saveCopy(source.u8string(),progress,error) && readFile(source) == "original\n",
        "save copy cannot silently overwrite its own unchanged source baseline");
    write(copy,"old copy\n");
    require(doc->saveCopy(copy.u8string(),progress,error) && readFile(copy) == operationContent && doc->modified(),
        "save copy atomically replaces a reviewed existing copy without acknowledging edits");
    require(!doc->renameSource(copy.u8string(),progress,error) && fs::exists(source),
        "rename refuses an existing target");
    progress.cancel = true;
    require(!doc->renameSource(renamed.u8string(),progress,error) && fs::exists(source),
        "cancelled rename leaves source name intact");
    progress.cancel = false;
    require(doc->renameSource(renamed.u8string(),progress,error) && !fs::exists(source) &&
        readFile(renamed) == "original\n" && all(*doc) == operationContent &&
        doc->sourceHash() == operationBaseline && doc->version() == operationVersion,
        "rename preserves both source baseline and separate draft");
    write(renamed,"external\n");
    require(!doc->deleteSource(progress,error) && fs::exists(renamed) && all(*doc) == operationContent,
        "delete rejects changed source and retains draft");
    write(renamed,"original\n");
    progress.cancel = true;
    require(!doc->deleteSource(progress,error) && fs::exists(renamed) && !doc->sourceMissing() && all(*doc) == operationContent,
        "cancelled trash preserves source and draft");
    progress.cancel = false;
    std::string trashed;
    require(doc->deleteSource(progress,error,&trashed) && !fs::exists(renamed) && doc->sourceMissing() && doc->modified(),
        "delete preserves recoverable unsaved editor content");
#ifdef __APPLE__
    require(!trashed.empty() && readFile(fs::u8path(trashed)) == "original\n","system trash retains paged source baseline");
    fs::remove(fs::u8path(trashed));
#endif
    const auto deletedManifest = doc->manifest(); doc.reset();
    doc = DiskDocument::recover(deletedManifest,error);
    require(doc && doc->sourceMissing() && all(*doc) == operationContent,"deleted source draft recovers without original file");
    write(renamed,"new owner\n");
    require(!doc->save(renamed.u8string(),progress,error) && readFile(renamed) == "new owner\n",
        "deleted source recovery refuses to overwrite a newly created file");
    doc->discard();
    {
        const auto recoveryCache = root/"many-recovery-cache";
        std::vector<std::string> expected;
        for (int index = 0;index < 70;++index) {
            const auto path = root/("many-recovery-"+std::to_string(index)+".txt");
            write(path,"source");
            auto document = DiskDocument::open(path.u8string(),recoveryCache.u8string(),progress,error);
            require(document && document->replace(0,6,"draft-"+std::to_string(index),error),
                "create independent real unsaved recovery record");
            expected.push_back(document->manifest());
        }
        auto available = DiskDocument::recoveryFiles(recoveryCache.u8string());
        std::sort(expected.begin(),expected.end()); std::sort(available.begin(),available.end());
        require(available == expected,"recovery discovery exposes every unsaved document beyond the former 64-file truncation");
        for (const auto &manifest : available) {
            auto document = DiskDocument::recover(manifest,error);
            require(document && document->modified() && all(*document).find("draft-") == 0,
                "every enumerated recovery remains usable and owns its exact unsaved contents");
            document->discard();
        }
        require(DiskDocument::recoveryFiles(recoveryCache.u8string()).empty(),
            "explicitly discarded recovery records leave no stale discovery entries");
    }
}
