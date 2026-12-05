#pragma once
#include "DiskComparison.h"
#include <thread>

inline void runDiskComparisonTests(const fs::path &root) {
    const auto cache = (root/"comparison-cache").u8string();
    std::string error,bytes;
    DiskDocument::Progress progress;
    const auto left = root/"compare-left",right = root/"compare-right";
    // Independent text model includes CR, CRLF, non-BMP characters and a >64 KiB line.
    const std::string source = "first\r中😀\r\n"+std::string(180000,'L')+"\nlast";
    const std::string destination = "old\r中😀\r\nshort\nlast\nextra";
    write(left,source); require(TextEncoding::encode(destination,"UTF-16 BE",bytes,error),error); write(right,bytes);
    auto comparison = DiskComparison::open(left.u8string(),right.u8string(),cache,progress,error);
    require(!!comparison && comparison->valid() && comparison->hunks().size() >= 2,error);
    std::vector<size_t> selected;
    for (size_t i = 0;i < comparison->hunks().size();++i) selected.push_back(i);
    const auto original = all(comparison->document(1));
    require(comparison->merge(selected,true,progress,error) && !comparison->valid(),error);
    require(TextEncoding::encode(source,"UTF-16 BE",bytes,error) && all(comparison->document(1)) == bytes,
        "cross-encoding hunk merge streams long lines and preserves target BOM endian and line endings");
    require(readFile(right) == original,"merge preview does not write the original file");
    require(comparison->history(1,false,error) && all(comparison->document(1)) == original &&
        comparison->history(1,true,error) && all(comparison->document(1)) == bytes,"all selected hunks form one undo and redo state");
    require(comparison->compare(progress,error) && comparison->hunks().empty(),"equal Unicode text in different encodings has no differences");
    const auto manifest = comparison->document(1).manifest();
    comparison.reset();
    auto recovered = DiskDocument::recover(manifest,error);
    require(!!recovered && all(*recovered) == bytes,"hunk rewrite survives crash recovery");
    write(right,"external edit");
    require(!recovered->save(right.u8string(),progress,error) && readFile(right) == "external edit",
        "save refuses external change after comparison and recovery");
    recovered->discard(); recovered.reset();

    // A missing side is a real, recoverable new-file target rather than a placeholder on disk.
    const auto missing = root/"compare-new";
    comparison = DiskComparison::open(left.u8string(),missing.u8string(),cache,progress,error);
    require(!!comparison && !fs::exists(missing) && comparison->hunks().size() == 1,error);
    require(comparison->merge({0},true,progress,error) && all(comparison->document(1)) == source,error);
    const auto newManifest = comparison->document(1).manifest(); comparison.reset();
    recovered = DiskDocument::recover(newManifest,error);
    require(!!recovered && recovered->path() == missing.u8string() && recovered->save(missing.u8string(),progress,error) &&
        readFile(missing) == source,"missing side recovers intended path and publishes exclusively");
    recovered->discard(); recovered.reset();
    fs::remove(missing);
    comparison = DiskComparison::open(left.u8string(),missing.u8string(),cache,progress,error);
    require(!!comparison && comparison->merge({0},true,progress,error),error);
    write(missing,"new external file");
    require(!comparison->save(1,progress,error) && readFile(missing) == "new external file","new-side save refuses a concurrently created file");
    comparison->discard(); comparison.reset();

    write(left,"甲😀\r\n乙\r丙");
    require(TextEncoding::encode("甲😀\r\n乙\r丙","UTF-32 LE",bytes,error),error); write(right,bytes);
    comparison = DiskComparison::open(left.u8string(),right.u8string(),cache,progress,error);
    require(!!comparison && comparison->hunks().empty(),"valid UTF32 text is compared as Unicode despite its default hex mode");
    comparison->discard(); comparison.reset();

    // Failed transcoding never publishes a partially merged target.
    write(left,"😀\n"); write(right,"plain\n");
    comparison = DiskComparison::open(left.u8string(),right.u8string(),cache,progress,error);
    require(!!comparison && comparison->reinterpret(1,"Latin-1",progress,error) && comparison->compare(progress,error),error);
    require(!comparison->merge({0},true,progress,error) && all(comparison->document(1)) == "plain\n" && comparison->valid(),
        "unrepresentable target character rejects the entire merge");
    comparison->discard(); comparison.reset();

    // Both inputs exceed the old 8 MiB bound. Fixture and validation are streamed.
    const std::string block(1024,'x');
    {
        std::ofstream a(left,std::ios::binary),b(right,std::ios::binary);
        for (size_t i = 0;i < 10000;++i) {
            a << i << ':' << block << "中😀\n";
            b << i << ':' << block << (i == 0 || i == 5000 || i == 9999 ? "changed\n" : "中😀\n");
        }
    }
    comparison = DiskComparison::open(left.u8string(),right.u8string(),cache,progress,error);
    require(!!comparison && comparison->hunks().size() == 3 && comparison->document(0).size() > 8*1024*1024,
        "large files compare through bounded line fingerprints");
    progress.cancel = true;
    require(!comparison->merge({0},true,progress,error) && !comparison->document(1).modified(),"pre-cancel leaves large comparison untouched");
    progress.cancel = false;
    progress.bytes = 0;
    std::atomic<bool> finished{false}; bool merged = false;
    std::thread worker([&] { merged = comparison->merge({0,1,2},true,progress,error); finished = true; });
    const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(15);
    while (!finished && progress.bytes < 65536 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const bool observed = !finished && progress.bytes >= 65536;
    progress.cancel = true; worker.join();
    require(observed && !merged && !comparison->document(1).modified() && comparison->valid(),
        "cancel during streamed hunk merge does not publish a partial snapshot");
    progress.cancel = false;
    require(comparison->merge({0,1,2},true,progress,error) && comparison->save(1,progress,error) && equalFiles(left,right),
        "large multi-hunk streamed save equals independently generated source at every byte");
    comparison->discard();
    comparison.reset();
    // More than 400000 lines between the first and last edits exercises bounded anchor sampling.
    {
        std::ofstream a(left,std::ios::binary),b(right,std::ios::binary);
        for (size_t i = 0;i < 400005;++i) {
            a << i << '\n'; b << i << (i%80 == 1 ? " changed\n" : "\n");
        }
    }
    comparison = DiskComparison::open(left.u8string(),right.u8string(),cache,progress,error);
    require(!!comparison && comparison->hunks().size() > 4000,"sampled anchors retain thousands of distant changes in large line ranges");
    selected.clear(); for (size_t i = 0;i < comparison->hunks().size();++i) selected.push_back(i);
    require(comparison->merge(selected,true,progress,error) && comparison->save(1,progress,error) && equalFiles(left,right),
        "sampled-anchor hunks reconstruct the independent 400005-line source exactly");
    comparison->discard();
    std::cout << "Disk comparison tests passed\n";
}
