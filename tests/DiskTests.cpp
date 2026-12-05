#include "DiskDocument.h"
#include "TextEncoding.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
namespace fs = std::filesystem;
namespace {
void require(bool ok,const std::string &message) { if (!ok) throw std::runtime_error(message); }
void write(const fs::path &path,const std::string &bytes) {
    std::ofstream out(path,std::ios::binary); out.write(bytes.data(),bytes.size()); require(!!out,"write fixture");
}
std::string readFile(const fs::path &path) { std::ifstream in(path,std::ios::binary); return std::string(std::istreambuf_iterator<char>(in),{}); }
std::string all(const DiskDocument &doc) {
    std::string output,error,part;
    for (uint64_t p = 0;p < doc.size();) {
        require(doc.read(p,static_cast<size_t>(std::min<uint64_t>(DiskDocument::PageBytes,doc.size()-p)),part,error),error);
        p += part.size(); output += part;
    }
    return output;
}
bool equalFiles(const fs::path &a,const fs::path &b) {
    std::ifstream x(a,std::ios::binary),y(b,std::ios::binary);
    char bx[65536],by[65536];
    while (x && y) {
        x.read(bx,sizeof(bx)); y.read(by,sizeof(by));
        if (x.gcount() != y.gcount() || !std::equal(bx,bx+x.gcount(),by)) return false;
    }
    return x.eof() && y.eof() && !x.bad() && !y.bad();
}
}
#include "DiskComparisonTests.h"
#include "StreamArtifactsTests.h"
#include "DiskLineCacheTests.h"
#include "DiskSearchTests.h"
#include "FolderStreamTests.h"
#include "DiskTransformTests.h"
#include "DiskBookmarkTests.h"
#include "DiskByteTests.h"
#include "NavigatorTests.h"
#include "DirectorySyncTests.h"
#include "DiskFollowTests.h"
#include "DiskStorageTests.h"
#include "DiskCharsetTests.h"
void runDiskUndoGroupTests(const fs::path &root) {
    std::string error;
    DiskDocument::Progress progress;
    write(root/"grouped.txt","seed\n");
    auto doc = DiskDocument::open((root/"grouped.txt").u8string(),(root/"group-cache").u8string(),progress,error);
    require(!!doc,error);
    require(doc->replace(0,0,"prior\n",error),error);
    doc->beginUndoAction();
    std::string model = "prior\nseed\n";
    for (int i = 0;i < 40;++i) {
        const auto insertion = std::to_string(i)+"\n";
        require(doc->replace(0,0,insertion,error),error); model.insert(0,insertion);
    }
    doc->beginUndoAction();
    require(doc->convertEncoding("UTF-16 BE",progress,error),error);
    doc->endUndoAction();
    std::string fragment,encoded;
    require(encodeDiskFragment("中","UTF-16 BE",fragment,error) && doc->replace(2,0,fragment,error),error);
    require(TextEncoding::encode("中"+model,"UTF-16 BE",encoded,error),error);
    doc->endUndoAction();
    require(all(*doc) == encoded,"grouped mixed edits/transcode match independent encoded model");
    require(doc->undo(error) && doc->encoding() == "UTF-8" && all(*doc) == "prior\nseed\n",
        "over 32 grouped edits and nested rewrite retain first state");
    require(doc->undo(error) && all(*doc) == "seed\n","group does not swallow earlier independent edit");
    require(doc->redo(error) && all(*doc) == "prior\nseed\n" && doc->redo(error) && all(*doc) == encoded,
        "group redo restores final encoding and all edits");
    doc->beginUndoAction(); doc->endUndoAction();
    require(doc->undo(error) && all(*doc) == "prior\nseed\n","empty group adds no undo entry");
    doc->beginUndoAction();
    require(doc->replace(0,0,"kept",error),error);
    progress.cancel = true;
    require(!doc->convertEncoding("UTF-32 LE",progress,error),"cancelled rewrite does not publish within a group");
    progress.cancel = false; doc->endUndoAction();
    require(all(*doc) == "keptprior\nseed\n" && doc->undo(error) && all(*doc) == "prior\nseed\n",
        "group with interrupted rewrite still undoes previously completed edits");
    doc->discard();
}
int main(int argc,char **argv) {
    const auto root = fs::temp_directory_path()/("notepadsharp-disk-tests-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path,ec); } } cleanup{root};
    try {
        if (argc > 1 && std::string(argv[1]) == "--charset-only") { runDiskCharsetTests(root); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--storage-only") { runDiskStorageTests(root); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--follow-only") { runDiskFollowTests(root); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--directory-sync-only") { runDirectorySyncTests(root); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--symbols-only") { runNavigatorTests(root); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--line-cache-only") { runDiskLineCacheTests(root); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--bytes-only") { runDiskByteTests(root); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--bookmarks-only") { runDiskBookmarkTests(root); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--transform-only") { runDiskTransformTests(root); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--undo-only") { runDiskUndoGroupTests(root); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--search-only") { runDiskSearchTests(root); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--folder-only") { runFolderStreamTests(root); return 0; }
        if (argc > 1 && std::string(argv[1]) == "--comparison-only") {
            runDiskComparisonTests(root); return 0;
        }
        if (argc > 1 && std::string(argv[1]) == "--artifacts-only") {
            runStreamArtifactsTests(root); return 0;
        }
        runDirectorySyncTests(root);
        runNavigatorTests(root);
        runDiskUndoGroupTests(root);
        runDiskFollowTests(root);
        runDiskStorageTests(root);
        runDiskLineCacheTests(root);
        runDiskByteTests(root);
        runDiskBookmarkTests(root);
        runDiskTransformTests(root);
        runStreamArtifactsTests(root);
        runDiskSearchTests(root);
        runFolderStreamTests(root);
        std::string error,bytes;
        DiskDocument::Progress progress;
        write(root/"empty",{});
        auto doc = DiskDocument::open((root/"empty").u8string(),(root/"cache").u8string(),progress,error);
        require(!!doc,error);
        require(doc->replace(0,0,"abc",error) && all(*doc) == "abc","insert into empty disk document");
        require(doc->replace(1,1,std::string("中\0😀",8),error) && all(*doc) == std::string("a中\0😀c",10),"UTF8/NUL insertion preserves exact bytes");
        require(doc->undo(error) && all(*doc) == "abc","disk undo restores previous extent composition");
        require(doc->redo(error) && all(*doc) == std::string("a中\0😀c",10),"disk redo restores binary edit");
        require(doc->save((root/"new").u8string(),progress,error) && readFile(root/"new") == all(*doc),"exclusive streaming save of new file");
        require(!doc->save((root/"empty").u8string(),progress,error) && readFile(root/"empty").empty(),"save-as refuses existing unrelated target");
        doc->discard();

        // Deterministic reference string model, independent of the piece-table implementation.
        write(root/"model","seed\n");
        doc = DiskDocument::open((root/"model").u8string(),(root/"cache").u8string(),progress,error);
        require(!!doc,error);
        std::string model = "seed\n"; std::vector<std::string> last;
        std::mt19937 random(0x4e535041);
        for (size_t i = 0;i < 350;++i) {
            const size_t begin = random()%(model.size()+1);
            const size_t count = random()%(model.size()-begin+1);
            std::string insert(random()%24,'\0');
            for (auto &c : insert) c = static_cast<char>(random()%256);
            if (!count && insert.empty()) continue;
            last.push_back(model); if (last.size() > 32) last.erase(last.begin());
            require(doc->replace(begin,count,insert,error),error);
            model.replace(begin,count,insert);
            require(all(*doc) == model,"random disk edits agree with independent string model");
        }
        const auto latest = model;
        for (int i = 0;i < 10;++i) {
            require(doc->undo(error),error); model = last.back(); last.pop_back();
            require(all(*doc) == model,"undo restores independent model");
        }
        for (int i = 0;i < 10;++i) require(doc->redo(error),error);
        require(all(*doc) == latest,"redo reconstructs ten edits");
        doc->discard();

        const auto unicode = std::string("\xef\xbb\xbf")+std::string(65531,'x')+"中😀\xef\xbb\xbf"+"\r\nend";
        write(root/"utf8",unicode);
        doc = DiskDocument::open((root/"utf8").u8string(),(root/"cache").u8string(),progress,error);
        require(!!doc && doc->encoding() == "UTF-8 BOM","UTF8 BOM detection");
        DiskDocument::Page page;
        require(doc->textPage(0,page,error) && page.begin == 3 && page.end == 65537 && page.text == std::string(65531,'x')+"中","page excludes partial emoji");
        require(doc->textPage(65538,page,error) && page.begin == 65537 && page.text == "😀\xef\xbb\xbf\r\nend","byte jump backs up to UTF8 boundary and preserves middle BOM");
        require(encodeDiskFragment(page.text,doc->encoding(),bytes,error) && bytes == page.bytes,"page encoding does not inject a BOM");
        uint64_t position = 0;
        require(doc->find("中😀",65530,position,progress,error) && position == 65534,"literal search crosses page boundary");
        doc->discard();
        for (const auto &encoding : {"UTF-16 LE","UTF-16 BE","UTF-32 LE","UTF-32 BE"}) {
            require(TextEncoding::encode("中😀\xef\xbb\xbf\r\nend",encoding,bytes,error),error);
            write(root/"wide",bytes);
            doc = DiskDocument::open((root/"wide").u8string(),(root/"cache").u8string(),progress,error);
            require(!!doc && doc->encoding() == encoding,"detect wide BOM before binary fallback");
            require(doc->textPage(encoding[4] == '1' ? 6 : 8,page,error),error);
            require(page.text == "😀\xef\xbb\xbf\r\nend","wide page boundary retains complete codepoint");
            require(encodeDiskFragment(page.text,encoding,bytes,error) && bytes == page.bytes,"wide fragment roundtrip without extra BOM");
            doc->discard();
        }
        write(root/"latin",std::string("a\xff\n",3));
        doc = DiskDocument::open((root/"latin").u8string(),(root/"cache").u8string(),progress,error);
        require(!!doc && doc->encoding() == "Latin-1" && doc->textPage(0,page,error) && page.text == "aÿ\n","strict UTF8 detection falls back to Latin1");
        require(!encodeDiskFragment("中","Latin-1",bytes,error),"lossy page encoding rejected");
        doc->discard();

        write(root/"recover","original\n");
        doc = DiskDocument::open((root/"recover").u8string(),(root/"cache").u8string(),progress,error);
        require(!!doc && doc->replace(0,8,"modified",error),error);
        const auto manifest = doc->manifest();
        require(!DiskDocument::recover(manifest,error),"live swap cannot be recovered concurrently");
        doc.reset();
        require(fs::exists(fs::u8path(manifest)) && DiskDocument::recoveryFiles((root/"cache").u8string()).size() == 1,"dirty swap survives destructor and is discoverable");
        doc = DiskDocument::recover(manifest,error);
        require(!!doc && all(*doc) == "modified\n","restart restores snapshot plus edited extents");
        const auto stamp = fs::last_write_time(root/"recover");
        write(root/"recover","changed!\n"); fs::last_write_time(root/"recover",stamp);
        require(!doc->save((root/"recover").u8string(),progress,error) && readFile(root/"recover") == "changed!\n" && doc->modified(),"same-size same-timestamp external edit blocks save");
        write(root/"recover","original\n");
        require(doc->save((root/"recover").u8string(),progress,error) && readFile(root/"recover") == "modified\n" &&
            readFile(root/"recover.bak") == "original\n" && !fs::exists(fs::u8path(manifest)),"save creates exact raw backup and retires recovery");
        require(doc->replace(0,8,"second",error) && doc->save((root/"recover").u8string(),progress,error) &&
            readFile(root/"recover.bak") == "modified\n","next save updates one previous disk version");
        require(doc->replace(0,6,"third",error),error);
        const auto nextManifest = doc->manifest(); doc.reset();
        doc = DiskDocument::recover(nextManifest,error);
        require(!!doc && all(*doc) == "third\n","recovery after previous saves uses original extents and current disk baseline");
        doc->discard(); doc.reset();
        write(root/"corrupt","original");
        doc = DiskDocument::open((root/"corrupt").u8string(),(root/"cache").u8string(),progress,error);
        require(!!doc && doc->replace(0,1,"X",error),error);
        const auto broken = doc->manifest(); doc.reset();
        write(fs::u8path(broken).parent_path()/"edits","Z");
        require(!DiskDocument::recover(broken,error) && fs::exists(fs::u8path(broken)),"corrupt recovery delta refused without deleting recovery");
        write(root/"cancel","source");
        progress.cancel = true;
        require(!DiskDocument::open((root/"cancel").u8string(),(root/"cache").u8string(),progress,error),"open cancellation");
        progress.cancel = false;
        doc = DiskDocument::open((root/"cancel").u8string(),(root/"cache").u8string(),progress,error);
        require(!!doc && doc->replace(0,6,"new",error),error);
        progress.cancel = true;
        require(!doc->save((root/"cancel").u8string(),progress,error) && readFile(root/"cancel") == "source" && doc->modified(),"cancelled save preserves disk and recoverable edits");
        progress.cancel = false; doc->discard(); doc.reset();
        const auto race = root/"race";
        require(!writeStreamAtomic(race.u8string(),[&](const FileByteSink &sink,std::string &) {
            write(race,"concurrent"); return sink("ours",4);
        },{},error) && readFile(race) == "concurrent","exclusive streaming publication refuses race-created target");
#ifndef _WIN32
        fs::create_symlink(root/"cancel",root/"link");
        require(!DiskDocument::open((root/"link").u8string(),(root/"cache").u8string(),progress,error),"swap opening refuses symlink");
#endif
        write(root/"lines","first\r\n中😀\rthird\nlast\r");
        doc = DiskDocument::open((root/"lines").u8string(),(root/"cache").u8string(),progress,error);
        DiskDocument::Location at;
        require(!!doc && doc->linePosition(2,2,at,progress,error) && at.byte == 10 && at.line == 2 && at.column == 2,
            "global Unicode scalar column across CRLF");
        require(doc->location(11,at,progress,error) && at.byte == 10 && at.line == 2 && at.column == 2,"byte inside emoji aligns to its start");
        require(doc->linePosition(3,100,at,progress,error) && at.byte == 20 && at.line == 3 && at.column == 6,
            "bare CR and oversized column clamp at newline");
        require(doc->linePosition(999,1,at,progress,error) && at.byte == doc->size() && at.line == 5 && doc->lineCount() == 5,
            "trailing CR creates empty final line and out-of-range line clamps");
        require(doc->replace(0,0,"extra\n",error) && doc->linePosition(3,1,at,progress,error) && at.byte == 13,
            "line index invalidates after extent edits");
        doc->discard();
        for (const auto &encoding : {"UTF-16 BE (no BOM)","UTF-32 LE (no BOM)","GB18030","Big5","Shift_JIS"}) {
            const std::string text = encoding == std::string("Shift_JIS") ? "日本語の文章と文字コード。\r\n二行目" :
                "這是一段中文文字，用來測試文字編碼。\r\n第二行中文";
            require(TextEncoding::encode(text,encoding,bytes,error),error);
            write(root/"encoded-lines",bytes);
            doc = DiskDocument::open((root/"encoded-lines").u8string(),(root/"cache").u8string(),progress,error);
            require(!!doc && doc->reinterpretEncoding(encoding,progress,error) && doc->linePosition(2,2,at,progress,error),error);
            require(doc->textPage(at.byte+1,page,error) && !page.text.empty(),"manual disk encoding validates full stream and aligns arbitrary multibyte jumps");
            doc->discard();
        }
        const std::string regexInput = "first\nBEGIN"+std::string(80000,'x')+"中😀END\nlast";
        write(root/"regex",regexInput);
        doc = DiskDocument::open((root/"regex").u8string(),(root/"cache").u8string(),progress,error);
        DiskDocument::RegexOptions options; uint64_t matches = 0;
        require(!!doc && doc->regexReplace(R"(BEGIN(?<body>x+中😀)END)","[${body}]",options,matches,progress,error),error);
        const auto regexExpected = "first\n["+std::string(80000,'x')+"中😀]\nlast";
        require(matches == 1 && all(*doc) == regexExpected,"disk UText matches/captures cross chunks without losing Unicode");
        require(doc->undo(error) && all(*doc) == regexInput && doc->redo(error) && all(*doc) == regexExpected,
            "whole regex rewrite is one undo/redo state with its snapshot");
        const auto regexRecovery = doc->manifest(); doc.reset();
        doc = DiskDocument::recover(regexRecovery,error);
        require(!!doc && all(*doc) == regexExpected,"rewritten snapshot crash recovery restores exact bytes");
        const auto beforeRegex = all(*doc);
        options.maxMatches = 1;
        require(!doc->regexReplace("x","q",options,matches,progress,error) && all(*doc) == beforeRegex && matches == 0,
            "match cap leaves no partial whole-file replacement");
        options.maxMatches = 1000000; progress.cancel = true;
        require(!doc->regexReplace("x","q",options,matches,progress,error) && all(*doc) == beforeRegex,"cancel before regex rewrite preserves extents");
        progress.cancel = false;
        require(!doc->regexReplace("(","q",options,matches,progress,error) && !doc->regexReplace("x","$99",options,matches,progress,error) &&
            all(*doc) == beforeRegex,"invalid pattern and capture leave prior text unchanged");
        require(doc->regexReplace(R"(\A|\z)","!",options,matches,progress,error) && matches == 2 &&
            all(*doc) == "!"+beforeRegex+"!","zero-width file anchors refer to entire disk text");
        require(doc->save((root/"regex-copy").u8string(),progress,error) && readFile(root/"regex-copy") == "!"+beforeRegex+"!",
            "rewritten document saves stream output"); doc->discard();
        require(TextEncoding::encode("甲\r\n中😀\n乙","UTF-16 BE",bytes,error),error);
        write(root/"regex-wide",bytes);
        doc = DiskDocument::open((root/"regex-wide").u8string(),(root/"cache").u8string(),progress,error);
        require(!!doc && doc->regexReplace("(?<=中)😀","文",options,matches,progress,error),error);
        require(TextEncoding::encode("甲\r\n中文\n乙","UTF-16 BE",bytes,error) && all(*doc) == bytes && matches == 1,
            "wide regex retains BOM endian CRLF and Unicode lookbehind");
        doc->discard();
        runDiskComparisonTests(root);
        runDiskCharsetTests(root);
        if (argc > 1 && std::string(argv[1]) == "--workflow-only") {
            std::cout << "Disk workflow tests passed\n"; return 0;
        }
        // Three simultaneous >64 MiB documents, each a single very long line.
        // The fixture and validation stream blocks; test never builds their full text.
        std::vector<std::unique_ptr<DiskDocument>> large;
        const uint64_t largeSize = 72ull*1024*1024;
        const std::string block(65536,'x');
        for (int i = 0;i < 3;++i) {
            const auto path = root/("large-"+std::to_string(i));
            std::ofstream out(path,std::ios::binary);
            for (uint64_t p = 0;p < largeSize;p += block.size()) out.write(block.data(),block.size());
            out.close(); require(!!out,"stream large fixture");
            require(needsDiskDocument(path.u8string()),"size routing selects paging");
            auto opened = DiskDocument::open(path.u8string(),(root/"cache").u8string(),progress,error);
            require(!!opened && opened->size() == largeSize && opened->pieceCount() == 1,error);
            require(opened->textPage(largeSize/2,page,error) && page.bytes.size() == 65536 && page.text == block,"bounded middle-page long-line read");
            large.push_back(std::move(opened));
        }
        require(large[0]->replace(65535,2,"中😀",error) && large[0]->replace(large[0]->size(),0,"TAIL",error),error);
        require(large[0]->find("中😀",0,position,progress,error) && position == 65535,"large search crosses original and edit extents");
        require(large[0]->save((root/"large-copy").u8string(),progress,error),error);
        {
            std::ifstream out(root/"large-copy",std::ios::binary);
            std::string buffer(65536,'\0'); uint64_t offset = 0;
            const std::string marker = "中😀";
            const uint64_t size = largeSize-2+marker.size()+4;
            while (offset < size) {
                const auto n = static_cast<size_t>(std::min<uint64_t>(buffer.size(),size-offset));
                out.read(buffer.data(),n); require(static_cast<size_t>(out.gcount()) == n,"streamed saved length");
                for (size_t j = 0;j < n;++j) {
                    const auto p = offset+j;
                    const char expected = p >= size-4 ? "TAIL"[p-(size-4)] : p >= 65535 && p < 65535+marker.size() ? marker[p-65535] : 'x';
                    require(buffer[j] == expected,"every saved byte agrees with fixture and independent edit model");
                }
                offset += n;
            }
            require(out.peek() == EOF,"stream save has no extra bytes");
        }
        require(large[1]->replace(largeSize-1,1,"Z",error) && large[1]->save((root/"large-1").u8string(),progress,error),error);
        require(equalFiles(root/"large-1.bak",root/"large-2"),"full >64MiB backup streams exact original bytes");
        for (auto &d : large) d->discard();
        std::cout << "Disk document tests passed: 3 simultaneous 72 MiB files, streaming validation, recovery, edits and file protection\n";
        return 0;
    } catch (const std::exception &e) { std::cerr << e.what() << '\n'; return 1; }
}
